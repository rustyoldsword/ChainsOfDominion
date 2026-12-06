#include "../ActorAlias.h"
#include "Actions.h"

#include "../Captivity.h"
#include "../Clothes.h"
#include "../CoreKeys.h"
#include "../Devices.h"
#include "../Diary.h"
#include "../Interactions.h"
#include "../Bathing.h"
#include "../Knockout.h"
#include "../Personality.h"
#include "../Registry.h"
#include "../Rest.h"

namespace DOMFW::Actions
{
	namespace
	{
		using V = Slave::View;
		using K = Kind;
		using Behaviour = CoD::Registry::Behaviour;

		constexpr const char* kNotPorted = "Not ported yet";

		// ---- the one call that still leaves this plugin: an Amputator Framework Reborn action (Papyrus, by name).
		// While it has not answered, nothing else is started; an answer that never comes is given up after kBusyLife.
		std::mutex                            g_busyLock;
		bool                                  g_busy{ false };
		std::uint64_t                         g_generation{ 0 };
		std::chrono::steady_clock::time_point g_busySince{};
		constexpr auto                        kBusyLife = std::chrono::seconds(20);

		void ClearBusy(std::uint64_t a_generation)
		{
			std::scoped_lock lock(g_busyLock);
			if (a_generation == g_generation) {
				g_busy = false;
			}
		}

		class Done final : public RE::BSScript::IStackCallbackFunctor
		{
		public:
			Done(std::string a_name, std::uint64_t a_generation) : name(std::move(a_name)), generation(a_generation), world(WorldSession::Current()) {}
			void operator()(RE::BSScript::Variable) override
			{
				if (!WorldSession::Valid(world)) {
					return;
				}
				ClearBusy(generation);
				logger::info("actions: {} finished", name);
			}
			void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

		private:
			std::string   name;
			std::uint64_t generation;
			std::uint64_t world;
		};

		// Amputator Framework Reborn actions of the Body tab: "AMP:cut:<limb>:<rank>", "AMP:fit", "AMP:heal"
		bool DispatchAmputator(const Action& a_action, RE::Actor* a_target)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm || !a_target) {
				return false;
			}
			const std::string_view what = a_action.func + 4;
			std::uint64_t          generation;
			{
				std::scoped_lock lock(g_busyLock);
				if (g_busy) {
					return false;
				}
				g_busy = true;
				g_busySince = std::chrono::steady_clock::now();
				generation = ++g_generation;
			}
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> done{ new Done(a_action.func, generation) };
			bool ok = false;
			if (what.starts_with("cut:"sv) && what.size() >= 7) {
				std::int32_t limb = what[4] - '0';
				std::int32_t rank = what[6] - '0';
				ok = vm->DispatchStaticCall("AmputatorNG", "CutLimb", RE::MakeFunctionArguments(std::move(a_target), std::move(limb), std::move(rank)), done);
			} else if (what == "fit"sv) {
				ok = vm->DispatchStaticCall("AmputatorNG", "FitProsthetics", RE::MakeFunctionArguments(std::move(a_target)), done);
			} else if (what == "heal"sv) {
				auto* potion = RE::TESDataHandler::GetSingleton()->LookupForm<RE::AlchemyItem>(0x00EAA9, "Amputator.esm"sv);
				auto* player = RE::PlayerCharacter::GetSingleton();
				if (potion && player && player->GetInventoryCounts()[potion] > 0) {
					player->RemoveItem(potion, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
					ok = vm->DispatchStaticCall("AmputatorNG", "HealActor", RE::MakeFunctionArguments(std::move(a_target)), done);
					if (!ok) {
						player->AddObjectToContainer(potion, nullptr, 1, nullptr);
					}
				}
			}
			logger::info("actions: {} -> Amputator {}({}) {}", a_action.id, what, a_target->GetName(), ok ? "" : "FAILED");
			if (!ok) {
				ClearBusy(generation);
			}
			return ok;
		}

		// ---- the native router ---------------------------------------------------------------------------------
		// Key: the DOM_Keys function a button stood for and the first wheel choice on its path (what each index meant
		// is the branch under the matching Show*Menu call in Diary of Mine's DOM_Keys.psc; PORT-NOTES.md has the list).
		// Every handler runs on the main thread, on an actor that was checked just before.
		constexpr int kNoChoice = -1;

		struct Call
		{
			RE::Actor* actor;
			int        choice;  // first wheel choice, kNoChoice when the function took none
			int        detail;  // second choice (pose index of a furniture list), kNoChoice when absent
			const V&   view;    // the slave's state read just before (empty for the knocked-out menu)
		};

		struct Route
		{
			std::string_view func;
			int              first, last;  // inclusive range of the first choice
			const char*      what;         // for the log
			bool (*run)(const Call&);
		};

		std::mt19937& Random()
		{
			static std::mt19937 rng{ std::random_device{}() };
			return rng;
		}

		// DOM_Keys.DOM<Kind>ByIndex: the pose of the list by index; the panel has no pose picker yet, so entry 0
		int Pose(const Call& a_call) { return a_call.detail >= 0 ? a_call.detail : 0; }

