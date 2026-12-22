#include "Mind.h"
#include "MindState.h"

#include "Animations.h"
#include "Animator.h"
#include "Bathing.h"
#include "Captivity.h"
#include "Clothes.h"
#include "Diary.h"
#include "Forms.h"
#include "Registry.h"
#include "Rest.h"
#include "Settings.h"
#include "Sex.h"

// Diary of Mine 8.5.6f DOM_Mind: arousal and orgasm (9623-9757), virginity (9921-9995), events and sex (10011-11739),
// undress / redress (16530-16627), bathing (20064-20277), and the DOM_Actor state of the same alias these read
// (A 7873-7991, 23400-23720). The number in each comment is the DOM_Mind.psc line ("A" = DOM_Actor.psc). DoM's own bugs
// are fixed and marked "DoM bug, fixed"; other differences are marked "Deviation:". Main thread only.
namespace CoD::Mind
{
	namespace
	{
		// DOM_Util.HasTag: a tag of the list, Papyrus string compare (case-insensitive)
		bool HasTag(const std::vector<std::string>& a_tags, std::string_view a_tag)
		{
			const auto want = Lower(a_tag);
			return std::ranges::any_of(a_tags, [&](const std::string& t) { return Lower(t) == want; });
		}

		float RandG1() { return 0.25f * (RandomFloat() + RandomFloat() + RandomFloat() + RandomFloat()); }  // DOM_Util 746

		RE::Actor* DiaryActorOf(const Mind& a_mind) { return a_mind.akRef && !a_mind.akRef->IsPlayerRef() ? a_mind.akRef : nullptr; }

		RE::Actor* ActorOf(RE::FormID a_id) { return a_id ? RE::TESForm::LookupByID<RE::Actor>(a_id) : nullptr; }

		int BaseSex(RE::Actor* a_actor)  // GetLeveledActorBase().GetSex()
		{
			auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
			return base ? static_cast<int>(base->GetSex()) : 0;
		}

		std::string Fmt(float a_value) { return std::format("{:.2f}", a_value); }

		bool IsBehaviourMasturbate() { return false; }  // DOM_Actor.is_behaviour_masturbate: masturbation is not ported
	}

	// =================================================================================================== arousal (9625)
	void Mind::set_arousal_factor(float value)  // 9630
	{
		Sex::HandleArousal(akRef, arousal_factor_, value, actorSex);
		arousal_factor_ = value;
	}

	void Mind::set_is_aroused_for(int value)  // 9641
	{
		if (is_aroused_for_ != 0 && value == 0) {
			aa_TryRemoveBlush();
		} else if (is_aroused_for_ == 0 && value > 0) {
			aa_TryApplyBlush();
		}
		is_aroused_for_ = value;
	}

	void Mind::set_is_enraptured_for(int value)  // 9656
	{
		if (is_enraptured_for_ != 0 && value == 0) {
			aa_TryRemoveDrool();
		} else if (is_enraptured_for_ == 0 && value > 0) {
			aa_TryApplyDrool();
		}
		is_enraptured_for_ = value;
	}

	bool Mind::IsAroused() { return is_aroused_for_ > 0; }  // 9666

	void Mind::HandleArousalOnUpdate()  // 9673
	{
		if (arousal_factor_ > 0.0f) {  // the update is every second
			set_arousal_factor(arousal_factor_ - 0.002f * (100.0f - PRISM_Sensuality()));  // 15 minutes from 100 to 0
			if (arousal_factor_ < 0.0f) {
				set_arousal_factor(0.0f);
			} else {
				IsArousedSpontaneously(PRISM_Sensuality() / 100.0f);
			}
		}
		if (is_aroused_for_ > 0) {
			set_is_aroused_for(is_aroused_for_ - 1);
			// DoM bug, fixed: "RandomFloat() < PRISM_Sensuality*0.5" (9691) compares [0, 1] with a 0..50 value and was true
			// for every actor above 2 sensuality; the chance is sensuality / 200
			if (arousal_factor_ > 200.0f && RandomFloat() * 100.0f < PRISM_Sensuality() * 0.5f) {
				// the masturbating behaviour is not ported (actor_alias.is_behaviour_masturbate is always false here), so the
				// orgasm of 9692-9703 cannot happen yet; the branch is kept for when it is
				if (IsBehaviourMasturbate() && ((actorSex % 2) == 1 || is_enraptured_for_ == 0)) {
					if (IsOrgasmingAfterArousal(MOD_SocialBoldness() * 0.1f)) {
						Diary::NotifyOrgasm(DiaryActorOf(*this), "masturbate", should_be_noorgasm(), was_allowed_toorgasm, false);  // 9698
					}
				}
			}
		}
		if (is_enraptured_for_ > 0) {
			set_is_enraptured_for(is_enraptured_for_ - 1);
		}
	}

	void Mind::IncreaseArousal(float amount, float reason_modifier)  // 9712
	{
		const float mod = PRISM_Sensuality() / 200.0f + 0.5f + reason_modifier / 10.0f;
		float       trainer_mod;
		if (IsFreePlayer()) {
			trainer_mod = 1.0f;
		} else if (sex_active) {
			RE::Actor* akAbuser = aa_GetCurrentSexTrainer();
			trainer_mod = sex_is_non_consensual ? core_GetPredatorModifier(akAbuser) : core_GetDeceiverModifier(akAbuser);
		} else {
			trainer_mod = core_GetDepraverModifier(aa_GetCurrentTrainer());
		}
		const float value = amount * mod * core_num("train_speed_arousal") * trainer_mod;
		if ((actorSex % 2) == 0 && is_enraptured_for_ > 0) {
			set_arousal_factor(arousal_factor_ + value / 10.0f);
			return;
		}
		set_arousal_factor(arousal_factor_ + value);
	}

	void Mind::IncreaseArousalMagic(float amount)  // 9736 (magical arousal: the lust potion)
	{
		if (amount > 0.0f) {
			IncreaseArousal(amount, MOD_SocialBoldness());
			set_is_aroused_for(static_cast<int>(PRISM_Sensuality() + 100.0f - PRISM_Smartness()));
			AddNextPraiseReason(19);  // "being a good horny pet"
		} else {
			if (IsOrgasmingAfterArousal(MOD_SocialBoldness() * 0.5f)) {
				Diary::NotifyOrgasm(DiaryActorOf(*this), "magic", should_be_noorgasm(), was_allowed_toorgasm, false);  // 9744
			}
			set_arousal_factor(arousal_factor_ / 100.0f);
			set_is_aroused_for(0);
		}
		set_HEXACO_Honesty(HEXACO_Honesty() + amount * RandG1());
		set_HEXACO_eXtraversion(HEXACO_eXtraversion() - amount * RandG1() * 2.0f);
		set_HEXACO_Agreeableness(HEXACO_Agreeableness() + amount * RandG1() * 2.0f);
		set_HEXACO_Openness(HEXACO_Openness() - amount * RandG1() * 2.0f);
		set_PRISM_Sensuality(PRISM_Sensuality() + amount * RandG1() * 3.0f);
		set_PRISM_Toughness(PRISM_Toughness() - amount * RandG1());
		set_PRISM_Submissivity(PRISM_Submissivity() + amount * RandG1() * 3.0f);
	}

	// =================================================================================================== virginity
	void Mind::RecoverVirginity()  // 9921
	{
		// Deviation: DOMSexlab.ClearStats (SexLab's stats of the actor) is not written - this port never touches
		// SexLab's stats (see ResetSexLabStats)
		set_virgin_status_vaginal(0);
		set_virgin_status_anal(0);
		set_virgin_status_oral(0);
		set_virgin_status_same(0);
		set_virgin_status_gang(0);
		// 9932: every status was just set to 0, so DoM's "never had sex" branch always runs
		set_number_of_sex(0);
		set_number_of_sexformoney(0);
		set_number_of_sexwithothers(0);
		set_number_of_rape(0);
		set_number_of_orgasm(0);
		IncreaseArousal(50.0f, MOD_SocialBoldness());
		UpdateRegistered();
		logger::info("mind: {} {:08X} virginity recovered", name, ref);
	}

	void Mind::RestoreVirginity()  // 9954
	{
		for (const char* f : { "DOMVirginOral", "DOMVirginVaginal", "DOMVirginAnal", "DOMVirginSame", "DOMVirginGangbang" }) {
			RemoveFaction(f);
		}
		// Deviation: DOM_Generator.GetVirginStatus would read the actor's JSON or generate the statuses again; the generator
		// runs only at the capture here, so the restored status is "virgin" (0) for every kind, as RecoverVirginity
		set_virgin_status_vaginal(0);
		set_virgin_status_anal(0);
		set_virgin_status_oral(0);
		set_virgin_status_same(0);
		set_virgin_status_gang(0);
		set_vaginal_training(0.0f);
		set_anal_training(0.0f);
		set_oral_training(0.0f);
		set_number_of_sex(0);
		set_number_of_sexformoney(0);
		set_number_of_sexwithothers(0);
		set_number_of_rape(0);
		set_number_of_orgasm(0);
		IncreaseArousal(50.0f, MOD_SocialBoldness());
		UpdateRegistered();
		logger::info("mind: {} {:08X} virginity restored", name, ref);
	}

	// =================================================================================================== events and sex
	// 10013-10050: DoM tracks each captive with SexLab (TrackActor + a mod event per actor). Here one native sink sees
	// every SexLab and OStim thread and calls the minds of the captives in it (Sex.cpp), so there is nothing to register.
	void Mind::RegisterModEvents() {}
	void Mind::UnregisterModEvents() {}
	void Mind::RegisterForSexEvents() {}
	void Mind::UnregisterForSexEvents() {}

	void Mind::BlockOrgasm() { block_orgasm = true; }               // 10071
	void Mind::BlockPlayerOrgasm() { block_orgasm_player = true; }  // 10075

