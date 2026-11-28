#include "MindState.h"

// Diary of Mine 8.5.6f DOM_Mind.psc 5687-9248, as written: mood independent functions (5687), mood swing (5825), event
// related mood change (6450), mood chance functions (7177) and values (7412), the cached chances and their update bits
// (8907-9214), the comfort recoveries (9222-9246). The functions a mood state overrides live in MindMoods.cpp.
// Every function carries its DoM line. DoM's bugs found here are fixed and marked "DoM bug, fixed".
namespace CoD::Mind
{
	namespace
	{
		// Deviation (guard): a zero divisor gives 0. Papyrus reports a divide-by-zero error there; C++ would produce an
		// infinity that then spreads into every cached chance. Used only where a divisor can really be 0 (a facet).
		float PDiv(float a_value, float a_divisor)
		{
			return a_divisor == 0.0f ? 0.0f : a_value / a_divisor;
		}
	}

	// ============================================================================== local helpers (MindChances.inl)
	bool Mind::MoodIs(std::string_view a_name) const
	{
		return Lower(MoodName(mood_)) == Lower(a_name);
	}

	int Mind::GetWeatherType() const  // DOM_Util 131
	{
		auto* cell = akRef ? akRef->GetParentCell() : nullptr;
		if (cell && cell->IsInteriorCell()) {
			return -2;
		}
		auto* sky = RE::Sky::GetSingleton();
		auto* weather = sky ? sky->currentWeather : nullptr;
		if (!weather) {
			return -1;
		}
		// Weather.GetClassification: 0 pleasant, 1 cloudy, 2 rainy, 3 snow, -1 none
		using Flag = RE::TESWeather::WeatherDataFlag;
		const auto flags = weather->data.flags;
		if (flags.any(Flag::kPleasant)) {
			return 0;
		}
		if (flags.any(Flag::kCloudy)) {
			return 1;
		}
		if (flags.any(Flag::kRainy)) {
			return 2;
		}
		if (flags.any(Flag::kSnow)) {
			return 3;
		}
		return -1;
	}

	// ============================================================================== mood independent functions (5687)
	bool Mind::IsShamable()  // 5688
	{
		if (is_slaver()) {
			return false;
		}
		if (IsFreePlayer()) {
			return false;
		}
		return true;
	}

	bool Mind::IsFreePlayer()  // 5698
	{
		if (is_slave()) {
			return false;
		}
		if (is_player_actor()) {
			return true;
		}
		return false;
	}

	void Mind::ChooseDefaultIdle()  // 5708
	{
		// Mood independent idles - Do not call directly, call ChooseIdle()
		// Well trained slaves
		if (is_slave() && RandomFloat() * 166.6f < total_training_) {
			aa_Anim_Salute();
			AddNextPraiseReason(1);  // "being a good slave"
		}

		// Respectful Idles
		if (should_be_respectful() && RandomFloat() < MOD_Discipline()) {
			aa_Anim_LookDown();
		} else if (is_slave() && should_be_respectful() && RandomFloat() * 83.3f > total_training_) {
			aa_Anim_Salute();
		} else if (is_slave() && last_praise_reason == 1 && RandomFloat() * 83.3f > total_training_) {  // "being a good slave"
			aa_Anim_Salute();
		} else if ((IsShamable() && aa_is_shamed()) || IsAshamed()) {
			aa_Anim_Shamed();
		} else if (aa_is_naked()) {
			if (!TryCoverSelf()) {
				TryWarmArms();
			}
		} else if (RandomFloat() * 100.0f < respect_training() && RandomFloat() < MOD_Authority()) {
			aa_Anim_LookDown();
		}
	}

	bool Mind::TryCoverSelf()  // 5736
	{
		if (!IsFeelingAshamed()) {
			return false;
		}
		if (aa_is_running_away()) {
			if (WillObeyBecauseWarned(2) > 0) {  // "covering self"
				SendNotificationAbuse(name + " goes about to cover " + actorObjective + "self but remembers " + GetOwnerPossessive() + " warning");
				return false;
			}
		}
		if (aa_Anim_CoverSelf()) {
			SetNextPunishmentReasonSilent(2);  // "covering self"
		}
		return true;
	}

	bool Mind::TryWearClothes()  // 5753
	{
		if (is_player_actor()) {
			return false;
		}
		if (aa_is_bathing()) {
			return false;
		}
		if (WillObey(2, 12, 2, 1.0f, false)) {  // no message
			return false;
		}
		return true;
	}

	void Mind::TryWarmArms()  // 5766
	{
		if (RandomFloat() * 100.0f < submission()) {
			return;
		}
		const int weatherType = GetWeatherType();
		if (weatherType < 2) {
			return;
		}
		float wMalus = 0.0f;
		if (weatherType > 2) {
			wMalus = 66.6f;
		} else if (weatherType > 1) {
			wMalus = 33.3f;
		}
		if (RandomFloat() * 100.0f + wMalus > PRISM_Toughness()) {
			aa_Anim_WarmArms();
		}
	}

	void Mind::TryRemoveTears(int amount)  // 5787
	{
		if (RandomFloat() < 0.2f) {
			aa_TryRemoveTears(amount);
		}
	}

	void Mind::TryFearTears()  // 5793
	{
		if (MOD_Prudence() < 0.3f) {
			aa_TryRemoveTears(1);
			return;
		}
		if (RandomFloat() < 0.1f && RandomFloat() < MOD_Prudence() * 0.5f) {
			MakeCry();
		}
	}

	void Mind::TryShameTears()  // 5803
	{
		if (MOD_Prudence() < 0.15f) {
			aa_TryRemoveTears(1);
			return;
		}
		if (RandomFloat() < 0.1f && RandomFloat() < MOD_Prudence() * 0.5f) {
			MakeCry();
		}
	}

	void Mind::TrySadnessTears()  // 5813
	{
		if (RandomFloat() < 0.1f && RandomFloat() < MOD_Prudence()) {
			MakeCry();
		}
	}

	void Mind::TryDistressTears()  // 5819
	{
		if (RandomFloat() < 0.2f && RandomFloat() - 0.1f < MOD_Prudence()) {
			MakeCry();
		}
	}

	// ============================================================================== mood swing (5825)
	bool Mind::MoodSwingActive(float amount)  // 5826 - first reaction moods
	{
		const float chance0 = chance_afraid_ * amount;
		const float chance1 = chance_angry_ * amount;
		const float chance2 = chance_proud_ * amount;
		const float chance3 = chance_defiant_ * amount;

		if (chance0 > chance1 && chance0 > chance2 && chance0 > chance3) {
			if (MoodSwing("afraid", chance0)) {  // 0xx
				return true;
			}
			return MoodSwingThree("angry", chance1, "proud", chance2, "defiant", chance3);
		}

		if (chance1 > chance2 && chance1 > chance3) {
			if (MoodSwing("angry", chance1)) {  // 1xx
				return true;
			}
			return MoodSwingThree("afraid", chance0, "proud", chance2, "defiant", chance3);
		}

		if (chance2 > chance3) {
			if (MoodSwing("proud", chance2)) {  // 2xx
				return true;
			}
			return MoodSwingThree("afraid", chance0, "angry", chance1, "defiant", chance3);
		}

		if (MoodSwing("defiant", chance3)) {  // 3xx
			return true;
		}
		return MoodSwingThree("afraid", chance0, "angry", chance1, "proud", chance2);
	}

	bool Mind::MoodSwingPassive(float amount)  // 5859
	{
		const float chance0 = chance_scared_ * amount;
		const float chance1 = chance_terrified_ * amount;
		const float chance2 = chance_crushed_ * amount;
		const float chance3 = chance_sad_ * amount;
		const float chance4 = chance_ashamed_ * amount;

		float chance_afraid;
		if (chance0 > chance1) {
			chance_afraid = chance0;
		} else {
			chance_afraid = chance1;
		}

		if (chance_afraid > chance2 && chance_afraid > chance3 && chance_afraid > chance4) {
			if (MoodSwingTwo("scared", chance0, "terrified", chance1)) {  // 1xx & 2xx
				return true;
			}
			return MoodSwingThree("crushed", chance2, "sad", chance3, "ashamed", chance4);
		}

		if (chance2 > chance3 && chance2 > chance4) {
			if (MoodSwing("crushed", chance2)) {  // 3xx
				return true;
			}
			if (chance_afraid > chance3 && chance_afraid > chance4) {
				if (MoodSwingTwo("scared", chance0, "terrified", chance1)) {
					return true;
				}
				return MoodSwingTwo("sad", chance3, "ashamed", chance4);
			}
			if (MoodSwingTwo("sad", chance3, "ashamed", chance4)) {
				return true;
			}
			return MoodSwingTwo("scared", chance0, "terrified", chance1);
		}

		if (chance3 > chance4) {
			if (MoodSwing("sad", chance3)) {  // 3xx
				return true;
			}

			if (chance_afraid > chance2 && chance_afraid > chance4) {
				if (MoodSwingTwo("scared", chance0, "terrified", chance1)) {
					return true;
				}
				return MoodSwingTwo("crushed", chance2, "ashamed", chance4);
			}
			if (MoodSwingTwo("crushed", chance2, "ashamed", chance4)) {
				return true;
			}
			return MoodSwingTwo("scared", chance0, "terrified", chance1);
		}

		if (MoodSwing("ashamed", chance4)) {  // 4xx
			return true;
		}

		if (chance_afraid > chance2 && chance_afraid > chance3) {
			if (MoodSwingTwo("scared", chance0, "terrified", chance1)) {
				return true;
			}
			return MoodSwingTwo("crushed", chance2, "sad", chance3);
		}
		if (MoodSwingTwo("crushed", chance2, "sad", chance3)) {
			return true;
		}
		return MoodSwingTwo("scared", chance0, "terrified", chance1);
	}

	bool Mind::MoodSwingThree(std::string mood_swing1, float x1, std::string mood_swing2, float x2, std::string mood_swing3, float x3)  // 5929
	{
		if (x1 > x2 && x1 > x3) {  // mood 1 dominates
			if (x1 <= 0.0f) {
				return false;
			}
			if (MoodIs(mood_swing1)) {
				return true;  // no change
			} else if (RandomFloat() < x1) {
				set_mood(mood_swing1);
				return true;
			} else {
				return MoodSwingTwo(mood_swing2, x2, mood_swing3, x3);
			}
		} else if (x2 > x1 && x2 > x3) {  // mood 2 dominates
			if (x2 <= 0.0f) {
				return false;
			}
			if (MoodIs(mood_swing2)) {
				return true;  // no change
			} else if (RandomFloat() < x2) {
				set_mood(mood_swing2);
				return true;
			} else {
				return MoodSwingTwo(mood_swing1, x1, mood_swing3, x3);
			}
		} else {  // mood 3 dominates
			if (x3 <= 0.0f) {
				return false;
			}
			if (MoodIs(mood_swing3)) {
				return true;  // no change
			} else if (RandomFloat() < x3) {
				set_mood(mood_swing3);
				return true;
			} else {
				return MoodSwingTwo(mood_swing1, x1, mood_swing2, x2);
			}
		}
	}

	bool Mind::MoodSwingTwo(std::string mood_swing1, float chance1, std::string mood_swing2, float chance2)  // 5980
	{
		if (chance1 > chance2) {
			if (chance1 <= 0.0f) {
				return false;
			}
			if (MoodSwing(mood_swing1, chance1)) {
				return true;
			}
			return MoodSwing(mood_swing2, chance2);
		}
		if (chance2 <= 0.0f) {
			return false;
		}
		if (MoodSwing(mood_swing2, chance2)) {
			return true;
		}
		return MoodSwing(mood_swing1, chance1);
	}

	bool Mind::MoodSwing(std::string mood_swing, float chance)  // 6000
	{
		if (chance <= 0.0f) {
			return false;
		}
		if (MoodIs(mood_swing)) {
			return true;
		}
		const float x = RandomFloat();
		if (x < chance) {
			set_mood(mood_swing);
			return true;
		}
		return false;
	}

	void Mind::ChooseMoodChange()  // 6018
	{
		const Mood previous_mood = mood_;
		ChooseMoodSpontaneous(1.0f);
		if (mood_ != previous_mood) {
			return;
		}
		if (IsDevoted()) {
			set_mood(Mood::inlove);
			return;
		}
		if (!is_slave()) {
			set_mood(Mood::neutral);
			return;
		}
		// Look for mood with highest chance
		float chance_fear = chance_afraid_;
		if (chance_terrified_ > chance_afraid_) {
			chance_fear = chance_terrified_;
		}
		if (chance_scared_ > chance_afraid_) {
			chance_fear = chance_scared_;
		}
		float chance_anger = chance_angry_;
		if (chance_defiant_ > chance_anger) {
			chance_anger = chance_defiant_;
		}
		float chance_cry = chance_sad_;
		if (chance_crushed_ > chance_cry) {
			chance_cry = chance_crushed_;
		}
		float chance_shame = chance_ashamed_;
		if (chance_proud_ > chance_shame) {
			chance_shame = chance_proud_;
		}

		float chance_max = 0.0f;  // a Papyrus local starts at 0.0
		if (!IsAfraid()) {
			chance_max = chance_fear;
		}
		if (!IsAngry() && chance_anger > chance_max) {
			chance_max = chance_anger;
		}
		if (!IsSad() && chance_cry > chance_max) {
			chance_max = chance_cry;
		}
		// DoM bug, fixed: DoM tested IsAshamed() without "!" (the other three test "not already in that mood")
		if (!IsAshamed() && chance_shame > chance_max) {
			chance_max = chance_shame;
		}
		if (mood_ != Mood::shock && chance_shock_ > chance_max) {
			chance_max = chance_shock_;
		}
		if (mood_ != Mood::broken && chance_broken_ > chance_max) {
			chance_max = chance_broken_;
		}

		// Choose mood
		if (!IsAfraid() && chance_fear >= chance_max) {
			if (chance_afraid_ > chance_terrified_ && chance_afraid_ > chance_scared_) {
				set_mood(Mood::afraid);
				return;
			}
			if (chance_terrified_ > chance_afraid_ && chance_terrified_ > chance_scared_) {
				set_mood(Mood::terrified);
				return;
			}
			set_mood(Mood::scared);
			return;
		}
		if (!IsAngry() && chance_anger >= chance_max) {
			if (chance_angry_ > chance_defiant_) {
				set_mood(Mood::angry);
				return;
			}
			set_mood(Mood::defiant);
			return;
		}
		if (!IsSad() && chance_cry >= chance_max) {
			if (chance_sad_ > chance_crushed_) {
				set_mood(Mood::sad);
				return;
			}
			set_mood(Mood::crushed);
			return;
		}
		if (!IsAshamed() && chance_shame >= chance_max) {
			if (chance_ashamed_ > chance_proud_) {
				set_mood(Mood::ashamed);
				return;
			}
			set_mood(Mood::proud);
			return;
		}
		if (previous_mood != Mood::shock && chance_shock_ >= chance_max) {
			set_mood(Mood::shock);
			return;
		}
		if (previous_mood != Mood::broken && chance_broken_ >= chance_max) {
			set_mood(Mood::broken);
			return;
		}
		set_mood(Mood::neutral);
	}

