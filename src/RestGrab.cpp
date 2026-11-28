#include "ActorInternal.h"
#include "RestInternal.h"

#include "Animator.h"
#include "Api.h"
#include "Clothes.h"
#include "Diary.h"
#include "Personality.h"
#include "Sex.h"
#include "Util.h"

// The body inspection / grab (DOM_Interactor I 1912 Interact_Grab with its checks I 1319-1700 and DOM_Actor A 17416-17646),
// the scene weights and effects of the dual animations (I 321 / 364), the answers of a touched actor (I 1334-1395), and
// DOM_Interactor.DressUpNPC / UnDressNPC (I 497 / 522). The bathers and the hose are Bathing.cpp's.
//
// The grab runs as one native function, as ActorExtras' kiss does: every check is decided at the start, in DoM's order,
// and the scenes DoM played (PlayJSONAnimation(i), some skipped) are played in turn by Animator. Each of DoM's step
// functions is also a native here (they share the code below), so a caller of one step gets DoM's step. What a captive
// "felt" (DOM_Actor local_level_type, the text of the diary's check entry) is kept per captive for the length of one grab.
namespace CoD::Rest::Detail
{
	using namespace CoD::ActorAlias;

	namespace
	{
		float Rand() { return Util::RandG1(); }
		float TellSpeed() { return Mind::Mind::core_num("train_speed_tell"); }
		std::string Possessive(RE::Actor* a_actor)  // DOM_Interactor.GetActorPossessive
		{
			if (auto* m = MindOf(a_actor)) {
				return m->actorPossessive;
			}
			const auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
			return base && base->GetSex() == RE::SEX::kFemale ? "her" : "his";
		}

		// DOM_Actor local_level_type / local_level_punc: what the captive felt, written to the diary at the end
		struct Felt
		{
			std::string type, punc;
		};
		std::unordered_map<RE::FormID, Felt> g_felt;
		Felt& FeltOf(RE::Actor* a_actor) { return g_felt[a_actor ? a_actor->GetFormID() : 0]; }

		Mind::Mind* Captive(RE::Actor* a_actor) { return IsCaptive(a_actor) ? MindOf(a_actor) : nullptr; }

		float NpcRank(RE::Actor* a_actor, const char* a_faction) { return static_cast<float>(Registry::Rank(a_actor, a_faction)); }

		// I 321 GetAnimEffect: how much the actor accepts a dual animation of this kind
		float AnimEffect(RE::Actor* a_target, Mind::Mind* a_mind, int a_type)
		{
			if (!a_mind) {
				if (!Registry::In(a_target, "DOMTrainSubmission")) {
					return 100.0f;
				}
				const float sub = NpcRank(a_target, "DOMTrainSubmission"), fear = NpcRank(a_target, "DOMTrainFear"), anger = NpcRank(a_target, "DOMTrainAnger");
				const float hum = NpcRank(a_target, "DOMTrainHumiliation"), res = NpcRank(a_target, "DOMTrainResignation"), resp = NpcRank(a_target, "DOMTrainRespect");
				switch (a_type) {
				case 0:
					return sub + fear;  // Forced
				case 1:
					return sub + anger;  // Dominant
				case 2:
					return sub + hum;  // Short
				case 3:
					return res + resp;  // Side
				case 4:
					return (hum + res) / 2.0f + anger;  // Long
				case 5:
					return (sub + res) / 2.0f + anger;  // Love
				default:
					return (sub + hum) / 2.0f + anger;
				}
			}
			switch (a_type) {
			case 0:
			case 7:
				return a_mind->GetForcedEffect();  // Forced, Back
			case 1:
			case 8:
				return a_mind->GetdominatedEffect();  // Dominant, Floor
			case 2:
				return a_mind->GetDegradedEffect();  // Short
			case 3:
				return a_mind->GetSubduedEffect();  // Side
			case 4:
				return a_mind->GetObjectifiedEffect();  // Long
			case 5:
				return a_mind->GetTamedEffect();  // Love
			case 6:
				return a_mind->GetSubjugatedEffect();  // Front
			default:
				return a_mind->GetAbusedEffect();
			}
		}

		float AnimWeight(int a_type)  // I 364 GetAnimWeight
		{
			static constexpr float weights[] = { 50.0f, 100.0f, 120.0f, 150.0f, 200.0f, 400.0f, 100.0f, 80.0f, 66.0f };
			return a_type >= 0 && a_type < static_cast<int>(std::size(weights)) ? weights[a_type] : 100.0f;
		}

