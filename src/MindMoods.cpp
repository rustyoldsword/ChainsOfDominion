#include "MindState.h"

// Diary of Mine 8.5.6f DOM_Mind: the mood states (1618-5687) and the default bodies of every function a state
// overrides (Mood Handler 308-585, 1607-1616, 6607, 6773, 6805, 6954-6981, 7051-7110, 7142, 9218, 9306, 9316).
// One Papyrus state = one value of state_; one overridden function = one member function that switches on state_.
// The "default:" branch is the top-level (empty state) body. Line numbers are DOM_Mind.psc.
// Dropped everywhere, as in the rest of the port: DOM01.DOM04.* notifications, SendExternalEvent*.
namespace CoD::Mind
{
	// "if akRef.GetRelationshipRank(PlayerRef) > floor: SetRelationshipRank(PlayerRef, rank - 1)" (angry 1882,
	// afraid 2082, terrified 2257, defiant 5201)
	void Mind::RelationshipDown(int a_floor)
	{
		if (GetRelationshipRankPlayer() > a_floor) {
			SetRelationshipRankPlayer(GetRelationshipRankPlayer() - 1);
		}
	}

	// ================================================================================ mood life cycle

	void Mind::StartMood()  // 308 (empty), each state's StartMood
	{
		switch (state_) {
		case Mood::empty_minded:  // 1621
			mood_swing_max = 2000;
			LogTrace(std::format("mood=empty_minded start {}/{}", mood_swing_ticks, mood_swing_max));
			SetExpressionByMood();
			break;
		case Mood::just_captured:  // 1648
			canChangeMood = false;
			mood_swing_max = 2000;
			LogTrace(std::format("mood=just_captured start {}/{}", mood_swing_ticks, mood_swing_max));
			SendNotificationAction(name + " was just captured");
			SetRank("DOMMoodJustCaptured", 1);
			SetRank("DOMMoodShock", 1);
			// actor_alias.Anim_BleedOutStart() is commented out in DoM
			SetRelationshipToPlayer();
			SetExpressionByMood();
			break;
		case Mood::angry:  // 1695
			LogTrace(std::format("mood=angry start {}/{}", mood_swing_ticks, mood_swing_max));
			SendNotificationAction(name + " " + actorBeVerb + " getting angry");
			SetRank("DOMMoodAngry", 1);
			SetRelationshipToPlayer();
			SetExpressionByMood();
			ChooseIdle();
			break;
		case Mood::afraid:  // 1893
			LogTrace(std::format("mood=afraid start {}/{}", mood_swing_ticks, mood_swing_max));
			SendNotificationAction(name + " " + actorBeVerb + " afraid");
			SetRank("DOMMoodAfraid", 1);
			SetRelationshipToPlayer();
			SetExpressionByMood();
			ChooseIdle();
			break;
		case Mood::terrified:  // 2089
			LogTrace(std::format("mood=terrified start {}/{}", mood_swing_ticks, mood_swing_max));
			SendNotificationAction(name + " " + actorBeVerb + " terrified");
			SetRank("DOMMoodAfraid", 2);
			aa_TurnOffCrimeFaction();
			SetRelationshipToPlayer();
			SetExpressionByMood();
			ChooseIdle();
			break;
		case Mood::scared:  // 2265
			mood_swing_max *= 2;
			LogTrace(std::format("mood=scared start {}/{}", mood_swing_ticks, mood_swing_max));
			SendNotificationAction(name + " " + actorBeVerb + " scared");
			SetRank("DOMMoodAfraid", 3);
			SetRelationshipToPlayer();
			SetExpressionByMood();
			ChooseIdle();
			break;
		case Mood::ashamed:  // 2455
			mood_swing_max *= 2;
			LogTrace(std::format("mood=ashamed start {}/{}", mood_swing_ticks, mood_swing_max));
			SendNotificationAction(name + " " + actorBeVerb + " ashamed");
			SetRank("DOMMoodAshamed", 1);
			SetRelationshipToPlayer();
			SetExpressionByMood();
			ChooseIdle();
			break;
		case Mood::sad:  // 2645
			mood_swing_max *= 2;
			LogTrace(std::format("mood=sad start {}/{}", mood_swing_ticks, mood_swing_max));
			SendNotificationAction(name + " " + actorBeVerb + " getting sad");
			SetRank("DOMMoodSad", 1);
			AddToFaction("DOMTobeComfortedFaction");
			SetRelationshipToPlayer();
			SetExpressionByMood();
			ChooseIdle();
			break;
		case Mood::shock:  // 3288
			SendNotificationAction(name + " " + actorBeVerb + " in shock");
			LogTrace(std::format("mood=shock start {}/{}", mood_swing_ticks, mood_swing_max));
			set_number_of_shock(number_of_shock() + 1);
			SetRank("DOMMoodShock", 1);
			AddToFaction("DOMTobeComfortedFaction");
			TrainAfterShock();
			aa_TurnOffCrimeFaction();
			SetRelationshipToPlayer();
			SetExpressionByMood();
			ChooseIdle();
			break;
		case Mood::broken:  // 3504
			SendNotificationAction(name + " " + actorBeVerb + " broken");
			LogTrace(std::format("mood=broken start {}/{}", mood_swing_ticks, mood_swing_max));
			set_number_of_broken(number_of_broken() + 1);
			SetRank("DOMMoodBroken", 1);
			TrainBroken();
			aa_TurnOffCrimeFaction();
			SetRelationshipToPlayer();
			SetExpressionByMood();
			ChooseIdle();
			broken_time = GetCurrentGameTime();
			break;
		case Mood::neutral:  // 3656
			if (is_slave()) {
				mood_swing_max /= 5;
			}
			LogTrace(std::format("mood=neutral start {}/{}", mood_swing_ticks, mood_swing_max));
			SendNotificationAction(name + " cools down");
			SetRank("DOMMoodNeutral", 1);
			SetExpressionByMood();
			ChooseIdle();
			break;
		case Mood::fine:  // 3776
			LogTrace(std::format("mood=fine start {}/{}", mood_swing_ticks, mood_swing_max));
			SendNotificationAction(name + " " + actorBeVerb + " fine");
			SetRank("DOMMoodHappy", 1);
			SetRelationshipToPlayer();
			SetExpressionByMood();
			break;
		case Mood::happy:  // 3869
			LogTrace(std::format("mood=happy start {}/{}", mood_swing_ticks, mood_swing_max));
			SendNotificationAction(name + " " + actorBeVerb + " happy");
			SetRank("DOMMoodHappy", 2);
			SetRelationshipToPlayer();
			SetExpressionByMood();
			break;
		case Mood::loyal:  // 3962
			SendNotificationActionMaster(name + " " + actorBeVerb + " now loyal to ", "");
			LogTrace(std::format("mood=loyal start {}/{}", mood_swing_ticks, mood_swing_max));
			set_number_of_brainwashed(number_of_brainwashed() + 1);
			SetRank("DOMMoodLoyal", 1);
			TrainResignation(30.0f);
			TrainRespect(30.0f);
			TrainFear(30.0f);
			TrainAnger(30.0f);
			aa_TurnOffCrimeFaction();
			SetRelationshipToPlayer();
			SetExpressionByMood();
			ChooseIdle();
			break;
		case Mood::inlove:  // 4240
			mood_swing_max *= 3;
			SendNotificationActionMaster(name + " " + actorBeVerb + " in love with ", "");
			LogTrace(std::format("mood=inlove start {}/{}", mood_swing_ticks, mood_swing_max));
			set_number_of_brainwashed(number_of_brainwashed() + 1);
			SetRank("DOMMoodInlove", 1);
			TrainInLove();
			ClearLastPunishmentReason();
			aa_TurnOffCrimeFaction();
			SetRelationshipToPlayer();
			SetExpressionByMood();
			ChooseIdle();
			break;
		case Mood::depressed:  // 4390 (no SetRelationshipToPlayer in DoM)
			mood_swing_max *= 2;
			SendNotificationAction(name + " " + actorBeVerb + " feeling down");
			LogTrace(std::format("mood=depressed start {}/{}", mood_swing_ticks, mood_swing_max));
			SetRank("DOMMoodSad", 3);
			SetRank("DOMMoodInlove", 2);
			AddToFaction("DOMTobeComfortedFaction");
			SetExpressionByMood();
			ChooseIdle();
			break;
		case Mood::insecure:  // 4601 (no SetRelationshipToPlayer in DoM)
			mood_swing_max *= 2;
			SendNotificationAction(name + " " + actorBeVerb + " feeling unwanted");
			LogTrace(std::format("mood=insecure start {}/{}", mood_swing_ticks, mood_swing_max));
			SetRank("DOMMoodAshamed", 3);
			SetRank("DOMMoodInlove", 4);
			AddToFaction("DOMTobeComfortedFaction");
			SetExpressionByMood();
			ChooseIdle();
			break;
		case Mood::jealous:  // 4806 (no SetRelationshipToPlayer in DoM)
			mood_swing_max *= 2;
			SendNotificationAction(name + " is feeling annoyed");
			LogTrace(std::format("mood=jealous start {}/{}", mood_swing_ticks, mood_swing_max));
			SetRank("DOMMoodAngry", 3);
			SetRank("DOMMoodInlove", 3);
			SetExpressionByMood();
			ChooseIdle();
			break;
		case Mood::defiant:  // 5010
			mood_swing_max *= 2;
			LogTrace(std::format("mood=defiant start {}/{}", mood_swing_ticks, mood_swing_max));
			SendNotificationAction(name + " " + actorBeVerb + " defiant");
			SetRank("DOMMoodAngry", 2);
			SetRelationshipToPlayer();
			SetExpressionByMood();
			ChooseIdle();
			break;
		case Mood::crushed:  // 5207
			mood_swing_max *= 2;
			LogTrace(std::format("mood=crushed start {}/{}", mood_swing_ticks, mood_swing_max));
			SendNotificationAction(name + " " + actorBeVerb + " crushed");
			SetRank("DOMMoodSad", 2);
			AddToFaction("DOMTobeComfortedFaction");
			SetRelationshipToPlayer();
			SetExpressionByMood();
			ChooseIdle();
			break;
		case Mood::proud:  // 5412
			mood_swing_max *= 2;
			LogTrace(std::format("mood=proud start {}/{}", mood_swing_ticks, mood_swing_max));
			SendNotificationAction(name + " " + actorBeVerb + " proud");
			SetRank("DOMMoodAshamed", 2);
			SetRelationshipToPlayer();
			SetExpressionByMood();
			ChooseIdle();
			break;
		case Mood::charmed:  // 5574
			LogTrace(std::format("mood=charmed start {}/{}", mood_swing_ticks, mood_swing_max));
			mood_swing_max *= 3;
			SendNotificationAction(name + " " + actorBeVerb + " charmed");
			SetRank("DOMMoodHappy", 3);
			SetRank("DOMMoodInlove", 0);
			TrainInLove();
			ClearLastPunishmentReason();
			aa_TurnOffCrimeFaction();
			SetRelationshipToPlayer();
			SetExpressionByMood();
			ChooseIdle();
			break;
		default:  // 308: nothing
			break;
		}
	}