	bool Mind::IsMoodSpontaneouslyPassive(float amount)  // 6121
	{
		const float chance = MOD_Manipulation() * amount;
		const float x = RandomFloat();
		if (x < chance) {
			return MoodSwingPassive(amount);
		}
		return false;
	}

	bool Mind::IsMoodSpontaneouslyActive(float amount)  // 6137
	{
		const float chance = MOD_Impatience() * amount;
		const float x = RandomFloat();
		if (x < chance) {
			return MoodSwingActive(amount);
		}
		return false;
	}

	bool Mind::IsMoodSpontaneouslyNeutral(float amount)  // 6152
	{
		if (is_slave()) {
			if (IsDevoted()) {
				amount *= 0.25f;
			} else {
				return false;
			}
		}
		const float chance = MOD_Inquisitiveness() * amount;
		const float x = RandomFloat();
		if (x < chance) {
			return MoodSwing("neutral", amount);
		}
		return false;
	}

	bool Mind::IsMoodSpontaneouslyCooperative(float amount)  // 6175
	{
		// For non slaves
		if (!is_slave()) {
			const float x0 = chance_charmed_ * amount;
			const float x1 = chance_inlove_ * amount;
			const float x2 = chance_loyal_ * amount;
			const float x3 = chance_happy_ * amount;
			bool        change_mood;
			if (x1 > x2) {
				change_mood = MoodSwingThree("happy", x3, "charmed", x0, "inlove", x1);
			} else {
				change_mood = MoodSwingThree("happy", x3, "charmed", x0, "loyal", x2);
			}
			if (change_mood) {
				return true;  // mood changed or stable
			}
			if (RandomFloat() < x0) {
				set_mood(Mood::charmed);
				return true;
			} else if (RandomFloat() < x3) {
				set_mood(Mood::happy);
				return true;
			} else if (RandomFloat() < chance_fine_ * amount) {
				set_mood(Mood::fine);
				return true;
			} else if (RandomFloat() < chance_neutral_ * amount) {
				set_mood(Mood::neutral);
				return true;
			}
		} else if (IsBrokenToObey()) {  // For broken slaves
			const float x0 = chance_charmed_ * amount;
			const float x1 = chance_happy_ * amount;
			const float x2 = chance_inlove_ * amount;
			if (x1 > x2 && x1 > x0 && RandomFloat() < x1) {
				set_mood(Mood::happy);
				return true;
			}
			const float x3 = chance_fine_ * amount;
			if (x0 > x2 && x0 > x3 && RandomFloat() < x0) {
				set_mood(Mood::charmed);
				return true;
			}
			const float x4 = chance_loyal_ * amount;
			if (x3 > x2 && x3 > x4 && RandomFloat() < x3) {
				set_mood(Mood::fine);
				return true;
			}
		}

		// Is there a chance for inlove/loyal/broken
		if (number_of_shock() != 0) {
			if (number_of_praise() != 0) {
				if (number_of_sex() != 0 || number_of_flatter() != 0) {
					const float x1 = chance_inlove_ * amount;
					const float x2 = chance_depressed_ * amount;
					const float x3 = chance_jealous_ * amount;
					const float x4 = chance_insecure_ * amount;
					bool        change_mood;
					if (x4 < x2 && x4 < x3) {
						change_mood = MoodSwingThree("inlove", x1, "depressed", x2, "jealous", x3);
					} else if (x3 < x2 && x3 < x4) {
						change_mood = MoodSwingThree("inlove", x1, "insecure", x4, "depressed", x2);
					} else {
						change_mood = MoodSwingThree("inlove", x1, "jealous", x3, "insecure", x4);
					}
					if (change_mood) {
						return true;  // mood changed or stable
					}
				}
				if (mood_ == Mood::loyal) {
					return true;  // no change
				} else if (RandomFloat() < (chance_loyal_ * amount)) {
					set_mood(Mood::loyal);
					return true;
				}
			}
			if (mood_ == Mood::broken) {
				return true;  // no change
			} else if (RandomFloat() < (chance_broken_ * amount)) {
				set_mood(Mood::broken);
				return true;
			}
		}
		// Is there a chance for shock
		float chance = MOD_Anxiety();
		if (RandomFloat() < chance) {  // chance for spontaneous shock
			if (RandomFloat() < (chance_shock_ * amount)) {
				if (mood_ == Mood::shock) {
					return true;  // no change
				}
				set_mood(Mood::shock);
				return true;
			}
		}
		// Is there a chance for happy
		chance = MOD_Forgiveness();
		if (is_slave() && !is_freed_slave()) {
			if (aa_is_trainer()) {
				chance = chance * 0.25f;
			} else {
				chance = chance * 0.1f;
			}
		}
		if (RandomFloat() < chance) {  // chance for being forgiving
			float x0 = chance_charmed_ * amount;
			float x3 = chance_happy_ * amount;
			if (is_slave() && !is_freed_slave()) {
				if (aa_is_trainer()) {
					x3 = x3 * 0.5f;
					x0 = x0 * 0.5f;
				} else {
					x3 = x3 * 0.2f;
					x0 = x0 * 0.2f;
				}
			}
			if (RandomFloat() < x0) {
				if (mood_ == Mood::charmed) {
					return true;  // no change
				}
				set_mood(Mood::charmed);
				return true;
			}
			if (RandomFloat() < x3) {
				if (mood_ == Mood::happy) {
					return true;  // no change
				}
				set_mood(Mood::happy);
				return true;
			}
			const float x4 = chance_fine_ * amount;
			if (RandomFloat() < x4) {
				if (mood_ == Mood::fine) {
					return true;  // no change
				}
				set_mood(Mood::fine);
				return true;
			}
		}
		return false;
	}

	void Mind::ChooseMoodSpontaneous(float amount)  // 6357
	{
		// 4 state of mind: neutral, active, passive, cooperative
		//### Cooperative moods
		if (IsMoodSpontaneouslyCooperative(amount)) {
			return;
		}

		//### Next moods are choosen according to personality

		//### Passive moods first - Easier to manipulate = +E -XCO MOD_Manipulation
		if (MOD_Manipulation() > MOD_Inquisitiveness() && MOD_Manipulation() > MOD_Impatience()) {
			if (IsMoodSpontaneouslyPassive(amount)) {  // 1xx
				return;
			}
			if (MOD_Impatience() > MOD_Inquisitiveness()) {
				if (IsMoodSpontaneouslyActive(amount)) {  // 12x
					return;
				}
				if (IsMoodSpontaneouslyNeutral(amount)) {  // 123
					return;
				}
			}
			if (IsMoodSpontaneouslyNeutral(amount)) {  // 13x
				return;
			}
			IsMoodSpontaneouslyActive(amount);  // 132
			return;
		}

		//### Active moods first - Impulsive response to agression = +E-A MOD_Impatience
		if (MOD_Impatience() > MOD_Inquisitiveness()) {
			if (IsMoodSpontaneouslyActive(amount)) {  // 2xx
				return;
			}
			if (MOD_Manipulation() > MOD_Inquisitiveness()) {
				if (IsMoodSpontaneouslyPassive(amount)) {  // 21x
					return;
				}
				if (IsMoodSpontaneouslyNeutral(amount)) {  // 213
					return;
				}
			}
			if (IsMoodSpontaneouslyNeutral(amount)) {  // 23x
				return;
			}
			IsMoodSpontaneouslyPassive(amount);  // 231
			return;
		}

		//### Neutral moods first - Resilience MOD_Inquisitiveness
		if (IsMoodSpontaneouslyNeutral(amount)) {  // 3xx
			return;
		}
		if (MOD_Manipulation() > MOD_Impatience()) {
			if (IsMoodSpontaneouslyPassive(amount)) {  // 31x
				return;
			}
			IsMoodSpontaneouslyActive(amount);  // 312
			return;
		}
		if (IsMoodSpontaneouslyActive(amount)) {  // 32x
			return;
		}
		IsMoodSpontaneouslyPassive(amount);  // 321
	}

	void Mind::ChooseMoodSpontaneousOnTick(float amount)  // 6442
	{
		if (mood_swing_ticks <= mood_swing_max) {
			return;
		}
		ChooseMoodSpontaneous(amount);
		mood_swing_ticks = 0;
	}

	// ============================================================================== event related mood change (6450)
	void Mind::MakeCry()  // 6452
	{
		if (IsFreePlayer()) {
			if (!core_bool("playerApplyTears")) {
				return;
			}
		}
		// if threatened not to cry
		if (WasWarned(4)) {  // "crying"
			// First try to swallow tears
			if (RandomFloat() < MOD_Prudence() * 0.5f) {
				aa_TryApplyTears();
				SetNextPunishmentReasonSilent(4);  // "crying"
				SetNextPraiseReasonSilent(4);      // "crying"
				if (actorType == 0) {
					SendNotificationAbuse(name + " bursts into tears");
				} else {
					SendNotificationAbuse(name + " is really sad");
				}
			} else {
				if (actorType == 0) {
					SendNotificationAbuse(name + " swallows " + actorPossessive + " tears");
				} else {
					SendNotificationAbuse(name + " is trying hard not be sad");
				}
			}
		} else {
			aa_TryApplyTears();
			SetNextPunishmentReasonSilent(4);  // "crying"
			SetNextPraiseReasonSilent(4);      // "crying"
		}
	}

	bool Mind::MakeMoodAfraid(float amount)  // 6485
	{
		const float chance1 = chance_afraid_;
		const float chance2 = chance_terrified_;
		const float chance3 = chance_scared_;
		if (chance1 > chance2 && chance1 > chance3) {
			if (RandomFloat() < chance1 * amount) {
				set_mood(Mood::afraid);
				return true;
			}
			return false;
		} else if (chance2 > chance3) {
			if (RandomFloat() < chance2 * amount) {
				set_mood(Mood::terrified);
				return true;
			}
			return false;
		} else if (RandomFloat() < chance3 * amount) {
			set_mood(Mood::scared);
			return true;
		}
		return false;
	}

	bool Mind::MakeMoodAngry(float amount)  // 6508
	{
		const float chance1 = chance_angry_;
		const float chance2 = chance_defiant_;
		if (chance1 > chance2) {
			if (RandomFloat() < chance1 * amount) {
				set_mood(Mood::angry);
				return true;
			}
			return false;
		} else if (RandomFloat() < chance2 * amount) {
			set_mood(Mood::defiant);
			return true;
		}
		return false;
	}

	bool Mind::MakeMoodSad(float amount)  // 6524
	{
		const float chance1 = chance_sad_;
		const float chance2 = chance_crushed_;
		if (chance1 > chance2) {
			if (RandomFloat() < chance1 * amount) {
				set_mood(Mood::sad);
				return true;
			}
			return false;
		} else if (RandomFloat() < chance2 * amount) {
			set_mood(Mood::crushed);
			return true;
		}
		return false;
	}

	bool Mind::MakeMoodAshamed(float amount)  // 6540
	{
		const float chance1 = chance_ashamed_;
		const float chance2 = chance_proud_;
		if (chance1 > chance2) {
			if (RandomFloat() < chance1 * amount) {
				set_mood(Mood::ashamed);
				return true;
			}
			return false;
		} else if (RandomFloat() < chance2 * amount) {
			set_mood(Mood::proud);
			return true;
		}
		return false;
	}

	bool Mind::MakeStopPose()  // 6556
	{
		if (WillObey(15, 21, 22, 1.0f, false)) {  // no message
			return false;
		}
		float base_chance;
		if (drunk_level_ >= 3) {
			base_chance = (1.0f - (pose_training() / 100.0f));
		} else {
			base_chance = StopOrderMoodBase(pose_training());
			if (base_chance == 0.0f) {  // Will not stop
				return false;
			}
		}
		if (aa_has_leash() || aa_is_leashed()) {
			base_chance *= 0.2f;
		}
		if (aa_has_collar() || aa_has_device()) {
			base_chance *= 0.5f;
		}
		const float sub_chance = ChanceRangeLow(humiliation());
		float       chance = base_chance * sub_chance * chance_recently_punished_inverted_;
		chance += static_cast<float>(drunk_level_) * 0.1f;
		const bool was_warned = WasWarned(15);  // "didnt pose"
		if (was_warned) {
			chance *= (1.0f - MOD_Fearfulness() * 0.5f);
		}

		const float x = RandomFloat();
		if (x < chance) {
			if (was_warned) {
				chance = chance * (1.0f - MOD_Fearfulness());
				if (x < chance) {
					MakeAngryFor(2.0f);
					return true;
				} else {
					MakeAfraidFor(2.0f);
					SendNotificationAbuse(name + " keeps posing, scared of being punished");
					return false;
				}
			} else {
				MakeAngryFor(5.0f);
				return true;
			}
		}
		return false;
	}

