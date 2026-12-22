#include "ActorInternal.h"
#include "RestInternal.h"

#include "Animator.h"
#include "Captivity.h"
#include "Interactions.h"
#include "Settings.h"
#include "Sex.h"

// The sex and orgy training a captive trainer gives her trainees (DOM_Actor A 6288-6302, 11622-11700, 20817-21310,
// 22231-22660): the states sextraining / fetch_sextrainee / train_trainee and orgytraining / fetch_orgytrainees /
// orgy_trainees, the trainee pickers, and the DOM_Actor natives that enter them (DOM_Keys K 10244 / 10255 DOMDoRapeTrainees /
// DOMDoOrgyTrainees, the thug line DOMThugSlaveSex). The states run from ActorBehaviours' update switch, every
// actorUpdateTimer seconds, as DoM's OnBehaviourUpdate. A slaver of DOM_SlaverManager is no captive: these do nothing for one.
namespace CoD::ActorAlias
{
	namespace
	{
		using C = Shim::Call;

		float Rand() { return Mind::RandomFloat(); }

		bool LocalFree(RE::Actor* a_actor)  // DOM_Actor.canAnimateLocal: no paired DoM animation running
		{
			return a_actor && !ActorAlias::SceneBusy(a_actor);
		}

		bool SexFree(RE::Actor* a_actor)  // canAnimateSexlab
		{
			auto* m = MindOf(a_actor);
			return m && m->aa_canAnimateSexlab();
		}

		// the trainer may act now (the guards at the top of each OnBehaviourUpdate)
		bool Ready(RE::Actor* a_actor) { return SexFree(a_actor) && !InDialogue(a_actor) && LocalFree(a_actor); }

		bool HasReason(Mind::Mind* a_mind)
		{
			// DoM bug, fixed: the pickers compared the int GetNextPunishmentReasonByIndex() with the string "no reason"
			// (A 22295 and every loop after it): the int was cast to a string, so every trainee "had a reason". 0 = none.
			return a_mind && a_mind->GetNextPunishmentReasonByIndex() > 0;
		}

		void LookAt(RE::Actor* a_actor, RE::TESObjectREFR* a_ref)
		{
			if (a_ref) {
				RE::TESObjectREFR* ref = a_ref;
				Pap(a_actor, "SetLookAt", std::move(ref), false);
			} else {
				Pap(a_actor, "ClearLookAt");
			}
		}

		void Face(RE::Actor* a_actor, RE::TESObjectREFR* a_other)  // DOM_Util.FaceActor
		{
			if (a_actor && a_other) {
				const auto d = a_other->GetPosition() - a_actor->GetPosition();
				a_actor->SetHeading(std::atan2(d.x, d.y));
			}
		}

		void Fetch(RE::Actor* a_trainer, RE::Actor* a_trainee)  // MoveTo(trRef, 70 sin, 70 cos): next to the trainee
		{
			const float z = a_trainee->GetAngleZ();
			RE::TESObjectREFR* to = a_trainee;
			Pap(a_trainer, "MoveTo", std::move(to), 70.0f * std::sin(z), 70.0f * std::cos(z), 0.0f, true);
			Face(a_trainer, a_trainee);
		}

		bool Busy(const Slave& s, RE::FormID a_id)  // A 11256 TraineeIsBusy
		{
			return a_id && (s.trainee == a_id || s.trainee2 == a_id || s.trainee3 == a_id);
		}

		// the trainee is still this trainer's and loaded (actor_trainee.akRef == None || GetTrainer() != self)
		RE::Actor* Own(RE::Actor* a_trainer, RE::FormID a_id)
		{
			auto* t = ActorOf(a_id);
			return t && IsCaptive(t) && Trainer(t) == a_trainer ? t : nullptr;
		}

