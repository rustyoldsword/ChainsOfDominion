#pragma once

#include "Diary.h"

namespace CoD::Mind
{
	struct Mind;
}

// Internal header of the diary: Diary.cpp (state, notifications, books, co-save), DiaryText.cpp (the texts DOM_Diary
// composes) and DiaryInfo.cpp (DOM_Core's info lines). Line numbers: DOM_Diary.psc unless another script is named.
namespace CoD::Diary::detail
{
	inline constexpr int kMaxEntries = 128;  // DOM_Mind memory arrays: new float[128] ... (DOM_Mind 2871)

	// one memory (DOM_Mind memory_abuse_* [idx], 2867-2990)
	struct Entry
	{
		float       time{ 0.0f };
		int         cat{ 0 };
		int         mood{ 0 };
		int         level{ 0 };
		int         ntimes{ 1 };
		bool        respectful{ false };
		bool        flag{ false };
		std::string loc, type, reason;
		std::string txt;  // the composed text, "" = compose again when read
	};

	// what a captive remembers (DOM_Mind 2849-2866: memory_* properties)
	struct Memory
	{
		std::string origin_txt, description_txt, journal1_txt, journal2_txt;
		float       capture_time{ 0.0f };
		int         capture_mood{ -1 };
		int         capture_ntimes{ 0 }, capture_rtimes{ 0 }, capture_ftimes{ 0 };
		std::string capture_location, capture_occupation, capture_origin, capture_type, capture_txt;
		std::vector<Entry>         entries;
		std::array<int, kMaxEntries> ncat{};

		[[nodiscard]] bool HasMemory(int a_cat) const { return a_cat >= 0 && a_cat < kMaxEntries && ncat[a_cat] > 0; }  // DOM_Mind 2994
	};

	// the player's ledger (DOM_Diary 46-129: quest_* script variables); actors are kept as FormIDs
	struct Ledger
	{
		std::string start_txt;
		float       start_time{ 0.0f };
		std::string start_name, start_loc;
		int         start_mood{ -1 }, start_gender{ -1 };
		RE::FormID  start_actor{ 0 };

		std::string last_txt;
		float       last_time{ 0.0f };
		std::string last_name, last_loc;
		int         last_mood{ -1 }, last_gender{ -1 };
		RE::FormID  last_actor{ 0 };

		std::string total_txt, origin_txt, combat_txt, mood_txt, behaviour_txt;
		int         total_capture{ 0 }, total_female{ 0 }, total_male{ 0 };

		std::string release_txt;
		float       release_time{ 0.0f };
		int         release_total{ 0 };
		std::string release_name;
		int         release_mood{ 0 }, release_gender{ -1 };
		RE::FormID  release_actor{ 0 };

		std::string ransom_txt;
		float       ransom_time{ 0.0f };
		int         ransom_total{ 0 };
		std::string ransom_name;
		int         ransom_mood{ 0 }, ransom_gender{ -1 };
		RE::FormID  ransom_actor{ 0 };

		std::string sex_txt;
		int         sex_total{ 0 }, sex_anal{ 0 }, sex_oral{ 0 }, sex_vaginal{ 0 }, sex_gender{ 0 };
		std::string sex_name;
		int         sex_mood{ -1 };
		RE::FormID  sex_actor{ 0 };

		std::string punish_txt;
		float       punish_time{ 0.0f };
		int         punish_strokes{ 0 }, punish_gender{ 0 };
		std::string punish_reason, punish_type, punish_name;
		int         punish_mood{ -1 };
		RE::FormID  punish_actor{ 0 };

		std::string praise_txt;
		float       praise_time{ 0.0f };
		int         praise_gender{ 0 };
		std::string praise_reason, praise_type, praise_name;
		int         praise_mood{ -1 };
		RE::FormID  praise_actor{ 0 };

		std::string chat_txt;
		float       chat_time{ 0.0f };
		int         chat_gender{ 0 };
		std::string chat_reason, chat_type, chat_name;
		int         chat_mood{ -1 };
		bool        chat_status{ false };
		RE::FormID  chat_actor{ 0 };

		// not saved by DoM either (rebuilt on every read: ClearPlayerMemory 628)
		std::string training_txt, value_txt, location_txt;

		bool ledgerGiven{ false };  // DOM_PlayerAlias.playerLedgerRetrieved (771)
	};

