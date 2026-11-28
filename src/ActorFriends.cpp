#include "ActorInternal.h"
#include "RestInternal.h"

#include "Forms.h"
#include "Settings.h"
#include "Util.h"

// Friends, old friends, rivals and witnesses: DOM_Actor A 9818-9943 (TrainForSacrifice, TrainWitness, TrainForSlaver,
// TrainForFriend, TrainFriends), A 9961-10050 (rivals), A 10054-10985 (friend arrays, FriendIsDead / Freed / Moved,
// ClearFriends, old friends), A 14537-14575 (IncrementFling / Rape / Chat) and DOM_Core.TrainWitnesses (C 10600-ish,
// the witness half of TrainFriends). The friendship itself (value, creation, the periodic check) is ActorExtras.cpp's;
// the friend arrays are the Slave fields saved in 'ACTR'. Old friends (actorFriend*Array) are saved in 'REST'.
namespace CoD::Rest::Detail
{
	using namespace CoD::ActorAlias;

	namespace
	{
		struct OldFriend
		{
			RE::FormID   actor{ 0 };
			float        x{ 0.0f };
			std::int32_t type{ 0 };
		};
		using OldFriends = std::array<OldFriend, 16>;
		std::unordered_map<RE::FormID, OldFriends> g_old;

		float Rand() { return Util::RandG1(); }
		float TellSpeed() { return Mind::Mind::core_num("train_speed_tell"); }
		float SkillMod(int a_skill) { return Mind::SkillModifier(Player(), a_skill); }  // DOMPlayerAlias.Get<Skill>Modifier (16 slaver, 17 deceiver)

		std::string Relation(RE::Actor* a_actor, int a_type) { return RelationName(a_actor, a_type); }

		int FriendIndex(RE::Actor* a_actor, RE::Actor* a_other)  // A 10314
		{
			const auto* s = Find(a_actor);
			if (!s || !a_other) {
				return -1;
			}
			for (int i = 0; i < 16; ++i) {
				if (s->friends[static_cast<std::size_t>(i)] == a_other->GetFormID()) {
					return i;
				}
			}
			return -1;
		}

		bool IsOldFriend(RE::Actor* a_actor, RE::Actor* a_other)  // A 10900
		{
			const auto it = a_actor && a_other ? g_old.find(a_actor->GetFormID()) : g_old.end();
			return a_other != a_actor && it != g_old.end() && std::ranges::any_of(it->second, [a_other](const OldFriend& f) { return f.actor == a_other->GetFormID(); });
		}

		void RemoveOldFriend(RE::Actor* a_actor, RE::Actor* a_other)  // A 10858
		{
			if (auto it = a_actor && a_other ? g_old.find(a_actor->GetFormID()) : g_old.end(); it != g_old.end()) {
				for (auto& f : it->second) {
					if (f.actor == a_other->GetFormID()) {
						f = {};
						return;
					}
				}
			}
		}

		int OldFriendSpot(const OldFriends& a_old, float a_x)  // A 10830
		{
			for (int i = 0; i < 16; ++i) {
				if (!a_old[static_cast<std::size_t>(i)].actor) {
					return i;
				}
			}
			for (int i = 15; i >= 0; --i) {
				const auto& f = a_old[static_cast<std::size_t>(i)];
				auto*       other = ActorOf(f.actor);
				if (!other || Forms::IsDeadState(other) || a_x > f.x) {
					return i;
				}
			}
			return -1;
		}

		void SetFriendshipRank(RE::Actor* a_actor, RE::Actor* a_other)  // A 10881
		{
			if (a_actor && a_other && RelationshipRank(a_actor, a_other) < 1) {
				RE::Actor* other = a_other;
				Pap(a_actor, "SetRelationshipRank", std::move(other), std::int32_t{ 1 });
			}
		}

		// A 10785 CreateOldFriendship: a_actor remembers a_other, who leaves her
		void CreateOldFriendship(RE::Actor* a_actor, RE::Actor* a_other, int a_type)
		{
			if (!a_actor || !a_other) {
				return;
			}
			if (Forms::IsDeadState(a_actor)) {
				RemoveOldFriend(a_actor, a_other);
				return;
			}
			if (IsOldFriend(a_actor, a_other)) {
				return;
			}
			auto&       old = g_old[a_actor->GetFormID()];
			const float x = FriendshipOf(a_actor, a_other);
			const int   k = OldFriendSpot(old, x);
			if (k < 0) {
				return;
			}
			SetFriendshipRank(a_actor, a_other);
			old[static_cast<std::size_t>(k)] = { a_other->GetFormID(), x, a_type };
			if (auto* m = MindOf(a_actor)) {
				m->SendNotificationFriends(ActorName(a_actor) + " was separated from " + m->actorObjective + " " + (a_type == 0 ? "friend" : Relation(a_actor, a_type)) + " " +
										   std::string(a_other->GetDisplayFullName()));
			}
		}

