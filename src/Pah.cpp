#include "Pah.h"

#include "CoreLib.h"
#include "Devices.h"
#include "Forms.h"
#include "MindState.h"
#include "Personality.h"
#include "Registry.h"
#include "Settings.h"
#include "Shim.h"
#include "Util.h"
#include "Vm.h"

// Diary of Mine 8.5.6f DOM_PAH.psc (P), line numbers in the comments.
namespace CoD::Pah
{
	namespace
	{
		constexpr auto kPah = "paradise_halls.esm"sv;
		constexpr auto kPahSL = "paradise_halls_SLExtension.esp"sv;
		constexpr auto kHsh = "PAH_HomeSweetHome.esp"sv;

		template <class T = RE::TESForm>
		T* FromFile(RE::FormID a_id, std::string_view a_plugin)
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			const auto* file = data ? data->LookupModByName(a_plugin) : nullptr;
			auto* form = file && file->compileIndex != 0xFF ? data->LookupForm(a_id, a_plugin) : nullptr;
			return form ? form->As<T>() : nullptr;
		}

		struct PahForms
		{
			RE::TESQuest *core{}, *npcEval{}, *config{}, *rapeScript{}, *domPahQuest{};
			RE::TESFaction *CanBeCaptured{}, *CanNotBeCaptured{}, *HasBeenPlayerSlave{}, *MoodAfraid{}, *MoodAngry{}, *MoodJustCaptured{}, *MoodNeutral{},
				*Respectful{}, *Naked{}, *Posing{}, *AASandboxAtTarget{}, *AAStandStill{}, *BECleaning{}, *BECalm{}, *BETied{}, *BEFollowing{},
				*BEFleeingAndCowering{}, *BERunningAway{}, *BEWaiting{}, *BEWaitingAtLeashPoint{}, *Cleaned{}, *Region{}, *Jobs{}, *Employers{}, *Trainers{},
				*Submission{}, *Humiliation{}, *Resignation{}, *TrainFear{}, *TrainRespect{}, *TrainAnger{}, *TrainPose{}, *TrainCombat{}, *TrainSex{},
				*TrainAnal{}, *TrainOral{}, *TrainVaginal{}, *SlaveFaction{}, *SlaverFaction{}, *PlayerSlaveFaction{}, *TrainHouse{}, *TrainWork{};
			RE::TESObjectWEAP* whip{};
		};
		PahForms p;
		bool     g_warned{ false };

		bool Present() { return p.core != nullptr; }

		void NotPorted(const char* a_what)
		{
			logger::info("pah: Paradise Halls is loaded - DOM_PAH.{} needs a PAH slave object and is not ported", a_what);
			if (!g_warned) {
				g_warned = true;
				Notify("Paradise Halls: this transfer / PAH slave action is not ported to Chains of Dominion");
			}
		}

		RE::TESFaction* Dom(const char* a_property) { return Forms::PropAs<RE::TESFaction>("DOM_PAH", a_property); }  // DOM_PAH's own properties

		RE::TESFaction* CoreFaction(const char* a_property)  // PAH.<property> (PAHCore's own faction properties)
		{
			auto* value = p.core ? Vm::Property(p.core, "PAHCore", a_property) : nullptr;
			auto* form = value ? value->Unpack<RE::TESForm*>() : nullptr;
			return form ? form->As<RE::TESFaction>() : nullptr;
		}

		RE::Actor* Player() { return RE::PlayerCharacter::GetSingleton(); }
		bool       IsPlayer(RE::Actor* a_actor) { return a_actor && a_actor->IsPlayerRef(); }

		int  Raw(RE::Actor* a, RE::TESFaction* f) { return Util::RawRank(a, f); }  // akTarget.GetFactionRank
		bool In(RE::Actor* a, RE::TESFaction* f) { return f && Util::InFaction(a, f); }
		void Set(RE::Actor* a, RE::TESFaction* f, int r) { Util::SetRawRank(a, f, r); }  // akTarget.SetFactionRank
		void Remove(RE::Actor* a, RE::TESFaction* f) { Util::RemoveFromFaction(a, f); }

		// the training stats in DOM_Core.GetTrainingFactionByIndex order (P 538): DoM's and PAH's faction of each
		struct Training
		{
			int             index;
			const char*     dom;  // DOM_PAH property
			RE::TESFaction* PahForms::*pah;
		};
		constexpr Training kTraining[] = {
			{ 0, "DOMTrainSubmission", &PahForms::Submission }, { 1, "DOMTrainFear", &PahForms::TrainFear },
			{ 2, "DOMTrainHumiliation", &PahForms::Humiliation }, { 3, "DOMTrainAnger", &PahForms::TrainAnger },
			{ 4, "DOMTrainResignation", &PahForms::Resignation }, { 5, "DOMTrainRespect", &PahForms::TrainRespect },
			{ 18, "DOMTrainVaginal", &PahForms::TrainVaginal }, { 19, "DOMTrainSex", &PahForms::TrainSex }, { 20, "DOMTrainAnal", &PahForms::TrainAnal },
			{ 21, "DOMTrainOral", &PahForms::TrainOral }, { 22, "DOMTrainPose", &PahForms::TrainPose }, { 23, "DOMTrainHouse", &PahForms::TrainHouse },
			{ 24, "DOMTrainWorking", &PahForms::TrainWork }, { 25, "DOMTrainCombat", &PahForms::TrainCombat },
		};

		const Training* TrainingAt(int a_index)
		{
			for (const auto& t : kTraining) {
				if (t.index == a_index) {
					return &t;
				}
			}
			return nullptr;
		}

		RE::TESFaction* PahTrainingFaction(int a_index)  // P 538 GetPAHTrainingFactionByIndex
		{
			if (a_index == 23) {
				return p.TrainHouse;
			}
			if (a_index == 24) {
				return p.TrainWork;
			}
			if (!Present() || (a_index > 5 && a_index < 18)) {
				return nullptr;
			}
			if (a_index >= 18 && a_index <= 21 && !p.TrainSex) {
				return nullptr;
			}
			const auto* t = TrainingAt(a_index);
			return t ? p.*(t->pah) : nullptr;
		}

		int TrainingFromFaction(RE::Actor* a_actor, RE::TESFaction* a_pah, RE::TESFaction* a_dom)  // P 960
		{
			if (!a_pah || !In(a_actor, a_pah)) {
				if (!a_dom || !In(a_actor, a_dom)) {
					return 0;
				}
				return Raw(a_actor, a_dom);
			}
			if (!In(a_actor, a_dom)) {
				return Raw(a_actor, a_pah);
			}
			const int pah = Raw(a_actor, a_pah);
			const int dom = Raw(a_actor, a_dom);
			if (dom > pah) {
				Util::SetFactionRank(a_actor, a_pah, dom);
				return dom;
			}
			if (dom < pah) {
				Util::SetFactionRank(a_actor, a_dom, pah);
			}
			return pah;
		}

