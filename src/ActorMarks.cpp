#include "ActorInternal.h"
#include "RestInternal.h"

#include "Clothes.h"
#include "Forms.h"
#include "Settings.h"
#include "Util.h"
#include "Vm.h"

// Skin marks through SlaveTats (DOM_Actor A 15312-16640): slapped face (5 levels by the number of hits), spanked ass,
// slapped breasts (alpha in quarters), choke marks (4 levels), blush, drool; each fades on DOM_Actor's update (A 1705:
// HandleSlappedOnUpdate / TryRemoveChoke / TryRemoveSpank / TryRemoveSlapBoobs, 64 updates per level). DoM built
// each tattoo by hand in a JContainers map (AddTattoo / RetainedMap*); the same tattoos are in DoM's own SlaveTats pack
// (textures\actors\character\slavetats\DoM.json: sections DoMSlap, DoMChoke, DoMBlush, DoMDrool), so they are applied
// by name with SlaveTats.simple_add_tattoo / simple_remove_tattoo. Without SlaveTats the calls do nothing (the VM finds
// no such script). The levels are saved in 'REST'.
namespace CoD::Rest::Detail
{
	using namespace CoD::ActorAlias;

	namespace
	{
		struct MarkState
		{
			// slap face (A 16158-16400)
			int         slapHits{ 0 }, slapLevel{ 0 }, slapLevelPrev{ 0 }, slapType{ 0 }, slapTimer{ 0 };
			std::string slapA, slapB;
			bool        battered{ false };
			// spank / slap boobs (A 15946-16140)
			int   spankTimer{ 0 }, boobsTimer{ 0 };
			float spankAlpha{ 0.0f }, boobsAlpha{ 0.0f };
			// choke (A 16396-16525)
			int         chokeLevel{ 0 }, chokeLevelPrev{ 0 }, chokeTimer{ 0 };
			std::string choke;
			// blush, drool (A 16527-16640)
			bool blush{ false }, drool{ false };
		};
		std::unordered_map<RE::FormID, MarkState> g_marks;
		double                                     g_nextTick{ 0.0 };

		void Add(RE::Actor* a_actor, const char* a_section, const std::string& a_name, float a_alpha = 1.0f)
		{
			RE::Actor* who = a_actor;
			Vm::CallStatic("SlaveTats", "simple_add_tattoo", Vm::Callback{}, std::move(who), RE::BSFixedString(a_section), RE::BSFixedString(a_name), std::int32_t{ 0 },
				true, true, a_alpha);
		}
		void Del(RE::Actor* a_actor, const char* a_section, const std::string& a_name)
		{
			if (a_name.empty()) {
				return;
			}
			RE::Actor* who = a_actor;
			Vm::CallStatic("SlaveTats", "simple_remove_tattoo", Vm::Callback{}, std::move(who), RE::BSFixedString(a_section), RE::BSFixedString(a_name), true, true);
		}

		bool Human(RE::Actor* a_actor)  // actorType == 0 (animals and creatures get no marks)
		{
			auto* m = MindOf(a_actor);
			return a_actor && (m ? m->actorType == 0 : !a_actor->IsChild());
		}

		bool Female(RE::Actor* a_actor)
		{
			if (auto* m = MindOf(a_actor)) {
				return (m->actorSex % 2) == 1;
			}
			const auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
			return base && base->GetSex() == RE::SEX::kFemale;
		}

