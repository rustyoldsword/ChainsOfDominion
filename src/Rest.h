#pragma once

// The remaining leftovers of Diary of Mine 8.5.6f, ported natively (contract: docs-rest-contract.md, notes:
// PORT-NOTES-rest.md in the copy root):
//  - DOM_Actor: drinks and potions, the burlap sack, the legacy leash point, friends / old friends / rivals / witnesses,
//    the skin marks (slap, spank, choke, blush, drool), the routes of its equipment / device / sex / bath entry points
//    to Clothes / Devices / Sex / Bathing, and its getters (ActorDrinks.cpp, ActorSack.cpp, ActorLeash.cpp,
//    ActorFriends.cpp, ActorMarks.cpp, ActorRoutes.cpp - namespace ActorAlias);
//  - DOM_Interactor, DOM_Animator, DOM_Generator, DOM_Diary, DOM_MCM, DOM_MessageWidget, DOM_SlaverManager, DOM_Mind
//    leftovers and the fragment scripts with natives (Rest*.cpp).
// Everything runs on the main thread. The state that outlives a load is in the co-save record 'REST'.
namespace CoD::Rest
{
	void Define();   // plugin load: shim handlers (after ActorAlias::Define and the libraries)
	void Install();  // kDataLoaded: forms, one log line per part
	void OnGame();   // new game / load: runtime state dropped, the player's sack and recruit perks
	void Tick();     // main thread, from the 100 ms ticker: the delayed steps (DoM's Utility.Wait) of the parts here

	void Save(SKSE::SerializationInterface* a_serde);  // records 'REST' v1 and 'RHSH' v1 (the HSH home cells)
	void Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t a_length);
	void LoadHome(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t a_length);  // 'RHSH'
	void ForgetHome(RE::Actor* a_actor);  // DOM_Actor.ClearValues (A 1057): her hsh_home_cell is None again
	void Revert();

	// a step DoM ran after Utility.Wait(a_seconds), for any actor (ActorAlias::Later only serves captives). Runs from
	// Tick on the main thread; nothing re-queues an SKSE task.
	void After(float a_seconds, std::function<void()> a_step);

	// DOM_Generator.SetMemories (G 6124) for DOM_Mind.SetPersonality (M 1180): the memories of the captive's file
	void ReadMemories(RE::Actor* a_captive);
	void Hug(RE::Actor* a_slave, RE::Actor* a_hugger);  // DOM_Actor.Anim_GetHug (A 9001), for the mind's aa_Anim_GetPlayerHug
}

// Drinks (DOM_Actor A 9011-9420 / 17683-17860, DOM_Interactor I 806 / 3057): what DOM_Keys.DOMDoDrink and the panel's
// "Drink this" reach. a_type: "alcohol", "love", "lust", "lash", "mind", "narcotic"; "" = the best potion she or the
// abuser carries (OrderDrinkThis with None).
namespace CoD::Drinks
{
	void Interact(RE::Actor* a_target, RE::Actor* a_abuser, std::string_view a_type);  // I 3057 Interact_Drink
	bool DrinkThis(RE::Actor* a_slave, RE::Actor* a_abuser, RE::TESForm* a_drink);     // A 9197 OrderDrinkThis
	// A 9093 OrderDrink: the gift menu of alcoholic drinks; what the player gives is drunk (Clothes' OnItemAdded asks
	// OnGift first)
	void OfferAlcohol(RE::Actor* a_slave);
	bool OnGift(RE::Actor* a_slave, RE::TESForm* a_form);  // A 4948: true = the item was a gifted drink (drunk)
	[[nodiscard]] bool IsNarcotic(RE::TESForm* a_form);    // DOM_Core.IsANarcotic
	[[nodiscard]] float AlcoholLevel(RE::TESForm* a_form); // DOM_Core.GetFormAlcoholLevel
	// A 8389 Anim_DrunkStart / 8407 Anim_DrunkStop: DOM_Core.IdleDrunkStart / IdleDrunkStop played (PlayIdle)
	void DrunkIdle(RE::Actor* a_actor, bool a_start);
}

// The burlap sack (DOM_BurlapSack, DOM_Keys K 11067-11290, DOM_Actor wait_in_bag A 18747). The sack is a placed
// reference of DOM_Core.DOMBurlapSack; what the Papyrus object kept (victim, stored behaviour, container) is kept here.
namespace CoD::Sack
{
	// K 11077 DOMDoPutInBagActor (a_inPlace false: the sack goes to a_carrier's inventory) / K 11124 DOMDoPutInBagInPlace
	// (the sack stays where she stood). nullptr = refused (child, mount, busy, a witness rescued her).
	RE::TESObjectREFR* PutIn(RE::Actor* a_target, RE::Actor* a_carrier, bool a_inPlace, bool a_alert);
	// K 11179 DOMDoTakeOutOfBag; a_sack nullptr = the first sack the carrier holds
	bool TakeOut(RE::Actor* a_carrier, RE::TESObjectREFR* a_sack, bool a_tieUp, bool a_animCarrier);
	void PickUp(RE::Actor* a_carrier, RE::TESObjectREFR* a_sack);  // K 11174 DOMPickUpBag
	[[nodiscard]] RE::Actor*         VictimOf(RE::TESObjectREFR* a_sack);
	[[nodiscard]] RE::TESObjectREFR* SackOf(RE::Actor* a_victim);
	[[nodiscard]] bool               IsSack(RE::TESObjectREFR* a_ref);
}