	bool Mind::MakeStopWait()  // 6658
	{
		if (timer_obedient > 0) {
			return false;
		}
		float base_chance = StopWaitingMoodBase();
		if (base_chance == 0.0f) {
			return false;
		}
		if (aa_has_cuffs_back() || aa_has_cuffs_boxtied()) {
			base_chance *= 0.1f;
		} else if (aa_has_cuffs_front() || aa_has_cuffs_crossed()) {
			base_chance *= 0.3f;
		}
		if (aa_has_leash() || aa_is_leashed()) {
			base_chance *= 0.2f;
		}
		if (aa_has_collar() || aa_has_device()) {
			base_chance *= 0.5f;
		}
		const float res_chance = ChanceRangeLow(resignation());
		const float psh_chance = chance_recently_punished_inverted_;
		const float chance = base_chance * res_chance * psh_chance;

		const float x = RandomFloat();
		if (x < chance) {
			MakeAngryFor(2.0f);
			return true;
		}
		return false;
	}

	bool Mind::MakeStopWork()  // 6692
	{
		if (timer_obedient > 0) {
			return false;
		}
		float base_chance = StopOrderMoodBase(work_training());
		if (base_chance == 0.0f) {
			return false;
		}
		if (aa_has_leash() || aa_is_leashed()) {
			base_chance *= 0.2f;
		}
		if (aa_has_collar() || aa_has_device()) {
			base_chance *= 0.5f;
		}
		const float res_chance = ChanceRangeLow(resignation());
		const float psh_chance = chance_recently_punished_inverted_;
		const float chance = base_chance * res_chance * psh_chance;

		const float x = RandomFloat();
		if (x < chance) {
			MakeAngryFor(2.0f);
			return true;
		}
		return false;
	}

	bool Mind::MakeBreakTieup()  // 6721
	{
		if (timer_obedient > 0) {
			return false;
		}
		float base_chance = StopOrderMoodBase(submission());
		if (base_chance == 0.0f) {
			return false;
		}
		if (aa_has_leash() || aa_is_leashed()) {
			base_chance *= 0.2f;
		}
		if (aa_has_collar() || aa_has_device()) {
			base_chance *= 0.5f;
		}
		const float res_chance = ChanceRangeLow(resignation());
		const float psh_chance = chance_recently_punished_inverted_;
		const float chance = base_chance * res_chance * psh_chance;

		const float x = RandomFloat();
		if (x < chance) {
			MakeAngryFor(2.0f);
			return true;
		}
		return false;
	}

	bool Mind::MakeBreakRestraint(float restraintModifier)  // 6750
	{
		if (timer_obedient > 0) {
			return false;
		}
		const float baseValue = BreakRestraintMoodBase();
		const float chance = (baseValue * (chance_recently_punished_inverted_ + RandomFloat() - 0.5f));
		const float smartModifier = (0.5f + (100.0f - PRISM_Smartness()) / 100.0f) * restraintModifier;
		if (chance > smartModifier) {
			MakeAngryFor(10.0f);
			return true;
		}
		return false;
	}

	bool Mind::MakeAngryForFriend(float base_amount)  // 6831
	{
		if (IsDevoted()) {
			return false;
		} else if (aa_is_running_away()) {
			IncreaseAngerForFriend(base_amount);
			if (!IsAngry()) {
				if (MakeAngryForInjustice()) {
					return true;
				}
				return false;
			}
			return true;
		} else if (IsBrokenToObey()) {
			if (RandomFloat() < MOD_Discipline()) {
				SendNotificationAbuse(name + " remembers " + GetOwnerPossessive() + " warning and tries to control " + actorPossessive + " rage");
				TrainAnger(base_amount);
			}
			return false;
		} else if (warn_punishment_reason_ == 12) {  // "being angry"
			if (RandomFloat() < MOD_Discipline()) {
				SendNotificationAbuse(name + " remembers " + GetOwnerPossessive() + " warning and tries to control " + actorPossessive + " rage");
				TrainAnger(base_amount);
				return false;
			} else if (RandomFloat() * 0.75f < MOD_Forgiveness()) {
				SetNextPunishmentReasonSilent(12);  // "being angry"
			} else {
				return false;
			}
		} else if (RandomFloat() * 0.75f < MOD_Forgiveness()) {
			SetNextPunishmentReasonSilent(12);  // "being angry"
		}

		IncreaseAngerForFriend(base_amount);
		if (!IsAngry()) {
			if (MakeAngryForInjustice()) {
				return true;
			}
			return false;
		}
		return true;
	}

	void Mind::MakeFlatteredForGreed(float base_amount)  // 6873
	{
		if (promiseOath == "money") {
			set_promise_kept(promise_kept() + static_cast<int>(base_amount));
			base_amount *= 2.0f;
		}
		if (!core_bool("greedToggle")) {
			return;
		}
		if (is_player_actor()) {
			return;
		}
		if (!IsBrainwashed()) {
			if (MOD_Greed() < 0.34f) {
				base_amount *= 0.5f;
			}
		}
		if (IsInLove()) {
			base_amount *= 2.0f;
		}
		TrainForGreed(base_amount);
		if (!is_player_actor()) {
			SendNotificationAbuse(name + "'s eyes light up as " + actorPronoun + " looks at " + actorPossessive + " new jewelry");
		}
		if (IsAngry()) {
			RecoverFrom();
		} else if (IsSad()) {
			RecoverFrom();
		}
	}

	void Mind::MakeAngryForTaken(float base_amount)  // 6903
	{
		if (promiseOath == "money") {
			set_promise_kept(promise_kept() - static_cast<int>(base_amount));
			base_amount *= 2.0f;
		}
		if (!core_bool("greedToggle")) {
			return;
		}
		if (is_player_actor()) {
			return;
		}
		if (aa_is_running_away()) {
			IncreaseAngerForGreed(base_amount);
			if (!IsAngry()) {
				MakeAngryForGreed();
			}
			return;
		} else if (warn_punishment_reason_ == 12) {  // "being angry"
			if (RandomFloat() < MOD_Discipline()) {
				SendNotificationAbuse(name + " remembers " + GetOwnerPossessive() + " warning and tries to control " + actorPossessive + " rage");
				base_amount = base_amount * 0.1f;
			} else {
				SetNextPunishmentReasonSilent(12);  // "being angry"
			}
		} else {
			SetNextPunishmentReasonSilent(12);  // "being angry"
		}
		IncreaseAngerForGreed(base_amount);
		SendNotificationAbuse(name + " looks upset about what " + GetOwnerPronoun() + " took from " + actorObjective);
		if (!IsAngry()) {
			MakeAngryForGreed();
		}
	}

	bool Mind::MakeAngryForGreed()  // 6937
	{
		if (!core_bool("greedToggle")) {
			return false;
		}
		const float chance = ChanceAngryForGreed();  // no caching because used only on inventory open
		if (RandomFloat() < chance) {
			if (chance_angry_ > chance_defiant_) {
				set_mood(Mood::angry);
			} else {
				set_mood(Mood::defiant);
			}
			return true;
		}
		return false;
	}

	void Mind::MakeAngryFor(float base_amount)  // 6982
	{
		if (IsDevoted()) {
			if (anger_training() < 100.0f) {
				if (is_slave()) {
					SendNotificationAbuse(name + " wants to be a good slave and tries to control " + actorPossessive + " rage");
				} else {
					SendNotificationAbuse(name + " wants to be the perfect slaver and tries to control " + actorPossessive + " rage");
				}
				TrainAnger(base_amount);
			}
			return;
		} else if (aa_is_running_away()) {
			IncreaseAnger(base_amount);
			if (!IsAngry()) {
				MakeAngryForUnfairness();  // chance to change mood to angry
			}
			return;
		} else if (IsBrokenToObey()) {
			if (RandomFloat() < MOD_Discipline()) {
				if (is_slave()) {
					SendNotificationAbuse(name + " tries hard to be a good slave and control " + actorPossessive + " rage");
				} else {
					SendNotificationAbuse(name + " tries hard to be the perfect slaver and control " + actorPossessive + " rage");
				}
				TrainAnger(base_amount);
			}
			return;
		} else if (warn_punishment_reason_ == 12) {  // "being angry"
			if (RandomFloat() < MOD_Discipline()) {
				SendNotificationAbuse(name + " remembers " + GetOwnerPossessive() + " warning and tries to control " + actorPossessive + " rage");
				TrainAnger(base_amount);
				return;
			} else if (RandomFloat() * 0.75f < MOD_Forgiveness()) {
				SetNextPunishmentReasonSilent(12);  // "being angry"
			} else {
				return;
			}
		} else if (RandomFloat() * 0.75f < MOD_Forgiveness()) {
			SetNextPunishmentReasonSilent(12);  // "being angry"
		}

		IncreaseAnger(base_amount);
		if (!IsAngry()) {
			MakeAngryForUnfairness();  // chance to change mood to angry
		}
	}

	void Mind::MakeAshamedFor(float base_amount)  // 7029
	{
		if (mood_ != Mood::ashamed && !IsBrokenToObey()) {
			MakeAshamed();
		}

		if (mood_ == Mood::ashamed) {
			if (aa_is_in_city()) {
				base_amount *= 2.0f;
				SendNotificationAbuse(name + " feels ashamed being in a public place");
			}
		}

		set_number_of_shame(number_of_shame() + 1);
		TrainHumiliation(base_amount);

		if (aa_canIdle()) {
			TryCoverSelf();
		}
	}

	bool Mind::MakeSadForFriend(float base_amount)  // 7065
	{
		if (IsDevoted()) {
			SendNotificationAbuse(name + " remembers " + GetOwnerPossessive() + " warning and cools down");
			base_amount = base_amount * 0.1f;
		}
		TrainResignation(MOD_Empathy() * base_amount);
		if (!IsSad()) {
			if (MakeSadForInjustice()) {
				return true;
			}
			return false;
		}
		return true;
	}

	void Mind::MakeSadFor(float base_amount)  // 7112
	{
		if (!IsSad() && !IsBrokenToObey()) {
			MakeSadForUnfairness();
		}

		if (IsSad()) {
			if (aa_is_in_dungeon()) {
				base_amount *= 1.5f;
				SendNotificationAbuse(name + " is downhearted being in such a sinister place");
			}
		}

		TrainResignation(base_amount);
	}

	void Mind::MakeAfraidFor(float base_amount)  // 7127
	{
		if (!IsAfraid() && !IsBrokenToObey()) {
			MakeAfraid();
		}

		if (IsAfraid()) {
			if (aa_is_in_dungeon()) {
				base_amount *= 1.5f;
				SendNotificationAbuse(name + " is horrified being in such a chilling place");
			}
		}

		TrainFear(base_amount);
	}

	float Mind::GetPersonalityCheck(Mind* akOther)  // 7152
	{
		if (!akOther) {
			return 0.0f;  // Papyrus: a None mind makes every read fail (error); no caller passes one here
		}
		// Personality check between two NPC to see if they match as friends (no physical traits)
		float x;
		x = 100.0f - std::abs(HEXACO_Honesty() - akOther->HEXACO_Honesty());                   // same attract
		x = x + std::abs(HEXACO_Emotionality() - akOther->HEXACO_Emotionality());              // diff attract
		x = x + std::abs(HEXACO_eXtraversion() - akOther->HEXACO_eXtraversion());              // diff attract
		x = x + HEXACO_Agreeableness() + akOther->HEXACO_Agreeableness();                     // kindness as bonus
		x = x + 50.0f - std::abs(std::abs(50.0f - HEXACO_Conscientiousness()) - std::abs(50.0f - akOther->HEXACO_Conscientiousness()));  // opposite attracts
		x = x + 100.0f - std::abs(HEXACO_Openness() - akOther->HEXACO_Openness());             // same attract
		x = x / 600.0f;

		// Extra checks have less impact
		float y;
		y = std::abs(PRISM_Boldness() - akOther->PRISM_Boldness());                  // diff attract
		y = y + 100.0f - std::abs(PRISM_Smartness() - akOther->PRISM_Smartness());   // same attract
		y = y / 200.0f;
		return x + y * 0.1f;
	}

	// ============================================================================== mood chance functions (7177)
	void Mind::SetChanceRunAway()  // 7180
	{
		chance_runaway_ = ChanceRunAway();
	}

	float Mind::GetChanceRunAway()  // 7183
	{
		chance_runaway_ = ChanceRunAway();
		return chance_runaway_;
	}

	float Mind::ChanceRunAway()  // 7187
	{
		if (!is_slave() || is_player_actor()) {
			return 0.0f;
		}
		if (!is_player_slave()) {
			return 0.0f;
		}
		float base_chance = RunAwayMoodBase();
		if (base_chance == 0.0f) {
			return 0.0f;
		}
		if (drunk_level_ > 3 || IsPassedOut()) {
			return 0.0f;
		}
		// Drunk people won't often decide to runaway by themselves
		if (drunk_level_ > 0) {
			base_chance = base_chance * (1.0f - (0.2f * static_cast<float>(drunk_level_)));
		}
		if (aa_has_leash()) {
			base_chance = base_chance * 0.75f;
		}
		if (aa_has_blindfold()) {
			base_chance = base_chance * 0.33f;
		} else if (aa_has_device() || aa_has_cuffs_back() || aa_has_cuffs_boxtied()) {
			base_chance = base_chance * 0.66f;
		} else if (aa_has_collar() || aa_has_cuffs_front() || aa_has_cuffs_crossed()) {
			base_chance = base_chance * 0.84f;
		}
		if (aa_has_weapon_value() > 0.0f) {
			base_chance = base_chance * (1.0f + 0.02f * aa_has_weapon_value());
		} else if (aa_has_weapon_in_inventory()) {
			base_chance = base_chance * 1.04f;
		}
		if (aa_has_armor_value() > 0.0f) {
			base_chance = base_chance * (1.0f + 0.02f * aa_has_armor_value());
		} else if (aa_has_armor_in_inventory() || aa_has_shield_in_inventory()) {
			base_chance = base_chance * 1.04f;
		}
		if (number_of_capturedslaves() > 0) {
			const int nc = number_of_capturedslaves();
			base_chance = base_chance / (1.0f + static_cast<float>(nc) / 32.0f);
		}

		const float sub_chance = ChanceRangeLow(resignation(), 0.0f, core_num("runAwayValue"));
		const float rec_chance = chance_recently_punished_inverted_;
		float       chance = base_chance * sub_chance * rec_chance;
		if (WasWarned(25)) {  // "running away"
			chance *= (1.0f - MOD_Fearfulness() * 0.5f);
		}
		return chance;
	}

