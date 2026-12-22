#include "MindState.h"

#include "Animator.h"
#include "Clothes.h"
#include "Diary.h"
#include "DiaryState.h"
#include "Forms.h"
#include "PersonalityData.h"
#include "Settings.h"

// Diary of Mine 8.5.6f DOM_Mind, part 2: memories (2838-3287), drinking (11741-12128), combat and health
// (15933-16331), life style orders (16331-16894), kinks (17654-18464), poses by personality (18464-18631), the trait
// helpers of 9759-10013 and the player's slaver skills (DOM_PlayerAlias.actor_mind). Contract: docs-mind2-contract.md.
namespace CoD::Mind
{
	namespace
	{
		bool Same(std::string_view a, std::string_view b) { return Personality::Data::Same(a, b); }
		float RandG1() { return 0.25f * (RandomFloat() + RandomFloat() + RandomFloat() + RandomFloat()); }  // DOM_Util 746
		std::string KinkName(int a_kink, int a_sex) { return Personality::Data::KinkNameByIndex(a_kink, a_sex); }
		bool        KinkValid(int a_kink, int a_sex) { return Personality::Data::KinkIndexByName(KinkName(a_kink, a_sex)) == a_kink; }
		bool        IsSmallKink(int a_kink) { return a_kink >= 40 && a_kink < 50; }  // DOM_Util 369
		// the actor a DOM04.Notify* call writes for (actor_alias): a captive, never the player's own mind
		RE::Actor* DiaryActor(const Mind& a_mind) { return a_mind.akRef && !a_mind.akRef->IsPlayerRef() ? a_mind.akRef : nullptr; }
	}

	// ============================================================================================ memories (2838)
	// A view over the one memory store, the diary's (DiaryState.h, co-save 'DIAR'): DOM_Mind kept memory_* arrays and
	// DOM_Diary wrote the texts into them; here both sides use the captive's Memory entry (by FormID, kept after a
	// release, dropped at death - see Diary.cpp). A mind without an entry answers as DoM's empty arrays did.
	namespace
	{
		namespace Store = Diary::detail;
		Store::Memory* Memories(const Mind& a_mind, bool a_create) { return Store::MemoryOf(a_mind.ref, a_create); }
	}

	void Mind::ClearMemories()  // 2838
	{
		if (auto* mem = Memories(*this, false)) {
			Store::ClearMemories(*mem);
		}
	}

	bool Mind::HasMemory(int cat)  // 2994
	{
		const auto* mem = Memories(*this, false);
		return mem && mem->HasMemory(cat);
	}

	bool Mind::FreeSomeMemory()  // 3002
	{
		auto* mem = Memories(*this, false);
		return !mem || Store::FreeSomeMemory(*mem);
	}

	bool Mind::MergeMemories()  // 3043
	{
		auto* mem = Memories(*this, false);
		return !mem || Store::MergeMemories(*mem);
	}

	bool Mind::FreeSomeNotSoImportantMemory(int cat_level)  // 3106
	{
		auto* mem = Memories(*this, false);
		return !mem || Store::FreeSomeNotSoImportantMemory(*mem, cat_level);
	}

	bool Mind::FreeSomeMoreImportantMemory(int cat_level)  // 3142
	{
		auto* mem = Memories(*this, false);
		return !mem || Store::FreeSomeMoreImportantMemory(*mem, cat_level);
	}

	void Mind::ResetTextMemories()  // 3177
	{
		if (auto* mem = Memories(*this, false)) {
			Store::ResetTextMemories(*mem);
		}
	}

	void Mind::ResetAllMemories()  // 3191
	{
		if (auto* mem = Memories(*this, false)) {
			Store::ResetAllMemories(*mem);
		}
	}

	void Mind::CollapseMemory(int istart)  // 3201
	{
		if (auto* mem = Memories(*this, false)) {
			Store::CollapseMemory(*mem, istart);
		}
	}

	int Mind::StoreNewMemory(int cat, float time, std::string loc, std::string type, std::string reason, int the_mood, int the_level, bool is_respectful,
		bool flag_value)  // 3226 (a memory stored by content: its text is composed when the diary is read)
	{
		auto* mem = Memories(*this, true);
		return mem ? Store::StoreNewMemory(*mem, cat, time, std::move(loc), std::move(type), std::move(reason), the_mood, the_level, is_respectful, flag_value) : -1;
	}

	bool Mind::LastMemoryIsCat(int cat, std::string type)  // 3263
	{
		const auto* mem = Memories(*this, false);
		return mem && Store::LastMemoryIsCat(*mem, cat, type);
	}

	void Mind::RegisterNewMemory(int) {}  // 3280: only a "DiaryUpdate" mod event for other mods (dropped)

	// ============================================================================================ drinking (11741)
	void Mind::set_drunk_level(int value)  // 11750
	{
		if (drunk_level_ == value) {
			return;
		}
		drunk_level_ = value;
		if (drunk_level_ >= 3) {
			if (aa_canMove()) {
				aa_PlayIdle("IdleDrunkStart");  // A 8389 Anim_DrunkStart
			}
		} else {
			aa_PlayIdle("IdleDrunkStop");  // A 8407 Anim_DrunkStop
		}
		RegisterForUpdateChanceRunAway();
		RegisterForUpdateChanceRunAwayGang();
		if (drunk_level_ > 0) {
			SetRank("DOMDrunkLevel", drunk_level_);
			if (drunk_level_ > 2) {
				Diary::NotifyDrunk(DiaryActor(*this), "drunk", drunk_level_, drunk_passedout);  // 11767
			}
		} else {
			RemoveFaction("DOMDrunkLevel");
		}
	}

	int   Mind::GetDrunkLevel() { return drunk_level_; }        // 11790
	float Mind::GetBloodAlcohol() { return blood_alcohol; }     // 11795
	bool  Mind::IsDrunkPassedout() { return drunk_passedout; }  // 11799

	void Mind::MakeSober()  // 11836
	{
		if (drunk_level_ > 0) {
			RestoreTraitsAfterDrunk();
			SendNotificationAbuse(name + " is now sober");
		}
		set_drunk_level(0);
		blood_alcohol = 0.0f;
		blood_alcohol_time = 0.0f;
		blood_alcohol_last_time = 0.0f;
		blood_alcohol_start_level = 0.0f;
		if (intake_alcohol <= 0.0f) {
			intake_alcohol = 0.0f;
			intake_alcohol_time = 0.0f;
			intake_alcohol_last_time = 0.0f;
			intake_alcohol_start_level = 0.0f;
		}
		if (drunk_passedout && akRef) {
			aa_SetUnconscious(false);
		}
		drunk_passedout = false;
	}

	void Mind::SaveTraitsBeforeDrunk()  // 11861
	{
		drunk_traits_save01 = HEXACO_Emotionality();
		drunk_traits_save02 = HEXACO_eXtraversion();
		drunk_traits_save06 = PRISM_Boldness();
		drunk_traits_save07 = PRISM_Wilfulness();
		drunk_traits_save08 = PRISM_Smartness();
		drunk_traits_save10 = PRISM_Toughness();
	}

	void Mind::RestoreTraitsAfterDrunk()  // 11870
	{
		set_HEXACO_Emotionality(drunk_traits_save01);
		set_HEXACO_eXtraversion(drunk_traits_save02);
		set_PRISM_Boldness(drunk_traits_save06);
		set_PRISM_Wilfulness(drunk_traits_save07);
		set_PRISM_Smartness(drunk_traits_save08);
		set_PRISM_Toughness(drunk_traits_save10);
	}

	void Mind::IngestNarcotic(RE::TESForm* the_drink)  // 11879
	{
		if (!the_drink) {
			return;
		}
		auto*             value = the_drink->As<RE::TESValueForm>();
		const float       amount = 0.05f + static_cast<float>(value ? value->value : 0) / 1000.0f;  // skooma 20-67, sleeping tree sap 100
		const std::string drink = the_drink->GetName();
		set_number_of_drug(number_of_drug() + 1);
		const bool many = static_cast<float>(number_of_drug()) > (10.0f - MOD_Addict());
		const bool is_addicted = many && RandomFloat() < MOD_Addict();
		drugged_passedout = many && RandomFloat() * 100.0f > PRISM_Toughness();
		if (is_addicted) {
			SendNotificationAbuse(name + " " + actorBeVerb + " is feeling more and more addicted to " + drink);
			set_HEXACO_Honesty(HEXACO_Honesty() - RandomFloat() * amount * 2.0f);
			set_HEXACO_Emotionality(HEXACO_Emotionality() + RandomFloat() * amount * 2.0f);
			set_HEXACO_eXtraversion(HEXACO_eXtraversion() - RandomFloat() * amount * 2.0f);
			set_HEXACO_Agreeableness(HEXACO_Agreeableness() - RandomFloat() * amount * 2.0f);
			set_HEXACO_Conscientiousness(HEXACO_Conscientiousness() - RandomFloat() * amount * 2.0f);
			set_HEXACO_Openness(HEXACO_Openness() - RandomFloat() * amount * 2.0f);
			Diary::NotifyDrugged(DiaryActor(*this), drink, "", drugged_passedout, true);  // 11898 DOM04.NotifyAddicted
		} else {
			SendNotificationAbuse(name + " " + actorBeVerb + " now under the influence of " + drink);
			Diary::NotifyDrugged(DiaryActor(*this), drink, "", drugged_passedout, false);  // 11901 DOM04.NotifyDrugged
		}
		if (drugged_passedout && !IsPassedOutNotDrunk()) {
			aa_PushMeAway(0.0f);
			SendNotificationAbuse(name + "'s head hits the ground");
			if (RandomFloat() * 100.0f < PRISM_Wilfulness()) {
				aa_SetUnconscious(true);
			} else {
				drugged_passedout = false;
			}
		}
		logger::info("mind: {} {:08X} took {} (drugs {}, addicted {})", name, ref, drink, number_of_drug(), is_addicted);
	}