	void Mind::EndMood()  // 311 (empty), each state's EndMood
	{
		switch (state_) {
		case Mood::empty_minded:  // 1627
			ClearExpression();
			break;
		case Mood::just_captured:  // 1666 (no ClearExpression in DoM)
			RemoveFaction("DOMMoodJustCaptured");
			RemoveFaction("DOMMoodShock");
			break;
		case Mood::angry:  // 1712
		case Mood::defiant:  // 5025
			RemoveFaction("DOMMoodAngry");
			ClearExpression();
			break;
		case Mood::afraid:  // 1910
		case Mood::terrified:  // 2107
		case Mood::scared:  // 2283
			RemoveFaction("DOMMoodAfraid");
			ClearExpression();
			break;
		case Mood::ashamed:  // 2473
		case Mood::proud:  // 5428
			RemoveFaction("DOMMoodAshamed");
			ClearExpression();
			break;
		case Mood::sad:  // 2664
		case Mood::crushed:  // 5225
			RemoveFaction("DOMMoodSad");
			if (!aa_hasTears()) {
				RemoveFaction("DOMTobeComfortedFaction");
			}
			ClearExpression();
			break;
		case Mood::shock:  // 3308
			RemoveFaction("DOMMoodShock");
			if (!aa_hasTears()) {
				RemoveFaction("DOMTobeComfortedFaction");
			}
			ClearExpression();
			break;
		case Mood::broken:  // 3526
			RemoveFaction("DOMMoodBroken");
			ClearExpression();
			break;
		case Mood::neutral:  // 3674
			RemoveFaction("DOMMoodNeutral");
			ClearExpression();
			break;
		case Mood::fine:  // 3791
		case Mood::happy:  // 3884
			RemoveFaction("DOMMoodHappy");
			ClearExpression();
			break;
		case Mood::loyal:  // 3987
			RemoveFaction("DOMMoodLoyal");
			ClearExpression();
			break;
		case Mood::inlove:  // 4266
			RemoveFaction("DOMMoodInlove");
			ClearExpression();
			break;
		case Mood::depressed:  // 4408
			RemoveFaction("DOMMoodSad");
			RemoveFaction("DOMMoodInlove");
			if (!aa_hasTears()) {
				RemoveFaction("DOMTobeComfortedFaction");
			}
			ClearExpression();
			break;
		case Mood::insecure:  // 4619
			RemoveFaction("DOMMoodAshamed");
			RemoveFaction("DOMMoodInlove");
			if (!aa_hasTears()) {
				RemoveFaction("DOMTobeComfortedFaction");
			}
			ClearExpression();
			break;
		case Mood::jealous:  // 4823
			RemoveFaction("DOMMoodAngry");
			RemoveFaction("DOMMoodInlove");
			ClearExpression();
			break;
		case Mood::charmed:  // 5598
			RemoveFaction("DOMMoodHappy");
			RemoveFaction("DOMMoodInlove");
			ClearExpression();
			break;
		default:  // 311: nothing
			break;
		}
	}

	float Mind::GetMoodChance()  // 314, each state's GetMoodChance
	{
		switch (state_) {
		case Mood::angry:
			return GetChanceAngry();  // 1705
		case Mood::afraid:
			return GetChanceAfraid();  // 1902
		case Mood::terrified:
			return GetChanceTerrified();  // 2099
		case Mood::scared:
			return GetChanceScared();  // 2275
		case Mood::ashamed:
			return GetChanceAshamed();  // 2465
		case Mood::sad:
			return GetChanceSad();  // 2656
		case Mood::shock:
			return GetChanceShock();  // 3300
		case Mood::broken:
			return GetChanceBroken();  // 3518
		case Mood::neutral:
			return chance_neutral_;  // 3667
		case Mood::fine:
			return chance_fine_;  // 3783
		case Mood::happy:
			return GetChanceHappy();  // 3876
		case Mood::loyal:
			return GetChanceLoyal();  // 3979
		case Mood::inlove:
			return GetChanceInlove();  // 4258
		case Mood::depressed:
			return GetChanceDepressed();  // 4400
		case Mood::insecure:
			return GetChanceInsecure();  // 4611
		case Mood::jealous:
			return GetChanceJealous();  // 4815
		case Mood::defiant:
			return GetChanceDefiant();  // 5017
		case Mood::crushed:
			return GetChanceCrushed();  // 5217
		case Mood::proud:
			return GetChanceProud();  // 5420
		case Mood::charmed:
			return GetChanceCharmed();  // 5590
		default:
			return -1.0f;  // 314
		}
	}

	void Mind::SetExpressionByMood()  // 1607 (ClearExpression), each state's SetExpressionByMood
	{
		switch (state_) {
		case Mood::just_captured:
			SetExpression(12, 80);  // 1661 surprise
			break;
		case Mood::angry:
			SetExpression(8, 100);  // 1708 anger
			break;
		case Mood::afraid:
			SetExpression(9, 80);  // 1906 fear
			break;
		case Mood::terrified:
			SetExpression(9, 100);  // 2103 fear
			break;
		case Mood::scared:
			SetExpression(9, 60);  // 2279 fear
			break;
		case Mood::ashamed:
			SetExpression(14, 100);  // 2469 disgusted
			break;
		case Mood::sad:
			SetExpression(11, 100);  // 2660 sad
			break;
		case Mood::shock:
			SetExpression(12, 100);  // 3304 surprise
			break;
		case Mood::broken:
			SetExpression(13, 100);  // 3522 puzzled
			break;
		case Mood::neutral:
			SetExpression(7, 100);  // 3670 neutral
			break;
		case Mood::fine:
			SetExpression(10, 60);  // 3787 happy
			break;
		case Mood::happy:
			SetExpression(10, 80);  // 3880 happy
			break;
		case Mood::loyal:
			SetExpression(10, 50);  // 3983 happy
			break;
		case Mood::inlove:
			SetExpression(10, 100);  // 4262 happy
			break;
		case Mood::depressed:
			SetExpression(11, 80);  // 4404 sad
			break;
		case Mood::insecure:
			SetExpression(13, 80);  // 4615 puzzled
			break;
		case Mood::jealous:
			SetExpression(8, 80);  // 4819 anger
			break;
		case Mood::defiant:
			SetExpression(8, 60);  // 5021 anger
			break;
		case Mood::crushed:
			SetExpression(11, 100);  // 5221 sad
			break;
		case Mood::proud:
			SetExpression(14, 80);  // 5424 disgusted
			break;
		case Mood::charmed:
			SetExpression(10, 100);  // 5594 happy
			break;
		default:  // 1607 (empty_minded too)
			ClearExpression();
			break;
		}
	}

	void Mind::SetRelationshipToPlayer()  // 1611 (empty), each state's SetRelationshipToPlayer
	{
		switch (state_) {
		case Mood::just_captured:  // 1688
			if (GetRelationshipRankPlayer() > -2) {
				SetRelationshipRankPlayer(-2);
			}
			break;
		case Mood::angry:  // 1882
			RelationshipDown(-3);
			break;
		case Mood::afraid:  // 2082
		case Mood::terrified:  // 2257
		case Mood::defiant:  // 5201
			RelationshipDown(-2);
			break;
		case Mood::scared:  // 2448
		case Mood::ashamed:  // 2638
		case Mood::sad:  // 2832
		case Mood::crushed:  // 5405
		case Mood::proud:  // 5567
			SetRelationshipRankPlayer(-1);
			break;
		case Mood::shock:  // 3497
			SetRelationshipRankPlayer(0);
			break;
		case Mood::broken:  // 3649
			SetRelationshipRankPlayer(1);
			break;
		case Mood::fine:  // 3862
			if (GetRelationshipRankPlayer() < 2) {
				SetRelationshipRankPlayer(2);
			}
			break;
		case Mood::happy:  // 3955
		case Mood::loyal:  // 4109
			if (GetRelationshipRankPlayer() < 3) {
				SetRelationshipRankPlayer(3);
			}
			break;
		case Mood::inlove:  // 4383
		case Mood::depressed:  // 4594
		case Mood::insecure:  // 4799
		case Mood::jealous:  // 5003
			SetRelationshipRankPlayer(4);
			break;
		case Mood::charmed:  // 5681
			if (GetRelationshipRankPlayer() < 4) {
				SetRelationshipRankPlayer(4);
			}
			break;
		default:  // 1611: nothing (empty_minded, neutral)
			break;
		}
	}

	int Mind::GetMoodIndex()  // 1614: 0 "empty_minded"; every state returns its own index (1 just_captured .. 21 charmed)
	{
		return state_ == Mood::unknown ? 0 : static_cast<int>(state_);
	}

	// ================================================================================ periodic updates

	void Mind::OnMoodUpdateGameTime()  // 363 (empty), each state's OnMoodUpdateGameTime
	{
		switch (state_) {
		case Mood::angry:  // 1717
			mood_swing_ticks += 1;
			if (!MakeRunAway()) {
				if (!RecoverFrom()) {
					SetExpressionByMood();
					aa_TryRemoveTears(2);
					ChooseMoodSpontaneousOnTick(0.1f);
				}
			}
			break;
		case Mood::afraid:  // 1915
		case Mood::scared:  // 2288
			mood_swing_ticks += 1;
			if (!MakeRunAway()) {
				if (!RecoverFrom()) {
					SetExpressionByMood();
					TryFearTears();
					ChooseMoodSpontaneousOnTick(0.1f);
				}
			}
			break;
		case Mood::terrified:  // 2112
		case Mood::depressed:  // 4416
			mood_swing_ticks += 1;
			if (!RecoverFrom()) {
				SetExpressionByMood();
				TrySadnessTears();
				ChooseMoodSpontaneousOnTick(0.1f);
			}
			break;
		case Mood::ashamed:  // 2478
			mood_swing_ticks += 1;
			if (!MakeRunAway()) {
				if (!RecoverFrom()) {
					SetExpressionByMood();
					TryShameTears();
					ChooseMoodSpontaneousOnTick(0.1f);
				}
			}
			break;
		case Mood::sad:  // 2672
		case Mood::crushed:  // 5233
			mood_swing_ticks += 1;
			if (!MakeRunAway()) {
				if (!RecoverFrom()) {
					SetExpressionByMood();
					TrySadnessTears();
					ChooseMoodSpontaneousOnTick(0.1f);
				}
			}
			break;
		case Mood::shock:  // 3316
			mood_swing_ticks += 1;
			if (!RecoverFrom()) {
				SetExpressionByMood();
				TryDistressTears();
				ChooseMoodSpontaneousOnTick(0.1f);
			}
			break;
		case Mood::broken:  // 3531
			{
				const float current_time = GetCurrentGameTime();
				const float elapsed_time = current_time - broken_time;
				broken_time = current_time;
				set_timer_for_broken(timer_for_broken() + elapsed_time);
				mood_swing_ticks += 1;
				if (!RecoverFrom()) {
					SetExpressionByMood();
					TryFearTears();
					ChooseMoodSpontaneousOnTick(0.1f);
				}
			}
			break;
		case Mood::neutral:  // 3679
			mood_swing_ticks += 1;
			if (!MakeRunAway()) {
				SetExpressionByMood();
				aa_TryRemoveTears(1);
				ChooseMoodSpontaneousOnTick(0.1f);
			}
			break;
		case Mood::fine:  // 3796
		case Mood::happy:  // 3889
		case Mood::loyal:  // 3992
		case Mood::inlove:  // 4271
		case Mood::charmed:  // 5604
			mood_swing_ticks += 1;
			SetExpressionByMood();
			aa_TryRemoveTears(1);
			ChooseMoodSpontaneousOnTick(0.1f);
			break;
		case Mood::insecure:  // 4627
			mood_swing_ticks += 1;
			if (!RecoverFrom()) {
				SetExpressionByMood();
				TryShameTears();
				ChooseMoodSpontaneousOnTick(0.1f);
			}
			break;
		case Mood::jealous:  // 4829
			mood_swing_ticks += 1;
			if (!RecoverFrom()) {
				SetExpressionByMood();
				aa_TryRemoveTears(1);
				ChooseMoodSpontaneousOnTick(0.1f);
			}
			break;
		case Mood::defiant:  // 5030
			mood_swing_ticks += 1;
			if (!MakeRunAway()) {
				if (!RecoverFrom()) {
					SetExpressionByMood();
					aa_TryRemoveTears(1);
					ChooseMoodSpontaneousOnTick(0.1f);
				}
			}
			break;
		case Mood::proud:  // 5433 (no tears)
			mood_swing_ticks += 1;
			if (!MakeRunAway()) {
				if (!RecoverFrom()) {
					SetExpressionByMood();
					ChooseMoodSpontaneousOnTick(0.1f);
				}
			}
			break;
		default:  // 363: nothing (empty_minded, just_captured)
			break;
		}
	}