		float TrainingFromFactionFloat(RE::Actor* a_actor, RE::TESFaction* a_pah, RE::TESFaction* a_dom)  // P 1007
		{
			if (!a_pah) {
				return a_dom ? Util::GetFactionRankFloat(a_actor, a_dom) : 0.0f;
			}
			if (!In(a_actor, a_pah)) {
				return a_dom && In(a_actor, a_dom) ? Util::GetFactionRankFloat(a_actor, a_dom) : 0.0f;
			}
			if (!In(a_actor, a_dom)) {
				return Util::GetFactionRankFloat(a_actor, a_pah);
			}
			const float pah = Util::GetFactionRankFloat(a_actor, a_pah);
			const float dom = Util::GetFactionRankFloat(a_actor, a_dom);
			if (dom > pah) {
				Util::SetFactionRankFloat(a_actor, a_pah, dom);
				return dom;
			}
			if (dom < pah) {
				Util::SetFactionRankFloat(a_actor, a_dom, pah);
			}
			return pah;
		}

		// P 841-958 Get<Stat>FromFaction. The SexLab statistics (DOM01.readSexlabValuesToggle -> DOMSexlab.GetSexlabValue,
		// P 898 / 911 / 926) are not ported: the faction rank is returned as with the toggle off.
		int FromFaction(RE::Actor* a_actor, int a_index)
		{
			const auto* t = TrainingAt(a_index);
			if (!t) {
				return 0;
			}
			auto* dom = Dom(t->dom);
			auto* pah = PahTrainingFaction(a_index);
			if (!Present() || !pah) {
				return Raw(a_actor, dom);
			}
			return TrainingFromFaction(a_actor, pah, dom);
		}

		void CopyRanks(RE::Actor* a_actor, bool a_toPah, std::initializer_list<int> a_indices)  // P 483-536
		{
			for (const int i : a_indices) {
				const auto* t = TrainingAt(i);
				auto*       pah = t ? p.*(t->pah) : nullptr;
				auto*       dom = t ? Dom(t->dom) : nullptr;
				if (!pah || !dom) {
					continue;
				}
				if (a_toPah) {
					Util::SetFactionRank(a_actor, pah, Raw(a_actor, dom));
				} else {
					Util::SetFactionRank(a_actor, dom, Raw(a_actor, pah));
				}
			}
		}

		// a PAHSlave alias's own property (PAHSlave.submission ...): read and written directly on its script object
		RE::BSScript::Variable* AliasProperty(RE::BGSRefAlias* a_alias, const char* a_class, const char* a_property)
		{
			auto* vm = Vm::Get();
			auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
			if (!policy || !a_alias) {
				return nullptr;
			}
			const auto handle = policy->GetHandleForObject(RE::BGSRefAlias::VMTYPEID, a_alias);
			RE::BSTSmartPointer<RE::BSScript::Object> object;
			if (!handle || !vm->FindBoundObject(handle, a_class, object) || !object) {
				return nullptr;
			}
			return object->GetProperty(a_property);
		}

		float AliasFloat(RE::BGSRefAlias* a_alias, const char* a_property)
		{
			auto* v = AliasProperty(a_alias, "PAHSlave", a_property);
			return v && v->IsFloat() ? v->GetFloat() : 0.0f;
		}

		const char* PahStatName(int a_index)  // P 611 GetPAHTrainingByIndex: the PAHSlave property of a stat
		{
			switch (a_index) {
			case 0:
				return "submission";
			case 1:
				return "fear_training";
			case 2:
				return "humiliation";
			case 3:
				return "anger_training";
			case 4:
				return "resignation";
			case 5:
				return "respect_training";
			case 18:
				return "vaginal_training";
			case 19:
				return "sex_training";
			case 20:
				return "anal_training";
			case 21:
				return "oral_training";
			case 22:
				return "pose_training";
			case 25:
				return "combat_training";
			default:
				return nullptr;
			}
		}

		// P 1800-1990 TrainX(PAHSlave, amount): the PAH stat grows by the facet; past 100 the love / loyalty faction does
		void TrainPah(RE::BGSRefAlias* a_alias, const char* a_stat, const char* a_facet, const char* a_love, const char* a_loveFacet, float a_base)
		{
			auto* actor = a_alias ? a_alias->GetActorReference() : nullptr;
			auto* stat = AliasProperty(a_alias, "PAHSlave", a_stat);
			if (!actor || !stat || !stat->IsFloat()) {
				return;
			}
			float value = stat->GetFloat();
			if (value < 100.0f) {
				const float multiplier = 0.1f + 0.9f * (1.0f - value / 100.0f);
				stat->SetFloat(value + multiplier * Personality::GetFacetValueByName(actor, a_facet) * a_base);
				return;
			}
			if (!a_love) {
				return;  // P 1920-1990: the sex, pose and combat stats stop at 100
			}
			auto* love = Forms::Get<RE::TESFaction>(a_love);
			float rank = static_cast<float>(Raw(actor, love));
			const float multiplier = 10.0f / (rank * 9.0f + 100.0f);
			const float mod = multiplier * Personality::GetFacetValueByName(actor, a_loveFacet) * a_base * static_cast<float>(Settings::Num("LoveTrainingSpeed")) *
			                  Mind::Mind::player_GetDeceiverModifier();
			rank += mod < 1.0f ? 1.0f : mod;
			Set(actor, love, static_cast<int>(rank));
		}

		bool IsToBeSummoned(RE::BGSRefAlias* a_alias, bool a_onlyFighters)  // P 1197
		{
			auto* actor = a_alias ? a_alias->GetActorReference() : nullptr;
			if (!actor || In(actor, p.BETied)) {
				return false;
			}
			const bool posingToo = Settings::Bool("SummonPosingToggle");
			if (a_onlyFighters) {
				auto* respectful = AliasProperty(a_alias, "PAHSlave", "should_be_respectful");
				if (!respectful || !respectful->GetBool()) {
					return false;
				}
			}
			return posingToo || !In(actor, p.Posing);
		}

		// P 1140-1195: every PAH slave PAH holds, by PAHCore.GetSlaveCount / GetSlaveByIndex (by name, answered later);
		// the ones a_pick chooses are moved to a_target
		void ForEachPahSlave(RE::Actor* a_target, std::function<bool(RE::BGSRefAlias*)> a_pick, const char* a_why)
		{
			if (!Present() || !a_target) {
				return;
			}
			const auto target = a_target->GetHandle();
			const std::string why(a_why);
			Vm::CallMethod(p.core, "PAHCore", "GetSlaveCount", Vm::OnResult([target, a_pick, why](RE::BSScript::Variable a_count) {
				const int n = a_count.IsInt() ? a_count.GetSInt() : 0;
				for (std::int32_t i = 0; i < n; ++i) {
					Vm::CallMethod(p.core, "PAHCore", "GetSlaveByIndex", Vm::OnResult([target, a_pick, why](RE::BSScript::Variable a_slave) {
						auto* alias = a_slave.Unpack<RE::BGSRefAlias*>();
						if (!alias) {
							return;
						}
						const auto slave = alias->GetActorReference() ? alias->GetActorReference()->GetHandle() : RE::ActorHandle{};
						SKSE::GetTaskInterface()->AddTask([alias, slave, target, a_pick, why] {
							auto actor = slave.get();
							auto to = target.get();
							if (actor && to && a_pick(alias)) {
								actor->MoveTo(to.get());
								logger::info("pah: {} {} {:08X}", why, actor->GetDisplayFullName(), actor->GetFormID());
							}
						});
					}),
						i);
				}
			}));
		}

