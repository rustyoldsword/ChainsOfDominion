#include "Sex.h"
#include "SexInternal.h"

#include "Forms.h"
#include "Registry.h"
#include "Shim.h"

#include <nlohmann/json.hpp>

// Diary of Mine 8.5.6f DOM_Ostim (1317 lines, the houseCARL v2.1 act tracking) for OStim Standalone. The number in a
// comment is the DOM_Ostim.psc line. OStim is reached only through its Papyrus API by name (OThread, OLibrary,
// OMetadata) and its SKSE mod events, and only when OStim.esp is loaded; SexLab is not needed.
//
// DoM's workarounds for its Papyrus environment (fixed-size row tables because PapyrusUtil's array natives failed, a
// hand-written JSON state machine) are plain C++ here: the participant cache is a map, the end event's JSON is parsed
// with nlohmann (type-tolerant: a bad payload is skipped, never thrown). The act detection keeps DoM's design: the
// scalar OMetadata finds per scene position, OThread.GetActor per index - every call answers later, so a scene event
// collects its answers and then applies them on the main thread in DoM's order.
namespace CoD::Sex::OStim
{
	using namespace detail;

	namespace
	{
		RE::TESFaction* g_ostimFaction{ nullptr };  // OStim.esp 000ECA OStimActorCountFaction
		RE::TESFaction* g_osaFaction{ nullptr };    // OSA.esm 00182E

		constexpr const char* kVaginal = "vaginalsex,sex";  // 140-144
		constexpr const char* kAnal = "analsex,anal";
		constexpr const char* kTribbing = "tribbing";
		constexpr const char* kOral =
			"blowjob,deepthroat,deepthroating,cunnilingus,vulvaleating,vulvallicking,lickingvagina,lickingpenis,penilelicking,lickingtesticles,testicularlicking,"
			"lickingnipple,suckingnipple,rimjob,anilingus,anallicking";
		constexpr const char* kOralPenetration = "blowjob,deepthroat,deepthroating";
		constexpr int         kSweep = 5;  // MAX_PARTICIPANTS_PER_THREAD (123)

		std::unordered_map<int, std::vector<RE::FormID>> g_cache;  // thread id -> participants (the v2.1 row table)

		bool Opt(std::string_view a_member) { return MindT::core_bool(a_member); }

		void Trace(const std::string& a_msg)
		{
			if (Opt("verboseMode")) {
				logger::info("ostim: {}", a_msg);
			}
		}

		RE::Actor* ActorById(RE::FormID a_id) { return a_id ? RE::TESForm::LookupByID<RE::Actor>(a_id) : nullptr; }

		void AddParticipant(int a_tid, RE::Actor* a_actor)  // 705
		{
			if (!a_actor) {
				return;
			}
			auto& row = g_cache[a_tid];
			if (std::ranges::find(row, a_actor->GetFormID()) == row.end()) {
				row.push_back(a_actor->GetFormID());
			}
		}

		std::vector<RE::Actor*> Cached(int a_tid)
		{
			std::vector<RE::Actor*> out;
			if (const auto it = g_cache.find(a_tid); it != g_cache.end()) {
				for (auto id : it->second) {
					if (auto* a = ActorById(id)) {
						out.push_back(a);
					}
				}
			}
			return out;
		}

		// the live sweep (OThread.GetActor(TID, i), 622) merged with the cache: positions[i] = the actor at position i
		// (nullptr = none), then every cached actor the sweep did not see
		struct Participants
		{
			std::vector<RE::Actor*> byPosition;
			std::vector<RE::Actor*> all;
		};
		using ParticipantsThen = std::function<void(const Participants&)>;

		void WithParticipants(int a_tid, ParticipantsThen a_then)
		{
			struct Sweep
			{
				std::mutex                            lock;
				int                                   pending{ kSweep };
				std::array<RE::FormID, kSweep>        found{};
			};
			auto sweep = std::make_shared<Sweep>();
			const auto finish = [a_tid, sweep, a_then] {
				Participants p;
				for (auto id : sweep->found) {
					p.byPosition.push_back(ActorById(id));
				}
				while (!p.byPosition.empty() && !p.byPosition.back()) {
					p.byPosition.pop_back();
				}
				for (auto* a : p.byPosition) {
					if (a && std::ranges::find(p.all, a) == p.all.end()) {
						p.all.push_back(a);
						AddParticipant(a_tid, a);  // SyncThreadCacheFromLive 661
					}
				}
				for (auto* a : Cached(a_tid)) {
					if (std::ranges::find(p.all, a) == p.all.end()) {
						p.all.push_back(a);
					}
				}
				a_then(p);
			};
			for (int i = 0; i < kSweep; ++i) {
				const bool sent = Vm::CallStatic("OThread", "GetActor", Vm::OnResult([sweep, i, finish](RE::BSScript::Variable a_actor) {
					bool last;
					{
						std::scoped_lock guard(sweep->lock);
						auto* actor = a_actor.IsObject() ? a_actor.Unpack<RE::Actor*>() : nullptr;
						sweep->found[static_cast<std::size_t>(i)] = actor ? actor->GetFormID() : 0;
						last = --sweep->pending == 0;
					}
					if (last) {
						SKSE::GetTaskInterface()->AddTask(finish);
					}
				}), std::int32_t(a_tid), std::int32_t(i));
				if (!sent) {
					std::scoped_lock guard(sweep->lock);
					if (--sweep->pending == 0) {
						SKSE::GetTaskInterface()->AddTask(finish);
					}
				}
			}
		}

