#include "Animator.h"

#include "ActorAlias.h"
#include "Align.h"
#include "Animations.h"
#include "Captivity.h"
#include "Devices.h"
#include "Forms.h"
#include "Knockout.h"
#include "Registry.h"
#include "Settings.h"
#include "Util.h"
#include "Vm.h"

#include <nlohmann/json.hpp>
#include <random>
#include <shared_mutex>

// Diary of Mine 8.5.6f JSON animations, natively. Contract: docs-mind2-contract.md section 4.
namespace CoD::Animator
{
	namespace
	{
		struct Entry
		{
			int                      actors{ 0 };
			std::vector<std::string> anims1, anims2;
			std::vector<float>       angles1, angles2, timers;
		};
		std::unordered_map<std::string, Entry> g_entries;  // lower-case key

		std::string LowerOf(std::string_view a_text)
		{
			std::string out(a_text);
			std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return out;
		}

		// DoM bug, fixed: some events carry trailing blanks in Animations.json ("DoMLeitoBendOver2  " in DOMButtSlap); an
		// event with a blank never fires, so names are trimmed
		std::string Trim(std::string a_text)
		{
			while (!a_text.empty() && std::isspace(static_cast<unsigned char>(a_text.back()))) {
				a_text.pop_back();
			}
			std::size_t i = 0;
			while (i < a_text.size() && std::isspace(static_cast<unsigned char>(a_text[i]))) {
				++i;
			}
			return a_text.substr(i);
		}

		// DoM bug, fixed: Animations.json sends DOMBaboStripMotionS03Idle_A02 to the partner (the pause between the stages
		// of every kiss, pat, chin, cheek and butt slap scene), but the FNIS list registers that clip as
		// DoMBaboStripMotionS03Idle_A03 - the event never fired and the partner stood in the last pose of the stage before
		std::string FixEvent(std::string a_event)
		{
			std::string low(a_event);
			std::ranges::transform(low, low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return low == "dombabostripmotions03idle_a02" ? std::string("DoMBaboStripMotionS03Idle_A03") : a_event;
		}

		std::vector<std::string> Strings(const nlohmann::json& a_entry, const char* a_field)
		{
			std::vector<std::string> out;
			const auto it = a_entry.find(a_field);
			if (it == a_entry.end()) {
				return out;
			}
			if (it->is_string()) {
				out.push_back(FixEvent(Trim(it->get<std::string>())));
			} else if (it->is_array()) {
				for (const auto& v : *it) {
					out.push_back(v.is_string() ? FixEvent(Trim(v.get<std::string>())) : std::string{});
				}
			}
			return out;
		}

		std::vector<float> Floats(const nlohmann::json& a_entry, const char* a_field)
		{
			std::vector<float> out;
			const auto it = a_entry.find(a_field);
			if (it == a_entry.end()) {
				return out;
			}
			if (it->is_number()) {
				out.push_back(it->get<float>());
			} else if (it->is_array()) {
				for (const auto& v : *it) {
					out.push_back(v.is_number() ? v.get<float>() : 0.0f);
				}
			}
			return out;
		}

		const Entry* EntryOf(std::string_view a_key)
		{
			const auto it = g_entries.find(LowerOf(a_key));
			return it != g_entries.end() ? &it->second : nullptr;
		}

		std::mt19937& Engine()
		{
			static std::mt19937 engine{ std::random_device{}() };
			return engine;
		}

		int RandomInt(int a_min, int a_max) { return a_max <= a_min ? a_min : std::uniform_int_distribution<int>(a_min, a_max)(Engine()); }

		// --- a running scene -------------------------------------------------------------------------------------
		struct Running
		{
			RE::ActorHandle                       slave, partner;
			RE::FormID                            pinnedSlave{ 0 }, pinnedPartner{ 0 };  // Pin by id: the handle may be gone at the end
			const Entry*                          entry{ nullptr };
			std::string                           key;
			bool                                  doSlave{ false }, doPartner{ false };
			bool                                  slaveWasBlocked{ false }, partnerWasBlocked{ false };
			int                                   scene{ -1 }, last{ -1 };
			std::vector<int>                      order;  // the scene indices to play in turn (empty = 0..last)
			int                                   prev{ -1 };  // the scene index played before (its angle)
			RE::NiPoint3                          anchor{};
			float                                 heading{ 0.0f };  // radians
			float                                 scale{ 1.0f };    // < 1: the scenes are shortened to fit a_maxSeconds
			bool                                  slaveGhost{ false }, partnerGhost{ false };  // capsule collisions turned off by us
			bool                                  slaveMarked{ false }, partnerMarked{ false };  // DOMAnimatingFaction rank 1 set by us
			std::vector<Cue>                      cues;  // run when their position of the play order starts, the rest at the end
			bool                                  playerAIDriven{ false };                     // Game.SetPlayerAIDriven()
			float                                 drift{ 0.0f };  // the farthest either actor was found from the spot
			bool                                  rescaled{ false };  // ScaleActorToOther: the slave's own scale is kept here
			float                                 slaveScale{ 1.0f };
			// the player's weapon was out: the first scene waits until it is put away (Util::AfterSheathe, 18.12)
			bool                                  sheathing{ false };
			std::chrono::steady_clock::time_point sheatheUntil{};
			std::chrono::steady_clock::time_point start{ std::chrono::steady_clock::now() };
			std::chrono::steady_clock::time_point next{};
		};
		std::vector<Running> g_running;

		void Event(RE::Actor* a_actor, std::string_view a_event)
		{
			if (a_actor && !a_event.empty() && Captivity::AnimationAllowed(a_actor, a_event)) {
				a_actor->NotifyAnimationGraph(RE::BSFixedString(a_event));  // Debug.SendAnimationEvent
			}
		}

		bool Blocked(RE::Actor* a_actor) { return a_actor->GetActorRuntimeData().boolFlags.all(RE::Actor::BOOL_FLAGS::kMovementBlocked); }

		void Lock(RE::Actor* a_actor, bool a_lock)  // DOM_Animator.LockActor 728 / ReleaseActor 899: movement only
		{
			if (!a_actor || a_actor->IsPlayerRef()) {
				return;
			}
			if (a_lock) {
				a_actor->GetActorRuntimeData().boolFlags.set(RE::Actor::BOOL_FLAGS::kMovementBlocked);
			} else {
				a_actor->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kMovementBlocked);
			}
		}

