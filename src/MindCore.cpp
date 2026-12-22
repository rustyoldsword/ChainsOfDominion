#include "MindState.h"

#include "Animations.h"
#include "Diary.h"
#include "DiaryState.h"
#include "Forms.h"
#include "PersonalityData.h"
#include "Rest.h"
#include "Settings.h"
#include "Sex.h"
#include "Vm.h"

// Diary of Mine 8.5.6f DOM_Mind, the core part: setup and teardown (586-1351), set and check moods (1351-1618), the
// mood setter (269), the mood-independent state queries of the Mood Handler (318-585), events (9248-9349), counters
// and flags (9349-9623), response to orders (16894-17393), is feeling (19853-19938), talking (21779-22076),
// notifications (22076-22251), utilities (22251-22304), plus the punishment / praise reason bookkeeping (18631-19853)
// WillObey and the moods need, and minimal stand-ins for the out-of-scope parts the scoped code calls.
// Line numbers are DOM_Mind.psc unless another script is named. The diary notifications DOM01.DOM04.* call Diary::Notify*
// at DoM's places; dropped everywhere: SendExternalEvent* (mod events for other mods), DOMPAH.* (no Paradise Halls),
// Utility.Wait.
namespace CoD::Mind
{
	namespace
	{
		bool Same(std::string_view a, std::string_view b) { return Personality::Data::Same(a, b); }

		// DOM_Core.SendNotification* (7109-7185): the widget is not ported - a HUD line when the level is on
		// DoM bug, fixed: several lines join "name + ' '" with a text that starts with a space again (" does not want
		// to go around naked"); every line is shown with single spaces and no space at its ends
		std::string Tidy(const std::string& a_msg)
		{
			std::string out;
			out.reserve(a_msg.size());
			for (const char c : a_msg) {
				if (c == ' ' && (out.empty() || out.back() == ' ')) {
					continue;
				}
				out.push_back(c);
			}
			while (!out.empty() && out.back() == ' ') {
				out.pop_back();
			}
			return out;
		}

		void CoreNotify(int a_level, const std::string& a_raw)
		{
			const std::string a_msg = Tidy(a_raw);
			logger::info("mind: \"{}\"", a_msg);
			static constexpr std::array<const char*, 6> keys{ "MessageLevel0", "MessageLevel1", "MessageLevel2", "MessageLevel3", "MessageLevel4", "MessageLevel5" };
			if (a_level >= 0 && a_level < 6 && Settings::Bool(keys[static_cast<std::size_t>(a_level)])) {
				Notify(a_msg);
			}
		}

		// DOM_Util.IsTogetherWithFast (11): same interior cell, or both outside, within the distance
		bool IsTogetherWithFast(RE::Actor* a_subject, RE::Actor* a_object, float a_distance)
		{
			if (!a_subject || !a_object) {
				return false;
			}
			auto* cellA = a_subject->GetParentCell();
			auto* cellB = a_object->GetParentCell();
			const bool inA = cellA && cellA->IsInteriorCell();
			const bool inB = cellB && cellB->IsInteriorCell();
			if (inB) {
				if (!inA || cellA != cellB) {
					return false;
				}
			} else if (inA) {
				return false;
			}
			return a_subject->GetPosition().GetDistance(a_object->GetPosition()) < a_distance;
		}

		std::vector<float> ToVector(const std::array<float, 12>& a_array) { return { a_array.begin(), a_array.end() }; }
	}

	// =============================================================================================== mood setter (269)
	void Mind::set_mood(std::string_view value)
	{
		const auto m = MoodFromName(value);
		if (m == Mood::unknown) {
			logger::warn("mind: {} - unknown mood '{}' ignored", name, value);
			return;
		}
		set_mood(m);
	}

	void Mind::set_mood(Mood value)  // 273-305
	{
		if (mood_is_busy) {
			LogTrace("can not change mood is busy");
			return;
		}
		if (IsPassedOut() && value != Mood::just_captured) {
			LogTrace("can not change mood actor is unconscious or asleep or drunk");
			return;
		}
		LogTrace(std::format("set mood from {} to {} canChangeMood={}", MoodName(mood_), MoodName(value), canChangeMood));
		if (mood_ != value || value == Mood::shock || value == Mood::just_captured) {
			if (canChangeMood) {
				const Mood old = mood_;
				mood_is_busy = true;
				mood_ = value;
				EndMood();  // still in the old state (state_)
				mood_is_busy = false;
				state_ = value;  // GoToState(__mood)
				mood_swing_ticks = 0;
				if (MOD_Anxiety() <= 1.0f) {
					mood_swing_max = static_cast<int>((1.0f - MOD_Anxiety()) * 20.0f + 25.0f);
				} else {
					mood_swing_max = static_cast<int>(20.0f - MOD_Anxiety());
				}
				StartMood();
				RegisterForUpdateChanceRunAway();
				RegisterForUpdateChanceRunAwayGang();
				aa_TryWearClothes(true);
				Diary::NotifyChangeMood(akRef);  // DOM01.DOM04.NotifyChangeMood (301); SendExternalEventSS("MoodChange") dropped
				logger::info("mind: {} {:08X} mood {} -> {}", name, ref, MoodName(old), MoodName(value));
			}
		}
	}

	// =============================================================================================== Mood Handler (318-585)
	void Mind::OnResilienceUpdate()  // 318
	{
		if (!core_bool("resilienceToggle")) {
			return;
		}
		if (!is_player_slave()) {
			return;
		}
		if (IsDevoted()) {
			return;
		}
		const float current_time = GetCurrentGameTime();
		const float time_since_last_resilience = current_time - time_last_resilience;
		const float time_since_last_abused = current_time - time_last_abused;
		float       time_check_resilience;
		if (MOD_Appreciation() > 0.0f) {
			time_check_resilience = 2.0f - MOD_Appreciation() / 5.0f;
		} else {
			time_check_resilience = 2.0f;
		}
		float time_check_abused;
		if (MOD_Inquisitiveness() > 0.0f) {
			time_check_abused = 2.0f - MOD_Inquisitiveness() / 5.0f;
		} else {
			time_check_abused = 2.0f;
		}
		if (time_since_last_resilience < time_check_resilience) {
			return;
		}
		if (time_since_last_abused < time_check_abused) {
			return;
		}
		TrainSubmission(-MOD_Insensitivity());
		TrainFear(-MOD_Criminality());
		TrainHumiliation(-MOD_SelfEsteem());
		TrainAnger(-MOD_Resentment());
		TrainResignation(-MOD_Appreciation());
		TrainRespect(-MOD_Inquisitiveness());
		time_last_resilience = GetCurrentGameTime();
	}

	bool Mind::IsWillingToClean()  // 380
	{
		if (WillObey(10, 28, 23, 1.0f, false)) {  // no message
			return true;
		}
		SetNextPunishmentReasonSilent(10);  // "being a bad maid"
		return false;
	}

	bool Mind::IsWillingToWork()  // 389
	{
		if (aa_has_leash() || aa_is_leashed()) {
			return true;
		}
		float work_strength = 1.0f;
		if (aa_has_collar() || aa_has_device()) {
			work_strength = 0.5f;
		}
		if (WillObey(10, 25, 24, work_strength, false)) {  // no message
			return true;
		}
		SetNextPunishmentReasonSilent(30);  // "being a bad worker"
		return false;
	}

	bool Mind::IsOkayWithPlayer()  // 431
	{
		if (IsInLove() || IsHappy() || IsDevoted()) {
			return true;
		}
		if (mood_ == Mood::broken) {
			return true;
		}
		// DoM bug, fixed: DoM compared these 0..1 chances with 74.0, so the four tests could never be true; 0.74 is
		// the threshold it meant
		if (chance_broken_ > 0.74f || chance_inlove_ > 0.74f || chance_charmed_ > 0.74f || chance_happy_ > 0.74f) {
			return true;
		}
		return false;
	}

	bool Mind::IsFeelingJealous() { return RandomFloat() < chance_jealous_; }  // 493

	std::string Mind::GetMoodName() { return gen_GetMoodStatusByIndex(GetMoodIndex()); }              // 560
	std::string Mind::GetMoodNameThirdPerson() { return gen_GetMoodDescByIndex(GetMoodIndex()); }     // 564

	void Mind::ChooseDrunkIdle()  // 575: Wait(5 * MOD_Prudence), then actor_alias.Anim_DrunkReset (ActorDrinks.cpp)
	{
		if (drunk_level_ == 0 || !akRef) {
			return;
		}
		const auto id = akRef->GetFormID();
		Rest::After(5.0f * MOD_Prudence(), [id] {
			auto* a = RE::TESForm::LookupByID<RE::Actor>(id);
			auto* m = a ? Find(a) : nullptr;
			if (m && a->Is3DLoaded()) {  // A 8398 Anim_DrunkReset: the drunk walk while drunk (level 3+), else its end
				Drinks::DrunkIdle(a, m->GetDrunkLevel() >= 3);
			}
		});
	}

	// =============================================================================================== setup (586-1351)
	void Mind::AfterAssignProfile(const Personality::Profile& a_profile) { profile_ = &a_profile; }

	void Mind::AfterAssign(bool isSlave, bool newActor, bool playerOwned)  // 603
	{
		SetMindBusy();
		LogTrace(std::format("AfterAssign start actor isSlave={} newActor={} playerOwned={}", isSlave, newActor, playerOwned));
		ClearValues();
		set_is_player_actor(akRef == PlayerRef());
		set_is_slave(isSlave);  // DoM writes "is_slave = IsSlave": Papyrus names are case-insensitive, it is the parameter
		set_is_player_slave(playerOwned);
		if (is_player_slave()) {
			SetSlaveOwner(PlayerRef());
		}
		if (isSlave) {  // assign without running mood change code
			set_is_slaver(false);
			mood_ = newActor ? Mood::just_captured : Mood::afraid;
		} else {
			set_is_slaver(true);
			mood_ = Mood::fine;
		}
		arousal_factor_ = Sex::HandleArousalAfterAssign(akRef, actorSex);  // 640 (the SexLab Aroused faction, 0 without it)
		SetProperties(isSlave, playerOwned);
		SetPersonality(newActor);
		SetLoveInterest();
		actorLevel = GetActorLevel();
		// DOMPAH.ClearTrainingFactions: no Paradise Halls
		// memory_capture_time lives in the diary's memory store (the one store, DiaryState.h)
		if (auto* mem = Diary::detail::MemoryOf(ref, true); mem && mem->capture_time == 0.0f) {
			mem->capture_time = GetCurrentGameTime();
		}
		enslaved_time = GetCurrentGameTime();
		if (!isSlave) {
			ResetMood();
		} else if (newActor) {
			canChangeMood = true;
			set_mood(Mood::just_captured);
		} else {
			ResetMood();
		}
		SetRelationshipToPlayer();
		// RegisterModEvents: the mod events are handled natively
		SetMindReady();
		if (!isSlave) {
			SendDifficultyMessage();
		} else {
			core_NPCCheckForceGreet();
		}
		// ActorUtil.RemovePackageOverride(DOMFollowPlayerAndWait / DOMFamilyForceGreet): Captivity owns the packages
		profile_ = nullptr;
		LogTrace(std::format("AfterAssign done mood={}", MoodName(mood_)));
	}

	void Mind::SendDifficultyMessage()  // 685
	{
		if (core_bool("newActorMessageToggle")) {
			SendNotification(name + " is " + GetPersonalityType() + ", will be " + GetTrainingDifficulty() + " to train and will make " +
							 AddIndefiniteArticle(GetSlaverProficiency()) + " slaver");
		}
	}

	void Mind::SetObedientTimer(int timer_start)  // 691
	{
		const int new_timer_obedient = timer_start + static_cast<int>(MOD_Dutifulness() - MOD_Inquisitiveness());
		if (timer_obedient <= 0) {
			timer_obedient = new_timer_obedient;
		} else {
			timer_obedient = timer_obedient / 10;
			timer_obedient = new_timer_obedient + timer_obedient;
		}
	}

	void Mind::ApplyPredatorBonusAtCapture()  // 702
	{
		const float mod = 10.0f * core_GetPredatorModifier(nullptr);
		if (mod <= 0.0f) {
			return;
		}
		TrainSubmission(mod);
		TrainFear(mod);
		TrainResignation(mod);
	}

