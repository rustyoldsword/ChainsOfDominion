#include "ActorInternal.h"

#include "Captivity.h"
#include "Clothes.h"
#include "Devices.h"
#include "Forms.h"
#include "Mind.h"

// Escapes, calls for help, struggling and the fight-for-player switch of DOM_Actor (A 9398-9810, 13454-13760, 18441,
// 19511-19579) with DoM's settings (RunawayToggle, EscapeToggle, CallForHelpToggle, AlarmToggleRunaway, FriendToggle,
// RivalryToggle). The rolls themselves are the mind's (DOM_Mind.MakeRunAway / MakeRunAwayGang / MakeBreakTieup /
// MakeBreakRestraint / ChanceCallForHelp, ported). Contract: docs-actor-contract.md section 5.
namespace CoD::ActorAlias
{
	namespace
	{
		using C = Shim::Call;
		using B = Registry::Behaviour;

		RE::Actor* Player() { return RE::PlayerCharacter::GetSingleton(); }

		bool HasGag(RE::Actor* a_actor) { return Registry::In(a_actor, "DOMHasMouthGag") || Devices::WornMouthGag(a_actor); }
		bool Leashed(RE::Actor* a_actor) { return Registry::In(a_actor, "DOMIsLeashed") || Devices::WornLeash(a_actor); }

		// DoM's origCrimeFaction (A 9396), kept by Captivity at the capture; nullptr for the DOMPlayerEnemyFaction
		// placeholder (A 9404) - a captive that had no crime faction, or "clean crime faction" on
		RE::TESFaction* OrigCrimeFaction(RE::Actor* a_actor)
		{
			const auto* person = Registry::Find(a_actor);
			return person && person->crimeFaction ? RE::TESForm::LookupByID<RE::TESFaction>(person->crimeFaction) : nullptr;
		}

		// A 9581 SendAssaultAlarmForFaction: the FACTION is alarmed (the guards come), never the slave herself.
		// DoM bug, fixed: the "no witness" test only logged (A 9588-9590); the alarm now needs someone to hear it.
		void AlarmFaction(RE::Actor* a_actor, RE::TESFaction* a_faction)
		{
			auto* m = MindOf(a_actor);
			if (!m || !m->is_player_slave()) {  // A 9582
				return;
			}
			if (!a_faction || a_faction == Forms::Get<RE::TESFaction>("DOMPlayerEnemyFaction")) {
				return;  // A 9585: no alarm for the placeholder
			}
			auto* faction = a_faction;
			bool  witness = false;
			if (auto* tes = RE::TES::GetSingleton()) {
				tes->ForEachReferenceInRange(Player(), 3000.0f, [&](RE::TESObjectREFR* a_ref) {
					auto* other = a_ref ? a_ref->As<RE::Actor>() : nullptr;
					if (other && other != a_actor && !other->IsPlayerRef() && !other->IsDead() && !Registry::IsCaptive(other)) {
						witness = true;
						return RE::BSContainer::ForEachResult::kStop;
					}
					return RE::BSContainer::ForEachResult::kContinue;
				});
			}
			if (!witness) {
				return;
			}
			// A 9593 CrimeFaction.SendAssaultAlarm. The port once called Actor.SendAssaultAlarm on the slave: that put her
			// into combat with the player again and again, so a caught runaway only had combat barks (16.12/17.12).
			Vm::CallNative(faction, "SendAssaultAlarm", Vm::Callback{});
			logger::info("actor alias: {} raises the alarm for {:08X}", ActorName(a_actor), faction->GetFormID());
		}

		// A 9596 TrySendAssaultAlarm. The capture always sets origCrimeFaction (a faction or the placeholder), so DoM's
		// branch for an unset one (A 9608-9614: the current crime faction, else akRef.SendAssaultAlarm on the slave) is
		// never taken - a slave without a remembered crime faction raises no alarm at all (A 9585).
		void SendAlarm(RE::Actor* a_actor)
		{
			auto* m = MindOf(a_actor);
			if (!Toggle("AlarmToggleRunaway") || !m || !m->is_player_slave() || a_actor->IsPlayerRef()) {  // A 9597-9605
				return;
			}
			AlarmFaction(a_actor, OrigCrimeFaction(a_actor));  // A 9607
		}

		// A 9438 TurnOnCrimeFaction: she becomes an enemy of the player
		void TurnOnCrime(RE::Actor* a_actor)
		{
			a_actor->GetActorRuntimeData().boolBits.reset(RE::Actor::BOOL_BITS::kPlayerTeammate);
			a_actor->formFlags &= ~static_cast<std::uint32_t>(RE::TESObjectREFR::RecordFlags::kIgnoreFriendlyHits);
			for (const char* f : { "DunPlayerAllyFaction", "dunPrisonerFaction" }) {
				if (auto* faction = Forms::Get<RE::TESFaction>(f)) {
					Forms::RemoveFaction(a_actor, faction);
				}
			}
			Registry::SetRank(a_actor, "DOMPlayerEnemyFaction", 1);
		}

