#include "ActorInternal.h"

#include "Animator.h"
#include "Api.h"
#include "Captivity.h"
#include "Clothes.h"
#include "Devices.h"
#include "Diary.h"
#include "Forms.h"
#include "Interactions.h"
#include "Mind.h"
#include "Rest.h"
#include "Settings.h"

// The rest of DOM_Actor that is not a state: salute (A 13838, 17186-17283), pricing (A 13944), brand and status marks
// (A 15350-15700), the kiss check (A 17296-17414, I 1783-1892), friendship (A 10190-10985), the order bus (A 2314-3640,
// OnOrder*), names and titles, look at me / turn around / come here (I 1728-1780), and the DOM_Animator pose getters
// (AN 1166-2210) and DOM_Interactor helpers (I 154-1150) the content calls. Contract: docs-actor-contract.md 7-9.
namespace CoD::ActorAlias
{
	namespace
	{
		using C = Shim::Call;
		using B = Registry::Behaviour;

		RE::Actor* Player() { return RE::PlayerCharacter::GetSingleton(); }

		RE::Actor* ScriptActor(C& c, std::size_t a_index)  // a DOM_Actor argument: the reference its alias holds
		{
			if (auto* alias = c.Arg<RE::BGSRefAlias*>(a_index)) {
				return alias->GetActorReference();
			}
			return c.Arg<RE::Actor*>(a_index);
		}

		bool Female(RE::Actor* a_actor)
		{
			if (auto* m = MindOf(a_actor)) {
				return (m->actorSex % 2) == 1;
			}
			const auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
			return !base || base->GetSex() == RE::SEX::kFemale;
		}

		void Face(RE::Actor* a_actor, RE::TESObjectREFR* a_other, float a_extra)  // U 233 FaceActor / 238 BackActor
		{
			if (!a_actor || !a_other) {
				return;
			}
			const auto  d = a_other->GetPosition() - a_actor->GetPosition();
			const float heading = std::atan2(d.x, d.y) + a_extra;
			a_actor->SetHeading(heading);
		}

		// --- salute (A 17186 Interact_StartSalute / 17261 Interact_EndSalute) ---------------------------------------
		bool StartSalute(RE::Actor* a_actor, RE::Actor* a_abuser, std::string a_pose)
		{
			auto* m = MindOf(a_actor);
			auto* s = Find(a_actor);
			if (!m || !s || !a_actor->Is3DLoaded() || ActorAlias::SceneBusy(a_actor)) {
				return false;
			}
			const bool kneel = a_pose.empty() || a_pose == Settings::Text("KneelPose");
			const auto* person = Registry::Find(a_actor);
			const bool tied = person && person->behaviour == B::Tied;
			if (Registry::In(a_actor, "DOMHasRestrains") && !tied) {
				return false;  // IsRestrainedCantKneel / is_restrained
			}
			if (tied) {
				// A 17200: only a kneeling tie-up pose can salute (AN 2210 IsTiedUpPoseCanKneel), with the tied salute pose
				const auto& pose = person->pose;
				if (pose.find("ZapWriPose") == std::string::npos && pose.find("ZapWriStruggle") == std::string::npos &&
					pose.find("GirlStrugglingOnTheGround") == std::string::npos && pose.find("HSHStruggle") == std::string::npos) {
					return false;
				}
				a_pose = PoseFor(a_actor, "DOMTiedUpSalute", "DOMTiedUpSalute", "DOMZapWriPose08", "DOMZapWriPose08");
			} else if (a_pose.empty()) {
				a_pose = Settings::Text("KneelPose");
			}
			const std::string type = kneel ? "kneel" : "stand";
			if (!m->WillObey(13, -36, 5)) {
				Answer(a_actor, "No", a_abuser);
				if (a_abuser && a_abuser->IsPlayerRef()) {
					Diary::NotifyStartSalute(a_actor, type, false, false);
					Api::ActorEvent(a_actor, "SSSB", "Salute", { Api::Arg::Of(std::string(type)), Api::Arg::Of(std::string(a_pose)), Api::Arg::Of(false) });
				}
				return false;
			}
			Answer(a_actor, "Yes", a_abuser);
			s->prevQuietPose = s->quietPose;
			s->attentive = true;
			Face(a_actor, a_abuser, 0.0f);
			// DoM bug, fixed: the "Salute idle starts pose" setting (salutePoseOn) was never read: the kneel setting
			// (kneelPoseOn) decided for every salute (A 17250); each pose has its own switch here
			const bool hold = kneel ? Toggle("KneelPoseToggle") : Toggle("SalutePoseToggle");
			if (hold) {
				SetPose(*s, a_pose, 10);
				Enter(a_actor, State::Pose, "salute pose");
			} else {
				Calm(a_actor);
				Anim(a_actor, a_pose);
			}
			const float amount = Setting("ScoldTrainingSpeed") * 0.075f * (a_abuser ? Mind::SkillModifier(a_abuser, 13) : 1.0f);
			m->CheckAndRegisterKink(kneel ? 12 : 13, 0.5f);
			m->TrainRespect(amount);
			kneel ? m->TrainHumiliation(amount) : m->TrainSubmission(amount);
			if (a_abuser && a_abuser->IsPlayerRef()) {
				Diary::NotifyStartSalute(a_actor, type, false, true);
				Api::ActorEvent(a_actor, "SSSB", "Salute", { Api::Arg::Of(std::string(type)), Api::Arg::Of(std::string(a_pose)), Api::Arg::Of(true) });
			}
			if (a_abuser) {
				Mind::TrainSkill(a_abuser, 13, 0.5f);  // TrainSkillPersuader
			}
			return !hold;
		}

		void EndSalute(RE::Actor* a_actor)
		{
			auto* s = Find(a_actor);
			if (!s) {
				return;
			}
			s->attentive = false;
			s->quietPose = s->prevQuietPose;
			Registry::Remove(a_actor, "DOMActionKneeling");
			if (!a_actor->Is3DLoaded()) {
				return;
			}
			const auto* person = Registry::Find(a_actor);
			if ((person && person->behaviour == B::Tied) || IsPosing(a_actor) || InState(a_actor, State::Masturbate)) {
				Anim(a_actor, person && person->behaviour == B::Tied ? person->pose : s->quietPose);
			} else if (CanMove(a_actor)) {
				ResetPose(a_actor);
			}
		}

		// --- marks (status tattoo) and brand (forehead): SlaveTats' simple API, soft --------------------------------
		// Deviation: DoM built the tattoo through JContainers maps with a glow colour by training status (A 15353-15400);
		// SlaveTats' simple_add_tattoo takes the tattoo from its own JSON (DoM ships the DoMStatus / DOMMarks sections)
		// without the glow. No SlaveTats = no tattoo, as in DoM (hasSlaveTats).
		bool SlaveTats() { return RE::TESDataHandler::GetSingleton() && RE::TESDataHandler::GetSingleton()->LookupModByName("SlaveTats.esp"); }

		std::string StatusTattoo(RE::Actor* a_actor)  // A 15528 SetTatsFromStatus: the training status name
		{
			auto* m = MindOf(a_actor);
			const auto name = m ? m->GetTrainingStatusName() : std::string("enslaved");
			return name == "freshly captured" ? "fresh" : name;
		}

		void Tattoo(RE::Actor* a_actor, const std::string& a_section, const std::string& a_name, bool a_on)
		{
			if (!SlaveTats() || !a_actor) {
				return;
			}
			RE::Actor* who = a_actor;
			if (a_on) {
				Vm::CallStatic("SlaveTats", "simple_add_tattoo", Vm::Callback{}, std::move(who), a_section, a_name, std::int32_t{ 0 }, true, true, 1.0f);
			} else {
				Vm::CallStatic("SlaveTats", "simple_remove_tattoo", Vm::Callback{}, std::move(who), a_section, a_name, true, true);
			}
		}

