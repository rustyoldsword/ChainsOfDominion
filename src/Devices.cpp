#include "Devices.h"

#include "ActorAlias.h"
#include "Animations.h"
#include "Captivity.h"
#include "Diary.h"
#include "Forms.h"
#include "Items.h"
#include "Personality.h"
#include "Registry.h"
#include "Settings.h"
#include "Shim.h"
#include "Vm.h"

#include <random>

// Diary of Mine 8.5.6f sources: DOM_ZAZ.psc (Z), DOM_ZAD.psc (D), DOM_PAH.psc (P), DOM_Actor.psc (A), DOM_Keys.psc (K),
// DOM_Interactor.psc (I), DOM_Equip.psc (E). Line numbers in the comments. "DoM bug, fixed" marks a deliberate change.
namespace CoD::Devices
{
	namespace
	{
		using namespace Gear;

		// ------------------------------------------------------------------------------------------- plugins
		RE::TESDataHandler* Data() { return RE::TESDataHandler::GetSingleton(); }

		bool Loaded(std::string_view a_plugin)  // Game.GetModByName(x) != 255
		{
			auto* data = Data();
			const auto* file = data ? data->LookupModByName(a_plugin) : nullptr;
			return file && file->compileIndex != 0xFF;
		}

		template <class T = RE::TESForm>
		T* FromFile(RE::FormID a_id, std::string_view a_plugin)  // Game.GetFormFromFile
		{
			auto* data = Data();
			auto* form = data && Loaded(a_plugin) ? data->LookupForm(a_id, a_plugin) : nullptr;
			return form ? form->As<T>() : nullptr;
		}

		// Keyword.GetKeyword(editorID): case-insensitive, any plugin
		std::unordered_map<std::string, RE::BGSKeyword*> g_keywordsByName;

		RE::BGSKeyword* KeywordNamed(std::string_view a_editorID)
		{
			if (g_keywordsByName.empty()) {
				if (auto* data = Data()) {
					for (auto* kw : data->GetFormArray<RE::BGSKeyword>()) {
						if (kw && kw->GetFormEditorID() && *kw->GetFormEditorID()) {
							g_keywordsByName.emplace(Lower(kw->GetFormEditorID()), kw);
						}
					}
				}
			}
			const auto it = g_keywordsByName.find(Lower(a_editorID));
			return it == g_keywordsByName.end() ? nullptr : it->second;
		}

		template <class T>
		T* Own(std::string_view a_property)  // a property of DOM_ZAZ as the plugin binds it
		{
			return Forms::PropAs<T>("DOM_ZAZ", a_property);
		}

		// ------------------------------------------------------------------------------------------- the forms
		struct Keys
		{
			// the plugin's own (DOM_ZAZ properties, D 35-37)
			RE::BGSKeyword *DOMIsDevice{}, *DOMWornDevice{}, *DOMWornBlindfold{}, *DOMWornGag{}, *DOMWornWrist{}, *DOMWornYoke{}, *DOMWornArmbinder{},
				*DOMWornCollar{}, *DOMWornCollarLeash{}, *DOMWornLeash{}, *DOMWornPlugAnal{}, *DOMWornPlugVaginal{}, *DOMNotDevice{}, *DOMWornCuffsFront{},
				*DOMWornCuffsCrossed{}, *DOMWornCuffsBack{}, *DOMWornCuffsBoxtied{}, *DOMPunisher{};
			// Home Sweet Home (Z 202-206), SBC (Z 411-421), Defeat (Z 422-423), Display Model (Z 410), Leash (Z 381)
			RE::BGSKeyword *PHHSHWornAnkles{}, *PHHSHWornDevice{}, *PHHSHWornWrist{}, *PHHSHWornYoke{};
			RE::BGSKeyword *sbcWornWrist{}, *sbcWornCollar{}, *SBC_KeywordCrawler{};
			RE::BGSKeyword *DefeatWornDevice{}, *DefeatActive{};
			RE::BGSKeyword *dse_dm_KeywordFurniture{}, *LF_Leash{};
			// ZaZ (Z 290-312)
			RE::BGSKeyword *zbfFurniture{}, *zpfFurniture{}, *zbfWornDevice{}, *zbfWornWrist{}, *zbfWornEffectWrist{}, *zbfWornBelt{}, *zbfWornYoke{},
				*zbfWornElbows{}, *zbfWornGag{}, *zbfWornCollar{}, *zbfWornBlindfold{}, *zbfWornAnalPlug{}, *zbfWornVaginalPlug{}, *zbfEffectNoSprint{},
				*zbfEffectSlowMove{}, *zbfWeaponPunishment{}, *zbfEffectNoMove{}, *zbfFurnitureMilk1{}, *zbfFurnitureMilk2{}, *zbfFurnitureHasAnkleCuffs{},
				*zbfFurnitureHasWristCuffs{}, *zbfFurnitureWhippingDevice{}, *zbfFurnitureWhippingFromFront{};
			// Devious Devices (D 56-86)
			RE::BGSKeyword *zad_InventoryDevice{}, *zad_Lockable{}, *zad_DeviousBelt{}, *zad_DeviousCollar{}, *zad_DeviousSuit{}, *zad_DeviousPetSuit{},
				*zad_DeviousPonySuit{}, *zad_DeviousStraitJacket{}, *zad_DeviousArmbinder{}, *zad_DeviousArmbinderElbow{}, *zad_DeviousArmCuffs{},
				*zad_DeviousCuffsFront{}, *zad_DeviousYoke{}, *zad_BoundCombatDisableKick{}, *zad_DeviousPlugVaginal{}, *zad_DeviousPlugAnal{},
				*zad_DeviousBlindfold{}, *zad_DeviousAnkleShackles{}, *zad_DeviousLegCuffs{}, *zad_DeviousHobbleSkirt{}, *zad_EffectForcedWalk{},
				*zad_Property_Humiliating{}, *zad_DeviousGag{}, *dse_PlugAnal{};
			// what Devious Devices itself counts as "arms not free" (DD to OAR's "Arms free" preset, 18.12) beyond the
			// keywords above, and its heavy bondage umbrella
			RE::BGSKeyword *zad_DeviousYokeBB{}, *zad_DeviousElbowTie{}, *zad_DeviousPonyGear{}, *zad_DeviousHeavyBondage{};
			// Paradise Halls (P 272-275); PAHCore.Pah_Dwarven_Device is a property of PAH's own quest (read when PAH is there)
			RE::BGSKeyword *PAHCountsAsNaked{}, *PAHRestraint{}, *PAHRestraintLeash{}, *PAHPainGiver{}, *Pah_Dwarven_Device{};
		};

		struct Items_
		{
			// ZaZ restraints (Z 233-258)
			RE::TESForm *zbfCuffsLeatherBinds{}, *zbfCuffsRope01{}, *zbfCuffsIronBlack{}, *zbfCuffsSimpleBlack{}, *zbfCuffsGSB{}, *zbfYokeWood01{},
				*zbfYokeMetal03{}, *zbfWristArmbinder01{}, *zbfWristSimpleBlack{}, *zbfGagCloth{}, *zbfGagBall{}, *zbfGagRing{}, *zbfGagLog{},
				*zbfBlindHood{}, *zbfBlindfoldMesh{}, *zbfBlindfold{}, *zbfBlindfold1{}, *zbfBlindfold2{}, *zbfBlindfold4{}, *zbfCollarIronBlack{},
				*zbfCollarSimpleBlack{}, *zbfCollarRope01{}, *zbfAnkleSteel{}, *zbfAnkleIronHDT{}, *zbfWeaponCane{}, *zbfWeaponBrandingIron{};
			RE::TESFaction *zbfFactionSlave{}, *zbfFactionSlaver{}, *zbfFactionGagAllowTalk{};
			RE::TESQuest*   zazQuest{};  // zbfSexLab (Z 225)
			// ZaZ furniture (Z 263-288)
			RE::TESFurniture *ZbfPole{}, *ZbfPoleBondage01{}, *ZbfCrossRoped01{}, *ZbfTCross{}, *ZbfXCross{}, *ZbfXCrossDark{}, *ZbfHPillory{},
				*ZbfPillory01{}, *ZbfPillorySingle{}, *ZbfStocks{}, *ZbfStocksKneeling{}, *ZbfRack{}, *ZbfWheel{}, *ZbfWheel01{}, *ZbfPony{},
				*ZbfPonyWoodenPony01{}, *ZbfVerticalStocks{}, *ZbfBondagePoleStanding{}, *zbfTorturePole02{}, *zbfXCrossOutdoor{}, *zbfTreeBondage02{},
				*zbfHorizontalPole{};
			RE::BGSListForm* ZazFurnitureList{};
			// Leash Framework (Z 383-388)
			RE::TESObjectARMO *LF_LeashBodyRope{}, *LF_LeashHandChain{}, *LF_LeashNeckChain{}, *LF_LeashNeckRope{}, *LF_LeashNeckRunic{};
			// Devious Devices (D 45-47)
			RE::TESQuest* zadQuest{};  // zadLibs
			RE::TESForm * zad_plugPrimitiveVaginal{}, *zad_plugPrimitiveAnal{};
			// PAH's PAHWhip, AYGAS / HSH quests (their furniture properties are read when asked)
			RE::TESQuest *aygasQuest{}, *hshQuest{}, *pahQuest{};
		};

		Keys   k;
		Items_ z;
		bool   g_hasZaz{ false }, g_hasZad{ false }, g_hasGSPoses{ false };
		int    g_zazVersion{ -1 };

		// --- the plugin's own and the game's items, as DOM_ZAZ's properties bind them
		RE::TESForm* DOMCuffsRope() { return Own<RE::TESForm>("DOMCuffsRope"); }
		RE::TESForm* DOMWristRope() { return Own<RE::TESForm>("DOMWristRope"); }
		RE::TESForm* PrisonerCuffs(int a_n) { return Own<RE::TESForm>(a_n == 1 ? "PrisonerCuffs1" : a_n == 2 ? "PrisonerCuffs2" : "PrisonerCuffs3"); }
		RE::TESForm* ArmorGag() { return Own<RE::TESForm>("ArmorGag"); }
		RE::TESForm* MothPriestBlindfold() { return Own<RE::TESForm>("DLC1ClothesMothPriestBlindfold"); }

		// --------------------------------------------------------------------------------- worn keywords
		// the keywords of every worn armor, read once per question (Actor.WornHasKeyword)
		struct Worn
		{
			std::vector<RE::TESObjectARMO*> items;

			explicit Worn(RE::Actor* a_actor)
			{
				if (!a_actor) {
					return;
				}
				for (auto& [object, data] : a_actor->GetInventory([](RE::TESBoundObject& a_obj) { return a_obj.IsArmor(); })) {
					if (data.first > 0 && data.second && data.second->IsWorn()) {
						if (auto* armor = object->As<RE::TESObjectARMO>()) {
							items.push_back(armor);
						}
					}
				}
			}

			[[nodiscard]] bool Has(const RE::BGSKeyword* a_keyword) const
			{
				return a_keyword && std::ranges::any_of(items, [a_keyword](RE::TESObjectARMO* a) { return a->HasKeyword(a_keyword); });
			}
			[[nodiscard]] bool Any(std::initializer_list<const RE::BGSKeyword*> a_keywords) const
			{
				return std::ranges::any_of(a_keywords, [this](const RE::BGSKeyword* kw) { return Has(kw); });
			}
			[[nodiscard]] bool Wears(const RE::TESForm* a_form) const
			{
				return a_form && std::ranges::any_of(items, [a_form](RE::TESObjectARMO* a) { return a == a_form; });
			}
		};

		bool Kw(RE::TESForm* a_form, const RE::BGSKeyword* a_keyword)  // form.HasKeyword (None keyword = false)
		{
			auto* keywords = a_form && a_keyword ? a_form->As<RE::BGSKeywordForm>() : nullptr;
			return keywords && keywords->HasKeyword(a_keyword);
		}

		// The plugin's own fall-back items carry none of the keywords below (ArmorGag, the Moth Priest blindfold, the
		// prisoner cuffs, the execution hoods): DoM still treated them as devices because it put them on itself and kept
		// the state in its own flags. Here they are recognised by what they are - an addition, so that the sheet flags
		// computed from what is worn (RefreshStatus) agree with what the orders put on.
		bool IsOwnGag(RE::TESForm* a_form) { return a_form && a_form == ArmorGag(); }
		bool IsOwnBlindfold(RE::TESForm* a_form)
		{
			return a_form && (a_form == MothPriestBlindfold() || a_form == Own<RE::TESForm>("ExecutionHood") || a_form == Own<RE::TESForm>("ExecutionHoodDB"));
		}
		bool IsOwnWrist(RE::TESForm* a_form)
		{
			return a_form && (a_form == DOMCuffsRope() || a_form == DOMWristRope() || a_form == PrisonerCuffs(1) || a_form == PrisonerCuffs(2) || a_form == PrisonerCuffs(3));
		}

		// ------------------------------------------------------------------------------- keyword tests (Z, D)
		bool ZadKwWrist(RE::TESForm* f) { return Kw(f, k.zad_DeviousCuffsFront) || Kw(f, k.zad_DeviousArmCuffs); }       // D 292
		bool ZadKwArmbinder(RE::TESForm* f) { return Kw(f, k.zad_DeviousArmbinderElbow) || Kw(f, k.zad_DeviousArmbinder); }  // D 319
		bool ZadKwPlugAnal(RE::TESForm* f) { return Kw(f, k.zad_DeviousPlugAnal) || Kw(f, k.dse_PlugAnal); }              // D 302
		bool ZadKwDevice(RE::TESForm* f) { return Kw(f, k.zad_Lockable) || Kw(f, k.zad_InventoryDevice); }                 // D 364
		bool ZadIsYoked(RE::TESForm* f)  // D 336
		{
			if (!Kw(f, k.zad_Lockable)) {
				return false;
			}
			return Kw(f, k.zad_DeviousYoke) || Kw(f, k.zad_DeviousArmbinder) || Kw(f, k.zad_DeviousPonySuit) || Kw(f, k.zad_DeviousPetSuit) ||
			       Kw(f, k.zad_DeviousArmbinderElbow) || Kw(f, k.zad_DeviousStraitJacket);
		}
		bool PahKwRestraint(RE::TESForm* f) { return k.PAHRestraint && (Kw(f, k.PAHRestraint) || Kw(f, k.PAHRestraintLeash)); }  // P 445

		bool KwGag(RE::TESForm* f) { return Kw(f, k.zbfWornGag) || Kw(f, k.DOMWornGag); }                   // Z 1234
		bool KwBlindfold(RE::TESForm* f) { return Kw(f, k.zbfWornBlindfold) || Kw(f, k.DOMWornBlindfold); }  // Z 1241
		bool KwPlugAnal(RE::TESForm* f) { return Kw(f, k.zbfWornAnalPlug) || Kw(f, k.DOMWornPlugAnal); }     // Z 1248
		bool KwPlugVaginal(RE::TESForm* f) { return Kw(f, k.zbfWornVaginalPlug) || Kw(f, k.DOMWornPlugVaginal); }  // Z 1255
		bool KwWrist(RE::TESForm* f)  // Z 1262
		{
			return Kw(f, k.PHHSHWornWrist) || Kw(f, k.zbfWornWrist) || Kw(f, k.sbcWornWrist) || ZadKwWrist(f) || Kw(f, k.DOMWornWrist) || IsOwnWrist(f);
		}
		bool KwYoke(RE::TESForm* f)  // Z 1281
		{
			return Kw(f, k.PHHSHWornYoke) || Kw(f, k.zbfWornYoke) || Kw(f, k.zad_DeviousYoke) || Kw(f, k.DOMWornYoke) ||
			       (f && f == Own<RE::TESForm>("DOMYokeWood"));
		}
		bool KwArmbinder(RE::TESForm* f)  // Z 1307
		{
			return Kw(f, k.zbfWornElbows) || ZadKwArmbinder(f) || Kw(f, k.DOMWornArmbinder) || (f && f == Own<RE::TESForm>("DOMWristArmbinder"));
		}
		bool KwCollar(RE::TESForm* f) { return Kw(f, k.zbfWornCollar) || Kw(f, k.sbcWornCollar) || Kw(f, k.DOMWornCollar); }  // Z 1320
		bool KwDevice(RE::TESForm* f)  // Z 1330
		{
			return Kw(f, k.DOMIsDevice) || ZadKwDevice(f) || Kw(f, k.PHHSHWornDevice) || Kw(f, k.DefeatWornDevice) || Kw(f, k.zbfWornDevice) ||
			       Kw(f, k.DOMWornDevice);
		}
		bool KwFurniture(RE::TESForm* f) { return Kw(f, k.zbfFurniture) || Kw(f, k.dse_dm_KeywordFurniture); }  // Z 1349

