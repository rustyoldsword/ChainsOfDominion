#include "Settings.h"

#include "Forms.h"
#include "Input.h"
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
		std::unordered_map<std::string, std::vector<std::function<void()>>> g_onChange;  // lower key -> actions; filled at kDataLoaded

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

		std::int64_t NowMs()
		{
			return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
		}

		// Settings.user.json is written ~1 s after the last change (a dragged slider changes every frame), by a worker
		// thread, never by the menu's render thread; closing the menu writes at once.
		std::atomic<std::int64_t> g_changedMs{ 0 };

		void Flush()
		{
			if (g_dirty.exchange(false)) {
				std::scoped_lock lock(g_lock);
				SaveLocked();
			}
		}

		void StartSaver()
		{
			static std::once_flag once;
			std::call_once(once, [] {
				std::thread([] {
					for (;;) {
						std::this_thread::sleep_for(std::chrono::milliseconds(250));
						if (g_dirty.load() && NowMs() - g_changedMs.load() >= 1000) {
							Flush();
						}
					}
				}).detach();
			});
		}

		void PushGlobal(const Entry& a_entry)
		{
			if (a_entry.global.empty()) {
				return;
			}
			if (auto* global = Forms::Get<RE::TESGlobal>(a_entry.global)) {
				global->value = a_entry.invert ? (a_entry.value != 0.0 ? 0.0f : 1.0f) : static_cast<float>(a_entry.value);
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
						e.invert = s.value("invert", false);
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
		}
		g_changedMs = NowMs();
		g_dirty = true;
		StartSaver();
		const auto it = g_onChange.find(Lower(a_key));
		const auto* actions = it == g_onChange.end() ? nullptr : &it->second;
		if (!copy.global.empty() || actions) {
			SKSE::GetTaskInterface()->AddTask([copy, actions] {
				if (!copy.global.empty()) {
					PushGlobal(copy);
				}
				if (actions) {
					for (const auto& action : *actions) {
						action();
					}
				}
			});
		}
	}

	void OnChange(std::string_view a_key, std::function<void()> a_action)
	{
		g_onChange[Lower(a_key)].push_back(std::move(a_action));
	}

	// ---------------------------------------------------------------------------------------------- menu
	namespace
	{
		char g_search[64]{};  // one search for all pages: what you look for stays while you move between them

		// ------------------------------------------------------------------------------ menu open / closed
		// The framework's close event, and as a fallback "no page drawn for 500 ms" (the event can be missed when the
		// menu closes another way). Both end a key capture and a text field's hold on the keyboard.
		std::atomic<std::int64_t> g_lastDrawMs{ 0 };

		bool MenuShown() { return NowMs() - g_lastDrawMs.load() < 500; }

		// the search field asks the game for text input while it is focused (ControlMap counts: one false per true);
		// render thread, and the close event
		std::atomic_bool g_textInput{ false };

		void SetTextInput(bool a_allow)
		{
			if (g_textInput.exchange(a_allow) == a_allow) {
				return;
			}
			if (auto* controls = RE::ControlMap::GetSingleton()) {
				controls->AllowTextInput(a_allow);
			}
		}

		// ------------------------------------------------------------------------------ key capture
		// "Set key": the next key (or extra mouse button) pressed while the page is shown becomes the hot key. Two
		// readers, whichever sees the press first: the framework's input callback (input thread; it also keeps the key
		// from reaching the menu and the game) and a poll of the keyboard state while the page is drawn (render
		// thread), so a capture works even if the framework's callback does not arrive. Esc cancels; the framework's
		// own menu key is never taken (it closes the menu, and the close ends the capture).
		std::mutex             g_captureLock;
		std::string            g_captureKey;    // setting waiting for a key, "" = none
		std::size_t            g_capturePage{ 0 };
		std::optional<int>     g_captured;      // code read by either reader, 0 = cancelled
		std::array<bool, 256>  g_heldAtStart{}; // keys already down when the capture began (the poll ignores them)
		std::array<bool, 256>  g_heldBefore{};

		int MenuToggleKey()  // SKSEMenuFramework.ini [General] ToggleKey, by name ("F1"); F1 when unreadable
		{
			static const int code = [] {
				char       name[64]{};
				const auto ini = (std::filesystem::current_path() / "Data/SKSE/Plugins/SKSEMenuFramework.ini").string();
				GetPrivateProfileStringA("General", "ToggleKey", "F1", name, sizeof(name), ini.c_str());
				const auto wanted = Lower(std::string(name));
				for (int c = 1; c < 256; ++c) {
					if (Lower(Input::KeyName(c)) == wanted) {
						return c;
					}
				}
				return 0x3B;
			}();
			return code;
		}

		void CancelCapture()
		{
			std::scoped_lock lock(g_captureLock);
			g_captureKey.clear();
			g_captured.reset();
		}

		void ReadKeyboard(std::array<bool, 256>& a_out)
		{
			a_out.fill(false);
			auto* devices = RE::BSInputDeviceManager::GetSingleton();
			auto* keyboard = devices ? devices->GetKeyboard() : nullptr;
			if (!keyboard) {
				return;
			}
			const auto& keys = keyboard->GetRuntimeData().curState;  // DirectInput state; IsPressed would link the device's vtable
			for (std::size_t c = 1; c < 256; ++c) {
				a_out[c] = (keys[c] & 0x80) != 0;
			}
		}

		void StartCapture(const std::string& a_key, std::size_t a_page)
		{
			std::array<bool, 256> held{};
			ReadKeyboard(held);
			std::scoped_lock lock(g_captureLock);
			g_captureKey = a_key;
			g_capturePage = a_page;
			g_captured.reset();
			g_heldAtStart = held;
			g_heldBefore = held;
		}

		// what a pressed code means for a running capture: nullopt = not ours, 0 = cancel, else the new key
		std::optional<int> Captures(int a_code)
		{
			if (a_code == 0x01) {
				return 0;
			}
			if (a_code == MenuToggleKey()) {
				return std::nullopt;
			}
			return a_code;
		}

		// the menu closed: no capture, no text field holding the keyboard, unsaved changes written
		void MenuClosed()
		{
			CancelCapture();
			SetTextInput(false);
			Flush();
		}

		void __stdcall OnMenuEvent(SKSEMenuFramework::Model::EventType a_type)
		{
			if (a_type == SKSEMenuFramework::Model::EventType::kCloseMenu) {
				MenuClosed();
			}
		}

		bool __stdcall OnCaptureInput(RE::InputEvent* a_event)
		{
			const auto* button = a_event ? a_event->AsButtonEvent() : nullptr;
			if (!button) {
				return false;
			}
			if (!MenuShown()) {  // no page drawn for 500 ms (the close event missed): end what the page held
				if (g_textInput.load()) {
					SetTextInput(false);
				}
				CancelCapture();
				return false;
			}
			std::scoped_lock lock(g_captureLock);
			if (g_captureKey.empty()) {
				return false;
			}
			int code = static_cast<int>(button->GetIDCode());
			switch (button->GetDevice()) {
			case RE::INPUT_DEVICE::kKeyboard:
				break;
			case RE::INPUT_DEVICE::kMouse:
				if (code < 2 || code > 7) {
					return false;  // left / right clicks drive the menu itself; the wheel scrolls it
				}
				code += 256;
				break;
			default:
				return false;
			}
			const auto result = Captures(code);
			if (!result) {
				return false;  // the framework's menu key works as always
			}
			if (button->IsDown() && !g_captured) {
				g_captured = *result;
			}
			return true;  // the key is not typed into the menu or passed to the game
		}

		void PollCapture()  // render thread, once a frame while a page is drawn
		{
			{
				std::scoped_lock lock(g_captureLock);
				if (g_captureKey.empty() || g_captured) {
					return;
				}
			}
			std::array<bool, 256> now{};
			ReadKeyboard(now);
			std::scoped_lock lock(g_captureLock);
			if (g_captureKey.empty() || g_captured) {
				return;
			}
			for (int c = 1; c < 256; ++c) {
				if (now[c] && !g_heldBefore[c] && !g_heldAtStart[c]) {
					if (const auto result = Captures(c)) {
						g_captured = *result;
						break;
					}
				}
				if (!now[c]) {
					g_heldAtStart[c] = false;  // released: a later press of it counts
				}
			}
			g_heldBefore = now;
		}

		// ------------------------------------------------------------------------------ hot keys sharing a key
		// key code -> the hot keys on it (labels), rebuilt each frame from the page's copy of the settings. The
		// modifier settings are not hot keys. DoM shares L between the trainer menus and the leash on purpose (the
		// trainer menu on a slaver, the leash on anyone else), so that pair is not a clash.
		std::unordered_map<int, std::vector<const Entry*>> g_keyUsers;

		bool KeyClashExempt(const Entry& a_a, const Entry& a_b)
		{
			static const std::array<std::string_view, 2> trainer{ "menu7key", "menu8key" };
			static const std::array<std::string_view, 2> leash{ "leashkey", "unleashkey" };
			const auto in = [](const auto& a_set, const Entry& a_e) { return std::ranges::find(a_set, Lower(a_e.key)) != a_set.end(); };
			return (in(trainer, a_a) && in(leash, a_b)) || (in(leash, a_a) && in(trainer, a_b));
		}

		bool IsHotkey(const Entry& a_entry)
		{
			const auto key = Lower(a_entry.key);
			return a_entry.type == "key" && a_entry.dropped.empty() && key != "modifierkey" && key != "modifierkeydefault";
		}

		void IndexKeys(const std::vector<Entry>& a_entries)
		{
			g_keyUsers.clear();
			for (const auto& e : a_entries) {
				if (IsHotkey(e) && e.value > 0.0) {
					g_keyUsers[static_cast<int>(std::lround(e.value))].push_back(&e);
				}
			}
		}

		std::vector<std::string> Clashes(const Entry& a_entry, int a_code)
		{
			std::vector<std::string> names;
			if (!IsHotkey(a_entry) || a_code <= 0) {
				return names;
			}
			if (const auto it = g_keyUsers.find(a_code); it != g_keyUsers.end()) {
				for (const auto* other : it->second) {
					if (Lower(other->key) != Lower(a_entry.key) && !KeyClashExempt(a_entry, *other)) {
						names.push_back(other->label.empty() ? other->key : other->label);
					}
				}
			}
			return names;
		}

		std::string Join(const std::vector<std::string>& a_names)
		{
			std::string out;
			for (const auto& n : a_names) {
				out += (out.empty() ? "" : ", ") + n;
			}
			return out;
		}

		// ------------------------------------------------------------------------------ Yes / No
		struct Ask
		{
			std::string           text;
			std::function<void()> yes;
		};
		std::optional<Ask> g_ask;       // render thread only
		bool               g_askOpen{ false };

		void AskFirst(std::string a_text, std::function<void()> a_yes)
		{
			g_ask = Ask{ std::move(a_text), std::move(a_yes) };
			g_askOpen = true;
		}

		void DrawAsk()
		{
			namespace ui = ImGuiMCP;
			if (g_askOpen) {
				ui::OpenPopup("Confirm##cod");
				g_askOpen = false;
			}
			if (ui::BeginPopupModal("Confirm##cod", nullptr, 0)) {
				if (g_ask) {
					ui::TextWrapped("%s", g_ask->text.c_str());
				}
				ui::Spacing();
				if (ui::Button("Yes", ImGuiMCP::ImVec2(120.0f, 0.0f))) {
					if (g_ask && g_ask->yes) {
						g_ask->yes();
					}
					g_ask.reset();
					ui::CloseCurrentPopup();
				}
				ui::SameLine();
				if (ui::Button("No", ImGuiMCP::ImVec2(120.0f, 0.0f))) {
					g_ask.reset();
					ui::CloseCurrentPopup();
				}
				ui::EndPopup();
			}
		}

		std::size_t g_currentPage{ 0 };  // render thread: the page being drawn

		// once a frame, before the page's controls: a capture that ended binds its key, asking first on a clash
		void FinishCapture(const std::vector<Entry>& a_entries)
		{
			std::optional<std::pair<std::string, int>> done;
			{
				std::scoped_lock lock(g_captureLock);
				if (!g_captureKey.empty() && g_capturePage != g_currentPage) {  // another page is shown: give up
					g_captureKey.clear();
					g_captured.reset();
				}
				if (g_captured && !g_captureKey.empty()) {
					if (*g_captured != 0) {
						done.emplace(g_captureKey, *g_captured);
					}
					g_captureKey.clear();
					g_captured.reset();
				}
			}
			if (!done) {
				return;
			}
			const auto& [key, code] = *done;
			const auto  it = std::ranges::find_if(a_entries, [&](const Entry& e) { return Lower(e.key) == Lower(key); });
			const auto  clashes = it != a_entries.end() ? Clashes(*it, code) : std::vector<std::string>{};
			if (clashes.empty()) {
				Set(key, code);
				return;
			}
			AskFirst(std::format("{} is already used by: {}.\nBoth would fire on that key. Bind it anyway?", Input::KeyName(code), Join(clashes)),
				[key, code] { Set(key, code); });
		}

		// the key's name as a button (click, then press the new key) and a small x that unbinds it
		void KeyButton(const Entry& a_entry, float)
		{
			namespace ui = ImGuiMCP;
			std::string waiting;
			{
				std::scoped_lock lock(g_captureLock);
				waiting = g_captureKey;
			}
			const int   code = static_cast<int>(std::lround(a_entry.value));
			const bool  mine = waiting == a_entry.key;
			const bool  bound = code > 0;
			const auto  clashes = Clashes(a_entry, code);
			const float x = ui::GetFrameHeight();
			const float gap = ui::GetStyle()->ItemSpacing.x;
			const float width = std::max(60.0f, ui::GetContentRegionAvail().x - x - gap);
			int         colors = 0;
			if (mine) {
				ui::PushStyleColor(ImGuiMCP::ImGuiCol_Button, ImGuiMCP::ImVec4(0.55f, 0.36f, 0.12f, 1.0f));
				++colors;
			} else if (!bound) {
				ui::PushStyleColor(ImGuiMCP::ImGuiCol_Text, ImGuiMCP::ImVec4(0.55f, 0.55f, 0.55f, 1.0f));
				++colors;
			} else if (!clashes.empty()) {
				ui::PushStyleColor(ImGuiMCP::ImGuiCol_Text, ImGuiMCP::ImVec4(1.0f, 0.62f, 0.25f, 1.0f));
				++colors;
			}
			std::string text = mine ? "Press a key (Esc cancels)" : bound ? Input::KeyName(code) : "not set";
			if (!mine && !clashes.empty()) {
				text += "  (!)";
			}
			if (ui::Button(text.c_str(), ImGuiMCP::ImVec2(width, 0.0f))) {
				if (mine) {
					CancelCapture();
				} else {
					StartCapture(a_entry.key, g_currentPage);
				}
			}
			ui::PopStyleColor(colors);
			if (ui::IsItemHovered() && !mine) {
				if (clashes.empty()) {
					ui::SetTooltip("Click, then press the new key");
				} else {
					ui::SetTooltip("Also on this key: %s\nClick, then press the new key", Join(clashes).c_str());
				}
			}
			ui::SameLine();
			if (ui::Button("x", ImGuiMCP::ImVec2(x, 0.0f))) {
				Set(a_entry.key, -1.0);
			}
			if (ui::IsItemHovered()) {
				ui::SetTooltip("Unbind");
			}
		}

		bool Matches(const Entry& a_entry, const std::string& a_needle)
		{
			if (a_needle.empty()) {
				return true;
			}
			return Lower(a_entry.label).find(a_needle) != std::string::npos || Lower(a_entry.key).find(a_needle) != std::string::npos ||
			       Lower(a_entry.section).find(a_needle) != std::string::npos || Lower(a_entry.info).find(a_needle) != std::string::npos;
		}

		// DoM's MCM texts keep its translation marker ("$Quick capture ...") and a few typos; shown clean
		std::string Clean(std::string a_text)
		{
			if (!a_text.empty() && a_text.front() == '$') {
				a_text.erase(0, 1);
			}
			for (const auto& [from, to] : { std::pair{ "tghis", "this" }, std::pair{ "mofifiers", "modifiers" } }) {
				if (const auto at = a_text.find(from); at != std::string::npos) {
					a_text.replace(at, std::strlen(from), to);
				}
			}
			return a_text;
		}

		// ------------------------------------------------------------------------------ pages in the side menu
		// Each schema page is one item under "Chains of Dominion" in the framework's menu. The hot keys of DoM's
		// "Hotkeys" and "Wheel menu" pages live on the Hotkeys page; the rest of "Wheel menu" stays a page of its own.
		std::string PageOf(const Entry& a_entry)
		{
			static const std::unordered_map<std::string_view, std::string_view> names{
				{ "Chains of Dominion", "General" }, { "DOM (main page)", "General" }, { "Hidden", "Debug" }, { "Wheel menu", "Wheel menus" },
				{ "Punishment & Abuse", "Training" }, { "Equipment & Clothes", "Clothes and gear" }, { "Sex & Gender", "Sex and gender" }
			};
			if (a_entry.type == "key" && (a_entry.page == "Hotkeys" || a_entry.page == "Wheel menu")) {
				return "Hotkeys";
			}
			if (a_entry.own) {  // our own settings join the DoM page they belong to
				static const std::unordered_map<std::string_view, std::string_view> bySection{ { "Capture", "Capture" },
					{ "Predator's eye", "Capture" }, { "Struggle (QTE)", "Capture" }, { "Death of a held NPC", "Capture" },
					{ "Personality", "Personality" } };
				const auto it = bySection.find(a_entry.section);
				return it != bySection.end() ? std::string(it->second) : std::string("General");
			}
			const auto it = names.find(a_entry.page);
			return it != names.end() ? std::string(it->second) : a_entry.page;
		}

		bool Shown(const Entry& a_entry)  // features that do not exist here; text and colour settings have no native reader yet
		{
			return a_entry.dropped.empty() && a_entry.type != "string" && a_entry.type != "color";
		}

		std::vector<std::string> g_menuPages;  // side-menu order, filled by InstallMenu

		// one control: the label on the left, the control in a column of its own
		void Control(const Entry& a_entry)
		{
			namespace ui = ImGuiMCP;
			ui::TableNextRow();
			ui::TableNextColumn();
			ui::AlignTextToFramePadding();
			ui::TextWrapped("%s", (a_entry.label.empty() ? a_entry.key : a_entry.label).c_str());
			const auto tip = [&] {
				if (ui::IsItemHovered()) {
					const auto info = Clean(a_entry.info);
					ui::SetTooltip("%s%s[%s]", info.c_str(), info.empty() ? "" : "\n", a_entry.key.c_str());
				}
			};
			tip();
			ui::TableNextColumn();
			ui::SetNextItemWidth(-1.0f);
			if (a_entry.type == "bool") {
				bool v = a_entry.value != 0.0;
				if (ui::Checkbox("##v", &v)) {
					Set(a_entry.key, v ? 1.0 : 0.0);
				}
			} else if (a_entry.type == "float") {
				float      v = static_cast<float>(a_entry.value);
				const bool changed = a_entry.ranged ?
				                         ui::SliderFloat("##v", &v, static_cast<float>(a_entry.min), static_cast<float>(a_entry.max), "%.2f") :
				                         ui::InputFloat("##v", &v, 0.0f, 0.0f, "%.2f");
				if (changed) {
					Set(a_entry.key, v);
				}
			} else if (a_entry.type == "key") {
				KeyButton(a_entry, -1.0f);
			} else {
				int        v = static_cast<int>(std::lround(a_entry.value));
				const bool changed = a_entry.ranged ? ui::SliderInt("##v", &v, static_cast<int>(a_entry.min), static_cast<int>(a_entry.max)) :
				                                      ui::InputInt("##v", &v);
				if (changed) {
					Set(a_entry.key, v);
				}
			}
			tip();
		}

		// a section as a framed card; height follows its content
		void Card(const std::string& a_title, const std::vector<const Entry*>& a_entries, int a_id)
		{
			namespace ui = ImGuiMCP;
			ui::PushID(a_id);
			ui::BeginChild("card", ImGuiMCP::ImVec2(0, 0), ImGuiMCP::ImGuiChildFlags_Border | ImGuiMCP::ImGuiChildFlags_AutoResizeY);
			if (!a_title.empty()) {
				ui::SeparatorText(a_title.c_str());
			}
			if (ui::BeginTable("rows", 2, ImGuiMCP::ImGuiTableFlags_SizingStretchProp)) {
				ui::TableSetupColumn("label", ImGuiMCP::ImGuiTableColumnFlags_WidthStretch, 1.4f);
				ui::TableSetupColumn("control", ImGuiMCP::ImGuiTableColumnFlags_WidthStretch, 1.0f);
				int row = 0;
				for (const auto* e : a_entries) {
					ui::PushID(row++);
					Control(*e);
					ui::PopID();
				}
				ui::EndTable();
			}
			ui::EndChild();
			ui::PopID();
		}

		// cards in two columns when the window is wide enough, the columns balanced by rows
		void Cards(const std::vector<std::pair<std::string, std::vector<const Entry*>>>& a_cards)
		{
			namespace ui = ImGuiMCP;
			const int columns = ui::GetContentRegionAvail().x > 760.0f ? 2 : 1;
			std::vector<std::vector<std::size_t>> placed(columns);
			std::vector<std::size_t>              load(columns, 0);
			for (std::size_t i = 0; i < a_cards.size(); ++i) {
				const auto col = static_cast<std::size_t>(std::ranges::min_element(load) - load.begin());
				placed[col].push_back(i);
				load[col] += a_cards[i].second.size() + 2;
			}
			if (!ui::BeginTable("cards", columns, ImGuiMCP::ImGuiTableFlags_SizingStretchSame)) {
				return;
			}
			ui::TableNextRow();
			for (int c = 0; c < columns; ++c) {
				ui::TableNextColumn();
				for (const auto i : placed[c]) {
					Card(a_cards[i].first, a_cards[i].second, static_cast<int>(i));
				}
			}
			ui::EndTable();
		}

		// search box and reset on every page; a search shows matches from all pages
		bool Header(const std::string& a_page, const std::vector<Entry>& a_entries)
		{
			namespace ui = ImGuiMCP;
			ui::SetNextItemWidth(280.0f);
			ui::InputTextWithHint("##search", "Search all settings", g_search, sizeof(g_search));
			SetTextInput(ui::IsItemActive());  // letters go to the field, not to the game
			ui::SameLine();
			if (g_search[0] && ui::Button("Clear search")) {
				g_search[0] = 0;
			}
			ui::SameLine();
			if (ui::Button("Reset this page to defaults")) {
				std::vector<std::pair<std::string, double>> defaults;
				for (const auto& e : a_entries) {
					if (Shown(e) && PageOf(e) == a_page) {
						defaults.emplace_back(e.key, e.def);
					}
				}
				AskFirst(std::format("Reset all {} settings on the page \"{}\" to their defaults?", defaults.size(), a_page), [defaults] {
					for (const auto& [key, value] : defaults) {
						Set(key, value);
					}
				});
			}
			ui::Spacing();
			if (!g_search[0]) {
				return false;
			}
			const auto needle = Lower(g_search);
			std::vector<std::pair<std::string, std::vector<const Entry*>>> cards;
			for (const auto& e : a_entries) {
				if (!Shown(e) || !Matches(e, needle)) {
					continue;
				}
				auto title = PageOf(e) + (e.section.empty() || PageOf(e) == "Hotkeys" ? "" : " - " + Clean(e.section));
				if (cards.empty() || cards.back().first != title) {
					cards.emplace_back(std::move(title), std::vector<const Entry*>{});
				}
				cards.back().second.push_back(&e);
			}
			if (cards.empty()) {
				ui::TextDisabled("Nothing found.");
			}
			Cards(cards);
			return true;
		}

		void RenderHotkeys(const std::vector<Entry>& a_entries);

		void DrawPage(std::size_t a_index, const std::vector<Entry>& entries);

		void RenderPage(std::size_t a_index)
		{
			g_lastDrawMs = NowMs();
			g_currentPage = a_index;
			std::vector<Entry> entries;
			{
				std::scoped_lock lock(g_lock);
				entries = g_entries;
			}
			IndexKeys(entries);
			PollCapture();
			FinishCapture(entries);
			if (a_index < g_menuPages.size()) {
				DrawPage(a_index, entries);
			}
			DrawAsk();
		}

		void DrawPage(std::size_t a_index, const std::vector<Entry>& entries)
		{
			const auto& page = g_menuPages[a_index];
			if (Header(page, entries)) {
				return;
			}
			if (page == "Hotkeys") {
				RenderHotkeys(entries);
				return;
			}
			std::vector<std::pair<std::string, std::vector<const Entry*>>> cards;
			for (const auto& e : entries) {
				if (!Shown(e) || PageOf(e) != page) {
					continue;
				}
				const auto title = Clean(e.section);
				auto       it = std::ranges::find(cards, title, &std::pair<std::string, std::vector<const Entry*>>::first);
				if (it == cards.end()) {
					cards.emplace_back(title, std::vector<const Entry*>{});
					it = std::prev(cards.end());
				}
				it->second.push_back(&e);
			}
			Cards(cards);
		}

		template <std::size_t I>
		void __stdcall PageFn()
		{
			RenderPage(I);
		}

		template <std::size_t... I>
		constexpr auto PageFns(std::index_sequence<I...>)
		{
			return std::array<SKSEMenuFramework::Model::RenderFunction, sizeof...(I)>{ &PageFn<I>... };
		}

		// ------------------------------------------------------------------------------ the Hotkeys page
		// DoM binds its actions in mirror pairs: a key does its action, and with the modifier held the pair's other
		// action (menu1 = Orders / Shift Info, menu3 = Info / Shift Orders). One key per pair is enough, so the page
		// shows the pair's main key; the second key of each pair is under "Separate keys for the modifier actions".
		struct Hotkey
		{
			const char* key;     // setting of the main key
			const char* mirror;  // setting of the pair's other key, or nullptr
			const char* icon;
			const char* label;   // what the key does
			const char* shift;   // what modifier + key does
		};

		struct HotkeyGroup
		{
			const char*         title;
			const char*         icon;
			std::vector<Hotkey> keys;
		};

		const std::vector<HotkeyGroup>& HotkeyGroups()
		{
			static const std::vector<HotkeyGroup> groups{
				{ "Wheel menus", "wheel",
					{ { "menu0key", nullptr, "wheel", "Slave menu", "All menus" },
						{ "menu1key", "menu3key", "tab_orders", "Orders", "Info" },
						{ "menu2key", "menu4key", "threaten", "Abuse", "Training" },
						{ "menu5key", "menu6key", "tab_group", "Group orders", "Group info" },
						{ "menu9key", "menu10key", "tab_train", "Group abuse", "Group training" },
						{ "menu7key", "menu8key", "post", "Trainer management", "Trainer abuse" } } },
				{ "Capture and transport", "chains",
					{ { "abductionkey", "favorkey", "chains", "Capture", "Do a favor" },
						{ "baginkey", "bagoutkey", "cmd_bag", "Put in a bag", "Take out of a bag" },
						{ "leashkey", "unleashkey", "leash_rope", "Leash", "Unleash" },
						{ "inventorykey", "invbagkey", "inventory", "Inventory", "Carried bundle" },
						{ "actionkey", "diarykey", "order_to", "Custom action", "Open diary" } } },
				{ "Read the slave", "read_personality",
					{ { "personalitykey", "personalitydigitskey", "read_personality", "Traits", "Traits as numbers" },
						{ "feelingskey", "feelingsdigitskey", "read_feelings", "Feelings", "Feelings as numbers" },
						{ "moodkey", "statuskey", "read_mood", "Mood", "Status" } } },
				{ "Command and discipline", "tab_orders",
					{ { "followkey", "followallkey", "cmd_follow", "Posing slaves follow", "All slaves follow" },
						{ "kneelkey", "attentionkey", "attention", "All slaves kneel", "All slaves stand at attention" },
						{ "stripkey", "ripoffkey", "cmd_strip", "Order to strip", "Rip off clothes" },
						{ "praisekey", "scoldkey", "praise", "Praise", "Scold" },
						{ "punishkey", "chokekey", "punish", "Set an example", "Choke" },
						{ "fixmekey", "comekey", "re_equip", "Reset actor", "Allow orgasm" } } },
			};
			return groups;
		}

		const Entry* Find(const std::vector<Entry>& a_entries, std::string_view a_key)
		{
			const auto it = std::ranges::find_if(a_entries, [&](const Entry& e) { return Lower(e.key) == a_key; });
			return it != a_entries.end() ? &*it : nullptr;
		}

		void IconCell(const char* a_icon, float a_size)
		{
			namespace ui = ImGuiMCP;
			if (auto texture = Menu::Icon(a_icon)) {
				ui::Image(texture, ImGuiMCP::ImVec2(a_size, a_size));
			} else {
				ui::Dummy(ImGuiMCP::ImVec2(a_size, a_size));
			}
		}

		// one row: icon | what the key does, and in grey what it does with the modifier | key button
		void HotkeyRow(const Entry& a_entry, const char* a_icon, const char* a_label, const char* a_shift, const std::string& a_modifier)
		{
			namespace ui = ImGuiMCP;
			const float h = ui::GetFrameHeight();
			ui::TableNextRow();
			ui::TableNextColumn();
			IconCell(a_icon, h * 1.25f);
			ui::TableNextColumn();
			ui::BeginGroup();
			ui::TextUnformatted(a_label);
			if (a_shift) {
				ui::TextDisabled("%s + key: %s", a_modifier.c_str(), a_shift);
			}
			ui::EndGroup();
			if (ui::IsItemHovered()) {
				ui::SetTooltip("%s\n[%s]", Clean(a_entry.info).c_str(), a_entry.key.c_str());
			}
			ui::TableNextColumn();
			KeyButton(a_entry, -1.0f);
		}

		void HotkeyCard(const HotkeyGroup& a_group, const std::vector<Entry>& a_entries, const std::string& a_modifier, int a_id)
		{
			namespace ui = ImGuiMCP;
			ui::PushID(a_id);
			ui::BeginChild("hk", ImGuiMCP::ImVec2(0, 0), ImGuiMCP::ImGuiChildFlags_Border | ImGuiMCP::ImGuiChildFlags_AutoResizeY);
			IconCell(a_group.icon, ui::GetTextLineHeight() * 1.4f);
			ui::SameLine();
			ui::AlignTextToFramePadding();
			ui::SeparatorText(a_group.title);
			if (ui::BeginTable("keys", 3, ImGuiMCP::ImGuiTableFlags_SizingStretchProp)) {
				ui::TableSetupColumn("icon", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, ui::GetFrameHeight() * 1.25f);
				ui::TableSetupColumn("label", ImGuiMCP::ImGuiTableColumnFlags_WidthStretch, 1.0f);
				ui::TableSetupColumn("key", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 150.0f);
				int row = 0;
				for (const auto& hk : a_group.keys) {
					if (const auto* e = Find(a_entries, hk.key)) {
						ui::PushID(row++);
						HotkeyRow(*e, hk.icon, hk.label, hk.shift, a_modifier);
						ui::PopID();
					}
				}
				ui::EndTable();
			}
			ui::EndChild();
			ui::PopID();
		}

		void RenderHotkeys(const std::vector<Entry>& a_entries)
		{
			namespace ui = ImGuiMCP;
			const auto* modifier = Find(a_entries, "modifierkey");
			const auto* only = Find(a_entries, "modifierkeydefault");
			const auto  modName = modifier ? Input::KeyName(static_cast<int>(std::lround(modifier->value))) : std::string("Modifier");
			// the modifier: one key for every hot key
			ui::BeginChild("modifier", ImGuiMCP::ImVec2(0, 0), ImGuiMCP::ImGuiChildFlags_Border | ImGuiMCP::ImGuiChildFlags_AutoResizeY);
			if (ui::BeginTable("mod", 3, ImGuiMCP::ImGuiTableFlags_SizingStretchProp)) {
				ui::TableSetupColumn("icon", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, ui::GetFrameHeight() * 1.6f);
				ui::TableSetupColumn("text", ImGuiMCP::ImGuiTableColumnFlags_WidthStretch, 1.0f);
				ui::TableSetupColumn("key", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 150.0f);
				ui::TableNextRow();
				ui::TableNextColumn();
				IconCell("ui_next", ui::GetFrameHeight() * 1.6f);
				ui::TableNextColumn();
				ui::TextUnformatted("Modifier");
				ui::TextDisabled("Hold it with a hot key for that key's second action");
				ui::TableNextColumn();
				if (modifier) {
					ui::PushID("modkey");
					KeyButton(*modifier, -1.0f);
					ui::PopID();
				}
				ui::EndTable();
			}
			if (only) {
				bool required = only->value > 0.0;
				if (ui::Checkbox("Hot keys work only while the modifier is held", &required)) {
					Set(only->key, required ? (modifier && modifier->value > 0.0 ? modifier->value : 42.0) : -1.0);
				}
				if (ui::IsItemHovered()) {
					ui::SetTooltip("Stops the hot keys from firing by accident while you type or play. [modifierkeydefault]");
				}
			}
			ui::EndChild();
			ui::Spacing();
			// the four groups, two columns when there is room
			const auto& groups = HotkeyGroups();
			const int   columns = ui::GetContentRegionAvail().x > 760.0f ? 2 : 1;
			if (ui::BeginTable("groups", columns, ImGuiMCP::ImGuiTableFlags_SizingStretchSame)) {
				for (std::size_t i = 0; i < groups.size(); ++i) {
					if (i % columns == 0) {
						ui::TableNextRow();
					}
					ui::TableNextColumn();
					HotkeyCard(groups[i], a_entries, modName, static_cast<int>(i));
				}
				ui::EndTable();
			}
			ui::Spacing();
			if (ui::CollapsingHeader("Separate keys for the modifier actions")) {
				ui::TextDisabled("Only if you want a second action on a key of its own instead of %s + key.", modName.c_str());
				if (ui::BeginTable("mirrors", 3, ImGuiMCP::ImGuiTableFlags_SizingStretchProp)) {
					ui::TableSetupColumn("icon", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, ui::GetFrameHeight() * 1.25f);
					ui::TableSetupColumn("label", ImGuiMCP::ImGuiTableColumnFlags_WidthStretch, 1.0f);
					ui::TableSetupColumn("key", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 150.0f);
					int row = 100;
					for (const auto& group : groups) {
						for (const auto& hk : group.keys) {
							const auto* e = hk.mirror ? Find(a_entries, hk.mirror) : nullptr;
							if (e) {
								ui::PushID(row++);
								HotkeyRow(*e, hk.icon, hk.shift, hk.label, modName);
								ui::PopID();
							}
						}
					}
					ui::EndTable();
				}
			}
			if (ui::CollapsingHeader("Debug keys")) {
				if (ui::BeginTable("debug", 3, ImGuiMCP::ImGuiTableFlags_SizingStretchProp)) {
					ui::TableSetupColumn("icon", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, ui::GetFrameHeight() * 1.25f);
					ui::TableSetupColumn("label", ImGuiMCP::ImGuiTableColumnFlags_WidthStretch, 1.0f);
					ui::TableSetupColumn("key", ImGuiMCP::ImGuiTableColumnFlags_WidthFixed, 150.0f);
					int row = 200;
					if (const auto* e = Find(a_entries, "freecamkey")) {
						ui::PushID(row++);
						HotkeyRow(*e, "look_at_me", "Free camera (during animations)", "Pose test", modName);
						ui::PopID();
					}
					if (const auto* e = Find(a_entries, "testkey")) {
						ui::PushID(row++);
						HotkeyRow(*e, "pose", "Pose test", "Free camera", modName);
						ui::PopID();
					}
					ui::EndTable();
				}
			}
		}
	}

	void InstallMenu()
	{
		std::vector<std::string> found;
		{
			std::scoped_lock lock(g_lock);
			for (const auto& e : g_entries) {
				if (Shown(e)) {
					if (auto page = PageOf(e); std::ranges::find(found, page) == found.end()) {
						found.push_back(std::move(page));
					}
				}
			}
		}
		static constexpr std::array<std::string_view, 13> order{ "Hotkeys", "General", "Capture", "Wheel menus", "Training", "Personality",
			"Clothes and gear", "Sex and gender", "Animations", "NPCs", "Player", "Notifications", "Debug" };
		g_menuPages.clear();
		for (const auto page : order) {
			if (std::ranges::find(found, page) != found.end()) {
				g_menuPages.emplace_back(page);
			}
		}
		for (const auto& page : found) {  // a page the order does not know goes last
			if (std::ranges::find(g_menuPages, page) == g_menuPages.end()) {
				g_menuPages.push_back(page);
			}
		}
		static constexpr auto fns = PageFns(std::make_index_sequence<24>{});
		if (g_menuPages.size() > fns.size()) {
			logger::warn("settings: {} settings pages, the menu shows the first {}", g_menuPages.size(), fns.size());
			g_menuPages.resize(fns.size());
		}
		static std::vector<std::string> names;  // the framework keeps the name pointers
		names = g_menuPages;
		for (std::size_t i = 0; i < names.size(); ++i) {
			Menu::AddPage(names[i].c_str(), fns[i]);
		}
		if (Menu::Available()) {
			SKSEMenuFramework::AddInputEvent(OnCaptureInput);
			SKSEMenuFramework::AddEvent(OnMenuEvent, 0.0f);
		}
	}
}
