#include "ActorInternal.h"

#include "Animator.h"
#include "Bathing.h"
#include "Captivity.h"
#include "Clothes.h"
#include "CoreLib.h"
#include "Devices.h"
#include "Forms.h"
#include "Interactions.h"
#include "Mind.h"
#include "Rest.h"
#include "Settings.h"
#include "Sex.h"
#include "Util.h"

// The DoM behaviour states Captivity does not own: StartBehaviour / EndBehaviour / OnBehaviourUpdate(GameTime) /
// OnBehaviourLoad of every state (DOM_Actor 18554-22145), the Enter* wrappers (A 6078-7096, 18804-18840, 22207-22272),
// the Do* pose orders (A 13722-14180), the DOM_Animator pose getters (AN 1166-2210) and the DOM_Keys orders that
// start them. Contract: docs-actor-contract.md sections 2-4.
namespace CoD::ActorAlias
{
	namespace
	{
		using C = Shim::Call;
		using B = Registry::Behaviour;

		void Rank(RE::Actor* a_actor, const char* a_faction, int a_rank) { Registry::SetRank(a_actor, a_faction, a_rank); }
		void Unrank(RE::Actor* a_actor, const char* a_faction) { Registry::Remove(a_actor, a_faction); }

		void CanIdle(RE::Actor* a_actor, bool a_can)  // A 308
		{
			if (a_can) {
				Unrank(a_actor, "DOMIdleNotAllowed");
			} else {
				Rank(a_actor, "DOMIdleNotAllowed", 1);
			}
		}

		void Restrained(RE::Actor* a_actor, bool a_on)  // A 4558 is_restrained -> DOMHasRestrains
		{
			if (a_on) {
				Rank(a_actor, "DOMHasRestrains", 1);
			} else {
				Unrank(a_actor, "DOMHasRestrains");
			}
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

		// A 7109 SetLookAtTarget: the trainer, else the trainee, else the whipped trainee, else the target alias
		void LookAtTarget(RE::Actor* a_actor, Slave& a_slave)
		{
			for (auto id : { a_slave.trainer, a_slave.trainee, a_slave.whipped, a_slave.target }) {
				if (auto* other = ActorOf(id)) {
					LookAt(a_actor, other);
					return;
				}
			}
			LookAt(a_actor, nullptr);
		}

		// A 18778 SetPoseMarkerAtPosition: a marker at her feet; she is its passenger (SetVehicle), so the package does
		// not walk her off her spot
		void MarkerAtPosition(RE::Actor* a_actor, Slave& a_slave)
		{
			if (a_slave.poseMarker && RE::TESForm::LookupByID<RE::TESObjectREFR>(a_slave.poseMarker)) {
				return;
			}
			if (auto* marker = PlaceMarker(a_actor)) {
				a_slave.poseMarker = marker->GetFormID();
				RE::TESObjectREFR* vehicle = marker;
				Pap(a_actor, "SetVehicle", std::move(vehicle));
			}
		}

		void StartPose(Slave& a_slave)  // A 7180
		{
			a_slave.poseId = a_slave.nextPoseId;
			a_slave.quietPose = a_slave.nextQuietPose;
			a_slave.strugglePose = a_slave.nextStrugglePose;
			a_slave.timerForPose = GameDays();
			a_slave.poseRegistered = false;
		}

		RE::TESObjectREFR* Ref(RE::FormID a_id) { return a_id ? RE::TESForm::LookupByID<RE::TESObjectREFR>(a_id) : nullptr; }

		void Equip(RE::Actor* a_actor, RE::TESBoundObject* a_item)
		{
			if (!a_actor || !a_item) {
				return;
			}
			const auto counts = a_actor->GetInventoryCounts([a_item](RE::TESBoundObject& a_obj) { return &a_obj == a_item; });
			if (counts.empty()) {
				a_actor->AddObjectToContainer(a_item, nullptr, 1, nullptr);
			}
			if (auto* manager = RE::ActorEquipManager::GetSingleton()) {
				manager->EquipObject(a_actor, a_item, nullptr, 1, nullptr, false, false, false);
			}
		}

		void Unequip(RE::Actor* a_actor, RE::TESBoundObject* a_item)
		{
			if (a_actor && a_item) {
				if (auto* manager = RE::ActorEquipManager::GetSingleton()) {
					manager->UnequipObject(a_actor, a_item, nullptr, 1, nullptr, false, false, false);
				}
			}
		}

		// DOM_Equip.EquipPick (E 1994): a tool of mineOreToolsList she has, else a random one of the list, else the
		// vanilla pickaxe. DoM bug, fixed: its search loop reset `i = n` on a hit and never ended (E 2007-2013) - a
		// slave ordered to mine twice froze the script; the first owned tool is taken here.
		RE::TESBoundObject* Pick(RE::Actor* a_actor)
		{
			auto* list = Forms::PropAs<RE::BGSListForm>("DOM_Equip", "mineOreToolsList");
			if (list) {
				for (auto* form : list->forms) {
					auto* item = form ? form->As<RE::TESBoundObject>() : nullptr;
					if (item && !a_actor->GetInventoryCounts([item](RE::TESBoundObject& a_obj) { return &a_obj == item; }).empty()) {
						return item;
					}
				}
				if (!list->forms.empty()) {
					auto* form = list->forms[static_cast<std::size_t>(Mind::RandomInt(0, static_cast<int>(list->forms.size()) - 1))];
					if (auto* item = form ? form->As<RE::TESBoundObject>() : nullptr) {
						return item;
					}
				}
			}
			return Forms::PropAs<RE::TESBoundObject>("DOM_Equip", "weapPickaxe");
		}

		RE::TESBoundObject* Torch() { return Forms::PropAs<RE::TESBoundObject>("DOM_Equip", "Torch01"); }

		// --- furniture (A 18459 SetFurnitureStatus / 18505 UnSetFurnitureStatus) ----------------------------------------
		void SitInFurniture(RE::Actor* a_actor, Slave& a_slave)
		{
			auto* furniture = Ref(a_slave.furniture);
			if (!furniture) {
				if (auto* marker = Ref(a_slave.poseMarker)) {
					a_actor->MoveTo(marker);
				}
				return;
			}
			const auto* state = a_actor->AsActorState();
			const auto  sit = state ? state->GetSitSleepState() : RE::SIT_SLEEP_STATE::kNormal;
			if (sit == RE::SIT_SLEEP_STATE::kIsSitting) {
				return;
			}
			if (sit == RE::SIT_SLEEP_STATE::kNormal) {
				// Deviation: DoM polled the sit state with Wait() up to 10 times (A 18470); here the activation is sent
				// and the next game-time tick checks again
				Pap(furniture, "BlockActivation", false, false);
				a_actor->MoveTo(furniture);
				RE::TESObjectREFR* who = a_actor;
				Pap(furniture, "Activate", std::move(who), true);
			}
		}

		void LeaveFurniture(RE::Actor* a_actor, Slave& a_slave)
		{
			auto* furniture = Ref(a_slave.furniture);
			a_slave.furniture = 0;
			const auto* state = a_actor->AsActorState();
			if (!furniture || !state || state->GetSitSleepState() == RE::SIT_SLEEP_STATE::kNormal) {
				return;
			}
			RE::TESObjectREFR* who = a_actor;
			Pap(furniture, "Activate", std::move(who), true);  // the stand-up toggle (A 18527)
		}

		// A 6898 ExitTieUpSoft: unrestrained, and the gag / blindfold / cuffs come off by DoM's toggles
		void ExitTieUpSoft(RE::Actor* a_actor)
		{
			SetRestrainedState(a_actor, false);
			if (Toggle("RemoveGagToggle") && Registry::In(a_actor, "DOMHasMouthGag")) {
				Devices::TakeGag(a_actor, nullptr);
			}
			if (Toggle("RemoveBlindfoldToggle") && Registry::In(a_actor, "DOMHasBlindfold")) {
				Devices::TakeBlindfold(a_actor, nullptr);
			}
			if (Toggle("RemoveCuffsToggle") && Captivity::HasCuffs(a_actor)) {
				Captivity::SetCuffs(a_actor, false);
			}
		}

		// AN 1166 GetPoseFromArray with the tied list of the contract (4.2)
		std::string TieupKneeling(RE::Actor* a_actor) { return PoseFor(a_actor, "DOMTiedUpKneeling", "DOMTiedUpKneeling", "DOMZapWriPose06", "DOMZapWriPose06"); }

		// --- work (A 22879 GetNewWorkplace and the four finders 22929-23290) ------------------------------------------
		RE::TESBoundObject* ScriptOre(RE::TESObjectREFR* a_ref, const char* a_class, const char* a_property)
		{
			auto* value = Vm::Property(a_ref, a_class, a_property);
			if (!value || !value->IsObject()) {
				return nullptr;
			}
			return value->Unpack<RE::TESBoundObject*>();
		}

		bool WorkplaceBusy(RE::TESObjectREFR* a_ref, RE::Actor* a_self)  // C 3414 IsWorkplaceBusy
		{
			// DoM bug, fixed: C 3419 looked at DOM02's slaves only, though a slaver works too (EnterWork has no is_slave
			// gate) - a slave and a slaver could take the same ore vein
			auto ids = Registry::Captives();
			const auto slavers = Registry::SlaverIDs();
			ids.insert(ids.end(), slavers.begin(), slavers.end());
			for (const auto id : ids) {
				if (id == a_self->GetFormID()) {
					continue;
				}
				if (const auto* other = Find(id); other && other->workplace == a_ref->GetFormID()) {
					return true;
				}
			}
			return false;
		}

		// the workplace of DOMWorkMode: 1 ore veins (MineOreScript), 2 chopping blocks (ResourceFurnitureScript),
		// 4 flora, 5 trees; 3 cooking and 6 crafting have no finder in DoM (EnterWork accepts them, the menu greys them)
		RE::TESObjectREFR* NewWorkplace(RE::Actor* a_actor, Slave& a_slave, float a_distance)
		{
			const int mode = Registry::Rank(a_actor, "DOMWorkMode");
			auto*     tes = RE::TES::GetSingleton();
			if (!tes || (mode != 1 && mode != 2 && mode != 4 && mode != 5)) {
				return nullptr;
			}
			RE::TESObjectREFR*  free = nullptr;
			RE::TESObjectREFR*  busy = nullptr;
			RE::TESBoundObject* freeOre = nullptr;
			RE::TESBoundObject* busyOre = nullptr;
			float               freeDist = 1e30f, busyDist = 1e30f;
			// A 22900 FindAllReferencesOfFormTypeInRadius5: the radius grows x2..x5 until something is found
			for (int step = 1; step <= 5 && !free && !busy; ++step) {
				tes->ForEachReferenceInRange(a_actor, a_distance * static_cast<float>(step), [&](RE::TESObjectREFR* a_ref) {
					if (!a_ref || a_ref->IsDisabled() || a_ref->GetFormID() == a_slave.oldWorkplace) {
						return RE::BSContainer::ForEachResult::kContinue;
					}
					auto*               base = a_ref->GetBaseObject();
					RE::TESBoundObject* ore = nullptr;
					if (mode == 1 && base && base->Is(RE::FormType::Activator)) {
						ore = ScriptOre(a_ref, "MineOreScript", "Ore");
					} else if (mode == 2 && base && base->Is(RE::FormType::Furniture)) {
						ore = ScriptOre(a_ref, "ResourceFurnitureScript", "Resource");
					} else if ((mode == 4 && base && base->Is(RE::FormType::Flora)) || (mode == 5 && base && base->Is(RE::FormType::Tree))) {
						// DoM bug, fixed: the Flora / TreeObject casts were not checked for None (A 22962, 23062)
						auto* produce = base->As<RE::TESProduceForm>();
						if ((a_ref->formFlags & RE::TESObjectREFR::RecordFlags::kHarvested) == 0 && produce && produce->produceItem) {
							ore = produce->produceItem;
						}
					}
					if (!ore) {
						return RE::BSContainer::ForEachResult::kContinue;
					}
					const float d = a_actor->GetPosition().GetDistance(a_ref->GetPosition());
					if (!WorkplaceBusy(a_ref, a_actor)) {
						// Deviation: DoM took the first free candidate of PO3's array order (A 22940); the nearest is taken
						if (d < freeDist) {
							free = a_ref, freeOre = ore, freeDist = d;
						}
					} else if (d < busyDist) {
						busy = a_ref, busyOre = ore, busyDist = d;
					}
					return RE::BSContainer::ForEachResult::kContinue;
				});
			}
			auto* old = Ref(a_slave.oldWorkplace);
			auto* chosen = free ? free : (old ? old : busy);
			a_slave.workOre = chosen == free && free ? freeOre->GetFormID() : (chosen == busy && busy ? busyOre->GetFormID() : a_slave.workOre);
			if (!chosen) {
				a_slave.workOre = 0;
			}
			return chosen;
		}

		// A 21899 isOreProduced: the ticks of the 25-tick cycle that may produce, by ore_produced_per_day
		bool OreProduced(Mind::Mind* a_mind, int a_tick)
		{
			const int perDay = static_cast<int>(Setting("NumberOfOreProduced"));
			if (a_tick > 16 || perDay <= 0) {
				return false;
			}
			static constexpr int order[] = { 16, 8, 12, 4, 14, 10, 6, 2 };
			const int            n = std::min(perDay, 8);
			if (std::find(order, order + n, a_tick) == order + n) {
				return false;
			}
			const float work = a_mind ? a_mind->work_training() : 0.0f;
			return Mind::RandomFloat() < (work + 100.0f) / 200.0f;
		}

		std::string WorkTitle(int a_mode)  // A 22109
		{
			static constexpr const char* titles[] = { "sweeping", "mining", "cutting wood", "cooking", "foraging", "harvesting", "creating" };
			return a_mode >= 0 && a_mode <= 6 ? titles[a_mode] : "working";
		}

		// one tick of the work state (A 21982-22105); on duty the same loop runs at the post (fixed: see on_duty_work)
		void WorkTick(RE::Actor* a_actor, Slave& a_slave)
		{
			if (ActorAlias::SceneBusy(a_actor) || InDialogue(a_actor)) {
				return;
			}
			auto*     m = MindOf(a_actor);
			const int mode = Registry::Rank(a_actor, "DOMWorkMode");
			auto*     workplace = Ref(a_slave.workplace);
			if (!workplace) {
				// DoM bug, fixed: a slave that is not in DOMWaitMode searched a radius of 0 (rank -2 -> 500 * (1 + -2), A 22996)
				const int wait = std::max(0, Registry::Rank(a_actor, "DOMWaitMode"));
				workplace = NewWorkplace(a_actor, a_slave, 500.0f * (1.0f + static_cast<float>(wait)));
				if (!workplace) {
					Notify(a_actor, ActorName(a_actor) + (mode == 4 ? " could not find anything to harvest" : " could not find any suitable working place"));
					if (a_slave.state == State::Work) {
						EnterWaitSandbox(a_actor);
					}
					return;
				}
				a_slave.workplace = workplace->GetFormID();
				ForceTarget(a_actor, workplace);
				if (Registry::Rank(a_actor, "DOMActionWorking") != 1) {
					Rank(a_actor, "DOMActionWorking", 1);
					ResetPose(a_actor);
				}
				Notify(a_actor, (m ? m->getTitle() + " " : std::string{}) + ActorName(a_actor) + (mode == 4 ? " will harvest " : " will work at ") +
									workplace->GetDisplayFullName());
				a_actor->EvaluatePackage();
				a_slave.timerForWork = 0;
			}
			if (a_slave.state == State::Work && IsBreakingWork(a_actor)) {
				if (m) {
					m->SetNextPunishmentReasonOnceMessage(30, "doesn't want to work");
					m->RemoveNextPraiseReason(11);
				}
				EnterWaitSandbox(a_actor);
				return;
			}
			if (a_actor->GetPosition().GetDistance(workplace->GetPosition()) > 1000.0f) {
				if (Registry::Rank(a_actor, "DOMActionWorking") != 1) {
					ForceTarget(a_actor, workplace);
					Rank(a_actor, "DOMActionWorking", 1);
					ResetPose(a_actor);
					a_actor->EvaluatePackage();
				}
				return;
			}
			if (m && m->IsWillingToWork()) {
				if (a_slave.timerForWork == 0) {
					RE::TESObjectREFR* who = a_actor;
					Pap(workplace, "Activate", std::move(who), false);
					if (Registry::Rank(a_actor, "DOMActionWorking") != 2) {
						Rank(a_actor, "DOMActionWorking", 2);
						ResetPose(a_actor);
						a_actor->EvaluatePackage();
					}
					if (mode == 4) {
						m->SetNextPraiseReasonOnceMessage(12, std::string("starts harvesting ") + workplace->GetDisplayFullName());
					} else {
						m->SetNextPraiseReasonOnceMessage(11, std::string("starts working on ") + workplace->GetDisplayFullName());
					}
					m->TrainWork(1.0f);
				} else {
					// DoM bug, fixed: isOreProduced returns a bool and DoM compared it with 16 (A 22064) - no slave ever
					// produced anything
					auto* ore = a_slave.workOre ? RE::TESForm::LookupByID<RE::TESBoundObject>(a_slave.workOre) : nullptr;
					if (ore && OreProduced(m, a_slave.timerForWork)) {
						const int max = static_cast<int>(m->work_training() / 4.0f) + 2;
						const auto counts = a_actor->GetInventoryCounts([ore](RE::TESBoundObject& a_obj) { return &a_obj == ore; });
						const int  have = counts.empty() ? 0 : counts.begin()->second;
						if (have < max) {
							a_actor->AddObjectToContainer(ore, nullptr, 1, nullptr);
							Notify(a_actor, ActorName(a_actor) + " produced some " + ore->GetName());
						}
					}
					if (a_slave.timerForWork == 16 && Registry::Rank(a_actor, "DOMActionWorking") != 3) {
						Rank(a_actor, "DOMActionWorking", 3);
						ResetPose(a_actor);
						a_actor->EvaluatePackage();
					}
				}
				if (++a_slave.timerForWork > 24) {
					a_slave.timerForWork = 0;
				}
			} else {
				if (m) {
					m->SetNextPunishmentReasonOnceMessage(30, "doesn't feel like working");
					m->RemoveNextPraiseReason(11);
				}
				if (Registry::Rank(a_actor, "DOMActionWorking") != 3) {
					Rank(a_actor, "DOMActionWorking", 3);
					a_actor->EvaluatePackage();
					ResetPose(a_actor);
				}
			}
		}

		// --- cleaning (A 22673 CleanTheMess / 22725 CleanMess / 23371 GetNearbyContainer) -------------------------------
		RE::TESObjectREFR* NearbyContainer(RE::Actor* a_actor)
		{
			RE::TESObjectREFR* found = nullptr;
			auto*              tes = RE::TES::GetSingleton();
			for (float radius : { 500.0f, 1000.0f, 2000.0f }) {
				if (!tes || found) {
					break;
				}
				tes->ForEachReferenceInRange(a_actor, radius, [&](RE::TESObjectREFR* a_ref) {
					auto* base = a_ref ? a_ref->GetBaseObject() : nullptr;
					if (base && base->Is(RE::FormType::Container) && !a_ref->IsDynamicForm()) {
						found = a_ref;
						return RE::BSContainer::ForEachResult::kStop;
					}
					return RE::BSContainer::ForEachResult::kContinue;
				});
			}
			return found;
		}

		void CleanTheMess(RE::Actor* a_actor, Slave& a_slave)
		{
			using FT = RE::FormType;
			// the type by a roll of 0..20, the toggles of DOM_Core.clean*Toggle (A 22680)
			const int r = Mind::RandomInt(0, 20);
			FT        type = FT::Misc;
			if (r == 0 && Toggle("cleanAmmoToggle")) {
				type = FT::Ammo;
			} else if (r <= 2) {
				type = FT::Misc;  // ImpactData has no references a slave could carry; DoM's 100 / 101 deleted decals
			} else if (r == 3 && Toggle("cleanArmorsToggle")) {
				type = FT::Armor;
			} else if (r <= 6 && Toggle("cleanBooksToggle")) {
				type = FT::Book;
			} else if (r <= 9) {
				type = FT::Ingredient;
			} else if (r == 10) {
				type = FT::KeyMaster;
			} else if (r == 11 && Toggle("cleanWeaponsToggle")) {
				type = FT::Weapon;
			} else if (r == 13 && Toggle("cleanScrollsToggle")) {
				type = FT::Scroll;
			} else if (r <= 15) {
				type = FT::AlchemyItem;
			} else if (r == 16) {
				type = FT::SoulGem;
			}
			auto* tes = RE::TES::GetSingleton();
			auto* here = a_actor->GetCurrentLocation();
			auto* m = MindOf(a_actor);
			std::vector<RE::TESObjectREFR*> refs;
			for (float radius : { 1000.0f, 2000.0f, 3000.0f }) {
				if (!tes || !refs.empty()) {
					break;
				}
				tes->ForEachReferenceInRange(a_actor, radius, [&](RE::TESObjectREFR* a_ref) {
					auto* base = a_ref ? a_ref->GetBaseObject() : nullptr;
					if (base && base->Is(type) && !a_ref->IsDisabled() && a_ref->GetParentCell() && a_ref->GetCurrentLocation() == here && refs.size() < 8) {
						refs.push_back(a_ref);
					}
					return RE::BSContainer::ForEachResult::kContinue;
				});
			}
			int pose = -1;
			for (auto* ref : refs) {
				auto* base = ref->GetBaseObject();
				if (ref->IsDynamicForm()) {
					pose = 1;
					if (Toggle("cleanDeleteToggle")) {
						ref->Disable();
						ref->SetDelete(true);
					} else if (auto* container = NearbyContainer(a_actor)) {
						container->AddObjectToContainer(base, nullptr, std::max<std::int32_t>(1, ref->extraList.GetCount()), nullptr);
						ref->Disable();
						ref->SetDelete(true);
					} else {
						// DoM bug, fixed: the greed rolls used RandomInt() (0..100) where 0..1 was meant (A 22789-22841),
						// so a slave kept something only for the gold value
						const float greed = m ? m->MOD_Greed() : 0.0f;
						if (Mind::RandomFloat() * 5.0f < greed || static_cast<float>(base->GetGoldValue()) > 5.0f * (10.0f - greed)) {
							a_actor->PickUpObject(ref, std::max<std::int32_t>(1, ref->extraList.GetCount()), false, false);
						}
					}
				} else if (ref->GetEditorLocation() == here) {
					pose = std::max(pose, 0);
					Pap(ref, "MoveToMyEditorLocation");
				}
			}
			if (pose >= 0 && ActorAlias::CanIdle(a_actor)) {  // A 22864 canIdle (the getter; this file's CanIdle(a, bool) is the setter)
				Anim(a_actor, pose == 0 ? PoseFor(a_actor, "DOMPoseMalePickup", "DOMPoseFemalePickup", "idlepickup_ground", "idlepickup_ground")
										: PoseFor(a_actor, "DOMPoseMaleCleaning", "DOMPoseFemaleCleaning", "IdleLooseSweepingStart", "IdleLooseSweepingStart"));
			}
			if (m) {
				m->CheckAndRegisterKink(80, 2.0f);
			}
			(void)a_slave;
		}

		void AnimSweep(RE::Actor* a_actor)  // A 8330
		{
			if (ActorAlias::CanIdle(a_actor)) {  // A 8331 canIdle
				Anim(a_actor, PoseFor(a_actor, "DOMPoseMaleBroom", "DOMPoseFemaleBroom", "IdleLooseSweepingStart", "IdleLooseSweepingStart"));
			}
		}

		// one tick of clean_house / on_duty_clean (A 21383 / 18925)
		void CleanTick(RE::Actor* a_actor, Slave& a_slave)
		{
			if (ActorAlias::SceneBusy(a_actor) || InDialogue(a_actor)) {
				return;
			}
			auto* m = MindOf(a_actor);
			if (IsBreakingWork(a_actor)) {
				if (m) {
					m->SetNextPunishmentReasonSilent(10);
					m->RemoveNextPraiseReason(10);
				}
				if (a_slave.state == State::CleanHouse) {
					EnterWaitSandbox(a_actor);
					return;
				}
				// DoM bug, fixed: on duty, DoM called EnterWaitSandbox, which the setter refuses while on duty (A 18936):
				// the slave only takes a break from sweeping here
				Rank(a_actor, "DOMActionSweeping", 3);
				a_actor->EvaluatePackage();
				return;
			}
			if (m && m->IsWillingToClean()) {
				const int t = a_slave.timerForWork;
				if (t == 0 || t == 9) {
					if (Registry::Rank(a_actor, "DOMActionSweeping") != 1) {
						Rank(a_actor, "DOMActionSweeping", 1);
						a_actor->EvaluatePackage();
						AnimSweep(a_actor);
					}
					m->SetNextPraiseReasonSilent(10);
					m->TrainHouse(1.0f);
				} else if (t == 8 || t == 15) {
					if (Registry::Rank(a_actor, "DOMActionSweeping") != 2) {
						Rank(a_actor, "DOMActionSweeping", 2);
						a_actor->EvaluatePackage();
						ResetPose(a_actor);
					}
					// DoM bug, fixed: CleanMess returned at once unless the behaviour was clean_house (A 22745), so a
					// slave on duty to clean never picked anything up
					CleanTheMess(a_actor, a_slave);
				} else if (t == 16) {
					Rank(a_actor, "DOMActionSweeping", 3);
					a_actor->EvaluatePackage();
					ResetPose(a_actor);
				}
				if (++a_slave.timerForWork > 24) {
					a_slave.timerForWork = 0;
				} else if (Registry::Rank(a_actor, "DOMActionSweeping") == 1) {
					AnimSweep(a_actor);
				}
			} else if (Registry::Rank(a_actor, "DOMActionSweeping") != 3) {
				Rank(a_actor, "DOMActionSweeping", 3);
				a_actor->EvaluatePackage();
				ResetPose(a_actor);
			}
		}

		// --- jail (A 23292 GetNearbyJail, C 3395 isAJail) ---------------------------------------------------------------
		bool IsJail(RE::TESObjectREFR* a_ref)
		{
			auto* extra = a_ref->extraList.GetByType<RE::ExtraLocationRefType>();
			auto* kwForm = a_ref->GetBaseObject() ? a_ref->GetBaseObject()->As<RE::BGSKeywordForm>() : nullptr;
			for (const char* prop : { "CWPrisonerMarker1", "CWPrisonerMarker2", "CWPrisonerMarker3", "CWPrisonerMarker4" }) {
				auto* kw = Forms::PropAs<RE::BGSKeyword>("DOM_Core", prop);
				if (!kw) {
					continue;
				}
				if ((extra && extra->locRefType == kw) || (kwForm && kwForm->HasKeyword(kw))) {
					return true;
				}
			}
			return false;
		}

		RE::TESObjectREFR* NearbyJail(RE::Actor* a_actor, Slave& a_slave, float a_distance)
		{
			auto*              tes = RE::TES::GetSingleton();
			RE::TESObjectREFR* best = nullptr;
			float              bestDist = 1e30f;
			// DoM bug, fixed: the last-resort search switched to Misc items (A 23304, pasted from CleanMess), which can
			// never carry the prisoner marker; the radius doubles twice here instead
			for (float radius : { a_distance, a_distance * 2.0f, a_distance * 4.0f }) {
				if (!tes || best) {
					break;
				}
				tes->ForEachReferenceInRange(a_actor, radius, [&](RE::TESObjectREFR* a_ref) {
					if (a_ref && a_ref->GetFormID() != a_slave.oldJail && IsJail(a_ref)) {
						const float d = a_actor->GetPosition().GetDistance(a_ref->GetPosition());
						if (d < bestDist) {
							best = a_ref, bestDist = d;
						}
					}
					return RE::BSContainer::ForEachResult::kContinue;
				});
			}
			return best ? best : Ref(a_slave.oldJail);
		}

		void Cuffed(RE::Actor* a_actor, int a_type)  // A EnterCuffed(None, itype): back, front, crossed, boxtied, yoke, armbinder
		{
			if (a_type >= 0 && a_type <= 5 && Devices::CuffsOf(a_actor) != static_cast<Devices::Cuffs>(a_type)) {
				Devices::ToggleCuffs(a_actor, static_cast<Devices::Cuffs>(a_type));
			}
		}

		void Uncuffed(RE::Actor* a_actor)  // A ExitCuffed(None) = Anim_BoundStop
		{
			if (Devices::CuffsOf(a_actor) != Devices::Cuffs::None) {
				Devices::Uncuff(a_actor);
			}
		}

		// A 6094 EnterJailByMode: by DOMJailMode, 1 stand, 2 wait around, 3 tied up, 4..9 stand cuffed (back, front,
		// crossed, boxtied, yoke, armbinder)
		void JailByMode(RE::Actor* a_actor)
		{
			int mode = Registry::Rank(a_actor, "DOMJailMode");
			if (mode < 1) {
				mode = 1;
				Registry::SetRank(a_actor, "DOMJailMode", 1);
			}
			if (mode == 2) {
				Uncuffed(a_actor);
				Enter(a_actor, State::JailSandbox, "jail");
			} else if (mode == 3) {
				// DoM bug, fixed: EnterJailRestrained(None, None, "", "", true) put `true` into the enter pose and never
				// asked for cuffs (A 6108); she is cuffed as need_cuff meant
				Uncuffed(a_actor);
				Captivity::SetCuffs(a_actor, true);
				Enter(a_actor, State::JailRestrained, "jail, tied");
			} else if (mode >= 4 && mode <= 9) {
				Enter(a_actor, State::JailStand, "jail, cuffed");
				Cuffed(a_actor, mode - 4);
			} else {
				Uncuffed(a_actor);
				Enter(a_actor, State::JailStand, "jail");
			}
		}
	}