		// --- friendship (A 10636 GetFriendship, 10719 CreateFriendship, 10230 GetFriendSpot) -----------------------
		float FriendshipValue(RE::Actor* a_actor, RE::Actor* a_other)
		{
			auto* m = MindOf(a_actor);
			auto* om = MindOf(a_other);
			if (!m || !om) {
				return 0.0f;
			}
			float x = m->GetPersonalityCheck(om);
			auto* a = a_actor->GetActorBase();
			auto* b = a_other->GetActorBase();
			auto* rel = a && b ? RE::BGSRelationship::GetRelationship(a, b) : nullptr;
			const int rank = rel ? 4 - static_cast<int>(rel->level.get()) : 0;  // A 10586 GetRelationshipCheck (type 0)
			x += static_cast<float>(rank) * 0.2f;
			// A 10566 / 10576 (DoM bug, fixed: the race check compared actorType with the other's race, A 10580)
			x *= m->actorType == om->actorType ? 1.0f : (m->actorType == 1 || om->actorType == 1 ? 0.6f : 0.3f);
			x *= a && b && a->GetRace() == b->GetRace() ? 1.0f : 0.8f;
			const auto* s = Find(a_actor);
			int         friends = 0;
			for (auto id : s ? s->friends : std::array<RE::FormID, 16>{}) {
				friends += id ? 1 : 0;
			}
			if (friends > 1) {
				x *= 1.0f - static_cast<float>(friends) / 50.0f;
			}
			return x;
		}

		int FriendSpot(Slave& a_slave, float a_x)  // A 10230 (friends of type 0 only: family types are not derived here)
		{
			int count = 0;
			for (auto id : a_slave.friends) {
				count += id ? 1 : 0;
			}
			if (count >= std::max(1, static_cast<int>(Setting("MaxNumberOfFriends")))) {
				int weakest = -1;
				for (int i = 15; i >= 0; --i) {
					if (a_slave.friends[static_cast<std::size_t>(i)] && a_x > a_slave.friendX[static_cast<std::size_t>(i)]) {
						weakest = i;
						break;
					}
				}
				return weakest;
			}
			for (int i = 0; i < 16; ++i) {
				if (!a_slave.friends[static_cast<std::size_t>(i)]) {
					return i;
				}
			}
			return -1;
		}

		bool IsFriend(const Slave& a_slave, RE::FormID a_other) { return std::ranges::find(a_slave.friends, a_other) != a_slave.friends.end(); }

		void RemoveFriend(Slave& a_slave, RE::FormID a_other)
		{
			for (std::size_t i = 0; i < a_slave.friends.size(); ++i) {
				if (a_slave.friends[i] == a_other) {
					a_slave.friends[i] = 0;
					a_slave.friendX[i] = 0.0f;  // DoM bug, fixed: strength and type stayed in the freed slot (A 10354)
					a_slave.friendT[i] = 0;
				}
			}
		}

		bool CreateFriendship(RE::Actor* a_actor, RE::Actor* a_other)  // A 10719
		{
			auto* s = Find(a_actor);
			auto* os = Find(a_other);
			if (!s || !os || IsFriend(*s, a_other->GetFormID())) {
				return false;
			}
			// A 10730: no friendship between a slave and a slaver unless family (type != 0); family types are not
			// derived here (FriendSpot), so a slave and a slaver never become friends - slaves with slaves, slavers with
			// slavers (CheckFriendship loops both rosters, A 10946 / 10965)
			if (auto *m = MindOf(a_actor), *om = MindOf(a_other); m && om && m->is_slave() != om->is_slave()) {
				return false;
			}
			const float x = FriendshipValue(a_actor, a_other);
			if (x < Setting("FriendThreshold") / 100.0f || Mind::RandomFloat() > x) {
				return false;
			}
			const int k = FriendSpot(*s, x);
			const int j = FriendSpot(*os, x);
			if (k < 0 || j < 0) {
				return false;
			}
			// the friends each of them drops for the new one (A 10755-10764: afriend2 hers, afriend1 the other's)
			auto* dropped = ActorOf(s->friends[static_cast<std::size_t>(k)]);
			auto* droppedByOther = ActorOf(os->friends[static_cast<std::size_t>(j)]);
			for (auto [slave, spot, self] : { std::tuple{ s, k, a_actor }, std::tuple{ os, j, a_other } }) {
				if (const auto old = slave->friends[static_cast<std::size_t>(spot)]) {
					if (auto* oldSlave = Find(old)) {
						RemoveFriend(*oldSlave, self->GetFormID());
					}
				}
			}
			s->friends[static_cast<std::size_t>(k)] = a_other->GetFormID();
			s->friendX[static_cast<std::size_t>(k)] = x;
			s->friendT[static_cast<std::size_t>(k)] = 0;
			os->friends[static_cast<std::size_t>(j)] = a_actor->GetFormID();
			os->friendX[static_cast<std::size_t>(j)] = x;
			os->friendT[static_cast<std::size_t>(j)] = 0;
			for (auto [one, two] : { std::pair{ a_actor, a_other }, std::pair{ a_other, a_actor } }) {
				auto* a = one->GetActorBase();
				auto* b = two->GetActorBase();
				auto* rel = a && b ? RE::BGSRelationship::GetRelationship(a, b) : nullptr;
				if (!rel || 4 - static_cast<int>(rel->level.get()) < 1) {  // A 10881 SetFriendshipRank
					RE::Actor* other = two;
					Pap(one, "SetRelationshipRank", std::move(other), std::int32_t{ 1 });
				}
			}
			// A 10300: a new friend is no rival any more
			if (s->myRival == a_other->GetFormID()) {
				s->myRival = 0;
			}
			if (s->meRival == a_other->GetFormID()) {
				s->meRival = 0;
			}
			if (auto* m = MindOf(a_actor)) {
				m->SendNotificationFriends(ActorName(a_actor) + " is now friend with " + ActorName(a_other));
			}
			logger::info("actor alias: {} and {} are friends ({:.2f})", ActorName(a_actor), ActorName(a_other), x);
			Diary::NotifyFriendship(a_actor, a_other, dropped, droppedByOther);  // A 10781 DOM04.NotifyFriendship
			return true;
		}

		// --- the kiss check (I 1783 Interact_Kiss with A 17296-17414; arousal and the sex values are the sex layer's) ---
		void Kiss(RE::Actor* a_actor, RE::Actor* a_abuser, const std::string& a_key)
		{
			auto* m = MindOf(a_actor);
			if (!m || !a_abuser || !IsCaptive(a_actor)) {
				return;
			}
			struct K
			{
				const char* key;
				const char* anim;
				float       weight;
			};
			static constexpr K kinds[] = { { "Forced", "DOMKissForced", 50.0f }, { "Dominant", "DOMKissDominant", 100.0f }, { "Short", "DOMKissShort", 120.0f },
				{ "Side", "DOMKissSide", 150.0f }, { "Long", "DOMKissLong", 200.0f }, { "Love", "DOMKissLove", 400.0f } };
			const K* kind = nullptr;
			for (const auto& k : kinds) {
				if (_stricmp(k.key, a_key.c_str()) == 0) {
					kind = &k;
				}
			}
			const std::string anim = kind ? kind->anim : "DOMKiss" + a_key;
			const float       weight = kind ? kind->weight : 100.0f;
			const float       effect = m->GetDegradedEffect();  // I 321 GetAnimEffect (the per-kind effects are the sex layer's)
			const bool        chooseNot = Mind::RandomFloat() * weight > effect;
			if (!m->WillObey(35, -5, 0, 1.0f, true, chooseNot)) {
				Answer(a_actor, "No", a_abuser);  // A 17300 ChooseNoToKiss
				m->SetNextPunishmentReasonForceMessage(35, "won't let " + m->GetOwnerPronoun() + " touch " + m->actorObjective + " in spite of " +
															   m->GetOwnerPossessive() + " warning");
				if (a_abuser->IsPlayerRef()) {
					Diary::NotifyEndCheck(a_actor, true, a_key, "", false);
					Api::ActorEvent(a_actor, "SSSB", "Kissed", { Api::Arg::Of(std::string(a_key)), Api::Arg::Of(std::string()), Api::Arg::Of(false) });
				}
				return;
			}
			// A 17310 ChooseYesToKiss
			if (m->IsScaredToObey()) {
				m->SendNotificationOrder(ActorName(a_actor) + " " + m->actorBeVerb + " too afraid to move away");
			} else if (m->IsDevoted()) {
				m->SendNotificationOrder(ActorName(a_actor) + " gets in position like a good slave");
			} else {
				m->SendNotificationOrder(ActorName(a_actor) + " seems a bit wary of " + m->GetOwnerTitle() + " as " + m->GetOwnerPronoun() + " approach");
			}
			Answer(a_actor, "Yes", a_abuser);
			const float mod = Mind::SkillModifier(a_abuser, 17);  // GetDeceiverModifier
			m->TrainSubmission(Setting("ScoldTrainingSpeed") * mod * 0.10f);  // train_speed_tell * mod * 0.10
			Animator::Play(a_actor, a_abuser, anim, false);
			float bonus = 0.0f;
			if (m->HasHiddenKink(30)) {  // A 17354 CheckKissKink
				m->CheckAndRegisterKink(30, 2.0f);
				bonus = 0.25f;
			}
			std::string level;
			if (bonus <= 0.0f) {
				Notify(a_actor, "Kissing an unwilling " + ActorName(a_actor));  // A 17362 CheckKissZero
				level = a_key == "Forced" ? "It was like kissing a mammoth." : a_key == "Dominant" ? "It was like kissing a smelly old troll." :
				        a_key == "Short" ? "It was like kissing a mud crab." : a_key == "Long" ? "It was like kissing a giant slug." : "It was like kissing a dead skeever.";
			} else {
				Notify(a_actor, "Kissing " + m->GetMoodNameThirdPerson() + ActorName(a_actor) + " with a " + a_key + " kiss");  // A 17393
			}
			if (auto* am = MindOf(a_abuser)) {  // A 17398 CheckKissAbuser
				am->SetNextPraiseReasonSilent(44);
				am->CheckAndRegisterKink(104, 1.0f);
			}
			Mind::TrainSkill(a_abuser, 17, 0.5f);  // TrainSkillDeceiver
			if (a_abuser->IsPlayerRef()) {  // A 17404 CheckKissEnd
				Diary::NotifyEndCheck(a_actor, true, a_key, level, true);
				Api::ActorEvent(a_actor, "SSSB", "Kissed", { Api::Arg::Of(std::string(a_key)), Api::Arg::Of(std::string(level)), Api::Arg::Of(true) });
			}
		}

