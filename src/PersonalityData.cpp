#include "PersonalityData.h"

#include <nlohmann/json.hpp>

namespace CoD::Personality::Data
{
	struct Doc
	{
		std::unordered_map<std::string, nlohmann::json> ints, floats, strings;  // lower-case key -> value
		nlohmann::json                                   raw;                    // the whole file (list sections)
	};

	namespace
	{
		using json = nlohmann::json;

		struct Cached
		{
			std::filesystem::file_time_type time{};
			DocPtr                          doc;
		};

		std::mutex                              g_cacheLock;
		std::unordered_map<std::string, Cached> g_cache;  // lower-case file name
		Tables                                  g_tables;

		std::filesystem::path FullPath(std::string_view a_file)
		{
			// narrow names go through the ANSI code page like PapyrusUtil's own file access
			return std::filesystem::current_path() / L"Data" / L"SKSE" / L"Plugins" / L"StorageUtilData" / std::filesystem::path(std::string(a_file));
		}

		void Section(const json& a_root, const char* a_name, std::unordered_map<std::string, json>& a_out)
		{
			const auto it = a_root.find(a_name);
			if (it == a_root.end() || !it->is_object()) {
				return;
			}
			for (const auto& [key, value] : it->items()) {
				a_out[Lower(key)] = value;
			}
		}

		const json* List(const DocPtr& a_doc, const char* a_section, std::string_view a_key)
		{
			if (!a_doc || !a_doc->raw.is_object()) {
				return nullptr;
			}
			const auto sec = a_doc->raw.find(a_section);
			if (sec == a_doc->raw.end() || !sec->is_object()) {
				return nullptr;
			}
			for (const auto& [key, value] : sec->items()) {
				if (Same(key, a_key) && value.is_array()) {
					return &value;
				}
			}
			return nullptr;
		}

		std::vector<std::string> StringList(const DocPtr& a_doc, std::string_view a_key)
		{
			std::vector<std::string> out;
			if (const auto* list = List(a_doc, "stringList", a_key)) {
				for (const auto& v : *list) {
					out.push_back(v.is_string() ? v.get<std::string>() : std::string{});
				}
			}
			return out;
		}

		std::vector<std::int32_t> IntList(const DocPtr& a_doc, std::string_view a_key)
		{
			std::vector<std::int32_t> out;
			if (const auto* list = List(a_doc, "intList", a_key)) {
				for (const auto& v : *list) {
					out.push_back(v.is_number() ? static_cast<std::int32_t>(v.get<double>()) : 0);
				}
			}
			return out;
		}

		// JsonUtil formList entries are "0x13746|Skyrim.esm"; an entry of a plugin that is not loaded stays as None
		std::vector<RE::TESRace*> RaceList(const DocPtr& a_doc, std::string_view a_key)
		{
			std::vector<RE::TESRace*> out;
			auto*                     data = RE::TESDataHandler::GetSingleton();
			if (const auto* list = List(a_doc, "formList", a_key)) {
				for (const auto& v : *list) {
					RE::TESRace* race = nullptr;
					if (v.is_string() && data) {
						const auto text = v.get<std::string>();
						const auto bar = text.find('|');
						if (bar != std::string::npos) {
							const auto id = static_cast<RE::FormID>(std::strtoul(text.substr(0, bar).c_str(), nullptr, 16));
							const auto plugin = text.substr(bar + 1);
							if (data->LookupModByName(plugin)) {
								race = data->LookupForm<RE::TESRace>(id, plugin);
							}
						}
					}
					out.push_back(race);
				}
			}
			return out;
		}

		std::optional<json> ReadRaw(std::string_view a_file)
		{
			std::ifstream in(FullPath(a_file));
			if (!in) {
				return std::nullopt;
			}
			try {
				return json::parse(in);
			} catch (const std::exception& e) {
				logger::warn("personality: {} is not valid JSON ({}) - read as empty", a_file, e.what());
				return json::object();
			}
		}
	}