	// =============================================================================================== pose helpers
	std::string PoseFor(RE::Actor* a_actor, std::string_view a_maleKey, std::string_view a_femaleKey, std::string_view a_maleDefault, std::string_view a_femaleDefault)
	{
		auto*      m = MindOf(a_actor);
		const auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
		const bool male = m ? (m->actorSex % 2) == 0 : (base && base->GetSex() == RE::SEX::kMale);
		const int  index = Toggle("AlwaysRandomizeAnimations") || !m ? -1 : m->GetPersonalityIndex();
		return Animator::PoseFromList(male ? a_maleKey : a_femaleKey, index, male ? a_maleDefault : a_femaleDefault);
	}

	std::string StrugglePose(const std::string& a_pose)  // AN 2109 GetTieupStrugglePose
	{
		if (a_pose.starts_with("ZapWriPose") || a_pose.starts_with("DOMZapWriPose")) {
			// port bug, fixed 18.12: the "DOM" of DOMZapWriPoseNN was carried over, but no FNIS list declares a
			// DOMZapWriStruggleNN - DoM returns ZAP's ZapWriStruggleNN (AN 2110-2114), so tied captives never struggled
			const auto at = a_pose.find("ZapWriPose") + 10;
			return "ZapWriStruggle" + a_pose.substr(at);
		}
		static const std::pair<const char*, const char*> map[] = { { "ZazAPCAO025", "ZapXCrossStruggle01" }, { "ZapXCrossPose01", "ZapXCrossStruggle01" },
			{ "ZapXCrossPose01b", "ZapXCrossStruggle01" }, { "ZapXCrossPose02", "ZapXCrossStruggle02" }, { "ZazAPCAO051", "DOMZazAPCAO053" },
			{ "ZazAPCAO052", "DOMZazAPCAO053" }, { "ZazAPCAO055", "DOMZazAPCAO054" }, { "ZazAPCAO310", "DOMZazAPCAO311" } };
		for (const auto& [from, to] : map) {
			if (a_pose == from || a_pose == std::string("DOM") + from) {
				return to;
			}
		}
		return a_pose;
	}

	void SetPose(Slave& a_slave, const std::string& a_pose, int a_rank)  // A 7199
	{
		a_slave.nextStrugglePose.clear();
		a_slave.nextQuietPose = a_pose;
		a_slave.nextPoseId = a_rank;
	}

	void AnimPose(RE::Actor* a_actor, Slave& a_slave)  // A 18429 (Anim_PoseByString needs canAnimate, A 7855)
	{
		if (a_slave.poseId == 105 || !CanAnimate(a_actor)) {
			return;
		}
		const auto& pose = a_slave.struggling && !a_slave.strugglePose.empty() ? a_slave.strugglePose : a_slave.quietPose;
		if (!pose.empty()) {
			Calm(a_actor);
			Anim(a_actor, pose);
		}
	}

	void ResetPose(RE::Actor* a_actor)  // A 8713 Anim_IdleReset
	{
		auto* s = Find(a_actor);
		if (!a_actor || !CanAnimate(a_actor)) {
			return;
		}
		const auto st = s ? s->state : State::None;
		if (s && (HeldState(st) || st == State::Pose || st == State::Masturbate)) {
			Calm(a_actor);
			AnimPose(a_actor, *s);
			return;
		}
		auto* m = MindOf(a_actor);
		if (m && m->is_walking_on_four()) {
			Anim(a_actor, "IdleForceDefaultState");
			return;
		}
		// the bound walk of cuffed / armbound captives is Devices' (its cuff types) and Captivity's (rope cuffs)
		if (Devices::CuffsOf(a_actor) != Devices::Cuffs::None || Registry::In(a_actor, "DOMHasCuffsBack")) {
			return;
		}
		Calm(a_actor);
		Anim(a_actor, "IdleForceDefaultState");
	}