		// A 9803 TryEscape: a runaway far from her owner is gone.
		// Deviation: DoM dropped the slave silently (ReleaseOrDelete(false): no diary line, no "Released" event, A 1296);
		// the release here is Captivity's, which gives back the AI values the capture took and tells the diary.
		void TryEscape(RE::Actor* a_actor)
		{
			auto* m = MindOf(a_actor);
			if (!Toggle("EscapeToggle") || !m || !m->is_player_slave()) {
				return;
			}
			Notify(a_actor, ActorName(a_actor) + " has escaped");
			logger::info("actor alias: {} {:08X} escaped", ActorName(a_actor), a_actor->GetFormID());
			m->SetMoodReleased(false);
			Captivity::Release(a_actor, "escaped", false);  // A 1303: not freed (Release set "freed" over it, 16.12)
		}

		void TryRunAwayFriends(RE::Actor* a_actor)  // A 9763
		{
			auto* m = MindOf(a_actor);
			auto* s = Find(a_actor);
			if (!m || !s || !Toggle("FriendToggle") || !Toggle("RunawayToggle") || !m->is_player_slave() || s->isTrainer) {
				return;
			}
			for (std::size_t i = 0; i < s->friends.size(); ++i) {
				auto* friendActor = ActorOf(s->friends[i]);
				auto* fm = MindOf(friendActor);
				if (!friendActor || !fm || !CanRunAway(friendActor) || IsRunningAway(friendActor) || !Together(a_actor, friendActor, 6000.0f)) {
					continue;
				}
				const float x = s->friendX[i];
				if (Mind::RandomFloat() < x) {
					if (fm->MakeRunAwayGang(x)) {
						m->RemoveNextPraiseReason(25);
					} else {
						m->SetNextPraiseReasonSilent(25);
					}
				}
			}
		}

		// A 13705 IsBreakingTieup (with the trainer who catches her)
		bool IsBreakingTieup(RE::Actor* a_actor)
		{
			auto* m = MindOf(a_actor);
			if (!m) {
				return false;
			}
			const bool breaking = m->MakeBreakTieup();
			auto*      trainer = Trainer(a_actor);
			if (breaking && trainer && Together(trainer, a_actor, 2000.0f)) {
				Notify(a_actor, ActorName(a_actor) + " was caught struggling by " + ActorName(trainer));
				m->SetNextPunishmentReasonOnceMessage(7, "tried to struggle");
				// DoM bug, fixed: the trainer's mind was used without a None check (A 13712)
				if (auto* tm = MindOf(trainer)) {
					tm->SetNextPraiseReasonSilent(45);
					tm->CheckAndRegisterKink(108, 1.0f);
				}
			}
			return breaking;
		}

		// A 13746 IsBreakingRestraint
		bool IsBreakingRestraint(RE::Actor* a_actor, bool a_tied)
		{
			auto* m = MindOf(a_actor);
			if (!m || !a_actor->Is3DLoaded() || m->BreakRestraintMoodBase() == 0.0f) {
				return false;
			}
			// Deviation: DOM_Equip.GetMaterialModifier of the cuffs is 1.0 for DoM's rope cuffs here (the only cuffs the
			// tie-up order puts on); no cuffs 0.1 and the furniture / chains 3.0 as in DoM
			const float modifier = !a_tied ? 3.0f : (Captivity::HasCuffs(a_actor) || Devices::WornWrist(a_actor) ? 1.0f : 0.1f);
			return m->MakeBreakRestraint(modifier);
		}