		// --- look at me / turn around / come here (I 1728 / 1745 / 1763) -----------------------------------------------
		void Upkeep(RE::Actor* a_actor, RE::Actor* a_abuser, int a_which)
		{
			if (!a_actor || !a_abuser) {
				return;
			}
			auto*      m = IsCaptive(a_actor) ? MindOf(a_actor) : nullptr;
			const bool restrained = IsRestrained(a_actor);
			const auto front = [&] {  // U 243 FrontActor: 64 units in front of the abuser, facing her
				const float az = a_abuser->GetAngleZ();
				a_actor->MoveTo(a_abuser);
				auto pos = a_abuser->GetPosition();
				pos.x += 64.0f * std::sin(az);
				pos.y += 64.0f * std::cos(az);
				pos.z += 1.0f;
				a_actor->SetPosition(pos, true);
				Face(a_actor, a_abuser, 0.0f);
			};
			static constexpr int facets[] = { -31, -15, -36 };
			if (!restrained && m && !m->WillObey(18, facets[a_which], 5)) {
				Answer(a_actor, "No", a_abuser);
				return;
			}
			switch (a_which) {
			case 0:  // look at me
				if (!restrained) {
					RE::TESObjectREFR* at = a_abuser;
					Pap(a_actor, "SetLookAt", std::move(at), false);
				}
				Face(a_actor, a_abuser, 0.0f);
				break;
			case 1:  // turn around
				if (!restrained) {
					Pap(a_actor, "ClearLookAt");
				}
				Face(a_actor, a_abuser, std::numbers::pi_v<float>);
				break;
			default:  // come here
				front();
				break;
			}
			if (!restrained && m) {
				Answer(a_actor, "Yes", a_abuser);
			}
		}