	void Mind::IngestAlcohol(float amount)  // 11916
	{
		intake_alcohol += amount;
		intake_alcohol_time = GetCurrentGameTime();  // takes one hour to get into the blood
		intake_alcohol_last_time = intake_alcohol_time;
		intake_alcohol_start_level = intake_alcohol;
		logger::info("mind: {} {:08X} drinks alcohol {:.3f} (intake {:.3f}, blood {:.3f})", name, ref, amount, intake_alcohol, blood_alcohol);
	}

	void Mind::HandleAlcoholEffects()  // 11925
	{
		if (blood_alcohol <= 0.0f) {
			MakeSober();
			return;
		}
		if (drunk_level_ == 0) {
			SaveTraitsBeforeDrunk();
		}
		if (blood_alcohol < 0.01f) {  // same as sober
			set_drunk_level(1);
			IncreaseArousal(1.0f, MOD_SocialBoldness());
			return;
		}
		float modifier = (PRISM_Toughness() + 101.0f - HEXACO_Emotionality()) / 100.0f;
		float amount = 1.0f - (2.0f * blood_alcohol) / modifier;
		set_HEXACO_eXtraversion(100.0f - (100.0f - drunk_traits_save02) * amount);
		modifier = (PRISM_Wilfulness() + HEXACO_Openness() + 1.0f) / 100.0f;
		amount = 1.0f - (2.0f * blood_alcohol) / modifier;
		set_PRISM_Smartness(drunk_traits_save08 * amount);
		if (blood_alcohol < 0.05f) {  // almost sober
			set_drunk_level(1);
			IncreaseArousal(2.0f, MOD_SocialBoldness());
			return;
		}
		modifier = (PRISM_Toughness() + HEXACO_Openness() + 1.0f) / 100.0f;
		amount = 1.0f - (2.0f * blood_alcohol) / modifier;
		set_HEXACO_Emotionality(100.0f - (100.0f - drunk_traits_save01) * amount);
		modifier = (PRISM_Wilfulness() + HEXACO_Conscientiousness() + 1.0f) / 100.0f;
		amount = 1.0f - (2.0f * blood_alcohol) / modifier;
		set_PRISM_Boldness(drunk_traits_save06 * amount);
		if (blood_alcohol < 0.12f) {  // tipsy
			if (drunk_level_ != 2) {
				set_drunk_level(2);
				SendNotificationAbuse(name + " feels a bit tipsy");
			}
			const float mod = aa_has_blindfold() ? 10.0f : 15.0f;
			if (!drunk_passedout && RandomFloat() * mod < MOD_Panic()) {
				aa_TripAndFall(2.0f);
			}
			IncreaseArousal(5.0f, MOD_SocialBoldness());
			return;
		}
		modifier = (200.0f - PRISM_Submissivity() - HEXACO_Honesty()) / 100.0f;
		amount = 1.0f - (2.0f * blood_alcohol) / modifier;
		set_PRISM_Toughness(drunk_traits_save10 * amount);
		modifier = (200.0f - PRISM_Submissivity() - HEXACO_Agreeableness()) / 100.0f;
		amount = 1.0f - (2.0f * blood_alcohol) / modifier;
		set_PRISM_Wilfulness(drunk_traits_save07 * amount);
		if (blood_alcohol < 0.25f) {  // drunk
			if (drunk_level_ != 3) {
				set_drunk_level(3);
				SendNotificationAbuse(name + " is drunk");
			}
			const float mod = aa_has_blindfold() ? 6.0f : 10.0f;
			if (!drunk_passedout && RandomFloat() * mod < MOD_Panic()) {
				aa_TripAndFall(4.0f);
			}
			IncreaseArousal(2.0f, MOD_SocialBoldness());
			return;
		}
		float chance_passout = MOD_Panic();
		if (blood_alcohol < 0.30f) {  // smashed
			if (drunk_level_ != 4) {
				set_drunk_level(4);
				SendNotificationAbuse(name + " is smashed");
			}
		} else {
			if (drunk_level_ < 5) {
				SendNotificationAbuse(name + " is about to pass out");
			}
			if (blood_alcohol < 0.40f) {  // passed out
				chance_passout += 0.1f;
				set_drunk_level(5);
			} else if (blood_alcohol < 0.45f) {  // coma
				chance_passout += 0.25f;
				set_drunk_level(6);
			} else {  // death
				chance_passout += 0.5f;
				set_drunk_level(7);
			}
		}
		if (aa_canMove()) {
			if (drunk_passedout) {
				if (!IsPassedOutNotDrunk()) {
					aa_PushMeAway(0.0f);
					SendNotificationAbuse(name + "'s head hits the ground");
					aa_SetUnconscious(true);
				}
			} else if (RandomFloat() < chance_passout) {
				drunk_passedout = true;
				aa_IdleEvent("DOMBaboDefeatKnockOutLoop");  // Utility.Wait(4.0) between start and loop is not kept: the loop at once
				SendNotificationAbuse(name + " passed out!");
			} else if (RandomFloat() * 5.0f < MOD_Panic()) {
				aa_TripAndFall(6.0f);
			}
		}
	}

	void Mind::HandleAlcoholOnUpdate()  // 12074
	{
		// DoM bug, fixed: DoM measured the time step as last_time - time (M 12078 / 12099), which is 0 right after the
		// alcohol reached the blood (both are set to the same moment), so no effect ever happened before the 4-hour
		// sober-up; the step is the game time since the last update, in hours, as the "/ 4.0 hours" formula expects
		if (blood_alcohol > 0.0f || drunk_level_ > 0) {
			const float current_time = GetCurrentGameTime();
			const float elapsed_time = (current_time - blood_alcohol_time) * 24.0f;
			const float delta_time = (current_time - blood_alcohol_last_time) * 24.0f;
			if (elapsed_time >= 4.0f) {  // takes 2 to 8 hours to eliminate - 4 hours here
				MakeSober();
			} else if (Is3DLoaded() && delta_time > 0.0f) {
				HandleAlcoholEffects();
				blood_alcohol -= blood_alcohol_start_level * delta_time / 4.0f;
				if (blood_alcohol < 0.0f) {
					blood_alcohol = 0.0f;
					MakeSober();
				}
				blood_alcohol_last_time = current_time;
			}
		}
		if (intake_alcohol > 0.0f) {
			const float current_time = GetCurrentGameTime();
			const float elapsed_time = (current_time - intake_alcohol_time) * 24.0f;
			const float delta_time = (current_time - intake_alcohol_last_time) * 24.0f;
			if (elapsed_time >= 1.0f) {  // roughly one hour to get into the blood completely
				blood_alcohol += intake_alcohol;
				intake_alcohol = 0.0f;
				intake_alcohol_time = 0.0f;
				intake_alcohol_last_time = 0.0f;
				intake_alcohol_start_level = 0.0f;
				blood_alcohol_time = current_time;
				blood_alcohol_last_time = blood_alcohol_time;
				blood_alcohol_start_level = blood_alcohol;
			} else if (Is3DLoaded() && delta_time > 0.0f) {
				const float used = std::min(intake_alcohol, intake_alcohol_start_level * delta_time);
				blood_alcohol += used;
				intake_alcohol -= used;
				intake_alcohol_last_time = current_time;
				blood_alcohol_time = current_time;
				blood_alcohol_last_time = blood_alcohol_time;
				blood_alcohol_start_level = blood_alcohol;
			}
		}
	}

