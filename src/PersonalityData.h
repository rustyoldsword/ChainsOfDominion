#pragma once

// Data behind the personality generator (Diary of Mine 8.5.6f DOM_Generator / DOM_Core): the JsonUtil files of
// Data\SKSE\Plugins\StorageUtilData\Diary Of Mine and the tables the Papyrus generator read from them at Initialize
// (ReadDescriptionsFile, ReadTraitBonusFile, DOM_Core.SetJSONKinkReasons). Internal to the Personality module.
namespace CoD::Personality::Data
{
	// ---- JsonUtil (PapyrusUtil) emulation ------------------------------------------------------------------------
	// A file name is relative to Data\SKSE\Plugins\StorageUtilData ("Diary Of Mine/NPC/0001db8f.json"). Values live in
	// typed sections (int, float, string, intList, floatList, stringList, formList); keys are case-insensitive. A
	// missing key returns the default; a value of another section is not seen (JsonUtil keeps the sections apart).
	struct Doc;
	using DocPtr = std::shared_ptr<const Doc>;

	DocPtr       Open(std::string_view a_file);  // nullptr = JsonUtil.JsonExists is false (not on disk)
	float        Float(const DocPtr& a_doc, std::string_view a_key, float a_default);
	std::int32_t Int(const DocPtr& a_doc, std::string_view a_key, std::int32_t a_default);
	std::string  String(const DocPtr& a_doc, std::string_view a_key, std::string_view a_default);
	bool         HasKey(const DocPtr& a_doc, std::string_view a_key);  // in any scalar section (diagnostics only)
	// type-tolerant reads of a number: the key's own section first, then the other scalar sections (a hand-edited file
	// may keep a float in "int" or a number as a string); a value that is no number gives the default. Never throws.
	float        AnyFloat(const DocPtr& a_doc, std::string_view a_key, float a_default);
	std::int32_t AnyInt(const DocPtr& a_doc, std::string_view a_key, std::int32_t a_default);

	// JsonUtil.Set*Value ... JsonUtil.Save of one file (DoM's WriteJSON / WriteActorJSON): the file's other keys and lists
	// are kept, keys are written in lower case into their typed section. The file goes through the game's file system
	// (the virtual file system of a mod manager), Data\SKSE\Plugins\StorageUtilData\<a_file>; folders are created.
	class Writer
	{
	public:
		explicit Writer(std::string_view a_file);
		~Writer();
		Writer(const Writer&) = delete;
		Writer& operator=(const Writer&) = delete;
		void Int(std::string_view a_key, std::int32_t a_value);
		void Float(std::string_view a_key, float a_value);
		void String(std::string_view a_key, std::string_view a_value);
		bool Save();  // false = not written (logged)

	private:
		struct Impl;
		std::unique_ptr<Impl> _impl;
	};

	// ---- generator tables ------------------------------------------------------------------------------------------
	struct Tables
	{
		// PersonalityTraits.json
		std::vector<std::string>  traitNames, virginNames, virginStatus, trainingNames, counterNames;
		std::vector<std::string>  facetNames, facetInverse, modifierNames, invmodNames;
		std::vector<std::int32_t> facetMod1, facetMod2, facetMod3;
		std::vector<RE::TESRace*> raceForms, raceVampireForms;  // a race of a missing plugin keeps its slot as nullptr (Q3)
		std::unordered_map<std::string, std::vector<float>> bonus;  // floatList, lower-case key
		// Descriptions.json
		std::vector<std::string> raceDescs, placeDescs, jobDescs, employerDescs, trainerDescs, classDescs;
		// KinkReasons.json: kinksList members in key order (Kink000 .. Kink127, Q9)
		std::vector<std::string> kinkKeys, kinkReasonsF, kinkReasonsM;
	};

	bool          Load();  // kDataLoaded; false = PersonalityTraits.json is missing or unreadable
	const Tables& Get();

	const std::vector<float>& Bonus(std::string_view a_list);  // DOM_Generator.GetTraitBonus: empty when unknown

	// DOM_Core kink reason lookups
	std::string KinkNameByIndex(std::int32_t a_index, std::int32_t a_sex);  // GetJSONKinkReasonNameByIndex
	std::int32_t KinkIndexByName(std::string_view a_name);                  // GetJSONKinkReasonIndexByName
	std::string KinkNameByKey(std::string_view a_key, bool a_male);        // GetJSONKinkReasonName / ...ForMales

	// Papyrus string == and StringUtil.Find(...) >= 0 (both case-insensitive; Find on "" is -1)
	bool Same(std::string_view a_left, std::string_view a_right);
	bool Contains(std::string_view a_text, std::string_view a_part);
}