		// A 9620 TryCallForHelp, the part after the roll. DoM's two 2 s waits (A 9718, 9729) and the 2 s before the
		// attack are kept as Later() steps.
		void CallForHelpNow(RE::Actor* a_actor)
		{
			auto*      m = MindOf(a_actor);
			auto*      s = Find(a_actor);
			const auto name = ActorName(a_actor);
			if (!m || !s) {
				return;
			}
			const bool gag = HasGag(a_actor);
			if (s->state == State::WaitInBag) {
				m->SetNextPunishmentReasonForceMessage(6, "is mumbling a faint call for help");
				m->TrainSubmission(2.0f);
				m->TrainResignation(3.0f);
				Event(a_actor, "SS", "CallForHelp", { "inbag" });
				return;
			}
			if (Leashed(a_actor)) {
				if (!gag) {
					m->SetNextPunishmentReasonForceMessage(6, "refrains a call for help as " + m->actorPossessive + " restraints tighten");
					m->TrainHumiliation(5.0f);
				} else {
					m->SetNextPunishmentReasonForceMessage(6, "refrains a faint call for help as " + m->actorPossessive + " restraints tighten");
					m->TrainHumiliation(4.0f);
					m->TrainSubmission(4.0f);
				}
				Event(a_actor, "SS", "CallForHelp", { "leashed" });
				return;
			}
			const bool canMove = CanMove(a_actor);
			if (gag) {
				// DoM bug, fixed: an immobile gagged slave got two messages back to back, the first overwritten (A 9678)
				if (!canMove) {
					m->SetNextPunishmentReasonForceMessage(6, Mind::RandomFloat() * 400.0f < m->PRISM_Toughness() ?
																  "garbles something and tries to get rid of " + m->actorPossessive + " restrains" :
																  std::string("garbles a call for help"));
					m->TrainSubmission(5.0f);
					Event(a_actor, "SS", "CallForHelp", { "mumbles" });
					return;
				}
				if (Mind::RandomFloat() * 200.0f >= m->PRISM_Toughness()) {
					m->SetNextPunishmentReasonForceMessage(6, "is mumbling a call for help");
					m->TrainSubmission(5.0f);
					Event(a_actor, "SS", "CallForHelp", { "mumbles" });
					return;
				}
				m->SetNextPunishmentReasonForceMessage(6, "garbles something and tries to get rid of " + m->actorPossessive + " gag");
			} else {
				m->SetNextPunishmentReasonForceMessage(6, "is yelling for help!");
				Answer(a_actor, "Help", Player());
			}
			if (Registry::In(a_actor, "DOMPlayerEnemyFaction")) {
				SendAlarm(a_actor);
				Event(a_actor, "SS", "CallForHelp", { "yells" });
				return;
			}
			TurnOnCrime(a_actor);
			SendAlarm(a_actor);
			// DoM bug, fixed: the 2 s + 2 s steps went on after the slave was subdued or caught in between, and she charged
			// the player again right after the hit (log 17.12 00:16:34 subdued -> 00:16:37 "charges you"). Each step now
			// stops once she is no longer the player's enemy.
			Later(a_actor, 2.0f, [gag](RE::Actor* a) {
				auto* m2 = MindOf(a);
				if (!m2 || !Registry::In(a, "DOMPlayerEnemyFaction")) {
					return;
				}
				if (!gag) {
					m2->SetNextPunishmentReasonForceMessage(6, "calls for help!");
					Answer(a, "Help", Player());
				} else {
					m2->TrainSubmission(5.0f);
				}
				Later(a, 2.0f, [](RE::Actor* b) {
					auto* m3 = MindOf(b);
					if (!m3 || !Registry::In(b, "DOMPlayerEnemyFaction")) {
						return;
					}
					if (!CanMove(b)) {
						m3->SetNextPunishmentReasonForceMessage(7, "is trying to escape!");
						m3->TrainResignation(5.0f);
						Event(b, "SS", "CallForHelp", { "yells" });
						return;
					}
					// DoM bug, fixed: "charges you" was told before the anger test, also to a slave then "too scared to
					// fight", and aggression stayed 1 after the attack (A 9737-9749)
					auto* av = b->AsActorValueOwner();
					if (m3->IsAngry()) {
						if (av) {
							av->SetActorValue(RE::ActorValue::kAggression, 1.0f);
						}
						Notify(b, ActorName(b) + " charges you trying to earn " + m3->actorPossessive + " freedom!");
						RE::Actor* target = Player();
						Pap(b, "StartCombat", std::move(target));
						Answer(b, "Attack", Player());
						m3->SetNextPunishmentReasonForceMessage(25, "turns toward you to fight!");
						Event(b, "SS", "CallForHelp", { "fights" });
					} else {
						Calm(b);
						Answer(b, "What", Player());
						m3->SetNextPunishmentReasonForceMessage(25, "seems too scared to fight!");
						Event(b, "SS", "CallForHelp", { "yells" });
					}
				});
			});
		}