		// --- DOM_Animator's pose getters (AN 1166-2066): the pose of a list by personality, by sex -----------------
		struct Getter
		{
			const char* fn;
			const char *male, *female, *maleDefault, *femaleDefault;
		};
		constexpr Getter kGetters[] = {  // each has a <fn>NPC variant for a stranger
			{ "GetMusicPose", "DOMPoseMusic", "DOMPoseMusic", "IdleLuteStart", "IdleLuteStart" },
			{ "GetDancePose", "DOMPoseDance", "DOMPoseDance", "IdleCiceroDance1", "IdleCiceroDance1" },
			{ "GetDrinksPose", "DOMPoseDrinks", "DOMPoseDrinks", "OffsetCarryMQ201DrinkR", "OffsetCarryMQ201DrinkR" },
			{ "GetChairPose", "DOMPoseChair", "DOMPoseChair", "DOMIdleSeat1", "DOMIdleSeat1" },
			{ "GetFlowersPose", "DOMPoseFlowers", "DOMPoseFlowers", "OffsetFlowerBasketStart", "OffsetFlowerBasketStart" },
			{ "GetDisplayPose", "DOMPoseMaleDisplay", "DOMPoseFemaleDisplay", "IdleHandsBehindBack", "DOMBaboStripMotionS03Idle_A01" },
			{ "GetCutePose", "DOMPoseMaleCute", "DOMPoseFemaleCute", "IdleHandsBehindBack", "DOMWhatDoYouWishOfMe" },
			{ "GetAssPresentationPose", "DOMPoseMaleAss", "DOMPoseFemaleAss", "DOMShowYourButt", "DOMShowYourButt" },
			{ "GetBreastPresentationPose", "DOMPoseMaleBreast", "DOMPoseFemaleBreast", "DOMHandsBehindPose", "DOMLikeMyBody" },
			{ "GetPussyPresentationPose", "DOMPoseMaleFront", "DOMPoseFemaleFront", "DOMArrok_MaleMasturbation_A1_S1", "DOMAroused_Idle0" },
			{ "GetSexyPose", "DOMPoseMaleSexy", "DOMPoseFemaleSexy", "DOMWhatDoYouWishOfMe", "DOMAintICute" },
			{ "GetSubmissivePose", "DOMPoseMaleSubmissive", "DOMPoseFemaleSubmissive", "IdleHandsBehindBack", "IdleHandsBehindBack" },
			{ "GetBroomPose", "DOMPoseMaleBroom", "DOMPoseFemaleBroom", "IdleLooseSweepingStart", "IdleLooseSweepingStart" },
			// DoM bug, fixed: the cleaning default was the broom idle for a slave and the pick-up for a stranger (AN 2013)
			{ "GetCleaningPose", "DOMPoseMaleCleaning", "DOMPoseFemaleCleaning", "idlepickup_ground", "idlepickup_ground" },
			{ "GetPickupPose", "DOMPoseMalePickup", "DOMPoseFemalePickup", "idlepickup_ground", "idlepickup_ground" },
			{ "GetExercisePose", "DOMPoseMaleExercise", "DOMPoseFemaleExercise", "IdleCiceroDance1", "IdleCiceroDance1" },
			{ "GetStripPose", "DOMIdleMaleStrip", "DOMIdleFemaleStrip", "DOMArrok_Undress_G0", "DOMArrok_Undress_G1" },
			{ "GetCoughPose", "DOMIdleCough", "DOMIdleCough", "IdleUncontrollableCough", "IdleUncontrollableCough" },
			{ "GetDressBottomPose", "DOMIdleDressBottom", "DOMIdleDressBottom", "DOMZapRedress01", "DOMZapRedress01" },
			{ "GetDressTopPose", "DOMIdleDressTop", "DOMIdleDressTop", "DOMZapRedress02", "DOMZapRedress02" },
			{ "GetDrinkLashPotionPose", "DOMIdleDrinkLashPotion", "DOMIdleDrinkLashPotion", "DOMIdleDrinkLashPotion", "DOMIdleDrinkLashPotion" },
			{ "GetDrinkLovePotionPose", "DOMIdleDrinkLovePotion", "DOMIdleDrinkLovePotion", "DOMIdleDrinkLovePotion", "DOMIdleDrinkLovePotion" },
			{ "GetDrinkLustPotionPose", "DOMIdleDrinkLustPotion", "DOMIdleDrinkLustPotion", "DOMIdleDrinkLustPotion", "DOMIdleDrinkLustPotion" },
			{ "GetDrinkMindPotionPose", "DOMIdleDrinkMindPotion", "DOMIdleDrinkMindPotion", "DOMIdleDrinkMindPotion", "DOMIdleDrinkMindPotion" },
			{ "GetDrinkNarcoticPose", "DOMIdleDrinkNarcotic", "DOMIdleDrinkNarcotic", "DOMIdleDrinkNarcotic", "DOMIdleDrinkNarcotic" },
			{ "GetDrinkMeadPose", "DOMIdleDrinkMead", "DOMIdleDrinkMead", "DOMIdleDrinkMead", "DOMIdleDrinkMead" },
			{ "GetDrinkWinePose", "DOMIdleDrinkWine", "DOMIdleDrinkWine", "DOMIdleDrinkWine", "DOMIdleDrinkWine" },
			// DoM bug, fixed: the armbinder pose read the yoke list (AN 1627)
			{ "GetTieupSalute", "DOMTiedUpSalute", "DOMTiedUpSalute", "DOMZapWriPose08", "DOMZapWriPose08" },
			{ "GetTieupKneeling", "DOMTiedUpKneeling", "DOMTiedUpKneeling", "DOMZapWriPose06", "DOMZapWriPose06" },
			{ "GetTieupStanding", "DOMTiedUpStanding", "DOMTiedUpStanding", "IdleHandsBehindBack", "IdleHandsBehindBack" },
			{ "GetTieupInBed", "DOMTiedUpInBed", "DOMTiedUpInBed", "DOMZapBedTied", "DOMZapBedTied" },
			{ "GetTieupOnChair", "DOMTiedUpOnChair", "DOMTiedUpOnChair", "DOMZazGirlsChairStruggle_Loop", "DOMZazGirlsChairStruggle_Loop" },
			{ "GetTieupLaying", "DOMTiedUpLaying", "DOMTiedUpLaying", "DOMZapWriPose14", "DOMZapWriPose14" },
			{ "GetTieupHogtied", "DOMTiedUpHogtied", "DOMTiedUpHogtied", "ZapWriPose11", "ZapWriPose11" },
			{ "GetTieupHanging", "DOMTiedUpHanging", "DOMTiedUpHanging", "DOMZazStruggleRope_Loop", "DOMZazStruggleRope_Loop" },
			// DoM bug, fixed: the head-down default was a chair idle for a slave (DOMIdleSeat1) and the hands-behind idle
			// for a stranger (AN 1790); both get the latter
			{ "GetTieupHeadDown", "DOMTiedUpHeadDown", "DOMTiedUpHeadDown", "IdleHandsBehindBack", "IdleHandsBehindBack" },
			{ "GetTieupHandsBehindBack", "DOMTiedUpHandsBehindBack", "DOMTiedUpHandsBehindBack", "IdleHandsBehindBack", "IdleHandsBehindBack" },
		};
		constexpr Getter kSlaveGetters[] = {  // DOM_Actor only
			{ "GetCoveringPose", "DOMIdleMaleCovering", "DOMIdleFemaleCovering", "DOMZaZCoverSelfM", "DOMZaZCoverSelfF" },
			{ "GetShamedPose", "DOMIdleMaleShamed", "DOMIdleFemaleShamed", "DOMZaZCoverSelfM", "DOMZaZCoverSelfF" },
			{ "GetShockedPose", "DOMIdleMaleShocked", "DOMIdleFemaleShocked", "DOMEstrusExhaustedBack", "DOMEstrusExhaustedFront" },
			{ "GetArousedPose", "DOMIdleMaleAroused", "DOMIdleFemaleAroused", "DOMArrok_MaleMasturbation_A1_S3", "DOMBilly_b_fmast3_A1_S5" },
			{ "GetYokeArousedPose", "DOMIdleYokeAroused", "DOMIdleYokeAroused", "IdleHandsBehindBack", "IdleHandsBehindBack" },
			{ "GetArmbinderArousedPose", "DOMIdleArmbinderAroused", "DOMIdleArmbinderAroused", "IdleHandsBehindBack", "IdleHandsBehindBack" },
			{ "GetTieupArousedPose", "DOMIdleTiedUpAroused", "DOMIdleTiedUpAroused", "IdleHandsBehindBack", "IdleHandsBehindBack" },
			{ "GetCuffedArousedPose", "DOMIdleCuffedAroused", "DOMIdleCuffedAroused", "IdleHandsBehindBack", "IdleHandsBehindBack" },
			{ "GetTieUpPose", "DOMIdleTieUp", "DOMIdleTieUp", "IdleLockpick", "IdleLockpick" },
			{ "GetChainPose", "DOMTiedUpChained", "DOMTiedUpChained", "IdleHandsBehindBack", "IdleHandsBehindBack" },
			{ "GetCagePose", "DOMTiedUpCaged", "DOMTiedUpCaged", "IdleHandsBehindBack", "IdleHandsBehindBack" },
			{ "GetCrossPose", "DOMTiedUpCross", "DOMTiedUpCross", "IdleHandsBehindBack", "IdleHandsBehindBack" },
			{ "GetPilloryPose", "DOMTiedUpPillory", "DOMTiedUpPillory", "IdleHandsBehindBack", "IdleHandsBehindBack" },
			{ "GetPostPose", "DOMTiedUpPost", "DOMTiedUpPost", "IdleHandsBehindBack", "IdleHandsBehindBack" },
			{ "GetWheelPose", "DOMTiedUpWheel", "DOMTiedUpWheel", "IdleHandsBehindBack", "IdleHandsBehindBack" },
		};

		// the list a pose of which the Is<Kind>Pose functions test (AN 2397-2595)
		struct KindTest
		{
			const char* fn;
			const char* list;
		};
		constexpr KindTest kKindTests[] = { { "IsPoseHogTied", "DOMTiedUpHogtied" }, { "IsPoseHanging", "DOMTiedUpHanging" }, { "IsPoseTiedInBed", "DOMTiedUpInBed" },
			{ "IsPoseTiedOnChair", "DOMTiedUpOnChair" }, { "IsPoseChain", "DOMTiedUpChained" }, { "IsPosePost", "DOMTiedUpPost" }, { "IsPoseWheel", "DOMTiedUpWheel" },
			{ "IsPoseCross", "DOMTiedUpCross" }, { "IsPoseCage", "DOMTiedUpCaged" }, { "IsPosePillory", "DOMTiedUpPillory" } };

		struct ByIndex
		{
			const char* fn;
			const char* list;
		};
		constexpr ByIndex kByIndex[] = { { "GetCagedAnimationByIndex", "DOMTiedUpCaged" }, { "GetChainAnimationByIndex", "DOMTiedUpChained" },
			{ "GetCrossAnimationByIndex", "DOMTiedUpCross" }, { "GetPilloryAnimationByIndex", "DOMTiedUpPillory" }, { "GetPostAnimationByIndex", "DOMTiedUpPost" },
			{ "GetWheelAnimationByIndex", "DOMTiedUpWheel" } };