		// JsonUtil (PapyrusUtil) by name: the file cache stays PapyrusUtil's
		void JsonSetInt(const std::string& a_file, const char* a_key, std::int32_t a_value)
		{
			Vm::CallStatic("JsonUtil", "SetIntValue", Vm::Callback{}, RE::BSFixedString(a_file), RE::BSFixedString(a_key), a_value);
		}
		void JsonSetFloat(const std::string& a_file, const char* a_key, float a_value)
		{
			Vm::CallStatic("JsonUtil", "SetFloatValue", Vm::Callback{}, RE::BSFixedString(a_file), RE::BSFixedString(a_key), a_value);
		}

		// read a JSON value and store it into a PAH script property when it arrives
		void JsonToProperty(const std::string& a_file, const char* a_key, bool a_float, double a_default, RE::TESQuest* a_quest, const char* a_class,
			const char* a_property)
		{
			if (!a_quest) {
				return;
			}
			const auto store = [a_quest, a_class, a_property](RE::BSScript::Variable a_v) {
				auto* prop = Vm::Property(a_quest, a_class, a_property);
				if (!prop) {
					return;
				}
				if (prop->IsFloat()) {
					prop->SetFloat(a_v.IsFloat() ? a_v.GetFloat() : static_cast<float>(a_v.IsInt() ? a_v.GetSInt() : 0));
				} else if (prop->IsBool()) {
					prop->SetBool(a_v.IsInt() ? a_v.GetSInt() != 0 : (a_v.IsFloat() && a_v.GetFloat() != 0.0f));
				} else if (prop->IsInt()) {
					prop->SetSInt(a_v.IsInt() ? a_v.GetSInt() : static_cast<std::int32_t>(a_v.IsFloat() ? a_v.GetFloat() : 0.0f));
				}
			};
			if (a_float) {
				Vm::CallStatic("JsonUtil", "GetFloatValue", Vm::OnResult(store), RE::BSFixedString(a_file), RE::BSFixedString(a_key), static_cast<float>(a_default));
			} else {
				Vm::CallStatic("JsonUtil", "GetIntValue", Vm::OnResult(store), RE::BSFixedString(a_file), RE::BSFixedString(a_key), static_cast<std::int32_t>(a_default));
			}
		}

		float PropFloat(RE::TESQuest* a_quest, const char* a_class, const char* a_property)
		{
			auto* v = a_quest ? Vm::Property(a_quest, a_class, a_property) : nullptr;
			if (!v) {
				return 0.0f;
			}
			return v->IsFloat() ? v->GetFloat() : v->IsBool() ? (v->GetBool() ? 1.0f : 0.0f) : v->IsInt() ? static_cast<float>(v->GetSInt()) : 0.0f;
		}

		void SetMoodFaction(RE::Actor* a_actor, std::string_view a_mood)  // P 1584
		{
			if (!Present() || !a_actor || IsPlayer(a_actor)) {
				return;
			}
			if (a_mood == "just_captured") {
				Set(a_actor, p.MoodJustCaptured, 1);
			} else if (a_mood == "angry" || a_mood == "defiant" || a_mood == "jealous") {
				Set(a_actor, p.MoodAngry, 1);
			} else if (a_mood == "afraid" || a_mood == "terrified" || a_mood == "scared" || a_mood == "broken" || a_mood == "inshock") {
				Set(a_actor, p.MoodAfraid, 1);
			} else {
				Set(a_actor, p.MoodNeutral, 1);
			}
			if (auto* player = Player()) {  // akTarget.setRelationshipRank(PlayerRef, 3 / 4)
				const bool loyal = a_mood == "loyal";
				if (loyal || a_mood == "inlove" || a_mood == "depressed" || a_mood == "insecure" || a_mood == "jealous") {
					Vm::CallNative(a_actor, "SetRelationshipRank", Vm::Callback{}, static_cast<RE::Actor*>(player), static_cast<std::int32_t>(loyal ? 3 : 4));
				}
			}
		}

		std::string BehaviourMessage(RE::Actor* a_actor)  // P 1038
		{
			if (Raw(a_actor, p.BETied) > 1) {
				return "is restrained";
			}
			const std::pair<RE::TESFaction*, const char*> table[] = { { p.BETied, "is tied" }, { p.BEFollowing, "is following you" }, { p.Posing, "is posing" },
				{ p.BEWaiting, "is waiting" }, { p.BEWaitingAtLeashPoint, "is waiting" }, { p.BECleaning, "is cleaning" }, { p.BERunningAway, "is running away" },
				{ p.BEFleeingAndCowering, "is trying to flee" }, { p.AAStandStill, "is doing nothing" }, { p.AASandboxAtTarget, "is busying around" } };
			for (const auto& [faction, text] : table) {
				if (In(a_actor, faction)) {
					return text;
				}
			}
			return {};
		}

		std::string MoodMessage(RE::Actor* a_actor, bool a_short)  // P 1236 GetMoodMessage / P 1252 GetMood
		{
			if (!Present()) {
				return {};
			}
			if (In(a_actor, p.MoodJustCaptured)) {
				return a_short ? "being captured" : " was just captured";
			}
			if (a_short) {
				if (In(a_actor, p.MoodAngry)) {
					return "angry";
				}
				if (In(a_actor, p.MoodAfraid)) {
					return "afraid";
				}
				return In(a_actor, p.MoodNeutral) ? " neutral" : "";
			}
			if (In(a_actor, p.MoodNeutral)) {
				return " is ok";
			}
			if (In(a_actor, p.MoodAngry)) {
				return " is angry";
			}
			return In(a_actor, p.MoodAfraid) ? " is afraid" : "";
		}