	void Mind::ResetMood()  // 712
	{
		ForceUpdate();
		canChangeMood = true;
		std::string the_mood = GetMoodByFaction();
		LogTrace(std::format("ResetMood Before canChangeMood={} mood={} mood faction={} index={}", canChangeMood, MoodName(mood_), the_mood, GetMoodIndex()));
		CheckMoodFactions();
		if (Same(the_mood, "just_captured") || the_mood.empty() || Same(the_mood, "neutral") || Same(the_mood, "empty_minded")) {
			ChooseMoodSpontaneous(1.0f);
		} else if (!Same(MoodName(mood_), the_mood)) {  // force reset
			set_mood(the_mood);
		}
		if (mood_ == Mood::just_captured) {
			set_mood(Mood::afraid);
		}
		if (GetMoodIndex() == 0 && mood_ != Mood::empty_minded) {
			LogTrace(std::format("ResetMood() forced change mood={} with wrong index={}", MoodName(mood_), GetMoodIndex()));
			const Mood again = mood_;
			mood_ = Mood::empty_minded;
			set_mood(again);
		}
		LogTrace(std::format("ResetMood After canChangeMood={} mood={} index={}", canChangeMood, MoodName(mood_), GetMoodIndex()));
	}

	namespace
	{
		void Pronouns(Mind& m)  // the pronoun table of SetGender / SetGenderByString (738-821)
		{
			const int s = m.actorSex;
			if (s == 0 || s == 2) {
				m.actorBeVerb = "is", m.actorPronoun = "he", m.actorObjective = "him", m.actorPossessive = "his";
			} else if (s == 1 || s == 3) {
				m.actorBeVerb = "is", m.actorPronoun = "she", m.actorObjective = "her", m.actorPossessive = "her";
			} else {
				m.actorBeVerb = "are", m.actorPronoun = "they", m.actorObjective = "them", m.actorPossessive = "their";
			}
		}
	}

	void Mind::SetGender()  // 738
	{
		actorType = core_GetActorType();
		actorSex = core_GetActorGender(actorType);
		Pronouns(*this);
		actorHaveVerb = (actorSex <= 3) ? "has" : "have";
	}

	void Mind::SetGenderByString(std::string str_gender)  // 782 (actorHaveVerb is not set there: kept)
	{
		if (str_gender.empty()) {
			return;
		}
		actorType = core_GetActorType();
		actorSex = core_GetActorGenderByString(str_gender, actorType);
		Pronouns(*this);
	}

	void Mind::SetProperties(bool isSlave, bool)  // 823
	{
		set_is_slave(isSlave);
		set_is_slaver(!isSlave);
		name = akRef ? akRef->GetDisplayFullName() : "";
		actorLevel = GetLevel();
		SetGender();
		setTitleByType(isSlave);
		if (isSlave && Rank("DOMActorFamilyHistory") == 5) {  // was freed by the player
			RemoveFaction("DOMActorFamilyHistory");
		}
	}

	void Mind::ClearValues()  // 848: the values of the scoped parts (arousal, drinking, kinks, memories keep their defaults)
	{
		name = akRef ? akRef->GetDisplayFullName() : "";
		LogTrace("ClearValues " + name);
		is_slave_ = true;
		is_slaver_ = false;
		is_freed_slave_ = false;
		actor_owner = 0;
		actor_owner_title.clear(), actor_owner_objective.clear(), actor_owner_possessive.clear(), actor_owner_pronoun.clear(), actor_owner_opronoun.clear();
		actor_owner_sex_ = -1;
		HEXACO_Traits.fill(0.0f), HEXACO_Facets.fill(0.0f), HEXACO_InverseFacets.fill(0.0f), HEXACO_Base.fill(0.0f);
		TRAINING_Stats.fill(0.0f), TRAINING_Virginity.fill(0), TRAINING_Counter.fill(0);
		canChangeMood = true;
		broken_time = 0.0f;
		enslaved_time = 0.0f;
		timer_obedient = 0;
		is_love_interest_ = false;
		mood_is_busy = false;
		on_update = false;
		on_update_gametime = false;
		arousal_factor_ = 0.0f, is_aroused_for_ = 0, is_enraptured_for_ = 0;
		block_orgasm = false, block_orgasm_player = false;
		drunk_level_ = 0, drunk_passedout = false, drugged_passedout = false;
		personality_index = -1;
		Sum_PRISM = 0.0f, Sum_HEXACO = 0.0f;
		training_status = 0;
		training_status_name = "freshly captured";
		slaver_status = 0;
		slaver_status_name = "rookie";
		bHasFought = false;
		was_fighting = false;
		was_allowed_toorgasm = true;
		was_fighting_for_player_ = true;
		was_silent = true;
		promiseTimer = 0.0f;
		promiseOath = "nothing";
		promise_kept_ = 0;
		next_punishment_reason_slot_.fill(0);
		end_punishment_on_next_tick = false;
		whipping_active = false;
		next_punishment_reason_nb = 0;
		whipping_by_trainer = false;
		whipping_reason = 0;
		whipping_reason_name = "no reason";
		current_punishment_reason = 0;
		current_punishment_reason_name = "no reason";
		last_punishment_reason = 0;
		last_toldoff_reason_ = 0;
		last_punishment_reason_name = "no reason";
		warn_punishment_reason_ = 0;
		warn_punishment_reason_name = "no reason";
		last_toldoff_reason_name = "no reason";
		abuse_type = "physical";
		force_crying_as_punishment_reason = false;
		timer_warned = 0;
		reason_warned = -1;
		next_praise_reason_slot_.fill(0);
		next_praise_reason_nb = 0;
		last_praise_reason = 0;
		last_praise_reason_name = "no reason";
		// __should_be_naked / __should_wear_armor / ... (957-964): Clothes owns those factions and sets a new slave's
		// defaults itself (Clothes Init); the other orders are read from their factions
		anger_factor = 0.0f;
		before_clear_is_busy = false;
	}

	void Mind::SetLoveInterest()  // 992 (the player branch is not used: no player-as-slave)
	{
		if (number_of_flatter() > 0) {
			set_is_love_interest(true);
			return;
		}
		if (player_GetPlayerSex() != actorSex && !core_bool("oppositeSexToggle")) {
			set_is_love_interest(false);
			return;
		}
		if (player_GetPlayerSex() == actorSex && !core_bool("sameSexToggle")) {
			set_is_love_interest(false);
			return;
		}
		set_is_love_interest(true);
	}

	void Mind::ReCheck()  // 1021 (no HEXACO / counter migration: new game only)
	{
		set_is_slaver(!is_slave());
		ResetModifiers();
		CheckMood();
		CheckFactions();
	}

	void Mind::CheckMood()  // 1038
	{
		if (mood_ == Mood::just_captured) {
			CheckMoodFactions();
		} else {
			ResetMood();
		}
	}

	void Mind::CheckFactions()  // 1046
	{
		// DOM_Generator.SetStatsTrainingFactions (6927)
		int rank0 = static_cast<int>(TRAINING_Stats[0]);
		rank0 = std::clamp(rank0, 0, 127);
		SetRank(core_GetTrainingFactionByIndex(0), rank0);
		const int m = static_cast<int>(Personality::Data::Get().trainingNames.size()) - 2;
		int       i = 1;
		while (i < 28 && i < m) {
			if (TRAINING_Stats[static_cast<std::size_t>(i)] > 0.0f) {
				const int r = static_cast<int>(TRAINING_Stats[static_cast<std::size_t>(i)]);
				if (r > 127) {
					SetRank(core_GetTrainingFactionByIndex(i), 127);
				} else if (r > 0) {
					SetRank(core_GetTrainingFactionByIndex(i), r);
				} else {
					RemoveFaction(core_GetTrainingFactionByIndex(i));
				}
			}
			++i;
		}
		if (i < 27) {
			core_SetFactionsTraumaInDays(TRAINING_Stats[static_cast<std::size_t>(i)]);
			core_SetFactionsEnslavedInDays(TRAINING_Stats[static_cast<std::size_t>(i + 1)]);
		}
		if (drunk_level() > 0) {
			SetRank("DOMDrunkLevel", drunk_level());
		} else {
			RemoveFaction("DOMDrunkLevel");
		}
		// DOM_Generator.SetVirginStatusFactions (7034)
		for (int v = 0; v < 5; ++v) {
			if (TRAINING_Virginity[static_cast<std::size_t>(v)] >= 0) {
				SetRank(core_GetVirginFactionByIndex(v), TRAINING_Virginity[static_cast<std::size_t>(v)]);
			}
		}
		// DOM_Generator.SetCounterTrainingFactions (7020)
		const int mc = static_cast<int>(Personality::Data::Get().counterNames.size());
		for (int c = 0; c < 35 && c < mc; ++c) {
			const int value = TRAINING_Counter[static_cast<std::size_t>(c)];
			if (value > 0) {
				SetRank(core_GetCounterFactionByIndex(c), std::min(value, 127));
			}
		}
		SetMoodFaction();
		SetBoolFaction("DOMIsLoveInterest", is_love_interest_);
		// DOMShouldBeRespectful / DOMShouldFightForPlayer / DOMIsRespectful / DOMShouldWalkOnFour: the factions are
		// the values here (the getters read them), writing them back is a no-op
		set_is_walking_on_four(should_walk_on_four());
		SetAllowGearFaction();
		CheckPotentialSlaverFaction();
	}

	// DOM_Generator.GetTrainingStatsFromFactions (6853): the float training stats, the dates and the counters from the
	// factions (SetPersonality at capture; ReadJSON after the actor's file was read into the factions)
	void Mind::LoadTrainingFromFactions()
	{
		const auto rankFloat = [&](RE::TESFaction* a_faction) {  // DOM_Util.GetFactionRankFloat 407
			if (!InFaction(a_faction)) {
				return 0.0f;
			}
			const float x = static_cast<float>(Rank(a_faction));
			return x < 0.0f ? 256.0f + x : x;
		};
		const int m = static_cast<int>(Personality::Data::Get().trainingNames.size()) - 2;
		for (int i = 6; i < 28 && i < m; ++i) {
			if (i < 18 || i > 25) {
				TRAINING_Stats[static_cast<std::size_t>(i)] = rankFloat(core_GetTrainingFactionByIndex(i));
			}
		}
		const auto date = [&](const char* a_d, const char* a_m, const char* a_y) {  // DOM_Util.GetFactionRankDate 393
			if (!InFaction(a_d)) {
				return 0.0f;
			}
			float x = static_cast<float>(Rank(a_d));
			// DoM bug, fixed: DoM added the months and the years as days; here they count as 30 and 360 days, the
			// same units SetDateInDaysToFactions writes them in
			if (InFaction(a_m)) {
				x += static_cast<float>(Rank(a_m)) * 30.0f;
			}
			if (InFaction(a_y)) {
				x += static_cast<float>(Rank(a_y)) * 360.0f;
			}
			return x;
		};
		set_timer_for_broken(date("DOMTraumaInDays", "DOMTraumaInMonths", "DOMTraumaInYears"));
		set_timer_for_enslaved(date("DOMEnslavedInDays", "DOMEnslavedInMonths", "DOMEnslavedInYears"));
		// DOMPAH.Get*FromFaction without Paradise Halls: the raw rank (house/work/combat as float)
		set_submission(static_cast<float>(Rank("DOMTrainSubmission")));
		set_fear_training(static_cast<float>(Rank("DOMTrainFear")));
		set_humiliation(static_cast<float>(Rank("DOMTrainHumiliation")));
		set_anger_training(static_cast<float>(Rank("DOMTrainAnger")));
		set_resignation(static_cast<float>(Rank("DOMTrainResignation")));
		set_respect_training(static_cast<float>(Rank("DOMTrainRespect")));
		set_pose_training(static_cast<float>(Rank("DOMTrainPose")));
		set_oral_training(static_cast<float>(Rank("DOMTrainOral")));
		set_vaginal_training(static_cast<float>(Rank("DOMTrainVaginal")));
		set_anal_training(static_cast<float>(Rank("DOMTrainAnal")));
		set_combat_training(rankFloat(Forms::Get<RE::TESFaction>("DOMTrainCombat")));
		set_house_training(rankFloat(Forms::Get<RE::TESFaction>("DOMTrainHouse")));
		set_work_training(rankFloat(Forms::Get<RE::TESFaction>("DOMTrainWorking")));
		const int mc = static_cast<int>(Personality::Data::Get().counterNames.size());
		for (int i = 0; i < 35 && i < mc; ++i) {
			auto* faction = core_GetCounterFactionByIndex(i);
			const int rank = InFaction(faction) ? Rank(faction) : 0;  // DOM_Util.GetFactionRankInt
			if (rank > TRAINING_Counter[static_cast<std::size_t>(i)]) {
				TRAINING_Counter[static_cast<std::size_t>(i)] = rank;
			}
		}
	}

