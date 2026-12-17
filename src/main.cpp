#include "ActorAlias.h"
#include "Animations.h"
#include "Animator.h"
#include "Bathing.h"
#include "Capture.h"
#include "Api.h"
#include "Bridges.h"
#include "Captivity.h"
#include "Clothes.h"
#include "CoreFamily.h"
#include "CoreKeys.h"
#include "CoreLib.h"
#include "CorePlayer.h"
#include "DataFixes.h"
#include "QuestLines.h"
#include "Devices.h"
#include "Diary.h"
#include "Forms.h"
#include "Input.h"
#include "Interactions.h"
#include "Knockout.h"
#include "legacy/Forms.h"
#include "Mind.h"
#include "Pah.h"
#include "PanelModule.h"
#include "Personality.h"
#include "PreyModule.h"
#include "Registry.h"
#include "Rest.h"
#include "Settings.h"
#include "Sex.h"
#include "Shim.h"
#include "Status.h"
#include "WaitArea.h"
#include "Struggle.h"
#include "Util.h"
#include "legacy/BaboBridge.h"
#include "legacy/SceneGuard.h"
#include "legacy/SlhhBridge.h"
#include "legacy/StruggleSound.h"

namespace
{
	std::atomic_bool g_ready{ false };  // the content master and the tables are loaded

