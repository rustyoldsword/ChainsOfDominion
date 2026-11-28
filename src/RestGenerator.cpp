#include "RestInternal.h"

#include "CoreFamily.h"
#include "Forms.h"
#include "Mind.h"
#include "MindState.h"
#include "Personality.h"
#include "Registry.h"
#include "Settings.h"
#include "Util.h"

#include <nlohmann/json.hpp>

// DOM_Generator's remaining natives (G <line>), next to the generator (Personality.cpp): the Descriptions.json name
// tables (G 3922-4300), prices (G 8371 / 8428), the facet / training views (G 4861, 6653, 6956-7032, 7863-7895), the
// NPC-side WillObey (G 8047), wealth (G 9196-9266), the magic effects on an NPC without a mind (Alter_Lust / Pain /
// Persona / Virginity, EraseMemoryActor: G 8914-9145) and the faction helpers other scripts call.
// The training of free NPCs (TrainActorNPC and its D* terms, TrainMasters, TrainActor*OnHit, Alter_Training,
// SetNPCDefault*: G 4767-4793, 7900-8035, 8472-8943, 9145), Zombie_Persona (G 8944) and IsWillingToHaveSexWith (G 8076,
// CoreFamily's answer) are here too; the personality files, SetMemories, GetJournal1 / 2 and Restore_Persona are
// RestPersona.cpp's (PORT-NOTES-final.md).
namespace CoD::Rest::Detail
{
	namespace
	{
		struct Descriptions
		{
			std::unordered_map<std::string, std::vector<std::string>>  strings;
			std::unordered_map<std::string, std::vector<std::int32_t>> ints;
			bool                                                        loaded{ false };
		};
		Descriptions g_desc;

		void LoadDescriptions()
		{
			if (g_desc.loaded) {
				return;
			}
			g_desc.loaded = true;
			const auto path = std::filesystem::current_path() / L"Data" / L"SKSE" / L"Plugins" / L"StorageUtilData" / L"Diary Of Mine" / L"Descriptions.json";
			std::ifstream in(path);
			if (!in) {
				logger::warn("rest: Descriptions.json not found - generator names fall back to DoM's defaults");
				return;
			}
			try {
				const auto doc = nlohmann::json::parse(in, nullptr, true, true);
				if (const auto it = doc.find("stringList"); it != doc.end() && it->is_object()) {
					for (const auto& [key, list] : it->items()) {
						auto& out = g_desc.strings[Lower(key)];
						if (list.is_array()) {
							for (const auto& v : list) {
								out.push_back(v.is_string() ? v.get<std::string>() : std::string{});
							}
						} else if (list.is_string()) {
							out.push_back(list.get<std::string>());
						}
					}
				}
				if (const auto it = doc.find("intList"); it != doc.end() && it->is_object()) {
					for (const auto& [key, list] : it->items()) {
						auto& out = g_desc.ints[Lower(key)];
						if (list.is_array()) {
							for (const auto& v : list) {
								out.push_back(v.is_number() ? static_cast<std::int32_t>(v.get<double>()) : 0);
							}
						} else if (list.is_number()) {
							out.push_back(static_cast<std::int32_t>(list.get<double>()));
						}
					}
				}
			} catch (const std::exception& e) {
				logger::error("rest: Descriptions.json could not be read ({}) - generator names fall back to DoM's defaults", e.what());
			}
		}

		// PersonalityTraits.json floatList (G 3957 ReadTraitBonusFile: jobwealth, ...), read once, any type tolerated
		const std::vector<float>& TraitFloats(std::string_view a_key)
		{
			static std::unordered_map<std::string, std::vector<float>> lists;
			static bool                                                loaded = false;
			if (!loaded) {
				loaded = true;
				const auto path = std::filesystem::current_path() / L"Data" / L"SKSE" / L"Plugins" / L"StorageUtilData" / L"Diary Of Mine" / L"PersonalityTraits.json";
				std::ifstream in(path);
				try {
					const auto doc = in ? nlohmann::json::parse(in, nullptr, true, true) : nlohmann::json{};
					if (doc.is_object() && doc.contains("floatList") && doc["floatList"].is_object()) {
						for (const auto& [key, list] : doc["floatList"].items()) {
							auto& out = lists[Lower(key)];
							if (list.is_array()) {
								for (const auto& v : list) {
									out.push_back(v.is_number() ? v.get<float>() : 0.0f);
								}
							}
						}
					}
				} catch (const std::exception& e) {
					logger::error("rest: PersonalityTraits.json could not be read for the wealth table ({})", e.what());
				}
			}
			static const std::vector<float> none;
			const auto it = lists.find(Lower(a_key));
			return it != lists.end() ? it->second : none;
		}

		// G 3981-4300: the n-th name of a list; past the end -> the first (a_wrap) or the fallback
		std::string NameAt(std::string_view a_key, int a_index, bool a_wrap, std::string_view a_fallback)
		{
			const auto& list = DescList(a_key);
			if (a_wrap && a_index >= static_cast<int>(list.size())) {
				a_index = 0;
			}
			if (a_index >= 0 && a_index < static_cast<int>(list.size())) {
				return list[static_cast<std::size_t>(a_index)];
			}
			return std::string(a_fallback);
		}

		// colours changed at runtime (Set*ColorByIndex wrote them to DoM's file; here they last for the session)
		std::unordered_map<std::string, std::unordered_map<int, std::int32_t>> g_colors;

		std::int32_t ColorAt(std::string_view a_key, int a_index)
		{
			const auto& list = DescIntList(a_key);
			if (a_index >= static_cast<int>(list.size())) {
				a_index = 0;
			}
			if (a_index < 0 || list.empty()) {
				return 19;
			}
			if (const auto it = g_colors.find(std::string(a_key)); it != g_colors.end()) {
				if (const auto c = it->second.find(a_index); c != it->second.end()) {
					return c->second;
				}
			}
			return list[static_cast<std::size_t>(a_index)];
		}

