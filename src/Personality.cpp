#include "Personality.h"

#include "Forms.h"
#include "PersonalityData.h"
#include "Registry.h"
#include "Settings.h"
#include "Shim.h"

#include <bit>
#include <random>

// Papyrus float arithmetic: every operation a separate IEEE single operation in source order. CommonLib builds itself
// with /fp:contract; never let a multiply-add fuse here.
#pragma fp_contract(off)
#pragma float_control(precise, on)

// Line numbers in the comments are DOM_Generator.psc of Diary of Mine 8.5.6f unless another script is named.
namespace CoD::Personality
{
	namespace
	{
		constexpr std::uint32_t kRecord = 'PGEN';
		constexpr std::uint32_t kVersion = 1;

		std::recursive_mutex g_lock;      // one generation at a time (contract 2.4); recursive: facets call GetNPCTraits
		std::int32_t         g_seed{ 0 };  // DOM_Generator.seed (4617): one stream for the whole game, saved

		struct Last  // what the generation in progress did, for its log line
		{
			std::optional<std::int32_t> offset;  // DOMRandomSeed used
			std::int32_t                seed{ 0 };
			const char*                 source{ "generated" };
		} g_last;

		// =========================================================================================== random numbers

		constexpr std::int32_t ModMin(std::int32_t a_value) { return a_value == std::numeric_limits<std::int32_t>::min() ? 0 : a_value; }

		// RandomUniform (4651): imul 1103515245, iadd 12345, imod 0x80000000 (only turns INT32_MIN into 0), |seed / 2^31|
		float Uniform(std::int32_t& a_seed)
		{
			a_seed = ModMin(static_cast<std::int32_t>(0x41C64E6Du * static_cast<std::uint32_t>(a_seed) + 12345u));
			const float r = static_cast<float>(a_seed) / 2147483648.0f;
			return std::fabs(r);
		}

		float Three(std::int32_t& a_seed)  // (RandomUniform()+RandomUniform()+RandomUniform()), left to right, float32
		{
			float r = Uniform(a_seed);
			r = r + Uniform(a_seed);
			r = r + Uniform(a_seed);
			return r;
		}

		float Random3N(std::int32_t& a_seed, bool a_flat)  // 4626
		{
			if (a_flat) {
				float r = Uniform(a_seed);
				r = 102.0f * r;
				return r - 1.0f;
			}
			float r = Three(a_seed);
			r = 34.0f * r;
			return r - 1.0f;
		}

		float Random3P(float a_x)  // Random3P / Random3Bonus: sum / 3.0 * 2.0 * x
		{
			float r = Three(g_seed);
			r = r / 3.0f;
			r = r * 2.0f;
			return r * a_x;
		}

		// Random3{Gender,Race,Age,Job,Class,Place}Bonus: the setting is read after the three draws
		float Random3Scaled(float a_x, std::string_view a_setting)
		{
			const float r = Random3P(a_x);
			return r * static_cast<float>(Settings::Num(a_setting));
		}

		float Uniform() { return Uniform(g_seed); }
		float Random3N() { return Random3N(g_seed, Settings::Bool("RandomFlat")); }

		// GetTraitsGenerated 5526-5551: the seed of a generation
		std::int32_t SeedFor(std::int32_t a_local, std::optional<std::int32_t> a_offset)
		{
			const auto formID = a_offset ? static_cast<std::uint32_t>(*a_offset) + static_cast<std::uint32_t>(a_local) : static_cast<std::uint32_t>(a_local);
			return ModMin(static_cast<std::int32_t>(0x10A1u * (formID + 0x44u) + 0x3C6EF35Fu));
		}

		// Utility.RandomFloat / RandomInt: the engine generator, not seeded, not reproducible
		std::mt19937& Engine()
		{
			static std::mt19937 engine{ std::random_device{}() };
			return engine;
		}
		float EngineFloat() { return std::uniform_real_distribution<float>(0.0f, 1.0f)(Engine()); }
		int   EngineInt(int a_min, int a_max) { return std::uniform_int_distribution<int>(a_min, a_max)(Engine()); }

		// =========================================================================================== forms

		struct Job
		{
			std::vector<RE::TESFaction*> factions;
			int                          rank{ 0 };
			bool                         vampire{ false };  // rank 19: IsVampire(akRef, "")
		};

		struct Bound
		{
			RE::TESFaction* hasPersonality{}, *randomSeed{}, *potentialSlaver{}, *actorFaction{}, *moodInLove{}, *moodLoyal{};
			RE::TESFaction* trainSubmission{}, *trainFear{}, *trainHumiliation{}, *trainAnger{}, *trainResignation{}, *trainRespect{};
			RE::TESFaction* trainPose{}, *trainOral{}, *trainVaginal{}, *trainAnal{}, *trainCombat{}, *trainHouse{}, *trainWorking{};
			RE::TESFaction* traumaDays{}, *traumaMonths{}, *traumaYears{}, *enslavedDays{}, *enslavedMonths{}, *enslavedYears{};
			RE::TESFaction* nbSex{}, *nbRape{};
			RE::TESFaction* placeOrigin{}, *jobOrigin{}, *employerOrigin{}, *trainerOrigin{}, *classOrigin{};
			std::array<RE::TESFaction*, 12> traits{};      // DOMListHEXACOFactions order (FillHEXACOFactionsList:473)
			std::array<RE::TESFaction*, 5>  virgin{};      // DOMListVirginFactions: vaginal, gangbang, anal, oral, same
			std::array<RE::TESFaction*, 8>  hiddenKink{};  // DOM_Core.DOMHiddenKink0..7
			std::array<RE::TESFaction*, 8>  knownKink{};   // DOM_Core.DOMKnownKink0..7
			std::array<RE::TESFaction*, 28> training{};    // DOMListTrainingFactions (FillTrainingFactionsList:493)
			std::vector<RE::TESFaction*>    counters;      // DOMListCounterFactions (FillCounterFactionsList:541), 35
			RE::TESFaction*         vampireFaction{};
			RE::BGSKeyword*         vampireKeyword{}, *typeAnimal{}, *typeCreature{}, *typeUndead{};
			RE::TESRace*            elderRace{};
			RE::BGSAssociationType* spouse{}, *courting{};
			std::vector<std::pair<RE::TESFaction*, int>> places;     // GetPlaceOfOriginIndex order
			std::vector<Job>                             jobs;       // GetJobOfOriginIndex order
			std::vector<Job>                             employers;  // GetEmployerOfOriginIndex order
			std::vector<RE::TESFaction*>                 trainers;   // GetTrainerOfOriginIndex: rank = position + 1
		} g_f;

		RE::TESFaction* Gen(std::string_view a_property) { return Forms::PropAs<RE::TESFaction>("DOM_Generator", a_property); }
		RE::TESFaction* Core(std::string_view a_property) { return Forms::PropAs<RE::TESFaction>("DOM_Core", a_property); }

		RE::TESFaction* Soft(RE::FormID a_id, std::string_view a_plugin)
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			return data && data->LookupModByName(a_plugin) ? data->LookupForm<RE::TESFaction>(a_id, a_plugin) : nullptr;
		}