	void Mind::OnMoodUpdate()  // 360 (empty), each state's OnMoodUpdate
	{
		switch (state_) {
		case Mood::angry:  // 1729
		case Mood::afraid:  // 1926
		case Mood::terrified:  // 2121
		case Mood::scared:  // 2299
		case Mood::defiant:  // 5041
			if (!aa_is_moving() && RandomFloat() < 0.05f) {
				ChooseIdle();
			}
			break;
		default:  // 360 and the empty overrides of ashamed, sad, shock, broken, loyal, inlove, depressed, insecure, jealous,
				  // crushed, proud
			break;
		}
	}

	// ================================================================================ events

	void Mind::OnExperiencePain()  // 366 (empty), each state's OnExperiencePain
	{
		switch (state_) {
		case Mood::angry:  // 1735
			mood_swing_ticks += 1;
			if (mood_swing_ticks <= mood_swing_max) {
				ChooseIdle();
				return;
			}
			if (MakeMoodAfraid(0.25f)) {
			} else if (MakeMoodSad(0.15f)) {
			} else {
				ChooseIdle();
			}
			break;
		case Mood::afraid:  // 1932
			mood_swing_ticks += 1;
			if (mood_swing_ticks <= mood_swing_max) {
				ChooseIdle();
				return;
			}
			if (RandomFloat() < (chance_shock_ * 0.1f)) {
				set_mood(Mood::shock);
			} else if (RandomFloat() < (chance_broken_ * 0.05f)) {
				set_mood(Mood::broken);
			} else if (MakeMoodSad(0.1f)) {
			} else if (MakeMoodAshamed(0.2f)) {
			} else if (MakeMoodAngry(0.25f)) {
			} else {
				ChooseIdle();
			}
			break;
		case Mood::terrified:  // 2127
			mood_swing_ticks += 1;
			if (mood_swing_ticks <= mood_swing_max) {
				ChooseIdle();
				return;
			}
			if (RandomFloat() < (chance_shock_ * 0.3f)) {
				set_mood(Mood::shock);
			} else if (RandomFloat() < (chance_broken_ * 0.05f)) {
				set_mood(Mood::broken);
			} else if (MakeMoodSad(0.2f)) {
			} else if (MakeMoodAshamed(0.75f)) {
			} else if (RandomFloat() < 0.25f && RandomFloat() < MOD_Prudence()) {
				MakeCry();
			} else {
				ChooseIdle();
			}
			break;
		case Mood::scared:  // 2305
			mood_swing_ticks += 1;
			if (mood_swing_ticks <= mood_swing_max) {
				ChooseIdle();
				return;
			}
			if (RandomFloat() < (chance_shock_ * 0.1f)) {
				set_mood(Mood::shock);
			} else if (RandomFloat() < (chance_broken_ * 0.05f)) {
				set_mood(Mood::broken);
			} else if (MakeMoodSad(0.15f)) {
			} else if (MakeMoodAngry(0.15f)) {
			} else if (MakeMoodAshamed(0.5f)) {
			} else {
				ChooseIdle();
			}
			break;
		case Mood::ashamed:  // 2495
			mood_swing_ticks += 1;
			if (mood_swing_ticks <= mood_swing_max) {
				ChooseIdle();
				return;
			}
			if (RandomFloat() < (chance_shock_ * 0.25f)) {
				set_mood(Mood::shock);
			} else if (RandomFloat() < (chance_broken_ * 0.05f)) {
				set_mood(Mood::broken);
			} else if (MakeMoodAfraid(0.05f)) {
			} else if (MakeMoodSad(0.1f)) {
			} else if (MakeMoodAngry(0.1f)) {
			} else if (RandomFloat() < 0.25f && RandomFloat() < MOD_Prudence()) {
				MakeCry();
			} else {
				ChooseIdle();
			}
			break;
		case Mood::sad:  // 2686
			mood_swing_ticks += 1;
			if (mood_swing_ticks <= mood_swing_max) {
				ChooseIdle();
				return;
			}
			if (RandomFloat() < (chance_shock_ * 0.5f)) {
				set_mood(Mood::shock);
			} else if (RandomFloat() < (chance_broken_ * 0.1f)) {
				set_mood(Mood::broken);
			} else if (MakeMoodAngry(0.1f)) {
			} else if (MakeMoodAfraid(0.15f)) {
			} else if (MakeMoodAshamed(0.2f)) {
			} else if (RandomFloat() < 0.5f && RandomFloat() < MOD_Prudence()) {
				MakeCry();
			} else {
				ChooseIdle();
			}
			break;
		case Mood::shock:  // 3328
			mood_swing_ticks += 1;
			if (mood_swing_ticks <= mood_swing_max) {
				ChooseIdle();
				return;
			}
			if (RandomFloat() < 0.1f && RandomFloat() - 0.1f < MOD_Prudence()) {
				MakeCry();
			} else if (RandomFloat() < (chance_broken_ * 0.1f)) {
				set_mood(Mood::broken);
			} else {
				ChooseIdle();
			}
			break;
		case Mood::broken:  // 3547
		case Mood::loyal:  // 4003 (0.2)
			mood_swing_ticks += 1;
			if (mood_swing_ticks <= mood_swing_max) {
				ChooseIdle();
				return;
			}
			if (RandomFloat() < (chance_shock_ * (state_ == Mood::broken ? 0.25f : 0.2f))) {
				set_mood(Mood::shock);
			} else {
				ChooseIdle();
			}
			break;
		case Mood::neutral:  // 3688
			mood_swing_ticks += 1;
			if (mood_swing_ticks <= mood_swing_max) {
				ChooseIdle();
				return;
			}
			if (RandomFloat() < (chance_shock_ * 0.25f)) {
				set_mood(Mood::shock);
			} else if (MakeMoodAfraid(0.5f)) {
			} else if (MakeMoodAngry(0.25f)) {
			} else if (MakeMoodSad(0.25f)) {
			} else if (MakeMoodAshamed(0.25f)) {
			} else {
				ChooseIdle();
			}
			break;
		case Mood::fine:  // 3810
		case Mood::happy:  // 3903
			{
				// fine: shock 0.2, afraid 0.35, angry/sad/ashamed 0.2; happy: 0.15, 0.25, 0.15
				const bool  fine = state_ == Mood::fine;
				const float x = fine ? 0.2f : 0.15f;
				mood_swing_ticks += 1;
				if (mood_swing_ticks <= mood_swing_max) {
					ChooseIdle();
					return;
				}
				if (RandomFloat() < (chance_shock_ * x)) {
					set_mood(Mood::shock);
				} else if (MakeMoodAfraid(fine ? 0.35f : 0.25f)) {
				} else if (MakeMoodAngry(x)) {
				} else if (MakeMoodSad(x)) {
				} else if (MakeMoodAshamed(x)) {
				} else {
					ChooseIdle();
				}
			}
			break;
		case Mood::inlove:  // 4282
		case Mood::charmed:  // 5615
			mood_swing_ticks += 1;
			if (mood_swing_ticks <= mood_swing_max) {
				ChooseIdle();
				return;
			}
			if (RandomFloat() < (chance_shock_ * 0.15f)) {
				set_mood(Mood::shock);
			} else if (RandomFloat() < (chance_jealous_ * 0.1f)) {
				set_mood(Mood::jealous);
			} else if (RandomFloat() < (chance_depressed_ * 0.1f)) {
				set_mood(Mood::depressed);
			} else if (RandomFloat() < (chance_insecure_ * 0.1f)) {
				set_mood(Mood::insecure);
			} else {
				ChooseIdle();
			}
			break;
		case Mood::depressed:  // 4430
			mood_swing_ticks += 1;
			if (mood_swing_ticks <= mood_swing_max) {
				ChooseIdle();
				return;
			}
			if (RandomFloat() < (chance_shock_ * 0.25f)) {
				set_mood(Mood::shock);
			} else if (MakeMoodAfraid(0.05f)) {
			} else if (MakeMoodAshamed(0.025f)) {
			} else if (MakeMoodAngry(0.1f)) {
			} else if (RandomFloat() < (chance_insecure_ * 0.05f)) {
				set_mood(Mood::insecure);
			} else if (RandomFloat() < (chance_jealous_ * 0.05f)) {
				set_mood(Mood::jealous);
			} else if (RandomFloat() < 0.5f && RandomFloat() < MOD_Prudence()) {
				MakeCry();
			} else {
				ChooseIdle();
			}
			break;
		case Mood::insecure:  // 4641
			mood_swing_ticks += 1;
			if (mood_swing_ticks <= mood_swing_max) {
				ChooseIdle();
				return;
			}
			if (RandomFloat() < (chance_shock_ * 0.25f)) {
				set_mood(Mood::shock);
			} else if (MakeMoodAfraid(0.05f)) {
			} else if (MakeMoodAngry(0.025f)) {
			} else if (MakeMoodSad(0.1f)) {
			} else if (RandomFloat() < (chance_depressed_ * 0.05f)) {
				set_mood(Mood::depressed);
			} else if (RandomFloat() < (chance_jealous_ * 0.05f)) {
				set_mood(Mood::jealous);
			} else if (RandomFloat() < 0.5f && RandomFloat() < MOD_Anxiety()) {
				MakeAshamed();
			} else {
				ChooseIdle();
			}
			break;
		case Mood::jealous:  // 4841
			mood_swing_ticks += 1;
			if (mood_swing_ticks <= mood_swing_max) {
				ChooseIdle();
				return;
			}
			if (MakeMoodAfraid(0.05f)) {
			} else if (MakeMoodSad(0.025f)) {
			} else if (MakeMoodAshamed(0.1f)) {
			} else if (RandomFloat() < (chance_insecure_ * 0.05f)) {
				set_mood(Mood::insecure);
			} else if (RandomFloat() < (chance_depressed_ * 0.05f)) {
				set_mood(Mood::depressed);
			} else {
				ChooseIdle();
			}
			break;
		case Mood::defiant:  // 5047
			mood_swing_ticks += 1;
			if (mood_swing_ticks <= mood_swing_max) {
				ChooseIdle();
				return;
			}
			if (RandomFloat() < (chance_shock_ * 0.1f)) {
				set_mood(Mood::shock);
			} else if (RandomFloat() < (chance_broken_ * 0.05f)) {
				set_mood(Mood::broken);
			} else if (MakeMoodSad(0.15f)) {
			} else if (MakeMoodAfraid(0.15f)) {
			} else if (MakeMoodAshamed(0.5f)) {
			} else {
				ChooseIdle();
			}
			break;
		case Mood::crushed:  // 5247
			mood_swing_ticks += 1;
			if (mood_swing_ticks <= mood_swing_max) {
				ChooseIdle();
				return;
			}
			if (RandomFloat() < (chance_shock_ * 0.1f)) {
				set_mood(Mood::shock);
			} else if (RandomFloat() < (chance_broken_ * 0.05f)) {
				set_mood(Mood::broken);
			} else if (MakeMoodAngry(0.15f)) {
			} else if (MakeMoodAfraid(0.15f)) {
			} else if (RandomFloat() < (chance_proud_ * 0.2f)) {
				set_mood(Mood::proud);
			} else if (RandomFloat() < 0.5f && RandomFloat() < MOD_Prudence()) {
				MakeCry();
			} else {
				ChooseIdle();
			}
			break;
		case Mood::proud:  // 5450
			mood_swing_ticks += 1;
			if (mood_swing_ticks <= mood_swing_max) {
				ChooseIdle();
				return;
			}
			if (MakeMoodAngry(0.1f)) {
			} else if (MakeMoodAfraid(0.05f)) {
			} else {
				ChooseIdle();
			}
			break;
		default:  // 366: nothing (empty_minded, just_captured)
			break;
		}
	}