		// I 1334-1395 WillReceive*: does the touched actor go along with this part of the inspection
		bool WillReceive(RE::Actor* a_target, Mind::Mind* m, std::string_view a_what)
		{
			if (m) {
				if (a_what == "oral") {
					return Rand() < m->MOD_Oral() || Rand() * 100.0f < m->oral_training();
				}
				if (a_what == "sensual") {
					return Rand() * 100.0f < m->PRISM_Sensuality() || Rand() * 100.0f < m->submission();
				}
				if (a_what == "breast") {
					return Rand() * 100.0f < m->PRISM_Submissivity() || Rand() * 100.0f < m->humiliation();
				}
				if (a_what == "vaginal") {
					return Rand() < m->MOD_Vaginal() || Rand() * 100.0f < m->vaginal_training();
				}
				return Rand() < m->MOD_Anal() || Rand() * 100.0f < m->anal_training();
			}
			const auto facet = [a_target](std::string_view a_name) { return Personality::GetFacetValueByName(a_target, a_name); };
			if (a_what == "oral") {
				return Rand() < facet("oral") || Rand() * 100.0f < NpcRank(a_target, "DOMTrainOral");
			}
			if (a_what == "sensual") {
				return Rand() < facet("sentimentality") || Rand() * 100.0f < NpcRank(a_target, "DOMTrainSubmission");
			}
			if (a_what == "breast") {
				return Rand() < facet("ingenuity") || Rand() * 100.0f < NpcRank(a_target, "DOMTrainHumiliation");
			}
			if (a_what == "vaginal") {
				return Rand() < facet("vaginal") || Rand() * 100.0f < NpcRank(a_target, "DOMTrainVaginal");
			}
			return Rand() < facet("anal") || Rand() * 100.0f < NpcRank(a_target, "DOMTrainAnal");
		}

		bool WillReceiveArousal(RE::Actor* a_target, Mind::Mind* m, float a_bonus)  // I 1384
		{
			if (m) {
				return m->IsArousedAfterSex(m->PRISM_Sensuality() / 500.0f + a_bonus);
			}
			return Sex::ArousalValue(a_target) + NpcRank(a_target, "DOMFacetSensuality") / 10.0f + a_bonus * 100.0f > 100.0f;
		}

		// I 1319 WillObeyForGrab
		bool WillObeyForGrab(RE::Actor* a_target, Mind::Mind* m, RE::Actor* a_abuser, float a_x, float a_y)
		{
			const bool chooseNot = Rand() * a_y > a_x;
			if (m) {
				return m->WillObey(36, 12, 2, 1.0f, true, chooseNot);
			}
			return Npc::Obeys(a_target, a_abuser, 12, 2, 1.0f, true, chooseNot);
		}

		void Touch(RE::Actor* a_target, RE::Actor* a_abuser, const char* a_which)  // A ChooseAnswerTouch<which> / DOM_Dialogue for an NPC
		{
			if (IsCaptive(a_target)) {
				Answer(a_target, a_which, a_abuser);
			} else {
				Npc::Dialogue((std::string("ChooseTouch") + a_which + "Answer").c_str(), a_target, a_abuser);
			}
		}

		// --- the steps (I 1398-1676 for anyone, A 17420-17646 for a captive) -------------------------------------------
		void ChooseNo(RE::Actor* t, RE::Actor* a_abuser, const std::string& a_key)  // I 1398 ChooseNotToGrab / A 17420 ChooseNoToGrab
		{
			auto* m = Captive(t);
			if (!m) {
				Npc::AnswerNoToSex(t, a_abuser, "DOMTrainAnger", "ingenuity");
				return;
			}
			Answer(t, "No", a_abuser);
			m->SetNextPunishmentReasonForceMessage(36, "won't let " + m->GetOwnerPronoun() + " touch " + m->actorObjective + " in spite of " +
														   m->GetOwnerPossessive() + " warning");  // "didnt obey"
			m->IncreaseArousal(5.0f, m->MOD_Discipline());
			if (a_abuser && a_abuser->IsPlayerRef()) {
				Diary::NotifyEndCheck(t, false, a_key, "", false);
				Api::ActorEvent(t, "SSSB", "BodyInspection", { Api::Arg::Of(std::string(a_key)), Api::Arg::Of(std::string()), Api::Arg::Of(false) });
			}
		}