		// FillTrainingFactionsList (G 493) / FillCounterFactionsList (G 541): the order DoM's lists are filled in
		constexpr const char* kTraining[] = { "DOMTrainSubmission", "DOMTrainFear", "DOMTrainHumiliation", "DOMTrainAnger", "DOMTrainResignation", "DOMTrainRespect",
			"DOMLoveDesire", "DOMLoyalWorship", "DOMLoveFascination", "DOMLoyalAbsolution", "DOMLoyalDevotion", "DOMLoveAdmiration", "DOMSkillEnforcer",
			"DOMSkillPersuader", "DOMSkillDepraver", "DOMSkillPredator", "DOMSkillSlaver", "DOMSkillDeceiver", "DOMTrainVaginal", "DOMTrainSex", "DOMTrainAnal",
			"DOMTrainOral", "DOMTrainPose", "DOMTrainHouse", "DOMTrainWorking", "DOMTrainCombat", "DOMTraumaInDays", "DOMEnslavedInDays" };
		constexpr const char* kCounters[] = { "DOMNbPain", "DOMNbToldoff", "DOMNbPraise", "DOMNbComfort", "DOMNbInsult", "DOMNbFlatter", "DOMNbThreat", "DOMNbPromise",
			"DOMNbBondage", "DOMNbShame", "DOMNbDrug", "DOMNbRape", "DOMNbSex", "DOMNbSexForMoney", "DOMNbSexWithOthers", "DOMNbOrgasm", "DOMNbSexualExperiences",
			"DOMNbKinkTrigger", "DOMNbChatFeelings", "DOMNbChatPersonality", "DOMNbShock", "DOMNbBroken", "DOMNbBrainwashed", "DOMNbTrainee", "DOMNbTrainer",
			"DOMNbRecruitedSlavers", "DOMNbWhoredSlaves", "DOMNbRansomedSlaves", "DOMNbCapturedSlaves", "DOMNbBrokenSlaves", "DOMNbRapedSlaves", "DOMNbSoldSlaves",
			"DOMNbPlayerFling", "DOMNbPlayerChat", "DOMNbBoughtSlaves" };

		std::vector<float> Traits(RE::Actor* a_actor)  // the mind's traits for a captive, else GetNPCTraits
		{
			if (auto* m = Mind::Find(a_actor)) {
				return { m->HEXACO_Traits.begin(), m->HEXACO_Traits.end() };
			}
			const auto t = Personality::Ensure(a_actor);
			return { t.begin(), t.end() };
		}

		// G 4861 GetFacetValueByIndex: ifacet = facet index + 1, negative = the inverse facet
		float FacetValue(RE::Actor* a_actor, int a_ifacet)
		{
			const auto t = Traits(a_actor);
			// DoM bug, fixed: the inverse branch read index -ifacet + 1 instead of -ifacet - 1 (G 4868), so every
			// inverse facet (WillObey uses them all) was the one two places further on
			return a_ifacet > 0 ? Personality::GetFacetByIndex(a_ifacet - 1, t) : Personality::GetInverseFacetByIndex(-a_ifacet - 1, t);
		}

		float TrainingAt(RE::Actor* a_actor, int a_index)  // G 6653 GetTrainingByIndex (the JSON value was read into the faction at capture)
		{
			if (a_index < 0 || a_index >= static_cast<int>(std::size(kTraining))) {
				return 0.0f;
			}
			return static_cast<float>(std::max(0, Registry::Rank(a_actor, kTraining[a_index])));
		}

		float ReactionChance(float a_facet, float a_training, float a_strength) { return a_facet * (1.0f - a_training) * a_strength; }  // G 8038

		bool NpcWillObey(RE::Actor* a_target, int a_ifacet, int a_itraining, float a_strength)  // G 8047
		{
			auto* player = Player();
			if (!a_target || !player) {
				return false;
			}
			const int rank = RelationshipRank(a_target, player);
			if (rank >= 4) {
				return true;
			}
			a_strength *= rank >= 3 ? 0.5f : rank >= 2 ? 0.8f : 1.0f;
			const float facet = FacetValue(a_target, -a_ifacet);  // the inverse: the opposite of obeying
			// DoM bug, fixed: GetTrainingByIndex is a faction rank 0..100 and went into (1 - training) as it was (G 8063),
			// so any training above 1 made the chance negative and the answer was always false; the rank is read as 0..1
			const float training = TrainingAt(a_target, a_itraining) / 100.0f;
			const float chance = ReactionChance(facet, training, a_strength);
			const float x = Mind::Mind::core_bool("randomReactionToggle") ? Util::RandG1() : 0.5f;  // abuseReactionThreshold
			return x <= chance;
		}

		int FullPrice(RE::Actor* a_actor)  // G 8428 getActorFullPrice
		{
			auto* base = a_actor ? a_actor->GetActorBase() : nullptr;
			auto* av = a_actor ? a_actor->AsActorValueOwner() : nullptr;
			if (!base || !av || Personality::IsChildActor(a_actor)) {
				return 0;
			}
			// DoM bug, fixed: GetRaceSexMultiplier already applies the vampire (x0.3) and elder (wizard x1.8, else x0.5)
			// factors (G 4115); getActorFullPrice applied them a second time (G 8441-8452)
			const float mult = Personality::RaceSexMultiplier(a_actor);
			const float weight = base->weight / 50.0f + 0.5f;
			const float value = (av->GetBaseActorValue(RE::ActorValue::kHealth) + av->GetBaseActorValue(RE::ActorValue::kStamina) +
									av->GetBaseActorValue(RE::ActorValue::kMagicka)) * mult * 22.0f * weight;
			return std::max(1000, static_cast<int>(value));
		}

		void AlterTraits(RE::Actor* a_actor, float a_amount, std::initializer_list<std::pair<int, float>> a_changes)
		{
			auto t = Traits(a_actor);
			for (const auto& [i, k] : a_changes) {
				if (i >= 0 && i < static_cast<int>(t.size())) {
					t[static_cast<std::size_t>(i)] += a_amount * Util::RandG1() * k;
				}
			}
			if (a_amount != 0.0f) {
				Personality::SetTraits(a_actor, t);
			}
		}

		std::string Name(RE::Actor* a_actor) { return a_actor ? a_actor->GetDisplayFullName() : ""; }

		RE::Actor* FormActor(C& c, std::size_t a_index) { return c.Arg<RE::Actor*>(a_index); }

		// --- the training of free NPCs (G 7900-8035, 8472-8943): faction ranks, as DoM's Home Sweet Home interface ------
		float Rnd(float a_max) { return a_max * Util::RandG1(); }  // Utility.RandomFloat(0, max)
		int   RankOf(RE::Actor* a_actor, const char* a_faction) { return Registry::Rank(a_actor, a_faction); }
		float RankF(RE::Actor* a_actor, const char* a_faction) { return static_cast<float>(RankOf(a_actor, a_faction)); }
		float RankFloat(RE::Actor* a_actor, const char* a_faction)  // DOM_Util.GetFactionRankFloat: ranks above 127 read back
		{
			if (!Registry::In(a_actor, a_faction)) {
				return 0.0f;
			}
			const float x = RankF(a_actor, a_faction);
			return x < 0.0f ? 256.0f + x : x;
		}
		void SetRankOf(RE::Actor* a_actor, const char* a_faction, int a_rank) { Registry::SetRank(a_actor, a_faction, a_rank); }

		float DSkill(RE::Actor* a_actor, const char* a_faction)  // G 7900 DTrainer / 7908 DMaster
		{
			const int rank = RankOf(a_actor, a_faction);
			return rank <= 0 ? 0.5f : 0.5f + static_cast<float>(rank) / 100.0f;
		}

