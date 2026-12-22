#include "MindState.h"

#include "Diary.h"
#include "PersonalityData.h"
#include "Settings.h"
#include "Sex.h"

#include <numbers>

// Diary of Mine 8.5.6f DOM_Mind, part 2: the interactions (19938-21212: pricing, comfort, flattery, insults, threats,
// chatting, scolding, praise, punishments), train after event (21212-21757), punishments (17609-17654), the reason
// functions the core part did not need (18631-19853), promises (17393-17609) and the weather (21757). Contract:
// docs-mind2-contract.md. The diary notifications DOM01.DOM04.* call Diary::Notify* where DoM calls them (by the
// player only, as DoM's "akAbuser == PlayerRef"); dropped as in part 1: SendExternalEvent* (mod events), Utility.Wait.
// Sex, arousal and orgasm are MindSex.cpp / Sex.cpp; the "rape" / "sex" branches here start their scene through Sex.
namespace CoD::Mind
{
	namespace
	{
		bool Same(std::string_view a, std::string_view b) { return Personality::Data::Same(a, b); }

		// the actor a DOM04.Notify* call writes for (actor_alias): a captive, never the player's own mind
		RE::Actor* DiaryActor(const Mind& a_mind) { return a_mind.akRef && !a_mind.akRef->IsPlayerRef() ? a_mind.akRef : nullptr; }
		bool       ByPlayer(RE::Actor* a_abuser) { return a_abuser && a_abuser->IsPlayerRef(); }

		std::string Fmt(float a_value) { return std::format("{:.2f}", a_value); }

		// DOM_Util.AddStringsWithComma (117)
		std::string AddStringsWithComma(const std::string& a_s1, const std::string& a_s2) { return a_s1.empty() ? a_s2 : a_s1 + ", " + a_s2; }

		// DOM_Util.DiffAsString: the signed difference for the training trace
		std::string DiffAsString(float a_after, float a_before)
		{
			const float d = a_after - a_before;
			return (d >= 0.0f ? "+" : "") + Fmt(d);
		}
	}

	// ================================================================================================ the aggressor
	Mind* Mind::OtherMind(RE::Actor* a_actor) const
	{
		if (!a_actor || a_actor->IsPlayerRef() || a_actor == akRef) {
			return nullptr;
		}
		return Find(a_actor);
	}

	// The tail of every interaction: the aggressor's mind trains the skill and notes a praise reason and a kink, any
	// other aggressor trains through DOM_Core (the player with skills_difficulty, an NPC by its skill faction).
	void Mind::TrainAggressor(RE::Actor* akAbuser, int a_skill, float a_amount, int a_praise, int a_kink, float a_kinkWeight)
	{
		auto* self = akRef;
		if (auto* other = OtherMind(akAbuser)) {
			switch (a_skill) {
			case 12:
				other->TrainSkillEnforcer(a_amount);
				break;
			case 13:
				other->TrainSkillPersuader(a_amount);
				break;
			case 14:
				other->TrainSkillDepraver(a_amount);
				break;
			case 15:
				other->TrainSkillPredator(a_amount);
				break;
			case 16:
				other->TrainSkillSlaver(a_amount);
				break;
			default:
				other->TrainSkillDeceiver(a_amount);
				break;
			}
			if (a_praise > 0) {
				other->SetNextPraiseReasonSilent(a_praise);
			}
			if (a_kink > 0) {
				other->CheckAndRegisterKink(a_kink, a_kinkWeight);
			}
			Find(self);
			return;
		}
		core_TrainSkill(akAbuser, a_skill, a_amount);
	}

	// ============================================================================================ interactions (19938)
	void Mind::StartPricing(RE::Actor* akAbuser)  // 19940
	{
		abuse_type = "physical";
		const int value = Personality::GetActorPrice(akRef);
		SendNotificationOrder("Checking the value of " + GetMoodNameThirdPerson() + name + ". Value: " + std::to_string(value));
		const float mod = core_GetSlaverModifier(akAbuser);
		TrainAnger(core_num("train_speed_tell") * 0.1f * mod);
		IncreaseArousal(5.0f, MOD_Naivety());
		MakeAshamedFor(core_num("train_speed_tell") * 0.05f * mod);
		CheckAndRegisterKink(70, 0.5f);  // "being put on display"
		if (ByPlayer(akAbuser)) {
			Diary::NotifyEndPricing(DiaryActor(*this), value, true);  // 19952
		}
		set_ticks_since_last_punished(0);
		time_last_abused = GetCurrentGameTime();
		time_last_resilience = time_last_abused;
		TrainAggressor(akAbuser, 16, 0.5f, 45, 107, 1.0f);  // "being a good slaver", "managing slaves"
		logger::info("mind: {} {:08X} priced at {}", name, ref, value);
	}

	int Mind::StartComfortingWith(RE::Actor* akAbuser, std::string type)  // 20279
	{
		int         broken = 0;
		const float mod = core_GetPredatorModifier(akAbuser);
		if (Same(type, "guilt")) {
			abuse_type = "psychological";
			if (!StartGuilt()) {
				SetNextPunishmentReasonForceMessage(17, "doesn't care about " + GetOwnerPossessive() + " guiltful words");  // "didnt listen"
			} else {
				TrainAnger(core_num("train_speed_tell") * 0.2f * MOD_Gentleness() * mod);
				set_number_of_toldoff(number_of_toldoff() + 1);
				SendNotificationAbuse("Pretending to comfort " + GetMoodNameThirdPerson() + name + " with " + type);
				broken = 1;
			}
		} else if (Same(type, "insult")) {
			abuse_type = "psychological";
			if (!StartInsultCrying()) {
				SetNextPunishmentReasonForceMessage(17, "doesn't care about " + GetOwnerPossessive() + " insulting words");
				return 0;
			}
			TrainRespect(core_num("train_speed_tell") * 0.2f * MOD_Inquisitiveness() * mod);
			set_number_of_insult(number_of_insult() + 1);
			SendNotificationAbuse("Pretending to comfort " + GetMoodNameThirdPerson() + name + " with " + type);
			broken = 1;
		} else if (Same(type, "threat")) {
			abuse_type = "psychological";
			if (!StartInsultCrying()) {
				SetNextPunishmentReasonForceMessage(17, "doesn't care about " + GetOwnerPossessive() + " threatening words");
				return 0;
			}
			TrainResignation(core_num("train_speed_tell") * 0.1f * MOD_SumAll() * mod);
			set_number_of_threat(number_of_threat() + 1);
			SendNotificationAbuse("Pretending to comfort " + GetMoodNameThirdPerson() + name + " with " + type);
			broken = 1;
		} else if (Same(type, "pain")) {
			abuse_type = "physical";
			TrainResignation(core_num("train_speed_tell") * 0.1f * mod);
			SendNotificationAbuse("Pretending to comfort " + GetMoodNameThirdPerson() + name + " with " + type);
			StartPunishingByIndex(akAbuser, 4, "pain");  // "crying"
			return 3;
		} else if (Same(type, "rape")) {
			abuse_type = "sexual";
			TrainSubmission(core_num("train_speed_tell") * 0.1f * mod);
			SendNotificationAbuse("Pretending to comfort " + GetMoodNameThirdPerson() + name + " with " + type);
			force_crying_as_punishment_reason = true;
			Sex::AnimSexlab(akRef, akAbuser, "Vaginal", true, "");  // 20325 actor_alias.Anim_Sexlab(akAbuser, "Vaginal", true)
			return 3;
		} else {
			// DoM bug, fixed: DoM noted "doesn't want to be comforted" (M 20329) and set broken = 0, which it already was,
			// then comforted her all the same; a slave who refuses comfort is not comforted
			if (!IsComforted()) {
				SetNextPunishmentReasonForceMessage(17, "doesn't want to be comforted");  // "didnt listen"
				if (ByPlayer(akAbuser)) {
					Diary::NotifyEndComforted(DiaryActor(*this), type, false);  // 20374: DoM wrote the failed comfort too
				}
				return 0;
			}
			if (Same(type, "care")) {
				abuse_type = "psychological";
				if (!StartGuilt()) {
					SetNextPunishmentReasonForceMessage(17, "doesn't care about " + GetOwnerPossessive() + " feelings");
					broken = 0;
				} else {
					const float amount = core_num("train_speed_tell") * 0.1f * MOD_Ease() * mod;
					TrainRespect(amount);
					TrainAnger(amount);
					aa_Anim_GetPlayerHug();
					set_number_of_comfort(number_of_comfort() + 1);
					SendNotificationAbuse("Comforting " + GetMoodNameThirdPerson() + name + " with " + type);
					aa_HasChatWith();
					broken = 2;
				}
			} else {  // "sex"
				abuse_type = "sexual+psychological";
				if (!StartGuilt()) {
					SetNextPunishmentReasonForceMessage(17, "doesn't care about " + GetOwnerPossessive() + " tenderness");
					broken = 0;
				} else {
					TrainHumiliation(core_num("train_speed_tell") * 0.1f * mod);
					SendNotificationAbuse("Comforting " + GetMoodNameThirdPerson() + name + " with " + type);
					Sex::AnimSexlab(akRef, akAbuser, "Vaginal", false, "");  // 20357 actor_alias.Anim_Sexlab(akAbuser, "Vaginal", false)
					broken = 2;
				}
				return broken;
			}
		}
		if (broken > 0) {
			time_last_abused = GetCurrentGameTime();
			time_last_resilience = time_last_abused;
		}
		if (ByPlayer(akAbuser)) {
			Diary::NotifyEndComforted(DiaryActor(*this), type, broken > 0);  // 20374
		}
		TrainAggressor(akAbuser, 15, 0.5f, 47, 100, 1.0f);  // "being a perverted trainer", "taking advantage of slaves"
		return broken;
	}