		// --- act detection (ApplySceneActs 1129) -------------------------------------------------------------------
		// one participant's finds: the action index of each act kind, then the partner position of each found action
		struct Acts
		{
			int vagIdx{ -1 }, analIdx{ -1 }, tribActorIdx{ -1 }, tribTargetIdx{ -1 }, oralIdx{ -1 }, oralPenIdx{ -1 };
			int vagPartner{ -1 }, analPartner{ -1 }, tribPartner{ -1 }, oralPartner{ -1 };
		};

		void RegisterAct(RE::Actor* a_actor, RE::Actor* a_partner, bool a_v, bool a_a, bool a_o, bool a_ov, bool a_hasPlayer, bool a_threesome, int a_tid)  // 1229
		{
			if (!a_actor || a_actor->IsPlayerRef()) {
				return;
			}
			if (!Opt("TrackExternalScenes") && Registry::Rank(a_actor, "DOMAnimatingFaction") != 2) {
				return;  // a scene DoM did not start
			}
			const bool same = a_partner && a_partner != a_actor && GetGender(a_actor) == GetGender(a_partner);
			if (auto* m = MindOf(a_actor)) {
				m->sex_is_threesome = a_threesome;
				m->RegisterOStimAct(a_v, a_a, a_o, a_ov, same, a_hasPlayer, a_tid);
				return;
			}
			// an NPC that is not a captive: the DOMAnimating* factions TrainNPC reads at the end
			Registry::SetRank(a_actor, "DOMAnimatingFaction", 2);
			HandleSexStartNPC(a_actor, a_v, a_a, a_o, same);
			if (a_threesome) {
				Registry::SetRank(a_actor, "DOMAnimatingThreesome", 1);
			}
			if (a_hasPlayer) {
				Registry::SetRank(a_actor, "DOMAnimatingWithPlayer", 1);
			}
		}

		void ApplyActs(int a_tid, const Participants& a_p, const std::vector<Acts>& a_acts)
		{
			const bool hasPlayer = IsActorPlayer(a_p.all);
			const bool threesome = a_p.all.size() > 2;
			const auto at = [&](int a_pos) -> RE::Actor* {
				return a_pos >= 0 && a_pos < static_cast<int>(a_p.byPosition.size()) ? a_p.byPosition[static_cast<std::size_t>(a_pos)] : nullptr;
			};
			for (std::size_t pos = 0; pos < a_acts.size(); ++pos) {
				auto*       actor = a_p.byPosition[pos];
				const auto& acts = a_acts[pos];
				if (!actor) {
					continue;
				}
				if (acts.vagIdx >= 0) {
					RegisterAct(actor, at(acts.vagPartner), true, false, false, false, hasPlayer, threesome, a_tid);
				}
				if (acts.analIdx >= 0) {
					RegisterAct(actor, at(acts.analPartner), false, true, false, false, hasPlayer, threesome, a_tid);
				}
				if (acts.tribActorIdx >= 0 || acts.tribTargetIdx >= 0) {
					RegisterAct(actor, at(acts.tribPartner), false, false, false, false, hasPlayer, threesome, a_tid);
				}
				if (acts.oralIdx >= 0) {
					RegisterAct(actor, at(acts.oralPartner), false, false, true, acts.oralPenIdx >= 0, hasPlayer, threesome, a_tid);
				}
			}
		}