		// ------------------------------------------------------------------------------ worn tests (Z, D, P)
		bool ZadWornLeash(const Worn& w)  // D 159 (a DD blindfold and collar count as "leash": they keep a slave from running away)
		{
			return w.Any({ k.zad_DeviousPetSuit, k.zad_DeviousHobbleSkirt, k.zad_EffectForcedWalk, k.zad_DeviousAnkleShackles, k.zad_DeviousLegCuffs,
				k.zad_DeviousCollar, k.zad_DeviousBlindfold });
		}
		bool WornGagW(const Worn& w)  // Z 1127 wornGag + Z 1533 wornMouthGag (DD)
		{
			return w.Any({ k.zbfWornGag, k.DOMWornGag, k.zad_DeviousGag }) || std::ranges::any_of(w.items, [](auto* a) { return IsOwnGag(a); });
		}
		bool WornBlindfoldW(const Worn& w)  // Z 1081
		{
			return w.Any({ k.zbfWornBlindfold, k.zad_DeviousBlindfold, k.DOMWornBlindfold }) || std::ranges::any_of(w.items, [](auto* a) { return IsOwnBlindfold(a); });
		}
		bool WornWristW(const Worn& w)  // Z 1134
		{
			return w.Any({ k.PHHSHWornWrist, k.zbfWornWrist, k.sbcWornWrist, k.zad_DeviousCuffsFront, k.zad_DeviousArmCuffs, k.DOMWornWrist }) ||
			       std::ranges::any_of(w.items, [](auto* a) { return IsOwnWrist(a); });
		}
		bool WornYokeW(const Worn& w) { return w.Any({ k.PHHSHWornYoke, k.zbfWornYoke, k.zad_DeviousYoke, k.DOMWornYoke }) || w.Wears(Own<RE::TESForm>("DOMYokeWood")); }  // Z 1490
		bool WornArmbinderW(const Worn& w)  // Z 1503
		{
			return w.Any({ k.zbfWornElbows, k.zad_DeviousArmbinderElbow, k.zad_DeviousArmbinder, k.DOMWornArmbinder }) || w.Wears(Own<RE::TESForm>("DOMWristArmbinder"));
		}
		// Arms bound: every worn device that holds the arms, of every mod this file knows (CoD, 18.12). It replaces
		// DoM's has_arms_device list (A 4706), which missed DD front cuffs, elbow tie and breast yoke, ZaZ / HSH / SBC
		// wrist cuffs and the Leash hand chain (her hands were still "free"), and counted two items that bind nothing:
		// zad_DeviousSuit (a catsuit) and zad_BoundCombatDisableKick (a kick flag). DD's decorative arm cuffs
		// (zad_DeviousArmCuffs) do not bind either. Readers: the DOMHasArmsDevice flag (the wardrobe, ExitCuffed, our
		// OAR modesty set) and the animation gate (Animations::Allowed: no idle that needs the hands).
		bool ArmsBoundW(const Worn& w)
		{
			return w.Any({ k.zad_DeviousHeavyBondage, k.zad_DeviousArmbinder, k.zad_DeviousArmbinderElbow, k.zad_DeviousYoke, k.zad_DeviousYokeBB,
					   k.zad_DeviousElbowTie, k.zad_DeviousCuffsFront, k.zad_DeviousStraitJacket, k.zad_DeviousPetSuit, k.zad_DeviousPonyGear,
					   k.zbfWornWrist, k.zbfWornYoke, k.zbfWornElbows, k.PHHSHWornWrist, k.PHHSHWornYoke, k.sbcWornWrist, k.DOMWornWrist, k.DOMWornYoke,
					   k.DOMWornArmbinder, k.DOMWornCuffsFront, k.DOMWornCuffsCrossed, k.DOMWornCuffsBack, k.DOMWornCuffsBoxtied }) ||
			       (z.pahQuest && w.Has(k.Pah_Dwarven_Device)) || w.Wears(Own<RE::TESForm>("DOMYokeWood")) ||
			       w.Wears(Own<RE::TESForm>("DOMWristArmbinder")) || std::ranges::any_of(w.items, [](auto* a) { return IsOwnWrist(a); });
		}
		bool WornCollarW(const Worn& w) { return w.Any({ k.zad_DeviousCollar, k.PAHRestraint, k.zbfWornCollar, k.sbcWornCollar, k.DOMWornCollar }); }  // Z 1111
		bool WornMagicLeashW(const Worn& w)  // Z 1068
		{
			return ZadWornLeash(w) || w.Has(k.PAHRestraintLeash) || w.Has(k.SBC_KeywordCrawler) || w.Has(k.DOMWornCollarLeash);
		}
		bool WornLeashW(const Worn& w) { return w.Any({ k.zbfEffectNoSprint, k.zbfEffectSlowMove, k.LF_Leash, k.DOMWornLeash }) || WornMagicLeashW(w); }  // Z 1052
		bool WornDeviceW(const Worn& w)  // Z 1154
		{
			return w.Any({ k.DOMIsDevice, k.zad_Lockable, k.zad_InventoryDevice, k.PAHRestraint, k.PHHSHWornDevice, k.DefeatWornDevice, k.zbfWornDevice,
				k.DOMWornDevice });
		}
		bool WornPlugAnalW(const Worn& w) { return w.Any({ k.zbfWornAnalPlug, k.zad_DeviousPlugAnal, k.dse_PlugAnal, k.DOMWornPlugAnal }) || w.Wears(Plug(false)); }  // Z 1091
		bool WornPlugVaginalW(const Worn& w) { return w.Any({ k.zbfWornVaginalPlug, k.zad_DeviousPlugVaginal, k.DOMWornPlugVaginal }) || w.Wears(Plug(true)); }  // Z 1101

		// ------------------------------------------------------------------------------------- the sheet flags
		bool In(RE::Actor* a_actor, std::string_view a_property)  // akRef.IsInFaction(DOM_ZAZ.<property>)
		{
			auto* faction = Own<RE::TESFaction>(a_property);
			return faction && Registry::In(a_actor, faction);
		}
		void SetFlag(RE::Actor* a_actor, std::string_view a_property, bool a_on)  // DOM_Util.SetBoolFaction(DOM_ZAZ.<property>)
		{
			auto* faction = Own<RE::TESFaction>(a_property);
			if (!a_actor || !faction) {
				return;
			}
			if (a_on) {
				Registry::SetRank(a_actor, faction, 1);
			} else if (Registry::In(a_actor, faction)) {
				Registry::Remove(a_actor, faction);
			}
		}

		constexpr std::array<const char*, 6> kCuffFlags{ "DOMHasCuffsBack", "DOMHasCuffsFront", "DOMHasCuffsCrossed", "DOMHasCuffsBoxTied",
			"DOMHasArmsDeviceYoke", "DOMHasArmsDeviceBinder" };  // DOM_Actor has_cuffs_back .. has_armbinder (A 4040-4160)

		bool IsCuffed(RE::Actor* a_actor)  // A 6663
		{
			return std::ranges::any_of(kCuffFlags, [a_actor](const char* f) { return In(a_actor, f); });
		}

		// a DoM actor: a captive or a recruited slaver. DoM's restraint, cuff, gag, blindfold and plug orders reach a slaver
		// slot through DOMCore.GetActor (K 7763 DOMTiedUpByIndex -> akActor.EnterTieUp, K 8267 DOMDoJail, the cuff menus);
		// the slaver's release takes them off again (Captivity::TakeOffRestraints, RestSlavers.cpp)
		bool Captive(RE::Actor* a_actor) { return a_actor && (Registry::IsCaptive(a_actor) || Registry::IsSlaver(a_actor)); }
		bool Fleeing(RE::Actor* a_actor) { return Registry::In(a_actor, "DOMActionFleeing"); }  // DOM_Core.IsFleeing

		// DOM_Actor.canMove A 170-205: the one shared getter (R7, 19.12). This copy also refused a posing slave, which DoM
		// does not: its pose behaviour sets canMove = true (A 19588)
		bool CanMove(RE::Actor* a_actor) { return ActorAlias::CanMove(a_actor); }

		void Anim(RE::Actor* a_actor, std::string_view a_event) { Animations::Send(a_actor, a_event); }  // Debug.SendAnimationEvent (R7)

		void OffsetStop(RE::Actor* a_actor)  // akRef.PlayIdle(DOM01.OffsetStop) (A 8636)
		{
			Animations::PlayIdle(a_actor, Forms::PropAs<RE::TESIdleForm>("DOM_Core", "OffsetStop"), "OffsetStop");
		}

		std::string Name(RE::Actor* a_actor) { return a_actor ? a_actor->GetDisplayFullName() : std::string("None"); }

		bool Verbose() { return Settings::Bool("VerboseMode"); }

		// -------------------------------------------------------------------------- what an order may take off
		// Every item one of DoM's getters can hand out: what the orders put on. Anything else (a Devious Devices
		// device, another mod's collar) is not taken off by an order - the owner's rule "a worn device stays worn".
		bool Ours(RE::TESForm* a_form)
		{
			if (!a_form || IsDDLockable(a_form)) {
				return false;
			}
			for (auto* f : { z.zbfCuffsLeatherBinds, z.zbfCuffsRope01, z.zbfCuffsIronBlack, z.zbfCuffsSimpleBlack, z.zbfCuffsGSB, z.zbfYokeWood01,
					 z.zbfYokeMetal03, z.zbfWristArmbinder01, z.zbfWristSimpleBlack, z.zbfGagCloth, z.zbfGagBall, z.zbfGagRing, z.zbfGagLog, z.zbfBlindHood,
					 z.zbfBlindfoldMesh, z.zbfBlindfold, z.zbfBlindfold1, z.zbfBlindfold2, z.zbfBlindfold4, z.zbfCollarIronBlack, z.zbfCollarSimpleBlack,
					 z.zbfCollarRope01 }) {
				if (f && f == a_form) {
					return true;
				}
			}
			for (const char* p : { "DOMCuffsRope", "DOMWristRope", "DOMYokeWood", "DOMWristArmbinder", "DOMPlugAnal", "DOMPlugVaginal", "DOMIronSlaveCollar",
					 "DOMSlaveCollar", "ArmorGag", "DLC1ClothesMothPriestBlindfold", "ExecutionHood", "ExecutionHoodDB", "PrisonerCuffs1", "PrisonerCuffs2",
					 "PrisonerCuffs3" }) {
				if (auto* f = Own<RE::TESForm>(p); f && f == a_form) {
					return true;
				}
			}
			return Captivity::IsRestraintItem(a_form);
		}

		RE::PlayerCharacter* Player() { return RE::PlayerCharacter::GetSingleton(); }

		void Give(RE::Actor* a_actor, RE::TESForm* a_form)  // AddItemNoChange (U 694)
		{
			auto* object = a_form ? a_form->As<RE::TESBoundObject>() : nullptr;
			if (a_actor && object && Count(a_actor, object) <= 0) {
				a_actor->AddObjectToContainer(object, nullptr, 1, nullptr);
			}
		}

		// unequip and take out of her inventory: every copy, given to a_to or deleted
		void Drop(RE::Actor* a_actor, RE::TESForm* a_form, RE::TESObjectREFR* a_to, bool a_all = true)
		{
			auto* object = a_form ? a_form->As<RE::TESBoundObject>() : nullptr;
			if (!a_actor || !object) {
				return;
			}
			// DoM unequipped (tight) and then removed. Deviation (R6): never both in one frame - every copy leaving is
			// RemoveItem alone (it takes the worn one off itself); one copy of several is unequipped now and removed on a
			// later frame, so the worn copy does not stay on (Gear::TakeAway)
			const auto n = Count(a_actor, object);
			if (n > 0) {
				TakeAway(a_actor, object, a_all ? n : 1, a_to ? Away::kStore : Away::kDelete, a_to, true, true);
			}
		}

		// DoM gives a device of the player's to the player when he takes it off (and he has none); its own ropes and the
		// default item are deleted (A 5873, 5911, 6026)
		RE::TESObjectREFR* ReturnTo(RE::TESForm* a_item, RE::TESForm* a_default, RE::Actor* a_abuser)
		{
			auto* object = a_item ? a_item->As<RE::TESBoundObject>() : nullptr;
			if (a_item != a_default && a_abuser && a_abuser->IsPlayerRef() && object && Count(a_abuser, object) == 0) {
				return a_abuser;
			}
			return nullptr;
		}

		bool g_quiet{ false };  // a release takes off what it can without telling the player about the rest

		void Refused(RE::Actor* a_actor, RE::TESForm* a_item, const char* a_what)
		{
			logger::info("devices: {} {:08X}: {} refused - {} {:08X} is another mod's device and stays worn", Name(a_actor), a_actor ? a_actor->GetFormID() : 0,
				a_what, a_item && a_item->GetName() ? a_item->GetName() : "item", a_item ? a_item->GetFormID() : 0);
			if (!g_quiet) {
				Notify(std::format("{} wears a device that cannot be taken off here", Name(a_actor)));
			}
		}

		// DOM_Interactor.TrainFactionWithFacetByName (I 177) / TrainNb (I 210): the stranger branches train the sheet
		void TrainFacet(RE::Actor* a_actor, std::string_view a_faction, std::string_view a_facet, float a_base)
		{
			auto* faction = Forms::Get<RE::TESFaction>(a_faction);
			if (!faction) {
				return;
			}
			int rank = Registry::Rank(a_actor, faction);
			float training = static_cast<float>(rank);  // I 193 GetTrainingValueByFacet
			if (training < 0.0f) {
				training = 0.0f;
			}
			float value;
			if (training >= 100.0f) {
				value = a_base > 0.0f ? 0.0f : a_base;
			} else {
				const float multiplier = 0.1f + 0.9f * (1.0f - training / 100.0f);
				value = multiplier * Personality::GetFacetValueByName(a_actor, a_facet) * a_base;
			}
			if (rank >= 100) {
				return;
			}
			rank = std::max(rank, 0) + static_cast<int>(value);
			Registry::SetRank(a_actor, faction, std::min(rank, 100));
		}
		void TrainNb(RE::Actor* a_actor, std::string_view a_faction)
		{
			const int rank = Registry::Rank(a_actor, a_faction);
			if (rank < 127) {
				Registry::SetRank(a_actor, a_faction, std::max(rank, 0) + 1);
			}
		}

		// collar notifications: DOM_Actor.has_collar (A 4280) tells the diary when it turns true; the state before this
		// session is not known, so the first look after a load only learns it
		std::unordered_map<RE::FormID, bool> g_collared;
	}

	// ================================================================================================ queries
	bool HasZaz() { return g_hasZaz; }
	int  ZazVersion() { return g_zazVersion; }
	bool HasDD() { return g_hasZad; }
	bool HasGSPoses() { return g_hasGSPoses; }

	bool IsDDLockable(RE::TESForm* a_form) { return ZadKwDevice(a_form); }