		bool Pinned(RE::FormID a_id);  // below, with the pin

		void Place(RE::Actor* a_actor, const RE::NiPoint3& a_pos, float a_heading)  // SyncActorLocation 975 / Snap 997
		{
			if (!a_actor || !a_actor->Is3DLoaded()) {
				return;
			}
			// Native and at once, as SexLab P+ reasserts its scene actors (ReassertPlacement). Until 05.12 this was Papyrus
			// SetPosition / SetAngle through the VM: proven live on 05.12 in Arcadia's Cauldron that a queued Papyrus
			// SetPosition or MoveTo on the player did not move her at all (the console moveto did), so in the choke from
			// behind the player stayed 150 units off the slave's spot and the two halves played apart
			a_actor->SetAngle(RE::NiPoint3{ 0.0f, 0.0f, a_heading });
			a_actor->SetPosition(a_pos, true);
			a_actor->Update3DPosition(true);
			if (Pinned(a_actor->GetFormID())) {
				a_actor->DetachCharController();  // placing the controller may have attached it again
			}
		}

		// Snap 997: placed again when more than 1 unit off or turned by more than 2 degrees (always on the first scene)
		void Snap(RE::Actor* a_actor, const RE::NiPoint3& a_pos, float a_heading, bool a_always)
		{
			if (!a_actor || !a_actor->Is3DLoaded()) {
				return;
			}
			float turn = std::fabs(a_actor->GetAngleZ() - a_heading);
			while (turn > RE::NI_TWO_PI) {
				turn -= RE::NI_TWO_PI;
			}
			if (turn > RE::NI_PI) {
				turn = RE::NI_TWO_PI - turn;
			}
			if (a_always || a_actor->GetPosition().GetDistance(a_pos) > 1.0f || turn > 2.0f * RE::NI_PI / 180.0f) {
				Place(a_actor, a_pos, a_heading);
			}
		}

		// The size the actor is drawn at: the world scale of its "NPC" node holds the reference scale, the NPC and race
		// heights and RaceMenu's height slider (a NiOverride transform on that node) together; GetBaseHeight misses the
		// last one
		float DrawnHeight(RE::Actor* a_actor)
		{
			auto* root = a_actor ? a_actor->Get3D(false) : nullptr;
			auto* node = root ? root->GetObjectByName("NPC") : nullptr;
			return node ? node->world.scale : (a_actor ? a_actor->GetBaseHeight() : 0.0f);
		}

		// Held where she is: sitting / lying in furniture, or in a restraint pose that is not standing or kneeling free on
		// the floor (cross, pillory, wheel, post, cage, chains, hanging, hogtied, bed, chair, laying). A paired scene there
		// would move her off the device.
		bool FixedInPlace(RE::Actor* a_slave)
		{
			const auto* state = a_slave ? a_slave->AsActorState() : nullptr;
			if (state && state->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) {
				return true;
			}
			const auto* person = Registry::Find(a_slave);
			if (!person || person->pose.empty() || !Registry::In(a_slave, "DOMActionTied")) {
				return false;
			}
			for (const char* list : { "DOMTiedUpCross", "DOMTiedUpPillory", "DOMTiedUpWheel", "DOMTiedUpPost", "DOMTiedUpCaged", "DOMTiedUpChained",
					 "DOMTiedUpHanging", "DOMTiedUpHogtied", "DOMTiedUpInBed", "DOMTiedUpOnChair", "DOMTiedUpLaying" }) {
				if (InList(list, person->pose)) {
					return true;
				}
			}
			return false;
		}