		// G 7916-8035 D<stat>: the step of one training stat, by its facet; at least 1
		float DStep(float a_current, float a_base, RE::Actor* a_actor, std::string_view a_facet)
		{
			const float multiplier = 0.1f + 0.9f * (1.0f - a_current / 100.0f);
			const float x = multiplier * Personality::GetFacetValueByName(a_actor, a_facet) * a_base;
			return x < 1.0f ? 1.0f : x;
		}

		struct DTerm
		{
			const char* fn;
			const char* facet;
		};
		constexpr DTerm kDTerms[] = { { "DSubmission", "humility" }, { "DFear", "fearfulness" }, { "DHumiliation", "naivety" }, { "DAnger", "forgiveness" },
			{ "DResignation", "prudent" }, { "DRespect", "discipline" }, { "DOralSex", "oral" }, { "DVaginalSex", "vaginal" }, { "DAnalSex", "anal" },
			{ "DCombat", "combat" }, { "DPose", "flexibility" }, { "DHouse", "perfectionism" } };

		void IncrementRank(RE::Actor* a_actor, const char* a_faction, int a_cap = 0x7FFFFFFF)  // G 9187 IncrementFactionRank
		{
			const int rank = Registry::In(a_actor, a_faction) ? RankOf(a_actor, a_faction) + 1 : 1;
			if (rank <= a_cap) {
				SetRankOf(a_actor, a_faction, rank);
			}
		}

		void TrainMasters(RE::Actor* a_trainer, RE::Actor* a_taskmaster)  // G 8472
		{
			const bool staticTraits = Settings::Bool("StaticTraitsMode");
			if (a_trainer) {
				float trm = RankF(a_trainer, "DOMSkillEnforcer");
				if (trm < 100.0f) {
					trm += (0.1f + 0.9f * (1.0f - trm / 100.0f)) * Personality::GetFacetValueByName(a_trainer, "insensitivity");
					SetRankOf(a_trainer, "DOMSkillEnforcer", static_cast<int>(trm));
				}
				int ntr = RankOf(a_trainer, "DOMNbTrainee");
				if (ntr < 127) {
					SetRankOf(a_trainer, "DOMNbTrainee", ++ntr);
				}
				if (!staticTraits) {
					float xt = std::max(1.0f, (100.0f - RankF(a_trainer, "DOMFacetWilfulness")) * RankF(a_trainer, "DOMTraitConscientiousness") / 300.0f);
					xt *= 5.0f / (static_cast<float>(ntr) + 5.0f);  // less efficient after a few trainees: -honest +bold -submissive
					SetRankOf(a_trainer, "DOMTraitHonesty", static_cast<int>(RankF(a_trainer, "DOMTraitHonesty") - Rnd(xt)));
					SetRankOf(a_trainer, "DOMTraitExtraversion", static_cast<int>(RankF(a_trainer, "DOMTraitExtraversion") + Rnd(xt)));
					SetRankOf(a_trainer, "DOMFacetBoldness", static_cast<int>(RankF(a_trainer, "DOMFacetBoldness") + Rnd(xt) / 2.0f));
					SetRankOf(a_trainer, "DOMFacetSensuality", static_cast<int>(RankF(a_trainer, "DOMFacetSensuality") + Rnd(xt) / 2.0f));
					SetRankOf(a_trainer, "DOMFacetSubmissivity", static_cast<int>(RankF(a_trainer, "DOMFacetSubmissivity") - Rnd(xt)));
					Personality::Ensure(a_trainer);  // GetNPCTraits: the traits read back
				}
			}
			if (a_taskmaster) {
				// DoM bug, fixed: the taskmaster's deceiver skill was read from and written to the trainer, with the trainer's
				// criminality (G 8512-8517) - a None trainer stopped the script, and the taskmaster never learnt
				float trm = RankF(a_taskmaster, "DOMSkillDeceiver");
				if (trm < 100.0f) {
					trm += (0.1f + 0.9f * (1.0f - trm / 100.0f)) * Personality::GetFacetValueByName(a_taskmaster, "criminality");
					SetRankOf(a_taskmaster, "DOMSkillDeceiver", static_cast<int>(trm));
				}
				int ntr = RankOf(a_taskmaster, "DOMNbTrainer");
				if (ntr < 127) {
					SetRankOf(a_taskmaster, "DOMNbTrainer", ++ntr);
				}
				if (!staticTraits) {
					float xt = std::max(1.0f, (100.0f - RankF(a_taskmaster, "DOMFacetWilfulness")) * RankF(a_taskmaster, "DOMTraitConscientiousness") / 600.0f);
					xt *= 5.0f / (static_cast<float>(ntr) + 5.0f);  // -honest -open +smart -kind
					SetRankOf(a_taskmaster, "DOMTraitHonesty", static_cast<int>(RankF(a_taskmaster, "DOMTraitHonesty") - Rnd(xt)));
					SetRankOf(a_taskmaster, "DOMTraitExtraversion", static_cast<int>(RankF(a_taskmaster, "DOMTraitExtraversion") + Rnd(xt) / 2.0f));
					SetRankOf(a_taskmaster, "DOMTraitOpenness", static_cast<int>(RankF(a_taskmaster, "DOMTraitOpenness") - Rnd(xt) / 2.0f));
					SetRankOf(a_taskmaster, "DOMFacetSmartness", static_cast<int>(RankF(a_taskmaster, "DOMFacetSmartness") + Rnd(xt)));
					SetRankOf(a_taskmaster, "DOMFacetToughness", static_cast<int>(RankF(a_taskmaster, "DOMFacetToughness") + Rnd(xt)));
					Personality::Ensure(a_taskmaster);
				}
			}
		}