	bool IsItemRestraint(RE::TESForm* f) { return KwWrist(f) || KwArmbinder(f) || KwYoke(f); }  // Z 1359
	bool IsItemCollar(RE::TESForm* f) { return KwCollar(f) || KwYoke(f) || PahKwRestraint(f); }  // Z 1379
	bool IsItemMouthGag(RE::TESForm* f) { return KwGag(f) || Kw(f, k.zad_DeviousGag) || IsOwnGag(f); }  // Z 1392
	bool IsItemBlindfold(RE::TESForm* f) { return KwBlindfold(f) || IsOwnBlindfold(f); }  // Z 1402
	bool IsItemPlugAnal(RE::TESForm* f) { return KwPlugAnal(f) || ZadKwPlugAnal(f) || (f && f == Plug(false)); }  // Z 1409
	bool IsItemPlugVaginal(RE::TESForm* f) { return KwPlugVaginal(f) || Kw(f, k.zad_DeviousPlugVaginal) || (f && f == Plug(true)); }  // Z 1419
	bool IsItemDevice(RE::TESForm* f)  // Z 1429
	{
		return f && (IsItemRestraint(f) || IsItemCollar(f) || IsItemPlugAnal(f) || IsItemPlugVaginal(f) || IsItemMouthGag(f) || IsItemBlindfold(f) || KwDevice(f) ||
						Captivity::IsRestraintItem(f));
	}
	bool IsYoked(RE::TESForm* f) { return KwYoke(f) || ZadIsYoked(f); }  // Z 1297
	bool IsWeaponPunishment(RE::TESForm* f)  // Z 1217 (+ P 2977)
	{
		return Kw(f, k.zbfWeaponPunishment) || Kw(f, k.DOMPunisher) || Kw(f, k.PAHPainGiver);
	}
	bool HasFurnitureKeyword(RE::TESForm* a_form) { return KwFurniture(a_form); }
	bool IsFurnitureDevice(RE::TESObjectREFR* a_furniture)  // Z 1197
	{
		return a_furniture && ((k.zbfFurniture && a_furniture->HasKeyword(k.zbfFurniture)) || (k.dse_dm_KeywordFurniture && a_furniture->HasKeyword(k.dse_dm_KeywordFurniture)));
	}
	bool IsMilkingDevice(RE::TESObjectREFR* a_furniture)  // Z 1207
	{
		return a_furniture && ((k.zbfFurnitureMilk1 && a_furniture->HasKeyword(k.zbfFurnitureMilk1)) || (k.zbfFurnitureMilk2 && a_furniture->HasKeyword(k.zbfFurnitureMilk2)));
	}

	bool WornMouthGag(RE::Actor* a) { return WornGagW(Worn(a)); }
	bool WornBlindfold(RE::Actor* a) { return WornBlindfoldW(Worn(a)); }
	bool WornCollar(RE::Actor* a) { return WornCollarW(Worn(a)); }
	bool WornWrist(RE::Actor* a) { return WornWristW(Worn(a)); }
	bool WornYoke(RE::Actor* a) { return WornYokeW(Worn(a)); }
	bool WornArmbinder(RE::Actor* a) { return WornArmbinderW(Worn(a)); }
	bool WornRestraints(RE::Actor* a)  // Z 1513
	{
		const Worn w(a);
		return WornWristW(w) || WornArmbinderW(w) || WornYokeW(w);
	}
	bool WornLeash(RE::Actor* a) { return WornLeashW(Worn(a)); }
	bool WornMagicLeash(RE::Actor* a) { return WornMagicLeashW(Worn(a)); }
	bool WornDevice(RE::Actor* a) { return WornDeviceW(Worn(a)); }
	bool WornPlugAnal(RE::Actor* a) { return WornPlugAnalW(Worn(a)); }
	bool WornPlugVaginal(RE::Actor* a) { return WornPlugVaginalW(Worn(a)); }
	bool WornBelt(RE::Actor* a) { return Worn(a).Any({ k.zbfWornBelt, k.zad_DeviousBelt }); }  // Z 1473
	bool WornDDPetSuit(RE::Actor* a) { return Worn(a).Has(k.zad_DeviousPetSuit); }
	bool WornDDStraitJacket(RE::Actor* a) { return Worn(a).Has(k.zad_DeviousStraitJacket); }
	bool WornDDSuit(RE::Actor* a) { return Worn(a).Has(k.zad_DeviousSuit); }
	bool WornDDDisableKick(RE::Actor* a) { return Worn(a).Has(k.zad_BoundCombatDisableKick); }
	bool WornDDHumiliating(RE::Actor* a) { return Worn(a).Has(k.zad_Property_Humiliating); }
	bool WornDwarvenDevice(RE::Actor* a) { return z.pahQuest && Worn(a).Has(k.Pah_Dwarven_Device); }  // P 405
	bool WornCountsAsNaked(RE::Actor* a) { return Worn(a).Has(k.PAHCountsAsNaked); }                  // P 435
	bool WornPahRestraint(RE::Actor* a) { return Worn(a).Has(k.PAHRestraint); }                        // P 415
	bool WornPahLeash(RE::Actor* a) { return Worn(a).Has(k.PAHRestraintLeash); }                       // P 425
	bool IsPahRestraint(RE::TESForm* f) { return PahKwRestraint(f); }
	bool WornArmsDevice(RE::Actor* a) { return ArmsBoundW(Worn(a)); }  // A 4706, DoM's list fixed (ArmsBoundW)
	bool ArmsBound(RE::Actor* a) { return a && (IsCuffed(a) || ArmsBoundW(Worn(a))); }
	void RefreshArms(RE::Actor* a_actor)
	{
		if (!Captive(a_actor)) {
			return;
		}
		const bool bound = ArmsBoundW(Worn(a_actor));
		if (bound != In(a_actor, "DOMHasArmsDevice")) {
			SetFlag(a_actor, "DOMHasArmsDevice", bound);
			logger::info("devices: {} {:08X} arms {}", Name(a_actor), a_actor->GetFormID(), bound ? "bound by a device" : "free of devices");
		}
	}

	bool HasMouthGag(RE::Actor* a) { return In(a, "DOMHasMouthGag") || WornMouthGag(a); }  // Z 1029
	bool HasBlindfold(RE::Actor* a) { return In(a, "DOMHasBlindfold") || WornBlindfold(a); }  // Z 1022
	bool HasPlug(RE::Actor* a, bool v) { return In(a, v ? "DOMHasPlugVaginal" : "DOMHasPlugAnal") || (v ? WornPlugVaginal(a) : WornPlugAnal(a)); }  // Z 1008 / 1015
	bool HasCuffs(RE::Actor* a)  // Z 1036
	{
		return In(a, "DOMHasCuffsFront") || In(a, "DOMHasCuffsBack") || In(a, "DOMHasCuffsCrossed") || In(a, "DOMHasCuffsBoxTied") || WornWrist(a);
	}

	// ------------------------------------------------------------------------------------- worn items of a kind
	RE::TESForm* EquippedCuffs(RE::Actor* a_actor)  // Z 1565
	{
		if (!a_actor) {
			return nullptr;
		}
		if (auto* armor = WornForm(a_actor, 0x20000000); armor && IsItemRestraint(armor)) {  // kSlotMask59
			return armor;
		}
		// DoM bug, fixed: DoM returned any restraint of her inventory, worn or not (Z 1574), so RemoveCuffs deleted
		// spare cuffs from her pack and EquipCuffs swapped a pair she was not wearing; here only a worn one
		for (auto* armor : Worn(a_actor).items) {
			if (IsItemRestraint(armor)) {
				return armor;
			}
		}
		return nullptr;
	}

	RE::TESForm* EquippedCollar(RE::Actor* a_actor)  // Z 1587
	{
		auto* armor = WornForm(a_actor, 0x00008000);  // kSlotMask45
		return armor && IsItemCollar(armor) ? armor : nullptr;
	}

	RE::TESForm* EquippedGag(RE::Actor* a_actor)  // Z 1598
	{
		if (!a_actor || !WornMouthGag(a_actor)) {
			return nullptr;
		}
		if (auto* armor = WornForm(a_actor, 0x00004000); armor && IsItemMouthGag(armor)) {  // kSlotMask44
			return armor;
		}
		// DoM bug, fixed: DoM fell back to any gag in her inventory (Z 1612) although she wears one; the worn one here
		for (auto* armor : Worn(a_actor).items) {
			if (IsItemMouthGag(armor)) {
				return armor;
			}
		}
		return nullptr;
	}

	RE::TESForm* EquippedBlindfold(RE::Actor* a_actor)  // Z 1625
	{
		if (!a_actor) {
			return nullptr;
		}
		for (const std::uint32_t mask : { 0x00001000u, 0x02000000u }) {  // circlet 42, kSlotMask55
			if (auto* armor = WornForm(a_actor, mask); armor && IsItemBlindfold(armor)) {
				return armor;
			}
		}
		// DoM bug, fixed: as EquippedGag, DoM fell back to an unworn blindfold of her inventory (Z 1640)
		for (auto* armor : Worn(a_actor).items) {
			if (IsItemBlindfold(armor)) {
				return armor;
			}
		}
		return nullptr;
	}

	// ------------------------------------------------------------------------------------------- item getters
	RE::TESForm* Gag(int a_index)  // Z 896-933
	{
		auto* fallback = ArmorGag();
		switch (a_index <= 1 ? 1 : a_index) {
		case 1:
			return z.zbfGagCloth ? z.zbfGagCloth : fallback;
		case 2:
			return z.zbfGagBall ? z.zbfGagBall : fallback;
		case 3:
			// DoM bug, fixed: GetGagRing / GetGagLog tested zbfGagBall instead of their own gag (Z 922, 929)
			return z.zbfGagRing ? z.zbfGagRing : fallback;
		default:
			return z.zbfGagLog ? z.zbfGagLog : fallback;
		}
	}

	RE::TESForm* Blindfold(int a_index)  // Z 935-998
	{
		auto* moth = MothPriestBlindfold();
		const auto pick = [moth](RE::TESForm* a_zaz) { return a_zaz ? a_zaz : moth; };
		if (a_index <= 1) {
			return pick(z.zbfBlindfold);
		}
		switch (a_index) {
		case 2:
			return pick(z.zbfBlindfoldMesh);
		case 3:
			return pick(z.zbfBlindfold1);
		case 4:
			return z.zbfBlindHood ? z.zbfBlindHood : Own<RE::TESForm>("ExecutionHood");
		case 5:
			return Own<RE::TESForm>("ExecutionHood");
		default:
			return Own<RE::TESForm>("ExecutionHoodDB");
		}
	}

	RE::TESForm* Plug(bool a_vaginal) { return Own<RE::TESForm>(a_vaginal ? "DOMPlugVaginal" : "DOMPlugAnal"); }  // Z 1000 / 1004
	RE::TESForm* WristRope() { return DOMWristRope(); }
	RE::TESForm* CuffsRope() { return DOMCuffsRope(); }

	namespace
	{
		RE::TESForm* CuffsIron() { return z.zbfCuffsIronBlack ? z.zbfCuffsIronBlack : PrisonerCuffs(1); }         // Z 860
		RE::TESForm* CuffsSimple() { return z.zbfCuffsSimpleBlack ? z.zbfCuffsSimpleBlack : PrisonerCuffs(1); }   // Z 867
		RE::TESForm* CuffsLeather() { return z.zbfCuffsLeatherBinds ? z.zbfCuffsLeatherBinds : PrisonerCuffs(1); }  // Z 874
		RE::TESForm* SmartCuffs(float a_smartness)  // Z 828
		{
			if (a_smartness > 90.0f) {
				return CuffsIron();
			}
			if (a_smartness > 80.0f) {
				return CuffsSimple();
			}
			if (a_smartness > 60.0f) {
				return CuffsLeather();
			}
			return DOMCuffsRope();
		}

		RE::TESForm* Collar(int a_kind)  // Z 792-811: 0 iron, 1 simple, 2 rope
		{
			if (a_kind == 2) {
				return z.zbfCollarRope01 ? z.zbfCollarRope01 : Own<RE::TESForm>("DOMSlaveCollar");
			}
			auto* zaz = a_kind == 0 ? z.zbfCollarIronBlack : z.zbfCollarSimpleBlack;
			return zaz ? zaz : Own<RE::TESForm>("DOMIronSlaveCollar");
		}

		RE::TESForm* InventoryWithKeyword(RE::Actor* a_actor, RE::BGSKeyword* a_keyword)  // E 817 GetFormInInventoryByKeyword
		{
			if (!a_actor || !a_keyword) {
				return nullptr;
			}
			for (const auto& item : Items(a_actor)) {
				if (Kw(item.object, a_keyword)) {
					return item.object;
				}
			}
			return nullptr;
		}

		RE::TESForm* EquippedLeashCollar(RE::Actor* a_actor)  // Z 777
		{
			auto* collar = EquippedCollar(a_actor);
			if (!collar) {
				return InventoryWithKeyword(a_actor, k.DOMWornLeash);
			}
			return Kw(collar, k.LF_Leash) || Kw(collar, k.DOMWornLeash) ? collar : nullptr;
		}

		RE::TESForm* LeashCollarByType(RE::Actor* a_actor, int a_type)  // Z 728
		{
			const auto dom = [](const char* p) { return Own<RE::TESForm>(p); };
			switch (a_type) {
			case 1:
				return dom("DOMLeashNeckChain");
			case 2:
				return dom("DOMLeashNeckRope");
			case 3:
				return dom("DOMLeashNeckRunic");
			case 4:
				return dom("DOMLeashBodyRope");
			case 5:
				if (z.LF_LeashHandChain) {
					return z.LF_LeashHandChain;
				}
				break;  // DoM falls through to the worn collar
			case 6:
				return z.LF_LeashNeckChain ? static_cast<RE::TESForm*>(z.LF_LeashNeckChain) : dom("DOMLeashNeckChain");
			case 7:
				return z.LF_LeashNeckRope ? static_cast<RE::TESForm*>(z.LF_LeashNeckRope) : dom("DOMLeashNeckRope");
			case 8:
				return z.LF_LeashNeckRunic ? static_cast<RE::TESForm*>(z.LF_LeashNeckRunic) : dom("DOMLeashNeckRunic");
			case 9:
				return z.LF_LeashBodyRope ? static_cast<RE::TESForm*>(z.LF_LeashBodyRope) : dom("DOMLeashBodyRope");
			default:
				break;
			}
			auto* worn = EquippedLeashCollar(a_actor);
			return worn ? worn : dom("DOMLeashNeckChain");
		}

		// --- furniture (Z 542-722): ZaZ first, else AYGAS / HSH, else the plugin's own
		RE::TESFurniture* OwnFurniture(const char* a_property) { return Own<RE::TESFurniture>(a_property); }

		RE::TESFurniture* QuestFurniture(RE::TESQuest* a_quest, const char* a_class, const char* a_property)  // AYGASCore.<p> / HSHStorage.<p>
		{
			auto* value = a_quest ? Vm::Property(a_quest, a_class, a_property) : nullptr;
			auto* form = value ? value->Unpack<RE::TESForm*>() : nullptr;
			return form ? form->As<RE::TESFurniture>() : nullptr;
		}
		RE::TESFurniture* AygasStocks() { return QuestFurniture(z.aygasQuest, "aygasCoreScript", "aygasVerticalStocks"); }
		RE::TESFurniture* AygasPillory() { return QuestFurniture(z.aygasQuest, "aygasCoreScript", "aygasPilorySingle"); }
		RE::TESFurniture* HshStocks() { return QuestFurniture(z.hshQuest, "PHHSHStorageFunctions", "PHHSHVerticalStocks"); }

		template <class... T>
		RE::TESFurniture* First(T*... a_candidates)
		{
			RE::TESFurniture* out = nullptr;
			((out = out ? out : a_candidates), ...);
			return out;
		}