	// ============================================================================================ combat (15933)
	void Mind::HandleShouldHaveFought()  // 15950
	{
		if (is_player_actor()) {
			return;
		}
		auto*      player = PlayerRef();
		// PlayerRef.IsAlarmed / akRef.IsAlarmed (Papyrus only) are not asked: combat is
		const bool playerFight = player && player->IsInCombat();
		if (should_fight_for_player() && (was_fighting || playerFight || (akRef && akRef->IsInCombat()))) {
			if (!aa_canMove() || !Is3DLoaded() || aa_IsTied()) {
				return;
			}
			CheckIsFighting();
			if (!was_fighting_for_player()) {
				TrainAfterFailedToFight();
				RemoveNextPraiseReason(14);   // "being a good fighter"
				SetNextPraiseReasonSilent(15);  // "engaging in combat"
				if (!HasNextPunishmentReason(14)) {
					SetNextPunishmentReasonOnceMessage(14, "does not feel like fighting");  // "didnt fight"
				}
			} else {
				bHasFought = true;
			}
			was_fighting = false;
		} else if (bHasFought) {
			TrainAfterCombat();
			bHasFought = false;
		}
	}

	void Mind::TrainAfterFailedToFight()  // 15989
	{
		if (aa_has_dwarven_device()) {
			if (aa_has_petsuit()) {
				TrainCombat(1.25f);
				TrainVaginal(0.75f);
				TrainAnal(0.75f);
			} else {
				TrainCombat(0.75f);
				if (aa_has_plug_vaginal()) {
					TrainVaginal(0.5f);
				}
				if (aa_has_plug_anal()) {
					TrainAnal(0.5f);
				}
			}
		} else {
			TrainCombat(aa_has_petsuit() || aa_has_straitjacket() ? 1.0f : 0.5f);
			if (aa_has_plug_vaginal()) {
				TrainVaginal(0.25f);
			}
			if (aa_has_plug_anal()) {
				TrainAnal(0.25f);
			}
		}
		MakeAngryFor(1.0f);
	}

	void Mind::TrainAfterCombat()  // 16021
	{
		SendNotificationAction(name + " has fought well");
		if (HasNextPunishmentReason(14)) {  // "didnt fight"
			SetNextPraiseReasonSilent(15);   // "engaging in combat"
			if (IsDevoted()) {
				IncreaseArousal(2.0f, MOD_Appreciation());
			}
		} else {
			SetNextPraiseReasonSilent(14);  // "being a good fighter"
			if (IsDevoted()) {
				IncreaseArousal(4.0f, MOD_SocialBoldness());
			}
		}
		if (aa_has_dwarven_device()) {
			if (aa_has_petsuit()) {
				TrainCombat(2.5f);
				TrainVaginal(0.5f);
				TrainAnal(0.5f);
			} else {
				TrainCombat(1.5f);
				if (aa_has_plug_vaginal()) {
					TrainVaginal(0.25f);
				}
				if (aa_has_plug_anal()) {
					TrainAnal(0.25f);
				}
			}
		} else {
			TrainCombat(aa_has_petsuit() || aa_has_straitjacket() ? 2.0f : 1.0f);
			if (aa_has_plug_vaginal()) {
				TrainVaginal(0.125f);
			}
			if (aa_has_plug_anal()) {
				TrainAnal(0.125f);
			}
		}
		if (aa_is_naked()) {
			TrainCombat(1.0f);  // extra training when naked
		}
		TrainAnger(1.0f);
	}

	void Mind::RegisterCombatEvents() { UpdateCombatActorValues(); }  // 16069 (whistle events are not ported)

	void Mind::UnregisterCombatEvents()  // 16074
	{
		SetActorValue(RE::ActorValue::kAggression, 0.0f);
		SetActorValue(RE::ActorValue::kAssistance, 0.0f);
		SetActorValue(RE::ActorValue::kMorality, 0.0f);
		SetActorValue(RE::ActorValue::kConfidence, 4.0f);
	}

	void Mind::UpdateCombatActorValues()  // 16082
	{
		SetActorValue(RE::ActorValue::kAggression, 1.0f);
		SetActorValue(RE::ActorValue::kAssistance, 2.0f);
		SetActorValue(RE::ActorValue::kMorality, 0.0f);
		float confidence;
		if (default_confidence >= 4.0f || (combat_training() >= 60.0f && IsInLove())) {
			confidence = 4.0f;
		} else if (default_confidence >= 3.0f || combat_training() >= 40.0f || IsInLove()) {
			confidence = 3.0f;
		} else if (default_confidence >= 2.0f || combat_training() >= 20.0f || IsDevoted()) {
			confidence = 2.0f;
		} else {
			confidence = 1.0f;
		}
		SetActorValue(RE::ActorValue::kConfidence, confidence);
	}

	void Mind::UpdateCombatStrength(float initialTraining)  // 16099
	{
		if (is_player_actor() || !akRef) {
			return;
		}
		bool  update_needed = false;
		auto* player = PlayerRef();
		if (player && actorLevel < static_cast<int>(player->GetLevel())) {
			update_needed = true;
		}
		if (static_cast<int>(initialTraining / 10.0f) < static_cast<int>(combat_training() / 10.0f)) {
			// DoM bug, fixed: every 10% of combat training set aggression 1 (and the combat AI) on ANY slave, also one not
			// ordered to fight; the hits that train it (punishment, the catch of a runaway) then turned her on the player,
			// and a hostile actor can't be talked to (18.12, runaway Bandit). Only a fighter gets the combat values.
			if (should_fight_for_player()) {
				UpdateCombatActorValues();
			}
			update_needed = true;
		}
		if (update_needed) {
			UpdateCombatStrengthToPlayerLevel();
		}
	}

	namespace
	{
		RE::ActorValue AVByName(std::string_view a_name)
		{
			static const std::unordered_map<std::string, RE::ActorValue> avs{ { "health", RE::ActorValue::kHealth }, { "stamina", RE::ActorValue::kStamina },
				{ "magicka", RE::ActorValue::kMagicka }, { "onehanded", RE::ActorValue::kOneHanded }, { "twohanded", RE::ActorValue::kTwoHanded },
				{ "marksman", RE::ActorValue::kArchery }, { "block", RE::ActorValue::kBlock }, { "smithing", RE::ActorValue::kSmithing },
				{ "heavyarmor", RE::ActorValue::kHeavyArmor }, { "lightarmor", RE::ActorValue::kLightArmor }, { "pickpocket", RE::ActorValue::kPickpocket },
				{ "lockpicking", RE::ActorValue::kLockpicking }, { "sneak", RE::ActorValue::kSneak }, { "alchemy", RE::ActorValue::kAlchemy },
				{ "speechcraft", RE::ActorValue::kSpeech }, { "alteration", RE::ActorValue::kAlteration }, { "conjuration", RE::ActorValue::kConjuration },
				{ "destruction", RE::ActorValue::kDestruction }, { "illusion", RE::ActorValue::kIllusion }, { "restoration", RE::ActorValue::kRestoration },
				{ "enchanting", RE::ActorValue::kEnchanting } };
			const auto it = avs.find(Lower(a_name));
			return it != avs.end() ? it->second : RE::ActorValue::kNone;
		}
	}

	// 16121: Actor.SetActorValue sets the base value of this reference (not of the actor base record)
	void Mind::SetBaseActorValue(std::string val_name, float value)
	{
		const auto av = AVByName(val_name);
		auto*      owner = akRef ? akRef->AsActorValueOwner() : nullptr;
		if (owner && av != RE::ActorValue::kNone) {
			owner->SetBaseActorValue(av, value);
		}
	}

	void Mind::RegenHealth(float xregen)  // 16127
	{
		auto* av = akRef ? akRef->AsActorValueOwner() : nullptr;
		if (is_player_actor() || !av) {
			return;
		}
		const float cur_health = av->GetActorValue(RE::ActorValue::kHealth);
		float       base_health = av->GetBaseActorValue(RE::ActorValue::kHealth);
		if (base_health <= 0.0f) {
			base_health = 100.0f + 3.33f * (static_cast<float>(actorLevel) - 1.0f);
			SetBaseActorValue("Health", base_health);
		}
		if (cur_health >= base_health) {
			return;
		}
		av->RestoreActorValue(RE::ActorValue::kHealth, xregen * base_health / 1000.0f);
	}

	void Mind::RestoreHealth()  // 16149
	{
		auto* av = akRef ? akRef->AsActorValueOwner() : nullptr;
		if (is_player_actor() || !av) {
			return;
		}
		const float cur_health = av->GetActorValue(RE::ActorValue::kHealth);
		float       base_health = av->GetBaseActorValue(RE::ActorValue::kHealth);
		if (base_health <= 0.0f) {
			base_health = 100.0f + 3.33f * (static_cast<float>(actorLevel) - 1.0f);
			SetBaseActorValue("Health", base_health);
		}
		if (cur_health >= base_health) {
			return;
		}
		av->RestoreActorValue(RE::ActorValue::kHealth, base_health);
	}

