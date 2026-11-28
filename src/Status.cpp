#include "Status.h"

#include "Captivity.h"
#include "Menu.h"
#include "Registry.h"
#include "Shim.h"

// Two read-only menu pages: who is held, and which Diary of Mine functions the game has called that are not
// ported yet (the same list goes to ChainsOfDominion_unported.json in the SKSE log folder).
namespace CoD::Status
{
	namespace
	{
		struct Row
		{
			std::string  name;
			RE::FormID   id{ 0 };
			std::string  behaviour;
			float        days{ 0.0f };
			bool         loaded{ false };
		};

		std::mutex       g_lock;
		std::vector<Row> g_rows;  // refreshed on the main thread

		void __stdcall RenderCaptives()
		{
			namespace ui = ImGuiMCP;
			std::vector<Row> rows;
			{
				std::scoped_lock lock(g_lock);
				rows = g_rows;
			}
			ui::Text("%d captive(s)", static_cast<int>(rows.size()));
			ui::Separator();
			ui::TextDisabled("The buttons do what the matching dialogue line does - a fallback while content is being ported.");
			for (const auto& row : rows) {
				ui::PushID(static_cast<int>(row.id));
				ui::Text("%s  [%08X]  %s  held %.1f day(s)%s", row.name.c_str(), row.id, row.behaviour.c_str(), row.days, row.loaded ? "" : "  (not loaded)");
				const auto order = [&](const char* a_label, int a_what) {
					ui::SameLine();
					if (ui::Button(a_label)) {
						const auto id = row.id;
						SKSE::GetTaskInterface()->AddTask([id, a_what] {
							auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
							if (!actor) {
								return;
							}
							switch (a_what) {
							case 0:
								Captivity::SetBehaviour(actor, Registry::Behaviour::Follow, "menu");
								break;
							case 1:
								Captivity::SetBehaviour(actor, Registry::Behaviour::Wait, "menu");
								break;
							case 2:
								Captivity::TieUp(actor, "menu");
								break;
							case 3:
								Captivity::Untie(actor, "menu");
								break;
							default:
								Captivity::Release(actor, "menu");
								break;
							}
						});
					}
				};
				order("Follow", 0);
				order("Wait", 1);
				order("Tie up", 2);
				order("Untie", 3);
				order("Release", 4);
				ui::PopID();
			}
		}

		void __stdcall RenderPorting()
		{
			namespace ui = ImGuiMCP;
			const auto stats = Shim::GetStats();
			ui::TextWrapped("Chains of Dominion runs Diary of Mine's content with native code. %d script functions are bound; %d have native code, "
							"%d are handled another way. The rest answer with a default value until they are ported. Verified live on loaded scripts: %d.",
				static_cast<int>(stats.bound), static_cast<int>(stats.handled), static_cast<int>(stats.quiet), static_cast<int>(stats.live));
			ui::Separator();
			const auto list = Shim::Unported();
			ui::Text("Called this session and not ported yet: %d", static_cast<int>(list.size()));
			if (ui::Button("Write the list to the log folder")) {
				Shim::WriteReport();
			}
			ui::BeginChild("cod_unported", ImGuiMCP::ImVec2(0, 0));
			for (const auto& [name, calls] : list) {
				ui::Text("%6u  %s", calls, name.c_str());
			}
			ui::EndChild();
		}
	}

	void Refresh()
	{
		std::vector<Row> rows;
		const float      today = Registry::DaysPassed();
		for (const auto id : Registry::Captives()) {
			const auto* person = Registry::Find(id);
			auto*       actor = RE::TESForm::LookupByID<RE::Actor>(id);
			Row         row;
			row.id = id;
			row.name = actor ? actor->GetDisplayFullName() : "?";
			row.behaviour = person ? Registry::Name(person->behaviour) : "?";
			row.days = person ? today - person->capturedDay : 0.0f;
			row.loaded = actor && actor->Is3DLoaded();
			rows.push_back(std::move(row));
		}
		std::ranges::sort(rows, {}, &Row::name);
		std::scoped_lock lock(g_lock);
		g_rows = std::move(rows);
	}

	void InstallMenu()
	{
		Menu::AddPage("Captives", RenderCaptives);
		Menu::AddPage("Porting status", RenderPorting);
	}
}