		void DefineNatives()
		{
			const auto A = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Actor", a_fn, std::move(a_handler)); };
			const auto self = [](C& c) -> RE::Actor* {
				auto* actor = c.SelfActor();
				return IsCaptive(actor) ? actor : nullptr;
			};
			A("TryRunAway", [self](C& c) { auto* a = self(c); c.Return(a && TryRunAway(a, false)); });
			A("TryRunAwayGang", [self](C& c) { auto* a = self(c); c.Return(a && TryRunAway(a, true)); });
			A("TryRunAwayFriends", [self](C& c) { if (auto* a = self(c)) { TryRunAwayFriends(a); } });
			A("TryCallForHelp", [self](C& c) { if (auto* a = self(c)) { TryCallForHelp(a, c.Arg<bool>(0)); } });
			A("TryEscape", [self](C& c) { if (auto* a = self(c)) { TryEscape(a); } });
			A("TrySendAssaultAlarm", [self](C& c) { if (auto* a = self(c)) { SendAlarm(a); } });
			A("SendAssaultAlarmForFaction", [self](C& c) { if (auto* a = self(c)) { AlarmFaction(a, c.Arg<RE::TESFaction*>(0)); } });  // A 9581
			A("TurnOnCrimeFaction", [self](C& c) { if (auto* a = self(c)) { TurnOnCrime(a); } });
			A("TurnOffCrimeFaction", [self](C& c) { if (auto* a = self(c)) { TurnOffCrime(a); } });
			// A 9398 SetCrimeFaction: done by Captivity at the capture (person.crimeFaction = origCrimeFaction)
			A("SetCrimeFaction", [](C&) {});
			A("CleanCrimeFaction", [self](C& c) {  // A 9414 (DOMSlaveCleanCrimeFaction)
				auto* a = self(c);
				if (!a) {
					return;
				}
				if (auto* faction = OrigCrimeFaction(a)) {  // A 9418-9420
					Forms::RemoveFaction(a, faction);
				}
				if (auto* person = Registry::Find(a)) {  // A 9421: origCrimeFaction = the placeholder
					person->crimeFaction = 0;
				}
				Registry::Remove(a, "DOMNoCleanCrimeFaction");  // A 9422
				if (auto* ally = Forms::Get<RE::TESFaction>("DunPlayerAllyFaction"); ally && !Forms::InFaction(a, ally)) {
					Forms::SetFaction(a, ally, 0);  // A 9423
				}
				RE::TESFaction* none = nullptr;
				Pap(a, "SetCrimeFaction", std::move(none));  // A 9424
				logger::info("actor alias: {} {:08X} crime faction cleaned", ActorName(a), a->GetFormID());
			});
			A("GetCrimeFaction", [](C& c) {  // A 9427
				auto* a = c.SelfActor();
				if (a && a->IsPlayerRef()) {  // A 9428-9430
					c.Return(a->GetCrimeFaction());
					return;
				}
				c.Return(a ? OrigCrimeFaction(a) : nullptr);  // A 9432-9435: None for the placeholder
			});
			A("IsBreakingTieup", [self](C& c) { auto* a = self(c); c.Return(a && IsBreakingTieup(a)); });
			A("IsBreakingRestraint", [self](C& c) { auto* a = self(c); c.Return(a && IsBreakingRestraint(a, Registry::Rank(a, "DOMActionTied") == 1)); });
			A("IsBreakingWait", [self](C& c) { auto* a = self(c); c.Return(a && IsBreakingWait(a)); });
			A("IsBreakingWork", [self](C& c) { auto* a = self(c); c.Return(a && IsBreakingWork(a)); });
			A("IsStruggling", [](C& c) { c.Return(IsStruggling(c.SelfActor())); });
			A("CorrectStruggle", [self](C& c) {  // A 13454 (the end of OnHit)
				auto* a = self(c);
				auto* s = Find(a);
				auto* m = MindOf(a);
				if (a && s && m && s->struggling && Registry::In(a, "DOMHasRestrains")) {
					m->SetNextPunishmentReasonSilent(7);
					if (Mind::RandomFloat() < m->MOD_Discipline() * 0.5f) {
						m->TrainForBondage(0.5f);
						m->TrainPose(0.5f);
					}
					s->struggling = false;
					AnimPose(a, *s);
				}
			});
			A("SetCombatStatus", [self](C& c) {
				if (auto* a = self(c)) {
					CombatStatus(a, Registry::Find(a)->behaviour);
				}
			});
			A("CheckCombatStatus", [self](C& c) {  // A 358: a fighting follower sneaks when the player sneaks
				auto* a = self(c);
				auto* m = MindOf(a);
				auto* player = Player();
				if (a && m && m->should_fight_for_player() && !Registry::In(a, "DOMHasRestrains") && a->IsSneaking() != player->IsSneaking()) {
					Pap(a, "StartSneaking");
				}
			});
			A("SetCombatPackageOverride", [self](C& c) { if (auto* a = self(c); a && MindOf(a)) { MindOf(a)->aa_SetCombatPackageOverride(true); } });
			A("UnSetCombatPackageOverride", [self](C& c) { if (auto* a = self(c); a && MindOf(a)) { MindOf(a)->aa_SetCombatPackageOverride(false); } });
			A("SetTraineesToFight", [self](C& c) {  // A 11302
				if (auto* a = self(c)) {
					for (auto id : Ensure(a).trainees) {
						if (auto* tm = MindOf(ActorOf(id))) {
							if (c.Arg<bool>(0) != tm->should_fight_for_player()) {
								c.Arg<bool>(0) ? tm->SetShouldFightForPlayer() : tm->UnsetShouldFightForPlayer();
							}
						}
					}
				}
			});
			A("PushMeAway", [self](C& c) { if (auto* m = MindOf(self(c))) { m->aa_PushMeAway(c.Arg<float>(0)); } });
			A("TripAndFall", [self](C& c) { if (auto* m = MindOf(self(c))) { m->aa_TripAndFall(c.Arg<float>(0)); } });
			A("TripAndFallByLeash", [self](C& c) {  // A 9068
				auto* a = self(c);
				if (auto* m = MindOf(a)) {
					Notify(a, ActorName(a) + " trips and falls as " + m->actorPronoun + " " + m->actorBeVerb + " being pulled by " + m->actorPossessive + " leash");
					m->SetNextPunishmentReasonSilent(31);
					m->TrainForLeash(5.0f);
					m->aa_PushMeAway(0.0f);  // DoM bug, fixed: the leash trip pushed nobody (A 9068)
				}
			});
			A("PulledByLeash", [self](C& c) {  // A 9061
				if (auto* m = MindOf(self(c)); m && Mind::RandomInt(0, 10) == 0) {
					m->TrainForLeash(2.5f);
				}
			});
			A("TryAttackRival", [self](C& c) {  // A 9982
				auto* a = self(c);
				auto* m = MindOf(a);
				auto* rival = MyRival(a);
				if (!a || !m || !rival || !Toggle("RivalryToggle") || !m->is_player_slave() || !m->IsAngry() || InDialogue(a) || InDialogue(rival)) {
					return;
				}
				if (!HasGag(a)) {
					Answer(a, "Attack", rival);
				}
				if (!CanMove(a)) {
					m->SendNotificationFriends(ActorName(a) + " seems annoyed at " + ActorName(rival));
				} else if (m->IsFeelingJealous() && Mind::RandomFloat() > m->MOD_Gentleness()) {
					m->SendNotificationFriends(ActorName(a) + " turns toward " + ActorName(rival) + " to fight");
					RE::Actor* target = rival;
					Pap(a, "StartCombat", std::move(target));
				} else {
					m->SendNotificationFriends(ActorName(a) + " turns angrily towards " + ActorName(rival));
				}
			});
		}
	}