		// A 10385 FriendIsDead / 10433 FriendIsFreed / 10457 FriendIsMoved: a_actor reacts to her friend a_gone
		void FriendGone(RE::Actor* a_actor, RE::Actor* a_gone, int a_how, int a_type)
		{
			auto* m = MindOf(a_actor);
			auto* gm = MindOf(a_gone);
			if (!m || !a_gone) {
				return;
			}
			const auto name = ActorName(a_actor), other = ActorName(a_gone);
			const auto rel = Relation(a_actor, a_type);
			const auto obj = m->actorObjective, be = m->actorBeVerb;
			if (a_how == 0) {
				const bool sacrificed = gm && gm->promiseOath == "to be sacrificed";
				const float amount = sacrificed ? TellSpeed() * SkillMod(17) : TellSpeed() * 0.3f * SkillMod(16);
				m->TrainFear(amount);
				if (sacrificed) {
					if (m->IsDevoted()) {
						m->SendNotificationFriends(name + " " + be + " honored by " + obj + " " + rel + " " + other + "'s sacrifice");
						m->TrainResignation(10.0f);
						m->TrainFear(10.0f);
					} else if (m->MakeAngryForFriend(60.0f)) {
						m->SendNotificationFriends(name + " " + be + " angered by " + obj + " " + rel + " " + other + "'s sacrifice");
					} else if (m->MakeSadForFriend(60.0f)) {
						m->SendNotificationFriends(name + " " + be + " crushed by " + obj + " " + rel + " " + other + "'s sacrifice");
					}
				} else if (gm && gm->whipping_active && m->MakeAngryForFriend(60.0f)) {
					m->SendNotificationFriends(name + " " + be + " angered by " + obj + " " + rel + " " + other + "'s punishment");
				} else if (m->MakeSadForFriend(30.0f)) {
					m->SendNotificationFriends(name + " " + be + " crushed by " + obj + " " + rel + " " + other + "'s death");
				} else {
					m->SendNotificationFriends(name + "'s friend " + other + " " + be + " dead!");
				}
			} else if (a_how == 1) {
				m->SendNotificationFriends(name + " " + be + " happy to see " + obj + " " + rel + " " + other + " was freed!");
				const float amount = TellSpeed() * 0.3f * SkillMod(16);
				m->TrainResignation(amount);
				m->TrainAnger(amount);
			}
			CreateOldFriendship(a_actor, a_gone, a_type);
			Unfriend(a_actor, a_gone);
			Registry::Remove(a_actor, "DOMActorFriendIsVictim");
			logger::info("friends: {} {:08X} learns that {} ({}) {}", name, a_actor->GetFormID(), other, rel, a_how == 0 ? "died" : a_how == 1 ? "was freed" : "was moved");
		}

		// A 9818 TrainForSacrifice
		void TrainForSacrifice(RE::Actor* a_actor, RE::Actor* a_victim, float a_amount)
		{
			auto* m = MindOf(a_actor);
			if (!m) {
				return;
			}
			if (MyRival(a_actor) == a_victim) {
				CallActorScript(a_actor, "ChooseRivalTopic", a_victim);
				m->TrainAnger(a_amount);
				m->TrainRespect(a_amount);
				return;
			}
			const auto name = ActorName(a_actor), other = ActorName(a_victim);
			if (m->IsDevoted()) {
				m->SendNotificationFriends(name + " seems enthralled by " + other + "'s sacrifice");
			} else {
				m->IncreaseAnger(a_amount);
				if (m->MakeAngryForInjustice()) {
					m->SendNotificationFriends(name + " " + m->actorBeVerb + " angered by " + other + "'s sacrifice");
				} else {
					m->TrainResignation(a_amount);
					if (m->MakeSadForInjustice()) {
						m->TrainAnger(a_amount);
						m->SendNotificationFriends(name + " " + m->actorBeVerb + " crushed by " + other + "'s sacrifice");
					} else {
						m->SendNotificationFriends(name + " seems concerned by " + other + "'s sacrifice");
					}
				}
			}
			m->TrainFear(a_amount);
		}