		// ------------------------------------------------------------------------------------- cuff types
		struct CuffType
		{
			Cuffs       type;
			const char* flag;
			const char* anim;  // A 8447-8615
		};
		constexpr CuffType kCuffTypes[] = {
			{ Cuffs::Back, "DOMHasCuffsBack", "offsetBoundStandingStartBack" },
			{ Cuffs::Front, "DOMHasCuffsFront", "offsetBoundStandingStartFront" },
			{ Cuffs::Crossed, "DOMHasCuffsCrossed", "offsetBoundStandingStartCrossed" },
			{ Cuffs::BoxTied, "DOMHasCuffsBoxTied", "offsetBoundStandingStartBoxtied" },
			{ Cuffs::Yoke, "DOMHasArmsDeviceYoke", "offsetBoundStandingStartYoke" },
			{ Cuffs::Armbinder, "DOMHasArmsDeviceBinder", "offsetBoundStandingStartArmbinder" },
		};

		const CuffType& TypeOf(Cuffs a_type)
		{
			for (const auto& t : kCuffTypes) {
				if (t.type == a_type) {
					return t;
				}
			}
			return kCuffTypes[0];  // A 6614: anything else = behind the back
		}

		// --- the device orders on a captive (DOM_Actor) ------------------------------------------------------------
		// A 5786 EquipGag
		bool EquipGag(RE::Actor* a_actor, RE::TESForm* a_gag)
		{
			if (!a_gag) {
				a_gag = Gag(1);
				if (!a_gag) {
					return false;
				}
			}
			auto* current = EquippedGag(a_actor);
			if (current && current != a_gag) {
				if (!Ours(current)) {
					Refused(a_actor, current, "gag");
					return false;
				}
				// DoM bug, fixed: DoM unequipped and removed the NEW gag here instead of the one she wore (A 5810-5811)
				Drop(a_actor, current, nullptr);
			}
			Give(a_actor, a_gag);
			EquipTight(a_actor, a_gag);
			SetFlag(a_actor, "DOMHasMouthGag", true);
			return true;
		}

		// A 5820 RemoveGag: every gag of ours comes out of her inventory (deleted); another mod's gag stays
		RE::TESForm* RemoveGag(RE::Actor* a_actor)
		{
			RE::TESForm* last = nullptr;
			for (int guard = 0; guard < 8; ++guard) {
				auto* gag = EquippedGag(a_actor);
				if (!gag || !Ours(gag)) {
					if (gag) {
						Refused(a_actor, gag, "remove gag");
					}
					break;
				}
				Drop(a_actor, gag, nullptr);
				last = gag;
			}
			SetFlag(a_actor, "DOMHasMouthGag", WornMouthGag(a_actor));
			return last;
		}

		void EnterGagged(RE::Actor* a_actor, RE::Actor* a_abuser, RE::TESForm* a_gag)  // A 6537
		{
			if (In(a_actor, "DOMHasMouthGag")) {
				if (!a_gag || a_gag == EquippedGag(a_actor)) {
					return;
				}
				RemoveGag(a_actor);
			}
			if (EquipGag(a_actor, a_gag ? a_gag : Gag(1))) {
				// DoM bug, fixed: DoM told the diary only when nobody did it (akAbuser == None, A 6552), so a gag the
				// player put on never reached the diary; Captivity::SetGag already tells it on every gag order
				Diary::NotifyEquipGag(a_actor);
				logger::info("devices: {} {:08X} gagged ({}){}", Name(a_actor), a_actor->GetFormID(), a_gag && a_gag->GetName() ? a_gag->GetName() : "cloth gag",
					a_abuser && a_abuser->IsPlayerRef() ? " by the player" : "");
			}
		}

		void EquipBlindfold(RE::Actor* a_actor, RE::TESForm* a_blindfold)  // A 5848
		{
			if (!a_blindfold) {
				a_blindfold = Blindfold(1);
				if (!a_blindfold) {
					return;
				}
			}
			Give(a_actor, a_blindfold);
			EquipTight(a_actor, a_blindfold);
			SetFlag(a_actor, "DOMHasBlindfold", true);
		}

		void RemoveBlindfold(RE::Actor* a_actor, RE::Actor* a_abuser)  // A 5862
		{
			if (!WornBlindfold(a_actor)) {
				SetFlag(a_actor, "DOMHasBlindfold", false);
				return;
			}
			if (auto* blindfold = EquippedBlindfold(a_actor)) {
				if (!Ours(blindfold)) {
					Refused(a_actor, blindfold, "remove blindfold");
					return;
				}
				Drop(a_actor, blindfold, ReturnTo(blindfold, Blindfold(1), a_abuser), false);
			}
			SetFlag(a_actor, "DOMHasBlindfold", WornBlindfold(a_actor));
		}

		void EnterBlindfolded(RE::Actor* a_actor, RE::Actor* a_abuser, RE::TESForm* a_blindfold)  // A 6562
		{
			if (In(a_actor, "DOMHasBlindfold")) {
				if (!a_blindfold || a_blindfold == EquippedBlindfold(a_actor)) {
					return;
				}
				RemoveBlindfold(a_actor, nullptr);
				if (WornBlindfold(a_actor)) {
					return;  // another mod's blindfold stays (RemoveBlindfold said so)
				}
			}
			EquipBlindfold(a_actor, a_blindfold ? a_blindfold : Blindfold(1));
			Diary::NotifyEquipBlindfold(a_actor);  // DoM bug, fixed: only for akAbuser == None (A 6577), as for the gag
			logger::info("devices: {} {:08X} blindfolded ({})", Name(a_actor), a_actor->GetFormID(),
				a_blindfold && a_blindfold->GetName() ? a_blindfold->GetName() : "eye mask");
		}

		void EquipPlug(RE::Actor* a_actor, bool a_vaginal)  // A 5884 / 5945
		{
			auto* plug = Plug(a_vaginal);
			if (!plug) {
				return;
			}
			Give(a_actor, plug);
			EquipTight(a_actor, plug);
			const char* flag = a_vaginal ? "DOMHasPlugVaginal" : "DOMHasPlugAnal";
			if (!In(a_actor, flag)) {
				SetFlag(a_actor, flag, true);
				Diary::NotifyEquipPlug(a_actor, !a_vaginal);  // has_plug_anal / has_plug_vaginal set (A 4331 / 4350)
			}
		}

		void RemovePlug(RE::Actor* a_actor, bool a_vaginal, RE::Actor* a_abuser)  // A 5899 / 5959
		{
			const char* flag = a_vaginal ? "DOMHasPlugVaginal" : "DOMHasPlugAnal";
			const auto  isPlug = [a_vaginal](RE::TESForm* f) { return a_vaginal ? IsItemPlugVaginal(f) : IsItemPlugAnal(f); };
			if (!(a_vaginal ? WornPlugVaginal(a_actor) : WornPlugAnal(a_actor))) {
				SetFlag(a_actor, flag, false);
				return;
			}
			// the plug's slot first (48 anal, 57 vaginal), then every plug of her inventory
			RE::TESForm* plug = WornForm(a_actor, a_vaginal ? 0x08000000 : 0x00040000);
			if (!plug || !isPlug(plug)) {
				plug = nullptr;
			}
			std::vector<RE::TESForm*> plugs;
			if (plug) {
				plugs.push_back(plug);
			} else {
				for (const auto& item : Items(a_actor)) {
					if (isPlug(item.object)) {
						plugs.push_back(item.object);
					}
				}
			}
			for (auto* p : plugs) {
				if (!Ours(p)) {
					Refused(a_actor, p, "remove plug");
					continue;
				}
				Drop(a_actor, p, ReturnTo(p, Plug(a_vaginal), a_abuser), false);
			}
			SetFlag(a_actor, flag, a_vaginal ? WornPlugVaginal(a_actor) : WornPlugAnal(a_actor));
		}

		// A 6006 EquipCuffs(cuffs, akAbuser = None): the previous pair goes (deleted), the new one goes on
		bool EquipCuffs(RE::Actor* a_actor, RE::TESForm* a_cuffs)
		{
			auto* equipped = EquippedCuffs(a_actor);
			if (!a_cuffs) {
				a_cuffs = equipped ? equipped : DOMCuffsRope();
				if (!a_cuffs) {
					return false;
				}
			}
			if (equipped && equipped != a_cuffs) {
				if (!Ours(equipped)) {
					Refused(a_actor, equipped, "change of cuffs");
					return false;
				}
				Drop(a_actor, equipped, nullptr);
			}
			Give(a_actor, a_cuffs);
			EquipTight(a_actor, a_cuffs);
			return true;
		}

		// A 6044 RemoveCuffs: every worn pair of ours comes off (to the player when he takes them off, else deleted)
		void RemoveCuffs(RE::Actor* a_actor, RE::Actor* a_abuser)
		{
			auto* to = a_abuser && a_abuser->IsPlayerRef() ? a_abuser : nullptr;
			for (int guard = 0; guard < 8; ++guard) {
				auto* cuffs = EquippedCuffs(a_actor);
				if (!cuffs) {
					break;
				}
				if (!Ours(cuffs)) {
					Refused(a_actor, cuffs, "remove cuffs");
					break;
				}
				Drop(a_actor, cuffs, to);
			}
		}

		// A 6587 EnterCuffed -> Anim_BoundStart<type> (A 8447-8615)
		bool EnterCuffed(RE::Actor* a_actor, Cuffs a_type)
		{
			if (!CanMove(a_actor)) {
				logger::info("devices: {} {:08X} cannot be cuffed now (held)", Name(a_actor), a_actor->GetFormID());
				return false;
			}
			const auto& type = TypeOf(a_type);
			auto*       equipped = EquippedCuffs(a_actor);
			RE::TESForm* item = nullptr;  // the item to put on; nullptr = keep the worn one
			switch (type.type) {
			case Cuffs::Yoke:
				if (!equipped || !KwYoke(equipped)) {
					item = Own<RE::TESForm>("DOMYokeWood");  // Z 888 GetYoke
				}
				break;
			case Cuffs::Armbinder:
				if (!equipped || !KwArmbinder(equipped)) {
					item = Own<RE::TESForm>("DOMWristArmbinder");  // Z 892 GetArmbinder
				}
				break;
			case Cuffs::Crossed:
				if (!equipped || !KwWrist(equipped)) {
					item = PrisonerCuffs(1);  // Z 856 GetCuffsPrisoner
				}
				break;
			default:
				if (!equipped || !KwWrist(equipped)) {
					item = DOMWristRope();  // Z 845 GetWristRope
				}
				break;
			}
			// decide before changing anything: a device of another mod in the way refuses the whole order
			if (item && equipped && equipped != item && !Ours(equipped)) {
				Refused(a_actor, equipped, "cuffs");
				return false;
			}
			Registry::Remove(a_actor, "DOMShouldWalkOnFour");  // A 6592: mind.should_walk_on_four = false
			for (const auto& t : kCuffTypes) {
				if (t.type != type.type) {
					SetFlag(a_actor, t.flag, false);
				}
			}
			if (type.type == Cuffs::Yoke) {  // A 8493-8500: the collar and the necklace come off for the yoke
				if (auto* collar = EquippedCollar(a_actor); collar && collar != equipped && Ours(collar)) {
					UnequipTight(a_actor, collar);
				}
				if (auto* necklace = WornForm(a_actor, 0x00000020); necklace && necklace != equipped && !IsItemDevice(necklace)) {
					UnequipLoose(a_actor, necklace);
				}
			} else if (type.type == Cuffs::Armbinder) {  // A 8463: whatever is on her hands comes off
				if (auto* hands = WornForm(a_actor, 0x00000008); hands && hands != equipped && !IsItemDevice(hands)) {
					UnequipLoose(a_actor, hands);
				}
			}
			if (item && !EquipCuffs(a_actor, item)) {
				return false;
			}
			if (!item && equipped && !Equipped(a_actor, equipped)) {
				EquipTight(a_actor, equipped);
			}
			Anim(a_actor, type.anim);
			SetFlag(a_actor, type.flag, true);
			// A 6620 EquipInventoryNow(false): for a cuffed slave that pass only empties the hands (ShouldEquipWeapon /
			// ShouldEquipShield say no while cuffed)
			UnequipHandheld(a_actor);
			a_actor->EvaluatePackage();
			logger::info("devices: {} {:08X} cuffs {} ({})", Name(a_actor), a_actor->GetFormID(), CuffsName(type.type),
				item && item->GetName() ? item->GetName() : (equipped && equipped->GetName() ? equipped->GetName() : "worn pair"));
			return true;
		}

		// A 6625 ExitCuffed -> Anim_BoundStop (A 8617)
		void ExitCuffed(RE::Actor* a_actor, RE::Actor* a_abuser)
		{
			(void)a_abuser;  // DoM's Anim_BoundStop calls RemoveCuffs() without the abuser: the cuffs are deleted
			if (!IsCuffed(a_actor) && !In(a_actor, "DOMHasArmsDevice")) {
				RemoveCuffs(a_actor, nullptr);
				return;
			}
			bool any = false;
			for (const auto& t : kCuffTypes) {
				if (In(a_actor, t.flag)) {
					SetFlag(a_actor, t.flag, false);
					any = true;
				}
			}
			RemoveCuffs(a_actor, nullptr);
			if (any) {
				OffsetStop(a_actor);
			}
			Anim(a_actor, "IdleForceDefaultState");
			a_actor->EvaluatePackage();
			logger::info("devices: {} {:08X} uncuffed", Name(a_actor), a_actor->GetFormID());
		}

		bool HasCuffsType(RE::Actor* a_actor, int a_type)  // A 6631
		{
			return In(a_actor, TypeOf(a_type >= 0 && a_type <= 5 ? static_cast<Cuffs>(a_type) : Cuffs::Back).flag);
		}
	}

	Cuffs CuffsOf(RE::Actor* a_actor)
	{
		for (const auto& t : kCuffTypes) {
			if (In(a_actor, t.flag)) {
				return t.type;
			}
		}
		return Cuffs::None;
	}

	const char* CuffsName(Cuffs a_cuffs)
	{
		switch (a_cuffs) {
		case Cuffs::Back:
			return "back";
		case Cuffs::Front:
			return "front";
		case Cuffs::Crossed:
			return "crossed";
		case Cuffs::BoxTied:
			return "boxtied";
		case Cuffs::Yoke:
			return "yoke";
		case Cuffs::Armbinder:
			return "armbinder";
		default:
			return "none";
		}
	}

	// ================================================================================================= orders
	void PutGag(RE::Actor* a_actor, RE::TESForm* a_item, RE::Actor* a_abuser)  // I 610 DoEquipGag
	{
		if (!a_actor) {
			return;
		}
		if (Captive(a_actor)) {
			if (!In(a_actor, "DOMHasMouthGag")) {
				EnterGagged(a_actor, a_abuser, a_item);
			}
			return;
		}
		auto* gag = a_item ? a_item : EquippedGag(a_actor);  // I 622
		if (!gag) {
			gag = Gag(1);
		}
		if (!gag) {
			return;
		}
		Give(a_actor, gag);
		EquipTight(a_actor, gag);
		SetFlag(a_actor, "DOMHasMouthGag", true);
		TrainFacet(a_actor, "DOMTrainHumiliation", "naivety", 5.0f);
		TrainNb(a_actor, "DOMNbBondage");
		logger::info("devices: {} {:08X} (not a captive) gagged", Name(a_actor), a_actor->GetFormID());
	}

	void TakeGag(RE::Actor* a_actor, RE::Actor* a_abuser)  // I 571 DoRemoveGag
	{
		(void)a_abuser;
		if (!a_actor) {
			return;
		}
		if (Captive(a_actor)) {
			RemoveGag(a_actor);  // A 6557 ExitGagged
			return;
		}
		if (auto* gag = EquippedGag(a_actor)) {
			if (!Ours(gag)) {
				Refused(a_actor, gag, "remove gag");
				return;
			}
			Drop(a_actor, gag, nullptr, false);
		}
		SetFlag(a_actor, "DOMHasMouthGag", false);
	}

	void PutBlindfold(RE::Actor* a_actor, RE::TESForm* a_item, RE::Actor* a_abuser)  // K 4545 DOMDoEquipBlindfold
	{
		if (!a_actor) {
			return;
		}
		if (Captive(a_actor)) {
			EnterBlindfolded(a_actor, a_abuser, a_item);
			return;
		}
		auto* blindfold = a_item ? a_item : Blindfold(1);
		if (!blindfold) {
			return;
		}
		Give(a_actor, blindfold);
		EquipTight(a_actor, blindfold);
		SetFlag(a_actor, "DOMHasBlindfold", true);
		TrainFacet(a_actor, "DOMTrainSubmission", "humility", 5.0f);
		TrainNb(a_actor, "DOMNbBondage");
	}