		const Route* FindRoute(std::string_view a_func, int a_choice)
		{
			static const Route routes[] = {
				// command bar: DOMDoFollowMe / DOMDoWaitSandbox / DOMDoStandStill -> DOM_Actor.EnterFollowPlayer / EnterWaitSandbox / EnterWait
				{ "DOMDoFollowMe", kNoChoice, kNoChoice, "follow me",
					[](const Call& c) { CoD::Captivity::SetBehaviour(c.actor, Behaviour::Follow, "panel: follow me"); return true; } },
				{ "DOMDoWaitSandbox", kNoChoice, kNoChoice, "wait and keep busy",
					[](const Call& c) { CoD::Captivity::SetBehaviour(c.actor, Behaviour::Sandbox, "panel: wait and keep busy"); return true; } },
				{ "DOMDoStandStill", kNoChoice, kNoChoice, "stand still",
					[](const Call& c) { CoD::Captivity::SetBehaviour(c.actor, Behaviour::Wait, "panel: stand still"); return true; } },
				// DOMDoFollowMenu: wheel 0..3 -> DOM_Actor.SetFollowMode, 5 uncuff (4 is the cuffs menu: the cuffs row of
				// the Restrain tab; 6 walk on all fours and 7 leash: not routed)
				{ "DOMDoFollowMenu", 0, 3, "follow distance",
					[](const Call& c) { CoD::Captivity::SetFollowMode(c.actor, c.choice); return true; } },
				{ "DOMDoFollowMenu", 5, 5, "uncuff", [](const Call& c) { CoD::Devices::Uncuff(c.actor); return true; } },
				{ "DOMDoWaitMenu", 5, 5, "uncuff", [](const Call& c) { CoD::Devices::Uncuff(c.actor); return true; } },
				// DOMDoWaitMenu: wheel 0..5 -> DOM_Actor.SetWaitMode (6 cuffs, 7 walk on all fours: not routed)
				{ "DOMDoWaitMenu", 0, 5, "wait distance",
					[](const Call& c) { CoD::Captivity::SetWaitMode(c.actor, c.choice); return true; } },
				{ "DOMDoOpenInventory", kNoChoice, kNoChoice, "open inventory",
					[](const Call& c) { CoD::Captivity::OpenInventory(c.actor); return true; } },
				// DOMDoOpenInventoryBag -> DOM_Actor.OpenInventoryBag: what she may not wear is kept in her bundle
				{ "DOMDoOpenInventoryBag", kNoChoice, kNoChoice, "open bundle",
					[](const Call& c) { CoD::Clothes::OpenBundle(c.actor); return true; } },
				// DOMDoUntie -> DOM_Actor.ExitTieUpIfTied
				{ "DOMDoUntie", kNoChoice, kNoChoice, "untie",
					[](const Call& c) { CoD::Captivity::Untie(c.actor, "panel: untie"); return true; } },
				// DOMDoTieUpMenu: 0 tie-up, 1 chains, 2 post, 3 cage, 4 -> restrain menu, 5 gag/plug menu, 6 blindfold menu, 7 cuffs menu
				// DOMDoStatusMenu (DOM_Keys 1573): 0 DOMWheelTraits, 1 NPCWheelFeelings, 2 DOMDOMood, 3 DOMDoStatus - DOM_Core's
				// info lines in message boxes (Diary.cpp)
				{ "DOMDoStatusMenu", 0, 0, "read personality", [](const Call& c) { CoD::Diary::ShowTraits(c.actor); return true; } },
				{ "DOMDoStatusMenu", 1, 1, "read feelings", [](const Call& c) { CoD::Diary::ShowFeelings(c.actor); return true; } },
				{ "DOMDoStatusMenu", 2, 2, "read mood", [](const Call& c) { CoD::Diary::ShowMood(c.actor); return true; } },
				{ "DOMDoStatusMenu", 3, 3, "read status", [](const Call& c) { CoD::Diary::ShowStatus(c.actor); return true; } },
				{ "DOMDoTieUpMenu", 0, 0, "tie up",
					[](const Call& c) { CoD::Captivity::TieUp(c.actor, "panel: tie up"); return true; } },
				{ "DOMDoTieUpMenu", 1, 1, "chains",
					[](const Call& c) { CoD::Captivity::Restrain(c.actor, "DOMTiedUpChained", Pose(c), true); return true; } },
				{ "DOMDoTieUpMenu", 2, 2, "post",
					[](const Call& c) { CoD::Captivity::Restrain(c.actor, "DOMTiedUpPost", Pose(c), false); return true; } },
				{ "DOMDoTieUpMenu", 3, 3, "cage",
					[](const Call& c) { CoD::Captivity::Restrain(c.actor, "DOMTiedUpCaged", Pose(c), false); return true; } },
				// gag/plug menu (K 3796 DOMDoPlugsMenu): 0 cloth gag, 1 ball gag, 2 ring gag, 3 log bit - DOMDoGag takes off
				// any gag she wears, else puts this one on; 4 vaginal plug, 5 anal plug - DOMDoPlug on / off
				{ "DOMDoTieUpMenu", 5, 5, "gags and plugs",
					[](const Call& c) {
						const int item = c.detail < 0 ? 0 : c.detail;
						auto*     player = RE::PlayerCharacter::GetSingleton();
						if (item >= 4) {
							CoD::Devices::TogglePlug(c.actor, item == 4);
						} else if (CoD::Devices::HasMouthGag(c.actor)) {
							CoD::Devices::TakeGag(c.actor, player);
						} else {
							CoD::Devices::PutGag(c.actor, CoD::Devices::Gag(item + 1), player);
						}
						return true;
					} },
				// blindfold menu (K 3813): 0..5 that blindfold or hood (DOM_ZAZ.GetBlindfold(i + 1)), 6 remove, 7 a random
				// one; the Blindfold toggle (no detail) puts the eye mask on, or takes off the one she wears
				{ "DOMDoTieUpMenu", 6, 6, "blindfolds",
					[](const Call& c) {
						auto* player = RE::PlayerCharacter::GetSingleton();
						if (c.detail < 0) {
							if (c.view.blindfold) {
								CoD::Devices::TakeBlindfold(c.actor, player);
							} else {
								CoD::Devices::PutBlindfold(c.actor, nullptr, player);
							}
						} else if (c.detail == 6) {
							CoD::Devices::TakeBlindfold(c.actor, player);
						} else {
							const int which = c.detail == 7 ? std::uniform_int_distribution<int>(1, 6)(Random()) : c.detail + 1;
							CoD::Devices::PutBlindfold(c.actor, CoD::Devices::Blindfold(which), player);
						}
						return true;
					} },
				// cuffs menu (K 3830): 0 back, 1 front, 2 crossed, 3 boxtied, 4 yoke, 5 armbinder - on, or off when that
				// type is worn (DOMDoWearCuffs); 6 uncuff. The Cuffs toggle (no detail) is the plugin's rope cuffs.
				{ "DOMDoTieUpMenu", 7, 7, "cuffs",
					[](const Call& c) {
						if (c.detail < 0) {
							CoD::Captivity::SetCuffs(c.actor, !c.view.cuffs);
							return true;
						}
						if (c.detail >= 6) {
							CoD::Devices::Uncuff(c.actor);
							return true;
						}
						return CoD::Devices::ToggleCuffs(c.actor, static_cast<CoD::Devices::Cuffs>(c.detail));
					} },
				// DOMDoClothesMenu (DOM_Keys 6180): refused while she cowers (DOM_Core.IsFleeing), as in Diary of Mine
				{ "DOMDoClothesMenu", 0, 7, "clothes",
					[](const Call& c) {
						if (c.view.behaviour == "flee_and_cower" || CoD::Clothes::Busy(c.actor)) {
							return false;
						}
						switch (c.choice) {
						case 0:
							CoD::Clothes::RipOff(c.actor, false);  // DOMDoUndress -> Interact_Undress
							break;
						case 1:
							CoD::Clothes::RipOff(c.actor, true);  // DOMDoUndressAll -> Interact_UndressAll
							break;
						case 2:
							CoD::Clothes::OrderStrip(c.actor, false);  // DOMDoStrip -> Interact_Strip
							break;
						case 3:
							CoD::Clothes::OrderStrip(c.actor, true);  // DOMDoStripAll -> Interact_StripAll
							break;
						case 4:
							// DOMDoBeNaked: SetShouldBeNaked; the way back also allows armor again (Clothes::DressAgain)
							if (c.view.naked) {
								CoD::Clothes::DressAgain(c.actor);
							} else {
								CoD::Clothes::SetNaked(c.actor, true);
							}
							break;
						case 5:
							CoD::Clothes::WearAll(c.actor);  // DOMDoWearAll -> SetWearAll
							break;
						case 6:
							CoD::Clothes::ToggleWeapons(c.actor);  // DOMDoHoldWeapons
							break;
						default:
							CoD::Clothes::ToggleArmor(c.actor);  // DOMDoWearArmor
							break;
						}
						return true;
					} },
				// DOMDoRestrainMenu: 4 cross, 5 pillory, 6 wheel (0..3 repeat the tie-up menu, 7 goes back)
				{ "DOMDoRestrainMenu", 4, 4, "cross",
					[](const Call& c) { CoD::Captivity::Restrain(c.actor, "DOMTiedUpCross", Pose(c), false); return true; } },
				{ "DOMDoRestrainMenu", 5, 5, "pillory",
					[](const Call& c) { CoD::Captivity::Restrain(c.actor, "DOMTiedUpPillory", Pose(c), false); return true; } },
				{ "DOMDoRestrainMenu", 6, 6, "wheel",
					[](const Call& c) { CoD::Captivity::Restrain(c.actor, "DOMTiedUpWheel", Pose(c), false); return true; } },
				// DOMDoAbuseMenu (DOM_Keys 1303): 0 punish, 2 insult, 3 threaten, 4 praise, 5 comfort, 6 flatter, 7 promise.
				// The reason / type wheels are gone: DoM's defaults (DefaultPunishmentType / DefaultPraiseType, her next
				// reason), the best insult / flattery for her (GetBestInsult / GetBestFlatter), comfort with care, the
				// promise she was given (or freedom). Refused while she cowers (DOM_Core.IsFleeing), as in Diary of Mine.
				{ "DOMDoAbuseMenu", 0, 0, "punish",
					[](const Call& c) { return c.view.behaviour != "flee_and_cower" && (CoD::Interactions::Punish(c.actor, nullptr, "", ""), true); } },
				{ "DOMDoAbuseMenu", 2, 2, "insult",
					[](const Call& c) { return c.view.behaviour != "flee_and_cower" && (CoD::Interactions::Insult(c.actor, nullptr, ""), true); } },
				{ "DOMDoAbuseMenu", 3, 3, "threaten",
					[](const Call& c) { return c.view.behaviour != "flee_and_cower" && (CoD::Interactions::Threaten(c.actor, nullptr, ""), true); } },
				{ "DOMDoAbuseMenu", 4, 4, "praise",
					[](const Call& c) { return c.view.behaviour != "flee_and_cower" && (CoD::Interactions::Praise(c.actor, nullptr, "", ""), true); } },
				{ "DOMDoAbuseMenu", 5, 5, "comfort",
					[](const Call& c) { return c.view.behaviour != "flee_and_cower" && (CoD::Interactions::Comfort(c.actor, nullptr, "care"), true); } },
				{ "DOMDoAbuseMenu", 6, 6, "flatter",
					[](const Call& c) { return c.view.behaviour != "flee_and_cower" && (CoD::Interactions::Flatter(c.actor, nullptr, ""), true); } },
				{ "DOMDoAbuseMenu", 7, 7, "promise",
					[](const Call& c) { return c.view.behaviour != "flee_and_cower" && (CoD::Interactions::Promise(c.actor, nullptr, ""), true); } },
				// the upkeep wheel of DOMDoAbuseMenu 1 (leftovers port): 0 she washes herself (DOM_Interactor.Interact_Bathing),
				// 5 "Drink this" = DOM_Keys.DOMDoDrinkThis: DoM's drink wheel first (Skooma / alcohol / love / lust / lash /
				// mind, K 6160). Until 04.12 it went straight to OrderDrinkThis with None, which only looks for DoM's own
				// four potions: with none of them carried nothing happened ("no potion found", owner)
				{ "DOMDoAbuseMenu", 1, 1, "upkeep: bathing / drink",
					[](const Call& c) {
						if (c.view.behaviour == "flee_and_cower") {
							return false;
						}
						c.detail == 5 ? CoD::CoreKeys::MenuDrink(c.actor) : CoD::Bathing::InteractBathing(c.actor, RE::PlayerCharacter::GetSingleton());
						return true;
					} },
				// DOM_Keys.DOMDoPutInBag (K 11067): into a sack the player carries
				{ "DOMDoPutInBag", kNoChoice, kNoChoice, "put in bag",
					[](const Call& c) { return CoD::Sack::PutIn(c.actor, RE::PlayerCharacter::GetSingleton(), false, true) != nullptr; } },
				// conduct toggles (DOM_Keys DOMDoBeRespectful 4801 / DOMDoBeSilent 6834 / DOMDoFightForMe 8280 / DOMDoWalkOnFour 5018)
				{ "DOMDoBeRespectful", kNoChoice, kNoChoice, "respectful on/off",
					[](const Call& c) { return c.view.behaviour != "flee_and_cower" && (CoD::Interactions::ToggleRespectful(c.actor), true); } },
				{ "DOMDoBeSilent", kNoChoice, kNoChoice, "silent on/off",
					[](const Call& c) { return c.view.behaviour != "flee_and_cower" && (CoD::Interactions::ToggleSilent(c.actor), true); } },
				{ "DOMDoFightForMe", kNoChoice, kNoChoice, "fight for me on/off",
					[](const Call& c) { return c.view.behaviour != "flee_and_cower" && (CoD::Interactions::ToggleFightForMe(c.actor), true); } },
				{ "DOMDoWalkOnFour", kNoChoice, kNoChoice, "walk on all fours on/off",
					[](const Call& c) { return c.view.behaviour != "flee_and_cower" && (CoD::Interactions::ToggleWalkOnFour(c.actor), true); } },
				// ActorAlias (the DoM states and orders of DOM_Actor): DOMDoUpkeeping 1 look at me, 2 turn around, 3 come here;
				// the pose wheels, the task / jail wheel of DOMDoStatusMenu 7, attention, kiss and masturbation of
				// DOMDoTrainingMenu 4 / 5 / 7. The panel has no sub-wheel: the pose is DoM's cute pose, the sexy pose the
				// submissive one, attention the kneel, the kiss a short one, masturbation DoM's own "random".
				{ "DOMDoUpkeeping", 1, 3, "look at me / turn around / come here",
					[](const Call& c) { return c.view.behaviour != "flee_and_cower" && (CoD::ActorAlias::PanelUpkeep(c.actor, c.choice), true); } },
				{ "DOMDoPoseMenu", kNoChoice, kNoChoice, "pose (cute)",
					[](const Call& c) { return c.view.behaviour != "flee_and_cower" && (CoD::ActorAlias::PanelPose(c.actor, 4), true); } },
				{ "DOMSexyPoseMenu", kNoChoice, kNoChoice, "sexy pose (submissive)",
					[](const Call& c) { return c.view.behaviour != "flee_and_cower" && (CoD::ActorAlias::PanelSexyPose(c.actor, 0), true); } },
				{ "DOMDoStatusMenu", 7, 7, "task / jail",
					[](const Call& c) {
						if (c.view.onDuty || c.view.behaviour == "flee_and_cower") {
							return false;
						}
						c.detail >= 7 ? CoD::ActorAlias::PanelJail(c.actor, 0) : CoD::ActorAlias::PanelTask(c.actor, std::max(0, c.detail));
						return true;
					} },
				{ "DOMDoTrainingMenu", 4, 4, "attention (kneel)",
					[](const Call& c) { return c.view.behaviour != "flee_and_cower" && (CoD::ActorAlias::PanelAttention(c.actor, 2), true); } },
				{ "DOMDoTrainingMenu", 7, 7, "masturbate (random)",
					[](const Call& c) { return c.view.behaviour != "flee_and_cower" && (CoD::ActorAlias::PanelMasturbate(c.actor, std::mt19937{ std::random_device{}() }() % 3), true); } },
				// CoreKeys (DOM_Keys' own menus, K <line>): the sub-wheel of the action opens as DoM's wheel or message
				{ "DOMDoPutInBag", kNoChoice, kNoChoice, "put in bag (K 11067)", [](const Call& c) { CoD::CoreKeys::PutInBag(c.actor); return true; } },
				// the leash wheel (K 4831 DOMDoLeashMenu, reached in DoM from the follow / wait / stand wheels, option 7):
				// 0..4 the leash types, 5 to another actor, 6 to the spot, 7 unleash. Needs Leash Framework (Leash.esm)
				{ "DOMDoLeash", 0, 7, "leash (K 4831)",
					[](const Call& c) {
						if (!CoD::CoreKeys::LeashFramework() || c.view.behaviour == "flee_and_cower") {
							return false;
						}
						CoD::CoreKeys::Leash(c.actor, c.choice);
						return true;
					} },
				{ "DOMDoFavor", kNoChoice, kNoChoice, "order to (K 6547)",
					[](const Call& c) { return c.view.behaviour != "flee_and_cower" && (CoD::CoreKeys::Favor(c.actor), true); } },
				{ "DOMDoUpkeeping", 4, 4, "follow actor (K 7654)",
					[](const Call& c) { return c.view.behaviour != "flee_and_cower" && (CoD::CoreKeys::MenuFollowTarget(c.actor), true); } },
				{ "DOMDoAbuseMenu", 1, 1, "upkeep: bathing / drink (K 5954 / 6160)",
					[](const Call& c) {
						if (c.view.behaviour == "flee_and_cower") {
							return false;
						}
						c.detail == 5 ? CoD::CoreKeys::MenuDrink(c.actor) : CoD::CoreKeys::MenuBathing(c.actor);
						return true;
					} },
				{ "DOMDoTrainingMenu", 1, 1, "rape (K 5331)", [](const Call& c) { CoD::CoreKeys::MenuRape(c.actor); return true; } },
				{ "DOMDoTrainingMenu", 2, 2, "sex (K 5401)", [](const Call& c) { CoD::CoreKeys::MenuSex(c.actor); return true; } },
				{ "DOMDoTrainingMenu", 3, 3, "orgasm control (K 6500)", [](const Call& c) { CoD::CoreKeys::SetOrgasmStatus(c.actor); return true; } },
				{ "DOMDoTrainingMenu", 5, 5, "kiss (K 6235)", [](const Call& c) { CoD::CoreKeys::MenuKiss(c.actor); return true; } },
				{ "DOMDoTrainingMenu", 6, 6, "inspect (K 5804)", [](const Call& c) { CoD::CoreKeys::MenuInspect(c.actor); return true; } },
				{ "DOMAllOrderMenu", kNoChoice, kNoChoice, "group: orders (K 2058)", [](const Call&) { CoD::CoreKeys::GroupMenu(0); return true; } },
				{ "DOMAllStatusMenu", kNoChoice, kNoChoice, "group: status (K 1987)", [](const Call&) { CoD::CoreKeys::GroupMenu(1); return true; } },
				{ "DOMAllAbuseMenu", kNoChoice, kNoChoice, "group: treatment (K 2129)", [](const Call&) { CoD::CoreKeys::GroupMenu(2); return true; } },
				{ "DOMAllTrainingMenu", kNoChoice, kNoChoice, "group: training (K 2189)", [](const Call&) { CoD::CoreKeys::GroupMenu(3); return true; } },
				{ "DOMAllClothesMenu", kNoChoice, kNoChoice, "group: clothes (K 6212)", [](const Call&) { CoD::CoreKeys::GroupMenu(4); return true; } },
				{ "DOMAllUpkeepingMenu", kNoChoice, kNoChoice, "group: upkeep (K 2274)", [](const Call&) { CoD::CoreKeys::GroupMenu(5); return true; } },
				{ "DOMAllAttentionMenu", kNoChoice, kNoChoice, "group: attention (K 2261)", [](const Call&) { CoD::CoreKeys::GroupMenu(6); return true; } },
				{ "CODMark", kNoChoice, kNoChoice, "mark / unmark", [](const Call& c) { CoD::ActorAlias::PanelMark(c.actor, false); return true; } },
				{ "CODBrand", kNoChoice, kNoChoice, "brand / unbrand", [](const Call& c) { CoD::ActorAlias::PanelMark(c.actor, true); return true; } },
				// not a DOM_Keys function: Diary of Mine freed a slave in dialogue (DOM_Actor.ReleaseOrDelete)
				{ "CODRelease", kNoChoice, kNoChoice, "set free",
					[](const Call& c) { CoD::Captivity::Release(c.actor, "panel: set free"); return true; } },
				// the knocked-out menu (DOM_Keys.DOMFWKnockedOutChoice)
				{ "KO", 0, 0, "knocked out: enslave",
					[](const Call& c) { return CoD::Knockout::Choose(c.actor, CoD::Knockout::Choice::Enslave); } },
				{ "KO", 1, 1, "knocked out: tie up",
					[](const Call& c) { return CoD::Knockout::Choose(c.actor, CoD::Knockout::Choice::TieUp); } },
				// 2 sack (DOMDoPutInBag on the downed NPC), 3 hire (DOMRecruitThugPerk: a potential slaver joins as a slaver)
				{ "KO", 2, 2, "knocked out: sack",
					[](const Call& c) { return CoD::Sack::PutIn(c.actor, RE::PlayerCharacter::GetSingleton(), false, true) != nullptr; } },
				{ "KO", 3, 3, "knocked out: hire",
					[](const Call& c) {
						CoD::Personality::Ensure(c.actor);  // DOMRecruitThugPerk: GetNPCTraits first (the potential-slaver rank)
						if (CoD::Registry::Rank(c.actor, "DOMPotentialSlaverFaction") <= 0) {
							CoD::Notify(std::string(c.actor->GetDisplayFullName()) + " would rather die than join you.");
							return false;
						}
						CoD::Notify(std::string(c.actor->GetDisplayFullName()) + " will gladly join you as a slaver.");
						return CoD::Slavers::Recruit(c.actor) != nullptr;
					} },
				{ "KO", 4, 4, "knocked out: wake up",
					[](const Call& c) { return CoD::Knockout::Choose(c.actor, CoD::Knockout::Choice::WakeUp); } },
				{ "KO", kKoUntie, kKoUntie, "knocked out: untie",
					[](const Call& c) { CoD::Captivity::UntieStranger(c.actor, false); return true; } },
			};
			for (const auto& route : routes) {
				if (route.func == a_func && a_choice >= route.first && a_choice <= route.last) {
					return &route;
				}
			}
			return nullptr;
		}