	std::string Mind::GetBestFlatter()  // 20382
	{
		switch (GetMinimalTraining()) {
		case 0:
			return "sexy";
		case 1:
		case 3:
		case 4:
			return "praise";
		case 2:
			return "dirty";
		default:
			return "romance";
		}
	}

	bool Mind::StartFlatteringWith(RE::Actor* akAbuser, std::string type)  // 20403
	{
		abuse_type = "psychological";
		bool broken = false;
		if (IsBrainwashed()) {
			broken = true;
			aa_HasChatWith();
		}
		const auto refuse = [&](const char* a_words) {
			MakeAngryFor(5.0f);
			SetNextPunishmentReasonForceMessage(17, "does not want to listen to " + GetOwnerPossessive() + " " + a_words);  // "didnt listen"
		};
		if (Same(type, "dirty")) {  // humiliation
			if (!broken && RandomFloat() < MOD_Ingenuity() && RandomFloat() < MOD_SocialBoldness()) {
				broken = true;
			}
			if (!broken) {
				refuse("dirty talk");
			} else {
				IncreaseArousal(10.0f, MOD_SocialBoldness());
				SendNotification(name + " seems aroused by " + GetOwnerPossessive() + " dirty talk");
				set_number_of_flatter(number_of_flatter() + 1);
				TrainAnger(5.0f);
				TrainHumiliation(5.0f);
			}
		} else if (Same(type, "sexy")) {  // submission
			if (!broken && RandomFloat() < MOD_Sincerity() && RandomFloat() < MOD_SocialBoldness()) {
				broken = true;
			}
			if (!broken) {
				refuse("sexy talk");
			} else {
				IncreaseArousal(10.0f, MOD_SocialBoldness());
				SendNotification(name + " seems flattered by " + GetOwnerPossessive() + " sexy talk");
				set_number_of_flatter(number_of_flatter() + 1);
				TrainAnger(5.0f);
				TrainSubmission(5.0f);
			}
		} else if (Same(type, "romance")) {  // respect
			if (!broken && RandomFloat() < MOD_SumAll() && RandomFloat() < MOD_Sentimentality()) {
				broken = true;
			}
			if (!broken) {
				refuse("tender words");
			} else {
				IncreaseArousal(10.0f, MOD_Sentimentality());
				SendNotification(name + " seems flattered by " + GetOwnerPossessive() + " tender words");
				set_number_of_flatter(number_of_flatter() + 1);
				TrainAnger(5.0f);
				TrainRespect(5.0f);
			}
		} else {  // "praise": anger and resignation
			if (!broken && RandomFloat() < MOD_Organization() && RandomFloat() < MOD_Reactivity()) {
				broken = true;
			}
			if (!broken) {
				refuse("kind words");
			} else {
				SendNotification(name + " seems flattered by " + GetOwnerPossessive() + " kind words");
				set_number_of_praise(number_of_praise() + 1);
				TrainAnger(5.0f);
				TrainResignation(3.0f);
				TrainFear(2.0f);
			}
		}
		if (broken) {
			time_last_abused = GetCurrentGameTime();
			time_last_resilience = time_last_abused;
		}
		if (ByPlayer(akAbuser)) {
			Diary::NotifyEndFlatter(DiaryActor(*this), type, broken);  // 20478
		}
		TrainAggressor(akAbuser, 15, 0.5f, 47, 100, 1.0f);  // "being a perverted trainer", "taking advantage of slaves"
		logger::info("mind: {} {:08X} flattered with '{}' in mood {} -> {}", name, ref, type, MoodName(mood_), broken ? "flattered" : "refuses");
		return broken;
	}

	int Mind::GetMinimalTraining()  // 20486
	{
		int   i = 1;
		float x = fear_training();
		if (is_love_interest()) {
			if (humiliation() <= x) {
				i = 2;
				x = humiliation();
			}
			if (submission() <= x) {
				i = 0;
				x = submission();
			}
		}
		if (anger_training() < x) {
			i = 3;
			x = anger_training();
		}
		if (resignation() < x) {
			i = 4;
			x = resignation();
		}
		if (respect_training() < x) {
			i = 5;
			x = respect_training();
		}
		if (x < 100.0f) {
			return i;
		}
		i = 1;
		x = loyal_worship();
		if (is_love_interest()) {
			if (love_admiration() <= x) {
				i = 5;
				x = love_admiration();
			}
			if (love_fascination() <= x) {
				i = 2;
				x = love_fascination();
			}
			if (love_desire() <= x) {
				i = 0;
				x = love_desire();
			}
		}
		if (loyal_absolution() < x) {
			i = 3;
			x = loyal_absolution();
		}
		if (loyal_devotion() < x) {
			i = 4;
		}
		return i;
	}

	std::string Mind::GetBestInsult()  // 20541
	{
		switch (GetMinimalTraining()) {
		case 0:
			return "dominating";
		case 1:
			return "useless";
		case 2:
			return "degrading";
		case 3:
			return "demeaning";
		case 4:
			return "disgrace";
		default:
			return "worthless";
		}
	}

	bool Mind::StartInsultingWith(RE::Actor* akAbuser, std::string type)  // 20562
	{
		abuse_type = "psychological";
		bool broken = IsBrainwashed();
		const auto refuse = [&](const char* a_words) {
			MakeAngryFor(5.0f);
			SetNextPunishmentReasonForceMessage(17, "does not want to listen to " + GetOwnerPossessive() + " " + a_words);  // "didnt listen"
		};
		const auto chance = [&](float a, float b) {
			if (!broken && RandomFloat() < a && RandomFloat() < b) {
				broken = true;
			}
		};
		if (Same(type, "dominating")) {  // submission
			chance(MOD_Greed(), MOD_Humility());
			if (!broken) {
				refuse("insulting words");
			} else {
				SendNotification(name + " seems affected by " + GetOwnerPossessive() + " insulting words");
				set_number_of_insult(number_of_insult() + 1);
				MakeAshamedFor(4.0f);
				TrainSubmission(4.0f);
				IncreaseArousal(5.0f, MOD_Discipline());
			}
		} else if (Same(type, "useless")) {  // fear
			chance(MOD_Dependence(), MOD_Reactivity());
			if (!broken) {
				refuse("threatening");
			} else {
				SendNotification(name + " seems affected by " + GetOwnerPossessive() + " threatening talk");
				set_number_of_toldoff(number_of_toldoff() + 1);
				MakeAfraidFor(4.0f);
				TrainFear(4.0f);
				TrainHumiliation(2.0f);
			}
		} else if (Same(type, "degrading")) {  // humiliation
			chance(MOD_Ingenuity(), MOD_Liveliness());
			if (!broken) {
				refuse("degrading talk");
			} else {
				SendNotification(name + " seems affected by " + GetOwnerPossessive() + " degrading talk");
				set_number_of_insult(number_of_insult() + 1);
				MakeAshamedFor(4.0f);
				TrainHumiliation(4.0f);
				IncreaseArousal(5.0f, MOD_Discipline());
			}
		} else if (Same(type, "demeaning")) {  // anger
			chance(MOD_Impatience(), MOD_Gentleness());
			if (!broken) {
				refuse("hurtful words");
			} else {
				SendNotification(name + " seems affected by " + GetOwnerPossessive() + " hurtful words");
				set_number_of_insult(number_of_insult() + 1);
				MakeAfraidFor(4.0f);
				TrainAnger(4.0f);
				TrainSubmission(2.0f);
			}
		} else if (Same(type, "disgrace")) {  // resignation
			chance(MOD_Dutifulness(), MOD_Organization());
			if (!broken) {
				refuse("disgracing words");
			} else {
				SendNotification(name + " seems affected by " + GetOwnerPossessive() + " disgraceful words");
				set_number_of_insult(number_of_insult() + 1);
				MakeSadFor(4.0f);
				TrainResignation(4.0f);
				TrainRespect(2.0f);
			}
		} else if (Same(type, "worthless")) {  // respect
			chance(MOD_Authority(), MOD_Manipulation());
			if (!broken) {
				refuse("manipulative talk");
			} else {
				SendNotification(name + " seems affected by " + GetOwnerPossessive() + " manipulative talk");
				set_number_of_insult(number_of_insult() + 1);
				MakeSadFor(4.0f);
				TrainRespect(4.0f);
				TrainFear(2.0f);
			}
		}
		if (broken) {
			set_ticks_since_last_punished(0);
			time_last_abused = GetCurrentGameTime();
			time_last_resilience = time_last_abused;
		}
		if (ByPlayer(akAbuser)) {
			Diary::NotifyEndInsult(DiaryActor(*this), type, broken);  // 20665
		}
		TrainAggressor(akAbuser, 14, 0.5f, 46, 105, 0.5f);  // "being a dedicated slaver", "humiliating slaves"
		logger::info("mind: {} {:08X} insulted with '{}' in mood {} -> {}", name, ref, type, MoodName(mood_), broken ? "affected" : "refuses");
		return broken;
	}

	bool Mind::StartInsultCrying()  // 20673
	{
		bool broken = false;
		if (IsBrainwashed()) {
			broken = true;
		} else if (RandomFloat() < MOD_SumAll() || RandomFloat() < MOD_Inquisitiveness()) {
			broken = true;
		}
		if (!broken) {
			MakeAngryFor(5.0f);
			return false;
		}
		ChooseMoodSpontaneousOnTick(0.1f);
		set_ticks_since_last_punished(0);  // obedience boost, equivalent to punishment
		time_last_abused = GetCurrentGameTime();
		time_last_resilience = time_last_abused;
		return true;
	}