		// The actor's capsule stops colliding with other characters (bhkCharacterController kNoCharacterCollisions, as
		// OStim / SexLab do). TESObjectREFR::SetCollision only flags the form (kCollisionsDisabled) and leaves the capsule:
		// proven 04.12 in Arcadia's Cauldron - the player set onto Arcadia's spot landed 24 units off and pushed her 88
		// units away. True = the flag was set here (and is cleared again at the end).
		bool Ghost(RE::Actor* a_actor, bool a_on)
		{
			auto* controller = a_actor ? a_actor->GetCharController() : nullptr;
			if (!controller) {
				return false;
			}
			using F = RE::CHARACTER_FLAGS;
			if (!a_on) {
				controller->flags.reset(F::kNoCharacterCollisions);
				return false;
			}
			if (controller->flags.any(F::kNoCharacterCollisions)) {
				return false;  // already off (someone else's scene): not ours to turn back on
			}
			controller->flags.set(F::kNoCharacterCollisions);
			return true;
		}

		// --- the pin: the actors of a paired scene stay exactly where they were put ------------------------------------
		// Ghost alone left the capsules to the physics and the clips' root motion to the movement step; Snap then pulled
		// them back every tick, and the player shook through the whole choke (owner, 05.12). Pinned, an actor's character
		// controller is detached for the scene (no physics), the engine's movement step is skipped for it (the clip's root
		// motion does not carry it off) and its foot IK is off - the way SexLab P+ holds its scene actors. Main thread.
		std::shared_mutex       g_pinLock;
		std::vector<RE::FormID> g_pinned;

		bool Pinned(RE::FormID a_id)
		{
			std::shared_lock lock(g_pinLock);
			return std::ranges::find(g_pinned, a_id) != g_pinned.end();
		}