	void Mind::DamageHealth()  // 16170: the current health down to 1
	{
		auto* av = akRef ? akRef->AsActorValueOwner() : nullptr;
		if (is_player_actor() || !av) {
			return;
		}
		const float cur = av->GetActorValue(RE::ActorValue::kHealth);
		if (cur > 1.0f) {
			av->DamageActorValue(RE::ActorValue::kHealth, cur - 1.0f);
		}
	}

	float Mind::GetBaseHealth()  // 16178
	{
		auto* av = akRef ? akRef->AsActorValueOwner() : nullptr;
		float base_health = av ? av->GetBaseActorValue(RE::ActorValue::kHealth) : 0.0f;
		if (is_player_actor()) {
			return base_health;
		}
		if (base_health <= 0.0f) {
			base_health = 100.0f + 3.33f * (static_cast<float>(actorLevel) - 1.0f);
			SetBaseActorValue("Health", base_health);
		}
		return base_health;
	}

	void Mind::UpdateHealth(int currentLevel, int addLevel)  // 16191
	{
		float base = GetBaseActorValue(RE::ActorValue::kHealth);
		if (base <= 0.0f) {
			base = 100.0f + 3.33f * (static_cast<float>(currentLevel) - 1.0f);
			SetBaseActorValue("Health", base);
		}
		const float add = std::max(3.33f, (base - 100.0f) / static_cast<float>(std::max(1, currentLevel)));
		const float now = base + add * static_cast<float>(addLevel);
		if (now > base) {
			SetBaseActorValue("Health", now);
		}
	}

	void Mind::UpdateStamina(int currentLevel, int addLevel)  // 16209
	{
		float base = GetBaseActorValue(RE::ActorValue::kStamina);
		if (base <= 0.0f) {
			base = 100.0f + 3.33f * (static_cast<float>(currentLevel) - 1.0f);
			SetBaseActorValue("Stamina", base);
		}
		const float add = std::max(3.33f, (base - 100.0f) / static_cast<float>(std::max(1, currentLevel)));
		const float now = base + add * static_cast<float>(addLevel);
		if (now > base) {
			SetBaseActorValue("Stamina", now);
		}
	}

	void Mind::UpdateMagicka(int currentLevel, int addLevel)  // 16227
	{
		const float base = GetBaseActorValue(RE::ActorValue::kMagicka);
		if (base <= 0.0f) {
			return;
		}
		const float add = std::max(3.33f, (base - 50.0f) / static_cast<float>(std::max(1, currentLevel)));
		const float now = base + add * static_cast<float>(addLevel);
		if (now > base) {
			SetBaseActorValue("Magicka", now);
		}
	}

	void Mind::UpdateSkill(std::string the_skill, int currentLevel, int addLevel)  // 16244
	{
		const auto av = AVByName(the_skill);
		if (av == RE::ActorValue::kNone) {
			return;
		}
		const float base = GetBaseActorValue(av);
		if (base <= 0.0f || base >= 100.0f) {
			return;
		}
		const float add = std::clamp(base / static_cast<float>(std::max(1, currentLevel)), 1.0f, 10.0f);
		const float now = std::min(100.0f, base + add * static_cast<float>(addLevel));
		if (now > base) {
			SetBaseActorValue(the_skill, now);
		}
	}

	void Mind::UpdateCombatStrengthToPlayerLevel()  // 16284
	{
		if (!core_bool("UpdateCombatStrength")) {
			return;
		}
		const int currentLevel = actorLevel;
		actorLevel = GetActorLevel();
		if (currentLevel >= actorLevel) {
			return;
		}
		const int combatLevel = actorLevel - currentLevel;
		if (combatLevel == 1) {
			SendNotification(name + " has gained a level!");
		} else {
			SendNotification(name + " has gained " + std::to_string(combatLevel) + " levels!");
		}
		UpdateHealth(currentLevel, combatLevel);
		UpdateMagicka(currentLevel, combatLevel);
		UpdateStamina(currentLevel, combatLevel);
		for (const char* skill : { "OneHanded", "TwoHanded", "Marksman", "Block", "Smithing", "HeavyArmor", "LightArmor", "Pickpocket", "Lockpicking", "Sneak",
				 "Alchemy", "Speechcraft", "Alteration", "Conjuration", "Destruction", "Illusion", "Restoration", "Enchanting" }) {
			UpdateSkill(skill, currentLevel, combatLevel);
		}
		logger::info("mind: {} {:08X} combat level {} -> {}", name, ref, currentLevel, actorLevel);
	}

	void Mind::UpdateIsFighting(RE::Actor* akTarget, int aeCombatStatus)  // 16735
	{
		if (aeCombatStatus == 0 || !akTarget) {
			return;
		}
		if (akTarget->IsPlayerRef() || Registry::In(akTarget, "DOMActorFaction")) {
			return;
		}
		was_fighting = true;
		SetNextPraiseReasonSilent(15);  // "engaging in combat"
	}

	void Mind::CheckIsFighting()  // 16746
	{
		if (!should_fight_for_player()) {
			set_was_fighting_for_player(false);
			return;
		}
		if (IsDevoted()) {
			set_was_fighting_for_player(true);
			return;
		}
		if (aa_is_running_away()) {
			set_was_fighting_for_player(false);
			return;
		}
		const float chance = chance_fighting_ * (1.0f + (chance_recently_punished_ * 0.8f));
		set_was_fighting_for_player(RandomFloat() < chance);
	}

	void Mind::set_was_fighting_for_player(bool value)  // 16772
	{
		if (is_player_actor()) {
			was_fighting_for_player_ = true;
			return;
		}
		was_fighting_for_player_ = value;
		if (value) {
			RemoveFaction("DOMFailedToFight");
		} else {
			SetRank("DOMFailedToFight", 1);
		}
	}

	// ============================================================================================ life style (16331)
	void Mind::SetShouldFightForPlayer()  // 16333 (actor_alias.SetTraineesToFight: trainers are not ported)
	{
		SendNotificationOrder(name + " will fight with " + GetOwnerTitle());
		set_should_fight_for_player(true);
	}

	void Mind::UnsetShouldFightForPlayer()  // 16339
	{
		SendNotificationOrder(name + " will not engage in combat");
		set_should_fight_for_player(false);
	}

	void Mind::set_should_fight_for_player(bool value)  // 16350
	{
		if (is_player_actor()) {
			return;
		}
		if (value) {
			aa_SetCombatPackageOverride(false);  // A 770 UnSetCombatPackageOverride: the combat package may run
			RegisterCombatEvents();
		} else {
			UnregisterCombatEvents();
			aa_SetCombatPackageOverride(true);  // A 755
			if (mood_ != Mood::just_captured && !is_walking_on_four()) {
				aa_Anim_IdleReset();
			}
		}
		const bool changed = value != should_fight_for_player();
		SetBoolFaction("DOMShouldFightForPlayer", value);
		CheckIsFighting();
		if (auto* ally = Forms::Get<RE::TESFaction>("DunPlayerAllyFaction"); ally && akRef && !akRef->IsInFaction(ally)) {
			Forms::SetFaction(akRef, ally, 0);
		}
		if (changed) {
			Diary::NotifyChangeCombat(DiaryActor(*this), value);  // 16372
		}
		logger::info("mind: {} {:08X} fights for the player: {}", name, ref, value);
	}

	void Mind::set_should_be_respectful(bool value)  // 16387
	{
		if (is_player_actor()) {
			return;
		}
		set_was_respectful(true);
		SetBoolFaction("DOMShouldBeRespectful", value);
		if (value) {
			IncreaseArousal(5.0f, MOD_Discipline());
			Diary::NotifyOrder(DiaryActor(*this), 25, "respectful", "should be respectful", true);  // 16397 DOM04.NotifyRespect
		} else {
			Diary::NotifyOrder(DiaryActor(*this), 25, "respectful", "should not be respectful", false);  // 16399
		}
	}

	void Mind::set_should_walk_on_four(bool value)  // 16420
	{
		if (value == should_walk_on_four()) {
			return;
		}
		SetBoolFaction("DOMShouldWalkOnFour", value);
		set_is_walking_on_four(value);
		if (value) {
			IncreaseArousal(5.0f, MOD_Discipline());
			Diary::NotifyOrder(DiaryActor(*this), 33, "walking", "should walk on four", true);  // 16440 DOM04.NotifyWalkOnFour
		} else {
			Diary::NotifyOrder(DiaryActor(*this), 33, "walking", "should not walk on four", false);  // 16442
		}
	}