	bool Mind::StartThreatening(RE::Actor* akAbuser, std::string the_reason)  // 20695
	{
		abuse_type = "psychological";
		warn_punishment_reason_name = the_reason;
		set_warn_punishment_reason(core_GetJSONPunishmentReasonIndexByName(the_reason));
		set_number_of_threat(number_of_threat() + 1);
		const bool is_success = WillObey(17, 31, 5, 1.0f, false);
		if (is_success) {
			time_last_abused = GetCurrentGameTime();
			time_last_resilience = time_last_abused;
		}
		if (ByPlayer(akAbuser)) {
			Diary::NotifyStartThreat(DiaryActor(*this), the_reason, is_success);  // 20713
		}
		TrainAggressor(akAbuser, 16, 0.5f, 45, 107, 1.0f);  // "being a good slaver", "managing slaves"
		logger::info("mind: {} {:08X} threatened for '{}' (reason {}) in mood {} -> {}", name, ref, the_reason, warn_punishment_reason_, MoodName(mood_),
			is_success ? "obeys" : "defies");
		return is_success;
	}

	void Mind::StartChattingPersonality(RE::Actor* akAbuser, RE::TESFaction* contrl_faction, int itrait, float base_amount)  // 20721
	{
		if (itrait == -1) {
			itrait = RandomInt(0, 5);
		} else if (itrait < 0) {
			itrait = RandomInt(6, 11);
		}
		float hexaco_lvl = 0.0f;
		float hexaco_mod = 0.0f;
		switch (itrait) {
		case 0:
			hexaco_lvl = HEXACO_Honesty(), hexaco_mod = MOD_Humility();
			break;
		case 1:
			hexaco_lvl = HEXACO_Emotionality(), hexaco_mod = MOD_Fearfulness();
			break;
		case 2:
			hexaco_lvl = HEXACO_eXtraversion(), hexaco_mod = MOD_Naivety();
			break;
		case 3:
			hexaco_lvl = HEXACO_Agreeableness(), hexaco_mod = MOD_Forgiveness();
			break;
		case 4:
			hexaco_lvl = HEXACO_Conscientiousness(), hexaco_mod = MOD_Prudence();
			break;
		case 5:
			hexaco_lvl = HEXACO_Openness(), hexaco_mod = MOD_Discipline();
			break;
		case 6:
			hexaco_lvl = PRISM_Wilfulness(), hexaco_mod = MOD_Criminality();
			break;
		case 7:
			hexaco_lvl = PRISM_Toughness(), hexaco_mod = MOD_Sentimentality();
			break;
		case 8:
			hexaco_lvl = PRISM_Sensuality(), hexaco_mod = MOD_SocialBoldness();
			break;
		case 9:
			hexaco_lvl = PRISM_Submissivity(), hexaco_mod = MOD_Impatience();
			break;
		case 10:
			hexaco_lvl = PRISM_Boldness(), hexaco_mod = MOD_Diligence();
			break;
		case 11:
			hexaco_lvl = PRISM_Smartness(), hexaco_mod = MOD_Manipulation();
			break;
		default:
			return;
		}
		if (hexaco_lvl >= 100.0f || hexaco_lvl <= 0.0f) {
			return;
		}
		const float multiplier = hexaco_lvl >= 50.0f ? 1.0f : -1.0f;
		int         contrl_level = 1;
		if (contrl_faction && InFaction(contrl_faction)) {
			contrl_level = std::clamp(Rank(contrl_faction) + 1, 1, 125);
		}
		float amount = base_amount / static_cast<float>(contrl_level);
		if (amount <= 0.0f) {
			return;
		}
		amount = (multiplier * hexaco_mod * amount) + 0.5f;
		if (contrl_level < 5) {
			if (amount > 0.0f && amount < 1.0f) {
				amount = 1.0f;
			} else if (amount < 0.0f && amount > -1.0f) {
				amount = -1.0f;
			}
		}
		hexaco_lvl = std::clamp(hexaco_lvl + amount, 0.0f, 100.0f);
		switch (itrait) {
		case 0:
			set_HEXACO_Honesty(hexaco_lvl);
			break;
		case 1:
			set_HEXACO_Emotionality(hexaco_lvl);
			break;
		case 2:
			set_HEXACO_eXtraversion(hexaco_lvl);
			break;
		case 3:
			set_HEXACO_Agreeableness(hexaco_lvl);
			break;
		case 4:
			set_HEXACO_Conscientiousness(hexaco_lvl);
			break;
		case 5:
			set_HEXACO_Openness(hexaco_lvl);
			break;
		case 6:
			set_PRISM_Wilfulness(hexaco_lvl);
			break;
		case 7:
			set_PRISM_Toughness(hexaco_lvl);
			break;
		case 8:
			set_PRISM_Sensuality(hexaco_lvl);
			break;
		case 9:
			set_PRISM_Submissivity(hexaco_lvl);
			break;
		case 10:
			set_PRISM_Boldness(hexaco_lvl);
			break;
		default:
			set_PRISM_Smartness(hexaco_lvl);
			break;
		}
		set_number_of_chat_personality(number_of_chat_personality() + 1);
		SetRank(contrl_faction, contrl_level);
		const bool is_success = WillObey(17, 33, 5, 1.0f, false);
		if (ByPlayer(akAbuser)) {
			Diary::NotifyEndChat(DiaryActor(*this), "personality", is_success);  // 20840
		}
		core_TrainSkill(akAbuser, 17, 0.5f);  // DOM01.TrainSkillDeceiver
		logger::info("mind: {} {:08X} chat about personality: trait {} -> {:.1f}", name, ref, itrait, hexaco_lvl);
	}

	void Mind::StartChattingFeelings(RE::Actor* akAbuser, RE::TESFaction* contrl_faction, int itrait, float base_amount)  // 20846
	{
		int contrl_level = 1;
		if (contrl_faction && InFaction(contrl_faction)) {
			contrl_level = std::clamp(Rank(contrl_faction) + 1, 1, 125);
		}
		float amount = base_amount / static_cast<float>(contrl_level);
		if (contrl_level < 5 && amount < 1.0f) {
			amount = 1.0f;
		}
		if (itrait == -1) {
			itrait = RandomInt(0, 5);
		} else if (itrait < 0) {
			itrait = RandomInt(6, 11);
		}
		switch (itrait) {
		case 0:
			TrainSubmission(amount);
			break;
		case 1:
			TrainFear(amount);
			break;
		case 2:
			TrainHumiliation(amount);
			break;
		case 3:
			TrainAnger(amount);
			break;
		case 4:
			TrainResignation(amount);
			break;
		case 5:
			TrainRespect(amount);
			break;
		case 6:
			TrainVaginal(amount);
			break;
		case 7:
			TrainAnal(amount);
			break;
		case 8:
			TrainOral(amount);
			break;
		case 9:
			TrainPose(amount);
			break;
		case 10:
			TrainHouse(amount);
			break;
		case 11:
			TrainCombat(amount);
			break;
		default:
			return;
		}
		set_number_of_chat_feelings(number_of_chat_feelings() + 1);
		SetRank(contrl_faction, contrl_level);
		const bool is_success = WillObey(17, -34, 5, 1.0f, false);
		if (ByPlayer(akAbuser)) {
			Diary::NotifyEndChat(DiaryActor(*this), "feelings", is_success);  // 20928
		}
		core_TrainSkill(akAbuser, 17, 0.5f);
		logger::info("mind: {} {:08X} chat about feelings: training {} by {:.2f}", name, ref, itrait, amount);
	}

	bool Mind::StartScolding(RE::Actor* akAbuser, std::string the_reason)  // 20934
	{
		aa_SetAsVictim(3);
		abuse_type = "psychological";
		int ireason;
		if (the_reason.empty()) {
			ireason = GetAnyPunishmentReason(the_reason);
			the_reason = core_GetJSONPunishmentReasonNameByIndex(ireason, actorSex);
		} else {
			ireason = core_GetJSONPunishmentReasonIndexByName(the_reason);
		}
		float amount = core_num("train_speed_tell") * core_GetPersuaderModifier(akAbuser);
		amount = amount * core_GetTrainingSpeed(akAbuser);
		TrainAfterScold(akAbuser, amount, ireason);
		aa_CorrectBehaviour(akAbuser, ireason, true);
		OnToldOff(ireason);
		bool broken = IsDevoted();
		if (broken) {
			IncreaseArousal(5.0f, MOD_Discipline());
		} else {
			broken = WillObey(18, -31, 5, 1.0f, false);
		}
		if (ByPlayer(akAbuser)) {
			Diary::NotifyEndScold(DiaryActor(*this), the_reason, broken);  // 20959
		}
		TrainAggressor(akAbuser, 13, 0.5f, 43, 108, 1.0f);  // "being a scary trainer", "yelling at slaves"
		aa_UnsetAsVictim();
		if (broken) {
			set_ticks_since_last_punished(0);
			time_last_abused = GetCurrentGameTime();
			time_last_resilience = time_last_abused;
		}
		logger::info("mind: {} {:08X} scolded for '{}' (reason {}) in mood {} -> {}", name, ref, the_reason, ireason, MoodName(mood_), broken ? "sorry" : "defiant");
		return broken;
	}