		int FirstChoice(const Action& a_action) { return a_action.choices.empty() ? kNoChoice : a_action.choices[0]; }

		bool Routed(const Action& a_action)
		{
			const std::string_view func = a_action.func;
			return func.starts_with("AMP:"sv) || FindRoute(func, FirstChoice(a_action)) != nullptr;
		}

		// an action without a route was asked for all the same: say so, do nothing
		void SayNotPorted(const char* a_label, std::string_view a_what)
		{
			CoD::Notify(std::format("{}: not ported yet", a_label ? a_label : "This action"));
			logger::info("actions: {} was requested and is not ported yet - nothing done", a_what);
		}

		bool Dispatch(const Action& a_action, RE::Actor* a_target, const V& a_view)
		{
			if (!a_target) {
				return false;
			}
			if (std::string_view(a_action.func).starts_with("AMP:"sv)) {
				return DispatchAmputator(a_action, a_target);
			}
			const int   first = FirstChoice(a_action);
			const auto* route = FindRoute(a_action.func, first);
			if (!route) {
				SayNotPorted(a_action.label, std::format("{} ({})", a_action.id, a_action.func));
				return false;
			}
			const bool ok = route->run({ a_target, first, a_action.choices.size() > 1 ? a_action.choices[1] : kNoChoice, a_view });
			logger::info("actions: {} -> {} on {} {:08X}{}", a_action.id, route->what, a_target->GetDisplayFullName(), a_target->GetFormID(), ok ? "" : " - refused");
			return ok;
		}