		void DefineAnimator()
		{
			for (const auto& g : kGetters) {
				Shim::On("DOM_Animator", g.fn, [&g](C& c) { c.Return(PoseFor(ScriptActor(c, 0), g.male, g.female, g.maleDefault, g.femaleDefault)); });
			}
			for (const auto& g : kSlaveGetters) {
				Shim::On("DOM_Animator", g.fn, [&g](C& c) {
					auto* actor = ScriptActor(c, 0);
					// the cover and shamed poses (the same idles) of a woman Dynamic Feminine Female Modesty covers: the default
					// state (Mind::aa_Anim_CoverSelf / aa_Anim_Shamed)
					const std::string_view fn(g.fn);
					if ((fn == "GetCoveringPose" || fn == "GetShamedPose") && Animator::ModestyCovers(actor)) {
						c.Return(std::string("IdleForceDefaultState"));
						return;
					}
					c.Return(PoseFor(actor, g.male, g.female, g.maleDefault, g.femaleDefault));
				});
			}
			for (const auto& g : kGetters) {
				Shim::On("DOM_Animator", std::string(g.fn) + "NPC", [&g](C& c) { c.Return(PoseFor(c.Arg<RE::Actor*>(0), g.male, g.female, g.maleDefault, g.femaleDefault)); });
			}
			// DoM bug, fixed: every Is<Kind>Pose looped `while i < 0` and always answered false (AN 2397-2595)
			for (const auto& k : kKindTests) {
				Shim::On("DOM_Animator", k.fn, [&k](C& c) { c.Return(Animator::InList(k.list, c.Arg<std::string>(0))); });
			}
			for (const auto& b : kByIndex) {
				Shim::On("DOM_Animator", b.fn, [&b](C& c) {
					const auto& list = Animator::List(b.list);
					const int   i = c.Arg<std::int32_t>(0);
					c.Return(list.empty() ? std::string("IdleHandsBehindBack") : list[i >= 0 && static_cast<std::size_t>(i) < list.size() ? static_cast<std::size_t>(i) : 0]);
				});
			}
			const auto N = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Animator", a_fn, std::move(a_handler)); };
			N("IsPoseTiedUp", [](C& c) { c.Return(Animator::InList("DOMTiedUpKneeling", c.Arg<std::string>(0)) || Animator::InList("DOMTiedUpLaying", c.Arg<std::string>(0))); });
			N("IsTiedUpPoseCanKneel", [](C& c) {  // AN 2210
				const auto p = c.Arg<std::string>(0);
				c.Return(p.find("ZapWriPose") != std::string::npos || p.find("ZapWriStruggle") != std::string::npos || p.find("GirlStrugglingOnTheGround") != std::string::npos ||
						 p.find("HSHStruggle") != std::string::npos);
			});
			N("GetTieupStrugglePose", [](C& c) { c.Return(StrugglePose(c.Arg<std::string>(0))); });
			N("GetTieupEnterPose", [](C& c) {  // AN 2140
				const auto p = c.Arg<std::string>(0);
				if (p.find("ZapWriPose03") != std::string::npos || p.find("ZapWriPose04") != std::string::npos || p.find("ZapWriPose05") != std::string::npos) {
					c.Return(std::string("IdleHandsBehindBack"));
				} else if (p.find("ZapWriPose") != std::string::npos) {
					c.Return(std::string("DOMTieUpEnter"));
				} else if (p.find("StruggleRope") != std::string::npos) {
					c.Return(std::string("DOMZazStruggleRope_Enter"));
				} else if (p.find("ZazAPBedBound") != std::string::npos || p.find("ZapBedTied") != std::string::npos) {
					c.Return(std::string("DOMZazAPBedBound01_Enter"));
				} else {
					c.Return(p == Settings::Text("KneelPose") ? std::string("DOMTieUpEnter") : p);
				}
			});
			N("GetTieupExitPose", [](C& c) {  // AN 2175
				const auto p = c.Arg<std::string>(0);
				if (p.find("ZapWriPose03") != std::string::npos || p.find("ZapWriPose04") != std::string::npos || p.find("ZapWriPose05") != std::string::npos) {
					c.Return(std::string("IdleHandsBehindBack"));
				} else if (p.find("ZapWriPose") != std::string::npos) {
					c.Return(std::string("DOMTieUpExit"));
				} else if (p.find("StruggleRope") != std::string::npos) {
					c.Return(std::string("DOMZazStruggleRope_Exit"));
				} else if (p.find("ZazAPBedBound") != std::string::npos || p.find("ZapBedTied") != std::string::npos) {
					c.Return(std::string("ZazFurnitureExit"));
				} else {
					c.Return(p == Settings::Text("KneelPose") ? std::string("DOMTieUpExit") : p);
				}
			});
			N("GetTieupExteriorPose", [](C& c) {  // AN 2066
				const auto p = c.Arg<std::string>(0);
				if (p.find("StruggleRope") != std::string::npos) {
					c.Return(std::string("DOMZazGirlStrugglingOnTheGround_Loop"));
					return;
				}
				const auto at = p.find("ZazAPCAO3");
				if (at != std::string::npos && p.size() >= at + 11) {
					const int n = std::atoi(p.substr(at + 8, 3).c_str());
					c.Return(std::string(n <= 303 ? "DOMZazAPCAO312" : n <= 306 ? "DOMZazAPCAO313" : (n <= 309 || n == 315) ? "DOMZazAPCAO314" : p));
					return;
				}
				c.Return(p);
			});
			N("GetFurniturePose", [](C& c) {  // AN 1389
				static constexpr const char* lists[] = { "DOMTiedUpCaged", "DOMTiedUpCross", "DOMTiedUpPillory", "DOMTiedUpPost", "DOMTiedUpWheel" };
				c.Return(PoseFor(ScriptActor(c, 0), lists[Mind::RandomInt(0, 4)], lists[0], "IdleHandsBehindBack", "IdleHandsBehindBack"));
			});
			N("GetRandomGSPose", [](C& c) {  // AN 1207
				int i = Mind::RandomInt(1, 489);
				i = i == 441 ? Mind::RandomInt(1, 440) : i == 420 ? Mind::RandomInt(1, 419) : i;
				c.Return(std::format("GS{}", i));
			});
			N("GetNumberOfActors", [](C& c) { c.Return(static_cast<std::int32_t>(!Animator::List(c.Arg<std::string>(0), 2).empty() ? 2 : !Animator::List(c.Arg<std::string>(0)).empty() ? 1 : 0)); });
			N("GetLastAnimation", [](C& c) {
				// DoM bug, fixed: the second actor's branch measured the first actor's list (AN 2353)
				const auto& list = Animator::List(c.Arg<std::string>(0), c.Arg<std::int32_t>(1) == 2 ? 2 : 1);
				c.Return(list.empty() ? std::string{} : list.back());
			});
			N("IsAnimating", [](C& c) { c.Return(Animator::Busy(c.Arg<RE::Actor*>(0))); });
			// AN 1431-1465: the masturbation lists by index (male and female, standing / laying / kneeling)
			const auto count = [](std::string a_band) {
				return [a_band](C& c) {
					auto* a = ScriptActor(c, 0);
					const auto& list = Animator::List((Female(a) ? "DOMMasturbateFemale" : "DOMMasturbateMale") + a_band);
					c.Return(static_cast<std::int32_t>(std::max<std::size_t>(1, list.size())));
				};
			};
			const auto pose = [](std::string a_band, bool a_npc) {
				return [a_band, a_npc](C& c) {
					auto*       a = a_npc ? c.Arg<RE::Actor*>(0) : ScriptActor(c, 0);
					const auto& list = Animator::List((Female(a) ? "DOMMasturbateFemale" : "DOMMasturbateMale") + a_band);
					const int   i = c.Arg<std::int32_t>(1);
					c.Return(list.empty() ? std::string{} : list[i >= 0 && static_cast<std::size_t>(i) < list.size() ? static_cast<std::size_t>(i) : 0]);
				};
			};
			const auto climax = [](std::string a_band, bool a_npc) {
				return [a_band, a_npc](C& c) {
					auto* a = a_npc ? c.Arg<RE::Actor*>(0) : ScriptActor(c, 0);
					c.Return(PoseFor(a, "DOMMasturbateMale" + a_band + "Climax", "DOMMasturbateFemale" + a_band + "Climax", "", ""));
				};
			};
			N("NumberOfMasturbateStandingPoses", count("Standing"));
			N("NumberOfMasturbateLayingPoses", count("Laying"));
			N("NumberOfMasturbateKneelingPoses", count("Kneeling"));
			N("GetMasturbateStandingPose", pose("Standing", false));
			N("GetMasturbateLayingPose", pose("Laying", false));
			N("GetMasturbateKneelingPose", pose("Kneeling", false));
			N("GetMasturbateStandingPoseNPC", pose("Standing", true));
			N("GetMasturbateLayingPoseNPC", pose("Laying", true));
			N("GetMasturbateKneelingPoseNPC", pose("Kneeling", true));
			N("GetMasturbateStandingPoseClimax", climax("Standing", false));
			N("GetMasturbateLayingPoseClimax", climax("Laying", false));
			N("GetMasturbateKneelingPoseClimax", climax("Kneeling", false));
			N("GetMasturbateStandingPoseClimaxNPC", climax("Standing", true));
			N("GetMasturbateLayingPoseClimaxNPC", climax("Laying", true));
			N("GetMasturbateKneelingPoseClimaxNPC", climax("Kneeling", true));
			// AN 753-915 LockActor / ReleaseActor: held in place for a paired animation (other mods call ReleaseActor)
			N("LockActor", [](C& c) {
				if (auto* a = c.Arg<RE::Actor*>(0)) {
					Calm(a);
					SetRestrainedState(a, true);
				}
			});
			N("ReleaseActor", [](C& c) {
				if (auto* a = c.Arg<RE::Actor*>(0); a && !(IsCaptive(a) && (HeldState(StateOf(a)) || Registry::In(a, "DOMHasRestrains")))) {
					SetRestrainedState(a, false);
				}
			});
			N("ClearActor", [](C& c) {
				if (auto* a = c.Arg<RE::Actor*>(0); a && !(IsCaptive(a) && Registry::In(a, "DOMHasRestrains"))) {
					SetRestrainedState(a, false);
				}
			});
			// the watch over a paired animation, its markers and camera: Animator.cpp's scenes run natively and keep their
			// own state; nothing outside DoM's core scripts called these
			for (const char* name : { "OnUpdate", "Initialize", "PopulateAnimationList", "RestoreWatchDogArray", "ClearAllWatchDog", "WatchdogRearm", "LogAnim", "LogInfo",
					 "LogTrace" }) {
				Shim::Quiet("DOM_Animator", name);
			}
		}

