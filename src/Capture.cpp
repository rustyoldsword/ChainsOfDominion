#include "Capture.h"

#include "ActorAlias.h"
#include "Animator.h"
#include "Captivity.h"
#include "CoreKeys.h"
#include "CoreLib.h"
#include "Forms.h"
#include "Sex.h"
#include "Input.h"
#include "Knockout.h"
#include "MindState.h"
#include "Personality.h"
#include "Registry.h"
#include "Settings.h"
#include "Shim.h"
#include "Struggle.h"
#include "Util.h"
#include "Vm.h"
#include "legacy/Pump.h"
#include "legacy/SceneGuard.h"
#include "legacy/TargetLock.h"

namespace CoD::Capture
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		struct Attempt
		{
			RE::FormID        target{ 0 };
			How               how{ How::ByForce };
			Clock::time_point key;
			float             struggle{ -1.0f }, bound{ -1.0f }, committed{ -1.0f };  // seconds after the key
		};

		std::mutex             g_lock;
		std::optional<Attempt> g_attempt;
		std::atomic_bool       g_controlsHeld{ false };
		std::atomic_bool       g_asking{ false };  // the "asleep - enslave now?" question is open (reset on load: its answer never comes)

		float Since(const Attempt& a_attempt)
		{
			return std::chrono::duration<float>(Clock::now() - a_attempt.key).count();
		}

		void Notify(const std::string& a_text)
		{
			CoD::Notify(a_text);
		}

		void HoldControls(bool a_hold)
		{
			if (g_controlsHeld.exchange(a_hold) == a_hold) {
				return;
			}
			if (auto* map = RE::ControlMap::GetSingleton()) {
				map->ToggleControls(RE::ControlMap::UEFlag::kMovement, !a_hold, false);
			}
		}

		// Papyrus GetRelationshipRank: 4 lover .. 0 acquaintance .. -4 archnemesis
		int RelationshipRank(RE::Actor* a_a, RE::Actor* a_b)
		{
			auto* a = a_a ? a_a->GetActorBase() : nullptr;
			auto* b = a_b ? a_b->GetActorBase() : nullptr;
			auto* rel = a && b ? RE::BGSRelationship::GetRelationship(a, b) : nullptr;
			return rel ? 4 - static_cast<int>(rel->level.get()) : 0;
		}

		bool IsDown(RE::Actor* a_actor)
		{
			const auto* state = a_actor->AsActorState();
			if (!state) {
				return false;
			}
			if (state->IsUnconscious()) {
				return true;
			}
			if (auto* av = a_actor->AsActorValueOwner(); av && av->GetActorValue(RE::ActorValue::kParalysis) != 0.0f) {
				return true;
			}
			// Acheron "defeated" (its keyword: the bleedout life state is never set, 18.12) and Knockout Extensions' bleedout
			// that does not recover
			return Knockout::IsDefeated(a_actor) || (state->GetLifeState() == RE::ACTOR_LIFE_STATE::kBleedout &&
			                                         a_actor->GetActorRuntimeData().boolFlags.all(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery));
		}

		bool Detects(RE::Actor* a_observer, RE::Actor* a_who)
		{
			return a_observer->RequestDetectionLevel(a_who) > 0;  // what Papyrus a_who.IsDetectedBy(a_observer) asks
		}

		bool Behind(RE::Actor* a_target, RE::Actor* a_player)
		{
			// DoM: beyond 110 degrees from where the target faces is outside its far peripheral vision
			const auto  to = a_player->GetPosition() - a_target->GetPosition();
			const float heading = std::atan2(to.x, to.y);
			float       diff = heading - a_target->GetAngleZ();
			while (diff > RE::NI_PI) {
				diff -= RE::NI_TWO_PI;
			}
			while (diff < -RE::NI_PI) {
				diff += RE::NI_TWO_PI;
			}
			return std::abs(diff) * 180.0f / RE::NI_PI > 110.0f;
		}

		float HealthShare(RE::Actor* a_actor)
		{
			auto* av = a_actor->AsActorValueOwner();
			const float max = a_actor->GetActorValueMax(RE::ActorValue::kHealth);
			return av && max > 0.0f ? std::clamp(av->GetActorValue(RE::ActorValue::kHealth) / max, 0.0f, 1.0f) : 1.0f;
		}

		// DoM's isUnaware / isOverwhelmed, in the order of the original; isOverwhelmed reads the target's personality
		// (CoD::Personality generates it on first contact).
		std::function<RE::Actor*(RE::Actor*)>                     g_witnessCheck;
		std::function<void(RE::Actor*, bool, std::string_view)>   g_outcomeListener;
		std::unordered_map<RE::FormID, std::pair<float, Clock::time_point>> g_rolls;

		// isOverwhelmed's RandomInt(34, 100), kept per target like the Predator roll
		std::unordered_map<RE::FormID, std::pair<int, Clock::time_point>> g_overwhelmRolls;

		int KeptOverwhelmRoll(RE::FormID a_target)
		{
			const auto now = Clock::now();
			if (const auto it = g_overwhelmRolls.find(a_target); it != g_overwhelmRolls.end() && now - it->second.second < std::chrono::seconds(60)) {
				return it->second.first;
			}
			const int roll = 34 + std::rand() % 67;
			g_overwhelmRolls[a_target] = { roll, now };
			return roll;
		}

		// DOM_Keys.isOverwhelmed (10385) for one roll x = 34..100, after the relationship >= 4 test (Trusting).
		// a_why gets DoM's notification text.
		bool OverwhelmedAt(int x, const std::array<float, 12>& T, int a_rank, bool a_combat, std::string_view a_name, std::string* a_why)
		{
			const auto say = [&](const char* a_text) {
				if (a_why) {
					*a_why = std::string(a_name) + a_text;
				}
			};
			if (a_rank > 1 && static_cast<float>(x) < T[0]) {  // Honesty
				say(" should not have trusted your friendship");
				return true;
			}
			if (a_combat) {
				x -= 34;
			}
			if (static_cast<float>(x) < T[6]) {
				say(" is too wilful to let you have it your way");
				return false;
			}
			if (static_cast<float>(x) < T[7]) {
				say(" is too tough to let you have it your way");
				return false;
			}
			x += 34;
			if (static_cast<float>(x) < T[11]) {
				say(" is too smart to let you have it your way");
				return false;
			}
			if (static_cast<float>(x) < T[9]) {
				say(" is not going to let you have it your way");
				return false;
			}
			if (a_why) {
				*a_why = "You grab an unwary " + std::string(a_name);
			}
			return true;
		}

		// share of the 67 possible rolls that overwhelm (what the predator's eye shows)
		float OverwhelmChance(const std::array<float, 12>& T, int a_rank, bool a_combat)
		{
			int wins = 0;
			for (int x = 34; x <= 100; ++x) {
				wins += OverwhelmedAt(x, T, a_rank, a_combat, {}, nullptr) ? 1 : 0;
			}
			return static_cast<float>(wins) / 67.0f;
		}

		float KeptRoll(RE::FormID a_target)  // 0..100
		{
			const auto now = Clock::now();
			if (const auto it = g_rolls.find(a_target); it != g_rolls.end() && now - it->second.second < std::chrono::seconds(60)) {
				return it->second.first;
			}
			const float roll = static_cast<float>(std::rand() % 10000) / 100.0f;
			g_rolls[a_target] = { roll, now };
			return roll;
		}

		std::optional<How> Classify(RE::Actor* a_target, std::string& a_why)
		{
			auto*       player = RE::PlayerCharacter::GetSingleton();
			const auto* state = a_target->AsActorState();
			if (IsDown(a_target)) {
				return How::Unconscious;
			}
			if (state && state->GetSitSleepState() == RE::SIT_SLEEP_STATE::kIsSleeping) {
				return How::Asleep;
			}
			if (!Settings::Bool("AlarmToggleAbduction")) {
				return Behind(a_target, player) ? How::FromBehind : How::ByForce;  // DoM: alarm off = always unaware
			}
			if (RelationshipRank(a_target, player) >= 4) {
				return How::Trusting;
			}
			if (state && state->IsBleedingOut()) {
				return How::Wounded;
			}
			if (!Detects(a_target, player)) {
				return How::FromBehind;
			}
			// aware of the player: weak enough to be taken by force?
			const float opening = static_cast<float>(Settings::Num("CaptureOpeningHealth"));
			if (opening > 0.0f && HealthShare(a_target) <= opening) {
				return How::ByForce;
			}
			// DoM's Predator skill roll (the player's skill is a rank on the player). The roll is kept per target for
			// a minute: pressing the key again does not reroll, walking away and coming back later does.
			const int predator = std::max(0, Registry::Rank(player, "DOMSkillPredator"));
			if (KeptRoll(a_target->GetFormID()) < static_cast<float>(predator)) {
				return How::ByForce;
			}
			// isOverwhelmed: the target's personality (generated now if it has none yet, as DoM does here)
			const auto traits = Personality::Ensure(a_target);
			std::string line;
			const bool  overwhelmed = OverwhelmedAt(KeptOverwhelmRoll(a_target->GetFormID()), traits, RelationshipRank(a_target, player), a_target->IsInCombat(),
				 a_target->GetDisplayFullName(), &line);
			if (overwhelmed) {
				Notify(line);
				return How::ByForce;
			}
			a_why = line.empty() ? std::string(a_target->GetDisplayFullName()) + " sees you coming" : line;
			return std::nullopt;
		}

		void Outcome(bool a_done, const char* a_what)
		{
			Attempt attempt;
			{
				std::scoped_lock lock(g_lock);
				if (!g_attempt) {
					return;
				}
				attempt = *g_attempt;
				g_attempt.reset();
			}
			HoldControls(false);
			SceneGuard::Set(false, "capture attempt ended");
			DOMFW::TargetLock::Release(a_what);
			auto* target = RE::TESForm::LookupByID<RE::Actor>(attempt.target);
			logger::info("capture: {} {:08X} {} '{}' ({}) in {:.2f} s: struggle +{:.2f}, bound +{:.2f}, committed +{:.2f}", target ? target->GetDisplayFullName() : "?",
				attempt.target, a_done ? "done" : "failed", a_what, Name(attempt.how), Since(attempt), attempt.struggle, attempt.bound, attempt.committed);
			if (g_outcomeListener) {
				g_outcomeListener(target, a_done, a_what);
			}
		}

		void Alarm(RE::Actor* a_target)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (!a_target || !player) {
				return;
			}
			// DoM: the target's crime faction is told of an assault, the target looks at the player and attacks
			RE::Actor* victim = player;
			Vm::CallNative(a_target, "SendAssaultAlarm", Vm::Callback{});
			Vm::CallNative(a_target, "StartCombat", Vm::Callback{}, std::move(victim));
		}

		// K 10743: the second witness pass ("Witness alarm at end"), on the victim as she stands at the end of the attempt.
		// A victim DoM took had already lost her crime faction then (A 9411 SetCrimeFaction(None), run by AfterAssign inside
		// DOM02.Capture), so its search found nobody (K 10282): the pass only ever sounded for a victim not taken - knocked
		// out because of a witness (K 10741), or refused for want of a slot. A captive is skipped here the same way (her
		// SetCrimeFaction(None) is a queued Papyrus call and may not have run yet).
		void WitnessesAtEnd(RE::Actor* a_target)
		{
			if (a_target && !Registry::IsCaptive(a_target)) {
				CoreKeys::WitnessRescue(a_target, Settings::Bool("AlarmToggleWitness2"));
			}
		}

		void Finish(RE::FormID a_target)
		{
			auto* target = RE::TESForm::LookupByID<RE::Actor>(a_target);
			How   how = How::ByForce;
			{
				std::scoped_lock lock(g_lock);
				if (!g_attempt || g_attempt->target != a_target) {
					return;
				}
				how = g_attempt->how;
				g_attempt->bound = Since(*g_attempt);
			}
			if (!target || Forms::IsDeadState(target)) {
				Outcome(false, "the victim died");
				return;
			}
			// SM 308 / SM 412: taken meanwhile by another capture (the abduction spell or a bleed-out effect during the
			// capture scene, through DOM_SlaveManager.Capture) - not bound a second time, no second slot (audit 17)
			if (Registry::IsCaptive(target)) {
				Outcome(false, "already a captive");
				return;
			}
			const auto woken = Captivity::Bind(target);
			if (const auto* state = target->AsActorState()) {
				// K 10977-10978 (SendCaptureAnimationEvent, every capture): the victim is conscious again. Knockout Extensions
				// and Acheron hand theirs back themselves (Bind -> Knockout::Wake answers 1 / -1); 0 = unconscious the vanilla
				// way (DoM's stun spell, K 10514 AnimKnockout of a witnessed attempt, the knockout panel without Knockout
				// Extensions) - left so, the new slave counted as passed out and refused every order (audit 1)
				if (woken == 0 && state->IsUnconscious()) {
					Vm::CallNative(target, "SetUnconscious", Vm::Callback{}, false);
					logger::info("capture: {:08X} was unconscious (vanilla) - SetUnconscious(false) (K 10978)", a_target);
				}
				// Deviation: a bleed-out with no recovery (a defeat mod's flag, IsDown) is taken here as one lying down. DoM
				// took a bleeding-out victim as "wounded" (K 10436) and left her bleed-out as it was: a vanilla one, which
				// ends by itself. The flag belongs to the mod that put her down (DoM's own LockActor / UnlockActor once set
				// and cleared it, SM 269 / 292, commented out in 8.5.6f); left on, the new slave lay in bleed-out for good.
				// Cleared, she is the victim DoM took: her bleed-out ends by itself.
				if (state->IsBleedingOut() && target->GetActorRuntimeData().boolFlags.all(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery)) {
					Vm::CallNative(target, "SetNoBleedoutRecovery", Vm::Callback{}, false);
					logger::info("capture: {:08X} was in a bleed-out without recovery - recovery allowed again", a_target);
				}
			}
			const bool ok = Captivity::Enslave(target, how);
			{
				std::scoped_lock lock(g_lock);
				if (g_attempt) {
					g_attempt->committed = Since(*g_attempt);
				}
			}
			if (ok) {
				if (auto* mind = Mind::Find(target)) {
					mind->TrainFear(20.0f);  // K 10737: fear boost for abduction
				}
			}
			Outcome(ok, ok ? "captured" : "could not be enslaved");
			WitnessesAtEnd(target);  // K 10743
		}

		void OnKey(bool a_modifier)
		{
			// K 743-746: the abduction and favor keys (with or without the modifier) do nothing while the player is in a
			// SexLab (or OStim) scene of her own
			if (Sex::IsAnimating(RE::PlayerCharacter::GetSingleton())) {
				return;
			}
			auto* pick = RE::CrosshairPickData::GetSingleton();
			auto  ref = pick ? pick->GetActiveTarget().get() : nullptr;
			auto* target = ref ? ref->As<RE::Actor>() : nullptr;
			if (a_modifier) {  // DoM's abduction key with the modifier: DOMDoFavor (as the favor key without it)
				CoreKeys::Favor(target);
				return;
			}
			if (target) {
				Try(target);
			}
		}
	}

	const char* Name(How a_how)
	{
		static constexpr const char* names[] = { "unconscious", "asleep", "from behind", "trusting", "wounded", "by force" };
		const auto                   i = static_cast<std::size_t>(a_how);
		return i < std::size(names) ? names[i] : "?";
	}

	void Define()
	{
		const char* page = "Chains of Dominion";
		const char* sec = "Capture";
		Settings::Define("CaptureOpeningHealth", page, sec, "Take by force below this share of health",
			"A conscious NPC that sees you can only be taken when this weak (the struggle decides). 0 = never by force.", "float", 0.2, 0.0, 1.0, 0.05);
		Settings::Define("CaptureEssential", page, sec, "Allow essential and quest NPCs",
			"Capturing a quest NPC can break its quest. A warning is shown either way.", "bool", 1);
		Settings::Define("CaptureHoldSeconds", page, sec, "Longest time your movement is held", "Safety release of the player's controls.", "float", 6.0, 1.0,
			30.0, 0.5);
		Input::Bind("abductionkey", OnKey);
		Shim::Quiet("DOM_Keys", "OnKeyDown");  // hot keys are read natively (Input.cpp); nothing registers Papyrus keys
	}

	void Install() {}

	void OnGame()
	{
		{
			std::scoped_lock lock(g_lock);
			g_attempt.reset();
		}
		// a load in the middle of a capture: the attempt is gone, so its safety release never comes - give the player's
		// movement back here (it only forgot that it held it, 16.12)
		if (g_controlsHeld.exchange(false)) {
			if (auto* map = RE::ControlMap::GetSingleton()) {
				map->ToggleControls(RE::ControlMap::UEFlag::kMovement, true, false);
			}
		}
		// R8: the attempt's other holds end with it. TDM's lock lives in TDM, not in the save: an attempt cut off by the
		// load would leave it switched off (its 120 s cap is a delayed step of the old game, which no longer runs).
		// The scene, the struggle and the delayed steps of the attempt (AnimateThenFinish, Knockout::Choose) are dropped
		// by Animator::OnGame, Struggle::OnGame and the session check of DOMFW::RunEvery.
		DOMFW::TargetLock::Release("game loaded");
		g_asking = false;  // a question of the old game is never answered (Hud.cpp drops its answer)
	}

	bool InProgress()
	{
		std::scoped_lock lock(g_lock);
		return g_attempt.has_value();
	}

	std::string Refusal(RE::Actor* a_target, bool a_fromDefeatMenu)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!a_target || !player || a_target->IsPlayerRef()) {
			return "no target";
		}
		if (Forms::IsDeadState(a_target)) {
			return "You need the Dead Soul Necromantic abduction spell to enslave dead actors";
		}
		if (a_target->IsChild()) {
			return "Children can not be abducted";
		}
		if (Registry::IsCaptive(a_target) || Registry::In(a_target, "DOMActorFaction")) {
			return "Can not abduct a slave or slaver";
		}
		// owner 18.12: an actor Acheron has defeated is Acheron's until it is handed over through the Hunter's Pride menu
		// (Enslave there rescues it first); the key took it as a slave that stayed in Acheron's defeat
		if (!a_fromDefeatMenu && Knockout::IsDefeated(a_target)) {
			return std::string(a_target->GetDisplayFullName()) + " is defeated - choose Enslave in the Hunter's Pride menu";
		}
		if (Forms::InFaction(a_target, Forms::Get<RE::TESFaction>("PlayerFollowerFaction")) ||
			Forms::FactionRank(a_target, Forms::Get<RE::TESFaction>("CurrentFollowerFaction")).value_or(-2) >= 0 || a_target->IsPlayerTeammate()) {
			return "Can not abduct a follower";
		}
		if (Registry::In(a_target, "DOMActorExcludedFaction")) {
			return "Actor is in excluded faction";
		}
		if (Registry::In(a_target, "DOMActorInTransfer")) {
			return "Can not abduct a slave or slaver being transfered";
		}
		// SM 335-338 (DOM_SlaveManager.Capture): Home Sweet Home's house slave is not taken. Deviation: DoM returned
		// None silently there, after the capture scene; the refusal is told before it, with K 10578's words.
		if (CoreLib::IsHshHouseSlave(a_target)) {
			return "Can not abduct a slave or slaver";
		}
		const auto has = [&](const char* a_keyword) {
			auto* keyword = Forms::Get<RE::BGSKeyword>(a_keyword);
			return keyword && a_target->HasKeyword(keyword);
		};
		const bool npc = has("ActorTypeNPC"), animal = has("ActorTypeAnimal"), creature = has("ActorTypeCreature"), undead = has("ActorTypeUndead");
		if (Settings::Bool("ForbidAnimalCapture") && animal) {
			return "Animal capture is turned off";
		}
		if (Settings::Bool("ForbidCreatureCapture") && creature) {
			return "Creature capture is turned off";
		}
		if (Settings::Bool("ForbidUndeadCapture") && undead) {
			return "Undead capture is turned off";
		}
		if (!(npc || animal || creature || undead)) {
			return "This can not be abducted";
		}
		if (a_target->IsOnMount()) {
			return "Can not abduct a rider";
		}
		if (InDialogue(a_target)) {
			return "Can not abduct at the moment, actor is busy";
		}
		if (auto* animating = RE::TESForm::LookupByEditorID<RE::TESFaction>("SexLabAnimatingFaction"); animating && Forms::InFaction(a_target, animating)) {
			return "Can not abduct at the moment, actor is busy";
		}
		if (!Settings::Bool("CaptureEssential") && (a_target->IsEssential() || a_target->IsProtected())) {
			return "Capturing essential NPCs is turned off";
		}
		return {};
	}

	namespace
	{
		// DOM_Keys.SendCaptureAnimationEvent 10948 -> DOM_Actor.Anim_Abduction{Back,Front,Floor} 7745-7789: the paired
		// capture scene of DoM (the victim plays animations1, the player animations2), scenes 1..last (PlayJSONAnimations(1));
		// without dual animations the paired idle. True = a scene runs (Animator::Busy tells when it is over).
		bool PlayCaptureScene(RE::Actor* a_victim, How a_how)
		{
			auto*       player = RE::PlayerCharacter::GetSingleton();
			const bool  back = a_how == How::FromBehind || a_how == How::Asleep;  // DoM: a sleeper is taken "from behind"
			const char* key = a_how == How::Unconscious ? "DOMCaptureFloor" : back ? "DOMPunishBackChoke" : "DOMCaptureStandingFront";
			std::vector<int> scenes;
			if (back) {
				// Not DoM's DOMCaptureStandingBack: its scenes 1..2 (Babo ChokeRape03) lay the victim on the floor (pelvis
				// 12 units up all through, worked out from the clips 02.12) - the owner wants a standing choke from behind.
				// Babo's choke hug (SLHH_ChokeHug, in DoM's behaviour file): both stand, the captor 18 units behind with an
				// arm round the neck; S01 the grab, S02 the hold - scenes 2 and 3 of DoM's DOMPunishBackChoke.
				scenes = { 2, 3 };
			} else {
				for (int i = 1; i < Animator::SceneCount(key); ++i) {
					scenes.push_back(i);
				}
			}
			// DoM's timers make it 4-8 s; the owner wants 3-4 s at most (02.12)
			if (Animator::PlayScenes(a_victim, player, key, true, scenes, 3.5f)) {
				return true;
			}
			if (auto* idle = Forms::PropAs<RE::TESIdleForm>("DOM_Keys", back ? "pa_DOMSleeper" : "pa_DOMOverwhelm")) {
				Vm::CallNative(a_victim, "PlayIdleWithTarget", Vm::Callback{}, idle, static_cast<RE::TESObjectREFR*>(player));
			}
			logger::info("capture: {:08X} no capture scene '{}' (dual animations off or nobody can animate) - paired idle", a_victim->GetFormID(), key);
			return false;
		}

		// Out of a chair, bed, bench or lean marker at once - the full exit SexLab P+ sends before a scene (ThreadAnimation
		// TryStartAnimations): combat, dialogue and casting stopped, the furniture let go, every exit and default-state event,
		// the package evaluated again. a_move also puts the actor onto its own spot (a plain move drops the furniture).
		void LeaveFurniture(RE::Actor* a_actor, bool a_move)
		{
			a_actor->StopCombat();
			a_actor->EndDialogue();
			a_actor->InterruptCast(false);
			a_actor->StopInteractingQuick(true);
			for (const char* event : { "IdleFurnitureExit", "AnimObjectUnequip", "IdleStop", "IdleForceDefaultState" }) {
				a_actor->NotifyAnimationGraph(RE::BSFixedString(event));
			}
			if (a_move) {
				a_actor->SetPosition(a_actor->GetPosition(), true);
			}
			a_actor->EvaluatePackage();
		}

		// Every capture without a struggle (DOMActorAbduction 10601): the victim gets up if it sits or sleeps, the capture
		// scene plays, and only then is it bound. Before, the key bound it in the same frame - no animation at all, a
		// sitting victim stayed on its chair (owner, 01.12). A sleeper is woken first: asleep, the new slave counts as
		// passed out and the mind refuses every behaviour - it stayed in bed with no behaviour (proved 28.11, Spirit of a
		// Warrior: "none -> fleeing refused (captured)").
		bool PlayerSheathed()
		{
			const auto* state = RE::PlayerCharacter::GetSingleton()->AsActorState();
			return !state || state->GetWeaponState() == RE::WEAPON_STATE::kSheathed;
		}

		void AnimateThenFinish(RE::FormID a_target, How a_how)
		{
			// DOM_Util.CalmActorFast on the captor (SheatheWeapon + 1 s if drawn) before the paired scene. The struggle puts
			// the weapon away on the conscious path; an Acheron victim has no struggle, and the scene played on a player
			// with her sword drawn left her "drawn" but unable to swing (bAnimationDriven stuck, 18.12)
			if (!PlayerSheathed()) {
				RE::PlayerCharacter::GetSingleton()->DrawWeaponMagicHands(false);
				logger::info("capture: weapon drawn - put away before the capture scene");
			}
			struct Stage
			{
				bool  scene{ false };   // getting up first, then the scene
				bool  played{ false };  // the paired scene runs (else a fixed wait for the paired idle)
				bool  forced{ false };  // the furniture exit was sent
				bool  moved{ false };   // and then the move onto its own spot
				float left{ 5.0f };
			};
			auto stage = std::make_shared<Stage>();
			if (auto* target = RE::TESForm::LookupByID<RE::Actor>(a_target)) {
				if (const auto* state = target->AsActorState(); state && state->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) {
					Util::StandUpActorFast(target);  // ExitBed / ExitChairFront (DOMInteractionPerk.DOMWakeUp)
				}
			}
			// R8: RunEvery drops this step once a save is loaded - no scene, no AI-driven player, no capture of the old game
			// (the scene itself is ended by Animator::OnGame, the attempt by OnGame here)
			DOMFW::RunEvery(std::chrono::milliseconds(250), [a_target, a_how, stage] {
				auto* target = RE::TESForm::LookupByID<RE::Actor>(a_target);
				if (!target || Forms::IsDeadState(target)) {
					Finish(a_target);  // reports the death
					return false;
				}
				stage->left -= 0.25f;
				if (!stage->scene) {
					const auto* state = target->AsActorState();
					const bool  up = state && state->GetSitSleepState() == RE::SIT_SLEEP_STATE::kNormal;
					// ExitChairFront / ExitBed are not taken by every furniture (02.12: Arcadia "still not up after 5 s",
					// the standing choke then played on a seated victim): after 2 s the furniture is left at once, as
					// Knockout Extensions does
					if (!up && !stage->forced && stage->left <= 4.0f) {
						stage->forced = true;
						logger::info("capture: {:08X} did not get up (sit/sleep state {}) - leaving the furniture at once", a_target,
							state ? static_cast<int>(std::to_underlying(state->GetSitSleepState())) : -1);
						LeaveFurniture(target, false);
					}
					// Arcadia at her counter (05.12) stayed leaning through StopInteractingQuick and IdleForceDefaultState
					// while a spawned bandit left the same counter at once: her own package sits her back down. Last step:
					// placed onto her own spot, which drops the furniture the AI holds her in
					if (!up && !stage->moved && stage->left <= 2.5f) {
						stage->moved = true;
						logger::info("capture: {:08X} still in the furniture (sit/sleep state {}) - placed onto her own spot", a_target,
							state ? static_cast<int>(std::to_underlying(state->GetSitSleepState())) : -1);
						LeaveFurniture(target, true);
					}
					// the sheathe takes about a second: 1.5 s at most, then the scene plays anyway
					if ((!up && stage->left > 0.0f) || (!PlayerSheathed() && stage->left > 3.5f)) {
						return true;
					}
					if (!up) {
						logger::info("capture: {:08X} still not up after 5 s (sit/sleep state {})", a_target,
							state ? static_cast<int>(std::to_underlying(state->GetSitSleepState())) : -1);
					}
					stage->scene = true;
					stage->played = PlayCaptureScene(target, a_how);
					stage->left = stage->played ? 30.0f : 2.0f;  // the scene ends itself; 30 s is only a safety
					return true;
				}
				if (stage->left > 0.0f && (!stage->played || Animator::Busy(target))) {
					return true;
				}
				Finish(a_target);
				return false;
			});
		}

		bool Begin(RE::Actor* a_target, bool a_sleepConfirmed, bool a_fromDefeatMenu = false);
	}

	bool Try(RE::Actor* a_target) { return Begin(a_target, false); }
	bool TryFromDefeatMenu(RE::Actor* a_target) { return Begin(a_target, false, true); }

	namespace
	{
	bool Begin(RE::Actor* a_target, bool a_sleepConfirmed, bool a_fromDefeatMenu)
	{
		if (InProgress() || Struggle::Running()) {
			return false;
		}
		if (SceneGuard::BusyByOthers()) {
			Notify("Can not abduct at the moment: another scene holds you");
			logger::info("capture: key refused - another mod's scene is running (_SG_SceneBusy)");
			return false;
		}
		if (const auto refusal = Refusal(a_target, a_fromDefeatMenu); !refusal.empty()) {
			if (refusal != "no target") {
				Notify(refusal);
				logger::info("capture: {} {:08X} refused - {}", a_target->GetDisplayFullName(), a_target->GetFormID(), refusal);
			}
			return false;
		}
		auto*       player = RE::PlayerCharacter::GetSingleton();
		std::string why;
		// from Acheron's menu the victim was down when the player chose: Acheron has just handed it over (rescued, still
		// pacified), so it is taken as one lying unconscious - floor scene, no struggle - whatever it looks like now
		const auto how = a_fromDefeatMenu ? std::optional<How>(How::Unconscious) : Classify(a_target, why);
		if (!how) {
			if (g_outcomeListener) {
				g_outcomeListener(a_target, false, "sees you coming");
			}
			Notify(why);
			logger::info("capture: {} {:08X} failed - {} (alarm raised)", a_target->GetDisplayFullName(), a_target->GetFormID(), why);
			Alarm(a_target);
			return false;
		}
		// K 10727 isRescuedByWitness(alarmToggleWitness): the witness found (the predator's eye search, Prey.cpp) yells
		// for help (K 10344) and the victim is knocked out (K 10741 AnimKnockout) - she does not fight the player, and the
		// next try takes her as one lying unconscious. Then the second pass (K 10743). Until 19.12 the victim attacked.
		if (g_witnessCheck && Settings::Bool("AlarmToggleWitness") && *how != How::Trusting) {
			if (auto* witness = g_witnessCheck(a_target); witness && CoreKeys::WitnessAlarm(witness, a_target)) {
				logger::info("capture: {} {:08X} failed - witness {} {:08X} raised the alarm, the victim is knocked out", a_target->GetDisplayFullName(),
					a_target->GetFormID(), witness->GetDisplayFullName(), witness->GetFormID());
				if (g_outcomeListener) {
					g_outcomeListener(a_target, false, "a witness saw it");
				}
				CoreKeys::AnimKnockout(a_target);
				WitnessesAtEnd(a_target);
				return false;
			}
		}
		const auto id = a_target->GetFormID();
		if (*how == How::Asleep && !a_sleepConfirmed) {
			// the owner's rule (28.11): a sleeper is never taken by one key press - the player is asked first
			if (g_asking.exchange(true)) {
				return false;  // the question is already open
			}
			const std::string name = a_target->GetDisplayFullName();
			const bool        asked = Confirm(
                name + " is asleep.\nEnslave " + name + " now?",
                [id] {
                    g_asking = false;
                    if (auto* target = RE::TESForm::LookupByID<RE::Actor>(id)) {
                        Begin(target, true);
                    }
                },
                [id, name] {
                    g_asking = false;
                    logger::info("capture: {} {:08X} left asleep (the player said no)", name, id);
                    if (g_outcomeListener) {
                        g_outcomeListener(RE::TESForm::LookupByID<RE::Actor>(id), false, "not confirmed");
                    }
                });
			if (!asked) {
				g_asking = false;
			}
			logger::info("capture: {} {:08X} is asleep - {}", name, id, asked ? "asking the player first" : "the question could not be shown, not taken");
			return asked;
		}
		{
			std::scoped_lock lock(g_lock);
			g_attempt = Attempt{ id, *how, Clock::now() };
		}
		// from the key to the outcome nothing else may take the player (SLHH, BaboDialogue, SL Survival respect the bit)
		SceneGuard::Set(true, "capture attempt");
		DOMFW::TargetLock::Hold("capture attempt");
		HoldControls(true);
		const float hold = static_cast<float>(Settings::Num("CaptureHoldSeconds"));
		auto        left = std::make_shared<float>(hold);
		DOMFW::RunEvery(std::chrono::milliseconds(250), [id, left] {
			*left -= 0.25f;
			bool mine = false;
			{
				std::scoped_lock lock(g_lock);
				mine = g_attempt && g_attempt->target == id;
			}
			if (!mine) {
				return false;
			}
			// held through the struggle and the capture scene (that one ends itself, 30 s at most: AnimateThenFinish)
			if (*left <= 0.0f && !Struggle::Running() && !Animator::Busy(RE::PlayerCharacter::GetSingleton())) {
				HoldControls(false);  // never leave the player frozen
				return false;
			}
			return true;
		});
		if ((a_target->IsEssential() || a_target->IsProtected()) && a_target->GetActorBase() && a_target->GetActorBase()->IsUnique()) {
			Notify(std::string(a_target->GetDisplayFullName()) + " matters to someone's story - holding them may break a quest");
		}
		// K 10961 SendCaptureAnimationEvent: the victim's "attacked" line (DOM_Dialogue.ChooseAttackAnswer) as the capture
		// starts - before the struggle or the capture scene
		ActorAlias::DialogueAnswer(a_target, "Attack");
		static constexpr const char* lines[] = { "You quietly check your fallen prey ", "You surprise your prey in its sleep: ", "You sneak behind ",
			"Trustfully in your hands: ", "Wounded and unaware of your attack: ", "You manage to overwhelm " };
		const bool conscious = *how == How::ByForce;
		if (conscious && Struggle::Begin(a_target, Behind(a_target, player), [id](RE::Actor*, Struggle::Result a_result) {
				{
					std::scoped_lock lock(g_lock);
					if (g_attempt && g_attempt->target == id) {
						g_attempt->struggle = Since(*g_attempt);
					} else {
						return;  // the attempt is gone (a load): nothing of it runs
					}
				}
				auto* victim = RE::TESForm::LookupByID<RE::Actor>(id);
				switch (a_result) {
				case Struggle::Result::Escaped:
					Notify(std::string(victim ? victim->GetDisplayFullName() : "Your prey") + " breaks free");
					Outcome(false, "broke free of the struggle");
					Alarm(victim);
					break;
				case Struggle::Result::NotPlayed:
					// the QTE did not start or never answered: nothing was decided - the capture goes on as one without the
					// QTE (DoM's: capture scene, then capture), not as a won struggle that binds her with no scene (audit 17)
					if (victim) {
						Notify(std::string(lines[static_cast<std::size_t>(How::ByForce)]) + victim->GetDisplayFullName());
					}
					AnimateThenFinish(id, How::ByForce);
					break;
				default:
					Finish(id);
					break;
				}
			})) {
			return true;  // the struggle decides
		}
		Notify(std::string(lines[static_cast<std::size_t>(*how)]) + a_target->GetDisplayFullName());
		AnimateThenFinish(id, *how);
		return true;
	}
	}

	Outlook Peek(RE::Actor* a_target)
	{
		Outlook out;
		out.reason = Refusal(a_target);
		if (!out.reason.empty()) {
			return out;
		}
		if (SceneGuard::BusyByOthers()) {
			out.reason = "another scene holds you";
			return out;
		}
		auto*       player = RE::PlayerCharacter::GetSingleton();
		const auto* state = a_target->AsActorState();
		out.possible = true;
		out.chance = 1.0f;
		out.certain = true;
		if (IsDown(a_target)) {
			out.how = How::Unconscious;
		} else if (state && state->GetSitSleepState() == RE::SIT_SLEEP_STATE::kIsSleeping) {
			out.how = How::Asleep;
		} else if (!Settings::Bool("AlarmToggleAbduction")) {
			out.how = Behind(a_target, player) ? How::FromBehind : How::ByForce;
			if (out.how == How::ByForce) {  // Try() starts the struggle for it when the QTE mod is there
				out.struggle = Struggle::Available();
				out.certain = !out.struggle;
			}
		} else if (RelationshipRank(a_target, player) >= 4) {
			out.how = How::Trusting;
		} else if (state && state->IsBleedingOut()) {
			out.how = How::Wounded;
		} else if (!Detects(a_target, player)) {
			out.how = How::FromBehind;
		} else {
			out.how = How::ByForce;
			out.certain = false;
			out.seesPlayer = true;
			out.struggle = Struggle::Available();
			const float opening = static_cast<float>(Settings::Num("CaptureOpeningHealth"));
			if (opening > 0.0f && HealthShare(a_target) <= opening) {
				out.chance = 1.0f;  // open to a capture by force: the struggle (when installed) decides
				out.certain = !out.struggle;
			} else {
				// the Predator skill roll, then isOverwhelmed against the target's personality (the same two steps the
				// key takes; the personality is generated on the first look, as DoM's own checks would on first contact)
				const float skill = std::clamp(static_cast<float>(std::max(0, Registry::Rank(player, "DOMSkillPredator"))) / 100.0f, 0.0f, 1.0f);
				const float overwhelm = OverwhelmChance(Personality::Ensure(a_target), RelationshipRank(a_target, player), a_target->IsInCombat());
				out.chance = skill + (1.0f - skill) * overwhelm;
				out.reason = "sees you";
			}
		}
		return out;
	}

	void SetWitnessCheck(std::function<RE::Actor*(RE::Actor*)> a_check) { g_witnessCheck = std::move(a_check); }

	void SetOutcomeListener(std::function<void(RE::Actor*, bool, std::string_view)> a_listener) { g_outcomeListener = std::move(a_listener); }
}