		// A 16189 TryUpdateSlap: the slap tattoos of the level (right-first for slap types 1-2, else left-first)
		void UpdateSlap(RE::Actor* a_actor, MarkState& s)
		{
			if (s.slapTimer <= 0 && s.slapLevel <= 0) {
				Del(a_actor, "DoMSlap", s.slapA);
				Del(a_actor, "DoMSlap", s.slapB);
				if (s.battered) {
					Del(a_actor, "DoMSlap", "Battered");
				}
				s.slapA.clear();
				s.slapB.clear();
				s.battered = false;
				s.slapType = 0;
				s.slapLevelPrev = 0;
				return;
			}
			if (s.slapLevel == s.slapLevelPrev) {
				return;
			}
			if (s.slapType == 0) {
				s.slapType = std::clamp(1 + static_cast<int>(Util::RandG1() * 6.0f), 1, 6);  // RandomInt(1, 6)
			}
			const bool        right = s.slapType < 3;
			const std::string first = right ? "Slapped Right " : "Slapped Left ";
			const std::string second = right ? "Slapped Left " : "Slapped Right ";
			std::string       a, b;
			bool              battered = false;
			switch (std::clamp(s.slapLevel, 1, 5)) {
			case 1:
				a = first + "1";
				break;
			case 2:
				a = first + "2";
				break;
			case 3:
				// A 16246: level 3 keeps the first cheek's mark and marks the other cheek. Deviation: DoM kept whatever
				// the first mark was (level 2, or level 4 when fading down); here level 3 is always "2" + "3"
				a = first + "2";
				b = second + "3";
				break;
			case 4:
				a = first + "4";
				b = second + "3";
				break;
			default:
				a = first + "4";
				b = second + "3";
				battered = true;
				break;
			}
			if (s.slapA != a) {
				Del(a_actor, "DoMSlap", s.slapA);
				if (!a.empty()) {
					Add(a_actor, "DoMSlap", a);
				}
				s.slapA = a;
			}
			if (s.slapB != b) {
				Del(a_actor, "DoMSlap", s.slapB);
				if (!b.empty()) {
					Add(a_actor, "DoMSlap", b);
				}
				s.slapB = b;
			}
			if (s.battered != battered) {
				battered ? Add(a_actor, "DoMSlap", "Battered") : Del(a_actor, "DoMSlap", "Battered");
				s.battered = battered;
			}
			s.slapLevelPrev = s.slapLevel;
		}

		// A 15962 TryUpdateSpank / 16057 TryUpdateSlapBoobs: a quarter more alpha per hit, gone when the timer ends
		void UpdateAlpha(RE::Actor* a_actor, int& a_timer, float& a_alpha, const char* a_name, bool a_hit)
		{
			if (a_timer <= 0) {
				if (a_alpha > 0.0f) {
					Del(a_actor, "DoMSlap", a_name);
				}
				a_alpha = 0.0f;
				return;
			}
			if (!a_hit || a_alpha >= 1.0f) {
				return;
			}
			// DoM bug, fixed: the spank mark's alpha was set from the breast slap's alpha (TryUpdateSpank,
			// JMap.setFlt(spank_map0, "invertedAlpha", 1.0 - slapboobs_alpha), A 15985); each mark keeps its own
			if (a_alpha > 0.0f) {
				Del(a_actor, "DoMSlap", a_name);
			}
			a_alpha = std::min(1.0f, a_alpha + 0.25f);
			Add(a_actor, "DoMSlap", a_name, a_alpha);
		}

		// A 16422 TryUpdateChoke
		void UpdateChoke(RE::Actor* a_actor, MarkState& s)
		{
			if (s.chokeLevel == s.chokeLevelPrev && !s.choke.empty()) {
				return;
			}
			Del(a_actor, "DoMChoke", s.choke);
			s.choke.clear();
			if (s.chokeLevel <= 0) {
				return;
			}
			const char* sex = Female(a_actor) ? "F" : "M";
			s.choke = std::string("Choke ") + (s.chokeLevel == 1 ? "1" : s.chokeLevel <= 3 ? "2" : "4") + sex;
			Add(a_actor, "DoMChoke", s.choke);
		}