		// A 22287-22660: the trainee pickers, DoM's loops in order (the first that fits wins)
		struct Pick
		{
			bool        sex{ false };            // the sex pickers also need a trainee free to animate
			RE::FormID  not1{ 0 }, not2{ 0 };  // the trainees already chosen
		};
		RE::Actor* Choose(RE::Actor* a_trainer, const Pick& a_pick, std::initializer_list<std::function<bool(Mind::Mind&)>> a_rules)
		{
			const auto* s = Find(a_trainer);
			if (!s) {
				return nullptr;
			}
			for (const auto& rule : a_rules) {
				for (auto id : s->trainees) {
					auto* t = ActorOf(id);
					auto* tm = MindOf(t);
					if (!t || !tm || id == a_pick.not1 || id == a_pick.not2 || !Together(a_trainer, t, 10000.0f)) {
						continue;
					}
					if (a_pick.sex && (!tm->aa_canAnimateSexlab() || !LocalFree(t))) {
						continue;
					}
					if (rule(*tm)) {
						return t;
					}
				}
			}
			return nullptr;
		}

		// A 22383 GetNextTraineeForSex / 22479 GetSupplementaryTraineeForSex1 / 22575 ...Sex2: the same loops, the trainees
		// already chosen left out
		RE::Actor* NextForSex(RE::Actor* a_trainer, RE::Actor* a_not1 = nullptr, RE::Actor* a_not2 = nullptr)
		{
			using M = Mind::Mind;
			const Pick pick{ true, a_not1 ? a_not1->GetFormID() : 0, a_not2 ? a_not2->GetFormID() : 0 };
			return Choose(a_trainer, pick,
				{ [](M& m) { return Rand() < 0.5f && HasReason(&m) && m.submission() < Rand() * 70.0f; },
					[](M& m) { return HasReason(&m) && m.sex_training() < Rand() * 70.0f; },
					[](M& m) { return m.sex_training() < 100.0f && HasReason(&m) && Rand() < 0.5f; }, [](M& m) { return m.submission() < Rand() * 70.0f; },
					[](M& m) { return m.sex_training() < Rand() * 99.0f; }, [](M& m) { return m.sex_training() < 100.0f && Rand() < 0.5f; },
					[](M& m) { return m.sex_training() < 100.0f; } });
		}

		// the scene tag of a trainee: what she is least trained in (A 20866)
		std::string Tag(Mind::Mind& a_trainee)
		{
			const float oral = a_trainee.oral_training(), anal = a_trainee.anal_training(), vaginal = a_trainee.vaginal_training();
			if (oral > anal && vaginal > anal) {
				return "Anal";
			}
			if (vaginal > oral && anal > oral) {
				return "Oral";
			}
			return "Vaginal";
		}

		std::string Title(RE::Actor* a_actor)
		{
			auto* m = MindOf(a_actor);
			return (m ? m->getTitle() + " " : std::string{}) + ActorName(a_actor);
		}

		void MasturbateTrainees(RE::Actor* a_trainer)  // A 11669: the pose by her sex training
		{
			auto* s = Find(a_trainer);
			bool  any = false;
			for (auto id : s ? s->trainees : std::vector<RE::FormID>{}) {
				auto* t = ActorOf(id);
				auto* tm = MindOf(t);
				if (!t || !tm || Busy(*s, id) || StateOf(t) == State::Masturbate || !CanMove(t)) {
					continue;
				}
				const float training = tm->sex_training();
				const float x = Rand();
				PanelMasturbate(t, training > 80.0f && x > 0.6f ? 2 : training > 50.0f && x > 0.4f ? 1 : 0);  // laying / kneeling / standing
				any = true;
			}
			if (auto* m = MindOf(a_trainer); m && any) {
				m->CheckAndRegisterKink(105, 0.5f);  // "humiliating slaves"
			}
		}