	// ================================================================================== the state machine
	void StartState(RE::Actor* a_actor, Slave& s, State a_state)
	{
		auto*      m = MindOf(a_actor);
		const auto title = m ? m->getTitle() + " " : std::string{};
		const auto name = ActorName(a_actor);
		const auto aygas = [&](bool a_on) {
			if (auto* faction = Forms::PropAs<RE::TESFaction>("DOM_Core", "AygasIgnore")) {
				a_on ? Forms::SetFaction(a_actor, faction, 1) : Forms::RemoveFaction(a_actor, faction);
			}
		};
		switch (a_state) {
		case State::WaitInBag:  // A 18747
			CanIdle(a_actor, false);
			SetRestrainedState(a_actor, true);
			Rank(a_actor, "DOMActionWaiting", 5);
			Rank(a_actor, "DOMActionInContainer", 1);
			if (m) {
				m->set_number_of_bondage(m->number_of_bondage() + 1);
				m->CheckAndRegisterKink(94, 0.5f);
			}
			Event(a_actor, "S", "InBag");
			break;
		case State::OnDuty:  // A 18855
			CanIdle(a_actor, true);
			Rank(a_actor, "DOMActionOnDuty", 1);
			aygas(true);
			MarkerAtPosition(a_actor, s);
			Notify(a_actor, name + " " + (m ? m->actorBeVerb : "is") + " on duty");
			break;
		case State::OnDutyClean:  // A 18893
			CanIdle(a_actor, true);
			Rank(a_actor, "DOMActionOnDuty", 2);
			Rank(a_actor, "DOMActionSweeping", 2);
			if (!Registry::In(a_actor, "DOMWaitMode")) {
				Rank(a_actor, "DOMWaitMode", static_cast<int>(Setting("DefaultWaitMode")));
			}
			aygas(true);
			s.timerForWork = 0;
			MarkerAtPosition(a_actor, s);
			Notify(a_actor, title + name + " will tidy up the area");
			CleanTick(a_actor, s);
			break;
		case State::OnDutyWork:  // A 19012
			CanIdle(a_actor, true);
			Rank(a_actor, "DOMActionOnDuty", 3);
			Rank(a_actor, "DOMActionWorking", 1);
			if (!Registry::In(a_actor, "DOMWaitMode")) {
				Rank(a_actor, "DOMWaitMode", static_cast<int>(Setting("DefaultWaitMode")));
			}
			aygas(true);
			if (m) {
				s.holdWeaponsSaved = m->should_hold_weapons();
				m->set_should_hold_weapons(true);
			}
			if (Registry::Rank(a_actor, "DOMWorkMode") == 1) {
				Equip(a_actor, Pick(a_actor));
			}
			s.workplace = 0;
			s.timerForWork = 0;
			Notify(a_actor, title + name + " will find work around here");
			// DoM bug, fixed: on_duty_work never looked for a workplace and then read the name of None (A 19046); it
			// runs the work loop of the work state
			WorkTick(a_actor, s);
			break;
		case State::OnDutyRestrained:  // A 19102
			CanIdle(a_actor, false);
			SetRestrainedState(a_actor, true);
			Restrained(a_actor, true);
			Rank(a_actor, "DOMActionOnDuty", 4);
			Rank(a_actor, "DOMActionTied", 5);
			aygas(true);
			MarkerAtPosition(a_actor, s);
			if (m) {
				m->CheckRestrainedKinks(s.onDutyString);
			}
			break;
		case State::OnDutyOverseer:  // A 19178
			CanIdle(a_actor, true);
			Rank(a_actor, "DOMActionOnDuty", 5);
			aygas(true);
			ForceTarget(a_actor, nullptr);
			s.timerForWork = 0;
			Notify(a_actor, title + name + " will manage the slaves around here");
			break;
		case State::FollowTrainer:  // A 19405 (the caller checked that a trainer exists: no nested behaviour change)
			CanIdle(a_actor, true);
			if (auto* trainer = ActorOf(s.trainer)) {
				ForceTarget(a_actor, trainer);
				LookAt(a_actor, trainer);
				Notify(a_actor, name + " now follows trainer " + ActorName(trainer));
			}
			Rank(a_actor, "DOMActionFollowing", 2);
			if (!Registry::In(a_actor, "DOMFollowMode")) {
				Rank(a_actor, "DOMFollowMode", static_cast<int>(Setting("DefaultFollowMode")));
			}
			break;
		case State::FollowTarget:  // A 19445
			CanIdle(a_actor, true);
			if (auto* target = ActorOf(s.target)) {
				ForceTarget(a_actor, target);
				LookAt(a_actor, target);
				Notify(a_actor, name + " " + (m ? m->actorBeVerb : "is") + " now following " + target->GetDisplayFullName());
			}
			Rank(a_actor, "DOMActionFollowing", 3);
			if (!Registry::In(a_actor, "DOMFollowMode")) {
				Rank(a_actor, "DOMFollowMode", static_cast<int>(Setting("DefaultFollowMode")));
			}
			break;
		case State::RunningAway:  // A 19511
			CanIdle(a_actor, false);
			LookAt(a_actor, nullptr);
			ForceTarget(a_actor, Owner(a_actor));
			Rank(a_actor, "DOMActionFleeing", 3);
			if (m) {
				m->SetNextPunishmentReasonForceMessage(25, "is running away!");
			}
			Event(a_actor, "S", "Runaway");
			break;
		case State::Pose:  // A 19584
			CanIdle(a_actor, false);
			LookAtTarget(a_actor, s);
			StartPose(s);
			MarkerAtPosition(a_actor, s);
			Rank(a_actor, "DOMActionPosing", s.poseId);
			if (s.poseId == 99) {
				Equip(a_actor, Torch());
			}
			AnimPose(a_actor, s);
			Notify(a_actor, name + " starts posing");
			if (m) {
				m->CheckAndRegisterKink(74, 0.5f);
			}
			break;
		case State::Masturbate:  // A 19694 (the arousal of the state is the sex layer's)
			CanIdle(a_actor, false);
			LookAtTarget(a_actor, s);
			StartPose(s);
			MarkerAtPosition(a_actor, s);
			if (s.poseId < 1000) {
				s.poseId = 1000;
			}
			Rank(a_actor, "DOMActionMasturbating", 1);
			Notify(a_actor, name + " starts masturbating");
			break;
		case State::RestrainedInFurniture:  // A 20246
		case State::PoseInFurniture:        // A 20397
		{
			const bool restrained = a_state == State::RestrainedInFurniture;
			CanIdle(a_actor, false);
			SetRestrainedState(a_actor, true);
			Restrained(a_actor, restrained);
			LookAtTarget(a_actor, s);
			Calm(a_actor);
			s.furniture = s.nextFurniture;
			auto*       furniture = Ref(s.furniture);
			std::string what = "furniture";
			if (furniture) {
				what = furniture->GetBaseObject() ? furniture->GetBaseObject()->GetName() : "furniture";
				ForceTarget(a_actor, furniture);
			} else {
				MarkerAtPosition(a_actor, s);
				ForceTarget(a_actor, Ref(s.poseMarker));
			}
			Notify(a_actor, name + " " + (m ? m->actorBeVerb : "is") + (restrained ? " being restrained in " : " sitting in ") + (furniture ? what : "a furniture"));
			// DoM bug, fixed: poseId = 2 / 3 was set before StartPose, which overwrote it with nextPoseId (A 20268 / 20426)
			s.nextPoseId = restrained ? 2 : 3;
			StartPose(s);
			if (restrained) {
				Rank(a_actor, "DOMActionTied", 4);
			} else {
				Rank(a_actor, "DOMActionPosing", 2);
			}
			SitInFurniture(a_actor, s);
			if (m && restrained) {
				m->CheckRestrainedKinks(what);
			}
			break;
		}
		case State::CleanHouse:  // A 21356
			CanIdle(a_actor, true);
			Rank(a_actor, "DOMActionSweeping", 2);
			if (!Registry::In(a_actor, "DOMWaitMode")) {
				Rank(a_actor, "DOMWaitMode", static_cast<int>(Setting("DefaultWaitMode")));
			}
			// Deviation: DOM_Equip.EquipBroom gave broom01, a property the plugin leaves empty (no broom was ever given)
			s.timerForWork = 0;
			Notify(a_actor, title + name + " will tidy up " + Util::LocationName(a_actor));
			CleanTick(a_actor, s);
			break;
		case State::Work:  // A 21956
			CanIdle(a_actor, true);
			Rank(a_actor, "DOMActionWorking", 1);
			if (!Registry::In(a_actor, "DOMWorkMode")) {
				Rank(a_actor, "DOMWorkMode", 1);
			}
			if (m) {
				s.holdWeaponsSaved = m->should_hold_weapons();
				m->set_should_hold_weapons(true);
			}
			if (Registry::Rank(a_actor, "DOMWorkMode") == 1) {
				Equip(a_actor, Pick(a_actor));
			}
			s.workplace = 0;
			s.timerForWork = 0;
			ForceTarget(a_actor, nullptr);
			Notify(a_actor, title + name + " will find work around here");
			if (auto* place = NewWorkplace(a_actor, s, 250.0f)) {
				s.workplace = place->GetFormID();
			}
			WorkTick(a_actor, s);
			break;
		case State::Guard:  // A 21456
			CanIdle(a_actor, true);
			Rank(a_actor, "DOMActionGuard", 0);
			Notify(a_actor, title + name + " will guard this area");
			break;
		case State::Travel:  // A 21484
		{
			CanIdle(a_actor, true);
			auto* camp = Ref(s.camp);
			if (!camp) {
				if (auto* marker = PlaceMarker(a_actor)) {  // A 11481 SetCamp
					s.camp = marker->GetFormID();
					s.campName = Util::LocationName(a_actor);
					Rank(a_actor, "DOMSlaverHasCamp", 1);
					camp = marker;
				}
			}
			ForceTarget(a_actor, camp);
			Rank(a_actor, "DOMActionTravel", 0);
			Notify(a_actor, title + name + " will travel to camp in " + (s.campName.empty() ? "Skyrim" : s.campName));
			break;
		}
		case State::JailStand:  // A 21535
			CanIdle(a_actor, true);
			Rank(a_actor, "DOMActionJailed", 1);
			Rank(a_actor, "DOMJailMode", 1);
			Notify(a_actor, name + " will stand in jail");
			if (m) {
				m->CheckAndRegisterKink(75, 2.0f);
			}
			break;
		case State::JailSandbox:  // A 21567 (the idle activities of SetSandboxStatus are wait_sandbox's: not repeated)
			CanIdle(a_actor, true);
			Rank(a_actor, "DOMActionJailed", 2);
			Rank(a_actor, "DOMJailMode", 2);
			Notify(a_actor, name + " will be jailed");
			if (m) {
				m->CheckAndRegisterKink(75, 2.0f);
			}
			break;
		case State::JailRestrained:  // A 21627
			CanIdle(a_actor, false);
			SetRestrainedState(a_actor, true);
			Restrained(a_actor, true);
			LookAtTarget(a_actor, s);
			Calm(a_actor);
			if (s.nextQuietPose.empty()) {
				s.nextQuietPose = TieupKneeling(a_actor);
			}
			if (s.nextStrugglePose.empty()) {
				s.nextStrugglePose = StrugglePose(s.nextQuietPose);
			}
			s.nextPoseId = 1;
			StartPose(s);
			MarkerAtPosition(a_actor, s);
			Rank(a_actor, "DOMActionJailed", 3);
			Rank(a_actor, "DOMActionTied", 3);
			Rank(a_actor, "DOMJailMode", 3);
			AnimPose(a_actor, s);
			if (m) {
				m->CheckRestrainedKinks(s.quietPose);
				m->CheckAndRegisterKink(75, 2.0f);
			}
			break;
		case State::JailTravel:  // A 21776
			CanIdle(a_actor, true);
			Rank(a_actor, "DOMActionJailed", 0);
			s.workplace = 0;
			s.timerForWork = 0;
			ForceTarget(a_actor, nullptr);
			Notify(a_actor, title + name + " will find a jail around here");
			break;
		case State::Punishing:  // A 20733
			CanIdle(a_actor, true);
			Calm(a_actor);
			Equip(a_actor, Forms::PropAs<RE::TESBoundObject>("DOM_Equip", "DOMWhip"));
			Rank(a_actor, "DOMActionPunishing", 1);
			s.trainee = 0;
			s.cycle = 0;
			Notify(a_actor, title + name + " will punish trainees");
			break;
		case State::FetchTrainee:  // A 20664
			CanIdle(a_actor, true);
			Rank(a_actor, "DOMActionPunishing", 2);
			if (auto* trainee = ActorOf(s.trainee)) {
				Notify(a_actor, title + name + " will fetch " + ActorName(trainee));
				LookAt(a_actor, trainee);
				LookAt(trainee, a_actor);
				ForceTarget(a_actor, trainee);
				if (CanMove(trainee)) {
					EnterWait(trainee);
				}
			}
			s.wait = 0;
			break;
		case State::SexTraining:
		case State::FetchSexTrainee:
		case State::TrainTrainee:
		case State::OrgyTraining:
		case State::FetchOrgyTrainees:
		case State::OrgyTrainees:
			CanIdle(a_actor, true);
			TrainingStart(a_actor, s, a_state);
			break;
		case State::PunishTrainee:  // A 20566
			CanIdle(a_actor, false);
			Rank(a_actor, "DOMActionPunishing", 3);
			s.whipped = s.trainee;
			s.cycle = 0;
			s.timerForWork = 0;
			if (auto* trainee = ActorOf(s.whipped)) {
				ForceTarget(a_actor, trainee);
				LookAt(a_actor, trainee);
				LookAt(trainee, a_actor);
				Notify(a_actor, title + name + " will punish " + ActorName(trainee));
				if (m) {
					m->CheckAndRegisterKink(101, 1.0f);
				}
			}
			break;
		default:
			break;
		}
		// the switch of the state: canMove (A 206)
		if (!HeldState(a_state)) {
			SetRestrainedState(a_actor, false);
		}
		if (m && (a_state == State::Pose || a_state == State::Masturbate || a_state == State::RestrainedInFurniture)) {
			if (a_state == State::RestrainedInFurniture) {
				m->set_number_of_bondage(m->number_of_bondage() + 1);
			}
		}
		logger::info("actor alias: {} {:08X} enters {}", name, a_actor->GetFormID(), Name(a_state));
	}

	void EndState(RE::Actor* a_actor, Slave& s, State a_state)
	{
		auto*      m = MindOf(a_actor);
		const auto aygasOff = [&] {
			if (auto* faction = Forms::PropAs<RE::TESFaction>("DOM_Core", "AygasIgnore")) {
				Forms::RemoveFaction(a_actor, faction);
			}
		};
		switch (a_state) {
		case State::WaitInBag:
			Unrank(a_actor, "DOMActionWaiting");
			Unrank(a_actor, "DOMActionInContainer");
			s.bag = 0;
			Event(a_actor, "S", "OutBag");
			break;
		case State::OnDuty:
		case State::OnDutyOverseer:
			Unrank(a_actor, "DOMActionOnDuty");
			aygasOff();
			s.onDutyString.clear();
			break;
		case State::OnDutyClean:
			Unrank(a_actor, "DOMActionOnDuty");
			Unrank(a_actor, "DOMActionSweeping");
			aygasOff();
			s.onDutyString.clear();
			break;
		case State::OnDutyWork:
		case State::Work:
			Unrank(a_actor, "DOMActionOnDuty");
			Unrank(a_actor, "DOMActionWorking");
			// DoM bug, fixed: on_duty_work's EndBehaviour kept the pickaxe and the "hold weapons" order it had changed
			// (A 19088-19099); both states give them back as work does
			if (m) {
				m->set_should_hold_weapons(s.holdWeaponsSaved);
			}
			if (Registry::Rank(a_actor, "DOMWorkMode") == 1) {
				Unequip(a_actor, Pick(a_actor));
			}
			Unrank(a_actor, "DOMWorkMode");
			if (a_state == State::OnDutyWork) {
				aygasOff();
				s.onDutyString.clear();
			}
			s.oldWorkplace = s.workplace;
			s.workplace = 0;
			s.workOre = 0;
			break;
		case State::OnDutyRestrained:
			Restrained(a_actor, false);
			Unrank(a_actor, "DOMActionOnDuty");
			Unrank(a_actor, "DOMActionTied");
			aygasOff();
			s.onDutyString.clear();
			break;
		case State::FollowTrainer:
		case State::FollowTarget:
			Unrank(a_actor, "DOMActionFollowing");
			break;
		case State::RunningAway:
			Unrank(a_actor, "DOMActionFleeing");
			break;
		case State::Pose:
			Unrank(a_actor, "DOMActionPosing");
			if (s.poseId == 99) {
				Unequip(a_actor, Torch());
			}
			break;
		case State::Masturbate:
			Unrank(a_actor, "DOMActionMasturbating");
			break;
		case State::RestrainedInFurniture:
		case State::PoseInFurniture:
			ExitTieUpSoft(a_actor);
			Unrank(a_actor, a_state == State::RestrainedInFurniture ? "DOMActionTied" : "DOMActionPosing");
			Restrained(a_actor, false);
			LeaveFurniture(a_actor, s);
			break;
		case State::CleanHouse:
			Unrank(a_actor, "DOMActionSweeping");
			break;
		case State::Guard:
			Unrank(a_actor, "DOMActionGuard");
			s.onDutyString.clear();
			break;
		case State::Travel:
			Unrank(a_actor, "DOMActionTravel");
			break;
		case State::JailStand:
		case State::JailSandbox:
		case State::JailTravel:
			Unrank(a_actor, "DOMActionJailed");
			Unrank(a_actor, "DOMActionTravel");
			if (a_state == State::JailTravel) {
				s.workplace = 0;
			}
			break;
		case State::JailRestrained:
			Unrank(a_actor, "DOMActionJailed");
			ExitTieUpSoft(a_actor);
			Unrank(a_actor, "DOMActionTied");
			Restrained(a_actor, false);
			break;
		case State::Punishing:
			Unequip(a_actor, Forms::PropAs<RE::TESBoundObject>("DOM_Equip", "DOMWhip"));
			Unrank(a_actor, "DOMActionPunishing");
			break;
		case State::FetchTrainee:
			Unrank(a_actor, "DOMActionPunishing");
			LookAt(a_actor, nullptr);
			break;
		case State::SexTraining:
		case State::FetchSexTrainee:
		case State::TrainTrainee:
		case State::OrgyTraining:
		case State::FetchOrgyTrainees:
		case State::OrgyTrainees:
			TrainingEnd(a_actor, s, a_state);
			break;
		case State::PunishTrainee:
			Unrank(a_actor, "DOMActionPunishing");
			LookAt(a_actor, nullptr);
			if (auto* trainee = ActorOf(s.whipped)) {
				Notify(a_actor, ActorName(a_actor) + " ends punishment of " + ActorName(trainee));
				if (m) {
					m->TrainAllTrainer();  // A 20653 mind.TrainTrainer
				}
			}
			s.trainee = s.whipped = 0;
			break;
		default:
			break;
		}
		s.struggling = false;
	}