		// G 8551 TrainActorNPC: days of training of an NPC (no mind) by a trainer and a taskmaster; the stats rise towards
		// the trainer's own (100 without one). Returns what to train next (0 respect, 1 submission, 2 sex, 3 combat, 4 pose,
		// 5 done). a_ignore: submission, respect, pose, sex, combat.
		int TrainActorNPC(float a_days, int a_type, RE::Actor* a_trainee, RE::Actor* a_trainer, RE::Actor* a_taskmaster, const std::array<bool, 5>& a_ignore)
		{
			if (!a_trainee) {
				return 5;
			}
			constexpr float amount = 10.0f;
			std::array<bool, 5> skip{};  // submission, respect, pose, sex, combat
			switch (a_type) {
			case 0:
				skip = { false, false, false, false, true };
				break;  // all but combat
			case 1:
				skip = { false, true, true, true, true };
				break;  // pain
			case 2:
				skip = { true, true, true, false, true };
				break;  // sex
			case 3:
				skip = { true, true, true, true, false };
				break;  // combat
			case 4:
				skip = { true, true, false, true, true };
				break;  // pose
			default:
				break;  // 5: everything
			}
			float tmBonus = 1.0f;
			if (a_taskmaster) {
				float extra = (RankF(a_taskmaster, "DOMTrainSubmission") - 80.0f) / 40.0f;
				if (RankOf(a_taskmaster, "DOMTrainRespect") > 50) {
					extra += (RankF(a_taskmaster, "DOMTrainRespect") - 50.0f) / 100.0f;
				}
				tmBonus = 1.0f + Mind::SkillModifier(a_taskmaster, 17) + extra / 4.0f;  // GetDeceiverModifier
			}
			struct Cap
			{
				float sub{ 100.0f }, hum{ 100.0f }, res{ 100.0f }, fea{ 100.0f }, ang{ 100.0f }, resp{ 100.0f }, pos{ 100.0f }, ora{ 100.0f }, vag{ 100.0f }, ana{ 100.0f },
					com{ 100.0f };
			} cap;
			float trainerBonus = 0.5f;
			if (a_trainer) {
				trainerBonus = Mind::SkillModifier(a_trainer, a_type == 2 ? 14 : a_type == 4 ? 13 : 12);  // depraver / persuader / enforcer
				cap = { RankF(a_trainer, "DOMTrainSubmission"), RankF(a_trainer, "DOMTrainHumiliation"), RankF(a_trainer, "DOMTrainResignation"),
					RankF(a_trainer, "DOMTrainFear"), RankF(a_trainer, "DOMTrainAnger"), RankF(a_trainer, "DOMTrainRespect"), RankF(a_trainer, "DOMTrainPose"),
					RankF(a_trainer, "DOMTrainOral"), RankF(a_trainer, "DOMTrainVaginal"), RankF(a_trainer, "DOMTrainAnal"), RankFloat(a_trainer, "DOMTrainCombat") };
			}
			const float bonus = a_days * tmBonus * trainerBonus * 0.5f * Mind::Mind::core_num("train_speed_npc");
			const auto  base = [&] { return (amount + Rnd(amount)) * bonus; };
			const auto  raise = [&](const char* a_faction, float a_cap, const char* a_facet, bool a_float = false) {
				float now = a_float ? RankFloat(a_trainee, a_faction) : RankF(a_trainee, a_faction);
				if (now < a_cap) {
					now = std::min(a_cap, now + DStep(now, base(), a_trainee, a_facet));
					SetRankOf(a_trainee, a_faction, static_cast<int>(a_float ? std::clamp(now, 0.0f, 127.0f) : now));
				}
			};
			if (a_type == 0 || a_type == 5 || a_type == 1) {
				IncrementRank(a_trainee, "DOMNbPain", 127);
			}
			if (a_type == 0 || a_type == 5 || a_type == 2) {
				IncrementRank(a_trainee, "DOMNbRape", 127);
			}
			if (!a_ignore[0] && !skip[0]) {  // submission / humiliation / resignation
				raise("DOMTrainSubmission", cap.sub, "humility");
				raise("DOMTrainHumiliation", cap.hum, "naivety");
				raise("DOMTrainResignation", cap.res, "prudent");
			}
			if (!a_ignore[1] && !skip[1]) {  // fear / anger / respect
				raise("DOMTrainFear", cap.fea, "fearfulness");
				raise("DOMTrainAnger", cap.ang, "forgiveness");
				raise("DOMTrainRespect", cap.resp, "discipline");
			}
			if (!a_ignore[2] && !skip[2]) {
				raise("DOMTrainPose", cap.pos, "flexibility");
			}
			if (!a_ignore[3] && !skip[3]) {
				raise("DOMTrainOral", cap.ora, "oral");
				raise("DOMTrainVaginal", cap.vag, "vaginal");
				raise("DOMTrainAnal", cap.ana, "anal");
				SetRankOf(a_trainee, "DOMTrainSex", static_cast<int>((RankF(a_trainee, "DOMTrainAnal") + RankF(a_trainee, "DOMTrainOral") + RankF(a_trainee, "DOMTrainVaginal")) / 3.0f));
			}
			if (!a_ignore[4] && !skip[4]) {
				raise("DOMTrainCombat", cap.com, "combat", true);
			}
			const float sub = RankF(a_trainee, "DOMTrainSubmission"), hum = RankF(a_trainee, "DOMTrainHumiliation"), res = RankF(a_trainee, "DOMTrainResignation");
			const float fea = RankF(a_trainee, "DOMTrainFear"), ang = RankF(a_trainee, "DOMTrainAnger"), resp = RankF(a_trainee, "DOMTrainRespect");
			const float pos = RankF(a_trainee, "DOMTrainPose"), ora = RankF(a_trainee, "DOMTrainOral"), vag = RankF(a_trainee, "DOMTrainVaginal");
			const float ana = RankF(a_trainee, "DOMTrainAnal"), com = RankFloat(a_trainee, "DOMTrainCombat");
			const bool  doneSub = (sub >= cap.sub && hum >= cap.hum && resp >= cap.resp) || a_ignore[0];
			const bool  doneRes = (resp >= cap.resp && fea >= cap.fea && ang >= cap.ang) || a_ignore[1];
			const bool  doneSex = (ora >= cap.ora && vag >= cap.vag && ana >= cap.ana) || a_ignore[3];
			const bool  doneCom = com >= cap.com || a_ignore[4];
			const bool  donePos = pos >= cap.pos || a_ignore[2];
			int         next = a_type;
			if (doneSub && doneRes && doneSex && donePos && doneCom) {
				TrainMasters(a_trainer, a_taskmaster);
				next = 5;
			} else if ((a_type == 0 && doneSub && doneRes) || (a_type == 1 && doneSub) || (a_type == 2 && doneSex) || (a_type == 3 && doneCom) || (a_type == 4 && donePos)) {
				if ((sub < cap.sub || hum < cap.hum || res < cap.res) && !doneSub) {
					next = 1;
				} else if ((resp < cap.resp || fea < cap.fea || ang < cap.ang) && !doneRes) {
					next = 0;
				} else if ((ora < cap.ora || vag < cap.vag || ana < cap.ana) && !doneSex) {
					next = 2;
				} else if (com < cap.com && !doneCom) {
					next = 3;
				} else if (pos < cap.pos && !donePos) {
					next = 4;
				} else {
					next = 5;
				}
			}
			logger::info("rest: NPC training of {} {:08X} ({} day(s), type {}): submission {} respect {} pose {} sex {}/{}/{} combat {} -> next {}", Name(a_trainee),
				a_trainee->GetFormID(), a_days, a_type, sub, resp, pos, ora, vag, ana, com, next);
			return next;
		}