		void MasturbateOrRestrain(RE::Actor* a_trainer)  // A 11622 MasturbateOrRestrainTrainees
		{
			auto* s = Find(a_trainer);
			if (!s) {
				return;
			}
			bool masturbating = false, tying = false;
			const auto trainees = s->trainees;
			for (auto id : trainees) {
				auto* t = ActorOf(id);
				auto* tm = MindOf(t);
				if (!t || !tm || Busy(*s, id) || !CanMove(t)) {
					continue;
				}
				const float sub = (tm->resignation() + tm->submission()) / 2.0f;
				if (sub > 50.0f * Rand() + 50.0f && tm->sex_training() < 100.0f * Rand()) {
					if (StateOf(t) != State::Masturbate) {
						PanelMasturbate(t, 1);  // A 11866 MasturbateTrainee
						masturbating = true;
					}
				} else {
					Captivity::TieUp(t, "secured by her trainer");  // A 11803 SecureTrainee
					tying = true;
				}
			}
			for (auto id : trainees) {  // the ones that are neither masturbating nor tied
				auto* t = ActorOf(id);
				if (t && IsCaptive(t) && !Busy(*s, id) && StateOf(t) != State::Masturbate && !Registry::In(t, "DOMHasRestrains") && CanMove(t)) {
					Captivity::TieUp(t, "secured by her trainer");
					tying = true;
				}
			}
			auto* m = MindOf(a_trainer);
			if (m && masturbating) {
				m->CheckAndRegisterKink(105, 0.5f);  // "humiliating slaves"
			}
			if (m && tying) {
				m->CheckAndRegisterKink(103, 0.5f);  // "tying-up slaves"
			}
		}

		void TrainersRound(RE::Actor* a_trainer)  // the first update of sextraining / orgytraining (A 21016 / 21330)
		{
			const auto* s = Find(a_trainer);
			if (!s || s->trainees.size() <= 1) {
				return;
			}
			const bool masturbate = Toggle("PunishMasturbateToggle"), restrain = Toggle("PunishRestrainToggle");
			if (masturbate && restrain) {
				MasturbateOrRestrain(a_trainer);
			} else if (masturbate) {
				MasturbateTrainees(a_trainer);
			} else if (restrain) {
				SecureTraineesOf(a_trainer, 0);
			}
		}

		// the Enter* of the training (A 22231-22285)
		void EnterOne(RE::Actor* a_trainer, RE::Actor* a_trainee, State a_state, const char* a_why)
		{
			if (!a_trainee) {
				EnterWait(a_trainer);
				return;
			}
			Ensure(a_trainer).trainee = a_trainee->GetFormID();
			Enter(a_trainer, a_state, a_why);
		}

		void EnterOrgy(RE::Actor* a_trainer, RE::Actor* a_t1, RE::Actor* a_t2, RE::Actor* a_t3, State a_state, const char* a_why)
		{
			auto& s = Ensure(a_trainer);
			if (a_t1 && a_t2) {
				s.trainee = a_t1->GetFormID();
				s.trainee2 = a_t2->GetFormID();
				s.trainee3 = a_t3 ? a_t3->GetFormID() : 0;
				Enter(a_trainer, a_state, a_why);
			} else if (!a_t1 && !a_t2) {
				EnterWait(a_trainer);
			} else {
				Enter(a_trainer, State::SexTraining, "orgy: not enough trainees");
			}
		}
	}

	RE::Actor* NextTraineeForPunishment(RE::Actor* a_trainer)  // A 22287
	{
		using M = Mind::Mind;
		return Choose(a_trainer, Pick{},
			{ [](M& m) { return Rand() < 0.5f && HasReason(&m) && m.resignation() < Rand() * 70.0f; },
				[](M& m) { return HasReason(&m) && m.total_training() < Rand() * 70.0f; },
				[](M& m) { return m.total_training() < 100.0f && HasReason(&m) && Rand() < 0.5f; }, [](M& m) { return m.resignation() < Rand() * 70.0f; },
				[](M& m) { return m.total_training() < Rand() * 99.0f; }, [](M& m) { return m.total_training() < 100.0f && Rand() < 0.5f; },
				[](M& m) { return m.total_training() < 100.0f; } });
	}