		// A 9846 TrainWitness
		void TrainWitness(RE::Actor* a_actor, RE::Actor* a_victim, float a_amount, int a_reason, std::string_view a_type)
		{
			auto* m = MindOf(a_actor);
			if (!m) {
				return;
			}
			if (a_type == "to be sacrificed") {
				TrainForSacrifice(a_actor, a_victim, a_amount);
				return;
			}
			if (MyRival(a_actor) == a_victim) {
				CallActorScript(a_actor, "ChooseRivalTopic", a_victim);
				m->TrainRespect(a_amount);
				return;
			}
			m->TrainForReason(a_amount, a_reason);
			if (Rand() < m->MOD_Fearfulness()) {
				m->MakeAfraidFor(a_amount);
			} else if (Rand() < m->MOD_Prudence()) {
				m->MakeSadFor(a_amount);
			} else if (Rand() < m->MOD_Impatience()) {
				m->MakeAngryFor(a_amount);
			}
		}

		// A 9868 TrainForSlaver
		void TrainForSlaver(RE::Actor* a_actor, RE::Actor* a_victim, float a_amount, std::string_view a_type)
		{
			auto* m = MindOf(a_actor);
			if (!m) {
				return;
			}
			if (a_type == "captured") {
				m->TrainForCapturedSlave(a_victim, a_amount);
			} else if (a_type == "sold") {
				m->TrainForSoldSlave(a_victim, a_amount);
			} else if (a_type == "bought") {
				m->TrainForBoughtSlave(a_victim, a_amount);
			} else if (a_type == "ransomed") {
				m->TrainForRansomedSlave(a_victim, a_amount);
			} else if (a_type == "recruited") {
				m->TrainForRecruitedSlaver(a_victim, a_amount);
			} else if (a_type == "whored") {
				m->TrainForWhoredSlave(a_victim, a_amount);
			} else if (a_type == "broken") {
				m->TrainForBrokenSlave(a_victim, a_amount);
			}
			if (a_type != "recruited" && MyRival(a_actor) == a_victim) {
				CallActorScript(a_actor, "ChooseRivalTopic", a_victim);
				m->TrainRespect(a_amount);
			}
		}

		// A 9892 TrainForFriend: a_actor learns from what happens to her friend a_friend
		void TrainForFriend(RE::Actor* a_actor, RE::Actor* a_friend, float a_base, int a_reason, std::string_view a_type)
		{
			auto*      m = MindOf(a_actor);
			const auto i = FriendIndex(a_actor, a_friend);
			const auto* s = Find(a_actor);
			if (!m || i < 0 || !s) {
				return;
			}
			const auto rel = Relation(a_actor, s->friendT[static_cast<std::size_t>(i)]);
			m->TrainForFriend(a_base * s->friendX[static_cast<std::size_t>(i)], a_reason, std::string(a_type), ActorName(a_friend), rel);
		}

		void SetRival(RE::Actor* a_actor, RE::Actor* a_rival, bool a_my)  // A 9961 SetMyRival / 9969 SetMeRival
		{
			auto* s = Find(a_actor);
			if (!s) {
				return;
			}
			(a_my ? s->myRival : s->meRival) = a_rival ? a_rival->GetFormID() : 0;
			if (a_my && !a_rival) {
				Registry::Remove(a_actor, "DOMActorRivalIsVictim");
			}
			if (auto* m = MindOf(a_actor)) {
				m->RegisterForUpdateChanceJealous();
			}
		}

		void ClearRivals(RE::Actor* a_actor)  // A 10019
		{
			auto* s = Find(a_actor);
			if (!s) {
				return;
			}
			if (auto* my = ActorOf(s->myRival)) {
				SetRival(my, nullptr, false);
			}
			if (auto* me = ActorOf(s->meRival)) {
				SetRival(me, nullptr, true);
			}
			// DoM bug, fixed: "myRival == None" / "meRival == None" compared instead of assigning (A 10022 / 10026), so
			// the cleared slave kept her rivals
			s->myRival = 0;
			s->meRival = 0;
			Registry::Remove(a_actor, "DOMActorRivalIsVictim");
		}

		RE::Actor* SelfCaptive(C& c)
		{
			auto* a = c.SelfActor();
			return IsCaptive(a) ? a : nullptr;
		}