	void Mind::handleOnSexStartImpl(RE::Actor* akOther, bool isVictim, bool hasPlayer, bool hasSexAlone, const std::vector<RE::Actor*>& positions)  // 10150
	{
		LogTrace("handleSexOnStart Scene was not started through DOM. Calling OnSexStart for actor.");
		Mind* akAnotherActor = akOther ? Find(akOther) : nullptr;
		if (akAnotherActor == this) {
			akAnotherActor = nullptr;
		}
		if (hasSexAlone) {
			aa_OnSexStartAlone();
		} else if (!hasPlayer) {
			aa_OnSexStartNPC(akOther, hasPlayer, isVictim);
		} else if (akAnotherActor) {
			aa_OnSexStart(akAnotherActor, hasPlayer, isVictim);
		} else {
			aa_OnSexStartPlayer(isVictim);
		}
		for (auto* akAnother : positions) {
			if (akAnother && akAnother != akOther && akAnother != akRef) {
				if (Mind* other = Find(akAnother)) {
					Find(akRef);  // Find rebinds the other mind only; keep this one's actor current
					aa_SetSexPartner(other);
				}
			}
		}
		LogTrace(std::format("handleSexOnStart should_be_naked={} should_wear_armor={} should_hold_weapons={}", should_be_naked(), should_wear_armor(),
			should_hold_weapons()));
		const bool hold = InFaction("DOMShouldHoldWeapons");
		const bool armor = should_wear_armor();
		was_should_be_naked_ = should_be_naked();
		was_should_hold_weapons_ = hold;
		was_should_wear_armor_ = armor;
		sex_orders_saved = true;
		const bool naked = core_bool("undressBeforeSex") ? true : should_be_naked();
		Clothes::SetOrders(akRef, naked, false, false, false, "sex started by another mod");  // 10209-10218
	}

	void Mind::handleSexStart(bool isVictim, const std::vector<std::string>& a_anim)  // 10221
	{
		LogTrace(std::format("handleSexStart isVictim={}", isVictim));
		sex_active = true;
		std::vector<std::string> anim = a_anim.empty() ? GetSexTags() : a_anim;
		float trainer_mod;
		if (act_has_sex_alone) {
			trainer_mod = 0.25f;
		} else if (sex_is_non_consensual) {
			trainer_mod = core_GetPredatorModifier(aa_GetCurrentSexTrainer());
		} else {
			// DoM bug, fixed: both branches read GetPredatorModifier (10232 / 10239); consensual sex is the deceiver's
			// skill, as in IncreaseArousal (9722)
			trainer_mod = core_GetDeceiverModifier(aa_GetCurrentSexTrainer());
		}

		IncreaseArousal(20.0f, MOD_SocialBoldness());  // maintain arousal
		IsArousedAfterSex(MOD_SocialBoldness());

		had_separate_orgasm = false;
		had_handle_orgasm = false;
		had_slso = false;

		float trainCount = 0.0f;
		if (!ostim_driven) {
			hadAnalSex = false;
			hadOralSex = false;
			hadVaginalSex = false;
			if (HasTag(anim, "Anal")) {
				trainCount += 1.0f;
				hadAnalSex = true;
			}
			if (HasTag(anim, "Oral")) {
				trainCount += 1.0f;
				hadOralSex = true;
			}
			if (HasTag(anim, "Vaginal")) {
				trainCount += 1.0f;
				hadVaginalSex = true;
			}
		}
		float multiplier = trainer_mod * getSexMultiplier(hadOralSex, hadVaginalSex, hadAnalSex) * core_num("train_speed_sex") / 100.0f;
		if (is_aroused_for_ > 0 || is_enraptured_for_ > 0) {
			multiplier *= 2.0f;
		}
		if (isVictim) {
			multiplier *= 2.0f;
		}

		if (!act_has_sex_alone && !ostim_driven) {
			if (virgin_status_oral() == 0 && hadOralSex) {
				if (aa_IsSceneReallyInMouth()) {
					set_virgin_status_oral(1);
					multiplier *= 1.5f;
					IncreaseArousal(20.0f, MOD_Oral());
				} else {
					multiplier *= 1.2f;
					IncreaseArousal(10.0f, MOD_Oral());
				}
				IsArousedAfterSex(MOD_Oral());
			}
			if (virgin_status_vaginal() == 0 && hadVaginalSex) {
				if (aa_IsSceneReallyPenetration()) {
					set_virgin_status_vaginal(1);
					multiplier *= 1.5f;
					IncreaseArousal(20.0f, MOD_Vaginal());
				} else {
					multiplier *= 1.2f;
					IncreaseArousal(10.0f, MOD_Vaginal());
				}
				IsArousedAfterSex(MOD_Vaginal());
			}
			if (virgin_status_anal() == 0 && hadAnalSex) {
				if (aa_IsSceneReallyPenetration()) {
					set_virgin_status_anal(1);
					multiplier *= 1.5f;
					IncreaseArousal(20.0f, MOD_Anal());
				} else {
					multiplier *= 1.2f;
					IncreaseArousal(10.0f, MOD_Anal());
				}
				IsArousedAfterSex(MOD_Anal());
			}
			if (virgin_status_gang() == 0 && sex_is_threesome) {
				set_virgin_status_gang(1);
				multiplier *= 1.5f;
				IncreaseArousal(20.0f, MOD_Creativity());
				IsArousedAfterSex(MOD_Creativity());
			}
			if ((HasTag(anim, "Lesbian") || HasTag(anim, "Gay")) && aa_IsSceneReallySameSex()) {
				if (virgin_status_same() == 0) {
					set_virgin_status_same(1);
					multiplier *= 1.5f;
					IncreaseArousal(20.0f, MOD_SocialBoldness());
				} else {
					multiplier *= 1.2f;
					IncreaseArousal(10.0f, MOD_SocialBoldness());
				}
				IsArousedAfterSex(MOD_SocialBoldness());
			}
		}

		if (!ostim_driven) {
			TrainAfterSex(multiplier, trainCount);  // train sex training and submission
		}

		if (act_has_sex_with_player) {
			set_number_of_sex(number_of_sex() + 1);
		} else if (!act_has_sex_alone) {
			set_number_of_sexwithothers(number_of_sexwithothers() + 1);
		} else {
			set_number_of_shame(number_of_shame() + 1);
		}
		if (act_has_sex_for_money) {
			set_number_of_sexformoney(number_of_sexformoney() + 1);
		}

		if (Rank("DOMActionTraining") == 3) {
			SetNextPraiseReasonSilent(51);  // "being a good sex trainer"
		} else if (act_has_sex_with_player) {
			SetNextPraiseReasonSilent(21);  // "being a good fucktoy"
		} else if (act_has_sex_alone) {
			SetNextPraiseReasonSilent(19);  // "being a good horny pet"
		} else if (act_has_sex_for_money) {
			SetNextPraiseReasonSilent(53);  // "being a good whore"
		} else if (aa_GetSexTrainer()) {
			SetNextPraiseReasonSilent(21);  // "being a good fucktoy"
		} else {
			SetNextPraiseReasonSilent(58);  // "being a good sex pet"
		}
		logger::info("mind: {} {:08X} sex started (victim {}, oral {}, vaginal {}, anal {}, with player {}, alone {}, OStim {}, x{})", name, ref, isVictim,
			hadOralSex, hadVaginalSex, hadAnalSex, act_has_sex_with_player, act_has_sex_alone, ostim_driven, Fmt(multiplier));
	}

	bool Mind::HasArmedAct() { return armed_vaginal || armed_anal || armed_oral || armed_same || armed_gang; }  // 10418

	void Mind::ClearArmedActs()  // 10422
	{
		armed_vaginal = armed_anal = armed_oral = armed_same = armed_gang = false;
	}

	void Mind::DemoteUnarmedPendings()  // 10432: a pending virginity this thread did not arm is dropped
	{
		if (virgin_status_vaginal() == 1 && !armed_vaginal) {
			set_virgin_status_vaginal(0);
		}
		if (virgin_status_anal() == 1 && !armed_anal) {
			set_virgin_status_anal(0);
		}
		if (virgin_status_oral() == 1 && !armed_oral) {
			set_virgin_status_oral(0);
		}
		if (virgin_status_same() == 1 && !armed_same) {
			set_virgin_status_same(0);
		}
		if (virgin_status_gang() == 1 && !armed_gang) {
			set_virgin_status_gang(0);
		}
	}

	void Mind::SetOStimDriven(bool value) { ostim_driven = value; }  // 10450

	void Mind::BeginOStimThread(int TID)  // 10468: idempotent per thread id
	{
		if (ostim_thread_id == TID) {
			return;
		}
		ostim_thread_id = TID;
		ostim_driven = true;
		ostim_acts_pending = false;
		ClearArmedActs();
		had_handle_orgasm = false;
		had_separate_orgasm = false;
		had_orgasm_ = false;
		hadVaginalSex = hadAnalSex = hadOralSex = false;
		// orphaned pendings of an earlier scene that never committed
		if (virgin_status_vaginal() == 1) {
			set_virgin_status_vaginal(0);
		}
		if (virgin_status_anal() == 1) {
			set_virgin_status_anal(0);
		}
		if (virgin_status_oral() == 1) {
			set_virgin_status_oral(0);
		}
		if (virgin_status_same() == 1) {
			set_virgin_status_same(0);
		}
		if (virgin_status_gang() == 1) {
			set_virgin_status_gang(0);
		}
	}

	bool Mind::HasOStimThread(int TID) { return ostim_thread_id == TID; }  // 10504

	void Mind::RegisterOStimAct(bool isVaginal, bool isAnal, bool isOral, bool isOralVirginity, bool isSameSex, bool hasPlayer, int TID)  // 10523
	{
		BeginOStimThread(TID);
		sex_with_player = hasPlayer;
		ostim_driven = true;
		if (isVaginal) {
			hadVaginalSex = true;
			ostim_acts_pending = true;
			armed_vaginal = true;
			if (virgin_status_vaginal() == 0) {
				set_virgin_status_vaginal(1);
			}
		}
		if (isAnal) {
			hadAnalSex = true;
			ostim_acts_pending = true;
			armed_anal = true;
			if (virgin_status_anal() == 0) {
				set_virgin_status_anal(1);
			}
		}
		if (isOral) {
			hadOralSex = true;
			ostim_acts_pending = true;
			armed_oral = true;
			if (isOralVirginity && virgin_status_oral() == 0) {
				set_virgin_status_oral(1);
			}
		}
		if (isSameSex) {
			armed_same = true;
			if (virgin_status_same() == 0) {
				set_virgin_status_same(1);
			}
		}
		if (sex_is_threesome) {
			armed_gang = true;
			if (virgin_status_gang() == 0) {
				set_virgin_status_gang(1);
			}
		}
	}