	bool Same(std::string_view a_left, std::string_view a_right)
	{
		return a_left.size() == a_right.size() &&
		       std::ranges::equal(a_left, a_right, [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); });
	}

	bool Contains(std::string_view a_text, std::string_view a_part)
	{
		if (a_text.empty()) {
			return false;
		}
		return Lower(a_text).find(Lower(a_part)) != std::string::npos;
	}

	DocPtr Open(std::string_view a_file)
	{
		std::filesystem::path path;
		try {
			path = FullPath(a_file);  // a display name the code page cannot convert ends here, not in a crash
		} catch (const std::exception&) {
			return nullptr;
		}
		std::error_code ec;
		if (!std::filesystem::is_regular_file(path, ec)) {
			std::scoped_lock lock(g_cacheLock);
			g_cache.erase(Lower(a_file));
			return nullptr;
		}
		const auto       time = std::filesystem::last_write_time(path, ec);
		const auto       key = Lower(a_file);
		std::scoped_lock lock(g_cacheLock);
		if (const auto it = g_cache.find(key); it != g_cache.end() && it->second.time == time) {
			return it->second.doc;
		}
		auto doc = std::make_shared<Doc>();
		if (auto raw = ReadRaw(a_file)) {
			doc->raw = std::move(*raw);
			if (doc->raw.is_object()) {
				Section(doc->raw, "int", doc->ints);
				Section(doc->raw, "float", doc->floats);
				Section(doc->raw, "string", doc->strings);
			}
		}
		g_cache[key] = { time, doc };
		return doc;
	}

	float Float(const DocPtr& a_doc, std::string_view a_key, float a_default)
	{
		if (!a_doc) {
			return a_default;
		}
		const auto it = a_doc->floats.find(Lower(a_key));
		return it != a_doc->floats.end() && it->second.is_number() ? it->second.get<float>() : a_default;
	}

	std::int32_t Int(const DocPtr& a_doc, std::string_view a_key, std::int32_t a_default)
	{
		if (!a_doc) {
			return a_default;
		}
		const auto it = a_doc->ints.find(Lower(a_key));
		if (it == a_doc->ints.end() || !it->second.is_number()) {
			return a_default;
		}
		return it->second.is_number_integer() ? it->second.get<std::int32_t>() : static_cast<std::int32_t>(it->second.get<double>());
	}

	std::string String(const DocPtr& a_doc, std::string_view a_key, std::string_view a_default)
	{
		if (!a_doc) {
			return std::string(a_default);
		}
		const auto it = a_doc->strings.find(Lower(a_key));
		return it != a_doc->strings.end() && it->second.is_string() ? it->second.get<std::string>() : std::string(a_default);
	}

	bool HasKey(const DocPtr& a_doc, std::string_view a_key)
	{
		if (!a_doc) {
			return false;
		}
		const auto key = Lower(a_key);
		return a_doc->ints.contains(key) || a_doc->floats.contains(key) || a_doc->strings.contains(key);
	}

	namespace
	{
		std::optional<double> Number(const nlohmann::json& a_value)
		{
			if (a_value.is_number()) {
				return a_value.get<double>();
			}
			if (a_value.is_boolean()) {
				return a_value.get<bool>() ? 1.0 : 0.0;
			}
			if (a_value.is_string()) {
				const auto& text = a_value.get_ref<const std::string&>();
				char*       end = nullptr;
				const double v = std::strtod(text.c_str(), &end);
				if (end && end != text.c_str()) {
					return v;
				}
			}
			return std::nullopt;
		}

		std::optional<double> AnyNumber(const DocPtr& a_doc, std::string_view a_key, bool a_floatFirst)
		{
			if (!a_doc) {
				return std::nullopt;
			}
			const auto key = Lower(a_key);
			const std::unordered_map<std::string, nlohmann::json>* order[] = { a_floatFirst ? &a_doc->floats : &a_doc->ints,
				a_floatFirst ? &a_doc->ints : &a_doc->floats, &a_doc->strings };
			for (const auto* section : order) {
				if (const auto it = section->find(key); it != section->end()) {
					if (auto v = Number(it->second)) {
						return v;
					}
				}
			}
			return std::nullopt;
		}
	}

	float AnyFloat(const DocPtr& a_doc, std::string_view a_key, float a_default)
	{
		const auto v = AnyNumber(a_doc, a_key, true);
		return v && std::isfinite(*v) ? static_cast<float>(*v) : a_default;
	}

	std::int32_t AnyInt(const DocPtr& a_doc, std::string_view a_key, std::int32_t a_default)
	{
		const auto v = AnyNumber(a_doc, a_key, false);
		if (!v || !std::isfinite(*v)) {
			return a_default;
		}
		return static_cast<std::int32_t>(std::clamp(*v, -2147483648.0, 2147483647.0));
	}

	struct Writer::Impl
	{
		std::string file;
		json        root;
	};

	Writer::Writer(std::string_view a_file) : _impl(std::make_unique<Impl>())
	{
		_impl->file = std::string(a_file);
		try {
			if (auto raw = ReadRaw(a_file); raw && raw->is_object()) {
				_impl->root = std::move(*raw);
			}
		} catch (const std::exception&) {
		}
		if (!_impl->root.is_object()) {
			_impl->root = json::object();
		}
	}

	Writer::~Writer() = default;

	namespace
	{
		json& SectionOf(json& a_root, const char* a_name)
		{
			auto it = a_root.find(a_name);
			if (it == a_root.end() || !it->is_object()) {
				a_root[a_name] = json::object();
			}
			return a_root[a_name];
		}
	}

	void Writer::Int(std::string_view a_key, std::int32_t a_value) { SectionOf(_impl->root, "int")[Lower(a_key)] = a_value; }
	void Writer::Float(std::string_view a_key, float a_value)
	{
		SectionOf(_impl->root, "float")[Lower(a_key)] = std::isfinite(a_value) ? static_cast<double>(a_value) : 0.0;
	}
	void Writer::String(std::string_view a_key, std::string_view a_value) { SectionOf(_impl->root, "string")[Lower(a_key)] = std::string(a_value); }

	bool Writer::Save()
	{
		try {
			const auto      path = FullPath(_impl->file);
			std::error_code ec;
			std::filesystem::create_directories(path.parent_path(), ec);
			std::ofstream out(path, std::ios::binary | std::ios::trunc);
			if (!out) {
				logger::warn("personality: {} could not be opened for writing", _impl->file);
				return false;
			}
			// replace: a name with bytes that are not UTF-8 is written, not thrown
			out << _impl->root.dump(4, ' ', false, json::error_handler_t::replace);
			out.close();
			{
				std::scoped_lock lock(g_cacheLock);
				g_cache.erase(Lower(_impl->file));
			}
			if (!out) {
				logger::warn("personality: {} could not be written", _impl->file);
				return false;
			}
			return true;
		} catch (const std::exception& e) {
			logger::warn("personality: {} could not be written ({})", _impl->file, e.what());
			return false;
		}
	}

	bool Load()
	{
		Tables t;
		const auto traits = Open("Diary Of Mine/PersonalityTraits.json");
		if (!traits) {
			logger::error("personality: Data/SKSE/Plugins/StorageUtilData/Diary Of Mine/PersonalityTraits.json is missing - no personality can be generated");
		} else {
			t.traitNames = StringList(traits, "traitnames");
			t.virginNames = StringList(traits, "virginnames");
			t.virginStatus = StringList(traits, "virginstatus");
			t.trainingNames = StringList(traits, "trainingnames");
			t.counterNames = StringList(traits, "counternames");
			t.facetNames = StringList(traits, "facetnames");
			t.facetInverse = StringList(traits, "facetinverse");
			t.modifierNames = StringList(traits, "modifiernames");
			t.invmodNames = StringList(traits, "invmodnames");
			t.facetMod1 = IntList(traits, "facetmod1");
			t.facetMod2 = IntList(traits, "facetmod2");
			t.facetMod3 = IntList(traits, "facetmod3");
			t.raceForms = RaceList(traits, "raceforms");
			t.raceVampireForms = RaceList(traits, "racevampireforms");
			if (const auto it = traits->raw.find("floatList"); it != traits->raw.end() && it->is_object()) {
				for (const auto& [key, list] : it->items()) {
					auto& values = t.bonus[Lower(key)];
					if (list.is_array()) {
						for (const auto& v : list) {
							values.push_back(v.is_number() ? v.get<float>() : 0.0f);
						}
					}
				}
			}
		}
		if (const auto desc = Open("Diary Of Mine/Descriptions.json")) {
			t.raceDescs = StringList(desc, "racedescs");
			t.placeDescs = StringList(desc, "placedescs");
			t.jobDescs = StringList(desc, "jobdescs");
			t.employerDescs = StringList(desc, "employerdescs");
			t.trainerDescs = StringList(desc, "trainerdescs");
			t.classDescs = StringList(desc, "classdescs");
		} else {
			logger::error("personality: Diary Of Mine/Descriptions.json is missing - origins have no names (no place, job or class bonus)");
		}
		if (auto kinks = ReadRaw("Diary Of Mine/KinkReasons.json"); kinks && kinks->is_object()) {
			// JsonUtil.PathMembers of "kinksList": the keys in file order, which is Kink000 .. Kink127 (nlohmann sorts)
			if (const auto it = kinks->find("kinksList"); it != kinks->end() && it->is_object()) {
				for (const auto& [key, entry] : it->items()) {
					std::string female, male;
					if (entry.is_object()) {
						female = entry.value("reason", "");
						male = entry.value("reason_male", "");
					}
					t.kinkKeys.push_back(key);
					t.kinkReasonsF.push_back(female);
					t.kinkReasonsM.push_back(male.empty() ? female : male);
				}
			}
		} else {
			logger::error("personality: Diary Of Mine/KinkReasons.json is missing - no kinks");
		}

		const auto races = std::ranges::count_if(t.raceForms, [](auto* r) { return r != nullptr; });
		logger::info("personality: tables - {} trait names, {} bonus lists, {} facets, races {}/{} loaded, {} places, {} jobs, {} classes, {} kinks",
			t.traitNames.size(), t.bonus.size(), t.facetMod1.size(), races, t.raceForms.size(), t.placeDescs.size(), t.jobDescs.size(), t.classDescs.size(),
			t.kinkKeys.size());
		const bool ok = !t.traitNames.empty();
		g_tables = std::move(t);
		return ok;
	}

	const Tables& Get() { return g_tables; }

	const std::vector<float>& Bonus(std::string_view a_list)
	{
		static const std::vector<float> none;
		const auto                      it = g_tables.bonus.find(Lower(a_list));
		return it != g_tables.bonus.end() ? it->second : none;
	}

	std::string KinkNameByKey(std::string_view a_key, bool a_male)
	{
		const auto& t = g_tables;
		for (std::size_t i = 0; i < t.kinkKeys.size(); ++i) {
			if (Same(t.kinkKeys[i], a_key)) {
				return a_male ? t.kinkReasonsM[i] : t.kinkReasonsF[i];
			}
		}
		return {};
	}

	std::string KinkNameByIndex(std::int32_t a_index, std::int32_t a_sex)
	{
		const auto& t = g_tables;
		const auto  n = static_cast<std::int32_t>(t.kinkKeys.size());
		if (a_index >= 0 && a_index < n) {
			return (a_sex % 2) == 1 ? t.kinkReasonsF[a_index] : t.kinkReasonsM[a_index];
		}
		return KinkNameByKey("Kink000", false);  // GetJSONKinkReasonName("Kink000")
	}

	std::int32_t KinkIndexByName(std::string_view a_name)
	{
		if (a_name.empty()) {
			return 0;
		}
		const auto& t = g_tables;
		for (std::size_t i = 0; i < t.kinkReasonsF.size(); ++i) {
			if (Same(a_name, t.kinkReasonsF[i])) {
				return static_cast<std::int32_t>(i);
			}
		}
		for (std::size_t i = 0; i < t.kinkReasonsM.size(); ++i) {
			if (Same(a_name, t.kinkReasonsM[i])) {
				return static_cast<std::int32_t>(i);
			}
		}
		return 0;
	}
}