		// the call to the movement step inside the actor update (RELOCATION_ID 36359 / 37350, +0xF0 / +0xFB)
		struct MovementHook
		{
			static void thunk(RE::Actor* a_actor, float a_delta)
			{
				if (a_actor && Pinned(a_actor->GetFormID())) {
					return;
				}
				func(a_actor, a_delta);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// a_restore false (unpin only): the actor leaves the pinned list, its controller and foot IK are left as they are -
		// a SexLab / OStim scene that took it holds them now
		void Pin(RE::Actor* a_actor, bool a_on, bool a_restore = true)
		{
			if (!a_actor) {
				return;
			}
			const auto id = a_actor->GetFormID();
			{
				std::unique_lock lock(g_pinLock);
				const auto       it = std::ranges::find(g_pinned, id);
				if (a_on == (it != g_pinned.end())) {
					return;
				}
				if (a_on) {
					g_pinned.push_back(id);
				} else {
					g_pinned.erase(it);
				}
			}
			if (!a_on && !a_restore) {
				return;
			}
			if (a_on) {
				a_actor->DetachCharController();
			} else {
				a_actor->MoveHavok(false);  // aligned and attached again, as on getting up
			}
			a_actor->SetGraphVariableBool("bHumanoidFootIKDisable", a_on);
		}

		float AngleAt(const std::vector<float>& a_angles, int a_scene)
		{
			return a_scene >= 0 && static_cast<std::size_t>(a_scene) < a_angles.size() ? a_angles[static_cast<std::size_t>(a_scene)] * RE::NI_PI / 180.0f : 0.0f;
		}

		// the cues of a_run up to position a_upto of the play order, in order; each runs once. Queued as a main-thread
		// task, never called here: a cue may start something that touches g_running while Tick walks it
		void RunCues(Running& a_run, int a_upto)
		{
			while (!a_run.cues.empty() && a_run.cues.front().at <= a_upto) {
				auto cue = std::move(a_run.cues.front());
				a_run.cues.erase(a_run.cues.begin());
				if (cue.run) {
					SKSE::GetTaskInterface()->AddTask(std::move(cue.run));
				}
			}
		}

		void End(Running& a_run)  // EndJSONAnimation 7547: both actors back to the default state
		{
			auto slave = a_run.slave.get();
			auto partner = a_run.partner.get();
			// A SexLab / OStim scene took an actor meanwhile (Tick ends the CoD scene at once): that scene owns the actor's
			// animation, movement, physics, collision, scale and - for the player - the controls now. Nothing of that is
			// given back to it here (19.12: our End stood it up, re-attached its capsule and handed the player back inside
			// the other scene); only our own bookkeeping is dropped (pinned list, Align pair, our faction mark).
			const bool slaveTaken = slave && Animations::InScene(slave.get());
			const bool partnerTaken = partner && Animations::InScene(partner.get());
			if (slave && a_run.doSlave && !slaveTaken) {
				// a held slave goes back to the pose she is held in (Captivity's pose), anyone else to the default state
				const auto* person = Registry::Find(slave.get());
				const bool  held = person && !person->pose.empty() && Registry::In(slave.get(), "DOMActionTied");
				Event(slave.get(), held ? std::string_view(person->pose) : std::string_view("IdleForceDefaultState"));
				if (!a_run.slaveWasBlocked) {
					Lock(slave.get(), false);
				}
			}
			if (partner && a_run.doPartner && !partnerTaken) {
				Event(partner.get(), "IdleForceDefaultState");
				if (!a_run.partnerWasBlocked) {
					Lock(partner.get(), false);
				}
			}
			if (slave && partner && a_run.doSlave && a_run.doPartner) {
				Align::Stop(slave.get(), partner.get());  // our alignment offsets off the skeletons (heel lift kept)
			}
			// EndDualAnimBothActors / ReleaseActor: collision back on, the player back under the player's control
			Pin(slave.get(), false, !slaveTaken);  // nothing when it was not pinned
			Pin(partner.get(), false, !partnerTaken);
			// ReleaseActor 923: the "in a DoM animation" mark goes - only the one this scene set, and only while it is still
			// rank 1 (a sex scene's rank 2 is not ours)
			for (auto [a, marked] : { std::pair{ slave.get(), a_run.slaveMarked }, std::pair{ partner.get(), a_run.partnerMarked } }) {
				if (a && marked && Registry::Rank(a, "DOMAnimatingFaction") == 1) {
					Registry::Remove(a, "DOMAnimatingFaction");
				}
			}
			{  // an actor gone meanwhile (deleted, unloaded) stayed in the pinned list, and a later one with its FF id froze (16.12)
				std::unique_lock lock(g_pinLock);
				std::erase_if(g_pinned, [&](RE::FormID id) { return id == a_run.pinnedSlave || id == a_run.pinnedPartner; });
			}
			if (slave && a_run.slaveGhost && !slaveTaken) {
				Ghost(slave.get(), false);
			}
			if (partner && a_run.partnerGhost && !partnerTaken) {
				Ghost(partner.get(), false);
			}
			if (a_run.playerAIDriven) {
				auto* player = RE::PlayerCharacter::GetSingleton();
				if (!Animations::InScene(player)) {
					player->SetAIDriven(false);
				} else {
					logger::info("animator: scene {} - the player is in a SexLab/OStim scene now, its controls are left to it", a_run.key);
				}
			}
			// ScaleActorBack 561. DoM bug, fixed: it set the scale to 1.0, so every slave lost her own size after a scene
			if (slave && a_run.rescaled && !slaveTaken) {
				slave->SetScale(a_run.slaveScale);
			}
			RunCues(a_run, std::numeric_limits<int>::max());  // what DoM's script said after the last scene
			if (a_run.doSlave && a_run.doPartner) {
				logger::info("animator: scene {} ended - both held on the slave's spot, at most {:.1f} unit(s) off", a_run.key, a_run.drift);
			} else {
				logger::info("animator: scene {} ended", a_run.key);
			}
		}

		// PlayJSONAnimation 7400: one scene; false when the scene cannot run (the actors went away)
		// Wait(DOM01.anim_speed_sec * timers[i]); DOM_MCM stores anim_speed_sec x 100
		float SceneSeconds(const Entry& a_entry, int a_scene)
		{
			const float speed = static_cast<float>(Settings::Num("AnimSpeedSec")) / 100.0f;
			const auto  i = static_cast<std::size_t>(a_scene);
			return speed * (i < a_entry.timers.size() ? a_entry.timers[i] : 2.0f);
		}

		bool Step(Running& a_run)
		{
			auto slave = a_run.slave.get();
			auto partner = a_run.partner.get();
			if (!slave || !slave->Is3DLoaded() || slave->IsDead() || (a_run.doPartner && (!partner || !partner->Is3DLoaded()))) {
				return false;
			}
			RunCues(a_run, a_run.scene);  // what DoM's script did after the scene before this one
			const int   i = a_run.order.empty() ? a_run.scene : a_run.order[static_cast<std::size_t>(a_run.scene)];
			const int   before = a_run.prev;
			a_run.prev = i;
			const auto& e = *a_run.entry;
			// PlayDualAnim -> Snap before every scene: an actor that drifted off the spot (or turned) is put back
			if (a_run.doSlave && static_cast<std::size_t>(i) < e.anims1.size()) {
				Snap(slave.get(), a_run.anchor, a_run.heading + AngleAt(e.angles1, i), before < 0);
				Event(slave.get(), e.anims1[static_cast<std::size_t>(i)]);
			}
			if (a_run.doPartner && static_cast<std::size_t>(i) < e.anims2.size()) {
				Snap(partner.get(), a_run.anchor, a_run.heading + AngleAt(e.angles2, i), before < 0);
				Event(partner.get(), e.anims2[static_cast<std::size_t>(i)]);
			}
			// heels and height: the touching points of this clip pair are matched on the live skeletons (Align.h)
			if (a_run.doSlave && a_run.doPartner && static_cast<std::size_t>(i) < e.anims1.size() && static_cast<std::size_t>(i) < e.anims2.size()) {
				Align::Begin(slave.get(), partner.get(), e.anims1[static_cast<std::size_t>(i)], e.anims2[static_cast<std::size_t>(i)], a_run.key);
			}
			a_run.next = std::chrono::steady_clock::now() + std::chrono::milliseconds(static_cast<long long>(std::max(0.25f, SceneSeconds(e, i) * a_run.scale) * 1000.0f));
			return true;
		}
	}