	void Mind::SetPersonality(bool newActor)  // 1072
	{
		default_aggression = GetBaseActorValue(RE::ActorValue::kAggression);
		default_confidence = GetBaseActorValue(RE::ActorValue::kConfidence);
		default_assistance = GetBaseActorValue(RE::ActorValue::kAssistance);
		default_morality = GetBaseActorValue(RE::ActorValue::kMorality);
		if (const auto* person = Registry::Find(akRef); person && person->Is(Registry::kOriginals)) {
			// Deviation: Captivity::Bind already zeroed the AI values; the ones before the capture are its originals
			default_aggression = person->aggression;
			default_confidence = person->confidence;
			default_assistance = person->assistance;
			default_morality = person->morality;
		}
		// akRef.SetActorValue("aggression", 0.0) (1078): done by Captivity::Bind for a captive; a recruited slaver was never
		// bound - DoM zeroes it here and BeforeClear (1281-1290) gives the defaults back
		if (is_slaver() && !is_player_actor()) {
			SetActorValue(RE::ActorValue::kAggression, 0.0f);
		}

		// GetNPCTraits / ReadBaseTraits: Personality::OnCaptured generated or read them (its profile); without a profile
		// (a mind rebuilt later) the traits are read back from their factions
		std::vector<float> traits;
		std::vector<float> base;
		if (profile_ && profile_->valid) {
			traits.assign(profile_->traits.begin(), profile_->traits.end());
			base.assign(profile_->base.begin(), profile_->base.end());
		} else {
			const auto t = Personality::Ensure(akRef);
			traits.assign(t.begin(), t.end());
			base.assign(12, -1.0f);
		}
		SetDefaultTraits(traits);
		SetBaseTraits(base);
		CheckFacets();
		PrintPersonality();

		// GetTrainingStatsFromFactionsOrRead: done by Personality::OnCaptured; GetTrainingStatsFromFactions(self)
		// (DOM_Generator 6853): the mind takes its float stats from the factions
		LoadTrainingFromFactions();
		if (number_of_sex() < number_of_rape()) {
			set_number_of_sex(number_of_rape());
		}

		// life style orders of a slave (1101-1114): read from their factions by the getters; UnequipHandheld and
		// SetAllowGearFaction are done by Clothes when it first touches the captive
		if (is_slaver() && !is_player_actor()) {
			// 1121-1134: a slaver is respectful, walks upright, holds weapons, wears armour, is never naked, silent or
			// denied orgasm (the orders live in their factions here; should_fight_for_player keeps its faction)
			AddToFaction("DOMShouldBeRespectful");
			// __should_hold_weapons / __should_wear_armor = true: the getters read these factions here (the slaver's
			// release takes them off again, RestSlavers.cpp)
			AddToFaction("DOMShouldHoldWeapons");
			AddToFaction("DOMShouldWearArmor");
			RemoveFaction("DOMShouldWalkOnFour");  // __should_walk_on_four = false (the getter reads the faction)
			RemoveFaction("DOMShouldBeNaked");
			RemoveFaction("DOMShouldBeSilent");
			RemoveFaction("DOMShouldBeNoOrgasm");
		}
		set_is_walking_on_four(should_walk_on_four());

		if (number_of_sex() < number_of_rape()) {  // 1150 "backward compatibility", as written
			set_number_of_sex(number_of_rape());
		}

		// virgin status (DOM_Generator.GetVirginStatus): Personality wrote the factions
		std::vector<int> vstatus;
		if (profile_ && profile_->valid) {
			vstatus.assign(profile_->virginity.begin(), profile_->virginity.end());
		} else {
			for (int v = 0; v < 5; ++v) {
				vstatus.push_back(std::max(0, Rank(core_GetVirginFactionByIndex(v))));
			}
		}
		SetVirginStatus(vstatus);

		if (newActor) {
			IntegrateSexLabStats();
		}
		ResetSexLabStats();
		// CheckAndSetOutfit / EquipOutfit: Clothes owns the outfit
		SetPunishmentReasonsFromFactions();
		SetPraiseReasonsFromFactions();
		// SetKinks(0): Personality::OnCaptured filled the kink slots
		CheckMood();
		CheckFactions();
		Rest::ReadMemories(akRef);  // M 1180 DOMGenerator.SetMemories (RestPersona.cpp): the memories of her file
	}

	// 1184: DOM_Equip.SetAllowGearFaction (E 2582) - DOMShouldNotWearGear for a naked slave or a creature, else only when
	// the AllowSlavesGear setting is off (the same rule Clothes applies)
	void Mind::SetAllowGearFaction()
	{
		if (actorType != 0 || should_be_naked()) {
			SetBoolFaction("DOMShouldNotWearGear", true);
			return;
		}
		SetBoolFaction("DOMShouldNotWearGear", is_slave() && !Settings::Bool("AllowSlavesGear"));
	}

	void Mind::SetMindReady() { is_initializing = false; }  // 1194
	void Mind::SetMindBusy() { is_initializing = true; }    // 1200

	void Mind::ResetModifiers(bool)  // 1206
	{
		CheckFacets();
		ForceUpdate();
	}

	void Mind::ForceUpdate()  // 1211
	{
		registered_updates1 = 0x7fffffff;
		registered_updates2 = 0x7fffffff;
		UpdateRegistered();
		registered_updates1 = 0;
		registered_updates2 = 0;
	}

	void Mind::PrintPersonality()  // 1220: DOM_Generator.PrintHEXACOResults tables are not printed; one line instead
	{
		if (!core_bool("debugMode")) {
			return;
		}
		logger::info("mind: {}{} - traits H{:.0f} E{:.0f} X{:.0f} A{:.0f} C{:.0f} O{:.0f} / W{:.0f} T{:.0f} S{:.0f} Sb{:.0f} B{:.0f} Sm{:.0f}; sum of 6 main mods {:.1f} "
					 "(difficulty {}), sum of 6 skill mods {:.1f} (proficiency {})",
			title, name, HEXACO_Traits[0], HEXACO_Traits[1], HEXACO_Traits[2], HEXACO_Traits[3], HEXACO_Traits[4], HEXACO_Traits[5], HEXACO_Traits[6],
			HEXACO_Traits[7], HEXACO_Traits[8], HEXACO_Traits[9], HEXACO_Traits[10], HEXACO_Traits[11], MOD_SumAll() * 100.0f / 6.0f, GetTrainingDifficulty(),
			MOD_SkillAll() * 100.0f / 6.0f, GetSlaverProficiency());
	}

	void Mind::BeforeClear()  // 1234
	{
		if (!akRef) {
			return;
		}
		before_clear_is_busy = true;
		// should_fight_for_player = false, combat events, mod events: not ported here
		// WriteJSON on release / transfer: not ported
		MakeSober();
		Sex::HandleArousalBeforeClear(akRef);  // 1255
		if (is_freed_slave_) {
			SetRank("DOMHistoryFaction", 2);  // previous player's slave being freed
			SetRank("DOMActorFamilyHistory", 5);  // was freed by player
		} else if (is_slave()) {
			SetRank("DOMHistoryFaction", 1);  // previous player's slave
		} else if (is_slaver()) {
			const int rank = Rank("DOMHistoryFaction");
			SetRank("DOMHistoryFaction", rank > 0 && rank < 3 ? 3 : 4);
		}
		// DOMPAH.SetTrainingFactionsToPAH / SetHasBeenPlayerSlaveFaction: no Paradise Halls
		// the AI values of a captive are given back by Captivity::Release (the same originals, the same aggression cap);
		// a recruited slaver's here (1281-1290: the values SetPersonality read, aggression capped to 0 / 1)
		if (is_slaver() && !is_player_actor()) {
			SetActorValue(RE::ActorValue::kConfidence, default_confidence);
			SetActorValue(RE::ActorValue::kAssistance, default_assistance);
			SetActorValue(RE::ActorValue::kMorality, default_morality);
			SetActorValue(RE::ActorValue::kAggression, default_aggression >= 1.0f ? 1.0f : 0.0f);
		}
		ClearExpression();
		canChangeMood = false;
	}

	void Mind::SetDisplayName(std::string newName) { name = std::move(newName); }  // 1301
	std::string Mind::getName() { return name; }                                    // 1305

	void Mind::setTitle(std::string newTitle)  // 1309
	{
		if (!newTitle.empty()) {
			title = newTitle.back() == ' ' ? newTitle : newTitle + " ";
			return;
		}
		setTitleByType(is_slave());
	}

	void Mind::setTitleByType(bool isSlave)  // 1323
	{
		if (isSlave) {
			if (aa_is_trainer()) {
				title = actorSex == 0 ? "Henchman " : actorSex == 1 ? "Henchwench " : "Henchperson ";
			} else {
				title.clear();
			}
		} else if (actorSex == 0 || actorSex == 2) {
			title = "Master ";
		} else if (actorSex == 1 || actorSex == 3) {
			title = "Mistress ";
		} else if ((actorSex % 2) == 0) {
			title = "Mixter ";
		} else {
			title = "Mixtress ";
		}
	}

	std::string Mind::getTitle() { return title; }  // 1347

	// =============================================================================================== set and check moods
	void Mind::SetMoodJustCaptured()  // 1353
	{
		canChangeMood = true;
		set_mood(Mood::just_captured);
	}

	void Mind::SetMoodReleased(bool is_freed)  // 1358
	{
		set_is_freed_slave(is_freed);
		UpdateRegistered();
		canChangeMood = true;
		ChooseMoodSpontaneous(1.0f);
		SetRelationshipToPlayer();  // just to make sure rank is updated
		SetRelationshipReleased();
	}

	void Mind::SetRelationshipReleased()  // 1368
	{
		const int rank = GetRelationshipRankPlayer();
		if (IsInLove() && rank <= 4) {
			SetRelationshipRankPlayer(4);
		} else if ((IsHappy() || IsDevoted()) && rank <= 3) {
			SetRelationshipRankPlayer(3);
		} else if (IsOkayWithPlayer() && rank <= 2) {
			SetRelationshipRankPlayer(2);
		} else if (IsBrokenToObey() && rank <= 1) {
			SetRelationshipRankPlayer(1);
		} else {
			SetRelationshipRankPlayer(0);
		}
	}

	void Mind::CheckMoodFactions()  // 1383
	{
		const auto drop = [&](const char* a_faction, std::initializer_list<Mood> a_keep) {
			if (InFaction(a_faction) && std::ranges::find(a_keep, mood_) == a_keep.end()) {
				Registry::Remove(akRef, a_faction);
			}
		};
		drop("DOMMoodJustCaptured", { Mood::just_captured });
		drop("DOMMoodAngry", { Mood::angry, Mood::defiant, Mood::jealous });
		drop("DOMMoodAfraid", { Mood::afraid, Mood::terrified, Mood::scared });
		drop("DOMMoodAshamed", { Mood::ashamed, Mood::proud, Mood::insecure });
		drop("DOMMoodSad", { Mood::sad, Mood::crushed, Mood::depressed });
		drop("DOMMoodShock", { Mood::shock });
		drop("DOMMoodBroken", { Mood::broken });
		drop("DOMMoodLoyal", { Mood::loyal });
		drop("DOMMoodInlove", { Mood::inlove, Mood::depressed, Mood::jealous, Mood::insecure, Mood::charmed });
		drop("DOMMoodHappy", { Mood::happy, Mood::fine, Mood::charmed });
		drop("DOMMoodNeutral", { Mood::neutral });

		switch (mood_) {  // 1440-1493. DoM bug, fixed: charmed was missing here (SetMoodFaction has it), so a charmed
						  // slave lost both mood factions on every check
		case Mood::just_captured:
			SetRank("DOMMoodJustCaptured", 1);
			break;
		case Mood::angry:
			SetRank("DOMMoodAngry", 1);
			break;
		case Mood::defiant:
			SetRank("DOMMoodAngry", 2);
			break;
		case Mood::jealous:
			SetRank("DOMMoodAngry", 3);
			SetRank("DOMMoodInlove", 3);
			break;
		case Mood::afraid:
			SetRank("DOMMoodAfraid", 1);
			break;
		case Mood::terrified:
			SetRank("DOMMoodAfraid", 2);
			break;
		case Mood::scared:
			SetRank("DOMMoodAfraid", 3);
			break;
		case Mood::ashamed:
			SetRank("DOMMoodAshamed", 1);
			break;
		case Mood::proud:
			SetRank("DOMMoodAshamed", 2);
			break;
		case Mood::insecure:
			SetRank("DOMMoodAshamed", 3);
			SetRank("DOMMoodInlove", 4);
			break;
		case Mood::sad:
			SetRank("DOMMoodSad", 1);
			break;
		case Mood::crushed:
			SetRank("DOMMoodSad", 2);
			break;
		case Mood::depressed:
			SetRank("DOMMoodSad", 3);
			SetRank("DOMMoodInlove", 2);
			break;
		case Mood::shock:
			SetRank("DOMMoodShock", 1);
			break;
		case Mood::broken:
			SetRank("DOMMoodBroken", 1);
			break;
		case Mood::loyal:
			SetRank("DOMMoodLoyal", 1);
			break;
		case Mood::inlove:
			SetRank("DOMMoodInlove", 1);
			break;
		case Mood::fine:
			SetRank("DOMMoodHappy", 1);
			break;
		case Mood::happy:
			SetRank("DOMMoodHappy", 2);
			break;
		case Mood::charmed:
			SetRank("DOMMoodHappy", 3);
			SetRank("DOMMoodInlove", 0);
			break;
		case Mood::neutral:
			SetRank("DOMMoodNeutral", 1);
			break;
		default:
			break;
		}
	}