	void UpdateState(RE::Actor* a_actor, Slave& s)  // OnBehaviourUpdate, every actorUpdateTimer seconds
	{
		switch (s.state) {
		case State::Pose:
		case State::Masturbate:
		case State::JailRestrained:
			// A 19620: the marker pulls her back only with DOM01.poseMoveToggle (off by default)
			if (Toggle("PoseMoveToggle") && !InDialogue(a_actor) && !ActorAlias::SceneBusy(a_actor)) {
				if (auto* marker = Ref(s.poseMarker)) {
					a_actor->MoveTo(marker);
				}
			}
			break;
		case State::JailStand:  // A 21550
			if (IsBreakingWait(a_actor)) {
				if (auto* m = MindOf(a_actor)) {
					m->SetNextPunishmentReasonForceMessage(16, "chooses to stop waiting");
				}
				Enter(a_actor, State::JailSandbox, "broke the jail wait");
			}
			break;
		case State::Punishing:  // A 20750
		{
			if (s.trainees.empty()) {
				EnterWait(a_actor);
				return;
			}
			if (ActorAlias::SceneBusy(a_actor) || InDialogue(a_actor)) {
				return;
			}
			RE::Actor* next = NextTraineeForPunishment(a_actor);  // A 22287 GetNextTraineeForPunishment (ActorTraining.cpp)
			if (next) {
				s.trainee = next->GetFormID();
				Enter(a_actor, State::FetchTrainee, "fetch a trainee");
			}
			break;
		}
		case State::FetchTrainee:  // A 20690
		{
			auto* t = ActorOf(s.trainee);
			if (!t || Trainer(t) != a_actor) {
				s.trainee = 0;
				Enter(a_actor, State::Punishing, "trainee gone");
				return;
			}
			if (a_actor->GetPosition().GetDistance(t->GetPosition()) < 100.0f) {
				Enter(a_actor, State::PunishTrainee, "trainee reached");
			} else if (++s.wait > 4) {
				a_actor->MoveTo(t);
			}
			break;
		}
		case State::PunishTrainee:  // A 20590: a stroke every second tick, done after 20
		{
			auto* t = ActorOf(s.whipped);
			if (!t || Trainer(t) != a_actor) {
				Enter(a_actor, State::Punishing, "whipped trainee gone");
				return;
			}
			if (s.cycle++ % 2 == 1) {
				Interactions::Punish(t, a_actor, "", "");
			}
			if (++s.timerForWork > 20) {
				Notify(a_actor, ActorName(a_actor) + " is done punishing " + ActorName(t));
				Enter(a_actor, State::Punishing, "done punishing");
			}
			break;
		}
		case State::SexTraining:
		case State::FetchSexTrainee:
		case State::TrainTrainee:
		case State::OrgyTraining:
		case State::FetchOrgyTrainees:
		case State::OrgyTrainees:
			TrainingUpdate(a_actor, s);
			break;
		default:
			break;
		}
	}

	namespace
	{
		void UnloadAllTrainees(RE::Actor* a_trainer);        // A 11936, below
		void EnterGuardCamp(RE::Actor* a_actor);             // A 6222, below
		void DropTraineesAndComeBack(RE::Actor* a_actor);    // A 6198, below
		constexpr float kHshTimeoutDays = 0.5f / 24.0f;      // an HSH answer not come after 30 game minutes is given up
	}

	void UpdateStateGameTime(RE::Actor* a_actor, Slave& s)
	{
		auto* m = MindOf(a_actor);
		auto* person = Registry::Find(a_actor);
		// the tied states Captivity owns: their game-time ladder (A 19831 tied, 19990 chained, 20144 restrained)
		if (s.state == State::None && person) {
			if (person->behaviour == B::Tied || person->behaviour == B::Chained || person->behaviour == B::Restrained) {
				if (s.quietPose != person->pose) {
					s.quietPose = person->pose;
					s.strugglePose = StrugglePose(person->pose);
				}
				StruggleTick(a_actor, s, true);
			}
			return;
		}
		switch (s.state) {
		case State::OnDutyClean:
		case State::CleanHouse:
			CleanTick(a_actor, s);
			break;
		case State::OnDutyWork:
		case State::Work:
			WorkTick(a_actor, s);
			break;
		case State::OnDutyRestrained:
			StruggleTick(a_actor, s, false);
			break;
		case State::OnDutyOverseer:  // A 19196
			if (s.timerForWork == 0) {
				// DoM bug, fixed: RandomInt(1, 4) == 0 never held (A 19199), so the overseer always whipped
				if (Mind::RandomInt(1, 4) == 1) {
					for (auto id : s.trainees) {
						if (auto* t = ActorOf(id)) {
							Interactions::Scold(t, a_actor, "");
						}
					}
				} else {
					for (auto id : s.trainees) {
						if (auto* t = ActorOf(id)) {
							Interactions::Punish(t, a_actor, "", "");
						}
					}
				}
			}
			if (++s.timerForWork > 24) {
				s.timerForWork = 0;
			}
			break;
		case State::FollowTrainer:  // A 19425
			// the trainer must still be one (a captive trainer or a slaver), not only exist: a slaver whose release was
			// missed would be followed as a corpse
			if (auto* trainer = ActorOf(s.trainer); !trainer || Forms::IsDeadState(trainer) || !(IsCaptive(trainer) || Slavers::IsSlaver(trainer))) {
				EnterFollowPlayer(a_actor);
			}
			break;
		case State::RunningAway:
			RunningAwayTick(a_actor, s);
			break;
		case State::Pose:          // A 19630
		case State::PoseInFurniture:  // A 20460
		{
			if (!CanAnimate(a_actor) || !m) {
				break;
			}
			const int warned = m->WillObeyBecauseWarned(15);
			if (warned > 0) {
				m->TrainPose(0.5f);
			} else if (CanMove(a_actor) || s.state == State::PoseInFurniture ? m->MakeStopPose() : false) {
				// Deviation: DoM waited 1 s here (A 19640) before the message
				m->SetNextPunishmentReasonForceMessage(15, warned == 0 ? "stops posing despite being warned" : "chooses to stop posing");
				m->RemoveNextPraiseReason(2);
				Rank(a_actor, "DOMFailedToPose", 0);
				EnterWait(a_actor);
				return;
			} else if (Mind::RandomFloat() < m->MOD_Discipline() * 0.5f) {
				m->TrainPose(0.5f);
			}
			if (!s.poseRegistered && GameDays() - s.timerForPose > Setting("PoseThreshold") / 1440.0f) {
				s.poseRegistered = true;
				m->SetNextPraiseReasonSilent(2);
			}
			if (s.state == State::PoseInFurniture) {
				SitInFurniture(a_actor, s);
			} else {
				auto* pick = RE::CrosshairPickData::GetSingleton();
				auto  ref = pick ? pick->GetActiveTarget().get() : nullptr;
				if (ref.get() != a_actor) {
					AnimPose(a_actor, s);
				}
			}
			break;
		}
		case State::Masturbate:  // A 19720 (arousal and climax are the sex layer's)
		{
			if (!CanAnimate(a_actor) || !m) {
				break;
			}
			const int warned = m->WillObeyBecauseWarned(19);
			if (warned > 0) {
				m->SendNotificationEmotion(ActorName(a_actor) + " remembers " + m->GetOwnerPossessive() + " warning and goes on with masturbating");
			} else if (CanMove(a_actor) && m->MakeStopMasturbate()) {
				m->SetNextPunishmentReasonForceMessage(19, warned == 0 ? "stops masturbating despite being warned" : "chooses to stop masturbating");
				m->RemoveNextPraiseReason(2);
				m->RemoveNextPraiseReason(19);
				EnterWait(a_actor);
				return;
			}
			if (!s.poseRegistered && GameDays() - s.timerForPose > Setting("PoseThreshold") / 1440.0f) {
				s.poseRegistered = true;
				m->SetNextPraiseReasonSilent(2);
			}
			// A 14217 ChooseMasturbateIdle(0): the next pose of the band (standing 1000, laying 2000, kneeling 3000).
			// Deviation: the climb through the list by arousal (GetNextMasturbatePoseId) belongs with the sex layer;
			// the poses here go round the list.
			const bool  male = (m->actorSex % 2) == 0;
			const int   band = s.poseId >= 3000 ? 3 : s.poseId >= 2000 ? 2 : 1;
			const char* keys[2][3] = { { "DOMMasturbateFemaleStanding", "DOMMasturbateFemaleLaying", "DOMMasturbateFemaleKneeling" },
				{ "DOMMasturbateMaleStanding", "DOMMasturbateMaleLaying", "DOMMasturbateMaleKneeling" } };
			const auto& list = Animator::List(keys[male ? 1 : 0][band - 1]);
			if (!list.empty()) {
				const int base = band * 1000;
				const int next = (s.poseId - base + 1) % static_cast<int>(list.size());
				s.poseId = base + next;
				s.quietPose = list[static_cast<std::size_t>(next)];
				AnimPose(a_actor, s);
			}
			break;
		}
		case State::RestrainedInFurniture:  // A 20304
			StruggleTick(a_actor, s, true);
			if (s.state == State::RestrainedInFurniture) {
				SitInFurniture(a_actor, s);
			}
			break;
		case State::Travel:  // A 21500
		{
			// a Home Sweet Home answer of the arrival below is awaited (DoM's call blocked this update until it returned);
			// one that never came is given up after 30 game minutes (game time: not while the game is paused) and the
			// arrival is handled again
			if (s.hshToken != 0 && GameDays() - s.hshSince < kHshTimeoutDays) {
				break;
			}
			s.hshToken = 0;
			auto* camp = Ref(s.camp);
			if (camp && Together(a_actor, camp, 150.0f)) {
				const int mode = Registry::Rank(a_actor, "DOMTravelMode");
				if (s.trainees.empty() || mode <= 0) {
					EnterWaitSandbox(a_actor);
				} else if (mode == 1) {
					Enter(a_actor, State::Punishing, "at camp: punish");
				} else if (mode == 2) {
					EnterGuardCamp(a_actor);  // A 21512 "guard slaves and join HSH camp if nearby"
				} else if (mode == 3) {
					// A 21515 EnterTrainSexTrainees (the sex training is ported, ActorTraining.cpp; the port waited here)
					Enter(a_actor, State::SexTraining, "at camp: sex training");
				} else {
					DropTraineesAndComeBack(a_actor);  // A 21516
				}
			} else {
				a_actor->EvaluatePackage();
			}
			break;
		}
		case State::JailRestrained:  // A 21673
			StruggleTick(a_actor, s, true);
			break;
		case State::JailTravel:  // A 21800
		{
			if (ActorAlias::SceneBusy(a_actor) || InDialogue(a_actor)) {
				break;
			}
			auto* jail = Ref(s.workplace);
			if (!jail) {
				jail = NearbyJail(a_actor, s, 2000.0f);
				if (!jail) {
					Notify(a_actor, ActorName(a_actor) + " could not find any suitable jail place");
					JailByMode(a_actor);  // A 21810: jailed where she is
					return;
				}
				s.workplace = jail->GetFormID();
				s.oldJail = jail->GetFormID();
				Rank(a_actor, "DOMActionTravel", 1);
				ResetPose(a_actor);
				Notify(a_actor, (m ? m->getTitle() + " " : std::string{}) + ActorName(a_actor) + " will travel to " + jail->GetDisplayFullName());
				ForceTarget(a_actor, jail);
				a_actor->EvaluatePackage();
				s.timerForWork = 0;
			}
			if (!Together(a_actor, jail, 150.0f)) {
				if (++s.timerForWork > 24) {
					a_actor->MoveTo(jail);
					s.timerForWork = 0;
				}
			} else {
				JailByMode(a_actor);  // A 6094 EnterJailByMode, on arrival
			}
			break;
		}
		default:
			break;
		}
	}

	void LoadState(RE::Actor* a_actor, Slave& s)  // OnBehaviourLoad / CellLoad / LocationChange / OnAnimationEvent
	{
		switch (s.state) {
		case State::RestrainedInFurniture:
		case State::PoseInFurniture:
			Calm(a_actor);
			SetRestrainedState(a_actor, true);
			SitInFurniture(a_actor, s);
			break;
		case State::JailRestrained:
		case State::OnDutyRestrained:
			Calm(a_actor);
			SetRestrainedState(a_actor, true);
			AnimPose(a_actor, s);
			break;
		case State::Pose:
		case State::Masturbate:
			if (s.poseMarker) {
				if (auto* marker = Ref(s.poseMarker)) {
					RE::TESObjectREFR* vehicle = marker;
					Pap(a_actor, "SetVehicle", std::move(vehicle));
				}
			}
			AnimPose(a_actor, s);
			break;
		case State::WaitInBag:
			SetRestrainedState(a_actor, true);
			break;
		default:
			break;
		}
	}

	// ======================================================================================== the Enter* wrappers
	void EnterWait(RE::Actor* a_actor) { Captivity::SetBehaviour(a_actor, B::Wait, "order: wait"); }
	void EnterWaitSandbox(RE::Actor* a_actor) { Captivity::SetBehaviour(a_actor, B::Sandbox, "order: wait and keep busy"); }
	void EnterFollowPlayer(RE::Actor* a_actor)  // A 6365
	{
		if (IsOnDuty(a_actor)) {  // A 6366: a slave on duty stays at her post ("Follow me" does not take her off)
			return;
		}
		Captivity::SetBehaviour(a_actor, B::Follow, "order: follow");
	}

	// A 6991 EnterFollowPlayerOrTrainer
	void EnterFollowPlayerOrTrainer(RE::Actor* a_actor)
	{
		auto* s = Find(a_actor);
		if (!s || IsOnDuty(a_actor)) {
			return;
		}
		if (auto* target = ActorOf(s->target)) {
			// DoM bug, fixed: a slave following her trainer kept doing so although a target was set (A 7001)
			(void)target;
			Enter(a_actor, State::FollowTarget, "follow her target");
		} else if (ActorOf(s->trainer)) {
			Enter(a_actor, State::FollowTrainer, "follow her trainer");
		} else {
			EnterFollowPlayer(a_actor);
		}
	}

	namespace
	{
		void EnterOnDuty(RE::Actor* a_actor, State a_state, const std::string& a_msg, const std::string& a_title)  // A 18804-18833
		{
			auto* s = Find(a_actor);
			if (!s) {
				return;
			}
			// DoM bug, fixed: the title and the notification were set before the setter's on-duty check (A 18804), so
			// an order given while already on duty changed the title and told so without doing anything
			if (IsOnDuty(a_actor)) {
				return;
			}
			const auto oldTitle = s->onDutyString;
			s->onDutyString = a_title;
			if (Enter(a_actor, a_state, "on duty")) {
				if (!a_msg.empty()) {
					Notify(a_actor, ActorName(a_actor) + " " + a_msg);
				}
			} else {
				s->onDutyString = oldTitle;
			}
		}

		void EnterWork(RE::Actor* a_actor, int a_mode)  // A 6257
		{
			if (IsOnDuty(a_actor)) {
				return;
			}
			if (a_mode <= 0 || a_mode >= 7) {
				a_mode = 1;
			}
			if (InState(a_actor, State::Work) && Registry::Rank(a_actor, "DOMWorkMode") == a_mode) {
				return;
			}
			if (InState(a_actor, State::Work)) {
				EnterWait(a_actor);  // the work state restarts with the new mode (EndBehaviour drops DOMWorkMode)
			}
			Registry::SetRank(a_actor, "DOMWorkMode", a_mode);
			if (Enter(a_actor, State::Work, "order: work")) {
				if (auto* m = MindOf(a_actor)) {
					m->CheckAndRegisterKink(87, 2.0f);
				}
			}
		}

		void EnterSweep(RE::Actor* a_actor)  // A 6245
		{
			if (!IsOnDuty(a_actor) && !InState(a_actor, State::CleanHouse) && Enter(a_actor, State::CleanHouse, "order: sweep")) {
				if (auto* m = MindOf(a_actor)) {
					m->CheckAndRegisterKink(80, 2.0f);
				}
			}
		}

		void EnterGuard(RE::Actor* a_actor, const std::string& a_msg, const std::string& a_title)  // A 6186 / 6235
		{
			if (IsOnDuty(a_actor)) {
				return;
			}
			auto& s = Ensure(a_actor);
			if (s.state == State::Guard) {
				Notify(a_actor, ActorName(a_actor) + " " + (MindOf(a_actor) ? MindOf(a_actor)->actorBeVerb : "is") + " already guarding");
				return;
			}
			if (Enter(a_actor, State::Guard, "order: guard")) {
				// DoM bug, fixed: EnterGuardMsg set the duty title before the state change, whose EndBehaviour could
				// clear it again (A 6235)
				s.onDutyString = a_title;
				if (!a_msg.empty()) {
					Notify(a_actor, ActorName(a_actor) + " " + a_msg);
				}
			}
		}

		// --- the Home Sweet Home camp (A 6198-6233) ------------------------------------------------------------------
		// DoM's Papyrus asked HSH and acted on the answer in one go. HSH NG answers through the VM, so the actor keeps a
		// token while the answer is out; the answer is used only if the token is still hers (no release, load or newer
		// HSH question in between) and her behaviour state is still the one she asked in (no newer order).
		std::uint32_t AskHsh(Slave& a_slave)
		{
			static std::uint32_t next = 0;
			if (++next == 0) {
				next = 1;
			}
			a_slave.hshToken = next;
			a_slave.hshSince = GameDays();
			return next;
		}

		Slave* Answered(RE::FormID a_id, std::uint32_t a_token, State a_state)
		{
			auto* a = ActorOf(a_id);
			auto* s = a && IsDomActor(a) ? Find(a) : nullptr;
			if (!s || s->hshToken != a_token) {
				return nullptr;
			}
			s->hshToken = 0;
			return s->state == a_state ? s : nullptr;
		}

		// A 6222 EnterGuardCamp: with an HSH camp in her cell, HSH's camp takes her as its guard (PAHOPortable.StandGuard ->
		// PHHSHPortableCellScript.SetGuard: "<name> is guarding this camp") and her own behaviour is left as it is (a
		// slaver arrived at camp stays in "travel" there, as in DoM, and asks again at the next update, A 21512);
		// without HSH or a camp here: EnterGuard (A 6223-6230)
		void EnterGuardCamp(RE::Actor* a_actor)
		{
			if (!CoreLib::HasHsh()) {  // A 6223 DOM01.HSHStorage == None
				EnterGuard(a_actor, "", "");
				return;
			}
			auto&            s = Ensure(a_actor);
			const auto       token = AskHsh(s);
			const RE::FormID id = a_actor->GetFormID();
			const State      state = s.state;
			CoreLib::HshCampAt(a_actor->GetParentCell(), [id, token, state](RE::BGSRefAlias* a_camp) {  // A 6227
				if (!Answered(id, token, state)) {
					return;
				}
				auto* a = ActorOf(id);
				if (!a_camp) {
					EnterGuard(a, "", "");  // A 6228-6230
					return;
				}
				logger::info("behaviour: {} {:08X} - guards the Home Sweet Home camp of her cell (StandGuard)", ActorName(a), id);
				CoreLib::HshStandGuard(a);  // A 6232
			});
		}

