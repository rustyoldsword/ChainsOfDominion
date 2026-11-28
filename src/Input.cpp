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