	void InitializeLogging()
	{
		auto path = logger::log_directory();
		if (!path) {
			SKSE::stl::report_and_fail("Unable to lookup SKSE logs directory.");
		}
		*path /= "ChainsOfDominion.log";

		auto log = std::make_shared<spdlog::logger>("Global", std::make_shared<spdlog::sinks::basic_file_sink_mt>(path->string(), true));
		log->set_level(spdlog::level::info);
		log->flush_on(spdlog::level::info);

		spdlog::set_default_logger(std::move(log));
		spdlog::set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] %v");
	}

	class DeathSink final : public RE::BSTEventSink<RE::TESDeathEvent>
	{
	public:
		RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent* a_event, RE::BSTEventSource<RE::TESDeathEvent>*) override
		{
			if (a_event && a_event->dead && a_event->actorDying) {
				const auto id = a_event->actorDying->GetFormID();
				SKSE::GetTaskInterface()->AddTask([id] {
					if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(id)) {
						CoD::Captivity::OnDeath(actor);
					}
				});
			}
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	// one background clock queues a main-thread tick every 100 ms (a task must never re-queue itself: the task queue
	// drains until empty, so a self-requeueing task never lets the frame end)
	void StartTicker()
	{
		static std::atomic_bool queued{ false };
		std::thread([] {
			for (;;) {
				std::this_thread::sleep_for(100ms);
				if (!queued.exchange(true)) {
					SKSE::GetTaskInterface()->AddTask([] {
						queued = false;
						static auto last = std::chrono::steady_clock::now();
						const auto  now = std::chrono::steady_clock::now();
						const float seconds = std::chrono::duration<float>(now - last).count();
						last = now;
						if (!WorldSession::ready.load() || !g_ready) {
							return;
						}
						CoD::Captivity::Tick();
						CoD::Clothes::Tick();
						CoD::Mind::Tick();
						CoD::CoreLib::Tick();
						CoD::Diary::Tick();
						CoD::Animator::Tick();
						CoD::ActorAlias::Tick();
						CoD::PreyModule::Tick();
						CoD::Bridges::Tick();
						CoD::Sex::Tick();
						Slhh::Tick(seconds);
						SceneGuard::Tick(seconds);
						CoD::PanelModule::Tick();
						CoD::Rest::Tick();
						static float status = 0.0f;
						if ((status += seconds) >= 1.0f) {
							status = 0.0f;
							CoD::Status::Refresh();
						}
					});
				}
			}
		}).detach();
	}

	void OnGame(bool a_loaded)
	{
		if (!g_ready) {
			return;
		}
		CoD::Settings::ApplyGlobals();
		CoD::Capture::OnGame();
		CoD::QuestLines::OnGame();
		CoD::Captivity::OnGame();
		CoD::Devices::OnGame();
		CoD::Pah::OnGame();
		CoD::Clothes::OnGame();
		CoD::Mind::OnGame();
		CoD::Diary::OnGame();
		CoD::Animator::OnGame();
		CoD::Animations::OnGame();
		CoD::Interactions::OnGame();
		CoD::Sex::OnGame();
		CoD::Bathing::OnGame();
		CoD::ActorAlias::OnGame();
		CoD::Bridges::OnGame();
		CoD::Struggle::OnGame();
		CoD::PreyModule::OnGame();
		CoD::CoreLib::OnGame();
		CoD::CoreFamily::OnGame();
		CoD::CoreKeys::OnGame();
		CoD::CorePlayer::OnGame();
		SceneGuard::Reset();
		Slhh::Reset();
		Babo::Recover(true);
		CoD::PanelModule::OnGame();
		CoD::Rest::OnGame();
		CoD::Shim::Verify(a_loaded ? "game loaded" : "new game", false);
		if (a_loaded) {
			CoD::Registry::OnPostLoad();
			CoD::Captivity::OnPostLoad();
			CoD::Clothes::OnPostLoad();
			CoD::Mind::OnPostLoad();
			CoD::Diary::OnPostLoad();
		}
		WorldSession::Start();
	}

	void OnMessage(SKSE::MessagingInterface::Message* a_message)
	{
		switch (a_message->type) {
		case SKSE::MessagingInterface::kDataLoaded:
			if (!CoD::Forms::Load()) {
				break;
			}
			CoD::Settings::Load();
			CoD::Settings::ApplyGlobals();
			CoD::Registry::LoadTables();
			CoD::Personality::Install();
			CoD::Mind::Install();
			CoD::Diary::Install();
			CoD::Animator::Install();
			CoD::Interactions::Install();
			CoD::CoreLib::Install();  // after Interactions: it reads its type tables
			CoD::Sex::Install();
			CoD::Bathing::Install();
			CoD::ActorAlias::Install();
			CoD::CoreFamily::Install();
			DOMFW::Forms::Load();
			CoD::Knockout::Probe();
			CoD::Struggle::Probe();
			CoD::DataFixes::Install();
			CoD::QuestLines::Install();
			CoD::Captivity::Install();
			CoD::Devices::Install();
			CoD::Pah::Install();
			CoD::WaitArea::Install();
			CoD::Clothes::Install();
			CoD::Bridges::Install();
			CoD::Capture::Install();
			CoD::PreyModule::Install();
			SceneGuard::Configure({ true, 180.0f, SceneGuard::kDiaryOfMine });
			Babo::Configure({ true, true });
			Babo::Recover();
			Slhh::Configure({ true, true, 600.0f });
			DOMFW::StruggleSound::Configure({});
			DOMFW::StruggleSound::Load();
			CoD::Input::Install();
			CoD::Status::InstallMenu();  // Captives first in the menu, then the settings pages
			CoD::Settings::InstallMenu();
			CoD::PanelModule::Install();
			CoD::Rest::Install();
			if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
				static DeathSink deaths;
				events->AddEventSink<RE::TESDeathEvent>(&deaths);
			}
			{
				// what is around: the first thing to read when something does not happen in game
				auto*       data = RE::TESDataHandler::GetSingleton();
				const auto  has = [&](std::string_view a_plugin) { return data && data->LookupModByName(a_plugin) != nullptr; };
				std::error_code ec;
				const auto  file = [&](const char* a_path) { return std::filesystem::exists(a_path, ec); };
				logger::info("environment: PapyrusUtil {}, SKSE Menu Framework {}, Struggling QTE {}, ZaZ {}, Devious Devices {}, SexLab {}, OStim {}, Acheron {}, "
							 "True Directional Movement {}, BaboDialogue interlock {}",
					file("Data/SKSE/Plugins/PapyrusUtil.dll"), file("Data/SKSE/Plugins/SKSEMenuFramework.dll"), has("AcheronExtensionLibrary.esp"),
					has("ZaZAnimationPack.esm"), has("Devious Devices - Integration.esm"), has("SexLab.esm"), has("OStim.esp"), has("Acheron.esm"),
					file("Data/SKSE/Plugins/TrueDirectionalMovement.dll"), has("BaboDialogue - Patches.esp"));
				if (!file("Data/SKSE/Plugins/PapyrusUtil.dll")) {
					logger::warn("environment: PapyrusUtil is required (package overrides for tied and following NPCs) and was not found");
				}
			}
			CoD::Shim::Verify("data loaded", true);
			g_ready = true;
			StartTicker();
			{
				const auto stats = CoD::Shim::GetStats();
				logger::info("ready: {} script natives bound, {} with native code", stats.bound, stats.handled);
			}
			break;
		case SKSE::MessagingInterface::kPreLoadGame:
			WorldSession::Stop();
			break;
		case SKSE::MessagingInterface::kNewGame:
			WorldSession::Stop();
			OnGame(false);
			break;
		case SKSE::MessagingInterface::kPostLoadGame:
			OnGame(true);
			break;
		case SKSE::MessagingInterface::kSaveGame:
			CoD::Shim::WriteReport();
			break;
		default:
			break;
		}
	}
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
	InitializeLogging();

	const auto* plugin = SKSE::PluginDeclaration::GetSingleton();
	logger::info("{} {} is loading", plugin->GetName(), plugin->GetVersion().string());

	SKSE::Init(a_skse, false);
	SKSE::AllocTrampoline(64);  // Animator: the movement hook that keeps the actors of a paired scene where they were put

	if (!SKSE::GetMessagingInterface()->RegisterListener(OnMessage)) {
		SKSE::stl::report_and_fail("Unable to register the SKSE message listener.");
	}

	// the shim table first: modules attach their native code to its functions by name
	CoD::Shim::LoadTable();
	CoD::Struggle::Define();
	CoD::Capture::Define();
	CoD::Captivity::Define();
	CoD::Clothes::Define();
	CoD::PreyModule::Define();
	CoD::PanelModule::Define();
	CoD::DataFixes::Define();
	CoD::Bridges::Define();
	CoD::Personality::Define();
	CoD::Mind::Define();
	CoD::Diary::Define();
	CoD::Interactions::Define();
	CoD::ActorAlias::Define();  // the DoM states Captivity does not own, escapes, comments (after Interactions)
	// the libraries last: Devices takes over Captivity's gag / blindfold natives (DOM_Interactor.DoEquipGag /
	// DoRemoveGag, DOM_Keys.DOMDoEquipBlindfold / DOMDoRemoveBlindfold) with the chosen item and the stranger branch
	CoD::Devices::Define();
	CoD::Util::Define();
	CoD::Pah::Define();
	CoD::Api::Define();
	CoD::Sex::Define();
	CoD::Bathing::Define();
	// DOM_Core / DOM_Keys / DOM_SlaveManager / DOM_PlayerAlias: what the modules above do not own (after them)
	CoD::CoreLib::Define();
	CoD::CoreFamily::Define();
	CoD::CoreKeys::Define();  // also binds the DOM_Keys hot keys (before Input::Install at kDataLoaded)
	CoD::CorePlayer::Define();
	CoD::Rest::Define();  // the leftovers port, last: it routes DOM_Actor natives the blocks above left
	if (!SKSE::GetPapyrusInterface()->Register(CoD::Shim::Register)) {
		SKSE::stl::report_and_fail("Unable to register Papyrus functions.");
	}

	auto* serde = SKSE::GetSerializationInterface();
	serde->SetUniqueID('CODM');
	serde->SetSaveCallback([](SKSE::SerializationInterface* a_serde) {
		CoD::Registry::Save(a_serde);
		CoD::Bridges::Save(a_serde);
		CoD::Personality::Save(a_serde);
		CoD::Mind::Save(a_serde);
		CoD::Diary::Save(a_serde);
		CoD::ActorAlias::Save(a_serde);
		CoD::CoreFamily::Save(a_serde);
		CoD::Rest::Save(a_serde);
		Babo::Save(a_serde);
	});
	serde->SetRevertCallback([](SKSE::SerializationInterface*) {
		WorldSession::Stop();
		CoD::Registry::Revert();
		Babo::Revert();
		CoD::Bridges::Revert();
		CoD::Personality::Revert();
		CoD::Mind::Revert();
		CoD::Diary::Revert();
		CoD::ActorAlias::Revert();
		CoD::CoreFamily::Revert();
		CoD::Rest::Revert();
	});
	serde->SetLoadCallback([](SKSE::SerializationInterface* a_serde) {
		std::uint32_t type, version, length;
		while (a_serde->GetNextRecordInfo(type, version, length)) {
			if (type == 'PERS') {
				CoD::Registry::Load(a_serde, version, length);
			} else if (CoD::Bridges::Load(a_serde, type, version, length)) {
			} else if (type == 'PGEN') {
				CoD::Personality::Load(a_serde, version, length);
			} else if (type == 'MIND') {
				CoD::Mind::Load(a_serde, version, length);
			} else if (type == 'DIAR') {
				CoD::Diary::Load(a_serde, version, length);
			} else if (type == 'ACTR') {
				CoD::ActorAlias::Load(a_serde, version, length);
			} else if (type == 'CFAM') {
				CoD::CoreFamily::Load(a_serde, version, length);
			} else if (type == 'REST') {
				CoD::Rest::Load(a_serde, version, length);
			} else if (type == 'RHSH') {
				CoD::Rest::LoadHome(a_serde, version, length);
			} else if (type == 'BQUI') {
				Babo::Load(a_serde, version, length);
			}
		}
	});
	logger::info("{} loaded", plugin->GetName());
	return true;
}
