#include "ActorInternal.h"
#include "RestInternal.h"

#include "Capture.h"
#include "Captivity.h"
#include "Forms.h"
#include "Pah.h"
#include "Personality.h"
#include "Settings.h"
#include "Util.h"
#include "Vm.h"

// DOM_SlaverManager (SM <line>): the roster of recruited slavers ("thugs") in the slaver aliases of DOM01
// (DOM_SlaverManager.actorAliases / targetAliases). The roster is read from the aliases themselves (the game saves
// who is in them), nothing is kept on the side. Recruiting keeps the same NPC (this port never clones). A recruited
// slaver follows the player through the slaver alias's own package (DOMActionFollowing 1, the target alias on the
// player). What a slaver does beyond that - the DOM_Actor orders of the thug dialogue (wait, guard, camp, punish, sex
// training), its mind - is not ported: those DOM_Actor natives serve captives only (PORT-NOTES-rest.md).
// Also here: the fragment scripts with natives of DOMFarmhands.esp (the Creation Club farm), SBCDOMEnslave
// (DOMSBC.esp), the recruit perk.
namespace CoD::Rest::Detail
{
	using namespace CoD::ActorAlias;

	namespace
	{
		constexpr const char* kManager = "DOM_SlaverManager";

		RE::BGSRefAlias* AliasById(RE::TESQuest* a_quest, std::int32_t a_id)
		{
			if (!a_quest || a_id < 0) {
				return nullptr;
			}
			for (auto* alias : a_quest->aliases) {
				if (alias && static_cast<std::int32_t>(alias->aliasID) == a_id && alias->GetVMTypeID() == RE::BGSRefAlias::VMTYPEID) {
					return static_cast<RE::BGSRefAlias*>(alias);
				}
			}
			return nullptr;
		}

		struct Roster
		{
			RE::TESQuest*             quest{ nullptr };
			std::vector<std::int32_t> slots, targets;
		};
		const Roster& Slots()
		{
			static Roster r;
			if (!r.quest) {
				r.quest = Forms::Home(kManager);
				r.slots = Forms::PropAliasIDs(kManager, "actorAliases");
				r.targets = Forms::PropAliasIDs(kManager, "targetAliases");
			}
			return r;
		}

		int SlotOf(RE::Actor* a_actor)  // SM 145 GetAliasIndex
		{
			const auto& r = Slots();
			for (std::size_t i = 0; a_actor && i < r.slots.size(); ++i) {
				if (auto* alias = AliasById(r.quest, r.slots[i]); alias && alias->GetActorReference() == a_actor) {
					return static_cast<int>(i);
				}
			}
			return -1;
		}

		RE::BSTSmartPointer<RE::BSScript::Object> SlotScript(int a_slot)
		{
			RE::BSTSmartPointer<RE::BSScript::Object> object;
			const auto&                               r = Slots();
			auto*                                     vm = Vm::Get();
			auto*                                     alias = a_slot >= 0 && a_slot < static_cast<int>(r.slots.size()) ? AliasById(r.quest, r.slots[static_cast<std::size_t>(a_slot)]) : nullptr;
			if (vm && alias) {
				if (auto* policy = vm->GetObjectHandlePolicy()) {
					vm->FindBoundObject(policy->GetHandleForObject(RE::BGSRefAlias::VMTYPEID, alias), "DOM_Actor", object);
				}
			}
			return object;
		}

		RE::TESFaction* Fac(std::string_view a_editorID) { return Forms::Get<RE::TESFaction>(a_editorID); }
		RE::TESFaction* ManagerFac(std::string_view a_property) { return Forms::PropAs<RE::TESFaction>(kManager, a_property); }

		void MakePlayerFriend(RE::Actor* a_actor)  // SM 190 MakeActorPlayerFriend
		{
			auto* player = Player();
			if (!a_actor || !player) {
				return;
			}
			if (RelationshipRank(a_actor, player) < 0) {
				RE::Actor* p = player;
				Pap(a_actor, "SetRelationshipRank", std::move(p), std::int32_t{ 0 });
			}
			Pap(a_actor, "IgnoreFriendlyHits", true);
			for (auto* f : { ManagerFac("DOMActorFaction"), ManagerFac("DunPlayerAllyFaction") }) {
				if (f) {
					Forms::SetFaction(a_actor, f, 0);
				}
			}
		}