	void Mind::OnEndPunishment(float severity)  // 9306 default, each state's OnEndPunishment
	{
		switch (state_) {
		case Mood::angry:  // 1750 extra guilt training
		case Mood::jealous:  // 4862
		case Mood::defiant:  // 5068
			TrainAnger(severity * 0.1f * MOD_Gentleness());
			break;
		case Mood::afraid:  // 1955 extra fear and anger training
			TrainAnger(severity * 0.05f);
			TrainFear(severity * 0.05f);
			break;
		case Mood::terrified:  // 2148 extra fear and resignation training
			TrainFear(severity * 0.05f);
			TrainResignation(severity * 0.05f);
			break;
		case Mood::scared:  // 2324 extra fear training
			TrainFear(severity * 0.1f);
			break;
		case Mood::sad:  // 2707. DoM bug, fixed: DoM's comment says "extra resignation training" but it trained humiliation
			TrainResignation(severity * 0.1f);
			break;
		case Mood::ashamed:  // 2516 extra humiliation training
		case Mood::insecure:  // 4662
		case Mood::crushed:  // 5268
		case Mood::proud:  // 5463
			TrainHumiliation(severity * 0.1f);
			break;
		case Mood::shock:  // 3342 extra training
			TrainSubmission(severity * 0.1f);
			TrainFear(severity * 0.1f);
			TrainHumiliation(severity * 0.1f);
			TrainAnger(severity * 0.2f);
			TrainResignation(severity * 0.1f);
			TrainRespect(severity * 0.1f);
			break;
		case Mood::depressed:  // 4451 extra resignation training
			TrainResignation(severity * 0.1f);
			break;
		default:  // 9306
			if (!aa_CanTalk()) {
				return;
			}
			if (!WillTalkUnderPain()) {
				return;
			}
			ChooseTopic();
			return;
		}
		// every state override: talks unless it can neither talk nor bears to talk under pain (the default above asks
		// both separately: DoM's own difference, kept)
		if (!aa_CanTalk() && !WillTalkUnderPain()) {
			return;
		}
		ChooseTopic();
	}

	void Mind::OnEndSex(bool had_orgasm)  // 369 (empty), each state's OnEndSex (arousal is not ported: is_aroused_for_ stays 0)
	{
		switch (state_) {
		case Mood::angry:  // 1764
			mood_swing_ticks += 1;
			if (had_orgasm && MakeMoodAshamed(1.0f)) {
			} else if (is_aroused_for_ > 0 && MakeMoodAshamed(0.5f)) {
			} else if (MakeMoodAshamed(0.25f)) {
			} else if (!(is_aroused_for_ > 0) && MakeMoodSad(0.15f)) {
			} else {
				ChooseIdle();
			}
			break;
		case Mood::afraid:  // 1964
			mood_swing_ticks += 1;
			if (RandomFloat() < (chance_shock_ * 0.1f)) {
				set_mood(Mood::shock);
				return;
			}
			if (had_orgasm && MakeMoodAshamed(1.0f)) {
			} else if (is_aroused_for_ > 0 && MakeMoodAshamed(0.5f)) {
			} else if (MakeMoodAshamed(0.25f)) {
			} else if (!(is_aroused_for_ > 0) && MakeMoodSad(0.25f)) {
			} else if (MakeMoodAngry(0.25f)) {
			} else {
				ChooseIdle();
			}
			break;
		case Mood::terrified:  // 2157
			mood_swing_ticks += 1;
			if (RandomFloat() < (chance_shock_ * 0.4f)) {
				set_mood(Mood::shock);
				return;
			}
			if (had_orgasm && MakeMoodAshamed(1.0f)) {
			} else if (is_aroused_for_ > 0 && MakeMoodAshamed(1.0f)) {
			} else if (MakeMoodAshamed(0.75f)) {
			} else if (!(is_aroused_for_ > 0) && MakeMoodSad(0.5f)) {
			} else if (RandomFloat() < 0.25f && RandomFloat() < MOD_Prudence()) {
				MakeCry();
			} else {
				ChooseIdle();
			}
			break;
		case Mood::scared:  // 2332
			mood_swing_ticks += 1;
			if (RandomFloat() < (chance_shock_ * 0.1f)) {
				set_mood(Mood::shock);
				return;
			}
			if (had_orgasm && MakeMoodAshamed(1.0f)) {
			} else if (is_aroused_for_ > 0 && MakeMoodAshamed(0.5f)) {
			} else if (MakeMoodAshamed(0.25f)) {
			} else if (RandomFloat() < (chance_broken_ * 0.05f)) {
				set_mood(Mood::broken);
			} else if (!(is_aroused_for_ > 0) && MakeMoodSad(0.15f)) {
			} else if (RandomFloat() < 0.1f && RandomFloat() < MOD_Prudence()) {
				MakeCry();
			} else {
				ChooseIdle();
			}
			break;
		case Mood::ashamed:  // 2525
			mood_swing_ticks += 1;
			if (RandomFloat() < (chance_shock_ * 0.25f)) {
				set_mood(Mood::shock);
				return;
			}
			if (RandomFloat() < (chance_broken_ * 0.05f)) {
				set_mood(Mood::broken);
			} else if (!(is_aroused_for_ > 0) && MakeMoodSad(0.1f)) {
			} else if (RandomFloat() < 0.5f && RandomFloat() < MOD_Prudence()) {
				MakeCry();
			} else {
				ChooseIdle();
			}
			break;
		case Mood::sad:  // 2716
			mood_swing_ticks += 1;
			if (RandomFloat() < (chance_shock_ * 0.5f)) {
				set_mood(Mood::shock);
				return;
			}
			if (had_orgasm && MakeMoodAshamed(1.0f)) {
			} else if (is_aroused_for_ > 0 && MakeMoodAshamed(0.5f)) {
			} else if (MakeMoodAshamed(0.25f)) {
			} else if (RandomFloat() < (chance_broken_ * 0.1f)) {
				set_mood(Mood::broken);
			} else if (RandomFloat() < 0.5f && RandomFloat() < MOD_Prudence()) {
				MakeCry();
			} else {
				ChooseIdle();
			}
			break;
		case Mood::shock:  // 3355
			mood_swing_ticks += 1;
			if (had_orgasm && MakeMoodAshamed(1.0f)) {
			} else if (is_aroused_for_ > 0 && MakeMoodAshamed(0.5f)) {
			} else if (MakeMoodAshamed(0.25f)) {
			} else if (RandomFloat() < 0.1f && RandomFloat() - 0.1f < MOD_Prudence()) {
				MakeCry();
			} else if (RandomFloat() < (chance_broken_ * 0.1f)) {
				set_mood(Mood::broken);
			} else {
				ChooseIdle();
			}
			break;
		case Mood::broken:  // 3559
			mood_swing_ticks += 1;
			if (RandomFloat() < (chance_shock_ * 0.25f)) {
				set_mood(Mood::shock);
				return;
			}
			if (had_orgasm && MakeMoodAshamed(0.25f)) {
			} else if (is_aroused_for_ > 0 && MakeMoodAshamed(0.1f)) {
			} else if (MakeMoodAshamed(0.05f)) {
			} else if (!(is_aroused_for_ > 0) && MakeMoodSad(0.05f)) {
			} else if (RandomFloat() < 0.2f && RandomFloat() < MOD_Prudence()) {
				MakeCry();
			} else {
				ChooseIdle();
			}
			break;
		case Mood::neutral:  // 3709
		case Mood::fine:  // 3829 (0.1)
		case Mood::happy:  // 3922 (0.05)
			{
				const float x = state_ == Mood::neutral ? 0.25f : state_ == Mood::fine ? 0.1f : 0.05f;
				const float xa = state_ == Mood::neutral ? 1.0f : x;  // the first "ashamed after an orgasm" chance
				const float xb = state_ == Mood::neutral ? 0.5f : x;  // the "aroused" chance
				mood_swing_ticks += 1;
				if (RandomFloat() < (chance_shock_ * x)) {
					set_mood(Mood::shock);
					return;
				}
				if (had_orgasm && MakeMoodAshamed(xa)) {
				} else if (is_aroused_for_ > 0 && MakeMoodAshamed(xb)) {
				} else if (MakeMoodAshamed(x)) {
				} else if (!(is_aroused_for_ > 0) && MakeMoodSad(x)) {
				} else if ((!had_orgasm) && MakeMoodAngry(x)) {
				} else {
					ChooseIdle();
				}
			}
			break;
		case Mood::loyal:  // 4016
			mood_swing_ticks += 1;
			if ((!had_orgasm) && !(is_aroused_for_ > 0) && RandomFloat() < (chance_shock_ * 0.2f)) {
				set_mood(Mood::shock);
				return;
			}
			if (had_orgasm && RandomFloat() < chance_inlove_ * 0.5f) {
				set_mood(Mood::inlove);
				return;
			}
			if (had_orgasm && MakeMoodAshamed(0.2f)) {
			} else if (is_aroused_for_ > 0 && MakeMoodAshamed(0.1f)) {
			} else if (MakeMoodAshamed(0.05f)) {
			} else if (!(is_aroused_for_ > 0) && MakeMoodSad(0.05f)) {
			} else if (RandomFloat() < 0.1f && RandomFloat() < MOD_Prudence()) {
				MakeCry();
			} else {
				ChooseIdle();
			}
			break;
		case Mood::inlove:  // 4300
		case Mood::charmed:  // 5633
			mood_swing_ticks += 1;
			ChooseIdle();
			break;
		case Mood::depressed:  // 4460
		case Mood::insecure:  // 4671
		case Mood::jealous:  // 4870
			{
				mood_swing_ticks += 1;
				const float xs = chance_inlove_;
				if (had_orgasm && RandomFloat() < xs) {
					set_mood(Mood::inlove);
				} else if (is_aroused_for_ > 0 && RandomFloat() < xs * 0.5f) {
					set_mood(Mood::inlove);
				} else if (RandomFloat() < xs * 0.25f) {
					set_mood(Mood::inlove);
				} else if (state_ == Mood::depressed && RandomFloat() < 0.5f && RandomFloat() < MOD_Prudence()) {
					MakeCry();
				} else if (state_ == Mood::insecure && RandomFloat() < 0.5f && RandomFloat() < MOD_Prudence()) {
					MakeAshamed();
				} else {
					ChooseIdle();
				}
			}
			break;
		case Mood::defiant:  // 5077
			mood_swing_ticks += 1;
			if (had_orgasm && MakeMoodAshamed(1.0f)) {
			} else if (is_aroused_for_ > 0 && MakeMoodAshamed(0.5f)) {
			} else if (MakeMoodAshamed(0.25f)) {
			} else if (RandomFloat() < (chance_broken_ * 0.05f)) {
				set_mood(Mood::broken);
			} else if (!(is_aroused_for_ > 0) && MakeMoodSad(0.15f)) {
			} else {
				ChooseIdle();
			}
			break;
		case Mood::crushed:  // 5277
			{
				mood_swing_ticks += 1;
				if (RandomFloat() < (chance_shock_ * 0.25f)) {
					set_mood(Mood::shock);
					return;
				}
				if (had_orgasm && MakeMoodAshamed(1.0f)) {
					return;
				}
				const float xs = chance_proud_;
				if (is_aroused_for_ > 0 && RandomFloat() < xs * 0.25f) {
					set_mood(Mood::proud);
				} else if (RandomFloat() < xs * 0.1f) {
					set_mood(Mood::proud);
				} else if (RandomFloat() < (chance_broken_ * 0.05f)) {
					set_mood(Mood::broken);
				} else if (RandomFloat() < 0.5f && RandomFloat() < MOD_Prudence()) {
					MakeCry();
				} else {
					ChooseIdle();
				}
			}
			break;
		case Mood::proud:  // 5472
			mood_swing_ticks += 1;
			if (RandomFloat() < (chance_shock_ * 0.25f)) {
				set_mood(Mood::shock);
				return;
			}
			if (MakeMoodAngry(0.1f)) {
			} else if (MakeMoodAfraid(0.05f)) {
			} else {
				ChooseIdle();
			}
			break;
		default:  // 369: nothing (empty_minded, just_captured)
			break;
		}
	}