	void Install()
	{
		g_entries.clear();
		try {
			std::ifstream in(std::filesystem::current_path() / L"Data" / L"SKSE" / L"Plugins" / L"StorageUtilData" / L"Diary Of Mine" / L"Animations.json");
			if (!in) {
				logger::warn("animator: Animations.json is missing - no punishment or praise animations");
				return;
			}
			const auto doc = nlohmann::json::parse(in, nullptr, false, true);
			const auto list = doc.is_object() ? doc.find("animationsList") : doc.end();
			if (!doc.is_object() || list == doc.end() || !list->is_object()) {
				logger::warn("animator: Animations.json has no animationsList");
				return;
			}
			for (const auto& [key, value] : list->items()) {
				if (!value.is_object()) {
					continue;
				}
				Entry e;
				if (const auto a = value.find("actors"); a != value.end() && a->is_number()) {
					e.actors = a->get<int>();
				}
				e.anims1 = Strings(value, "animations1");
				e.anims2 = Strings(value, "animations2");
				e.angles1 = Floats(value, "angles1");
				e.angles2 = Floats(value, "angles2");
				e.timers = Floats(value, "timers");
				g_entries.emplace(LowerOf(key), std::move(e));
			}
			logger::info("animator: {} animation(s) read from Animations.json", g_entries.size());
		} catch (const std::exception& e) {
			logger::error("animator: Animations.json could not be read ({})", e.what());
		}
		Align::Install();
		static bool hooked = false;
		if (!hooked) {
			hooked = true;
			REL::Relocation<std::uintptr_t> target{ REL::RelocationID(36359, 37350), REL::VariantOffset(0xF0, 0xFB, 0xF0) };
			// a call (E8) is expected there; SexLab P+ hooks the same call, write_call chains to whatever is there
			if (*reinterpret_cast<const std::uint8_t*>(target.address()) == 0xE8) {
				MovementHook::func = SKSE::GetTrampoline().write_call<5>(target.address(), MovementHook::thunk);
				logger::info("animator: movement hook installed - the actors of a paired scene are pinned to their spot");
			} else {
				logger::warn("animator: no call at the movement step ({:02X}) - paired scene actors are only placed, not pinned",
					*reinterpret_cast<const std::uint8_t*>(target.address()));
			}
		}
	}

	const std::vector<std::string>& List(std::string_view a_key, int a_actor)
	{
		static const std::vector<std::string> none;
		const auto*                           e = EntryOf(a_key);
		if (!e) {
			return none;
		}
		return a_actor == 2 ? e->anims2 : e->anims1;
	}

	bool InList(std::string_view a_key, std::string_view a_pose)
	{
		if (a_pose.empty()) {
			return false;
		}
		const auto pose = LowerOf(a_pose);
		return std::ranges::any_of(List(a_key, 1), [&](const std::string& a) { return LowerOf(a) == pose; });
	}

	bool IsGSPose(std::string_view a_pose)
	{
		return a_pose.size() >= 2 && (a_pose[0] == 'G' || a_pose[0] == 'g') && (a_pose[1] == 'S' || a_pose[1] == 's') &&
		       std::all_of(a_pose.begin() + 2, a_pose.end(), [](char c) { return c >= '0' && c <= '9'; });
	}

	std::vector<std::string> Playable(const std::vector<std::string>& a_list)
	{
		if (Devices::HasGSPoses()) {
			return a_list;
		}
		std::vector<std::string> out;
		std::ranges::copy_if(a_list, std::back_inserter(out), [](const std::string& a) { return !IsGSPose(a); });
		return out;
	}

	std::string PoseFromList(std::string_view a_key, int a_personalityIndex, std::string_view a_default)
	{
		// GSPoses first (owner, 18.12: "high quality, always the priority"): with the pack loaded a list that has GS
		// entries chooses among them only; without it they are left out - DoM played them anyway and nothing moved
		// (19 lists, FemaleSubmissive 21 of 22 GS). The personality index then spreads over the narrowed list.
		const auto& all = List(a_key, 1);
		const bool  gs = Devices::HasGSPoses();
		std::vector<std::string> list;
		std::ranges::copy_if(all, std::back_inserter(list), [gs](const std::string& a) { return IsGSPose(a) == gs; });
		if (gs && list.empty()) {
			list = all;  // no GS entry in this list: as DoM has it (without the pack, a GS-only list gives the default)
		}
		if (list.empty()) {
			return std::string(a_default);
		}
		if (list.size() == 1) {
			return list.front();
		}
		const int nmax = static_cast<int>(list.size());
		int       index;
		if (a_personalityIndex < 0 || Settings::Bool("AlwaysRandomizeAnimations")) {
			index = RandomInt(0, nmax - 1);
		} else {
			// DoM bug, fixed: the index (0..28, 29 personalities) was scaled by nmax/20, so every personality above 19
			// got the last pose of the list
			index = static_cast<int>(static_cast<float>(nmax) / 29.0f * static_cast<float>(a_personalityIndex));
			index = std::clamp(index, 0, nmax - 1);
		}
		const auto& pose = list[static_cast<std::size_t>(index)];
		if (pose == "GS") {  // GetRandomGSPose 1207
			int ipose = RandomInt(1, 489);
			if (ipose == 441) {
				ipose = RandomInt(1, 440);
			}
			if (ipose == 420) {
				ipose = RandomInt(1, 419);
			}
			return "GS" + std::to_string(ipose);
		}
		return pose;
	}

	bool Busy(RE::Actor* a_actor)
	{
		if (!a_actor) {
			return false;
		}
		const auto handle = a_actor->GetHandle();
		return std::ranges::any_of(g_running, [&](const Running& r) { return r.slave == handle || r.partner == handle; });
	}