		std::string FeelingsMessage(RE::Actor* a)  // P 1063
		{
			std::string msg = "I am a PAH slave, my mood is " + MoodMessage(a, false) + "\n";
			const auto f = [](const char* n) { return Forms::Get<RE::TESFaction>(n); };
			msg += Util::FeelingsLine2(a, "Submission     = ", p.Submission, "Desire         = ", Dom("DOMLoveDesire"), true);
			msg += Util::FeelingsLine2(a, "Fear           = ", p.TrainFear, "Worship        = ", Dom("DOMLoyalWorship"), false);
			msg += Util::FeelingsLine2(a, "Humiliation    = ", p.Humiliation, "Fascination    = ", Dom("DOMLoveFascination"), false);
			msg += Util::FeelingsLine2(a, "Anger training = ", p.TrainAnger, "Absolution     = ", Dom("DOMLoyalAbsolution"), false);
			msg += Util::FeelingsLine2(a, "Resignation    = ", p.Resignation, "Devotion       = ", Dom("DOMLoyalDevotion"), false);
			msg += Util::FeelingsLine2(a, "Respect        = ", p.TrainRespect, "Admiration     = ", Dom("DOMLoveAdmiration"), false);
			msg += Util::FeelingsLine(a, "Pose training    = ", p.TrainPose);
			msg += Util::FeelingsLine(a, "Oral training    = ", p.TrainOral);
			msg += Util::FeelingsLine(a, "Vaginal training = ", p.TrainVaginal);
			msg += Util::FeelingsLine(a, "Anal training    = ", p.TrainAnal);
			msg += Util::FeelingsLine(a, "Combat training  = ", p.TrainCombat);
			msg += Util::FeelingsLine(a, "House keeping    = ", p.TrainHouse ? p.TrainHouse : Dom("DOMTrainHouse"));
			msg += Util::FeelingsLine(a, "Working          = ", p.TrainWork ? p.TrainWork : Dom("DOMTrainWorking"));
			// DOM_Core.GetTraumaInDaysFromFactions / GetEnslavedInDaysFromFactions: the date factions (DOM_Util.GetFactionRankDate)
			msg += Util::FeelingsLineInt("Trauma           = ",
				static_cast<int>(Util::GetFactionRankDate(a, f("DOMTraumaInDays"), f("DOMTraumaInMonths"), f("DOMTraumaInYears"))));
			msg += Util::FeelingsLineInt("Enslaved (days)  = ",
				static_cast<int>(Util::GetFactionRankDate(a, f("DOMEnslavedInDays"), f("DOMEnslavedInMonths"), f("DOMEnslavedInYears"))));
			for (const auto& [line, prop] : { std::pair{ "Enforcer skill   = ", "DOMSkillEnforcer" }, std::pair{ "Persuader skill  = ", "DOMSkillPersuader" },
					 std::pair{ "Depraver skill   = ", "DOMSkillDepraver" }, std::pair{ "Predator skill   = ", "DOMSkillPredator" },
					 std::pair{ "Slaver skill     = ", "DOMSkillSlaver" }, std::pair{ "Deceiver skill   = ", "DOMSkillDeceiver" } }) {
				msg += Util::FeelingsLine(a, line, Dom(prop));
			}
			return msg;
		}

		void CheckTrainingFactions(RE::Actor* a_actor)  // P 660
		{
			if (!Present() || !a_actor || IsPlayer(a_actor)) {
				return;
			}
			// Deviation: DoM also compared the PAH slave alias's own stats (PAH.GetSlave(akTarget), a Papyrus call that a
			// native cannot wait for); here the DoM mind's stats and the two factions are compared
			auto* mind = Mind::Find(a_actor);
			for (const auto& t : kTraining) {
				auto* pah = PahTrainingFaction(t.index);
				auto* dom = Dom(t.dom);
				if (!pah || !dom) {
					continue;
				}
				const int valDom = mind && t.index < static_cast<int>(mind->TRAINING_Stats.size()) ? static_cast<int>(mind->TRAINING_Stats[static_cast<std::size_t>(t.index)]) : 0;
				const int rankDom = Util::GetFactionRank(a_actor, dom);
				const int rankPah = Util::GetFactionRank(a_actor, pah);
				if (rankDom < valDom && rankPah < valDom) {
					Util::SetFactionRank(a_actor, dom, valDom);
					Util::SetFactionRank(a_actor, pah, valDom);
				} else if (rankDom < rankPah) {
					Util::SetFactionRank(a_actor, dom, rankPah);
				} else if (rankDom > rankPah) {
					Util::SetFactionRank(a_actor, pah, rankDom);
				} else if (rankDom == 0) {
					Util::SetFactionRank(a_actor, dom, 0);
					Util::SetFactionRank(a_actor, pah, 0);
				}
			}
		}

