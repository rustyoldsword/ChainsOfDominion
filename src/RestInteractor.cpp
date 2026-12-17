#include "ActorInternal.h"
#include "RestInternal.h"

#include "Bathing.h"
#include "Captivity.h"
#include "Devices.h"
#include "Forms.h"
#include "Personality.h"
#include "Settings.h"
#include "Sex.h"
#include "Util.h"
#include "Vm.h"

// DOM_Interactor's remaining natives (I <line>): the answers of an NPC who is not a captive (flattered, insulted, asked
// for sex: I 829-955), its obedience (I 1001-1150 WillObey / IsObedientNPC / MoodReactionFactor), sex with or between
// actors (I 3226), the vampire kiss (I 1894), the follower helpers (I 640-704), the facet training (I 177-210), arousal
// (I 223), and the getters / setters that take a captive or anyone. A captive goes to its own C++ (the mind, Sex,
// Bathing); an NPC is served here on its faction ranks as DoM did.
// The inspection / grab, the bathers, the hose and the dress / undress of an NPC are RestGrab.cpp's (PORT-NOTES-final.md).
namespace CoD::Rest::Detail
{
	using namespace CoD::ActorAlias;

	namespace
	{
		float Rand() { return Util::RandG1(); }
		float Facet(RE::Actor* a_actor, std::string_view a_name) { return Personality::GetFacetValueByName(a_actor, a_name); }
		std::string Name(RE::Actor* a_actor) { return a_actor ? std::string(a_actor->GetDisplayFullName()) : std::string{}; }

		// DOM_Dialogue.Choose<X>Answer(akRef, akTarget, is_respectful): the voiced answer, through the dialogue natives
		void DialogueAnswer(const char* a_function, RE::Actor* a_speaker, RE::Actor* a_target, bool a_respectful)
		{
			if (auto* home = Forms::Home("DOM_Dialogue"); home && a_speaker) {
				Vm::CallMethod(home, "DOM_Dialogue", a_function, Vm::Callback{}, a_speaker, a_target, a_respectful);
			}
		}

		int Rel(RE::Actor* a_actor, RE::Actor* a_other) { return RelationshipRank(a_actor, a_other); }
		void SetRel(RE::Actor* a_actor, RE::Actor* a_other, int a_rank)
		{
			if (a_actor && a_other) {
				RE::Actor* other = a_other;
				Pap(a_actor, "SetRelationshipRank", std::move(other), static_cast<std::int32_t>(a_rank));
			}
		}

		void TrainNb(RE::Actor* a_actor, const char* a_faction)  // I 210
		{
			const int rank = Registry::Rank(a_actor, a_faction);
			if (rank < 127) {
				Registry::SetRank(a_actor, a_faction, std::max(0, rank) + 1);
			}
		}

		int FactionRank(RE::Actor* a_actor, RE::TESFaction* a_faction) { return a_faction ? Registry::Rank(a_actor, a_faction) : 0; }

		// I 193 GetTrainingValueByFacet
		float TrainingValue(RE::Actor* a_actor, RE::TESFaction* a_faction, std::string_view a_facet, float a_base)
		{
			const float mod = Facet(a_actor, a_facet);
			const float training = std::max(0.0f, static_cast<float>(FactionRank(a_actor, a_faction)));
			if (training >= 100.0f) {
				return a_base > 0.0f ? 0.0f : a_base;
			}
			return (0.1f + 0.9f * (1.0f - training / 100.0f)) * mod * a_base;
		}

		void TrainFacet(RE::Actor* a_actor, RE::TESFaction* a_faction, std::string_view a_facet, float a_base)  // I 177
		{
			if (!a_actor || !a_faction) {
				return;
			}
			int rank = FactionRank(a_actor, a_faction);
			if (rank >= 100) {
				return;
			}
			rank = std::clamp(std::max(0, rank) + static_cast<int>(TrainingValue(a_actor, a_faction, a_facet, a_base)), 0, 100);
			Registry::SetRank(a_actor, a_faction, rank);
		}