		void Fade(RE::Actor* a_actor, MarkState& s)  // A 1705-1708, one DOM_Actor update
		{
			auto* m = MindOf(a_actor);
			// A 16142 HandleSlappedOnUpdate: the slap fades only while no whipping is going on
			if (!(m && m->whipping_active) && (s.slapHits || !s.slapA.empty() || !s.slapB.empty() || s.battered)) {
				if (s.slapTimer > 1) {  // A 16303 TryRemoveSlap
					--s.slapTimer;
				} else {
					s.slapTimer = 0;
					s.slapHits = s.slapHits > 96 ? 64 : s.slapHits > 72 ? 48 : s.slapHits > 48 ? 32 : s.slapHits > 24 ? 16 : 0;
					if (s.slapHits == 0) {
						s.slapLevel = 0;
						s.slapLevelPrev = 0;
					} else {
						s.slapTimer = 64;
						s.slapLevel = std::min(5, s.slapHits / 24 + 1);
					}
					UpdateSlap(a_actor, s);
				}
			}
			if (s.chokeLevel > 0) {  // A 16476 TryRemoveChoke
				if (s.chokeTimer > 0) {
					--s.chokeTimer;
				} else {
					s.chokeLevelPrev = s.chokeLevel;
					--s.chokeLevel;
					if (s.chokeLevel > 0) {
						s.chokeTimer = 64;
					}
					UpdateChoke(a_actor, s);
				}
			}
			for (auto [timer, alpha, name] : { std::tuple{ &s.spankTimer, &s.spankAlpha, "Spank ass" }, std::tuple{ &s.boobsTimer, &s.boobsAlpha, "Spank boobs" } }) {
				if (*timer > 0) {  // A 15996 TryRemoveSpank / 16091 TryRemoveSlapBoobs
					--*timer;
					if (*timer == 0) {
						UpdateAlpha(a_actor, *timer, *alpha, name, false);
					}
				}
			}
		}

		bool BlushAllowed(RE::Actor* a_actor, bool a_drool)
		{
			auto* m = MindOf(a_actor);
			if (m && m->is_player_actor() && !Mind::Mind::core_bool(a_drool ? "playerApplyDrool" : "playerApplyBlush")) {
				return false;
			}
			if (a_drool) {
				return true;
			}
			return Female(a_actor) ? Mind::Mind::core_bool("blushFToggle") : Mind::Mind::core_bool("blushMToggle");
		}
	}

	void TickMarks()
	{
		if (g_marks.empty()) {
			return;
		}
		const double now = Now();
		if (now < g_nextTick) {
			return;
		}
		g_nextTick = now + std::max(0.5, Settings::Num("ActorUpdateTimer"));
		for (auto it = g_marks.begin(); it != g_marks.end();) {
			auto* a = ActorOf(it->first);
			if (!a || Forms::IsDeadState(a)) {
				it = g_marks.erase(it);
				continue;
			}
			if (a->Is3DLoaded()) {
				Fade(a, it->second);
			}
			++it;
		}
	}