	void Mind::SetChanceRunAwayGang()  // 7254
	{
		chance_runaway_gang_ = ChanceRunAwayGang();
	}

	float Mind::GetChanceRunAwayGang()  // 7257
	{
		chance_runaway_gang_ = ChanceRunAwayGang();
		return chance_runaway_gang_;
	}

	float Mind::ChanceRunAwayGang()  // 7261
	{
		if (!is_slave() || is_player_actor()) {
			return 0.0f;
		}
		if (!is_player_slave()) {
			return 0.0f;
		}
		if (!aa_canMove()) {
			return 0.0f;
		}
		float base_chance = RunAwayMoodBase();
		if (base_chance == 0.0f) {
			return 0.0f;
		}
		if (drunk_level_ > 3 || IsPassedOut()) {
			return 0.0f;
		}
		// Drunk people might stupidly follow their friends
		if (drunk_level_ > 0) {
			base_chance = 0.1f + base_chance / (1.0f - (0.2f * static_cast<float>(drunk_level_)));
		}
		if (aa_has_leash()) {
			base_chance = base_chance * 0.88f;
		}
		if (aa_has_blindfold()) {
			base_chance = base_chance * 0.50f;
		} else if (aa_has_device() || aa_has_cuffs_back() || aa_has_cuffs_boxtied()) {
			base_chance = base_chance * 0.84f;
		} else if (aa_has_collar() || aa_has_cuffs_front() || aa_has_cuffs_crossed()) {
			base_chance = base_chance * 0.92f;
		}
		if (aa_has_weapon_value() > 0.0f) {
			base_chance = base_chance * (1.0f + 0.04f * aa_has_weapon_value());
		} else if (aa_has_weapon_in_inventory()) {
			base_chance = base_chance * 1.04f;
		}
		if (aa_has_armor_value() > 0.0f) {
			base_chance = base_chance * (1.0f + 0.04f * aa_has_armor_value());
		} else if (aa_has_armor_in_inventory() || aa_has_shield_in_inventory()) {
			base_chance = base_chance * 1.04f;
		}

		const float sub_chance = (base_chance * ChanceRangeLow(resignation(), 0.0f, core_num("runAwayValue")));
		const float recent_chance = (sub_chance * chance_recently_punished_inverted_);
		// Basic chance is increased by a factor X as friend is already running away
		float chance = recent_chance;
		if (WasWarned(25)) {  // "running_away"
			chance *= (1.0f - MOD_Fearfulness() * 0.5f);
		}
		return chance;
	}

	float Mind::ChanceCallForHelp()  // 7321
	{
		if (!is_slave() || is_player_actor()) {
			return 0.0f;
		}
		if (!is_player_slave()) {
			return 0.0f;
		}
		float base_chance = CallForHelpMoodBase();
		if (base_chance == 0.0f) {
			return 0.0f;
		}
		if (drunk_level_ > 3 || IsPassedOut()) {
			return 0.0f;
		}
		if (drunk_level_ > 0) {
			base_chance = base_chance * (1.0f - (0.2f * static_cast<float>(drunk_level_)));
		}
		base_chance = base_chance * (0.1f + 0.2f * (5.0f - MOD_Naivety()));
		if (!aa_is_bounded()) {
			if (aa_has_weapon_value() > 0.0f) {
				base_chance = base_chance * (1.0f + 0.02f * aa_has_weapon_value());
			} else if (aa_has_weapon_in_inventory()) {
				base_chance = base_chance * 1.02f;
			}
		}
		if (aa_is_naked()) {
			base_chance = base_chance * 0.75f;
		}
		if (aa_has_armor_value() > 0.0f) {
			base_chance = base_chance * (1.0f + 0.02f * aa_has_armor_value());
		} else if (aa_has_armor_in_inventory() || aa_has_shield_in_inventory()) {
			base_chance = base_chance * 1.02f;
		}
		if (aa_is_in_city()) {
			base_chance += 0.25f;
		}
		return base_chance;
	}

	float Mind::ChanceAngryForGreed()  // 7365
	{
		float base_chance = MOD_Criminality();
		if (base_chance < 0.34f) {
			return 0.0f;
		} else if (base_chance > 0.66f) {  // Sensitive to anger
			base_chance = base_chance * 1.2f;
		}
		if (aa_has_weapon_value() > 0.0f) {
			base_chance = base_chance * (1.0f + 0.01f * aa_has_weapon_value());
		} else if (aa_has_weapon_in_inventory()) {
			base_chance = base_chance * 1.01f;
		}
		const float modifier = MOD_Greed() * ChanceRangeLow(submission(), 50.0f, 100.0f) / 5.0f;
		const float chance = base_chance * modifier * (1.0f - (anger_training() / 100.0f));
		return chance;
	}

	float Mind::ChanceDecayOverTime(float time, float half_life, float max_val, float min_val)  // 7386
	{
		return ((max_val - min_val) / ((time / half_life) + 1.0f)) + min_val;
	}

	float Mind::ChanceRangeHigh(float stat, float stat_min, float stat_max)  // 7390
	{
		float chance_multiplier = PDiv(stat - stat_min, stat_max - stat_min);
		if (chance_multiplier > 1.0f) {
			chance_multiplier = 1.0f;
		} else if (chance_multiplier < 0.0f) {
			chance_multiplier = 0.0f;
		}
		return chance_multiplier;
	}

	float Mind::ChanceRangeLow(float stat, float stat_min, float stat_max)  // 7401
	{
		// the divisor is 0 only when the RunAwayValue setting is 0
		float chance_multiplier = PDiv(stat_max - stat, stat_max - stat_min);
		if (chance_multiplier > 1.0f) {
			chance_multiplier = 1.0f;
		} else if (chance_multiplier < 0.0f) {
			chance_multiplier = 0.0f;
		}
		return chance_multiplier;
	}

	// ============================================================================== mood chance values (7412)
	void Mind::SetChanceHappy()  // 7417
	{
		chance_happy_ = ChanceHappy();
		chance_fine_ = chance_happy_ * 4.0f + 0.04f;
		chance_neutral_ = chance_happy_ * 10.0f + 0.1f;
	}

	float Mind::GetChanceHappy()  // 7422
	{
		SetChanceHappy();
		return chance_happy_;
	}

	float Mind::ChanceHappy()  // 7426
	{
		if (is_slave() && !is_freed_slave_) {
			return 0.0f;
		}
		float base_chance = MOD_SelfEsteem();
		if (aa_has_weapon_value() > 0.0f) {
			base_chance = base_chance + 0.02f * aa_has_weapon_value();
		} else if (aa_has_weapon_in_inventory()) {
			base_chance = base_chance + 0.02f;
		}
		if (aa_is_bounded()) {
			base_chance = base_chance * 0.34f;
		}
		if (is_freed_slave()) {
			base_chance = base_chance * 1.5f;
		}

		const int   rank = GetRelationshipRankPlayer();
		const float chance_rel = 1.0f + static_cast<float>(rank) * 0.05f;

		// Number of times
		const float nf = static_cast<float>(number_of_flatter()) * MOD_Appreciation() / 10.0f;
		const float np = static_cast<float>(number_of_praise()) * MOD_Manipulation() / 15.0f;
		const float ny = static_cast<float>(number_of_chat_feelings() + number_of_chat_personality()) * MOD_Empathy() / 20.0f;
		float       ns = static_cast<float>(number_of_trainee()) * (MOD_Intimidate() - 0.66f);
		float       nt = static_cast<float>(number_of_trainer()) * (MOD_Criminality() - 0.66f);
		float       nc = static_cast<float>(number_of_capturedslaves() + number_of_whoredslaves()) * (MOD_Resentment() - 0.66f);
		float       na = static_cast<float>(number_of_soldslaves() + number_of_boughtslaves() + number_of_ransomedslaves()) * (MOD_Controller() - 0.66f);
		float       nb = static_cast<float>(number_of_brokenslaves()) * (MOD_Insensitivity() - 0.66f);
		const float no = static_cast<float>(number_of_orgasm()) * MOD_Orgasm() / 3.0f;

		if (ns < 0.0f) {
			ns = 0.0f;
		}
		if (nt < 0.0f) {
			nt = 0.0f;
		}
		if (nc < 0.0f) {
			nc = 0.0f;
		}
		if (na < 0.0f) {
			na = 0.0f;
		}
		if (nb < 0.0f) {
			nb = 0.0f;
		}

		const float modevents1 = (np + ny + nf + no);
		const float modevents2 = (ns + nt + nc + na + nb);
		// happy because of relation to player or because of job
		float chance = base_chance * chance_rel * ((modevents1 + anger_training() / 200.0f) + (modevents2 + skill_predator() / 200.0f));
		if (aa_has_jewelry_value() > 0.0f && chance > 0.34f) {
			chance = chance * (1.0f + 0.01f * aa_has_jewelry_value() * MOD_Greed());
		}
		if (aa_has_gold_value() > 0.0f && chance > 0.50f) {
			chance = chance * (1.0f + 0.0002f * aa_has_gold_value() * MOD_Greed());  // 0.01/50.0
		}
		return chance;
	}

	void Mind::SetChanceAngry()  // 7490
	{
		chance_angry_ = ChanceAngry();
	}

	float Mind::GetChanceAngry()  // 7493
	{
		chance_angry_ = ChanceAngry();
		return chance_angry_;
	}

	float Mind::ChanceAngry()  // 7497
	{
		float base_chance = MOD_Impatience();
		if (base_chance < 0.34f) {
			return 0.0f;
		} else if (base_chance > 0.66f) {  // Sensitive to anger
			base_chance = base_chance * 1.2f;
		}
		if (aa_has_weapon_value() > 0.0f) {
			base_chance = base_chance + 0.02f * aa_has_weapon_value();
		} else if (aa_has_weapon_in_inventory()) {
			base_chance = base_chance + 0.02f;
		}
		if (aa_is_bounded() || is_freed_slave()) {
			base_chance = base_chance * 0.66f;
		}
		const float chance = base_chance * (1.0f - (anger_training() / 100.0f));
		return chance;
	}

	void Mind::SetChanceAngryForUnfairness()  // 7521
	{
		chance_angry_for_unfairness_ = ChanceAngryForUnfairness();
	}

	float Mind::ChanceAngryForUnfairness()  // 7524 - jealousy anger
	{
		float base_chance = MOD_Dependence();
		if (base_chance < 0.34f) {
			return 0.0f;
		} else if (base_chance > 0.66f) {  // Sensitive to anger
			base_chance = base_chance * 1.2f;
		}
		if (aa_has_weapon_value() > 0.0f) {
			base_chance = base_chance * (1.0f + 0.02f * aa_has_weapon_value());
		} else if (aa_has_weapon_in_inventory()) {
			base_chance = base_chance * 1.02f;
		}
		const float modifier = MOD_Resentment() * ChanceRangeLow(resignation(), 50.0f, 100.0f);
		const float chance = base_chance * modifier * (1.0f - (anger_training() / 100.0f));
		return chance;
	}

	void Mind::SetChanceAngryForInjustice()  // 7546
	{
		chance_angry_for_injustice_ = ChanceAngryForInjustice();
	}

	float Mind::ChanceAngryForInjustice()  // 7549 - empathetic anger
	{
		float base_chance = MOD_Empathy();
		if (base_chance < 0.34f) {
			return 0.0f;
		} else if (base_chance > 0.66f) {  // Sensitive to anger
			base_chance = base_chance * 1.2f;
		}
		if (aa_has_weapon_value() > 0.0f) {
			base_chance = base_chance * (1.0f + 0.02f * aa_has_weapon_value());
		} else if (aa_has_weapon_in_inventory()) {
			base_chance = base_chance * 1.02f;
		}
		const float modifier = MOD_Inquisitiveness() * ChanceRangeLow(resignation(), 50.0f, 100.0f);
		const float chance = base_chance * modifier * (1.0f - (anger_training() / 100.0f));
		return chance;
	}

	void Mind::SetChanceDefiant()  // 7571
	{
		chance_defiant_ = ChanceDefiant();
	}

	float Mind::GetChanceDefiant()  // 7574
	{
		chance_defiant_ = ChanceDefiant();
		return chance_defiant_;
	}

	float Mind::ChanceDefiant()  // 7578 - defiant = anger
	{
		float base_chance = MOD_Inquisitiveness();
		if (base_chance < 0.34f) {  // Resistant to anger
			return 0.0f;
		} else if (base_chance > 0.66f) {  // Sensitive to anger
			base_chance = base_chance * 1.2f;
		}
		if (aa_has_weapon_value() > 0.0f) {
			base_chance = base_chance + 0.02f * aa_has_weapon_value();
		} else if (aa_has_weapon_in_inventory()) {
			base_chance = base_chance + 0.02f;
		}
		if (aa_is_bounded() || is_freed_slave()) {
			base_chance = base_chance * 0.66f;
		}
		const float ndays = timer_for_enslaved();  // timer is in days
		float       enslaved_malus;
		const float div = ndays * MOD_Authority();
		if (div > 1.0f && ndays > 1.0f) {
			enslaved_malus = 1.0f + 0.2f / div;
			if (enslaved_malus > 2.0f) {
				enslaved_malus = 2.0f;
			}
		} else {
			enslaved_malus = 1.0f;
		}

		const float chance = base_chance * (0.2f + anger_training() / 80.0f) * (1.0f - respect_training() / 120.0f) * enslaved_malus;
		return chance;
	}

	void Mind::SetChanceAfraid()  // 7615
	{
		chance_afraid_ = ChanceAfraid();
		SetChanceAfraidSpontaneous();
	}

	float Mind::GetChanceAfraid()  // 7619
	{
		chance_afraid_ = ChanceAfraid();
		return chance_afraid_;
	}