	void Mind::OnToldOff(int ireason)  // 9316 default, each state's OnToldOff
	{
		switch (state_) {
		case Mood::empty_minded:  // 1635
		case Mood::just_captured:  // 1675
			break;
		case Mood::shock:  // 3430
			ChooseIdle();
			break;
		case Mood::angry:  // 1855
		case Mood::broken:  // 3628
		case Mood::loyal:  // 4085
		case Mood::inlove:  // 4359
		case Mood::depressed:  // 4568
		case Mood::insecure:  // 4777
		case Mood::jealous:  // 4973
		case Mood::defiant:  // 5179
			ChooseMoodSpontaneous(0.1f);
			ChooseIdle();
			break;
		default:  // 9316
			ChooseMoodSpontaneous(0.1f);
			if (!aa_canIdle()) {
				return;
			}
			// Idle should be adapted to reason
			if (RandomFloat() < MOD_Authority()) {
				aa_Anim_LookDown();
				return;
			} else if (RandomFloat() > MOD_Discipline()) {
				if (RandomFloat() < MOD_Impatience() && RandomFloat() * 100.0f > respect_training()) {
					aa_Anim_AggressiveGesture();
					set_was_respectful(false);
					SetNextPunishmentReasonSilent(13);  // "being disrespectful"
				} else {
					aa_Anim_CrossArms();
				}
				return;
			} else if (ireason == 25 && RandomFloat() < MOD_Fearfulness()) {  // "running away"
				aa_Anim_Cower();
				SetNextPunishmentReasonSilent(3);  // "cowering"
				return;
			} else if (ireason == 20 && RandomFloat() < MOD_Naivety()) {  // "refusing to masturbate"
				if (TryCoverSelf()) {
					return;
				}
			} else {
				ChooseIdle();
				return;
			}
			ChooseDrunkIdle();
			break;
		}
	}

	// ================================================================================ idles and topics

	void Mind::ChooseIdle()  // 568 default, each state's ChooseIdle
	{
		switch (state_) {
		case Mood::empty_minded:  // 1631
		case Mood::just_captured:  // 1672
		case Mood::fine:  // 3803
		case Mood::happy:  // 3896
		case Mood::charmed:  // 5611
			return;
		default:
			break;
		}
		if (state_ != Mood::angry && state_ != Mood::afraid && state_ != Mood::terrified && state_ != Mood::scared && state_ != Mood::ashamed &&
			state_ != Mood::sad && state_ != Mood::shock && state_ != Mood::broken && state_ != Mood::loyal && state_ != Mood::inlove &&
			state_ != Mood::depressed && state_ != Mood::insecure && state_ != Mood::jealous && state_ != Mood::defiant && state_ != Mood::crushed &&
			state_ != Mood::proud) {
			// 568 (and neutral, which keeps it)
			if (aa_canIdle()) {
				ChooseDefaultIdle();
			}
			ChooseDrunkIdle();  // return to drunk state
			return;
		}
		if (!aa_canIdle()) {
			return;
		}
		switch (state_) {
		case Mood::angry:  // 1838 Slave is angry
			if (RandomFloat() < MOD_Forgiveness() && RandomFloat() * 100.0f > respect_training()) {
				aa_Anim_AggressiveGesture();
				set_was_respectful(false);
				SetNextPunishmentReasonSilent(13);  // "being disrespectful"
			} else if (RandomFloat() < MOD_Resentment()) {
				aa_Anim_CrossArms();
			} else {
				ChooseDefaultIdle();
			}
			break;
		case Mood::afraid:  // 2036 Slave is afraid
		case Mood::scared:  // 2410 Slave is scared
			if (RandomFloat() < MOD_Fearfulness()) {
				aa_Anim_Nervous();
			} else if (RandomFloat() < MOD_Humility()) {
				aa_Anim_PleaseStop();
				SetNextPunishmentReasonSilent(1);  // "begging to stop"
			} else {
				ChooseDefaultIdle();
			}
			break;
		case Mood::terrified:  // 2215 Slave is terrified
			if (RandomFloat() > MOD_Prudence()) {
				aa_Anim_Cower();
				SetNextPunishmentReasonSilent(3);  // "cowering"
			} else {
				aa_Anim_Cries();
				SetNextPunishmentReasonSilent(4);  // "crying"
				SetNextPraiseReasonSilent(4);      // "crying"
			}
			break;
		case Mood::ashamed:  // 2595 Slave is ashamed
			if (RandomFloat() * 100.0f > HEXACO_eXtraversion() && RandomFloat() * 100.0f > humiliation()) {
				TryCoverSelf();
			} else {
				ChooseDefaultIdle();
			}
			break;
		case Mood::sad:  // 2791 Slave is sad
		case Mood::crushed:  // 5363
			if (RandomFloat() < MOD_Prudence()) {
				aa_Anim_Cries();
				SetNextPunishmentReasonSilent(4);  // "crying"
				SetNextPraiseReasonSilent(4);      // "crying"
			} else {
				ChooseDefaultIdle();
			}
			break;
		case Mood::shock:  // 3409 Slave is in shock
			if (RandomFloat() < MOD_Panic()) {
				aa_Anim_Shocked();
			} else if (RandomFloat() > MOD_Prudence()) {
				aa_Anim_Cower();
				SetNextPunishmentReasonSilent(3);  // "cowering"
			} else {
				aa_Anim_Cries();
				SetNextPunishmentReasonSilent(4);  // "crying"
				SetNextPraiseReasonSilent(4);      // "crying"
			}
			break;
		case Mood::broken:  // 3611 slave is broken
			if (is_slave() && RandomFloat() * 42.0f < total_training_) {
				aa_Anim_Salute();
				AddNextPraiseReason(1);  // "being a good slave"
			} else {
				ChooseDefaultIdle();
			}
			break;
		case Mood::loyal:  // 4067 slave is loyal
		case Mood::inlove:  // 4341 slave is inlove
			if (is_slave() && RandomFloat() * 83.3f < total_training_) {
				aa_Anim_Salute();
				AddNextPraiseReason(1);  // "being a good slave"
			} else {
				ChooseDefaultIdle();
			}
			break;
		case Mood::depressed:  // 4544 slave is inlove and depressed
			if (RandomFloat() < MOD_Prudence()) {
				aa_Anim_Cries();
				SetNextPunishmentReasonSilent(4);  // "crying"
				SetNextPraiseReasonSilent(4);      // "crying"
			} else if (is_slave() && RandomFloat() * 83.3f < total_training_) {
				aa_Anim_Salute();
				AddNextPraiseReason(1);  // "being a good slave"
			} else {
				ChooseDefaultIdle();
			}
			break;
		case Mood::insecure:  // 4755 (DoM's comment says "inlove and depressed")
			if (RandomFloat() < MOD_Naivety()) {
				TryCoverSelf();
			} else if (is_slave() && RandomFloat() * 83.3f < total_training_) {
				aa_Anim_Salute();
				AddNextPraiseReason(1);  // "being a good slave"
			} else {
				ChooseDefaultIdle();
			}
			break;
		case Mood::jealous:  // 4951 slave is inlove and jealous
			if (RandomFloat() < MOD_Dependence()) {
				aa_Anim_CrossArms();
				SetNextPunishmentReasonSilent(11);  // "being jealous"
			} else if (is_slave() && RandomFloat() * 83.3f < total_training_) {
				aa_Anim_Salute();
				AddNextPraiseReason(1);  // "being a good slave"
			} else {
				ChooseDefaultIdle();
			}
			break;
		case Mood::defiant:  // 5157 (DoM's comment says "Slave is angry")
			if (RandomFloat() > MOD_Inquisitiveness() && RandomFloat() * 100.0f > respect_training()) {
				aa_Anim_AggressiveGesture();
				set_was_respectful(false);
				SetNextPunishmentReasonSilent(13);  // "being disrespectful"
			} else if (RandomFloat() < MOD_Resentment()) {
				aa_Anim_CrossArms();
			} else {
				ChooseDefaultIdle();
			}
			break;
		case Mood::proud:  // 5527 Slave is proud
			if (RandomFloat() < MOD_SelfEsteem() && RandomFloat() * 100.0f < humiliation()) {
				aa_Anim_CrossArms();
			} else {
				ChooseDefaultIdle();
			}
			break;
		default:
			break;
		}
		ChooseDrunkIdle();
	}