	// ===================================================================================================== shared
	bool CatchRunaway(RE::Actor* a_actor)
	{
		if (!a_actor || !IsRunningAway(a_actor)) {
			return false;
		}
		TurnOffCrime(a_actor);  // DoM bug, fixed: the call for help's enemy state outlived the catch
		EnterFollowPlayerOrTrainer(a_actor);
		logger::info("actor alias: {} {:08X} caught while running away", ActorName(a_actor), a_actor->GetFormID());
		return true;
	}

	void Subdue(RE::Actor* a_actor)  // A 3837-3854 HandleAlarmOnHit, the part on the actors
	{
		if (!a_actor) {
			return;
		}
		TurnOffCrime(a_actor);
		if (const auto* s = Find(a_actor)) {  // A 3845-3852: her rivals stop fighting her too
			for (const RE::FormID id : { s->myRival, s->meRival }) {
				if (auto* rival = ActorOf(id); rival && rival->IsHostileToActor(a_actor)) {
					Forms::StopCombatAlarm(rival);
				}
			}
		}
		logger::info("actor alias: {} {:08X} subdued by a hit", ActorName(a_actor), a_actor->GetFormID());
		// A 3854 CalmActorFast: in DoM it runs several frames after the hit (every Papyrus call on the actor waits for a
		// frame), so it lands after the engine's own reaction to the hit. Here everything above runs in the hit's frame,
		// before that reaction: she stayed hostile, every later hit "subdued" her again instead of punishing the escape,
		// and she ran away again 15 s later until she escaped (owner 19.12, Acheron captive, 7 hits). The calm is repeated
		// a second later, as DoM's timing gives it.
		Later(a_actor, 1.0f, [](RE::Actor* a) {
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (!player || !IsCaptive(a) || IsRunningAway(a) || Registry::In(a, "DOMPlayerEnemyFaction") || !a->IsHostileToActor(player)) {
				return;
			}
			Calm(a);
			logger::info("actor alias: {} {:08X} still hostile 1 s after the hit - calmed again (CalmActorFast)", ActorName(a), a->GetFormID());
		});
	}

