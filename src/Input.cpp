#include "Input.h"

#include "Settings.h"

namespace CoD::Input
{
	namespace
	{
		struct Binding
		{
			std::string setting;
			Handler     handler;
		};

		std::vector<Binding> g_bindings;
		std::atomic_bool     g_modifier{ false };

		class Sink final : public RE::BSTEventSink<RE::InputEvent*>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_event, RE::BSTEventSource<RE::InputEvent*>*) override
			{
				if (!a_event || !WorldSession::ready.load()) {
					return RE::BSEventNotifyControl::kContinue;
				}
				for (auto* event = *a_event; event; event = event->next) {
					const auto* button = event->AsButtonEvent();
					if (!button) {
						continue;
					}
					std::int32_t code = static_cast<std::int32_t>(button->GetIDCode());
					switch (button->GetDevice()) {
					case RE::INPUT_DEVICE::kKeyboard:
						break;
					case RE::INPUT_DEVICE::kMouse:
						code += 256;  // SKSE scan code convention
						break;
					default:
						continue;  // gamepad buttons are not bound here
					}
					const int modifier = Settings::Int("modifierkey");
					if (modifier > 0 && code == modifier) {
						g_modifier = button->IsPressed();
					}
					if (!button->IsDown() || !GameAcceptsKeys()) {
						continue;
					}
					for (const auto& binding : g_bindings) {
						const int key = Settings::Int(binding.setting);
						if (key > 0 && key == code) {
							const bool mod = g_modifier.load();
							auto       handler = binding.handler;
							SKSE::GetTaskInterface()->AddTask([handler, mod] { handler(mod); });
						}
					}
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};
	}

	bool GameAcceptsKeys()
	{
		auto* ui = RE::UI::GetSingleton();
		if (!ui) {
			return false;
		}
		// UI::GameIsPaused() answers true all the time in this load order, so the menus are named
		static const std::array menus{ RE::Console::MENU_NAME, RE::DialogueMenu::MENU_NAME, RE::InventoryMenu::MENU_NAME, RE::MagicMenu::MENU_NAME,
			RE::ContainerMenu::MENU_NAME, RE::BarterMenu::MENU_NAME, RE::GiftMenu::MENU_NAME, RE::MapMenu::MENU_NAME, RE::JournalMenu::MENU_NAME,
			RE::MessageBoxMenu::MENU_NAME, RE::SleepWaitMenu::MENU_NAME, RE::CraftingMenu::MENU_NAME, RE::LockpickingMenu::MENU_NAME,
			RE::BookMenu::MENU_NAME, RE::StatsMenu::MENU_NAME, RE::RaceSexMenu::MENU_NAME, RE::LoadingMenu::MENU_NAME, RE::MainMenu::MENU_NAME,
			RE::TweenMenu::MENU_NAME, RE::FavoritesMenu::MENU_NAME, RE::TrainingMenu::MENU_NAME, RE::LevelUpMenu::MENU_NAME,
			RE::FaderMenu::MENU_NAME };
		for (const auto& menu : menus) {
			if (ui->IsMenuOpen(menu)) {
				return false;
			}
		}
		if (ui->IsMenuOpen("CustomMenu") || ui->IsMenuOpen("UITextEntryMenu")) {
			return false;
		}
		auto* controls = RE::ControlMap::GetSingleton();
		return !controls || controls->textEntryCount == 0;
	}

	std::string KeyName(int a_code)
	{
		if (a_code <= 0) {
			return "none";
		}
		if (a_code >= 0x02 && a_code <= 0x0B) {
			return std::to_string((a_code - 1) % 10);  // 0x02 = 1 ... 0x0B = 0
		}
		if (a_code >= 0x3B && a_code <= 0x44) {
			return std::format("F{}", a_code - 0x3A);
		}
		if (a_code >= 256) {  // SKSE mouse convention: 256 + button
			switch (a_code - 256) {
			case 0: return "Left Mouse";
			case 1: return "Right Mouse";
			case 2: return "Middle Mouse";
			case 8: return "Wheel Up";
			case 9: return "Wheel Down";
			default: return std::format("Mouse {}", a_code - 256 + 1);
			}
		}
		static const std::unordered_map<int, const char*> names{
			{ 0x01, "Esc" }, { 0x0C, "-" }, { 0x0D, "=" }, { 0x0E, "Backspace" }, { 0x0F, "Tab" }, { 0x10, "Q" }, { 0x11, "W" }, { 0x12, "E" },
			{ 0x13, "R" }, { 0x14, "T" }, { 0x15, "Y" }, { 0x16, "U" }, { 0x17, "I" }, { 0x18, "O" }, { 0x19, "P" }, { 0x1A, "[" }, { 0x1B, "]" },
			{ 0x1C, "Enter" }, { 0x1D, "Left Ctrl" }, { 0x1E, "A" }, { 0x1F, "S" }, { 0x20, "D" }, { 0x21, "F" }, { 0x22, "G" }, { 0x23, "H" },
			{ 0x24, "J" }, { 0x25, "K" }, { 0x26, "L" }, { 0x27, ";" }, { 0x28, "'" }, { 0x29, "`" }, { 0x2A, "Left Shift" }, { 0x2B, "\\" },
			{ 0x2C, "Z" }, { 0x2D, "X" }, { 0x2E, "C" }, { 0x2F, "V" }, { 0x30, "B" }, { 0x31, "N" }, { 0x32, "M" }, { 0x33, "," }, { 0x34, "." },
			{ 0x35, "/" }, { 0x36, "Right Shift" }, { 0x37, "Num *" }, { 0x38, "Left Alt" }, { 0x39, "Space" }, { 0x3A, "Caps Lock" },
			{ 0x45, "Num Lock" }, { 0x46, "Scroll Lock" }, { 0x47, "Num 7" }, { 0x48, "Num 8" }, { 0x49, "Num 9" }, { 0x4A, "Num -" },
			{ 0x4B, "Num 4" }, { 0x4C, "Num 5" }, { 0x4D, "Num 6" }, { 0x4E, "Num +" }, { 0x4F, "Num 1" }, { 0x50, "Num 2" }, { 0x51, "Num 3" },
			{ 0x52, "Num 0" }, { 0x53, "Num ." }, { 0x57, "F11" }, { 0x58, "F12" }, { 0x9C, "Num Enter" }, { 0x9D, "Right Ctrl" },
			{ 0xB5, "Num /" }, { 0xB7, "Print Screen" }, { 0xB8, "Right Alt" }, { 0xC5, "Pause" }, { 0xC7, "Home" }, { 0xC8, "Up" },
			{ 0xC9, "Page Up" }, { 0xCB, "Left" }, { 0xCD, "Right" }, { 0xCF, "End" }, { 0xD0, "Down" }, { 0xD1, "Page Down" },
			{ 0xD2, "Insert" }, { 0xD3, "Delete" }
		};
		const auto it = names.find(a_code);
		return it != names.end() ? it->second : std::format("key {}", a_code);
	}

	void Bind(std::string_view a_setting, Handler a_handler)
	{
		g_bindings.push_back({ std::string(a_setting), std::move(a_handler) });
	}

	void Install()
	{
		static Sink sink;
		if (auto* devices = RE::BSInputDeviceManager::GetSingleton()) {
			devices->AddEventSink(&sink);
			logger::info("input: {} hot key binding(s) installed", g_bindings.size());
		}
	}
}