	bool Mind::PromoteVirginity(std::string vtype, bool HasPlayer)  // 10581: one virginity now instead of at orgasm
	{
		const auto t = Lower(vtype);
		if (t == "vaginal" && virgin_status_vaginal() <= 1) {
			SendNotification("This was tight! It looks like " + name + " was a virgin");
			if (HasPlayer) {
				set_virgin_status_vaginal(2);
				IncreaseArousal(10.0f, MOD_Vaginal());
				SetNextPraiseReasonSilent(26);  // "giving virginity"
			} else {
				set_virgin_status_vaginal(3);
			}
			return true;
		}
		if (t == "anal" && virgin_status_anal() <= 1) {
			SendNotification("This was tense! It looks like it was " + name + "'s first time in the ass");
			if (HasPlayer) {
				set_virgin_status_anal(2);
				IncreaseArousal(10.0f, MOD_Anal());
				SetNextPraiseReasonSilent(28);  // "giving anal virginity"
			} else {
				set_virgin_status_anal(3);
			}
			return true;
		}
		if (t == "oral" && virgin_status_oral() <= 1) {
			SendNotification("This was unexpected! It looks like it was " + name + "'s first oral sex");
			if (HasPlayer) {
				set_virgin_status_oral(2);
				IncreaseArousal(10.0f, MOD_Oral());
				SetNextPraiseReasonSilent(27);  // "giving oral virginity"
			} else {
				set_virgin_status_oral(3);
			}
			return true;
		}
		if (t == "samesex" && virgin_status_same() <= 1) {
			if (HasPlayer && actorSex == player_GetPlayerSex()) {
				set_virgin_status_same(2);
				IncreaseArousal(10.0f, MOD_SocialBoldness());
				SetNextPraiseReasonSilent(26);  // "giving virginity"
			} else {
				set_virgin_status_same(3);
			}
			SendNotification((actorSex % 2) == 0 ? "This was interesting! It looks like it was " + name + "'s first gay sex" :
			                                       "This was interesting! It looks like it was " + name + "'s first lesbian sex");
			return true;
		}
		if (t == "gangbang" && virgin_status_gang() <= 1) {
			SendNotification("This was fun! It looks like " + name + " never had a gangbang");
			if (HasPlayer) {
				set_virgin_status_gang(2);
				IncreaseArousal(10.0f, MOD_Creativity());
				SetNextPraiseReasonSilent(30);  // "being in a gangbang"
			} else {
				set_virgin_status_gang(3);
			}
			return true;
		}
		return false;
	}

	void Mind::ApplyOStimSexTraining()  // 10653: the acts since the last orgasm, then cleared
	{
		float trainCount = (hadAnalSex ? 1.0f : 0.0f) + (hadOralSex ? 1.0f : 0.0f) + (hadVaginalSex ? 1.0f : 0.0f);
		if (trainCount == 0.0f) {
			ostim_acts_pending = false;
			return;
		}
		float trainer_mod = 0.25f;
		if (!act_has_sex_alone) {
			trainer_mod = core_GetPredatorModifier(aa_GetCurrentSexTrainer());
		}
		float multiplier = trainer_mod * getSexMultiplier(hadOralSex, hadVaginalSex, hadAnalSex) * core_num("train_speed_sex") / 100.0f;
		if (is_aroused_for_ > 0 || is_enraptured_for_ > 0) {
			multiplier *= 2.0f;
		}
		if (sex_is_non_consensual) {
			multiplier *= 2.0f;
		}
		TrainAfterSex(multiplier, trainCount);
		hadVaginalSex = hadAnalSex = hadOralSex = false;
		ostim_acts_pending = false;
	}

	void Mind::FinishOStimThread()  // 10694: only a thread that detected something is flushed
	{
		if (ostim_driven && !had_handle_orgasm && HasArmedAct()) {
			handleSexOrgasm(sex_with_player);
		}
		ostim_driven = false;
		ostim_acts_pending = false;
		ostim_thread_id = -1;
	}

	void Mind::handleSeparateOrgasm(RE::Actor* a_orgasming, bool hasPlayer)  // 10708 handleSeparateOrgasmEvent
	{
		had_slso = true;
		if (a_orgasming != akRef && !block_orgasm_player) {
			if (is_player_slave()) {
				SendNotification(hasPlayer ? name + " squirms under your grasp as your orgasm submerges you" :
				                             name + " squirms under " + GetOwnerPossessive() + " grasp as " + GetOwnerPossessive() + " orgasm submerges " +
				                                 GetOwnerObjective());
			} else {
				SendNotification(name + " squirms under " + GetOwnerTitle() + " grasp as " + GetOwnerPossessive() + " orgasm submerges " + GetOwnerObjectPronoun());
			}
			IncreaseArousal(20.0f, MOD_Naivety());
			return;
		}
		had_separate_orgasm = true;
		handleSexOrgasm(hasPlayer);
	}

	void Mind::handleSexOrgasm(bool HasPlayer)  // 10741
	{
		if (ostim_driven) {
			DemoteUnarmedPendings();
		}
		if (!had_slso && !block_orgasm_player) {
			had_slso = true;
			LogTrace(std::format("handleSexOrgasm: {} slave={} player slave={}", name, is_slave(), is_player_slave()));
			if (is_player_slave()) {
				SendNotification(HasPlayer ? name + " squirms under your grasp as your orgasm submerges you" :
				                             name + " squirms under " + GetOwnerPossessive() + " grasp as " + GetOwnerPossessive() + " orgasm submerges " +
				                                 GetOwnerObjective());
			} else {
				SendNotification(name + " squirms under " + GetOwnerTitle() + " grasp as " + GetOwnerPossessive() + " orgasm submerges " + GetOwnerObjective());
			}
			IncreaseArousal(20.0f, MOD_Naivety());
		}

		had_orgasm_ = false;
		had_handle_orgasm = true;
		IsArousedAfterSex(MOD_SocialBoldness());  // chance on arousal
		float chance = 0.0f;
		if (is_aroused_for_ > 0) {  // chance on orgasm
			if (hadVaginalSex) {
				chance = MOD_Vaginal();
			}
			if (hadAnalSex && MOD_Anal() > chance) {
				chance = MOD_Anal();
			}
			if (hadOralSex && chance == 0.0f) {
				chance = MOD_Oral();
			} else if ((hadOralSex && virgin_status_oral() == 1) && MOD_Oral() > chance) {
				chance = MOD_Oral();
			}
		}
		int virgin_results = 0;
		if (!act_has_sex_alone) {
			if (virgin_status_same() == 1) {
				if (HasPlayer && actorSex == player_GetPlayerSex()) {
					set_virgin_status_same(2);
					IncreaseArousal(10.0f, MOD_SocialBoldness());
					SetNextPraiseReasonSilent(26);  // "giving virginity"
				} else {
					set_virgin_status_same(3);
				}
				SendNotification((actorSex % 2) == 0 ? "This was interesting! It looks like it was " + name + "'s first gay sex" :
				                                       "This was interesting! It looks like it was " + name + "'s first lesbian sex");
				chance *= 2.0f;
				virgin_results = 1;
			}
			if (virgin_status_oral() == 1) {
				SendNotification("This was unexpected! It looks like it was " + name + "'s first oral sex");
				if (HasPlayer) {
					set_virgin_status_oral(2);
					IncreaseArousal(10.0f, MOD_Oral());
					SetNextPraiseReasonSilent(27);  // "giving oral virginity"
				} else {
					set_virgin_status_oral(3);
				}
				chance *= 2.0f;
				virgin_results += 2;
			}
			if (virgin_status_anal() == 1) {
				SendNotification("This was tense! It looks like it was " + name + "'s first time in the ass");
				if (HasPlayer) {
					set_virgin_status_anal(2);
					IncreaseArousal(10.0f, MOD_Anal());
					SetNextPraiseReasonSilent(28);  // "giving anal virginity"
				} else {
					set_virgin_status_anal(3);
				}
				chance *= 2.0f;
				virgin_results += 4;
			}
			if (virgin_status_vaginal() == 1) {
				SendNotification("This was tight! It looks like " + name + " was a virgin");
				if (HasPlayer) {
					set_virgin_status_vaginal(2);
					IncreaseArousal(10.0f, MOD_Vaginal());
					SetNextPraiseReasonSilent(26);  // "giving virginity"
				} else {
					set_virgin_status_vaginal(3);
				}
				chance *= 2.0f;
				virgin_results += 8;
			}
			if (virgin_status_gang() == 1) {
				SendNotification("This was fun! It looks like " + name + " never had a gangbang");
				if (HasPlayer) {
					set_virgin_status_gang(2);
					IncreaseArousal(10.0f, MOD_Creativity());
					SetNextPraiseReasonSilent(30);  // "being in a gangbang"
				} else {
					set_virgin_status_gang(3);
				}
				chance *= 2.0f;
				virgin_results += 16;
			}
		}

		const auto notifyOrgasm = [&] {
			if (sex_is_non_consensual) {
				Diary::NotifyOrgasm(DiaryActorOf(*this), "rape", should_be_noorgasm(), was_allowed_toorgasm, true);  // 10857 / 10878
			} else if (!act_has_sex_alone) {
				Diary::NotifyOrgasm(DiaryActorOf(*this), "sex", should_be_noorgasm(), was_allowed_toorgasm, false);
			} else {
				Diary::NotifyOrgasm(DiaryActorOf(*this), "masturbate", should_be_noorgasm(), was_allowed_toorgasm, false);
			}
		};
		if (core_bool("separateOrgasmToggle")) {
			had_orgasm_ = had_separate_orgasm;
			if (IsOrgasmingAfterArousal(1000.0f)) {
				notifyOrgasm();
			}
		} else if (chance > 0.0f) {
			if (is_aroused_for_ > 0 && is_aroused_for_ < 10) {
				set_is_aroused_for(10);
			} else if (is_aroused_for_ <= 0 && RandomFloat() < chance) {
				set_is_aroused_for(10);
				chance *= 0.3f;
			}
			had_orgasm_ = IsOrgasmingAfterArousal(chance);
			if (had_orgasm_) {
				notifyOrgasm();
			}
		}

		if (virgin_results != 0) {
			if ((virgin_results % 2) == 1 && virgin_status_same() == 2) {
				Diary::NotifyLostVirginity(DiaryActorOf(*this), "same", had_orgasm_, sex_is_non_consensual);  // 10891
			}
			// DoM bug, fixed: "(virgin_results % 4)/2 == 2" (10894) can never be true, so a lost oral virginity was
			// never written to the diary; the oral bit is 1
			if ((virgin_results % 4) / 2 == 1 && virgin_status_oral() == 2) {
				Diary::NotifyLostVirginity(DiaryActorOf(*this), "oral", had_orgasm_, sex_is_non_consensual);
			}
			if ((virgin_results % 8) / 4 == 1 && virgin_status_anal() == 2) {
				Diary::NotifyLostVirginity(DiaryActorOf(*this), "anal", had_orgasm_, sex_is_non_consensual);
			}
			if ((virgin_results % 16) / 8 == 1 && virgin_status_vaginal() == 2) {
				Diary::NotifyLostVirginity(DiaryActorOf(*this), "vaginal", had_orgasm_, sex_is_non_consensual);
			}
			if ((virgin_results % 32) / 16 == 1 && virgin_status_gang() == 2) {
				Diary::NotifyLostVirginity(DiaryActorOf(*this), "gang", had_orgasm_, sex_is_non_consensual);
			}
		}

		if (HasPlayer) {
			// DOMPlayerAlias.HasFlingWith (the player's lovers) is not ported
		} else if (act_has_sex_alone) {
			SetNextPraiseReasonSilent(20);  // "being a lustful pet"
		} else if (!aa_GetSexTrainer()) {
			SetNextPraiseReasonSilent(had_orgasm_ ? 54 : 53);  // "being a lustful whore" / "being a good whore"
		}

		if (ostim_acts_pending) {
			ApplyOStimSexTraining();  // OStim trains at every climax for what happened since the previous one
		}
		if (ostim_driven) {
			ClearArmedActs();
		}
		logger::info("mind: {} {:08X} orgasm check: chance {} -> orgasm {} (aroused {}, virginities 0x{:02X})", name, ref, Fmt(chance), had_orgasm_, is_aroused_for_,
			virgin_results);
	}