	void Mind::SetMoodFaction()  // 1495
	{
		switch (mood_) {
		case Mood::charmed:
			SetRank("DOMMoodHappy", 3);
			SetRank("DOMMoodInlove", 0);
			break;
		default:
			// the same ranks as CheckMoodFactions' second half, without removing the others
			{
				const Mood keep = mood_;
				switch (keep) {
				case Mood::just_captured:
					SetRank("DOMMoodJustCaptured", 1);
					break;
				case Mood::angry:
					SetRank("DOMMoodAngry", 1);
					break;
				case Mood::defiant:
					SetRank("DOMMoodAngry", 2);
					break;
				case Mood::jealous:
					SetRank("DOMMoodAngry", 3);
					SetRank("DOMMoodInlove", 3);
					break;
				case Mood::afraid:
					SetRank("DOMMoodAfraid", 1);
					break;
				case Mood::terrified:
					SetRank("DOMMoodAfraid", 2);
					break;
				case Mood::scared:
					SetRank("DOMMoodAfraid", 3);
					break;
				case Mood::ashamed:
					SetRank("DOMMoodAshamed", 1);
					break;
				case Mood::proud:
					SetRank("DOMMoodAshamed", 2);
					break;
				case Mood::insecure:
					SetRank("DOMMoodAshamed", 3);
					SetRank("DOMMoodInlove", 4);
					break;
				case Mood::sad:
					SetRank("DOMMoodSad", 1);
					break;
				case Mood::crushed:
					SetRank("DOMMoodSad", 2);
					break;
				case Mood::depressed:
					SetRank("DOMMoodSad", 3);
					SetRank("DOMMoodInlove", 2);
					break;
				case Mood::shock:
					SetRank("DOMMoodShock", 1);
					break;
				case Mood::broken:
					SetRank("DOMMoodBroken", 1);
					break;
				case Mood::loyal:
					SetRank("DOMMoodLoyal", 1);
					break;
				case Mood::inlove:
					SetRank("DOMMoodInlove", 1);
					break;
				case Mood::fine:
					SetRank("DOMMoodHappy", 1);
					break;
				case Mood::happy:
					SetRank("DOMMoodHappy", 2);
					break;
				case Mood::neutral:
					SetRank("DOMMoodNeutral", 1);
					break;
				default:
					break;
				}
			}
			break;
		}
	}

	std::string Mind::GetMoodByFaction()  // 1545
	{
		if (InFaction("DOMMoodJustCaptured")) {
			return "just_captured";
		} else if (InFaction("DOMMoodAngry")) {
			const int rank = Rank("DOMMoodAngry");
			return rank == 1 ? "angry" : rank == 2 ? "defiant" : "jealous";
		} else if (InFaction("DOMMoodAfraid")) {
			const int rank = Rank("DOMMoodAfraid");
			if (rank == 1) {
				return "afraid";
			} else if (rank == 2) {
				return "terrified";
			} else if (rank == 3) {
				return "scared";
			}
		} else if (InFaction("DOMMoodAshamed")) {
			const int rank = Rank("DOMMoodAshamed");
			return rank == 1 ? "ashamed" : rank == 2 ? "proud" : "insecure";
		} else if (InFaction("DOMMoodSad")) {
			const int rank = Rank("DOMMoodSad");
			return rank == 1 ? "sad" : rank == 2 ? "crushed" : "depressed";
		} else if (InFaction("DOMMoodShock")) {
			return "shock";
		} else if (InFaction("DOMMoodBroken")) {
			return "broken";
		} else if (InFaction("DOMMoodLoyal")) {
			return "loyal";
		} else if (InFaction("DOMMoodHappy")) {
			const int rank = Rank("DOMMoodHappy");
			return rank == 1 ? "fine" : rank == 2 ? "happy" : "charmed";
		} else if (InFaction("DOMMoodInlove")) {
			return "inlove";
		} else if (InFaction("DOMMoodNeutral")) {
			return "neutral";
		}
		return "";
	}

	// =============================================================================================== events (9248-9349)
	void Mind::OnUpdate()  // 9251
	{
		if (before_clear_is_busy || is_initializing) {
			return;
		}
		if (!akRef) {
			return;
		}
		if (on_update || mood_is_busy) {
			return;
		}
		on_update = true;
		UpdateRegistered();
		HandleShouldHaveFought();
		HandlePunishmentOnUpdate();
		HandleAlcoholOnUpdate();
		HandlePromiseOnUpdate();
		HandleArousalOnUpdate();
		HandleWalkingOnUpdate();
		aa_HandleWeatherOnUpdate();  // DOM_Actor.OnUpdate on the same alias (A 3925)
		HandleMindTimers();
		OnMoodUpdate();  // choose idle
		on_update = false;
	}

	void Mind::OnUpdateGameTime()  // 9280
	{
		if (before_clear_is_busy || is_initializing) {
			return;
		}
		if (!akRef) {
			return;
		}
		if (on_update_gametime || mood_is_busy) {
			return;
		}
		on_update_gametime = true;
		if (is_slave()) {
			const float current_time = GetCurrentGameTime();
			const float elapsed_time = current_time - enslaved_time;
			enslaved_time = current_time;
			set_timer_for_enslaved(timer_for_enslaved() + elapsed_time);
		}
		OnMoodUpdateGameTime();  // update mood and decisions
		on_update_gametime = false;
	}

	// =============================================================================================== counters and flags
	void Mind::set_is_freed_slave(bool value)  // 9356
	{
		is_freed_slave_ = value;
		RegisterForUpdateChanceAngry();
		RegisterForUpdateChanceDefiant();
		RegisterForUpdateChanceSad();
		RegisterForUpdateChanceBroken();
		RegisterForUpdateChanceHappy();
		RegisterForUpdateChanceCharmed();
		RegisterForUpdateChanceLoyal();
		RegisterForUpdateChanceInlove();
		UpdateRegistered();
	}

	void Mind::SetSlaveOwnerTitle(std::string owner_title) { actor_owner_title = std::move(owner_title); }  // 9397

	void Mind::SetSlaveOwner(RE::Actor* akOwner)  // 9401
	{
		actor_owner = akOwner ? akOwner->GetFormID() : 0;
		if (akOwner && akOwner == PlayerRef() && !is_player_actor()) {
			actor_owner_title = player_GetPlayerTitle();
			actor_owner_objective = "you";
			actor_owner_possessive = "your";
			actor_owner_pronoun = "you";
			actor_owner_opronoun = "you";
			set_actor_owner_sex(player_GetPlayerSex());
		} else if (akOwner && akOwner == akRef) {
			set_is_slave(false);
			actor_owner_title.clear(), actor_owner_objective.clear(), actor_owner_possessive.clear(), actor_owner_pronoun.clear(), actor_owner_opronoun.clear();
			set_actor_owner_sex(-1);
		} else if (is_slave()) {
			if (akOwner) {
				const auto* base = akOwner->GetActorBase();
				const std::string who = akOwner->GetDisplayFullName();
				if (!base || base->GetSex() != RE::SEX::kFemale) {
					actor_owner_title = "Master", actor_owner_objective = "Master", actor_owner_possessive = "Master's", actor_owner_pronoun = "Master " + who,
					actor_owner_opronoun = "him";
					set_actor_owner_sex(0);
				} else {
					actor_owner_title = "Mistress", actor_owner_objective = "Mistress", actor_owner_possessive = "Mistress's",
					actor_owner_pronoun = "Mistress " + who, actor_owner_opronoun = "her";
					set_actor_owner_sex(1);
				}
			} else {
				actor_owner_title = "For sell", actor_owner_objective = "them", actor_owner_possessive = "their", actor_owner_pronoun = "they",
				actor_owner_opronoun = "them";
				set_actor_owner_sex(-1);
			}
		} else {
			actor_owner_title.clear(), actor_owner_objective.clear(), actor_owner_possessive.clear(), actor_owner_pronoun.clear(), actor_owner_opronoun.clear();
			set_actor_owner_sex(-1);
		}
		set_is_player_slave(akOwner != nullptr && akOwner == PlayerRef());
	}

	void Mind::set_actor_owner_sex(int value)  // 9465
	{
		actor_owner_sex_ = value;
		SetRank("DOMActorOwnerGender", value);
	}

	void Mind::set_is_love_interest(bool value)  // 9485
	{
		is_love_interest_ = value;
		SetBoolFaction("DOMIsLoveInterest", is_love_interest_);
		RegisterForUpdateChanceInlove();
	}

	bool Mind::IsNotRespectful(float mod)  // 9493
	{
		set_was_respectful(true);
		if (!is_slave()) {
			return false;  // non slaves will be respectful by default for now
		}
		if (RandomFloat() < chance_respectful_ * mod) {
			return false;
		}
		if (RandomFloat() * 100.0f < respect_training()) {
			return false;
		}
		if (should_be_respectful()) {
			if (WasWarned(13)) {
				if (RandomFloat() < chance_respectful_ * mod) {  // "being disrespectful"
					SendNotificationAbuse(name + " hesitates, but cools down remembering " + GetOwnerPossessive() + " warning");
					return false;
				}
			} else if (WasPunishedFor(13)) {
				if (RandomFloat() < chance_respectful_ * mod) {
					SendNotificationAbuse(name + " hesitates, but cools down remembering the punishment");
					return false;
				}
			}
			set_was_respectful(false);
			SetNextPunishmentReasonSilent(13);  // "being disrespectful"
			aa_Anim_AggressiveGesture();
		}
		return true;
	}

	bool Mind::IsNotRespectfullyWriting(float mod)  // 9532
	{
		if (!is_slave()) {
			return false;
		}
		if (RandomFloat() < chance_respectful_ * mod) {
			return false;
		}
		if (RandomFloat() * 100.0f < respect_training()) {
			return false;
		}
		if (should_be_respectful()) {
			if (WasWarned(13)) {
				if (RandomFloat() < chance_respectful_ * mod) {
					SendNotificationAbuse(name + " mumbles something but keeps " + actorPossessive + " writings respectful");
					return false;
				}
			} else if (WasPunishedFor(13)) {
				if (RandomFloat() < chance_respectful_ * mod) {
					SendNotificationAbuse(name + " mumbles but cools down remembering the punishment");
					return false;
				}
			}
			SetNextPunishmentReasonSilent(13);  // "being disrespectful"
			aa_Anim_AggressiveGesture();
		}
		return true;
	}

	bool Mind::IsWalkingOnFour(float mod)  // 9570
	{
		if (!is_slave()) {
			return true;
		}
		if (IsObedient()) {
			SetObedientTimer(10);
			return true;
		}
		const float x = humiliation() + submission();
		if (RandomFloat() * 200.0f < x * mod) {
			SetObedientTimer(10);
			return true;
		}
		if (RandomFloat() * 10.0f < (MOD_Discipline() + MOD_Naivety())) {
			SetObedientTimer(10);
			return true;
		}
		if (WasWarned(32)) {
			if (RandomFloat() < chance_respectful_ * mod) {
				SendNotificationAbuse(name + " wants to stand up, but stays down remembering " + GetOwnerPossessive() + " warning");
				return true;
			}
		} else if (WillObeyBecauseAbuse(32, 1.2f)) {
			if (RandomFloat() < chance_respectful_ * mod) {
				SendNotificationAbuse(name + " wants to stand up, but stays down remembering the punishment");
				SetObedientTimer(10);
				return true;
			}
		}
		SendNotificationAbuse(name + " doesn't feel like walking on four");
		SetNextPunishmentReasonSilent(32);  // "not walking on four"
		LogTrace("IsWalkingOnFour Anim_IdleReset");
		aa_Anim_IdleReset();
		return false;
	}

	void Mind::HandleWalkingOnUpdate()  // 9613
	{
		if (!should_walk_on_four()) {
			return;
		}
		if (!is_walking_on_four()) {
			return;
		}
		set_is_walking_on_four(IsWalkingOnFour(2.0f));
	}

	// =============================================================================================== orders (16894-17393)
	void Mind::HandleMindTimers()  // 16896
	{
		if (timer_obedient > 0) {
			timer_obedient -= 1;
		}
		if (timer_warned > 0) {
			timer_warned -= 1;
			if (timer_warned == 0) {
				reason_warned = -1;
			}
		}
	}