		RE::TESFaction* Fac(const char* a_editorID) { return Forms::Get<RE::TESFaction>(a_editorID); }

		// --- the answers of an NPC (I 829-955); the player is the one who talks to them in DoM ---
		void ThanksToFlatter(RE::Actor* t, RE::TESFaction* f, std::string_view facet)  // I 829
		{
			auto* player = Player();
			TrainNb(t, "DOMNbFlatter");
			int rel = Rel(t, player);
			if (rel < 4 && Rand() < Facet(t, facet) && Rand() * 100.0f > static_cast<float>(FactionRank(t, f))) {
				SetRel(t, player, ++rel);
				OrderLine(t, Name(t) + (rel >= 4 ? " has fallen under your charm" : " seems flattered"));
			} else {
				OrderLine(t, Name(t) + " seems flattered");
			}
			DialogueAnswer("ChooseThanksAnswer", t, player, rel >= 4);
		}

		void Offended(RE::Actor* t, RE::Actor* a_other, RE::TESFaction* f, std::string_view facet, const char* a_yes, const char* a_no)  // I 846 / 865 / 917
		{
			const int rel = Rel(t, a_other);
			if (rel < 4 && rel > 0 && Rand() < Facet(t, facet) && Rand() * 100.0f < static_cast<float>(FactionRank(t, f))) {
				SetRel(t, a_other, rel - 1);
				DialogueAnswer("ChooseBadAnswer", t, a_other, rel >= 4);
				OrderLine(t, Name(t) + a_yes);
			} else {
				DialogueAnswer("ChooseWhatAnswer", t, a_other, rel >= 4);
				OrderLine(t, Name(t) + a_no);
			}
		}

		void YesToSex(RE::Actor* t, RE::Actor* a_abuser, RE::TESFaction* f, std::string_view facet)  // I 930
		{
			int rel = Rel(t, a_abuser);
			if (rel < 4 && Rand() < Facet(t, facet) && Rand() * 100.0f > static_cast<float>(FactionRank(t, f))) {
				SetRel(t, a_abuser, ++rel);
				OrderLine(t, Name(t) + (rel >= 4 ? " has fallen under your charm" : " seems abashed"));
			} else {
				OrderLine(t, Name(t) + " seems abashed");
			}
			DialogueAnswer("ChooseYesAnswer", t, a_abuser, rel >= 4);
		}

		void WhatToSex(RE::Actor* t, RE::Actor* a_abuser, RE::TESFaction* f, std::string_view facet1, std::string_view facet2)  // I 947
		{
			// DoM bug, fixed: "rel > 4" can never be true (4 is the highest rank, the lover) and the second facet (0..1)
			// was compared with RandomFloat() * 100 (always above it). A lover says yes; else both facets roll as the first
			if (Rel(t, a_abuser) >= 4 || (Rand() < Facet(t, facet1) && Rand() > Facet(t, facet2) && Rand() * 100.0f > static_cast<float>(FactionRank(t, f)))) {
				YesToSex(t, a_abuser, f, facet1);
			} else {
				Offended(t, a_abuser, f, facet2, " seems disgusted", " seems apprehensive");
			}
		}

		bool IsDevotedNPC(RE::Actor* t)  // I 1060-ish: in love with the player or broken
		{
			return Rel(t, Player()) >= 4 || Registry::In(t, "DOMMoodInlove") || Registry::In(t, "DOMMoodLoyal");
		}
		bool IsScaredToObeyNPC(RE::Actor* t)  // I 1017
		{
			return static_cast<float>(FactionRank(t, Fac("DOMTrainFear"))) >= Rand() * 10.0f + 65.0f || Registry::In(t, "DOMMoodAfraid");
		}
		bool IsObedientNPC(RE::Actor* t)  // I 1001
		{
			return IsDevotedNPC(t) || static_cast<float>(FactionRank(t, Fac("DOMTrainSubmission"))) >= Rand() * 10.0f + 65.0f || Registry::In(t, "DOMMoodBroken") ||
			       Registry::In(t, "DOMMoodShock") || IsScaredToObeyNPC(t);
		}