		// A 9455 TurnOffCrimeFaction
	void TurnOffCrime(RE::Actor* a_actor)
	{
		if (!a_actor) {
			return;
		}
		auto* m = MindOf(a_actor);
		Registry::Remove(a_actor, "DOMPlayerEnemyFaction");  // A 9460
		RE::TESFaction* none = nullptr;
		Pap(a_actor, "SetCrimeFaction", std::move(none));  // A 9464: other quests may have set one again
		Calm(a_actor);                                      // A 9465 StopCombatAlarm
		// Deviation: DoM does not touch aggression here. The charge at the player (TryCallForHelp) set it to 1, so it goes
		// back to the captive's fighter value: 1 for a slave ordered to fight (RegisterCombatEvents ->
		// UpdateCombatActorValues, M 16084), else 0 (SetPersonality M 1079 / UnregisterCombatEvents M 16075).
		if (auto* av = a_actor->AsActorValueOwner(); av && Registry::IsCaptive(a_actor)) {
			av->SetActorValue(RE::ActorValue::kAggression, m && m->should_fight_for_player() ? 1.0f : 0.0f);
		}
		a_actor->formFlags |= RE::TESObjectREFR::RecordFlags::kIgnoreFriendlyHits;  // A 9467
		Pap(a_actor, "SetNotShowOnStealthMeter", true);                               // A 9469
		if (auto* ally = Forms::Get<RE::TESFaction>("DunPlayerAllyFaction"); ally && !Forms::InFaction(a_actor, ally)) {
			Forms::SetFaction(a_actor, ally, 0);
		}
		if (m && m->is_slave()) {
			if (auto* prisoner = Forms::Get<RE::TESFaction>("dunPrisonerFaction"); prisoner && !Forms::InFaction(a_actor, prisoner)) {
				Forms::SetFaction(a_actor, prisoner, 0);
			}
		}
		// A 9466 SetPlayerTeammate(should_fight_for_player), through SetCombatStatus (A 18441), which also keeps a
		// fighter out of the player's team while her state cannot fight
		CombatStatus(a_actor, Registry::Find(a_actor) ? Registry::Find(a_actor)->behaviour : B::None);
	}

	bool CanRunAway(RE::Actor* a_actor)  // A 219
	{
		const auto* s = Find(a_actor);
		if (!a_actor || !CanMove(a_actor) || (s && (s->state == State::WaitInBag || s->state >= State::JailStand && s->state <= State::JailTravel))) {
			return false;
		}
		if (auto* cell = a_actor->GetParentCell(); cell && cell == Forms::PropAs<RE::TESObjectCELL>("DOM_Core", "AAADOMTestTony")) {
			return false;
		}
		return !Leashed(a_actor);
	}

	bool TryRunAway(RE::Actor* a_actor, bool a_gang)  // A 9501 / 9542
	{
		auto* m = MindOf(a_actor);
		auto* s = Find(a_actor);
		if (!Toggle("RunawayToggle") || !m || !s || !m->is_player_slave() || m->is_player_actor() || IsRunningAway(a_actor)) {
			return false;
		}
		if (!CanRunAway(a_actor)) {
			if (a_gang) {
				s->ticksSinceHelp = 0;
			}
			TryCallForHelp(a_actor, true);
			return false;
		}
		if (auto* trainer = Trainer(a_actor); trainer && Together(trainer, a_actor, 2000.0f)) {
			Notify(a_actor, ActorName(a_actor) + " was caught trying to run away by " + ActorName(trainer));
			if (a_gang) {
				s->ticksSinceHelp = 0;
			}
			TryCallForHelp(a_actor, true);
			if (auto* tm = MindOf(trainer)) {
				tm->SetNextPraiseReasonSilent(45);
				tm->CheckAndRegisterKink(107, 1.0f);
			}
			return false;
		}
		// DoM bug, fixed: the notification, the friends' gang escape and `true` came even when the behaviour setter
		// refused the change (busy, passed out, in a scene, on duty - A 9534 / 9577)
		if (!Enter(a_actor, State::RunningAway, a_gang ? "runs away with a friend" : "runs away")) {
			return false;
		}
		Notify(a_actor, ActorName(a_actor) + " " + m->actorBeVerb + (a_gang ? " running away with " + m->actorPossessive + " friend" : std::string(" trying to run away")));
		if (!a_gang && Toggle("FriendToggle")) {
			TryRunAwayFriends(a_actor);
		}
		return true;
	}

	void TryCallForHelp(RE::Actor* a_actor, bool a_now)  // A 9620
	{
		auto* m = MindOf(a_actor);
		auto* s = Find(a_actor);
		if (!m || !s || IsOnDuty(a_actor) || !m->is_player_slave() || m->is_player_actor() || !Toggle("CallForHelpToggle")) {
			return;
		}
		if (a_now) {
			s->ticksSinceHelp = 0;
		}
		// DoM bug, fixed: with MOD_Anxiety under 0.1 the period (10 * MOD_Anxiety ticks) was 0 and the counter reset on
		// every second call (A 9633); the period is at least 2 ticks here
		if (++s->ticksSinceHelp > 1) {
			const int period = std::max(2, static_cast<int>(10.0f * m->MOD_Anxiety()));
			if (s->ticksSinceHelp >= period) {
				s->ticksSinceHelp = 0;
			}
			return;
		}
		if (m->IsPassedOut() || InDialogue(a_actor) || !Together(a_actor, Player(), 72000.0f)) {
			return;
		}
		if (Mind::RandomFloat() > m->ChanceCallForHelp()) {
			return;
		}
		CallForHelpNow(a_actor);
	}