	void Mind::SetSexTags(const std::vector<std::string>& anim) { sex_global_tags = anim; }  // 10952 (the SLP+ re-registration is not needed)

	std::vector<std::string> Mind::GetSexTags() { return sex_global_tags; }  // 10957

	void Mind::handleSexEnd(const std::vector<std::string>& anim, bool HasPlayer)  // 10961
	{
		const std::string hh = (actorSex % 2) == 0 ? "boy" : "girl";
		RE::Actor* actor_current_trainer = aa_GetCurrentSexTrainer();

		if (InFaction("DOMActionTraining") || sex_is_dominant) {
			// actor_alias.GetCurrentTrainee(): trainees are not ported (nobody), so DoM goes to its partner branch
			if (Mind* thePartner = aa_GetSexTrainer()) {
				Find(akRef);
				SendNotificationAbuse(name + " had fun with " + thePartner->getName());
				if (aa_is_trainer() || !is_slave()) {
					if (sex_is_non_consensual) {
						TrainSkillPredator(0.5f);
						SetNextPraiseReasonSilent(51);  // "being a good sex trainer"
						CheckAndRegisterKink(102, 1.0f);  // "training sex slaves"
					} else {
						TrainSkillDeceiver(0.5f);
						SetNextPraiseReasonSilent(44);  // "being a devoted slaver"
						CheckAndRegisterKink(104, 1.0f);  // "breaking slaves"
					}
				}
			} else if (RE::Actor* theActor = aa_GetActorPartner()) {
				SendNotificationAbuse(name + " had fun with " + theActor->GetDisplayFullName());
			} else {
				SendNotificationAbuse(name + " had sex with someone");
			}
		} else if (is_slave() || sex_is_non_consensual) {
			if (!act_has_sex_alone) {
				SendNotificationAbuse("Teaching " + GetMoodNameThirdPerson() + name + " how to be a good " + hh);
				core_TrainSkill(actor_current_trainer, sex_is_non_consensual ? 15 : 17, 0.5f);  // DOM01.TrainSkillPredator / Deceiver
				// HasPlayer: DOMPlayerAlias.HasFlingWith / HasSexWith (the player's lovers) are not ported
				if (act_has_sex_for_money) {
					SetNextPraiseReasonSilent(53);  // "being a good whore"
					CheckAndRegisterKink(67, 1.0f);  // "being whored"
				}
			} else {
				SendNotificationAbuse(GetMoodNameThirdPerson() + name + " taught " + actorObjective + "self how to be a good " + hh);
				core_TrainSkill(actor_current_trainer, 14, 0.5f);  // DOM01.TrainSkillDepraver
				CheckAndRegisterKink(71, 2.0f);  // "being forced to masturbate"
			}
		}

		if (HasPlayer) {
			Diary::NotifyEndSex(DiaryActorOf(*this), current_punishment_type, current_punishment_reason_name, hadOralSex, hadVaginalSex, hadAnalSex, had_orgasm_,
				sex_is_non_consensual);  // 11038
		}
		if (sex_is_non_consensual && !sex_is_dominant) {
			if (HasPlayer) {
				EndPunishing(PlayerRef(), "rape");
			} else if (Mind* trainer = aa_GetSexTrainer()) {
				RE::Actor* by = trainer->akRef;
				Find(akRef);
				EndPunishing(by, "rape");
			} else if (RE::Actor* partner = aa_GetActorPartner()) {
				EndPunishing(partner, "rape");
			} else {
				EndPunishing(actor_current_trainer, "rape");
			}
		}

		if (hidden_kinks_nb > 0 && !act_has_sex_alone) {
			// both dominant and submissive positions
			if (HasTag(anim, "Kissing")) {
				CheckAndRegisterKink(30, 2.0f);  // "being kissed"
			}
			if (HasTag(anim, "Forced") || HasTag(anim, "Rough") || HasTag(anim, "Aggressive")) {
				CheckAndRegisterKink(32, 1.0f);  // "having rough sex"
			}
			if (HasTag(anim, "Loving")) {
				CheckAndRegisterKink(34, 2.0f);  // "having loving sex"
			}
			if (sex_is_threesome || HasTag(anim, "Orgy")) {
				CheckAndRegisterKink(35, 2.0f);  // "having a threesome"
			}
			if (aa_is_in_dungeon()) {
				CheckAndRegisterKink(36, 1.5f);  // "doing it in a dungeon"
			}
			if (aa_is_in_city()) {
				CheckAndRegisterKink(37, 1.5f);  // "doing it in a public place"
			}
			if ((actorSex % 2) == 1 && HasTag(anim, "Lesbian")) {
				CheckAndRegisterKink(48, 1.0f);  // "doing it with another girl"
			}
			if ((actorSex % 2) == 0 && HasTag(anim, "Gay")) {
				CheckAndRegisterKink(48, 1.0f);  // "doing it with another dude"
			}
			if (HasTag(anim, "69")) {
				CheckAndRegisterKink(50, 2.0f);  // "doing a 69"
			}
			if (sex_with_creature || HasTag(anim, "Creature")) {
				CheckAndRegisterKink(57, 2.0f);  // "being fucked by a creature"
			}
			if (sex_with_animal || HasTag(anim, "Animal")) {
				CheckAndRegisterKink(58, 2.0f);  // "being fucked by an animal"
			}
			if (sex_with_undead || HasTag(anim, "Undead")) {
				CheckAndRegisterKink(59, 2.0f);  // "being fucked by the undead"
			}
			if (sex_with_animunculi || HasTag(anim, "DwarvenBallistas") || HasTag(anim, "DwarvenCenturion") || HasTag(anim, "DwarvenSphere") ||
				HasTag(anim, "DwarvenSpider")) {
				CheckAndRegisterKink(89, 2.0f);  // "being fucked by a animunculi"
			}
			if (sex_with_taboo) {
				CheckAndRegisterKink(60, 2.0f);  // "having taboo sex"
			}
			if (sex_is_interracial) {
				CheckAndRegisterKink(63, 2.0f);  // "having interracial sex"
			}
			if (sex_with_inlaw) {
				CheckAndRegisterKink(64, 2.0f);  // "having sex with an inlaw"
			}
			if (sex_with_relative) {
				CheckAndRegisterKink(65, 2.0f);  // "having sex with a relative"
			}
			if (!sex_is_dominant) {  // submissive position
				if (sex_is_non_consensual) {
					CheckAndRegisterKink(31, 1.0f);  // "being raped"
				}
				if (aa_IsTied() || HasTag(anim, "Bound")) {
					CheckAndRegisterKink(33, 2.0f);  // "having tied-up sex"
				}
				if (HasTag(anim, "Handjob")) {
					CheckAndRegisterKink(40, 2.0f);  // "giving a handjob"
				}
				if (HasTag(anim, "Footjob")) {
					CheckAndRegisterKink(41, 2.0f);  // "giving a footjob"
				}
				if ((actorSex % 2) == 1 && HasTag(anim, "Boobjob")) {
					CheckAndRegisterKink(42, 2.0f);  // "giving a boobjob"
				}
				if (HasTag(anim, "Blowjob")) {
					CheckAndRegisterKink(43, 1.0f);  // "giving a blowjob"
				}
				if (HasTag(anim, "Creampie")) {
					CheckAndRegisterKink(44, 2.0f);  // "getting creampied"
				}
				if (HasTag(anim, "Facial")) {
					CheckAndRegisterKink(45, 2.0f);  // "getting a facial"
				}
				if (HasTag(anim, "CumInMouth")) {
					CheckAndRegisterKink(46, 2.0f);  // "getting cum in mouth"
				}
				if (HasTag(anim, "Cunnilingus")) {
					CheckAndRegisterKink(47, 1.0f);  // "giving a cunnilingus"
				}
				if (HasTag(anim, "Fisting")) {
					CheckAndRegisterKink(49, 2.0f);  // "getting fisted"
				}
				if (HasTag(anim, "Holding") || HasTag(anim, "Hugging")) {
					CheckAndRegisterKink(51, 2.0f);  // "being held while fucked"
				}
				if (HasTag(anim, "Cowgirl") || HasTag(anim, "ReverseCowgirl")) {
					CheckAndRegisterKink(52, 2.0f);  // "being fucked cowgirl style"
				}
				if (HasTag(anim, "Doggy") || HasTag(anim, "Doggystyle")) {
					CheckAndRegisterKink(53, 2.0f);  // "being fucked doggy style"
				}
				if (HasTag(anim, "Standing")) {
					CheckAndRegisterKink(54, 2.0f);  // "being fucked standing"
				}
				if (hadAnalSex) {
					CheckAndRegisterKink(55, 1.0f);  // "getting fucked in the ass"
				}
				if (drunk_level_ > 1) {
					CheckAndRegisterKink(56, 2.0f);  // "getting fucked while drunk"
				}
			} else if (!sex_is_threesome) {  // dominant position ignores threesomes
				if ((actorSex % 2) == 0 && HasTag(anim, "Handjob")) {
					CheckAndRegisterKink(110, 2.0f);  // "getting a handjob"
				}
				if ((actorSex % 2) == 1 && HasTag(anim, "Hands")) {
					CheckAndRegisterKink(110, 2.0f);  // "getting fondled by hand"
				}
				if ((actorSex % 2) == 0 && HasTag(anim, "Footjob")) {
					CheckAndRegisterKink(111, 2.0f);  // "getting a footjob"
				}
				if ((actorSex % 2) == 1 && HasTag(anim, "Feet")) {
					CheckAndRegisterKink(111, 2.0f);  // "getting fondled by foot"
				}
				if ((actorSex % 2) == 0 && HasTag(anim, "Boobjob")) {
					CheckAndRegisterKink(112, 2.0f);  // "getting a boobjob"
				}
				if ((actorSex % 2) == 0 && HasTag(anim, "Blowjob")) {
					CheckAndRegisterKink(113, 1.0f);  // "getting a blowjob"
				}
				if ((actorSex % 2) == 1 && HasTag(anim, "Cunnilingus")) {
					CheckAndRegisterKink(113, 1.0f);  // "getting a cunnilingus"
				}
				if (HasTag(anim, "Fisting") && HasHiddenKink(119)) {
					CheckAndRegisterKink(119, 2.0f);  // "fisting someone"
				}
				if (HasTag(anim, "Cowgirl") || HasTag(anim, "ReverseCowgirl")) {
					CheckAndRegisterKink(122, 2.0f);  // "doing it cowgirl style"
				}
				if (HasTag(anim, "Doggy") || HasTag(anim, "Doggystyle")) {
					CheckAndRegisterKink(123, 2.0f);  // "doing it doggy style"
				}
				if (HasTag(anim, "Standing")) {
					CheckAndRegisterKink(124, 2.0f);  // "doing it standing"
				}
				if (HasTag(anim, "Anal")) {
					CheckAndRegisterKink(125, 1.0f);  // "fucking someone in the ass"
				}
				if (drunk_level_ > 1) {
					CheckAndRegisterKink(126, 2.0f);  // "fucking while drunk"
				}
			}
		}
		OnEndSex(had_orgasm_);
		if (!IsSad() && (sex_is_non_consensual || HasTag(anim, "Forced") || HasTag(anim, "Rough") || HasTag(anim, "Aggressive"))) {
			MakeSadFor(10.0f);
		}
		if (HasTag(anim, "Oral")) {
			SetNextPraiseReasonSilent((aa_GetSexPartnerGender() % 2) == 0 ? 55 : 60);  // "sucking like a queen" / "licking like a queen"
		}
		if (HasTag(anim, "Vaginal")) {
			SetNextPraiseReasonSilent(56);  // "having a soft pussy"
		}
		if (HasTag(anim, "Anal")) {
			SetNextPraiseReasonSilent(57);  // "being an ass whore"
			const float x = (anal_training() / 100.0f + MOD_Inquisitiveness()) / 2.0f;
			if (RandomFloat() > x) {
				aa_TryApplyTears();
			}
		}
		if (!IsSad() && sex_is_non_consensual) {
			MakeAshamedFor(10.0f);
		}

		logger::info("mind: {} {:08X} sex ended (with player {}, orgasm {}, non-consensual {}, mood {})", name, ref, HasPlayer, had_orgasm_, sex_is_non_consensual,
			MoodName(mood_));
		RedressAfterSex(actor_current_trainer);  // !is_player_actor: a mind here is never the player
		aa_OnSexEnd();

		hadAnalSex = hadOralSex = hadVaginalSex = false;
		block_orgasm = false;
		block_orgasm_player = false;
		sex_active = false;
		sex_is_non_consensual = false;
		sex_is_dominant = false;
		sex_is_threesome = false;
		sex_is_interracial = false;
		sex_with_player = false;
		sex_with_animal = sex_with_undead = sex_with_creature = sex_with_animunculi = false;
		sex_with_taboo = sex_with_inlaw = sex_with_relative = false;
	}