		bool Refused(RE::Actor* a_actor)  // SM 201-239: who cannot be recruited
		{
			auto* being = ManagerFac("DOMBeingCaptured");
			if (!a_actor || (being && Forms::FactionRank(a_actor, being).value_or(-1) == 1)) {
				return true;
			}
			const auto in = [a_actor](RE::TESFaction* f) { return f && Forms::InFaction(a_actor, f); };
			auto*      current = ManagerFac("CurrentFollowerFaction");
			const bool refused = in(ManagerFac("DOMActorExcludedFaction")) || in(Forms::PropAs<RE::TESFaction>("DOM_Core", "DOMActorInTransfer")) ||
			                     in(ManagerFac("PlayerFollowerFaction")) || (current && Forms::FactionRank(a_actor, current).value_or(-1) >= 0) ||
			                     in(ManagerFac("DOMActorFaction")) || Pah::IsPlayerSlave(a_actor) || in(Forms::PropAs<RE::TESFaction>("DOM_Core", "HshHouseSlaveFaction")) ||
			                     in(Forms::PropAs<RE::TESFaction>("DOM_Core", "AygasSlaveTypeFaction"));
			if (refused && being) {
				Forms::RemoveFaction(a_actor, being);
			}
			return refused;
		}

		bool AddSlaver(RE::Actor* a_actor)  // SM 280 AddActor
		{
			if (!a_actor || a_actor->IsChild()) {
				return false;
			}
			auto* current = ManagerFac("CurrentFollowerFaction");
			auto* pf = ManagerFac("PlayerFollowerFaction");
			if ((pf && Forms::InFaction(a_actor, pf)) || (current && Forms::FactionRank(a_actor, current).value_or(-1) >= 0)) {
				CoD::Notify("You can not recruit a follower");
				return false;
			}
			if (SlotOf(a_actor) >= 0) {
				return false;  // already at your service
			}
			const auto& r = Slots();
			int         slot = -1;
			for (std::size_t i = 0; i < r.slots.size(); ++i) {
				if (auto* alias = AliasById(r.quest, r.slots[i]); alias && !alias->GetActorReference()) {
					slot = static_cast<int>(i);
					break;
				}
			}
			if (slot < 0 || !r.quest) {
				CoD::Notify("You have reached your maximum number of slavers");
				return false;
			}
			if (Registry::IsCaptive(a_actor)) {  // SM 302: a slave is promoted to slaver - first set free
				Captivity::Release(a_actor, "promoted to slaver");
			}
			Pap(a_actor, "AllowPCDialogue", false);
			Pap(a_actor, "ClearLookAt");
			Pap(a_actor, "AllowBleedoutDialogue", false);
			if (auto* f = ManagerFac("DOMActorFaction")) {
				Forms::SetFaction(a_actor, f, 1);
			}
			if (auto* f = ManagerFac("DOMBeingCaptured")) {
				Forms::RemoveFaction(a_actor, f);
			}
			r.quest->ForceRefIntoAlias(static_cast<std::uint32_t>(r.slots[static_cast<std::size_t>(slot)]), a_actor);
			if (static_cast<std::size_t>(slot) < r.targets.size()) {
				r.quest->ForceRefIntoAlias(static_cast<std::uint32_t>(r.targets[static_cast<std::size_t>(slot)]), Player());
			}
			// SetInitialBehaviour: a new slaver follows the player (the alias package's follow branch)
			Registry::SetRank(a_actor, "DOMActionFollowing", 1);
			if (auto* f = ManagerFac("DOMAliasIndexFaction")) {
				Forms::SetFaction(a_actor, f, slot);
			}
			Personality::Ensure(a_actor);
			logger::info("slavers: {} {:08X} recruited into slaver slot {} (follows the player)", a_actor->GetDisplayFullName(), a_actor->GetFormID(), slot);
			return true;
		}

