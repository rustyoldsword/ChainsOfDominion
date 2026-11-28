#include "DataFixes.h"

namespace CoD::DataFixes
{
	namespace
	{
		constexpr std::string_view kMaster = "DiaryOfMine.esm";

		// GetIsSex on the player whose sex parameter is a_from becomes a_to; true when one condition was changed
		bool FlipPlayerSex(RE::TESTopicInfo* a_info, RE::SEX a_from, RE::SEX a_to)
		{
			for (auto* item = a_info ? a_info->objConditions.head : nullptr; item; item = item->next) {
				auto& data = item->data;
				if (data.functionData.function.get() != RE::FUNCTION_DATA::FunctionID::kGetIsSex) {
					continue;
				}
				const auto sex = static_cast<RE::SEX>(reinterpret_cast<std::uintptr_t>(data.functionData.params[0]));
				if (sex != a_from) {
					continue;
				}
				data.functionData.params[0] = reinterpret_cast<void*>(static_cast<std::uintptr_t>(a_to));
				return true;
			}
			return false;
		}

		RE::TESTopicInfo* Info(RE::FormID a_local)
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			return data ? data->LookupForm<RE::TESTopicInfo>(a_local, kMaster) : nullptr;
		}
	}

	void Install()
	{
		int fixed = 0, missing = 0;

		// INFO FED5A0 "Yes, Mistress." (DOM01DialogueSlaveUndressTopic): DoM gates it on Ref(PLAYER).GetIsSex(Male),
		// so a female player never hears "Mistress" and a male one does. The line is for a female player.
		if (auto* info = Info(0xFED5A0)) {
			if (FlipPlayerSex(info, RE::SEX::kMale, RE::SEX::kFemale)) {
				++fixed;
				logger::info("data fixes: INFO FED5A0 \"Yes, Mistress.\" now asks for a female player (DoM asked for a male one)");
			} else {
				logger::warn("data fixes: INFO FED5A0 has no GetIsSex(Male) condition any more - left as it is");
			}
		} else {
			++missing;
		}

		logger::info("data fixes: {} record(s) fixed in memory, {} not found", fixed, missing);
	}
}