	bool Mind::StartPraising(RE::Actor* akAbuser, std::string the_reason, std::string type)  // 20980
	{
		abuse_type = "psychological";
		if (type.empty()) {
			type = core_text("DefaultPraiseType");
		}
		int ireason;
		if (the_reason.empty()) {
			ireason = GetNextPraiseReasonByIndex();
			the_reason = core_GetJSONPraisingReasonNameByIndex(ireason, actorSex);
		} else {
			ireason = core_GetJSONPraisingReasonIndexByName(the_reason);
		}
		float amount = core_num("train_speed_good") * core_GetDeceiverModifier(akAbuser);
		amount = amount * core_GetTrainingSpeed(akAbuser);
		if (auto* other = OtherMind(akAbuser)) {
			auto* self = akRef;
			other->SetNextPraiseReasonSilent(44);       // "being a devoted slaver"
			other->CheckAndRegisterKink(104, 1.0f);     // "breaking slaves"
			Find(self);
		}
		core_TrainSkill(akAbuser, 17, 0.5f);  // DOM01.TrainSkillDeceiver
		const bool is_broken = TrainAfterPraise(amount, ireason, type);
		if (ByPlayer(akAbuser)) {
			Diary::NotifyEndPraise(DiaryActor(*this), type, the_reason, !is_broken);  // 21002 (got angry = not thankful)
		}
		logger::info("mind: {} {:08X} praised ({}) for '{}' (reason {}) in mood {} -> {}", name, ref, type, the_reason, ireason, MoodName(mood_),
			is_broken ? "thankful" : "unresponsive");
		return is_broken;
	}

	bool Mind::StartPunishing(RE::Actor* akAbuser, std::string the_reason, std::string type)  // 21008
	{
		if (type.empty()) {
			type = core_text("DefaultPunishmentType");
		}
		if (Same(type, "pain") && whipping_active) {
			return false;
		}
		if ((Same(type, "sex") || Same(type, "rape")) && sex_active) {  // 21017
			return false;
		}
		const int ireason = GetAnyPunishmentReason(the_reason);
		return StartPunishingByIndex(akAbuser, ireason, type);
	}

	bool Mind::StartPunishingByIndex(RE::Actor* akAbuser, int ireason, std::string type)  // 21026
	{
		aa_SetAsVictim(1);
		Mind* aggressor = OtherMind(akAbuser);
		if (Same(type, "pain")) {
			if (whipping_active) {
				return false;
			}
			whipping_active = true;
			whipping_pain_damage = 0;
			cane_pain_damage = 0;
			slap_pain_damage = 0;
			whip_pain_damage = 0;
			ticks_since_last_hit = 0;
			end_punishment_on_next_tick = false;
			// Deviation: DoM marks a whipping by another DOM actor as a trainer's (whipping_by_trainer), which only the
			// trainer's own behaviour ends (A punish_trainee); trainers are not ported, so every whipping ends on the
			// update one tick after the last stroke, whoever gave it
			whipping_by_trainer = false;
		}
		abuse_type = "physical";
		set_ticks_since_last_punished(0);
		time_last_abused = GetCurrentGameTime();
		time_last_resilience = time_last_abused;
		const std::string the_reason = core_GetJSONPunishmentReasonNameByIndex(ireason, actorSex);
		if (Same(type, "pain")) {
			if (aa_is_caned()) {
				whipping_type = "cane";
			} else if (aa_is_whipped()) {
				whipping_type = "whip";
			} else if (aa_is_slapped()) {
				whipping_type = "slap";
			} else {
				whipping_type = "hit";
			}
			whipping_reason = ireason;
			whipping_reason_name = the_reason;
		} else {
			current_punishment_type = type;  // 21068-21080: the act names the rape / sex
			if (Same(type, "rape")) {
				current_punishment_type = hadAnalSex ? "anal rape" : hadVaginalSex ? "rape" : hadOralSex ? "oral rape" : "rape";
			} else if (Same(type, "sex")) {
				current_punishment_type = hadAnalSex ? "anal sex" : hadVaginalSex ? "sex" : hadOralSex ? "oral sex" : "sex";
			}
			current_punishment_reason = ireason;
			current_punishment_reason_name = the_reason;
		}
		if (akAbuser && akAbuser->IsPlayerRef()) {
			if (Same(type, "pain")) {
				const char* with = aa_is_slapped() ? "slaps" : aa_is_caned() ? "cane" : aa_is_whipped() ? "whip" : "pain";
				SendNotificationAbuseForReason("Start punishment of " + GetMoodNameThirdPerson() + name + " with " + with, the_reason);
			} else {
				SendNotificationAbuseForReason("Start punishment of " + GetMoodNameThirdPerson() + name + " with " + type, the_reason);
			}
		} else if (aggressor) {
			auto* self = akRef;
			const std::string who = aggressor->getTitle() + aggressor->getName();
			Find(self);
			SendNotificationAbuseForReason(who + " starts punishment of " + GetMoodNameThirdPerson() + name + " with " + type, the_reason);
		}
		aa_CorrectBehaviour(akAbuser, ireason, true);
		const bool obeys = WillObey(18, 1, 0, 1.0f, false);
		logger::info("mind: {} {:08X} punishment '{}' for '{}' (reason {}) started in mood {}", name, ref, type, the_reason, ireason, MoodName(mood_));
		return obeys;
	}

	void Mind::EndPunishing(RE::Actor* akAbuser, std::string type)  // 21116
	{
		int         reason_index;
		std::string reason_name;
		if (Same(type, "pain")) {
			if (cane_pain_damage > 0) {
				CheckAndRegisterKink(29, 0.15f);  // "being caned"
			}
			if (slap_pain_damage > 0) {
				CheckAndRegisterKink(2, 0.15f);  // "being slapped"
			}
			if (whip_pain_damage > 0) {
				CheckAndRegisterKink(1, 0.1f);  // "being whipped"
			}
			whipping_active = false;
			if (whipping_reason <= 0) {  // punishing for no reason: try to find a recent one
				whipping_reason = GetNextPunishmentReasonByIndex();
				whipping_reason_name = core_GetJSONPunishmentReasonNameByIndex(whipping_reason, actorSex);
			}
			reason_index = whipping_reason;
			reason_name = whipping_reason_name;
			whipping_reason = 0;
			whipping_reason_name = "no reason";
		} else {
			if (current_punishment_reason <= 0) {
				current_punishment_reason = GetNextPunishmentReasonByIndex();
				current_punishment_reason_name = core_GetJSONPunishmentReasonNameByIndex(current_punishment_reason, actorSex);
			}
			reason_index = current_punishment_reason;
			reason_name = current_punishment_reason_name;
			current_punishment_reason = 0;
			current_punishment_reason_name = "no reason";
		}

		float amount;
		if (Same(type, "rape")) {
			amount = core_num("train_speed_rape") * core_GetPredatorModifier(akAbuser);
		} else {
			amount = core_num("train_speed_pain") * core_GetEnforcerModifier(akAbuser);
		}
		const float training_speed = core_GetTrainingSpeed(akAbuser);
		amount = amount * training_speed;
		LogTrace(std::format("Training: efficiency for {} amount={} speed={}", akAbuser ? akAbuser->GetDisplayFullName() : "nobody", Fmt(amount), Fmt(training_speed)));
		if (Same(type, "rape")) {
			// correct the amount to the sexual sensitivity (21177-21190)
			float mod = 0.0f;
			if (hadAnalSex && MOD_Anal() > mod) {
				mod = MOD_Anal();
			}
			if (hadOralSex && MOD_Oral() > mod) {
				mod = MOD_Oral();
			}
			if (hadVaginalSex && MOD_Vaginal() > mod) {
				mod = MOD_Vaginal();
			}
			amount *= mod + 0.5f;
		}
		TrainAfterPunished(akAbuser, amount, reason_index, type);
		aa_CorrectBehaviour(akAbuser, reason_index, true);
		if (reason_index > 0) {
			RemoveNextPunishmentReason(reason_index);
			last_punishment_reason = reason_index;
			last_punishment_reason_name = reason_name;
		} else if (IsDevoted()) {
			last_punishment_reason = 0;
			last_punishment_reason_name = "no reason";
		}
		core_TrainSkill(akAbuser, 12, 0.1f);  // DOM01.TrainSkillEnforcer
		set_ticks_since_last_punished(0);
		time_last_abused = GetCurrentGameTime();
		time_last_resilience = time_last_abused;
		whipping_by_trainer = false;
		aa_UnsetAsVictim();
		logger::info("mind: {} {:08X} punishment '{}' for '{}' ended (strokes {}) - mood {}, submission {:.1f} fear {:.1f} respect {:.1f}", name, ref, type,
			reason_name, whipping_pain_damage, MoodName(mood_), submission(), fear_training(), respect_training());
	}

	// Deviation: DoM has no failure path for a sex punishment - when SexLab P+ starts no scene (StartSexlabPP 1680-1712),
	// what StartPunishingByIndex set stays: she is "being punished" for the reason (IsPunishingFor 19332), the victim of
	// DOM_Core (SetAsVictim 21028) until the next sex end. Here the start is taken back with EndPunishing's own resets -
	// the reason (21150-21151), whipping_by_trainer (21208), UnsetAsVictim (21209) - but not its training (21155-21203
	// TrainAfterPunished, CorrectBehaviour, RemoveNextPunishmentReason, TrainSkillEnforcer): nothing was done to her, so
	// she learns nothing and the reason stays owed for the next punishment.
	void Mind::CancelPunishing(RE::Actor* akAbuser)
	{
		const std::string reason = current_punishment_reason_name;
		current_punishment_reason = 0;
		current_punishment_reason_name = "no reason";
		whipping_by_trainer = false;
		aa_UnsetAsVictim();
		logger::info("mind: {} {:08X} punishment '{}' for '{}' by {} cancelled - no scene started", name, ref, current_punishment_type, reason,
			akAbuser ? akAbuser->GetDisplayFullName() : "nobody");
	}