	bool Mind::WillObey(int reason, int ifacet, int itraining, float strength, bool do_msg, bool choose_not)  // 16909
	{
		if (IsObedient()) {
			SetObedientTimer(10);
			if (IsDevoted()) {
				if (do_msg) {
					SendNotificationOrderMaster(name + " worshipfully listens to ", "");
				}
				return true;
			}
			if (IsBrokenToObey()) {
				if (do_msg) {
					SendNotificationOrderMaster(name + " respectfully listens to ", "");
				}
				return true;
			}
			if (IsScaredToObey()) {
				if (do_msg) {
					SendNotificationOrder(title + name + " is too afraid to say no");
				}
				return true;
			}
			if (is_slave()) {
				if (do_msg) {
					SendNotificationOrder(name + " obeys like a good slave");
				}
			} else if (do_msg) {
				SendNotificationOrder(name + " wouldn't want to discuss " + player_GetPlayerPossessive() + " orders and obeys");
			}
			return true;
		}

		float facet;
		if (ifacet > 0) {  // reaction chance uses inverse facet, because opposite of obeying
			const int idx = ifacet - 1;
			facet = idx >= 0 && idx < 45 ? HEXACO_InverseFacets[static_cast<std::size_t>(idx)] : 0.0f;
		} else {
			// DoM bug, fixed: ifacet is "facet index + 1" with a sign (16910), so the index is -ifacet - 1; DoM wrote
			// -ifacet + 1 and read two facets further (WillObey(2,-15,..) read facet 16, not 14)
			const int idx = -ifacet - 1;
			facet = idx >= 0 && idx < 45 ? HEXACO_Facets[static_cast<std::size_t>(idx)] : 0.0f;
		}
		const float training = itraining >= 0 && itraining < 28 ? TRAINING_Stats[static_cast<std::size_t>(itraining)] / 100.0f : 0.0f;
		const float chance = gen_GetReactionChance(facet, training, strength);
		float       x;
		if (core_bool("randomReactionToggle")) {
			x = RandomFloat();
		} else {
			x = core_num("abuseReactionThreshold");
		}
		if (x > chance) {  // doesn't react
			const float moodChance = chance * MoodReactionFactor();
			// Normally actor would obey, but maybe they are not in the mood
			const float y = RandomFloat();
			if (y < moodChance) {
				SetNextPunishmentReasonForceMessage(reason, "is not in the mood");
				return false;
			}
			SetObedientTimer(10);
			if (is_slave()) {
				if (do_msg) {
					SendNotificationOrder(name + " obeys like a well trained slave");
				}
			} else if (do_msg) {
				SendNotificationOrder(name + " obeys like a perfect slaver");
			}
			return true;
		}

		if (!choose_not) {
			SendNotificationOrder(name + " reluctantly accepts");
			return true;
		}

		if (WillObeyBecausePunished(reason, 0.5f)) {
			if (do_msg) {
				SendNotificationOrder(name + " remembers the punishment and obeys");
			}
			SetObedientTimer(10);
			return true;
		}

		const int was_warned = WillObeyBecauseWarned(reason, 0.5f);
		if (was_warned > 0) {
			if (do_msg) {
				SendNotificationOrder(name + " remembers " + GetOwnerPossessive() + " warning and gets in position");
			}
			SetObedientTimer(10);
			return true;
		}

		if (was_warned == 0) {
			SetNextPunishmentReasonForceMessage(reason, "won't submit to " + GetOwnerObjective() + " in spite of " + GetOwnerPossessive() + " warning");
			return false;
		}

		SetNextPunishmentReasonForceMessage(reason, "won't submit to " + GetOwnerObjective());
		return false;
	}

	std::string Mind::GetTrainingStatusName()  // 17024
	{
		if (!is_slave()) {
			return GetSlaverStatusName();
		}
		if (!training_status_name.empty() && training_status_name != "freshly captured") {
			return training_status_name;
		}
		return gen_GetTrainingStatusNameByIndex(training_status);
	}

	std::string Mind::GetSlaverStatusName()  // 17034
	{
		if (!slaver_status_name.empty() && slaver_status_name != "rookie") {
			return slaver_status_name;
		}
		return gen_GetSlaverStatusNameByIndex(slaver_status);
	}

	void Mind::UpdateTrainingStatus()  // 17043
	{
		const int status = GetTrainingStatusIndex();
		if (status == training_status) {
			return;
		}
		training_status = status;
		training_status_name = gen_GetTrainingStatusNameByIndex(training_status);
		SendNotificationAction(name + " " + actorBeVerb + " " + training_status_name);
		aa_SetTatsGlowColor();
		Diary::NotifyTrainingStatusUpdate(akRef, training_status);  // DOM04.NotifyTrainingStatusUpdate (17056); SendExternalEventSSI dropped
		logger::info("mind: {} {:08X} training status {} '{}'", name, ref, training_status, training_status_name);
	}

	void Mind::UpdateSlaverStatus()  // 17064
	{
		const int status = GetSlaverStatusIndex();
		if (status == slaver_status) {
			return;
		}
		slaver_status = status;
		slaver_status_name = gen_GetSlaverStatusNameByIndex(slaver_status);
		aa_SetTatsGlowColor();
	}

	int Mind::GetTrainingStatusIndex()  // 17078
	{
		const float xtot = total_training_;
		if (xtot >= 100.0f || IsDevoted()) {
			const float xtot2 = total_love_feelings_ + total_loyal_feelings_;
			if (IsInLove() && xtot < 100.0f) {
				return 22;  // bewitched
			}
			if (xtot2 >= 200.0f) {
				return 27;
			}
			if (xtot2 < 20.0f) {
				return 20;
			}
			float ymax = love_admiration();
			ymax = std::max({ ymax, love_desire(), love_fascination(), loyal_absolution(), loyal_devotion(), loyal_worship() });
			if (love_desire() >= ymax) {
				return 21;
			}
			if (love_fascination() >= ymax) {
				return 22;
			}
			if (love_admiration() >= ymax) {
				return 23;
			}
			if (loyal_worship() >= ymax) {
				return 24;
			}
			if (loyal_absolution() >= ymax) {
				return 25;
			}
			if (loyal_devotion() >= ymax) {
				return 26;
			}
			return 20;  // mesmerized
		}
		if (xtot < 10.0f) {
			if (GetMoodIndex() == 9) {  // Broken
				return 7;               // dominated
			}
			return 0;
		}
		const std::array<float, 17> x{ GetDegradedEffect(), GetAbusedEffect(), GetObjectifiedEffect(), GetTamedEffect(), GetForcedEffect(), GetdominatedEffect(),
			GetSubjugatedEffect(), GetTerrorizedEffect(), GetEnslavedEffect(), GetSubduedEffect(), GetDebasedEffect(), GetDemeanedEffect(), GetDisgracedEffect(),
			GetShamedEffect(), GetSubmittedEffect(), GetHumiliatedEffect(), GetResignatedEffect() };
		const float xmax = *std::ranges::max_element(x);
		if (xmax < 50.0f) {
			if (GetMoodIndex() == 9) {
				return 7;
			}
			return 1;
		}
		for (std::size_t i = 0; i < x.size(); ++i) {  // degraded 2 .. resignated 18, the first that reaches the maximum
			if (x[i] >= xmax) {
				return static_cast<int>(i) + 2;
			}
		}
		if (GetMoodIndex() == 9) {
			return 7;
		}
		return 19;
	}

	int Mind::GetSlaverStatusIndex()  // 17270
	{
		const float e = skill_enforcer(), p = skill_persuader(), d = skill_depraver(), pr = skill_predator(), s = skill_slaver(), de = skill_deceiver();
		float total = e + p + d + pr + s + de;
		total = total / 6.0f;
		if (total <= 0.0f) {
			return 0;
		}
		if (total <= 10.0f) {
			return 1;
		}
		int rank;
		if (e > p && e > d && e > pr && e > s && e > de) {
			rank = 1;
		} else if (p > d && p > pr && p > s && p > de) {
			rank = 2;
		} else if (d > pr && d > s && d > de) {
			rank = 3;
		} else if (pr > s && pr > de) {
			rank = 4;
		} else if (de > s) {
			rank = 6;
		} else {
			rank = 5;
		}
		if (total < 20.0f) {
			if (rank > 2) {
				return 2;
			}
		} else if (total < 30.0f) {
			if (rank > 3) {
				return 3;
			}
		} else if (total < 50.0f) {
			if (rank > 4) {
				return 4;
			}
		} else if (total < 60.0f) {
			if (rank < 4) {
				return 4;
			}
		} else if (total < 70.0f) {
			if (rank < 5) {
				return 5;
			}
		} else if (total < 80.0f) {
			return 6;
		} else if (total >= 100.0f) {
			return 9;
		} else if (total >= 90.0f) {
			return 8;
		} else if (total >= 80.0f) {
			return 7;
		}
		return rank;
	}

	float Mind::GetSubmittedEffect() { return submission() + MOD_Orgasm() * 20.0f; }                                         // 17325
	float Mind::GetHumiliatedEffect() { return humiliation() + MOD_Orgasm() * 20.0f; }                                       // 17329
	float Mind::GetResignatedEffect() { return resignation() + MOD_Addict() * 20.0f; }                                       // 17333
	float Mind::GetShamedEffect() { return (humiliation() + submission()) / 2.0f + MOD_Orgasm() * 20.0f; }                   // 17337
	float Mind::GetDegradedEffect() { return humiliation() + submission(); }                                                 // 17341
	float Mind::GetAbusedEffect() { return (submission() + humiliation()) / 2.0f + anger_training(); }                       // 17345
	float Mind::GetObjectifiedEffect() { return (humiliation() + resignation()) / 2.0f + anger_training(); }                 // 17349
	float Mind::GetTamedEffect() { return (resignation() + submission()) / 2.0f + anger_training(); }                        // 17353
	float Mind::GetForcedEffect() { return submission() + fear_training(); }                                                 // 17357
	float Mind::GetdominatedEffect() { return submission() + anger_training(); }                                             // 17361
	float Mind::GetSubjugatedEffect() { return submission() + respect_training(); }                                          // 17365
	float Mind::GetTerrorizedEffect() { return resignation() + fear_training(); }                                            // 17369
	float Mind::GetEnslavedEffect() { return resignation() + anger_training(); }                                             // 17373
	float Mind::GetSubduedEffect() { return resignation() + respect_training(); }                                            // 17377
	float Mind::GetDebasedEffect() { return humiliation() + fear_training(); }                                               // 17381
	float Mind::GetDemeanedEffect() { return humiliation() + anger_training(); }                                             // 17385
	float Mind::GetDisgracedEffect() { return humiliation() + respect_training(); }                                          // 17389

	// =============================================================================================== is feeling (19853)
	bool Mind::StartGuilt()  // 19855
	{
		bool broken = false;
		if (IsAngry()) {
			return false;
		}
		if (IsBrainwashed()) {
			broken = true;
		} else if (RandomFloat() < MOD_SumAll() || RandomFloat() < MOD_Gentleness()) {
			broken = true;
		}
		if (!broken) {
			MakeAngryFor(5.0f);
			return false;
		}
		ChooseMoodSpontaneousOnTick(0.1f);
		set_ticks_since_last_punished(0);
		time_last_abused = GetCurrentGameTime();
		time_last_resilience = time_last_abused;
		return true;
	}

	bool Mind::IsComforted()  // 19878
	{
		bool broken = false;
		if (IsBrainwashed()) {
			broken = true;
		} else if (RandomFloat() < MOD_SumAll() || RandomFloat() < MOD_Prudence()) {
			broken = true;
		}
		if (!broken) {
			SendNotificationOrder(name + " does not want to listen to " + GetOwnerObjective());
			MakeAngryFor(5.0f);
			return false;
		}
		if (Same(promiseOath, "to be gentle") && IsInLove()) {
			set_promise_kept(1);
		}
		if (IsShocked()) {  // try to make him/her feel better
			if (RecoverFromShockByComfort()) {
				set_number_of_comfort(number_of_comfort() + 1);
			}
		} else if (IsCrying()) {
			if (RecoverFromSadByComfort()) {
				set_number_of_comfort(number_of_comfort() + 1);
			}
		} else {
			ChooseMoodSpontaneousOnTick(0.1f);
		}
		IncreaseArousal(5.0f, MOD_Ease());
		set_ticks_since_last_punished(ticks_since_last_punished() + 10);  // forget about last punishments
		return true;
	}

	bool Mind::IsAVirgin(RE::Actor* akAbuser)  // 19913
	{
		int abuserSex;
		if (!akAbuser || akAbuser == PlayerRef()) {
			abuserSex = player_GetPlayerSex();
		} else if (auto* other = Registry::IsCaptive(akAbuser) ? akAbuser : nullptr) {
			auto* self = akRef;
			auto* om = Find(other);
			abuserSex = om ? om->actorSex : 0;
			Find(self);
		} else {
			const auto* base = akAbuser->GetActorBase();
			abuserSex = base && base->GetSex() == RE::SEX::kFemale ? 1 : 0;
		}
		if ((actorSex % 2) == (abuserSex % 2)) {
			return virgin_status_same() == 0;
		}
		return virgin_status_vaginal() == 0;
	}

	// =============================================================================================== talking (21779)
	bool Mind::WillNotTalk()  // 21781
	{
		if (should_be_silent() && was_silent) {
			if (RandomFloat() * 100.0f < submission() || RandomFloat() < MOD_Humility()) {
				AddNextPraiseReason(5);  // "being a silent pet"
				return true;
			}
			SetNextPunishmentReasonSilent(5);  // "talking"
			was_silent = false;
		}
		return false;
	}