	bool ModestyCovers(RE::Actor* a_actor)
	{
		// Our own modesty set (OAR ChainsOfDominion_Modesty: women - Dynamic Modesty's clips carried over with the
		// author's permission, tools/port_modesty.py; men - vanilla male locomotion with the upper body in DoM's male
		// cover pose, tools/male_modesty.py, subfolder naked_male) or Dynamic Feminine Female Modesty itself (women
		// only): none has a plugin, the OAR folder in Data (through MO2's virtual file system) is the test
		struct Installed
		{
			bool women;
			bool men;
		};
		static const Installed installed = [] {
			const auto oar = std::filesystem::current_path() / L"Data" / L"meshes" / L"actors" / L"character" / L"animations" / L"OpenAnimationReplacer";
			std::error_code ec;
			const bool      ours = std::filesystem::exists(oar / L"ChainsOfDominion_Modesty" / L"config.json", ec);
			const bool      oursMale = std::filesystem::exists(oar / L"ChainsOfDominion_Modesty" / L"naked_male" / L"config.json", ec);
			const bool      theirs = std::filesystem::exists(oar / L"KP_nudeNPC" / L"config.json", ec);
			logger::info("animator: modesty animations - ours {} (men {}), Dynamic Feminine Female Modesty {}: DoM's still cover pose is not played on {}",
				ours ? "found" : "MISSING", oursMale ? "found" : "MISSING", theirs ? "found" : "not found",
				ours || theirs ? (oursMale ? "naked slaves of either sex" : "naked female slaves") : (oursMale ? "naked male slaves" : "anyone"));
			return Installed{ ours || theirs, oursMale };
		}();
		const auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
		if (!base || a_actor->IsPlayerRef()) {
			return false;
		}
		// a still full-body cover idle slides a slave who moves (legs frozen): where an OAR set covers his or her sex
		// in every move, the default state is sent instead and the set plays
		return base->GetSex() == RE::SEX::kFemale ? installed.women : installed.men;
	}

	int SceneCount(std::string_view a_key)
	{
		const auto* e = EntryOf(a_key);
		return e ? static_cast<int>(std::max(e->anims1.size(), e->anims2.size())) : 0;
	}