	void TrainingStart(RE::Actor* a_actor, Slave& s, State a_state)
	{
		auto*      m = MindOf(a_actor);
		const auto title = Title(a_actor);
		switch (a_state) {
		case State::SexTraining:  // A 20986
		case State::OrgyTraining:  // A 21273
			Notify(a_actor, title + (a_state == State::SexTraining ? " will train slaves in the sexual arts" : " will train slaves in orgies"));
			Calm(a_actor);
			Registry::SetRank(a_actor, "DOMActionTraining", a_state == State::SexTraining ? 1 : 11);  // waiting for a decision
			s.trainee = s.trainee2 = s.trainee3 = 0;
			s.cycle = 0;
			break;
		case State::FetchSexTrainee:    // A 20906
		case State::FetchOrgyTrainees:  // A 21157
		{
			Registry::SetRank(a_actor, "DOMActionTraining", a_state == State::FetchSexTrainee ? 2 : 12);  // fetching
			auto* t = ActorOf(s.trainee);
			if (t) {
				Notify(a_actor, title + " will fetch " + ActorName(t));
				LookAt(a_actor, t);
				LookAt(t, a_actor);
				ForceTarget(a_actor, t);
				if (CanMove(t) && !Registry::In(t, "DOMIdleNotAllowed")) {
					EnterWait(t);
				}
			}
			if (a_state == State::FetchOrgyTrainees) {
				for (auto id : { s.trainee2, s.trainee3 }) {
					if (auto* other = ActorOf(id); other && CanMove(other) && !Registry::In(other, "DOMIdleNotAllowed")) {
						Enter(other, State::FollowTrainer, "follows her trainer to the orgy");  // EnterFollowTrainer
					}
				}
			}
			s.wait = 0;
			break;
		}
		case State::TrainTrainee:  // A 20817
		case State::OrgyTrainees:  // A 21052
		{
			Registry::SetRank(a_actor, "DOMActionTraining", a_state == State::TrainTrainee ? 3 : 13);  // sex with the slave(s)
			if (auto* t = ActorOf(s.trainee)) {
				Notify(a_actor, title + " will train " + ActorName(t) + (a_state == State::TrainTrainee ? " in the sexual arts" : " with sexual orgies"));
				ForceTarget(a_actor, t);
				LookAt(a_actor, t);
				LookAt(t, a_actor);
			}
			s.timerForWork = 0;  // timer_for_punishing
			s.cycle = 0;
			if (m) {
				m->CheckAndRegisterKink(102, 1.0f);  // "training sex slaves"
			}
			break;
		}
		default:
			break;
		}
	}

	void TrainingEnd(RE::Actor* a_actor, Slave& s, State a_state)
	{
		Registry::Remove(a_actor, "DOMActionTraining");
		if (a_state == State::SexTraining || a_state == State::OrgyTraining) {
			return;
		}
		LookAt(a_actor, nullptr);
		if (a_state == State::TrainTrainee || a_state == State::OrgyTrainees) {  // A 20893 / 21142
			if (auto* t = ActorOf(s.trainee)) {
				Notify(a_actor, Title(a_actor) + " ends punishment of " + ActorName(t));
				if (auto* m = MindOf(a_actor)) {
					m->TrainSexTrainer();
				}
			}
			s.trainee = 0;
			if (a_state == State::OrgyTrainees) {
				s.trainee2 = s.trainee3 = 0;
			}
		}
	}