		// A 6198-6204 / 6207-6211: no HSH camp - the trainees are tied up and let go where they are, she comes back
		void DropTraineesHere(RE::Actor* a_actor)
		{
			SecureTraineesOf(a_actor, 0);         // A 6201 SecureTrainees
			UnloadAllTrainees(a_actor);           // A 6202
			EnterFollowPlayerOrTrainer(a_actor);  // A 6203 EnterFollow
		}

		// A 6218 HSHStorage.UnloadAllTraineesToCell(self, camp). Deviation: Home Sweet Home NG (HSH 1.33b) has no such
		// function (DoM's call was a Papyrus error there and the trainees stayed with her). The trainees are handed to
		// the camp one by one the way DoM hands a captive to HSH (C 2910 DOMToHSH: HSHFlexi.RegisterInCell), here
		// RegisterInSpecifiedCell(trainee, the camp's cell): HSH takes her out of DoM (phhshDOM.RemoveSlave ->
		// DOM_Core.ReleaseAlias, which ends the trainee link) into a house slot of the camp. One at a time: HSH refuses
		// (a notification, a normal return) while another transfer runs (PHHSH.TransferInProgress) and when no house slot
		// is free. So a running transfer is waited out before each trainee (3 s steps, at most 10 waits that game time
		// went on in); the first trainee HSH did not take otherwise (no free slot, the place not made ready) ends the
		// hand-over. The trainees left are dealt with as DoM does without a camp (A 6201-6202), then she comes back
		// (A 6219 EnterFollow).
		struct HshDrop : std::enable_shared_from_this<HshDrop>
		{
			static constexpr float kRetrySeconds = 3.0f;
			static constexpr int   kMaxWaits = 10;

			RE::FormID              trainer{ 0 }, cell{ 0 };
			std::uint32_t           token{ 0 };
			State                   state{ State::None };
			std::vector<RE::FormID> trainees;
			std::size_t             next{ 0 };
			int                     taken{ 0 }, waits{ 0 };
			float                   lastWait{ -1.0f };

			Slave* Trainer(RE::Actor*& a_actor) const
			{
				a_actor = ActorOf(trainer);
				auto* s = a_actor && IsDomActor(a_actor) ? Find(a_actor) : nullptr;
				// she left (release, death, a load) or got another order: the hand-over stops; her trainees stay with
				// her (an order) or went with her release
				return s && s->hshToken == token && s->state == state ? s : nullptr;
			}

			bool IsLeft(RE::FormID a_id) const  // still her trainee, alive and a captive
			{
				auto*       t = ActorOf(a_id);
				const auto* ts = t ? Find(t) : nullptr;
				return t && IsCaptive(t) && ts && ts->trainer == trainer && !Forms::IsDeadState(t);
			}

			void Finish(RE::Actor* a_actor, Slave& a_slave, const char* a_why)
			{
				a_slave.hshToken = 0;
				logger::info("behaviour: {} {:08X} - {} of {} trainee(s) handed to the Home Sweet Home camp ({})", ActorName(a_actor), trainer, taken,
					trainees.size(), a_why);
				DropTraineesHere(a_actor);  // the rest as without a camp, then she comes back (A 6219)
			}

			// HSH is busy with another transfer: the same trainee again in a few seconds
			bool WaitForHsh(RE::Actor* a_actor, Slave& a_slave)
			{
				const float day = GameDays();
				if (day != lastWait) {  // a wait the paused game made does not count
					lastWait = day;
					if (++waits > kMaxWaits) {
						return false;
					}
				}
				a_slave.hshSince = day;
				Later(a_actor, kRetrySeconds, [self = shared_from_this()](RE::Actor*) { self->Step(); });
				return true;
			}

			void Step()
			{
				RE::Actor* a = nullptr;
				auto*      s = Trainer(a);
				if (!s) {
					return;
				}
				while (next < trainees.size() && !IsLeft(trainees[next])) {
					++next;
				}
				if (next >= trainees.size()) {
					Finish(a, *s, "all done");
					return;
				}
				if (CoreLib::HshTransferBusy()) {
					if (!WaitForHsh(a, *s)) {
						Finish(a, *s, "Home Sweet Home stayed busy");
					}
					return;
				}
				const RE::FormID id = trainees[next];
				s->hshSince = GameDays();
				CoreLib::HshRegisterInCell(ActorOf(id), RE::TESForm::LookupByID<RE::TESObjectCELL>(cell), [self = shared_from_this(), id]() {
					RE::Actor* a2 = nullptr;
					auto*      s2 = self->Trainer(a2);
					if (!s2) {
						return;
					}
					if (!self->IsLeft(id)) {  // HSH took her (she is out of DoM now) or she is gone
						++self->taken;
						++self->next;
						self->Step();
					} else if (CoreLib::HshTransferBusy()) {  // another transfer began before ours ran: try her again
						if (!self->WaitForHsh(a2, *s2)) {
							self->Finish(a2, *s2, "Home Sweet Home stayed busy");
						}
					} else {
						self->Finish(a2, *s2, "Home Sweet Home refused one (no free slot)");  // stop at the first refusal
					}
				});
			}
		};

		// A 6198 EnterDropTraineesAndComeBack
		void DropTraineesAndComeBack(RE::Actor* a_actor)
		{
			Notify(a_actor, ActorName(a_actor) + " escorted all slaves to camp and will now come back");  // A 6199
			if (!CoreLib::HasHsh()) {  // A 6200
				DropTraineesHere(a_actor);
				return;
			}
			auto&            s = Ensure(a_actor);
			const auto       token = AskHsh(s);
			const RE::FormID id = a_actor->GetFormID();
			const State      state = s.state;
			auto*            cell = a_actor->GetParentCell();
			const RE::FormID cellID = cell ? cell->GetFormID() : 0;
			CoreLib::HshCampAt(cell, [id, token, state, cellID](RE::BGSRefAlias* a_camp) {  // A 6206
				auto* trainer = ActorOf(id);
				auto* slave = trainer && IsDomActor(trainer) ? Find(trainer) : nullptr;
				if (!slave || slave->hshToken != token) {
					return;
				}
				if (!a_camp) {  // A 6207-6211
					slave->hshToken = 0;
					if (slave->state == state) {
						DropTraineesHere(trainer);
					}
					return;
				}
				auto drop = std::make_shared<HshDrop>();
				drop->trainer = id;
				drop->cell = cellID;
				drop->token = token;
				drop->state = state;
				drop->trainees = slave->trainees;
				drop->Step();
			});
		}

		// A 6139 EnterJailTravel: the jail menu's 1..6 = stand, wait around, tied up, cuffed back, cuffed front, cuffed
		// crossed. DoM bug, fixed: DoM stored 4..6 as ranks 1..3 (imode - 3), so on arrival the cuffed choices became
		// stand / sandbox / restrained and the cuffs came off again (A 6143-6161, 6094-6136); they are the cuffed-stand
		// ranks 4..6 (back, front, crossed) here.
		void EnterJailTravel(RE::Actor* a_actor, int a_mode)
		{
			if (IsOnDuty(a_actor) || a_mode < 1 || a_mode > 9) {
				return;
			}
			Registry::SetRank(a_actor, "DOMJailMode", a_mode);
			Enter(a_actor, State::JailTravel, "order: go to jail");
			if (a_mode >= 4) {
				Cuffed(a_actor, a_mode - 4);
			}
		}

		void EnterJailByMode(RE::Actor* a_actor)  // A 6094 (direct, without the walk)
		{
			if (!IsOnDuty(a_actor)) {
				JailByMode(a_actor);
			}
		}

		void SetCamp(RE::Actor* a_actor, RE::TESObjectREFR* a_at)  // A 11481 / 11506
		{
			auto& s = Ensure(a_actor);
			DeleteRef(s.camp);
			auto* marker = PlaceMarker(a_at ? a_at : a_actor);
			if (!marker) {
				return;
			}
			s.camp = marker->GetFormID();
			Registry::SetRank(a_actor, "DOMSlaverHasCamp", 1);
			s.campName = Util::LocationName(a_actor);
			if (s.campName.empty()) {
				s.campName = "Skyrim";
			}
			auto* m = MindOf(a_actor);
			Notify(a_actor, (m ? m->getTitle() + " " : std::string{}) + ActorName(a_actor) + " sets camp in " + s.campName);
			if (s.state == State::Travel) {
				ForceTarget(a_actor, marker);
				a_actor->EvaluatePackage();
			}
		}

		void EnterGotoCamp(RE::Actor* a_actor)  // A 7096
		{
			auto& s = Ensure(a_actor);
			s.hshToken = 0;  // a new "go to camp": the answer of an older arrival (HSH camp / drop-off) is not used
			for (auto id : s.trainees) {  // GatherTrainees (A 11531) + CuffTrainees (A 11545, travelCuffsToggle)
				if (auto* t = ActorOf(id)) {
					Captivity::SetFollowMode(t, 0);
					Enter(t, State::FollowTrainer, "gathered");
					if (Toggle("travelCuffsToggle") && !Captivity::HasCuffs(t)) {
						Captivity::SetCuffs(t, true);
					}
				}
			}
			if (IsOnDuty(a_actor) || !Registry::In(a_actor, "DOMSlaverHasCamp")) {
				return;
			}
			Enter(a_actor, State::Travel, "order: go to camp");
		}

		void SetTravelMode(RE::Actor* a_actor, int a_mode)  // A 6344
		{
			if (a_mode < 0) {
				a_mode = 0;
			} else if (a_mode > 4) {
				a_mode = 1;
			}
			Registry::SetRank(a_actor, "DOMTravelMode", a_mode);
			if (auto* pending = Find(a_actor)) {
				pending->hshToken = 0;  // a new travel order: the answer of an older arrival is not used
			}
			const auto* s = Find(a_actor);
			static constexpr const char* text[] = { " will travel to camp and then wait there", " will travel to camp and punish slaves",
				" will travel to camp and guard slaves", " will travel to camp and train slaves sexually", " will escort slaves to camp and then come back" };
			Notify(a_actor, ActorName(a_actor) + text[(!s || s->trainees.empty()) ? 0 : a_mode]);
		}

		// --- the Do* pose orders (A 13882-14053): WillObey(15 "didnt_pose", facet, training), then the pose ----------
		struct PoseOrder
		{
			const char* fn;
			int         facet, training;
			const char *male, *female, *maleDefault, *femaleDefault;
			int         rank;
		};
		constexpr PoseOrder kPoses[] = {
			{ "DoDance", 21, 22, "DOMPoseDance", "DOMPoseDance", "IdleCiceroDance1", "IdleCiceroDance1", 100 },
			{ "DoMusic", 21, 22, "DOMPoseMusic", "DOMPoseMusic", "IdleLuteStart", "IdleLuteStart", 101 },
			{ "DoDrinks", 21, 22, "DOMPoseDrinks", "DOMPoseDrinks", "OffsetCarryMQ201DrinkR", "OffsetCarryMQ201DrinkR", 20 },
			{ "DoExercise", -36, 22, "DOMPoseMaleExercise", "DOMPoseFemaleExercise", "IdleCiceroDance1", "IdleCiceroDance1", 103 },
			{ "DoCute", 21, 3, "DOMPoseMaleCute", "DOMPoseFemaleCute", "IdleHandsBehindBack", "DOMWhatDoYouWishOfMe", 102 },
			{ "DoSubmissive", 21, 0, "DOMPoseMaleSubmissive", "DOMPoseFemaleSubmissive", "IdleHandsBehindBack", "IdleHandsBehindBack", 113 },
			{ "DoAssPresentation", 21, 2, "DOMPoseMaleAss", "DOMPoseFemaleAss", "DOMShowYourButt", "DOMShowYourButt", 111 },
			{ "DoBreastPresentation", 21, 2, "DOMPoseMaleBreast", "DOMPoseFemaleBreast", "DOMHandsBehindPose", "DOMLikeMyBody", 110 },
			{ "DoPussyPresentation", 21, 2, "DOMPoseMaleFront", "DOMPoseFemaleFront", "DOMArrok_MaleMasturbation_A1_S1", "DOMAroused_Idle0", 112 },
			{ "DoFlowers", 21, 22, "DOMPoseFlowers", "DOMPoseFlowers", "OffsetFlowerBasketStart", "OffsetFlowerBasketStart", 21 },
			{ "DoLight", 21, 22, "", "", "", "", 99 },
			{ "DoChair", 21, 2, "DOMPoseChair", "DOMPoseChair", "DOMIdleSeat1", "DOMIdleSeat1", 30 },
		};

		bool DoPoseOrder(RE::Actor* a_actor, RE::Actor* a_abuser, const PoseOrder& a_order, const std::string& a_explicit = {})
		{
			auto* m = MindOf(a_actor);
			if (!m || !IsDomActor(a_actor)) {  // a slave or a slaver (the slaver menu's orders, K 984 -> DOMDoOrderMenu)
				return false;
			}
			if (!m->WillObey(15, a_order.facet, a_order.training)) {
				Answer(a_actor, "No", a_abuser);
				return false;
			}
			Answer(a_actor, "Yes", a_abuser);
			auto&      s = Ensure(a_actor);
			const auto pose = !a_explicit.empty() ? a_explicit : (a_order.male[0] ? PoseFor(a_actor, a_order.male, a_order.female, a_order.maleDefault, a_order.femaleDefault) : std::string{});
			SetPose(s, pose, a_order.rank);
			if (!Enter(a_actor, State::Pose, a_order.fn)) {
				return false;
			}
			if (a_order.rank == 30) {
				// A 14142 DoChair: a chair (or straddle for DOMIdleSeat1) furniture marker as her vehicle
				DeleteRef(s.poseMarker);
				auto* furni = Forms::Get<RE::TESBoundObject>(pose == "DOMIdleSeat1" ? "DOMFurniStraddle" : "DOMFurniChair");
				if (furni) {
					if (auto ref = a_actor->PlaceObjectAtMe(furni, false)) {
						s.poseMarker = ref->GetFormID();
						RE::TESObjectREFR* vehicle = ref.get();
						Pap(a_actor, "SetVehicle", std::move(vehicle));
					}
				}
			}
			if (a_abuser) {
				Mind::TrainSkill(a_abuser, 13, 0.5f);  // DOM01.TrainSkillPersuader(abuser, 0.5)
			}
			return true;
		}

		const PoseOrder* PoseByName(std::string_view a_fn)
		{
			for (const auto& p : kPoses) {
				if (a_fn == p.fn) {
					return &p;
				}
			}
			return nullptr;
		}

		// A 14488 StartMasturbate (the sex-value training is the mind's; arousal is the sex layer's)
		void StartMasturbate(RE::Actor* a_actor, RE::Actor* a_abuser, int a_poseId)
		{
			auto* m = MindOf(a_actor);
			if (!m || IsOnDuty(a_actor)) {
				return;
			}
			auto& s = Ensure(a_actor);
			s.nextPoseId = a_poseId;
			s.nextQuietPose.clear();
			s.nextStrugglePose.clear();
			if (s.state != State::Masturbate) {
				m->SendNotificationAbuse("Forcing " + m->GetMoodNameThirdPerson() + ActorName(a_actor) + " to touch " + m->actorObjective + "self");
			}
			if (!m->WillObey(20, -15, 2, 1.0f, false)) {
				// DoM bug, fixed: in a city a refusal fell through and she masturbated anyway (A 14505)
				if (m->aa_is_in_city() && Mind::RandomFloat() < m->MOD_Naivety()) {
					m->SendNotificationOrder(ActorName(a_actor) + " refuses to do that in a public place");
				}
				Answer(a_actor, "No", a_abuser);
				m->SetNextPunishmentReasonForceMessage(20, "refuses to touch " + m->actorObjective + "self");
				return;
			}
			Answer(a_actor, "Yes", a_abuser);
			Enter(a_actor, State::Masturbate, "order: masturbate");
			m->CheckAndRegisterKink(71, 2.0f);
			if (a_abuser) {
				Mind::TrainSkill(a_abuser, 14, 0.5f);  // TrainSkillDepraver
			}
		}

		void DoMasturbate(RE::Actor* a_actor, RE::Actor* a_abuser, std::string_view a_order)  // A 14378 / 14399-14450
		{
			int band = a_order == "stand" ? 1 : a_order == "lay" ? 2 : a_order == "kneel" ? 3 : Mind::RandomInt(1, 3);
			if (a_order == "harder") {
				band = 0;
			}
			const auto* s = Find(a_actor);
			// DoM bug, fixed: EnterMasturbateStanding tested the laying range 2000..2999 (A 14433)
			if (band == 0 || (s && s->state == State::Masturbate && s->poseId / 1000 == band)) {
				if (s && s->state == State::Masturbate) {
					Answer(a_actor, "Yes", a_abuser);  // MasturbateHarder: the arousal part is the sex layer's
				}
				return;
			}
			StartMasturbate(a_actor, a_abuser, band * 1000);
		}

		// --- trainer and trainees (A 10994-11950, 22150-22200) -----------------------------------------------------
		RE::Actor* ScriptActor(C& c, std::size_t a_index)  // a DOM_Actor argument: the reference its alias holds
		{
			if (auto* alias = c.Arg<RE::BGSRefAlias*>(a_index)) {
				return alias->GetActorReference();
			}
			return c.Arg<RE::Actor*>(a_index);
		}

		RE::FormID g_actorToJoin{ 0 };  // DOM_Core.SetActorToJoin / GetActorToJoin (C 10917): the trainer being loaded