	bool Mind::IsRespectfulWritings()  // 16468
	{
		if (!is_slave()) {
			return true;
		}
		if (!should_be_respectful()) {
			return IsBrainwashed();
		}
		return !IsNotRespectfullyWriting(1.0f);
	}

	void Mind::SetShouldBeSilent()  // 16481
	{
		SendNotificationOrder(name + " will try to be silent");
		set_should_be_silent(true);
		Diary::NotifyOrder(DiaryActor(*this), 24, "silent", "should be silent", true);  // 16484 DOM04.NotifySilent
	}

	void Mind::UnsetShouldBeSilent()  // 16487
	{
		SendNotificationOrder(name + " is now allowed to speak");
		set_should_be_silent(false);
		Diary::NotifyOrder(DiaryActor(*this), 24, "silent", "should not be silent", false);  // 16490 DOM04.NotifySilent
	}

	void Mind::set_should_be_silent(bool value)  // 16498
	{
		if (is_player_actor()) {
			return;
		}
		was_silent = true;
		SetBoolFaction("DOMShouldBeSilent", value);
	}

	void Mind::set_should_be_noorgasm(bool value)  // 16514
	{
		if (is_player_actor()) {
			return;
		}
		was_allowed_toorgasm = false;
		SetBoolFaction("DOMShouldBeNoOrgasm", value);
		if (value) {
			Diary::NotifyOrder(DiaryActor(*this), 26, "orgasm control", "is subject to orgasm control", true);  // 16523 DOM04.NotifyOrgasmControl
		} else {
			Diary::NotifyOrder(DiaryActor(*this), 26, "orgasm control", "is not subject to orgasm control", false);  // 16525
		}
	}

	// the clothing orders belong to Clothes.cpp (DOM_Equip moves, the bundle, the outfit): the setters ask it
	void Mind::set_should_be_naked(bool value)  // 16634
	{
		if (akRef && value != should_be_naked()) {
			Clothes::SetNaked(akRef, value);
		}
	}

	void Mind::set_should_wear_armor(bool value)  // 16663
	{
		if (akRef && value != should_wear_armor()) {
			Clothes::ToggleArmor(akRef);
		}
	}

	void Mind::set_should_hold_weapons(bool value)  // 16700
	{
		if (akRef && value != InFaction("DOMShouldHoldWeapons")) {
			Clothes::ToggleWeapons(akRef);
		}
	}

	bool Mind::GetShouldHoldWeaponsOverride() { return InFaction("DOMShouldHoldWeapons"); }  // 16685

	void Mind::SetShouldBeNakedSoft(bool value)  // 16726: the faction only, no equipment change
	{
		SetBoolFaction("DOMShouldBeNaked", value);
		SetAllowGearFaction();
	}

	void Mind::CheckWasAllowedToOrgasm()  // 16789
	{
		if (Rank("DOMActionTraining") == 3) {
			SetNextPraiseReasonSilent(52);  // "being a lustful trainer"
		}
		if (!should_be_noorgasm()) {
			SetNextPraiseReasonSilent(20);  // "being a lustful pet"
			return;
		}
		if (was_allowed_toorgasm) {
			SetNextPraiseReasonSilent(29);  // "orgasming when ordered"
		} else if (Rank("DOMActionTraining") != 3) {
			SetNextPunishmentReasonSilent(27);  // "orgasming"
		}
		CheckAndRegisterKink(73, 2.0f);  // "being subject to orgasm control"
	}

	// ============================================================================================ kinks (17654)
	int         Mind::GetNumberOfHiddenKinks() { return hidden_kinks_nb; }                                            // 17729
	int         Mind::GetMaxNumberOfHiddenKinks() { return static_cast<int>(known_kinks_slot.size()); }               // 17733
	int         Mind::GetFreeNumberOfHiddenKinks() { return static_cast<int>(known_kinks_slot.size()) - hidden_kinks_nb; }  // 17737
	int         Mind::GetMaxTeasedKink() { return effect_kinks_idx; }                                                  // 17741
	float       Mind::GetMaxTeasedLevel() { return effect_kinks_max; }                                                 // 17745
	int         Mind::GetNumberOfKnownKinks() { return known_kinks_nb; }                                               // 17765

	std::string Mind::GetListOfHiddenKinks()  // 17749
	{
		std::string msg, sep;
		for (const int ikink : hidden_kinks_slot) {
			if (ikink > 0) {
				msg += sep + KinkName(ikink, actorSex);
				sep = ", ";
			}
		}
		return msg;
	}

	std::string Mind::GetListOfKnownKinks()  // 17795
	{
		std::string msg, sep;
		for (const int ikink : known_kinks_slot) {
			if (ikink > 0) {
				msg += sep + KinkName(ikink, actorSex);
				sep = ", ";
			}
		}
		return msg;
	}

	int Mind::GetAnyHiddenKink()  // 17769
	{
		const int n = hidden_kinks_nb;
		if (known_kinks_nb >= n || n <= 0) {
			return -1;
		}
		int i = RandomInt(0, n - 1);
		int istart = i;
		int ikink = hidden_kinks_slot[static_cast<std::size_t>(i)];
		while (HasKnownKink(ikink) && istart < n) {
			i += 1;
			if (i >= n) {
				i = 0;
			}
			ikink = hidden_kinks_slot[static_cast<std::size_t>(i)];
			if (i == istart) {
				istart = n;
				ikink = -1;
			}
		}
		return ikink;
	}

	void Mind::ResetKinks()  // 17811
	{
		if (hidden_kinks_nb >= 0) {
			return;
		}
		SetKinks(0);
	}

	void Mind::SetHiddenKinksFromFactions()  // 17819
	{
		for (int slot = 0; slot < 8; ++slot) {
			const auto faction = std::format("DOMHiddenKink{}", slot);
			if (!InFaction(faction)) {
				continue;
			}
			const int kink = Rank(faction);
			// DoM bug, fixed: "kink > 1" left out kink 1 ("being whipped"), as in the generator (fixed there in part 1)
			if (kink >= 1 && kink < 127 && !HasHiddenKink(kink) && KinkValid(kink, actorSex)) {
				AddHiddenKink(kink);
			}
		}
	}

	void Mind::SetKnownKinksFromFactions()  // 17905
	{
		for (int slot = 0; slot < 8; ++slot) {
			const auto faction = std::format("DOMKnownKink{}", slot);
			if (!InFaction(faction)) {
				continue;
			}
			const int kink = Rank(faction);
			if (kink >= 1 && kink < 127 && HasHiddenKink(kink) && !HasKnownKink(kink) && KinkValid(kink, actorSex)) {  // the same kink 1 fix
				AddKnownKink(kink);
			}
		}
	}

	void Mind::SetHiddenKinksFromJSON(int nkinksJSON)  // 17991
	{
		const int kmax = static_cast<int>(hidden_kinks_slot.size());
		if (nkinksJSON <= 0) {
			nkinksJSON = Personality::GetHiddenKinksNumber(akRef, actorSex, kmax);
		}
		if (nkinksJSON <= 0) {
			return;
		}
		for (int i = 0; i < kmax; ++i) {
			if (const int kink = Personality::GetHiddenKink(akRef, actorSex, i); kink > 0) {
				AddHiddenKink(kink);
			}
		}
	}

	void Mind::SetHiddenKinksRandom()  // 18012
	{
		int nb_rand = Personality::GetNumberOfKinks(akRef) - hidden_kinks_nb;
		if (nb_rand <= 0) {
			return;
		}
		nb_rand = std::min(nb_rand, static_cast<int>(hidden_kinks_slot.size()));
		int i = 0;
		int itry = 0;
		while (i < nb_rand) {
			int the_kink;
			if (RandomFloat() * 100.0f < PRISM_Submissivity() + 25.0f) {
				the_kink = RandomInt(1, 80);  // submissive kink
			} else {
				the_kink = RandomInt(81, 126);  // dominant kink
			}
			if (KinkValid(the_kink, actorSex) && Personality::AllowKink(the_kink, actorSex, akRef) && AddHiddenKink(the_kink)) {
				i += 1;
				itry = 0;
			} else if (++itry > 10) {
				i += 1;
				itry = 0;
			}
		}
	}

	void Mind::ClearKinks()  // 18060
	{
		effect_kinks_slot.fill(0.0f);
		effect_kinks_nb = 0;
		effect_kinks_max = 0.0f;
		effect_kinks_idx = 0;
		known_kinks_slot.fill(0);
		known_kinks_nb = 0;
		hidden_kinks_slot.fill(0);
		hidden_kinks_nb = -1;
		for (int slot = 0; slot < 8; ++slot) {
			RemoveFaction(std::format("DOMHiddenKink{}", slot));
			RemoveFaction(std::format("DOMKnownKink{}", slot));
		}
	}