		// all finds of a scene, in parallel; a_then runs on the main thread when every answer is in
		void FindActs(int a_tid, const std::string& a_scene, Participants a_p, std::function<void()> a_then)
		{
			struct State
			{
				std::mutex        lock;
				int               pending{ 0 };
				std::vector<Acts> acts;
				bool              armed{ false };
			};
			auto state = std::make_shared<State>();
			state->acts.resize(a_p.byPosition.size());
			auto done = [a_tid, state, a_p, a_then] {
				ApplyActs(a_tid, a_p, state->acts);
				if (a_then) {
					a_then();
				}
			};
			// one call; its answer is written by a_store, and a found action may ask a second call (the partner)
			std::function<void(const char*, const char*, std::vector<std::string>, std::int32_t, std::function<void(int)>)> call;
			auto release = [state, done] {
				bool last;
				{
					std::scoped_lock guard(state->lock);
					last = --state->pending == 0 && state->armed;
				}
				if (last) {
					SKSE::GetTaskInterface()->AddTask(done);
				}
			};
			auto self = std::make_shared<decltype(call)>();
			*self = [state, release, a_scene](const char* a_class, const char* a_fn, std::vector<std::string> a_strings, std::int32_t a_pos, std::function<void(int)> a_store) {
				{
					std::scoped_lock guard(state->lock);
					++state->pending;
				}
				const auto cb = Vm::OnResult([release, a_store](RE::BSScript::Variable a_v) {
					a_store(a_v.IsInt() ? a_v.GetSInt() : -1);
					release();
				});
				bool sent;
				if (a_strings.empty()) {  // GetActionActor / GetActionTarget(Id, Index)
					sent = Vm::CallStatic(a_class, a_fn, cb, std::string(a_scene), std::int32_t(a_pos));
				} else {  // Find*CSV(Id, Position, Types)
					sent = Vm::CallStatic(a_class, a_fn, cb, std::string(a_scene), std::int32_t(a_pos), std::string(a_strings[0]));
				}
				if (!sent) {
					a_store(-1);
					release();
				}
			};
			const auto partner = [self, state](const char* a_fn, std::size_t a_pos, int a_idx, int Acts::* a_field) {
				(*self)("OMetadata", a_fn, {}, a_idx, [state, a_pos, a_field](int a_v) {
					std::scoped_lock guard(state->lock);
					state->acts[a_pos].*a_field = a_v;
				});
			};
			for (std::size_t pos = 0; pos < a_p.byPosition.size(); ++pos) {
				if (!a_p.byPosition[pos]) {
					continue;
				}
				const auto p = static_cast<std::int32_t>(pos);
				const auto find = [self, state, pos, p, partner](const char* a_fn, const char* a_types, int Acts::* a_idx, const char* a_partnerFn, int Acts::* a_partner) {
					(*self)("OMetadata", a_fn, { a_types }, p, [state, pos, a_idx, a_partnerFn, a_partner, partner](int a_v) {
						{
							std::scoped_lock guard(state->lock);
							state->acts[pos].*a_idx = a_v;
						}
						if (a_v >= 0 && a_partnerFn) {
							partner(a_partnerFn, pos, a_v, a_partner);
						}
					});
				};
				find("FindAnyActionForTargetCSV", kVaginal, &Acts::vagIdx, "GetActionActor", &Acts::vagPartner);
				find("FindAnyActionForTargetCSV", kAnal, &Acts::analIdx, "GetActionActor", &Acts::analPartner);
				find("FindAnyActionForActorCSV", kTribbing, &Acts::tribActorIdx, "GetActionTarget", &Acts::tribPartner);
				find("FindAnyActionForTargetCSV", kTribbing, &Acts::tribTargetIdx, "GetActionActor", &Acts::tribPartner);
				find("FindAnyActionForActorCSV", kOral, &Acts::oralIdx, "GetActionTarget", &Acts::oralPartner);
				find("FindAnyActionForActorCSV", kOralPenetration, &Acts::oralPenIdx, nullptr, nullptr);
			}
			bool now;
			{
				std::scoped_lock guard(state->lock);
				state->armed = true;
				now = state->pending == 0;
			}
			if (now) {
				SKSE::GetTaskInterface()->AddTask(done);
			}
		}

		void ApplySceneActs(int a_tid, std::string a_scene, Participants a_p, std::function<void()> a_then)  // 1129
		{
			if (a_p.byPosition.empty()) {
				if (a_then) {
					a_then();
				}
				return;
			}
			if (!a_scene.empty()) {
				FindActs(a_tid, a_scene, std::move(a_p), std::move(a_then));
				return;
			}
			const bool sent = Vm::CallStatic("OThread", "GetScene", OnMain([a_tid, a_p, a_then](RE::BSScript::Variable a_id) {
				const std::string scene = a_id.IsString() ? std::string(a_id.GetString()) : std::string();
				if (scene.empty()) {  // still starting up
					if (a_then) {
						a_then();
					}
					return;
				}
				FindActs(a_tid, scene, a_p, a_then);
			}), std::int32_t(a_tid));
			if (!sent && a_then) {
				a_then();
			}
		}