	bool IsBreakingWait(RE::Actor* a_actor)  // A 13659
	{
		auto* m = MindOf(a_actor);
		if (!m || !m->MakeStopWait()) {
			return false;
		}
		if (auto* trainer = Trainer(a_actor); trainer && Together(trainer, a_actor, 2000.0f)) {
			Notify(a_actor, ActorName(a_actor) + " was caught wandering around by " + ActorName(trainer));
			m->SetNextPunishmentReasonOnceMessage(16, "tried to stop waiting");
			TryCallForHelp(a_actor, false);
			if (auto* tm = MindOf(trainer)) {
				tm->SetNextPraiseReasonSilent(45);
				tm->CheckAndRegisterKink(108, 1.0f);
			}
			return false;
		}
		return true;
	}

	bool IsBreakingWork(RE::Actor* a_actor)  // A 13682
	{
		auto* m = MindOf(a_actor);
		if (!m || !m->MakeStopWork()) {
			return false;
		}
		if (auto* trainer = Trainer(a_actor); trainer && Together(trainer, a_actor, 2000.0f)) {
			Notify(a_actor, ActorName(a_actor) + " was caught taking a break by " + ActorName(trainer));
			m->SetNextPunishmentReasonOnceMessage(30, "tried to stop working");
			TryCallForHelp(a_actor, false);
			if (auto* tm = MindOf(trainer)) {
				tm->SetNextPraiseReasonSilent(45);
				tm->CheckAndRegisterKink(108, 1.0f);
			}
			return false;
		}
		return true;
	}

	// the game-time ladder of the held states (A 19831 tied, 19990 chained, 20144 restrained, 20304 furniture, 21673 jail,
	// 18607 / 19120 without breaking free): she may struggle, and break free
	void StruggleTick(RE::Actor* a_actor, Slave& a_slave, bool a_canBreakFree)
	{
		auto* m = MindOf(a_actor);
		if (!m || !a_actor->Is3DLoaded() || SceneBusy(a_actor) || InDialogue(a_actor)) {
			return;
		}
		if (IsBreakingTieup(a_actor)) {
			if (m->WillObeyBecauseWarned(7, 0.5f) > 0) {
				m->TrainForBondage(0.5f);
				m->TrainPose(0.5f);
			} else if (a_canBreakFree && IsBreakingRestraint(a_actor, Registry::Rank(a_actor, "DOMActionTied") == 1)) {
				m->SetNextPunishmentReasonForceMessage(24, "managed to break free!");
				Captivity::SetCuffs(a_actor, false);  // RemoveCuffs
				if (a_slave.state == State::JailRestrained) {
					Enter(a_actor, State::JailSandbox, "broke free in jail");  // A 21678
				} else {
					EnterWait(a_actor);
					// DoM bug, fixed: restrained_in_furniture went on with its update after the behaviour had changed
					// (no return after MakeRunAway, A 20314)
					m->MakeRunAway();
				}
				return;
			} else {
				m->SetNextPunishmentReasonSilent(7);
				a_slave.timerForPose = GameDays();
				a_slave.struggling = true;
				AnimPose(a_actor, a_slave);
			}
		} else {
			if (m->WillObeyBecauseWarned(7, 0.5f) > 0) {
				m->TrainForDiscipline(0.25f);
				m->TrainPose(0.5f);
			}
			if (a_slave.struggling) {
				a_slave.struggling = false;
				AnimPose(a_actor, a_slave);
			}
		}
		// A 19868: a long quiet wait is praised (pose_threshold, in minutes in the settings)
		if (!a_slave.poseRegistered && GameDays() - a_slave.timerForPose > Setting("PoseThreshold") / 1440.0f) {
			a_slave.poseRegistered = true;
			m->SetNextPraiseReasonSilent(m->is_love_interest() ? 7 : 1);
		}
	}

	// A 383 UpdateIsMovingOnTick: a blindfolded or cuffed slave that runs may trip
	void MovingTick(RE::Actor* a_actor, Slave& a_slave)
	{
		auto* m = MindOf(a_actor);
		if (!m || m->is_player_actor()) {
			return;
		}
		const auto pos = a_actor->GetPosition();
		const bool moving = std::abs(pos.x - a_slave.lastX) > 10.0f || std::abs(pos.y - a_slave.lastY) > 10.0f;
		a_slave.lastX = pos.x;
		a_slave.lastY = pos.y;
		const auto* state = a_actor->AsActorState();
		if (!moving || !state || !(state->IsRunning() || state->IsSprinting())) {
			if (moving && a_slave.idling) {
				a_slave.idling = false;
				ResetPose(a_actor);
			}
			return;
		}
		const auto cuffs = Devices::CuffsOf(a_actor);
		const bool back = cuffs == Devices::Cuffs::Back || cuffs == Devices::Cuffs::BoxTied || cuffs == Devices::Cuffs::Yoke || Registry::In(a_actor, "DOMHasCuffsBack");
		const bool front = cuffs == Devices::Cuffs::Front || cuffs == Devices::Cuffs::Crossed || cuffs == Devices::Cuffs::Armbinder;
		if (Registry::In(a_actor, "DOMHasBlindfold")) {
			const float denominator = back ? 10.0f : front ? 12.5f : 15.0f;
			if (Mind::RandomFloat() * denominator < m->MOD_Panic()) {
				m->aa_TripAndFall(4.0f);
			}
		} else if (back) {
			if (Mind::RandomFloat() * 25.0f < m->MOD_Panic()) {
				m->aa_TripAndFall(2.0f);
			}
		} else if (front) {
			if (Mind::RandomFloat() * 35.0f < m->MOD_Panic()) {
				m->aa_TripAndFall(1.5f);
			}
		}
	}