	void Mind::SetKinks(int nkinksJSON)  // 18139
	{
		const int full = static_cast<int>(hidden_kinks_slot.size());
		if (hidden_kinks_nb >= full) {
			SetKnownKinksFromFactions();
			return;
		}
		if (hidden_kinks_nb < 0) {
			hidden_kinks_nb = 0;
		}
		SetHiddenKinksFromFactions();
		if (hidden_kinks_nb < full) {
			SetHiddenKinksFromJSON(nkinksJSON);
		}
		if (hidden_kinks_nb < full) {
			SetHiddenKinksRandom();
		}
		SetKnownKinksFromFactions();
	}

	// the slots Personality::OnCaptured already filled (its SetKinks(0) wrote the factions): read them back
	void Mind::AdoptKinks(const Personality::Profile& a_profile)
	{
		hidden_kinks_slot = a_profile.hiddenKinks;
		known_kinks_slot = a_profile.knownKinks;
		hidden_kinks_nb = static_cast<int>(std::ranges::count_if(hidden_kinks_slot, [](int k) { return k > 0; }));
		known_kinks_nb = static_cast<int>(std::ranges::count_if(known_kinks_slot, [](int k) { return k > 0; }));
	}

	bool Mind::AddHiddenKink(int the_kink)  // 18165
	{
		const int n = static_cast<int>(hidden_kinks_slot.size());
		for (int i = 0; i < n; ++i) {
			const int kink = hidden_kinks_slot[static_cast<std::size_t>(i)];
			if (kink <= 0) {
				AddHiddenKinkInSlot(i, the_kink);
				return true;
			}
			if (kink == the_kink) {
				return false;
			}
		}
		if (IsSmallKink(the_kink)) {  // the array is full: a minor kink is skipped
			return false;
		}
		for (int i = 0; i < n; ++i) {  // a major one takes the place of a minor one
			const int kink = hidden_kinks_slot[static_cast<std::size_t>(i)];
			if (IsSmallKink(kink)) {
				AddHiddenKinkInSlot(i, the_kink);
				return true;
			}
			if (kink == the_kink) {
				return false;
			}
		}
		return false;
	}

	void Mind::AddHiddenKinkInSlot(int slot, int kink)  // 18203
	{
		if (kink <= 0 || slot < 0 || slot >= 8) {
			return;
		}
		if (hidden_kinks_slot[static_cast<std::size_t>(slot)] <= 0) {
			hidden_kinks_nb = std::max(hidden_kinks_nb, 0) + 1;
		}
		hidden_kinks_slot[static_cast<std::size_t>(slot)] = kink;
		SetRank(std::format("DOMHiddenKink{}", slot), kink);
	}

	void Mind::AddKnownKink(int the_kink)  // 18238
	{
		const int n = static_cast<int>(known_kinks_slot.size());
		for (int i = 0; i < n; ++i) {
			const int kink = known_kinks_slot[static_cast<std::size_t>(i)];
			if (kink <= 0) {
				AddKnownKinkInSlot(i, the_kink);
				return;
			}
			if (kink == the_kink) {
				return;
			}
		}
	}

	void Mind::AddKnownKinkInSlot(int slot, int kink)  // 18256
	{
		if (kink <= 0 || slot < 0 || slot >= 8) {
			return;
		}
		if (known_kinks_slot[static_cast<std::size_t>(slot)] <= 0) {
			known_kinks_nb += 1;
		}
		known_kinks_slot[static_cast<std::size_t>(slot)] = kink;
		SetRank(std::format("DOMKnownKink{}", slot), kink);
	}

	bool Mind::HasHiddenKink(int the_kink)  // 18291
	{
		if (hidden_kinks_nb <= 0) {
			return false;
		}
		for (const int kink : hidden_kinks_slot) {
			if (kink <= 0) {
				return false;
			}
			if (kink == the_kink) {
				return true;
			}
		}
		return false;
	}

	bool Mind::HasKnownKink(int the_kink)  // 18314
	{
		if (known_kinks_nb <= 0) {
			return false;
		}
		for (const int kink : known_kinks_slot) {
			if (kink <= 0) {
				return false;
			}
			if (kink == the_kink) {
				return true;
			}
		}
		return false;
	}

	void Mind::CheckAndRegisterKink(int the_kink, float w)  // 18334
	{
		if (the_kink <= 0 || the_kink >= 127) {
			return;
		}
		const bool has_kink = HasHiddenKink(the_kink);
		RegisterEffectKink(has_kink, the_kink, w);
		if (!has_kink) {
			return;
		}
		DiscoverHiddenKink(the_kink, 1.0f + w);
		TrainForKink(w, the_kink);
	}

	void Mind::RegisterEffectKink(bool has_kink, int the_kink, float w)  // 18347
	{
		if (!Personality::AllowKink(the_kink, actorSex, nullptr)) {
			return;
		}
		const float n = effect_kinks_slot[static_cast<std::size_t>(the_kink)] + w;
		effect_kinks_slot[static_cast<std::size_t>(the_kink)] = n;
		if (has_kink || n < effect_kinks_max) {
			return;
		}
		effect_kinks_max = n;
		effect_kinks_idx = the_kink;
		if (hidden_kinks_nb >= static_cast<int>(hidden_kinks_slot.size()) || n < 12.0f) {  // starts after 12 times
			return;
		}
		const float x = RandomFloat() * 50.0f + 50.0f;
		float       chance = n * (MOD_Orgasm() + MOD_Reactivity());
		if (mood_ == Mood::shock) {
			chance = chance * (1.0f + MOD_Addict());
		}
		if (chance < 10.0f) {
			return;
		}
		SendNotificationEmotion("Teasing " + GetMoodNameThirdPerson() + name + " with " + KinkName(the_kink, actorSex));
		const float chance_prev = (n - 1.0f) * (MOD_Orgasm() + MOD_Reactivity());
		if (chance >= 30.0f && chance_prev < 30.0f) {
			Diary::NotifyKink(DiaryActor(*this), 1, KinkName(the_kink, actorSex));  // 18381 DOM04.NotifyTeasingKink
		}
		if (chance > x) {
			effect_kinks_max = 0.0f;
			AddHiddenKink(the_kink);
			if (mood_ == Mood::shock) {  // try to recover from shock
				ChooseMoodChange();
			}
			logger::info("mind: {} {:08X} acquired the kink '{}'", name, ref, KinkName(the_kink, actorSex));
			Diary::NotifyKink(DiaryActor(*this), 2, KinkName(the_kink, actorSex));  // 18390 DOM04.NotifyAcquiredKink
		}
	}

	void Mind::DiscoverHiddenKink(int the_kink, float w)  // 18394
	{
		set_number_of_kinktrigger(number_of_kinktrigger() + 1);
		if (HasKnownKink(the_kink)) {
			SendNotificationEmotion("Confusing " + GetMoodNameThirdPerson() + name + " with " + actorPossessive + " kink of " + KinkName(the_kink, actorSex));
			IncreaseArousal(10.0f * core_num("arousal_speed_kink"), MOD_Ingenuity() * w);
			return;
		}
		if (hidden_kinks_nb <= 0) {
			return;
		}
		AddKnownKink(the_kink);
		const std::string kink_name = KinkName(the_kink, actorSex);
		if (!is_slave()) {
			SendNotificationAbuse("Arousing " + GetMoodNameThirdPerson() + name + " with the discovery of " + actorPossessive + " kink of " + kink_name);
		} else {
			SendNotificationAbuse("Humiliating " + GetMoodNameThirdPerson() + name + " with the discovery of " + actorPossessive + " kink of " + kink_name);
		}
		IncreaseArousal(50.0f * core_num("arousal_speed_kink"), MOD_Ingenuity() * w);
		IsOrgasmingAfterArousal((0.2f + MOD_Ingenuity() * w) * core_num("orgasm_speed_kink"));  // 18414 (SendExternalEventSS dropped)
		logger::info("mind: {} {:08X} discovered the kink '{}'", name, ref, kink_name);
		Diary::NotifyKink(DiaryActor(*this), 0, kink_name);  // 18418 DOM04.NotifyDiscoverKink
	}