	void Mind::ChooseTopic()  // 583 (empty), each state's ChooseTopic: DOM_Actor.ChooseComment<X>(PlayerRef)
	{
		switch (state_) {
		case Mood::angry:
			aa_ChooseComment("Angry");  // 1851
			break;
		case Mood::afraid:
			aa_ChooseComment("Afraid");  // 2050
			break;
		case Mood::terrified:
			aa_ChooseComment("Terror");  // 2230
			break;
		case Mood::scared:
			aa_ChooseComment("Scared");  // 2424
			break;
		case Mood::ashamed:
			aa_ChooseComment("Ashamed");  // 2606
			break;
		case Mood::sad:
			aa_ChooseComment("Sad");  // 2804
			break;
		case Mood::shock:
			aa_ChooseComment("Shocked");  // 3426
			break;
		case Mood::broken:
			aa_ChooseComment("Broken");  // 3624
			break;
		case Mood::fine:
			aa_ChooseComment("Fine");  // 3806
			break;
		case Mood::happy:
			aa_ChooseComment("Happy");  // 3899
			break;
		case Mood::loyal:
			aa_ChooseComment("Loyal");  // 4081
			break;
		case Mood::inlove:
			aa_ChooseComment("Love");  // 4355
			break;
		case Mood::depressed:
			aa_ChooseComment("Depressed");  // 4564
			break;
		case Mood::insecure:
			aa_ChooseComment("Insecure");  // 4773
			break;
		case Mood::jealous:
			aa_ChooseComment("Jealous");  // 4969
			break;
		case Mood::defiant:
			aa_ChooseComment("Defiant");  // 5175
			break;
		case Mood::crushed:
			aa_ChooseComment("Crushed");  // 5377
			break;
		case Mood::proud:
			aa_ChooseComment("Proud");  // 5538
			break;
		case Mood::charmed:
			aa_ChooseComment("Charmed");  // 5614
			break;
		default:  // 583: nothing
			break;
		}
	}

	// ================================================================================ obedience and state queries

	bool Mind::IsBrokenToObey()  // 372 false; shock 3434, broken 3633
	{
		return state_ == Mood::shock || state_ == Mood::broken;
	}

	bool Mind::IsScaredToObey()  // 376 false; just_captured 1678, afraid 2054, terrified 2234, scared 2428
	{
		return state_ == Mood::just_captured || state_ == Mood::afraid || state_ == Mood::terrified || state_ == Mood::scared;
	}

	bool Mind::IsObedient()  // 407 true; empty_minded 1638 false; the active moods obey only while timer_obedient runs
	{
		switch (state_) {
		case Mood::empty_minded:
			return false;
		case Mood::angry:  // 1860
		case Mood::afraid:  // 2058
		case Mood::scared:  // 2432
		case Mood::ashamed:  // 2610
		case Mood::sad:  // 2808
		case Mood::neutral:  // 3758
		case Mood::defiant:  // 5184
		case Mood::crushed:  // 5381
		case Mood::proud:  // 5542
			return timer_obedient > 0;
		default:
			return true;
		}
	}

	// DoM bug, fixed: the states passed the training stat in percent (0..100) to GetReactionChance, which expects 0..1
	// (WillObey divides by 100): a trained stat made the factor strongly negative, so the "not in the mood" refusal of
	// WillObey could never happen. Here every stat is divided by 100 as WillObey does.
	float Mind::MoodReactionFactor()  // 411 0.0; empty_minded 1642 1.0
	{
		switch (state_) {
		case Mood::empty_minded:
			return 1.0f;
		case Mood::angry:
			return gen_GetReactionChance(MOD_Independance(), anger_training() / 100.0f, 1.0f);  // 1867
		case Mood::afraid:
			return gen_GetReactionChance(MOD_Bravery(), fear_training() / 100.0f, 1.0f);  // 2065
		case Mood::scared:
			return gen_GetReactionChance(MOD_Cool(), fear_training() / 100.0f, 1.0f);  // 2439
		case Mood::ashamed:
			return gen_GetReactionChance(MOD_Composure(), humiliation() / 100.0f, 1.0f);  // 2617
		case Mood::sad:
			return gen_GetReactionChance(MOD_Recklessness(), resignation() / 100.0f, 1.0f);  // 2815
		case Mood::neutral:
			return gen_GetReactionChance(MOD_Defiance(), respect_training() / 100.0f, 1.0f);  // 3765
		case Mood::defiant:
			return gen_GetReactionChance(MOD_Independance(), respect_training() / 100.0f, 1.0f);  // 5191
		case Mood::crushed:
			return gen_GetReactionChance(MOD_Recklessness(), resignation() / 100.0f, 1.0f);  // 5388
		case Mood::proud:
			return gen_GetReactionChance(MOD_SelfEsteem(), humiliation() / 100.0f, 1.0f);  // 5549
		default:
			return 0.0f;
		}
	}

	bool Mind::IsDevoted()  // 415 false; loyal 4090, inlove 4364, depressed 4573, insecure 4782, jealous 4978
	{
		return state_ == Mood::loyal || state_ == Mood::inlove || state_ == Mood::depressed || state_ == Mood::insecure || state_ == Mood::jealous;
	}

	bool Mind::IsBrainwashed()  // 419 false; shock 3438, broken 3637, loyal, inlove, depressed, insecure, jealous
	{
		return state_ == Mood::shock || state_ == Mood::broken || IsDevoted();
	}

	bool Mind::IsInLove()  // 423 false; inlove 4372, depressed 4581, insecure 4790, jealous 4986, charmed 5665
	{
		return state_ == Mood::inlove || state_ == Mood::depressed || state_ == Mood::insecure || state_ == Mood::jealous || state_ == Mood::charmed;
	}

	bool Mind::IsHappy()  // 427 false; fine 3853, happy 3946, charmed 5669
	{
		return state_ == Mood::fine || state_ == Mood::happy || state_ == Mood::charmed;
	}

	bool Mind::IsAngry()  // 459 false; angry 1871, jealous 4990, defiant 5195
	{
		return state_ == Mood::angry || state_ == Mood::jealous || state_ == Mood::defiant;
	}

	bool Mind::IsAfraid()  // 463 false; afraid 2069, terrified 2238, scared 2443
	{
		return state_ == Mood::afraid || state_ == Mood::terrified || state_ == Mood::scared;
	}

	bool Mind::IsShocked()  // 467 false; just_captured 1682, shock 3486, crushed 5400
	{
		return state_ == Mood::just_captured || state_ == Mood::shock || state_ == Mood::crushed;
	}

	bool Mind::IsAshamed()  // 471 false; ashamed 2491, insecure 4794, proud 5446
	{
		return state_ == Mood::ashamed || state_ == Mood::insecure || state_ == Mood::proud;
	}

	bool Mind::IsSad()  // 475 false; sad 2819, depressed 4585, crushed 5392
	{
		return state_ == Mood::sad || state_ == Mood::depressed || state_ == Mood::crushed;
	}

	bool Mind::IsCrying()  // 479 actor_alias.hasTears(); sad 2823, depressed 4589, crushed 5396: true
	{
		if (state_ == Mood::sad || state_ == Mood::depressed || state_ == Mood::crushed) {
			return true;
		}
		return aa_hasTears();
	}

	bool Mind::IsShamed()  // 486 actor_alias.is_shamed; ashamed 2629: true
	{
		if (state_ == Mood::ashamed) {
			return true;
		}
		return aa_is_shamed();
	}

	bool Mind::IsFeelingAshamed()  // 500 feels ashamed even though mood is not necessarily ashamed; ashamed 2625: true
	{
		if (state_ == Mood::ashamed) {
			return true;
		}
		return RandomFloat() < chance_ashamed_;
	}

	// ================================================================================ multipliers

	float Mind::getSexMultiplier(bool is_oral, bool is_vaginal, bool is_anal)  // 508 MOD_Anxiety
	{
		switch (state_) {
		case Mood::angry:  // 1777
			return is_anal ? 1.6f * MOD_Anxiety() : MOD_Anxiety();
		case Mood::afraid:  // 1989
		case Mood::terrified:  // 2189
		case Mood::scared:  // 2365
			return is_vaginal ? 1.6f * MOD_Anxiety() : MOD_Anxiety();
		case Mood::ashamed:  // 2555
			return 2.0f * MOD_Anxiety();
		case Mood::sad:  // 2753
			return is_oral ? 1.6f * MOD_Anxiety() : MOD_Anxiety();
		case Mood::shock:  // 3384
		case Mood::proud:  // 5500
			return 1.5f * MOD_Anxiety();
		case Mood::neutral:  // 3730
			return 0.5f * MOD_Anxiety();
		case Mood::inlove:  // 4305
		case Mood::charmed:  // 5638
			return 2.0f * MOD_Anxiety();
		case Mood::depressed:  // 4489
			return is_oral ? 3.0f * MOD_Anxiety() : 0.5f * MOD_Anxiety();
		case Mood::insecure:  // 4700
			return is_vaginal ? 3.0f * MOD_Anxiety() : 0.5f * MOD_Anxiety();
		case Mood::jealous:  // 4895
			return is_anal ? 3.0f * MOD_Anxiety() : 0.5f * MOD_Anxiety();
		case Mood::crushed:  // 5323
			return is_oral ? 1.2f * MOD_Anxiety() : MOD_Anxiety();
		default:
			return MOD_Anxiety();
		}
	}

	float Mind::getRapeMultiplier()  // 512 MOD_Liveliness
	{
		switch (state_) {
		case Mood::afraid:
			return 0.8f * MOD_Liveliness();  // 2000
		case Mood::terrified:
			return 1.2f * MOD_Liveliness();  // 2200
		case Mood::ashamed:  // 2559
		case Mood::shock:  // 3392
		case Mood::defiant:  // 5121
		case Mood::crushed:  // 5319
			return 1.5f * MOD_Liveliness();
		case Mood::neutral:  // 3734
		case Mood::depressed:  // 4501
			return 0.5f * MOD_Liveliness();
		case Mood::inlove:  // 4309
		case Mood::insecure:  // 4708
		case Mood::proud:  // 5504
		case Mood::charmed:  // 5642
			return 2.0f * MOD_Liveliness();
		case Mood::jealous:
			return 3.0f * MOD_Liveliness();  // 4907
		default:
			return MOD_Liveliness();
		}
	}

	float Mind::getPainMultiplier()  // 516 MOD_Sincerity
	{
		switch (state_) {
		case Mood::angry:  // 1784
		case Mood::sad:  // 2741
		case Mood::crushed:  // 5307
		case Mood::proud:  // 5508
			return 1.5f * MOD_Sincerity();
		case Mood::afraid:
			return 1.2f * MOD_Sincerity();  // 1996
		case Mood::terrified:
			return 0.8f * MOD_Sincerity();  // 2196
		case Mood::shock:  // 3388
		case Mood::jealous:  // 4903
		case Mood::defiant:  // 5133
			return 0.5f * MOD_Sincerity();
		case Mood::loyal:  // 4041
		case Mood::depressed:  // 4497
			return 2.0f * MOD_Sincerity();
		default:
			return MOD_Sincerity();
		}
	}