		float ChooseYes(RE::Actor* t, RE::Actor* a_abuser)  // I 1406 ChooseYesToGrab (the depraver modifier) / A 17430
		{
			const float mod = Mind::SkillModifier(a_abuser, 14);  // GetDepraverModifier of the abuser (player, captive or NPC)
			auto*       m = Captive(t);
			if (!m) {
				Npc::AnswerYesToSex(t, a_abuser, "DOMTrainRespect", "ingenuity");
				const float amount = TellSpeed() * mod * 0.05f;
				Npc::TrainFacet(t, "DOMTrainSubmission", "manipulation", amount);
				Npc::TrainFacet(t, "DOMTrainHumiliation", "naivety", amount);
				return mod;
			}
			const auto name = ActorName(t);
			if (m->IsScaredToObey()) {
				m->SendNotificationOrder(name + " " + m->actorBeVerb + " too afraid to move away");
			} else if (m->IsDevoted()) {
				m->SendNotificationOrder(name + " gets in position like a good slave");
			} else {
				m->SendNotificationOrder(name + " seems a bit wary of " + m->GetOwnerPronoun() + " as " + m->GetOwnerPronoun() + " approach");
			}
			Answer(t, "Yes", a_abuser);
			m->StartSexualAbuse();
			const float amount = TellSpeed() * mod * 0.05f;
			m->TrainSubmission(amount);
			m->MakeAshamedFor(amount);
			FeltOf(t) = {};
			return mod;
		}

		enum class Part : std::uint8_t { SensualBack, SensualGrab, BreastTouch, BreastGrab, Butt, OralFront, OralBack, OralGrab, Vaginal, Virginity };