	void Mind::CheckRestrainedKinks(std::string the_pose)  // 18421
	{
		if (hidden_kinks_nb <= 0 && known_kinks_nb <= 0) {
			return;
		}
		// DoM bug, fixed: every DOM_Animator.IsPose* (2412-2600) looped "while i < 0" and never looked into its list, so
		// only the name tests below ever matched; the lists are searched here
		const auto in = [&](std::initializer_list<const char*> a_keys) {
			return std::ranges::any_of(a_keys, [&](const char* k) { return Animator::InList(k, the_pose); });
		};
		const auto has = [&](const char* a_part) { return Personality::Data::Contains(the_pose, a_part); };
		if (the_pose.empty() || in({ "DOMTiedUpKneeling", "DOMTiedUpStanding", "DOMTiedUpLaying", "DOMTiedUpHandsBehindBack" })) {
			CheckAndRegisterKink(22, 2.0f);  // "being tied-up"
		} else if (in({ "DOMTiedUpChained" })) {
			CheckAndRegisterKink(28, 2.0f);  // "being chained"
		} else if (in({ "DOMTiedUpPost" })) {
			CheckAndRegisterKink(27, 2.0f);  // "being tied to the post"
		} else if (in({ "DOMTiedUpWheel" })) {
			CheckAndRegisterKink(26, 2.0f);  // "being tied to the wheel"
		} else if (in({ "DOMTiedUpCross" })) {
			CheckAndRegisterKink(25, 2.0f);  // "being tied to the cross"
		} else if (in({ "DOMTiedUpCaged" })) {
			CheckAndRegisterKink(24, 2.0f);  // "being caged"
		} else if (in({ "DOMTiedUpPillory" })) {
			CheckAndRegisterKink(23, 2.0f);  // "being sent to the pillory"
		} else if (in({ "DOMTiedUpHogtied" })) {
			CheckAndRegisterKink(91, 2.0f);  // "being hogtied"
		} else if (in({ "DOMTiedUpHanging", "DOMTiedUpHeadDown" })) {
			CheckAndRegisterKink(92, 2.0f);  // "being hung"
		} else if (in({ "DOMTiedUpInBed" })) {
			CheckAndRegisterKink(93, 2.0f);  // "being tied to a bed"
		} else if (has("Pillory")) {
			CheckAndRegisterKink(23, 2.0f);
		} else if (has("Wheel")) {
			CheckAndRegisterKink(26, 2.0f);
		} else if (has("Cage")) {
			CheckAndRegisterKink(24, 2.0f);
		} else if (has("Cross")) {
			CheckAndRegisterKink(25, 2.0f);
		} else if (has("Post")) {
			CheckAndRegisterKink(27, 2.0f);
		} else if (has("Chain")) {
			CheckAndRegisterKink(28, 2.0f);
		} else {  // probably DM3 or ZaZ devices
			CheckAndRegisterKink(90, 2.0f);  // "being locked in a device"
		}
	}

	std::vector<std::int32_t> Mind::SaveKnownKinks() { return { known_kinks_slot.begin(), known_kinks_slot.end() }; }  // 9847

	void Mind::RestoreKnownKinks(const std::vector<std::int32_t>& saved_kinks_slot)  // 9859
	{
		for (const int saved : saved_kinks_slot) {
			if (saved > 0 && std::ranges::find(hidden_kinks_slot, saved) != hidden_kinks_slot.end()) {
				AddKnownKink(saved);
			}
		}
		const int k = Personality::GetKnownKinksNumber(akRef, actorSex, static_cast<int>(known_kinks_slot.size()));
		if (k > 0) {
			SetKnownKinksFromJSON(k);
		}
	}

	void Mind::SetKnownKinksFromJSON(int nkinksJSON)  // 9886
	{
		const int kmax = static_cast<int>(known_kinks_slot.size());
		if (nkinksJSON <= 0) {
			nkinksJSON = Personality::GetKnownKinksNumber(akRef, actorSex, kmax);
		}
		if (nkinksJSON <= 0) {
			return;
		}
		for (int i = 0; i < kmax; ++i) {
			if (const int kink = Personality::GetKnownKink(akRef, actorSex, i); kink > 0) {
				AddKnownKink(kink);
			}
		}
	}

	void Mind::RestoreHiddenKinks()  // 9907
	{
		const int k = Personality::GetHiddenKinksNumber(akRef, actorSex, static_cast<int>(hidden_kinks_slot.size()));
		if (k <= 0) {
			return;
		}
		const auto saved = SaveKnownKinks();
		ClearKinks();
		SetKinks(k);
		RestoreKnownKinks(saved);
	}

	// ============================================================================================ trait helpers (9759)
	void Mind::IncreasePainForced(float amount)  // 9759
	{
		if (amount > 0.0f) {
			IncreaseArousal(amount / 10.0f, MOD_Discipline());
		}
		set_HEXACO_Honesty(HEXACO_Honesty() + amount * RandG1());
		set_HEXACO_Emotionality(HEXACO_Emotionality() + amount * RandG1() * 2.0f);
		set_PRISM_Boldness(PRISM_Boldness() - amount * RandG1());
		set_PRISM_Wilfulness(PRISM_Wilfulness() - amount * RandG1() * 3.0f);
		set_PRISM_Sensuality(PRISM_Sensuality() + amount * RandG1() * 2.0f);
		set_PRISM_Toughness(PRISM_Toughness() - amount * RandG1() * 3.0f);
		set_PRISM_Submissivity(PRISM_Submissivity() + amount * RandG1() * 2.0f);
	}

	void Mind::IncreasePersonaForced(float amount)  // 9773
	{
		set_HEXACO_Honesty(HEXACO_Honesty() + amount * RandG1());
		set_HEXACO_Emotionality(HEXACO_Emotionality() + amount * RandG1());
		set_HEXACO_eXtraversion(HEXACO_eXtraversion() + amount * RandG1());
		set_HEXACO_Agreeableness(HEXACO_Agreeableness() + amount * RandG1());
		set_HEXACO_Conscientiousness(HEXACO_Conscientiousness() + amount * RandG1());
		set_HEXACO_Openness(HEXACO_Openness() + amount * RandG1());
		set_PRISM_Boldness(PRISM_Boldness() + amount * RandG1());
		set_PRISM_Wilfulness(PRISM_Wilfulness() + amount * RandG1());
		set_PRISM_Smartness(PRISM_Smartness() + amount * RandG1());
		set_PRISM_Sensuality(PRISM_Sensuality() + amount * RandG1());
		set_PRISM_Toughness(PRISM_Toughness() + amount * RandG1());
		set_PRISM_Submissivity(PRISM_Submissivity() + amount * RandG1());
	}

	void Mind::EraseMemory()  // 9789
	{
		set_fear_training(0.0f), set_respect_training(0.0f), set_anger_training(0.0f), set_submission(0.0f), set_humiliation(0.0f), set_resignation(0.0f);
		set_pose_training(0.0f), set_combat_training(0.0f), set_house_training(0.0f), set_work_training(0.0f);
		set_skill_enforcer(0.0f), set_skill_predator(0.0f), set_skill_depraver(0.0f), set_skill_persuader(0.0f), set_skill_slaver(0.0f), set_skill_deceiver(0.0f);
		set_love_desire(0.0f), set_loyal_worship(0.0f), set_love_fascination(0.0f), set_loyal_absolution(0.0f), set_loyal_devotion(0.0f), set_love_admiration(0.0f);
		set_timer_for_broken(0.0f), set_timer_for_enslaved(0.0f);
		set_number_of_brainwashed(0), set_number_of_broken(0), set_number_of_comfort(0), set_number_of_flatter(0), set_number_of_insult(0), set_number_of_drug(0);
		set_number_of_pain(0), set_number_of_bondage(0), set_number_of_praise(0), set_number_of_promise(0), set_number_of_shame(0), set_number_of_shock(0);
		set_number_of_threat(0), set_number_of_toldoff(0), set_number_of_chat_feelings(0), set_number_of_chat_personality(0), set_number_of_trainee(0);
		set_number_of_trainer(0), set_number_of_recruitedslavers(0), set_number_of_whoredslaves(0), set_number_of_ransomedslaves(0), set_number_of_capturedslaves(0);
		// DoM bug, fixed: DoM cleared number_of_soldslaves twice and never number_of_rapedslaves (M 9840-9841)
		set_number_of_soldslaves(0), set_number_of_rapedslaves(0), set_number_of_boughtslaves(0), set_number_of_player_fling(0), set_number_of_player_chat(0);
	}

	void Mind::RestorePersonality()  // 9997: the base and default traits again (read back or generated by Personality)
	{
		const auto traits = Personality::Ensure(akRef);
		SetBaseTraits(std::vector<float>(traits.begin(), traits.end()));
		SetDefaultTraits(std::vector<float>(traits.begin(), traits.end()));
		UpdateRegistered();
	}

	// ============================================================================================ poses (18464)
	namespace
	{
		int TraitPrism(int idx)  // DOM_Core 4833
		{
			static constexpr std::array<int, 6> prism{ 11, 9, 8, 6, 7, 10 };
			return idx >= 0 && idx < 6 ? prism[static_cast<std::size_t>(idx)] : 10;
		}