		// C 10251 SetActorToJoin / 10270 ResetDOMActorToJoin: the slaver being loaded is in DOMSlaverLoadSlave and the
		// DOM_SlaverLoadSlave global is 1 - the "Report to your new trainer!" dialogue reads both. The port kept only the
		// id, so that dialogue never showed (16.12).
		void SetSlaverLoadGlobal(float a_value)
		{
			if (auto* g = Forms::Get<RE::TESGlobal>("DOM_SlaverLoadSlave")) {
				g->value = a_value;
			}
		}

		// A trainer is a captive (a slave promoted to slave master, the farm overseer) or a recruited slaver of DOM01:
		// the thug dialogue (DOMThugLoadSlave, DOMThugListSlaves, DOMThugGatherSlaves, DOMThugSecureSlaves,
		// DOMThugRestrainSlaves, DOMThugUnloadAllSlaves) calls these DOM_Actor functions on a slaver alias, and the slave's
		// DOMThugLoadThisSlave makes the slaver her trainer (A 11003 SetTrainerFromDialogue). The port served captives
		// only, so a slaver never got trainees (19.12 "slaver trainees are not ported"). A slaver is a DoM actor with its
		// own alias state, mind and behaviour states (punish / sex-train trainees, guard, camp: RestSlavers.cpp).
		bool IsTrainerActor(RE::Actor* a_actor)
		{
			return a_actor && !Forms::IsDeadState(a_actor) && (IsCaptive(a_actor) || Slavers::IsSlaver(a_actor));
		}

		void ListTrainees(RE::Actor* a_actor);  // A 11325, below

		void SetActorToJoin(RE::Actor* a_slaver)  // C 10250
		{
			if (auto* old = ActorOf(g_actorToJoin)) {
				ListTrainees(old);                             // C 10252 _actor_to_join.ListTraineeNames()
				Registry::Remove(old, "DOMSlaverLoadSlave");  // C 10253
			}
			g_actorToJoin = a_slaver ? a_slaver->GetFormID() : 0;  // C 10255
			if (a_slaver) {
				Registry::SetRank(a_slaver, "DOMSlaverLoadSlave", 1);  // C 10256
				SetSlaverLoadGlobal(1.0f);                            // C 10257
				logger::info("trainer: {} {:08X} loads trainees (DOMSlaverLoadSlave 1)", a_slaver->GetDisplayFullName(), a_slaver->GetFormID());
			}
		}

		void ResetActorToJoin(RE::Actor* a_actor)  // C 10264 ResetActorToJoin / 10272 ResetDOMActorToJoin
		{
			if (!a_actor || a_actor->GetFormID() != g_actorToJoin) {  // C 10273
				return;
			}
			if (!Forms::IsDeadState(a_actor)) {
				ListTrainees(a_actor);  // C 10277
			}
			Registry::Remove(a_actor, "DOMSlaverLoadSlave");  // C 10279 / 10283
			g_actorToJoin = 0;                                 // C 10281
			SetSlaverLoadGlobal(0.0f);                         // C 10285
			logger::info("trainer: {} {:08X} stops loading trainees (DOMSlaverLoadSlave 0)", a_actor->GetDisplayFullName(), a_actor->GetFormID());
		}

		// a_clearing: her own BeforeClear (released or dead, A 1221 with before_clear_is_busy)
		void RemoveTrainer(RE::Actor* a_actor, bool a_clearing = false)  // A 11074
		{
			auto* s = Find(a_actor);
			if (!s || !s->trainer) {
				return;
			}
			s->trainer = 0;
			Registry::Remove(a_actor, "DOMSlaveHasTrainer");
			if (a_clearing || Forms::IsDeadState(a_actor)) {  // A 11085-11090: no message, look-at and target cleared
				LookAt(a_actor, nullptr);
				ForceTarget(a_actor, nullptr);
				return;
			}
			auto* m = MindOf(a_actor);
			Notify(a_actor, ActorName(a_actor) + " " + (m ? m->actorBeVerb : "is") + " back at " + (m ? m->GetOwnerPossessive() : "her") + " service");
			LookAt(a_actor, nullptr);
			ForceTarget(a_actor, Owner(a_actor));
		}

		void SeparateFromTrainer(RE::Actor* a_actor, bool a_clearing = false)  // A 10994
		{
			auto* s = Find(a_actor);
			if (auto* trainer = s ? ActorOf(s->trainer) : nullptr) {
				if (auto* ts = Find(trainer)) {
					std::erase(ts->trainees, a_actor->GetFormID());  // A 10999 actor_trainer.RemoveTrainee(self)
					Registry::SetRank(trainer, "DOMTraineeCount", static_cast<int>(ts->trainees.size()));
				}
			}
			RemoveTrainer(a_actor, a_clearing);
		}

		void UnloadAllTrainees(RE::Actor* a_trainer)  // A 11936 (the order bus of DOMSendEvt: the same call per trainee)
		{
			auto* s = Find(a_trainer);
			if (!s) {
				return;
			}
			for (auto id : std::vector<RE::FormID>(s->trainees)) {
				if (auto* t = ActorOf(id)) {
					SeparateFromTrainer(t);  // A 11946
				}
			}
			if (auto* again = Find(a_trainer)) {  // a trainee that pointed elsewhere (A 11189 RemoveTrainee drops it all the same)
				again->trainees.clear();
				Registry::SetRank(a_trainer, "DOMTraineeCount", 0);
			}
		}

		void GatherTrainees(RE::Actor* a_trainer)  // A 11531
		{
			const auto* s = Find(a_trainer);
			for (auto id : s ? std::vector<RE::FormID>(s->trainees) : std::vector<RE::FormID>{}) {
				if (auto* t = ActorOf(id)) {
					Captivity::SetFollowMode(t, 0);             // A 11536
					Enter(t, State::FollowTrainer, "gathered");  // A 11537 EnterFollowTrainer
					ResetPose(t);                                // A 11538 Anim_IdleReset
					LookAt(t, a_trainer);                        // A 11539
				}
			}
		}

		void SetTrainer(RE::Actor* a_actor, RE::Actor* a_trainer)  // A 11011 + 11065 AddTrainer + 11117 AddTrainee
		{
			if (!a_trainer || a_trainer == a_actor || !IsCaptive(a_actor) || !IsTrainerActor(a_trainer)) {
				return;
			}
			auto& ts = Ensure(a_trainer);
			if (ts.trainees.size() >= 128) {
				Notify(a_trainer, "Maximum number of trainees reached for " + ActorName(a_trainer));
				ResetActorToJoin(a_trainer);  // A 11097 / 11120 DOM01.ResetDOMActorToJoin(self)
				return;
			}
			auto& s = Ensure(a_actor);
			if (s.trainer != a_trainer->GetFormID()) {
				SeparateFromTrainer(a_actor);
			}
			s.trainer = a_trainer->GetFormID();
			Registry::SetRank(a_actor, "DOMSlaveHasTrainer", 1);
			if (std::ranges::find(ts.trainees, a_actor->GetFormID()) == ts.trainees.end()) {
				ts.trainees.push_back(a_actor->GetFormID());
			}
			Registry::SetRank(a_trainer, "DOMTraineeCount", static_cast<int>(ts.trainees.size()));
			logger::info("trainer: {} {:08X} now trains {} {:08X} ({} trainee(s){})", a_trainer->GetDisplayFullName(), a_trainer->GetFormID(),
				a_actor->GetDisplayFullName(), a_actor->GetFormID(), ts.trainees.size(), Slavers::IsSlaver(a_trainer) ? ", a slaver" : "");
			if (ts.trainees.size() >= 128) {
				ResetActorToJoin(a_trainer);  // A 11112 / 11135: full - the loading ends
			}
			s.target = 0;
			Enter(a_actor, State::FollowTrainer, "new trainer");
		}

		void PromoteToSlaveMaster(RE::Actor* a_actor, bool a_promote)  // A 22150 / 22177
		{
			auto* m = MindOf(a_actor);
			if (!m || !m->is_slave()) {
				return;
			}
			auto& s = Ensure(a_actor);
			s.isTrainer = a_promote;
			const char* faction = m->is_player_slave() ? "DOMPlayerSlaveFaction" : "DOMNotPlayerSlaveFaction";
			if ((Registry::Rank(a_actor, faction) == 2) == a_promote) {
				return;
			}
			if (a_promote) {
				Answer(a_actor, "Thanks", CurrentTrainer(a_actor));
				SeparateFromTrainer(a_actor);
				Registry::SetRank(a_actor, faction, 2);
			} else {
				Answer(a_actor, "Yes", CurrentTrainer(a_actor));
				UnloadAllTrainees(a_actor);  // A 22192
				EnterFollowPlayer(a_actor);
				Registry::SetRank(a_actor, faction, 1);
			}
			m->setTitleByType(m->is_slave());
		}

		void ListTrainees(RE::Actor* a_actor)  // A 11325
		{
			if (!a_actor) {
				return;
			}
			auto*       m = MindOf(a_actor);
			const bool  slave = m && m->is_slave();  // A 11332 mind.is_slave: a slave master; a slaver's mind is_slaver
			const auto  title = m ? m->getTitle() + " " : std::string{};
			auto*       s = Find(a_actor);
			std::vector<std::string> names;
			for (auto id : s ? std::vector<RE::FormID>(s->trainees) : std::vector<RE::FormID>{}) {
				auto* t = ActorOf(id);
				if (!t || !IsCaptive(t)) {  // A 11382 CheckTrainee: a trainee whose alias is empty is dropped
					if (auto* again = Find(a_actor)) {
						std::erase(again->trainees, id);
						Registry::SetRank(a_actor, "DOMTraineeCount", static_cast<int>(again->trainees.size()));
					}
					continue;
				}
				names.push_back(ActorName(t));
				if (auto& ts = Ensure(t); ts.trainer != a_actor->GetFormID()) {  // A 11388-11391 aTrainee.AddTrainer(self)
					ts.trainer = a_actor->GetFormID();
					Registry::SetRank(t, "DOMSlaveHasTrainer", 1);
					Enter(t, State::FollowTrainer, "trainer checked");
				}
			}
			if (names.empty()) {
				if (!slave) {  // A 11331-11333: a slave with no trainees says nothing
					Notify(a_actor, title + ActorName(a_actor) + " has no Trainees");
				}
				return;
			}
			std::string list = names[0];
			for (std::size_t i = 1; i < names.size(); ++i) {
				list += (i + 1 == names.size() ? " and " : ", ") + names[i];
			}
			if (s = Find(a_actor); s && !s->campName.empty()) {  // A 11358-11364
				const bool male = m ? (m->actorSex % 2) == 0 : (a_actor->GetActorBase() && a_actor->GetActorBase()->GetSex() == RE::SEX::kMale);
				list += std::string(male ? ". His" : ". Her") + " camp is in " + s->campName;
			}
			if (slave) {  // A 11365-11372
				Notify(a_actor, title + ActorName(a_actor) + (names.size() > 1 ? " trainees are " : " trainee is ") + list);
			} else {
				Notify(a_actor, title + ActorName(a_actor) + " merchandise consist of " + list);
			}
		}

		// a_mode: 0 SecureTrainees (A 11755, RestrainTrainee = tie up), 1 RestrainTraineesInFurniture (A 11787),
		// 2 ChainTrainees (A 11771, ChainTrainee 11895: a pose of DOMTiedUpChained, AN 1283 GetChainPose)
		void SecureTrainees(RE::Actor* a_actor, int a_mode)
		{
			const auto* s = Find(a_actor);
			bool        any = false;
			for (auto id : s ? s->trainees : std::vector<RE::FormID>{}) {
				auto* t = ActorOf(id);
				if (!t || !CanMove(t) || !Together(a_actor, t, 10000.0f)) {
					continue;
				}
				any = true;
				if (a_mode == 2) {
					Notify(a_actor, ActorName(a_actor) + " puts " + ActorName(t) + " in pose DOMTiedUpChained");  // A 11898
					Captivity::Restrain(t, "DOMTiedUpChained", 0, true);                                            // A 11900 EnterChained
				} else if (a_mode == 1) {
					static constexpr const char* lists[] = { "DOMTiedUpCaged", "DOMTiedUpCross", "DOMTiedUpPillory", "DOMTiedUpPost", "DOMTiedUpWheel" };
					const char* list = lists[Mind::RandomInt(0, 4)];  // AN 1389 GetFurniturePose
					Notify(a_actor, ActorName(a_actor) + " puts " + ActorName(t) + " in pose " + list);
					Captivity::Restrain(t, list, 0, false);
				} else {
					Captivity::TieUp(t, "secured by her trainer");
				}
			}
			if (any) {
				if (auto* m = MindOf(a_actor)) {
					m->CheckAndRegisterKink(103, 1.0f);
				}
			}
		}

		void PoseTrainees(RE::Actor* a_actor, const char* a_order)  // A 11604 / 11695 / 11744 (dance, display = submissive)
		{
			const auto* s = Find(a_actor);
			bool        any = false;
			for (auto id : s ? s->trainees : std::vector<RE::FormID>{}) {
				auto* t = ActorOf(id);
				if (t && CanMove(t) && !IsPosing(t)) {
					const auto* order = PoseByName(a_order);
					if (order) {
						Notify(a_actor, ActorName(a_actor) + " puts " + ActorName(t) + " in submissive pose");
						any = DoPoseOrder(t, a_actor, *order) || any;
					}
				}
			}
			if (any) {
				if (auto* m = MindOf(a_actor)) {
					m->CheckAndRegisterKink(106, 0.5f);
				}
			}
		}
	}

	bool PoseOrder(RE::Actor* a_actor, RE::Actor* a_abuser, std::string_view a_fn, const std::string& a_pose)
	{
		if (a_fn == "DoPose") {
			return DoPoseOrder(a_actor, a_abuser, *PoseByName("DoCute"), a_pose);
		}
		const auto* order = PoseByName(a_fn);
		return order && DoPoseOrder(a_actor, a_abuser, *order);
	}

	void WorkOrder(RE::Actor* a_actor, int a_mode) { a_mode == 0 ? EnterSweep(a_actor) : EnterWork(a_actor, a_mode); }

	void ResumePose(RE::Actor* a_actor)  // A 14472
	{
		auto& s = Ensure(a_actor);
		SetPose(s, s.prevQuietPose, s.prevPoseId);
		Enter(a_actor, State::Pose, "resume posing");
	}

	void ResumeMasturbate(RE::Actor* a_actor)  // A 14480
	{
		const auto& s = Ensure(a_actor);
		StartMasturbate(a_actor, CurrentTrainer(a_actor), s.prevPoseId < 1000 ? 1000 : s.prevPoseId);
	}
	void JailOrder(RE::Actor* a_actor) { EnterJailByMode(a_actor); }
	void Separate(RE::Actor* a_actor) { SeparateFromTrainer(a_actor); }

	// ================================================================================================ panel
	void PanelPose(RE::Actor* a_actor, int a_choice)  // K 2825: 0 chair, 1 light, 2 flowers, 3 drinks, 4 cute, 5 dance, 6 music
	{
		static constexpr const char* fns[] = { "DoChair", "DoLight", "DoFlowers", "DoDrinks", "DoCute", "DoDance", "DoMusic" };
		if (a_choice >= 0 && a_choice < 7) {
			DoPoseOrder(a_actor, RE::PlayerCharacter::GetSingleton(), *PoseByName(fns[a_choice]));
		}
	}

	void PanelSexyPose(RE::Actor* a_actor, int a_choice)  // K 5466: 0 submissive, 1 ass, 2 breasts, 3 pussy, 4 cute, 5 dance, 6 music
	{
		static constexpr const char* fns[] = { "DoSubmissive", "DoAssPresentation", "DoBreastPresentation", "DoPussyPresentation", "DoCute", "DoDance", "DoMusic" };
		if (a_choice >= 0 && a_choice < 7) {
			DoPoseOrder(a_actor, RE::PlayerCharacter::GetSingleton(), *PoseByName(fns[a_choice]));
		}
	}

	void PanelTask(RE::Actor* a_actor, int a_choice)  // K 1699 ShowDOMTaskMenu
	{
		if (IsOnDuty(a_actor) || a_choice < 0) {
			return;
		}
		if (a_choice == 0) {
			EnterSweep(a_actor);
		} else if (a_choice <= 6) {
			EnterWork(a_actor, a_choice);
		}
	}

	void PanelJail(RE::Actor* a_actor, int a_choice) { EnterJailTravel(a_actor, a_choice + 1); }  // K 8262

	void PanelMasturbate(RE::Actor* a_actor, int a_choice)  // K 5779
	{
		static constexpr const char* orders[] = { "stand", "kneel", "lay" };
		if (a_choice >= 0 && a_choice < 3) {
			DoMasturbate(a_actor, RE::PlayerCharacter::GetSingleton(), orders[a_choice]);
		}
	}

	void PanelGuard(RE::Actor* a_actor) { EnterGuard(a_actor, "", ""); }
	void PanelSetCamp(RE::Actor* a_actor) { SetCamp(a_actor, nullptr); }
	void PanelGoToCamp(RE::Actor* a_actor) { EnterGotoCamp(a_actor); }