	float Mind::ChanceAfraid()  // 7623 - afraid = fear - sorrow
	{
		float base_chance = MOD_Fearfulness();
		if (MOD_Prudence() > 0.5f) {
			base_chance -= MOD_Prudence() - 0.5f;
		} else {
			base_chance += 0.5f - MOD_Prudence();
		}
		if (base_chance < 0.34f) {  // Resistant to fear of danger
			return 0.0f;
		} else if (base_chance > 0.66f) {  // Sensitive to fear
			base_chance = base_chance * 1.2f;
		}
		if (aa_has_armor_value() > 0.0f) {
			base_chance = base_chance * (1.0f - (0.01f * aa_has_armor_value()));
		} else if (aa_has_armor_in_inventory() || aa_has_shield_in_inventory()) {
			base_chance = base_chance * 0.98f;
		}
		if (!aa_is_bounded()) {
			if (aa_has_weapon_value() > 0.0f) {
				base_chance = base_chance * (1.0f - (0.02f * aa_has_weapon_value()));
			} else if (aa_has_weapon_in_inventory()) {
				base_chance = base_chance * 0.99f;
			}
		}

		if (aa_is_in_dungeon()) {
			base_chance = base_chance * 1.2f;
		}
		if (aa_is_bounded()) {
			base_chance += 0.2f;
		}
		float enslaved_bonus = 1.0f;
		if (MOD_Discipline() >= 1.0f) {
			const float ndays = timer_for_enslaved();  // timer is in days
			enslaved_bonus = 1.0f + 0.1f * ndays * MOD_Discipline();
			if (enslaved_bonus > 2.0f) {
				enslaved_bonus = 2.0f;
			}
		}

		const float chance = base_chance * (1.0f - fear_training() / 100.0f) * enslaved_bonus;
		return chance;
	}

	void Mind::SetChanceAfraidSpontaneous()  // 7678
	{
		chance_afraid_spontaneous_ = chance_afraid_ * ChanceRangeLow(fear_training(), 0.0f, 100.0f);
	}

	void Mind::SetChanceScared()  // 7683
	{
		chance_scared_ = ChanceScared();
	}

	float Mind::GetChanceScared()  // 7686
	{
		chance_scared_ = ChanceScared();
		return chance_scared_;
	}

	float Mind::ChanceScared()  // 7690 - scared = fear
	{
		float base_chance = MOD_Fearfulness();
		if (base_chance < 0.34f) {  // Resistant to fear
			return 0.0f;
		} else if (base_chance > 0.66f) {  // Sensitive to fear
			base_chance = base_chance * 1.2f;
		}

		if (aa_has_armor_value() > 0.0f) {
			base_chance = base_chance * (1.0f - (0.01f * aa_has_armor_value()));
		} else if (aa_has_armor_in_inventory() || aa_has_shield_in_inventory()) {
			base_chance = base_chance * 0.99f;
		}
		if (!aa_is_bounded()) {
			if (aa_has_weapon_value() > 0.0f) {
				base_chance = base_chance * (1.0f - (0.02f * aa_has_weapon_value()));
			} else if (aa_has_weapon_in_inventory()) {
				base_chance = base_chance * 0.98f;
			}
		}
		if (aa_is_in_dungeon()) {
			base_chance = base_chance * 1.2f;
		}
		if (aa_is_bounded()) {
			base_chance += 0.2f;
		}

		const float chance = base_chance * (0.2f + fear_training() / 80.0f) * (1.0f - resignation() / 120.0f);
		return chance;
	}

	void Mind::SetChanceTerrified()  // 7729
	{
		chance_terrified_ = ChanceTerrified();
	}

	float Mind::GetChanceTerrified()  // 7732
	{
		chance_terrified_ = ChanceTerrified();
		return chance_terrified_;
	}

	float Mind::ChanceTerrified()  // 7736 - terrified = fear + sorrow
	{
		float base_chance = MOD_Fearfulness();
		if (MOD_Prudence() > 0.5f) {
			base_chance += MOD_Prudence() - 0.5f;
		} else {
			base_chance -= 0.5f - MOD_Prudence();
		}
		if (base_chance < 0.34f) {  // Resistant to terror
			return 0.0f;
		} else if (base_chance > 0.66f) {  // Sensitive to fear
			base_chance = base_chance * 1.2f;
		}

		if (aa_is_in_dungeon()) {
			base_chance = base_chance * 1.2f;
		}

		const float chance = base_chance * (1.0f - fear_training() / 100.0f) * (1.0f - humiliation() / 200.0f);
		return chance;
	}

	void Mind::SetChanceCrushed()  // 7763
	{
		chance_crushed_ = ChanceCrushed();
	}

	float Mind::GetChanceCrushed()  // 7767
	{
		chance_crushed_ = ChanceCrushed();
		return chance_crushed_;
	}

	float Mind::ChanceCrushed()  // 7771
	{
		if (!is_slave()) {
			return 0.0f;
		}
		if (is_player_actor() && !core_bool("playerCanCryToggle")) {
			return 0.0f;
		}
		float base_chance = MOD_Prudence();
		if (MOD_Discipline() > 0.5f) {
			base_chance -= MOD_Discipline() - 0.5f;
		} else {
			base_chance += 0.5f - MOD_Discipline();
		}
		if (base_chance < 0.34f) {  // Resistant to sorrow
			return 0.0f;
		} else if (base_chance > 0.66f) {  // Sensitive to sorrow
			base_chance = base_chance * 1.2f;
		}
		if (aa_is_in_city()) {
			base_chance = base_chance * 1.2f;
		}
		if (aa_is_in_dungeon()) {
			base_chance = base_chance * 1.2f;
		}

		const float chance = base_chance * (1.0f - resignation() / 100.0f);
		return chance;
	}

	void Mind::SetChanceSad()  // 7805
	{
		chance_sad_ = ChanceSad();
	}

	float Mind::GetChanceSad()  // 7808
	{
		chance_sad_ = ChanceSad();
		return chance_sad_;
	}

	float Mind::ChanceSad()  // 7812
	{
		if (!is_slave()) {
			return 0.0f;
		}
		if (is_player_actor() && !core_bool("playerCanCryToggle")) {
			return 0.0f;
		}
		float base_chance = MOD_Prudence();
		if (base_chance < 0.34f) {  // Resistant to sorrow
			return 0.0f;
		} else if (base_chance > 0.66f) {  // Sensitive to sorrow
			base_chance = base_chance * 1.2f;
		}
		if (!aa_is_bounded()) {
			if (aa_has_armor_value() > 0.0f) {
				base_chance = base_chance * (1.0f - (0.02f * aa_has_armor_value()));
			} else if (aa_has_armor_in_inventory() || aa_has_shield_in_inventory()) {
				base_chance = base_chance * 0.98f;
			}
		}
		if (is_freed_slave()) {
			base_chance = base_chance * 0.25f;
		}
		float enslaved_bonus = 1.0f;
		if (MOD_Anxiety() >= 1.0f) {
			const float ndays = timer_for_enslaved();  // timer is in days
			enslaved_bonus = 1.0f + 0.1f * ndays * MOD_Anxiety();
			if (enslaved_bonus > 2.0f) {
				enslaved_bonus = 2.0f;
			}
		}

		const float nshock = static_cast<float>(number_of_shock());
		// Number of times before sadness should appear
		const float wp = 10.0f / (1.0f + MOD_Humility());
		const float wt = 5.0f / (1.0f + MOD_Discipline());
		const float wr = 5.0f / (1.0f + MOD_Gentleness());
		const float wa = 5.0f / (1.0f + MOD_Addict());
		const float ws = 5.0f / (1.0f + MOD_Dependence());
		const float wi = 3.0f / (1.0f + MOD_Inquisitiveness());
		const float wc = 3.0f / (1.0f + MOD_Authority());

		// Number of times
		float np = (static_cast<float>(number_of_pain()) - nshock * wp);
		float nr = (static_cast<float>(number_of_rape()) - nshock * wr);
		float na = (static_cast<float>(number_of_drug()) - nshock * wa);
		float ns = (static_cast<float>(number_of_sexformoney()) - nshock * ws);
		float nt = (static_cast<float>(number_of_toldoff()) - nshock * wt) * 0.5f;
		float ni = (static_cast<float>(number_of_insult()) - nshock * wi);
		float nc = (static_cast<float>(number_of_recruitedslavers()) - nshock * wc);

		if (np < 0.0f) {
			np = 0.0f;
		}
		if (nr < 0.0f) {
			nr = 0.0f;
		}
		if (na < 0.0f) {
			na = 0.0f;
		}
		if (ns < 0.0f) {
			ns = 0.0f;
		}
		if (nt < 0.0f) {
			nt = 0.0f;
		}
		if (ni < 0.0f) {
			ni = 0.0f;
		}
		if (nc < 0.0f) {
			nc = 0.0f;
		}

		const float modevents = np / wp + nr / wr + na / wa + ns / ws + nt / wt + ni / wi + nc / wc;
		if (modevents <= 0.0f) {
			return 0.0f;
		}

		if (aa_is_in_dungeon()) {
			base_chance = base_chance * 1.2f;
		}

		const float events_chance = 0.75f + 0.5f * (modevents);
		const float chance = base_chance * events_chance * (0.2f + resignation() / 80.0f) * (1.0f - humiliation() / 120.0f) * enslaved_bonus;
		return chance;
	}

	void Mind::SetChanceSadForUnfairness()  // 7905
	{
		chance_sad_for_unfairness_ = ChanceSadForUnfairness();
	}

	float Mind::ChanceSadForUnfairness()  // 7908
	{
		if (!is_slave()) {
			return 0.0f;
		}
		if (is_player_actor() && !core_bool("playerCanCryToggle")) {
			return 0.0f;
		}
		float base_chance = MOD_Prudence();
		if (base_chance < 0.34f) {
			return 0.0f;
		} else if (base_chance > 0.66f) {  // Sensitive to sorrow
			base_chance = base_chance * 1.2f;
		}
		if (aa_is_bounded()) {
			base_chance = base_chance * 1.33f;
		}
		const float modifier = MOD_Resentment() * ChanceRangeLow(resignation(), 0.0f, 100.0f);
		const float chance = base_chance * modifier * (1.0f - (resignation() / 100.0f));
		return chance;
	}

	void Mind::SetChanceSadForInjustice()  // 7934
	{
		chance_sad_for_injustice_ = ChanceSadForInjustice();
	}

	float Mind::ChanceSadForInjustice()  // 7937
	{
		if (!is_slave()) {
			return 0.0f;
		}
		if (is_player_actor() && !core_bool("playerCanCryToggle")) {
			return 0.0f;
		}
		float base_chance = MOD_Prudence();
		if (base_chance < 0.34f) {
			return 0.0f;
		} else if (base_chance > 0.66f) {  // Sensitive to sorrow
			base_chance = base_chance * 1.2f;
		}
		const float modifier = MOD_Empathy() * ChanceRangeHigh(resignation(), 50.0f, 100.0f);
		const float chance = base_chance * modifier * (1.0f - (resignation() / 100.0f));
		return chance;
	}

	void Mind::SetChanceProud()  // 7960
	{
		chance_proud_ = ChanceProud();
	}

	float Mind::GetChanceProud()  // 7964
	{
		chance_proud_ = ChanceProud();
		return chance_proud_;
	}

	float Mind::ChanceProud()  // 7968
	{
		float base_chance = MOD_SelfEsteem();
		if (base_chance < 0.34f) {  // Resistant to pride
			return 0.0f;
		} else if (base_chance > 0.66f) {  // Sensitive to pride
			base_chance = base_chance * 1.2f;
		}
		if (aa_is_shamed()) {
			base_chance = base_chance * 0.8f;
		}
		if (aa_is_in_city()) {
			base_chance = base_chance * 1.2f;
		}
		const float wy = MOD_Intimidate();
		const float ny = static_cast<float>(number_of_chat_personality()) * wy;
		const float wc = MOD_Appreciation();
		const float nc = static_cast<float>(number_of_ransomedslaves()) * wc / 10.0f;
		float       events_chance = 0.0f;
		if (ny > 0.0f) {
			events_chance = 0.25f * ny / (10.0f + ny);
		} else {
			events_chance = 0.0f;
		}
		events_chance += nc;

		const float chance = (base_chance + events_chance) * (1.0f - humiliation() / 100.0f);
		return chance;
	}

	void Mind::SetChanceAshamed()  // 8002
	{
		chance_ashamed_ = ChanceAshamed();
		SetChanceAshamedSpontaneous();
	}

	float Mind::GetChanceAshamed()  // 8006
	{
		chance_ashamed_ = ChanceAshamed();
		return chance_ashamed_;
	}

	float Mind::ChanceAshamed()  // 8010
	{
		if (!is_slave()) {
			return 0.0f;
		}
		if (!aa_is_shamed()) {
			return 0.0f;
		}
		float base_chance = MOD_Naivety();
		if (base_chance < 0.34f) {  // Resistant to shame
			return 0.0f;
		} else if (base_chance > 0.66f) {  // Sensitive to shame
			base_chance = base_chance * 1.2f;
		}
		const float ws = MOD_Naivety();
		const float wr = MOD_Gentleness();
		const float ww = MOD_Dependence();
		const float wo = MOD_Orgasm();
		const float wv = MOD_Ingenuity();
		const float wf = MOD_Manipulation();
		const float wy = MOD_Humility();
		const float wc = MOD_Anxiety();

		const float ns = static_cast<float>(number_of_shame()) * ws / 10.0f;
		const float nf = static_cast<float>(number_of_flatter()) * wf / 10.0f;
		const float nr = static_cast<float>(number_of_rape()) * wr / 10.0f;
		const float nw = static_cast<float>(number_of_sexwithothers()) * ww / 10.0f;
		const float no = static_cast<float>(number_of_orgasm()) * wo / 2.0f;
		const float ny = static_cast<float>(number_of_chat_feelings()) * wy / 5.0f;
		const float nv = static_cast<float>(number_of_sexual_experiences()) * wv / 2.0f;
		const float nc = static_cast<float>(number_of_whoredslaves()) * wc / 5.0f;

		const float nb_events = no + nv + ns + nr + nw + nf + ny + nc;
		if (nb_events <= 0.0f) {
			return 0.0f;
		}
		float enslaved_bonus = 1.0f;
		if (MOD_Naivety() >= 1.0f) {
			const float ndays = timer_for_enslaved();  // timer is in days
			enslaved_bonus = 1.0f + 0.1f * ndays * MOD_Naivety();
			if (enslaved_bonus > 2.0f) {
				enslaved_bonus = 2.0f;
			}
		}

		if (aa_is_in_city()) {
			base_chance += 0.25f;
		}

		float events_chance = 0.75f + 0.25f * nb_events;
		if (events_chance > 2.0f) {
			events_chance = 2.0f;
		}
		const float chance = base_chance * events_chance * (0.2f + humiliation() / 80.0f) * (1.0f - submission() / 120.0f) * enslaved_bonus;
		return chance;
	}

