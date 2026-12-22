// What the mod says to the player: notification lines and yes / no questions (declared in PCH.h).

namespace CoD
{
	namespace
	{
		// The message panel of Vitals HUD: 1.4.0+ takes lines straight (VitalsHUD_PushMessage), with or without SL
		// Survival; an older Vitals HUD shows only SexLab Survival Framework's queue (SLSFW_PushMessage, 0.7.3+), where
		// Diary of Mine's own scripts already go (it routes Debug.Notification of every DOM* script).
		using PushFn = bool (*)(const char*);

		PushFn Find(const wchar_t* a_module, const char* a_export)
		{
			const auto module = ::GetModuleHandleW(a_module);
			return module ? reinterpret_cast<PushFn>(::GetProcAddress(module, a_export)) : nullptr;
		}

		bool Push(const char* a_text)
		{
			static const PushFn hud = Find(L"VitalsHUD.dll", "VitalsHUD_PushMessage");
			static const PushFn sls = Find(L"SLSurvivalFramework.dll", "SLSFW_PushMessage");
			return (hud && hud(a_text)) || (sls && sls(a_text));
		}

		class Answer final : public RE::IMessageBoxCallback
		{
		public:
			Answer(std::function<void()> a_yes, std::function<void()> a_no) : _yes(std::move(a_yes)), _no(std::move(a_no)) {}

			void Run(std::uint8_t a_button) override
			{
				// R8: an answer to a question of the game before a load is not acted on in this one
				if (!WorldSession::Valid(_epoch)) {
					return;
				}
				auto& then = a_button == 0 ? _yes : _no;
				if (then) {
					then();
				}
			}

		private:
			std::function<void()> _yes, _no;
			std::uint64_t         _epoch{ WorldSession::Current() };
		};
	}

	void Notify(const std::string& a_text)
	{
		if (a_text.empty()) {
			return;
		}
		// no panel (Vitals HUD missing or its panel off): the game's own notification, as Debug.Notification
		if (!Push(a_text.c_str())) {
			RE::SendHUDMessage::ShowHUDMessage(a_text.c_str());
		}
	}

	bool Confirm(const std::string& a_text, std::function<void()> a_yes, std::function<void()> a_no)
	{
		RE::BSString             body(a_text.c_str());
		RE::BSTArray<RE::BSString> buttons;
		buttons.push_back(RE::BSString("Yes"));
		buttons.push_back(RE::BSString("No"));
		RE::BSTSmartPointer<RE::IMessageBoxCallback> answer{ new Answer(std::move(a_yes), std::move(a_no)) };
		return RE::MessageBoxMenu::Create(body, answer, 0, 4, 10, buttons);
	}
}