	void Mind::StartSexualAbuse()  // 11322
	{
		abuse_type = "sexual";
		hadOralSex = hadAnalSex = hadVaginalSex = false;
		set_ticks_since_last_punished(0);
		time_last_abused = GetCurrentGameTime();
		time_last_resilience = time_last_abused;
	}

	void Mind::TrainAfterSex(float multiplier, float trainCount)  // 11332
	{
		if (trainCount == 0.0f) {
			TrainVaginal(5.0f * multiplier);
			return;
		}
		TrainSubmission(multiplier * 0.5f);
		TrainHumiliation(multiplier * 0.25f);
		TrainRespect(multiplier * 0.25f);
		const float mult_count = multiplier / trainCount;
		if (hadAnalSex) {
			TrainAnal(5.0f * mult_count);
		}
		if (hadOralSex) {
			TrainOral(5.0f * mult_count);
		}
		if (hadVaginalSex) {
			TrainVaginal(5.0f * mult_count);
		}
		const bool dwarven = aa_has_dwarven_device();
		if (aa_has_plug_vaginal()) {
			if (hadOralSex) {
				TrainVaginal((dwarven ? 1.5f : 1.25f) * mult_count);
			}
			if (hadAnalSex) {
				TrainVaginal((dwarven ? 3.0f : 2.5f) * mult_count);
			}
		}
		if (aa_has_plug_anal()) {
			if (hadOralSex) {
				TrainAnal((dwarven ? 1.5f : 1.25f) * mult_count);
			}
			if (hadVaginalSex) {
				TrainAnal((dwarven ? 3.0f : 2.5f) * mult_count);
			}
		}
	}

	bool Mind::IsArousedAfterSex(float base_chance)  // 11388
	{
		if (arousal_factor_ < 100.0f) {
			return false;
		}
		if ((actorSex % 2) == 0 && is_enraptured_for_ > 0) {  // only females, or males who recovered from the last orgasm
			return false;
		}
		if (is_aroused_for_ > 0) {  // maintain arousal
			is_aroused_for_ = static_cast<int>(PRISM_Sensuality() * 0.5f + submission() * 0.5f);
			return false;
		}
		if (RandomFloat() * 100.0f < submission() || RandomFloat() * 10.0f < base_chance) {
			float chance = 0.0f;
			if (hadVaginalSex && MOD_Vaginal() > chance) {
				chance = MOD_Vaginal();
			} else if (hadAnalSex && MOD_Anal() > chance) {
				chance = MOD_Anal();
			} else if (hadOralSex && MOD_Oral() > chance) {
				chance = MOD_Oral();
			} else if (IsDevoted()) {
				chance = MOD_SocialBoldness();
			} else {
				chance = MOD_Ingenuity();
			}
			if (RandomFloat() < chance) {
				if (is_enraptured_for_ > 0) {
					set_is_enraptured_for(0);
				}
				set_is_aroused_for(static_cast<int>(PRISM_Sensuality() * 0.5f + submission() * 0.5f));
				AddNextPraiseReason(19);  // "being a good horny pet"
				return true;
			}
		}
		return false;
	}

	bool Mind::IsArousedAfterShame(float base_chance)  // 11429
	{
		if (arousal_factor_ < 100.0f) {
			return false;
		}
		if ((actorSex % 2) == 0 && is_enraptured_for_ > 0) {
			return false;
		}
		if (is_aroused_for_ > 0) {  // maintain arousal
			set_is_aroused_for(static_cast<int>(PRISM_Sensuality() * 0.5f + humiliation() * 0.5f));
			return false;
		}
		if (RandomFloat() * 100.0f < humiliation() || RandomFloat() * 10.0f < base_chance) {
			const float chance = IsDevoted() ? MOD_SocialBoldness() : MOD_Ingenuity();
			if (RandomFloat() < chance) {
				if (is_enraptured_for_ > 0) {
					set_is_enraptured_for(0);
				}
				if (is_aroused_for_ == 0) {
					aa_ChooseAnswerAroused();
				}
				set_is_aroused_for(static_cast<int>(PRISM_Sensuality() * 0.5f + humiliation() * 0.5f));
				AddNextPraiseReason(19);  // "being a good horny pet"
				return true;
			}
		}
		return false;
	}

	void Mind::IsArousedSpontaneously(float base_chance)  // 11469
	{
		if (arousal_factor_ < 100.0f) {
			return;
		}
		if ((actorSex % 2) == 0 && is_enraptured_for_ > 0) {
			return;
		}
		if (is_aroused_for_ > 10) {
			return;
		}
		const float training = (humiliation() + submission()) / 2.0f;
		if (RandomFloat() * 100.0f < training || RandomFloat() * 10.0f < base_chance) {
			if (RandomFloat() < MOD_Ingenuity()) {
				if (is_enraptured_for_ > 0) {
					set_is_enraptured_for(0);
				}
				if (is_aroused_for_ == 0) {
					aa_ChooseAnswerAroused();
				}
				set_is_aroused_for(static_cast<int>(PRISM_Sensuality() * 0.5f + training * 0.5f));
				SetNextPraiseReasonSilent(19);  // "being a good horny pet"
			}
		}
	}