		int Count(const Slave& a_slave, bool a_notFamily)
		{
			int n = 0;
			for (std::size_t i = 0; i < 16; ++i) {
				n += a_slave.friends[i] && (!a_notFamily || a_slave.friendT[i] == 0) ? 1 : 0;
			}
			return n;
		}
	}

	void DefineFriends()
	{
		const auto A = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Actor", a_fn, std::move(a_handler)); };
		// --- the arrays (A 10054-10190). DOM_Actor[] cannot be built from C++ here (its element type is a script):
		// friendArray, actorPartners and traineeArray are read through Friends::FriendsOf / the C++ of their users.
		for (const char* name : { "get:friendArray", "get:actorPartners", "get:traineeArray" }) {
			Shim::Quiet("DOM_Actor", name);
		}
		A("get:friendXArray", [](C& c) {
			const auto* s = Find(c.SelfActor());
			c.Return(s ? std::vector<float>(s->friendX.begin(), s->friendX.end()) : std::vector<float>(16));
		});
		A("get:friendTArray", [](C& c) {
			const auto* s = Find(c.SelfActor());
			c.Return(s ? std::vector<std::int32_t>(s->friendT.begin(), s->friendT.end()) : std::vector<std::int32_t>(16));
		});
		A("get:actorFriendArray", [](C& c) {
			std::vector<RE::Actor*> out(16, nullptr);
			if (auto it = c.SelfActor() ? g_old.find(c.SelfActor()->GetFormID()) : g_old.end(); it != g_old.end()) {
				for (std::size_t i = 0; i < 16; ++i) {
					out[i] = ActorOf(it->second[i].actor);
				}
			}
			c.Return(std::move(out));
		});
		A("get:actorFriendXArray", [](C& c) {
			std::vector<float> out(16, 0.0f);
			if (auto it = c.SelfActor() ? g_old.find(c.SelfActor()->GetFormID()) : g_old.end(); it != g_old.end()) {
				for (std::size_t i = 0; i < 16; ++i) {
					out[i] = it->second[i].x;
				}
			}
			c.Return(std::move(out));
		});
		A("get:actorFriendTArray", [](C& c) {
			std::vector<std::int32_t> out(16, 0);
			if (auto it = c.SelfActor() ? g_old.find(c.SelfActor()->GetFormID()) : g_old.end(); it != g_old.end()) {
				for (std::size_t i = 0; i < 16; ++i) {
					out[i] = it->second[i].type;
				}
			}
			c.Return(std::move(out));
		});

		// --- friends ---
		A("GetFriend", [](C& c) {
			const auto* s = Find(c.SelfActor());
			const int   i = c.Arg<std::int32_t>(0);
			c.ReturnScript(s && i >= 0 && i < 16 ? ActorScript(ActorOf(s->friends[static_cast<std::size_t>(i)])) : nullptr);
		});
		A("GetBestFriend", [](C& c) { c.ReturnScript(ActorScript(Friends::BestFriend(c.SelfActor()))); });
		A("GetFriendIndex", [](C& c) { c.Return(static_cast<std::int32_t>(FriendIndex(c.SelfActor(), ScriptActor(c, 0)))); });
		A("GetFriendType", [](C& c) { c.Return(static_cast<std::int32_t>(Friends::FriendType(c.SelfActor(), c.Arg<std::int32_t>(0)))); });
		A("GetFriendStrength", [](C& c) {
			const auto* s = Find(c.SelfActor());
			const int   i = c.Arg<std::int32_t>(0);
			c.Return(s && i >= 0 && i < 16 ? s->friendX[static_cast<std::size_t>(i)] : 0.0f);
		});
		A("GetFriendship", [](C& c) { c.Return(FriendshipOf(c.SelfActor(), ScriptActor(c, 0))); });
		A("GetFriendshipCount", [](C& c) { const auto* s = Find(c.SelfActor()); c.Return(static_cast<std::int32_t>(s ? Count(*s, false) : 0)); });
		A("GetFriendsNotFamilyCount", [](C& c) { const auto* s = Find(c.SelfActor()); c.Return(static_cast<std::int32_t>(s ? Count(*s, true) : 0)); });
		A("GetTotalFriendshipCount", [](C& c) {
			const auto* s = Find(c.SelfActor());
			int         n = s ? Count(*s, false) : 0;
			if (auto it = c.SelfActor() ? g_old.find(c.SelfActor()->GetFormID()) : g_old.end(); it != g_old.end()) {
				n += static_cast<int>(std::ranges::count_if(it->second, [](const OldFriend& f) { return f.actor != 0; }));
			}
			c.Return(static_cast<std::int32_t>(n));
		});
		A("IsFriend", [](C& c) { c.Return(FriendIndex(c.SelfActor(), ScriptActor(c, 0)) >= 0); });
		A("CreateFriendship", [](C& c) { auto* a = SelfCaptive(c); c.Return(a && MakeFriends(a, ScriptActor(c, 0))); });
		A("CorrectFriendship", [](C& c) { c.Return(FriendIndex(c.SelfActor(), ScriptActor(c, 0)) >= 0); });  // A 10673: family types are not derived here
		A("RemoveFriend", [](C& c) { Unfriend(c.SelfActor(), ScriptActor(c, 0)); });
		A("RemoveFriendByIndex", [](C& c) {
			const auto* s = Find(c.SelfActor());
			const int   i = c.Arg<std::int32_t>(0);
			if (s && i >= 0 && i < 16) {
				Unfriend(c.SelfActor(), ActorOf(s->friends[static_cast<std::size_t>(i)]));
			}
		});
		A("SetFriend", [](C& c) {  // A 10287
			auto* a = SelfCaptive(c);
			auto* other = ScriptActor(c, 1);
			auto* s = Find(a);
			const int i = c.Arg<std::int32_t>(0);
			if (!s || !other || i < 0 || i >= 16) {
				c.Return(false);
				return;
			}
			if (const int k = FriendIndex(a, other); k >= 0) {  // CheckFriend (A 10275)
				SetFriendshipRank(a, other);
				s->friendX[static_cast<std::size_t>(k)] = c.Arg<float>(2);
				s->friendT[static_cast<std::size_t>(k)] = c.Arg<std::int32_t>(3);
				c.Return(false);
				return;
			}
			SetFriendshipRank(a, other);
			s->friends[static_cast<std::size_t>(i)] = other->GetFormID();
			s->friendX[static_cast<std::size_t>(i)] = c.Arg<float>(2);
			s->friendT[static_cast<std::size_t>(i)] = c.Arg<std::int32_t>(3);
			if (s->myRival == other->GetFormID()) {
				s->myRival = 0;
			}
			if (s->meRival == other->GetFormID()) {
				s->meRival = 0;
			}
			c.Return(true);
		});
		A("CheckFriend", [](C& c) {
			auto* a = SelfCaptive(c);
			auto* other = ScriptActor(c, 0);
			auto* s = Find(a);
			if (const int k = FriendIndex(a, other); s && k >= 0) {
				SetFriendshipRank(a, other);
				s->friendX[static_cast<std::size_t>(k)] = c.Arg<float>(1);
				s->friendT[static_cast<std::size_t>(k)] = c.Arg<std::int32_t>(2);
			}
		});
		A("SetFriendshipRank", [](C& c) { SetFriendshipRank(c.SelfActor(), c.Arg<RE::Actor*>(0)); });
		A("CheckFriendship", [](C& c) { if (auto* a = SelfCaptive(c)) { FriendshipTick(a, Ensure(a)); } });
		A("ClearFriends", [](C& c) { if (auto* a = c.SelfActor(); a && Find(a)) { ClearFriends(a, *Find(a)); } });
		A("FriendIsDead", [](C& c) { if (auto* a = SelfCaptive(c)) { auto* f = ScriptActor(c, 0); FriendGone(a, f, 0, Friends::FriendType(f, FriendIndex(f, a))); } });
		A("FriendIsFreed", [](C& c) { if (auto* a = SelfCaptive(c)) { auto* f = ScriptActor(c, 0); FriendGone(a, f, 1, Friends::FriendType(f, FriendIndex(f, a))); } });
		A("FriendIsMoved", [](C& c) { if (auto* a = SelfCaptive(c)) { auto* f = ScriptActor(c, 0); FriendGone(a, f, 2, Friends::FriendType(f, FriendIndex(f, a))); } });
		// the friendship terms of GetFriendship (A 10520-10633): ActorExtras' FriendshipValue computes them in one go
		for (const char* name : { "GetActorRaceCheck", "GetActorTypeCheck", "GetFactionCheck", "GetGangCheck", "GetRelationshipCheck", "GetStatusCheck", "GetFriendSpot",
				 "GetOldFriendSpot" }) {
			Shim::Quiet("DOM_Actor", name);
		}

		// --- old friends (A 10785-10933) ---
		A("IsOldFriend", [](C& c) { c.Return(IsOldFriend(c.SelfActor(), c.Arg<RE::Actor*>(0))); });
		A("GetOldFriend", [](C& c) {
			const auto it = c.SelfActor() ? g_old.find(c.SelfActor()->GetFormID()) : g_old.end();
			const int  i = c.Arg<std::int32_t>(0);
			c.Return(it != g_old.end() && i >= 0 && i < 16 ? ActorOf(it->second[static_cast<std::size_t>(i)].actor) : static_cast<RE::Actor*>(nullptr));
		});
		A("RemoveOldFriend", [](C& c) { RemoveOldFriend(c.SelfActor(), c.Arg<RE::Actor*>(0)); });
		A("RemoveOldFriendByIndex", [](C& c) {
			const int i = c.Arg<std::int32_t>(0);
			if (auto it = c.SelfActor() ? g_old.find(c.SelfActor()->GetFormID()) : g_old.end(); it != g_old.end() && i >= 0 && i < 16) {
				it->second[static_cast<std::size_t>(i)] = {};
			}
		});
		A("SetOldFriend", [](C& c) {  // A 10887
			auto*     a = c.SelfActor();
			auto*     other = c.Arg<RE::Actor*>(1);
			const int i = c.Arg<std::int32_t>(0);
			if (!a || !other || i < 0 || i >= 16 || IsOldFriend(a, other)) {
				return;
			}
			SetFriendshipRank(a, other);
			g_old[a->GetFormID()][static_cast<std::size_t>(i)] = { other->GetFormID(), c.Arg<float>(2), c.Arg<std::int32_t>(3) };
		});
		A("CreateOldFriendship", [](C& c) { if (auto* a = SelfCaptive(c)) { CreateOldFriendship(a, ScriptActor(c, 0), 0); } });
		A("CheckOldFriendship", [](C& c) {  // A 10917: an old friend who is a captive again becomes a friend again
			auto* a = SelfCaptive(c);
			if (!a) {
				return;
			}
			auto ids = Registry::Captives();
			for (auto it = ids.rbegin(); it != ids.rend(); ++it) {  // new slaves first
				if (auto* other = ActorOf(*it); other && IsOldFriend(a, other)) {
					MakeFriends(a, other);
					RemoveOldFriend(a, other);
				}
			}
		});

		// --- rivals (A 9961-10050) ---
		A("GetMyRival", [](C& c) { c.ReturnScript(ActorScript(MyRival(c.SelfActor()))); });
		A("GetMeRival", [](C& c) {
			const auto* s = Find(c.SelfActor());
			c.ReturnScript(ActorScript(s ? ActorOf(s->meRival) : nullptr));
		});
		A("SetMyRival", [](C& c) { SetRival(SelfCaptive(c), ScriptActor(c, 0), true); });
		A("SetMeRival", [](C& c) { SetRival(SelfCaptive(c), ScriptActor(c, 0), false); });
		A("ClearRivals", [](C& c) { ClearRivals(c.SelfActor()); });
		A("CheckRivals", [](C& c) {  // A 10031: both sides agree again
			auto* a = SelfCaptive(c);
			auto* s = Find(a);
			if (!s) {
				return;
			}
			if (auto* my = ActorOf(s->myRival); my && IsCaptive(my)) {
				SetRival(a, my, true);
				SetRival(my, a, false);
			} else if (auto* me = ActorOf(s->meRival); me && IsCaptive(me)) {
				SetRival(me, a, true);
				SetRival(a, me, false);
			} else {
				Registry::Remove(a, "DOMActorRivalIsVictim");
			}
		});

		// --- the counters of the player's attention (A 14537-14575; DOM_PlayerAlias calls them) ---
		static const auto fling = [](RE::Actor* a, RE::Actor* other) {
			auto* m = MindOf(a);
			if (!m || !other || other->IsPlayerRef()) {
				return;
			}
			if (FriendIndex(a, other) >= 0) {
				if (m->MOD_Dependence() >= 1.0f) {
					m->set_number_of_player_fling(m->number_of_player_fling() + 1);  // only jealous slaves count about friends
				}
				return;
			}
			SetRival(a, other, true);
			SetRival(other, a, false);
			CallActorScript(a, "TryAttackRival");
			m->set_number_of_player_fling(m->number_of_player_fling() + 1);
		};
		static const auto chat = [](RE::Actor* a, RE::Actor* other) {
			auto* m = MindOf(a);
			if (!m || !other || other->IsPlayerRef()) {
				return;
			}
			if (FriendIndex(a, other) < 0 || m->MOD_Dependence() >= 2.0f) {
				m->set_number_of_player_chat(m->number_of_player_chat() + 1);
			}
		};
		A("IncrementFling", [](C& c) { fling(SelfCaptive(c), ScriptActor(c, 0)); });
		A("IncrementRape", [](C& c) {
			if (auto* m = MindOf(SelfCaptive(c))) {
				m->set_number_of_rapedslaves(m->number_of_rapedslaves() + 1);
			}
		});
		A("IncrementChat", [](C& c) { chat(SelfCaptive(c), ScriptActor(c, 0)); });

		// --- witnesses and friends learning (A 9818-9943) ---
		A("TrainFriends", [](C& c) { c.Return(Friends::TrainFriends(SelfCaptive(c), c.Arg<std::int32_t>(0), c.Arg<std::string>(1), c.Arg<float>(2))); });
		A("TrainWitness", [](C& c) { if (auto* a = SelfCaptive(c)) { TrainWitness(a, ScriptActor(c, 0), c.Arg<float>(1), c.Arg<std::int32_t>(2), c.Arg<std::string>(3)); } });
		A("TrainForFriend", [](C& c) { if (auto* a = SelfCaptive(c)) { TrainForFriend(a, ScriptActor(c, 0), c.Arg<float>(1), c.Arg<std::int32_t>(2), c.Arg<std::string>(3)); } });
		A("TrainForSlaver", [](C& c) { if (auto* a = SelfCaptive(c)) { TrainForSlaver(a, ScriptActor(c, 0), c.Arg<float>(1), c.Arg<std::string>(3)); } });
		A("TrainForSacrifice", [](C& c) { if (auto* a = SelfCaptive(c)) { TrainForSacrifice(a, ScriptActor(c, 0), c.Arg<float>(1)); } });

		// the DOM event bus versions (RegisterForDOMEvent, A 3609-3710): sender = the actor the event is about
		A("OnOrderTrainWitness", [](C& c) { if (auto* a = SelfCaptive(c)) { TrainWitness(a, c.Arg<RE::Actor*>(0), c.Arg<float>(2), c.Arg<std::int32_t>(3), c.Arg<std::string>(4)); } });
		A("OnOrderTrainForFriend", [](C& c) { if (auto* a = SelfCaptive(c)) { TrainForFriend(a, c.Arg<RE::Actor*>(0), c.Arg<float>(2), c.Arg<std::int32_t>(3), c.Arg<std::string>(4)); } });
		A("OnOrderTrainForSlaver", [](C& c) { if (auto* a = SelfCaptive(c)) { TrainForSlaver(a, c.Arg<RE::Actor*>(0), c.Arg<float>(2), c.Arg<std::string>(4)); } });
		for (auto [name, how] : { std::pair{ "OnOrderFriendIsDead", 0 }, std::pair{ "OnOrderFriendIsFreed", 1 }, std::pair{ "OnOrderFriendIsMoved", 2 } }) {
			A(name, [how](C& c) {
				if (auto* a = SelfCaptive(c)) {
					auto* f = c.Arg<RE::Actor*>(0);
					FriendGone(a, f, how, Friends::FriendType(f, FriendIndex(f, a)));
				}
			});
		}
		A("OnOrderIncrementChat", [](C& c) { chat(SelfCaptive(c), c.Arg<RE::Actor*>(0)); });
		A("OnOrderIncrementFling", [](C& c) { fling(SelfCaptive(c), c.Arg<RE::Actor*>(0)); });
		A("OnOrderIncrementRape", [](C& c) { if (auto* m = MindOf(SelfCaptive(c))) { m->set_number_of_rapedslaves(m->number_of_rapedslaves() + 1); } });
		A("OnOrderCheckFriendship", [](C& c) { if (auto* a = SelfCaptive(c)) { FriendshipTick(a, Ensure(a)); } });
		A("OnOrderCheckFriendshipAfterAssign", [](C& c) {  // A 3620: old friends first, then new ones
			if (auto* a = SelfCaptive(c)) {
				CallActorScript(a, "CheckOldFriendship");
				FriendshipTick(a, Ensure(a));
			}
		});
	}