	void Mind::SetChanceAshamedSpontaneous()  // 8074
	{
		chance_ashamed_spontaneous_ = chance_ashamed_ * ChanceRangeLow(humiliation(), 0.0f, 100.0f);
	}

	void Mind::SetChanceShock()  // 8079
	{
		chance_shock_ = ChanceShock();
	}

	float Mind::GetChanceShock()  // 8082
	{
		chance_shock_ = ChanceShock();
		return chance_shock_;
	}

	float Mind::ChanceShock()  // 8086
	{
		if (IsFreePlayer()) {
			return 0.0f;
		}
		const float nshock = static_cast<float>(number_of_shock() + number_of_broken() + number_of_brainwashed());
		// Number of times before a shock should appear
		const float wp = 30.0f / (1.0f + MOD_Humility());
		const float wb = 30.0f / (1.0f + MOD_Sociability());
		const float ws = 15.0f / (1.0f + MOD_Naivety());
		const float wx = 20.0f / (1.0f + MOD_Ease());
		const float wr = 20.0f / (1.0f + MOD_Gentleness());
		const float wa = 20.0f / (1.0f + MOD_Addict());
		const float wo = 20.0f / (1.0f + MOD_Authority());
		const float wm = 20.0f / (1.0f + MOD_Diligence());
		const float wt = 20.0f / (1.0f + MOD_Discipline());
		const float wz = 30.0f / (1.0f + MOD_Organization());
		const float wc = 20.0f / (1.0f + MOD_Appreciation());
		const float wi = 10.0f / (1.0f + MOD_Inquisitiveness());
		const float wf = 10.0f / (1.0f + MOD_Manipulation());
		const float wv = 1.0f / (1.0f + MOD_Ingenuity());
		const float wk = 10.0f / (1.0f + MOD_Creativity());
		const float wy = 30.0f / (1.0f + MOD_Empathy());
		const float ww = 30.0f / (1.0f + MOD_Dependence());
		// Number of times punished
		float np = (static_cast<float>(number_of_pain()) - nshock * wp);
		float nb = (static_cast<float>(number_of_bondage()) - nshock * wb);
		float ns = (static_cast<float>(number_of_shame()) - nshock * ws) * 0.5f;
		float nx = (static_cast<float>(number_of_sex()) - nshock * wx) * 0.5f;
		float nr = (static_cast<float>(number_of_rape()) - nshock * wr);
		float na = (static_cast<float>(number_of_drug()) - nshock * wa);
		float no = (static_cast<float>(number_of_sexwithothers()) - nshock * wo);
		float nm = (static_cast<float>(number_of_sexformoney()) - nshock * wm);
		float nt = (static_cast<float>(number_of_toldoff()) - nshock * wt) * 0.5f;
		float nz = (static_cast<float>(number_of_praise()) - nshock * wz) * 0.5f;
		float nc = (static_cast<float>(number_of_comfort()) - nshock * wc) * 0.5f;
		float ni = (static_cast<float>(number_of_insult()) - nshock * wi);
		float nf = (static_cast<float>(number_of_flatter()) - nshock * wf);
		float nv = (static_cast<float>(number_of_sexual_experiences()) - nshock * wv);
		float nk = (static_cast<float>(number_of_kinktrigger()) - nshock * wk);
		float ny = (static_cast<float>(number_of_chat_feelings()) - nshock * wy) * 0.5f;
		float nw = (static_cast<float>(number_of_chat_personality()) - nshock * ww) * 0.5f;
		for (float* n : { &np, &nb, &ns, &nx, &nr, &na, &no, &nm, &nk, &nt, &nz, &ny, &nw, &nc, &ni, &nf, &nv }) {
			if (*n < 0.0f) {
				*n = 0.0f;
			}
		}
		const float base_chance = MOD_Forgiveness();
		const float mod_chance = MOD_Prudence();
		const float pnsh_chance =
			(np / wp + nb / wb + ns / ws + nx / wx + nr / wr + na / wa + no / wo + nm / wm + nk / wk + nt / wt + nz / wz + ny / wy + nw / ww + nc / wc + ni / wi + nf / wf + nv / wv);
		if (pnsh_chance <= 0.0f) {
			return 0.0f;
		}
		const float chance = mod_chance * base_chance * pnsh_chance;
		if (chance > 1.0f) {
			return 1.0f;
		}
		return chance;
	}

	void Mind::SetChanceBroken()  // 8209
	{
		chance_broken_ = ChanceBroken();
	}

	float Mind::GetChanceBroken()  // 8212
	{
		chance_broken_ = ChanceBroken();
		return chance_broken_;
	}

	float Mind::ChanceBroken()  // 8216
	{
		if (IsFreePlayer()) {
			return 0.0f;
		}
		const float psub = total_training_;
		float       base_chance = psub / 166.6f;
		const float nshock = static_cast<float>(number_of_shock() + number_of_broken() + number_of_brainwashed()) * MOD_Anxiety() +
		                     static_cast<float>(number_of_drug()) * MOD_Addict() * 0.1f;
		const float nbond = static_cast<float>(number_of_bondage()) * MOD_Sociability();
		const float nvirg = static_cast<float>(number_of_sexual_experiences()) * MOD_Naivety();
		const float nkink = static_cast<float>(number_of_kinktrigger()) * MOD_Ingenuity();
		const float nsex = static_cast<float>(number_of_sex() + number_of_rape() + number_of_sexwithothers() + number_of_sexformoney()) * MOD_Manipulation();
		const float ndays = timer_for_enslaved();  // timer is in days
		float       enslaved_bonus;
		const float div = ndays * MOD_Addict();
		if (div > 0.0f) {
			enslaved_bonus = 1.0f - 0.99f / div;
			if (enslaved_bonus < 0.1f) {
				enslaved_bonus = 0.1f;
			}
		} else {
			enslaved_bonus = 0.1f;
		}
		const float multiplier = 0.01f + nvirg / 10.0f + nshock / 25.0f + nkink / 50.0f + nbond / 75.0f + nsex / 100.0f;
		if (is_freed_slave()) {
			base_chance = base_chance * 1.5f;
		}
		const float chance = base_chance * multiplier * enslaved_bonus;
		return chance;
	}

	void Mind::SetChanceLoyal()  // 8249
	{
		chance_loyal_ = ChanceLoyal();
	}

	float Mind::GetChanceLoyal()  // 8252
	{
		chance_loyal_ = ChanceLoyal();
		return chance_loyal_;
	}

	float Mind::ChanceLoyal()  // 8256
	{
		if (number_of_shock() == 0 || number_of_praise() == 0 || number_of_broken() == 0 || !core_bool("loyalToggle")) {
			return 0.0f;
		}
		const float xtot = total_loyal_feelings_;
		const float ndays = timer_for_broken();  // timer is in days
		if (xtot <= 0.0f) {
			if (ndays <= static_cast<float>(static_cast<int>(7.0f / (MOD_Diligence() + 1.0f)))) {
				return 0.0f;
			}
		}
		const float broken_bonus = 1.0f - 0.9f / (1.0f + ndays * MOD_Anxiety());
		float       modifier = 0.5f * (submission() + humiliation() + respect_training() + 100.0f) / 400.0f * (resignation() + fear_training() + anger_training()) / 300.0f;
		const float modifier2 = 0.05f * (xtot) / 100.0f;
		modifier += modifier2;

		const float np = static_cast<float>(number_of_praise()) * MOD_Appreciation() / 10.0f;
		const float ny = static_cast<float>(number_of_chat_personality()) * MOD_Empathy() / 10.0f;
		const float ns = static_cast<float>(number_of_shock()) * MOD_Modesty() / 10.0f;
		const float nb = static_cast<float>(number_of_broken() + number_of_brainwashed()) * MOD_Sincerity() / 3.0f;
		const float nt1 = static_cast<float>(number_of_trainee()) * MOD_Insensitivity() / 10.0f;
		const float nt2 = static_cast<float>(number_of_trainer()) * MOD_Criminality() / 3.0f;

		const float events_chance = (np + ny + ns + nb) * (nt1 + nt2 + 1.0f);
		float       base_chance = MOD_Manipulation() * chance_broken_ * player_GetDeceiverModifier();
		if (aa_has_armor_value() > 0.0f) {
			base_chance = base_chance * (1.0f + 0.01f * aa_has_armor_value());
		} else if (aa_has_armor_in_inventory() || aa_has_shield_in_inventory()) {
			base_chance = base_chance * 1.01f;
		}
		if (aa_has_weapon_value() > 0.0f) {
			base_chance = base_chance * (1.0f + 0.01f * aa_has_weapon_value());
		} else if (aa_has_weapon_in_inventory()) {
			base_chance = base_chance * 1.01f;
		}
		if (is_freed_slave()) {
			base_chance = base_chance * 1.5f;
		}
		const float mod_chance = (0.1f + MOD_Reactivity()) * modifier;
		const float sub_chance = 1.0f + loyal_worship() / 1000.0f + loyal_absolution() / 1000.0f + loyal_devotion() / 1000.0f;
		const float chance = mod_chance * base_chance * events_chance * (anger_training() / 100.0f) * broken_bonus * sub_chance;
		if (chance > 1.0f) {
			return 1.0f;
		}
		return chance;
	}

	void Mind::SetChanceCharmed()  // 8316
	{
		chance_charmed_ = ChanceCharmed();
	}

	float Mind::GetChanceCharmed()  // 8319
	{
		chance_charmed_ = ChanceCharmed();
		return chance_charmed_;
	}

	float Mind::ChanceCharmed()  // 8323
	{
		if (!is_love_interest() || !core_bool("inloveToggle")) {
			return 0.0f;
		}
		const float xtot = total_love_feelings_;
		const float ndays = timer_for_broken();  // timer is in days
		if (xtot <= 0.0f) {
			if (number_of_sex() == 0 || number_of_praise() == 0 || number_of_flatter() == 0) {
				return 0.0f;
			}
		}
		float       trauma_bonus;
		const float div = ndays * MOD_Panic();
		if (div > 0.0f) {
			trauma_bonus = 1.0f - 0.9f / div;
			if (trauma_bonus < 0.1f) {
				trauma_bonus = 0.1f;
			}
		} else {
			trauma_bonus = 0.1f;
		}

		const int   rank = GetRelationshipRankPlayer();
		const float chance_rel = 1.0f + static_cast<float>(rank) * 0.05f;
		const float modifier = (loyal_absolution() + loyal_devotion() + loyal_worship()) / 300.0f * chance_rel;

		const float wp = MOD_Gentleness();
		const float wx = MOD_Ease();
		const float wo = MOD_Orgasm();
		const float wf = MOD_Manipulation();
		const float wv = MOD_Ingenuity();
		const float wb = MOD_Sincerity();
		const float wy = MOD_Empathy();
		const float wk = MOD_Creativity();
		const float wc = MOD_Dependence();
		const float ws = MOD_Sociability();
		const float wg = MOD_Forgiveness();
		const float nf = static_cast<float>(number_of_flatter()) * wf / 3.0f;
		const float np = static_cast<float>(number_of_praise()) * wp / 10.0f;
		const float ny = static_cast<float>(number_of_chat_feelings() + number_of_chat_personality()) * wy / 10.0f;
		const float no = static_cast<float>(number_of_orgasm()) * wo / 3.0f;
		const float nx = static_cast<float>(number_of_sex()) * wx / 3.0f;
		const float ns = static_cast<float>(number_of_bondage()) * ws / 5.0f;
		const float nk = static_cast<float>(number_of_kinktrigger()) * wk / 3.0f;
		const float nc = static_cast<float>(number_of_comfort()) * wc / 3.0f;
		const float nv = static_cast<float>(number_of_sexual_experiences()) * wv;
		const float nb = static_cast<float>(number_of_broken() + number_of_brainwashed()) * wb / 3.0f;
		const float ng = static_cast<float>(number_of_insult()) / 3.0f + static_cast<float>(number_of_pain()) / 10.0f + static_cast<float>(number_of_rape()) / 3.0f +
		                 static_cast<float>(number_of_toldoff()) / 3.0f;

		float events_chance = (np + ny + no + nx + nf) * (nk + nv + nb + nc + ns);
		if (ng > 0.0f) {  // bad events modifier
			events_chance = events_chance * wg / ng;
		}
		float base_chance = MOD_Sentimentality() * modifier * player_GetDeceiverModifier();
		if (aa_has_weapon_value() > 0.0f) {
			base_chance = base_chance + 0.02f * aa_has_weapon_value();
		} else if (aa_has_weapon_in_inventory()) {
			base_chance = base_chance + 0.02f;
		}
		if (is_freed_slave()) {
			base_chance = base_chance * 1.5f;
		}

		const float mod_chance = (0.1f + MOD_Appreciation());
		const float sub_chance = 1.0f + love_desire() / 1000.0f + love_admiration() / 1000.0f + love_fascination() / 1000.0f;
		float       chance = mod_chance * base_chance * events_chance * (0.5f + anger_training() / 200.0f) * trauma_bonus * sub_chance;
		if (aa_has_jewelry_value() > 0.0f && chance > 0.66f) {
			chance = chance * (1.0f + 0.1f * aa_has_jewelry_value() * MOD_Greed());
		}
		if (aa_has_gold_value() > 0.0f && chance > 0.84f) {
			chance = chance * (1.0f + 0.0002f * aa_has_gold_value() * MOD_Greed());
		}
		return chance;
	}

	void Mind::SetChanceInlove()  // 8405
	{
		chance_inlove_ = ChanceInlove();
	}

	float Mind::GetChanceInlove()  // 8408
	{
		chance_inlove_ = ChanceInlove();
		return chance_inlove_;
	}