		// --- onboarding (CatchUpLateJoiners 1037, BeginOStimThread 382) -------------------------------------------------
		void CatchUpLateJoiners(int a_tid, const Participants& a_p)
		{
			if (a_p.all.empty()) {
				return;
			}
			const bool hasPlayer = IsActorPlayer(a_p.all);
			const bool solo = a_p.all.size() == 1;
			bool       aggressive = false, domScene = false;
			for (auto* a : a_p.all) {
				if (!a || a->IsPlayerRef()) {
					continue;
				}
				if (IsMarkedAnimating(a)) {
					domScene = true;
				}
				if (auto* m = MindOf(a); m && m->HasOStimThread(a_tid) && m->sex_is_non_consensual) {
					aggressive = true;
				}
			}
			if (!(domScene || Opt("TrackExternalScenes"))) {
				return;
			}
			for (auto* a : a_p.all) {
				if (!a || a->IsPlayerRef() || IsMarkedAnimating(a)) {
					continue;
				}
				if (auto* m = MindOf(a)) {
					if (m->HasOStimThread(a_tid)) {
						continue;
					}
					Trace(std::format("CatchUpLateJoiners: onboarding slave {} TID={} aggro={} external={}", m->name, a_tid, aggressive, !domScene));
					m->BeginOStimThread(a_tid);
					if (solo) {
						m->aa_OnSexStartAlone();
					} else {
						m->aa_OnSexStart(nullptr, hasPlayer, aggressive);
					}
					// DoM bug, fixed: a captive onboarded here never got DOM_Mind.handleSexStart, so an OStim scene DoM did not
					// start (or joined late) was not counted (number_of_sex, praise reasons, arousal); it is OStim-driven, so
					// its training still comes from the detected acts
					m->handleSexStart(aggressive, {});
					SetAnimatingFaction(a);
					if (hasPlayer) {
						HoldBus(true, "OStim scene with a captive", { a });
					}
				} else {
					SetAnimatingFaction(a);
				}
			}
		}

		void BeginThread(int a_tid, const Participants& a_p)  // 382
		{
			for (auto* a : a_p.all) {
				if (auto* m = MindOf(a)) {
					m->BeginOStimThread(a_tid);
				}
			}
		}

		void OnSceneStart(int a_tid, const std::string& a_scene)  // 353
		{
			WithParticipants(a_tid, [a_tid, a_scene](const Participants& a_p) {
				CatchUpLateJoiners(a_tid, a_p);
				BeginThread(a_tid, a_p);
				ApplySceneActs(a_tid, a_scene, a_p, nullptr);
				logger::info("ostim: thread {} started with {} participant(s)", a_tid, a_p.all.size());
			});
		}

		void OnSceneChanged(int a_tid, const std::string& a_scene)  // 403
		{
			WithParticipants(a_tid, [a_tid, a_scene](const Participants& a_p) {
				CatchUpLateJoiners(a_tid, a_p);
				ApplySceneActs(a_tid, a_scene, a_p, nullptr);
			});
		}

		void OnActorOrgasm(int a_tid, const std::string& a_scene, RE::Actor* a_actor)  // 425 + 432
		{
			AddParticipant(a_tid, a_actor);
			const RE::FormID id = a_actor ? a_actor->GetFormID() : 0;
			// Deviation: DoM fed DOM_Mind.handleSexOrgasm only from the player-thread event "ostim_orgasm" (432); here the
			// per-thread "ostim_actor_orgasm" does it for every thread (and "ostim_orgasm" is not listened to, so the
			// player thread is not counted twice)
			WithParticipants(a_tid, [a_tid, a_scene, id](const Participants& a_p) {
				ApplySceneActs(a_tid, a_scene, a_p, [id] {
					auto* who = ActorById(id);
					if (auto* m = MindOf(who)) {
						m->handleSexOrgasm(m->sex_with_player);
					}
				});
			});
		}