		void ReleaseSlaver(RE::Actor* a_actor)  // SM 337 ReleaseActor / 349 ReleaseAlias
		{
			const int slot = SlotOf(a_actor);
			if (slot < 0) {
				return;
			}
			const auto& r = Slots();
			if (auto* alias = AliasById(r.quest, r.slots[static_cast<std::size_t>(slot)]); alias) {
				auto* vm = Vm::Get();
				auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
				if (vm && policy) {  // ReferenceAlias.Clear (DoClear)
					RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
					vm->DispatchMethodCall(policy->GetHandleForObject(RE::BGSRefAlias::VMTYPEID, alias), "ReferenceAlias", "Clear", RE::MakeFunctionArguments(), none);
				}
			}
			Registry::Remove(a_actor, "DOMActionFollowing");
			if (auto* f = ManagerFac("DOMActorFaction")) {
				Forms::RemoveFaction(a_actor, f);
			}
			if (auto* g = Forms::PropAs<RE::TESGlobal>("DOM_Core", "DOM_SlaverLoadSlave")) {
				g->value = 0.0f;
			}
			logger::info("slavers: {} {:08X} released from slaver slot {}", a_actor->GetDisplayFullName(), a_actor->GetFormID(), slot);
		}

		// the owning quest's script of a dialogue fragment (self.GetOwningQuest() as <class>)
		RE::TESQuest* OwningQuest(C& c)
		{
			auto* info = c.Self<RE::TESTopicInfo*>();
			return info && info->parentTopic ? info->parentTopic->ownerQuest : nullptr;
		}

		RE::Actor* FarmAlias(RE::TESQuest* a_quest, const char* a_property)  // myScript.Alias_<x>.GetActorRef()
		{
			auto* v = a_quest ? Vm::Property(a_quest, "ccvsvsse004_farmmodmanagerscript", a_property) : nullptr;
			auto* alias = v ? v->Unpack<RE::BGSRefAlias*>() : nullptr;
			return alias ? alias->GetActorReference() : nullptr;
		}

		void Farm(RE::TESQuest* a_quest, const char* a_function, RE::Actor* a_actor, bool a_flag)
		{
			if (a_quest) {
				Vm::CallMethod(a_quest, "ccvsvsse004_farmmodmanagerscript", a_function, Vm::Callback{}, a_actor, a_flag);
			}
		}