	void TakeBlindfold(RE::Actor* a_actor, RE::Actor* a_abuser)  // K 4572 DOMDoRemoveBlindfold
	{
		if (!a_actor) {
			return;
		}
		if (Captive(a_actor)) {
			RemoveBlindfold(a_actor, a_abuser);  // A 6582 ExitBlindfolded
			return;
		}
		// DoM bug, fixed: the stranger branch took off the GAG here (GetEquippedGag, K 4584)
		if (auto* blindfold = EquippedBlindfold(a_actor)) {
			if (!Ours(blindfold)) {
				Refused(a_actor, blindfold, "remove blindfold");
				return;
			}
			Drop(a_actor, blindfold, nullptr, false);
		}
		SetFlag(a_actor, "DOMHasBlindfold", false);
	}

	void PutPlug(RE::Actor* a_actor, bool a_vaginal, RE::Actor* a_abuser)  // K 4595 DOMDoEquipPlug
	{
		(void)a_abuser;
		if (!a_actor) {
			return;
		}
		if (Captive(a_actor)) {
			EquipPlug(a_actor, a_vaginal);  // A 6701 EnterPlugged
			return;
		}
		auto* plug = Plug(a_vaginal);
		if (!plug) {
			return;
		}
		// DOMInteract.IncreaseArousal (K 4613 / 4618) is not ported: arousal belongs to the SexLab part
		TrainFacet(a_actor, a_vaginal ? "DOMTrainVaginal" : "DOMTrainAnal", a_vaginal ? "vaginal" : "anal", 5.0f);
		Give(a_actor, plug);
		EquipTight(a_actor, plug);
		SetFlag(a_actor, a_vaginal ? "DOMHasPlugVaginal" : "DOMHasPlugAnal", true);
		TrainNb(a_actor, "DOMNbShame");
	}

	void TakePlug(RE::Actor* a_actor, bool a_vaginal, RE::Actor* a_abuser)  // K 4630 DOMDoRemovePlug
	{
		if (!a_actor) {
			return;
		}
		if (Captive(a_actor)) {
			RemovePlug(a_actor, a_vaginal, a_abuser);  // A 6710 ExitPlugged
			return;
		}
		if (auto* plug = Plug(a_vaginal); plug && Count(a_actor, plug->As<RE::TESBoundObject>()) > 0) {
			Drop(a_actor, plug, nullptr, false);
		}
		// DoM bug, fixed: the anal branch cleared DOMHasPlugVaginal (K 4649)
		SetFlag(a_actor, a_vaginal ? "DOMHasPlugVaginal" : "DOMHasPlugAnal", false);
	}

	void TogglePlug(RE::Actor* a_actor, bool a_vaginal)  // K 3846 DOMDoPlug
	{
		if (!a_actor || Fleeing(a_actor)) {
			return;
		}
		if (HasPlug(a_actor, a_vaginal)) {
			TakePlug(a_actor, a_vaginal, Player());
		} else {
			PutPlug(a_actor, a_vaginal, Player());
		}
	}

	bool ToggleCuffs(RE::Actor* a_actor, Cuffs a_type)  // K 7619 DOMDoWearCuffs
	{
		if (!a_actor || Fleeing(a_actor) || !Captive(a_actor)) {
			return false;
		}
		if (!HasCuffsType(a_actor, static_cast<int>(a_type))) {
			return EnterCuffed(a_actor, a_type);
		}
		ExitCuffed(a_actor, Player());
		return true;
	}

	void Uncuff(RE::Actor* a_actor)  // K 7639 DOMDoUnCuff
	{
		if (a_actor && Captive(a_actor) && IsCuffed(a_actor)) {
			ExitCuffed(a_actor, Player());
		}
	}

	void RefreshStatus(RE::Actor* a_actor)  // A 4687 SetBondageDeviceStatus
	{
		if (!Captive(a_actor)) {
			return;
		}
		const Worn w(a_actor);
		SetFlag(a_actor, "DOMHasArmsDevice", ArmsBoundW(w));
		// CheckAndRegisterKink (21 / 17 / 16 / 20 / 19 / 18) is not ported: kinks belong to the mind's later blocks
		for (const bool vaginal : { true, false }) {
			const bool worn = vaginal ? WornPlugVaginalW(w) : WornPlugAnalW(w);
			const char* flag = vaginal ? "DOMHasPlugVaginal" : "DOMHasPlugAnal";
			if (worn && !In(a_actor, flag)) {
				Diary::NotifyEquipPlug(a_actor, !vaginal);
			}
			SetFlag(a_actor, flag, worn);
		}
		const bool collar = WornCollarW(w);
		const auto [it, first] = g_collared.try_emplace(a_actor->GetFormID(), collar);
		if (!first && collar && !it->second) {
			Diary::NotifyEquipCollar(a_actor);  // has_collar turned true (A 4280)
		}
		it->second = collar;
		SetFlag(a_actor, "DOMHasBlindfold", WornBlindfoldW(w));
		const bool gag = WornGagW(w);
		SetFlag(a_actor, "DOMHasMouthGag", gag);
		// A 4737: a gagged Nord thrall of Dawnguard leaves the thrall faction
		if (gag && Loaded("Dawnguard.esm")) {
			auto* thrall = Forms::PropAs<RE::TESFaction>("DOM_Core", "DLC1ThrallFaction");
			auto* voice = a_actor->GetActorBase() ? a_actor->GetActorBase()->GetVoiceType() : nullptr;
			const auto* maleNord = Forms::PropAs<RE::BGSVoiceType>("DOM_Core", "MaleNord");
			const auto* femaleNord = Forms::PropAs<RE::BGSVoiceType>("DOM_Core", "FemaleNord");
			if (thrall && voice && (voice == maleNord || voice == femaleNord) && Forms::InFaction(a_actor, thrall)) {
				Forms::RemoveFaction(a_actor, thrall);
			}
		}
	}

	void OnRelease(RE::Actor* a_actor)
	{
		if (!a_actor) {
			return;
		}
		g_quiet = true;
		const bool cuffed = IsCuffed(a_actor);
		for (const auto& t : kCuffTypes) {
			SetFlag(a_actor, t.flag, false);
		}
		RemoveCuffs(a_actor, nullptr);
		if (cuffed) {
			OffsetStop(a_actor);
		}
		// as Captivity::Release does for its own gag and blindfold: what the orders put on comes off, another mod's stays
		RemoveGag(a_actor);
		RemoveBlindfold(a_actor, nullptr);
		RemovePlug(a_actor, true, nullptr);
		RemovePlug(a_actor, false, nullptr);
		for (const char* flag : { "DOMHasArmsDevice", "DOMHasPlugAnal", "DOMHasPlugVaginal" }) {
			SetFlag(a_actor, flag, false);
		}
		g_collared.erase(a_actor->GetFormID());
		g_quiet = false;
	}

	// =============================================================================================== install
	namespace
	{
		void AddKw(RE::TESForm* a_form, RE::BGSKeyword* a_keyword, int& a_count)  // Z 493 / D 98 (PO3 AddKeywordToForm, memory only)
		{
			auto* keywords = a_form && a_keyword ? a_form->As<RE::BGSKeywordForm>() : nullptr;
			if (keywords && !keywords->HasKeyword(a_keyword) && keywords->AddKeyword(a_keyword)) {
				++a_count;
			}
		}
		void RemoveKw(RE::TESForm* a_form, RE::BGSKeyword* a_keyword, int& a_count)  // Z 482 / D 109
		{
			auto* keywords = a_form && a_keyword ? a_form->As<RE::BGSKeywordForm>() : nullptr;
			if (keywords && keywords->HasKeyword(a_keyword) && keywords->RemoveKeyword(a_keyword)) {
				++a_count;
			}
		}

		void LoadZaz()  // Z 222-320
		{
			constexpr auto zaz = "ZaZAnimationPack.esm"sv;
			if (!Loaded(zaz)) {
				return;
			}
			z.zazQuest = FromFile<RE::TESQuest>(0x00CD14, zaz);
			z.zbfFactionSlave = FromFile<RE::TESFaction>(0x0096AE, zaz);
			z.zbfFactionSlaver = FromFile<RE::TESFaction>(0x0096B0, zaz);
			z.zbfFactionGagAllowTalk = FromFile<RE::TESFaction>(0x0221B5, zaz);
			z.zbfCuffsLeatherBinds = FromFile(0x003008, zaz);
			z.zbfCuffsRope01 = FromFile(0x003005, zaz);
			z.zbfCuffsIronBlack = FromFile(0x003007, zaz);
			z.zbfCuffsSimpleBlack = FromFile(0x003002, zaz);
			z.zbfCuffsGSB = FromFile(0x005D91, zaz);
			z.zbfYokeWood01 = FromFile(0x021BB9, zaz);
			z.zbfYokeMetal03 = FromFile(0x007002, zaz);
			z.zbfWristArmbinder01 = FromFile(0x023143, zaz);
			z.zbfWristSimpleBlack = FromFile(0x001008, zaz);
			z.zbfGagCloth = FromFile(0x002004, zaz);
			z.zbfGagBall = FromFile(0x002007, zaz);
			z.zbfGagRing = FromFile(0x002006, zaz);
			z.zbfGagLog = FromFile(0x002002, zaz);
			z.zbfBlindHood = FromFile(0x005002, zaz);
			z.zbfBlindfoldMesh = FromFile(0x00700A, zaz);
			z.zbfBlindfold = FromFile(0x005010, zaz);
			z.zbfBlindfold1 = FromFile(0x005001, zaz);
			z.zbfBlindfold2 = FromFile(0x00500F, zaz);
			z.zbfBlindfold4 = FromFile(0x005011, zaz);
			z.zbfCollarIronBlack = FromFile(0x00500C, zaz);
			z.zbfCollarSimpleBlack = FromFile(0x003004, zaz);
			z.zbfCollarRope01 = FromFile(0x005003, zaz);
			z.zbfAnkleSteel = FromFile(0x004002, zaz);
			z.zbfAnkleIronHDT = FromFile(0x004009, zaz);
			z.zbfWeaponCane = FromFile(0x006004, zaz);
			z.zbfWeaponBrandingIron = FromFile(0x05B6E0, zaz);
			const auto furn = [zaz](RE::FormID a_id) { return FromFile<RE::TESFurniture>(a_id, zaz); };
			z.ZbfPole = furn(0x026D38);
			z.ZbfPoleBondage01 = furn(0x045624);
			z.ZbfCrossRoped01 = furn(0x026D33);
			z.ZbfTCross = furn(0x026D35);
			z.ZbfXCross = furn(0x00D7E0);
			z.ZbfXCrossDark = furn(0x026D3B);
			z.ZbfHPillory = furn(0x026383);
			z.ZbfPillory01 = furn(0x00FDE1);
			z.ZbfPillorySingle = furn(0x026D43);
			z.ZbfStocks = furn(0x026D2D);
			z.ZbfStocksKneeling = furn(0x057467);
			z.ZbfRack = furn(0x00E2BF);
			z.ZbfWheel = furn(0x00FDE0);
			z.ZbfWheel01 = furn(0x026D37);
			z.ZbfPony = furn(0x00DD49);
			z.ZbfPonyWoodenPony01 = furn(0x026D42);
			z.ZbfVerticalStocks = furn(0x00FDDF);
			z.ZbfBondagePoleStanding = furn(0x044AB2);
			z.zbfTorturePole02 = furn(0x038469);
			z.zbfXCrossOutdoor = furn(0x0500B1);
			z.zbfTreeBondage02 = furn(0x046CF0);
			z.zbfHorizontalPole = furn(0x07F1B8);
			z.ZazFurnitureList = FromFile<RE::BGSListForm>(0x07CBC8, zaz);
			if (!z.ZazFurnitureList) {
				z.ZazFurnitureList = FromFile<RE::BGSListForm>(0x07D12A, zaz);
			}
			// AddExtFurniture (Z 1749): returns at once when ZaZ 8 is installed (0x5E869), which every SE build of ZaZ is;
			// the lists for older ZaZ versions are not ported
			k.zbfFurniture = KeywordNamed("zbfFurniture");
			k.zpfFurniture = KeywordNamed("zpfFurniture");
			k.zbfWornDevice = KeywordNamed("zbfWornDevice");
			k.zbfWornWrist = KeywordNamed("zbfWornWrist");
			k.zbfWornEffectWrist = KeywordNamed("zbfWornEffectWrist");
			k.zbfWornBelt = KeywordNamed("zbfWornBelt");
			k.zbfWornYoke = KeywordNamed("zbfWornYoke");
			k.zbfWornElbows = KeywordNamed("zbfWornElbows");
			k.zbfWornGag = KeywordNamed("zbfWornGag");
			k.zbfWornCollar = KeywordNamed("zbfWornCollar");
			k.zbfWornBlindfold = KeywordNamed("zbfWornBlindfold");
			k.zbfWornAnalPlug = KeywordNamed("zbfWornAnalPlug");
			k.zbfWornVaginalPlug = KeywordNamed("zbfWornVaginalPlug");
			k.zbfEffectNoSprint = KeywordNamed("zbfEffectNoSprint");
			k.zbfEffectSlowMove = KeywordNamed("zbfEffectSlowMove");
			k.zbfWeaponPunishment = KeywordNamed("zbfWeaponPunishment");
			k.zbfEffectNoMove = KeywordNamed("zbfEffectNoMove");
			k.zbfFurnitureMilk1 = KeywordNamed("zbfFurnitureMilkOMatic");
			k.zbfFurnitureMilk2 = KeywordNamed("zbfFurnitureMilkoMaticII");
			k.zbfFurnitureHasAnkleCuffs = KeywordNamed("zbfFurnitureHasAnkleCuffs");
			k.zbfFurnitureHasWristCuffs = KeywordNamed("zbfFurnitureHasWristCuffs");
			k.zbfFurnitureWhippingDevice = KeywordNamed("zbfFurnitureWhippingDevice");
			k.zbfFurnitureWhippingFromFront = KeywordNamed("zbfFurnitureWhippingFromFront");
		}