	void TrainingUpdate(RE::Actor* a_actor, Slave& s)
	{
		auto* m = MindOf(a_actor);
		switch (s.state) {
		case State::SexTraining:   // A 21006
		case State::OrgyTraining:  // A 21320
		{
			const bool orgy = s.state == State::OrgyTraining;
			if (s.trainees.size() < (orgy ? 2u : 1u)) {
				if (orgy && !s.trainees.empty()) {
					Enter(a_actor, State::SexTraining, "orgy: only one trainee");
				} else {
					EnterWait(a_actor);
				}
				return;
			}
			if (!Ready(a_actor)) {
				return;
			}
			if (s.cycle == 0) {
				s.cycle = 1;
				TrainersRound(a_actor);
				return;
			}
			if (!orgy) {
				EnterOne(a_actor, NextForSex(a_actor), State::FetchSexTrainee, "fetch a trainee for sex training");
				return;
			}
			auto* t1 = NextForSex(a_actor);
			auto* t2 = NextForSex(a_actor, t1);
			RE::Actor* t3 = nullptr;
			if (s.trainees.size() > 2 && Mind::RandomInt(1, 5) > 3) {
				t3 = NextForSex(a_actor, t1, t2);
			}
			EnterOrgy(a_actor, t1, t2, t3, State::FetchOrgyTrainees, "fetch trainees for an orgy");
			break;
		}
		case State::FetchSexTrainee:  // A 20935
		{
			auto* t = Own(a_actor, s.trainee);
			if (!t) {
				s.trainee = 0;
				Enter(a_actor, State::SexTraining, "trainee gone");
				return;
			}
			if (!Ready(a_actor) || !SexFree(t) || InDialogue(t) || !LocalFree(t)) {
				return;
			}
			if (a_actor->GetPosition().GetDistance(t->GetPosition()) < 100.0f) {
				Enter(a_actor, State::TrainTrainee, "trainee reached");
				Face(a_actor, t);
			} else if (s.wait > 4) {
				Fetch(a_actor, t);  // teleport the trainer
			} else {
				++s.wait;
			}
			break;
		}
		case State::FetchOrgyTrainees:  // A 21194
		{
			auto* t1 = Own(a_actor, s.trainee);
			auto* t2 = Own(a_actor, s.trainee2);
			if (!t1 || !t2) {
				// DoM: the missing one is cleared, then EnterTrainOrgyTrainees decides (the other alone: sex training)
				EnterOrgy(a_actor, t1, t2, nullptr, State::OrgyTrainees, "orgy trainee gone");
				return;
			}
			if (!Ready(a_actor)) {
				return;
			}
			for (auto* t : { t1, t2 }) {
				if (!SexFree(t) || InDialogue(t) || !LocalFree(t)) {
					return;
				}
			}
			auto* t3 = s.trainee3 ? Own(a_actor, s.trainee3) : nullptr;
			if (s.trainee3 && !t3) {
				s.trainee3 = 0;
			}
			if (t3 && (!SexFree(t3) || InDialogue(t3) || !LocalFree(t3))) {
				return;
			}
			if (a_actor->GetPosition().GetDistance(t1->GetPosition()) < 100.0f) {
				EnterOrgy(a_actor, t1, t2, t3, State::OrgyTrainees, "orgy trainees reached");
				Face(a_actor, t1);
			} else if (s.wait > 4) {
				Fetch(a_actor, t1);
			} else {
				++s.wait;
			}
			break;
		}
		case State::TrainTrainee:  // A 20847
		case State::OrgyTrainees:  // A 21082
		{
			const bool orgy = s.state == State::OrgyTrainees;
			auto*      t1 = Own(a_actor, s.trainee);
			auto*      t2 = orgy ? Own(a_actor, s.trainee2) : nullptr;
			if (!t1 || (orgy && !t2)) {
				if (orgy) {
					EnterOrgy(a_actor, t1, t2, nullptr, State::OrgyTrainees, "orgy trainee gone");
				} else {
					s.trainee = 0;
					Enter(a_actor, State::SexTraining, "trainee gone");
				}
				return;
			}
			if (!Ready(a_actor)) {
				return;  // also while the scene runs: the trainer is in it
			}
			if (s.timerForWork == 0) {  // start the scene
				auto* tm = MindOf(t1);
				if (!tm || !m) {
					return;
				}
				const auto tag = Tag(*tm);
				m->sex_is_non_consensual = false;
				if (!orgy) {
					// A 20872 actor_trainee.StartPunishingWithTag(akRef, "", "rape", tags): the trainee's rape punishment by her
					// trainer (Interactions picks the scene; the tag only chose one in DoM)
					Interactions::Punish(t1, a_actor, "", "rape");
				} else {
					auto* t3 = s.trainee3 ? Own(a_actor, s.trainee3) : nullptr;
					if (!t3) {
						s.trainee3 = 0;
					}
					// A 21116 / 21118 Anim_SexlabWith3AAA / 4AAAA: the first trainee with the others, the trainer leading
					t3 ? Sex::AnimWithCaptives(t1, { t2, t3, a_actor }, tag, true) : Sex::AnimWithCaptives(t1, { t2, a_actor }, tag, true);
				}
				logger::info("training: {} {:08X} trains {} {:08X}{} ({})", ActorName(a_actor), a_actor->GetFormID(), ActorName(t1), t1->GetFormID(),
					orgy ? " in an orgy" : "", tag);
				s.timerForWork = 1;
				return;
			}
			// the scene is over (the trainer could animate again) - or nothing came back after about 120 updates
			++s.timerForWork;
			if (a_actor->Is3DLoaded() || s.timerForWork > 120) {
				Notify(a_actor, Title(a_actor) + " is done training " + ActorName(t1) + (orgy ? " with sexual orgies" : " in the sexual arts"));
				Enter(a_actor, orgy ? State::OrgyTraining : State::SexTraining, "training done");
			}
			break;
		}
		default:
			break;
		}
	}