		// SBCDOMEnslave Finalize (SBC 41): the SBC captive becomes a DoM slave
		void SbcFinalize(RE::Actor* a_target)
		{
			auto* player = Player();
			if (!a_target || !player) {
				return;
			}
			if (auto* sbc = Forms::Prop("SBCDOMEnslave", "SBCMain")) {
				Vm::CallMethod(sbc, "SBC_Library", "SBCCaptiveFollowPlayer", Vm::Callback{}, a_target, false);
			}
			CoD::Notify("Enslaving to DOM");
			if (auto* worn = a_target->GetWornArmor(static_cast<RE::BGSBipedObjectForm::BipedObjectSlot>(0x8000))) {  // slot 45: the SBC cuffs
				a_target->RemoveItem(worn, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
			}
			if (auto* cuffs = Forms::PropAs<RE::TESBoundObject>("SBCDOMEnslave", "SBC_cuffsSetPadded_Black01")) {
				player->AddObjectToContainer(cuffs, nullptr, 1, nullptr);
			}
			Captivity::Bind(a_target);
			if (!Captivity::Enslave(a_target, Capture::How::Unconscious)) {  // DOM02.Capture(akTarget, "")
				logger::info("slavers: SBC captive {} {:08X} could not be enslaved", a_target->GetDisplayFullName(), a_target->GetFormID());
				return;
			}
			if (auto* m = MindOf(a_target)) {
				m->TrainRespect(20.0f);  // respect boost of a tied-up capture
			}
		}

		void SbcEnslave(RE::Actor* a_target)  // SBC 23 SBCtoDOMEnslave
		{
			auto* player = Player();
			auto* filled = Forms::PropAs<RE::TESBoundObject>("SBCDOMEnslave", "SoulGemBlackFilled");
			auto* empty = Forms::PropAs<RE::TESBoundObject>("SBCDOMEnslave", "SoulGemBlack");
			auto* msg = Forms::PropAs<RE::BGSMessage>("SBCDOMEnslave", "SBC_DOMOptionsMSG");
			auto* being = Forms::PropAs<RE::TESFaction>("SBCDOMEnslave", "DOMBeingCaptured");
			if (!a_target || !player || (being && Forms::InFaction(a_target, being))) {
				return;
			}
			const auto count = [player](RE::TESBoundObject* o) {
				if (!o) {
					return 0;
				}
				const auto counts = player->GetInventoryCounts([o](RE::TESBoundObject& x) { return &x == o; });
				const auto it = counts.find(o);
				return it == counts.end() ? 0 : it->second;
			};
			// Deviation: DoM also accepted Azura's Black Star, after a test that spawned a bandit to trap its soul
			// (CheckBlackStarEmpty, SBC 63) - and asked "GetItemCount(DA01SoulGemBlackStar) >= 0", true without the
			// Black Star (DoM bug, fixed: it ran the spawning test for every player). Here a filled black soul gem pays.
			if (count(filled) <= 0) {
				RE::DebugMessageBox("You lack a Black Soul to power the transition.");
				return;
			}
			const auto id = a_target->GetFormID();
			const auto confirm = [id, filled, empty](RE::BSScript::Variable a_button) {
				auto* t = ActorOf(id);
				auto* p = Player();
				if (!t || !p || (a_button.IsInt() && a_button.GetSInt() == 1)) {
					return;
				}
				p->RemoveItem(filled, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
				if (empty) {
					p->AddObjectToContainer(empty, nullptr, 1, nullptr);
				}
				SbcFinalize(t);
			};
			if (msg) {
				Vm::CallNative(msg, "Show", Vm::OnResult(confirm), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
			} else {
				RE::BSScript::Variable yes;
				yes.SetSInt(0);
				confirm(yes);
			}
		}
	}

	void InstallSlavers()
	{
		const auto& r = Slots();
		logger::info("slavers: {} slaver slot(s) in {}", r.slots.size(), r.quest ? r.quest->GetFormEditorID() : "(no DOM_SlaverManager quest)");
	}

	void OnGameSlavers()
	{
		auto* player = Player();
		auto* perk = Forms::PropAs<RE::BGSPerk>("DOM_Core", "DOMRecruitPerk");
		if (player && perk) {  // DOM_Core.RegisterPerks 2710
			const bool want = Settings::Bool("HasRecruitPerk");
			if (want && !player->HasPerk(perk)) {
				player->AddPerk(perk);
				logger::info("player: perk DOMRecruitPerk added");
			} else if (!want && player->HasPerk(perk)) {
				player->RemovePerk(perk);
			}
		}
	}

	void DefineSlavers()
	{
		const auto S = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_SlaverManager", a_fn, std::move(a_handler)); };
		S("Recruit", [](C& c) { c.ReturnScript(SlotScript(SlotOf(Slavers::Recruit(c.Arg<RE::Actor*>(0))))); });
		S("AddActor", [](C& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			c.ReturnScript(Slavers::Add(a) ? SlotScript(SlotOf(a)) : nullptr);
		});
		S("ReleaseActor", [](C& c) { Slavers::Release(c.Arg<RE::Actor*>(0)); });
		S("ReleaseAlias", [](C& c) {
			if (auto* alias = c.Arg<RE::BGSRefAlias*>(0)) {
				Slavers::Release(alias->GetActorReference());
			}
		});
		S("GetActor", [](C& c) { c.ReturnScript(SlotScript(SlotOf(c.Arg<RE::Actor*>(0)))); });
		S("GetActorByIndex", [](C& c) {
			const auto all = Slavers::All();
			const int  i = c.Arg<std::int32_t>(0);
			c.ReturnScript(i >= 0 && i < static_cast<int>(all.size()) ? SlotScript(SlotOf(all[static_cast<std::size_t>(i)])) : nullptr);
		});
		S("GetActorCount", [](C& c) { c.Return(static_cast<std::int32_t>(Slavers::All().size())); });
		S("GetMaxActorCount", [](C& c) { c.Return(static_cast<std::int32_t>(Slots().slots.size())); });
		S("GetActorIndex", [](C& c) {
			const auto all = Slavers::All();
			const auto it = std::ranges::find(all, c.Arg<RE::Actor*>(0));
			c.Return(it == all.end() ? std::int32_t{ -1 } : static_cast<std::int32_t>(it - all.begin()));
		});
		S("GetAliasIndex", [](C& c) { c.Return(static_cast<std::int32_t>(SlotOf(c.Arg<RE::Actor*>(0)))); });
		const auto alias = [](C& c) {
			const int   slot = SlotOf(c.Arg<RE::Actor*>(0));
			const auto& r = Slots();
			c.Return(slot >= 0 ? AliasById(r.quest, r.slots[static_cast<std::size_t>(slot)]) : static_cast<RE::BGSRefAlias*>(nullptr));
		};
		S("GetActorAlias", alias);
		S("GetActorAliasForced", alias);
		S("GetEmptyAliasIndex", [](C& c) {  // SM 230: the first free slot, or the slot count when all are taken
			const auto& r = Slots();
			std::int32_t i = 0;
			for (; i < static_cast<std::int32_t>(r.slots.size()); ++i) {
				if (auto* a = AliasById(r.quest, r.slots[static_cast<std::size_t>(i)]); a && !a->GetActorReference()) {
					break;
				}
			}
			c.Return(i);
		});
		S("GetActorFromBase", [](C& c) {  // SM 120
			auto* base = c.Arg<RE::TESNPC*>(0);
			RE::Actor* found = nullptr;
			for (auto* a : Slavers::All()) {
				if (base && a->GetActorBase() == base) {
					found = a;
				}
			}
			c.Return(found);
		});
		S("MakeActorPlayerFriend", [](C& c) { MakePlayerFriend(c.Arg<RE::Actor*>(0)); });
		S("ClearAliases", [](C& c) {  // SM 76: the essential alias lets go of the actor
			auto* a = c.Arg<RE::Actor*>(0);
			const auto ids = Forms::PropAliasIDs(kManager, "EssentialRef");
			if (auto* essential = ids.empty() ? nullptr : AliasById(Slots().quest, ids.front()); essential && a && essential->GetActorReference() == a) {
				auto* vm = Vm::Get();
				auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
				if (vm && policy) {
					RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
					vm->DispatchMethodCall(policy->GetHandleForObject(RE::BGSRefAlias::VMTYPEID, essential), "ReferenceAlias", "Clear", RE::MakeFunctionArguments(), none);
				}
			}
		});
		S("CheckSlaversNewOwner", [](C& c) {  // SM 470: a new owner who is not the player - DoM's slavers wait (sandbox)
			auto* owner = c.Arg<RE::Actor*>(0);
			const auto all = Slavers::All();
			if (owner && !owner->IsPlayerRef()) {
				for (auto* a : all) {
					if (Registry::In(a, "DOMActionFollowing")) {
						Registry::Remove(a, "DOMActionFollowing");
						Registry::SetRank(a, "DOMActionWaiting", 2);
					}
				}
			}
			c.Return(static_cast<std::int32_t>(all.size()));
		});
		S("HudNotification", [](C& c) { CoD::Notify(c.Arg<std::string>(0)); });
		S("LogInfo", [](C& c) { logger::info("slavers: {}", c.Arg<std::string>(0)); });
		S("LogTrace", [](C&) {});
		// the roster's own bookkeeping (the actor array, the script pointers, the bootstrap events): the roster is read
		// from the aliases each time here (SM 23 Initialize, 380 CheckActorAliases, 408 UpdateActorArray, 462 ReCheck)
		for (const char* fn : { "Initialize", "CheckActorAliases", "UpdateActorArray", "ReCheck", "RegisterForBootstrap" }) {
			Shim::Quiet("DOM_SlaverManager", fn);
		}

		// --- DOMFarmhands.esp (the Creation Club farm): its dialogue fragments with natives ---
		const auto recruit = [](C& c, int a_kind) {
			auto* t = c.Arg<RE::Actor*>(0) ? c.Arg<RE::Actor*>(0) : c.Arg<RE::TESObjectREFR*>(0) ? c.Arg<RE::TESObjectREFR*>(0)->As<RE::Actor>() : nullptr;
			auto* quest = OwningQuest(c);
			if (!t) {
				return;
			}
			if (IsCaptive(t)) {
				if (a_kind == 0) {
					OnDutyOrder(t, 1, "will be working in the plantation", "plantation farmhand", 5);
				} else if (a_kind == 1) {
					OnDutyOrder(t, 1, "will be working in the plantation", "plantation slave", 5);
					if (auto* overseer = FarmAlias(quest, "Alias_Overseer"); overseer && IsCaptive(overseer)) {
						TrainerOf(t, overseer);  // DOM_AssignTrainee
					}
				} else {
					OnDutyOrder(t, 2, "has been promoted to overseer of the plantation", "plantation overseer", 0);
					for (const char* fh : { "Alias_Farmhand1", "Alias_Farmhand2" }) {  // DOM_AssignTrainer
						if (auto* f = FarmAlias(quest, fh); f && IsCaptive(f)) {
							TrainerOf(f, t);
						}
					}
				}
			}
			if (a_kind == 2) {
				if (quest) {
					Vm::CallMethod(quest, "ccvsvsse004_farmmodmanagerscript", "HireOverseer", Vm::Callback{}, t);
				}
			} else {
				Farm(quest, "HireFarmhand", t, a_kind == 1);
			}
		};
		Shim::On("DOMFarmHandsRecruit", "Fragment_0", [recruit](C& c) { recruit(c, 0); });
		Shim::On("DOMFarmHandsRecruit", "DOM_Recruit", [recruit](C& c) { recruit(c, 0); });
		Shim::On("DOMFarmHandsRecruitSlave", "Fragment_0", [recruit](C& c) { recruit(c, 1); });
		Shim::On("DOMFarmHandsRecruitSlave", "DOM_Recruit", [recruit](C& c) { recruit(c, 1); });
		Shim::On("DOMFarmHandRecruitOverseer", "Fragment_0", [recruit](C& c) { recruit(c, 2); });
		Shim::On("DOMFarmHandRecruitOverseer", "DOM_Recruit", [recruit](C& c) { recruit(c, 2); });
		// the assign helpers are steps of DOM_Recruit above (the trainer / trainee link)
		Shim::Quiet("DOMFarmHandsRecruitSlave", "DOM_AssignTrainee");
		Shim::Quiet("DOMFarmHandRecruitOverseer", "DOM_AssignTrainer");
		const auto dismiss = [](C& c, int a_which) {  // 1 / 2 farmhand, 0 overseer
			auto* t = c.Arg<RE::Actor*>(0) ? c.Arg<RE::Actor*>(0) : c.Arg<RE::TESObjectREFR*>(0) ? c.Arg<RE::TESObjectREFR*>(0)->As<RE::Actor>() : nullptr;
			if (auto* quest = OwningQuest(c)) {
				a_which == 0 ? (void)Vm::CallMethod(quest, "ccvsvsse004_farmmodmanagerscript", "DismissOverseer", Vm::Callback{}) :
							   (void)Vm::CallMethod(quest, "ccvsvsse004_farmmodmanagerscript", "DismissFarmhand", Vm::Callback{}, static_cast<std::int32_t>(a_which), true);
			}
			if (IsCaptive(t)) {
				Captivity::SetBehaviour(t, Registry::Behaviour::Follow, "farm: dismissed");  // akActor.EnterFollow()
			}
		};
		Shim::On("DOMFarmhandsDismiss", "Fragment_0", [dismiss](C& c) { dismiss(c, 1); });
		Shim::On("DOMFarmhandsDismiss", "DOM_Dismiss", [dismiss](C& c) { dismiss(c, 1); });
		Shim::On("DOMFarmHand2Dismiss", "Fragment_0", [dismiss](C& c) { dismiss(c, 2); });
		Shim::On("DOMFarmHand2Dismiss", "DOM_Dismiss", [dismiss](C& c) { dismiss(c, 2); });
		Shim::On("DOMFarmHandsDismissOverseer", "Fragment_0", [dismiss](C& c) { dismiss(c, 0); });
		Shim::On("DOMFarmHandsDismissOverseer", "DOM_Dismiss", [dismiss](C& c) { dismiss(c, 0); });

		// --- DOMSBC.esp: an SBC captive becomes a DoM slave (SBCDOMEnslave) ---
		const auto sbc = [](C& c) {
			auto* t = c.Arg<RE::Actor*>(0) ? c.Arg<RE::Actor*>(0) : c.Arg<RE::TESObjectREFR*>(0) ? c.Arg<RE::TESObjectREFR*>(0)->As<RE::Actor>() : nullptr;
			SbcEnslave(t);
		};
		Shim::On("SBCDOMEnslave", "Fragment_2", sbc);
		Shim::On("SBCDOMEnslave", "SBCtoDOMEnslave", sbc);
		Shim::On("SBCDOMEnslave", "Finalize", [](C& c) { SbcFinalize(c.Arg<RE::Actor*>(0)); });
		Shim::On("SBCDOMEnslave", "CheckBlackStarEmpty", [](C& c) { c.Return(true); });  // see SbcEnslave: the Black Star is not used
	}
}

namespace CoD::Slavers
{
	bool IsSlaver(RE::Actor* a_actor) { return Rest::Detail::SlotOf(a_actor) >= 0; }

	RE::Actor* Recruit(RE::Actor* a_actor)  // SM 199
	{
		if (!a_actor || Rest::Detail::Refused(a_actor)) {
			return nullptr;
		}
		Rest::Detail::MakePlayerFriend(a_actor);
		if (auto* f = Forms::PropAs<RE::TESFaction>("DOM_SlaverManager", "DOMNoCleanCrimeFaction")) {
			Forms::SetFaction(a_actor, f, 1);
		}
		if (!Add(a_actor)) {
			return nullptr;
		}
		if (auto* player = RE::PlayerCharacter::GetSingleton()) {
			Mind::TrainSkill(player, 16, 0.5f);  // DOM01.TrainSkillSlaver
		}
		return a_actor;
	}

	bool Add(RE::Actor* a_actor) { return Rest::Detail::AddSlaver(a_actor); }

	bool Order(RE::Actor* a_actor, std::string_view a_order)
	{
		if (!IsSlaver(a_actor)) {
			return false;
		}
		if (a_order == "release") {  // DOMThugRelease: sl_alias.ReleaseOrDelete()
			Release(a_actor);
			return true;
		}
		// the slaver alias package branches on DOMActionFollowing / DOMActionWaiting as the slave aliases do
		if (a_order == "follow") {
			Registry::Remove(a_actor, "DOMActionWaiting");
			Registry::SetRank(a_actor, "DOMActionFollowing", 1);
		} else {
			Registry::Remove(a_actor, "DOMActionFollowing");
			Registry::SetRank(a_actor, "DOMActionWaiting", a_order == "sandbox" ? 2 : 1);
		}
		ActorAlias::Pap(a_actor, "EvaluatePackage");
		logger::info("slavers: {} {:08X} order '{}'", a_actor->GetDisplayFullName(), a_actor->GetFormID(), a_order);
		return true;
	}
	void Release(RE::Actor* a_actor) { Rest::Detail::ReleaseSlaver(a_actor); }

	std::vector<RE::Actor*> All()
	{
		std::vector<RE::Actor*> out;
		const auto&             r = Rest::Detail::Slots();
		for (const auto id : r.slots) {
			if (auto* alias = Rest::Detail::AliasById(r.quest, id); alias && alias->GetActorReference()) {
				out.push_back(alias->GetActorReference());
			}
		}
		return out;
	}
}