		// --- the order bus (A 2314 DoOrder and the OnOrder* events): an order, by name, ends in the C++ above ---------
		void Order(RE::Actor* a_actor, RE::Actor* a_sender, std::string_view a_order, const std::string& a_type, bool a_flag)
		{
			// every OnOrder* event of DoM ends with is_group_order = false (A 2568-3095), whatever the order did
			struct GroupOrderEnd
			{
				RE::Actor* actor;
				~GroupOrderEnd() { EndGroupOrder(actor); }
			} groupOrderEnd{ a_actor };
			auto* sender = a_sender ? a_sender : Player();
			const auto pose = [&](const char* a_fn) {
				std::string fn = a_fn;
				// "DoChestPresentation" / "DoCrochPresentation" are DoM's aliases (A 2531)
				if (fn == "DoChestPresentation") {
					fn = "DoBreastPresentation";
				} else if (fn == "DoCrochPresentation") {
					fn = "DoPussyPresentation";
				}
				PoseOrder(a_actor, sender, fn, a_type);
			};
			(void)a_flag;
			const std::string o(a_order);
			if (o.starts_with("Do") && o != "DoCalm" && o != "DoStandUp" && o != "DoStandUpAndCalm" && o != "DoDisplay") {
				pose(o.c_str());
			} else if (o == "DoDisplay" || o == "Display") {
				Display(a_actor, sender);
			} else if (o == "DoCalm" || o == "DoStandUp" || o == "DoStandUpAndCalm") {
				Calm(a_actor);
			} else if (o == "Kneel" || o == "Attention" || o == "Salute") {
				Salute(a_actor, sender, Settings::Text(o == "Kneel" ? "KneelPose" : o == "Attention" ? "AttentionPose" : "SalutePose"), true);
			} else if (o == "LookAtMe" || o == "TurnAround" || o == "ComeHere") {
				Upkeep(a_actor, sender, o == "LookAtMe" ? 0 : o == "TurnAround" ? 1 : 2);
			} else if (o == "MarkMe" || o == "BrandMe") {
				Mark(a_actor, sender, o == "BrandMe", true);
			} else if (o == "Follow" || o == "FollowIfPosing") {
				if (!Registry::In(a_actor, "DOMActionFollowing") && (o == "Follow" || (IsPosing(a_actor) && Find(a_actor)->poseId == 10))) {
					EnterFollowPlayerOrTrainer(a_actor);
				}
			} else if (o == "StandStill") {
				EnterWait(a_actor);
			} else if (o == "WaitHere") {
				EnterWaitSandbox(a_actor);
			} else if (o == "Work") {
				WorkOrder(a_actor, std::atoi(a_type.c_str()));
			} else if (o == "GoToJail") {
				Registry::SetRank(a_actor, "DOMJailMode", std::atoi(a_type.c_str()));
				JailOrder(a_actor);
			} else if (o == "TieUp" || o.starts_with("TieUp")) {
				Captivity::TieUp(a_actor, "group order: tie up");
			} else if (o == "SeparateFromTrainer") {
				Separate(a_actor);
			} else if (o == "Threaten") {
				Interactions::Threaten(a_actor, sender, a_type);
			} else if (o == "Promise") {
				Interactions::Promise(a_actor, sender, a_type);
			} else if (o == "Scold") {
				Interactions::Scold(a_actor, sender, a_type);
			} else if (o == "Praise") {
				Interactions::Praise(a_actor, sender, a_type, "");
			} else if (o == "Insult") {
				Interactions::Insult(a_actor, sender, a_type);
			} else if (o == "Flatter") {
				Interactions::Flatter(a_actor, sender, a_type);
			} else if (o == "BeNaked" || o == "DontBeNaked") {
				Clothes::SetNaked(a_actor, o == "BeNaked");
			} else if (o == "WearAll") {
				Clothes::WearAll(a_actor);
			} else if (o == "Strip" || o == "StripAll") {
				Clothes::OrderStrip(a_actor, o == "StripAll");
			} else if (o.starts_with("EquipInventory") || o == "TryWearClothes") {
				Clothes::EquipNow(a_actor, a_flag, "order");
			} else if (o == "FightForMe" || o == "DontFightForMe") {
				if (auto* m = MindOf(a_actor); m && m->should_fight_for_player() != (o == "FightForMe")) {
					o == "FightForMe" ? m->SetShouldFightForPlayer() : m->UnsetShouldFightForPlayer();
				}
			} else if (o == "AddGag" || o == "AddGagAndBlindfold") {
				Devices::PutGag(a_actor, nullptr, sender);
				if (o == "AddGagAndBlindfold") {
					Devices::PutBlindfold(a_actor, nullptr, sender);
				}
			} else if (o == "AddBlindfold") {
				Devices::PutBlindfold(a_actor, nullptr, sender);
			} else if (o == "RemoveGag" || o == "RemoveGagAndBlindfold") {
				Devices::TakeGag(a_actor, sender);
				if (o == "RemoveGagAndBlindfold") {
					Devices::TakeBlindfold(a_actor, sender);
				}
			} else if (o == "RemoveBlindfold") {
				Devices::TakeBlindfold(a_actor, sender);
			} else if (o == "RemoveCuffs") {
				Devices::Uncuff(a_actor);
			} else if (RestOrder(a_actor, sender, o, a_type, a_flag)) {  // the orders of the leftovers port (ActorRoutes.cpp)
			} else {
				logger::info("actor alias: order '{}' for {} is not native (sex, bathing, bag or not ported)", o, ActorName(a_actor));
			}
		}
	}

	// ======================================================================================================= shared
	void Salute(RE::Actor* a_actor, RE::Actor* a_abuser, const std::string& a_pose, bool a_end)  // A 13838 DoSalute (a slave or a slaver)
	{
		if (!IsDomActor(a_actor)) {
			return;
		}
		const auto kneel = Settings::Text("KneelPose");
		const int  id = a_pose == kneel ? 1 : a_pose == Settings::Text("AttentionPose") ? 2 : a_pose == Settings::Text("SalutePose") ? 3 : 4;
		Registry::SetRank(a_actor, "DOMActionKneeling", id);
		const bool played = StartSalute(a_actor, a_abuser, a_pose);
		if (!played || !a_end) {
			Registry::Remove(a_actor, "DOMActionKneeling");
			return;
		}
		// A 13852: Wait(10 * anim_speed_sec), then the end of the salute
		Later(a_actor, 10.0f * Setting("AnimSpeedSec") / 100.0f, [](RE::Actor* a) { EndSalute(a); });
	}

	void Display(RE::Actor* a_actor, RE::Actor* a_abuser)  // A 13944 DoDisplay
	{
		auto* m = MindOf(a_actor);
		if (!m || !IsCaptive(a_actor)) {
			return;
		}
		if (!m->WillObey(15, -36, 22)) {
			Answer(a_actor, "No", a_abuser);
			if (a_abuser && a_abuser->IsPlayerRef()) {
				Diary::NotifyEndPricing(a_actor, 0, false);
				Api::ActorEvent(a_actor, "SFB", "PriceInspection", { Api::Arg::Of(0.0f), Api::Arg::Of(false) });
			}
			return;
		}
		Answer(a_actor, "Value", a_abuser);
		auto& s = Ensure(a_actor);
		SetPose(s, PoseFor(a_actor, "DOMPoseMaleDisplay", "DOMPoseFemaleDisplay", "IdleHandsBehindBack", "DOMBaboStripMotionS03Idle_A01"), 102);
		Enter(a_actor, State::Pose, "order: display");
		m->StartPricing(a_abuser);  // M 19940: the value, its notification, the diary and the "PriceInspection" event
	}