	// ============================================================================================ train after (21212)
	void Mind::PrintTrainingBefore(std::string, float, std::string)  // 21223
	{
		if (!core_bool("verboseMode")) {
			return;
		}
		before_training = { submission(), fear_training(), humiliation(), anger_training(), resignation(), respect_training(), pose_training(), oral_training(),
			vaginal_training(), anal_training(), sex_training(), combat_training(), house_training(), work_training(), skill_enforcer(), skill_depraver() };
	}

	void Mind::PrintTrainingAfter(std::string type, float severity, std::string reason)  // 21251
	{
		if (!core_bool("verboseMode")) {
			return;
		}
		LogTrace("Training: After " + type + " " + Fmt(severity) + " " + reason);
		const std::array<float, 16> after{ submission(), fear_training(), humiliation(), anger_training(), resignation(), respect_training(), pose_training(),
			oral_training(), vaginal_training(), anal_training(), sex_training(), combat_training(), house_training(), work_training(), skill_enforcer(),
			skill_depraver() };
		static constexpr std::array<const char*, 16> names{ "submission", "fear_training", "humiliation", "anger_training", "resignation", "respect_training",
			"pose_training", "oral_training", "vaginal_training", "anal_training", "sex_training", "combat_training", "house_training", "work_training",
			"skill_enforcer", "skill_depraver" };
		for (std::size_t i = 0; i < after.size(); ++i) {
			if (after[i] != before_training[i]) {
				LogTrace(std::format("          After {}={} [{}]", names[i], Fmt(after[i]), DiffAsString(after[i], before_training[i])));
			}
		}
	}

	void Mind::TrainAfterPunished(RE::Actor* akAbuser, float severity, int reason, std::string type)  // 21311
	{
		std::string the_reason = core_GetJSONPunishmentReasonNameByIndex(reason, actorSex);
		PrintTrainingBefore("punished " + type, severity, the_reason);
		if (WasWarned(reason)) {
			severity *= 2.0f;
			SendNotificationEmotion(name + " was warned against " + the_reason);
			TrainRespect(0.05f * core_num("train_speed_tell") * core_GetSlaverModifier(akAbuser));
		}
		const std::string behs = aa_GetBehaviourString();
		severity *= aa_GetBehaviourModifier();
		anger_factor = 0.0f;

		if (promiseOath == "to be gentle") {
			if (IsInLove()) {
				if (promise_kept() == 0) {
					set_promise_kept(-1);
				}
			} else {
				set_promise_kept(-1);
			}
			anger_factor += 2.5f;
			severity *= 0.75f;
		} else if (promiseOath == "pain") {
			set_promise_kept(1);
			severity *= 1.15f;
		}

		if (mood_ == Mood::shock && reason <= 0) {  // a slave in shock: "being a bad slave"
			reason = 9;
			the_reason = core_GetJSONPunishmentReasonNameByIndex(reason, actorSex);
		}
		if (number_of_pain() <= 2 && reason == 0) {
			reason = 9;  // "being a bad slave"
			severity *= 2.5f - static_cast<float>(number_of_pain()) / 2.0f;
		}
		const std::string strokes = std::to_string(whipping_pain_damage);
		if (WasPunishedFor(reason)) {
			severity *= 1.2f;  // use reinforcement
			if (Same(type, "pain") && whipping_pain_damage >= 2) {
				if (reason > 0) {
					SendNotification("Punishing " + GetMoodNameThirdPerson() + behs + name + " with " + strokes + " strokes for " + the_reason + " again");
				} else {
					SendNotification("Punishing " + GetMoodNameThirdPerson() + behs + name + " with " + strokes + " strokes for no particular reason");
				}
			} else if (reason > 0) {
				SendNotification("Punishing " + GetMoodNameThirdPerson() + behs + name + " with " + type + " for " + the_reason + " again");
			} else {
				SendNotification("Punishing " + GetMoodNameThirdPerson() + behs + name + " with " + type + " for no particular reason");
			}
			anger_factor += 5.0f;
		} else if (Same(type, "pain") && whipping_pain_damage >= 2) {
			SendNotification("Punishing " + GetMoodNameThirdPerson() + behs + name + " with " + strokes + " strokes for " + the_reason);
		} else {
			SendNotification("Punishing " + GetMoodNameThirdPerson() + behs + name + " with " + type + " for " + the_reason);
		}
		float modifier = 0.5f;
		if (whipping_pain_damage > 0) {
			if (whipping_pain_damage == 1) {
				modifier = 0.6f;
			} else {
				// Math.atan answers degrees in Papyrus
				modifier = 0.6f + static_cast<float>(std::atan(static_cast<double>(whipping_pain_damage) - 1.0) * 180.0 / std::numbers::pi) / 100.0f;
			}
		}
		severity *= modifier;

		if (core_bool("friendToggle")) {
			aa_TrainFriends(reason, type, severity * 0.1f);
		}
		TrainForWornDevice(severity, reason);  // extra punishment for wearing degrading devices

		if (Same(type, "pain")) {
			set_number_of_pain(number_of_pain() + 1);
			severity *= getPainMultiplier();
			TrainFear(severity * 0.03f);
		} else if (Same(type, "rape")) {
			if (act_has_sex_with_player) {  // 21397
				set_number_of_rape(number_of_rape() + 1);
			}
			severity *= getRapeMultiplier();
			TrainAnger(severity * 0.03f);
		} else if (Same(type, "public humiliation")) {
			set_number_of_insult(number_of_insult() + 1);
			severity *= getScoldMultiplier();
			IncreaseArousal(5.0f, MOD_Naivety());
		} else if (Same(type, "choke")) {
			set_number_of_shame(number_of_shame() + 1);
			severity *= getPainMultiplier();
			IncreaseArousal(5.0f, MOD_Sociability());
		} else if (Same(type, "spank")) {
			set_number_of_shame(number_of_shame() + 1);
			severity *= getEmotionMultiplier();
			IncreaseArousal(5.0f, MOD_Ingenuity());
		} else if (Same(type, "slap boobs")) {
			set_number_of_shame(number_of_shame() + 1);
			severity *= getRapeMultiplier();
			IncreaseArousal(10.0f, MOD_Humility());
		} else if (Same(type, "slap face")) {
			set_number_of_shame(number_of_shame() + 1);
			severity *= getFeelingMultiplier();
			IncreaseArousal(10.0f, MOD_Discipline());
		} else {
			set_number_of_shame(number_of_shame() + 1);
			severity *= getPainMultiplier();
			IncreaseArousal(10.0f, MOD_Authority());
		}

		TrainForReason(severity, reason);  // main punishment reason
		if (!Same(type, "pain") && !Same(type, "rape") && !Same(type, "sex")) {
			OnExperiencePain();  // pain is handled by OnHit, sex by OnEndSex
		}
		OnEndPunishment(severity);
		if (ByPlayer(akAbuser) && !Same(type, "rape") && !Same(type, "sex")) {
			WillObey(18, 25, 4, 1.0f, false);  // the answer only fed the "Punished" mod event (dropped)
			// 21441 / 21445: the strokes of a whipping by its weapon type, any other punishment by its type
			Diary::NotifyEndPunishment(DiaryActor(*this), Same(type, "pain") ? whipping_type : current_punishment_type, the_reason, whipping_pain_damage);
		}
		DegradeRelationship();  // the relationship rank goes back up after the stockholm syndrome
		UpdateRegistered();
		PrintTrainingAfter("punished " + type, severity, the_reason);
	}

	void Mind::TrainAfterScold(RE::Actor* akAbuser, float amount, int reason)  // 21457
	{
		const std::string the_reason = core_GetJSONPunishmentReasonNameByIndex(reason, actorSex);
		float             severity = amount * getScoldMultiplier();
		PrintTrainingBefore("scold", severity, the_reason);
		if (WasWarned(reason)) {
			severity *= 2.0f;
			SendNotificationEmotion(name + " was warned against " + the_reason);
			TrainRespect(0.05f * core_num("train_speed_tell") * core_GetSlaverModifier(akAbuser));
		}
		const std::string behs = aa_GetBehaviourString();
		severity *= aa_GetBehaviourModifier();
		anger_factor = 0.0f;
		if (promiseOath == "to be gentle") {
			if (promise_kept() == 0) {
				set_promise_kept(1);
			}
			severity *= 1.15f;
		} else if (promiseOath == "pain") {
			severity *= 0.75f;
		}
		if (WasPunishedFor(reason)) {
			severity *= 1.2f;
			if (reason > 0) {
				SendNotification("Scolding " + GetMoodNameThirdPerson() + behs + name + " for " + the_reason + " again");
			} else {
				SendNotification("Scolding " + GetMoodNameThirdPerson() + behs + name + " for no particular reason");
			}
			anger_factor += 5.0f;
		} else {
			SendNotification("Scolding " + GetMoodNameThirdPerson() + behs + name + " for " + the_reason);
		}
		if (core_bool("friendToggle")) {
			aa_TrainFriends(reason, "scold", severity * 0.05f);
		}
		if (mood_ == Mood::shock) {
			severity = severity * 0.2f;  // in shock, not listening
		}
		TrainForWornDevice(severity * (0.3f + MOD_Ingenuity()), reason);
		TrainForReason(severity * (0.6f + MOD_SumAll()), reason);
		// DoM bug, fixed: DoM tested `reason != "no reason"` (M 21508), an int against a string, which is always true, so a
		// scolding for no reason also trained respect and counted as told off
		if (reason > 0) {
			TrainRespect(severity * 0.1f);
			set_number_of_toldoff(number_of_toldoff() + 1);
		}
		DegradeRelationship();
		RemoveNextPunishmentReason(reason);
		if (reason > 0) {
			set_last_toldoff_reason(reason);
			last_toldoff_reason_name = the_reason;
		} else if (IsDevoted()) {
			set_last_toldoff_reason(0);
			last_toldoff_reason_name = "no reason";
		}
		UpdateRegistered();
		PrintTrainingAfter("scold", severity, the_reason);
	}