	void SaveFriends(Writer& w)
	{
		w(static_cast<std::uint32_t>(g_old.size()));
		for (const auto& [id, old] : g_old) {
			w(id);
			for (const auto& f : old) {
				w(f.actor);
				w(f.x);
				w(f.type);
			}
		}
	}

	bool LoadFriends(Reader& r)
	{
		std::uint32_t n = 0;
		r(n);
		for (std::uint32_t i = 0; r.ok && i < n && i < 4096; ++i) {
			RE::FormID id = 0;
			OldFriends old{};
			r(id);
			for (auto& f : old) {
				r(f.actor);
				r(f.x);
				r(f.type);
				f.actor = r.Id(f.actor);
			}
			id = r.Id(id);
			if (r.ok && id) {
				g_old[id] = old;
			}
		}
		return r.ok;
	}

	void RevertFriends() { g_old.clear(); }
}

namespace CoD::Friends
{
	using namespace CoD::ActorAlias;

	bool TrainFriends(RE::Actor* a_slave, int a_reason, std::string_view a_type, float a_amount)
	{
		if (!a_slave || !IsCaptive(a_slave)) {
			return false;
		}
		// DOM_Core.TrainWitnesses: every other captive within 2000 who pays attention (or any, for a public humiliation
		// or a sacrifice) learns as a witness
		for (const auto id : Registry::Captives()) {
			auto* other = ActorOf(id);
			const auto* os = other ? Find(other) : nullptr;
			if (!other || other == a_slave || !os || !MindOf(other)) {
				continue;
			}
			if ((os->attentive || a_type == "public_humiliation" || a_type == "to be sacrificed") && Together(a_slave, other, 2000.0f)) {
				Rest::Detail::TrainWitness(other, a_slave, a_amount, a_reason, a_type);
			}
		}
		const float base = a_type == "public humiliation" ? a_amount * 4.0f : a_amount;
		const auto* s = Find(a_slave);
		auto*       trainer = Trainer(a_slave);
		auto*       m = MindOf(a_slave);
		bool        any = false;
		for (std::size_t i = 0; s && i < 16; ++i) {
			auto* f = ActorOf(s->friends[i]);
			auto* fm = MindOf(f);
			if (!f || !fm || f == trainer) {  // a trainer won't react to her trainee friend being punished
				continue;
			}
			// DoM bug, fixed: do_train was left unset (false) for a devoted friend who is a slave while the victim is not
			// devoted, so a devoted friend never reacted (A 9922-9931); only the two exclusions DoM names keep her out
			bool train = true;
			if (fm->IsDevoted() && (!fm->is_slave() || (m && m->IsDevoted()))) {
				train = false;  // devoted slavers, or a devoted friend of a devoted victim
			}
			if (train && Together(a_slave, f, 3000.0f)) {
				Rest::Detail::TrainForFriend(f, a_slave, base, a_reason, a_type);
				any = true;
			}
		}
		return any;
	}