// The legacy leash point of DoM's magic leash (DOMMagicLeash*, DOMLeashPointScript, DOM_Actor.leash_point A 17865)
// and the Leash Framework leash of DOM_Actor (A 6431 EnterLeashed / 6503 ExitLeashed / 6477 CheckLeashed).
namespace CoD::Leash
{
	[[nodiscard]] RE::TESObjectREFR* PointOf(RE::Actor* a_slave);
	void SetPoint(RE::Actor* a_slave, RE::TESObjectREFR* a_point);  // the leash_point setter (A 17869)
	bool Attach(RE::Actor* a_slave, RE::Actor* a_holder);            // A 6431 EnterLeashed (Leash Framework, soft)
	void Detach(RE::Actor* a_slave);                                 // A 6503 ExitLeashed
}

// Friends, old friends, rivals and witnesses (DOM_Actor A 9818-10985): who learns what when a slave is punished,
// praised, freed, sold or dies.
namespace CoD::Friends
{
	// A 9908 TrainFriends: friends and witnesses within reach learn from what happens to a_slave; true = someone did
	bool TrainFriends(RE::Actor* a_slave, int a_reason, std::string_view a_type, float a_amount);
	void OnFriendGone(RE::Actor* a_slave, int a_how);  // A 10474 ClearFriends: 0 dead, 1 freed, 2 moved (sold / transferred)
	[[nodiscard]] std::vector<RE::Actor*> FriendsOf(RE::Actor* a_slave);  // friendArray (DOM_Core reads it)
	[[nodiscard]] RE::Actor*              BestFriend(RE::Actor* a_slave);  // A 10325
	[[nodiscard]] int                     FriendType(RE::Actor* a_slave, int a_index);
}

// Skin marks through SlaveTats (DOM_Actor A 15312-16640): slaps, spanking, choking, blush, drool, brand / marks colour.
namespace CoD::Marks
{
	void Apply(RE::Actor* a_slave, std::string_view a_kind);   // "slap face", "slap boobs", "spank", "choke", "blush", "drool"
	void Remove(RE::Actor* a_slave, std::string_view a_kind);  // the same kinds, "" = all
	[[nodiscard]] bool IsShamed(RE::Actor* a_slave);            // A 4660
}

// DOM_SlaverManager (the slaver roster, SM <line>): DoM's recruited slavers in the slaver aliases of DOM01.
namespace CoD::Slavers
{
	[[nodiscard]] bool       IsSlaver(RE::Actor* a_actor);
	RE::Actor*               Recruit(RE::Actor* a_actor);  // SM 199: nullptr = refused
	bool                     Add(RE::Actor* a_actor);      // SM 329 AddActor
	// SM 401 ReleaseActor / 414 ReleaseAlias (keys "Dismiss slaver", death, DOM_Core.ReleaseAlias): DoClear -> the mind's
	// and the alias' BeforeClear, the slot cleared
	void                     Release(RE::Actor* a_actor);
	// A 1296 ReleaseOrDelete on a slaver slot (DOMThugRelease): the mind's SetMoodReleased first, then Release
	void                     Dismiss(RE::Actor* a_actor);
	[[nodiscard]] std::vector<RE::Actor*> All();
	// the DOM_Actor script of its slaver alias (SM 199 GetActor), None for an actor that is no slaver
	[[nodiscard]] RE::BSTSmartPointer<RE::BSScript::Object> Script(RE::Actor* a_actor);
}

// DOM_MessageWidget: DoM's message widget, as HUD lines at the notification levels of the settings.
namespace CoD::Widget
{
	void Show(std::string_view a_text, bool a_player);  // DisplayMessage / DisplayPlayerMessage
}

// DOM_Interactor's answers and checks of an actor that is not a captive (RestInteractor.cpp), for the grab (RestGrab.cpp)
// and the bathers (Bathing.cpp). a_faction: an EditorID; nullptr actors do nothing.
namespace CoD::Npc
{
	// I 1054 WillObey (ifacet = facet index + 1, negative = inverse; itraining = DOM_Generator training index)
	bool Obeys(RE::Actor* a_target, RE::Actor* a_abuser, int a_ifacet, int a_itraining, float a_strength = 1.0f, bool a_msg = true, bool a_chooseNot = true);
	[[nodiscard]] bool ScaredToObey(RE::Actor* a_target);  // I 1017 IsScaredToObeyNPC
	[[nodiscard]] bool Devoted(RE::Actor* a_target);       // I IsDevoted of an NPC: lover, in love or loyal
	void AnswerYesToSex(RE::Actor* a_target, RE::Actor* a_abuser, const char* a_faction, std::string_view a_facet);  // I 930
	void AnswerNoToSex(RE::Actor* a_target, RE::Actor* a_abuser, const char* a_faction, std::string_view a_facet);   // I 917
	void TrainFacet(RE::Actor* a_target, const char* a_faction, std::string_view a_facet, float a_base);             // I 177
	void TrainNb(RE::Actor* a_target, const char* a_faction);                                                       // I 210
	void IncreaseArousal(RE::Actor* a_target, RE::Actor* a_abuser, float a_amount, std::string_view a_facet);       // I 223
	void Order(RE::Actor* a_target, const std::string& a_text);  // I SendNotificationOrder (a captive: her mind's level)
	void Dialogue(const char* a_function, RE::Actor* a_speaker, RE::Actor* a_target);  // DOM_Dialogue.Choose<X>Answer(akRef, akTarget)
	[[nodiscard]] bool InCity(RE::Actor* a_target);  // DOM_Util.ActorIsInCity
}