		// I 1476-1600 Receive* (anyone) / A 17447-17544 (a captive): the reaction, the training, the arousal; the bonus
		float Receive(RE::Actor* t, RE::Actor* a_abuser, Part a_part, float a_mod)
		{
			auto*       m = Captive(t);
			const auto  name = ActorName(t);
			const auto  possessive = Possessive(t);
			const float speed = TellSpeed() * a_mod;
			const auto  playerPossessive = Mind::Mind::player_GetPlayerPossessive();
			if (!m) {
				switch (a_part) {
				case Part::SensualBack:
					Npc::Dialogue("ChooseTouchBeginAnswer", t, a_abuser);
					Npc::TrainFacet(t, "DOMTrainSubmission", "naivety", speed * 0.025f);
					Npc::TrainFacet(t, "DOMTrainHumiliation", "ingenuity", speed * 0.025f);
					Npc::Order(t, name + " shivers as you tighten your grasp");
					Npc::IncreaseArousal(t, a_abuser, 5.0f, "ingenuity");
					break;
				case Part::SensualGrab:
					Npc::Dialogue("ChooseTouchBeginAnswer", t, a_abuser);
					Npc::TrainFacet(t, "DOMTrainSubmission", "naivety", speed * 0.05f);
					Npc::Order(t, name + " shivers as your hand approaches");
					Npc::IncreaseArousal(t, a_abuser, 5.0f, "naivety");
					break;
				case Part::BreastGrab:
					Npc::Dialogue("ChooseTouchBreastAnswer", t, a_abuser);
					Npc::Order(t, name + "'s pointy nipples stiffen");
					Npc::IncreaseArousal(t, a_abuser, 10.0f, "social boldness");
					break;
				case Part::BreastTouch:
					Npc::Dialogue("ChooseTouchBreastAnswer", t, a_abuser);
					Npc::Order(t, name + "'s nipples perk up");
					Npc::IncreaseArousal(t, a_abuser, 10.0f, "reactivity");
					break;
				case Part::Butt:
					Npc::Dialogue("ChooseTouchButtAnswer", t, a_abuser);
					Npc::TrainFacet(t, "DOMTrainAnal", "anal", 5.0f);
					Npc::Order(t, name + " spontaneously arches " + possessive + " back");
					Npc::IncreaseArousal(t, a_abuser, 5.0f, "anal");
					break;
				case Part::OralFront:
				case Part::OralBack:
				case Part::OralGrab:
					Npc::TrainFacet(t, "DOMTrainOral", "oral", speed * 0.05f);
					Npc::Order(t, name + (a_part == Part::OralFront ? " unconsciously parts " + possessive + " lips" :
										  a_part == Part::OralBack  ? " gasps as your hand approaches " + possessive + " thighs" :
																	  " unconsciously opens " + possessive + " mouth"));
					Npc::IncreaseArousal(t, a_abuser, 5.0f, "oral");
					break;
				case Part::Vaginal:
				{
					Npc::Dialogue("ChooseTouchBaseAnswer", t, a_abuser);
					Npc::TrainFacet(t, "DOMTrainVaginal", "vaginal", 5.0f);
					const auto* base = t->GetActorBase();
					const bool  female = base && base->GetSex() == RE::SEX::kFemale;
					Npc::Order(t, name + (female ? "'s vagina feels nice and warm" : "'s crotch feels stiff and warm"));
					Npc::IncreaseArousal(t, a_abuser, 5.0f, "vaginal");
					break;
				}
				case Part::Virginity:
					Npc::Order(t, name + " certainly feels like a virgin");
					Npc::IncreaseArousal(t, a_abuser, 5.0f, "ingenuity");
					break;
				}
				return 0.05f;
			}
			auto&      felt = FeltOf(t);
			const auto owner = m->GetOwnerPossessive();
			switch (a_part) {
			case Part::SensualBack:
				Answer(t, "TouchBegin", a_abuser);
				m->TrainSubmission(speed * 0.025f);
				m->TrainHumiliation(speed * 0.025f);
				Notify(t, name + " shivers as " + m->GetOwnerPronoun() + " tighten " + owner + " grasp");
				m->IncreaseArousal(5.0f, m->MOD_Ingenuity());
				felt.type = "I started to shiver as soon as " + playerPossessive + " hands touched my body";
				felt.punc = ". Then ";
				break;
			case Part::SensualGrab:
				Answer(t, "TouchBegin", a_abuser);
				m->TrainHumiliation(speed * 0.05f);
				Notify(t, name + " shivers as " + owner + " hand approaches");
				m->IncreaseArousal(5.0f, m->MOD_Naivety());
				felt.type = "I started to shiver as soon as " + playerPossessive + " hands touched my body";
				felt.punc = ". Then ";
				break;
			case Part::BreastTouch:
			case Part::BreastGrab:
				Answer(t, "TouchBreast", a_abuser);
				Notify(t, name + (a_part == Part::BreastTouch ? "'s nipples perk up" : "'s pointy nipples stiffen"));
				m->IncreaseArousal(10.0f, a_part == Part::BreastTouch ? m->MOD_Reactivity() : m->MOD_SocialBoldness());
				felt.type += felt.punc + "my nipples started to point towards " + Mind::Mind::player_GetPlayerObjective();
				felt.punc = ", and ";
				break;
			case Part::Butt:
				Answer(t, "TouchButt", a_abuser);
				m->TrainAnal(speed * 0.05f);
				Notify(t, name + " spontaneously arches " + m->actorPossessive + " back");
				m->IncreaseArousal(5.0f, m->MOD_Anal());
				felt.type += felt.punc + Mind::Mind::player_GetPlayerPronoun() + " put " + playerPossessive +
				             " hands around me, my back arched and I felt my ass stiffening";
				felt.punc = ". ";
				break;
			case Part::OralFront:
			case Part::OralBack:
			case Part::OralGrab:
				m->TrainOral(speed * 0.05f);
				Notify(t, name + (a_part == Part::OralFront ? " unconsciously parts " + m->actorPossessive + " lips" :
								  a_part == Part::OralBack  ? " gasps as " + owner + " hand approaches " + m->actorPossessive + " thighs" :
															  " unconsciously opens " + m->actorPossessive + " mouth"));
				m->IncreaseArousal(5.0f, m->MOD_Oral());
				felt.type += felt.punc + "my mouth opened almost unconscientiously";
				felt.punc = ". ";
				break;
			case Part::Vaginal:
				Answer(t, "TouchBase", a_abuser);
				m->TrainVaginal(speed * 0.05f);
				Notify(t, name + ((m->actorSex % 2) == 0 ? "'s crotch feels stiff and warm" : "'s vagina feels nice and warm"));
				m->IncreaseArousal(5.0f, m->MOD_Vaginal());
				felt.type += felt.punc + "I felt some warmth coming from inside my crotch";
				felt.punc = ", ";
				break;
			case Part::Virginity:
				Notify(t, name + " certainly feels like a virgin");
				m->IncreaseArousal(5.0f, m->MOD_Ingenuity());
				felt.type += felt.punc + " and the movement of " + playerPossessive + " fingers became more and more precise.";
				felt.type += " It was clear " + Mind::Mind::player_GetPlayerPronoun() + " knew I am a virgin.";
				felt.punc = ". ";
				break;
			}
			return 0.05f;
		}

