#include "Settings.h"

#include "Forms.h"
#include "Menu.h"

#include <nlohmann/json.hpp>

namespace CoD::Settings
{
	namespace
	{
		using json = nlohmann::json;

		std::mutex                                   g_lock;
		std::vector<Entry>                           g_entries;  // schema order; own settings first
		std::unordered_map<std::string, std::size_t> g_index;    // lower key -> entry
		std::vector<std::string>                     g_pages;
		std::atomic_bool                             g_dirty{ false };
		std::atomic_bool                             g_loaded{ false };

		std::filesystem::path UserFile() { return DataFile("Settings.user.json"); }

		Entry* FindLocked(std::string_view a_key)
		{
			const auto it = g_index.find(Lower(a_key));
			return it == g_index.end() ? nullptr : &g_entries[it->second];
		}

		void AddLocked(Entry a_entry)
		{
			const auto key = Lower(a_entry.key);
			if (g_index.contains(key)) {
				return;
			}
			if (std::ranges::find(g_pages, a_entry.page) == g_pages.end()) {
				g_pages.push_back(a_entry.page);
			}
			g_index[key] = g_entries.size();
			g_entries.push_back(std::move(a_entry));
		}

		void SaveLocked()
		{
			json doc = json::object();
			for (const auto& e : g_entries) {
				if (e.type == "string") {
					if (e.text != e.defText) {
						doc[e.key] = e.text;
					}
				} else if (e.value != e.def) {
					doc[e.key] = e.value;
				}
			}
			std::error_code ec;
			std::filesystem::create_directories(UserFile().parent_path(), ec);
			std::ofstream out(UserFile(), std::ios::trunc);
			if (out) {
				out << doc.dump(1);
			} else {
				logger::warn("settings: cannot write {}", UserFile().string());
			}
		}

		void PushGlobal(const Entry& a_entry)
		{
			if (a_entry.global.empty()) {
				return;
			}
			if (auto* global = Forms::Get<RE::TESGlobal>(a_entry.global)) {
				global->value = static_cast<float>(a_entry.value);
			}
		}
	}

	void Define(std::string_view a_key, std::string_view a_page, std::string_view a_section, std::string_view a_label, std::string_view a_info,
		std::string_view a_type, double a_default, double a_min, double a_max, double a_step)
	{
		Entry e;
		e.key = a_key;
		e.page = a_page;
		e.section = a_section;
		e.label = a_label;
		e.info = a_info;
		e.type = a_type;
		e.def = e.value = a_default;
		e.min = a_min;
		e.max = a_max;
		e.step = a_step;
		e.ranged = a_max > a_min;
		e.own = true;
		std::scoped_lock lock(g_lock);
		AddLocked(std::move(e));
	}

	bool Load()
	{
		std::scoped_lock lock(g_lock);
		{
			std::ifstream in(DataFile("settings-schema.json"));
			if (!in) {
				logger::error("settings: settings-schema.json is missing - Diary of Mine's settings fall back to 0");
			} else {
				try {
					const json doc = json::parse(in);
					for (const auto& s : doc.value("settings", json::array())) {
						Entry e;
						e.key = s.value("key", "");
						if (e.key.empty()) {
							continue;
						}
						e.page = s.value("page", "Other");
						e.section = s.value("section", "");
						e.label = s.value("label", e.key);
						e.info = s.value("info", "");
						e.type = s.value("type", "int");
						e.global = s.value("global", "");
						e.dropped = s.value("dropped", "");
						if (e.type == "string") {
							e.defText = e.text = s.value("default", "");
						} else if (s.contains("default") && s["default"].is_number()) {
							e.def = e.value = s["default"].get<double>();
						}
						if (s.contains("min") && s.contains("max")) {
							e.min = s["min"].get<double>();
							e.max = s["max"].get<double>();
							e.step = s.value("step", 0.0);
							e.ranged = e.max > e.min;
						}
						AddLocked(std::move(e));
					}
				} catch (const std::exception& ex) {
					logger::error("settings: settings-schema.json is not valid JSON: {}", ex.what());
				}
			}
		}
		std::size_t changed = 0;
		{
			std::ifstream in(UserFile());
			if (in) {
				try {
					const json doc = json::parse(in);
					for (const auto& [key, value] : doc.items()) {
						auto* e = FindLocked(key);
						if (!e) {
							continue;
						}
						if (e->type == "string" && value.is_string()) {
							e->text = value.get<std::string>();
							++changed;
						} else if (value.is_number()) {
							e->value = value.get<double>();
							++changed;
						} else if (value.is_boolean()) {
							e->value = value.get<bool>() ? 1.0 : 0.0;
							++changed;
						}
					}
				} catch (const std::exception& ex) {
					logger::warn("settings: Settings.user.json is not valid JSON ({}) - defaults are used", ex.what());
				}
			}
		}
		g_loaded = true;
		logger::info("settings: {} settings on {} pages, {} changed by the player", g_entries.size(), g_pages.size(), changed);
		return true;
	}

	void ApplyGlobals()
	{
		std::vector<Entry> copy;
		{
			std::scoped_lock lock(g_lock);
			for (const auto& e : g_entries) {
				if (!e.global.empty()) {
					copy.push_back(e);
				}
			}
		}
		for (const auto& e : copy) {
			PushGlobal(e);
		}
	}