	void DefineTraining()
	{
		const auto A = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Actor", a_fn, std::move(a_handler)); };
		const auto self = [](C& c) -> RE::Actor* {
			// a slave master or a recruited slaver (DOMThugSlaveSex A 6288 on a slaver slot; DOM_Keys' trainer menus)
			auto* a = c.SelfActor();
			if (!IsDomActor(a)) {
				if (a) {
					logger::info("training: {:08X} is neither a captive nor a slaver - no training order", a->GetFormID());
				}
				return nullptr;
			}
			return a;
		};
		const auto arg = [](C& c, std::size_t i) { return Rest::Detail::ScriptActor(c, i); };  // a DOM_Actor argument
		A("EnterSexTraining", [self](C& c) {  // A 6288 (DOMThugSlaveSex)
			if (auto* a = self(c)) {
				if (StateOf(a) == State::SexTraining) {
					Notify(a, ActorName(a) + " is already training slaves");
					return;
				}
				Enter(a, State::SexTraining, "order: sex training");
			}
		});
		A("EnterOrgyTraining", [self](C& c) {  // A 6296
			if (auto* a = self(c)) {
				if (StateOf(a) == State::OrgyTraining) {
					Notify(a, ActorName(a) + " is already having an orgy with slaves");
					return;
				}
				Enter(a, State::OrgyTraining, "order: orgy training");
			}
		});
		A("EnterTrainSexTrainees", [self](C& c) { if (auto* a = self(c)) { Enter(a, State::SexTraining, "order: train the trainees"); } });  // K 10244
		A("EnterTrainOrgy", [self](C& c) { if (auto* a = self(c)) { Enter(a, State::OrgyTraining, "order: orgy with the trainees"); } });     // K 10255
		A("EnterTrainSexTrainee", [self, arg](C& c) { if (auto* a = self(c)) { EnterOne(a, arg(c, 0), State::TrainTrainee, "order: train trainee"); } });
		A("EnterFetchSexTrainee", [self, arg](C& c) { if (auto* a = self(c)) { EnterOne(a, arg(c, 0), State::FetchSexTrainee, "order: fetch trainee"); } });
		A("EnterTrainOrgyTrainees", [self, arg](C& c) {
			if (auto* a = self(c)) {
				EnterOrgy(a, arg(c, 0), arg(c, 1), arg(c, 2), State::OrgyTrainees, "order: orgy trainees");
			}
		});
		A("EnterFetchOrgyTrainees", [self, arg](C& c) {
			if (auto* a = self(c)) {
				EnterOrgy(a, arg(c, 0), arg(c, 1), arg(c, 2), State::FetchOrgyTrainees, "order: fetch orgy trainees");
			}
		});
		A("MasturbateOrRestrainTrainees", [self](C& c) { if (auto* a = self(c)) { MasturbateOrRestrain(a); } });
		A("GetNextTraineeForPunishment", [self](C& c) { c.ReturnScript(Rest::Detail::ActorScript(NextTraineeForPunishment(self(c)))); });
		A("GetNextTraineeForSex", [self](C& c) { c.ReturnScript(Rest::Detail::ActorScript(NextForSex(self(c)))); });
		A("GetSupplementaryTraineeForSex1", [self, arg](C& c) { c.ReturnScript(Rest::Detail::ActorScript(NextForSex(self(c), arg(c, 0)))); });
		A("GetSupplementaryTraineeForSex2", [self, arg](C& c) { c.ReturnScript(Rest::Detail::ActorScript(NextForSex(self(c), arg(c, 0), arg(c, 1)))); });
	}
}