	// A 19531 running_away.OnBehaviourUpdateGameTime
	void RunningAwayTick(RE::Actor* a_actor, Slave&)
	{
		auto* m = MindOf(a_actor);
		if (!m) {
			return;
		}
		auto* owner = Owner(a_actor);
		if (Leashed(a_actor)) {
			m->SendNotificationAbuse(ActorName(a_actor) + "'s escape wish vanishes as " + m->actorPossessive + " restraints tighten");
			// DoM bug, fixed: the call for help (TurnOnCrime) took the player-ally and prisoner factions away and only a
			// mood swing gave them back, so a runaway caught on the leash stayed hostile and refused dialogue (Skulvar,
			// 08.12); she is a captive again, so the crime faction goes off here
			TurnOffCrime(a_actor);
			EnterFollowPlayerOrTrainer(a_actor);
			return;
		}
		if (!CanRunAway(a_actor)) {
			TryCallForHelp(a_actor, true);
			return;
		}
		auto* trainer = Trainer(a_actor);
		if (!Together(a_actor, owner, 15000.0f) && (!trainer || !Together(trainer, owner, 5000.0f))) {
			// A 19540 SendOrderEquipInventoryForced (port gap, fixed 19.12: the pass of the orders kept a naked slave naked)
			Clothes::EquipForced(a_actor, "proceeds to put " + m->actorPossessive + " clothes on", true);
			TryCallForHelp(a_actor, true);
			TryEscape(a_actor);
			return;
		}
		const auto* state = a_actor->AsActorState();
		const bool  blind = Registry::In(a_actor, "DOMHasBlindfold");
		const bool  handsFree = Devices::CuffsOf(a_actor) == Devices::Cuffs::None && !Registry::In(a_actor, "DOMHasCuffsBack");
		if (state && state->IsRunning()) {
			float mod = blind ? 1.0f : 5.0f;
			if (m->WasWarned(25)) {
				mod *= 0.5f;
			}
			if (Mind::RandomFloat() * mod < m->MOD_Fearfulness()) {
				m->SendNotificationEmotion(ActorName(a_actor) + " panics and trips while running away");
				m->MakeMoodAfraid(1.0f);
				m->aa_PushMeAway(m->MOD_Panic() * 5.0f);
			}
			TryCallForHelp(a_actor, true);
		} else if (blind && handsFree) {
			Devices::TakeBlindfold(a_actor, nullptr);
		} else if (HasGag(a_actor) && handsFree) {
			Devices::TakeGag(a_actor, nullptr);
		} else if (Registry::In(a_actor, "DOMIsNaked") && handsFree) {
			Clothes::EquipForced(a_actor, "stops running to put " + m->actorPossessive + " clothes on", true);  // A 19564
		}
	}

	// A 18441 SetCombatStatus, after every behaviour change: she is a teammate only in a state that may fight and when
	// she was told to fight for the player; else she is calmed
	void CombatStatus(RE::Actor* a_actor, Registry::Behaviour a_behaviour)
	{
		static constexpr State fight[] = { State::OnDuty, State::OnDutyClean, State::OnDutyWork, State::OnDutyOverseer, State::Pose, State::Masturbate,
			State::CleanHouse, State::Work, State::Guard, State::Punishing, State::FetchTrainee, State::PunishTrainee };
		const auto st = StateOf(a_actor);
		bool       canFight = false;
		if (st == State::None) {
			canFight = a_behaviour == B::Wait || a_behaviour == B::Sandbox || a_behaviour == B::Follow;
		} else {
			canFight = std::ranges::find(fight, st) != std::end(fight);
		}
		auto* m = MindOf(a_actor);
		auto& bits = a_actor->GetActorRuntimeData().boolBits;
		if (canFight && m && m->should_fight_for_player()) {
			bits.set(RE::Actor::BOOL_BITS::kPlayerTeammate);
			return;
		}
		bits.reset(RE::Actor::BOOL_BITS::kPlayerTeammate);
		if (!(st == State::Punishing || st == State::PunishTrainee)) {
			Calm(a_actor);
		}
	}

	void DefineEscapes() { DefineNatives(); }
}