	float Mind::ChanceInlove()  // 8412
	{
		if (!is_love_interest() || !core_bool("inloveToggle") || is_player_actor()) {
			return 0.0f;
		}
		const float xtot = total_love_feelings_;
		const float ndays = timer_for_broken();  // timer is in days
		if (xtot <= 0.0f) {
			if (number_of_shock() == 0 || number_of_broken() == 0 || number_of_praise() == 0) {
				return 0.0f;
			}
			if (number_of_sex() == 0 && number_of_flatter() == 0) {
				return 0.0f;
			}
			const float mindays = 3.5f / (MOD_Manipulation() + 0.5f);
			if (ndays < mindays) {
				return 0.0f;
			}
		}
		float       broken_bonus;
		const float div = ndays * MOD_Dependence();
		if (div > 0.0f) {
			broken_bonus = 1.0f - 0.9f / div;
			if (broken_bonus < 0.1f) {
				broken_bonus = 0.1f;
			}
		} else {
			broken_bonus = 0.1f;
		}

		float       modifier = 0.5f * (submission() + humiliation() + respect_training()) / 300.0f * (resignation() + fear_training() + anger_training() + 100.0f) / 400.0f;
		const float modifier2 = 0.1f * (xtot) / 100.0f * (total_loyal_feelings_) / 100.0f;
		modifier += modifier2;

		const float wp = MOD_Appreciation();
		const float ws = MOD_Naivety();
		const float wa = MOD_Sociability();
		const float wx = MOD_Ease();
		const float wr = MOD_Gentleness();
		const float wo = MOD_Orgasm();
		const float wf = MOD_Manipulation();
		const float wk = MOD_Creativity();
		const float wv = MOD_Ingenuity();
		const float wb = MOD_Sincerity();
		const float wy = MOD_Empathy();
		const float nf = static_cast<float>(number_of_flatter()) * wf / 3.0f;
		const float np = static_cast<float>(number_of_praise()) * wp / 10.0f;
		const float ny = static_cast<float>(number_of_chat_feelings() + number_of_chat_personality()) * wy / 10.0f;
		const float no = static_cast<float>(number_of_orgasm()) * wo / 3.0f;
		float       nx = static_cast<float>(number_of_sex() - number_of_rape()) * wx / 3.0f;
		const float nk = static_cast<float>(number_of_kinktrigger()) * wk / 3.0f;
		const float ns = static_cast<float>(number_of_shame()) * ws / 10.0f + static_cast<float>(number_of_bondage()) * wa / 10.0f;
		const float nr = static_cast<float>(number_of_rape()) * wr / 10.0f;
		const float nv = static_cast<float>(number_of_sexual_experiences()) * wv;
		const float nb = static_cast<float>(number_of_broken() + number_of_brainwashed()) * wb / 3.0f;
		if (nx < 0.0f) {
			nx = 0.0f;
		}

		const float events_chance = (np + ny + no + nx + nf) * (nk + ns + nr + nv + nb);
		float       base_chance = MOD_Sentimentality() * modifier * chance_broken_ * player_GetDeceiverModifier();
		if (is_freed_slave()) {
			base_chance = base_chance * 1.5f;
		}
		const float mod_chance = (0.1f + MOD_Reactivity());
		const float sub_chance = 1.0f + love_desire() / 1000.0f + love_admiration() / 1000.0f + love_fascination() / 1000.0f;
		float       chance = mod_chance * base_chance * events_chance * (anger_training() / 100.0f) * broken_bonus * sub_chance;
		if (aa_has_jewelry_value() > 0.0f && chance > 0.66f) {
			chance = chance * (1.0f + 0.1f * aa_has_jewelry_value() * MOD_Greed());
		}
		if (aa_has_gold_value() > 0.0f && chance > 0.84f) {
			chance = chance * (1.0f + 0.0002f * aa_has_gold_value() * MOD_Greed());
		}
		return chance;
	}

	void Mind::SetChanceJealous()  // 8494
	{
		chance_jealous_ = ChanceJealous();
	}

	float Mind::GetChanceJealous()  // 8497
	{
		chance_jealous_ = ChanceJealous();
		return chance_jealous_;
	}

	float Mind::ChanceJealous()  // 8501
	{
		if (chance_inlove_ == 0.0f || !core_bool("jealousyToggle")) {
			return 0.0f;
		}
		if (loyal_absolution() >= 100.0f && love_admiration() >= 100.0f) {
			return 0.0f;
		}
		const float modifier = 0.5f * (submission() + respect_training() + anger_training()) / 300.0f * (resignation() + fear_training() + humiliation() + 100.0f) / 400.0f;

		const float wp = MOD_Dutifulness();
		const float wi = MOD_SocialBoldness();
		const float wx = MOD_Inquisitiveness();
		const float wc = MOD_Forgiveness();
		const float wf = MOD_Dependence();
		const float wo = MOD_Anxiety();

		const float np = (static_cast<float>(number_of_shame()) * 0.25f + static_cast<float>(number_of_toldoff())) * wp;
		const float ni = static_cast<float>(number_of_insult() + number_of_threat() + number_of_chat_personality()) * wi;
		const float nx = (static_cast<float>(number_of_rape()) * 0.5f + static_cast<float>(number_of_orgasm()) + static_cast<float>(number_of_shock())) * wx;
		const float no = (static_cast<float>(number_of_sexwithothers()) / 3.0f) * wo;
		float       nc = PDiv(static_cast<float>(number_of_player_chat()), wc) - np - ni;  // wc (forgiveness) can be 0
		float       nf = static_cast<float>(number_of_player_fling()) * wf - nx + no;
		if (nc < 0.0f) {
			nc = 0.0f;
		}
		if (nf < 0.0f) {
			nf = 0.0f;
		}

		// Rival info. DoM bug, fixed: DoM computed mod_rival (how much kinder the master is to her rival) and never
		// used it. Here it scales the chance, kept within 0.5..2 so one number cannot zero or explode it; a rival never
		// punished counts as its kind deeds (at least 1).
		float mod_rival = 1.0f;
		if (auto* rival_actor = aa_GetMyRival()) {
			if (Mind* rival = Find(rival_actor)) {
				const float r_np = static_cast<float>(rival->number_of_pain() + rival->number_of_shame() + rival->number_of_toldoff() + rival->number_of_insult());
				const float r_na = static_cast<float>(rival->number_of_sex() + rival->number_of_praise() + rival->number_of_comfort() + rival->number_of_flatter() +
													  rival->number_of_chat_feelings() + rival->number_of_chat_personality());
				if (r_na >= 0.0f) {
					mod_rival = r_np > 0.0f ? r_na / r_np : std::max(1.0f, r_na);
				}
				mod_rival = std::clamp(mod_rival, 0.5f, 2.0f);
			}
		}

		// if there are no jealous event, the chance will be the highest
		float jealous_chance = 1.0f;
		if (nc > 0.0f) {
			jealous_chance -= 0.5f / nc;
		}
		if (nf > 0.0f) {
			jealous_chance -= 1.0f / nf;
		}
		float base_chance = MOD_Dependence() * modifier * chance_inlove_;
		if (aa_is_bounded()) {
			base_chance = base_chance * 0.66f;
		}
		const float mod_chance = 0.1f + nc + nf;
		const float sub_chance = (1.0f - (submission() / 1000.0f)) * (1.0f - (loyal_absolution() / 100.0f));
		const float chance = mod_chance * base_chance * jealous_chance * sub_chance * mod_rival;
		return chance;
	}

	void Mind::SetChanceDepressed()  // 8568
	{
		chance_depressed_ = ChanceDepressed();
	}

	float Mind::GetChanceDepressed()  // 8571
	{
		chance_depressed_ = ChanceDepressed();
		return chance_depressed_;
	}

	float Mind::ChanceDepressed()  // 8575
	{
		if (chance_inlove_ == 0.0f) {
			return 0.0f;
		}
		if (!is_slave()) {
			return 0.0f;
		}
		if (is_player_actor() && !core_bool("playerCanCryToggle")) {
			return 0.0f;
		}
		if (!core_bool("depressedToggle")) {
			return 0.0f;
		}
		if (loyal_worship() >= 100.0f && love_desire() >= 100.0f) {
			return 0.0f;
		}
		const float modifier = 0.5f * (submission() + humiliation() + fear_training()) / 300.0f * (resignation() + anger_training() + respect_training() + 100.0f) / 400.0f;

		const float wp = MOD_Authority();
		const float wi = MOD_Diligence();
		const float wx = MOD_SelfEsteem();
		const float wc = MOD_Forgiveness();
		const float wf = MOD_Anxiety();
		const float wa = MOD_Addict();

		const float np = (static_cast<float>(number_of_pain()) * 0.1f + static_cast<float>(number_of_insult())) * wp;
		const float ni = static_cast<float>(number_of_promise() + number_of_comfort() + number_of_chat_feelings()) * wi;
		const float nx = PDiv(static_cast<float>(number_of_sex()) / 3.0f + static_cast<float>(number_of_orgasm()) + static_cast<float>(number_of_shock()), wx);  // wx can be 0
		const float na = (static_cast<float>(number_of_drug()) * 0.5f) * wa;
		float       nc = PDiv(static_cast<float>(number_of_player_chat()), wc) - np - ni + na;  // wc can be 0
		float       nf = static_cast<float>(number_of_player_fling()) * wf - nx;
		if (nc < 0.0f) {
			nc = 0.0f;
		}
		if (nf < 0.0f) {
			nf = 0.0f;
		}
		float sad_chance = 1.0f;
		if (nc > 0.0f) {
			sad_chance -= 0.5f / nc;
		}
		if (nf > 0.0f) {
			sad_chance -= 1.0f / nf;
		}
		float base_chance = MOD_Panic() * modifier * chance_inlove_;
		if (aa_is_bounded()) {
			base_chance = base_chance * 1.33f;
		}
		const float mod_chance = 0.1f + nc + nf;
		const float sub_chance = (1.0f - (humiliation() / 1000.0f)) * (1.0f - (loyal_worship() / 100.0f));
		const float chance = mod_chance * base_chance * sad_chance * sub_chance;
		return chance;
	}

	void Mind::SetChanceInsecure()  // 8640
	{
		chance_insecure_ = ChanceInsecure();
	}

	float Mind::GetChanceInsecure()  // 8643
	{
		chance_insecure_ = ChanceInsecure();
		return chance_insecure_;
	}

	float Mind::ChanceInsecure()  // 8647
	{
		if (chance_inlove_ == 0.0f || !core_bool("insecureToggle")) {
			return 0.0f;
		}
		if (loyal_devotion() >= 100.0f && love_fascination() >= 100.0f) {
			return 0.0f;
		}
		const float modifier = 0.5f * (humiliation() + resignation() + respect_training()) / 300.0f * (anger_training() + fear_training() + submission() + 100.0f) / 400.0f;

		const float wp = MOD_Ease();
		const float wi = MOD_Creativity();
		const float wx = MOD_SelfEsteem();
		const float wc = MOD_Dependence();
		const float wf = MOD_Anxiety();
		const float wm = MOD_Diligence();

		const float np = (static_cast<float>(number_of_praise()) * 0.5f + static_cast<float>(number_of_shame())) * wp;
		const float ni = static_cast<float>(number_of_flatter() + number_of_comfort()) * wi;
		const float nx = (static_cast<float>(number_of_sex()) / 3.0f + static_cast<float>(number_of_orgasm()) + static_cast<float>(number_of_rape()) * 0.5f) * wx;
		const float nm = (static_cast<float>(number_of_sexformoney()) / 3.0f) * wm;
		float       nc = static_cast<float>(number_of_player_chat() + number_of_chat_feelings()) * wc - np - ni;
		float       nf = static_cast<float>(number_of_player_fling() + number_of_chat_personality()) * wf - nx + nm;
		if (nc < 0.0f) {
			nc = 0.0f;
		}
		if (nf < 0.0f) {
			nf = 0.0f;
		}
		float sad_chance = 1.0f;
		if (nc > 0.0f) {
			sad_chance -= 0.5f / nc;
		}
		if (nf > 0.0f) {
			sad_chance -= 1.0f / nf;
		}
		float       base_chance = MOD_Humility() * modifier * chance_inlove_;
		const float mod_chance = 0.1f + nc + nf;
		const float sub_chance = (1.0f - (respect_training() / 1000.0f)) * (1.0f - (loyal_devotion() / 100.0f));
		if (aa_is_shamed()) {
			base_chance *= 1.25f;
		}
		const float chance = mod_chance * base_chance * sad_chance * sub_chance;
		return chance;
	}

	void Mind::SetChanceRecoverFromAngry()  // 8701
	{
		chance_recover_from_angry_ = ChanceRecoverFromAngry();
	}

	float Mind::ChanceRecoverFromAngry()  // 8704
	{
		const float base_chance = MOD_Modesty();
		return base_chance * (1.1f - (anger_training() / 100.0f));
	}

	void Mind::SetChanceRecoverFromAfraid()  // 8712
	{
		chance_recover_from_afraid_ = ChanceRecoverFromAfraid();
	}

	float Mind::ChanceRecoverFromAfraid()  // 8715
	{
		float base_chance = 1.2f - MOD_Forgiveness();
		if (base_chance < 0.1f) {
			base_chance = 0.1f;
		}
		return base_chance * (1.1f - (fear_training() / 100.0f));
	}

	void Mind::SetChanceRecoverFromSad()  // 8728
	{
		chance_recover_from_sad_ = ChanceRecoverFromSad();
	}

	float Mind::ChanceRecoverFromSad()  // 8731
	{
		const float base_chance = MOD_Modesty() + 0.1f;
		return base_chance * (1.1f - (resignation() / 100.0f));
	}

	void Mind::SetChanceRecoverFromAshamed()  // 8741
	{
		chance_recover_from_ashamed_ = ChanceRecoverFromAshamed();
	}

	float Mind::ChanceRecoverFromAshamed()  // 8744
	{
		const float base_chance = MOD_Modesty() + 0.1f;
		return base_chance * (1.1f - (humiliation() / 100.0f));
	}

	void Mind::SetChanceRecoverFromShock()  // 8754
	{
		chance_recover_from_shock_ = ChanceRecoverFromShock();
	}