	// ================================================================================================ natives
	void DefineBehaviours()
	{
		const auto A = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Actor", a_fn, std::move(a_handler)); };
		// the DOM_Actor of a slave slot or of a slaver slot: DoM's Enter* have no is_slave gate (A 6078-7096), and the thug
		// dialogue (DOMThugOrderGuard, DOMThugSetCamp, DOMThugGotoCamp*) and the slaver menus give them to a slaver
		const auto self = [](C& c) -> RE::Actor* {
			auto* actor = c.SelfActor();
			return IsDomActor(actor) ? actor : nullptr;
		};

		// --- Enter* (A 6078-7096, 18804-18840) ---
		A("EnterWork", [self](C& c) { if (auto* a = self(c)) { EnterWork(a, c.Arg<std::int32_t>(0)); } });
		A("EnterSweep", [self](C& c) { if (auto* a = self(c)) { EnterSweep(a); } });
		A("EnterGuard", [self](C& c) { if (auto* a = self(c)) { EnterGuard(a, "", ""); } });
		A("EnterGuardMsg", [self](C& c) { if (auto* a = self(c)) { EnterGuard(a, c.Arg<std::string>(0), c.Arg<std::string>(1)); } });
		A("EnterGuardCamp", [self](C& c) { if (auto* a = self(c)) { EnterGuardCamp(a); } });  // A 6222
		A("EnterGotoCamp", [self](C& c) { if (auto* a = self(c)) { EnterGotoCamp(a); } });
		A("EnterJailByMode", [self](C& c) { if (auto* a = self(c)) { EnterJailByMode(a); } });
		A("EnterJailStand", [self](C& c) { if (auto* a = self(c)) { Enter(a, State::JailStand, "order: jail"); } });
		A("EnterJailSandbox", [self](C& c) { if (auto* a = self(c)) { Enter(a, State::JailSandbox, "order: jail"); } });
		A("EnterJailTravel", [self](C& c) { if (auto* a = self(c)) { EnterJailTravel(a, c.Arg<std::int32_t>(0)); } });
		A("EnterJailRestrained", [self](C& c) {
			if (auto* a = self(c)) {
				auto& s = Ensure(a);
				s.nextQuietPose = c.Arg<std::string>(2);
				s.nextStrugglePose = c.Arg<std::string>(3);
				if (c.Arg<bool>(6)) {
					Captivity::SetCuffs(a, true);
				}
				Enter(a, State::JailRestrained, "order: jail, tied");
			}
		});
		A("EnterOnDuty", [self](C& c) { if (auto* a = self(c)) { EnterOnDuty(a, State::OnDuty, c.Arg<std::string>(0), c.Arg<std::string>(1)); } });
		A("EnterOnDutyClean", [self](C& c) { if (auto* a = self(c)) { EnterOnDuty(a, State::OnDutyClean, c.Arg<std::string>(0), c.Arg<std::string>(1)); } });
		A("EnterOnDutyWork", [self](C& c) {
			if (auto* a = self(c); a && !IsOnDuty(a)) {
				Registry::SetRank(a, "DOMWorkMode", c.Arg<std::int32_t>(2));
				EnterOnDuty(a, State::OnDutyWork, c.Arg<std::string>(0), c.Arg<std::string>(1));
			}
		});
		A("EnterOnDutyOverseer", [self](C& c) { if (auto* a = self(c)) { EnterOnDuty(a, State::OnDutyOverseer, c.Arg<std::string>(0), c.Arg<std::string>(1)); } });
		A("EnterOnDutyRestrained", [self](C& c) { if (auto* a = self(c)) { EnterOnDuty(a, State::OnDutyRestrained, c.Arg<std::string>(0), c.Arg<std::string>(1)); } });
		A("ExitOnDuty", [self](C& c) {  // A 18840: do_nothing, then follow 2 s later
			if (auto* a = self(c)) {
				Captivity::SetBehaviour(a, B::None, "off duty");
				Later(a, 2.0f, [](RE::Actor* x) { EnterFollowPlayer(x); });
			}
		});
		A("IsBehaviourOnDuty", [](C& c) { c.Return(IsOnDuty(c.SelfActor())); });
		A("EnterFollowTrainer", [self](C& c) {  // A 7026
			if (auto* a = self(c)) {
				if (IsOnDuty(a)) {
					return;
				}
				if (!ActorOf(Ensure(a).trainer)) {
					EnterWait(a);
				} else if (!InState(a, State::FollowTrainer)) {
					Ensure(a).target = 0;
					Enter(a, State::FollowTrainer, "order: follow trainer");
				}
			}
		});
		A("ExitFollowTrainer", [self](C& c) {  // A 7086
			if (auto* a = self(c); a && InState(a, State::FollowTrainer)) {
				Together(a, RE::PlayerCharacter::GetSingleton(), 3000.0f) ? EnterFollowPlayer(a) : EnterWait(a);
			}
		});
		A("EnterFollowTarget", [self](C& c) {  // A 7045
			auto* a = self(c);
			auto* target = c.Arg<RE::Actor*>(0);
			if (!a || IsOnDuty(a)) {
				return;
			}
			if (!target) {
				EnterWait(a);
			} else if (target->IsPlayerRef()) {
				EnterFollowPlayer(a);
			} else if (target == Trainer(a)) {
				Enter(a, State::FollowTrainer, "order: follow trainer");
			} else {
				auto& s = Ensure(a);
				if (s.target != target->GetFormID()) {
					s.target = target->GetFormID();
					ForceTarget(a, target);
				}
				if (!Enter(a, State::FollowTarget, "order: follow target")) {
					a->EvaluatePackage();
				}
			}
		});
		A("EnterFollowPlayerOrTrainer", [self](C& c) { if (auto* a = self(c)) { EnterFollowPlayerOrTrainer(a); } });
		A("EnterFollowPlayerIfNearby", [self](C& c) {  // A 6380
			auto* a = self(c);
			if (a && a->Is3DLoaded() && CanMove(a) && Together(a, RE::PlayerCharacter::GetSingleton(), 40000.0f)) {
				EnterFollowPlayer(a);
			}
		});
		A("EnterFollowPlayerIfPosing", [self](C& c) {  // A 6397
			auto* a = self(c);
			const auto* s = Find(a);
			if (a && s && s->state == State::Pose && s->poseId == 10 && CanMove(a)) {
				EnterFollowPlayer(a);
			}
		});
		A("EnterRestrainedInFurniture", [self](C& c) {  // A 6956: she sits down; OnSit enters the state
			auto* a = self(c);
			auto* furniture = c.Arg<RE::TESObjectREFR*>(0);
			if (!a || !furniture || IsOnDuty(a)) {
				return;
			}
			auto& s = Ensure(a);
			s.nextQuietPose = c.Arg<std::string>(1);
			s.nextStrugglePose = c.Arg<std::string>(2);
			s.nextFurniture = furniture->GetFormID();
			RE::TESObjectREFR* who = a;
			Pap(furniture, "Activate", std::move(who), true);
		});
		A("EnterPoseInFurniture", [self](C& c) {  // A 6971
			auto* a = self(c);
			auto* furniture = c.Arg<RE::TESObjectREFR*>(0);
			// DoM bug, fixed: no None check on the furniture (A 6971)
			if (!a || !furniture || IsOnDuty(a)) {
				return;
			}
			auto& s = Ensure(a);
			s.nextQuietPose = c.Arg<std::string>(1);
			s.nextStrugglePose = c.Arg<std::string>(2);
			s.nextFurniture = furniture->GetFormID();
			Pap(a, "SetDoingFavor", true);
			RE::TESObjectREFR* who = a;
			Pap(furniture, "Activate", std::move(who), true);
		});
		A("EnterRestrainedInFurnitureAlreadySitting", [self](C& c) { if (auto* a = self(c)) { Enter(a, State::RestrainedInFurniture, "sitting in a device"); } });
		A("EnterPoseInFurnitureAlreadySitting", [self](C& c) { if (auto* a = self(c)) { Enter(a, State::PoseInFurniture, "sitting"); } });
		A("SetTiedInFurniture", [self](C& c) {  // A 6923
			if (auto* a = self(c); a && c.Arg<RE::TESObjectREFR*>(0)) {
				auto& s = Ensure(a);
				s.nextFurniture = s.furniture = c.Arg<RE::TESObjectREFR*>(0)->GetFormID();
				ForceTarget(a, c.Arg<RE::TESObjectREFR*>(0));
			}
		});
		A("SetFurnitureStatus", [self](C& c) { if (auto* a = self(c)) { SitInFurniture(a, Ensure(a)); } });
		A("UnSetFurnitureStatus", [self](C& c) { if (auto* a = self(c)) { LeaveFurniture(a, Ensure(a)); } });
		for (const char* name : { "EnterMasturbateKneeling", "EnterMasturbateLaying", "EnterMasturbateStanding" }) {
			Shim::On("DOM_Actor", name, [name](C& c) {
				if (auto* a = c.SelfActor(); IsDomActor(a)) {
					const std::string_view n(name);
					DoMasturbate(a, c.Arg<RE::Actor*>(0), n.ends_with("Kneeling") ? "kneel" : n.ends_with("Laying") ? "lay" : "stand");
				}
			});
		}
		A("DoMasturbate", [self](C& c) { if (auto* a = self(c)) { DoMasturbate(a, c.Arg<RE::Actor*>(0), c.Arg<std::string>(1)); } });
		A("StartMasturbate", [self](C& c) { if (auto* a = self(c)) { StartMasturbate(a, c.Arg<RE::Actor*>(0), c.Arg<std::int32_t>(1)); } });
		A("ResumeMasturbate", [self](C& c) { if (auto* a = self(c)) { ResumeMasturbate(a); } });
		A("IsBreakingMasturbate", [self](C& c) {  // A 13734
			auto* a = self(c);
			auto* m = MindOf(a);
			c.Return(a && m && CanMove(a) && m->MakeStopMasturbate());
		});
		A("EnterPunishTrainees", [self](C& c) { if (auto* a = self(c)) { Enter(a, State::Punishing, "order: punish trainees"); } });
		A("EnterPunishTrainee", [self](C& c) {
			if (auto* a = self(c)) {
				if (auto* t = c.Arg<RE::Actor*>(0)) {
					Ensure(a).trainee = t->GetFormID();
					Enter(a, State::PunishTrainee, "order: punish trainee");
				} else {
					EnterWait(a);
				}
			}
		});
		A("EnterFetchTrainee", [self](C& c) {
			if (auto* a = self(c)) {
				if (auto* t = c.Arg<RE::Actor*>(0)) {
					Ensure(a).trainee = t->GetFormID();
					Enter(a, State::FetchTrainee, "order: fetch trainee");
				} else {
					EnterWait(a);
				}
			}
		});
		A("EnterDropTraineesAndComeBack", [self](C& c) { if (auto* a = self(c)) { DropTraineesAndComeBack(a); } });  // A 6198
		A("SetCamp", [self](C& c) { if (auto* a = self(c)) { SetCamp(a, nullptr); } });
		A("SetCampAtRef", [self](C& c) { if (auto* a = self(c)) { SetCamp(a, c.Arg<RE::TESObjectREFR*>(0)); } });
		A("SetTravelMode", [self](C& c) { if (auto* a = self(c)) { SetTravelMode(a, c.Arg<std::int32_t>(0)); } });
		A("WaitAtLeashPoint", [self](C& c) {  // A 17903 (rank 6 has no branch of its own in the package: the wait is the same)
			if (auto* a = self(c); a && CanMove(a)) {
				EnterWait(a);
			}
		});

		// --- the Do* pose orders (A 13882-14053) ---
		for (const auto& p : kPoses) {
			Shim::On("DOM_Actor", p.fn, [&p](C& c) {
				if (auto* a = c.SelfActor(); IsDomActor(a)) {
					DoPoseOrder(a, c.Arg<RE::Actor*>(0), p);
				}
			});
		}
		A("DoPose", [self](C& c) {
			if (auto* a = self(c)) {
				DoPoseOrder(a, c.Arg<RE::Actor*>(0), *PoseByName("DoCute"), c.Arg<std::string>(1));
			}
		});
		A("DoEntertain", [self](C& c) {  // A 13796
			auto*      a = self(c);
			auto*      abuser = c.Arg<RE::Actor*>(0);
			const auto order = Lower(c.Arg<std::string>(1));
			if (!a) {
				return;
			}
			static const std::pair<const char*, const char*> map[] = { { "ass", "DoAssPresentation" }, { "breasts", "DoBreastPresentation" },
				{ "pussy", "DoPussyPresentation" }, { "submissive", "DoSubmissive" }, { "cute", "DoCute" }, { "pose", "DoCute" }, { "dance", "DoDance" },
				{ "music", "DoMusic" }, { "drinks", "DoDrinks" }, { "flowers", "DoFlowers" }, { "light", "DoLight" }, { "chair", "DoChair" },
				// DoM bug, fixed: "exercise" and "sexy" were handled for strangers (K 4660) but not for slaves (A 13796)
				{ "exercise", "DoExercise" }, { "sexy", "DoSubmissive" } };
			for (const auto& [key, fn] : map) {
				if (order == key) {
					DoPoseOrder(a, abuser, *PoseByName(fn));
					return;
				}
			}
			if (order == "kneel" || order == "attention" || order == "salute") {
				Salute(a, abuser, Settings::Text(order == "kneel" ? "KneelPose" : order == "attention" ? "AttentionPose" : "SalutePose"), true);
			} else if (order == "display") {
				Display(a, abuser);
			} else if (order == "cleaning") {
				EnterSweep(a);
			} else if (order == "favor") {
				Captivity::SetBehaviour(a, B::Wait, "favour");  // A 13862 DoFavor
				Pap(a, "SetDoingFavor", true);
			} else {
				logger::info("actor alias: {} entertain order '{}' is the bathing / sex layer's or unknown", ActorName(a), order);
			}
		});
		A("DoFavor", [self](C& c) {  // A 13862
			auto* a = self(c);
			auto* m = MindOf(a);
			if (!a || Registry::In(a, "DOMHasRestrains")) {
				return;
			}
			Answer(a, m && !m->WillObey(18, -36, 4) ? "What" : "Yes", c.Arg<RE::Actor*>(0));
			Captivity::SetBehaviour(a, B::Wait, "favour");
			Pap(a, "SetDoingFavor", true);
			if (c.Arg<RE::Actor*>(0)) {
				Mind::TrainSkill(c.Arg<RE::Actor*>(0), 13, 0.5f);
			}
		});
		A("DoStandUp", [self](C& c) { if (auto* a = self(c); a && a->IsOnMount()) { Pap(a, "Dismount"); } });  // A 13773
		A("DoStandUpAndCalm", [self](C& c) {
			if (auto* a = self(c)) {
				if (a->IsOnMount()) {
					Pap(a, "Dismount");
				}
				Calm(a);
			}
		});
		A("StartPose", [self](C& c) { if (auto* a = self(c)) { StartPose(Ensure(a)); } });
		A("ResumePose", [self](C& c) { if (auto* a = self(c)) { ResumePose(a); } });
		A("SetPose", [self](C& c) { if (auto* a = self(c)) { SetPose(Ensure(a), c.Arg<std::string>(0), c.Arg<std::int32_t>(1)); } });
		A("GetPose", [](C& c) { const auto* s = Find(c.SelfActor()); c.Return(s ? s->quietPose : std::string{}); });
		A("GetStrugglePose", [](C& c) { const auto* s = Find(c.SelfActor()); c.Return(s ? s->strugglePose : std::string{}); });
		A("SetQuietPose", [self](C& c) { if (auto* a = self(c)) { Ensure(a).quietPose = c.Arg<std::string>(0); } });
		A("SetStrugglePose", [self](C& c) { if (auto* a = self(c)) { Ensure(a).strugglePose = c.Arg<std::string>(0); } });
		A("SetPoseTied", [self](C& c) {  // A 7190
			if (auto* a = self(c)) {
				auto& s = Ensure(a);
				s.nextQuietPose = c.Arg<std::string>(0);
				s.nextStrugglePose = c.Arg<std::string>(1);
				s.nextPoseId = 1;
			}
		});
		A("SetPoseStatus", [self](C& c) { if (auto* a = self(c)) { AnimPose(a, Ensure(a)); } });  // A 18389 (re-roll: see contract)
		A("Anim_Pose", [self](C& c) { if (auto* a = self(c)) { AnimPose(a, Ensure(a)); } });
		A("UnregisterPose", [self](C& c) { if (auto* a = self(c)) { UnregisterPose(a); } });
		A("IsBreakingPose", [self](C& c) {  // A 13722
			auto* a = self(c);
			auto* m = MindOf(a);
			c.Return(a && m && CanMove(a) && m->MakeStopPose());
		});
		A("SetPoseMarkerAtPosition", [self](C& c) { if (auto* a = self(c)) { MarkerAtPosition(a, Ensure(a)); } });
		A("GetBehaviourIndex", [](C& c) {  // A 18547 and the states' overrides (Descriptions.json behaviourstatus)
			static constexpr int index[] = { 0, 3, 4, 37, 40, 38, 41, 8, 9, 10, 12, 13, 17, 18, 37, 36, 29, 9, 30, 31, 32, 33, 21, 20, 19 };
			const auto           st = static_cast<std::size_t>(StateOf(c.SelfActor()));
			c.Return(static_cast<std::int32_t>(st < std::size(index) ? index[st] : 0));
		});
		A("GetBehaviourTitle", [](C& c) {
			auto*       a = c.SelfActor();
			const auto* s = Find(a);
			if (s && !s->onDutyString.empty()) {
				c.Return(s->state == State::OnDutyRestrained ? "locked in " + s->onDutyString : s->onDutyString);
			} else if (s && (s->state == State::Work || s->state == State::OnDutyWork)) {
				c.Return(WorkTitle(Registry::Rank(a, "DOMWorkMode")));
			} else {
				const auto name = StateName(a);
				c.Return(name.empty() ? std::string(Registry::Name(Registry::Find(a) ? Registry::Find(a)->behaviour : B::None)) : name);
			}
		});
		A("GetOnDutyTitle", [](C& c) { const auto* s = Find(c.SelfActor()); c.Return(s ? s->onDutyString : std::string{}); });
		A("GetWorkingPlace", [](C& c) {
			const auto* s = Find(c.SelfActor());
			c.Return(s ? RE::TESForm::LookupByID<RE::TESObjectREFR>(s->workplace) : nullptr);
		});
		A("isOreProduced", [](C& c) { c.Return(OreProduced(MindOf(c.SelfActor()), c.Arg<std::int32_t>(0))); });
		A("CleanTheMess", [self](C& c) { if (auto* a = self(c)) { CleanTheMess(a, Ensure(a)); } });
		A("Anim_Sweep", [self](C& c) { if (auto* a = self(c)) { AnimSweep(a); } });
		A("isMovingBehaviour", [](C& c) {  // A 18324
			static const std::unordered_set<std::string> moving{ "follow_player", "follow_trainer", "follow_target", "travel", "wait", "wait_sandbox",
				"wait_at_leash_point", "wait_in_bag", "jail_sandbox", "jail_stand", "jail_travel" };
			c.Return(moving.contains(c.Arg<std::string>(0)));
		});

		// --- trainer / trainees ---
		// the trainer's side: a captive or a recruited slaver (IsTrainerActor)
		const auto trainerSelf = [](C& c) -> RE::Actor* {
			auto* actor = c.SelfActor();
			return IsTrainerActor(actor) ? actor : nullptr;
		};
		A("SetTrainer", [self](C& c) { if (auto* a = self(c)) { SetTrainer(a, ScriptActor(c, 0)); } });
		A("SetTrainerFromDialogue", [self](C& c) { if (auto* a = self(c)) { SetTrainer(a, ActorOf(g_actorToJoin)); } });  // A 11003
		A("AddTrainee", [trainerSelf](C& c) { if (auto* a = trainerSelf(c)) { SetTrainer(ScriptActor(c, 0), a); } });
		A("AddTraineeFromDialogue", [trainerSelf](C& c) { if (auto* a = trainerSelf(c)) { SetTrainer(ScriptActor(c, 0), a); } });
		A("SeparateFromTrainer", [self](C& c) { if (auto* a = self(c)) { SeparateFromTrainer(a); } });
		A("RemoveTrainer", [self](C& c) { if (auto* a = self(c)) { SeparateFromTrainer(a); } });
		A("RemoveTrainee", [trainerSelf](C& c) { if (auto* t = ScriptActor(c, 0); t && trainerSelf(c)) { SeparateFromTrainer(t); } });
		A("PromoteToSlaveMaster", [self](C& c) { if (auto* a = self(c)) { PromoteToSlaveMaster(a, true); } });
		A("DemoteFromSlaveMaster", [self](C& c) { if (auto* a = self(c)) { PromoteToSlaveMaster(a, false); } });
		A("ListTraineeNames", [trainerSelf](C& c) { if (auto* a = trainerSelf(c)) { ListTrainees(a); } });              // DOMThugListSlaves
		A("LoadTrainee", [trainerSelf](C& c) { if (auto* a = trainerSelf(c)) { SetActorToJoin(a); } });                // A 11911 (DOMThugLoadSlave)
		A("UnloadAllTrainees", [trainerSelf](C& c) { if (auto* a = trainerSelf(c)) { UnloadAllTrainees(a); } });     // A 11936 (DOMThugUnloadAllSlaves)
		A("GatherTrainees", [trainerSelf](C& c) { if (auto* a = trainerSelf(c)) { GatherTrainees(a); } });           // A 11531 (DOMThugGatherSlaves)
		A("SecureTrainees", [trainerSelf](C& c) { if (auto* a = trainerSelf(c)) { SecureTrainees(a, 0); } });        // A 11755 (DOMThugSecureSlaves)
		A("RestrainTraineesInFurniture", [trainerSelf](C& c) { if (auto* a = trainerSelf(c)) { SecureTrainees(a, 1); } });  // A 11787 (DOMThugRestrainSlaves)
		A("PoseTrainees", [trainerSelf](C& c) { if (auto* a = trainerSelf(c)) { PoseTrainees(a, "DoExercise"); } });
		A("DanceTrainees", [trainerSelf](C& c) { if (auto* a = trainerSelf(c)) { PoseTrainees(a, "DoDance"); } });
		A("DisplayTrainees", [trainerSelf](C& c) { if (auto* a = trainerSelf(c)) { PoseTrainees(a, "DoSubmissive"); } });
		A("CuffTrainees", [self](C& c) {
			if (auto* a = self(c)) {
				for (const auto list = Ensure(a).trainees; auto id : list) {  // a copy: a punishment may change the list
					if (auto* t = ActorOf(id); t && !Captivity::HasCuffs(t)) {
						Captivity::SetCuffs(t, true);
					}
				}
			}
		});
		A("ScoldTrainees", [self](C& c) {
			if (auto* a = self(c)) {
				for (const auto list = Ensure(a).trainees; auto id : list) {  // a copy: a punishment may change the list
					if (auto* t = ActorOf(id)) {
						Interactions::Scold(t, a, "");
					}
				}
			}
		});
		A("WhipTrainees", [self](C& c) {
			if (auto* a = self(c)) {
				for (const auto list = Ensure(a).trainees; auto id : list) {  // a copy: a punishment may change the list
					if (auto* t = ActorOf(id)) {
						Interactions::Punish(t, a, "", "");
					}
				}
			}
		});
		A("GetTraineeCount", [](C& c) { const auto* s = Find(c.SelfActor()); c.Return(static_cast<std::int32_t>(s ? s->trainees.size() : 0)); });
		A("IsTrainee", [](C& c) {
			const auto* s = Find(c.SelfActor());
			auto*       t = ScriptActor(c, 0);
			c.Return(s && t && std::ranges::find(s->trainees, t->GetFormID()) != s->trainees.end());
		});
		A("GetActorTrainer", [](C& c) { c.Return(Trainer(c.SelfActor())); });
		A("GetCurrentTrainer", [](C& c) { c.Return(CurrentTrainer(c.SelfActor())); });
		A("GetActorTarget", [](C& c) { const auto* s = Find(c.SelfActor()); c.Return(s ? ActorOf(s->target) : nullptr); });
		A("TraineeIsBusy", [](C& c) {
			const auto* s = Find(c.SelfActor());
			auto*       t = ScriptActor(c, 0);
			c.Return(s && t && (s->trainee == t->GetFormID() || s->whipped == t->GetFormID()));
		});
		Shim::On("DOM_Core", "SetActorToJoin", [](C& c) { SetActorToJoin(ScriptActor(c, 0)); });
		// C 10265 / 10270: only the slaver being loaded is reset (the port reset whoever was asked about)
		Shim::On("DOM_Core", "ResetActorToJoin", [](C& c) { ResetActorToJoin(c.Arg<RE::Actor*>(0)); });
		Shim::On("DOM_Core", "ResetDOMActorToJoin", [](C& c) { ResetActorToJoin(ScriptActor(c, 0)); });

		// --- DOM_Keys: the orders of the menus and the dialogue that end here (K <line>) ---
		const auto K = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Keys", a_fn, std::move(a_handler)); };
		// DOMCore.GetActor: a slave or a slaver (K 984 the slaver wheel, K 641 the trainer menus on a slaver)
		const auto captive = [](C& c) -> RE::Actor* {
			auto* a = c.Arg<RE::Actor*>(0);
			return IsDomActor(a) && !InState(a, State::RunningAway) ? a : nullptr;
		};
		K("DOMDoWork", [captive](C& c) {  // K 8229
			if (auto* a = captive(c)) {
				if (!InState(a, State::Work) || Registry::Rank(a, "DOMWorkMode") != c.Arg<std::int32_t>(1)) {
					EnterWork(a, c.Arg<std::int32_t>(1));
				}
			}
		});
		K("DOMDoCleanTheMess", [captive](C& c) { if (auto* a = captive(c)) { EnterSweep(a); } });  // K 8206
		K("DOMDoJail", [captive](C& c) { if (auto* a = captive(c)) { EnterJailTravel(a, 1); } });  // K 8262 (the jail wheel: stand)
		K("DOMDoGuard", [captive](C& c) { if (auto* a = captive(c)) { EnterGuard(a, "", ""); } });  // K 10084
		K("DOMDoSetCamp", [captive](C& c) { if (auto* a = captive(c)) { SetCamp(a, nullptr); } });  // K 10024
		K("DOMDoGoToCamp", [captive](C& c) { if (auto* a = captive(c)) { EnterGotoCamp(a); } });   // K 10035 (travel wheel: wait)
		K("DOMDoFollowTarget", [captive](C& c) {
			if (auto* a = captive(c)) {
				if (auto* target = c.Arg<RE::Actor*>(1)) {
					Ensure(a).target = target->GetFormID();
					Enter(a, State::FollowTarget, "order: follow");
				}
			}
		});
		K("DOMDoEntertain", [captive](C& c) {  // K 4660 (the stranger branch is the plain idle)
			auto*      a = c.Arg<RE::Actor*>(0);
			const auto order = c.Arg<std::string>(1);
			if (!a) {
				return;
			}
			if (Lower(order) == "shower") {  // K 4660: the bath order (Bathing.cpp)
				Bathing::InteractBathing(a, RE::PlayerCharacter::GetSingleton());
				return;
			}
			if (captive(c)) {
				// sl_alias.DoEntertain(PlayerRef, type)
				auto* player = RE::PlayerCharacter::GetSingleton();
				const auto lower = Lower(order);
				for (const auto& p : kPoses) {
					std::string fn = Lower(p.fn);
					if (fn == "do" + lower || (lower == "ass" && p.rank == 111) || (lower == "breasts" && p.rank == 110) || (lower == "pussy" && p.rank == 112) ||
						(lower == "sexy" && p.rank == 113)) {
						DoPoseOrder(a, player, p);
						return;
					}
				}
				if (lower == "kneel" || lower == "attention" || lower == "salute") {
					Salute(a, player, Settings::Text(lower == "kneel" ? "KneelPose" : lower == "attention" ? "AttentionPose" : "SalutePose"), true);
				} else if (lower == "display") {
					Display(a, player);
				} else if (lower == "cleaning") {
					EnterSweep(a);
				} else if (lower == "favor") {
					Captivity::SetBehaviour(a, B::Wait, "favour");
					Pap(a, "SetDoingFavor", true);
				} else if (lower == "pose") {
					DoPoseOrder(a, player, *PoseByName("DoCute"));
				}
				return;
			}
			// a stranger: the pose as an idle (K 4700-4730), no state
			const auto lower = Lower(order);
			for (const auto& p : kPoses) {
				if (Lower(p.fn) == "do" + lower && p.male[0]) {
					Anim(a, "IdleForceDefaultState");
					Anim(a, PoseFor(a, p.male, p.female, p.maleDefault, p.femaleDefault));
					return;
				}
			}
		});
		K("DOMDoDisplay", [](C& c) { if (auto* a = c.Arg<RE::Actor*>(0)) { Display(a, RE::PlayerCharacter::GetSingleton()); } });  // K 5051
		K("DOMDoMasturbate", [captive](C& c) { if (auto* a = captive(c)) { DoMasturbate(a, RE::PlayerCharacter::GetSingleton(), c.Arg<std::string>(1)); } });
		K("DOMDoMasturbateMenu", [captive](C& c) { if (auto* a = captive(c)) { DoMasturbate(a, RE::PlayerCharacter::GetSingleton(), "random"); } });
		K("DOMDoPoseMenu", [captive](C& c) { if (auto* a = captive(c)) { PanelPose(a, Mind::RandomInt(0, 6)); } });       // the wheel itself is the panel's
		K("DOMSexyPoseMenu", [captive](C& c) { if (auto* a = captive(c)) { PanelSexyPose(a, Mind::RandomInt(0, 6)); } });
		K("DOMDoFixMe", [captive](C& c) {  // K 6637 SpecialReset: back to her behaviour, pose again
			if (auto* a = captive(c)) {
				Calm(a);
				ResetPose(a);
				if (auto* s = Find(a)) {
					LoadState(a, *s);
				}
				a->EvaluatePackage();
			}
		});
		// the trainer menus (K 8942-9060) open for a captive trainer or a slaver (CoreKeys IsDOMTrainer, K 771); these
		// orders call the trainer's DOM_Actor functions (K 10011-10222, DOMCore.GetActor finds a slaver too, C 2899)
		const auto trainerArg = [](C& c) -> RE::Actor* {
			auto* a = c.Arg<RE::Actor*>(0);
			return IsTrainerActor(a) ? a : nullptr;
		};
		K("DOMDoGatherTrainees", [trainerArg](C& c) { if (auto* a = trainerArg(c)) { GatherTrainees(a); } });  // K 10109
		K("DOMDoListTrainees", [trainerArg](C& c) { if (auto* a = trainerArg(c)) { ListTrainees(a); } });       // K 10011
		K("DOMDoUnloadTrainees", [trainerArg](C& c) { if (auto* a = trainerArg(c)) { UnloadAllTrainees(a); } });  // K 10156
		// A 22207 EnterPunishTrainees: a behaviour state of the trainer - a slave master or a slaver (the `captive` test
		// above is DOMCore.GetActor's: a slave or a slaver)
		K("DOMDoPunishTrainees", [captive](C& c) { if (auto* a = captive(c)) { Enter(a, State::Punishing, "order: punish trainees"); } });
		// Port bug, fixed: Restrain sent the tie-up and Chain the furniture; DoM: K 10222 RestrainTraineesInFurniture,
		// K 10211 ChainTrainees
		K("DOMDoRestrainTrainees", [trainerArg](C& c) { if (auto* a = trainerArg(c)) { SecureTrainees(a, 1); } });
		K("DOMDoChainTrainees", [trainerArg](C& c) { if (auto* a = trainerArg(c)) { SecureTrainees(a, 2); } });
		K("DOMDoDanceTrainees", [trainerArg](C& c) { if (auto* a = trainerArg(c)) { PoseTrainees(a, "DoDance"); } });           // K 10167
		K("DOMDoDisplayTrainees", [trainerArg](C& c) { if (auto* a = trainerArg(c)) { PoseTrainees(a, "DoSubmissive"); } });  // K 10200
		K("DOMDoKneel", [captive](C& c) { if (auto* a = captive(c)) { Salute(a, RE::PlayerCharacter::GetSingleton(), Settings::Text("KneelPose"), true); } });
		K("DOMDoAttention", [captive](C& c) { if (auto* a = captive(c)) { Salute(a, RE::PlayerCharacter::GetSingleton(), Settings::Text("AttentionPose"), true); } });
		K("DOMDoSalute", [captive](C& c) { if (auto* a = captive(c)) { Salute(a, RE::PlayerCharacter::GetSingleton(), Settings::Text("SalutePose"), true); } });
	}