	bool Mind::IsOrgasmingAfterArousal(float base_chance)  // 11502
	{
		LogTrace(std::format("IsOrgasmingAfterArousal() arousal_factor={} enraptured={} aroused={}", Fmt(arousal_factor_), is_enraptured_for_, is_aroused_for_));
		if (block_orgasm) {
			return false;
		}
		if (is_aroused_for_ <= 0) {  // no orgasm without arousal
			return false;
		}
		if ((actorSex % 2) == 0 && is_enraptured_for_ > 0) {  // no double orgasm for males
			return false;
		}
		int enraptured_max = static_cast<int>(MOD_Orgasm() * 10.0f + submission() * 0.5f);
		if (enraptured_max < 4) {
			enraptured_max = 4;
		}
		if ((actorSex % 2) == 1 && is_enraptured_for_ > enraptured_max - 4) {  // no double orgasm for 4 ticks for females
			return false;
		}
		float chance = base_chance * MOD_Orgasm() * core_num("train_speed_orgasm");
		if (chance > 0.5f) {
			chance = 0.5f + (chance - 0.5f) / 20.0f;
		}
		if ((actorSex % 2) == 0) {
			chance = chance * 2.0f + 0.1f;  // males get a higher chance, but less effect
		}
		chance += getArousalBonus();
		if (WasWarned(20) || WasWarned(21)) {  // "refusing to masturbate" || "no_sex"
			chance += 0.1f;
		}
		if (whipping_active) {
			if (whipping_reason == 20 || whipping_reason == 21) {
				chance += 0.1f;
			}
			// DoM bug, fixed: "RandomFloat() < PRISM_Submissivity" (11543) compares [0, 1] with a 0..100 trait and was always
			// true; the chance is the trait in percent
			if (RandomFloat() * 100.0f < PRISM_Submissivity()) {
				chance += 0.1f;
			}
		}
		if (should_be_noorgasm()) {
			if (IsDevoted()) {  // loving slaves
				if (was_allowed_toorgasm) {
					if (submission() >= 100.0f) {
						chance += RandomFloat() * 100.0f < love_desire() ? 0.35f : 0.25f;
					} else if (RandomFloat() * 100.0f < submission()) {
						chance += 0.2f;
					} else {
						chance += 0.15f;
					}
				} else if (submission() >= 100.0f) {
					chance -= RandomFloat() * 100.0f < love_desire() ? 0.35f : 0.25f;
				} else if (RandomFloat() * 100.0f < submission()) {
					chance -= 0.2f;
				} else {
					chance -= 0.15f;
				}
			} else if (was_allowed_toorgasm) {  // fresh slaves
				chance += RandomFloat() * 100.0f < submission() ? 0.15f : 0.1f;
			} else if (RandomFloat() * 100.0f < submission()) {
				chance -= 0.15f;
			} else {
				chance += 0.2f;  // counter effect trying to fight it
			}
		}
		if (Lower(promiseOath) == "rapture") {
			if (RandomFloat() * 100.0f < submission()) {
				chance += 0.1f;
			} else if (RandomFloat() * 100.0f < PRISM_Sensuality()) {
				chance += 0.2f;
			}
		}
		// DoM bug, fixed: "abuse_type == \"sex\"" (11596) can never be true - DoM's abuse types are "physical", "sexual",
		// "psychological" and "sexual+psychological"; the bonus for loving sex with the player is for a sexual abuse type
		if (!aa_canAnimate() && abuse_type.starts_with("sexual") && act_has_sex_with_player) {
			chance += 0.1f;  // bonus for loving sex
			if (number_of_sex() == 0) {
				chance += 0.1f;  // first time with the player
			}
		}
		if (number_of_sex() == 0 && act_has_sex_with_player) {
			chance += 0.1f;  // first time
		}
		if (number_of_sexformoney() == 0 && act_has_sex_for_money) {
			chance += 0.1f;
		}
		if (number_of_orgasm() > 0) {
			chance += static_cast<float>(number_of_orgasm()) * 0.01f;  // each past orgasm gives 1%
		}
		chance *= 1.0f + arousal_factor_ / 1000.0f;
		chance += submission() / 1000.0f;
		chance += love_desire() / 200.0f;

		had_orgasm_ = false;
		const float x = RandomFloat();
		if (x < chance) {
			aa_SexlabPlayOrgasm(true);
			CheckWasAllowedToOrgasm();
			float amount = MOD_SocialBoldness() * 10.0f;
			if ((actorSex % 2) == 0) {
				amount *= 0.20f;  // less effect on personality
			}
			if (!should_be_noorgasm()) {
				SendNotification(name + "'s brain melts, as " + actorPronoun + " is submerged by orgasm");
			} else if (IsDevoted()) {
				SendNotification(name + "'s brain melts, as " + actorPronoun + (was_allowed_toorgasm ? " is finally submerged by orgasm" : " is unexpectedly submerged by orgasm"));
			} else {
				SendNotification(name + "'s brain melts, as " + actorPronoun + (was_allowed_toorgasm ? " is unwillingly submerged by orgasm" : " is suprisingly submerged by orgasm"));
			}
			if (Lower(promiseOath) == "rapture") {
				set_promise_kept(1);
			}
			set_number_of_orgasm(number_of_orgasm() + 1);
			amount *= 5.0f / (static_cast<float>(number_of_orgasm()) + 5.0f);  // less efficient after a few orgasms
			if (!core_bool("staticTraitsMode")) {
				if (is_slave()) {
					set_PRISM_Submissivity(PRISM_Submissivity() + amount * RandG1());
					set_PRISM_Sensuality(PRISM_Sensuality() + amount * RandG1());
					set_HEXACO_Openness(HEXACO_Openness() + amount * RandG1());
				} else {
					set_PRISM_Submissivity(PRISM_Submissivity() - amount * RandG1());
					set_HEXACO_eXtraversion(HEXACO_eXtraversion() + amount * RandG1());
					set_HEXACO_Honesty(HEXACO_Honesty() - amount * RandG1());
				}
			}
			set_is_enraptured_for(enraptured_max);
			if ((actorSex % 2) == 0) {  // stop arousal for males
				set_is_aroused_for(2);
				set_arousal_factor(10.0f);
			} else {
				set_is_aroused_for(2 + is_aroused_for_ / 2);
				set_arousal_factor(10.0f + arousal_factor_ / 2.0f);
			}
			aa_Anim_Orgasm();
			had_orgasm_ = true;
			logger::info("mind: {} {:08X} orgasm (chance {}, roll {}, count {})", name, ref, Fmt(chance), Fmt(x), number_of_orgasm());
		}
		return had_orgasm_;
	}

	void Mind::SetAllowOrgasm()  // 11708
	{
		if (!should_be_noorgasm()) {
			SendNotification(name + " is not subject to your orders on that matter. You need to turn on orgasm control for " + actorObjective);
			return;
		}
		if (!aa_canAnimate() || is_aroused_for_ > 0) {
			if (was_allowed_toorgasm) {
				if (IsDevoted()) {
					SendNotification(name + " tries hard not to get an orgasm");
					IncreaseArousal(10.0f, MOD_Discipline());
				} else {
					SendNotification(name + " is ordered not to get an orgasm");
					IncreaseArousal(5.0f, MOD_Discipline());
				}
				was_allowed_toorgasm = false;
				return;
			}
			if (IsDevoted()) {
				SendNotification(name + " gets excited being allowed to orgasm");
				IncreaseArousal(10.0f, MOD_Discipline());
			} else {
				SendNotification(name + " is confused being allowed to orgasm");
				IncreaseArousal(5.0f, MOD_Discipline());
			}
			was_allowed_toorgasm = true;
			return;
		}
		SendNotification(name + " is not sufficiently aroused");
	}

	// =================================================================================================== undress / redress
	// The three orders are Clothes' factions (DOMShouldBeNaked / DOMShouldWearArmor / DOMShouldHoldWeapons); DoM's
	// property setters (16634-16723) change them without a refusal - Clothes::SetOrders. Worn devices are never taken off.
	void Mind::UndressBeforeSex(RE::Actor* akAbuser, bool do_aggro)  // 16534
	{
		LogTrace("UndressBeforeSex");
		was_should_be_naked_ = should_be_naked();
		was_should_hold_weapons_ = InFaction("DOMShouldHoldWeapons");
		was_should_wear_armor_ = should_wear_armor();
		sex_orders_saved = true;
		const bool undress = core_bool("undressBeforeSex");
		Clothes::SetOrders(akRef, undress ? true : was_should_be_naked_, false, false, false, "before sex");
		if (!undress || aa_is_naked()) {
			return;
		}
		const bool anim = core_bool("doAnimBeforeAndAfterSex");
		if (do_aggro && core_bool("doRipOffBeforeSex") && !IsObedient()) {
			Clothes::RipOff(akRef, false);  // Interact_Undress / Interact_UndressNoAnim (the paired animation is not ported)
		} else {
			Clothes::StripNoRefusal(akRef, akAbuser, anim, false);  // Interact_StripNoChoice
		}
	}

	void Mind::RedressAfterSex(RE::Actor* akAbuser)  // 16566
	{
		LogTrace("RedressAfterSex");
		(void)akAbuser;
		// DoM bug, fixed: __was_should_* (16530) were never cleared, so a scene that did not undress the slave (a gentle
		// one started by DoM, the framework strips) restored the orders saved by an earlier scene; nothing saved = nothing
		// to restore (the framework redresses what it stripped)
		if (!sex_orders_saved) {
			return;
		}
		sex_orders_saved = false;
		const bool weapons = was_should_hold_weapons_ ? true : InFaction("DOMShouldHoldWeapons");
		const bool armor = was_should_wear_armor_ ? true : should_wear_armor();
		const bool anim = core_bool("doAnimBeforeAndAfterSex");
		if (!core_bool("redressAfterSex")) {  // keep the naked order
			Clothes::SetOrders(akRef, should_be_naked(), armor, weapons, anim, "after sex (stays naked)");
			return;
		}
		const bool naked = was_should_be_naked_ ? should_be_naked() : false;
		Clothes::SetOrders(akRef, naked, armor, weapons, anim, "after sex");
	}

	void Mind::UndressBeforeBathing()  // 16593
	{
		was_should_be_naked_ = should_be_naked();
		was_should_hold_weapons_ = InFaction("DOMShouldHoldWeapons");
		was_should_wear_armor_ = should_wear_armor();
		sex_orders_saved = true;
		const bool wasNaked = aa_is_naked();
		Clothes::SetOrders(akRef, wasNaked ? should_be_naked() : true, false, false, false, "before bathing");
		if (!wasNaked) {
			Clothes::StripNoRefusal(akRef, nullptr, true, false);  // Interact_StripNoChoice(None, true)
		}
	}

	void Mind::RedressAfterBathing()  // 16611
	{
		if (!sex_orders_saved) {
			return;
		}
		sex_orders_saved = false;
		const bool weapons = was_should_hold_weapons_ ? true : InFaction("DOMShouldHoldWeapons");
		const bool armor = was_should_wear_armor_ ? true : should_wear_armor();
		const bool naked = was_should_be_naked_ ? should_be_naked() : false;
		Clothes::SetOrders(akRef, naked, armor, weapons, true, "after bathing");
	}

	// =================================================================================================== bathing
	bool Mind::StartBathing(RE::Actor* akAbuser, std::string wash_type)  // 20064
	{
		LogTrace("StartBathing");
		abuse_type = "physical";
		// M 20068 actor_alias.is_restrained: tied / restraint states only - a slave in cuffs or an arm device still bathes
		// (audit 18.12 row 7: is_bounded refused her)
		if (aa_is_restrained()) {
			SendNotificationOrder(Lower(wash_type) == "hose" ? name + " is restrained and will get hosed" : name + " is restrained and can not wash " + actorObjective + "self");
			return false;
		}
		bool broken = true;
		const bool bath = Lower(wash_type) == "bath";
		if (WillObey(28, -15, 2, 1.0f, false)) {
			if (IsScaredToObey()) {
				if (aa_is_in_city()) {
					if (WasPunishedFor(28) || RandomFloat() > MOD_Ingenuity() * 2.0f) {  // "refusing to bath"
						SendNotificationOrder(name + " looks around but is too afraid to say no");
						IncreaseArousal(20.0f, MOD_Ingenuity());
					} else if (bath) {
						SetNextPunishmentReasonForceMessage(28, "refuses to bath in a public place");
						broken = false;
					} else {
						SetNextPunishmentReasonForceMessage(37, "refuses to shower in a public place");  // "refusing to shower"
						broken = false;
					}
				} else if (!aa_is_naked()) {
					SetNextPunishmentReasonOnceMessage(bath ? 23 : 37, bath ? "is scared and hastily strips to bath" : "is scared and hastily strips to shower");
					IncreaseArousal(10.0f, MOD_Naivety());
				} else {
					SendNotificationOrder(bath ? name + " is scared and proceeds to bath" : name + " is scared and proceeds to shower");
					IncreaseArousal(10.0f, MOD_Ingenuity());
				}
			} else {
				SendNotificationOrder(is_slave() ? name + " starts undressing like a good slave" :
				                                   name + " wouldn't want to discuss " + player_GetPlayerPossessive() + " orders and starts undressing");
				IncreaseArousal(10.0f, MOD_Ingenuity());
			}
		} else {
			broken = false;
		}
		const bool byPlayer = akAbuser && akAbuser->IsPlayerRef();
		if (!broken) {
			if (Lower(wash_type) == "hose") {
				SetNextPunishmentReasonForceMessage(28, "refuses to clean " + actorObjective + "self but will get hosed");
				CheckAndRegisterKink(68, 2.0f);  // "being hosed"
			} else {
				SetNextPunishmentReasonForceMessage(28, bath ? "refuses to bath" : "refuses to shower");
			}
			if (byPlayer) {
				Diary::NotifyBathing(DiaryActorOf(*this), wash_type, static_cast<float>(Bathing::DirtLevel(akRef)), false);  // 20129
			}
		} else {
			if (Lower(wash_type) == "hose") {
				CheckAndRegisterKink(68, 2.0f);  // "being hosed"
			}
			CheckAndRegisterKink(69, 2.0f);  // "being forced to wash"
			IsArousedAfterShame(MOD_Perfectionism());
			MakeAshamedFor(0.1f * core_num("train_speed_tell") * core_GetSlaverModifier(akAbuser));
			UndressBeforeBathing();
			time_last_abused = GetCurrentGameTime();
			time_last_resilience = time_last_abused;
			// DOM01.GetActorMind(akAbuser): the player's mind is its own here (player_*); another captive's mind trains
			if (byPlayer || OtherMind(akAbuser)) {
				Diary::NotifyBathing(DiaryActorOf(*this), wash_type, static_cast<float>(Bathing::DirtLevel(akRef)), true);  // 20145
			}
			TrainAggressor(akAbuser, 16, 0.5f, 45, 107, 1.0f);  // slaver; "being a good slaver"; "managing slaves"
		}
		logger::info("mind: {} {:08X} ordered to {} -> {}", name, ref, wash_type, broken ? "obeys" : "refuses");
		return broken;
	}