		void LoadKeywords()
		{
			const auto own = [](const char* p) { return Own<RE::BGSKeyword>(p); };
			k.DOMIsDevice = own("DOMIsDevice");
			k.DOMWornDevice = own("DOMWornDevice");
			k.DOMWornBlindfold = own("DOMWornBlindfold");
			k.DOMWornGag = own("DOMWornGag");
			k.DOMWornWrist = own("DOMWornWrist");
			k.DOMWornYoke = own("DOMWornYoke");
			k.DOMWornArmbinder = own("DOMWornArmbinder");
			k.DOMWornCollar = own("DOMWornCollar");
			k.DOMWornCollarLeash = own("DOMWornCollarLeash");
			k.DOMWornLeash = own("DOMWornLeash");
			k.DOMWornPlugAnal = own("DOMWornPlugAnal");
			k.DOMWornPlugVaginal = own("DOMWornPlugVaginal");
			k.DOMNotDevice = own("DOMNotDevice");
			k.DOMWornCuffsFront = own("DOMWornCuffsFront");
			k.DOMWornCuffsCrossed = own("DOMWornCuffsCrossed");
			k.DOMWornCuffsBack = own("DOMWornCuffsBack");
			k.DOMWornCuffsBoxtied = own("DOMWornCuffsBoxtied");
			k.DOMPunisher = own("DOMPunisher");
			if (Loaded("PAH_HomeSweetHome.esp")) {  // Z 200-206
				k.PHHSHWornAnkles = KeywordNamed("PHHSHWornAnkles");
				k.PHHSHWornDevice = KeywordNamed("PHHSHWornDevice");
				k.PHHSHWornWrist = KeywordNamed("PHHSHWornWrist");
				k.PHHSHWornYoke = KeywordNamed("PHHSHWornYoke");
			}
			k.LF_Leash = KeywordNamed("lf_leash");
			k.dse_dm_KeywordFurniture = KeywordNamed("dse_dm_KeywordFurniture");
			k.sbcWornWrist = KeywordNamed("SBCK0977");  // Z 411-412: the SBC device is collar and wrist in one
			k.sbcWornCollar = k.sbcWornWrist;
			for (const char* name : { "SBC_KeywordCrawler", "SCB_KeywordCrawler", "SBCK0977" }) {
				if (!k.SBC_KeywordCrawler) {
					k.SBC_KeywordCrawler = KeywordNamed(name);
				}
			}
			k.DefeatWornDevice = KeywordNamed("DefeatWornDevice");
			k.DefeatActive = KeywordNamed("DefeatActive");
			// DD keywords are looked up whether DD is installed or not, as DoM did (D 56-80)
			k.zad_InventoryDevice = KeywordNamed("zad_InventoryDevice");
			k.zad_Lockable = KeywordNamed("zad_Lockable");
			k.zad_DeviousBelt = KeywordNamed("zad_DeviousBelt");
			k.zad_DeviousCollar = KeywordNamed("zad_DeviousCollar");
			k.zad_DeviousSuit = KeywordNamed("zad_DeviousSuit");
			k.zad_DeviousPetSuit = KeywordNamed("zad_DeviousPetSuit");
			k.zad_DeviousPonySuit = KeywordNamed("zad_DeviousPonySuit");
			k.zad_DeviousStraitJacket = KeywordNamed("zad_DeviousStraitJacket");
			k.zad_DeviousArmbinder = KeywordNamed("zad_DeviousArmbinder");
			k.zad_DeviousArmbinderElbow = KeywordNamed("zad_DeviousArmbinderElbow");
			k.zad_DeviousArmCuffs = KeywordNamed("zad_DeviousArmCuffs");
			k.zad_DeviousCuffsFront = KeywordNamed("zad_DeviousCuffsFront");
			k.zad_DeviousYoke = KeywordNamed("zad_DeviousYoke");
			k.zad_BoundCombatDisableKick = KeywordNamed("zad_BoundCombatDisableKick");
			k.zad_DeviousPlugVaginal = KeywordNamed("zad_DeviousPlugVaginal");
			k.zad_DeviousPlugAnal = KeywordNamed("zad_DeviousPlugAnal");
			k.zad_DeviousBlindfold = KeywordNamed("zad_DeviousBlindfold");
			k.zad_DeviousAnkleShackles = KeywordNamed("zad_DeviousAnkleShackles");
			k.zad_DeviousLegCuffs = KeywordNamed("zad_DeviousLegCuffs");
			k.zad_DeviousHobbleSkirt = KeywordNamed("zad_DeviousHobbleSkirt");
			k.zad_EffectForcedWalk = KeywordNamed("zad_EffectForcedWalk");
			k.zad_Property_Humiliating = KeywordNamed("zad_Property_Humiliating");
			k.zad_DeviousGag = KeywordNamed("zad_DeviousGag");
			k.zad_DeviousYokeBB = KeywordNamed("zad_DeviousYokeBB");
			k.zad_DeviousElbowTie = KeywordNamed("zad_DeviousElbowTie");
			k.zad_DeviousPonyGear = KeywordNamed("zad_DeviousPonyGear");
			k.zad_DeviousHeavyBondage = KeywordNamed("zad_DeviousHeavyBondage");
			k.dse_PlugAnal = FromFile<RE::BGSKeyword>(0x00082F, "dse-buttplug.esp");  // D 82
			// DOM_PAH (P 272-275)
			k.PAHCountsAsNaked = KeywordNamed("PAHCountsAsNaked");
			k.PAHRestraint = KeywordNamed("PAHRestraint");
			k.PAHRestraintLeash = KeywordNamed("PAHRestraintLeash");
			k.PAHPainGiver = KeywordNamed("PAHPainGiver");
		}

		int ApplyKeywordAdditions()  // Z 389-478, D 87-95: what DoM's Initialize writes onto other mods' forms (memory only)
		{
			int n = 0;
			constexpr auto leash = "Leash.esm"sv;
			if (Loaded(leash)) {  // Z 382-398
				z.LF_LeashBodyRope = FromFile<RE::TESObjectARMO>(0x000800, leash);
				z.LF_LeashHandChain = FromFile<RE::TESObjectARMO>(0x000D69, leash);
				z.LF_LeashNeckChain = FromFile<RE::TESObjectARMO>(0x000806, leash);
				z.LF_LeashNeckRope = FromFile<RE::TESObjectARMO>(0x000804, leash);
				z.LF_LeashNeckRunic = FromFile<RE::TESObjectARMO>(0x0002CE, leash);
				for (auto* armor : { z.LF_LeashBodyRope, z.LF_LeashHandChain, z.LF_LeashNeckRope, z.LF_LeashNeckChain, z.LF_LeashNeckRunic }) {
					AddKw(armor, k.DOMWornLeash, n);
					AddKw(armor, k.DOMWornDevice, n);
				}
				AddKw(z.LF_LeashHandChain, k.DOMWornWrist, n);
				for (auto* armor : { z.LF_LeashNeckRope, z.LF_LeashNeckChain, z.LF_LeashNeckRunic }) {
					AddKw(armor, k.DOMWornCollar, n);
				}
				AddKw(z.LF_LeashNeckRunic, k.DOMWornCollarLeash, n);  // magic leash type
			}
			if (k.LF_Leash) {  // Z 404-409
				for (const char* p : { "DOMLeashBodyRope", "DOMLeashNeckRope", "DOMLeashNeckChain", "DOMLeashNeckRunic" }) {
					AddKw(Own<RE::TESForm>(p), k.LF_Leash, n);
				}
			}
			if (g_hasZaz) {  // Z 438-463
				for (auto* f : { z.zbfCuffsRope01, z.zbfCuffsIronBlack, z.zbfCuffsSimpleBlack, z.zbfCuffsLeatherBinds, z.zbfCuffsGSB, z.zbfYokeWood01,
						 z.zbfYokeMetal03, z.zbfWristArmbinder01, z.zbfWristSimpleBlack, z.zbfGagCloth, z.zbfGagBall, z.zbfGagRing, z.zbfGagLog, z.zbfBlindHood,
						 z.zbfBlindfold, z.zbfBlindfold1, z.zbfBlindfold2, z.zbfBlindfold4, z.zbfBlindfoldMesh }) {
					RemoveKw(f, k.DOMNotDevice, n);
				}
				auto* xcross = Own<RE::TESForm>("DOMXCross");
				for (auto* kw : { k.zbfFurniture, k.zbfFurnitureHasAnkleCuffs, k.zbfFurnitureHasWristCuffs, k.zbfFurnitureWhippingDevice, k.zbfFurnitureWhippingFromFront }) {
					AddKw(xcross, kw, n);
				}
				// UpdateFurnitureList (Z 524): the two ZaZ milking machines join the plugin's list
				if (auto* list = Own<RE::BGSListForm>("DOMMilkMachineList")) {
					for (const RE::FormID id : { 0x026D2Eu, 0x026D32u }) {
						if (auto* machine = FromFile<RE::TESFurniture>(id, "ZaZAnimationPack.esm"); machine && !list->HasForm(machine)) {
							list->AddForm(machine);
							++n;
						}
					}
				}
			}
			for (const char* p : { "DLC1ClothesMothPriestBlindfold", "ArmorGag", "PrisonerCuffs1", "PrisonerCuffs2", "PrisonerCuffs3" }) {  // Z 474-478
				RemoveKw(Own<RE::TESForm>(p), k.DOMNotDevice, n);
			}
			if (g_hasZad) {  // D 90-93: DD's primitive plugs count as the plugin's plugs
				RemoveKw(z.zad_plugPrimitiveVaginal, k.DOMNotDevice, n);
				RemoveKw(z.zad_plugPrimitiveAnal, k.DOMNotDevice, n);
				AddKw(z.zad_plugPrimitiveVaginal, k.DOMWornPlugVaginal, n);
				AddKw(z.zad_plugPrimitiveAnal, k.DOMWornPlugAnal, n);
			}
			return n;
		}
	}

	void Install()
	{
		g_keywordsByName.clear();
		k = {};
		z = {};
		LoadKeywords();
		LoadZaz();
		g_hasZaz = z.zazQuest != nullptr;  // Z 425
		g_zazVersion = -1;
		if (g_hasZaz) {
			g_zazVersion = 0;
			if (FromFile(0x085E57, "ZaZAnimationPack.esm")) {
				g_zazVersion = 1;
			}
			if (FromFile(0x09BE97, "ZaZAnimationPack.esm")) {
				g_zazVersion = 2;
			}
		}
		// DOM_ZAD.Initialize (D 44): DD is "there" when its assets are
		g_hasZad = Loaded("Devious Devices - Assets.esm");
		if (g_hasZad) {
			z.zadQuest = FromFile<RE::TESQuest>(0x00F624, "Devious Devices - Integration.esm");
			z.zad_plugPrimitiveVaginal = FromFile(0x018713, "Devious Devices - Assets.esm");
			z.zad_plugPrimitiveAnal = FromFile(0x018714, "Devious Devices - Assets.esm");
		}
		z.aygasQuest = FromFile<RE::TESQuest>(0x00182B, "PAH_AndYouGetASlave.esp");
		z.hshQuest = FromFile<RE::TESQuest>(0x008402, "PAH_HomeSweetHome.esp");
		z.pahQuest = FromFile<RE::TESQuest>(0x01FAEF, "paradise_halls.esm");
		g_hasGSPoses = Loaded("_GSPoses.esp");
		logger::info("devices: GSPoses {} - pose lists {}", g_hasGSPoses ? "loaded" : "not loaded",
			g_hasGSPoses ? "choose their GS poses first" : "skip their GS entries");
		const int added = ApplyKeywordAdditions();
		int ownMissing = 0;
		for (const char* p : { "DOMWornGag", "DOMWornBlindfold", "DOMWornWrist", "DOMWornCollar", "DOMHasMouthGag", "DOMHasBlindfold", "DOMHasCuffsBack",
				 "DOMHasCuffsFront", "DOMHasCuffsCrossed", "DOMHasCuffsBoxTied", "DOMHasArmsDeviceYoke", "DOMHasArmsDeviceBinder", "DOMHasPlugAnal",
				 "DOMHasPlugVaginal", "DOMWristRope", "DOMCuffsRope", "DOMYokeWood", "DOMWristArmbinder", "DOMPlugAnal", "DOMPlugVaginal" }) {
			if (!Own<RE::TESForm>(p)) {
				++ownMissing;
			}
		}
		logger::info("devices: ZaZ {} (version {}), Devious Devices {}, Leash {}, HSH {}, AYGAS {}, PAH {}, Defeat {}, {} keyword(s)/list entries added in memory, "
					 "{} DOM_ZAZ binding(s) missing",
			g_hasZaz, g_zazVersion, g_hasZad, Loaded("Leash.esm"), Loaded("PAH_HomeSweetHome.esp"), z.aygasQuest != nullptr, z.pahQuest != nullptr,
			k.DefeatWornDevice != nullptr, added, ownMissing);
	}

	void OnGame()
	{
		g_collared.clear();
		// PAHCore.Pah_Dwarven_Device: a property of PAH's own quest script, readable once the game runs
		if (z.pahQuest && !k.Pah_Dwarven_Device) {
			if (auto* value = Vm::Property(z.pahQuest, "PAHCore", "Pah_Dwarven_Device")) {
				k.Pah_Dwarven_Device = value->Unpack<RE::BGSKeyword*>();
			}
		}
	}

	// ================================================================================================ natives
	namespace
	{
		using C = Shim::Call;

		RE::Actor* ActorArg(C& c, std::size_t i) { return c.Arg<RE::Actor*>(i); }
		RE::TESForm* FormArg(C& c, std::size_t i) { return c.Arg<RE::TESForm*>(i); }

		void LogLine(const char* a_script, C& c)  // LogInfo / LogTrace (Debug.Trace "DOM_Zaz: ...")
		{
			const auto msg = c.Arg<std::string>(0);
			if (Verbose() || std::string_view(c.fn.source) == "LogInfo"sv) {
				logger::info("{}: {}", a_script, msg);
			}
		}