		// ---- requests from the panel ---------------------------------------------------------------------------
		struct Pending
		{
			Action                                action;
			RE::ActorHandle                       target;
			std::uint64_t                         epoch;
			bool                                  closeDialogue;
			std::chrono::steady_clock::time_point since;
		};
		std::mutex           g_pendingLock;
		std::vector<Pending> g_pending;

		bool DialogueOpen()
		{
			auto* ui = RE::UI::GetSingleton();
			return ui && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME);
		}

		// ---- the action table ----------------------------------------------------------------------------------
		Action Btn(const char* a_id, const char* a_label, const char* a_tip, const char* a_func, std::vector<int> a_choices = {})
		{
			return Action{ a_id, a_label, a_tip, a_func, std::move(a_choices) };
		}
		Action More(const char* a_id, const char* a_label, const char* a_tip, const char* a_func, std::vector<int> a_choices = {})
		{
			Action a{ a_id, a_label, a_tip, a_func, std::move(a_choices) };
			a.kind = K::More;
			return a;
		}
		Action Tog(const char* a_id, const char* a_label, const char* a_tip, const char* a_func, std::vector<int> a_choices, bool (*a_on)(const V&))
		{
			Action a{ a_id, a_label, a_tip, a_func, std::move(a_choices) };
			a.kind = K::Toggle;
			a.on = a_on;
			return a;
		}
		Action Opt(const char* a_id, const char* a_label, const char* a_func, int a_choice)
		{
			Action a{ a_id, a_label, nullptr, a_func, { a_choice } };
			a.kind = K::Choice;
			return a;
		}
		Action Danger(Action a)
		{
			a.danger = true;
			a.confirm = true;
			return a;
		}
		Action Blocked(Action a, const char* (*a_why)(const V&))
		{
			a.blocked = a_why;
			return a;
		}
		Action Group(const char* a_id, const char* a_label, const char* a_tip, const char* a_func)
		{
			Action a = More(a_id, a_label, a_tip, a_func);
			a.noActor = true;
			return a;
		}

		const char* NotTied(const V& v) { return v.tied ? nullptr : "She is not tied"; }
		// DOM_Actor.EnterCuffed (A 6589): only a slave that can walk; the type she wears takes it off again
		const char* CanCuff(const V& v) { return v.tied ? "She is held in place" : nullptr; }
		const char* NotCuffed(const V& v) { return v.cuffsKind >= 0 ? nullptr : "She wears none of these"; }
		const char* NoBlindfold(const V& v) { return v.blindfold ? nullptr : "She wears no blindfold"; }
		const char* NeedsLeash(const V&) { return CoD::CoreKeys::LeashFramework() ? nullptr : "Needs Leash Framework (Leash.esm)"; }

		// Body tab: a level of a limb can go only while it is still there
		template <int Limb, int Rank>
		const char* CanCut(const V& v)
		{
			if (!v.amputator) {
				return "Needs Amputator Framework Reborn";
			}
			return v.limbs[Limb] >= Rank ? "Already gone" : nullptr;
		}
		template <int Limb>
		std::vector<Action> CutRow(const char* a_hand, const char* a_mid, const char* a_upper, const char* a_ids[3], const char* a_funcs[3])
		{
			return { Blocked(Danger(Btn(a_ids[0], a_hand, "Cut it off. She will be fitted with an iron cap or leg in a day or two", a_funcs[0])), CanCut<Limb, 0>),
				Blocked(Danger(Btn(a_ids[1], a_mid, "Cut it off. She will be fitted with an iron cap or leg in a day or two", a_funcs[1])), CanCut<Limb, 1>),
				Blocked(Danger(Btn(a_ids[2], a_upper, "Cut it off. She will be fitted with an iron cap or leg in a day or two", a_funcs[2])), CanCut<Limb, 2>) };
		}
		const char* AnyLimbGone(const V& v)
		{
			if (!v.amputator) {
				return "Needs Amputator Framework Reborn";
			}
			return std::ranges::any_of(v.limbs, [](int r) { return r >= 0; }) ? nullptr : "She has all her limbs";
		}
		const char* CanRegrow(const V& v)
		{
			if (const char* why = AnyLimbGone(v)) {
				return why;
			}
			return v.regrowthPotion ? nullptr : "You have no Potion of Regrowth";
		}
		const char* OnDuty(const V& v) { return v.onDuty ? "She is on duty" : nullptr; }

		std::vector<Tab> BuildTabs()
		{
			std::vector<Tab> tabs;
			tabs.push_back({ "tab_orders", "Orders", "Orders", "Follow, wait, stand, distances, come here", {
				{ "Follow distance", {
					Opt("dist_follow_tight", "Tight", "DOMDoFollowMenu", 0), Opt("dist_follow_close", "Close", "DOMDoFollowMenu", 1),
					Opt("dist_follow_near", "Near", "DOMDoFollowMenu", 2), Opt("dist_follow_long", "Long", "DOMDoFollowMenu", 3) }, true },
				{ "Wait distance", {
					Opt("dist_wait_tight", "Tight", "DOMDoWaitMenu", 0), Opt("dist_wait_close", "Close", "DOMDoWaitMenu", 1),
					Opt("dist_wait_near", "Near", "DOMDoWaitMenu", 2), Opt("dist_wait_long", "Long", "DOMDoWaitMenu", 3),
					Opt("dist_wait_far", "Far", "DOMDoWaitMenu", 4), Opt("dist_wait_veryfar", "Very far", "DOMDoWaitMenu", 5) }, true },
				{ "Move", {
					Btn("come_here", "Come here", "She walks up to you", "DOMDoUpkeeping", { 3 }),
					Btn("look_at_me", "Look at me", "She raises her eyes to you", "DOMDoUpkeeping", { 1 }),
					Btn("turn_around", "Turn around", "She turns and shows herself", "DOMDoUpkeeping", { 2 }),
					More("follow_actor", "Follow actor", "Pick someone for her to follow", "DOMDoUpkeeping", { 4 }),
					More("order_to", "Order to", "Send her on an errand", "DOMDoFavor"),
					More("pose", "Pose for me", "Chair, light, flowers, drinks, dance, music", "DOMDoPoseMenu"),
					More("sexy_pose", "Sexy pose", "Submissive and revealing poses", "DOMSexyPoseMenu") } },
				{ "Rules on the move", {
					Tog("walk_on_four", "Walk on all fours", "She crawls instead of walking", "DOMDoWalkOnFour", {}, [](const V& v) { return v.walkOnFour; }) } },
				{ "Belongings", {
					Btn("inventory", "Open inventory", "Her belongings", "DOMDoOpenInventory"),
					Btn("bundle", "Open bundle", "The clothes and gear she may not wear right now", "DOMDoOpenInventoryBag") } } } });

			tabs.push_back({ "tab_nature", "Nature", "Her Nature", "Personality, training, conduct rules", {
				{ "Conduct", {
					Tog("respectful", "Respectful", "Addresses you as master", "DOMDoBeRespectful", {}, [](const V& v) { return v.respectful; }),
					Tog("silent", "Silent", "Speaks only when asked", "DOMDoBeSilent", {}, [](const V& v) { return v.silent; }),
					Tog("fight_for_me", "Fight for me", "Joins your fights", "DOMDoFightForMe", {}, [](const V& v) { return v.fight; }) } },
				{ "Read more", {
					Btn("read_personality", "Personality", "Her personality in full", "DOMDoStatusMenu", { 0 }),
					Btn("read_feelings", "Feelings", "How she feels about you and others", "DOMDoStatusMenu", { 1 }),
					Btn("read_mood", "Mood", "Her mood and why", "DOMDoStatusMenu", { 2 }),
					Btn("read_status", "Full status", "The full status report", "DOMDoStatusMenu", { 3 }) } } } });

			tabs.push_back({ "tab_clothes", "Clothes", "Clothing", "Clothing rules, stripping, weapons", {
				{ "Rules", {
					Tog("naked", "Keep naked", "She stays naked until you allow clothes", "DOMDoClothesMenu", { 4 }, [](const V& v) { return v.naked; }),
					Tog("wear_armor", "Wear armor", "She may wear armor", "DOMDoClothesMenu", { 7 }, [](const V& v) { return v.armor; }),
					Tog("hold_weapons", "Hold weapons", "She may carry her weapons", "DOMDoClothesMenu", { 6 }, [](const V& v) { return v.weapons; }) } },
				{ "Strip", {
					Btn("rip_off", "Rip off item", "Tear one piece off her", "DOMDoClothesMenu", { 0 }),
					Btn("rip_off_all", "Rip off everything", "Tear all her clothes off", "DOMDoClothesMenu", { 1 }),
					Btn("order_strip", "Order to strip", "She undresses herself", "DOMDoClothesMenu", { 2 }),
					Btn("strip_all", "Strip entirely", "She removes everything", "DOMDoClothesMenu", { 3 }),
					Btn("re_equip", "Re-equip inventory", "She dresses from her own belongings", "DOMDoClothesMenu", { 5 }) } } } });

			// Rope and furniture: Diary of Mine asked for the pose in one more wheel. That wheel is gone, so these run
			// at once: the rope in the kneeling pose (or the pose she is held in), the furniture in the first pose of its list.
			tabs.push_back({ "tab_restrain", "Restrain", "Restraints", "Rope, chains, furniture, gag, blindfold", {
				{ "Rope and furniture", {
					Btn("tie_up", "Tie up", "Tie her up on the spot. Choosing the pose is not ported yet", "DOMDoTieUpMenu", { 0 }),
					Btn("chains", "Chains", "Chain her in place, in the first pose of the list. Choosing the pose is not ported yet", "DOMDoTieUpMenu", { 1 }),
					Btn("post", "Post", "Bind her to a post, in the first pose of the list. Choosing the pose is not ported yet", "DOMDoTieUpMenu", { 2 }),
					Btn("cage", "Cage", "Lock her in a cage, in the first pose of the list. Choosing the pose is not ported yet", "DOMDoTieUpMenu", { 3 }),
					Btn("cross", "Cross", "Bind her to a cross, in the first pose of the list. Choosing the pose is not ported yet", "DOMDoRestrainMenu", { 4 }),
					Btn("pillory", "Pillory", "Lock her in a pillory, in the first pose of the list. Choosing the pose is not ported yet", "DOMDoRestrainMenu", { 5 }),
					Btn("wheel", "Wheel", "Bind her to a wheel, in the first pose of the list. Choosing the pose is not ported yet", "DOMDoRestrainMenu", { 6 }) } },
				{ "Devices", {
					Tog("gag", "Gag", "A cloth gag in her mouth; any gag she wears comes off", "DOMDoTieUpMenu", { 5, 0 }, [](const V& v) { return v.gag; }),
					Tog("blindfold", "Blindfold", "An eye mask over her eyes, or the blindfold she wears off again", "DOMDoTieUpMenu", { 6 },
						[](const V& v) { return v.blindfold; }),
					Tog("cuffs", "Cuffs", "Rope cuffs on her wrists, or off again", "DOMDoTieUpMenu", { 7 }, [](const V& v) { return v.cuffs; }) } },
				{ "Gags and plugs", {
					Tog("gag_ball", "Ball gag", "A ball gag; any gag she wears comes off", "DOMDoTieUpMenu", { 5, 1 }, [](const V& v) { return v.gagKind == 2; }),
					Tog("gag_ring", "Ring gag", "A ring gag; any gag she wears comes off", "DOMDoTieUpMenu", { 5, 2 }, [](const V& v) { return v.gagKind == 3; }),
					Tog("gag_bit", "Log bit", "A wooden bit; any gag she wears comes off", "DOMDoTieUpMenu", { 5, 3 }, [](const V& v) { return v.gagKind == 4; }),
					Tog("plug_vaginal", "Vaginal plug", "A plug, or out again", "DOMDoTieUpMenu", { 5, 4 }, [](const V& v) { return v.plugVaginal; }),
					Tog("plug_anal", "Anal plug", "A plug, or out again", "DOMDoTieUpMenu", { 5, 5 }, [](const V& v) { return v.plugAnal; }) } },
				{ "Blindfolds and hoods", {
					Btn("blind_leather", "Leather", "A leather blindfold", "DOMDoTieUpMenu", { 6, 0 }),
					Btn("blind_dd", "DD", "The Devious Devices style blindfold", "DOMDoTieUpMenu", { 6, 1 }),
					Btn("blind_black", "Black", "A black blindfold", "DOMDoTieUpMenu", { 6, 2 }),
					Btn("hood_cloth", "Cloth hood", "A cloth hood over her head", "DOMDoTieUpMenu", { 6, 3 }),
					Btn("hood", "Hood", "An executioner hood", "DOMDoTieUpMenu", { 6, 4 }),
					Btn("hood_db", "DB hood", "The Dark Brotherhood hood", "DOMDoTieUpMenu", { 6, 5 }),
					Btn("blind_random", "Random", "One of them, at random", "DOMDoTieUpMenu", { 6, 7 }),
					Blocked(Btn("blind_remove", "Remove", "The blindfold or hood comes off", "DOMDoTieUpMenu", { 6, 6 }), NoBlindfold) } },
				{ "Cuffs and arm devices", {
					Blocked(Tog("cuffs_back", "Behind", "Wrists cuffed behind her back", "DOMDoTieUpMenu", { 7, 0 }, [](const V& v) { return v.cuffsKind == 0; }), CanCuff),
					Blocked(Tog("cuffs_front", "Front", "Wrists cuffed in front", "DOMDoTieUpMenu", { 7, 1 }, [](const V& v) { return v.cuffsKind == 1; }), CanCuff),
					Blocked(Tog("cuffs_crossed", "Crossed", "Wrists crossed in front, prisoner cuffs", "DOMDoTieUpMenu", { 7, 2 }, [](const V& v) { return v.cuffsKind == 2; }),
						CanCuff),
					Blocked(Tog("cuffs_boxtied", "Box-tied", "Arms tied behind, forearms together", "DOMDoTieUpMenu", { 7, 3 }, [](const V& v) { return v.cuffsKind == 3; }),
						CanCuff),
					Blocked(Tog("cuffs_yoke", "Yoke", "A wooden yoke over her neck and wrists", "DOMDoTieUpMenu", { 7, 4 }, [](const V& v) { return v.cuffsKind == 4; }), CanCuff),
					Blocked(Tog("cuffs_armbinder", "Armbinder", "Her arms bound together behind her", "DOMDoTieUpMenu", { 7, 5 }, [](const V& v) { return v.cuffsKind == 5; }),
						CanCuff),
					Blocked(Btn("uncuff", "Uncuff", "Every cuff, yoke or binder of these comes off", "DOMDoTieUpMenu", { 7, 6 }), NotCuffed) } },
				{ "Leash", {
					Blocked(Btn("leash_mine", "Leash", "Your leash on her collar; she follows you on it", "DOMDoLeash", { 0 }), NeedsLeash),
					Blocked(Btn("leash_chain", "Neck chain", "A chain on her neck", "DOMDoLeash", { 1 }), NeedsLeash),
					Blocked(Btn("leash_rope", "Neck rope", "A rope round her neck", "DOMDoLeash", { 2 }), NeedsLeash),
					Blocked(Btn("leash_runic", "Runic chain", "A runic chain on her neck", "DOMDoLeash", { 3 }), NeedsLeash),
					Blocked(Btn("leash_body", "Body rope", "A rope tied round her body", "DOMDoLeash", { 4 }), NeedsLeash),
					Blocked(More("leash_to", "Leash to", "Hand her leash to another slave", "DOMDoLeash", { 5 }), NeedsLeash),
					Blocked(More("leash_spot", "Tie to spot", "Tie her leash here: left, back, front, floor or right", "DOMDoLeash", { 6 }), NeedsLeash),
					Blocked(Btn("unleash", "Unleash", "Every leash on her comes off", "DOMDoLeash", { 7 }), NeedsLeash) } },
				{ "Release", {
					Btn("bag", "Put in bag", "Put her in a sack you carry", "DOMDoPutInBag"),
					Blocked(Btn("untie", "Untie", "Free her from the rope", "DOMDoUntie"), NotTied),
					Danger(Btn("release", "Set free", "She is no longer your slave: restraints off, free to go", "CODRelease")) } } } });

			tabs.push_back({ "tab_treat", "Treat", "Treatment", "Punish, praise, comfort, upkeep, marks", {
				{ "Discipline", {
					More("punish", "Punish", "The default punishment for her next reason (choosing type and reason is not ported yet)", "DOMDoAbuseMenu", { 0 }),
					More("threaten", "Threaten", "Threaten her about her next punishment reason", "DOMDoAbuseMenu", { 3 }),
					More("insult", "Insult", "The insult that hurts her most (degrade, demean, disgrace...)", "DOMDoAbuseMenu", { 2 }),
					More("praise", "Praise", "The default praise for her next reason (choosing type and reason is not ported yet)", "DOMDoAbuseMenu", { 4 }),
					More("comfort", "Comfort", "Care for her (guilt, threats and the rest are not on the panel yet)", "DOMDoAbuseMenu", { 5 }),
					More("flatter", "Flatter", "The flattery she likes best (sweet, dirty or friendly talk)", "DOMDoAbuseMenu", { 6 }),
					More("promise", "Promise", "Renew her promise, or promise freedom", "DOMDoAbuseMenu", { 7 }) } },
				{ "Upkeep", {
					More("bathing", "Bathing", "Shower, bathe you, bathe her", "DOMDoAbuseMenu", { 1, 0 }),
					More("drink", "Drink this", "Skooma, alcohol, potions", "DOMDoAbuseMenu", { 1, 5 }) } },
				{ "Marks", {
					Danger(Btn("mark", "Mark or unmark", "A slave mark on her skin; again to remove it", "CODMark")),
					Danger(Btn("brand", "Brand or unbrand", "A burnt brand; again to remove it", "CODBrand")) } } } });

			tabs.push_back({ "tab_labour", "Labour", "Labour", "Sweeping, mining, wood, cooking, foraging", {
				{ "Work", {
					Blocked(Btn("work_sweep", "Sweeping", "Clean the mess around here", "DOMDoStatusMenu", { 7, 0 }), OnDuty),
					Blocked(Btn("work_mine", "Mining", "Work the nearest ore vein", "DOMDoStatusMenu", { 7, 1 }), OnDuty),
					Blocked(Btn("work_wood", "Cut wood", "Chop firewood", "DOMDoStatusMenu", { 7, 2 }), OnDuty),
					Blocked(Btn("work_cook", "Cook", "Cook at the nearest fire", "DOMDoStatusMenu", { 7, 3 }), OnDuty),
					Blocked(Btn("work_forage", "Forage", "Gather from the land", "DOMDoStatusMenu", { 7, 4 }), OnDuty),
					Blocked(Btn("work_harvest", "Harvest", "Harvest the crops", "DOMDoStatusMenu", { 7, 5 }), OnDuty),
					Blocked(Btn("work_create", "Create", "Craft at the nearest station", "DOMDoStatusMenu", { 7, 6 }), OnDuty),
					Danger(Blocked(More("jail", "Go to jail", "Locked up, standing, tied or cuffed", "DOMDoStatusMenu", { 7, 7 }), OnDuty)) } } } });

			tabs.push_back({ "tab_train", "Train", "Training", "Attention, inspection, kissing, permissions", {
				{ "Lessons", {
					More("attention", "Attention", "Pose, display, kneel, stand", "DOMDoTrainingMenu", { 4 }),
					More("kiss", "Kiss", "Short, loving, long, forced...", "DOMDoTrainingMenu", { 5 }),
					More("inspect", "Inspect", "Front, back, floor, display", "DOMDoTrainingMenu", { 6 }),
					More("masturbate", "Masturbate", "Standing, kneeling, laying", "DOMDoTrainingMenu", { 7 }) } },
				{ "Permissions", {
					Tog("climax", "Allowed to climax", "Otherwise denied until you allow it", "DOMDoTrainingMenu", { 3 }, [](const V& v) { return v.orgasmAllowed; }) } } } });

			tabs.push_back({ "tab_intimacy", "Intimacy", "Intimacy", "Scenes with her and others", {
				{ "Scenes", {
					More("sex", "Sex", "Vaginal, oral, anal, kinky, threesome...", "DOMDoTrainingMenu", { 2 }),
					More("rape", "Rape", "Forced, with the same partner choices", "DOMDoTrainingMenu", { 1 }) } } } });

			static const char* kArmL[3]{ "amp_arm_l_0", "amp_arm_l_1", "amp_arm_l_2" };
			static const char* kArmR[3]{ "amp_arm_r_0", "amp_arm_r_1", "amp_arm_r_2" };
			static const char* kLegL[3]{ "amp_leg_l_0", "amp_leg_l_1", "amp_leg_l_2" };
			static const char* kLegR[3]{ "amp_leg_r_0", "amp_leg_r_1", "amp_leg_r_2" };
			static const char* kArmLF[3]{ "AMP:cut:0:0", "AMP:cut:0:1", "AMP:cut:0:2" };
			static const char* kArmRF[3]{ "AMP:cut:1:0", "AMP:cut:1:1", "AMP:cut:1:2" };
			static const char* kLegLF[3]{ "AMP:cut:2:0", "AMP:cut:2:1", "AMP:cut:2:2" };
			static const char* kLegRF[3]{ "AMP:cut:3:0", "AMP:cut:3:1", "AMP:cut:3:2" };
			tabs.push_back({ "tab_body", "Body", "Her Body", "Limbs (Amputator Framework Reborn): cut, prosthetics, regrowth", {
				{ "Left arm", CutRow<0>("Hand", "Forearm", "Whole arm", kArmL, kArmLF), true },
				{ "Right arm", CutRow<1>("Hand", "Forearm", "Whole arm", kArmR, kArmRF), true },
				{ "Left leg", CutRow<2>("Foot", "Lower leg", "Whole leg", kLegL, kLegLF), true },
				{ "Right leg", CutRow<3>("Foot", "Lower leg", "Whole leg", kLegR, kLegRF), true },
				{ "Care", {
					Blocked(Btn("amp_fit", "Fit prosthetics", "Iron caps over her stumps, iron legs she can walk on", "AMP:fit"), AnyLimbGone),
					Blocked(Btn("amp_heal", "Potion of Regrowth", "Give her a Potion of Regrowth: every limb grows back", "AMP:heal"), CanRegrow) } } } });

			tabs.push_back({ "tab_group", "Group", "All Slaves", "Orders for every slave nearby", {
				{ "Everyone nearby", {
					Group("all_orders", "Orders", "Follow, wait, stand for everyone", "DOMAllOrderMenu"),
					Group("all_status", "Status", "Status, tasks and jail for everyone", "DOMAllStatusMenu"),
					Group("all_treat", "Treatment", "Discipline for everyone", "DOMAllAbuseMenu"),
					Group("all_train", "Training", "Lessons for everyone", "DOMAllTrainingMenu"),
					Group("all_clothes", "Clothes", "Clothing rules for everyone", "DOMAllClothesMenu"),
					Group("all_upkeep", "Upkeep", "Bathing, drinks for everyone", "DOMAllUpkeepingMenu"),
					Group("all_attention", "Attention", "Kneel, display, stand for everyone", "DOMAllAttentionMenu") } } } });

			// what has no native route is shown greyed with "Not ported yet"
			for (auto& tab : tabs) {
				for (auto& section : tab.sections) {
					for (auto& action : section.actions) {
						action.ported = Routed(action);
					}
				}
			}
			return tabs;
		}
	}

	const std::vector<Tab>& Tabs()
	{
		static const std::vector<Tab> tabs = BuildTabs();
		return tabs;
	}

	const std::vector<Action>& Commands(const Slave::View& a_view)
	{
		thread_local std::vector<Action> bar;
		bar.clear();
		auto mode = [](const char* a_id, const char* a_label, const char* a_tip, const char* a_func, bool (*a_on)(const V&)) {
			Action a{ a_id, a_label, a_tip, a_func, {} };
			a.kind = K::Toggle;
			a.on = a_on;
			return a;
		};
		// pressing the current order again does nothing new: blocked instead
		Action follow = mode("cmd_follow", "Follow", "Follow me", "DOMDoFollowMe", [](const V& v) { return v.following; });
		follow.blocked = [](const V& v) -> const char* { return v.following ? "Already following you" : nullptr; };
		Action wait = mode("cmd_wait", "Wait", "Wait here, moving around freely", "DOMDoWaitSandbox", [](const V& v) { return v.waiting; });
		wait.blocked = [](const V& v) -> const char* { return v.waiting ? "Already waiting" : nullptr; };
		Action stand = mode("cmd_stand", "Stand", "Stand still on the spot", "DOMDoStandStill", [](const V& v) { return v.standing; });
		stand.blocked = [](const V& v) -> const char* { return v.standing ? "Already standing still" : nullptr; };
		bar.push_back(std::move(follow));
		bar.push_back(std::move(wait));
		bar.push_back(std::move(stand));

		Action dress{ a_view.naked ? "cmd_dress" : "cmd_strip", a_view.naked ? "Dress" : "Strip", a_view.naked ? "Allow her clothes again" : "Keep her naked", "DOMDoClothesMenu", { 4 } };
		dress.kind = K::Toggle;
		dress.on = [](const V& v) { return v.naked; };
		bar.push_back(std::move(dress));

		if (a_view.tied) {
			bar.push_back(Btn("cmd_untie", "Untie", "Free her from the rope", "DOMDoUntie"));
		} else {
			bar.push_back(Btn("cmd_tie", "Tie up", "Tie her up on the spot", "DOMDoTieUpMenu", { 0 }));
		}
		bar.push_back(Btn("cmd_bag", "Bag", "Put her in a sack you carry", "DOMDoPutInBag"));
		for (auto& action : bar) {
			action.ported = Routed(action);
		}
		return bar;
	}

	const char* Blocked(const Action& a_action, const Slave::View& a_view)
	{
		if (!a_action.ported) {
			return kNotPorted;
		}
		return a_action.blocked ? a_action.blocked(a_view) : nullptr;
	}

	void Request(const Action& a_action, RE::ActorHandle a_target, std::uint64_t epoch)
	{
		const bool close = a_action.kind == K::Button || a_action.kind == K::More;
		std::scoped_lock lock(g_pendingLock);
		if (!WorldSession::Valid(epoch)) {
			return;
		}
		g_pending.push_back({ a_action, a_target, epoch, close, std::chrono::steady_clock::now() });
	}

	bool InFlight()
	{
		{
			std::scoped_lock lock(g_pendingLock);
			if (!g_pending.empty()) {
				return true;
			}
		}
		std::scoped_lock lock(g_busyLock);
		return g_busy;
	}

	void Reset()
	{
		{
			std::scoped_lock lock(g_pendingLock);
			g_pending.clear();
		}
		std::scoped_lock lock(g_busyLock);
		++g_generation;
		g_busy = false;
	}

	void Tick()
	{
		if (!WorldSession::ready) {
			return;
		}
		{
			std::scoped_lock lock(g_busyLock);
			if (g_busy) {
				if (std::chrono::steady_clock::now() - g_busySince < kBusyLife) {
					return;
				}
				logger::warn("actions: the Amputator call did not answer in {} s - no longer waited for", kBusyLife.count());
				++g_generation;
				g_busy = false;
			}
		}
		std::optional<Pending> run;
		{
			std::scoped_lock lock(g_pendingLock);
			while (!g_pending.empty() && !WorldSession::Valid(g_pending.front().epoch)) {
				g_pending.erase(g_pending.begin());
			}
			if (g_pending.empty()) {
				return;
			}
			auto& p = g_pending.front();
			if (p.closeDialogue && DialogueOpen()) {
				if (std::chrono::steady_clock::now() - p.since > std::chrono::seconds(3)) {
					logger::warn("actions: dialogue did not close; cancelling {}", p.action.id);
					g_pending.erase(g_pending.begin());
					return;
				}
				RE::UIMessageQueue::GetSingleton()->AddMessage(RE::DialogueMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
				return;
			}
			run = std::move(p);
			g_pending.erase(g_pending.begin());
		}
		auto actor = run->target.get();
		if (!actor || !WorldSession::Valid(run->epoch) || !Slave::IsPlayerSlave(actor.get())) {
			return;
		}
		const auto view = Slave::Read(actor.get());
		if (!run->action.ported) {
			SayNotPorted(run->action.label, std::format("{} ({})", run->action.id, run->action.func));
			return;
		}
		if (run->action.blocked && run->action.blocked(view)) {
			return;
		}
		Dispatch(run->action, actor.get(), view);
	}

	bool KnockedOutRouted(int a_choice) { return FindRoute("KO"sv, a_choice) != nullptr; }

	bool RunKnockedOut(RE::Actor* a_target, int a_choice, const char* a_label)
	{
		if (!a_target) {
			return false;
		}
		const auto* route = FindRoute("KO"sv, a_choice);
		if (!route) {
			SayNotPorted(a_label, std::format("knocked-out menu choice {}", a_choice));
			return false;
		}
		const V    none;
		const bool ok = route->run({ a_target, a_choice, kNoChoice, none });
		logger::info("actions: {} on {} {:08X}{}", route->what, a_target->GetDisplayFullName(), a_target->GetFormID(), ok ? "" : " - refused");
		return ok;
	}

	void LogCoverage()
	{
		int routed = 0, other = 0, unported = 0;
		for (const auto& tab : Tabs()) {
			for (const auto& section : tab.sections) {
				for (const auto& action : section.actions) {
					if (!action.ported) {
						++unported;
					} else if (std::string_view(action.func).starts_with("AMP:"sv)) {
						++other;
					} else {
						++routed;
					}
				}
			}
		}
		logger::info("actions: {} panel action(s) run natively, {} call Amputator Framework Reborn, {} not ported yet (shown greyed)", routed, other, unported);
	}
}