		// the end event's payload (GameRecordIdentifier): {"actors": [{"mod": "<plugin>", "formid": "<hex>"}, ...]}
		std::vector<RE::Actor*> ParseJSONActors(std::string_view a_json)  // 816
		{
			std::vector<RE::Actor*> out;
			const auto              doc = nlohmann::json::parse(a_json, nullptr, false);
			if (doc.is_discarded() || !doc.is_object()) {
				return out;
			}
			const auto it = doc.find("actors");
			if (it == doc.end() || !it->is_array()) {
				return out;
			}
			auto* data = RE::TESDataHandler::GetSingleton();
			for (const auto& entry : *it) {
				if (!entry.is_object()) {
					continue;
				}
				std::string mod, hex;
				if (const auto m = entry.find("mod"); m != entry.end() && m->is_string()) {
					mod = m->get<std::string>();
				}
				if (const auto f = entry.find("formid"); f != entry.end()) {
					if (f->is_string()) {
						hex = f->get<std::string>();
					} else if (f->is_number_unsigned() || f->is_number_integer()) {
						hex = std::format("{:X}", f->get<std::uint32_t>());
					}
				}
				std::uint32_t id = 0;
				const auto    parsed = std::from_chars(hex.data(), hex.data() + hex.size(), id, 16);
				if (hex.empty() || parsed.ec != std::errc{}) {
					continue;
				}
				RE::Actor* actor = nullptr;
				if (!mod.empty() && data) {  // ResolveActorIdentifier 904
					actor = data->LookupForm<RE::Actor>(id & 0x00FFFFFF, mod);
					if (!actor) {
						actor = data->LookupForm<RE::Actor>(id & 0x00000FFF, mod);
					}
				} else {
					actor = RE::TESForm::LookupByID<RE::Actor>(id);
				}
				if (actor && std::ranges::find(out, actor) == out.end()) {
					out.push_back(actor);
				}
			}
			return out;
		}

		void HandleThreadEnd(int a_tid, const std::string& a_json)  // 498
		{
			auto participants = Cached(a_tid);
			if (participants.empty() && !a_json.empty()) {
				participants = ParseJSONActors(a_json);
				if (!participants.empty()) {
					Trace(std::format("HandleThreadEnd TID={}: {} participants parsed from the end event JSON", a_tid, participants.size()));
				}
			}
			g_cache.erase(a_tid);
			if (participants.empty()) {
				logger::info("ostim: thread {} ended - no participants from the cache or the event payload", a_tid);
				return;
			}
			bool withPlayerCaptive = false;
			for (auto* a : participants) {
				if (!a) {
					continue;
				}
				auto* m = MindOf(a);
				bool  domTracked = false;
				if (m) {
					if (m->HasOStimThread(a_tid)) {
						domTracked = true;
						m->FinishOStimThread();
						m->handleSexEnd(m->GetSexTags(), m->sex_with_player);
						withPlayerCaptive = withPlayerCaptive || IsActorPlayer(participants);
					}
				} else if (!a->IsPlayerRef()) {
					TrainNPC(a);
				}
				if (!domTracked && IsMarkedAnimating(a)) {
					domTracked = true;
				}
				if (domTracked && m) {
					m->aa_OnSexEnd();
				}
				ClearAnimatingFaction(a);
				if (Registry::Rank(a, "DOMAnimatingFaction") == 2) {  // the player and untracked slaves kept the mark (16.12)
					Registry::Remove(a, "DOMAnimatingFaction");
				}
			}
			if (withPlayerCaptive) {
				HoldBus(false, "OStim scene with a captive ended");
			}
			logger::info("ostim: thread {} ended ({} participant(s))", a_tid, participants.size());
		}

		// --- scene choice (GetSLTagsToOStim 1277) ----------------------------------------------------------------------
		std::string ActionsOf(const std::string& a_tags)  // the act requests as OStim action types
		{
			std::string out;
			if (Contains(a_tags, "Vaginal")) {
				out = AddTag(out, "vaginalsex");
			}
			if (Contains(a_tags, "Anal")) {
				out = AddTag(out, "analsex");
			}
			if (Contains(a_tags, "Oral")) {
				out = AddTag(out, Contains(a_tags, "Cunnilingus") ? "cunnilingus" : "blowjob,cunnilingus");
			}
			return out;
		}

		std::string SceneTagsOf(const std::string& a_tags)
		{
			std::string out;
			if (Contains(a_tags, "Missionary")) {
				out = AddTag(out, "lyingback");
			}
			if (Contains(a_tags, "Doggy")) {
				out = AddTag(out, "allfours");
			}
			if (Contains(a_tags, "Cowgirl")) {
				out = AddTag(out, "ontop");
			}
			if (Contains(a_tags, "Standing")) {
				out = AddTag(out, "standing");
			}
			if (Contains(a_tags, "Aggressive")) {
				out = AddTag(out, "aggressive");
			}
			return out;
		}