	bool Mind::StartBathActor(RE::Actor* akAbuser, std::string wash_type)  // 20157: the slave is bathed by someone
	{
		abuse_type = "physical";
		bool broken = true;
		if (WillObey(28, 1, 0, 1.0f, false)) {
			if (IsScaredToObey()) {
				if (aa_is_in_city()) {
					if (WasPunishedFor(28) || RandomFloat() > MOD_Ingenuity() * 2.0f) {
						SendNotificationOrder(name + " is too afraid to say no");
						IncreaseArousal(20.0f, MOD_Ingenuity());
					} else {
						SetNextPunishmentReasonForceMessage(28, "refuses to get naked in a public place");
						broken = false;
					}
				} else if (!aa_is_naked()) {
					SetNextPunishmentReasonOnceMessage(23, "is scared and hastily strips to proceed");
					IncreaseArousal(10.0f, MOD_Naivety());
				} else {
					SendNotificationOrder(name + " is scared and proceeds to get bathed");
					IncreaseArousal(10.0f, MOD_Ingenuity());
				}
			} else {
				SendNotificationOrder(is_slave() ? name + " starts undressing and gets ready for a bath" :
				                                   name + " wouldn't want to discuss " + player_GetPlayerPossessive() + " orders and starts undressing");
				IncreaseArousal(10.0f, MOD_Ingenuity());
			}
		} else {
			broken = false;
		}
		const bool byPlayer = akAbuser && akAbuser->IsPlayerRef();
		if (!broken) {
			SetNextPunishmentReasonForceMessage(28, "refuses to get bathed");
			if (byPlayer) {
				Diary::NotifyBathing(DiaryActorOf(*this), wash_type + " target", static_cast<float>(Bathing::DirtLevel(akRef)), false);
			}
		} else {
			IsArousedAfterShame(MOD_Ingenuity());
			MakeAshamedFor(core_num("train_speed_tell") * 0.1f * core_GetDepraverModifier(akAbuser));
			UndressBeforeBathing();
			CheckAndRegisterKink(69, 2.0f);  // "being forced to wash"
			time_last_abused = GetCurrentGameTime();
			time_last_resilience = time_last_abused;
			SetNextPraiseReasonSilent(31);  // "being clean and fresh"
			if (byPlayer || OtherMind(akAbuser)) {
				Diary::NotifyBathing(DiaryActorOf(*this), wash_type + " target", static_cast<float>(Bathing::DirtLevel(akRef)), true);
			}
			TrainAggressor(akAbuser, 14, 0.5f, 0, 107, 1.0f);  // depraver; "managing slaves"
		}
		return broken;
	}

	bool Mind::StartBathClient(RE::Actor* akAbuser, std::string wash_type)  // 20218: the slave gives someone a bath
	{
		abuse_type = "physical";
		bool broken = true;
		if (WillObey(28, 1, 0, 1.0f, false)) {
			if (IsScaredToObey()) {
				if (aa_is_in_city()) {
					if (WasPunishedFor(33) || RandomFloat() > MOD_Ingenuity() * 2.0f) {  // "refusing to give a bath"
						SendNotificationOrder(name + " is too afraid to say no");
						IncreaseArousal(20.0f, MOD_Ingenuity());
					} else {
						SetNextPunishmentReasonForceMessage(33, "refuses to get naked in a public place");
						broken = false;
					}
				} else if (!aa_is_naked()) {
					SetNextPunishmentReasonOnceMessage(23, "is scared and hastily strips to proceed");
					IncreaseArousal(10.0f, MOD_Naivety());
				} else {
					SendNotificationOrder(name + " is scared and proceeds to give a bath");
					IncreaseArousal(10.0f, MOD_Ingenuity());
				}
			} else {
				SendNotificationOrder(is_slave() ? name + " starts undressing gets ready to bath" :
				                                   name + " wouldn't want to discuss " + player_GetPlayerPossessive() + " orders and starts undressing");
				IncreaseArousal(10.0f, MOD_Ingenuity());
			}
		} else {
			broken = false;
		}
		const bool byPlayer = akAbuser && akAbuser->IsPlayerRef();
		if (!broken) {
			SetNextPunishmentReasonForceMessage(33, "refuses to give a bath");
			if (byPlayer) {
				Diary::NotifyBathing(DiaryActorOf(*this), wash_type + " client", static_cast<float>(Bathing::DirtLevel(akRef)), false);
			}
		} else {
			IsArousedAfterShame(MOD_Naivety());
			MakeAshamedFor(core_num("train_speed_tell") * 0.1f * core_GetPredatorModifier(akAbuser));
			UndressBeforeBathing();
			CheckAndRegisterKink(88, 2.0f);  // "being forced to give a bath"
			time_last_abused = GetCurrentGameTime();
			time_last_resilience = time_last_abused;
			SetNextPraiseReasonSilent(33);  // "washing gently"
			if (byPlayer || OtherMind(akAbuser)) {
				Diary::NotifyBathing(DiaryActorOf(*this), wash_type + " client", static_cast<float>(Bathing::DirtLevel(akRef)), true);
			}
			TrainAggressor(akAbuser, 15, 0.5f, 0, 107, 1.0f);  // predator; "managing slaves"
		}
		return broken;
	}

	// =================================================================================================== DOM_Actor pieces
	bool Mind::aa_canAnimateSexlab() { return !Sex::IsAnimating(akRef) && act_canAnimateSexlab; }   // A 136
	bool Mind::aa_canIdleSexlab() { return Sex::IsAnimating(akRef) ? act_canIdleSexlab : true; }    // A 124

	bool Mind::aa_canAnimate()  // A 149 (the parts this port keeps: the rest are states that are not ported)
	{
		return akRef && akRef->Is3DLoaded() && aa_canAnimateSexlab() && !akRef->IsOnMount() && !Animator::Busy(akRef);
	}

	void Mind::aa_OnSexEnd()  // A 7902
	{
		act_canAnimateSexlab = true;
		act_canIdleSexlab = true;
		aa_SexlabEndScene();
		aa_ResumeBehaviour();
	}

	void Mind::aa_OnSexStartAlone()  // A 7909
	{
		act_was_sexlab_started = true;
		act_canAnimateSexlab = false;
		act_canIdleSexlab = false;
		aa_ClearSexPartners();
		act_has_sex_with_player = false;  // mind.is_player_actor: never the player here
		act_has_sex_alone = true;
		sex_is_non_consensual = false;
		act_was_sexlab_ended = false;
	}

	void Mind::aa_OnSexStart(Mind* akPartner, bool hasPlayer, bool isNotConsensual)  // A 7921
	{
		LogTrace(std::format("OnSexStart partner={} hasPlayer={} isNotConsensual={}", akPartner ? akPartner->name : "none", hasPlayer, isNotConsensual));
		act_was_sexlab_started = true;
		act_canAnimateSexlab = false;
		act_canIdleSexlab = false;
		aa_ClearSexPartners();
		if (akPartner && akPartner != this) {
			act_has_sex_alone = false;
			act_has_sex_with_player = hasPlayer;
			aa_SetSexPartner(akPartner);
		} else if (hasPlayer) {
			act_has_sex_alone = false;
			act_has_sex_with_player = true;
			aa_SetActorPartner(PlayerRef());  // DOMPlayerAlias.actor_alias: the player has no DOM_Actor here
		} else {
			act_has_sex_alone = true;
			act_has_sex_with_player = false;
		}
		sex_is_non_consensual = isNotConsensual;
		act_was_sexlab_ended = false;
	}

	void Mind::aa_OnSexStartPlayer(bool isNotConsensual) { aa_OnSexStart(nullptr, true, isNotConsensual); }

	void Mind::aa_OnSexStartNPC(RE::Actor* akPartner, bool hasPlayer, bool isNotConsensual)  // A 7951
	{
		if (akPartner && akPartner->IsPlayerRef()) {
			aa_OnSexStart(nullptr, true, isNotConsensual);
			return;
		}
		act_was_sexlab_started = true;
		act_canAnimateSexlab = false;
		act_canIdleSexlab = false;
		aa_ClearSexPartners();
		act_has_sex_with_player = hasPlayer;
		act_has_sex_alone = false;
		aa_SetActorPartner(akPartner);
		sex_is_non_consensual = isNotConsensual;
		act_was_sexlab_ended = false;
	}

	void Mind::aa_OnSexStartOnNPC(RE::Actor* akPartner, bool hasPlayer, bool isDominant)  // A 7973
	{
		if (akPartner && akPartner->IsPlayerRef()) {
			hasPlayer = true;
		}
		act_was_sexlab_started = true;
		act_canAnimateSexlab = false;
		act_canIdleSexlab = false;
		aa_ClearSexPartners();
		act_has_sex_with_player = hasPlayer;
		act_has_sex_alone = false;
		if (Mind* other = akPartner ? Find(akPartner) : nullptr; other && other != this) {
			// DoM bug, fixed: "akAnotherActor.OnSexStart(akAnotherActor, ...)" (A 7986) made the partner its own partner;
			// its partner is this captive
			other->aa_OnSexStart(Find(akRef), act_has_sex_with_player, isDominant);
		}
		Find(akRef);
		aa_SetActorPartner(akPartner);
		sex_is_dominant = isDominant;
		act_was_sexlab_ended = false;
	}