	std::unordered_map<RE::FormID, Memory>& Memories();
	Ledger&                                 TheLedger();

	// --- the memory store (DOM_Mind 2838-3287) ---------------------------------------------------------------------
	// The one store of the captives' memories, saved in 'DIAR'. DOM_Mind's memory functions and memory_* properties
	// (Mind::StoreNewMemory, HasMemory, MergeMemories ... in MindLife.cpp, the memory_abuse_* getters in Diary.cpp)
	// are a view over it, keyed by the actor's FormID like the diary.
	Memory* MemoryOf(RE::FormID a_actor, bool a_create);
	int     StoreNewMemory(Memory& a_mem, int a_cat, float a_time, std::string a_loc, std::string a_type, std::string a_reason, int a_mood, int a_level,
			bool a_respectful, bool a_flag);  // 3226
	bool    MergeMemories(Memory& a_mem);                                  // 3043
	bool    FreeSomeMemory(Memory& a_mem);                                 // 3002
	bool    FreeSomeNotSoImportantMemory(Memory& a_mem, int a_catLevel);   // 3106
	bool    FreeSomeMoreImportantMemory(Memory& a_mem, int a_catLevel);    // 3142
	void    CollapseMemory(Memory& a_mem, int a_index);                    // 3201
	void    ResetTextMemories(Memory& a_mem);                              // 3177
	void    ResetAllMemories(Memory& a_mem);                               // 3191
	void    ClearMemories(Memory& a_mem);                                  // 2838
	bool    LastMemoryIsCat(const Memory& a_mem, int a_cat, std::string_view a_type);  // 3263

	// the captive a text is written for: its memory, its mind (may be null: captured before the mind existed), its actor
	struct Who
	{
		RE::Actor*  actor{ nullptr };
		Memory*     mem{ nullptr };
		Mind::Mind* mind{ nullptr };
	};
	Who Find(RE::Actor* a_actor, bool a_create);

	// --- values read from the mind (defaults when there is none) --------------------------------------------------
	int   MoodIndex(const Who& a_who);         // DOM_Mind.GetMoodIndex
	int   TrainingStatus(const Who& a_who);    // DOM_Mind.training_status
	bool  IsSlave(const Who& a_who);           // DOM_Mind.is_slave
	bool  IsDevoted(const Who& a_who);         // DOM_Mind.IsDevoted
	bool  IsRespectfulWritings(const Who& a_who);  // DOM_Mind 16468
	float Trait(const Who& a_who, int a_index);    // HEXACO_* (0-5) / PRISM_* (6-11), 50 without a mind
	int   ActorSex(RE::Actor* a_actor);        // DOM_Actor.actorSex: 0 male, 1 female
	std::string Name(RE::Actor* a_actor);

	// --- tables (StorageUtilData\Diary Of Mine\*.json, read type-tolerantly) ----------------------------------------
	struct Tables
	{
		std::vector<std::string> moodStatus, trainingStatus, behaviourStatus, timeDescs, timeDiffDescs, femaleRelation, maleRelation, counterDescs;
		std::vector<std::string> feel[7], love[7], npcs[7], npc2[7];  // 08 16 34 50 66 84 92
		std::vector<std::string> traitLow, traitLc1, traitLc2, traitHig, traitHc1, traitHc2;
		std::vector<int>         correlLc1, correlLc2, correlHc1, correlHc2;
		struct Type
		{
			std::string name, desc, text;
		};
		std::vector<Type>        punishTypes, praiseTypes;  // PunishmentTypes.json / PraisingTypes.json, sorted by key as PathMembers
		std::vector<std::string> kinkF, kinkM;              // KinkReasons.json
	};
	const Tables& Data();

	std::string MoodStatus(int a_index);            // DOM_Generator.GetMoodStatusByIndex 3998
	std::string TrainingStatusName(int a_index);    // DOM_Generator.GetTrainingStatusNameByIndex 4086
	std::string BehaviourStatus(int a_index);       // DOM_Generator.GetBehaviourStatusByIndex 3981
	std::string PunishmentTypeText(std::string_view a_name);  // DOM_Core.GetJSONPunishmentTypeTextByName 2214
	std::string PunishmentTypeDesc(std::string_view a_name);  // DOM_Core.GetJSONPunishmentTypeDescriptionByName 2197
	std::string PraisingTypeText(std::string_view a_name);    // DOM_Core.GetJSONPraisingTypeTextByName 2040
	std::string PraisingTypeDesc(std::string_view a_name);    // DOM_Core.GetJSONPraisingTypeDescriptionByName 2023
	std::string KinkReasonName(int a_index, int a_sex);       // DOM_Core.GetJSONKinkReasonNameByIndex 1869