	bool Mind::TrainAfterPraise(float amount, int praise_reason, std::string type)  // 21531
	{
		if (praise_reason <= 0) {
			praise_reason = GetNextPraiseReasonByIndex();
		}
		bool broken = false;
		if (WillObey(17, 22, 3, 1.0f, false)) {
			broken = true;
		} else if (RandomFloat() * 2.0f + 0.5f < MOD_SumAll()) {
			broken = true;
		}
		if (broken && praise_reason <= 0) {  // "no reason"
			if (is_slave()) {
				praise_reason = aa_is_trainer() ? 40 : 1;  // "being a good trainer" / "being a good slave"
			} else {
				praise_reason = 39;  // "being a great slaver"
			}
		}
		if (praise_reason == 1 && !is_slave()) {
			praise_reason = 40;
		} else if (praise_reason == 39 && is_slave()) {
			praise_reason = 40;
		}
		std::string praise_reason_name = core_GetJSONPraisingReasonNameByIndex(praise_reason, actorSex);
		float       base_amount = amount * getPraiseMultiplier() / 20.0f;  // mood modifier
		anger_factor = 0.0f;
		if (promiseOath == "to be gentle") {
			if (promise_kept() == 0) {
				set_promise_kept(1);
			}
			base_amount *= 1.15f;
		} else if (promiseOath == "pain") {
			base_amount *= 0.75f;
		}
		// DoM bug, fixed: DoM computed this multiplier (anger training, MOD_SumAll, 0.1 for a slave in shock "not
		// responsive") at M 21562-21566 and never used it; it scales the praise here
		float multiplier = 0.1f + (0.5f * (1.0f - (anger_training() / 100.0f))) + MOD_SumAll();
		if (mood_ == Mood::shock) {
			multiplier = 0.1f;
		}
		base_amount *= multiplier;
		const float severity = base_amount * 10.0f;
		LogTrace(std::format("TrainAfterPraise reason={} severity={}", praise_reason, Fmt(severity)));

		const std::string mod_check = core_GetJSONPraisingTrainingCheckByIndex(praise_reason);
		const std::string mod_arousal = core_GetJSONPraisingArousalModifierByIndex(praise_reason);
		const auto        mod_stats = core_GetJSONPraisingTrainingStatsByIndex(praise_reason);
		const auto        mod_values = core_GetJSONPraisingTrainingValuesByIndex(praise_reason);

		bool is_obedient;
		if (mod_check.empty()) {
			is_obedient = true;
		} else {
			const float xcheck = GetTrainingByName(mod_check);
			if (xcheck < 0.0f) {
				LogTrace("TrainAfterPraise: ERROR could not find stat to check for reason " + std::to_string(praise_reason));
				is_obedient = broken;
			} else {
				// DoM bug, fixed: RandomFloat() (0-1) was compared with a training value (0-100), so any training above 1
				// always passed the check
				is_obedient = broken || RandomFloat() * 100.0f < xcheck;
			}
		}
		if (is_obedient) {
			if (!TrainFromArrays(severity, mod_arousal, mod_stats, mod_values)) {
				LogTrace("TrainAfterPraise: ERROR could not train for reason " + std::to_string(praise_reason));
			}
		} else {
			anger_factor += base_amount;
		}

		const int n = core_GetJSONNumberOfPraisingReasons();
		if (praise_reason <= 0) {
			praise_reason_name = "being a slave";
			anger_factor += base_amount;
			// DoM bug, fixed: RandomFloat() < respect_training mixed 0-1 and 0-100 (always true from respect 1 on)
			if (broken || RandomFloat() * 100.0f < respect_training()) {
				TrainAnger(base_amount);
				IncreaseArousal(base_amount * 5.0f, MOD_Authority());
			}
		} else if (praise_reason >= n) {
			SendNotification("Confusing " + GetMoodNameThirdPerson() + name + " UNREGISTERED REASON = " + std::to_string(praise_reason) + " " +
							 core_GetJSONPraisingReasonNameByIndex(praise_reason, actorSex));
			TrainResignation(severity * 0.05f);
		}
		bool got_angry;
		if (anger_factor > 0.0f) {
			SendNotification("Praising an unresponsive " + name + " with " + type + " for " + praise_reason_name);
			MakeAngryFor(anger_factor);
			anger_factor = 0.0f;
			got_angry = true;
		} else {
			SendNotification("Praising " + GetMoodNameThirdPerson() + name + " with " + type + " for " + praise_reason_name);
			if (praise_reason > 0) {
				set_number_of_praise(number_of_praise() + 1);  // otherwise it does not count as praising
				set_ticks_since_last_punished(ticks_since_last_punished() + 5);
			}
			aa_HasChatWith();
			got_angry = false;
		}
		RemoveNextPraiseReason(praise_reason);
		last_praise_reason = praise_reason;
		last_praise_reason_name = praise_reason_name;
		if (got_angry) {
			return false;
		}
		time_last_abused = GetCurrentGameTime();
		time_last_resilience = time_last_abused;
		return true;
	}

	void Mind::TrainAfterShock()  // 21653
	{
		if (core_bool("staticTraitsMode")) {
			return;
		}
		const float base_chance = MOD_Sincerity();
		const float nshock = static_cast<float>(number_of_shock() - 1 + number_of_broken());  // -1: a shock just occurred
		const float wp = 30.0f / (1.0f + MOD_Humility());
		const float wb = 30.0f / (1.0f + MOD_Sociability());
		const float ws = 30.0f / (1.0f + MOD_Naivety());
		const float wx = 30.0f / (1.0f + MOD_Ease());
		const float wr = 30.0f / (1.0f + MOD_Prudence());
		const float wt = 30.0f / (1.0f + MOD_Discipline());
		const float wz = 30.0f / (1.0f + MOD_Forgiveness());
		const float wy = 30.0f / (1.0f + MOD_Empathy());
		const float wc = 30.0f / (1.0f + MOD_Ease());
		const float wi = 30.0f / (1.0f + MOD_Inquisitiveness());
		const float wh = 30.0f / (1.0f + MOD_Fearfulness());
		const float wf = 30.0f / (1.0f + MOD_Reactivity());
		const float ww = 30.0f / (1.0f + MOD_Appreciation());
		const float wv = 1.0f / (1.0f + MOD_Ingenuity());
		const auto  pos = [](float a_value) { return a_value < 0.0f ? 0.0f : a_value; };
		const float np = pos(static_cast<float>(number_of_pain()) - nshock * wp);
		const float nb = pos(static_cast<float>(number_of_bondage()) - nshock * wb);
		const float ns = pos(static_cast<float>(number_of_shame()) - nshock * ws);
		const float nx = pos(static_cast<float>(number_of_sex()) - nshock * wx);
		const float nr = pos(static_cast<float>(number_of_rape()) - nshock * wr);
		const float nt = pos(static_cast<float>(number_of_toldoff()) - nshock * wt);
		const float nz = pos(static_cast<float>(number_of_praise()) - nshock * wz);
		// DoM bug, fixed: the chats were reduced with the praise weight wz but divided by their own weight wy below
		const float ny = pos(static_cast<float>(number_of_chat_feelings() + number_of_chat_personality()) - nshock * wy);
		const float nc = pos(static_cast<float>(number_of_comfort()) - nshock * wc);
		const float ni = pos(static_cast<float>(number_of_insult()) - nshock * wi);
		const float nf = pos(static_cast<float>(number_of_flatter()) - nshock * wf);
		const float nh = pos(static_cast<float>(number_of_threat()) - nshock * wh);
		const float nw = pos(static_cast<float>(number_of_promise()) - nshock * ww);
		float       nv = pos(static_cast<float>(number_of_sexual_experiences()) - nshock * wv);
		if (static_cast<float>(number_of_sex()) > static_cast<float>(number_of_rape()) * 2.0f) {
			nv = -nv;
		}
		const float pnsh_chance =
			(np / wp + nb / wb + ns / ws - nx / wx + nr / wr + nt / wt - nz / wz - ny / wy - nc / wc + ni / wi - nf / wf + nh / wh + nw / ww + nv / wv);
		const float chance = base_chance * pnsh_chance;
		if (RandomFloat() < chance) {
			float amount = MOD_Anxiety() * 10.0f;
			amount *= 5.0f / (static_cast<float>(number_of_shock()) + 5.0f);  // less efficient after a few shocks
			const auto randG1 = [] { return 0.25f * (RandomFloat() + RandomFloat() + RandomFloat() + RandomFloat()); };
			set_HEXACO_Emotionality(HEXACO_Emotionality() - amount * randG1());
			set_HEXACO_Agreeableness(HEXACO_Agreeableness() - amount * randG1());
			set_HEXACO_eXtraversion(HEXACO_eXtraversion() - amount * randG1());
			SendNotificationEmotion(name + " seems to be really shaken");
		}
	}