		float Reaction(float a_facet, float a_trainingPercent) { return a_facet * (1.0f - a_trainingPercent / 100.0f); }

		float MoodReactionFactor(RE::Actor* t)  // I 1027
		{
			if (Registry::In(t, "DOMMoodBroken")) {
				return 0.0f;
			}
			// DoM bug, fixed: the training ranks (0..100) went into GetReactionChance as they were (it expects 0..1), so the
			// factor was negative for any trained NPC and the mood never refused (I 1031-1043)
			const auto rank = [t](const char* f) { return static_cast<float>(std::max(0, Registry::Rank(t, f))); };
			if (Registry::In(t, "DOMMoodAngry")) {
				return Reaction(Facet(t, "independance"), rank("DOMTrainAnger"));
			}
			if (Registry::In(t, "DOMMoodAfraid")) {
				return Reaction(Facet(t, "bravery"), rank("DOMTrainFear"));
			}
			if (Registry::In(t, "DOMMoodAshamed")) {
				return Reaction(Facet(t, "composure"), rank("DOMTrainHumiliation"));
			}
			if (Registry::In(t, "DOMMoodSad")) {
				return Reaction(Facet(t, "recklessness"), rank("DOMTrainResignation"));
			}
			return Reaction(Facet(t, "defiance"), rank("DOMTrainRespect"));
		}

		// I 1054 WillObey for an NPC (a captive asks her mind)
		bool NpcWillObey(RE::Actor* t, RE::Actor* a_abuser, int a_ifacet, int a_itraining, float a_strength, bool a_msg, bool a_chooseNot)
		{
			if (auto* m = MindOf(t)) {
				return m->WillObey(18, a_ifacet, a_itraining, a_strength, a_msg, a_chooseNot);
			}
			const auto name = Name(t);
			(void)a_abuser;
			if (IsObedientNPC(t)) {
				if (IsDevotedNPC(t)) {
					if (a_msg) {
						OrderLine(t, name + " worshipfully listens to " + std::string(Player()->GetDisplayFullName()));
					}
				} else if (IsScaredToObeyNPC(t)) {
					if (a_msg) {
						OrderLine(t, name + " is too afraid to say no");
					}
				} else if (a_msg) {
					OrderLine(t, name + " wouldn't want to discuss your orders and obeys");
				}
				return true;
			}
			const auto  traits = Personality::Ensure(t);
			const std::vector<float> tv(traits.begin(), traits.end());
			// DoM bug, fixed: the negative index branch read -ifacet + 1 instead of -ifacet - 1 (I 1101)
			const float facet = a_ifacet > 0 ? Personality::GetInverseFacetByIndex(a_ifacet - 1, tv) : Personality::GetFacetByIndex(-a_ifacet - 1, tv);
			const char* f = TrainingFactionName(a_itraining);  // DOM_Generator.GetTrainingFactionByIndex
			const float chance = facet * (1.0f - static_cast<float>(std::max(0, Registry::Rank(t, f))) / 100.0f) * a_strength;
			const float x = Mind::Mind::core_bool("randomReactionToggle") ? Rand() : 0.5f;
			if (x > chance) {
				if (Rand() < chance * MoodReactionFactor(t)) {
					OrderLine(t, name + " is not in the mood");
					return false;
				}
				if (a_msg) {
					const bool male = t->GetActorBase() && t->GetActorBase()->GetSex() == RE::SEX::kMale;
					OrderLine(t, name + (Slavers::IsSlaver(t) ? " obeys like a perfect slaver" : male ? " obeys like a good boy" : " obeys like a good girl"));
				}
				return true;
			}
			if (!a_chooseNot) {
				OrderLine(t, name + " reluctantly accepts");
				return true;
			}
			OrderLine(t, name + " won't submit to you");
			return false;
		}