		// G 8865 / 8884 / 8899 TrainActor<Stat>OnHit: one hit of an NPC's whipping; returns the new rank
		int TrainOnHit(RE::Actor* a_actor, float a_training, const char* a_faction, std::string_view a_facet, bool a_countPain)
		{
			if (!a_actor) {
				return 0;
			}
			const int now = RankOf(a_actor, a_faction);
			if (now >= 100) {
				return now;
			}
			a_training += DStep(static_cast<float>(now), 10.0f, a_actor, a_facet);
			if (a_training < 1.0f) {
				a_training = 1.0f;
			}
			if (a_countPain) {
				IncrementRank(a_actor, "DOMNbPain", 127);  // only submission counts the pain (G 8874)
			}
			const int next = now + static_cast<int>(a_training);
			SetRankOf(a_actor, a_faction, next);
			return next;
		}

		std::array<bool, 5> IgnoreArg(C& c, std::size_t a_index)  // bool[] ignoreStat (None or short = false)
		{
			std::array<bool, 5> out{};
			auto&               var = c.ArgVar(a_index);
			if (!var.IsArray()) {
				return out;
			}
			if (auto array = var.GetArray()) {
				for (std::uint32_t i = 0; i < array->size() && i < out.size(); ++i) {
					auto& v = (*array)[i];
					out[i] = v.IsBool() && v.GetBool();
				}
			}
			return out;
		}

		void SetNpcDefaultStat(RE::Actor* a_actor, const char* a_faction)  // G 4767
		{
			if (a_actor && !Registry::In(a_actor, a_faction)) {
				SetRankOf(a_actor, a_faction, 0);
			}
		}

		void SetNpcDefaultTraining(RE::Actor* a_actor)  // G 4773
		{
			for (const char* f : { "DOMTrainSubmission", "DOMTrainHumiliation", "DOMTrainResignation", "DOMTrainFear", "DOMTrainAnger", "DOMTrainRespect",
					 "DOMTrainPose", "DOMTrainOral", "DOMTrainVaginal", "DOMTrainAnal", "DOMTrainCombat", "DOMTrainHouse", "DOMTrainWorking", "DOMTraumaInDays",
					 "DOMTraumaInMonths", "DOMTraumaInYears", "DOMEnslavedInDays", "DOMEnslavedInMonths", "DOMEnslavedInYears" }) {
				SetNpcDefaultStat(a_actor, f);
			}
		}
	}

	const std::vector<std::string>& DescList(std::string_view a_key)
	{
		LoadDescriptions();
		static const std::vector<std::string> none;
		const auto it = g_desc.strings.find(Lower(a_key));
		return it != g_desc.strings.end() ? it->second : none;
	}

	const std::vector<std::int32_t>& DescIntList(std::string_view a_key)
	{
		LoadDescriptions();
		static const std::vector<std::int32_t> none;
		const auto it = g_desc.ints.find(Lower(a_key));
		return it != g_desc.ints.end() ? it->second : none;
	}

	const char* TrainingFactionName(int a_index) { return kTraining[a_index >= 0 && a_index < static_cast<int>(std::size(kTraining)) ? a_index : 0]; }

	std::string RelationName(RE::Actor* a_actor, int a_type)
	{
		if (a_type < 0) {
			return "";
		}
		const bool  female = a_actor && a_actor->GetActorBase() && a_actor->GetActorBase()->GetSex() == RE::SEX::kFemale;
		const auto& list = DescList(female ? "femalerelation" : "malerelation");
		if (list.empty()) {
			return "friend";
		}
		return list[std::min<std::size_t>(static_cast<std::size_t>(a_type), list.size() - 1)];
	}