		float CheckKink(RE::Actor* t)  // A 17546 CheckGrabKink
		{
			auto* m = Captive(t);
			if (m && m->HasHiddenKink(72)) {
				m->CheckAndRegisterKink(72, 2.0f);  // "being handled and checked"
				return 0.25f;
			}
			return 0.0f;
		}

		void CheckZero(RE::Actor* t, const std::string& a_key)  // I 1602 / A 17554 CheckGrabZero
		{
			auto* m = Captive(t);
			if (!m) {
				// DoM bug, fixed: the NPC branches of CheckGrabZero and CheckKissZero had each other's line (I 1598 / 1606): a
				// grab said "Kissing an unwilling ...", a kiss "Checking an unwilling ...'s intimate parts"
				Npc::Order(t, "Checking an unwilling " + ActorName(t) + "'s intimate parts ");
				return;
			}
			Notify(t, "Checking " + m->GetMoodNameThirdPerson() + ActorName(t) + "'s intimate parts ");
			auto& felt = FeltOf(t);
			felt.type = a_key == "Front" ? "I felt nothing more than a slight breeze of air." : a_key == "Back" ? "Nothing, I felt absolutely nothing." :
			                                                                                                    "The joke is on " + Mind::Mind::player_GetPlayerObjective() + ", I felt almost nothing.";
		}

		void CheckAroused(RE::Actor* t, RE::Actor* a_abuser)  // I 1620 / A 17565 CheckGrabAroused
		{
			auto* m = Captive(t);
			if (!m) {
				Npc::Dialogue("ChooseArousedAnswer", t, a_abuser);
				Npc::Order(t, ActorName(t) + " cannot hide " + Possessive(t) + " arousal");
				return;
			}
			Answer(t, "Aroused", a_abuser);
			Notify(t, ActorName(t) + " cannot hide " + m->actorPossessive + " arousal");
			auto& felt = FeltOf(t);
			felt.type += felt.punc + "I feel so hot now!";
		}

		void CheckOrgasm(RE::Actor* t, RE::Actor* a_abuser)  // A 17571 CheckGrabOrgasm
		{
			auto* m = Captive(t);
			if (!m) {
				return;
			}
			Answer(t, "Orgasm", a_abuser);
			Notify(t, ActorName(t) + " cannot hide " + m->actorPossessive + " arousal");
			auto& felt = FeltOf(t);
			felt.type += felt.punc + "Then, suddenly, my world exploded and now I just want more of it!";
			Event(t, "SS", "Orgasm", { "grab" });
			Diary::NotifyOrgasm(t, "grab", m->should_be_noorgasm(), m->was_allowed_toorgasm, true);
		}

		void CheckOK(RE::Actor* t)  // A 17579 CheckGrabOK
		{
			if (Captive(t)) {
				FeltOf(t).type += ".";
			}
		}

		void CheckAbuser(RE::Actor* a_abuser)  // A 17583 CheckGrabAbuser (a captive abuser) / DOMCore.TrainSkillDepraver
		{
			if (auto* am = Captive(a_abuser)) {
				am->TrainSkillDepraver(0.5f);
				am->SetNextPraiseReasonSilent(44);    // "being a devoted slaver"
				am->CheckAndRegisterKink(104, 1.0f);  // "breaking slaves"
			} else {
				Mind::TrainSkill(a_abuser, 14, 0.5f);
			}
		}

		void CheckEnd(RE::Actor* t, RE::Actor* a_abuser, const std::string& a_key)  // I 1653 / A 17589 CheckGrabEnd
		{
			CheckAbuser(a_abuser);
			auto* m = Captive(t);
			if (!m) {
				return;
			}
			const auto level = FeltOf(t).type;
			if (a_abuser && a_abuser->IsPlayerRef()) {
				Diary::NotifyEndCheck(t, false, a_key, level, true);
				Api::ActorEvent(t, "SSSB", "BodyInspection", { Api::Arg::Of(std::string(a_key)), Api::Arg::Of(std::string(level)), Api::Arg::Of(false) });
				m->aa_HasChatWith();  // DOM_PlayerAlias.HasChatWith (the jealous lovers nearby: Interactions' hook)
			}
			g_felt.erase(t->GetFormID());
		}