	bool Mind::WillTalkAboutFeelingsOrEmotions()  // 21794
	{
		if (RandomFloat() * 100.0f < HEXACO_eXtraversion() * getFeelingMultiplier()) {
			return true;
		}
		if (RandomFloat() * 100.0f < HEXACO_Emotionality() * getEmotionMultiplier()) {
			return true;
		}
		return false;
	}

	bool Mind::WillTalkSpontaneously()  // 21806
	{
		if (sexlab_IsAnimating()) {
			return true;  // sex makes talking easier
		}
		if (RandomFloat() * 100.0f > HEXACO_eXtraversion()) {
			return false;  // Shy people will speak less
		}
		if (RandomFloat() * 100.0f < HEXACO_Emotionality()) {
			return false;  // Calm people will speak less
		}
		return true;
	}

	bool Mind::WillTalkForFriend()  // 21820
	{
		if (RandomFloat() * 100.0f > HEXACO_eXtraversion()) {
			return false;
		}
		if (RandomFloat() * 100.0f > HEXACO_Agreeableness()) {
			return false;
		}
		return true;
	}

	bool Mind::WillTalkForWeather()  // 21831
	{
		if (RandomFloat() * 100.0f > HEXACO_eXtraversion()) {
			return false;
		}
		if (RandomFloat() * 100.0f < PRISM_Toughness()) {
			return false;
		}
		return true;
	}

	bool Mind::WillTalkForRival()  // 21845
	{
		if (RandomFloat() * 100.0f > HEXACO_eXtraversion()) {
			return false;
		}
		if (RandomFloat() * 100.0f < HEXACO_Agreeableness()) {
			return false;
		}
		return true;
	}

	bool Mind::WillTalkUnderPain()  // 21856
	{
		if (RandomFloat() * 100.0f > HEXACO_Agreeableness()) {
			return false;
		}
		if (RandomFloat() * 100.0f < PRISM_Wilfulness()) {
			return false;
		}
		return true;
	}

	int Mind::GetPainTopicSubject()  // 21867
	{
		const float x = PRISM_Toughness();
		int         i;
		if (x > 92.0f) {
			i = RandomInt(0, 2);
			return i > 1 ? 0 : i;
		}
		if (x > 84.0f) {
			i = RandomInt(0, 4);
			if (i > 3) {
				return 0;
			}
			if (i > 2) {
				return 1;
			}
			return i;
		}
		if (x > 66.0f) {
			i = RandomInt(0, 3);
			return i > 2 ? 1 : i;
		}
		// DoM bug, fixed: DoM tested x < 34 before x < 16 and x < 8, so the two tougher-to-reach bands never ran;
		// here the narrowest band is tested first
		if (x < 8.0f) {
			return RandomInt(3, 4);
		}
		if (x < 16.0f) {
			i = RandomInt(0, 4);
			if (i < 1) {
				return 4;
			}
			return i < 2 ? 3 : i;
		}
		if (x < 34.0f) {
			i = RandomInt(1, 4);
			return i < 2 ? 3 : i;
		}
		i = RandomInt(0, 6);
		if (i > 4) {
			return 3;
		}
		return i;
	}

	int Mind::GetFriendTopicSubject()  // 21927
	{
		int rank = Rank("DOMActorFriendIsVictim");
		if (rank > 0 && rank <= 4) {
			return rank;
		}
		RE::Actor* akVictim = player_playerCombatTarget();
		if (akVictim && Registry::In(akVictim, "DOMActorIsVictim")) {
			rank = Registry::Rank(akVictim, "DOMActorIsVictim");
			if (rank > 0 && rank <= 4) {
				return rank;
			}
		}
		return 0;
	}

	int Mind::GetRivalTopicSubject()  // 21943
	{
		RE::Actor* akVictim = player_playerCombatTarget();
		if (!akVictim || !InFaction("DOMActorRivalIsVictim")) {
			return 0;  // too late - event has passed
		}
		const int rank = Rank("DOMActorRivalIsVictim");
		if (rank <= 0 || rank > 4) {
			return 0;
		}
		return rank;
	}

	int Mind::GetMainEmotion()  // 21956
	{
		const float mod_feeling = getFeelingMultiplier();
		const float mod_emotion = getEmotionMultiplier();
		const float sum_emotion = MOD_SumAll();
		const float sum_feeling = total_training_ * 6.0f;
		const float sum = sum_emotion * mod_emotion + sum_feeling * mod_feeling;
		const float rand = RandomFloat(0.0f, sum);
		float       curr = MOD_Humility() * mod_emotion + submission() * mod_feeling;
		if (rand < curr) {
			return 0;
		}
		curr += MOD_Fearfulness() * mod_emotion + fear_training() * mod_feeling;
		if (rand < curr) {
			return 1;
		}
		curr += MOD_Naivety() * mod_emotion + humiliation() * mod_feeling;
		if (rand < curr) {
			return 2;
		}
		curr += MOD_Forgiveness() * mod_emotion + anger_training() * mod_feeling;
		if (rand < curr) {
			return 3;
		}
		curr += MOD_Prudence() * mod_emotion + resignation() * mod_feeling;
		if (rand < curr) {
			return 4;
		}
		return 5;
	}

	void Mind::CheckPotentialSlaverFaction()  // 21994
	{
		if (GetRelationshipRankPlayer() >= 4) {
			SetRank("DOMPotentialSlaverFaction", 1);
		} else if (IsDevoted()) {
			if (submission() > 70.0f && respect_training() > 70.0f && resignation() > 70.0f) {
				SetRank("DOMPotentialSlaverFaction", 1);
			} else {
				RemoveFaction("DOMPotentialSlaverFaction");
			}
		} else if (HEXACO_Honesty() < 34.0f && HEXACO_Openness() < 50.0f) {
			float       rank = (150.0f - HEXACO_Honesty() * 2.0f - HEXACO_Openness() + (100.0f - MOD_Insensitivity() * 100.0f)) / 2.0f;
			const float MODEnforcer = core_GetEnforcerModifier(PlayerRef());
			if (MODEnforcer > 0.1f) {
				rank = rank / MODEnforcer;
			} else {
				rank = rank * 10.0f;
			}
			// DoM bug, fixed: DoM capped a rank above 127 and then never wrote it (the else-if chain ended there)
			if (rank < 1.0f) {
				RemoveFaction("DOMPotentialSlaverFaction");
			} else {
				SetRank("DOMPotentialSlaverFaction", static_cast<int>(std::min(rank, 127.0f)));
			}
		} else {
			RemoveFaction("DOMPotentialSlaverFaction");
		}
	}

	void Mind::SetDefaultTraits(const std::vector<float>& TraitsArray)  // 22026
	{
		std::size_t i = 0;
		for (; i < TraitsArray.size() && i < HEXACO_Traits.size(); ++i) {
			HEXACO_Traits[i] = TraitsArray[i];
		}
		for (; i < HEXACO_Traits.size(); ++i) {
			HEXACO_Traits[i] = 50.0f;
		}
	}

	void Mind::SetBaseTraits(const std::vector<float>& TraitsArray)  // 22041
	{
		std::size_t i = 0;
		for (; i < TraitsArray.size() && i < HEXACO_Base.size(); ++i) {
			HEXACO_Base[i] = TraitsArray[i];
		}
		for (; i < HEXACO_Base.size(); ++i) {
			HEXACO_Base[i] = -1.0f;
		}
		for (i = 0; i < HEXACO_Traits.size(); ++i) {
			if (HEXACO_Base[i] == -1.0f) {
				HEXACO_Base[i] = HEXACO_Traits[i];
			}
		}
	}

	void Mind::SetVirginStatus(const std::vector<int>& vstatus)  // 22065
	{
		for (std::size_t i = 0; i < vstatus.size() && i < TRAINING_Virginity.size(); ++i) {
			TRAINING_Virginity[i] = vstatus[i];
		}
		for (int v = 0; v < 5; ++v) {  // DOM_Generator.SetVirginStatusFactions
			if (TRAINING_Virginity[static_cast<std::size_t>(v)] >= 0) {
				SetRank(core_GetVirginFactionByIndex(v), TRAINING_Virginity[static_cast<std::size_t>(v)]);
			}
		}
	}

	// =============================================================================================== notifications (22076)
	std::string Mind::GetOwnerTitle()  // 22078
	{
		if (is_player_slave()) {
			return player_GetPlayerTitle();
		}
		if (!actor_owner_title.empty()) {
			return actor_owner_title;
		}
		return "Masters";
	}

	std::string Mind::GetOwnerObjective()  // 22088
	{
		if (!actor_owner_objective.empty()) {
			return actor_owner_objective;
		}
		if (is_player_slave()) {
			return player_GetPlayerObjective();
		}
		return "their";
	}

	std::string Mind::GetOwnerPossessive()  // 22098
	{
		if (!actor_owner_possessive.empty()) {
			return actor_owner_possessive;
		}
		if (is_player_slave()) {
			return player_GetPlayerPossessive();
		}
		return "theirs";
	}

	std::string Mind::GetOwnerPronoun()  // 22108
	{
		if (!actor_owner_pronoun.empty()) {
			return actor_owner_pronoun;
		}
		if (is_player_slave()) {
			return player_GetPlayerPronoun();
		}
		return "they";
	}

	std::string Mind::GetOwnerObjectPronoun()  // 22118
	{
		if (!actor_owner_opronoun.empty()) {
			return actor_owner_opronoun;
		}
		if (is_player_slave()) {
			return player_GetPlayerPronoun();
		}
		return "them";
	}

	bool Mind::IsSlaverOrPlayer()  // 22128
	{
		if (is_player_actor()) {
			return true;
		}
		return !is_slave();
	}

	namespace
	{
		bool Silent(Mind& m)  // "No notification if not in the same cell" (22137)
		{
			return (!m.is_player_slave() && !m.is_player_actor()) || (!m.Is3DLoaded() && !m.aa_IsFollowingPlayer());
		}
	}

	// SendExternalEventSSBS("NotificationSent") is dropped in all of them
	void Mind::SendNotification(std::string msg)  // 22135
	{
		if (Silent(*this)) {
			LogTrace("Silent notification: " + msg);
			return;
		}
		CoreNotify(5, msg);
	}

	void Mind::SendNotificationFriends(std::string msg)  // 22145
	{
		if (Silent(*this)) {
			LogTrace("Silent notification: " + msg);
			return;
		}
		CoreNotify(0, msg);
	}

	void Mind::SendNotificationAction(std::string msg)  // 22155
	{
		if (Silent(*this)) {
			LogTrace("Silent notification: " + msg);
			return;
		}
		CoreNotify(1, msg);
	}

	void Mind::SendNotificationEmotion(std::string msg)  // 22165
	{
		if (Silent(*this)) {
			LogTrace("Silent notification: " + msg);
			return;
		}
		CoreNotify(2, msg);
	}

	void Mind::SendNotificationAbuse(std::string msg)  // 22175
	{
		if (Silent(*this)) {
			LogTrace("Silent notification: " + msg);
			return;
		}
		CoreNotify(3, msg);
	}

	void Mind::SendNotificationAbuseForReason(std::string msg, std::string reason)  // 22185
	{
		if (Silent(*this)) {
			LogTrace("Silent notification: " + msg + " for " + reason);
			return;
		}
		if (Personality::Data::Contains(reason, "didnt")) {
			CoreNotify(3, msg + " because " + actorPronoun + " " + reason);
		} else {
			CoreNotify(3, msg + " for " + reason);
		}
	}

	void Mind::SendNotificationOrder(std::string msg)  // 22199
	{
		if (Silent(*this)) {
			LogTrace("Silent notification: " + msg);
			return;
		}
		CoreNotify(4, msg);
	}

	namespace
	{
		std::string WithTitle(Mind& m, const std::string& a_msg1, const std::string& a_msg2)
		{
			std::string mtr = m.GetOwnerTitle();
			if (!mtr.empty()) {
				mtr += " ";
			}
			return a_msg1 + mtr + a_msg2;
		}

		bool SilentMaster(Mind& m)  // 22215: !IsTogetherWithFast(akRef, PlayerRef, 10000.0)
		{
			return (!m.is_player_slave() && !m.is_player_actor()) || !IsTogetherWithFast(m.akRef, m.PlayerRef(), 10000.0f);
		}
	}

	void Mind::SendNotificationMaster(std::string msg1, std::string msg2)  // 22209
	{
		const auto msg = WithTitle(*this, msg1, msg2);
		if (SilentMaster(*this)) {
			LogTrace("Silent notification: " + msg);
			return;
		}
		CoreNotify(5, msg);
	}