	float Mind::getPraiseMultiplier()  // 520 MOD_Organization: how much this mood affects praising efficiency
	{
		switch (state_) {
		case Mood::angry:  // 1792
		case Mood::shock:  // 3400
		case Mood::jealous:  // 4911
		case Mood::defiant:  // 5141
		case Mood::crushed:  // 5315
			return 0.5f * MOD_Organization();
		case Mood::ashamed:  // 2567
		case Mood::sad:  // 2749
			return 1.5f * MOD_Organization();
		case Mood::loyal:  // 4045
		case Mood::inlove:  // 4313
		case Mood::charmed:  // 5646
			return 2.0f * MOD_Organization();
		case Mood::insecure:
			return 3.0f * MOD_Organization();  // 4716
		default:
			return MOD_Organization();
		}
	}

	float Mind::getScoldMultiplier()  // 524 MOD_Dutifulness: how much this mood affects scolding efficiency
	{
		switch (state_) {
		case Mood::angry:  // 1788
		case Mood::sad:  // 2745
		case Mood::shock:  // 3396
		case Mood::insecure:  // 4712
			return 0.5f * MOD_Dutifulness();
		case Mood::ashamed:  // 2563
		case Mood::defiant:  // 5137
		case Mood::crushed:  // 5311
			return 1.5f * MOD_Dutifulness();
		case Mood::loyal:  // 4049
		case Mood::inlove:  // 4317
		case Mood::charmed:  // 5650
			return 2.0f * MOD_Dutifulness();
		case Mood::depressed:
			return 3.0f * MOD_Dutifulness();  // 4505
		default:
			return MOD_Dutifulness();
		}
	}

	float Mind::getFeelingMultiplier()  // 528 MOD_Sociability: how much this mood is dominated by feelings (thoughts)
	{
		switch (state_) {
		case Mood::angry:
			return 0.5f * MOD_Sociability();  // 1796 angry no thoughts
		case Mood::afraid:
			return 0.25f * MOD_Sociability();  // 2004
		case Mood::terrified:  // 2204 completely paralyzed
		case Mood::shock:  // 3412
			return 0.0f;
		case Mood::scared:
			return 1.75f * MOD_Sociability();  // 2369
		case Mood::broken:  // 3584
		case Mood::loyal:  // 4053
		case Mood::inlove:  // 4321
		case Mood::charmed:  // 5654
			return 2.0f * MOD_Sociability();
		case Mood::depressed:  // 4509
		case Mood::insecure:  // 4720
		case Mood::jealous:  // 4915
			return 0.1f * MOD_Sociability();
		case Mood::defiant:
			return 1.25f * MOD_Sociability();  // 5125 angry thinking
		default:
			return MOD_Sociability();
		}
	}

	float Mind::getEmotionMultiplier()  // 532 MOD_Panic: how much this mood is dominated by emotions (instant)
	{
		switch (state_) {
		case Mood::angry:
			return 1.5f * MOD_Panic();  // 1800 angry reacts fast
		case Mood::afraid:
			return 1.75f * MOD_Panic();  // 2008
		case Mood::terrified:  // 2208
		case Mood::loyal:  // 4057
			return 0.0f;
		case Mood::scared:  // 2373
		case Mood::shock:  // 3416
			return 0.25f * MOD_Panic();
		case Mood::broken:
			return 0.1f * MOD_Panic();  // 3588
		case Mood::inlove:  // 4325
		case Mood::charmed:  // 5658
			return MOD_Panic();
		case Mood::depressed:  // 4513
		case Mood::insecure:  // 4724
		case Mood::jealous:  // 4919
			return 3.0f * MOD_Panic();
		case Mood::defiant:
			return 0.75f * MOD_Panic();  // 5129
		default:
			return MOD_Panic();
		}
	}

	float Mind::getArousalBonus()  // 536 0.0
	{
		switch (state_) {
		case Mood::ashamed:
			return 0.1f;  // 2571
		case Mood::proud:
			return 0.2f;  // 5512
		case Mood::inlove:  // 4329
		case Mood::depressed:  // 4517
		case Mood::jealous:  // 4923
		case Mood::charmed:  // 5662
			return 0.25f;
		case Mood::insecure:
			return 0.5f;  // 4728
		default:
			return 0.0f;
		}
	}

	float Mind::RunAwayMoodBase()  // 540 0.0
	{
		switch (state_) {
		case Mood::angry:
			return 0.75f;  // 1804
		case Mood::afraid:  // 2012
		case Mood::proud:  // 5516
			return 0.6f;
		case Mood::scared:
			return 0.25f;  // 2377
		case Mood::ashamed:  // 2575
		case Mood::sad:  // 2758
			return 0.4f;
		case Mood::broken:  // 3592
		case Mood::jealous:  // 4927
			return 0.05f;
		case Mood::neutral:
			return 0.5f;  // 3738
		case Mood::loyal:  // 4059
		case Mood::inlove:  // 4333
			return 0.01f;
		case Mood::depressed:  // 4521
		case Mood::insecure:  // 4732
			return 0.001f;
		case Mood::defiant:
			return 2.0f;  // 5145
		case Mood::crushed:
			return 0.10f;  // 5330
		default:
			return 0.0f;
		}
	}

	float Mind::CallForHelpMoodBase()  // 544 0.0
	{
		switch (state_) {
		case Mood::angry:  // 1808
		case Mood::afraid:  // 2016
		case Mood::neutral:  // 3742
			return 1.0f;
		case Mood::scared:
			return 0.5f;  // 2381
		case Mood::sad:
			return 0.25f;  // 2762
		case Mood::broken:
			return 0.05f;  // 3596
		case Mood::defiant:
			return 2.0f;  // 5149
		case Mood::crushed:
			return 0.10f;  // 5334
		default:
			return 0.0f;
		}
	}

	float Mind::StopWaitingMoodBase()  // 548 0.0
	{
		switch (state_) {
		case Mood::angry:
			return 0.5f - anger_training() / 200.0f;  // 1812
		case Mood::afraid:  // 2020
		case Mood::ashamed:  // 2579
		case Mood::sad:  // 2766
		case Mood::neutral:  // 3746
		case Mood::proud:  // 5520
			return 0.5f - fear_training() / 200.0f;
		case Mood::scared:  // 2385
		case Mood::crushed:  // 5338
			return 0.25f - fear_training() / 400.0f;
		case Mood::broken:  // 3600
		case Mood::loyal:  // 4063
		case Mood::inlove:  // 4337
			return 0.1f - fear_training() / 1000.0f;
		case Mood::depressed:
			return 0.01f - fear_training() / 10000.0f;  // 4525
		case Mood::insecure:
			return 0.1f - fear_training() / 5000.0f;  // 4736
		case Mood::jealous:
			return 0.15f - fear_training() / 1000.0f;  // 4931
		case Mood::defiant:
			return 0.5f - respect_training() / 200.0f;  // 5153
		default:
			return 0.0f;
		}
	}

	float Mind::BreakRestraintMoodBase()  // 552 0.0
	{
		switch (state_) {
		case Mood::angry:
			return 0.7f;  // 1816
		case Mood::afraid:
			return 0.65f;  // 2024
		case Mood::scared:
			return 0.3f;  // 2389
		case Mood::ashamed:  // 2583
		case Mood::sad:  // 2770
			return 0.2f;
		case Mood::neutral:
			return 0.6f;  // 3750
		case Mood::jealous:  // 4935
		case Mood::crushed:  // 5342
			return 0.1f;
		case Mood::defiant:
			return 0.9f;  // 5157
		case Mood::proud:
			return 0.4f;  // 5524
		default:
			return 0.0f;
		}
	}

	float Mind::StopOrderMoodBase(float training)  // 556 0.0
	{
		switch (state_) {
		case Mood::angry:
			return (0.5f - (training / 200.0f)) + (0.5f - (anger_training() / 200.0f));  // 1820
		case Mood::afraid:
			return (0.5f - (training / 200.0f)) + (0.5f - (fear_training() / 200.0f));  // 2028
		case Mood::scared:
			return (0.25f - (training / 400.0f)) + (0.25f - (fear_training() / 400.0f));  // 2393
		case Mood::ashamed:  // 2587
		case Mood::proud:  // 5528
			return (0.8f - (training / 125.0f));
		case Mood::sad:
			return (0.6f - (training / 167.0f));  // 2774
		case Mood::shock:
			return 1.0f;  // 3408
		case Mood::neutral:
			return (1.0f - (training / 100.0f));  // 3754
		case Mood::jealous:
			return (0.25f - (training / 400.0f)) + (0.25f - (anger_training() / 400.0f));  // 4939
		case Mood::defiant:
			return (0.5f - (training / 200.0f)) + (0.5f - (respect_training() / 200.0f));  // 5161
		case Mood::crushed:
			return (0.5f - (training / 200.0f));  // 5346
		default:
			return 0.0f;
		}
	}

	// ================================================================================ recover / make

	bool Mind::RecoverFrom()  // 9218 true; each state's RecoverFrom
	{
		switch (state_) {
		case Mood::angry:  // 1779
			{
				if (mood_swing_ticks <= mood_swing_max) {
					return false;
				}
				float chance = chance_recover_from_angry_;
				if (whipping_active) {
					chance = chance * 2.0f;
				}
				if (RandomFloat() < chance) {
					ChooseMoodChange();
					return true;
				}
				return false;
			}
		case Mood::afraid:  // 1977
		case Mood::terrified:  // 2177
		case Mood::scared:  // 2353
		case Mood::ashamed:  // 2543 (recover_from_ashamed)
		case Mood::sad:  // 2734 (recover_from_sad)
		case Mood::shock:  // 3373 (recover_from_shock)
		case Mood::defiant:  // 5094 (recover_from_angry)
		case Mood::crushed:  // 5298 (recover_from_sad)
		case Mood::proud:  // 5487 (recover_from_ashamed)
			{
				if (mood_swing_ticks <= mood_swing_max) {
					return false;
				}
				float base = 0.0f;
				switch (state_) {
				case Mood::ashamed:
				case Mood::proud:
					base = chance_recover_from_ashamed_;
					break;
				case Mood::sad:
				case Mood::crushed:
					base = chance_recover_from_sad_;
					break;
				case Mood::shock:
					base = chance_recover_from_shock_;
					break;
				case Mood::defiant:
					base = chance_recover_from_angry_;
					break;
				default:
					base = chance_recover_from_afraid_;
					break;
				}
				const float chance = base * chance_recently_punished_inverted_;
				if (RandomFloat() < chance) {
					ChooseMoodChange();
					return true;
				}
				return false;
			}
		case Mood::broken:  // 3575
			{
				if (mood_swing_ticks <= mood_swing_max) {
					return false;
				}
				const float chance = chance_recover_from_broken_;
				const float rand = RandomFloat();
				if (rand < chance) {
					ChooseMoodChange();
					return true;
				}
				return false;
			}
		case Mood::depressed:  // 4475
		case Mood::insecure:  // 4686
		case Mood::jealous:  // 4881
			{
				if (mood_swing_ticks <= mood_swing_max) {
					return false;
				}
				const Mood  self = state_;
				const float base = self == Mood::depressed ? chance_recover_from_depressed_ :
				                   self == Mood::insecure  ? chance_recover_from_insecure_ :
				                                             chance_recover_from_jealous_;
				const float chance = base * chance_recently_punished_;
				if (RandomFloat() < chance) {
					ChooseMoodSpontaneous(1.0f);
					if (state_ == self) {
						set_mood(Mood::inlove);
					}
					return true;
				}
				return false;
			}
		default:  // 9218
			return true;
		}
	}