	double Num(std::string_view a_key)
	{
		std::scoped_lock lock(g_lock);
		const auto*      e = FindLocked(a_key);
		if (!e) {
			static std::unordered_set<std::string> complained;
			if (g_loaded && complained.insert(Lower(a_key)).second) {
				logger::warn("settings: unknown setting '{}' read as 0", a_key);
			}
			return 0.0;
		}
		return e->value;
	}

	bool Bool(std::string_view a_key) { return Num(a_key) != 0.0; }
	int  Int(std::string_view a_key) { return static_cast<int>(std::lround(Num(a_key))); }

	std::string Text(std::string_view a_key)
	{
		std::scoped_lock lock(g_lock);
		const auto*      e = FindLocked(a_key);
		return e ? e->text : std::string{};
	}

	void Set(std::string_view a_key, double a_value)
	{
		Entry copy;
		{
			std::scoped_lock lock(g_lock);
			auto*            e = FindLocked(a_key);
			if (!e || e->value == a_value) {
				return;
			}
			e->value = a_value;
			copy = *e;
			SaveLocked();
		}
		if (!copy.global.empty()) {
			SKSE::GetTaskInterface()->AddTask([copy] { PushGlobal(copy); });
		}
	}

	// ---------------------------------------------------------------------------------------------- menu
	namespace
	{
		char        g_search[64]{};
		std::size_t g_page{ 0 };

		bool Matches(const Entry& a_entry, const std::string& a_needle)
		{
			if (a_needle.empty()) {
				return true;
			}
			return Lower(a_entry.label).find(a_needle) != std::string::npos || Lower(a_entry.key).find(a_needle) != std::string::npos ||
			       Lower(a_entry.section).find(a_needle) != std::string::npos || Lower(a_entry.info).find(a_needle) != std::string::npos;
		}

		void __stdcall RenderSettings()
		{
			namespace ui = ImGuiMCP;
			std::vector<Entry>       entries;
			std::vector<std::string> pages;
			{
				std::scoped_lock lock(g_lock);
				entries = g_entries;
				pages = g_pages;
			}
			if (pages.empty()) {
				ui::Text("No settings were loaded - see ChainsOfDominion.log.");
				return;
			}
			g_page = std::min(g_page, pages.size() - 1);
			ui::SetNextItemWidth(260.0f);
			if (ui::BeginCombo("Page", pages[g_page].c_str())) {
				for (std::size_t i = 0; i < pages.size(); ++i) {
					if (ui::Selectable(pages[i].c_str(), i == g_page)) {
						g_page = i;
					}
				}
				ui::EndCombo();
			}
			ui::SameLine();
			ui::SetNextItemWidth(260.0f);
			ui::InputText("Search all pages", g_search, sizeof(g_search));
			ui::SameLine();
			if (ui::Button("Reset this page")) {
				for (const auto& e : entries) {
					if (e.page == pages[g_page] && e.type != "string") {
						Set(e.key, e.def);
					}
				}
			}
			ui::Separator();
			const std::string needle = Lower(g_search);
			std::string       section = "\x01";
			int               id = 0;
			ui::BeginChild("cod_settings", ImGuiMCP::ImVec2(0, 0));
			for (const auto& e : entries) {
				if (!e.dropped.empty() || e.type == "string" || e.type == "color") {
					continue;  // features that do not exist here; text and colour settings have no native reader yet
				}
				if (needle.empty() ? e.page != pages[g_page] : !Matches(e, needle)) {
					continue;
				}
				const std::string header = needle.empty() ? e.section : e.page + (e.section.empty() ? "" : " / " + e.section);
				if (header != section) {
					section = header;
					if (!section.empty()) {
						ui::SeparatorText(section.c_str());
					}
				}
				ui::PushID(id++);
				const std::string label = e.label.empty() ? e.key : e.label;
				if (e.type == "bool") {
					bool v = e.value != 0.0;
					if (ui::Checkbox(label.c_str(), &v)) {
						Set(e.key, v ? 1.0 : 0.0);
					}
				} else if (e.type == "float") {
					float v = static_cast<float>(e.value);
					ui::SetNextItemWidth(260.0f);
					const bool changed = e.ranged ? ui::SliderFloat(label.c_str(), &v, static_cast<float>(e.min), static_cast<float>(e.max), "%.2f") :
					                                 ui::InputFloat(label.c_str(), &v, 0.0f, 0.0f, "%.2f");
					if (changed) {
						Set(e.key, v);
					}
				} else {  // int, key
					int v = static_cast<int>(std::lround(e.value));
					ui::SetNextItemWidth(260.0f);
					const bool changed = e.ranged ? ui::SliderInt(label.c_str(), &v, static_cast<int>(e.min), static_cast<int>(e.max)) :
					                                 ui::InputInt(label.c_str(), &v);
					if (changed) {
						Set(e.key, v);
					}
					if (e.type == "key") {
						ui::SameLine();
						ui::TextDisabled("(key scan code, -1 = none)");
					}
				}
				if (ui::IsItemHovered()) {
					if (!e.info.empty()) {
						ui::SetTooltip("%s\n[%s]", e.info.c_str(), e.key.c_str());
					} else {
						ui::SetTooltip("[%s]", e.key.c_str());
					}
				}
				ui::PopID();
			}
			ui::EndChild();
		}
	}

	void InstallMenu()
	{
		Menu::AddPage("Settings", RenderSettings);
	}
}