	void Mind::SendNotificationActionMaster(std::string msg1, std::string msg2)  // 22223
	{
		const auto msg = WithTitle(*this, msg1, msg2);
		if (SilentMaster(*this)) {
			LogTrace("Silent notification: " + msg);
			return;
		}
		CoreNotify(1, msg);
	}

	void Mind::SendNotificationOrderMaster(std::string msg1, std::string msg2)  // 22237
	{
		const auto msg = WithTitle(*this, msg1, msg2);
		if (SilentMaster(*this)) {
			LogTrace("Silent notification: " + msg);
			return;
		}
		CoreNotify(4, msg);
	}

	// =============================================================================================== utilities (22251)
	void Mind::DegradeRelationship()  // 22253
	{
		if (IsDevoted()) {
			return;
		}
		const int rank = GetRelationshipRankPlayer();
		if (rank <= -4) {
			return;
		}
		if (RandomFloat() < MOD_Resentment()) {
			SetRelationshipRankPlayer(rank - 1);
		}
	}

	void Mind::SetExpression(int iexp, int amount)  // 22267
	{
		if (actorType != 0) {  // animal or creature
			return;
		}
		if (!Is3DLoaded()) {
			return;
		}
		// 0-6 dialogue expressions (the mouth is untouched -> compatible with a gag), 7 neutral, 8-14 full face, 15-16 combat
		const int idx = aa_has_mouth_gag() && iexp > 7 && iexp < 15 ? iexp - 8 : iexp;
		Vm::CallNative(akRef, "SetExpressionOverride", Vm::Callback{}, static_cast<std::int32_t>(idx), static_cast<std::int32_t>(amount));
	}

	void Mind::ClearExpression()  // 22287
	{
		if (actorType != 0 || !Is3DLoaded()) {
			return;
		}
		Vm::CallNative(akRef, "ClearExpressionOverride", Vm::Callback{});
	}

	void Mind::LogInfo(const std::string& msg) { logger::info("DOM_Mind: {}{}: {}", title, name, msg); }  // 22296

	void Mind::LogTrace(const std::string& msg)  // 22300: only with DoM's verbose mode
	{
		if (core_bool("verboseMode")) {
			logger::info("DOM_Mind: {}{}: {}", title, name, msg);
		}
	}

	// =============================================================================================== out-of-scope stand-ins
	// (part 2 replaced the alcohol, promise, combat, punishment, kink, shock and personality index stand-ins:
	// MindInteract.cpp / MindLife.cpp)
	// IncreaseArousal (9712) / HandleArousalOnUpdate (9673): MindSex.cpp

	bool Mind::IsPassedOut()  // 11803
	{
		if (drunk_passedout) {
			return true;
		}
		return IsPassedOutNotDrunk();
	}

	bool Mind::IsPassedOutNotDrunk()  // 11810
	{
		if (drugged_passedout) {
			drugged_passedout = false;
			return true;
		}
		if (!akRef) {
			return false;
		}
		const auto* state = akRef->AsActorState();
		if (state && state->IsUnconscious()) {
			return true;
		}
		if (auto* av = akRef->AsActorValueOwner(); av && av->GetActorValue(RE::ActorValue::kParalysis) != 0.0f) {
			return true;
		}
		if (Forms::IsDeadState(akRef)) {
			return true;
		}
		if (state && state->GetSitSleepState() == RE::SIT_SLEEP_STATE::kIsSleeping) {  // GetSleepState() == 3
			return true;
		}
		return false;
	}


	int Mind::GetActorLevel()  // 16269
	{
		const int base_level = GetLevel();
		if (combat_training() <= 0.0f) {
			return base_level;
		}
		auto*     player = RE::PlayerCharacter::GetSingleton();
		const int player_level = player ? static_cast<int>(player->GetLevel()) : 1;
		if (base_level < player_level) {
			// DoM bug, fixed: (player_level-base_level)/player_level was an int division (always 0 below the player's level);
			// here it is a fraction, so combat training lifts the level toward the player's
			return static_cast<int>(static_cast<float>(base_level) +
									static_cast<float>(player_level - base_level) / static_cast<float>(player_level) * combat_training() / 100.0f);
		}
		if (combat_training() > 100.0f) {
			return static_cast<int>(static_cast<float>(base_level) * combat_training() / 100.0f);
		}
		return base_level;
	}

	void Mind::set_ticks_since_last_punished(int value)  // 17643
	{
		if (ticks_since_last_punished_ == value) {
			return;
		}
		ticks_since_last_punished_ = value;
		SetChanceRecentlyPunished();
	}

	int Mind::GetPersonalityIndex()  // 18470
	{
		if (personality_index >= 0) {
			return personality_index;
		}
		personality_index = ComputePersonalityIndex();
		return personality_index;
	}

	void Mind::UpdatePersonalityIndex()  // 18479
	{
		const int new_personality_index = ComputePersonalityIndex();
		if (new_personality_index != personality_index) {
			personality_index = new_personality_index;
		}
	}


	int Mind::GetNewSexualExperiences()  // 16808
	{
		int n = 0;
		for (int v : { virgin_status_vaginal(), virgin_status_oral(), virgin_status_anal(), virgin_status_same(), virgin_status_gang() }) {
			if (v == 2) {
				++n;
			}
		}
		return n;
	}

	void Mind::ResetSexLabStats() {}      // 16828: SexLab's stats are not written
	void Mind::IntegrateSexLabStats() {}  // 16857: SexLab's stats are not read (trainSexlabValuesToggle is off by default)
	void Mind::UnequipHandheld() {}       // Clothes owns what is in the hands

	bool Mind::should_be_naked() const { return InFaction("DOMShouldBeNaked"); }
	bool Mind::should_wear_armor() const { return InFaction("DOMShouldWearArmor"); }
	bool Mind::should_hold_weapons() const  // 16692
	{
		return InFaction("DOMShouldFightForPlayer") || InFaction("DOMPlayerEnemyFaction") || InFaction("DOMShouldHoldWeapons");
	}
	bool Mind::should_fight_for_player() const { return InFaction("DOMShouldFightForPlayer"); }
	bool Mind::should_be_respectful() const { return InFaction("DOMShouldBeRespectful"); }
	bool Mind::was_respectful() const { return InFaction("DOMIsRespectful"); }
	void Mind::set_was_respectful(bool value) { SetBoolFaction("DOMIsRespectful", value); }  // 16408
	bool Mind::should_walk_on_four() const { return InFaction("DOMShouldWalkOnFour"); }
	bool Mind::is_walking_on_four() const { return InFaction("DOMIsWalkingOnFour"); }
	void Mind::set_is_walking_on_four(bool value)  // 16453
	{
		if (value == is_walking_on_four()) {
			return;
		}
		SetBoolFaction("DOMIsWalkingOnFour", value);
		if (!value && akRef && Animations::Allowed(akRef, "IdleForceDefaultState")) {
			akRef->NotifyAnimationGraph("IdleForceDefaultState");
		}
	}
	bool Mind::should_be_silent() const { return InFaction("DOMShouldBeSilent"); }
	bool Mind::should_be_noorgasm() const { return InFaction("DOMShouldBeNoOrgasm"); }

	// =============================================================================================== reasons (18631-19853)
	void Mind::set_last_toldoff_reason(int value)  // 18666
	{
		if (last_toldoff_reason_ == value) {
			return;
		}
		last_toldoff_reason_ = value;
		if (last_toldoff_reason_ == 25) {
			RegisterForUpdateChanceRunAway();
			RegisterForUpdateChanceRunAwayGang();
		}
	}

	void Mind::set_warn_punishment_reason(int value)  // 18687
	{
		if (warn_punishment_reason_ == value) {
			return;
		}
		warn_punishment_reason_ = value;
		if (warn_punishment_reason_ == 25) {
			RegisterForUpdateChanceRunAway();
			RegisterForUpdateChanceRunAwayGang();
		}
	}

	int Mind::WillObeyBecauseWarned(int reason, float modifier)  // 18707
	{
		if (timer_warned > 0 && IsEquivalentReason(reason_warned, reason)) {
			return 1;  // will obey
		}
		if (!WasWarned(reason)) {
			return -1;  // not warned
		}
		if (RandomFloat() < MOD_Discipline() * modifier) {
			timer_warned = 10;
			reason_warned = reason;
			return 1;
		}
		return 0;  // will not obey
	}

	bool Mind::WillObeyBecausePunished(int reason, float modifier)  // 18722
	{
		if (!WasPunishedFor(reason)) {
			return false;
		}
		const float base_chance = (((submission() + 10.0f) * 1.6f) / 110.0f) * MOD_Discipline();
		const float psh_chance = (1.0f + (chance_recently_punished_ * 0.8f));
		const float chance = modifier * psh_chance * base_chance * ChanceRangeHigh(resignation(), 0.0f, 100.0f);
		return RandomFloat() < chance;
	}

	bool Mind::WillObeyBecauseAbuse(int reason, float modifier)  // 18738
	{
		if (WasPunishedFor(reason)) {
			return true;
		}
		const float base_chance = (((submission() + 10.0f) * 1.6f) / 110.0f) * MOD_Discipline();
		const float psh_chance = (1.0f + (chance_recently_punished_ * 0.8f));
		const float chance = modifier * psh_chance * base_chance * ChanceRangeHigh(resignation(), 0.0f, 100.0f);
		return RandomFloat() < chance;
	}

	bool Mind::WasWarned(int reason)  // 18754
	{
		return IsEquivalentReason(last_toldoff_reason_, reason) || IsEquivalentReason(warn_punishment_reason_, reason);
	}

	bool Mind::IsEquivalentReason(int reason1, int reason2)  // 18764
	{
		if (reason1 <= 0 || reason2 <= 0) {
			return false;
		}
		if (reason1 == reason2) {
			return true;
		}
		const auto pair = [&](int a, int b) { return (reason1 == a && reason2 == b) || (reason1 == b && reason2 == a); };
		if (pair(2, 22) || pair(7, 6) || pair(10, 30) || pair(12, 11) || pair(15, 16) || pair(17, 18) || pair(17, 5) || pair(28, 37)) {
			return true;
		}
		const auto disrespect = [](int a_other) { return a_other == 18 || a_other == 17 || a_other == 5 || a_other == 10 || a_other == 30; };
		if (reason1 == 13) {
			return disrespect(reason2);
		}
		if (reason2 == 13) {
			return disrespect(reason1);
		}
		return false;
	}

	bool Mind::WasPunishedFor(int reason) { return IsEquivalentReason(last_punishment_reason, reason); }  // 18826

	void Mind::ClearLastPunishmentReason()  // 18833
	{
		if (whipping_reason <= 0 && !whipping_active && GetNextPunishmentReasonByIndex() <= 0) {
			last_punishment_reason = 0;
			last_punishment_reason_name = "no reason";
		}
	}

	bool Mind::IsSmallReason(int reason) { return reason < 12; }          // DOM_Util 355
	bool Mind::IsVeryImportantReason(int reason) { return reason > 24; }  // DOM_Util 362

	void Mind::AddNextPunishmentReason(int the_reason)  // 18840
	{
		if (HasPunishmentReason(the_reason)) {
			return;
		}
		const int n = static_cast<int>(next_punishment_reason_slot_.size());
		for (int i = 0; i < n; ++i) {
			const int reason = next_punishment_reason_slot_[static_cast<std::size_t>(i)];
			if (reason <= 0) {
				AddNextPunishmentReasonInSlot(i, the_reason);
				return;
			}
			if (reason == the_reason) {
				return;
			}
		}
		if (IsSmallReason(the_reason)) {  // the array is full: a minor reason is skipped
			return;
		}
		for (int i = 0; i < n; ++i) {  // a major one takes the place of a minor one
			const int reason = next_punishment_reason_slot_[static_cast<std::size_t>(i)];
			if (IsSmallReason(reason)) {
				AddNextPunishmentReasonInSlot(i, the_reason);
				return;
			}
			if (reason == the_reason) {
				return;
			}
		}
		const int m = n - 1;  // still not registered: the oldest goes
		for (int i = 0; i < m; ++i) {
			const int reason = next_punishment_reason_slot_[static_cast<std::size_t>(i)];
			if (!IsVeryImportantReason(reason)) {
				AddNextPunishmentReasonInSlot(i, next_punishment_reason_slot_[static_cast<std::size_t>(i + 1)]);
				RemoveNextPunishmentReasonInSlot(i + 1);
			}
		}
		AddNextPunishmentReasonInSlot(m, the_reason);
	}

	void Mind::SetPunishmentReasonsFromFactions()  // 18890
	{
		for (int i = 0; i < 8; ++i) {
			const auto faction = std::format("DOMPunishmentReason{}", i);
			if (InFaction(faction)) {
				const int reason = Rank(faction);
				if (reason > 0) {
					AddNextPunishmentReason(reason);
				}
			}
		}
	}