		// Start (below) marked the actors before OStim answered: SexLab's animating faction (SetAnimatingFaction), DoM's
		// DOMAnimatingFaction 2, the OStim-driven flag, the captive's scene state and the scene-busy bit. Only a thread end
		// undid that, so a scene OStim never started left the actors "animating" for good (the bus kept bit 1, every CoD
		// idle was refused). Undone here, as the thread end would.
		void UndoFailedStart(const std::vector<RE::FormID>& a_ids, const char* a_why)
		{
			bool hasPlayer = false, hasCaptive = false;
			for (auto id : a_ids) {
				auto* a = ActorById(id);
				if (!a) {
					continue;
				}
				hasPlayer = hasPlayer || a->IsPlayerRef();
				ClearAnimatingFaction(a);
				if (auto* m = MindOf(a)) {
					hasCaptive = true;
					m->SetOStimDriven(false);
					m->aa_OnSexEnd();  // canAnimate / canIdle back, SexlabEndScene (DOMAnimatingFaction removed), behaviour resumed
				} else if (Registry::Rank(a, "DOMAnimatingFaction") == 2) {
					Registry::Remove(a, "DOMAnimatingFaction");
				}
			}
			if (hasPlayer && hasCaptive) {
				HoldBus(false, "DoM OStim scene did not start");
			}
			logger::warn("ostim: DoM scene not started ({}) - the scene marks of its {} actor(s) undone", a_why, a_ids.size());
		}

		void QuickStart(std::vector<RE::FormID> a_ids, std::string a_scene)
		{
			std::vector<RE::Actor*> actors;
			for (auto id : a_ids) {
				if (auto* a = ActorById(id)) {
					actors.push_back(a);
				}
			}
			if (actors.size() < 2) {
				UndoFailedStart(a_ids, "an actor is gone");
				return;
			}
			RE::TESObjectREFR* furniture = nullptr;
			const bool         sent = Vm::CallStatic("OThread", "QuickStart", OnMain([a_ids, a_scene](RE::BSScript::Variable a_tid) {
				const int tid = a_tid.IsInt() ? a_tid.GetSInt() : -1;
				if (tid < 0) {
					logger::warn("ostim: OThread.QuickStart did not start the scene '{}'", a_scene);
					UndoFailedStart(a_ids, "OThread.QuickStart refused");
					return;
				}
				for (auto id : a_ids) {  // seed the participant cache with the actors DoM picked (320)
					AddParticipant(tid, ActorById(id));
				}
				logger::info("ostim: DoM scene '{}' started as thread {}", a_scene.empty() ? "(OStim's choice)" : a_scene, tid);
			}), std::move(actors), std::string(a_scene), std::move(furniture));
			if (!sent) {
				logger::warn("ostim: OThread.QuickStart could not be called");
				UndoFailedStart(a_ids, "OThread.QuickStart not callable");
			}
		}

		void ChooseAndStart(std::vector<RE::FormID> a_ids, std::string a_tags)
		{
			std::vector<RE::Actor*> actors;
			for (auto id : a_ids) {
				actors.push_back(ActorById(id));
			}
			const std::string actions = ActionsOf(a_tags);
			const std::string sceneTags = SceneTagsOf(a_tags);
			// DoM bug, fixed: StartOStimWithArrays (316) passed the comma list of mapped tags to GetRandomSceneWithSceneTag,
			// which takes ONE scene tag, and "vaginalsex" / "oralsex" / "analsex" are action types, not scene tags - no scene
			// was ever found by tag. Here: a scene with any of the requested actions, else any of the scene tags, else
			// OStim's own start.
			const auto byTags = [a_ids, sceneTags]() {
				std::vector<RE::Actor*> list;
				for (auto id : a_ids) {
					list.push_back(ActorById(id));
				}
				if (sceneTags.empty() || !Vm::CallStatic("OLibrary", "GetRandomSceneWithAnySceneTagCSV", OnMain([a_ids](RE::BSScript::Variable a_scene) {
						QuickStart(a_ids, a_scene.IsString() ? std::string(a_scene.GetString()) : std::string());
					}), std::move(list), std::string(sceneTags))) {
					QuickStart(a_ids, "");
				}
			};
			if (actions.empty() || !Vm::CallStatic("OLibrary", "GetRandomSceneWithAnyActionCSV", OnMain([a_ids, byTags](RE::BSScript::Variable a_scene) {
					const std::string scene = a_scene.IsString() ? std::string(a_scene.GetString()) : std::string();
					if (!scene.empty()) {
						QuickStart(a_ids, scene);
					} else {
						byTags();
					}
				}), std::move(actors), std::string(actions))) {
				byTags();
			}
		}
	}

	void Install()
	{
		auto* data = RE::TESDataHandler::GetSingleton();
		if (data && data->LookupModByName("OStim.esp"sv)) {
			g_ostimFaction = data->LookupForm<RE::TESFaction>(0x000ECA, "OStim.esp"sv);
		}
		if (data && data->LookupModByName("OSA.esm"sv)) {
			g_osaFaction = data->LookupForm<RE::TESFaction>(0x00182E, "OSA.esm"sv);
		}
	}