		bool Restrained(RE::Actor* a_actor)  // I IsRestrained
		{
			return IsCaptive(a_actor) ? Registry::In(a_actor, "DOMHasRestrains") : Registry::In(a_actor, "DOMActionTied");
		}

		// I 1912 Interact_Grab (DOM_Actor A 17416, DOM_Keys K 5100 DOMDoNPCGrab*): the body inspection
		void Grab(RE::Actor* t, RE::Actor* a_abuser, const std::string& a_key)
		{
			if (!t) {
				return;
			}
			if (!a_abuser) {
				a_abuser = Player();
			}
			if (!IsCaptive(t) && !IsCaptive(a_abuser)) {
				CoD::Notify("Grab: Diary of Mine needs at least one captive to start an animation");
				return;
			}
			if (Restrained(t)) {
				CoD::Notify("Can not grab a restrained actor");
				return;
			}
			std::string anim;
			int         type;
			if (a_key == "Front") {
				anim = "DOMGrabFront";
				type = 6;
			} else if (a_key == "Back") {
				anim = "DOMGrabBack";
				type = 7;
			} else if (a_key == "Floor") {
				anim = "DOMGrabFloor";
				type = 8;
			} else {
				anim = "DOMGrab" + a_key;
				type = 9;
			}
			// Deviation: DoM took the gags off both actors (UnEquipGag) and the handheld items for the scene; they stay
			auto*       m = Captive(t);
			const float x = AnimEffect(t, m, type);
			const float y = AnimWeight(type);
			// the scene is centred on the captive: DoM's StartJSONAnimation on sl_alias, or on the abuser's alias inverted
			const auto play = [&](std::vector<int> a_scenes) { Animator::PlayScenes(t, a_abuser, anim, false, std::move(a_scenes)); };
			if (!WillObeyForGrab(t, m, a_abuser, x, y)) {
				play({ 0, 1 });
				ChooseNo(t, a_abuser, a_key);
				logger::info("grab: {} {:08X} refused the {} inspection", ActorName(t), t->GetFormID(), a_key);
				return;
			}
			const float      mod = ChooseYes(t, a_abuser);
			float            bonus = 0.0f;
			const int        n = Animator::SceneCount(anim);
			std::vector<int> scenes{ 0 };
			if (WillReceive(t, m, "sensual")) {
				bonus += Receive(t, a_abuser, a_key == "Back" ? Part::SensualBack : Part::SensualGrab, mod);
			}
			scenes.push_back(2);
			if (n > 3 && WillReceive(t, m, "breast")) {
				bonus += Receive(t, a_abuser, a_key == "Front" ? Part::BreastTouch : Part::BreastGrab, mod);
			}
			scenes.push_back(3);
			if (n > 4 && WillReceive(t, m, "anal")) {
				bonus += Receive(t, a_abuser, Part::Butt, mod);
			}
			scenes.push_back(4);
			if (n > 5 && WillReceive(t, m, "oral")) {
				bonus += Receive(t, a_abuser, a_key == "Front" ? Part::OralFront : a_key == "Back" ? Part::OralBack : Part::OralGrab, mod);
			}
			scenes.push_back(5);
			if (n > 6 && WillReceive(t, m, "vaginal")) {
				bonus += Receive(t, a_abuser, Part::Vaginal, mod);
			}
			scenes.push_back(6);
			bool virgin;  // I 474 IsAVirgin: the same-sex status for a partner of her sex, else the vaginal one (0 = virgin)
			if (m) {
				virgin = m->IsAVirgin(a_abuser);
			} else {
				const auto sexOf = [](RE::Actor* a) {
					auto* am = MindOf(a);
					return am ? am->actorSex : a && a->GetActorBase() ? static_cast<int>(a->GetActorBase()->GetSex()) : 0;
				};
				virgin = Registry::Rank(t, (sexOf(t) % 2) == (sexOf(a_abuser) % 2) ? "DOMVirginSame" : "DOMVirginVaginal") <= 0;
			}
			if (virgin) {
				bonus += Receive(t, a_abuser, Part::Virginity, mod);
				scenes.push_back(7);
			}
			bonus += CheckKink(t);
			std::string outcome;
			if (bonus <= 0.0f) {
				scenes.push_back((m ? m->IsDevoted() : Npc::Devoted(t)) ? 8 : 9);
				CheckZero(t, a_key);
				outcome = "nothing";
			} else if (WillReceiveArousal(t, m, bonus)) {
				if (m && m->IsOrgasmingAfterArousal((m->MOD_SocialBoldness() + bonus) * 0.2f)) {
					CheckOrgasm(t, a_abuser);
					scenes.push_back(10);
					outcome = "orgasm";
				} else {
					CheckAroused(t, a_abuser);
					scenes.push_back(9);
					outcome = "aroused";
				}
			} else {
				CheckOK(t);
				scenes.push_back(9);
				outcome = "ok";
			}
			for (int i = 11; i < n; ++i) {  // PlayJSONAnimations(11, n - 1)
				scenes.push_back(i);
			}
			play(std::move(scenes));
			CheckEnd(t, a_abuser, a_key);
			logger::info("grab: {} {:08X} inspected ({}) by {} - bonus {:.2f}, {}", ActorName(t), t->GetFormID(), a_key, ActorName(a_abuser), bonus, outcome);
		}