		void ApplyGlobal()  // P 201 / 258 DOM_HasPAH.SetValue, P 267 DOMPAHQuest.SetStage(10)
		{
			if (auto* global = Forms::Get<RE::TESGlobal>("DOM_HasPAH")) {
				global->value = Present() ? 1.0f : 0.0f;
			}
			if (Present() && p.domPahQuest) {
				Vm::CallNative(p.domPahQuest, "SetStage", Vm::Callback{}, static_cast<std::int32_t>(10));
			}
		}
	}

	bool Has() { return Present(); }
	bool IsPlayerSlave(RE::Actor* a) { return p.PlayerSlaveFaction && In(a, p.PlayerSlaveFaction); }
	bool IsWeaponWhip(RE::TESForm* a) { return p.whip && a == p.whip; }
	int  TrainingRank(RE::Actor* a_actor, int a_index) { return FromFaction(a_actor, a_index); }

	void ClearCanBeCaptured(RE::Actor* a_actor)  // P 1103
	{
		if (p.CanBeCaptured && a_actor && !IsPlayer(a_actor)) {
			Remove(a_actor, p.CanBeCaptured);
		}
	}

	void ClearCanNotBeCaptured(RE::Actor* a_actor)  // P 1110
	{
		if (p.CanNotBeCaptured && a_actor && !IsPlayer(a_actor)) {
			Remove(a_actor, p.CanNotBeCaptured);
		}
	}

	void SetCanNotBeCaptured(RE::Actor* a_actor)  // P 1118
	{
		if (p.CanNotBeCaptured && a_actor && !IsPlayer(a_actor)) {
			Set(a_actor, p.CanNotBeCaptured, 1);
		}
	}

	void SetHasBeenPlayerSlave(RE::Actor* a_actor, int a_rank)  // P 458
	{
		if (p.HasBeenPlayerSlave && a_actor && !IsPlayer(a_actor)) {
			Set(a_actor, p.HasBeenPlayerSlave, a_rank);
		}
	}

	void ReleaseSlave(RE::Actor* a_actor)  // P 1393
	{
		// DoM bug, fixed: DoM called PAH.GetSlave without testing PAH (P 1394), a Papyrus error without Paradise Halls
		if (!Present() || !a_actor) {
			return;
		}
		// Deviation: DoM asked PAH.GetSlave first and took her off the cart only when PAH had her (P 1394-1397); the slave
		// alias comes back through a callback here, so the cart is asked first - RemoveActorFromTransport does nothing to
		// an actor that is not on it. Then PAH.GetSlave(akTarget).ReleaseSlave(), by name.
		CoreLib::ReleaseFromCart(a_actor);  // P 1397 DOM01.ReleaseFromCart(akTarget) ; Just in case
		const auto name = std::string(a_actor->GetDisplayFullName());
		Vm::CallMethod(p.core, "PAHCore", "GetSlave", Vm::OnResult([name](RE::BSScript::Variable a_slave) {
			if (auto object = a_slave.IsObject() ? a_slave.GetObject() : nullptr) {
				Vm::Callback none;
				Vm::Get()->DispatchMethodCall(object, "ReleaseSlave", RE::MakeFunctionArguments(), none);
				logger::info("pah: {} released by Paradise Halls", name);
			}
		}),
			a_actor);
	}

	void Install()
	{
		p = {};
		g_warned = false;
		p.core = FromFile<RE::TESQuest>(0x01FAEF, kPah);
		if (Present()) {  // P 142-208
			p.rapeScript = FromFile<RE::TESQuest>(0x0261BB, kPah);
			p.npcEval = FromFile<RE::TESQuest>(0x03B208, kPah);
			p.config = FromFile<RE::TESQuest>(0x009157, kPahSL);
			const auto f = [](RE::FormID a_id, std::string_view a_plugin = kPah) { return FromFile<RE::TESFaction>(a_id, a_plugin); };
			p.CanBeCaptured = f(0x0325C8);
			p.CanNotBeCaptured = f(0x00F606);
			p.HasBeenPlayerSlave = f(0x0052B8);
			p.MoodAfraid = f(0x0565AB);
			p.MoodAngry = f(0x050F2F);
			p.MoodJustCaptured = f(0x05E2B1);
			p.MoodNeutral = f(0x00E576);
			p.Respectful = f(0x0580B4);
			p.Naked = f(0x0189B0);
			p.Posing = f(0x00F607);
			p.AASandboxAtTarget = f(0x007305);
			p.AAStandStill = f(0x060317);
			p.BECleaning = f(0x00F0A0);
			p.BECalm = f(0x01F159, kPahSL);
			p.BETied = f(0x01EBF6, kPahSL);
			p.BEFollowing = f(0x007309);
			p.BEFleeingAndCowering = f(0x004D4F);
			p.BERunningAway = f(0x00683E);
			p.BEWaiting = f(0x00730A);
			p.BEWaitingAtLeashPoint = f(0x007304);
			p.Cleaned = f(0x0047DC);
			p.Region = f(0x00F603);
			p.Jobs = f(0x00F604);
			p.Employers = f(0x00F605);
			p.Trainers = f(0x012241);
			p.Humiliation = f(0x0A410D);
			p.Resignation = f(0x0A410E);
			p.TrainFear = f(0x01BB4E);
			p.TrainSex = f(0x004067, kPahSL);
			p.TrainAnal = f(0x004064, kPahSL);
			p.TrainOral = f(0x004065, kPahSL);
			p.TrainVaginal = f(0x004066, kPahSL);
			p.SlaveFaction = f(0x00581B);
			p.SlaverFaction = f(0x005D7E);
			p.domPahQuest = FromFile<RE::TESQuest>(0x000808, "DOMPAH.esp");
		}
		p.TrainHouse = FromFile<RE::TESFaction>(0x106E5F, kHsh);  // P 276-286
		p.TrainWork = FromFile<RE::TESFaction>(0x10EFD2, kHsh);
		logger::info("pah: Paradise Halls {}{}", Present() ? "found - slave transfer is not ported" : "not found", p.TrainHouse ? ", Home Sweet Home training found" : "");
	}

	void OnGame()
	{
		if (Present()) {
			// PAHCore's own properties (P 145, 174-188): the quest script is bound once the game runs
			p.Submission = CoreFaction("PAHSubmission");
			p.TrainRespect = CoreFaction("PAHTrainRespect");
			p.TrainAnger = CoreFaction("PAHTrainAnger");
			p.TrainPose = CoreFaction("PAHTrainPose");
			p.TrainCombat = CoreFaction("PAHTrainCombat");
			p.PlayerSlaveFaction = CoreFaction("PAHPlayerSlaveFaction");
			auto* whip = Vm::Property(p.core, "PAHCore", "PAHWhip");
			auto* form = whip ? whip->Unpack<RE::TESForm*>() : nullptr;
			p.whip = form ? form->As<RE::TESObjectWEAP>() : nullptr;
			if (!p.Submission) {
				logger::warn("pah: PAHCore.PAHSubmission could not be read - PAH training is not merged");  // P 196 "WRONG INITIALIZATION"
			}
		}
		ApplyGlobal();
	}

	void Define()
	{
		using C = Shim::Call;
		const auto P = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_PAH", a_fn, std::move(a_handler)); };
		const auto A = [](C& c, std::size_t i) { return c.Arg<RE::Actor*>(i); };

		P("Initialize", [](C&) { logger::info("pah: DOM_PAH.Initialize - done natively (Paradise Halls {})", Present()); });
		P("LogInfo", [](C& c) { logger::info("DOM_PAH: {}", c.Arg<std::string>(0)); });
		P("LogTrace", [](C& c) {
			if (Settings::Bool("VerboseMode")) {
				logger::info("DOM_PAH: {}", c.Arg<std::string>(0));
			}
		});
		P("HudNotification", [](C& c) {  // P 2989
			Notify(c.Arg<std::string>(0));
			if (Settings::Bool("VerboseMode")) {
				logger::info("DOM_PAH: {}", c.Arg<std::string>(0));
			}
		});
		P("EnsurePAHStarted", [](C&) {});  // P 290: DoM waited up to 100 s for PAH; a native cannot wait and nothing here needs PAH running
		P("hasPAH", [](C& c) { c.Return(Present()); });
		P("IsWeaponWhip", [](C& c) { c.Return(IsWeaponWhip(c.Arg<RE::TESForm*>(0))); });
		P("IsWeaponPunishment", [](C& c) { c.Return(Devices::IsWeaponPunishment(c.Arg<RE::TESForm*>(0))); });
		P("isPAHPlayerSlave", [A](C& c) { c.Return(IsPlayerSlave(A(c, 0))); });
		P("isPAHSlave", [A](C& c) { c.Return(p.SlaveFaction && (In(A(c, 0), p.SlaveFaction) || IsPlayerSlave(A(c, 0)))); });  // P 336
		P("isPAHSlaver", [A](C& c) { c.Return(p.SlaverFaction && In(A(c, 0), p.SlaverFaction)); });
		P("isTied", [A](C& c) { c.Return(p.BETied && In(A(c, 0), p.BETied)); });
		P("GetSlaveCount", [](C& c) {
			if (Present()) {
				NotPorted("GetSlaveCount");
			}
			c.Return(static_cast<std::int32_t>(0));
		});
		P("GetActorData", [](C& c) {  // P 373: PAH's origin data; without PAH four zeros
			if (Present()) {
				NotPorted("GetActorData");
			}
			c.Return(std::vector<std::int32_t>(4, 0));
		});
		P("SetActorData", [A](C& c) {  // P 381: NpcEval.StoreNpcFactionInfo, by name
			if (p.npcEval) {
				Vm::CallMethod(p.npcEval, "PahNpcEval", "StoreNpcFactionInfo", Vm::Callback{}, A(c, 0), c.Arg<std::vector<std::int32_t>>(1));
			}
		});
		P("WasAlreadyCleaned", [A](C& c) { c.Return(Present() && In(A(c, 0), p.Cleaned)); });
		P("ResetAlreadyCleaned", [A](C& c) { if (Present()) { Remove(A(c, 0), p.Cleaned); } });
		P("wornDwarvenDevice", [A](C& c) { c.Return(Devices::WornDwarvenDevice(A(c, 0))); });
		P("wornRestraint", [A](C& c) { c.Return(Devices::WornPahRestraint(A(c, 0))); });
		P("wornLeash", [A](C& c) { c.Return(Devices::WornPahLeash(A(c, 0))); });
		P("HasCountAsNaked", [A](C& c) { c.Return(Devices::WornCountsAsNaked(A(c, 0))); });
		P("hasKeywordRestraint", [](C& c) { c.Return(Devices::IsPahRestraint(c.Arg<RE::TESForm*>(0))); });
		P("SetHasBeenPlayerSlaveFaction", [A](C& c) { SetHasBeenPlayerSlave(A(c, 0), c.Arg<std::int32_t>(1)); });  // P 458
		P("CleanFactions", [A](C& c) {  // P 465
			auto* actor = A(c, 0);
			if (Present() && actor && !IsPlayer(actor)) {
				for (auto* f : { p.PlayerSlaveFaction, p.HasBeenPlayerSlave, p.SlaveFaction, p.SlaverFaction }) {
					Remove(actor, f);
				}
			}
		});
		P("SetTrainingFactionsToPAH", [A](C& c) {  // P 475
			auto* actor = A(c, 0);
			if (Present() && actor && !IsPlayer(actor)) {
				if (p.Submission) {
					CopyRanks(actor, true, { 0, 1, 2, 3, 4, 5, 25, 22, 23, 24 });
				}
				if (p.TrainSex) {
					CopyRanks(actor, true, { 19, 20, 21, 18 });
				}
			}
		});
		P("SetMainTrainingFactionsToPAH", [A](C& c) {  // P 483
			if (p.Submission) {
				CopyRanks(A(c, 0), true, { 0, 1, 2, 3, 4, 5, 25, 22, 23, 24 });
			}
		});
		P("SetSexTrainingFactionsToPAH", [A](C& c) {  // P 505
			if (p.TrainSex) {
				CopyRanks(A(c, 0), true, { 19, 20, 21, 18 });
			}
		});
		P("SetTrainingFactionsToDOM", [A](C& c) {  // P 515
			auto* actor = A(c, 0);
			if (Present() && actor && !IsPlayer(actor)) {
				CopyRanks(actor, false, { 0, 1, 2, 3, 4, 5, 25, 22 });
				if (p.TrainSex) {
					CopyRanks(actor, false, { 19, 20, 21, 18 });
				}
				CopyRanks(actor, false, { 23, 24 });
			}
		});
		P("GetPAHTrainingFactionByIndex", [](C& c) { c.Return(PahTrainingFaction(c.Arg<std::int32_t>(0))); });
		P("GetDOMTrainingByIndex", [](C& c) {  // P 596: the DoM mind's TRAINING_Stats
			auto* alias = c.Arg<RE::BGSRefAlias*>(0);
			auto* mind = alias ? Mind::Find(alias->GetActorReference()) : nullptr;
			const int i = c.Arg<std::int32_t>(1);
			c.Return(mind && i >= 0 && i < static_cast<int>(mind->TRAINING_Stats.size()) ? mind->TRAINING_Stats[static_cast<std::size_t>(i)] : 0.0f);
		});
		P("GetPAHTrainingByIndex", [](C& c) {  // P 611: the PAH slave alias's own stats
			const char* stat = Present() ? PahStatName(c.Arg<std::int32_t>(1)) : nullptr;
			c.Return(stat ? AliasFloat(c.Arg<RE::BGSRefAlias*>(0), stat) : 0.0f);
		});
		P("CheckTrainingFactions", [A](C& c) { CheckTrainingFactions(A(c, 0)); });
		// has<Stat>Training (P 711-839): DoM's faction, else PAH's
		struct Has
		{
			const char* fn;
			int         index;
		};
		static constexpr Has has[] = { { "hasSubmissionTraining", 0 }, { "hasFearTraining", 1 }, { "hasHumiliationTraining", 2 }, { "hasAngerTraining", 3 },
			{ "hasResignationTraining", 4 }, { "hasRespectTraining", 5 }, { "hasPoseTraining", 22 }, { "hasOralTraining", 21 },
			{ "hasVaginalTraining", 18 }, { "hasAnalTraining", 20 }, { "hasCombatTraining", 25 }, { "hasHouseTraining", 23 }, { "hasWorkTraining", 24 } };
		for (const auto& h : has) {
			Shim::On("DOM_PAH", h.fn, [h](C& c) {
				auto* actor = c.Arg<RE::Actor*>(0);
				const auto* t = TrainingAt(h.index);
				if (t && In(actor, Dom(t->dom))) {
					c.Return(true);
					return;
				}
				auto* pah = t ? p.*(t->pah) : nullptr;
				c.Return((Present() || h.index >= 23) && pah && In(actor, pah));
			});
		}
		// Get<Stat>FromFaction (P 841-958)
		struct Get
		{
			const char* fn;
			int         index;
			bool        isFloat;
		};
		static constexpr Get get[] = { { "GetSubmissionFromFaction", 0, false }, { "GetFearFromFaction", 1, false }, { "GetHumiliationFromFaction", 2, false },
			{ "GetAngerFromFaction", 3, false }, { "GetResignationFromFaction", 4, false }, { "GetRespectFromFaction", 5, false },
			{ "GetSexFromFaction", 19, false }, { "GetAnalFromFaction", 20, false }, { "GetOralFromFaction", 21, false }, { "GetVaginalFromFaction", 18, false },
			{ "GetPoseFromFaction", 22, false }, { "GetHouseFromFaction", 23, true }, { "GetWorkFromFaction", 24, true }, { "GetCombatFromFaction", 25, true } };
		for (const auto& g : get) {
			Shim::On("DOM_PAH", g.fn, [g](C& c) {
				auto* actor = c.Arg<RE::Actor*>(0);
				if (!g.isFloat) {
					c.Return(static_cast<std::int32_t>(FromFaction(actor, g.index)));
					return;
				}
				const auto* t = TrainingAt(g.index);
				auto*       dom = t ? Dom(t->dom) : nullptr;
				auto*       pah = PahTrainingFaction(g.index);
				// P 939 / 946 test only the HSH faction, P 953 PAH itself
				const bool merge = g.index == 25 ? Present() && pah : pah != nullptr;
				c.Return(merge ? TrainingFromFactionFloat(actor, pah, dom) : Util::GetFactionRankFloat(actor, dom));
			});
		}
		P("GetTrainingFromFaction", [A](C& c) { c.Return(static_cast<std::int32_t>(TrainingFromFaction(A(c, 0), c.Arg<RE::TESFaction*>(1), c.Arg<RE::TESFaction*>(2)))); });
		P("GetTrainingFromFactionFloat", [A](C& c) { c.Return(TrainingFromFactionFloat(A(c, 0), c.Arg<RE::TESFaction*>(1), c.Arg<RE::TESFaction*>(2))); });
		P("GetBehaviourMessage", [A](C& c) { c.Return(BehaviourMessage(A(c, 0))); });
		P("GetFeelingsMessage", [A](C& c) { c.Return(FeelingsMessage(A(c, 0))); });
		P("GetMoodMessage", [A](C& c) { c.Return(MoodMessage(A(c, 0), false)); });
		P("GetMood", [A](C& c) { c.Return(MoodMessage(A(c, 0), true)); });
		P("SetMoodFaction", [A](C& c) { SetMoodFaction(A(c, 0), c.Arg<std::string>(1)); });
		P("ClearCanBeCaptured", [A](C& c) { ClearCanBeCaptured(A(c, 0)); });
		P("ClearCanNotBeCaptured", [A](C& c) { ClearCanNotBeCaptured(A(c, 0)); });
		P("SetCanNotBeCaptured", [A](C& c) { SetCanNotBeCaptured(A(c, 0)); });
		P("ClearFactions", [A](C& c) {  // P 1402
			auto* actor = A(c, 0);
			if (!Present() || !actor) {
				return;
			}
			for (auto* f : { p.PlayerSlaveFaction, p.Posing, p.BECleaning, p.CanBeCaptured, p.BETied, p.BECalm, p.BEFollowing, p.BEWaiting, p.BEFleeingAndCowering,
					 p.BERunningAway, p.BEWaitingAtLeashPoint, p.AAStandStill, p.AASandboxAtTarget }) {
				Remove(actor, f);
			}
		});
		P("ClearTrainingFactions", [A](C& c) {  // P 1423
			auto* actor = A(c, 0);
			if (!actor) {
				return;
			}
			const bool slave = c.Arg<bool>(1);
			if (slave && p.SlaveFaction) {
				Set(actor, p.SlaveFaction, 1);
			} else if (!slave && p.SlaverFaction) {
				Set(actor, p.SlaverFaction, 1);
			}
			if (!Present()) {
				return;
			}
			for (auto* f : { p.Submission, p.TrainFear, p.Humiliation, p.TrainAnger, p.Resignation, p.TrainRespect, p.TrainCombat, p.TrainPose, p.TrainHouse,
					 p.TrainWork, p.TrainSex, p.TrainAnal, p.TrainOral, p.TrainVaginal, p.MoodNeutral, p.MoodAfraid, p.MoodAngry, p.MoodJustCaptured, p.Respectful,
					 p.Employers, p.Jobs, p.Region, p.Trainers }) {
				Remove(actor, f);
			}
		});
		P("WriteSaveFaction", [](C& c) {  // P 1268: JsonUtil.FormListAdd(file, "FactionsToSaveWhenCloning", faction, false)
			if (!Present()) {
				return;
			}
			const RE::BSFixedString file(c.Arg<std::string>(0));
			for (auto* f : { p.Region, p.Jobs, p.Employers, p.Trainers, p.HasBeenPlayerSlave, p.Submission, p.TrainFear, p.Humiliation, p.TrainAnger, p.Resignation,
					 p.TrainRespect, p.TrainCombat, p.TrainPose, p.TrainSex, p.TrainAnal, p.TrainOral, p.TrainVaginal, p.TrainHouse, p.TrainWork }) {
				if (f) {
					Vm::CallStatic("JsonUtil", "FormListAdd", Vm::Callback{}, file, RE::BSFixedString("FactionsToSaveWhenCloning"), static_cast<RE::TESForm*>(f), false);
				}
			}
		});
		P("WriteConfig", [](C& c) {  // P 1301
			if (!Present()) {
				return;
			}
			const auto file = c.Arg<std::string>(0);
			JsonSetInt(file, "allwaysaggressive", static_cast<std::int32_t>(PropFloat(p.core, "PAHCore", "bAlwaysAggressive")));
			if (!p.config) {
				return;
			}
			JsonSetFloat(file, "PostDelay", PropFloat(p.config, "PAH_MCM", "postRapeDelay"));
			JsonSetInt(file, "renametoggle", static_cast<std::int32_t>(PropFloat(p.config, "PAH_MCM", "renameToggle")));
			JsonSetInt(file, "leashtoggle", static_cast<std::int32_t>(PropFloat(p.config, "PAH_MCM", "leashToggle")));
			JsonSetInt(file, "outfittoggle", static_cast<std::int32_t>(PropFloat(p.config, "PAH_MCM", "NakedOutfitDisabled")));
		});
		P("ReadConfig", [](C& c) {  // P 1317
			if (!Present()) {
				return;
			}
			const auto file = c.Arg<std::string>(0);
			JsonToProperty(file, "allwaysaggressive", false, 0, p.core, "PAHCore", "bAlwaysAggressive");
			JsonToProperty(file, "PostDelay", true, 15.0, p.config, "PAH_MCM", "postRapeDelay");
			JsonToProperty(file, "renametoggle", false, 1, p.config, "PAH_MCM", "renameToggle");
			JsonToProperty(file, "leashtoggle", false, 1, p.config, "PAH_MCM", "leashToggle");
			JsonToProperty(file, "outfittoggle", false, 0, p.config, "PAH_MCM", "NakedOutfitDisabled");
		});
		P("SummonSlaves", [A](C& c) {  // P 1140
			const bool onlyFighters = c.Arg<bool>(1);
			ForEachPahSlave(A(c, 0), [onlyFighters](RE::BGSRefAlias* a) { return IsToBeSummoned(a, onlyFighters); }, "summoned PAH slave");
		});
		P("SummonRunnerSlaves", [A](C& c) {  // P 1159
			ForEachPahSlave(A(c, 0), [](RE::BGSRefAlias* a) {
				auto* behaviour = AliasProperty(a, "PAHSlave", "behaviour");
				const std::string b = behaviour && behaviour->IsString() ? std::string(behaviour->GetString()) : std::string{};
				return b == "running_away" || b == "flee_and_cower";
			},
				"summoned runaway PAH slave");
		});
		P("SummonFollowerSlaves", [A](C& c) {  // P 1178
			ForEachPahSlave(A(c, 0), [](RE::BGSRefAlias* a) {
				auto* behaviour = AliasProperty(a, "PAHSlave", "behaviour");
				return behaviour && behaviour->IsString() && std::string_view(behaviour->GetString()) == "follow_player"sv;
			},
				"summoned following PAH slave");
		});
		P("IsToBeSummoned", [](C& c) { c.Return(Present() && IsToBeSummoned(c.Arg<RE::BGSRefAlias*>(0), c.Arg<bool>(1))); });
		P("ReleaseSlave", [A](C& c) { ReleaseSlave(A(c, 0)); });  // P 1393
		P("IsLeashPointInUse", [](C& c) {
			if (Present()) {
				NotPorted("IsLeashPointInUse");
			}
			c.Return(false);
		});
		P("ClearLeashPoint", [](C& c) {  // P 1136: PAH.ClearLeashPoint(objScript), by name
			if (Present()) {
				Vm::CallMethod(p.core, "PAHCore", "ClearLeashPoint", Vm::Callback{}, c.Arg<RE::TESObjectREFR*>(0));
			}
		});
		P("GetSlaveAlias", [](C& c) {
			if (Present()) {
				NotPorted("GetSlaveAlias");
			}
			c.ReturnDefault();
		});
		for (const char* name : { "TransferPAHEtoDOM", "TransferDOMtoPAHE", "MoveActorToPAH" }) {
			Shim::On("DOM_PAH", name, [name](C&) {
				if (Present()) {
					NotPorted(name);
				}
			});
		}
		P("MoveActorToDOM", [](C& c) {
			if (Present()) {
				NotPorted("MoveActorToDOM");
			}
			c.ReturnDefault();
		});
		P("TrainingMessage", [](C& c) {  // P 1606: the PAH slave's stats; without PAH DoM's call failed and answered ""
			if (Present()) {
				NotPorted("TrainingMessage");
			}
			c.Return(std::string{});
		});
		P("MoodInfo", [](C& c) {  // P 1658
			if (Present()) {
				NotPorted("MoodInfo");
			}
			c.Return(std::string{});
		});
		P("InfoTrainingAdjust", [](C&) {  // P 1697: needs PAH.GetSlave; DOM_Core.DOMInfoNPCTrainingAdjust is not ported either
			if (Present()) {
				NotPorted("InfoTrainingAdjust");
			}
		});
		// TrainX(PAHSlave, amount) (P 1800-1990): on the PAH slave alias's own properties
		struct Train
		{
			const char* fn;
			const char* stat;
			const char* facet;
			const char* love;
			const char* loveFacet;
		};
		static constexpr Train train[] = {
			{ "TrainSubmission", "submission", "humility", "DOMLoveDesire", "modesty" },
			{ "TrainFear", "fear_training", "fearfulness", "DOMLoyalWorship", "dependence" },
			{ "TrainHumiliation", "humiliation", "naivety", "DOMLoveFascination", "ingenuity" },
			{ "TrainAnger", "anger_training", "forgiveness", "DOMLoyalAbsolution", "gentleness" },
			{ "TrainResignation", "resignation", "prudent", "DOMLoyalDevotion", "consideration" },
			{ "TrainRespect", "respect_training", "discipline", "DOMLoveAdmiration", "creativity" },
			{ "TrainVaginal", "vaginal_training", "vaginal", nullptr, nullptr },
			{ "TrainAnal", "anal_training", "anal", nullptr, nullptr },
			{ "TrainOral", "oral_training", "oral", nullptr, nullptr },
			{ "TrainPose", "pose_training", "flexibility", nullptr, nullptr },
			{ "TrainCombat", "combat_training", "combat", nullptr, nullptr },
		};
		for (const auto& t : train) {
			Shim::On("DOM_PAH", t.fn, [t](C& c) {
				if (Present()) {
					TrainPah(c.Arg<RE::BGSRefAlias*>(0), t.stat, t.facet, t.love, t.loveFacet, c.Arg<float>(1));
				}
			});
		}
		P("TrainHouse", [](C& c) {  // P 1960: the house rank lives in the factions (HSH's and DoM's)
			auto* alias = c.Arg<RE::BGSRefAlias*>(0);
			auto* actor = alias ? alias->GetActorReference() : nullptr;
			if (!Present() || !actor) {
				return;
			}
			auto* dom = Dom("DOMTrainHouse");
			int   house = p.TrainHouse ? Raw(actor, p.TrainHouse) : (In(actor, dom) ? Raw(actor, dom) : 0);
			if (house < 100) {
				const float multiplier = 0.1f + 0.9f * (1.0f - static_cast<float>(house) / 100.0f);
				float amount = multiplier * Personality::GetFacetValueByName(actor, "perfectionism") * c.Arg<float>(1) + 0.5f;
				amount = std::max(amount, 1.0f);
				house += static_cast<int>(amount);
				Util::SetFactionRank(actor, p.TrainHouse, house);
				Util::SetFactionRank(actor, dom, house);
			}
		});
		P("SetBehaviour", [A](C& c) {  // P 2664: PAH.GetSlave(akTarget).behaviour = beh, by name
			auto* actor = A(c, 0);
			if (!Present() || !actor) {
				return;
			}
			const std::string behaviour = c.Arg<std::string>(1);
			Vm::CallMethod(p.core, "PAHCore", "GetSlave", Vm::OnResult([behaviour](RE::BSScript::Variable a_slave) {
				if (auto* prop = AliasProperty(a_slave.Unpack<RE::BGSRefAlias*>(), "PAHSlave", "behaviour")) {
					prop->SetString(behaviour);
				}
			}),
				actor);
		});
		P("ChanceRecoverAngry", [](C& c) {  // P 1679: 1 - anger_rating / 200 of the PAH slave's mind
			auto* rating = AliasProperty(c.Arg<RE::BGSRefAlias*>(0), "PAHSlaveMind", "anger_rating");
			c.Return(1.0f - (rating && rating->IsFloat() ? rating->GetFloat() : 0.0f) / 200.0f);
		});
		// The PAH slave menus and group orders (P 1994-2975) act on PAH's own slave aliases (their wheels, Wait,
		// TieUp, FollowPlayer ...) and the two chances below call PAHSlaveMind functions: not ported. Without
		// Paradise Halls they are never reached (DoM only offered them for a PAH slave) and do nothing, as in DoM.
		for (const char* name : { "ChanceRecoverAfraid", "ChanceRunaway", "AllAttention", "AllBeRespectful", "AllDontFightForMe", "AllFightForMe", "AllFollow",
				 "AllFollowIfPosing", "AllKneel", "AllPose", "AllStandstill", "AllWaitHere", "DoAbuseMenu", "DoBeRespectful", "DoCleanTheMess", "DoEquipInventory",
				 "DoFavor", "DoFightForMe", "DoFollowMe", "DoOpenInventory", "DoOrderMenu", "DoPoseMenu", "DoPunish", "DoPutInBagActor", "DoRapeMenu", "DoScold",
				 "DoSexMenu", "DoStandStill", "DoStatusMenu", "DoStrip", "DoTakeOutOfBag", "DoTieUp", "DoTrainingMenu", "DoUntie", "DoWaitHere", "ShowAbuseMenu",
				 "ShowOrderMenu", "ShowPoseMenu", "ShowStatusMenu", "ShowTrainingMenu" }) {
			Shim::On("DOM_PAH", name, [name](C& c) {
				if (Present()) {
					NotPorted(name);
				}
				if (std::string_view(name).starts_with("Show"sv)) {
					c.Return(static_cast<std::int32_t>(-1));  // a wheel closed without a choice
				} else {
					c.ReturnDefault();
				}
			});
		}
	}
}