		// I 3226 Interact_Sex
		void InteractSex(RE::Actor* t, RE::Actor* a_abuser, const std::string& a_type, bool a_aggressive, const std::string& a_reason)
		{
			if (!t) {
				return;
			}
			if (!a_abuser) {
				a_abuser = Player();
			}
			if (IsCaptive(t)) {
				Sex::StartSexWith(t, a_abuser, a_type, a_aggressive, a_reason, false);  // A 13240 StartSexWith (asks her first)
				return;
			}
			if (IsCaptive(a_abuser)) {  // A 13230 StartSexOn: the captive takes the NPC
				CallActorScript(a_abuser, "StartSexOn", t, RE::BSFixedString(a_type), a_aggressive, RE::BSFixedString(a_reason));
				return;
			}
			auto* sub = Fac("DOMTrainSubmission");
			if (a_aggressive) {
				WhatToSex(t, a_abuser, sub, "sentimentality", "insensitivity");
				Sex::StartPlain(t, a_abuser, a_type, true);
				return;
			}
			if (!NpcWillObey(t, a_abuser, -15, 19, 1.0f, true, true)) {  // I 1327 WillObeyForSex: WillObey(-15, 19)
				Offended(t, a_abuser, sub, "insensitivity", " seems disgusted", " seems apprehensive");
				return;
			}
			YesToSex(t, a_abuser, sub, "sentimentality");
			Sex::StartPlain(t, a_abuser, a_type, false);
		}

		bool NpcIsVirgin(RE::Actor* t, RE::Actor* a_abuser)  // I 474: same sex -> the "same" status, else the vaginal one (0 = virgin)
		{
			if (!t) {
				return false;
			}
			const auto sexOf = [](RE::Actor* a) {
				auto* m = MindOf(a);
				return m ? m->actorSex : a && a->GetActorBase() ? static_cast<int>(a->GetActorBase()->GetSex()) : 0;
			};
			const bool same = (sexOf(t) % 2) == (sexOf(a_abuser) % 2);
			return Registry::Rank(t, same ? "DOMVirginSame" : "DOMVirginVaginal") <= 0;
		}

		RE::Actor* Target(C& c) { return c.Arg<RE::Actor*>(0); }
		RE::Actor* Abuser(C& c, std::size_t a_index) { return c.Arg<RE::Actor*>(a_index) ? c.Arg<RE::Actor*>(a_index) : Player(); }
	}

	void OrderLine(RE::Actor* a_target, const std::string& a_text)
	{
		if (auto* m = MindOf(a_target)) {
			m->SendNotificationOrder(a_text);
		} else {
			Widget::Show(a_text, false);  // DOM_Core.SendNotificationOrder for an NPC: the order level of the widget
		}
	}

	void NpcIncreaseArousal(RE::Actor* a_target, RE::Actor* a_abuser, float a_amount, std::string_view a_facet)  // I 223
	{
		if (!a_target) {
			return;
		}
		const float mod = static_cast<float>(std::max(0, Registry::Rank(a_target, "DOMFacetSensuality"))) / 200.0f + 0.5f + Facet(a_target, a_facet) / 1000.0f;
		const float trainer = a_abuser ? Mind::SkillModifier(a_abuser, 14) : 1.0f;  // DOM_Core.GetDepraverModifier; 1 = magic
		const float value = a_amount * mod * Mind::Mind::core_num("train_speed_arousal") * trainer / 10.0f;
		auto* sexlab = Forms::Home("DOM_Sexlab");
		if (!sexlab) {
			return;
		}
		const auto id = a_target->GetFormID();
		// DOMSexlab.GetArousalValue then SetArousalValue (the arousal faction of SexLab Aroused / OSL, Sex.cpp)
		Vm::CallMethod(sexlab, "DOM_Sexlab", "GetArousalValue", Vm::OnResult([id, value](RE::BSScript::Variable a_now) {
			auto* t = ActorOf(id);
			auto* home = Forms::Home("DOM_Sexlab");
			if (t && home) {
				Vm::CallMethod(home, "DOM_Sexlab", "SetArousalValue", Vm::Callback{}, t, (a_now.IsFloat() ? a_now.GetFloat() : 0.0f) + value);
			}
		}), a_target);
	}