	// --- helpers -------------------------------------------------------------------------------------------------
	float       Now();                              // Utility.GetCurrentGameTime
	std::string GameTimeToString(float a_days);     // Utility.GameTimeToString
	std::string LocationName(RE::Actor* a_actor);   // DOM_Util.GetLocationName 62
	int         TimeIndex(float a_before, float a_origin);  // GetTimeIndex 2417
	std::string DifferenceTimeString(float a_before, float a_origin);  // GetDifferenceTimeString 2407
	std::string ElapsedTimeString(float a_origin);  // GetElapsedTimeString 2412
	float       RandomFloat();
	int         RandomInt(int a_min, int a_max);
	std::string Occupation(RE::Actor* a_actor);     // GetOccupationOfOriginName 220
	std::string PlaceOfOrigin(RE::Actor* a_actor);  // GetPlaceOfOriginName 195
	std::vector<RE::Actor*> Slaves();               // DOM02.GetActorByIndex(0..GetActorCount-1): the loaded captives
	int         HiddenKinkCount(RE::Actor* a_actor);  // DOM_Mind.GetNumberOfHiddenKinks 17729
	int         AnyHiddenKink(RE::Actor* a_actor);    // DOM_Mind.GetAnyHiddenKink 17769

	// --- the owner, as the slave writes about the player (GetOwner* 3864-4001) ----------------------------------------
	std::string OwnerPossessive(const Who& a_who);
	std::string OwnerObjective(const Who& a_who);
	std::string OwnerPronoun(const Who& a_who);
	std::string OwnerBeVerb(const Who& a_who);
	std::string OwnerHaveVerb(const Who& a_who);
	std::string OwnerTitle(const Who& a_who);
	std::string OwnerTitleIfRespectful(const Who& a_who, bool a_respectful);
	std::string OwnerBadName(const Who& a_who);
	std::string OwnerNeutralName(const Who& a_who);
	std::string OwnerDemonstrative(const Who& a_who);

	// --- texts (DiaryText.cpp) --------------------------------------------------------------------------------------
	void        SetEntryText(Who& a_who, int a_idx);   // SetTextSlaveAbuse 3574: by category
	std::string EntryText(Who& a_who, int a_idx);      // TextSlaveAbuse 3553
	std::string CaptureText(Who& a_who);               // TextSlaveCapture 3844
	void        SetCaptureText(Who& a_who);            // SetTextSlaveCapture 4003
	std::string PresentationText(Who& a_who);          // TextSlavePresentation 3772
	std::string Journal1(Who& a_who);                  // TextSlaveJournal1 3697
	std::string Journal2(Who& a_who);                  // TextSlaveJournal2 3709
	std::string ThisIsInteresting();                   // 5992
	// the ledger's paragraphs (TextPlayerFirstCapture 2353 ... TextSlavesSold 3543), 0..19 as GetNextParagraphTextPlayer 532
	std::string LedgerParagraph(int a_index);
	inline constexpr int kLedgerParagraphs = 20;
	void ClearLedgerCache();  // ClearPlayerMemory 628

	// --- DOM_Core info lines (DiaryInfo.cpp) ---------------------------------------------------------------------
	std::string MoodMessage(RE::Actor* a_actor);             // DOM_Core.NPCMoodMessage 5954 / DOMMoodMessage 5676
	std::string StatsMessage(RE::Actor* a_actor);            // DOM_Core.NPCStatsMessage 6022 / DOMStatsMessage 6032
	std::string FeelingsVerboseMessage(RE::Actor* a_actor);  // DOM_Core.NPCFeelingsVerboseMessage 6642 / DOMFeelingsVerboseMessage 6545
	std::string TraitsVerboseMessage(RE::Actor* a_actor);    // DOM_Core.NPCTraitsVerboseMessage 6719 / DOMTraitsVerboseMessage 6708
	void        SendMessage2(const std::string& a_text);     // DOM_Util.SendMessage2 510: one or two message boxes
	int         FindSplitPoint(const std::string& a_text);   // DOM_Util.FindSplitPoint 753
}