	bool Mind::MakeStopMasturbate()  // 6607; ashamed 2621: false
	{
		if (state_ == Mood::ashamed) {
			return false;
		}
		if (WillObey(20, -15, 2, 1.0f, false)) {  // no message ; 19="didn't masturbate" -15=naivety 2=humiliation
			return false;
		}
		float base_chance;
		if (drunk_level_ >= 3) {
			base_chance = (1.0f - (pose_training() / 100.0f));
		} else {
			base_chance = StopOrderMoodBase(vaginal_training()) * (1.0f - (humiliation() / 100.0f));
			if (base_chance == 0.0f) {
				return false;
			}
		}
		if (aa_has_leash() || aa_is_leashed()) {
			base_chance *= 0.2f;
		}
		if (aa_has_collar() || aa_has_device()) {
			base_chance *= 0.5f;
		}
		const float sub_chance = ChanceRangeLow(submission());
		float       chance = base_chance * sub_chance * chance_recently_punished_inverted_;
		chance += static_cast<float>(drunk_level_) * 0.1f;
		const bool was_warned = WasWarned(20);  // "refusing to masturbate"
		// DoM bug, fixed: DoM lowered the chance for a warning here (6631) AND again inside the roll (6641); the second
		// one splits "goes on angrily" from "stops, scared", so only that one is kept

		const float x = RandomFloat();
		if (x < chance) {
			if (was_warned) {
				chance *= (1.0f - MOD_Fearfulness() * 0.5f);  // 6641: the warning's weight
				if (x < chance) {
					MakeAngryFor(2.0f);
					return true;
				} else {
					SendNotificationAbuse(name + " masturbates, scared of being punished");
					MakeAfraidFor(2.0f);
					return false;
				}
			} else {
				MakeAngryFor(5.0f);
				return true;
			}
		}
		return false;
	}

	bool Mind::MakeRunAway()  // 6773; terrified 2242, shock 3474, loyal 4099, inlove 4376, depressed 4593 (sic), insecure 4798 (sic), jealous 4994: false
	{
		switch (state_) {
		case Mood::terrified:
		case Mood::shock:
		case Mood::loyal:
		case Mood::inlove:
		case Mood::depressed:
		case Mood::insecure:
		case Mood::jealous:
			return false;
		default:
			break;
		}
		if (timer_obedient > 0) {
			return false;
		}
		if (chance_runaway_ == 0.0f) {
			return false;
		}
		const float chance = chance_runaway_ * core_num("chanceRunAwayMultiplier");  // ChanceRunAway()
		if (RandomFloat() < chance) {
			if (aa_canRunAway()) {
				if (zaz_wornMagicLeash()) {  // actor_alias.has_leash || actor_alias.is_leashed
					SetNextPunishmentReasonForceMessage(25, "'s escape wish vanishes as " + actorPossessive + " restraints tighten");  // "running_away"
					TrainSubmission(5.0f);
					TrainResignation(5.0f);
					return false;
				}
				return aa_TryRunAway();  // DOM_Actor.TryRunAway: whether the escape started
			} else {
				aa_TryCallForHelp();
				return false;
			}
		}
		return false;
	}

	bool Mind::MakeRunAwayGang(float xfriendship)  // 6805; the same states as MakeRunAway: false
	{
		switch (state_) {
		case Mood::terrified:
		case Mood::shock:
		case Mood::loyal:
		case Mood::inlove:
		case Mood::depressed:
		case Mood::insecure:
		case Mood::jealous:
			return false;
		default:
			break;
		}
		if (chance_runaway_gang_ == 0.0f) {
			return false;
		}
		const float chance = chance_runaway_gang_ * (xfriendship + 1.0f) * core_num("chanceRunAwayMultiplier");  // ChanceRunAwayGang()
		if (RandomFloat() < chance) {
			if (aa_canRunAway()) {
				if (aa_has_leash() || aa_is_leashed()) {
					SetNextPunishmentReasonForceMessage(25, "'s escape wish vanishes as " + actorPossessive + " restraints tighten");  // "running_away"
					TrainSubmission(5.0f);
					TrainResignation(5.0f);
					return false;
				}
				return aa_TryRunAwayGang();
			} else {
				aa_TryCallForHelp();
				return false;
			}
		}
		return false;
	}

	bool Mind::MakeAngryForUnfairness()  // 6954; shock 3442: false
	{
		if (state_ == Mood::shock) {
			return false;
		}
		const float chance = chance_angry_for_unfairness_;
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

	bool Mind::MakeAngryForInjustice()  // 6968; shock 3446: false
	{
		if (state_ == Mood::shock) {
			return false;
		}
		const float chance = chance_angry_for_injustice_;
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

	bool Mind::MakeAshamed()  // 7051; shock 3462: false
	{
		if (state_ == Mood::shock) {
			return false;
		}
		const float chance = chance_ashamed_spontaneous_;
		if (RandomFloat() < chance) {
			if (chance_ashamed_ > chance_proud_) {
				set_mood(Mood::ashamed);
				return true;
			}
			// DoM bug, fixed: the mood became "proud" but DoM answered false (no mood change); it did change
			set_mood(Mood::proud);
			return true;
		}
		return false;
	}

	bool Mind::MakeSadForUnfairness()  // 7080; shock 3454: false
	{
		if (state_ == Mood::shock) {
			return false;
		}
		const float chance = chance_sad_for_unfairness_;
		if (RandomFloat() < chance) {
			if (chance_sad_ > chance_crushed_) {
				set_mood(Mood::sad);
				return true;
			}
			set_mood(Mood::crushed);
			return true;
		}
		return false;
	}

	bool Mind::MakeSadForInjustice()  // 7094; shock 3458: false (the default tests mood == "shock" itself too)
	{
		if (state_ == Mood::shock) {
			return false;
		}
		const float chance = chance_sad_for_injustice_;
		if (RandomFloat() < chance) {
			if (chance_sad_ > chance_crushed_) {
				set_mood(Mood::sad);
				return true;
			}
			set_mood(Mood::crushed);
			return true;
		}
		return false;
	}

	bool Mind::MakeAfraid()  // 7142; shock 3450: false (the default tests mood == "shock" itself too)
	{
		if (state_ == Mood::shock) {
			return false;
		}
		const float base_chance = chance_afraid_spontaneous_;
		return MakeMoodAfraid(base_chance);
	}

	// ================================================================================ top-level training of 1618-5687

	int Mind::TrainRandom(float amount)  // 4117
	{
		const float x = RandomFloat() * MOD_SumAll();
		if (x < MOD_Humility()) {
			TrainSubmission(amount);
			return 0;
		} else if (x < MOD_Humility() + MOD_Fearfulness()) {
			TrainFear(amount);
			return 1;
		} else if (x < MOD_Humility() + MOD_Fearfulness() + MOD_Naivety()) {
			TrainHumiliation(amount);
			return 2;
		} else if (x < MOD_Humility() + MOD_Fearfulness() + MOD_Naivety() + MOD_Forgiveness()) {
			TrainAnger(amount);
			return 3;
		} else if (x < MOD_Humility() + MOD_Fearfulness() + MOD_Naivety() + MOD_Forgiveness() + MOD_Prudence()) {
			TrainResignation(amount);
			return 4;
		}
		TrainRespect(amount);
		return 5;
	}

	int Mind::TrainForVampireFed(RE::Actor* akAbuser)  // 4139
	{
		std::string abuser_name;
		float       amount;
		if (akAbuser == PlayerRef() || akAbuser == nullptr) {
			auto* player = PlayerRef();
			abuser_name = player ? player->GetDisplayFullName() : "";
			amount = 10.0f;
		} else {
			abuser_name = akAbuser->GetDisplayFullName();
			amount = 5.0f;
		}
		const int itrait = TrainRandom(amount);
		if (itrait == 0) {
			SendNotification(abuser_name + " feeds on a docile " + name);
		} else if (itrait == 1) {
			SendNotification(abuser_name + " feeds on a shaking " + name);
		} else if (itrait == 2) {
			SendNotification(abuser_name + " feeds on an innocent " + name);
		} else if (itrait == 3) {
			SendNotification(abuser_name + " feeds on a tamed " + name);
		} else if (itrait == 4) {  // DoM bug, fixed: DoM tested itrait == 3 twice (4161); TrainRandom's 4 is resignation
			SendNotification(abuser_name + " feeds on a flaccid " + name);
		} else {
			SendNotification(abuser_name + " feeds on a compliant " + name);
		}
		if (!core_bool("VampireCattleToggle")) {
			RemoveFaction("DLC1ThrallFaction");
		}
		return itrait;
	}

	void Mind::TrainForVampireFeed(RE::Actor* akVictim)  // 4169
	{
		if (akVictim == nullptr) {
			return;
		}
		TrainSkillPredator(2.0f);
		std::string victim_name;
		int         itrait;
		RE::Actor*  self = akRef;
		Mind*       other = Find(akVictim);
		if (other == nullptr) {
			victim_name = akVictim->GetDisplayFullName();
			itrait = core_DOMNPCTrainingRandom(akVictim, 5.0f);
		} else {
			victim_name = other->name;  // DOM_Actor.GetName
			itrait = other->TrainForVampireFed(self);
		}
		akRef = self;
		if (itrait == 0) {
			SendNotification(name + " feeds on a docile " + victim_name);
		} else if (itrait == 1) {
			SendNotification(name + " feeds on a shaking " + victim_name);
		} else if (itrait == 2) {
			SendNotification(name + " feeds on an innocent " + victim_name);
		} else if (itrait == 3) {
			SendNotification(name + " feeds on a tamed " + victim_name);
		} else if (itrait == 4) {  // DoM bug, fixed: DoM tested itrait == 3 twice (4191); TrainRandom's 4 is resignation
			SendNotification(name + " feeds on a flaccid " + victim_name);
		} else {
			SendNotification(name + " feeds on a compliant " + victim_name);
		}
	}

	void Mind::TrainBroken()  // 4199
	{
		player_HasBroken();  // DOM01.DOMPlayerAlias.HasBroken(actor_alias): the player's own skills are not ported
		TrainSubmission(10.0f);
		TrainHumiliation(10.0f);
		TrainResignation(10.0f);
		TrainFear(10.0f);
		TrainAnger(20.0f);
		TrainRespect(10.0f);
	}

	void Mind::TrainInLove()  // 4211
	{
		set_is_love_interest(true);
		if (submission() < 100.0f) {
			TrainSubmission(30.0f);
		}
		if (humiliation() < 100.0f) {
			TrainHumiliation(30.0f);
		}
		if (resignation() < 100.0f) {
			TrainResignation(30.0f);
		}
		if (respect_training() < 100.0f) {
			TrainRespect(30.0f);
		}
		if (fear_training() < 100.0f) {
			TrainFear(30.0f);
		}
		if (anger_training() < 100.0f) {
			TrainAnger(30.0f);
		}
		TrainAnal(30.0f);
		TrainVaginal(30.0f);
		TrainOral(30.0f);
		RegisterForUpdateTrainingStatus();
	}
}