	// Play / PlayScenes: a_order empty = the first a_scenes scenes (-1 = all), else these scene indices in turn
	// a_cues: taken into the running scene once it starts; what is left in it when the scene does not start is the
	// caller's (PlayScenes runs it at once)
	static bool StartScene(RE::Actor* a_slave, RE::Actor* a_partner, std::string_view a_key, bool a_bounded, int a_scenes, std::vector<int> a_order,
		float a_maxSeconds, std::vector<Cue>& a_cues)
	{
		const auto* e = EntryOf(a_key);
		if (!a_slave || !e || e->actors < 1 || (e->anims1.empty() && e->anims2.empty())) {
			if (!a_key.empty()) {
				logger::info("animator: no animation '{}'", a_key);
			}
			return false;
		}
		if (!Settings::Bool("DualAnimToggle") || !a_slave->Is3DLoaded() || Busy(a_slave) || Busy(a_partner)) {
			return false;
		}
		// one owner (18.12): never a CoD scene on an actor Acheron holds in its defeat
		if (Knockout::IsDefeated(a_slave) || (a_partner && Knockout::IsDefeated(a_partner))) {
			logger::info("animator: scene {} on {:08X} not played - an actor is in Acheron's defeat", a_key, a_slave->GetFormID());
			return false;
		}
		Running run;
		run.slave = a_slave->GetHandle();
		run.entry = e;
		run.key = std::string(a_key);
		// CheckJSONActors A 7276-7290: a restrained slave (is_restrained: tied, DOMActionTied) animates only for a bound
		// variant; an actor in a SexLab / OStim scene never. Cuffs, an armbinder or a yoke do not hold her: the callers
		// pick the bound variant for bound arms when the key has one (is_bounded, A 17047 / 17107), else the normal scene
		// plays, as in DoM (R4, 19.12: the 18.12 "bound arms = held" rule dropped every paired scene on a cuffed slave)
		const bool held = Registry::In(a_slave, "DOMActionTied");
		// DoM bug, fixed: a bound variant animated a slave held in furniture too, which pulled her off the cross or out of
		// the pillory; a slave fixed in place never takes part in a paired scene
		const bool fixed = FixedInPlace(a_slave);
		// StartJSONAnimation A 7323 canAnimateGlobal + CheckJSONActors' SexLab test: the shared scene-busy test (the
		// SexLab / OStim half was missing at first: only DoM's own DOMAnimatingFaction was read)
		run.doSlave = !e->anims1.empty() && (!held || a_bounded) && !fixed && !ActorAlias::SceneBusy(a_slave) && Animations::Allowed(a_slave, a_key);
		if (a_partner && a_partner->Is3DLoaded() && !e->anims2.empty()) {
			const bool player = a_partner->IsPlayerRef();
			run.doPartner = (!player || Settings::Bool("doPlayerAnim")) && !Registry::In(a_partner, "DOMActionTied") && !ActorAlias::SceneBusy(a_partner) &&
			                Animations::Allowed(a_partner, a_key);
			run.partner = a_partner->GetHandle();
		}
		if (!run.doSlave && !run.doPartner) {
			return false;
		}
		// DoM bug, fixed (CheckJSONActors 7276): when the slave could not take part, the partner still played its half -
		// the player kissed the air in front of a slave hanging on a cross (owner, 04.12). The two halves are one paired
		// animation: without the slave nobody plays it (the act itself and what it does to her mind still happen)
		if (!run.doSlave && run.doPartner && !e->anims1.empty()) {
			logger::info("animator: scene {} on {:08X} not played - she cannot take part ({}), and half a paired scene is never played", a_key,
				a_slave->GetFormID(), fixed ? "held in place" : held && !a_bounded ? "tied, no bound variant" : "already animating");
			return false;
		}
		run.anchor = a_slave->GetPosition();
		run.heading = a_slave->GetAngleZ();
		const int scenes = static_cast<int>(std::max(e->anims1.size(), e->anims2.size()));
		const bool ordered = !a_order.empty();
		std::erase_if(a_order, [scenes](int a_index) { return a_index < 0 || a_index >= scenes; });  // PlayJSONAnimation past the end does nothing
		if (ordered && a_order.empty()) {
			return false;
		}
		if (ordered) {
			run.order = std::move(a_order);
			run.last = static_cast<int>(run.order.size()) - 1;
		} else {
			run.last = a_scenes < 0 ? scenes - 1 : std::min(scenes, a_scenes) - 1;
		}
		run.scene = 0;
		if (a_maxSeconds > 0.0f) {
			float total = 0.0f;
			for (int k = 0; k <= run.last; ++k) {
				total += SceneSeconds(*e, run.order.empty() ? k : run.order[static_cast<std::size_t>(k)]);
			}
			if (total > a_maxSeconds) {
				run.scale = a_maxSeconds / total;
			}
		}
		// DoM's CalmActor (sheathe + 1 s) before the scene: played over a drawn weapon, the scene left the player "drawn"
		// but unable to swing (18.12). The weapon goes away now; the first scene starts once it is away (1.5 s at most)
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (((run.doSlave && a_slave->IsPlayerRef()) || (run.doPartner && a_partner->IsPlayerRef())) && Util::WeaponOut(player)) {
			player->DrawWeaponMagicHands(false);
			run.sheathing = true;
			run.sheatheUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
			logger::info("animator: scene {} - the player's weapon is out, put away first", a_key);
		}
		// StartDualAnim 800: calm, locked, the default state first
		if (run.doSlave) {
			run.slaveWasBlocked = Blocked(a_slave);
			Forms::StopCombatAlarm(a_slave);
			Lock(a_slave, true);
			Event(a_slave, "IdleForceDefaultState");
		}
		if (run.doPartner) {
			run.partnerWasBlocked = Blocked(a_partner);
			if (a_partner->IsPlayerRef()) {
				if (auto* camera = RE::PlayerCamera::GetSingleton(); camera && camera->IsInFirstPerson()) {
					camera->ForceThirdPerson();  // CheckThirdPersonCamera
				}
			} else {
				Forms::StopCombatAlarm(a_partner);
			}
			Lock(a_partner, true);
			if (!(run.sheathing && a_partner->IsPlayerRef())) {  // sent once the weapon is away (Tick)
				Event(a_partner, "IdleForceDefaultState");
			}
		}
		// LockActor 735 / LockActors 766: rank 1 = "in a DoM animation" - 64 INFOs pick their lines on it (the port only
		// blocked movement, so those lines never came, 16.12). A rank already there (2: a sex scene) is left alone.
		if (run.doSlave && !Registry::In(a_slave, "DOMAnimatingFaction")) {
			Registry::SetRank(a_slave, "DOMAnimatingFaction", 1);
			run.slaveMarked = true;
		}
		if (run.doPartner && !Registry::In(a_partner, "DOMAnimatingFaction")) {
			Registry::SetRank(a_partner, "DOMAnimatingFaction", 1);
			run.partnerMarked = true;
		}
		// StartDualAnim 800 / LockActors 760, lost in the port until 03.12: with both capsules on one spot the physics
		// pushed the actors apart and the captor choked the victim from a distance (owner, Breezehome test). DoM turns
		// the partner's collision off and hands the player to the AI while it animates.
		if (run.doSlave && run.doPartner) {
			run.slaveGhost = Ghost(a_slave, true);
			run.partnerGhost = Ghost(a_partner, true);
			Pin(a_slave, true);
			Pin(a_partner, true);
			run.pinnedSlave = a_slave->GetFormID();
			run.pinnedPartner = a_partner->GetFormID();
			// StartDualAnim -> ScaleActorToOther 551 (doRescale, on by default): a paired animation is made for two
			// actors of one size, so the slave takes the partner's height for the scene. Ported 04.12 - until then it
			// was skipped and a shorter or taller slave missed the partner's hands. DoM bug, fixed: it set the scale to
			// partner / slave scale, which ignored the NPC and race heights
			// Since 04.12 the heights (and the heels, which DoM never matched) are matched without rescaling when the
			// touching-point table is there (Align.h); the rescale stays for a build without it
			const float mine = DrawnHeight(a_slave);
			const float theirs = DrawnHeight(a_partner);
			if (!Align::Ready() && Settings::Bool("RescaleAnimToggle") && mine > 0.01f && theirs > 0.01f && std::fabs(mine - theirs) > 0.005f) {
				run.slaveScale = static_cast<float>(a_slave->GetReferenceRuntimeData().refScale) / 100.0f;
				run.rescaled = true;
				a_slave->SetScale(run.slaveScale * theirs / mine);
				logger::info("animator: {:08X} scaled to the partner's height for the scene ({:.3f} -> {:.3f})", a_slave->GetFormID(), mine, theirs);
			}
		}
		if ((run.doSlave && a_slave->IsPlayerRef()) || (run.doPartner && a_partner->IsPlayerRef())) {
			RE::PlayerCharacter::GetSingleton()->SetAIDriven(true);
			run.playerAIDriven = true;
		}
		run.cues = std::move(a_cues);
		a_cues.clear();
		std::ranges::stable_sort(run.cues, {}, &Cue::at);
		if (!run.sheathing && !Step(run)) {
			End(run);  // runs the cues
			return false;
		}
		logger::info("animator: scene {} started on {:08X} ({} scene(s){}, slave {}, partner {})", run.key, a_slave->GetFormID(), run.last + 1,
			run.scale < 1.0f ? std::format(", shortened to {:.1f} s", a_maxSeconds) : std::string(), run.doSlave ? "animated" : "still",
			run.doPartner ? "animated" : "none");
		g_running.push_back(std::move(run));
		return true;
	}