	float Mind::ChanceRecoverFromShock()  // 8757
	{
		float base_chance = (1.2f - MOD_Forgiveness());
		if (base_chance < 0.1f) {
			base_chance = 0.1f;
		}
		const float cool_chance = MOD_Modesty();
		return base_chance * cool_chance;
	}

	void Mind::SetChanceRecoverFromBroken()  // 8770
	{
		chance_recover_from_broken_ = ChanceRecoverFromBroken();
	}

	float Mind::ChanceRecoverFromBroken()  // 8773
	{
		float base_chance = (1.2f - MOD_Forgiveness());
		if (base_chance < 0.1f) {
			base_chance = 0.1f;
		}
		float smart_chance = 1.2f - MOD_Manipulation();
		if (smart_chance < 0.1f) {
			smart_chance = 0.1f;
		}
		const float training_mod = 1.1f - (total_training_) / 100.0f;
		return base_chance * smart_chance * training_mod;
	}

	void Mind::SetChanceRecoverFromDepressed()  // 8792
	{
		chance_recover_from_depressed_ = ChanceRecoverFromDepressed();
	}

	float Mind::ChanceRecoverFromDepressed()  // 8795
	{
		const float base_chance = MOD_Modesty() + 0.1f;
		return base_chance * (1.6f - (submission() / 200.0f));
	}

	void Mind::SetChanceRecoverFromInsecure()  // 8805
	{
		chance_recover_from_insecure_ = ChanceRecoverFromInsecure();
	}

	float Mind::ChanceRecoverFromInsecure()  // 8808
	{
		const float base_chance = MOD_Modesty() + 0.1f;
		return base_chance * (1.6f - (humiliation() / 200.0f));
	}

	void Mind::SetChanceRecoverFromJealous()  // 8818
	{
		chance_recover_from_jealous_ = ChanceRecoverFromJealous();
	}

	float Mind::ChanceRecoverFromJealous()  // 8821
	{
		if (chance_jealous_ <= 0.0f) {
			return 1.0f;
		}
		const float base_chance = MOD_Modesty() + 0.1f;
		return base_chance * (1.6f - (anger_training() / 200.0f));
	}

	void Mind::SetChanceRespectful()  // 8835
	{
		chance_respectful_ = ChanceRespectful();
	}

	float Mind::GetChanceRespectful()  // 8838
	{
		chance_respectful_ = ChanceRespectful();
		return chance_respectful_;
	}

	float Mind::ChanceRespectful()  // 8842
	{
		const float respect_multiplier = MOD_Authority();
		const float base_chance = (((respect_training() + 10.0f) * 1.6f) / 110.0f);
		float       chance = base_chance * respect_multiplier;
		chance = (chance * ChanceRangeHigh(submission(), 0.0f, 100.0f));
		return chance;
	}

	void Mind::SetChanceFightForPlayer()  // 8853
	{
		chance_fighting_ = ChanceFightForPlayer();
	}

	float Mind::GetChanceFightForPlayer()  // 8856
	{
		chance_fighting_ = ChanceFightForPlayer();
		return chance_fighting_;
	}

	float Mind::ChanceFightForPlayer()  // 8860
	{
		const float base_chance = 0.1f + MOD_Diligence() + (combat_training() / 200.0f);
		const float res_chance = (0.5f + (ChanceRangeHigh(resignation(), 0.0f, 100.0f) * 0.7f));
		return base_chance * res_chance;
	}

	void Mind::SetChancePunishedMultiplier()  // 8870
	{
		chance_punished_multiplier_ = ChancePunishedMultiplier();
		SetChanceRecentlyPunished();
	}

	float Mind::ChancePunishedMultiplier()  // 8874
	{
		const float chance_multiplier = (1.0f - MOD_Resentment());
		const float resignation_multiplier = (1.0f - (resignation() / 100.0f));
		return chance_multiplier * resignation_multiplier;
	}

	void Mind::SetChanceRecentlyPunished()  // 8884
	{
		chance_recently_punished_inverted_ = ChanceRecentlyPunishedInverted();
		chance_recently_punished_ = ChanceRecentlyPunished();
	}

	float Mind::ChanceRecentlyPunishedInverted()  // 8888
	{
		const float base_chance = ChanceDecayOverTime(static_cast<float>(ticks_since_last_punished()), 60.0f, 1.0f, 0.0f);
		float       chance = 1.0f - base_chance * chance_punished_multiplier_;
		if (chance < 0.0f) {
			chance = 0.0f;
		}
		return chance;
	}

	float Mind::ChanceRecentlyPunished()  // 8897
	{
		const float base_chance = ChanceDecayOverTime(static_cast<float>(ticks_since_last_punished()), 30.0f, 1.0f, 0.0f);
		float       chance = base_chance * chance_punished_multiplier_;
		if (chance > 1.0f) {
			chance = 1.0f;
		}
		return chance;
	}

	// ============================================================================== cached chance update bits (8907)
	void Mind::RegisterForUpdateChanceAngry() { registered_updates1 |= 0x1; }        // 8910
	void Mind::RegisterForUpdateChanceAfraid() { registered_updates1 |= 0x2; }       // 8914
	void Mind::RegisterForUpdateChanceTerrified() { registered_updates1 |= 0x4; }    // 8918
	void Mind::RegisterForUpdateChanceScared() { registered_updates1 |= 0x8; }       // 8922
	void Mind::RegisterForUpdateChanceAshamed() { registered_updates1 |= 0x10; }     // 8926
	void Mind::RegisterForUpdateChanceSad() { registered_updates1 |= 0x20; }         // 8930
	void Mind::RegisterForUpdateChanceShock() { registered_updates1 |= 0x40; }       // 8934
	void Mind::RegisterForUpdateChanceBroken()                                        // 8938
	{
		registered_updates1 |= 0x80;
		RegisterForUpdateChanceLoyal();
		RegisterForUpdateChanceInlove();
	}
	void Mind::RegisterForUpdateChanceLoyal() { registered_updates1 |= 0x100; }      // 8944
	void Mind::RegisterForUpdateChanceInlove()                                        // 8948
	{
		registered_updates1 |= 0x200;
		RegisterForUpdateChanceJealous();
		RegisterForUpdateChanceDepressed();
		RegisterForUpdateChanceInsecure();
	}
	void Mind::RegisterForUpdateChanceJealous() { registered_updates1 |= 0x400; }                // 8955
	void Mind::RegisterForUpdateChanceDepressed() { registered_updates1 |= 0x800; }              // 8959
	void Mind::RegisterForUpdateChanceAngryForUnfairness() { registered_updates1 |= 0x1000; }    // 8963
	void Mind::RegisterForUpdateChanceAngryForInjustice() { registered_updates1 |= 0x2000; }     // 8967
	void Mind::RegisterForUpdateChanceSadForUnfairness() { registered_updates1 |= 0x4000; }      // 8971
	void Mind::RegisterForUpdateChanceSadForInjustice() { registered_updates1 |= 0x8000; }       // 8975
	void Mind::RegisterForUpdateChanceRecoverFromAngry() { registered_updates1 |= 0x10000; }     // 8979
	void Mind::RegisterForUpdateChanceRecoverFromAfraid() { registered_updates1 |= 0x20000; }    // 8983
	void Mind::RegisterForUpdateChanceRecoverFromAshamed() { registered_updates1 |= 0x40000; }   // 8987
	void Mind::RegisterForUpdateChanceRecoverFromSad() { registered_updates1 |= 0x80000; }       // 8991
	void Mind::RegisterForUpdateChanceRecoverFromShock() { registered_updates1 |= 0x100000; }    // 8995
	void Mind::RegisterForUpdateChanceRecoverFromBroken() { registered_updates1 |= 0x200000; }   // 8999
	void Mind::RegisterForUpdateChanceRecoverFromJealous() { registered_updates1 |= 0x400000; }  // 9003
	void Mind::RegisterForUpdateChanceRecoverFromDepressed() { registered_updates1 |= 0x800000; }  // 9007
	void Mind::RegisterForUpdateChanceRespectful() { registered_updates1 |= 0x1000000; }         // 9011
	void Mind::RegisterForUpdateChanceFightForPlayer() { registered_updates1 |= 0x2000000; }     // 9015
	void Mind::RegisterForUpdateChancePunishedMultiplier() { registered_updates1 |= 0x4000000; } // 9019
	void Mind::RegisterForUpdateChanceHappy() { registered_updates1 |= 0x8000000; }              // 9023
	void Mind::RegisterForUpdateChanceInsecure() { registered_updates1 |= 0x10000000; }          // 9027
	void Mind::RegisterForUpdateChanceRecoverFromInsecure() { registered_updates2 |= 0x1; }      // 9031
	void Mind::RegisterForUpdateChanceRunAway() { registered_updates2 |= 0x2; }                  // 9035
	void Mind::RegisterForUpdateChanceRunAwayGang() { registered_updates2 |= 0x4; }              // 9039
	void Mind::RegisterForUpdateChanceProud() { registered_updates2 |= 0x8; }                    // 9043
	void Mind::RegisterForUpdateChanceCrushed() { registered_updates2 |= 0x10; }                 // 9047
	void Mind::RegisterForUpdateChanceDefiant() { registered_updates2 |= 0x20; }                 // 9051
	void Mind::RegisterForUpdateChanceCharmed() { registered_updates2 |= 0x40; }                 // 9055
	void Mind::RegisterForUpdateTrainingStatus() { registered_updates2 |= 0x80; }                // 9059
	void Mind::RegisterForUpdatePersonalityIndex() { registered_updates2 |= 0x100; }             // 9063
	void Mind::RegisterForUpdateSlaverStatus() { registered_updates2 |= 0x200; }                 // 9067

	void Mind::UpdateRegistered()  // 9072
	{
		if (registered_updates1 != 0) {
			UpdateRegistered1();
		}
		if (registered_updates2 != 0) {
			UpdateRegistered2();
		}
	}

	void Mind::UpdateRegistered1()  // 9083
	{
		const std::int32_t cur_registered = registered_updates1;
		const auto         has = [cur_registered](std::int32_t a_bit) { return (cur_registered & a_bit) == a_bit; };
		if (has(0x1)) {
			SetChanceAngry();
		}
		if (has(0x2)) {
			SetChanceAfraid();
		}
		if (has(0x4)) {
			SetChanceTerrified();
		}
		if (has(0x8)) {
			SetChanceScared();
		}
		if (has(0x10)) {
			SetChanceAshamed();
		}
		if (has(0x20)) {
			SetChanceSad();
		}
		if (has(0x40)) {
			SetChanceShock();
		}
		if (has(0x80)) {
			SetChanceBroken();
		}
		if (has(0x100)) {
			SetChanceLoyal();
		}
		if (has(0x200)) {
			SetChanceInlove();
		}
		if (has(0x400)) {
			SetChanceJealous();
		}
		if (has(0x800)) {
			SetChanceDepressed();
		}
		if (has(0x1000)) {
			SetChanceAngryForUnfairness();
		}
		if (has(0x2000)) {
			SetChanceAngryForInjustice();
		}
		if (has(0x4000)) {
			SetChanceSadForUnfairness();
		}
		if (has(0x8000)) {
			SetChanceSadForInjustice();
		}
		if (has(0x10000)) {
			SetChanceRecoverFromAngry();
		}
		if (has(0x20000)) {
			SetChanceRecoverFromAfraid();
		}
		if (has(0x40000)) {
			SetChanceRecoverFromAshamed();
		}
		if (has(0x80000)) {
			SetChanceRecoverFromSad();
		}
		if (has(0x100000)) {
			SetChanceRecoverFromShock();
		}
		if (has(0x200000)) {
			SetChanceRecoverFromBroken();
		}
		if (has(0x400000)) {
			SetChanceRecoverFromJealous();
		}
		if (has(0x800000)) {
			SetChanceRecoverFromDepressed();
		}
		if (has(0x1000000)) {
			SetChanceRespectful();
		}
		if (has(0x2000000)) {
			SetChanceFightForPlayer();
		}
		if (has(0x4000000)) {
			SetChancePunishedMultiplier();
		}
		if (has(0x8000000)) {
			SetChanceHappy();
		}
		if (has(0x10000000)) {
			SetChanceInsecure();
		}
		// Math.LogicalXor: the bits registered while updating stay set for the next update
		registered_updates1 = registered_updates1 ^ cur_registered;
	}

	void Mind::UpdateRegistered2()  // 9178
	{
		const std::int32_t cur_registered = registered_updates2;
		const auto         has = [cur_registered](std::int32_t a_bit) { return (cur_registered & a_bit) == a_bit; };
		if (has(0x1)) {
			SetChanceRecoverFromInsecure();
		}
		if (has(0x2)) {
			SetChanceRunAway();
		}
		if (has(0x4)) {
			SetChanceRunAwayGang();
		}
		if (has(0x8)) {
			SetChanceProud();
		}
		if (has(0x10)) {
			SetChanceCrushed();
		}
		if (has(0x20)) {
			SetChanceDefiant();
		}
		if (has(0x40)) {
			SetChanceCharmed();
		}
		if (has(0x80)) {
			UpdateTrainingStatus();
		}
		if (has(0x100)) {
			UpdatePersonalityIndex();
		}
		if (has(0x200)) {
			UpdateSlaverStatus();
		}
		registered_updates2 = registered_updates2 ^ cur_registered;
	}

	// ============================================================================== recover from mood (9216)
	bool Mind::RecoverFromSadByComfort()  // 9222
	{
		const float base_chance = chance_recover_from_sad_ * 0.5f * chance_recently_punished_;
		const float mod_chance = MOD_Appreciation();
		const float chance = base_chance + mod_chance;
		if (RandomFloat() < chance) {
			ChooseMoodChange();
			return true;
		}
		return false;
	}

	bool Mind::RecoverFromShockByComfort()  // 9235
	{
		const float base_chance = chance_recover_from_shock_ * 0.5f * chance_recently_punished_inverted_;
		const float mod_chance = MOD_Appreciation();
		const float chance = base_chance + mod_chance;
		const float rand = RandomFloat();
		if (rand < chance) {
			ChooseMoodChange();
			return true;
		}
		return false;
	}
}