		// DOM_Core 4852-4943: the pair (trait + prism or trait + 100 - prism) lowest / highest
		int PickTrait(const std::array<float, 12>& t, bool a_inverse, bool a_highest)
		{
			int   best = 0;
			float x = 0.0f;
			for (int i = 0; i < 6; ++i) {
				const float p = t[static_cast<std::size_t>(TraitPrism(i))];
				const float v = t[static_cast<std::size_t>(i)] + (a_inverse ? 100.0f - p : p);
				if (i == 0 || (a_highest ? v > x : v < x)) {
					best = i;
					x = v;
				}
			}
			return best;
		}

		int LowHigh(int i) { return i >= 0 && i < 6 ? i + 1 : 0; }          // DOM_Core 4944: manipulative .. brash (1-6)
		int HighLow(int i) { return i >= 0 && i < 6 ? i + 15 : 0; }         // 4969: guileless .. contemplative (15-20)
		int LowLow(int i) { return i >= 0 && i < 6 ? i + 8 : 0; }           // 4994: shiftless .. conventional (8-13)
		int HighHigh(int i) { return i >= 0 && i < 6 ? i + 22 : 0; }        // 5019: wise .. audacious (22-27)
		int Sums(float a_hexaco, float a_prism)  // DOM_Core 5044
		{
			if (a_prism > 500.0f && a_hexaco < 100.0f) {
				return 7;  // ruthless
			}
			if (a_prism < 100.0f && a_hexaco < 100.0f) {
				return 14;  // stolid
			}
			if (a_prism < 100.0f && a_hexaco > 500.0f) {
				return 21;  // lambent
			}
			if (a_prism > 500.0f && a_hexaco > 500.0f) {
				return 28;  // magnanimous
			}
			if (a_prism > 400.0f && a_hexaco < 200.0f) {
				return 7;
			}
			if (a_prism < 200.0f && a_hexaco < 200.0f) {
				return 14;
			}
			if (a_prism < 200.0f && a_hexaco > 400.0f) {
				return 21;
			}
			return 0;
		}
	}

	int Mind::ComputePersonalityIndex()  // 18488
	{
		const auto& t = HEXACO_Traits;
		const int   i_lowlow = PickTrait(t, false, false);
		const int   i_lowhig = PickTrait(t, true, false);
		const int   i_highig = PickTrait(t, false, true);
		const int   i_higlow = PickTrait(t, true, true);
		const auto  at = [&](int i) { return t[static_cast<std::size_t>(i)]; };
		const float x_lowlow = (at(i_lowlow) + at(TraitPrism(i_lowlow))) / 2.0f;
		const float x_lowhig = (at(i_lowhig) + 100.0f - at(TraitPrism(i_lowhig))) / 2.0f;
		const float x_highig = (at(i_highig) + at(TraitPrism(i_highig))) / 2.0f;
		const float x_higlow = (at(i_higlow) + 100.0f - at(TraitPrism(i_higlow))) / 2.0f;
		const int   r_ll = x_lowlow > 34.0f ? 0 : LowLow(i_lowlow);
		const int   r_lh = x_lowhig > 34.0f ? 0 : LowHigh(i_lowhig);
		const int   r_hh = x_highig < 66.0f ? 0 : HighHigh(i_highig);
		const int   r_hl = x_higlow < 66.0f ? 0 : HighLow(i_higlow);
		Sum_HEXACO = HEXACO_Honesty() + HEXACO_Emotionality() + HEXACO_eXtraversion() + HEXACO_Agreeableness() + HEXACO_Conscientiousness() + HEXACO_Openness();
		Sum_PRISM = PRISM_Wilfulness() + PRISM_Toughness() + PRISM_Sensuality() + PRISM_Submissivity() + PRISM_Boldness() + PRISM_Smartness();
		const float x_hex = (Sum_HEXACO + Sum_PRISM) / 12.0f;
		// DoM bug, fixed: "x_hex > 34.0 || x_hex < 66.0" is always true, so the sum personalities (ruthless, stolid,
		// lambent, magnanimous) were never chosen; an average personality (34..66) has none
		const int r_hex = (x_hex > 34.0f && x_hex < 66.0f) ? 0 : Sums(Sum_HEXACO, Sum_PRISM);
		if (r_ll == 0 && r_lh == 0 && r_hh == 0 && r_hl == 0 && r_hex == 0) {
			return 0;  // plain
		}
		const bool lhFirst = x_lowhig < x_lowlow && x_lowhig < 100.0f - x_highig && x_lowhig < 100.0f - x_higlow;
		const bool hlFirst = x_higlow > 100.0f - x_lowlow && x_higlow > x_highig;
		const bool llFirst = x_lowlow < 100.0f - x_highig;
		for (const float band : { 8.0f, 16.0f }) {  // strong, then medium personality
			if (r_lh > 0 && x_lowhig < band && lhFirst) {
				return r_lh;
			}
			if (r_hl > 0 && x_higlow > 100.0f - band && hlFirst) {
				return r_hl;
			}
			if (r_ll > 0 && x_lowlow < band && llFirst) {
				return r_ll;
			}
			if (r_hh > 0 && x_highig > 100.0f - band) {
				return r_hh;
			}
			if (r_hex > 0 && (x_hex > 84.0f || x_hex < 16.0f)) {
				return r_hex;
			}
		}
		// faint personality
		if (r_lh > 0 && lhFirst) {
			return r_lh;
		}
		if (r_hl > 0 && hlFirst) {
			return r_hl;
		}
		if (r_ll > 0 && llFirst) {
			return r_ll;
		}
		if (r_hh > 0) {
			return r_hh;
		}
		if (r_lh > 0) {
			return r_lh;
		}
		if (r_hl > 0) {
			return r_hl;
		}
		if (r_ll > 0) {
			return r_ll;
		}
		if (r_hex > 0 && r_hex < 28) {
			return r_hex;
		}
		return 0;  // plain
	}

	// ============================================================================================ the player's skills
	// DOM_PlayerAlias keeps the player's slaver skills in a DOM_Mind of its own (actor_mind, TRAINING_Stats 12-17 and the
	// DOMSkill* factions of the player). Here: one Mind for the player, saved in 'MIND' v2+, never ticked.
	namespace
	{
		Mind g_playerMind;
		bool g_playerReady{ false };
	}

	Mind& Mind::PlayerMind()
	{
		auto* ref = RE::PlayerCharacter::GetSingleton();
		auto& player = g_playerMind;
		if (!g_playerReady && ref) {
			g_playerReady = true;
			player.ref = ref->GetFormID();
			player.akRef = ref;
			player.is_slave_ = false;
			player.is_player_actor_ = true;
			player.is_player_slave_ = false;
			player.state_ = Mood::neutral;
			player.mood_ = Mood::neutral;
			player.name = ref->GetDisplayFullName();
			player.title = "";
			// Deviation: DoM generated a personality for the player; here the player's mind has neutral traits (50), so
			// the facets that weigh skill training (insensitivity, ...) are the middle ones and nothing is written to
			// the player's trait factions
			player.HEXACO_Traits.fill(50.0f);
			player.HEXACO_Base.fill(50.0f);
			player.CheckFacets();
		}
		player.akRef = ref;
		return player;
	}

	void Mind::player_Reset()
	{
		g_playerMind = Mind{};
		g_playerReady = false;
	}

	void Mind::player_SetSkills(const std::array<float, 6>& a_skills)
	{
		auto& p = PlayerMind();
		for (std::size_t i = 0; i < a_skills.size(); ++i) {
			p.TRAINING_Stats[12 + i] = a_skills[i];
		}
	}

	std::array<float, 6> Mind::player_GetSkills()
	{
		std::array<float, 6> out{};
		if (g_playerReady) {
			for (std::size_t i = 0; i < out.size(); ++i) {
				out[i] = g_playerMind.TRAINING_Stats[12 + i];
			}
		}
		return out;
	}

	void Mind::player_TrainSkill(int a_skill, float a_amount)  // DOM_PlayerAlias 880-897
	{
		auto& p = PlayerMind();
		const float amount = a_amount * std::max(0.0f, static_cast<float>(Settings::Num("PlayerSkillsSpeed")));
		switch (a_skill) {
		case 12:
			p.TrainSkillEnforcer(amount);
			break;
		case 13:
			p.TrainSkillPersuader(amount);
			break;
		case 14:
			p.TrainSkillDepraver(amount);
			break;
		case 15:
			p.TrainSkillPredator(amount);
			break;
		case 16:
			p.TrainSkillSlaver(amount);
			break;
		default:
			p.TrainSkillDeceiver(amount);
			break;
		}
	}

	float Mind::player_GetModifier(int a_skill)  // DOM_PlayerAlias 842-858: 0.5 + skill / 100
	{
		const auto& p = PlayerMind();
		const int   i = std::clamp(a_skill, 12, 17);
		return 0.5f + p.TRAINING_Stats[static_cast<std::size_t>(i)] / 100.0f;
	}
}