	void DefineInteractor()
	{
		const auto I = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Interactor", a_fn, std::move(a_handler)); };
		// --- answers (I 829-955) ---
		I("AnswerThanksToFlatter", [](C& c) { ThanksToFlatter(Target(c), c.Arg<RE::TESFaction*>(1), c.Arg<std::string>(2)); });
		I("AnswerBadToFlatter", [](C& c) { Offended(Target(c), Player(), c.Arg<RE::TESFaction*>(1), c.Arg<std::string>(2), " seems offended", " seems uninterested"); });
		I("AnswerSorryToInsult", [](C& c) {
			auto* t = Target(c);
			TrainNb(t, "DOMNbInsult");
			DialogueAnswer("ChooseSorryAnswer", t, Player(), Rel(t, Player()) >= 4);
			OrderLine(t, Name(t) + " seems humbled");
		});
		I("AnswerBadToInsult", [](C& c) {
			TrainNb(Target(c), "DOMNbInsult");
			Offended(Target(c), Player(), c.Arg<RE::TESFaction*>(1), c.Arg<std::string>(2), " seems infuriated", " seems upset");
		});
		I("AnswerNoToSex", [](C& c) { Offended(Target(c), Abuser(c, 1), c.Arg<RE::TESFaction*>(2), c.Arg<std::string>(3), " seems disgusted", " seems apprehensive"); });
		I("AnswerYesToSex", [](C& c) { YesToSex(Target(c), Abuser(c, 1), c.Arg<RE::TESFaction*>(2), c.Arg<std::string>(3)); });
		I("AnswerWhatToSex", [](C& c) { WhatToSex(Target(c), Abuser(c, 1), c.Arg<RE::TESFaction*>(2), c.Arg<std::string>(3), c.Arg<std::string>(4)); });
		for (auto [fn, which, anim, answer] : { std::tuple{ "AnswerNo", "No", "LooseDialogueResponseNegative", "ChooseNoAnswer" },
				 std::tuple{ "AnswerYes", "Yes", "LooseDialogueResponsePositive", "ChooseYesAnswer" }, std::tuple{ "AnswerStrip", "Strip", "", "ChooseStripAnswer" } }) {
			I(fn, [which, anim, answer](C& c) {  // I 878-915: a captive answers through her alias, an NPC through DOM_Dialogue
				auto* t = Target(c);
				auto* abuser = Abuser(c, 2);
				if (IsCaptive(t)) {
					Answer(t, which, abuser);
					return;
				}
				if (!t) {
					return;
				}
				if (*anim) {
					Util::CalmActorFast(t);
					Anim(t, anim);
				}
				DialogueAnswer(answer, t, abuser, Rel(t, abuser) >= 4);
				if (std::string_view(which) == "No" && !(Rand() * 100.0f < static_cast<float>(std::max(0, Registry::Rank(t, "DOMTrainRespect")))) &&
					!(Rand() < Facet(t, "discipline"))) {
					if (auto* idle = Forms::PropAs<RE::TESIdleForm>("DOM_Core", "IdleOffsetArmsCrossedStart");
						idle && Animations::Allowed(t, "IdleOffsetArmsCrossedStart")) {
						Pap(t, "PlayIdle", idle);  // akTarget.PlayIdle(DOMCore.IdleOffsetArmsCrossedStart)
					}
				}
			});
		}

		// --- obedience (I 1001-1335) ---
		I("IsObedientNPC", [](C& c) { c.Return(IsObedientNPC(Target(c))); });
		I("MoodReactionFactor", [](C& c) { c.Return(MoodReactionFactor(Target(c))); });
		I("WillObey", [](C& c) {
			c.Return(NpcWillObey(Target(c), Abuser(c, 1), c.Arg<std::int32_t>(2), c.Arg<std::int32_t>(3), c.Arg<float>(4), c.Arg<bool>(5), c.Arg<bool>(6)));
		});
		I("WillObeyForSex", [](C& c) {  // I 1327: mind.WillObey(21, -15, 19), else WillObey(-15, 19)
			auto* t = Target(c);
			if (auto* m = MindOf(t)) {
				c.Return(m->WillObey(21, -15, 19));
				return;
			}
			c.Return(NpcWillObey(t, Abuser(c, 2), -15, 19, 1.0f, true, true));
		});
		I("GetTrainingValueByFacet", [](C& c) { c.Return(TrainingValue(Target(c), c.Arg<RE::TESFaction*>(1), c.Arg<std::string>(2), c.Arg<float>(3))); });
		I("TrainFactionWithFacetByName", [](C& c) { TrainFacet(Target(c), c.Arg<RE::TESFaction*>(1), c.Arg<std::string>(2), c.Arg<float>(3)); });
		I("IncreaseArousal", [](C& c) { NpcIncreaseArousal(Target(c), c.Arg<RE::Actor*>(1), c.Arg<float>(2), c.Arg<std::string>(3)); });

		// --- scenes (I 1894, 3226) ---
		I("Interact_Sex", [](C& c) { InteractSex(Target(c), c.Arg<RE::Actor*>(2), c.Arg<std::string>(4), c.Arg<bool>(5), c.Arg<std::string>(6)); });
		I("Interact_VampireKiss", [](C& c) {  // I 1894: VampireFeedProxy when installed, else the engine's feed
			auto* t = Target(c);
			auto* vampire = c.Arg<RE::Actor*>(1);
			if (!t || !vampire) {
				return;
			}
			// SKSE.GetPluginVersion("VampireFeedProxy") >= 0: its Papyrus script is there when the plugin is installed
			RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> type;
			if (auto* vm = Vm::Get(); vm && vm->GetScriptObjectType1("vampirefeedproxy", type) && type) {
				Vm::CallStatic("vampirefeedproxy", "VampireFeed", Vm::Callback{}, t, false);
			} else {
				Pap(vampire, "StartVampireFeed", t);
			}
		});
		I("Interact_Bathing", [](C& c) { Bathing::InteractBathing(Target(c), Abuser(c, 2)); });

		// --- getters / setters of an actor with or without an alias (I 263-570, 2342-2392) ---
		I("GetActorMind", [](C& c) {  // the DOM_Mind object of the captive's alias
			auto*                                     a = ScriptActor(c, 0);
			RE::BSTSmartPointer<RE::BSScript::Object> mind;
			if (auto actor = ActorScript(a)) {
				auto* vm = Vm::Get();
				if (vm) {
					vm->FindBoundObject(actor->GetHandle(), "DOM_Mind", mind);
				}
			}
			c.ReturnScript(mind);
		});
		I("GetActorNaked", [](C& c) { c.Return(Registry::In(Target(c), "DOMIsNaked")); });
		I("GetActorSex", [](C& c) {
			auto* a = Target(c);
			const auto* base = a ? a->GetActorBase() : nullptr;
			c.Return(static_cast<std::int32_t>(base ? base->GetSex() : 0));
		});
		I("GetDeceiverModifier", [](C& c) { c.Return(Mind::SkillModifier(Abuser(c, 0), 17)); });
		I("GetDepraverModifier", [](C& c) { c.Return(Mind::SkillModifier(Abuser(c, 0), 14)); });
		I("GetPerfectionismModifier", [](C& c) { c.Return(Facet(Target(c), "perfectionism")); });
		I("GetDirtLevel", [](C& c) { c.Return(static_cast<float>(Bathing::DirtLevel(Target(c)))); });
		I("SetDirtLevel", [](C& c) {
			if (auto* a = Target(c)) {
				const int v = std::clamp(static_cast<int>(c.Arg<float>(2)), 0, 100);
				v > 0 ? Registry::SetRank(a, "DOMDirtiness", v) : Registry::Remove(a, "DOMDirtiness");
			}
		});
		I("GetWetLevel", [](C& c) { c.Return(Bathing::Wetness(Target(c))); });
		I("SetWetLevel", [](C& c) { Bathing::SetWet(Target(c), c.Arg<float>(2)); });
		I("SetIsBathing", [](C& c) {  // I 563: DOMActionBathing (a captive's is_bathing is the same faction)
			if (auto* a = Target(c)) {
				c.Arg<bool>(2) ? Registry::SetRank(a, "DOMActionBathing", 1) : Registry::Remove(a, "DOMActionBathing");
			}
		});
		I("SetAnimateActor", [](C& c) {  // I 2386
			if (auto* a = Target(c)) {
				c.Arg<bool>(2) ? Registry::SetRank(a, "DOMAnimatingFaction", 1) : Registry::Remove(a, "DOMAnimatingFaction");
			}
		});
		I("IsRestrained", [](C& c) {
			auto* a = Target(c);
			c.Return(IsCaptive(a) ? Registry::In(a, "DOMHasRestrains") : Registry::In(a, "DOMActionTied"));
		});
		I("IsBounded", [](C& c) {
			auto* a = Target(c);
			c.Return(Registry::In(a, "DOMActionTied") || (IsCaptive(a) && Devices::WornRestraints(a)));
		});
		I("CheckRestrained", [](C& c) {  // I 432: the restraint comes off before what follows
			auto* a = Target(c);
			if (!a) {
				return;
			}
			if (IsCaptive(a)) {
				if (Registry::In(a, "DOMHasRestrains") || Registry::In(a, "DOMActionTied")) {
					Captivity::Untie(a, "the restraint comes off first");
				}
			} else if (Registry::In(a, "DOMActionTied")) {
				Captivity::UntieStranger(a, c.Arg<bool>(3));
			}
		});
		I("IsAVirgin", [](C& c) {
			auto* t = Target(c);
			auto* abuser = Abuser(c, 2);
			if (auto* m = MindOf(t)) {
				c.Return(m->IsAVirgin(abuser));
				return;
			}
			c.Return(NpcIsVirgin(t, abuser));
		});
		I("IsAVirginNPC", [](C& c) { c.Return(NpcIsVirgin(Target(c), Abuser(c, 1))); });
		I("SendNotificationOrderMaster", [](C& c) {  // I 3283
			auto* t = Target(c);
			auto* m = MindOf(t);
			const auto title = m ? m->GetOwnerTitle() : std::string("Master");
			OrderLine(t, c.Arg<std::string>(2) + title + c.Arg<std::string>(3));
		});
		// I 640-704: a player follower waits (WaitingForPlayer = 1) for the length of an interaction
		const auto follower = [](RE::Actor* a) {
			auto* pf = Forms::PropAs<RE::TESFaction>("DOM_Interactor", "PlayerFollowerFaction");
			auto* cf = Forms::PropAs<RE::TESFaction>("DOM_Interactor", "CurrentFollowerFaction");
			const auto rank = cf ? Forms::FactionRank(a, cf) : std::nullopt;
			return a && ((pf && Forms::InFaction(a, pf)) || (rank && *rank >= 0));
		};
		const auto waitAV = [](RE::Actor* a, bool a_wait) {
			if (auto* av = a ? a->AsActorValueOwner() : nullptr) {
				av->SetActorValue(RE::ActorValue::kWaitingForPlayer, a_wait ? 1.0f : 0.0f);
			}
			if (auto* tweak = Forms::PropAs<RE::TESFaction>("DOM_Interactor", "pTweakWaitingFaction")) {
				a_wait ? Forms::SetFaction(a, tweak, 1) : Forms::RemoveFaction(a, tweak);
			}
		};
		I("SetFollowerPose", [follower, waitAV](C& c) {
			auto* a = Target(c);
			if (!follower(a)) {
				c.Return(false);
				return;
			}
			auto*      av = a->AsActorValueOwner();
			const bool was = av && av->GetActorValue(RE::ActorValue::kWaitingForPlayer) == 1.0f;
			waitAV(a, true);
			c.Return(was);
		});
		I("SetFollowerWait", [follower, waitAV](C& c) { if (auto* a = Target(c); follower(a)) { waitAV(a, c.Arg<bool>(1)); } });
		I("UnsetFollowerPose", [follower, waitAV](C& c) { if (auto* a = Target(c); follower(a)) { waitAV(a, c.Arg<bool>(1)); } });

		// the kiss (ActorExtras' Kiss does the check, answers and training) and the bath sequence (Bathing.cpp: the
		// checks, the undress / redress, the WillObey of the bath): internals with no caller outside DoM's core
		for (const char* fn : { "CheckKissAroused", "CheckKissEnd", "CheckKissOK", "CheckKissZero", "ChooseNotToKiss", "ChooseYesToKiss", "WillObeyForKiss",
				 "ReceiveOralKiss", "ReceiveSensualKiss", "ReceiveVaginalKiss", "CheckBathingDry", "CheckBathingEnd", "WillObeyForBathing", "UnDressBeforeBathing",
				 "ReDressAfterBathing", "PlayJSONIdle", "PlayJSONIdles" }) {
			Shim::Quiet("DOM_Interactor", fn);
		}
	}
}