		RE::Actor* Abuser(C& c, std::size_t a_index) { return c.Arg<RE::Actor*>(a_index) ? c.Arg<RE::Actor*>(a_index) : Player(); }
	}

	void DefineGrab()
	{
		const auto A = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Actor", a_fn, std::move(a_handler)); };
		const auto I = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Interactor", a_fn, std::move(a_handler)); };
		const auto self = [](C& c) -> RE::Actor* {
			auto* a = c.SelfActor();
			return IsCaptive(a) ? a : nullptr;
		};

		// --- the grab: the whole inspection, then each of its steps (DOM_Interactor: target 0, abuser 2; DOM_Actor: self) ---
		I("Interact_Grab", [](C& c) { Grab(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(2), c.Arg<std::string>(4)); });
		A("Interact_Grab", [self](C& c) { if (auto* a = self(c)) { Grab(a, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1)); } });
		I("WillObeyForGrab", [](C& c) {
			auto* t = c.Arg<RE::Actor*>(0);
			c.Return(t && WillObeyForGrab(t, Captive(t), Abuser(c, 2), c.Arg<float>(3), c.Arg<float>(4)));
		});
		I("ChooseNotToGrab", [](C& c) { if (auto* t = c.Arg<RE::Actor*>(0)) { ChooseNo(t, Abuser(c, 2), c.Arg<std::string>(3)); } });
		A("ChooseNoToGrab", [self](C& c) { if (auto* a = self(c)) { ChooseNo(a, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1)); } });
		I("ChooseYesToGrab", [](C& c) { auto* t = c.Arg<RE::Actor*>(0); c.Return(t ? ChooseYes(t, Abuser(c, 2)) : 0.0f); });
		A("ChooseYesToGrab", [self](C& c) { if (auto* a = self(c)) { ChooseYes(a, c.Arg<RE::Actor*>(0)); } });  // the mod is the caller's (A 17430)
		for (auto [fn, part] : { std::pair{ "ReceiveSensualBack", Part::SensualBack }, std::pair{ "ReceiveSensualGrab", Part::SensualGrab },
				 std::pair{ "ReceiveBreastTouch", Part::BreastTouch }, std::pair{ "ReceiveBreastGrab", Part::BreastGrab }, std::pair{ "ReceiveButtGrab", Part::Butt },
				 std::pair{ "ReceiveOralFront", Part::OralFront }, std::pair{ "ReceiveOralBack", Part::OralBack }, std::pair{ "ReceiveOralGrab", Part::OralGrab },
				 std::pair{ "ReceiveVaginalGrab", Part::Vaginal }, std::pair{ "ReceiveVirginityGrab", Part::Virginity } }) {
			Shim::On("DOM_Interactor", fn, [part](C& c) { auto* t = c.Arg<RE::Actor*>(0); c.Return(t ? Receive(t, Abuser(c, 2), part, c.Arg<float>(3)) : 0.0f); });
		}
		for (auto [fn, part] : { std::pair{ "ReceiveSensualBack", Part::SensualBack }, std::pair{ "ReceiveSensualGrab", Part::SensualGrab },
				 std::pair{ "ReceiveBreastTouch", Part::BreastTouch }, std::pair{ "ReceiveBreastGrab", Part::BreastGrab }, std::pair{ "ReceiveButtGrab", Part::Butt },
				 std::pair{ "ReceiveOralFront", Part::OralFront }, std::pair{ "ReceiveOralBack", Part::OralBack }, std::pair{ "ReceiveOralGrab", Part::OralGrab },
				 std::pair{ "ReceiveVaginalGrab", Part::Vaginal }, std::pair{ "ReceiveVirginityGrab", Part::Virginity } }) {
			Shim::On("DOM_Actor", fn, [part](C& c) {
				auto* a = c.SelfActor();
				c.Return(IsCaptive(a) ? Receive(a, c.Arg<RE::Actor*>(0), part, c.Arg<float>(1)) : 0.0f);
			});
		}
		A("CheckGrabKink", [](C& c) { c.Return(CheckKink(c.SelfActor())); });
		I("CheckGrabZero", [](C& c) { if (auto* t = c.Arg<RE::Actor*>(0)) { CheckZero(t, c.Arg<std::string>(2)); } });
		A("CheckGrabZero", [self](C& c) { if (auto* a = self(c)) { CheckZero(a, c.Arg<std::string>(0)); } });
		I("CheckGrabAroused", [](C& c) { if (auto* t = c.Arg<RE::Actor*>(0)) { CheckAroused(t, Abuser(c, 2)); } });
		A("CheckGrabAroused", [self](C& c) { if (auto* a = self(c)) { CheckAroused(a, c.Arg<RE::Actor*>(0)); } });
		A("CheckGrabOrgasm", [self](C& c) { if (auto* a = self(c)) { CheckOrgasm(a, c.Arg<RE::Actor*>(0)); } });
		I("CheckGrabOK", [](C& c) { CheckOK(c.Arg<RE::Actor*>(0)); });
		A("CheckGrabOK", [self](C& c) { CheckOK(self(c)); });
		A("CheckGrabAbuser", [self](C& c) { if (auto* a = self(c)) { CheckAbuser(a); } });
		I("CheckGrabEnd", [](C& c) { if (auto* t = c.Arg<RE::Actor*>(0)) { CheckEnd(t, Abuser(c, 2), c.Arg<std::string>(4)); } });
		A("CheckGrabEnd", [self](C& c) {  // A 17589: the captive's part only (the abuser's is CheckGrabAbuser)
			auto* a = self(c);
			auto* m = MindOf(a);
			if (!m) {
				return;
			}
			auto*      abuser = c.Arg<RE::Actor*>(0);
			const auto key = c.Arg<std::string>(1);
			const auto level = FeltOf(a).type;
			if (abuser && abuser->IsPlayerRef()) {
				Diary::NotifyEndCheck(a, false, key, level, true);
				Api::ActorEvent(a, "SSSB", "BodyInspection", { Api::Arg::Of(std::string(key)), Api::Arg::Of(std::string(level)), Api::Arg::Of(false) });
				m->aa_HasChatWith();
			}
			g_felt.erase(a->GetFormID());
		});

		// --- the dual animations' effect and weight, the answers of a touched actor (I 321, 364, 1334-1395) ---
		I("GetAnimEffect", [](C& c) {
			auto* t = c.Arg<RE::Actor*>(0);
			c.Return(t ? AnimEffect(t, Captive(t), c.Arg<std::int32_t>(2)) : 100.0f);  // the DOM_Mind argument is the captive's own
		});
		I("GetAnimWeight", [](C& c) { c.Return(AnimWeight(c.Arg<std::int32_t>(0))); });
		for (auto [fn, what] : { std::pair{ "WillReceiveOral", "oral" }, std::pair{ "WillReceiveSensual", "sensual" }, std::pair{ "WillReceiveBreastTouch", "breast" },
				 std::pair{ "WillReceiveVaginal", "vaginal" }, std::pair{ "WillReceiveAnal", "anal" } }) {
			I(fn, [what](C& c) {
				auto* t = c.Arg<RE::Actor*>(0);
				c.Return(t && WillReceive(t, Captive(t), what));
			});
		}
		I("WillReceiveArousal", [](C& c) {
			auto* t = c.Arg<RE::Actor*>(0);
			c.Return(t && WillReceiveArousal(t, Captive(t), c.Arg<float>(2)));
		});

		// --- an NPC's clothes (I 497 / 522): Clothes' NPC pass ---
		I("DressUpNPC", [](C& c) { Clothes::DressNpc(c.Arg<RE::Actor*>(0), false); });
		I("UnDressNPC", [](C& c) { Clothes::DressNpc(c.Arg<RE::Actor*>(0), true); });
	}

	void OnGameGrab() { g_felt.clear(); }
}