		void DefineZaz()
		{
			const auto Z = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_ZAZ", a_fn, std::move(a_handler)); };
			Z("Initialize", [](C&) { logger::info("devices: DOM_ZAZ.Initialize - done natively at data load"); });
			Z("LogInfo", [](C& c) { LogLine("DOM_Zaz", c); });
			Z("LogTrace", [](C& c) { LogLine("DOM_Zaz", c); });
			Z("AddExtFurniture", [](C&) {});  // Z 1749: ZaZ 8 carries the list (see Install)
			Z("UpdateFurnitureList", [](C&) {});  // done in Install
			Z("AddKeywordToForm", [](C& c) { int n = 0; AddKw(FormArg(c, 0), c.Arg<RE::BGSKeyword*>(1), n); });
			Z("RemoveKeywordOnForm", [](C& c) { int n = 0; RemoveKw(FormArg(c, 0), c.Arg<RE::BGSKeyword*>(1), n); });
			Z("AddFormToList", [](C& c) {  // Z 504
				auto* list = c.Arg<RE::BGSListForm*>(0);
				auto* form = FormArg(c, 1);
				if (list && form && !list->HasForm(form)) {
					list->AddForm(form);
				}
			});
			Z("RemoveFormFromList", [](C& c) {  // Z 514: RemoveAddedForm
				auto* list = c.Arg<RE::BGSListForm*>(0);
				auto* form = FormArg(c, 1);
				if (list && form && list->scriptAddedTempForms) {
					auto& added = *list->scriptAddedTempForms;
					for (auto it = added.begin(); it != added.end(); ++it) {
						if (*it == form->GetFormID()) {
							added.erase(it);
							break;
						}
					}
				}
			});
			// furniture (Z 531-722)
			Z("GetFurnitureList", [](C& c) { c.Return(z.ZazFurnitureList ? z.ZazFurnitureList : Own<RE::BGSListForm>("DOMFurnitureList")); });
			Z("GetMilkFurniture", [](C& c) { c.Return(Own<RE::BGSListForm>("DOMMilkMachineList")); });
			Z("GetFurniturePoleStanding", [](C& c) { c.Return(First(z.ZbfBondagePoleStanding, OwnFurniture("DOMCrossRoped"))); });
			Z("GetFurniturePole", [](C& c) { c.Return(First(z.ZbfPoleBondage01, OwnFurniture("DOMCrossRoped"))); });
			Z("GetFurniturePole02", [](C& c) { c.Return(First(z.zbfTorturePole02, OwnFurniture("DOMXCross"))); });
			Z("GetFurniturePoleCross", [](C& c) { c.Return(First(z.zbfXCrossOutdoor, OwnFurniture("DOMXCross"))); });
			Z("GetFurnitureTree", [](C& c) { c.Return(First(z.zbfTreeBondage02, AygasStocks(), HshStocks(), OwnFurniture("DOMHPillory"))); });
			Z("GetFurnitureStake", [](C& c) { c.Return(First(z.zbfHorizontalPole, AygasStocks(), OwnFurniture("DOMHPillory"))); });
			Z("GetFurniturePoleMulti", [](C& c) { c.Return(First(z.ZbfPole, OwnFurniture("DOMCrossRoped"))); });
			Z("GetFurnitureTCross01", [](C& c) { c.Return(First(z.ZbfCrossRoped01, OwnFurniture("DOMCrossRoped"))); });
			Z("GetFurnitureTCross", [](C& c) { c.Return(First(z.ZbfTCross, OwnFurniture("DOMCrossRoped"))); });
			Z("GetFurnitureXCross", [](C& c) { c.Return(First(z.ZbfXCross, OwnFurniture("DOMXCross"))); });
			Z("GetFurnitureXCrossDark", [](C& c) { c.Return(First(z.ZbfXCrossDark, OwnFurniture("DOMXCross"))); });
			Z("GetFurnitureHPillory", [](C& c) { c.Return(First(z.ZbfHPillory, OwnFurniture("DOMHPillory"))); });
			Z("GetFurniturePillory", [](C& c) { c.Return(First(z.ZbfPillory01, AygasPillory(), OwnFurniture("DOMHPillory"))); });
			// DoM bug, fixed: GetFurniturePillorySingle tested ZbfPillory01 and returned ZbfPillorySingle (Z 646), which
			// could hand out None while the fall-backs were there
			Z("GetFurniturePillorySingle", [](C& c) { c.Return(First(z.ZbfPillorySingle, AygasPillory(), OwnFurniture("DOMHPillory"))); });
			Z("GetFurnitureStocksX", [](C& c) { c.Return(First(z.ZbfStocks, AygasStocks(), HshStocks(), OwnFurniture("DOMHPillory"))); });
			Z("GetFurnitureStocks", [](C& c) { c.Return(First(z.ZbfVerticalStocks, AygasStocks(), HshStocks(), OwnFurniture("DOMXCross"))); });
			Z("GetFurnitureStocksKneeling", [](C& c) { c.Return(First(z.ZbfStocksKneeling, OwnFurniture("DOMHPillory"))); });
			Z("GetFurnitureRack", [](C& c) { c.Return(First(z.ZbfRack, OwnFurniture("DOMRack"))); });
			Z("GetFurnitureWheel", [](C& c) { c.Return(First(z.ZbfWheel, OwnFurniture("DOMRack"))); });
			Z("GetFurnitureWheel01", [](C& c) { c.Return(First(z.ZbfWheel01, OwnFurniture("DOMRack"))); });
			Z("GetFurniturePony", [](C& c) { c.Return(First(z.ZbfPonyWoodenPony01, OwnFurniture("DOMXCross"))); });
			Z("GetFurnitureWoodenHorse", [](C& c) { c.Return(First(z.ZbfPony, OwnFurniture("DOMXCross"))); });
			// items (Z 724-1006)
			Z("GetLeashedCollar", [](C& c) { c.Return(Own<RE::TESForm>("DOMLeashNeckChain")); });
			Z("GetLeashCollarByType", [](C& c) { c.Return(LeashCollarByType(ActorArg(c, 0), c.Arg<std::int32_t>(1))); });
			Z("GetEquippedLeashCollar", [](C& c) { c.Return(EquippedLeashCollar(ActorArg(c, 0))); });
			Z("GetIronCollar", [](C& c) { c.Return(Collar(0)); });
			Z("GetSimpleCollar", [](C& c) { c.Return(Collar(1)); });
			Z("GetRopeCollar", [](C& c) { c.Return(Collar(2)); });
			Z("GetAnkleSteel", [](C& c) { c.Return(z.zbfAnkleSteel); });
			Z("GetAnkleIron", [](C& c) { c.Return(z.zbfAnkleIronHDT); });
			Z("GetWeaponCane", [](C& c) { c.Return(z.zbfWeaponCane ? z.zbfWeaponCane : Own<RE::TESForm>("DOMCane")); });
			Z("GetSmartCuffs", [](C& c) { c.Return(SmartCuffs(c.Arg<float>(0))); });
			Z("GetCuffsRope", [](C& c) { c.Return(DOMCuffsRope()); });
			Z("GetWristRope", [](C& c) { c.Return(DOMWristRope()); });
			Z("GetCuffsRope01", [](C& c) { c.Return(z.zbfCuffsRope01 ? z.zbfCuffsRope01 : DOMCuffsRope()); });
			Z("GetCuffsPrisoner", [](C& c) { c.Return(PrisonerCuffs(1)); });
			Z("GetCuffsIron", [](C& c) { c.Return(CuffsIron()); });
			Z("GetCuffsSimple", [](C& c) { c.Return(CuffsSimple()); });
			Z("GetCuffsLeather", [](C& c) { c.Return(CuffsLeather()); });
			Z("GetCuffsGSB", [](C& c) { c.Return(z.zbfCuffsGSB ? z.zbfCuffsGSB : PrisonerCuffs(1)); });
			Z("GetYoke", [](C& c) { c.Return(Own<RE::TESForm>("DOMYokeWood")); });
			Z("GetArmbinder", [](C& c) { c.Return(Own<RE::TESForm>("DOMWristArmbinder")); });
			Z("GetGag", [](C& c) { c.Return(Gag(c.Arg<std::int32_t>(0))); });
			Z("GetGagCloth", [](C& c) { c.Return(Gag(1)); });
			Z("GetGagBall", [](C& c) { c.Return(Gag(2)); });
			Z("GetGagRing", [](C& c) { c.Return(Gag(3)); });
			Z("GetGagLog", [](C& c) { c.Return(Gag(4)); });
			Z("GetBlindfold", [](C& c) { c.Return(Blindfold(c.Arg<std::int32_t>(0))); });
			Z("GetBlindfold0", [](C& c) { c.Return(Blindfold(1)); });
			Z("GetBlindfoldMesh", [](C& c) { c.Return(Blindfold(2)); });
			Z("GetBlindfold1", [](C& c) { c.Return(Blindfold(3)); });
			Z("GetBlindfold2", [](C& c) { c.Return(z.zbfBlindfold2 ? z.zbfBlindfold2 : MothPriestBlindfold()); });
			Z("GetBlindfold4", [](C& c) { c.Return(z.zbfBlindfold4 ? z.zbfBlindfold4 : MothPriestBlindfold()); });
			Z("GetBlindHood", [](C& c) { c.Return(Blindfold(4)); });
			Z("GetBlindHood1", [](C& c) { c.Return(Blindfold(5)); });
			Z("GetBlindHoodDB", [](C& c) { c.Return(Blindfold(6)); });
			Z("GetPlugAnal", [](C& c) { c.Return(Plug(false)); });
			Z("GetPlugVaginal", [](C& c) { c.Return(Plug(true)); });
			Z("FindCuffs", [](C& c) {  // Z 1542: a restraint she wears in slot 59, else any of her inventory
				auto* actor = ActorArg(c, 0);
				RE::TESForm* found = nullptr;
				if (auto* worn = WornForm(actor, 0x20000000); worn && IsItemRestraint(worn)) {
					found = worn;
				} else if (actor) {
					for (const auto& item : Items(actor)) {
						if (IsItemRestraint(item.object)) {
							found = item.object;
							break;
						}
					}
				}
				c.Return(found);
			});
			Z("GetEquippedCuffs", [](C& c) { c.Return(EquippedCuffs(ActorArg(c, 0))); });
			Z("GetEquippedCollar", [](C& c) { c.Return(EquippedCollar(ActorArg(c, 0))); });
			Z("GetEquippedGag", [](C& c) { c.Return(EquippedGag(ActorArg(c, 0))); });
			Z("GetEquippedBlindfold", [](C& c) { c.Return(EquippedBlindfold(ActorArg(c, 0))); });
			// state (Z 1008-1195)
			Z("hasPlugAnal", [](C& c) { c.Return(HasPlug(ActorArg(c, 0), false)); });
			Z("hasPlugVaginal", [](C& c) { c.Return(HasPlug(ActorArg(c, 0), true)); });
			Z("hasBlindfold", [](C& c) { c.Return(HasBlindfold(ActorArg(c, 0))); });
			Z("hasMouthGag", [](C& c) { c.Return(HasMouthGag(ActorArg(c, 0))); });
			Z("hasCuffs", [](C& c) { c.Return(HasCuffs(ActorArg(c, 0))); });
			Z("wornLeash", [](C& c) { c.Return(WornLeash(ActorArg(c, 0))); });
			Z("wornMagicLeash", [](C& c) { c.Return(WornMagicLeash(ActorArg(c, 0))); });
			Z("wornBlindfold", [](C& c) { c.Return(WornBlindfold(ActorArg(c, 0))); });
			Z("wornplugAnal", [](C& c) { c.Return(WornPlugAnal(ActorArg(c, 0))); });
			Z("wornplugVaginal", [](C& c) { c.Return(WornPlugVaginal(ActorArg(c, 0))); });
			Z("wornCollar", [](C& c) { c.Return(WornCollar(ActorArg(c, 0))); });
			Z("wornGag", [](C& c) { c.Return(Worn(ActorArg(c, 0)).Any({ k.zbfWornGag, k.DOMWornGag })); });  // Z 1127: ZaZ / DoM only
			Z("wornMouthGag", [](C& c) { c.Return(WornMouthGag(ActorArg(c, 0))); });
			Z("wornWrist", [](C& c) { c.Return(WornWrist(ActorArg(c, 0))); });
			Z("wornCuffs", [](C& c) { c.Return(WornWrist(ActorArg(c, 0))); });
			Z("wornDevice", [](C& c) { c.Return(WornDevice(ActorArg(c, 0))); });
			Z("wornCuffsFront", [](C& c) { c.Return(Worn(ActorArg(c, 0)).Has(k.DOMWornCuffsFront)); });
			Z("wornCuffsCrossed", [](C& c) { c.Return(Worn(ActorArg(c, 0)).Has(k.DOMWornCuffsCrossed)); });
			Z("wornCuffsBack", [](C& c) { c.Return(Worn(ActorArg(c, 0)).Has(k.DOMWornCuffsBack)); });
			Z("wornCuffsBoxtied", [](C& c) { c.Return(Worn(ActorArg(c, 0)).Has(k.DOMWornCuffsBoxtied)); });
			Z("wornBelt", [](C& c) { c.Return(WornBelt(ActorArg(c, 0))); });
			Z("wornEffectWrist", [](C& c) { c.Return(Worn(ActorArg(c, 0)).Has(k.zbfWornEffectWrist)); });
			Z("wornYoke", [](C& c) { c.Return(WornYoke(ActorArg(c, 0))); });
			Z("wornArmbinder", [](C& c) { c.Return(WornArmbinder(ActorArg(c, 0))); });
			Z("wornRestraints", [](C& c) { c.Return(WornRestraints(ActorArg(c, 0))); });
			Z("HasDefeat", [](C& c) { c.Return(k.DefeatWornDevice != nullptr); });
			Z("HasDefeatWornDevice", [](C& c) { c.Return(Kw(FormArg(c, 0), k.DefeatWornDevice)); });
			Z("HasDefeatActive", [](C& c) {
				auto* actor = ActorArg(c, 0);
				c.Return(k.DefeatActive && actor && actor->HasKeyword(k.DefeatActive));
			});
			Z("IsFurnitureDevice", [](C& c) { c.Return(IsFurnitureDevice(c.Arg<RE::TESObjectREFR*>(0))); });
			Z("IsMilkingDevice", [](C& c) { c.Return(IsMilkingDevice(c.Arg<RE::TESObjectREFR*>(0))); });
			Z("IsWeaponPunishment", [](C& c) { c.Return(IsWeaponPunishment(FormArg(c, 0))); });
			// item tests (Z 1227-1455)
			Z("hasKeywordNoMove", [](C& c) { c.Return(Kw(FormArg(c, 0), k.zbfEffectNoMove)); });
			Z("hasKeywordGag", [](C& c) { c.Return(KwGag(FormArg(c, 0))); });
			Z("hasKeywordBlindfold", [](C& c) { c.Return(KwBlindfold(FormArg(c, 0))); });
			Z("hasKeywordPlugAnal", [](C& c) { c.Return(KwPlugAnal(FormArg(c, 0))); });
			Z("hasKeywordPlugVaginal", [](C& c) { c.Return(KwPlugVaginal(FormArg(c, 0))); });
			Z("hasKeywordWrist", [](C& c) { c.Return(KwWrist(FormArg(c, 0))); });
			Z("hasKeywordYoke", [](C& c) { c.Return(KwYoke(FormArg(c, 0))); });
			Z("isYoked", [](C& c) { c.Return(IsYoked(FormArg(c, 0))); });
			Z("hasKeywordArmbinder", [](C& c) { c.Return(KwArmbinder(FormArg(c, 0))); });
			Z("hasKeywordCollar", [](C& c) { c.Return(KwCollar(FormArg(c, 0))); });
			Z("hasKeywordDevice", [](C& c) { c.Return(KwDevice(FormArg(c, 0))); });
			Z("hasKeywordFurniture", [](C& c) { c.Return(KwFurniture(FormArg(c, 0))); });
			Z("IsItemRestraint", [](C& c) { c.Return(IsItemRestraint(FormArg(c, 0))); });
			Z("IsItemOffsetOnlyRestraint", [](C& c) { c.Return(FormArg(c, 0) && FormArg(c, 0) == PrisonerCuffs(2)); });  // Z 1372
			Z("IsItemCollar", [](C& c) { c.Return(IsItemCollar(FormArg(c, 0))); });
			Z("IsItemMouthGag", [](C& c) { c.Return(IsItemMouthGag(FormArg(c, 0))); });
			Z("IsItemBlindfold", [](C& c) { c.Return(IsItemBlindfold(FormArg(c, 0))); });
			Z("IsItemPlugAnal", [](C& c) { c.Return(IsItemPlugAnal(FormArg(c, 0))); });
			Z("IsItemPlugVaginal", [](C& c) { c.Return(IsItemPlugVaginal(FormArg(c, 0))); });
			Z("IsItemDevice", [](C& c) { c.Return(IsItemDevice(FormArg(c, 0))); });
			// ZaZ factions (Z 1651-1705): another mod's factions, written on the actor itself
			const auto zfac = [](RE::TESFaction* a_faction, RE::Actor* a_actor, bool a_add) {
				if (!a_faction || !a_actor) {
					return;
				}
				if (a_add) {
					if (!Forms::InFaction(a_actor, a_faction)) {
						Forms::SetFaction(a_actor, a_faction, 0);  // Actor.AddToFaction
					}
				} else {
					Forms::RemoveFaction(a_actor, a_faction);
				}
			};
			Z("isZazSlave", [](C& c) { c.Return(z.zbfFactionSlave && Forms::InFaction(ActorArg(c, 0), z.zbfFactionSlave)); });
			Z("isZazSlaver", [](C& c) { c.Return(z.zbfFactionSlaver && Forms::InFaction(ActorArg(c, 0), z.zbfFactionSlaver)); });
			Z("AddToZazSlaveFaction", [zfac](C& c) { zfac(z.zbfFactionSlave, ActorArg(c, 0), true); });
			Z("RemoveFromZazSlaveFaction", [zfac](C& c) { zfac(z.zbfFactionSlave, ActorArg(c, 0), false); });
			Z("AddToZazSlaverFaction", [zfac](C& c) { zfac(z.zbfFactionSlaver, ActorArg(c, 0), true); });
			Z("RemoveFromZazSlaverFaction", [zfac](C& c) { zfac(z.zbfFactionSlaver, ActorArg(c, 0), false); });
			Z("AddToZazGagAllowTalkFaction", [zfac](C& c) { zfac(z.zbfFactionGagAllowTalk, ActorArg(c, 0), true); });
			Z("RemoveFromZazGagAllowTalkFaction", [zfac](C& c) { zfac(z.zbfFactionGagAllowTalk, ActorArg(c, 0), false); });
			// Display Model 3 (Z 1707-1726): a captive locked in a DM3 device. DOM_Actor.EnterOnDutyRestrained /
			// ExitOnDuty (the on-duty states) are not ported; the event is logged.
			Z("DSE_DM_RegisterActor", [](C& c) {
				auto* actor = ActorArg(c, 0);
				logger::info("devices: Display Model locked {} {:08X} in a device - on-duty restrained is not ported", Name(actor), actor ? actor->GetFormID() : 0);
			});
			Z("DSE_DM_UnregisterActor", [](C& c) {
				auto* actor = ActorArg(c, 0);
				logger::info("devices: Display Model released {} {:08X} - on-duty restrained is not ported", Name(actor), actor ? actor->GetFormID() : 0);
			});
			// ZaZ's own script (Z 1728-1747), reached by name only when ZaZ is loaded
			Z("RegisterForSexLab", [](C&) {
				if (z.zazQuest) {
					Vm::CallMethod(z.zazQuest, "zbfSexLab", "RegisterForSexLab", Vm::Callback{});
				}
			});
			Z("WriteConfig", [](C& c) {  // JsonUtil.SetIntValue(file, "zazoverride", ZAZ.bOverrideSexLabAnimation)
				auto* value = z.zazQuest ? Vm::Property(z.zazQuest, "zbfSexLab", "bOverrideSexLabAnimation") : nullptr;
				if (value) {
					Vm::CallStatic("JsonUtil", "SetIntValue", Vm::Callback{}, RE::BSFixedString(c.Arg<std::string>(0)), RE::BSFixedString("zazoverride"),
						static_cast<std::int32_t>(value->Unpack<bool>() ? 1 : 0));
				}
			});
			Z("ReadConfig", [](C& c) {  // ZAZ.bOverrideSexLabAnimation = JsonUtil.GetIntValue(file, "zazoverride", 0)
				if (!z.zazQuest) {
					return;
				}
				Vm::CallStatic("JsonUtil", "GetIntValue", Vm::OnResult([](RE::BSScript::Variable a_result) {
					if (auto* value = z.zazQuest ? Vm::Property(z.zazQuest, "zbfSexLab", "bOverrideSexLabAnimation") : nullptr) {
						value->SetBool(a_result.IsInt() && a_result.GetSInt() != 0);
					}
				}),
					RE::BSFixedString(c.Arg<std::string>(0)), RE::BSFixedString("zazoverride"), static_cast<std::int32_t>(0));
			});
		}