// DOM_Interactor's NPC side, for the grab (RestGrab.cpp) and the bathers (Bathing.cpp)
namespace CoD::Npc
{
	namespace d = CoD::Rest::Detail;
	bool Obeys(RE::Actor* a_target, RE::Actor* a_abuser, int a_ifacet, int a_itraining, float a_strength, bool a_msg, bool a_chooseNot)
	{
		return d::NpcWillObey(a_target, a_abuser, a_ifacet, a_itraining, a_strength, a_msg, a_chooseNot);
	}
	bool ScaredToObey(RE::Actor* a_target) { return a_target && d::IsScaredToObeyNPC(a_target); }
	bool Devoted(RE::Actor* a_target) { return a_target && d::IsDevotedNPC(a_target); }
	void AnswerYesToSex(RE::Actor* a_target, RE::Actor* a_abuser, const char* a_faction, std::string_view a_facet)
	{
		if (a_target) {
			d::YesToSex(a_target, a_abuser ? a_abuser : d::Player(), d::Fac(a_faction), a_facet);
		}
	}
	void AnswerNoToSex(RE::Actor* a_target, RE::Actor* a_abuser, const char* a_faction, std::string_view a_facet)
	{
		if (a_target) {
			d::Offended(a_target, a_abuser ? a_abuser : d::Player(), d::Fac(a_faction), a_facet, " seems disgusted", " seems apprehensive");
		}
	}
	void TrainFacet(RE::Actor* a_target, const char* a_faction, std::string_view a_facet, float a_base) { d::TrainFacet(a_target, d::Fac(a_faction), a_facet, a_base); }
	void TrainNb(RE::Actor* a_target, const char* a_faction)
	{
		if (a_target) {
			d::TrainNb(a_target, a_faction);
		}
	}
	void IncreaseArousal(RE::Actor* a_target, RE::Actor* a_abuser, float a_amount, std::string_view a_facet) { d::NpcIncreaseArousal(a_target, a_abuser, a_amount, a_facet); }
	void Order(RE::Actor* a_target, const std::string& a_text) { d::OrderLine(a_target, a_text); }
	void Dialogue(const char* a_function, RE::Actor* a_speaker, RE::Actor* a_target)
	{
		if (auto* home = Forms::Home("DOM_Dialogue"); home && a_speaker) {
			Vm::CallMethod(home, "DOM_Dialogue", a_function, Vm::Callback{}, a_speaker, a_target);  // DOM_Dialogue.Choose<X>Answer(akRef, akTarget)
		}
	}
	bool InCity(RE::Actor* a_target)  // DOM_Util.ActorIsInCity: a city or town location
	{
		auto* loc = a_target ? a_target->GetCurrentLocation() : nullptr;
		if (!loc) {
			return false;
		}
		return loc->HasKeywordString("LocTypeCity") || loc->HasKeywordString("LocTypeTown");
	}
}