	void OnGame() { g_cache.clear(); }  // OnPlayerLoadGame 226: the threads of the previous session are gone

	bool IsAnimating(RE::Actor* a_actor)  // 235 (OActor.IsInOStim needs a call that answers later: the factions)
	{
		return a_actor && ((g_osaFaction && Forms::InFaction(a_actor, g_osaFaction)) || (g_ostimFaction && Forms::InFaction(a_actor, g_ostimFaction)));
	}

	void Start(std::vector<RE::Actor*> a_actors, const std::string& a_tags, bool a_punishment, const std::string& a_reason)  // 275
	{
		std::erase(a_actors, nullptr);
		if (a_actors.size() < 2) {
			return;
		}
		if (!HasOStim()) {
			logger::warn("ostim: a scene for OStim, but OStim is not loaded - not started");
			return;
		}
		for (auto* a : a_actors) {  // ActorsReadyForScene
			GetReadyForScene(a);
		}
		const bool  hasPlayer = IsActorPlayer(a_actors);
		const bool  aggressive = IsAggressiveScene(a_actors.size(), a_actors[0], a_punishment);
		std::string tags = a_tags;
		if (aggressive) {
			tags = AddTag(tags, "Aggressive");
		}
		const auto tagList = SplitTags(tags);
		ActorsFlagsForScene(a_actors, hasPlayer, aggressive, tags);
		for (auto* a : a_actors) {
			if (auto* m = MindOf(a); m && !m->act_was_sexlab_started) {
				// DoM bug, fixed: OnSexStart(None, ...) (306) also ran for a slave Anim_OStimWithActor had just started with its
				// partner, and cleared that partner; only a slave that was not started yet is started here
				m->aa_OnSexStart(nullptr, hasPlayer, aggressive);
			}
			SetAnimatingFaction(a);
		}
		if (aggressive && MindOf(a_actors[0])) {
			StartPunishingByActor(a_actors[0], a_actors[1], a_reason, "rape");
		}
		for (auto* a : a_actors) {  // the acts come from the scene (ApplySceneActs), nothing is inferred from tags
			if (auto* m = MindOf(a)) {
				m->SetOStimDriven(true);
			}
		}
		ActorsStartScene(a_actors, tagList, false, false, false, false);
		if (hasPlayer && std::ranges::any_of(a_actors, [](RE::Actor* a) { return MindOf(a) != nullptr; })) {
			HoldBus(true, "DoM OStim scene", a_actors);
		}
		std::vector<RE::FormID> ids;
		for (auto* a : a_actors) {
			ids.push_back(a->GetFormID());
		}
		logger::info("ostim: DoM scene for {} actor(s) ({}{})", a_actors.size(), tags, aggressive ? ", aggressive" : "");
		ChooseAndStart(std::move(ids), tags);
	}

	void OnModEvent(std::string_view a_name, std::string_view a_str, float a_num, RE::TESForm* a_sender)
	{
		if (!HasOStim()) {
			return;
		}
		const auto name = Lower(a_name);
		const int  tid = static_cast<int>(a_num);
		if (name == "ostim_thread_start") {
			OnSceneStart(tid, "");
		} else if (name == "ostim_thread_scenechanged") {
			OnSceneChanged(tid, std::string(a_str));
		} else if (name == "ostim_actor_orgasm") {
			OnActorOrgasm(tid, std::string(a_str), a_sender ? a_sender->As<RE::Actor>() : nullptr);
		} else if (name == "ostim_thread_end") {
			HandleThreadEnd(tid, std::string(a_str));
		}
		// ostim_start / ostim_scenechanged / ostim_orgasm / ostim_end are the player-thread copies of the above (DoM 185-
		// 198): not listened to, so a player thread is handled once
	}