	void Mind::AddNextPunishmentReasonInSlot(int slot, int reason)  // 18942
	{
		if (reason <= 0 || slot < 0 || slot >= 8) {
			return;
		}
		if (next_punishment_reason_slot_[static_cast<std::size_t>(slot)] <= 0) {
			next_punishment_reason_nb += 1;
		}
		next_punishment_reason_slot_[static_cast<std::size_t>(slot)] = reason;
		SetRank(std::format("DOMPunishmentReason{}", slot), reason);
	}

	void Mind::RemoveNextPunishmentReasonInSlot(int slot)  // 18978
	{
		if (slot < 0 || slot >= 8 || next_punishment_reason_slot_[static_cast<std::size_t>(slot)] <= 0) {
			return;
		}
		next_punishment_reason_nb -= 1;
		next_punishment_reason_slot_[static_cast<std::size_t>(slot)] = -1;
		Registry::Remove(akRef, std::format("DOMPunishmentReason{}", slot));
	}

	bool Mind::HasPunishmentReason(int the_reason)  // 19101
	{
		return std::ranges::find(next_punishment_reason_slot_, the_reason) != next_punishment_reason_slot_.end();
	}

	int Mind::GetNextPunishmentReasonByIndex()  // 19135
	{
		if (force_crying_as_punishment_reason) {
			return 4;  // "crying"
		}
		if (next_punishment_reason_nb > 0) {
			for (int reason : next_punishment_reason_slot_) {  // GetVeryImportantNextPunishmentReason
				if (reason <= 0) {
					break;
				}
				if (IsVeryImportantReason(reason)) {
					return reason;
				}
			}
			for (int reason : next_punishment_reason_slot_) {  // GetMajorNextPunishmentReason
				if (reason <= 0) {
					break;
				}
				if (!IsSmallReason(reason)) {
					return reason;
				}
			}
		}
		if (aa_is_running_away()) {
			return 25;  // "running away"
		} else if (!aa_is_naked() && should_be_naked()) {
			return 2;  // covering self
		} else if (aa_IsStruggling()) {
			return 7;  // "struggling"
		}
		// DoM bug, fixed: DoM put "being disrespectful" (13), "not walking on four" (32), "talking" (5) and "being angry"
		// (12) in the elseif of "if actor_alias != None", so a slave (who always has an alias) never got them
		if (should_be_respectful() && !was_respectful()) {
			return 13;  // "being disrespectful"
		} else if (should_walk_on_four() && !is_walking_on_four()) {
			return 32;  // "not walking on four"
		} else if (should_be_silent() && !was_silent) {
			return 5;  // "talking"
		} else if (IsAngry()) {
			return 12;  // "being angry"
		}
		if (next_punishment_reason_nb > 0 && next_punishment_reason_slot_[0] > 0) {  // GetAnyNextPunishmentReason
			return next_punishment_reason_slot_[0];
		}
		if (core_bool("cryingPunishmentToggle") && IsCrying()) {
			return 4;  // "crying"
		} else if (IsAngry()) {
			return 12;  // "being angry"
		} else if (aa_is_behaviour_pose() && pose_training() < 100.0f) {
			return 8;  // "posture correction"
		} else if (aa_IsTied() && IsDevoted() && pose_training() < 100.0f) {
			return 8;
		}
		return 0;
	}

	void Mind::SetNextPunishmentReasonSilent(int reason)  // 19286
	{
		if (reason == 4 && !core_bool("cryingPunishmentToggle")) {  // "crying"
			return;
		}
		if (HasNextPunishmentReason(reason)) {
			return;
		}
		AddNextPunishmentReason(reason);
	}

	void Mind::SetNextPunishmentReasonOnceMessage(int reason, std::string the_message)  // 19299
	{
		if (reason == 4 && !core_bool("cryingPunishmentToggle")) {
			return;
		}
		if (HasNextPunishmentReason(reason)) {
			return;
		}
		AddNextPunishmentReason(reason);
		if (!the_message.empty()) {
			SendNotificationOrder(name + " " + the_message);
		}
	}

	void Mind::SetNextPunishmentReasonForceMessage(int reason, std::string the_message)  // 19315
	{
		if (reason == 4 && !core_bool("cryingPunishmentToggle")) {
			return;
		}
		if (HasNextPunishmentReason(reason)) {
			SendNotificationOrder(name + " " + the_message);
			return;
		}
		AddNextPunishmentReason(reason);
		if (!the_message.empty()) {
			SendNotificationOrder(name + " " + the_message);
		}
		logger::info("mind: {} {:08X} punishment reason {} '{}' noted", name, ref, reason, core_GetJSONPunishmentReasonNameByIndex(reason, actorSex));
	}

	bool Mind::HasNextPunishmentReason(int the_reason)  // 19342
	{
		if (next_punishment_reason_nb <= 0) {
			return false;
		}
		for (int reason : next_punishment_reason_slot_) {
			if (reason <= 0) {
				return false;
			}
			if (reason == the_reason) {
				return true;
			}
		}
		return false;
	}

	void Mind::AddNextPraiseReason(int the_reason)  // 19430
	{
		const int n = static_cast<int>(next_praise_reason_slot_.size());
		for (int i = 0; i < n; ++i) {
			const int reason = next_praise_reason_slot_[static_cast<std::size_t>(i)];
			if (reason <= 0) {
				AddNextPraiseReasonInSlot(i, the_reason);
				return;
			}
			if (reason == the_reason) {
				return;
			}
		}
		if (IsSmallReason(the_reason)) {
			return;
		}
		for (int i = 0; i < n; ++i) {
			const int reason = next_praise_reason_slot_[static_cast<std::size_t>(i)];
			if (IsSmallReason(reason)) {
				AddNextPraiseReasonInSlot(i, the_reason);
				return;
			}
			if (reason == the_reason) {
				return;
			}
		}
		const int m = n - 1;
		for (int i = 0; i < m; ++i) {
			const int reason = next_praise_reason_slot_[static_cast<std::size_t>(i)];
			if (!IsVeryImportantReason(reason)) {
				AddNextPraiseReasonInSlot(i, next_praise_reason_slot_[static_cast<std::size_t>(i + 1)]);
				RemoveNextPraiseReasonInSlot(i + 1);
			}
		}
		AddNextPraiseReasonInSlot(m, the_reason);
	}

	void Mind::SetPraiseReasonsFromFactions()  // 19477
	{
		for (int i = 0; i < 8; ++i) {
			const auto faction = std::format("DOMPraiseReason{}", i);
			if (InFaction(faction)) {
				const int reason = Rank(faction);
				if (reason > 0) {
					AddNextPraiseReason(reason);
				}
			}
		}
	}

	void Mind::AddNextPraiseReasonInSlot(int slot, int reason)  // 19529
	{
		if (reason <= 0 || slot < 0 || slot >= 8) {
			return;
		}
		if (next_praise_reason_slot_[static_cast<std::size_t>(slot)] <= 0) {
			next_praise_reason_nb += 1;
		}
		next_praise_reason_slot_[static_cast<std::size_t>(slot)] = reason;
		SetRank(std::format("DOMPraiseReason{}", slot), reason);
	}

	void Mind::RemoveNextPraiseReasonInSlot(int slot)  // 19564
	{
		if (slot < 0 || slot >= 8 || next_praise_reason_slot_[static_cast<std::size_t>(slot)] <= 0) {
			return;
		}
		next_praise_reason_nb -= 1;
		next_praise_reason_slot_[static_cast<std::size_t>(slot)] = -1;
		Registry::Remove(akRef, std::format("DOMPraiseReason{}", slot));
	}

	void Mind::SetNextPraiseReasonSilent(int reason)  // 19675
	{
		if (reason == 4 && !core_bool("cryingPraiseToggle")) {
			return;
		}
		if (HasNextPraiseReason(reason)) {
			return;
		}
		AddNextPraiseReason(reason);
	}

	void Mind::SetNextPraiseReasonOnceMessage(int reason, std::string the_message)  // 19688
	{
		if (reason == 4 && !core_bool("cryingPraiseToggle")) {  // DoM bug, fixed: DoM read the punishment toggle here
			return;
		}
		if (HasNextPraiseReason(reason)) {
			return;
		}
		AddNextPraiseReason(reason);
		if (!the_message.empty()) {
			SendNotificationOrder(name + " " + the_message);
		}
	}

	bool Mind::HasNextPraiseReason(int the_reason)  // 19801
	{
		if (next_praise_reason_nb <= 0) {
			return false;
		}
		for (int reason : next_praise_reason_slot_) {
			if (reason <= 0) {
				return false;
			}
			if (reason == the_reason) {
				return true;
			}
		}
		return false;
	}

	// =============================================================================================== clothes (Interactions)
	bool Mind::StartUndressingImpl(RE::Actor* akAbuser)  // 19995
	{
		abuse_type = "sexual";
		bool broken = true;
		if (IsObedient()) {
			if (IsScaredToObey()) {
				if (aa_is_in_city()) {
					if (WasPunishedFor(22) || RandomFloat() > MOD_Naivety() * 2.0f) {  // "refusing to strip"
						SendNotificationOrder(name + " looks around but is too afraid to say no");
						IncreaseArousal(20.0f, MOD_Naivety());
					} else {
						SetNextPunishmentReasonForceMessage(22, "refuses to strip in a public place");
						IncreaseArousal(5.0f, MOD_Naivety());
						broken = false;
					}
				} else {
					SetNextPunishmentReasonOnceMessage(23, "is scared and strips");
					IncreaseArousal(15.0f, MOD_Naivety());
				}
			} else {
				if (is_slave()) {
					SendNotificationOrder(name + " starts undressing like a good slave");
				} else {
					SendNotificationOrder(name + " wouldn't want to discuss " + player_GetPlayerPossessive() + " orders and starts undressing");
				}
				IncreaseArousal(15.0f, MOD_Naivety());
			}
			if (broken) {
				SendNotificationAbuse("Humiliating " + GetMoodNameThirdPerson() + name + " by scaring " + actorObjective + " to strip");
			}
		} else if (WillObeyBecauseWarned(2) > 0) {  // "covering self"
			SetNextPunishmentReasonOnceMessage(23, "hesitates but remembers " + GetOwnerPossessive() + " warning");  // "not stripping well enough"
			IncreaseArousal(20.0f, MOD_Naivety());
			SendNotificationAbuse("Humiliating " + GetMoodNameThirdPerson() + name + " by ordering " + actorObjective + " to strip");
		} else if (WillObey(22, -14, 2, 1.0f, false)) {  // no message ; "refusing to strip"
			SendNotificationOrder(name + " obeys");
			IncreaseArousal(10.0f, MOD_Naivety());
			SendNotificationAbuse("Humiliating " + GetMoodNameThirdPerson() + name + " by ordering " + actorObjective + " to strip");
		} else {
			broken = false;
		}

		if (!broken) {
			SetNextPunishmentReasonForceMessage(22, "refuses to strip");  // should_be_naked = false: Clothes
		} else {
			IsArousedAfterShame(MOD_Naivety());  // 20041
			const float mod = 1.0f;  // DOM01.GetPersuaderModifier(akAbuser): the player's skills are not ported
			MakeAshamedFor(core_num("train_speed_tell") * 0.1f * mod);
			CheckAndRegisterKink(10, 2.0f);  // "being forced to strip"
			// should_be_naked = true: Clothes (StripMaybeDrop sets the order)
			time_last_abused = GetCurrentGameTime();
			time_last_resilience = time_last_abused;
			// the aggressor's skill training (TrainSkillPersuader / praise 43 / kink 109): the player's skills are not ported
		}
		Diary::NotifyStrip(akRef, "strip", broken);  // DOM04.NotifyStrip (20058); SendExternalEventSSB("Undress") dropped
		(void)akAbuser;
		logger::info("mind: {} {:08X} ordered to strip in mood {} -> {}", name, ref, MoodName(mood_), broken ? "strips" : "refuses");
		return broken;
	}

	void Mind::StartUndressingForcedImpl(RE::Actor* akAbuser)  // 19968
	{
		abuse_type = "sexual";
		const float mod = 1.0f;  // DOM01.GetDepraverModifier(akAbuser): the player's skills are not ported
		IncreaseArousal(10.0f, MOD_Fearfulness());
		TrainFear(core_num("train_speed_tell") * 0.1f * mod);
		IsArousedAfterShame(MOD_Naivety());  // 19973
		MakeAshamedFor(core_num("train_speed_tell") * 0.05f * mod);
		CheckAndRegisterKink(11, 2.0f);  // "being stripped"
		Diary::NotifyStrip(akRef, "rip-off", true);  // DOM04.NotifyStrip (19977); SendExternalEventSSB("Undress") dropped
		SendNotificationOrder("Ripping " + GetMoodNameThirdPerson() + name + " off of " + actorPossessive + " clothes ");
		set_ticks_since_last_punished(0);
		time_last_abused = GetCurrentGameTime();
		time_last_resilience = time_last_abused;
		(void)akAbuser;  // the aggressor's skill training is not ported
	}
}