	void OnFriendGone(RE::Actor* a_slave, int a_how)
	{
		const auto* s = a_slave ? Find(a_slave) : nullptr;
		if (!s) {
			return;
		}
		const int how = a_how >= 0 ? a_how : Forms::IsDeadState(a_slave) ? 0 : 1;  // A 10476: dead, freed (released here), moved
		for (std::size_t i = 0; i < 16; ++i) {
			if (auto* f = ActorOf(s->friends[i]); f && f != a_slave && IsCaptive(f)) {
				Rest::Detail::FriendGone(f, a_slave, how, s->friendT[i]);
			}
		}
		Registry::Remove(a_slave, "DOMActorFriendIsVictim");
		Registry::Remove(a_slave, "DOMActorIsVictim");
	}

	std::vector<RE::Actor*> FriendsOf(RE::Actor* a_slave)
	{
		std::vector<RE::Actor*> out;
		if (const auto* s = Find(a_slave)) {
			for (auto id : s->friends) {
				out.push_back(ActorOf(id));
			}
		}
		return out;
	}

	RE::Actor* BestFriend(RE::Actor* a_slave)  // A 10325
	{
		const auto* s = Find(a_slave);
		RE::Actor*  best = nullptr;
		float       level = 0.0f;
		for (std::size_t i = 0; s && i < 16; ++i) {
			const int type = s->friendT[i];
			if (s->friends[i] && (type == 0 || type == 5 || type == 8 || type > 10) && s->friendX[i] > level && s->friendX[i] >= 0.84f) {
				level = s->friendX[i];
				best = ActorOf(s->friends[i]);
			}
		}
		return best;
	}

	int FriendType(RE::Actor* a_slave, int a_index)
	{
		const auto* s = Find(a_slave);
		return s && a_index >= 0 && a_index < 16 ? s->friendT[static_cast<std::size_t>(a_index)] : 0;
	}
}