	void Mind::aa_Anim_Orgasm()  // A 7873
	{
		if (!aa_canAnimate() || !akRef || !akRef->Is3DLoaded()) {
			return;
		}
		const auto* person = Registry::Find(akRef);
		const auto  behaviour = person ? person->behaviour : Registry::Behaviour::None;
		const bool  tied = behaviour == Registry::Behaviour::Tied || behaviour == Registry::Behaviour::Chained;
		if (behaviour == Registry::Behaviour::Restrained || behaviour == Registry::Behaviour::Caged) {  // is_restrained && behaviour != "tied"
			return;
		}
		std::string the_anim;
		const int   index = GetPersonalityIndex();
		if (aa_has_cuffs_crossed() || aa_has_cuffs_front()) {
			the_anim = Animator::PoseFromList("DOMIdleCuffedAroused", index, "IdleHandsBehindBack");
		} else if (tied || aa_has_armbinder() || aa_has_cuffs_back() || aa_has_cuffs_boxtied() || Captivity::HasCuffs(akRef)) {
			// DoM bug, fixed: GetArmbinderArousedPose (DOM_Animator 1627) read the yoke list; it is DOMIdleArmbinderAroused
			the_anim = Animator::PoseFromList("DOMIdleArmbinderAroused", index, "IdleHandsBehindBack");
		} else if (aa_has_yoke()) {
			the_anim = Animator::PoseFromList("DOMIdleYokeAroused", index, "IdleHandsBehindBack");
		} else if ((actorSex % 2) == 0) {
			the_anim = Animator::PoseFromList("DOMIdleMaleAroused", index, "DOMArrok_MaleMasturbation_A1_S3");
		} else {
			the_anim = Animator::PoseFromList("DOMIdleFemaleAroused", index, "DOMBilly_b_fmast3_A1_S5");
		}
		if (!the_anim.empty() && Animations::Allowed(akRef, the_anim) && Captivity::AnimationAllowed(akRef, the_anim)) {
			akRef->NotifyAnimationGraph(the_anim);
		}
	}

	void Mind::aa_SexlabPlayOrgasm(bool isVictim) { Sex::PlayOrgasm(akRef, isVictim); }  // A 23708

	bool Mind::aa_IsSceneReallyPenetration()  // A 23424
	{
		if (act_has_sex_alone) {
			return false;
		}
		if (act_has_sex_with_player) {
			return (actorSex % 2) != (player_GetPlayerSex() % 2);
		}
		if (auto* partner = ActorOf(act_sexpartner)) {
			return (actorSex % 2) != (BaseSex(partner) % 2);
		}
		if (Mind* trainer = aa_GetSexTrainer()) {
			const int partnerSex = trainer->actorSex;
			Find(akRef);
			return (actorSex % 2) != (partnerSex % 2);
		}
		return false;  // unknown case
	}

	int Mind::aa_GetSexPartnerGender()  // A 23451
	{
		if (act_has_sex_with_player) {
			return player_GetPlayerSex();
		}
		if (auto* partner = ActorOf(act_sexpartner)) {
			return BaseSex(partner);
		}
		if (Mind* trainer = aa_GetSexTrainer()) {
			const int partnerSex = trainer->actorSex;
			Find(akRef);
			return partnerSex;
		}
		return player_GetPlayerSex();
	}

	bool Mind::aa_IsSceneReallyInMouth()  // A 23464
	{
		if (act_has_sex_alone) {
			return false;
		}
		if (act_has_sex_with_player) {
			return true;
		}
		// DoM bug, fixed: "if PlayerSex % 2 == 1 return true" (A 23471) answered for scenes without the player by the
		// player's sex; a scene without the player is decided by the partner below
		if (auto* partner = ActorOf(act_sexpartner)) {
			const int partnerSex = BaseSex(partner);
			return partnerSex == 0 || (actorSex % 2) != (partnerSex % 2);
		}
		if (Mind* trainer = aa_GetSexTrainer()) {
			const int partnerSex = trainer->actorSex;
			Find(akRef);
			return partnerSex == 0 || (actorSex % 2) != (partnerSex % 2);
		}
		return false;
	}

	bool Mind::aa_IsSceneReallySameSex()  // A 23497
	{
		if (act_has_sex_alone) {
			return false;
		}
		if (act_has_sex_with_player) {
			return (actorSex % 2) == (player_GetPlayerSex() % 2);
		}
		if (act_nbSexPartners <= 1) {
			if (auto* partner = ActorOf(act_sexpartner)) {
				return (actorSex % 2) == (BaseSex(partner) % 2);
			}
			if (Mind* trainer = aa_GetSexTrainer()) {
				const int partnerSex = trainer->actorSex;
				Find(akRef);
				return (actorSex % 2) == (partnerSex % 2);
			}
		}
		for (int i = 0; i < act_nbSexPartners; ++i) {  // threesome
			if (auto* other = ActorOf(act_partners[static_cast<std::size_t>(i)])) {
				Mind* m = Find(other);
				const int partnerSex = m ? m->actorSex : BaseSex(other);
				Find(akRef);
				if ((actorSex % 2) != (partnerSex % 2)) {
					return false;
				}
			}
		}
		return true;
	}

	void Mind::aa_ClearSexPartners()  // A 23537
	{
		act_partners.fill(0);
		act_nbSexPartners = 0;
		act_sexpartner = 0;
		act_sextrainer = 0;
		act_was_partner_ended = false;
	}

	Mind* Mind::aa_GetSexPartner(int idx)  // A 23550
	{
		if (idx < 0 || idx >= act_nbSexPartners) {
			return nullptr;
		}
		auto* actor = ActorOf(act_partners[static_cast<std::size_t>(idx)]);
		Mind* m = actor ? Find(actor) : nullptr;
		Find(akRef);
		return m;
	}

	Mind* Mind::aa_GetSexTrainer()  // A 23557
	{
		auto* actor = ActorOf(act_sextrainer);
		Mind* m = actor ? Find(actor) : nullptr;
		Find(akRef);
		return m == this ? nullptr : m;
	}

	RE::Actor* Mind::aa_GetCurrentSexTrainer()  // A 23561
	{
		if (act_has_sex_with_player) {
			return PlayerRef();
		}
		if (auto* trainer = ActorOf(act_sextrainer)) {
			return trainer;
		}
		return ActorOf(act_sexpartner);
	}

	RE::Actor* Mind::aa_GetActorPartner() { return ActorOf(act_sexpartner); }  // A 11040

	void Mind::aa_SetActorPartner(RE::Actor* a_partner) { act_sexpartner = a_partner ? a_partner->GetFormID() : 0; }

	void Mind::aa_AddSexPartner(Mind* akAnotherActor)  // A 23574
	{
		if (!akAnotherActor || !akAnotherActor->ref || akAnotherActor == this) {
			return;
		}
		for (auto& slot : act_partners) {
			if (slot == akAnotherActor->ref) {
				return;  // already added
			}
			if (slot == 0) {
				slot = akAnotherActor->ref;
				act_nbSexPartners += 1;
				return;
			}
		}
	}

	void Mind::aa_SetSexPartner(Mind* akAnotherActor)  // A 23593
	{
		if (!akAnotherActor || akAnotherActor == this) {
			return;
		}
		if (act_nbSexPartners >= static_cast<int>(act_partners.size())) {
			LogTrace("SetSexPartner WARNING TOO MANY PARTNERS TO REGISTER partner=" + akAnotherActor->name);
			return;
		}
		aa_AddSexPartner(akAnotherActor);
		if (!act_sexpartner) {
			act_sexpartner = akAnotherActor->ref;
		}
		// actor_trainer (the trainer of this slave) is not ported; the first partner of a non-consensual scene becomes the
		// sex trainer as in DoM
		if (!act_has_sex_with_player && !act_sextrainer && sex_is_non_consensual) {
			act_sextrainer = akAnotherActor->ref;
		}
	}

	void Mind::aa_SexlabEndSexPartners()  // A 23615
	{
		act_was_partner_ended = true;
		const auto partners = act_partners;
		const int  n = act_nbSexPartners;
		for (int idx = 0; idx < n; ++idx) {
			auto* actor = ActorOf(partners[static_cast<std::size_t>(idx)]);
			if (Mind* the_partner = actor ? Find(actor) : nullptr; the_partner && the_partner != this && !the_partner->act_was_sexlab_ended) {
				the_partner->aa_SexlabEndScene();
			}
		}
		Find(akRef);
		aa_ClearSexPartners();
	}

	void Mind::aa_SexlabEndScene()  // A 23631
	{
		if (act_was_sexlab_ended) {
			return;
		}
		act_was_sexlab_ended = true;
		act_was_sexlab_started = false;
		if (act_nbSexPartners > 0 && !act_was_partner_ended) {
			aa_SexlabEndSexPartners();
		}
		Sex::OnSceneEndJoin(akRef);
		RemoveFaction("DOMAnimatingFaction");
		// behaviours train_trainee / orgy_trainees (A 23655): trainers are not ported
		act_has_sex_for_money = false;
		SetExpressionByMood();
	}

	void Mind::aa_ResumeBehaviour()  // A ResumeBehaviour: the held pose again, the package
	{
		if (!akRef || !akRef->Is3DLoaded()) {
			return;
		}
		if (const auto* person = Registry::Find(akRef)) {
			const auto b = person->behaviour;
			const bool held = b == Registry::Behaviour::Tied || b == Registry::Behaviour::Chained || b == Registry::Behaviour::Restrained ||
			                  b == Registry::Behaviour::Caged;
			if (held && !person->pose.empty() && Captivity::AnimationAllowed(akRef, person->pose)) {
				akRef->NotifyAnimationGraph(person->pose);
			}
		}
		akRef->EvaluatePackage();
	}

	// the overlays (blush, drool: A 16538-16640 through SlaveTats) are ActorMarks.cpp's
	void Mind::aa_TryApplyBlush() { Marks::Apply(akRef, "blush"); }
	void Mind::aa_TryRemoveBlush() { Marks::Remove(akRef, "blush"); }
	void Mind::aa_TryApplyDrool() { Marks::Apply(akRef, "drool"); }
	void Mind::aa_TryRemoveDrool() { Marks::Remove(akRef, "drool"); }
	void Mind::aa_ChooseAnswerAroused() { aa_ChooseAnswer("Aroused"); }
}