	// for the leftovers port (ActorRoutes.cpp, RestSlavers.cpp): this file's trainer and on-duty entry points
	void TrainerOf(RE::Actor* a_trainee, RE::Actor* a_trainer) { SetTrainer(a_trainee, a_trainer); }
	void Untrain(RE::Actor* a_trainee) { SeparateFromTrainer(a_trainee); }
	void SecureTraineesOf(RE::Actor* a_trainer, int a_mode) { SecureTrainees(a_trainer, a_mode); }
	bool CanTrain(RE::Actor* a_actor) { return IsTrainerActor(a_actor); }

	void ReleaseLinks(RE::Actor* a_actor)  // S 491-505 / SM 420-441
	{
		if (!a_actor) {
			return;
		}
		CoreLib::ReleaseFromCart(a_actor);  // S 492 / SM 421 DOM01.ReleaseFromCart(akActor.akRef) ; Just in case
		ResetActorToJoin(a_actor);          // S 493-495 / SM 422-424: GetActorToJoin() == akActor -> ResetDOMActorToJoin
		Sex::ResetJoin(a_actor);            // S 496-504 / SM 425-433: the three sex join slots
		// S 509 / SM 441 akActor.DoClear -> BeforeClear (A 1198)
		const auto* s = Find(a_actor);
		const auto  trainees = s ? s->trainees.size() : 0;
		const bool  trained = s && s->trainer;
		UnloadAllTrainees(a_actor);          // A 1219
		SeparateFromTrainer(a_actor, true);  // A 1221 (before_clear_is_busy: no "back at her service")
		if (trainees || trained) {
			logger::info("trainer: {} {:08X} leaves - {} trainee(s) back to their owner{}", a_actor->GetDisplayFullName(), a_actor->GetFormID(), trainees,
				trained ? ", parted from her trainer" : "");
		}
	}

	void RestoreActorToJoin()  // C 10917 _actor_to_join: a script variable the save kept; here the DOMSlaverLoadSlave rank is
	{
		g_actorToJoin = 0;
		std::vector<RE::Actor*> candidates = Slavers::All();
		for (auto id : Registry::Captives()) {
			if (auto* a = ActorOf(id)) {
				candidates.push_back(a);
			}
		}
		for (auto* a : candidates) {
			if (!Registry::In(a, "DOMSlaverLoadSlave")) {
				continue;
			}
			if (!g_actorToJoin && IsTrainerActor(a)) {
				g_actorToJoin = a->GetFormID();
			} else {
				Registry::Remove(a, "DOMSlaverLoadSlave");  // a second (or dead) one: only one actor loads at a time (C 10253)
			}
		}
		SetSlaverLoadGlobal(g_actorToJoin ? 1.0f : 0.0f);  // the global and the rank stay together (C 10257 / 10285)
		if (auto* a = ActorOf(g_actorToJoin)) {
			logger::info("trainer: {} {:08X} still loads trainees (DOMSlaverLoadSlave)", a->GetDisplayFullName(), a->GetFormID());
		}
	}
	void PoseTraineesOf(RE::Actor* a_trainer, const char* a_order) { PoseTrainees(a_trainer, a_order); }
	void OnDutyOrder(RE::Actor* a_actor, int a_kind, const std::string& a_msg, const std::string& a_title, int a_workMode)
	{
		if (!IsCaptive(a_actor) || (a_kind == 1 && IsOnDuty(a_actor))) {
			return;
		}
		if (a_kind == 1) {
			Registry::SetRank(a_actor, "DOMWorkMode", a_workMode);
		}
		EnterOnDuty(a_actor, a_kind == 1 ? State::OnDutyWork : a_kind == 2 ? State::OnDutyOverseer : State::OnDuty, a_msg, a_title);
	}
}

// DOM_Core.GetActorToJoin (C 10260) for CoreFamily.cpp: the actor DOM_Core.SetActorToJoin keeps above
namespace CoD::ActorAlias
{
	RE::Actor* ActorToJoin() { return ActorOf(g_actorToJoin); }
}