		void DefineZad()
		{
			const auto D = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_ZAD", a_fn, std::move(a_handler)); };
			D("Initialize", [](C&) { logger::info("devices: DOM_ZAD.Initialize - done natively at data load (Devious Devices {})", g_hasZad); });
			D("LogInfo", [](C& c) { logger::info("DOM_ZAD: {}", c.Arg<std::string>(0)); });
			D("AddkeywordToForm", [](C& c) { int n = 0; AddKw(FormArg(c, 0), c.Arg<RE::BGSKeyword*>(1), n); });
			D("RemoveKeywordOnForm", [](C& c) { int n = 0; RemoveKw(FormArg(c, 0), c.Arg<RE::BGSKeyword*>(1), n); });
			D("GetPlugAnal", [](C& c) { c.Return(z.zad_plugPrimitiveAnal); });
			D("GetPlugVaginal", [](C& c) { c.Return(z.zad_plugPrimitiveVaginal); });
			D("wornGag", [](C& c) { c.Return(Worn(ActorArg(c, 0)).Has(k.zad_DeviousGag)); });
			D("wornHumiliating", [](C& c) { c.Return(WornDDHumiliating(ActorArg(c, 0))); });
			D("wornBlindfold", [](C& c) { c.Return(Worn(ActorArg(c, 0)).Has(k.zad_DeviousBlindfold)); });
			D("wornWrist", [](C& c) { c.Return(Worn(ActorArg(c, 0)).Any({ k.zad_DeviousCuffsFront, k.zad_DeviousArmCuffs })); });
			D("wornLeash", [](C& c) { c.Return(ZadWornLeash(Worn(ActorArg(c, 0)))); });
			D("wornPlugAnal", [](C& c) { c.Return(Worn(ActorArg(c, 0)).Any({ k.zad_DeviousPlugAnal, k.dse_PlugAnal })); });
			D("wornPlugVaginal", [](C& c) { c.Return(Worn(ActorArg(c, 0)).Has(k.zad_DeviousPlugVaginal)); });
			D("wornDisableKick", [](C& c) { c.Return(WornDDDisableKick(ActorArg(c, 0))); });
			D("wornArmbinder", [](C& c) { c.Return(Worn(ActorArg(c, 0)).Any({ k.zad_DeviousArmbinderElbow, k.zad_DeviousArmbinder })); });
			D("wornBelt", [](C& c) { c.Return(Worn(ActorArg(c, 0)).Has(k.zad_DeviousBelt)); });
			D("wornYoke", [](C& c) { c.Return(Worn(ActorArg(c, 0)).Has(k.zad_DeviousYoke)); });
			D("wornStraitJacket", [](C& c) { c.Return(WornDDStraitJacket(ActorArg(c, 0))); });
			D("wornPetSuit", [](C& c) { c.Return(WornDDPetSuit(ActorArg(c, 0))); });
			D("wornDeviousSuit", [](C& c) { c.Return(WornDDSuit(ActorArg(c, 0))); });
			D("wornCollar", [](C& c) { c.Return(Worn(ActorArg(c, 0)).Has(k.zad_DeviousCollar)); });
			D("wornDevice", [](C& c) { c.Return(Worn(ActorArg(c, 0)).Any({ k.zad_Lockable, k.zad_InventoryDevice })); });
			// zadLibs.GetRenderedDevice returns at once in Papyrus; a native cannot wait for a Papyrus answer. Nothing in
			// Diary of Mine 8.5.6f calls it; it answers None and says so.
			D("GetRenderedDevice", [](C& c) {
				logger::info("devices: DOM_ZAD.GetRenderedDevice({:08X}) has no native answer (Devious Devices' own script holds it) - None",
					FormArg(c, 0) ? FormArg(c, 0)->GetFormID() : 0);
			});
			// zadLibs.ManipulateGenericDevice(slave, item, equip, skipEvents = !equip, skipMutex = false) - DD's own API,
			// called by name and only when DD is loaded (D 268)
			D("ManipulateGenericDevice", [](C& c) {
				auto* actor = ActorArg(c, 0);
				auto* armor = c.Arg<RE::TESObjectARMO*>(1);
				const bool equip = c.Arg<bool>(2);
				if (!z.zadQuest || !actor || !armor) {
					return;
				}
				const bool ok = Vm::CallMethod(z.zadQuest, "zadLibs", "ManipulateGenericDevice", Vm::Callback{}, actor, armor, equip, !equip, false);
				logger::info("devices: Devious Devices {} {:08X} on {} {:08X}{}", equip ? "locks" : "unlocks", armor->GetFormID(), Name(actor), actor->GetFormID(),
					ok ? "" : " - call FAILED");
			});
			D("hasKeywordGag", [](C& c) { c.Return(Kw(FormArg(c, 0), k.zad_DeviousGag)); });
			D("hasKeywordWrist", [](C& c) { c.Return(ZadKwWrist(FormArg(c, 0))); });
			D("hasKeywordPlugAnal", [](C& c) { c.Return(ZadKwPlugAnal(FormArg(c, 0))); });
			D("hasKeywordPlugVaginal", [](C& c) { c.Return(Kw(FormArg(c, 0), k.zad_DeviousPlugVaginal)); });
			D("hasKeywordArmbinder", [](C& c) { c.Return(ZadKwArmbinder(FormArg(c, 0))); });
			D("hasKeywordYoke", [](C& c) { c.Return(Kw(FormArg(c, 0), k.zad_DeviousYoke)); });
			D("isYoked", [](C& c) { c.Return(ZadIsYoked(FormArg(c, 0))); });
			D("hasKeywordDevice", [](C& c) { c.Return(ZadKwDevice(FormArg(c, 0))); });
			D("hasKeywordLockable", [](C& c) { c.Return(Kw(FormArg(c, 0), k.zad_Lockable)); });
			D("hasKeywordInventory", [](C& c) { c.Return(Kw(FormArg(c, 0), k.zad_InventoryDevice)); });
		}

		// the device orders as the dialogue fragments and the menus call them
		void DefineOrders()
		{
			// DOM_Interactor (I 571-638); these were Captivity's gag-only handlers, now with the chosen gag and the
			// stranger branch
			const auto I = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Interactor", a_fn, std::move(a_handler)); };
			I("DoEquipGag", [](C& c) { PutGag(ActorArg(c, 0), FormArg(c, 3), ActorArg(c, 2)); });
			I("DoRemoveGag", [](C& c) {
				auto* actor = ActorArg(c, 0);
				auto* gag = EquippedGag(actor);
				TakeGag(actor, ActorArg(c, 2));
				c.Return(gag);
			});
			I("UnEquipGag", [](C& c) {  // I 593
				auto* actor = ActorArg(c, 0);
				if (!actor || !In(actor, "DOMHasMouthGag")) {  // has_mouth_gag (captive) / IsInFaction(DOMHasMouthGag) (anyone else)
					return;
				}
				auto* gag = EquippedGag(actor);
				TakeGag(actor, ActorArg(c, 2));
				c.Return(gag);
			});
			// DOM_Keys (K 3846-4658, 7619-7651)
			const auto K = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Keys", a_fn, std::move(a_handler)); };
			K("DOMDoGag", [](C& c) {  // K 3865
				auto* actor = ActorArg(c, 0);
				if (!actor || Fleeing(actor)) {
					return;
				}
				if (HasMouthGag(actor)) {
					TakeGag(actor, RE::PlayerCharacter::GetSingleton());
				} else {
					PutGag(actor, FormArg(c, 1), RE::PlayerCharacter::GetSingleton());
				}
			});
			K("DOMDoPlug", [](C& c) { TogglePlug(ActorArg(c, 0), c.Arg<bool>(1)); });
			K("DOMDoEquipPlug", [](C& c) { PutPlug(ActorArg(c, 0), c.Arg<bool>(1), RE::PlayerCharacter::GetSingleton()); });
			K("DOMDoRemovePlug", [](C& c) { TakePlug(ActorArg(c, 0), c.Arg<bool>(1), RE::PlayerCharacter::GetSingleton()); });
			K("DOMDoEquipBlindfold", [](C& c) { PutBlindfold(ActorArg(c, 0), FormArg(c, 1), RE::PlayerCharacter::GetSingleton()); });
			K("DOMDoRemoveBlindfold", [](C& c) { TakeBlindfold(ActorArg(c, 0), RE::PlayerCharacter::GetSingleton()); });
			K("DOMDoWearCuffs", [](C& c) {
				const int type = c.Arg<std::int32_t>(1);
				ToggleCuffs(ActorArg(c, 0), type >= 0 && type <= 5 ? static_cast<Cuffs>(type) : Cuffs::Back);
			});
			K("DOMDoUnCuff", [](C& c) { Uncuff(ActorArg(c, 0)); });
			// DOM_Actor (A 5786-6074, 6537-6717): on the captive the alias holds
			const auto A = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Actor", a_fn, std::move(a_handler)); };
			const auto self = [](C& c) -> RE::Actor* {
				auto* actor = c.SelfActor();
				return Captive(actor) ? actor : nullptr;
			};
			A("EnterGagged", [self](C& c) { if (auto* a = self(c)) { EnterGagged(a, ActorArg(c, 0), FormArg(c, 1)); } });
			A("ExitGagged", [self](C& c) { if (auto* a = self(c)) { c.Return(RemoveGag(a)); } });
			A("EquipGag", [self](C& c) { if (auto* a = self(c)) { EquipGag(a, FormArg(c, 0)); } });
			A("RemoveGag", [self](C& c) { if (auto* a = self(c)) { c.Return(RemoveGag(a)); } });
			A("EnterBlindfolded", [self](C& c) { if (auto* a = self(c)) { EnterBlindfolded(a, ActorArg(c, 0), FormArg(c, 1)); } });
			A("ExitBlindfolded", [self](C& c) { if (auto* a = self(c)) { RemoveBlindfold(a, ActorArg(c, 0)); } });
			A("EquipBlindfold", [self](C& c) { if (auto* a = self(c)) { EquipBlindfold(a, FormArg(c, 0)); } });
			A("RemoveBlindfold", [self](C& c) { if (auto* a = self(c)) { RemoveBlindfold(a, ActorArg(c, 0)); } });
			A("EnterPlugged", [self](C& c) { if (auto* a = self(c)) { EquipPlug(a, c.Arg<bool>(1)); } });
			A("ExitPlugged", [self](C& c) { if (auto* a = self(c)) { RemovePlug(a, c.Arg<bool>(1), ActorArg(c, 0)); } });
			A("EnterCuffed", [self](C& c) {
				if (auto* a = self(c)) {
					const int type = c.Arg<std::int32_t>(1);
					EnterCuffed(a, type >= 0 && type <= 5 ? static_cast<Cuffs>(type) : Cuffs::Back);
				}
			});
			A("ExitCuffed", [self](C& c) { if (auto* a = self(c)) { ExitCuffed(a, ActorArg(c, 0)); } });
			A("HasCuffs", [self](C& c) { if (auto* a = self(c)) { c.Return(HasCuffsType(a, c.Arg<std::int32_t>(0))); } });
			A("IsCuffed", [self](C& c) { if (auto* a = self(c)) { c.Return(IsCuffed(a)); } });
			A("EquipCuffs", [self](C& c) { if (auto* a = self(c)) { EquipCuffs(a, FormArg(c, 0)); } });
			A("RemoveCuffs", [self](C& c) { if (auto* a = self(c)) { RemoveCuffs(a, ActorArg(c, 0)); } });
			// DOM_Actor's device flags (A 4040-4360): the getters answer from the sheet / what is worn, the setters write
			// the sheet flag DoM's setter wrote
			struct Flag
			{
				const char* prop;
				const char* faction;  // DOM_ZAZ property of the flag faction, or nullptr (no faction)
				bool (*worn)(RE::Actor*);
			};
			static constexpr Flag flags[] = {
				{ "has_cuffs_back", "DOMHasCuffsBack", nullptr }, { "has_cuffs_front", "DOMHasCuffsFront", nullptr },
				{ "has_cuffs_crossed", "DOMHasCuffsCrossed", nullptr }, { "has_cuffs_boxtied", "DOMHasCuffsBoxTied", nullptr },
				{ "has_yoke", "DOMHasArmsDeviceYoke", nullptr }, { "has_armbinder", "DOMHasArmsDeviceBinder", nullptr },
				{ "has_mouth_gag", "DOMHasMouthGag", nullptr }, { "has_blindfold", "DOMHasBlindfold", nullptr },
				{ "has_plug_anal", "DOMHasPlugAnal", nullptr }, { "has_plug_vaginal", "DOMHasPlugVaginal", nullptr },
				{ "has_arms_device", "DOMHasArmsDevice", nullptr },
				{ "has_collar", nullptr, &WornCollar }, { "has_leash", nullptr, &WornLeash }, { "has_device", nullptr, &WornDevice },
				{ "has_cuffs", nullptr, &WornWrist }, { "has_petsuit", nullptr, &WornDDPetSuit }, { "has_straitjacket", nullptr, &WornDDStraitJacket },
				{ "has_dd_suit", nullptr, &WornDDSuit }, { "has_disablekick", nullptr, &WornDDDisableKick },
				{ "has_dwarven_device", nullptr, &WornDwarvenDevice },
			};
			for (const auto& f : flags) {
				const std::string get = std::string("get:") + f.prop;
				const std::string set = std::string("set:") + f.prop;
				Shim::On("DOM_Actor", get, [f, self](C& c) {
					if (auto* a = self(c)) {
						c.Return(f.faction ? In(a, f.faction) : f.worn(a));
					}
				});
				Shim::On("DOM_Actor", set, [f, self](C& c) {
					if (auto* a = self(c); a && f.faction) {
						SetFlag(a, f.faction, c.Arg<bool>(0));
					}
				});
			}
			// A 4571 getter (restrained, cuffed, an arm device, or the cached wornRestraints of A 4792): this read the cached
			// part only, so a tied or DD-armbinder slave was "not bounded" to DoM's scripts (19.12)
			Shim::On("DOM_Actor", "get:is_bounded", [self](C& c) { if (auto* a = self(c)) { c.Return(ActorAlias::IsBounded(a)); } });
			Shim::On("DOM_Actor", "set:is_bounded", [](C&) {});  // a cached value in DoM; computed here
		}
	}

	void Define()
	{
		DefineZaz();
		DefineZad();
		DefineOrders();
	}
}