	void Mark(RE::Actor* a_actor, RE::Actor* a_abuser, bool a_brand, bool a_on)  // A 15402 / 15425 / 15433 / 15457
	{
		auto* m = MindOf(a_actor);
		auto* s = IsCaptive(a_actor) ? &Ensure(a_actor) : nullptr;
		if (!m || !s) {
			return;
		}
		const std::string section = a_brand ? "DOMMarks" : "DoMStatus";
		const std::string name = a_brand ? "DOM Forehead" : StatusTattoo(a_actor);
		if (!a_on) {
			Tattoo(a_actor, section, a_brand ? "DOM Forehead" : StatusTattoo(a_actor), false);
			(a_brand ? s->branded : s->marked) = false;
			Registry::Remove(a_actor, a_brand ? "DOMActorHasTatsBrand" : "DOMActorHasTatsMarks");
			m->SendNotificationAbuse("Slave " + ActorName(a_actor) + (a_brand ? " will be unbranded" : " will be unmarked"));
			if (!s->branded && !s->marked) {
				m->RemoveNextPraiseReason(8);
			}
			return;
		}
		// DoM bug, fixed: with no SlaveTats or on a creature DoM still told, praised and registered the kink (A 15402-15463)
		if (!SlaveTats() || m->actorType != 0) {
			logger::info("actor alias: {} cannot be {} (SlaveTats {}, actor type {})", ActorName(a_actor), a_brand ? "branded" : "marked", SlaveTats(), m->actorType);
			return;
		}
		Tattoo(a_actor, section, name, false);
		Tattoo(a_actor, section, name, true);
		(a_brand ? s->branded : s->marked) = true;
		Registry::SetRank(a_actor, a_brand ? "DOMActorHasTatsBrand" : "DOMActorHasTatsMarks", 1);
		m->SendNotificationAbuse("Slave " + ActorName(a_actor) + (a_brand ? " will be branded with " : " will be marked ") + name);
		if (a_abuser) {
			// A 15465 Anim_Brand: a runaway is caught first, then the branding anvil scene (Animations.json DOMBranding)
			if (IsRunningAway(a_actor)) {
				EnterFollowPlayerOrTrainer(a_actor);
			}
			Answer(a_actor, "Strip", a_abuser);
			Animator::Play(a_actor, a_abuser, "DOMBranding", false);
		}
		m->SetNextPraiseReasonSilent(8);
		m->CheckAndRegisterKink(a_brand ? 62 : 61, 1.0f);
		const std::string area = a_brand ? "Face" : "Body";
		if (a_abuser && a_abuser->IsPlayerRef()) {
			Diary::NotifyBrand(a_actor, area);
			Api::ActorEvent(a_actor, "SSSB", "Branded", { Api::Arg::Of(std::string(name)), Api::Arg::Of(std::string(area)), Api::Arg::Of(m->IsObedient()) });
		}
		if (auto* am = MindOf(a_abuser)) {
			am->SetNextPraiseReasonSilent(45);
			am->CheckAndRegisterKink(107, 1.0f);
		}
		if (a_abuser) {
			Mind::TrainSkill(a_abuser, 16, 0.5f);  // TrainSkillSlaver
		}
	}

	void FriendshipTick(RE::Actor* a_actor, Slave&)  // A 10934 CheckFriendship (friendToggle)
	{
		if (!Toggle("FriendToggle")) {
			return;
		}
		// A 10946-10961 the slaves (DOM02), then A 10965-10980 the slavers (DOM01); CreateFriendship refuses a slave-slaver
		// pair (A 10730). DoM's slaver loop ran to actorCounter - 1 and skipped the last slaver: DoM bug, fixed.
		auto ids = Registry::Captives();
		const auto slavers = Registry::SlaverIDs();
		ids.insert(ids.end(), slavers.begin(), slavers.end());
		for (const auto id : ids) {
			auto* other = ActorOf(id);
			if (other && other != a_actor && Find(other) && IsDomActor(other) && Together(a_actor, other, 2000.0f)) {
				CreateFriendship(a_actor, other);
			}
		}
	}

	// for the leftovers port (ActorFriends.cpp): the friendship value, a new friendship, a friendship ended
	float FriendshipOf(RE::Actor* a_actor, RE::Actor* a_other) { return a_actor && a_other ? FriendshipValue(a_actor, a_other) : 0.0f; }
	bool  MakeFriends(RE::Actor* a_actor, RE::Actor* a_other) { return a_actor && a_other && CreateFriendship(a_actor, a_other); }
	void  Unfriend(RE::Actor* a_actor, RE::Actor* a_other)
	{
		if (auto* s = a_actor && a_other ? Find(a_actor) : nullptr) {
			RemoveFriend(*s, a_other->GetFormID());
		}
		if (auto* os = a_actor && a_other ? Find(a_other) : nullptr) {
			RemoveFriend(*os, a_actor->GetFormID());
		}
	}

	void ClearFriends(RE::Actor* a_actor, Slave& a_slave)  // A 10600: the friends forget her
	{
		Friends::OnFriendGone(a_actor, -1);  // A 10474: each friend reacts first (dead / freed / moved), then forgets her
		for (auto id : a_slave.friends) {
			if (auto* other = Find(id)) {
				RemoveFriend(*other, a_actor->GetFormID());
			}
		}
		a_slave.friends.fill(0);
	}

	void PleaseStop(RE::Actor* a_actor)  // A 8926 Anim_PleaseStop: cuffed captives beg with their bound pose
	{
		switch (Devices::CuffsOf(a_actor)) {
		case Devices::Cuffs::Front:
			Anim(a_actor, "ZazAPOA009");
			return;
		case Devices::Cuffs::Crossed:
			Anim(a_actor, "ZazAPOA022");
			return;
		case Devices::Cuffs::BoxTied:
			Anim(a_actor, "ZazAPOA011");
			return;
		case Devices::Cuffs::Back:
		case Devices::Cuffs::Armbinder:
			Anim(a_actor, "ZazAPOA002");
			return;
		default:
			break;
		}
		if (Registry::In(a_actor, "DOMHasCuffsBack")) {
			Anim(a_actor, "ZazAPOA002");
		} else if (CanIdle(a_actor)) {  // A 8943 canIdle
			Anim(a_actor, "IdleDialogueDefensiveHandGesture");
		}
	}

	void PanelAttention(RE::Actor* a_actor, int a_choice)  // display, salute, kneel, attention
	{
		auto* player = Player();
		switch (a_choice) {
		case 0:
			Display(a_actor, player);
			break;
		case 1:
			Salute(a_actor, player, Settings::Text("SalutePose"), true);
			break;
		case 2:
			Salute(a_actor, player, Settings::Text("KneelPose"), true);
			break;
		default:
			Salute(a_actor, player, Settings::Text("AttentionPose"), true);
			break;
		}
	}

	void PanelUpkeep(RE::Actor* a_actor, int a_choice) { Upkeep(a_actor, Player(), a_choice == 1 ? 0 : a_choice == 2 ? 1 : 2); }

	void PanelMark(RE::Actor* a_actor, bool a_brand)
	{
		const auto* s = Find(a_actor);
		Mark(a_actor, Player(), a_brand, !(s && (a_brand ? s->branded : s->marked)));
	}