	void DefineGenerator()
	{
		const auto G = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Generator", a_fn, std::move(a_handler)); };
		// --- names by index (G 3981-4300) ---
		struct Names
		{
			const char* fn;
			const char* key;
			bool        wrap;
			const char* fallback;
		};
		static constexpr Names names[] = { { "GetBehaviourStatusByIndex", "behaviourstatus", true, "Unknown status" },
			{ "GetMoodStatusByIndex", "moodstatus", true, "unknown mood" }, { "GetMoodDescByIndex", "mooddescs", true, "an unknown mood" },
			{ "GetEllapsedTimeStringByIndex", "timedescs", true, "Ages ago" }, { "GetDifferenceTimeStringByIndex", "timediffdescs", true, "After a certain amount of time" },
			{ "GetTrainingStatusNameByIndex", "trainingstatus", true, "Unknown status" }, { "GetSlaverStatusNameByIndex", "slaverstatus", true, "Unknown status" },
			{ "GetDifficultyNameByIndex", "difficultydescs", false, "whatever" }, { "GetProficiencyNameByIndex", "proficiencydescs", false, "unapologetic" },
			{ "GetPersonalityNameByIndex", "personalitydescs", false, "uninterested" }, { "GetHudNameByIndex", "huddescs", false, "Bloggers" },
			{ "GetTrainingNameByIndex", "trainingdescs", false, "unknown training stat" }, { "GetFeelingNameByIndex", "feelingdescs", false, "unknown feeling stat" },
			{ "GetFeelinvNameByIndex", "feelinvdescs", false, "unknown feeling inverse" }, { "GetCounterNameByIndex", "counterdescs", false, "unknown training counter" } };
		for (const auto& n : names) {
			Shim::On("DOM_Generator", n.fn, [&n](C& c) { c.Return(NameAt(n.key, c.Arg<std::int32_t>(0), n.wrap, n.fallback)); });
		}
		G("GetMoodStatusSize", [](C& c) { c.Return(static_cast<std::int32_t>(DescList("moodstatus").size())); });
		G("GetNumberTrainingStatus", [](C& c) { c.Return(static_cast<std::int32_t>(DescList("trainingstatus").size())); });
		G("GetNumberSlaverStatus", [](C& c) { c.Return(static_cast<std::int32_t>(DescList("slaverstatus").size())); });
		G("GetNumberTrainingStatusColor", [](C& c) { c.Return(static_cast<std::int32_t>(DescIntList("trainingcolor").size())); });
		G("GetNumberSlaverStatusColor", [](C& c) { c.Return(static_cast<std::int32_t>(DescIntList("slavercolor").size())); });
		G("GetTrainingStatusColorByIndex", [](C& c) { c.Return(ColorAt("trainingcolor", c.Arg<std::int32_t>(0))); });
		G("GetSlaverStatusColorByIndex", [](C& c) { c.Return(ColorAt("slavercolor", c.Arg<std::int32_t>(0))); });
		for (auto [fn, key] : { std::pair{ "SetTrainingStatusColorByIndex", "trainingcolor" }, std::pair{ "SetSlaverStatusColorByIndex", "slavercolor" } }) {
			Shim::On("DOM_Generator", fn, [key](C& c) {
				const int i = c.Arg<std::int32_t>(0);
				if (i >= 0 && i < static_cast<int>(DescIntList(key).size())) {
					g_colors[key][i] = c.Arg<std::int32_t>(1);
				}
			});
		}
		G("GetFriendshipString", [](C& c) { c.Return(RelationName(FormActor(c, 0), c.Arg<std::int32_t>(1))); });
		G("GetNumberOfTrainingStats", [](C& c) { c.Return(static_cast<std::int32_t>(std::size(kTraining))); });  // G 6504
		G("GetRaceName", [](C& c) {  // G 4104
			auto* race = c.Arg<RE::TESRace*>(0);
			const char* name = race ? race->GetFullName() : nullptr;
			c.Return(name && *name ? std::string(name) : c.Arg<std::string>(1));
		});
		G("GetRaceSexMultiplier", [](C& c) { c.Return(Personality::RaceSexMultiplier(FormActor(c, 0))); });
		G("getActorPrice", [](C& c) { c.Return(static_cast<std::int32_t>(Personality::GetActorPrice(FormActor(c, 0)))); });
		G("getActorFullPrice", [](C& c) { c.Return(static_cast<std::int32_t>(FullPrice(FormActor(c, 0)))); });
		G("GetReactionChance", [](C& c) { c.Return(ReactionChance(c.Arg<float>(0), c.Arg<float>(1), c.Arg<float>(2))); });
		G("WillObey", [](C& c) { c.Return(NpcWillObey(FormActor(c, 0), c.Arg<std::int32_t>(1), c.Arg<std::int32_t>(2), c.Arg<float>(3))); });

		// --- facets and training (G 5717, 6653, 6956-7032, 7863-7895) ---
		G("GetModifiers", [](C& c) {
			const auto t = Traits(FormActor(c, 0));
			std::vector<float> out(45);
			for (int i = 0; i < 45; ++i) {
				out[static_cast<std::size_t>(i)] = Personality::GetFacetByIndex(i, t);
			}
			c.Return(std::move(out));
		});
		G("GetInverseModifiers", [](C& c) {
			// DoM bug, fixed: for a captive it returned the mind's HEXACO_Facets, not the inverse facets (G 7887)
			const auto t = Traits(FormActor(c, 0));
			std::vector<float> out(45);
			for (int i = 0; i < 45; ++i) {
				out[static_cast<std::size_t>(i)] = Personality::GetInverseFacetByIndex(i, t);
			}
			c.Return(std::move(out));
		});
		G("GetTrainingFactionByIndex", [](C& c) {
			const int i = c.Arg<std::int32_t>(0);
			c.Return(Forms::Get<RE::TESFaction>(kTraining[i >= 0 && i < static_cast<int>(std::size(kTraining)) ? i : 0]));
		});
		G("GetTrainingByIndex", [](C& c) { c.Return(TrainingAt(FormActor(c, 0), c.Arg<std::int32_t>(1))); });
		const auto stats = [](C& c) {
			auto* a = FormActor(c, 0);
			std::vector<float> out(28, 0.0f);
			if (auto* m = Mind::Find(a); m && c.fn.source == "GetNPCTrainingStats") {
				out.assign(m->TRAINING_Stats.begin(), m->TRAINING_Stats.end());
			} else {
				for (std::size_t i = 0; i < std::size(kTraining); ++i) {
					out[i] = static_cast<float>(std::max(0, Registry::Rank(a, kTraining[i])));
				}
			}
			c.Return(std::move(out));
		};
		G("GetNPCTrainingStats", stats);
		G("GetStatsTrainingFactions", stats);
		const auto counters = [](C& c) {
			auto* a = FormActor(c, 0);
			std::vector<std::int32_t> out(34, 0);
			if (auto* m = Mind::Find(a); m && c.fn.source == "GetNPCTrainingCounters") {
				out.assign(m->TRAINING_Counter.begin(), m->TRAINING_Counter.end());
			} else {
				for (std::size_t i = 0; i < std::size(kCounters) && i < out.size(); ++i) {
					out[i] = std::max(0, Registry::Rank(a, kCounters[i]));
				}
			}
			c.Return(std::move(out));
		};
		G("GetNPCTrainingCounters", counters);
		G("GetCounterTrainingFactions", counters);
		G("SetStatsTrainingFactions", [](C& c) {  // G 6927
			auto*      a = FormActor(c, 0);
			const auto values = c.Arg<std::vector<float>>(1);
			for (std::size_t i = 0; a && i < values.size() && i < std::size(kTraining); ++i) {
				Util::SetFactionRank(a, Forms::Get<RE::TESFaction>(kTraining[i]), static_cast<int>(values[i]));
			}
		});
		G("SetCounterTrainingFactions", [](C& c) {  // G 7020: only the counters above 0
			auto*      a = FormActor(c, 0);
			const auto values = c.Arg<std::vector<std::int32_t>>(1);
			for (std::size_t i = 0; a && i < values.size() && i < std::size(kCounters); ++i) {
				if (values[i] > 0) {
					Util::SetFactionRank(a, Forms::Get<RE::TESFaction>(kCounters[i]), values[i]);
				}
			}
		});
		G("IncrementFactionRank", [](C& c) {  // G 9187
			auto* a = FormActor(c, 0);
			auto* f = c.Arg<RE::TESFaction*>(1);
			if (a && f) {
				Util::SetFactionRank(a, f, Util::InFaction(a, f) ? Util::RawRank(a, f) + 1 : 1);
			}
		});
		G("SetNPCTraits", [](C& c) { Personality::SetTraits(FormActor(c, 0), c.Arg<std::vector<float>>(1)); });
		// G 5089-5198: the traits generated (or read from the actor's file) at first contact; later calls read them back
		for (const char* fn : { "GetPersonalityGenerated", "GetPersonalityReadOrGenerated", "GetTraitsReadOrGenerated" }) {
			G(fn, [](C& c) {
				const auto t = Personality::Ensure(FormActor(c, 0));
				c.Return(std::vector<float>(t.begin(), t.end()));
			});
		}
		G("RemoveExtraFactions", [](C& c) {  // G 6914
			auto* a = FormActor(c, 0);
			if (!a) {
				return;
			}
			std::vector<const char*> list{ "IsGuardFaction", "GuardDialogueFaction" };
			if (c.Arg<bool>(1)) {
				list.insert(list.end(), { "BanditFaction", "ForswornFaction", "HagravenFaction", "NecromancerFaction", "WarlockFaction", "VampireFaction" });
			}
			for (const char* p : list) {
				Util::RemoveFromFaction(a, Forms::PropAs<RE::TESFaction>("DOM_Generator", p));
			}
		});

		// --- the actor's text (G 7378-7447, 5846-5935) ---
		G("GetActorDescription", [](C& c) { c.Return(Personality::ActorJournal(FormActor(c, 0), true)); });
		G("GetActorDefaultDescription", [](C& c) { c.Return(Personality::ActorJournal(FormActor(c, 0), true)); });
		G("GetActorJournal", [](C& c) { c.Return(Personality::ActorJournal(FormActor(c, 0), false)); });
		G("GetActorDefaultJournal", [](C& c) { c.Return(Personality::ActorJournal(FormActor(c, 0), false)); });
		G("GetDescription", [](C& c) { c.Return(Personality::ActorJournal(ScriptActor(c, 0), true)); });
		G("GetJournal", [](C& c) { c.Return(Personality::ActorJournal(ScriptActor(c, 0), false)); });

		// --- wealth (G 9196-9266) ---
		G("GetWealthFromJSON", [](C& c) { c.Return(-1.0f); });  // the actor's JSON wealthlevel: the files carry none in 8.5.6f (G 9200)
		G("RemoveNPCGold", [](C&) {});                           // G 9207: an empty function in DoM
		G("GetNPCWealth", [](C& c) {
			auto* a = FormActor(c, 0);
			if (!a) {
				c.Return(std::int32_t{ 0 });
				return;
			}
			Personality::Ensure(a);  // G 9225: the origin indices of a unique NPC come from the generator at first contact
			const int   jobs = Registry::Rank(a, "DOMJobOriginFaction");
			const int   emps = Registry::Rank(a, "DOMEmployerOriginFaction");
			const int   skil = Registry::Rank(a, "DOMTrainerOriginFaction");
			const auto& wealth = TraitFloats("jobwealth");
			float       mult = jobs >= 0 && jobs < static_cast<int>(wealth.size()) ? wealth[static_cast<std::size_t>(jobs)] : 20.0f;
			if (emps > 0) {
				mult *= 10.0f;
			}
			if (skil > 0) {
				mult *= 2.0f;
			}
			if (Slavers::IsSlaver(a)) {
				mult *= Registry::In(a, "DOMPlayerSlaverFaction") ? 2.0f : 10.0f;
			}
			int gold = 0;
			if (auto* goldForm = RE::TESForm::LookupByID<RE::TESBoundObject>(0xF)) {  // DOM_Equip.HasGold: the gold she carries
				const auto counts = a->GetInventoryCounts([goldForm](RE::TESBoundObject& o) { return &o == goldForm; });
				if (const auto it = counts.find(goldForm); it != counts.end()) {
					gold = it->second;
				}
			}
			c.Return(static_cast<std::int32_t>(mult * Mind::Mind::core_num("wealth_modifier")) + gold);
		});

		// --- the magic effects on an NPC without a mind (G 8914-9145) ---
		G("Alter_Lust", [](C& c) {  // G 8974
			auto*       a = FormActor(c, 0);
			const float amount = c.Arg<float>(1);
			if (!a) {
				return;
			}
			AlterTraits(a, amount, { { 0, 1.0f }, { 2, -2.0f }, { 3, 2.0f }, { 5, -3.0f }, { 8, 3.0f }, { 7, -1.0f }, { 9, 3.0f } });
			NpcIncreaseArousal(a, nullptr, amount, "social boldness");  // DOMInteract.IncreaseArousal
			CoD::Notify(Name(a) + "'s cheeks got red for a short while");
			CoD::Notify(amount > 0.0f ? "Boosting " + Name(a) + "'s lust by " + std::format("{}", amount) :
			            amount < 0.0f ? "Shrinking " + Name(a) + "'s lust by " + std::format("{}", amount) : "Lust spell has no effect on " + Name(a));
		});
		G("Alter_Pain", [](C& c) {  // G 9000
			auto*       a = FormActor(c, 0);
			const float amount = c.Arg<float>(1);
			if (!a) {
				return;
			}
			AlterTraits(a, amount, { { 0, 1.0f }, { 1, 2.0f }, { 10, -1.0f }, { 6, -3.0f }, { 8, 2.0f }, { 7, -3.0f }, { 9, 2.0f } });
			CoD::Notify(Name(a) + " shivers for a short while");
			CoD::Notify(amount > 0.0f ? "Boosting " + Name(a) + "'s pain by " + std::format("{}", amount) :
			            amount < 0.0f ? "Shrinking " + Name(a) + "'s pain by " + std::format("{}", amount) : "Lash spell has no effect on " + Name(a));
		});
		G("Alter_Persona", [](C& c) {  // G 8914
			auto*       a = FormActor(c, 0);
			const float amount = c.Arg<float>(1);
			if (!a) {
				return;
			}
			AlterTraits(a, amount, { { 0, 1.0f }, { 1, 1.0f }, { 2, 1.0f }, { 3, 1.0f }, { 4, 1.0f }, { 5, 1.0f }, { 10, 1.0f }, { 6, 1.0f }, { 11, 1.0f }, { 8, 1.0f },
									   { 7, 1.0f }, { 9, 1.0f } });
			CoD::Notify(Name(a) + "'s eyes blink for a short while");
			CoD::Notify(amount > 0.0f ? "Boosting " + Name(a) + "'s personna by " + std::format("{}", amount) :
			            amount < 0.0f ? "Shrinking " + Name(a) + "'s personna by " + std::format("{}", amount) : "Alter persona spell has no effect on " + Name(a));
		});
		G("Alter_Virginity", [](C& c) {  // G 9025: virgin again, the sex training and counters that came with it are gone
			auto* a = FormActor(c, 0);
			if (!a) {
				return;
			}
			for (const char* f : { "DOMVirginVaginal", "DOMVirginAnal", "DOMVirginOral", "DOMVirginSame", "DOMVirginGangbang" }) {
				Registry::SetRank(a, f, 0);
			}
			for (const char* f : { "DOMTrainVaginal", "DOMTrainAnal", "DOMTrainOral", "DOMTrainSex", "DOMNbSex", "DOMNbSexForMoney", "DOMNbSexWithOthers", "DOMNbRape",
					 "DOMNbOrgasm", "DOMVirginGangbang" }) {
				Util::SetFactionRank(a, Forms::Get<RE::TESFaction>(f), 0);
			}
			CoD::Notify(Name(a) + "'s cheeks went red for a short while");
		});
		G("EraseMemoryActor", [](C& c) {  // G 9094
			auto* a = FormActor(c, 0);
			if (!a) {
				return;
			}
			for (const char* f : { "DOMTrainFear", "DOMTrainRespect", "DOMTrainAnger", "DOMTrainSubmission", "DOMTrainHumiliation", "DOMTrainResignation", "DOMTrainPose",
					 "DOMTrainCombat", "DOMTrainHouse", "DOMTrainWorking", "DOMTraumaInDays", "DOMTraumaInMonths", "DOMTraumaInYears", "DOMEnslavedInDays",
					 "DOMEnslavedInMonths", "DOMEnslavedInYears" }) {
				Registry::Remove(a, f);
			}
			for (const char* f : kCounters) {
				if (std::string_view(f) != "DOMNbDrug" && std::string_view(f) != "DOMNbRape" && std::string_view(f) != "DOMNbSex" &&
					std::string_view(f) != "DOMNbSexForMoney" && std::string_view(f) != "DOMNbSexWithOthers" && std::string_view(f) != "DOMNbOrgasm") {
					Registry::Remove(a, f);  // G 9116-9142: every counter but the sexual ones
				}
			}
			logger::info("rest: memory of {} {:08X} erased (training and counters)", Name(a), a->GetFormID());
		});

		// --- the training of free NPCs (G 4767-4793, 7900-8035, 8472-8943, 9145), Home Sweet Home's interface ---
		G("DTrainer", [](C& c) { c.Return(DSkill(FormActor(c, 0), "DOMSkillEnforcer")); });
		G("DMaster", [](C& c) { c.Return(DSkill(FormActor(c, 0), "DOMSkillDeceiver")); });
		for (const auto& d : kDTerms) {
			Shim::On("DOM_Generator", d.fn, [facet = d.facet](C& c) { c.Return(DStep(c.Arg<float>(0), c.Arg<float>(1), FormActor(c, 2), facet)); });
		}
		G("TrainActorNPC", [](C& c) {
			c.Return(static_cast<std::int32_t>(
				TrainActorNPC(c.Arg<float>(0), c.Arg<std::int32_t>(1), FormActor(c, 2), FormActor(c, 3), FormActor(c, 4), IgnoreArg(c, 5))));
		});
		G("TrainMasters", [](C& c) { TrainMasters(FormActor(c, 0), FormActor(c, 1)); });
		G("TrainActorSubmissionOnHit", [](C& c) { c.Return(static_cast<std::int32_t>(TrainOnHit(FormActor(c, 0), c.Arg<float>(1), "DOMTrainSubmission", "humility", true))); });
		G("TrainActorResignationOnHit", [](C& c) { c.Return(static_cast<std::int32_t>(TrainOnHit(FormActor(c, 0), c.Arg<float>(1), "DOMTrainResignation", "prudent", false))); });
		G("TrainActorHumiliationOnHit", [](C& c) { c.Return(static_cast<std::int32_t>(TrainOnHit(FormActor(c, 0), c.Arg<float>(1), "DOMTrainHumiliation", "naivety", false))); });
		G("SetNPCDefaultStat", [](C& c) {
			if (auto* f = c.Arg<RE::TESFaction*>(1); f && FormActor(c, 0) && !Registry::In(FormActor(c, 0), f)) {
				Registry::SetRank(FormActor(c, 0), f, 0);
			}
		});
		G("SetNPCDefaultTraining", [](C& c) { SetNpcDefaultTraining(FormActor(c, 0)); });
		G("Alter_Training", [](C& c) {  // G 9145 (DOMMagicSubjugationEffect on an NPC; a captive's is A 17649)
			auto*       a = FormActor(c, 0);
			const float amount0 = c.Arg<float>(1);
			if (!a) {
				return;
			}
			if (auto* m = Mind::Find(a)) {
				m->TrainAll(amount0);
				return;
			}
			const auto t = Traits(a);
			float      amount = amount0 * (1.3f - t[6] / 100.0f);  // willpower
			amount *= 1.5f - t[11] / 100.0f;                        // smartness
			SetNpcDefaultTraining(a);
			TrainActorNPC(amount / 10.0f, 5, a, nullptr, nullptr, {});
			for (const char* f : { "DOMNbShock", "DOMNbPraise", "DOMNbPain", "DOMNbToldoff" }) {
				IncrementRank(a, f);
			}
			const float mag = Registry::In(a, "DOMTrainSubmission") ? RankF(a, "DOMTrainSubmission") : 0.0f;
			CoD::Notify(Name(a) + (mag < 34.0f ? " looks down for a short while" : mag < 70.0f ? " looks down for a while" : mag < 100.0f ? " looks down in submission" :
			                                                                                                                                  " looks down in total submission"));
		});
		G("Zombie_Persona", [](C& c) {  // G 8944: the mind fades, the body stays
			auto*       a = FormActor(c, 0);
			const float amount = c.Arg<float>(1);
			if (!a) {
				return;
			}
			AlterTraits(a, amount, { { 0, -1.0f }, { 1, -1.0f }, { 2, -1.0f }, { 3, -1.0f }, { 4, -1.0f }, { 5, -1.0f }, { 10, -1.0f }, { 6, -1.0f }, { 11, -1.0f },
									   { 8, 1.0f }, { 7, 1.0f }, { 9, 1.0f } });
			CoD::Notify(Name(a) + "'s eyes blink for a short while");
			CoD::Notify(amount > 0.0f ? "Boosting " + Name(a) + "'s personna by " + std::format("{}", amount) :
			            amount < 0.0f ? "Shrinking " + Name(a) + "'s personna by " + std::format("{}", amount) : "Alter persona spell has no effect on " + Name(a));
		});
		G("IsWillingToHaveSexWith", [](C& c) {  // G 8076: CoreFamily's answer (DOM_Keys.DOMDoNPCSlaveMenu, DOM_Core)
			c.Return(static_cast<std::int32_t>(CoreFamily::WillingToHaveSex(FormActor(c, 0), ScriptActor(c, 1))));
		});

		// --- the generator's own set-up and debug prints: Personality / Mind read the tables natively at data load ---
		for (const char* fn : { "Initialize", "FillCounterFactionsList", "FillFactionsList", "FillHEXACOFactionsList", "FillTrainingFactionsList", "FillVirginFactionsList",
				 "ReadFactions", "ReadDescriptionsFile", "ReadTraitBonusFile", "WriteDescriptionsFile", "WriteTraitBonusFile", "SetDescriptionsFileIntValue",
				 "PrintHEXACOResults", "PrintHexacoTable", "PrintTraining", "PrintTraits", "LogInfo", "LogTrace" }) {
			Shim::Quiet("DOM_Generator", fn);
		}
		// the JSON / faction helpers of ReadJSON / WriteJSON / GetTrainingStatsRead (G 5691-6700): Personality reads the
		// actor's file at capture; these had no other caller
		for (const char* fn : { "GetAnalTraining", "GetAngerTraining", "GetCombatTraining", "GetFearTraining", "GetHouseTraining", "GetHumiliationTraining",
				 "GetOralTraining", "GetPoseTraining", "GetResignationTraining", "GetRespectTraining", "GetSubmissionTraining", "GetVaginalTraining", "GetWorkTraining",
				 "GetTrainingDate", "GetTrainingFloat", "GetTrainingInt", "GetFactionFromJSONDateValue", "GetFactionFromJSONFloatValue", "GetFactionFromJSONIntValue",
				 "GetFactionOrJSONDateValue", "GetFactionOrJSONFloatValue", "GetFactionOrJSONIntValue", "SetFactionOrJSONFloatValue", "SetJSONDateValueFromFaction",
				 "SetJSONFloatValueFromFaction", "SetJSONIntValueFromFaction", "GetTrainingStatsForcedRead", "GetTrainingStatsFromFactions", "GetTrainingStatsRead" }) {
			Shim::Quiet("DOM_Generator", fn);
		}
	}
}