	void DefineMarks()
	{
		const auto A = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Actor", a_fn, std::move(a_handler)); };
		const auto apply = [](std::string_view a_kind) -> Shim::Handler { return [a_kind](C& c) { Marks::Apply(c.SelfActor(), a_kind); }; };
		const auto remove = [](std::string_view a_kind) -> Shim::Handler { return [a_kind](C& c) { Marks::Remove(c.SelfActor(), a_kind); }; };
		A("TryApplySlap", apply("slap face"));
		A("TryApplySlapBoobs", apply("slap boobs"));
		A("TryApplySpank", apply("spank"));
		A("TryApplyChoke", apply("choke"));
		A("TryApplyBlush", apply("blush"));
		A("TryApplyDrool", apply("drool"));
		A("TryRemoveBlush", remove("blush"));
		A("TryRemoveDrool", remove("drool"));
		A("TryRemoveAllSlap", remove("slap face"));
		A("TryRemoveCurrentSlap", remove("slap face"));
		A("TryRemoveAllSlapBoobs", remove("slap boobs"));
		A("TryRemoveCurrentSlapBoobs", remove("slap boobs"));
		A("TryRemoveAllSpank", remove("spank"));
		A("TryRemoveCurrentSpank", remove("spank"));
		A("TryRemoveAllChoke", remove("choke"));
		A("TryRemoveCurrentChoke", remove("choke"));
		// one step of the fade (DoM called them from OnUpdate); TickMarks runs the same step for every marked actor
		for (const char* name : { "TryRemoveSlap", "TryRemoveSlapBoobs", "TryRemoveSpank", "TryRemoveChoke", "HandleSlappedOnUpdate" }) {
			A(name, [](C& c) {
				auto* a = c.SelfActor();
				if (auto it = a ? g_marks.find(a->GetFormID()) : g_marks.end(); it != g_marks.end()) {
					Fade(a, it->second);
				}
			});
		}
		// TryUpdate*: re-apply the current level (after a 3D rebuild); Reset*: the same, from scratch (A 15946-16527)
		for (const char* name : { "TryUpdateSlap", "TryUpdateSlapBoobs", "TryUpdateSpank", "TryUpdateChoke", "ResetSlap", "ResetSlapBoobs", "ResetSpank", "ResetChoke",
				 "ResetBlush" }) {
			A(name, [](C& c) {
				auto* a = c.SelfActor();
				auto  it = a ? g_marks.find(a->GetFormID()) : g_marks.end();
				if (it == g_marks.end()) {
					return;
				}
				auto& s = it->second;
				s.slapLevelPrev = -1;
				s.chokeLevelPrev = -1;
				UpdateSlap(a, s);
				UpdateChoke(a, s);
				if (s.blush) {
					Add(a, "DoMBlush", "Blush cheeks 1");
				}
				if (s.drool) {
					Add(a, "DoMDrool", "Mouth mess 3");
				}
			});
		}
		A("get:is_shamed", [](C& c) { c.Return(Marks::IsShamed(c.SelfActor())); });
		A("set:is_shamed", [](C&) {});  // computed from what she wears (A 4017)
		A("IsShamed", [](C& c) { c.Return(Marks::IsShamed(c.SelfActor())); });
	}

	void SaveMarks(Writer& w)
	{
		w(static_cast<std::uint32_t>(g_marks.size()));
		for (const auto& [id, s] : g_marks) {
			w(id);
			w(s.slapHits);
			w(s.slapLevel);
			w(s.slapType);
			w(s.slapTimer);
			w.Str(s.slapA);
			w.Str(s.slapB);
			w(s.battered);
			w(s.spankTimer);
			w(s.boobsTimer);
			w(s.spankAlpha);
			w(s.boobsAlpha);
			w(s.chokeLevel);
			w(s.chokeTimer);
			w.Str(s.choke);
			w(s.blush);
			w(s.drool);
		}
	}

	bool LoadMarks(Reader& r)
	{
		std::uint32_t n = 0;
		r(n);
		for (std::uint32_t i = 0; r.ok && i < n && i < 4096; ++i) {
			RE::FormID id = 0;
			MarkState  s;
			r(id);
			r(s.slapHits);
			r(s.slapLevel);
			r(s.slapType);
			r(s.slapTimer);
			r.Str(s.slapA);
			r.Str(s.slapB);
			r(s.battered);
			r(s.spankTimer);
			r(s.boobsTimer);
			r(s.spankAlpha);
			r(s.boobsAlpha);
			r(s.chokeLevel);
			r(s.chokeTimer);
			r.Str(s.choke);
			r(s.blush);
			r(s.drool);
			s.slapLevelPrev = s.slapLevel;
			s.chokeLevelPrev = s.chokeLevel;
			id = r.Id(id);
			if (r.ok && id) {
				g_marks[id] = std::move(s);
			}
		}
		return r.ok;
	}

	void RevertMarks()
	{
		g_marks.clear();
		g_nextTick = 0.0;
	}
}

namespace CoD::Marks
{
	using namespace CoD::ActorAlias;
	using Rest::Detail::g_marks;