	void Mind::TrainForWeather(int weatherType)  // 21759
	{
		if (IsDevoted() || weatherType < 2) {
			return;
		}
		const float base_amount = 1.0f;
		if (IsAfraid()) {
			TrainFear(base_amount);
		} else if (IsSad()) {
			TrainResignation(base_amount);
		} else if (IsShamed()) {
			TrainHumiliation(base_amount);
		} else if (mood_ == Mood::broken) {
			TrainRespect(base_amount);
			TrainSubmission(base_amount);
		}
	}

	// ============================================================================================ punishments (17609)
	void Mind::HandlePunishmentOnUpdate()  // 17614
	{
		if (!whipping_active) {
			set_ticks_since_last_punished(ticks_since_last_punished() + 1);
			OnResilienceUpdate();
			return;
		}
		if (end_punishment_on_next_tick) {
			if (!whipping_by_trainer) {
				// trainers are not ported: the whipping that ends here was given by the player (A GetCurrentTrainer)
				EndPunishing(PlayerRef(), "pain");
				// DoM bug, fixed: the whipping that ends here called the mind's EndPunishing only, so DOM_Actor's
				// is_whipped / is_slapped / is_caned and pain_giver (reset by DOM_Actor.EndPunishing, A 12958) stayed set
				// and the next hit of any weapon still counted as a whip / slap / cane stroke
				aa_EndPunishmentState();
			}
		} else if (ticks_since_last_hit > 0) {  // at least one tick without pain
			end_punishment_on_next_tick = true;
		}
		set_ticks_since_last_punished(0);
		ticks_since_last_hit += 1;
	}

	void Mind::HandlePunishmentOnHit(RE::Actor*, RE::TESForm*)  // 15935
	{
		if (aa_is_slapped()) {
			slap_pain_damage += 1;
		} else if (aa_is_whipped()) {
			whip_pain_damage += 1;
		} else if (aa_is_caned()) {
			cane_pain_damage += 1;
		}
		whipping_pain_damage += 1;
		ticks_since_last_hit = 0;
		end_punishment_on_next_tick = false;
		OnExperiencePain();
	}

	// ============================================================================================ reasons (18631)
	int Mind::GetNumberOfNextPunishmentReasons()  // 19011
	{
		if (aa_is_running_away()) {
			AddNextPunishmentReason(25);  // "running away"
		}
		int i = 0;
		for (const int reason : next_punishment_reason_slot_) {
			if (reason <= 0) {
				return i;
			}
			++i;
		}
		return i;
	}

	int Mind::GetNumberOfExtraPunishmentReasons()  // 19029
	{
		return (HasExtraPunishmentForCrying() ? 1 : 0) + (HasExtraPunishmentForAngry() ? 1 : 0) + (HasExtraPunishmentForPosture() ? 1 : 0);
	}

	int Mind::HasExtraPunishmentForBad()  // 19043 (trainees of a slaver: trainers are not ported)
	{
		if (is_slave()) {
			if (aa_is_trainer() && !HasPunishmentReason(40)) {
				return 40;
			}
			return HasPunishmentReason(9) ? -1 : 9;
		}
		return HasPunishmentReason(39) ? -1 : 39;
	}

	bool Mind::HasExtraPunishmentForPosture()  // 19065
	{
		if (pose_training() >= 100.0f) {
			return false;
		}
		if (!aa_is_behaviour_pose() && !aa_IsTied()) {
			return false;
		}
		return !HasPunishmentReason(8);
	}

	bool Mind::HasExtraPunishmentForCrying()  // 19078
	{
		return core_bool("cryingPunishmentToggle") && IsCrying() && !HasPunishmentReason(4);
	}

	bool Mind::HasExtraPunishmentForAngry() { return IsAngry() && !HasPunishmentReason(12); }  // 19091

	std::string Mind::GetNextPunishmentReason(int islot)  // 19115
	{
		const int ireason = islot >= 0 && islot < 8 ? next_punishment_reason_slot_[static_cast<std::size_t>(islot)] : 0;
		return core_GetJSONPunishmentReasonNameByIndex(ireason, actorSex);
	}

	int Mind::GetAnyPunishmentReason(std::string the_reason)  // 19120
	{
		if (the_reason.empty()) {
			return GetNextPunishmentReasonByIndex();
		}
		const int ireason = core_GetJSONPunishmentReasonIndexByName(the_reason);
		if (ireason <= 0) {
			if (IsDevoted()) {
				return 9;  // "being a bad slave"
			}
			return GetNextPunishmentReasonByIndex();
		}
		return ireason;
	}

	int Mind::GetVeryImportantNextPunishmentReason()  // 19198
	{
		for (const int reason : next_punishment_reason_slot_) {
			if (reason <= 0) {
				return -1;
			}
			if (IsVeryImportantReason(reason)) {
				return reason;
			}
		}
		return -1;
	}

	int Mind::GetMajorNextPunishmentReason()  // 19213
	{
		for (const int reason : next_punishment_reason_slot_) {
			if (reason <= 0) {
				return -1;
			}
			if (!IsSmallReason(reason)) {
				return reason;
			}
		}
		return -1;
	}

	int Mind::GetAnyNextPunishmentReason() { return next_punishment_reason_slot_[0] > 0 ? next_punishment_reason_slot_[0] : -1; }  // 19228

	std::string Mind::GetNextPunishmentReasons()  // 19243
	{
		std::string results;
		for (const int reason : next_punishment_reason_slot_) {
			if (reason > 0) {
				results = AddStringsWithComma(results, core_GetJSONPunishmentReasonNameByIndex(reason, actorSex));
			}
		}
		const auto has = [&](std::string_view a_text) { return Personality::Data::Contains(results, a_text); };
		if (force_crying_as_punishment_reason && !has("crying")) {
			results = AddStringsWithComma(results, "crying");
		}
		if (aa_is_running_away() && !has("running away")) {
			results = AddStringsWithComma(results, "running away");
		} else if (should_be_respectful() && !was_respectful() && !has("being disrespectful")) {
			results = AddStringsWithComma(results, "being disrespectful");
		} else if (should_be_silent() && !was_silent && !has("talking")) {
			results = AddStringsWithComma(results, "talking");
		} else if (aa_IsStruggling() && !has("struggling")) {
			results = AddStringsWithComma(results, "struggling");
		} else if (IsAngry() && !has("being angry")) {
			results = AddStringsWithComma(results, "being angry");
		} else if (aa_is_behaviour_pose() && pose_training() < 100.0f && !has("posture correction")) {
			results = AddStringsWithComma(results, "posture correction");
		} else if (aa_IsTied() && IsDevoted() && pose_training() < 100.0f && !has("posture correction")) {
			results = AddStringsWithComma(results, "posture correction");
		}
		return results.empty() ? "no reason" : results;
	}

	bool Mind::IsPunishingFor(int ireason) { return whipping_reason == ireason || current_punishment_reason == ireason; }  // 19332

	void Mind::RemoveNextPunishmentReason(int old_reason)  // 19365
	{
		if (next_punishment_reason_nb <= 0) {
			return;
		}
		if (!correct_cover_self && old_reason == 2) {  // "covering self"
			correct_cover_self = true;
			return;
		}
		const int n = static_cast<int>(next_punishment_reason_slot_.size());
		for (int i = 0; i < n; ++i) {
			const int reason = next_punishment_reason_slot_[static_cast<std::size_t>(i)];
			if (reason <= 0) {
				return;
			}
			if (reason == old_reason) {
				RemoveNextPunishmentReasonInSlot(i);
				for (int j = i; j < n - 1; ++j) {
					AddNextPunishmentReasonInSlot(j, next_punishment_reason_slot_[static_cast<std::size_t>(j + 1)]);
					RemoveNextPunishmentReasonInSlot(j + 1);
				}
				return;
			}
		}
	}

	std::string Mind::GetLastPunishmentReasonString() { return last_punishment_reason_name; }  // 19399
	std::string Mind::GetLastToldOffReasonString() { return last_toldoff_reason_name; }        // 19403
	std::string Mind::GetWarnPunishmentReasonString()                                          // 19407
	{
		if (warn_punishment_reason_name.empty() || warn_punishment_reason_name == "no reason") {
			return last_toldoff_reason_name;
		}
		return warn_punishment_reason_name;
	}

	int Mind::GetNumberOfNextPraiseReasons()  // 19598
	{
		int i = 0;
		for (const int reason : next_praise_reason_slot_) {
			if (reason <= 0) {
				return i;
			}
			++i;
		}
		return i;
	}

	int Mind::GetNumberOfExtraPraiseReasons() { return HasExtraPraiseForCrying() ? 1 : 0; }  // 19613

	int Mind::HasExtraPraiseForGood()  // 19621
	{
		if (is_slave()) {
			if (aa_is_trainer() && !HasPraiseReason(40)) {
				return 40;
			}
			return HasPraiseReason(1) ? -1 : 1;
		}
		return HasPraiseReason(39) ? -1 : 39;
	}

	bool Mind::HasExtraPraiseForCrying() { return core_bool("cryingPraiseToggle") && IsCrying() && !HasPraiseReason(4); }  // 19643

	bool Mind::HasPraiseReason(int the_reason)  // 19656
	{
		return std::ranges::find(next_praise_reason_slot_, the_reason) != next_praise_reason_slot_.end();
	}