	void DefineExtras()
	{
		const auto A = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Actor", a_fn, std::move(a_handler)); };
		// a slave slot or a slaver slot: the order bus (K 8869 DOMAllOrderSlavesAndSlavers sends Follow / StandStill /
		// WaitHere / FightForMe / Praise ... to the slavers as well, K 8911) and the salutes
		const auto self = [](C& c) -> RE::Actor* {
			auto* actor = c.SelfActor();
			return IsDomActor(actor) ? actor : nullptr;
		};
		// --- salute, display, marks, kiss ---
		A("DoSalute", [self](C& c) { if (auto* a = self(c)) { Salute(a, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), true); } });
		A("Interact_StartSalute", [self](C& c) { if (auto* a = self(c)) { Salute(a, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), false); } });
		A("Interact_EndSalute", [self](C& c) { if (auto* a = self(c)) { EndSalute(a); } });
		A("Anim_Salute", [self](C& c) { if (auto* m = MindOf(self(c))) { m->aa_Anim_Salute(); } });
		A("Anim_Kneel", [self](C& c) { if (auto* a = self(c); a && CanIdle(a)) { Anim(a, Settings::Text("KneelPose")); } });  // A 8887
		A("Anim_Attention", [self](C& c) { if (auto* a = self(c); a && CanIdle(a)) { Anim(a, Settings::Text("AttentionPose")); } });  // A 8868
		A("IsAttentive", [](C& c) { const auto* s = Find(c.SelfActor()); c.Return(s && s->attentive); });
		A("DoDisplay", [self](C& c) { if (auto* a = self(c)) { Display(a, c.Arg<RE::Actor*>(0)); } });
		A("Interact_Brand", [self](C& c) { if (auto* a = self(c)) { Mark(a, c.Arg<RE::Actor*>(0), true, true); } });
		A("Interact_Mark", [self](C& c) { if (auto* a = self(c)) { Mark(a, c.Arg<RE::Actor*>(0), false, true); } });
		A("Interact_unbrand", [self](C& c) { if (auto* a = self(c)) { Mark(a, nullptr, true, false); } });
		A("Interact_Unmark", [self](C& c) { if (auto* a = self(c)) { Mark(a, nullptr, false, false); } });
		A("TryRemoveBrand", [self](C& c) { if (auto* a = self(c)) { Mark(a, nullptr, true, false); } });
		A("TryRemoveMarks", [self](C& c) { if (auto* a = self(c)) { Mark(a, nullptr, false, false); } });
		A("HasBrand", [](C& c) { const auto* s = Find(c.SelfActor()); c.Return(s && s->branded); });
		A("HasMark", [](C& c) { const auto* s = Find(c.SelfActor()); c.Return(s && s->marked); });
		A("SetTatsGlowColor", [](C&) {});  // the glow by training status is not set through SlaveTats' simple API (see Tattoo)
		A("Interact_Kiss", [self](C& c) { if (auto* a = self(c)) { Kiss(a, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1)); } });
		Shim::On("DOM_Interactor", "Interact_Kiss", [](C& c) { Kiss(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(2), c.Arg<std::string>(4)); });
		Shim::On("DOM_Keys", "DOMDoKiss", [](C& c) { Kiss(c.Arg<RE::Actor*>(0), Player(), c.Arg<std::string>(1)); });
		// --- look at me / turn around / come here ---
		A("Interact_LookAtMe", [self](C& c) { Upkeep(self(c), c.Arg<RE::Actor*>(0), 0); });
		A("Interact_TurnAround", [self](C& c) { Upkeep(self(c), c.Arg<RE::Actor*>(0), 1); });
		A("Interact_ComeHere", [self](C& c) { Upkeep(self(c), c.Arg<RE::Actor*>(0), 2); });
		const auto I = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Interactor", a_fn, std::move(a_handler)); };
		I("Interact_LookAtMe", [](C& c) { Upkeep(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(2), 0); });
		I("Interact_TurnAround", [](C& c) { Upkeep(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(2), 1); });
		I("Interact_ComeHere", [](C& c) { Upkeep(c.Arg<RE::Actor*>(0), c.Arg<RE::Actor*>(2), 2); });
		I("Interact_Display", [](C& c) { if (auto* a = c.Arg<RE::Actor*>(0); IsCaptive(a)) { Display(a, c.Arg<RE::Actor*>(2)); } });
		// --- names and titles (A 1387-1440, 22078-22118) ---
		A("getName", [](C& c) { c.Return(ActorName(c.SelfActor())); });
		A("getTitle", [](C& c) { auto* m = MindOf(c.SelfActor()); c.Return(m ? m->getTitle() : std::string{}); });
		A("setTitle", [](C& c) { if (auto* m = MindOf(c.SelfActor())) { m->setTitle(c.Arg<std::string>(0)); } });
		A("setTitleByType", [](C& c) { if (auto* m = MindOf(c.SelfActor())) { m->setTitleByType(c.Arg<bool>(0)); } });
		A("setDisplayName", [](C& c) {
			auto* a = c.SelfActor();
			const auto name = c.Arg<std::string>(0);
			if (a && !name.empty()) {
				if (auto* m = MindOf(a)) {
					m->SetDisplayName(name);
				}
				Pap(a, "SetDisplayName", name, true);
			}
		});
		A("GetOwnerTitle", [](C& c) { auto* m = MindOf(c.SelfActor()); c.Return(m ? m->GetOwnerTitle() : std::string("Master")); });
		A("GetOwnerPronoun", [](C& c) { auto* m = MindOf(c.SelfActor()); c.Return(m ? m->GetOwnerPronoun() : std::string("he")); });
		A("GetOwnerPossessive", [](C& c) { auto* m = MindOf(c.SelfActor()); c.Return(m ? m->GetOwnerPossessive() : std::string("his")); });
		A("GetOwnerObjective", [](C& c) { auto* m = MindOf(c.SelfActor()); c.Return(m ? m->GetOwnerObjective() : std::string("him")); });
		A("Anim_PleaseStop", [self](C& c) { if (auto* a = self(c)) { PleaseStop(a); } });
		A("Anim_IdleReset", [self](C& c) { if (auto* a = self(c)) { ResetPose(a); } });
		A("SitOnSlave", [self](C& c) {  // A 14119: the slave on all fours as the player's seat (a straddle marker)
			auto* a = self(c);
			auto* m = MindOf(a);
			if (a && m) {
				m->TrainHumiliation(Setting("ScoldTrainingSpeed") * 0.05f);
				m->CheckAndRegisterKink(73, 1.0f);
			}
		});

		// --- the order bus: every OnOrder<X> event ends in Order(X) (A 2560-3640) ---
		static constexpr const char* orders[] = { "Animate", "AnimateStrip", "AnimateDressUp", "TieUp", "TieUpAndGag", "TieUpAndBlindfold", "TieUpGagAndBlindfold",
			"AddGag", "AddBlindfold", "AddGagAndBlindfold", "RemoveGag", "RemoveBlindfold", "RemoveGagAndBlindfold", "RemoveCuffs", "Threaten", "Promise", "BeNaked",
			"DontBeNaked", "WearAll", "Strip", "StripAll", "EquipInventory", "EquipInventoryForced", "EquipInventoryNoApply", "EquipInventoryQuiet",
			"EquipInventoryRefresh", "TryWearClothes", "Scold", "Praise", "Insult", "Flatter", "FightForMe", "DontFightForMe", "Follow", "FollowIfPosing",
			"StandStill", "WaitHere", "Work", "GoToJail", "DoDisplay", "DoStandUp", "DoCalm", "DoStandUpAndCalm", "DoDance", "DoMusic", "DoFlowers", "DoDrinks",
			"DoSubmissive", "DoCute", "DoPose", "DoAssPresentation", "DoBreastPresentation", "DoPussyPresentation", "DoChair", "DoLight", "Display", "Kneel",
			"Attention", "Salute", "LookAtMe", "TurnAround", "ComeHere", "SeparateFromTrainer", "MarkMe", "BrandMe" };
		for (const char* order : orders) {
			Shim::On("DOM_Actor", std::string("OnOrder") + order, [order](C& c) {
				auto* a = c.SelfActor();
				if (!IsDomActor(a)) {
					return;
				}
				if (std::string_view(order) == "Animate") {  // A 2560: Anim_IdleByString (needs canIdle) or Anim_LocalByString
					if (!c.Arg<bool>(3)) {
						AnimLocal(a, c.Arg<std::string>(2));  // canAnimate, calm, send (the local half sent without its test)
					} else if (CanIdle(a)) {
						Anim(a, c.Arg<std::string>(2));
					}
					return;
				}
				Order(a, c.Arg<RE::Actor*>(0), order, c.Arg<std::string>(2), c.Arg<bool>(3));
			});
		}
		A("RegisterForOrder", [self](C& c) {  // A 2180: sendDOMOrders off = the order now, in the caller (no event bus here)
			if (auto* a = self(c)) {
				Order(a, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), c.Arg<std::string>(2), c.Arg<bool>(3));
			}
		});
		A("DoOrder", [self](C& c) {
			if (auto* a = self(c)) {
				Order(a, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1), c.Arg<std::string>(2), c.Arg<bool>(3));
			}
		});
		// the event bus' own registrations: orders are function calls here (RegisterForOrder), nothing to register
		for (const char* name : { "RegisterModEvents", "UnRegisterModEvents", "RegisterForDOMEvent", "UnRegisterForDOMEvent", "RegisterForWhistleEvents",
				 "UnregisterForWhistleEvents", "RegisterForAnimEvent", "UnRegisterForAnimEvent", "UnRegisterForEquipInventory", "LogInfo", "LogTrace", "LogAnim", "LogEquip" }) {
			Shim::Quiet("DOM_Actor", name);
		}
		DefineAnimator();
	}
}