	void Define()
	{
		using C = Shim::Call;
		const auto O = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Ostim", a_fn, std::move(a_handler)); };
		// the events DoM registered are the native mod event sink here; Initialize is Install / OnGame
		for (const char* name : { "OnSceneStart", "OnSceneChanged", "OnSceneEnd", "OnActorOrgasm", "OnOrgasm", "OnOStimEvent", "OnThreadEnd", "OnPlayerLoadGame",
				 "Initialize", "RegisterOStimEvents", "UnregisterOStimEvents" }) {
			Shim::Quiet("DOM_Ostim", name);
		}
		for (const char* name : { "LogInfo", "LogTrace" }) {
			Shim::On("DOM_Ostim", name, [](C& c) { Trace(c.Arg<std::string>(0)); });
		}
		O("IsAnimating", [](C& c) { c.Return(IsAnimating(c.Arg<RE::Actor*>(0))); });
		O("IsMarkedAnimating", [](C& c) { c.Return(IsMarkedAnimating(c.Arg<RE::Actor*>(0))); });
		O("ClearCum", [](C&) {});  // 268: OCum is not reached
		O("StartOStimWithArrays", [](C& c) {
			Start(c.Arg<std::vector<RE::Actor*>>(0), c.Arg<std::string>(2), c.Arg<bool>(3), c.Arg<std::string>(4));
		});
		O("GetSLTagsToOStim", [](C& c) { c.Return(AddTag(SceneTagsOf(c.Arg<std::string>(0)), ActionsOf(c.Arg<std::string>(0)))); });
		O("IsOralAction", [](C& c) { c.Return(StringHasTag(kOral, c.Arg<std::string>(0))); });
		O("IsOralPenetration", [](C& c) { c.Return(StringHasTag(kOralPenetration, c.Arg<std::string>(0))); });
		O("ContainsActor", [](C& c) {
			const auto list = c.Arg<std::vector<RE::Actor*>>(0);
			const auto n = static_cast<std::size_t>(std::max(0, c.Arg<std::int32_t>(1)));
			auto*      v = c.Arg<RE::Actor*>(2);
			c.Return(v && std::find(list.begin(), list.begin() + static_cast<std::ptrdiff_t>(std::min(n, list.size())), v) != list.begin() + static_cast<std::ptrdiff_t>(std::min(n, list.size())));
		});
		O("HexToInt", [](C& c) {
			const auto    hex = c.Arg<std::string>(0);
			std::uint32_t v = 0;
			std::from_chars(hex.data(), hex.data() + hex.size(), v, 16);
			c.Return(static_cast<std::int32_t>(v));
		});
		O("AddThreadParticipant", [](C& c) { AddParticipant(c.Arg<std::int32_t>(0), c.Arg<RE::Actor*>(1)); });
		O("RemoveThreadCache", [](C& c) { g_cache.erase(c.Arg<std::int32_t>(0)); });
		O("ClearThreadCache", [](C&) { g_cache.clear(); });
		O("CacheIndex", [](C& c) { c.Return(static_cast<std::int32_t>(g_cache.contains(c.Arg<std::int32_t>(0)) ? 0 : -1)); });
		O("AddThreadCacheEntry", [](C& c) {
			g_cache.try_emplace(c.Arg<std::int32_t>(0));
			c.Return(std::int32_t(0));
		});
		O("SyncThreadCacheFromLive", [](C& c) { WithParticipants(c.Arg<std::int32_t>(0), [](const Participants&) {}); });
		O("CollectThreadParticipants", [](C& c) { c.Return(static_cast<std::int32_t>(Cached(c.Arg<std::int32_t>(0)).size())); });  // the cache (the buffer is not written)
		O("ParseJSONActors", [](C& c) { c.Return(static_cast<std::int32_t>(ParseJSONActors(c.Arg<std::string>(0)).size())); });     // the count (the buffer is not written)
		O("ResolveActorIdentifier", [](C& c) {
			const auto list = ParseJSONActors(std::format(R"({{"actors":[{{"mod":"{}","formid":"{}"}}]}})", c.Arg<std::string>(0), c.Arg<std::string>(1)));
			c.Return(list.empty() ? static_cast<RE::Actor*>(nullptr) : list.front());
		});
		O("ResolveParticipantByPosition", [](C& c) { c.Return(static_cast<RE::Actor*>(nullptr)); });  // positions answer later: see ApplySceneActs
		O("RegisterAct", [](C& c) {
			RegisterAct(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(1), c.Arg<bool>(2), c.Arg<bool>(3), c.Arg<bool>(4), c.Arg<bool>(5), c.Arg<bool>(6), c.Arg<bool>(7),
				c.Arg<std::int32_t>(8));
		});
		O("HandleThreadEnd", [](C& c) { HandleThreadEnd(c.Arg<std::int32_t>(0), c.Arg<std::string>(1)); });
		O("ApplySceneActs", [](C& c) {
			const int tid = c.Arg<std::int32_t>(0);
			const auto scene = c.Arg<std::string>(1);
			WithParticipants(tid, [tid, scene](const Participants& a_p) { ApplySceneActs(tid, scene, a_p, nullptr); });
		});
		O("BeginOStimThread", [](C& c) {
			const int tid = c.Arg<std::int32_t>(0);
			WithParticipants(tid, [tid](const Participants& a_p) { BeginThread(tid, a_p); });
		});
		O("CatchUpLateJoiners", [](C& c) {
			const int tid = c.Arg<std::int32_t>(0);
			WithParticipants(tid, [tid](const Participants& a_p) { CatchUpLateJoiners(tid, a_p); });
		});
	}
}