	std::string Mind::GetNextPraiseReason(int islot)  // 19670
	{
		const int ireason = islot >= 0 && islot < 8 ? next_praise_reason_slot_[static_cast<std::size_t>(islot)] : 0;
		return core_GetJSONPraisingReasonNameByIndex(ireason, actorSex);
	}

	int Mind::GetNextPraiseReasonByIndex()  // 19704
	{
		if (next_praise_reason_nb > 0) {
			if (const int r = GetVeryImportantNextPraiseReason(); r > 0) {
				return r;
			}
			if (const int r = GetMajorNextPraiseReason(); r > 0) {
				return r;
			}
			if (const int r = GetAnyNextPraiseReason(); r > 0) {
				return r;
			}
		}
		if (core_bool("cryingPraiseToggle") && IsCrying()) {
			return 4;  // "crying"
		}
		return 0;
	}

	int Mind::GetVeryImportantNextPraiseReason()  // 19734
	{
		for (const int reason : next_praise_reason_slot_) {
			if (reason <= 0) {
				return -1;
			}
			if (IsVeryImportantReason(reason)) {
				return reason;
			}
		}
		return -1;
	}

	int Mind::GetMajorNextPraiseReason()  // 19749
	{
		for (const int reason : next_praise_reason_slot_) {
			if (reason <= 0) {
				return -1;
			}
			if (!IsSmallReason(reason)) {
				return reason;
			}
		}
		return -1;
	}

	int Mind::GetAnyNextPraiseReason() { return next_praise_reason_slot_[0] > 0 ? next_praise_reason_slot_[0] : -1; }  // 19764

	std::string Mind::GetNextPraiseReasons()  // 19779
	{
		std::string results;
		for (const int reason : next_praise_reason_slot_) {
			if (reason > 0) {
				results = AddStringsWithComma(results, core_GetJSONPraisingReasonNameByIndex(reason, actorSex));
			}
		}
		return results.empty() ? "no reason" : results;
	}

	void Mind::RemoveNextPraiseReason(int old_reason)  // 19821
	{
		if (next_praise_reason_nb <= 0) {
			return;
		}
		const int n = static_cast<int>(next_praise_reason_slot_.size());
		for (int i = 0; i < n; ++i) {
			const int reason = next_praise_reason_slot_[static_cast<std::size_t>(i)];
			if (reason <= 0) {
				return;
			}
			if (reason == old_reason || (reason == 20 && old_reason == 30) || (reason == 30 && old_reason == 20)) {  // 20/30 go together
				RemoveNextPraiseReasonInSlot(i);
				for (int j = i; j < n - 1; ++j) {
					AddNextPraiseReasonInSlot(j, next_praise_reason_slot_[static_cast<std::size_t>(j + 1)]);
					RemoveNextPraiseReasonInSlot(j + 1);
				}
				return;
			}
		}
	}

	// ============================================================================================ promises (17393)
	bool Mind::PromiseWasKept() { return promise_kept() > 0; }  // 17413

	void Mind::HandlePromiseOnUpdate()  // 17420
	{
		if (promiseTimer == 0.0f || promiseOath == "nothing") {
			return;
		}
		const float elapsed_time = GetCurrentGameTime() - promiseTimer;
		if (RandomFloat() < MOD_Appreciation()) {
			TrainForPromiseOnUpdate(promiseOath);
		}
		if (elapsed_time < 1.0f) {
			return;
		}
		if (elapsed_time > 10.0f || RandomFloat() > MOD_Gentleness()) {  // end of belief
			TrainForPromiseOnEnd();
			TrainResignation(5.0f);
			logger::info("mind: {} {:08X} no longer believes the promise of '{}'", name, ref, promiseOath);
			ClearPromise();
		}
	}

	void Mind::TrainForPromiseOnUpdate(std::string oath)  // 17440
	{
		if (Same(oath, "freedom")) {
			TrainForfreedom(2.0f);
		} else if (Same(oath, "money")) {
			if (promise_kept() >= 0) {  // no more effect once the promise was broken
				TrainForGreed(2.0f);
			}
		} else if (Same(oath, "to be gentle")) {
			if (promise_kept() >= 0) {
				TrainAnger(2.0f);
			}
		} else if (Same(oath, "rapture")) {
			if (promise_kept() >= 0) {
				TrainSubmission(0.5f);
				TrainHumiliation(0.5f);
			}
		} else if (Same(oath, "to be sacrificed")) {
			TrainFear(1.0f);
			MakeAngryFor(0.5f);
		} else {  // "pain"
			TrainSubmission(0.5f);
			TrainFear(0.5f);
		}
	}

	void Mind::set_promise_kept(int value)  // 17402
	{
		if (promise_kept_ == value) {
			return;
		}
		promise_kept_ = value;
		if (promise_kept_ == 1) {
			Diary::NotifyKeptPromise(DiaryActor(*this), promiseOath);  // 17408
		}
	}

	bool Mind::StartPromising(RE::Actor* akAbuser, std::string oath)  // 17467
	{
		abuse_type = "psychological";
		bool is_success;
		if (Same(promiseOath, oath)) {
			is_success = RenewPromise();
		} else if (!Same(promiseOath, "nothing")) {
			if (Same(oath, "nothing")) {
				CancelPromise();
				is_success = false;
			} else {
				is_success = ChangePromise(oath);
			}
		} else {
			is_success = SetPromise(oath);
			if (is_success) {
				time_last_abused = GetCurrentGameTime();
				time_last_resilience = time_last_abused;
				if (ByPlayer(akAbuser)) {
					Diary::NotifyStartPromise(DiaryActor(*this), oath);  // 17483
				}
			}
		}
		logger::info("mind: {} {:08X} promised '{}' -> {} (DOMPromised {})", name, ref, oath, is_success ? "believes it" : "does not", Rank("DOMPromised"));
		return is_success;
	}

	bool Mind::SetPromise(std::string oath)  // 17490
	{
		promiseTimer = GetCurrentGameTime();
		promiseOath = oath;
		set_promise_kept(0);
		static constexpr std::array<const char*, 6> oaths{ "freedom", "money", "to be gentle", "pain", "rapture", "to be sacrificed" };
		for (std::size_t i = 0; i < oaths.size(); ++i) {
			if (Same(oath, oaths[i])) {
				promiseOath = oaths[i];
				SetRank("DOMPromised", static_cast<int>(i) + 1);
				set_number_of_promise(number_of_promise() + 1);
				return true;
			}
		}
		ClearPromise();
		return false;
	}

	void Mind::ClearPromise()  // 17514 (a cleared promise counts as a promise, as in DoM: the trauma check weighs both)
	{
		set_number_of_promise(number_of_promise() + 1);
		promiseTimer = GetCurrentGameTime();
		promiseOath = "nothing";
		set_promise_kept(0);
		RemoveFaction("DOMPromised");
	}

	bool Mind::ChangePromise(std::string new_oath)  // 17522
	{
		if (promiseOath == "to be sacrificed") {
			SendNotification(name + " is relieved " + actorPossessive + " sacrifice is cancelled");
			SendNotification(name + " welcomes " + GetOwnerPossessive() + " new promise to " + new_oath);
			aa_ChooseAnswer("FailedPromise");
			TrainFear(5.0f);
			MakeAngryFor(2.0f);
			return SetPromise(new_oath);
		}
		if (promiseOath == "to be gentle") {
			SendNotification(name + " was previously promised " + GetOwnerPronoun() + " would be gentle");
		} else {
			SendNotification(name + " was previously promised " + promiseOath);
		}
		if (IsDevoted()) {
			SendNotification(name + " understands it's better to change it to " + new_oath);
			return SetPromise(new_oath);
		}
		if (promise_kept() <= 0) {
			SendNotification(name + " doesn't understand the need to change it to " + new_oath);
			DegradeRelationship();
			MakeAngryFor(5.0f);
			aa_ChooseAnswer("FailedPromise");
			TrainResignation(5.0f);
		}
		SetPromise(new_oath);
		return false;
	}

	bool Mind::RenewPromise()  // 17554
	{
		const float cur_time = GetCurrentGameTime();
		if (cur_time - promiseTimer > 0.1f) {  // a bit more than every 2 hours is a new promise
			set_number_of_promise(number_of_promise() + 1);
		}
		promiseTimer = cur_time;
		if (promiseOath == "to be sacrificed") {
			SendNotification(name + " is relieved " + actorPossessive + " sacrifice is delayed");
			TrainFear(5.0f);
			MakeAngryFor(2.0f);
			return true;
		}
		if (IsDevoted()) {
			if (promiseOath == "to be gentle") {
				SendNotification(name + " understands more time is needed for " + GetOwnerObjective() + " to be gentle");
			} else {
				SendNotification(name + " understands more time is needed for " + promiseOath);
			}
			return true;
		}
		return false;
	}

	void Mind::CancelPromise()  // 17587
	{
		if (promiseOath == "to be sacrificed") {
			SendNotification(name + " is relieved " + actorPossessive + " sacrifice is cancelled");
		} else if (promise_kept() <= 0) {
			DegradeRelationship();
			if (promiseOath == "to be gentle") {
				SendNotification(name + " promise to be gentle was cancelled");
			} else {
				SendNotification(name + " promise of " + promiseOath + " was cancelled");
			}
		} else if (promiseOath == "to be gentle") {
			SendNotification(name + " promise to be gentle was ended");
		} else {
			SendNotification(name + " promise of " + promiseOath + " was ended");
		}
		TrainForPromiseOnEnd();
		ClearPromise();
	}
}