	bool Play(RE::Actor* a_slave, RE::Actor* a_partner, std::string_view a_key, bool a_bounded, int a_scenes)
	{
		std::vector<Cue> none;
		return StartScene(a_slave, a_partner, a_key, a_bounded, a_scenes, {}, 0.0f, none);
	}

	bool PlayScenes(RE::Actor* a_slave, RE::Actor* a_partner, std::string_view a_key, bool a_bounded, std::vector<int> a_order, float a_maxSeconds,
		std::vector<Cue> a_cues)
	{
		const bool started = !a_order.empty() && StartScene(a_slave, a_partner, a_key, a_bounded, -1, std::move(a_order), a_maxSeconds, a_cues);
		// nothing plays: DoM's PlayJSONAnimation calls return at once and its script goes on - the lines are said now
		std::ranges::stable_sort(a_cues, {}, &Cue::at);
		for (auto& cue : a_cues) {
			if (cue.run) {
				cue.run();
			}
		}
		return started;
	}
	void Tick()
	{
		if (g_running.empty()) {
			return;
		}
		const auto now = std::chrono::steady_clock::now();
		for (auto it = g_running.begin(); it != g_running.end();) {
			// a SexLab / OStim scene took one of the actors: the CoD scene ends quietly at once (unlocked, no snapping, End
			// sends no reset event to an actor in such a scene)
			{
				auto slave = it->slave.get();
				auto partner = it->partner.get();
				const bool taken = (it->doSlave && Animations::InScene(slave.get())) || (it->doPartner && Animations::InScene(partner.get()));
				if (taken) {
					logger::info("animator: scene {} ended early - a SexLab/OStim scene took {}", it->key,
						it->doSlave && Animations::InScene(slave.get()) ? "the slave" : "the partner");
					End(*it);
					it = g_running.erase(it);
					continue;
				}
			}
			// the player's weapon is being put away: the first scene starts when it is away, or after 1.5 s
			if (it->sheathing) {
				if (Util::WeaponOut(RE::PlayerCharacter::GetSingleton()) && now < it->sheatheUntil) {
					++it;
					continue;
				}
				it->sheathing = false;
				Event(RE::PlayerCharacter::GetSingleton(), "IdleForceDefaultState");
				if (!Step(*it)) {
					End(*it);
					it = g_running.erase(it);
				} else {
					++it;
				}
				continue;
			}
			// a paired scene holds both actors on the slave's spot every tick (100 ms): the animations are made for one
			// shared root, so the captor must stand exactly where the slave stands
			if (it->doSlave && it->doPartner && it->prev >= 0) {
				const auto& e = *it->entry;
				auto        slave = it->slave.get();
				auto        partner = it->partner.get();
				if (now - it->start >= std::chrono::milliseconds(300)) {  // the first placement is a queued Papyrus call
					for (auto* a : { slave.get(), partner.get() }) {
						if (a) {
							it->drift = std::max(it->drift, a->GetPosition().GetDistance(it->anchor));
						}
					}
				}
				Snap(slave.get(), it->anchor, it->heading + AngleAt(e.angles1, it->prev), false);
				Snap(partner.get(), it->anchor, it->heading + AngleAt(e.angles2, it->prev), false);
			}
			if (now < it->next) {
				++it;
				continue;
			}
			bool done = it->scene >= it->last;
			if (!done) {
				++it->scene;
				done = !Step(*it);
			}
			if (done) {
				End(*it);
				it = g_running.erase(it);
			} else {
				++it;
			}
		}
	}

	void OnGame()
	{
		Align::Reset();
		for (auto& run : g_running) {
			run.cues.clear();  // the lines of a scene of the game left behind are not said in this one
			End(run);
		}
		g_running.clear();
		{
			std::unique_lock lock(g_pinLock);  // no scene of this module outlives a load
			g_pinned.clear();
		}
	}
}