		bool HasMod(std::string_view a_plugin)
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			return data && data->LookupModByName(a_plugin);
		}

		void BindForms()
		{
			auto& f = g_f;
			f.hasPersonality = Gen("DOMHasPersonality");
			f.randomSeed = Gen("DOMRandomSeed");
			f.potentialSlaver = Gen("DOMPotentialSlaverFaction");
			f.actorFaction = Core("DOMActorFaction");
			f.moodInLove = Gen("DOMMoodInlove");
			f.moodLoyal = Gen("DOMMoodLoyal");
			f.trainSubmission = Gen("DOMTrainSubmission");
			f.trainFear = Gen("DOMTrainFear");
			f.trainHumiliation = Gen("DOMTrainHumiliation");
			f.trainAnger = Gen("DOMTrainAnger");
			f.trainResignation = Gen("DOMTrainResignation");
			f.trainRespect = Gen("DOMTrainRespect");
			f.trainPose = Gen("DOMTrainPose");
			f.trainOral = Gen("DOMTrainOral");
			f.trainVaginal = Gen("DOMTrainVaginal");
			f.trainAnal = Gen("DOMTrainAnal");
			f.trainCombat = Gen("DOMTrainCombat");
			f.trainHouse = Gen("DOMTrainHouse");
			f.trainWorking = Gen("DOMTrainWorking");
			f.traumaDays = Gen("DOMTraumaInDays");
			f.traumaMonths = Gen("DOMTraumaInMonths");
			f.traumaYears = Gen("DOMTraumaInYears");
			f.enslavedDays = Gen("DOMEnslavedInDays");
			f.enslavedMonths = Gen("DOMEnslavedInMonths");
			f.enslavedYears = Gen("DOMEnslavedInYears");
			f.nbSex = Gen("DOMNbSex");
			f.nbRape = Gen("DOMNbRape");
			f.placeOrigin = Gen("DOMPlaceOriginFaction");
			f.jobOrigin = Gen("DOMJobOriginFaction");
			f.employerOrigin = Gen("DOMEmployerOriginFaction");
			f.trainerOrigin = Gen("DOMTrainerOriginFaction");
			f.classOrigin = Forms::PropAs<RE::TESFaction>("DOM_Diary", "DOMClassOriginFaction");

			static constexpr std::array<const char*, 12> traits{ "DOMTraitHonesty", "DOMTraitEmotionality", "DOMTraitExtraversion", "DOMTraitAgreeableness",
				"DOMTraitConscientiousness", "DOMTraitOpenness", "DOMFacetWilfulness", "DOMFacetToughness", "DOMFacetSensuality", "DOMFacetSubmissivity",
				"DOMFacetBoldness", "DOMFacetSmartness" };
			for (std::size_t i = 0; i < traits.size(); ++i) {
				f.traits[i] = Gen(traits[i]);
			}
			static constexpr std::array<const char*, 5> virgin{ "DOMVirginVaginal", "DOMVirginGangbang", "DOMVirginAnal", "DOMVirginOral", "DOMVirginSame" };
			for (std::size_t i = 0; i < virgin.size(); ++i) {
				f.virgin[i] = Gen(virgin[i]);
			}
			for (std::size_t i = 0; i < 8; ++i) {
				f.hiddenKink[i] = Core(std::format("DOMHiddenKink{}", i));
				f.knownKink[i] = Core(std::format("DOMKnownKink{}", i));
			}
			static constexpr std::array<const char*, 28> training{ "DOMTrainSubmission", "DOMTrainFear", "DOMTrainHumiliation", "DOMTrainAnger",
				"DOMTrainResignation", "DOMTrainRespect", "DOMLoveDesire", "DOMLoyalWorship", "DOMLoveFascination", "DOMLoyalAbsolution", "DOMLoyalDevotion",
				"DOMLoveAdmiration", "DOMSkillEnforcer", "DOMSkillPersuader", "DOMSkillDepraver", "DOMSkillPredator", "DOMSkillSlaver", "DOMSkillDeceiver",
				"DOMTrainVaginal", "DOMTrainSex", "DOMTrainAnal", "DOMTrainOral", "DOMTrainPose", "DOMTrainHouse", "DOMTrainWorking", "DOMTrainCombat",
				"DOMTraumaInDays", "DOMEnslavedInDays" };
			for (std::size_t i = 0; i < training.size(); ++i) {
				f.training[i] = Gen(training[i]);
			}
			static constexpr std::array<const char*, 35> counters{ "DOMNbPain", "DOMNbToldoff", "DOMNbPraise", "DOMNbComfort", "DOMNbInsult", "DOMNbFlatter",
				"DOMNbThreat", "DOMNbPromise", "DOMNbBondage", "DOMNbShame", "DOMNbDrug", "DOMNbRape", "DOMNbSex", "DOMNbSexForMoney", "DOMNbSexWithOthers",
				"DOMNbOrgasm", "DOMNbSexualExperiences", "DOMNbKinkTrigger", "DOMNbChatFeelings", "DOMNbChatPersonality", "DOMNbShock", "DOMNbBroken",
				"DOMNbBrainWashed", "DOMNbTrainee", "DOMNbTrainer", "DOMNbRecruitedSlavers", "DOMNbWhoredSlaves", "DOMNbRansomedSlaves", "DOMNbCapturedSlaves",
				"DOMNbBrokenSlaves", "DOMNbRapedSlaves", "DOMNbSoldSlaves", "DOMNbPlayerFling", "DOMNbPlayerChat", "DOMNbBoughtSlaves" };
			f.counters.clear();
			for (const auto* name : counters) {
				f.counters.push_back(Gen(name));
			}

			f.vampireFaction = Gen("VampireFaction");
			f.vampireKeyword = Forms::PropAs<RE::BGSKeyword>("DOM_Core", "Vampire");
			f.typeAnimal = Forms::PropAs<RE::BGSKeyword>("DOM_Core", "ActorTypeAnimal");
			f.typeCreature = Forms::PropAs<RE::BGSKeyword>("DOM_Core", "ActorTypeCreature");
			f.typeUndead = Forms::PropAs<RE::BGSKeyword>("DOM_Core", "ActorTypeUndead");
			f.elderRace = Forms::PropAs<RE::TESRace>("DOM_Generator", "ElderRace");
			f.spouse = Forms::PropAs<RE::BGSAssociationType>("DOM_Core", "pSpouse");
			f.courting = Forms::PropAs<RE::BGSAssociationType>("DOM_Core", "pCourting");

			// GetPlaceOfOriginIndex 9555: towns, cities, farms, mills, mines, strongholds, Dragonborn, Dawnguard,
			// Beyond Skyrim Bruma (ReadFactions:430, soft), holds - first match wins
			f.places.clear();
			const auto place = [&](RE::TESFaction* a_faction, int a_rank) { f.places.emplace_back(a_faction, a_rank); };
			static constexpr std::pair<const char*, int> towns[]{ { "TownDarkwaterCrossingFaction", 21 }, { "TownKynesgroveFaction", 22 },
				{ "TownHelgenFaction", 23 }, { "TownDragonBridgeFaction", 24 }, { "TownStonehillsFaction", 25 }, { "TownAngasMillFaction", 26 },
				{ "TownKarthwastenFaction", 27 }, { "TownOldHroldanFaction", 28 }, { "TownIvarsteadFaction", 29 }, { "TownShorsStoneFaction", 30 },
				{ "TownRiverwoodFaction", 31 }, { "TownRoriksteadFaction", 32 }, { "CollegeofWinterholdFaction", 33 }, { "TownWindhelmFaction", 15 },
				{ "TownFalkreathFaction", 2 }, { "TownSolitudeFaction", 16 }, { "TownMorthalFaction", 17 }, { "TownDawnstarFaction", 18 },
				{ "TownMarkarthFaction", 19 }, { "TownRiftenFaction", 20 }, { "TownWhiterunFaction", 8 }, { "TownWinterholdFaction", 9 },
				{ "TownLoreiusFarmFaction", 34 }, { "TownBarleydarkFarmFaction", 35 }, { "TownSalviusFarmFaction", 36 }, { "TownGoldenglowEstateFaction", 37 },
				{ "TownMerryfairFarmFaction", 38 }, { "TownSarethiFarmFaction", 39 }, { "TownSnowShodFarmFaction", 40 }, { "TownHalfMoonMillFaction", 41 },
				{ "TownIrontreeMillFaction", 42 }, { "TownHeartwoodMillFaction", 43 }, { "TownCidhnaMinePrisonerFaction", 44 },
				{ "TownKolskeggrMineFaction", 45 }, { "TownLeftHandMineFaction", 46 }, { "TownSoljundsSinkholeFaction", 47 }, { "TownNarzulburFaction", 48 },
				{ "TownDushnikhYalFaction", 49 }, { "TownMorKhazgurFaction", 50 }, { "TownLargashburFaction", 51 }, { "DLC2CrimeRavenRockFaction", 52 },
				{ "DLC2SkaalVillageCitizenFaction", 53 }, { "DLC1VampireCrimeFaction", 54 }, { "DLC1VampireCompanionFaction", 54 },
				{ "DLC1SeranaCrimeFaction", 54 } };
			for (const auto& [name, rank] : towns) {
				place(Gen(name), rank);
			}
			static constexpr std::pair<RE::FormID, int> bruma[]{ { 0x06EDFA, 55 }, { 0x0F0FEA, 56 }, { 0x001D6C, 57 }, { 0x0F0FE9, 58 }, { 0x061B5D, 59 },
				{ 0x003A04, 60 }, { 0x0F0F65, 61 }, { 0x0F0F64, 62 }, { 0x06DA2E, 63 }, { 0x0F0F68, 64 }, { 0x0F0F60, 65 }, { 0x0F0F66, 66 }, { 0x06EDF9, 67 },
				{ 0x0F0F67, 68 }, { 0x0F0F69, 69 } };
			for (const auto& [id, rank] : bruma) {
				place(Soft(id, "BSHeartland.esm"), rank);
			}
			static constexpr const char* holds[]{ "CrimeFactionEastmarch", "CrimeFactionFalkreath", "CrimeFactionHaafingar", "CrimeFactionHjaalmarch",
				"CrimeFactionPale", "CrimeFactionReach", "CrimeFactionRift", "CrimeFactionWhiterun", "CrimeFactionWinterhold", "CrimeFactionOrcs",
				"CrimeFactionCidhnaMine", "CrimeFactionGreybeard", "CrimeFactionImperial", "CrimeFactionKhajiitCaravans" };
			for (std::size_t i = 0; i < std::size(holds); ++i) {
				place(Gen(holds[i]), static_cast<int>(i) + 1);
			}

			// GetJobOfOriginIndex 9310 (soft factions: DOM_Core.Initialize 1464-1737, DOM_ZAZ 224)
			f.jobs.clear();
			const auto job = [&](std::initializer_list<RE::TESFaction*> a_factions, int a_rank) { f.jobs.push_back({ a_factions, a_rank, false }); };
			static constexpr std::pair<const char*, int> jobs1[]{ { "JobJarlFaction", 1 }, { "GovRuling", 2 }, { "GovExiled", 3 }, { "BanditFaction", 4 },
				{ "ForswornFaction", 5 } };
			for (const auto& [name, rank] : jobs1) {
				job({ Gen(name) }, rank);
			}
			job({ Gen("CWImperialFaction"), Gen("CWImperialFactionNPC") }, 6);
			job({ Gen("CWSonsFaction"), Gen("CWSonsFactionNPC"), Gen("CrimeFactionSons") }, 7);
			job({ Gen("DarkBrotherhoodFaction") }, 8);
			job({ Gen("ThievesGuildFaction"), Gen("CrimeFactionThievesGuild") }, 9);
			static constexpr std::pair<const char*, int> jobs2[]{ { "CompanionsFaction", 10 }, { "WerewolfFaction", 11 }, { "SilverHandFaction", 12 },
				{ "BladesFaction", 13 }, { "VigilantOfStendarrFaction", 14 }, { "ArenaFaction", 15 }, { "ThalmorFaction", 16 }, { "NecromancerFaction", 17 },
				{ "WarlockFaction", 18 } };
			for (const auto& [name, rank] : jobs2) {
				job({ Gen(name) }, rank);
			}
			f.jobs.push_back({ {}, 19, true });
			static constexpr std::pair<const char*, int> jobs3[]{ { "JobCourtWizardFaction", 20 }, { "JobJusticiar", 21 }, { "JobPriestFaction", 22 },
				{ "JobOrcWiseWomanFaction", 23 }, { "JobStewardFaction", 24 }, { "JobBardFaction", 25 }, { "JobJewelerFaction", 26 },
				{ "JobApothecaryFaction", 27 }, { "JobTailorFaction", 28 }, { "JobMerchantFaction", 29 }, { "CaravanMerchant", 30 },
				{ "JobFletcherFaction", 31 }, { "JobBlacksmithFaction", 32 }, { "JobFarmerFaction", 33 }, { "HunterFaction", 34 },
				{ "JobLumberjackFaction", 35 }, { "JobMinerFaction", 36 }, { "GuardDialogueFaction", 37 }, { "FavorJobsBeggarsFaction", 38 },
				{ "JobFenceFaction", 39 }, { "JobInnkeeperFaction", 40 }, { "JobInnServer", 41 }, { "PlayerHousecarlFaction", 42 }, { "HagravenFaction", 49 } };
			for (const auto& [name, rank] : jobs3) {
				job({ Gen(name) }, rank);
			}
			const bool wenches = HasMod("Immersive Wenches.esp");
			const bool judgement = wenches && HasMod("Judgment Wenches.esp");
			job({ wenches ? Soft(0x0218F2, "Immersive Wenches.esp") : nullptr, judgement ? Soft(0x000A12, "Judgment Wenches.esp") : nullptr,
					judgement ? Soft(0x000A05, "Judgment Wenches.esp") : nullptr },
				50);
			job({ wenches ? Soft(0x024FCE, "Immersive Wenches.esp") : nullptr }, 51);
			job({ wenches ? Soft(0x031918, "Immersive Wenches.esp") : nullptr }, 52);
			job({ Core("DLC1ThrallFaction") }, 60);
			job({ Soft(0x0048E2, "PAH_AndYouGetASlave.esp") }, 61);
			job({ Soft(0x0EBC66, "HydraSlaveFaction.esp") }, 62);
			// DOM_Core:1712-1720. DoM bug, fixed: the second branch tested HydraSlaveFaction.esp but loaded from
			// "MoreBanditCamps - SexSlaves.esp"; here it tests the plugin it loads from
			const char* bandits = HasMod("SexSlavesForVanillaBandits.esp")  ? "SexSlavesForVanillaBandits.esp" :
			                      HasMod("MoreBanditCamps - SexSlaves.esp") ? "MoreBanditCamps - SexSlaves.esp" :
			                                                                  nullptr;
			job({ bandits ? Soft(0xD65, bandits) : nullptr }, 63);
			job({ bandits ? Soft(0xD6B, bandits) : nullptr }, 64);
			job({ Soft(0x0096AE, "ZaZAnimationPack.esm"), Gen("DOMNotPlayerSlaveFaction") }, 65);
			job({ Soft(0x0096B0, "ZaZAnimationPack.esm"), Gen("DOMNotPlayerSlaverFaction") }, 66);

			// GetEmployerOfOriginIndex 9444
			f.employers.clear();
			f.employers.push_back({ { Gen("DawnstarWhiteHallFaction") }, 1 });
			f.employers.push_back({ { Gen("FalkreathJarlsLonghouseFaction") }, 2 });
			f.employers.push_back({ { Gen("MarkarthCastleServantsFaction"), Gen("MarkarthKeepFaction") }, 3 });
			f.employers.push_back({ { Gen("MorthalLonghouseFaction") }, 4 });
			f.employers.push_back({ { Gen("RiftenMistveilKeepFaction") }, 5 });
			f.employers.push_back({ { Gen("SolitudeBluePalaceFaction"), Gen("SolitudeBluePalaceServants") }, 6 });
			f.employers.push_back({ { Gen("WhiterunDragonsreachServants") }, 7 });
			f.employers.push_back({ { Gen("WindhelmPalace") }, 8 });
			f.employers.push_back({ { Gen("WinterholdJarlFaction") }, 9 });

			// GetTrainerOfOriginIndex 9477
			static constexpr const char* trainers[]{ "JobTrainerAlterationFaction", "JobTrainerConjurationFaction", "JobTrainerDestructionFaction",
				"JobTrainerIllusionFaction", "JobTrainerRestorationFaction", "JobTrainerEnchantingFaction", "JobTrainerAlchemyFaction",
				"JobTrainerSpeechcraftFaction", "JobTrainerSmithingFaction", "JobTrainerOneHandedFaction", "JobTrainerTwoHandedFaction",
				"JobTrainerBlockFaction", "JobTrainerHeavyArmorFaction", "JobTrainerLightArmorFaction", "JobTrainerMarksmanFaction", "JobTrainerSneakFaction",
				"JobTrainerLockpickingFaction", "JobTrainerPickpocketFaction" };
			f.trainers.clear();
			for (const auto* name : trainers) {
				f.trainers.push_back(Gen(name));
			}
		}

		// =========================================================================================== factions

		// Diary of Mine's own factions live in the registry (the sheet); GetFactionRank / IsInFaction / SetFactionRank /
		// RemoveFromFaction map to Rank / In / SetRank / Remove there.
		int  Raw(RE::Actor* a_actor, RE::TESFaction* a_faction) { return Registry::Rank(a_actor, a_faction); }
		bool Member(RE::Actor* a_actor, RE::TESFaction* a_faction) { return a_faction && Registry::In(a_actor, a_faction); }
		void Set(RE::Actor* a_actor, RE::TESFaction* a_faction, int a_rank) { Registry::SetRank(a_actor, a_faction, a_rank); }
		void Drop(RE::Actor* a_actor, RE::TESFaction* a_faction) { Registry::Remove(a_actor, a_faction); }

		// game factions (vanilla, DLC, other mods): what the actor really has
		bool Live(RE::Actor* a_actor, RE::TESFaction* a_faction) { return a_faction && Forms::InFaction(a_actor, a_faction); }

		void UtilSet(RE::Actor* a_actor, RE::TESFaction* a_faction, int a_rank)  // DOM_Util.SetFactionRank:418
		{
			if (!a_faction) {
				return;
			}
			if (a_rank > 127) {
				Set(a_actor, a_faction, 127);
			} else if (a_rank > 0) {
				Set(a_actor, a_faction, a_rank);
			} else if (Member(a_actor, a_faction)) {
				Drop(a_actor, a_faction);
			}
		}

		float UtilRankFloat(RE::Actor* a_actor, RE::TESFaction* a_faction)  // DOM_Util.GetFactionRankFloat:407
		{
			if (!Member(a_actor, a_faction)) {
				return 0.0f;
			}
			const float x = static_cast<float>(Raw(a_actor, a_faction));
			return x < 0.0f ? 256.0f + x : x;
		}

		// DOMRandomSeed keeps -128..127. Any value stored for it counts as membership (Q2: the registry keeps negative
		// ranks; only a live rank of -1, "removed", is not one), so an NPC keeps its seed for good.
		std::optional<std::int32_t> SeedOffset(RE::Actor* a_actor)
		{
			if (!g_f.randomSeed) {
				return std::nullopt;
			}
			if (const auto* person = Registry::Find(a_actor)) {
				if (const auto it = person->ranks.find(g_f.randomSeed->GetFormID()); it != person->ranks.end()) {
					return it->second;
				}
				if (!Registry::Projected(g_f.randomSeed)) {
					return std::nullopt;
				}
			}
			const auto live = Forms::FactionRank(a_actor, g_f.randomSeed);
			if (live && *live != -1) {
				return *live;
			}
			return std::nullopt;
		}

		// =========================================================================================== actor helpers

		// Q1: Papyrus GetLeveledActorBase() is the actor's own base object - for a leveled actor the temporary base
		// the engine built from the template (FF id). In CommonLib that is Actor::GetActorBase() (the reference's
		// base object); Actor::GetTemplateBase() is ExtraLeveledCreature's template, which the old port used.
		RE::TESNPC* Base(RE::Actor* a_actor) { return a_actor ? a_actor->GetActorBase() : nullptr; }

		RE::Actor* Player() { return RE::PlayerCharacter::GetSingleton(); }

		int Sex(RE::Actor* a_actor)
		{
			auto* base = Base(a_actor);
			return base ? static_cast<int>(base->GetSex()) : -1;
		}

		std::string Name(RE::Actor* a_actor)  // GetDisplayName(), the base's name when that is ""
		{
			if (!a_actor) {
				return {};
			}
			std::string name = a_actor->GetDisplayFullName() ? a_actor->GetDisplayFullName() : "";
			if (name.empty()) {
				if (auto* base = Base(a_actor)) {
					name = base->GetName();
				}
			}
			return name;
		}

		bool HasKeyword(RE::Actor* a_actor, RE::BGSKeyword* a_keyword) { return a_actor && a_keyword && a_actor->HasKeyword(a_keyword); }

		// Actor.HasAssociation(type) with no other actor: the base takes part in a relationship of that type
		bool HasAssociation(RE::Actor* a_actor, RE::BGSAssociationType* a_type)
		{
			auto* npc = Base(a_actor);
			if (!npc || !a_type || !npc->relationships) {
				return false;
			}
			for (const auto* rel : *npc->relationships) {
				if (rel && rel->assocType == a_type && (rel->npc1 == npc || rel->npc2 == npc)) {
					return true;
				}
			}
			return false;
		}

		bool HasFamilyRelationship(RE::Actor* a_actor)  // Actor.HasFamilyRelationship()
		{
			auto* npc = Base(a_actor);
			if (!npc || !npc->relationships) {
				return false;
			}
			for (const auto* rel : *npc->relationships) {
				if (rel && rel->assocType && rel->assocType->flags.all(RE::BGSAssociationType::FLAGS::kFamily) && (rel->npc1 == npc || rel->npc2 == npc)) {
					return true;
				}
			}
			return false;
		}

		// Actor.GetRelationshipRank(other): 4 lover .. -4 archnemesis, 0 without a relationship
		int RelationshipRank(RE::Actor* a_actor, RE::Actor* a_other)
		{
			auto* a = Base(a_actor);
			auto* b = Base(a_other);
			if (!a || !b) {
				return 0;
			}
			auto* rel = RE::BGSRelationship::GetRelationship(a, b);
			return rel ? 4 - static_cast<int>(rel->level.get()) : 0;
		}

		// =========================================================================================== race predicates

		std::string RaceString(RE::Actor* a_actor)  // GetRaceString 7238
		{
			auto* base = Base(a_actor);
			auto* race = base ? base->GetRace() : nullptr;
			if (!race) {
				return {};
			}
			return std::string(race->GetName()) + " " + race->GetFormEditorID();
		}

		RE::TESRace* NormalRace(RE::TESRace* a_race)  // GetNormalRace 7223
		{
			if (!a_race || !g_f.vampireKeyword || !a_race->HasKeyword(g_f.vampireKeyword)) {
				return a_race;
			}
			const auto& t = Data::Get();
			for (std::size_t i = 0; i < t.raceVampireForms.size(); ++i) {
				if (t.raceVampireForms[i] && a_race == t.raceVampireForms[i]) {
					return i < t.raceForms.size() ? t.raceForms[i] : nullptr;
				}
			}
			return a_race;
		}

		RE::TESRace* VampireRace(RE::TESRace* a_race)  // GetRaceVampire 7208
		{
			if (!a_race || (g_f.vampireKeyword && a_race->HasKeyword(g_f.vampireKeyword))) {
				return a_race;
			}
			const auto& t = Data::Get();
			for (std::size_t i = 0; i < t.raceForms.size(); ++i) {
				if (t.raceForms[i] && a_race == t.raceForms[i]) {
					return i < t.raceVampireForms.size() ? t.raceVampireForms[i] : nullptr;
				}
			}
			return a_race;
		}

		bool SameRace(RE::TESRace* a_left, RE::TESRace* a_right) { return a_left && a_right && a_left == a_right; }  // IsSameRace 7320

		bool IsYoungAdult(RE::Actor* a_actor, std::string a_race)  // 7330; YoungAdultFaction is never assigned (None)
		{
			if (a_race.empty()) {
				a_race = RaceString(a_actor);
			}
			if (a_race.empty()) {
				return false;
			}
			return Data::Contains(a_race, "Teen") || Data::Contains(a_race, "Teeen") || Data::Contains(a_race, "YoungAdult");
		}

		bool IsChild(RE::Actor* a_actor, std::string a_race)  // 7346
		{
			if (a_actor && a_actor->IsChild()) {
				return true;
			}
			if (a_race.empty()) {
				a_race = RaceString(a_actor);
			}
			if (a_race.empty()) {
				return false;
			}
			return Data::Contains(a_race, "Child") || Data::Contains(a_race, "Kid");
		}

		bool IsElder(RE::Actor* a_actor, std::string_view a_race)  // 7367: the race string is NOT computed when ""
		{
			auto* base = Base(a_actor);
			if (base && g_f.elderRace && base->GetRace() == g_f.elderRace) {
				return true;
			}
			return Data::Contains(a_race, "Old") || Data::Contains(a_race, "Elder");
		}

		bool IsVampire(RE::Actor* a_actor, std::string a_race)  // 7288
		{
			if (Live(a_actor, g_f.vampireFaction)) {
				return true;
			}
			if (auto* base = Base(a_actor)) {
				if (auto* race = base->GetRace()) {
					if (g_f.vampireKeyword && race->HasKeyword(g_f.vampireKeyword)) {
						return true;
					}
					for (auto* v : Data::Get().raceVampireForms) {
						if (v && v == race) {
							return true;
						}
					}
					if (a_race.empty()) {
						a_race = RaceString(a_actor);
					}
				}
			}
			return !a_race.empty() && Data::Contains(a_race, "Vampire");
		}

		int RaceIndex(RE::Actor* a_actor, std::string a_race)  // GetRaceIndex 7250
		{
			auto* base = Base(a_actor);
			if (!base) {
				return -1;
			}
			auto* race = NormalRace(base->GetRace());
			if (!race) {
				return -1;
			}
			const auto& t = Data::Get();
			for (std::size_t i = 0; i < t.raceForms.size(); ++i) {
				if (t.raceForms[i] == race) {
					return static_cast<int>(i);
				}
			}
			if (a_race.empty()) {
				a_race = RaceString(a_actor);
			}
			if (a_race.empty()) {
				return -1;
			}
			for (std::size_t i = 0; i < t.raceDescs.size(); ++i) {
				if (Data::Contains(a_race, t.raceDescs[i])) {
					return static_cast<int>(i);
				}
			}
			return -1;
		}

		// =========================================================================================== origin

		bool AnyLive(RE::Actor* a_actor, const std::vector<RE::TESFaction*>& a_factions)
		{
			return std::ranges::any_of(a_factions, [&](RE::TESFaction* f) { return Live(a_actor, f); });
		}

		void SetOrigin(RE::Actor* a_actor, RE::TESFaction* a_faction, int a_index)  // Set*OfOrigin 9270-9308
		{
			if (a_index >= 0) {
				UtilSet(a_actor, a_faction, a_index);  // index 0 is never stored
			}
		}

		int PlaceOfOrigin(RE::Actor* a_actor)  // 9555
		{
			const int stored = Raw(a_actor, g_f.placeOrigin);
			if (stored >= 0) {
				return stored;
			}
			for (const auto& [faction, rank] : g_f.places) {
				if (Live(a_actor, faction)) {
					SetOrigin(a_actor, g_f.placeOrigin, rank);
					return rank;
				}
			}
			return 0;  // Skyrim, not stored
		}

		int JobOfOrigin(RE::Actor* a_actor)  // 9310
		{
			const int stored = Raw(a_actor, g_f.jobOrigin);
			if (stored >= 0) {
				return stored;
			}
			int rank = 0;
			for (const auto& job : g_f.jobs) {
				if (job.vampire ? IsVampire(a_actor, {}) : AnyLive(a_actor, job.factions)) {
					rank = job.rank;
					break;
				}
			}
			SetOrigin(a_actor, g_f.jobOrigin, rank);
			return rank;
		}

		int EmployerOfOrigin(RE::Actor* a_actor)  // 9444
		{
			const int stored = Raw(a_actor, g_f.employerOrigin);
			if (stored >= 0) {
				return stored;
			}
			int rank = 0;
			for (const auto& employer : g_f.employers) {
				if (AnyLive(a_actor, employer.factions)) {
					rank = employer.rank;
					break;
				}
			}
			SetOrigin(a_actor, g_f.employerOrigin, rank);
			return rank;
		}

		int TrainerOfOrigin(RE::Actor* a_actor)  // 9477
		{
			const int stored = Raw(a_actor, g_f.trainerOrigin);
			if (stored >= 0) {
				return stored;
			}
			int rank = 0;
			for (std::size_t i = 0; i < g_f.trainers.size(); ++i) {
				if (Live(a_actor, g_f.trainers[i])) {
					rank = static_cast<int>(i) + 1;
					break;
				}
			}
			SetOrigin(a_actor, g_f.trainerOrigin, rank);
			return rank;
		}

		int ClassOfOrigin(RE::Actor* a_actor)  // 9528. DoM bug, fixed: DoM read the EMPLOYER faction here, so a court
		{                                      // servant got the employer index as her class (7 = "Wizard" for Dragonsreach)
			const int stored = Raw(a_actor, g_f.classOrigin);
			if (stored >= 0) {
				return stored;
			}
			auto*             base = Base(a_actor);
			const std::string cls = base && base->npcClass ? base->npcClass->GetFullName() : "";
			const auto&       descs = Data::Get().classDescs;
			int               rank = 0;
			for (std::size_t i = 0; i < descs.size(); ++i) {
				if (Data::Contains(cls, descs[i])) {
					rank = static_cast<int>(i);
					break;
				}
			}
			SetOrigin(a_actor, g_f.classOrigin, rank);
			return rank;
		}

		// DOM_Generator.Get*NameByIndex 4206-4272
		std::string PlaceName(int a_index)
		{
			const auto& d = Data::Get().placeDescs;
			return a_index >= 0 && a_index < static_cast<int>(d.size()) ? d[a_index] : "Skyrim";
		}
		std::string JobName(int a_index)
		{
			const auto& d = Data::Get().jobDescs;
			if (d.size() < 100 && a_index >= 100) {
				a_index -= 40;
			}
			return a_index > 0 && a_index < static_cast<int>(d.size()) ? d[a_index] : "";
		}
		std::string IndexedName(const std::vector<std::string>& a_descs, int a_index)
		{
			return a_index > 0 && a_index < static_cast<int>(a_descs.size()) ? a_descs[a_index] : "";
		}

		// DOM_Diary.Get*OfOriginName 195-218: the rank of DOM_Diary's origin faction (the same forms; class D88A1B)
		std::string PlaceOfOriginName(RE::Actor* a) { return PlaceName(Raw(a, g_f.placeOrigin)); }
		std::string JobOfOriginName(RE::Actor* a) { return JobName(Raw(a, g_f.jobOrigin)); }
		std::string EmployerOfOriginName(RE::Actor* a) { return IndexedName(Data::Get().employerDescs, Raw(a, g_f.employerOrigin)); }
		std::string TrainerOfOriginName(RE::Actor* a) { return IndexedName(Data::Get().trainerDescs, Raw(a, g_f.trainerOrigin)); }
		std::string ClassOfOriginName(RE::Actor* a) { return IndexedName(Data::Get().classDescs, Raw(a, g_f.classOrigin)); }

		// =========================================================================================== JSON files

		std::string ConvertIDToHex(std::int32_t a_value) { return std::format("{:08x}", static_cast<std::uint32_t>(a_value)); }  // DOM_Util:830

		// OpenActorJSON 4875 / OpenActorDefaultJSON 4958: the relative JsonUtil name, "" when none fits
		std::string OpenActorJSON(RE::Actor* a_actor, bool a_defaultOrder)
		{
			auto* base = Base(a_actor);
			if (!base) {
				return {};
			}
			const std::string name = Name(a_actor);
			const int         sex = static_cast<int>(base->GetSex());
			const std::string id = ConvertIDToHex(GetLocalFormID(base));
			const char*       playerName = Player() ? Player()->GetDisplayFullName() : nullptr;
			const std::string player = playerName ? playerName : "";

			const auto withName = [&](const std::string& a_file) {  // the name is part of the file name: gender only
				const auto doc = Data::Open(a_file);
				return doc && Data::Int(doc, "gender", sex) == sex;
			};
			const auto byId = [&](const std::string& a_file) {  // id only: fullname must match, then gender
				const auto doc = Data::Open(a_file);
				return doc && Data::Same(Data::String(doc, "fullname", name), name) && Data::Int(doc, "gender", sex) == sex;
			};
			const auto own = [&]() -> std::string {
				if (player.empty()) {
					return {};
				}
				if (auto f = "Diary Of Mine/" + player + "/" + id + "_" + name + ".json"; withName(f)) {
					return f;
				}
				if (auto f = "Diary Of Mine/" + player + "/" + id + ".json"; byId(f)) {
					return f;
				}
				return {};
			};
			const auto npc = [&]() -> std::string {
				if (auto f = "Diary Of Mine/NPC/" + id + "_" + name + ".json"; withName(f)) {
					return f;
				}
				if (auto f = "Diary Of Mine/NPC/" + id + ".json"; byId(f)) {
					return f;
				}
				return {};
			};
			std::string found = a_defaultOrder ? npc() : own();
			if (found.empty()) {
				found = a_defaultOrder ? own() : npc();
			}
			if (found.empty()) {
				if (auto f = "Diary Of Mine/" + id + "_" + name + ".json"; withName(f)) {
					found = f;
				} else if (auto g = "Diary Of Mine/" + id + ".json"; byId(g)) {
					found = g;
				}
			}
			return found;
		}

		// GetTraitValueFromJSON 5201: a value not above 0 counts as missing
		float TraitValueFromJSON(const Data::DocPtr& a_doc, int a_index)
		{
			const auto& names = Data::Get().traitNames;
			const auto  F = [&](const char* a_key, float a_default) { return Data::Float(a_doc, a_key, a_default); };
			float       x = a_index >= 0 && a_index < static_cast<int>(names.size()) ? Data::Float(a_doc, names[a_index], -1.0f) : -1.0f;
			if (x > 0.0f) {
				return x;
			}
			switch (a_index) {
			case 0:
				return F("honesty", 50.0f);
			case 1:
				if ((x = F("emmotionality", -1.0f)) > 0.0f) {
					return x;
				}
				if ((x = F("emotionality", -1.0f)) > 0.0f) {
					return x;
				}
				return 100.0f - F("calmness", 50.0f);
			case 2:
				return F("extraversion", 50.0f);
			case 3:
				if ((x = F("agreeableness", -1.0f)) > 0.0f) {
					return x;
				}
				if ((x = F("gentleness", -1.0f)) > 0.0f) {
					return x;
				}
				if ((x = F("kindness", -1.0f)) > 0.0f) {
					return x;
				}
				return F("nice", 50.0f);
			case 4:
				return F("conscientiousness", 50.0f);
			case 5:
				return F("openness", 50.0f);
			case 6:
				if ((x = F("willpower", -1.0f)) > 0.0f) {
					return x;
				}
				return F("wilpower", 50.0f);
			case 7:
				return F("toughness", 50.0f);
			case 8:
				return F("sensuality", 50.0f);
			case 9:
				if ((x = F("submissivity", -1.0f)) > 0.0f) {
					return x;
				}
				if ((x = F("submitivity", -1.0f)) > 0.0f) {
					return x;
				}
				return 100.0f - F("dominance", 50.0f);
			case 10:
				return F("boldness", 50.0f);
			case 11:
				if ((x = F("smartness", -1.0f)) > 0.0f) {
					return x;
				}
				return F("intelligence", 50.0f);
			case 12:
				if ((x = F("dominance", -1.0f)) > 0.0f) {
					return x;
				}
				if ((x = F("submissivity", -1.0f)) > 0.0f) {
					return 100.0f - x;
				}
				return 100.0f - F("submitivity", 50.0f);
			default:
				return -1.0f;
			}
		}

		bool ReadJsonFor(RE::Actor* a_actor)  // readJSONForUniques / readJSONForSpawned
		{
			auto*      base = Base(a_actor);
			const bool unique = base && base->IsUnique();
			return unique ? Settings::Bool("ReadJSONForUniques") : Settings::Bool("ReadJSONForSpawned");
		}

		// =========================================================================================== traits

		void Clamp(std::vector<float>& a_traits, float a_low)  // the "check boundaries" loops (from the last index)
		{
			for (std::size_t i = a_traits.size(); i > 0; --i) {
				auto& v = a_traits[i - 1];
				if (v < 0.0f) {
					v = a_low;
				} else if (v > 100.0f) {
					v = 100.0f;
				}
			}
		}

		std::vector<float> TraitsFromFactions(RE::Actor* a_actor)  // 5430: raw ranks, no membership test, no clamp
		{
			std::vector<float> out(12);
			for (std::size_t i = 0; i < 12; ++i) {
				out[i] = static_cast<float>(Raw(a_actor, g_f.traits[i]));
			}
			return out;
		}

		std::array<float, 13> TraitBonusForActor(RE::Actor* a_actor)  // 4308
		{
			std::array<float, 13> bonus{};
			auto*                 base = Base(a_actor);
			if (!base) {
				return bonus;
			}
			const auto        traitCount = Data::Get().traitNames.size();
			const auto        normal = NormalRace(base->GetRace());
			const std::string race = RaceString(a_actor);
			const auto        add = [&](const std::vector<float>& a_list, std::string_view a_setting) {
                for (std::size_t i = 0; i < bonus.size() && i < a_list.size() && i < traitCount; ++i) {
                    if (a_list[i] != 0.0f) {
                        const float r = a_setting.empty() ? Random3P(a_list[i]) : Random3Scaled(a_list[i], a_setting);
                        bonus[i] = bonus[i] + r;
                    }
                }
			};

			// gender: assigns, 0.0 for a zero entry
			const auto& gender = Data::Bonus(base->GetSex() == RE::SEX::kFemale ? "Female" : "Male");
			for (std::size_t i = 0; i < bonus.size() && i < gender.size() && i < traitCount; ++i) {
				bonus[i] = gender[i] != 0.0f ? Random3Scaled(gender[i], "TraitGenderBonus") : 0.0f;
			}
			// Form.HasKeywordString("ActorType...") on the actor, as the contract has it (see PORT-NOTES)
			if (HasKeyword(a_actor, g_f.typeAnimal)) {
				add(Data::Bonus("Animal"), "TraitRaceBonus");
			}
			if (HasKeyword(a_actor, g_f.typeCreature)) {
				add(Data::Bonus("Creature"), "TraitRaceBonus");
			}
			if (HasKeyword(a_actor, g_f.typeUndead)) {
				add(Data::Bonus("Undead"), "TraitRaceBonus");
			}
			if (a_actor == Player()) {
				add(Data::Bonus("Player"), {});  // Random3Bonus: no setting
			}
			if (IsElder(a_actor, race)) {
				add(Data::Bonus("Elder"), "TraitAgeBonus");
			} else if (IsYoungAdult(a_actor, race)) {
				add(Data::Bonus("YoungAdult"), "TraitAgeBonus");
			} else if (IsChild(a_actor, race)) {
				add(Data::Bonus("Child"), "TraitAgeBonus");
			}
			if (IsVampire(a_actor, race)) {
				add(Data::Bonus("Vampire"), "TraitAgeBonus");
			}
			const auto& t = Data::Get();
			for (std::size_t j = 0; j < t.raceForms.size(); ++j) {  // no break: every matching slot applies
				if (SameRace(normal, t.raceForms[j]) && j < t.raceDescs.size()) {
					add(Data::Bonus(t.raceDescs[j]), "TraitRaceBonus");
				}
			}
			PlaceOfOrigin(a_actor);
			if (const auto name = PlaceOfOriginName(a_actor); !name.empty()) {
				add(Data::Bonus(name), "TraitPlaceBonus");
			}
			JobOfOrigin(a_actor);
			if (const auto name = JobOfOriginName(a_actor); !name.empty()) {
				add(Data::Bonus(name), "TraitJobBonus");
			}
			EmployerOfOrigin(a_actor);
			if (const auto name = EmployerOfOriginName(a_actor); !name.empty()) {
				add(Data::Bonus(name), "TraitJobBonus");
			}
			TrainerOfOrigin(a_actor);
			if (const auto name = TrainerOfOriginName(a_actor); !name.empty()) {
				add(Data::Bonus(name), "TraitClassBonus");
			}
			ClassOfOrigin(a_actor);
			if (const auto name = ClassOfOriginName(a_actor); !name.empty()) {
				add(Data::Bonus(name), "TraitClassBonus");
			}
			return bonus;
		}

		std::vector<float> TraitsGenerated(RE::Actor* a_actor)  // 5511
		{
			std::vector<float> t(12, 0.0f);
			auto*              base = Base(a_actor);
			if (!base) {
				return t;
			}
			auto*       av = a_actor->AsActorValueOwner();
			const float xs = av->GetActorValue(RE::ActorValue::kStamina) - 200.0f;
			float       xm = av->GetActorValue(RE::ActorValue::kMagicka) / 10.0f;
			xm = xm - 100.0f;
			const float xx = static_cast<float>(static_cast<std::int32_t>(a_actor->GetSoulSize()));  // PO3 GetActorSoulSize

			const auto                  local = GetLocalFormID(base);
			std::optional<std::int32_t> offset;
			if (!base->IsUnique() || Settings::Bool("seedUniques")) {
				offset = SeedOffset(a_actor);
				if (!offset) {
					offset = (static_cast<std::int32_t>(EngineFloat() * 256.0f) % 256) - 128;
					Set(a_actor, g_f.randomSeed, *offset);  // engine SetFactionRank: negative values stored as is
				}
			}
			g_seed = SeedFor(local, offset);
			g_last.offset = offset;
			g_last.seed = g_seed;

			for (std::size_t i = 0; i < 6; ++i) {
				t[i] = Random3N();
			}
			float r = Random3N();
			t[6] = r + xx * 2.0f;
			r = Random3N();
			t[7] = r + xs / 20.0f;
			t[8] = Random3N();
			t[9] = Random3N();
			t[10] = Random3N();
			r = Random3N();
			t[11] = r + xm / 10.0f;

			const auto bonus = TraitBonusForActor(a_actor);
			for (std::size_t i = 0; i < bonus.size(); ++i) {
				if (i == 9) {
					if (Uniform() > 0.5f) {
						t[i] = t[i] + bonus[i];
					} else {
						t[i] = t[i] - bonus[bonus.size() - 1];
					}
				} else if (i < 12) {
					t[i] = t[i] + bonus[i];
				}
			}

			// AI data (5592-5623): the int literals become floats; scaled by trait_place_bonus
			float x = av->GetActorValue(RE::ActorValue::kMorality);
			if (x < 1.0f) {
				t[0] = t[0] - Random3Scaled(25.0f, "TraitPlaceBonus");
			} else if (x < 2.0f) {
				t[0] = t[0] - Random3Scaled(10.0f, "TraitPlaceBonus");
			} else if (x < 3.0f) {
				t[0] = t[0] + Random3Scaled(10.0f, "TraitPlaceBonus");
			} else {
				t[0] = t[0] + Random3Scaled(25.0f, "TraitPlaceBonus");
			}
			x = av->GetActorValue(RE::ActorValue::kConfidence);
			if (x < 1.0f) {
				t[10] = t[10] - Random3Scaled(25.0f, "TraitPlaceBonus");
			} else if (x < 2.0f) {
				t[10] = t[10] - Random3Scaled(10.0f, "TraitPlaceBonus");
			} else if (x < 3.0f) {
				t[10] = t[10] + Random3Scaled(10.0f, "TraitPlaceBonus");
			} else {
				t[10] = t[10] + Random3Scaled(25.0f, "TraitPlaceBonus");
			}
			x = av->GetActorValue(RE::ActorValue::kAssistance);
			if (x < 1.0f) {
				t[3] = t[3] - Random3Scaled(15.0f, "TraitPlaceBonus");
			} else if (x > 1.0f) {
				t[3] = t[3] + Random3Scaled(15.0f, "TraitPlaceBonus");
			}
			Clamp(t, 0.0f);
			return t;
		}

		std::vector<float> TraitsFromFactionOrGenerated(RE::Actor* a_actor)  // 5454: always generates (and draws)
		{
			auto t = TraitsGenerated(a_actor);
			for (std::size_t i = 0; i < 12; ++i) {
				if (Member(a_actor, g_f.traits[i])) {
					t[i] = static_cast<float>(Raw(a_actor, g_f.traits[i]));
				}
			}
			Clamp(t, 0.0f);
			g_last.source = "generated";
			return t;
		}

		// 5284. Q7: no message box - the setting PersonalityFromJson takes the place of readJSONTraitsWarning and
		// readJSONTraitsToggle.
		std::vector<float> TraitsFromFactionOrReadOrGenerated(RE::Actor* a_actor)
		{
			const std::string file = Settings::Bool("PersonalityFromJson") ? OpenActorJSON(a_actor, false) : std::string{};
			const auto        doc = file.empty() ? nullptr : Data::Open(file);
			if (!doc) {
				return TraitsFromFactionOrGenerated(a_actor);
			}
			std::vector<float> t(12);
			for (std::size_t i = 0; i < 12; ++i) {
				t[i] = Member(a_actor, g_f.traits[i]) ? static_cast<float>(Raw(a_actor, g_f.traits[i])) : TraitValueFromJSON(doc, static_cast<int>(i));
			}
			Clamp(t, 0.0f);
			g_last.source = "from json";
			g_last.offset.reset();
			g_last.seed = g_seed;
			return t;
		}

		// SetNPCTraits 4698, branch A only (the actor is not a registered DoM actor - always so at first contact and
		// during the first SetPersonality of a capture, contract 3.6 / Q4). The clamp is applied in place, as Papyrus
		// does on the caller's array.
		void SetNPCTraits(RE::Actor* a_actor, std::vector<float>& a_traits)
		{
			Clamp(a_traits, 0.0f);
			for (std::size_t i = 0; i < a_traits.size() && i < g_f.traits.size(); ++i) {
				Set(a_actor, g_f.traits[i], static_cast<int>(a_traits[i]));
			}
		}

		// =========================================================================================== virginity

		enum Virgin : int  // DOMListVirginFactions order
		{
			kVaginal = 0,
			kGang = 1,
			kAnal = 2,
			kOral = 3,
			kSame = 4
		};

		std::pair<int, int> JobsAndEmployers(RE::Actor* a_actor)
		{
			int jobs = Raw(a_actor, g_f.jobOrigin);
			int emps = Raw(a_actor, g_f.employerOrigin);
			if (jobs < 0 && emps < 0) {  // probably a unique NPC
				jobs = JobOfOrigin(a_actor);
				emps = EmployerOfOrigin(a_actor);
			}
			return { jobs, emps };
		}

		// Get{Vaginal,Gang,Anal,Oral,Same}VirginDefaultStatus 7535-7796
		int VirginDefault(RE::Actor* a_actor, int a_which)
		{
			static constexpr std::array<const char*, 5> toggle{ "VirginVToggle", "VirginGToggle", "VirginAToggle", "VirginOToggle", "VirginSToggle" };
			auto*                                       f = g_f.virgin[a_which];
			if (Member(a_actor, f)) {
				return Raw(a_actor, f);
			}
			if (!Settings::Bool(toggle[a_which])) {
				return 4;
			}
			float chance = 0.0f;
			switch (a_which) {
			case kVaginal:
				if (HasAssociation(a_actor, g_f.spouse) || HasAssociation(a_actor, g_f.courting)) {
					return 4;
				}
				if (Raw(a_actor, g_f.trainVaginal) >= 1) {
					return 3;
				}
				chance = 0.6f;
				break;
			case kAnal:
				chance = 0.2f;
				break;
			case kOral:
				chance = 0.4f;
				break;
			default:
				chance = 0.05f;
				break;
			}
			const std::string race = RaceString(a_actor);
			if (a_which == kSame) {
				if (IsYoungAdult(a_actor, race) || IsChild(a_actor, race)) {
					return 0;
				}
			} else if (IsElder(a_actor, race)) {
				chance += 0.3f;
			} else if (IsYoungAdult(a_actor, race) || IsChild(a_actor, race)) {
				return 0;
			}
			if (a_which == kAnal) {
				if (HasAssociation(a_actor, g_f.spouse)) {
					chance += 0.2f;
				} else if (HasAssociation(a_actor, g_f.courting)) {
					chance += 0.1f;
				}
			}
			const auto [jobs, emps] = JobsAndEmployers(a_actor);
			switch (a_which) {
			case kVaginal:
				if (emps > 0) {
					chance += 0.1f;
				}
				if (jobs < 4) {
					chance += 0.2f;
				} else if (jobs == 4) {
					chance += 0.3f;
				} else if (jobs == 9) {
					chance += 0.2f;
				} else if (jobs == 25) {
					chance += 0.3f;
				} else if (jobs == 40 || jobs == 41) {
					chance += 0.3f;
				}
				break;
			case kAnal:
				if (emps > 0) {
					chance += 0.2f;
				}
				if (jobs < 4) {
					chance += 0.2f;
				} else if (jobs == 4) {
					chance += 0.2f;
				} else if (jobs == 9) {
					chance += 0.2f;
				} else if (jobs == 25) {
					chance += 0.3f;
				} else if (jobs == 30 || jobs == 31) {
					chance += 0.1f;
				} else if (jobs == 40 || jobs == 41) {
					chance += 0.3f;
				}
				break;
			case kOral:
				if (emps > 0) {
					chance += 0.3f;
				}
				if (jobs < 4) {
					chance += 0.2f;
				} else if (jobs == 4) {
					chance += 0.1f;
				} else if (jobs == 9) {
					chance += 0.1f;
				} else if (jobs == 25) {
					chance += 0.3f;
				} else if (jobs == 30 || jobs == 31) {
					chance += 0.1f;
				} else if (jobs == 40 || jobs == 41) {
					chance += 0.3f;
				}
				break;
			default:  // same sex, gangbang
				if (emps > 0) {
					chance += 0.02f;
				}
				if (jobs < 4) {
					chance += 0.02f;
				} else if (jobs == 4) {
					chance += 0.01f;
				} else if (jobs >= 6 && jobs <= 15) {
					chance += 0.01f;
				} else if (jobs == 25) {
					chance += 0.01f;
				} else if (jobs == 40 || jobs == 41) {
					chance += 0.02f;
				}
				break;
			}
			return Uniform() < chance ? 4 : 0;
		}

		// GetVirginStatusGenerated 7518: vaginal, ORAL, anal, SAME, GANG - written by list index afterwards, so
		// Gangbang <- oral, Oral <- same-sex, Same <- gangbang (the original's permutation, kept)
		std::vector<std::int32_t> VirginGenerated(RE::Actor* a_actor)
		{
			std::vector<std::int32_t> v(5);
			v[0] = VirginDefault(a_actor, kVaginal);
			v[1] = VirginDefault(a_actor, kOral);
			v[2] = VirginDefault(a_actor, kAnal);
			v[3] = VirginDefault(a_actor, kSame);
			v[4] = VirginDefault(a_actor, kGang);
			return v;
		}

		std::vector<std::int32_t> VirginReadOrGenerated(RE::Actor* a_actor)  // 7460
		{
			std::vector<std::int32_t> v(5, 0);
			const std::string         file = Settings::Bool("ReadJSONVirginityToggle") ? OpenActorJSON(a_actor, false) : std::string{};
			const auto                doc = file.empty() ? nullptr : Data::Open(file);
			if (doc) {
				const auto& t = Data::Get();
				for (std::size_t i = 0; i < g_f.virgin.size() && i < t.virginNames.size() && i < v.size(); ++i) {
					const int status = i < t.virginStatus.size() ? Data::Int(doc, t.virginStatus[i], -1) : -1;
					if (status >= 0) {
						v[i] = status;
						continue;
					}
					const int flag = Data::Int(doc, t.virginNames[i], -1);
					v[i] = flag == 1 ? 0 : flag == 0 ? 4 : VirginDefault(a_actor, static_cast<int>(i));
				}
			} else {
				for (int i = 0; i < 5; ++i) {
					v[i] = VirginDefault(a_actor, i);  // list order
				}
			}
			return v;
		}

		void SetVirginFactions(RE::Actor* a_actor, const std::vector<std::int32_t>& a_status)  // SetVirginStatusFactions 7034
		{
			for (std::size_t i = 0; i < g_f.virgin.size() && i < a_status.size(); ++i) {
				if (a_status[i] >= 0) {
					Set(a_actor, g_f.virgin[i], a_status[i]);  // engine SetFactionRank: 0 is stored
				}
			}
		}

		std::vector<std::int32_t> VirginStatus(RE::Actor* a_actor)  // GetVirginStatus 7798
		{
			auto*      base = Base(a_actor);
			const bool unique = base && base->IsUnique();
			const bool generated = (unique && !Settings::Bool("ReadJSONForUniques")) || (!unique && !Settings::Bool("ReadJSONForSpawned")) ||
			                       !Settings::Bool("ReadJSONVirginityToggle");
			auto v = generated ? VirginGenerated(a_actor) : VirginReadOrGenerated(a_actor);
			for (std::size_t i = 0; i < g_f.virgin.size() && i < v.size(); ++i) {
				if (Member(a_actor, g_f.virgin[i])) {
					v[i] = Raw(a_actor, g_f.virgin[i]);
				}
			}
			return v;
		}

		// =========================================================================================== kinks

		bool KinkValid(int a_kink, int a_sex) { return Data::KinkIndexByName(Data::KinkNameByIndex(a_kink, a_sex)) == a_kink; }
		bool IsSmallKink(int a_kink) { return a_kink >= 40 && a_kink < 50; }  // DOM_Util:369

		// GetHiddenKinksNumber 7046 / GetKnownKinksNumber 7086
		int JsonKinksNumber(RE::Actor* a_actor, int a_sex, int a_max, const char* a_prefix)
		{
			if (!Settings::Bool("ReadJSONKinksToggle") || !ReadJsonFor(a_actor)) {
				return 0;
			}
			const auto file = OpenActorJSON(a_actor, false);
			const auto doc = file.empty() ? nullptr : Data::Open(file);
			int        count = 0;
			for (int i = 0; doc && i < a_max; ++i) {
				const auto key = std::format("{}{}", a_prefix, i);
				int        kink = Data::Int(doc, key, -1);
				if (kink <= 0) {
					kink = Data::KinkIndexByName(Data::String(doc, key, ""));
				}
				if (kink > 0) {
					count = i + 1;
				}
			}
			return count;
		}

		// GetHiddenKink 7126 / GetKnownKink 7167 (no unique / spawned test here, as in the original)
		int JsonKink(RE::Actor* a_actor, int a_sex, int a_index, const char* a_prefix)
		{
			if (!Settings::Bool("ReadJSONKinksToggle") || a_index < 0) {
				return 0;
			}
			const auto file = OpenActorJSON(a_actor, false);
			const auto doc = file.empty() ? nullptr : Data::Open(file);
			if (!doc) {
				return 0;
			}
			const auto key = std::format("{}{}", a_prefix, a_index);
			int        kink = Data::Int(doc, key, -1);
			if (kink > 0 && !KinkValid(kink, a_sex)) {
				kink = 0;
			}
			if (kink <= 0) {
				kink = Data::KinkIndexByName(Data::String(doc, key, "no kink"));
			}
			return kink > 0 && kink < 127 ? kink : 0;
		}

		void ActorKinksRead(RE::Actor* a_actor)  // GetActorKinksRead 6214
		{
			if (!Settings::Bool("ReadJSONKinksToggle")) {
				return;
			}
			const int sex = Sex(a_actor);
			const int k = JsonKinksNumber(a_actor, sex, 8, "hiddenkink");
			for (int i = 0; i < k && i < 8; ++i) {
				if (const int kink = JsonKink(a_actor, sex, i, "hiddenkink"); kink > 0) {
					Set(a_actor, g_f.hiddenKink[i], kink);
				}
			}
		}

		bool FilterKink(int a_kink, int a_sex, RE::Actor* a_actor)  // DOM_Core.FilterKink 1160
		{
			if (a_kink < 1 || a_kink > 127) {
				return false;
			}
			const auto name = Data::KinkNameByIndex(a_kink, a_sex);
			if (name.empty() || Data::Same(name, "unknown kink")) {
				return false;
			}
			if (a_actor && a_actor == Player()) {
				if (a_kink < 100 && !Settings::Bool("KinksPlayerSubToggle")) {
					return false;
				}
				if (a_kink >= 100 && !Settings::Bool("KinksPlayerDomToggle")) {
					return false;
				}
			} else if (a_actor) {
				if (a_kink == 60 || a_kink == 64 || a_kink == 65) {
					auto* base = Base(a_actor);
					if (base && base->IsUnique() && !HasFamilyRelationship(a_actor)) {
						return false;
					}
				}
				if (a_kink == 57 && HasKeyword(a_actor, g_f.typeCreature)) {
					return false;
				}
				if (a_kink == 58 && HasKeyword(a_actor, g_f.typeAnimal)) {
					return false;
				}
				if (a_kink == 59 && HasKeyword(a_actor, g_f.typeUndead) && !a_actor->IsGhost()) {
					return false;
				}
			}
			// the per-sex MCM filter arrays (_kinksFilterMale / _kinksFilterFemale) do not exist here: "never created",
			// everything allowed
			return true;
		}

		int NumberOfKinks(RE::Actor* a_actor)  // GetNumberOfKinks 3677
		{
			auto* base = Base(a_actor);
			if (!base) {
				return 0;
			}
			auto*             normal = NormalRace(base->GetRace());
			const std::string race = RaceString(a_actor);
			if (IsChild(a_actor, race)) {
				return 0;
			}
			static constexpr std::array<std::pair<int, int>, 17> ranges{ { { 3, 6 }, { 0, 6 }, { 0, 5 }, { 1, 6 }, { 3, 7 }, { 4, 7 }, { 2, 5 }, { 3, 6 },
				{ 1, 5 }, { 0, 2 }, { 1, 4 }, { 0, 3 }, { 1, 4 }, { 4, 7 }, { 2, 7 }, { 5, 7 }, { 2, 6 } } };
			int n = 0;
			if (race.empty()) {
				n = EngineInt(0, 4);
			} else {
				const auto& forms = Data::Get().raceForms;
				for (std::size_t i = 0; i < forms.size(); ++i) {
					if (SameRace(normal, forms[i])) {
						if (i < ranges.size()) {
							n = EngineInt(ranges[i].first, ranges[i].second);
						}
						break;
					}
				}
			}
			if (IsVampire(a_actor, race)) {
				n += 1;
			}
			if (IsElder(a_actor, race)) {
				n -= 1;
			}
			return n <= 0 ? 0 : n;
		}

		// the kink slots of a fresh mind (ClearValues: slots 0, hidden_kinks_nb -1) and DOM_Mind's slot functions
		struct KinkSlots
		{
			RE::Actor*         actor{ nullptr };
			int                sex{ 0 };
			std::array<int, 8> hidden{}, known{};
			int                hiddenNb{ -1 }, knownNb{ 0 };

			bool HasHidden(int a_kink) const  // DOM_Mind.HasHiddenKink 18291
			{
				if (hiddenNb <= 0) {
					return false;
				}
				for (const int k : hidden) {
					if (k <= 0) {
						return false;
					}
					if (k == a_kink) {
						return true;
					}
				}
				return false;
			}

			bool HasKnown(int a_kink) const  // 18314
			{
				if (knownNb <= 0) {
					return false;
				}
				for (const int k : known) {
					if (k <= 0) {
						return false;
					}
					if (k == a_kink) {
						return true;
					}
				}
				return false;
			}

			void HiddenInSlot(std::size_t a_slot, int a_kink)  // AddHiddenKinkInSlot 18203
			{
				if (a_kink <= 0) {
					return;
				}
				if (hidden[a_slot] <= 0) {
					++hiddenNb;
				}
				hidden[a_slot] = a_kink;
				Set(actor, g_f.hiddenKink[a_slot], a_kink);
			}

			bool AddHidden(int a_kink)  // AddHiddenKink 18165
			{
				for (std::size_t i = 0; i < hidden.size(); ++i) {
					if (hidden[i] <= 0) {
						HiddenInSlot(i, a_kink);
						return true;
					}
					if (hidden[i] == a_kink) {
						return false;
					}
				}
				if (IsSmallKink(a_kink)) {
					return false;  // all slots full: a small kink is dropped
				}
				for (std::size_t i = 0; i < hidden.size(); ++i) {
					if (IsSmallKink(hidden[i])) {
						HiddenInSlot(i, a_kink);  // a big kink replaces the first small one
						return true;
					}
					if (hidden[i] == a_kink) {
						return false;
					}
				}
				return false;
			}

			void AddKnown(int a_kink)  // AddKnownKink 18238 / AddKnownKinkInSlot 18256
			{
				for (std::size_t i = 0; i < known.size(); ++i) {
					if (known[i] <= 0) {
						if (a_kink > 0) {
							++knownNb;
							known[i] = a_kink;
							Set(actor, g_f.knownKink[i], a_kink);
						}
						return;
					}
					if (known[i] == a_kink) {
						return;
					}
				}
			}

			// DoM bug, fixed: SetHidden/KnownKinksFromFactions tested kink > 1, which dropped kink 1 ("being whipped",
			// a real kink - 0 is "no kink"); here every kink from 1 on is read back
			void HiddenFromFactions()  // SetHiddenKinksFromFactions 17819
			{
				for (std::size_t s = 0; s < 8; ++s) {
					if (!Member(actor, g_f.hiddenKink[s])) {
						continue;
					}
					const int kink = Raw(actor, g_f.hiddenKink[s]);
					if (kink > 0 && kink < 127 && !HasHidden(kink) && KinkValid(kink, sex)) {
						AddHidden(kink);
					}
				}
			}

			void KnownFromFactions()  // SetKnownKinksFromFactions 17905
			{
				for (std::size_t s = 0; s < 8; ++s) {
					if (!Member(actor, g_f.knownKink[s])) {
						continue;
					}
					const int kink = Raw(actor, g_f.knownKink[s]);
					if (kink > 0 && kink < 127 && HasHidden(kink) && !HasKnown(kink) && KinkValid(kink, sex)) {
						AddKnown(kink);
					}
				}
			}

			void HiddenFromJSON()  // SetHiddenKinksFromJSON(0) 17991
			{
				if (JsonKinksNumber(actor, sex, 8, "hiddenkink") <= 0) {
					return;
				}
				for (int i = 0; i < 8; ++i) {
					if (const int kink = JsonKink(actor, sex, i, "hiddenkink"); kink > 0) {
						AddHidden(kink);
					}
				}
			}

			void HiddenRandom(float a_submissivity)  // SetHiddenKinksRandom 18012: engine RNG
			{
				int n = NumberOfKinks(actor) - hiddenNb;
				if (actor == Player() && !Settings::Bool("KinksPlayerSubToggle") && !Settings::Bool("KinksPlayerDomToggle")) {
					n = 0;
				}
				if (n <= 0) {
					return;
				}
				n = std::min(n, 8);
				int i = 0;
				int tries = 0;
				while (i < n) {
					const int kink = EngineFloat() * 100.0f < a_submissivity + 25.0f ? EngineInt(1, 80) : EngineInt(81, 126);
					const int check = Data::KinkIndexByName(Data::KinkNameByIndex(kink, sex));
					if (check == kink && FilterKink(check, sex, actor) && AddHidden(kink)) {
						++i;
						tries = 0;
					} else if (++tries > 10) {
						++i;  // the slot is given up
						tries = 0;
					}
				}
			}

			void SetKinks(float a_submissivity)  // DOM_Mind.SetKinks(0) 18139
			{
				if (hiddenNb >= 8) {
					KnownFromFactions();
					return;
				}
				if (hiddenNb < 0) {
					hiddenNb = 0;
				}
				HiddenFromFactions();
				if (hiddenNb >= 8) {
					KnownFromFactions();
					return;
				}
				HiddenFromJSON();
				if (hiddenNb >= 8) {
					KnownFromFactions();
					return;
				}
				HiddenRandom(a_submissivity);
				KnownFromFactions();
			}
		};

		// =========================================================================================== training (JSON)

		float TrainingFloat(const Data::DocPtr& a_doc, RE::Actor* a_actor, std::string_view a_key, RE::TESFaction* a_faction)  // GetTrainingFloat 6473
		{
			if (a_faction && Member(a_actor, a_faction)) {
				const float rank1 = static_cast<float>(Raw(a_actor, a_faction));
				const float rank2 = Data::Float(a_doc, a_key, rank1);
				return rank2 > rank1 ? rank2 : rank1;
			}
			return a_doc ? Data::Float(a_doc, a_key, 0.0f) : 0.0f;
		}

		int TrainingInt(const Data::DocPtr& a_doc, RE::Actor* a_actor, std::string_view a_key, RE::TESFaction* a_faction)  // GetTrainingInt 6489
		{
			if (a_faction && Member(a_actor, a_faction)) {
				const int rank1 = Raw(a_actor, a_faction);
				const int rank2 = Data::Int(a_doc, a_key, rank1);
				return rank2 > rank1 ? rank2 : rank1;
			}
			return a_doc ? Data::Int(a_doc, a_key, 0) : 0;
		}

		// GetTrainingDate 6453 + GetFactionOrJSONDateValue 6619
		void TrainingDate(const Data::DocPtr& a_doc, RE::Actor* a, std::string_view a_key, RE::TESFaction* a_days, RE::TESFaction* a_months, RE::TESFaction* a_years)
		{
			float value;
			if (a_days && Member(a, a_days)) {
				float ndays = static_cast<float>(Raw(a, a_days));
				if (Member(a, a_months)) {
					float m = static_cast<float>(Raw(a, a_months));
					m = m * 30.0f;
					ndays = ndays + m;
				}
				if (Member(a, a_years)) {
					float y = static_cast<float>(Raw(a, a_years));
					y = y * 30.0f;
					y = y * 12.0f;
					ndays = ndays + y;
				}
				const float rank2 = Data::Float(a_doc, a_key, ndays);
				value = rank2 > ndays ? rank2 : ndays;
			} else {
				value = Data::Float(a_doc, a_key, 0.0f);
			}
			int ndays = static_cast<int>(value);
			if (ndays < 31) {
				Set(a, a_days, ndays);
				Set(a, a_months, 0);
				Set(a, a_years, 0);
				return;
			}
			int nmonths = ndays / 30;
			ndays = ndays - nmonths * 30;
			if (nmonths <= 12) {
				Set(a, a_days, ndays);
				Set(a, a_months, nmonths);
				Set(a, a_years, 0);
				return;
			}
			int nyears = std::min(nmonths / 12, 127);
			nmonths = std::min(nmonths - nyears * 12, 127);
			ndays = std::min(ndays - nmonths * 30 - nyears * 12 * 30, 127);
			Set(a, a_days, ndays);
			Set(a, a_months, nmonths);
			Set(a, a_years, nyears);
		}

		// GetTrainingStatsFromFactionsOrRead 6690. Without Paradise Halls (DOM_PAH reads DoM's own factions; its
		// CheckTrainingFactions returns at once). Not ported: raising the relationship rank to the player
		// (playerrelationship: no native setter; no shipped file has the key) and the SexLab merge of
		// readSexlabValuesToggle into oral / vaginal / anal.
		void TrainingFromJson(RE::Actor* a_actor)
		{
			if (!Settings::Bool("ReadJSONTrainingToggle") && !Settings::Bool("ReadJSONRelationshipToggle")) {
				return;
			}
			const auto file = OpenActorJSON(a_actor, false);
			const auto doc = file.empty() ? nullptr : Data::Open(file);
			if (!doc) {
				return;
			}
			if (Settings::Bool("ReadJSONRelationshipToggle")) {
				const int rank1 = RelationshipRank(a_actor, Player());
				const int rank2 = Data::Int(doc, "playerrelationship", rank1);
				if (rank2 > rank1) {
					logger::info("personality: {} - {} asks for player relationship rank {} (now {}): not applied natively", Name(a_actor), file, rank2, rank1);
				}
			}
			if (!Settings::Bool("ReadJSONTrainingToggle")) {
				return;
			}
			const auto& t = Data::Get();
			const int   m = static_cast<int>(t.trainingNames.size()) - 2;
			for (int i = 6; i < static_cast<int>(g_f.training.size()) && i < m; ++i) {
				if (i < 18 || i > 25) {  // SetFactionOrJSONFloatValue
					UtilSet(a_actor, g_f.training[i], static_cast<int>(TrainingFloat(doc, a_actor, t.trainingNames[i], g_f.training[i])));
				}
			}
			TrainingDate(doc, a_actor, "trauma", g_f.traumaDays, g_f.traumaMonths, g_f.traumaYears);
			TrainingDate(doc, a_actor, "enslaved", g_f.enslavedDays, g_f.enslavedMonths, g_f.enslavedYears);

			// Get*Training(fileName, akRef) through DOM_PAH without Paradise Halls
			struct Stat
			{
				RE::TESFaction* has;     // DOM_PAH.has*Training (DoM bug, fixed: pose asked hasRespectTraining)
				RE::TESFaction* faction; // read by Get*FromFaction and written
				bool            asFloat; // GetFactionRankFloat (house, work, combat) instead of the raw rank
				std::size_t     key;     // trainingnames index
			};
			const std::array<Stat, 13> stats{ { { g_f.trainSubmission, g_f.trainSubmission, false, 0 }, { g_f.trainFear, g_f.trainFear, false, 1 },
				{ g_f.trainHumiliation, g_f.trainHumiliation, false, 2 }, { g_f.trainAnger, g_f.trainAnger, false, 3 },
				{ g_f.trainResignation, g_f.trainResignation, false, 4 }, { g_f.trainRespect, g_f.trainRespect, false, 5 },
				{ g_f.trainPose, g_f.trainPose, false, 22 }, { g_f.trainOral, g_f.trainOral, false, 21 }, { g_f.trainVaginal, g_f.trainVaginal, false, 18 },
				{ g_f.trainAnal, g_f.trainAnal, false, 20 }, { g_f.trainCombat, g_f.trainCombat, true, 25 }, { g_f.trainHouse, g_f.trainHouse, true, 23 },
				{ g_f.trainWorking, g_f.trainWorking, true, 24 } } };
			for (const auto& s : stats) {
				const std::string key = s.key < t.trainingNames.size() ? t.trainingNames[s.key] : std::string{};
				float             value;
				if (Member(a_actor, s.has)) {
					const float rank1 = s.asFloat ? UtilRankFloat(a_actor, s.faction) : static_cast<float>(Raw(a_actor, s.faction));
					const float rank2 = Data::Float(doc, key, rank1);
					value = rank2 > rank1 ? rank2 : rank1;
				} else {
					value = Data::Float(doc, key, 0.0f);
				}
				UtilSet(a_actor, s.faction, static_cast<int>(value));
			}
			for (std::size_t i = 0; i < g_f.counters.size() && i < t.counterNames.size(); ++i) {  // GetFactionOrJSONIntValue
				UtilSet(a_actor, g_f.counters[i], TrainingInt(doc, a_actor, t.counterNames[i], g_f.counters[i]));
			}
			const int sex = Raw(a_actor, g_f.nbSex);
			const int rape = Raw(a_actor, g_f.nbRape);
			if (sex < rape) {
				Set(a_actor, g_f.nbSex, rape);
			}
		}

		std::vector<float> ReadBaseTraits(RE::Actor* a_actor)  // 5643
		{
			std::vector<float> out(12, -1.0f);
			const auto         file = OpenActorJSON(a_actor, false);
			if (const auto doc = file.empty() ? nullptr : Data::Open(file)) {
				const auto& names = Data::Get().traitNames;
				for (std::size_t i = 0; i < names.size() && i < out.size(); ++i) {
					out[i] = Data::Float(doc, "base_" + names[i], -1.0f);
				}
			}
			Clamp(out, -1.0f);
			return out;
		}

		// =========================================================================================== personality

		std::vector<float> PersonalityFromFactionOrGenerated(RE::Actor* a_actor)  // 5041
		{
			auto traits = TraitsFromFactionOrGenerated(a_actor);
			SetNPCTraits(a_actor, traits);
			Set(a_actor, g_f.hasPersonality, 1);
			SetVirginFactions(a_actor, VirginGenerated(a_actor));
			// DOMPAH.CheckTrainingFactions: returns at once without paradise_halls.esm
			return traits;
		}

		std::vector<float> PersonalityFromFactionOrReadOrGenerated(RE::Actor* a_actor)  // 5061
		{
			if (OpenActorJSON(a_actor, false).empty()) {
				return PersonalityFromFactionOrGenerated(a_actor);
			}
			auto traits = TraitsFromFactionOrReadOrGenerated(a_actor);
			SetNPCTraits(a_actor, traits);
			Set(a_actor, g_f.hasPersonality, 1);
			SetVirginFactions(a_actor, VirginReadOrGenerated(a_actor));
			TrainingFromJson(a_actor);
			ActorKinksRead(a_actor);
			return traits;
		}

		std::vector<float> GetNPCTraits(RE::Actor* a_actor);

		float FacetValueByName(RE::Actor* a_actor, std::string_view a_name);

		void CheckPotentialSlaverFaction(RE::Actor* a_actor, const std::vector<float>& a_traits)  // 4727
		{
			if (Raw(a_actor, g_f.potentialSlaver) == 1 && !Member(a_actor, g_f.actorFaction)) {
				return;
			}
			if (RelationshipRank(a_actor, Player()) >= 4) {
				Set(a_actor, g_f.potentialSlaver, 1);
			} else if (Member(a_actor, g_f.moodInLove) || Member(a_actor, g_f.moodLoyal)) {
				if (Raw(a_actor, g_f.trainSubmission) > 70 && Raw(a_actor, g_f.trainRespect) > 70 && Raw(a_actor, g_f.trainResignation) > 70) {
					Set(a_actor, g_f.potentialSlaver, 1);
				} else {
					Drop(a_actor, g_f.potentialSlaver);
				}
			} else if (a_traits.size() >= 6 && a_traits[0] < 34.0f && a_traits[5] < 50.0f) {
				const float ins = FacetValueByName(a_actor, "insensitivity");  // from the stored (integer) ranks
				float       rank = a_traits[0] * 2.0f;
				rank = 150.0f - rank;
				rank = rank - a_traits[5];
				float i = ins - 1.0f;
				i = i * 100.0f;
				rank = rank + i;
				rank = rank / 2.0f;
				// Q8: DOM01.GetEnforcerModifier(PlayerRef) comes from the player's mind, which is not ported. The
				// neutral divisor 1.0 is used (> 0.1, so the original's "rank / modifier" branch).
				constexpr float enforcer = 1.0f;
				rank = enforcer > 0.1f ? rank / enforcer : rank * 10.0f;
				// DoM bug, fixed: a rank above 127 was capped and then never written
				if (rank < 1.0f) {
					Drop(a_actor, g_f.potentialSlaver);
				} else {
					Set(a_actor, g_f.potentialSlaver, static_cast<int>(std::min(rank, 127.0f)));
				}
			} else if (Member(a_actor, g_f.potentialSlaver)) {
				Drop(a_actor, g_f.potentialSlaver);
			}
		}

		std::vector<float> GetNPCTraits(RE::Actor* a_actor)  // 4660
		{
			if (!a_actor) {
				return {};
			}
			std::scoped_lock lock(g_lock);
			if (Member(a_actor, g_f.hasPersonality)) {
				if (Raw(a_actor, g_f.hasPersonality) == 0) {
					// "being generated": a native generation never leaves this behind, only an interrupted Papyrus one.
					// The original waits up to 10 s and then forces rank 1; there is nothing to wait for here.
					logger::info("personality: {} {:08X} was left half generated - marked as done", Name(a_actor), a_actor->GetFormID());
					Set(a_actor, g_f.hasPersonality, 1);
				}
				return TraitsFromFactions(a_actor);
			}
			Set(a_actor, g_f.hasPersonality, 0);
			g_last = {};
			auto traits = ReadJsonFor(a_actor) ? PersonalityFromFactionOrReadOrGenerated(a_actor) : PersonalityFromFactionOrGenerated(a_actor);
			CheckPotentialSlaverFaction(a_actor, traits);
			const auto& t = traits;
			logger::info("personality: {} {:08X} traits {:.1f} {:.1f} {:.1f} {:.1f} {:.1f} {:.1f} / {:.1f} {:.1f} {:.1f} {:.1f} {:.1f} {:.1f} (seed {}{}, {})",
				Name(a_actor), a_actor->GetFormID(), t[0], t[1], t[2], t[3], t[4], t[5], t[6], t[7], t[8], t[9], t[10], t[11], g_last.seed,
				g_last.offset ? std::format(" offset {}", *g_last.offset) : std::string{}, g_last.source);
			return traits;
		}

		// =========================================================================================== facets

		int FacetIndex(const std::vector<std::string>& a_names, std::string_view a_name)  // Get{,Inverse}FacetIndexByName
		{
			if (a_name.empty() || Data::Same(a_name, "undefined")) {
				return -1;
			}
			for (std::size_t i = 0; i < a_names.size(); ++i) {
				if (Data::Same(a_name, a_names[i])) {
					return static_cast<int>(i);
				}
			}
			return -1;
		}

		std::string NameByIndex(const std::vector<std::string>& a_names, int a_index)  // Get*NameByIndex: "undefined"
		{
			return a_index >= 0 && a_index < static_cast<int>(a_names.size()) ? a_names[a_index] : "undefined";
		}

		float Pick(const std::vector<float>& a_traits, int a_number)  // positive n: T[n-1], negative n: 100 - T[-n-1]
		{
			const bool  invert = a_number < 0;
			const int   n = invert ? -a_number : a_number;
			const float v = n >= 1 && n <= static_cast<int>(a_traits.size()) ? a_traits[n - 1] : 0.0f;  // Papyrus reads 0 out of range
			return invert ? 100.0f - v : v;
		}

		float FacetFromMods(int a_facet, const std::vector<float>& a_traits, int a_sign)  // GetFacetByIndex 616 / Inverse 660
		{
			const auto& t = Data::Get();
			if (a_facet < 0 || a_facet >= static_cast<int>(t.facetMod1.size()) || a_traits.size() < 12) {
				return 0.5f;
			}
			const auto mod = [&](const std::vector<std::int32_t>& a_list) { return a_facet < static_cast<int>(a_list.size()) ? a_sign * a_list[a_facet] : 0; };
			return GetFacet(Pick(a_traits, mod(t.facetMod1)), Pick(a_traits, mod(t.facetMod2)), Pick(a_traits, mod(t.facetMod3)));
		}

		float FacetValueByName(RE::Actor* a_actor, std::string_view a_name)  // GetFacetValueByName 4834
		{
			const auto& t = Data::Get();
			if (const int k = FacetIndex(t.facetNames, a_name); k >= 0) {
				return FacetFromMods(k, GetNPCTraits(a_actor), 1);
			}
			if (const int k = FacetIndex(t.facetInverse, a_name); k >= 0) {
				return FacetFromMods(k, GetNPCTraits(a_actor), -1);
			}
			logger::info("personality: GetFacetValueByName - no facet named '{}' (0.5)", a_name);
			return 0.5f;
		}

		float FlatModifier(int a_index, const std::vector<float>& a_traits)  // GetFlatModifier 7850
		{
			const int   k = a_index * 7;
			const float mod = (a_index == 2 || a_index == 5) ? FacetFromMods(k, a_traits, -1) : FacetFromMods(k, a_traits, 1);
			return ModifierToFacet(mod);
		}

		// =========================================================================================== self-test

		// contract 2.4: four seeds -> U1..U3 and Random3N #1..#4 (float bits, RandomFlat off)
		void SelfTest()
		{
			struct Row
			{
				std::int32_t                  local;
				std::optional<std::int32_t>   offset;
				std::int32_t                  seed;
				std::array<std::uint32_t, 3>  u;
				std::array<std::uint32_t, 4>  r;
			};
			static const Row rows[]{
				{ 0x0A2C8E, std::nullopt, -442350735, { 0x3E084AAB, 0x3E041231, 0x3F4B1C5A }, { 0x420B8B64, 0x428898C4, 0x428038A3, 0x42A9558A } },
				{ 0x013BBF, std::nullopt, 1358291266, { 0x3F3CBE6B, 0x3F7C09A3, 0x3F6705C7 }, { 0x42B072AC, 0x41F3A142, 0x41E770B4, 0x420FFF30 } },
				{ 0x03DEE5, -128, 2093517736, { 0x3E40F94A, 0x3F2CE0DD, 0x3F30CC8B }, { 0x424F653C, 0x4210019B, 0x41B5969C, 0x4259A1E4 } },
				{ 0x03DEE5, 127, 2094603271, { 0x3EF26AFB, 0x3F239A69, 0x3F66F5C6 }, { 0x42870082, 0x41814655, 0x423E79BF, 0x424FC3F7 } },
			};
			int        passed = 0, total = 0;
			const auto check = [&](bool a_ok, std::string_view a_what, std::uint32_t a_got, std::uint32_t a_want) {
				++total;
				if (a_ok) {
					++passed;
				} else {
					logger::error("personality: self-test {} = {:08X}, expected {:08X}", a_what, a_got, a_want);
				}
			};
			for (const auto& row : rows) {
				const auto seed = SeedFor(row.local, row.offset);
				check(seed == row.seed, std::format("seed {:06X}/{}", row.local, row.offset ? std::to_string(*row.offset) : "unique"),
					static_cast<std::uint32_t>(seed), static_cast<std::uint32_t>(row.seed));
				auto s = seed;
				for (std::size_t i = 0; i < 3; ++i) {
					const auto bits = std::bit_cast<std::uint32_t>(Uniform(s));
					check(bits == row.u[i], std::format("{:06X} U{}", row.local, i + 1), bits, row.u[i]);
				}
				s = seed;
				for (std::size_t i = 0; i < 4; ++i) {
					const auto bits = std::bit_cast<std::uint32_t>(Random3N(s, false));
					check(bits == row.r[i], std::format("{:06X} Random3N #{}", row.local, i + 1), bits, row.r[i]);
				}
			}
			// 0x0A2C8E: seed after three draws and after the twelve Random3N of a generation
			auto s = SeedFor(0x0A2C8E, std::nullopt);
			for (int i = 0; i < 3; ++i) {
				Uniform(s);
			}
			check(s == -1703816508, "0A2C8E seed after 3 draws", static_cast<std::uint32_t>(s), static_cast<std::uint32_t>(-1703816508));
			s = SeedFor(0x0A2C8E, std::nullopt);
			for (int i = 0; i < 12; ++i) {
				Random3N(s, false);
			}
			check(s == -120815987, "0A2C8E seed after 12 Random3N", static_cast<std::uint32_t>(s), static_cast<std::uint32_t>(-120815987));
			if (passed == total) {
				logger::info("personality: self-test {}/{}", passed, total);
			} else {
				logger::error("personality: self-test {}/{} - the generator does NOT reproduce Diary of Mine's numbers", passed, total);
			}
		}

		// =========================================================================================== shim

		RE::Actor* ActorArg(Shim::Call& a_call, std::size_t a_index) { return a_call.Arg<RE::Actor*>(a_index); }

		void DefineHandlers()
		{
			using C = Shim::Call;
			const auto G = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Generator", a_fn, std::move(a_handler)); };
			const auto locked = [](auto&& a_fn) {
				return [fn = std::forward<decltype(a_fn)>(a_fn)](C& c) {
					std::scoped_lock lock(g_lock);
					fn(c);
				};
			};

			// --- traits
			G("GetNPCTraits", [](C& c) {
				if (auto* a = ActorArg(c, 0)) {
					c.Return(GetNPCTraits(a));
				}
			});
			G("GetTraitsFromFactions", [](C& c) {
				if (auto* a = ActorArg(c, 0)) {
					c.Return(TraitsFromFactions(a));
				}
			});
			G("GetTraitsGenerated", locked([](C& c) {
				if (auto* a = ActorArg(c, 0)) {
					c.Return(TraitsGenerated(a));
				}
			}));
			G("GetTraitsFromFactionOrGenerated", locked([](C& c) {
				if (auto* a = ActorArg(c, 0)) {
					c.Return(TraitsFromFactionOrGenerated(a));
				}
			}));
			G("GetTraitsFromFactionOrReadOrGenerated", locked([](C& c) {
				if (auto* a = ActorArg(c, 0)) {
					c.Return(TraitsFromFactionOrReadOrGenerated(a));
				}
			}));
			G("GetPersonalityFromFactionOrGenerated", locked([](C& c) {
				if (auto* a = ActorArg(c, 0)) {
					c.Return(PersonalityFromFactionOrGenerated(a));
				}
			}));
			G("GetPersonalityFromFactionOrReadOrGenerated", locked([](C& c) {
				if (auto* a = ActorArg(c, 0)) {
					c.Return(PersonalityFromFactionOrReadOrGenerated(a));
				}
			}));
			G("GetTraitValueFromJSON", [](C& c) {
				c.Return(TraitValueFromJSON(Data::Open(c.Arg<std::string>(0)), c.Arg<std::int32_t>(1)));
			});
			G("ReadBaseTraits", [](C& c) {
				if (auto* a = ActorArg(c, 0)) {
					c.Return(ReadBaseTraits(a));
				}
			});
			G("CheckPotentialSlaverFaction", locked([](C& c) {
				if (auto* a = ActorArg(c, 0)) {
					CheckPotentialSlaverFaction(a, c.Arg<std::vector<float>>(1));
				}
			}));
			G("GetTraitBonus", [](C& c) { c.Return(std::vector<float>(Data::Bonus(c.Arg<std::string>(0)))); });
			G("GetTraitBonusForActor", locked([](C& c) {
				if (auto* a = ActorArg(c, 0)) {
					const auto b = TraitBonusForActor(a);
					c.Return(std::vector<float>(b.begin(), b.end()));
				}
			}));

			// --- the seeded generator (the stream is shared with the native generation)
			G("RandomUniform", locked([](C& c) { c.Return(Uniform()); }));
			G("RandomFlat", locked([](C& c) { c.Return(Uniform()); }));
			G("Random3N", locked([](C& c) { c.Return(Random3N()); }));
			G("Random3P", locked([](C& c) { c.Return(Random3P(c.Arg<float>(0))); }));
			G("Random3Bonus", locked([](C& c) { c.Return(Random3P(c.Arg<float>(0))); }));
			G("Random3GenderBonus", locked([](C& c) { c.Return(Random3Scaled(c.Arg<float>(0), "TraitGenderBonus")); }));
			G("Random3RaceBonus", locked([](C& c) { c.Return(Random3Scaled(c.Arg<float>(0), "TraitRaceBonus")); }));
			G("Random3AgeBonus", locked([](C& c) { c.Return(Random3Scaled(c.Arg<float>(0), "TraitAgeBonus")); }));
			G("Random3JobBonus", locked([](C& c) { c.Return(Random3Scaled(c.Arg<float>(0), "TraitJobBonus")); }));
			G("Random3ClassBonus", locked([](C& c) { c.Return(Random3Scaled(c.Arg<float>(0), "TraitClassBonus")); }));
			G("Random3PlaceBonus", locked([](C& c) { c.Return(Random3Scaled(c.Arg<float>(0), "TraitPlaceBonus")); }));
			G("RandomTriangle", locked([](C& c) {
				float r = Uniform();
				r = r + Uniform();
				c.Return(50.0f * r);
			}));
			G("RandomGaussianApprox", locked([](C& c) {
				float r = Uniform();
				r = r + Uniform();
				r = r + Uniform();
				r = r + Uniform();
				c.Return(25.0f * r);
			}));

			// --- race predicates
			G("GetRaceString", [](C& c) { c.Return(RaceString(ActorArg(c, 0))); });
			G("IsChild", [](C& c) { c.Return(IsChild(ActorArg(c, 0), c.Arg<std::string>(1))); });
			G("IsElder", [](C& c) { c.Return(IsElder(ActorArg(c, 0), c.Arg<std::string>(1))); });
			G("IsYoungAdult", [](C& c) { c.Return(IsYoungAdult(ActorArg(c, 0), c.Arg<std::string>(1))); });
			G("IsVampire", [](C& c) { c.Return(IsVampire(ActorArg(c, 0), c.Arg<std::string>(1))); });
			G("IsSameRace", [](C& c) { c.Return(SameRace(c.Arg<RE::TESRace*>(0), c.Arg<RE::TESRace*>(1))); });
			G("GetNormalRace", [](C& c) {
				if (auto* r = NormalRace(c.Arg<RE::TESRace*>(0))) {
					c.Return(r);
				}
			});
			G("GetRaceVampire", [](C& c) {
				if (auto* r = VampireRace(c.Arg<RE::TESRace*>(0))) {
					c.Return(r);
				}
			});
			G("GetRaceIndex", [](C& c) { c.Return(RaceIndex(ActorArg(c, 0), c.Arg<std::string>(1))); });

			// --- origin
			G("GetPlaceOfOriginIndex", [](C& c) { c.Return(PlaceOfOrigin(ActorArg(c, 0))); });
			G("GetJobOfOriginIndex", [](C& c) { c.Return(JobOfOrigin(ActorArg(c, 0))); });
			G("GetEmployerOfOriginIndex", [](C& c) { c.Return(EmployerOfOrigin(ActorArg(c, 0))); });
			G("GetTrainerOfOriginIndex", [](C& c) { c.Return(TrainerOfOrigin(ActorArg(c, 0))); });
			G("GetClassOfOriginIndex", [](C& c) { c.Return(ClassOfOrigin(ActorArg(c, 0))); });
			G("SetPlaceOfOrigin", [](C& c) { SetOrigin(ActorArg(c, 0), g_f.placeOrigin, c.Arg<std::int32_t>(1)); });
			G("SetJobOfOrigin", [](C& c) { SetOrigin(ActorArg(c, 0), g_f.jobOrigin, c.Arg<std::int32_t>(1)); });
			G("SetEmployerOfOrigin", [](C& c) { SetOrigin(ActorArg(c, 0), g_f.employerOrigin, c.Arg<std::int32_t>(1)); });
			G("SetTrainerOfOrigin", [](C& c) { SetOrigin(ActorArg(c, 0), g_f.trainerOrigin, c.Arg<std::int32_t>(1)); });
			G("SetClassOfOrigin", [](C& c) { SetOrigin(ActorArg(c, 0), g_f.classOrigin, c.Arg<std::int32_t>(1)); });
			G("GetPlaceNameByIndex", [](C& c) { c.Return(PlaceName(c.Arg<std::int32_t>(0))); });
			G("GetJobNameByIndex", [](C& c) { c.Return(JobName(c.Arg<std::int32_t>(0))); });
			G("GetEmployerNameByIndex", [](C& c) { c.Return(IndexedName(Data::Get().employerDescs, c.Arg<std::int32_t>(0))); });
			G("GetTrainerNameByIndex", [](C& c) { c.Return(IndexedName(Data::Get().trainerDescs, c.Arg<std::int32_t>(0))); });
			G("GetClassNameByIndex", [](C& c) { c.Return(IndexedName(Data::Get().classDescs, c.Arg<std::int32_t>(0))); });
			const auto D = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Diary", a_fn, std::move(a_handler)); };
			D("GetPlaceOfOriginName", [](C& c) { c.Return(PlaceOfOriginName(ActorArg(c, 0))); });
			D("GetJobOfOriginName", [](C& c) { c.Return(JobOfOriginName(ActorArg(c, 0))); });
			D("GetEmployerOfOriginName", [](C& c) { c.Return(EmployerOfOriginName(ActorArg(c, 0))); });
			D("GetTrainerOfOriginName", [](C& c) { c.Return(TrainerOfOriginName(ActorArg(c, 0))); });
			D("GetClassOfOriginName", [](C& c) { c.Return(ClassOfOriginName(ActorArg(c, 0))); });

			// --- virginity
			G("GetVaginalVirginDefaultStatus", locked([](C& c) { c.Return(VirginDefault(ActorArg(c, 0), kVaginal)); }));
			G("GetGangVirginDefaultStatus", locked([](C& c) { c.Return(VirginDefault(ActorArg(c, 0), kGang)); }));
			G("GetAnalVirginDefaultStatus", locked([](C& c) { c.Return(VirginDefault(ActorArg(c, 0), kAnal)); }));
			G("GetOralVirginDefaultStatus", locked([](C& c) { c.Return(VirginDefault(ActorArg(c, 0), kOral)); }));
			G("GetSameVirginDefaultStatus", locked([](C& c) { c.Return(VirginDefault(ActorArg(c, 0), kSame)); }));
			G("GetVirginStatusGenerated", locked([](C& c) {
				if (auto* a = ActorArg(c, 0)) {
					c.Return(VirginGenerated(a));
				}
			}));
			G("GetVirginStatusReadOrGenerated", locked([](C& c) {
				if (auto* a = ActorArg(c, 0)) {
					c.Return(VirginReadOrGenerated(a));
				}
			}));
			G("GetVirginStatus", locked([](C& c) {
				if (auto* a = ActorArg(c, 0)) {
					c.Return(VirginStatus(a));
				}
			}));
			G("SetVirginStatusFactions", [](C& c) { SetVirginFactions(ActorArg(c, 0), c.Arg<std::vector<std::int32_t>>(1)); });
			G("SetVirginStatus", [](C& c) { SetVirginFactions(ActorArg(c, 0), c.Arg<std::vector<std::int32_t>>(1)); });

			// --- training read from the actor's JSON file
			G("GetTrainingStatsFromFactionsOrRead", [](C& c) {
				if (auto* a = ActorArg(c, 0)) {
					TrainingFromJson(a);
				}
			});

			// --- kinks
			G("GetNumberOfKinks", [](C& c) { c.Return(NumberOfKinks(ActorArg(c, 0))); });
			G("GetHiddenKinksNumber", [](C& c) { c.Return(JsonKinksNumber(ActorArg(c, 0), c.Arg<std::int32_t>(1), c.Arg<std::int32_t>(2), "hiddenkink")); });
			G("GetKnownKinksNumber", [](C& c) { c.Return(JsonKinksNumber(ActorArg(c, 0), c.Arg<std::int32_t>(1), c.Arg<std::int32_t>(2), "knownkink")); });
			G("GetHiddenKink", [](C& c) { c.Return(JsonKink(ActorArg(c, 0), c.Arg<std::int32_t>(1), c.Arg<std::int32_t>(2), "hiddenkink")); });
			G("GetKnownKink", [](C& c) { c.Return(JsonKink(ActorArg(c, 0), c.Arg<std::int32_t>(1), c.Arg<std::int32_t>(2), "knownkink")); });
			G("GetActorKinksRead", [](C& c) {
				if (auto* a = ActorArg(c, 0)) {
					ActorKinksRead(a);
				}
			});
			const auto K = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Core", a_fn, std::move(a_handler)); };
			K("GetJSONKinkReasonNameByIndex", [](C& c) { c.Return(Data::KinkNameByIndex(c.Arg<std::int32_t>(0), c.Arg<std::int32_t>(1))); });
			K("GetJSONKinkReasonIndexByName", [](C& c) { c.Return(Data::KinkIndexByName(c.Arg<std::string>(0))); });
			K("GetJSONKinkReasonName", [](C& c) { c.Return(Data::KinkNameByKey(c.Arg<std::string>(0), false)); });
			K("GetJSONKinkReasonNameForMales", [](C& c) { c.Return(Data::KinkNameByKey(c.Arg<std::string>(0), true)); });
			K("GetJSONNumberOfKinkReasons", [](C& c) { c.Return(static_cast<std::int32_t>(Data::Get().kinkKeys.size())); });
			K("FilterKink", [](C& c) { c.Return(FilterKink(c.Arg<std::int32_t>(0), c.Arg<std::int32_t>(1), ActorArg(c, 2))); });
			Shim::Quiet("DOM_Core", "SetJSONKinkReasons");  // the table is loaded natively at data load

			// --- JSON file lookup
			G("OpenActorJSON", [](C& c) { c.Return(OpenActorJSON(ActorArg(c, 0), false)); });
			G("OpenActorDefaultJSON", [](C& c) { c.Return(OpenActorJSON(ActorArg(c, 0), true)); });

			// --- facets
			G("GetFacet", [](C& c) { c.Return(GetFacet(c.Arg<float>(0), c.Arg<float>(1), c.Arg<float>(2))); });
			G("GetFacetByIndex", [](C& c) { c.Return(FacetFromMods(c.Arg<std::int32_t>(0), c.Arg<std::vector<float>>(1), 1)); });
			G("GetInverseFacetByIndex", [](C& c) { c.Return(FacetFromMods(c.Arg<std::int32_t>(0), c.Arg<std::vector<float>>(1), -1)); });
			G("IsFacetDependsOn", [](C& c) {  // 583
				const int   k = c.Arg<std::int32_t>(0);
				const int   trait = c.Arg<std::int32_t>(1);
				const auto& t = Data::Get();
				if (trait < 0) {
					c.Return(true);
					return;
				}
				bool       hit = false;
				const auto at = [&](const std::vector<std::int32_t>& a_list) { return k >= 0 && k < static_cast<int>(a_list.size()) && std::abs(a_list[k]) == trait + 1; };
				hit = at(t.facetMod1) || at(t.facetMod2) || at(t.facetMod3);
				c.Return(hit);
			});
			G("GetFacetValueByName", [](C& c) { c.Return(FacetValueByName(ActorArg(c, 0), c.Arg<std::string>(1))); });
			G("GetFacetValueByIndex", [](C& c) {  // 4861. DoM bug, fixed: the inverse index was -ifacet+1 (two facets off)
				const auto traits = GetNPCTraits(ActorArg(c, 0));
				const int  f = c.Arg<std::int32_t>(1);
				c.Return(f > 0 ? FacetFromMods(f - 1, traits, 1) : FacetFromMods(-f - 1, traits, -1));
			});
			G("GetFlatModifier", [](C& c) { c.Return(FlatModifier(c.Arg<std::int32_t>(0), c.Arg<std::vector<float>>(1))); });
			G("GetNPCFeelings", [](C& c) {
				if (auto* a = ActorArg(c, 0)) {
					const auto f = GetNPCFeelings(a);
					c.Return(std::vector<float>(f.begin(), f.end()));
				}
			});
			G("GetFacetIndexByName", [](C& c) { c.Return(FacetIndex(Data::Get().facetNames, c.Arg<std::string>(0))); });
			G("GetInverseFacetIndexByName", [](C& c) { c.Return(FacetIndex(Data::Get().facetInverse, c.Arg<std::string>(0))); });
			G("GetFacetNameByIndex", [](C& c) { c.Return(NameByIndex(Data::Get().facetNames, c.Arg<std::int32_t>(0))); });
			G("GetInverseFacetNameByIndex", [](C& c) { c.Return(NameByIndex(Data::Get().facetInverse, c.Arg<std::int32_t>(0))); });
			G("GetModifierNameByIndex", [](C& c) { c.Return(NameByIndex(Data::Get().modifierNames, c.Arg<std::int32_t>(0))); });
			G("GetInverseModifierNameByIndex", [](C& c) { c.Return(NameByIndex(Data::Get().invmodNames, c.Arg<std::int32_t>(0))); });
			G("GetTraitNameByIndex", [](C& c) { c.Return(NameByIndex(Data::Get().traitNames, c.Arg<std::int32_t>(0))); });

			// --- DOM_Util (static)
			const auto U = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Util", a_fn, std::move(a_handler)); };
			U("GetLocalFormID", [](C& c) { c.Return(GetLocalFormID(c.Arg<RE::TESForm*>(0))); });
			U("ConvertIDToHex", [](C& c) { c.Return(ConvertIDToHex(c.Arg<std::int32_t>(0))); });
			U("FacetToModifier", [](C& c) { c.Return(FacetToModifier(c.Arg<float>(0))); });
			U("ModifierToFacet", [](C& c) { c.Return(ModifierToFacet(c.Arg<float>(0))); });
			U("IsSmallKink", [](C& c) { c.Return(IsSmallKink(c.Arg<std::int32_t>(0))); });
		}
	}

	// =============================================================================================== public

	std::int32_t GetLocalFormID(const RE::TESForm* a_form)  // DOM_Util:845
	{
		if (!a_form) {
			return 0;
		}
		const auto id = a_form->GetFormID();
		return static_cast<std::int32_t>((id & 0xFF000000u) == 0xFE000000u ? (id & 0x00000FFFu) : (id & 0x00FFFFFFu));
	}

	float FacetToModifier(float a_facet)  // DOM_Util:664
	{
		const float f = a_facet;
		if (f < 0.34f) {
			if (f < 0.08f) {
				const float m = f * 0.1f;
				return m + 0.0005f;
			}
			if (f < 0.16f) {
				const float m = f * 0.4f;
				return m + 0.016f;
			}
			const float m = f * 0.2f;
			return m + 0.092f;
		}
		if (f < 0.66f) {
			return f;
		}
		if (f < 0.84f) {
			const float m = f * 0.8f;
			return m + 0.328f;
		}
		if (f < 0.92f) {
			const float m = f * 6.25f;
			return m - 3.75f;
		}
		const float m = f * 25.0f;
		return m - 20.0f;
	}

	float ModifierToFacet(float a_modifier)  // DOM_Util:692
	{
		const float mod = a_modifier;
		float       f;
		if (mod < 0.01f) {
			f = mod - 0.0005f;
			f = f / 0.1f;
		} else if (mod < 0.08f) {
			f = mod - 0.016f;
			f = f / 0.4f;
		} else if (mod < 0.16f) {
			f = mod - 0.092f;
			f = f / 0.2f;
		} else if (mod < 0.66f) {
			f = mod;
		} else if (mod < 1.0f) {
			f = mod - 0.328f;
			f = f / 0.8f;
		} else if (mod < 2.0f) {
			f = mod + 3.75f;
			f = f / 6.25f;
		} else {
			f = mod + 20.0f;
			f = f / 25.0f;
		}
		return f * 100.0f;
	}

	float GetFacet(float a_trait, float a_prismA, float a_prismB)  // 600
	{
		float f = 3.0f * a_trait;
		const float a = 2.0f * a_prismA;
		f = f + a;
		f = f + a_prismB;
		f = f / 600.0f;
		if (f < 0.0f) {
			f = 0.0f;
		} else if (f > 100.0f) {
			f = 100.0f;
		}
		return FacetToModifier(f);
	}

	float GetFacetByIndex(int a_facet, const std::vector<float>& a_traits) { return FacetFromMods(a_facet, a_traits, 1); }
	float GetInverseFacetByIndex(int a_facet, const std::vector<float>& a_traits) { return FacetFromMods(a_facet, a_traits, -1); }

	void ReadTrainingFromJson(RE::Actor* a_actor)  // DOM_Generator.GetTrainingStatsFromFactionsOrRead 6690, for CoreLib
	{
		if (a_actor) {
			std::scoped_lock lock(g_lock);
			TrainingFromJson(a_actor);
		}
	}

	float GetFacetValueByName(RE::Actor* a_actor, std::string_view a_name)
	{
		std::scoped_lock lock(g_lock);
		return FacetValueByName(a_actor, a_name);
	}

	std::array<float, 6> GetNPCFeelings(RE::Actor* a_actor)  // 7828
	{
		std::scoped_lock     lock(g_lock);
		std::array<float, 6> out{};
		const auto           traits = GetNPCTraits(a_actor);
		for (int i = 0; i < 6; ++i) {
			out[i] = FlatModifier(i, traits);
		}
		return out;
	}

	int GetNumberOfKinks(RE::Actor* a_actor) { return NumberOfKinks(a_actor); }

	bool AllowKink(int a_kink, int a_sex, RE::Actor* a_actor) { return FilterKink(a_kink, a_sex, a_actor); }
	int  GetHiddenKinksNumber(RE::Actor* a_actor, int a_sex, int a_max) { return JsonKinksNumber(a_actor, a_sex, a_max, "hiddenkink"); }
	int  GetHiddenKink(RE::Actor* a_actor, int a_sex, int a_index) { return JsonKink(a_actor, a_sex, a_index, "hiddenkink"); }
	int  GetKnownKinksNumber(RE::Actor* a_actor, int a_sex, int a_max) { return JsonKinksNumber(a_actor, a_sex, a_max, "knownkink"); }
	int  GetKnownKink(RE::Actor* a_actor, int a_sex, int a_index) { return JsonKink(a_actor, a_sex, a_index, "knownkink"); }

	// DOM_Generator.GetRaceSexMultiplier 4115
	float GetRaceSexMultiplier(RE::Actor* a_actor)
	{
		auto* base = Base(a_actor);
		if (!base) {
			return 0.0f;
		}
		const std::string race = RaceString(a_actor);
		if (IsChild(a_actor, race)) {
			return 0.0f;
		}
		auto* normal = NormalRace(base->GetRace());
		if (!normal) {
			return 0.0f;
		}
		const bool  female = base->GetSex() == RE::SEX::kFemale;
		const auto& values = Data::Bonus(female ? "racefemalevalue" : "racemalevalue");
		const auto& forms = Data::Get().raceForms;
		float       multiplier = 1.0f;
		for (std::size_t i = 0; i < forms.size() && i < values.size(); ++i) {
			if (SameRace(normal, forms[i]) && values[i] > 0.0f) {
				multiplier *= values[i];
			}
		}
		if (IsVampire(a_actor, race)) {
			multiplier *= 0.3f;  // "No one wants that sick stuff"
		}
		if (IsElder(a_actor, race)) {
			auto* av = a_actor->AsActorValueOwner();
			const float magicka = av ? av->GetBaseActorValue(RE::ActorValue::kMagicka) : 0.0f;
			const float health = av ? av->GetBaseActorValue(RE::ActorValue::kHealth) : 0.0f;
			const float stamina = av ? av->GetBaseActorValue(RE::ActorValue::kStamina) : 0.0f;
			multiplier *= (magicka > health || magicka > stamina) ? 1.8f : 0.5f;  // a wise elder, or just an old actor
		}
		return multiplier;
	}

	// DOM_Generator.getActorPrice 8371
	int GetActorPrice(RE::Actor* a_actor)
	{
		auto* base = Base(a_actor);
		auto* av = a_actor ? a_actor->AsActorValueOwner() : nullptr;
		if (!base || !av) {
			return 100;
		}
		const float base_health = av->GetBaseActorValue(RE::ActorValue::kHealth) / 100.0f;
		const float base_stamina = av->GetBaseActorValue(RE::ActorValue::kStamina) / 100.0f;
		const float base_magicka = av->GetBaseActorValue(RE::ActorValue::kMagicka) / 100.0f;
		// DoM bug, fixed: GetFactionRank answers -2 for a training faction the actor is not in, which pulled the price
		// down (or below zero for the products); a missing training counts as 0
		const auto rank = [&](const char* a_faction) { return static_cast<float>(std::max(0, Registry::Rank(a_actor, a_faction))); };
		float train = 1.0f;
		train *= (rank("DOMTrainSubmission") / 60.0f) + 0.34f;
		train *= (rank("DOMTrainResignation") / 60.0f) + 0.34f;
		train *= (rank("DOMTrainHumiliation") / 60.0f) + 0.34f;
		train *= (rank("DOMTrainRespect") / 60.0f) + 0.34f;
		train += rank("DOMTrainAnal") / 200.0f + rank("DOMTrainOral") / 200.0f + rank("DOMTrainVaginal") / 200.0f + rank("DOMTrainCombat") / 100.0f +
		         rank("DOMTrainPose") / 150.0f + rank("DOMTrainHouse") / 200.0f + rank("DOMTrainAnger") / 200.0f + rank("DOMTrainFear") / 200.0f +
		         rank("DOMTrainWorking") / 200.0f;
		train += 1.0f;
		const float weight = (base->weight / 50.0f) + 0.5f;
		float       base_value = (base_health + base_stamina + base_magicka) * 100.0f;
		float       mood_modifier = 0.25f;
		if (Registry::In(a_actor, "DOMMoodBroken")) {
			mood_modifier = 0.5f;
		} else if (Registry::In(a_actor, "DOMMoodLoyal")) {
			mood_modifier = 0.75f;
		} else if (Registry::In(a_actor, "DOMMoodInlove")) {
			mood_modifier = 1.0f;
		}
		base_value = base_value * GetRaceSexMultiplier(a_actor) * train * weight;
		int value = static_cast<int>(mood_modifier * base_value) + 100;  // floor price
		return std::max(value, 100);
	}

	std::array<float, 12> Ensure(RE::Actor* a_actor)
	{
		std::array<float, 12> out{};
		const auto            traits = GetNPCTraits(a_actor);
		for (std::size_t i = 0; i < out.size() && i < traits.size(); ++i) {
			out[i] = traits[i];
		}
		return out;
	}

	Profile OnCaptured(RE::Actor* a_actor)  // DOM_Mind.SetPersonality 1072, the generated part
	{
		Profile p;
		if (!a_actor) {
			return p;
		}
		std::scoped_lock lock(g_lock);
		const auto       traits = GetNPCTraits(a_actor);  // 1083 -> SetDefaultTraits
		for (std::size_t i = 0; i < 12 && i < traits.size(); ++i) {
			p.traits[i] = traits[i];
		}
		const auto base = ReadBaseTraits(a_actor);  // 1086 -> SetBaseTraits: -1 takes the current trait
		for (std::size_t i = 0; i < 12; ++i) {
			p.base[i] = base[i] == -1.0f ? p.traits[i] : base[i];
		}
		TrainingFromJson(a_actor);  // 1096 GetTrainingStatsFromFactionsOrRead
		const auto virginity = VirginStatus(a_actor);  // 1158 GetVirginStatus -> DOM_Mind.SetVirginStatus
		for (std::size_t i = 0; i < p.virginity.size() && i < virginity.size(); ++i) {
			p.virginity[i] = virginity[i];
		}
		SetVirginFactions(a_actor, virginity);

		KinkSlots kinks;  // 1177 SetKinks(0) on the slots ClearValues emptied
		kinks.actor = a_actor;
		kinks.sex = Sex(a_actor);
		kinks.SetKinks(p.traits[9]);  // PRISM_Submissivity
		p.hiddenKinks = kinks.hidden;
		p.knownKinks = kinks.known;
		p.hiddenCount = kinks.hiddenNb;
		p.knownCount = kinks.knownNb;
		p.valid = true;

		logger::info("personality: captured {} {:08X} - virginity {} {} {} {} {}, hidden kinks {} [{} {} {} {} {} {} {} {}], known {}", Name(a_actor),
			a_actor->GetFormID(), p.virginity[0], p.virginity[1], p.virginity[2], p.virginity[3], p.virginity[4], p.hiddenCount, p.hiddenKinks[0],
			p.hiddenKinks[1], p.hiddenKinks[2], p.hiddenKinks[3], p.hiddenKinks[4], p.hiddenKinks[5], p.hiddenKinks[6], p.hiddenKinks[7], p.knownCount);
		return p;
	}

	void Define()
	{
		Settings::Define("PersonalityFromJson", "Chains of Dominion", "Personality", "Read NPC personalities from Diary of Mine's JSON files",
			"On: an NPC with a file in StorageUtilData\\Diary Of Mine gets the traits written there instead of generated ones. "
			"Replaces Diary of Mine's 'Load actor personality from JSON file?' question.",
			"bool", 1);
		DefineHandlers();
	}

	void Install()
	{
		Data::Load();
		BindForms();
		const auto& t = Data::Get();
		if (t.traitNames.size() != 13 || t.facetMod1.size() != 45 || t.raceForms.size() != 17 || t.raceDescs.size() != 17) {
			logger::warn("personality: unexpected table sizes (trait names {}, facets {}, race forms {}, race names {}) - Diary of Mine 8.5.6f has 13 / 45 / 17 / 17",
				t.traitNames.size(), t.facetMod1.size(), t.raceForms.size(), t.raceDescs.size());
		}
		std::size_t missing = 0;
		for (auto* f : g_f.traits) {
			missing += f ? 0 : 1;
		}
		for (auto* f : g_f.virgin) {
			missing += f ? 0 : 1;
		}
		missing += (g_f.hasPersonality ? 0 : 1) + (g_f.randomSeed ? 0 : 1);
		if (missing) {
			logger::error("personality: {} trait / virginity / marker factions are not bound - personalities cannot be stored", missing);
		}
		SelfTest();
	}

	void Save(SKSE::SerializationInterface* a_serde)
	{
		std::scoped_lock lock(g_lock);
		if (a_serde->OpenRecord(kRecord, kVersion)) {
			a_serde->WriteRecordData(g_seed);
		}
	}

	void Load(SKSE::SerializationInterface* a_serde, std::uint32_t a_version, std::uint32_t)
	{
		if (a_version != kVersion) {
			logger::warn("personality: PGEN record version {} is not readable by this build (expects {}) - the generator starts from seed 0", a_version, kVersion);
			return;
		}
		std::int32_t seed = 0;
		if (a_serde->ReadRecordData(seed) != sizeof(seed)) {
			logger::warn("personality: PGEN record cut short - the generator starts from seed 0");
			return;
		}
		std::scoped_lock lock(g_lock);
		g_seed = seed;
	}

	void Revert()
	{
		std::scoped_lock lock(g_lock);
		g_seed = 0;  // a new game starts the stream at 0, like the script variable
	}

	// --- read access for the diary (Diary*.cpp) ---------------------------------------------------------------------
	std::string OriginName(RE::Actor* a_actor, Origin a_kind)
	{
		if (!a_actor) {
			return {};
		}
		switch (a_kind) {
		case Origin::Place:
			return PlaceOfOriginName(a_actor);
		case Origin::Job:
			return JobOfOriginName(a_actor);
		case Origin::Employer:
			return EmployerOfOriginName(a_actor);
		case Origin::Trainer:
			return TrainerOfOriginName(a_actor);
		default:
			return ClassOfOriginName(a_actor);
		}
	}

	// DOM_Generator.GetActorJournal 7414 / GetActorDefaultJournal 7429, GetActorDescription 7378 / GetActorDefaultDescription 7393
	std::string ActorJournal(RE::Actor* a_actor, bool a_description)
	{
		if (!a_actor) {
			return {};
		}
		auto*             base = Base(a_actor);
		auto*             race = base ? base->GetRace() : nullptr;
		const std::string raceName = race && race->GetFullName() ? race->GetFullName() : "";
		std::string       article = raceName.empty() ? std::string{} : std::string(1, static_cast<char>(std::tolower(static_cast<unsigned char>(raceName[0]))));
		article = (article == "a" || article == "e" || article == "i" || article == "o" || article == "u") ? "an " : "a ";
		const std::string fallback = a_description ? Name(a_actor) + " is " + article + raceName + "." :
		                                             "I am " + Name(a_actor) + ". I am " + article + raceName + ".";
		const char* key = a_description ? "description" : "journal";
		const auto  file = OpenActorJSON(a_actor, false);
		const auto  doc = file.empty() ? nullptr : Data::Open(file);
		if (!doc) {
			return fallback;
		}
		const std::string text = Data::String(doc, key, "");
		if (!text.empty()) {
			return text;
		}
		const auto file2 = OpenActorJSON(a_actor, true);  // retry: the default order
		const auto doc2 = file2.empty() ? nullptr : Data::Open(file2);
		return doc2 ? Data::String(doc2, key, fallback) : fallback;
	}

	int RaceIndexOf(RE::Actor* a_actor) { return a_actor ? RaceIndex(a_actor, "") : -1; }

	float RaceSexMultiplier(RE::Actor* a_actor)  // DOM_Generator.GetRaceSexMultiplier 4115
	{
		if (!a_actor || IsChild(a_actor, "")) {
			return 0.0f;
		}
		auto* base = Base(a_actor);
		auto* race = base ? NormalRace(base->GetRace()) : nullptr;
		if (!race) {
			return 0.0f;
		}
		const bool  female = base->GetSex() == RE::SEX::kFemale;
		const auto& values = Data::Bonus(female ? "racefemalevalue" : "racemalevalue");
		const auto& forms = Data::Get().raceForms;
		float       mult = 1.0f;
		for (std::size_t i = 0; i < forms.size() && i < values.size(); ++i) {
			if (SameRace(race, forms[i]) && values[i] > 0.0f) {
				mult *= values[i];
			}
		}
		const std::string raceString = RaceString(a_actor);
		if (IsVampire(a_actor, raceString)) {
			mult *= 0.3f;
		}
		if (IsElder(a_actor, raceString)) {
			auto* av = a_actor->AsActorValueOwner();
			const float magicka = av ? av->GetBaseActorValue(RE::ActorValue::kMagicka) : 0.0f;
			const bool  wizard = av && (magicka > av->GetBaseActorValue(RE::ActorValue::kHealth) || magicka > av->GetBaseActorValue(RE::ActorValue::kStamina));
			mult *= wizard ? 1.8f : 0.5f;
		}
		return mult;
	}

	void SetTraits(RE::Actor* a_actor, std::vector<float> a_traits)
	{
		std::scoped_lock lock(g_lock);
		SetNPCTraits(a_actor, a_traits);
	}

	std::string TraitName(int a_index) { return NameByIndex(Data::Get().traitNames, a_index); }

	// for the leftovers port (Rest*.cpp): the race string and the age tests DOM_Actor / DOM_Generator ask
	// --- for the final port (RestPersona.cpp) -------------------------------------------------------------------------
	std::string ActorJsonFile(RE::Actor* a_actor) { return a_actor ? OpenActorJSON(a_actor, false) : std::string{}; }

	std::vector<float> ReadPersonalityFromFile(RE::Actor* a_actor)  // 5110 GetPersonalityReadOrGenerated
	{
		if (!a_actor) {
			return std::vector<float>(12, 0.0f);
		}
		std::scoped_lock lock(g_lock);
		const auto       doc = [&]() -> Data::DocPtr {
            const auto file = OpenActorJSON(a_actor, false);
            return file.empty() ? nullptr : Data::Open(file);
		}();
		std::vector<float> traits;
		if (!doc) {
			// GetPersonalityGenerated (5089): the traits of the actor's seed, not the factions
			traits = TraitsGenerated(a_actor);
			SetNPCTraits(a_actor, traits);
			Set(a_actor, g_f.hasPersonality, 1);
			SetVirginFactions(a_actor, VirginGenerated(a_actor));
			return traits;
		}
		traits.resize(12);
		for (std::size_t i = 0; i < 12; ++i) {  // 5137 GetTraitsReadOrGenerated: the file, the factions ignored
			traits[i] = TraitValueFromJSON(doc, static_cast<int>(i));
		}
		Clamp(traits, 0.0f);
		SetNPCTraits(a_actor, traits);
		Set(a_actor, g_f.hasPersonality, 1);
		SetVirginFactions(a_actor, VirginReadOrGenerated(a_actor));
		TrainingFromJson(a_actor);  // GetTrainingStatsRead
		ActorKinksRead(a_actor);    // GetActorKinksRead
		return traits;
	}

	std::vector<float> RestorePersonaNpc(RE::Actor* a_actor)  // 9085 Restore_Persona: GetTraitsReadOrGenerated + SetNPCTraits
	{
		if (!a_actor) {
			return std::vector<float>(12, 0.0f);
		}
		std::scoped_lock lock(g_lock);
		const auto       file = OpenActorJSON(a_actor, false);
		const auto       doc = file.empty() ? nullptr : Data::Open(file);
		std::vector<float> traits;
		if (doc) {
			traits.resize(12);
			for (std::size_t i = 0; i < 12; ++i) {
				traits[i] = TraitValueFromJSON(doc, static_cast<int>(i));
			}
		} else {
			traits = TraitsGenerated(a_actor);
		}
		SetNPCTraits(a_actor, traits);
		return traits;
	}

	std::string RaceStringOf(RE::Actor* a_actor) { return RaceString(a_actor); }
	bool        IsYoungAdultActor(RE::Actor* a_actor) { return IsYoungAdult(a_actor, ""); }
	bool        IsElderActor(RE::Actor* a_actor) { return IsElder(a_actor, RaceString(a_actor)); }
	bool        IsChildActor(RE::Actor* a_actor) { return IsChild(a_actor, ""); }
}