	void Apply(RE::Actor* a_slave, std::string_view a_kind)
	{
		if (!a_slave || !Rest::Detail::Human(a_slave)) {
			return;
		}
		auto& s = g_marks[a_slave->GetFormID()];
		logger::info("marks: {} {:08X} {}", a_slave->GetDisplayFullName(), a_slave->GetFormID(), a_kind);
		if (a_kind == "slap face") {  // A 16175 TryApplySlap
			++s.slapHits;
			s.slapTimer = 64;
			s.slapLevel = std::min(5, s.slapHits / 24 + 1);
			Rest::Detail::UpdateSlap(a_slave, s);
		} else if (a_kind == "spank") {  // A 15954
			s.spankTimer = 64;
			Rest::Detail::UpdateAlpha(a_slave, s.spankTimer, s.spankAlpha, "Spank ass", true);
		} else if (a_kind == "slap boobs") {  // A 16049
			s.boobsTimer = 64;
			Rest::Detail::UpdateAlpha(a_slave, s.boobsTimer, s.boobsAlpha, "Spank boobs", true);
		} else if (a_kind == "choke") {  // A 16404
			s.chokeLevel = std::max(0, s.chokeLevel);
			s.chokeLevelPrev = s.chokeLevel;
			if (++s.chokeLevel > 4) {
				s.chokeLevel = 4;
				s.chokeTimer += 64;
			} else {
				s.chokeTimer = 64;
			}
			Rest::Detail::UpdateChoke(a_slave, s);
		} else if (a_kind == "blush") {  // A 16538
			if (!s.blush && Rest::Detail::BlushAllowed(a_slave, false)) {
				Rest::Detail::Add(a_slave, "DoMBlush", "Blush cheeks 1");
				s.blush = true;
			}
		} else if (a_kind == "drool") {  // A 16591
			if (!s.drool && Rest::Detail::BlushAllowed(a_slave, true)) {
				Rest::Detail::Add(a_slave, "DoMDrool", "Mouth mess 3");
				s.drool = true;
			}
		}
	}

	void Remove(RE::Actor* a_slave, std::string_view a_kind)
	{
		auto it = a_slave ? g_marks.find(a_slave->GetFormID()) : g_marks.end();
		if (it == g_marks.end()) {
			return;
		}
		auto&      s = it->second;
		const bool all = a_kind.empty();
		if (all || a_kind == "slap face") {
			s.slapHits = s.slapLevel = s.slapTimer = 0;
			Rest::Detail::UpdateSlap(a_slave, s);
		}
		if (all || a_kind == "spank") {
			s.spankTimer = 0;
			Rest::Detail::UpdateAlpha(a_slave, s.spankTimer, s.spankAlpha, "Spank ass", false);
		}
		if (all || a_kind == "slap boobs") {
			s.boobsTimer = 0;
			Rest::Detail::UpdateAlpha(a_slave, s.boobsTimer, s.boobsAlpha, "Spank boobs", false);
		}
		if (all || a_kind == "choke") {
			s.chokeLevelPrev = -1;
			s.chokeLevel = s.chokeTimer = 0;
			Rest::Detail::UpdateChoke(a_slave, s);
		}
		if ((all || a_kind == "blush") && s.blush) {
			Rest::Detail::Del(a_slave, "DoMBlush", "Blush cheeks 1");
			s.blush = false;
		}
		if ((all || a_kind == "drool") && s.drool) {
			Rest::Detail::Del(a_slave, "DoMDrool", "Mouth mess 3");
			s.drool = false;
		}
	}

	bool IsShamed(RE::Actor* a_slave)  // A 4660: naked, shame clothes, lingerie or bound
	{
		if (!a_slave) {
			return false;
		}
		return Registry::In(a_slave, "DOMIsNaked") || Clothes::WearsShameClothes(a_slave) || Clothes::WearsLingerie(a_slave) || Registry::In(a_slave, "DOMHasRestrains") ||
		       Registry::In(a_slave, "DOMActionTied");
	}
}
