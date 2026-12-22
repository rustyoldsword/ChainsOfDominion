#include "StruggleSound.h"

#include "Pump.h"

#include <filesystem>
#include <random>

namespace DOMFW::StruggleSound
{
	namespace
	{
		using Clock = std::chrono::steady_clock;
		using Clips = std::vector<std::string>;  // game paths relative to Data

		constexpr const char* kRoot = "Sound\\fx\\DiaryOfMine\\Struggle";

		struct Speaker
		{
			RE::ActorHandle   actor;
			std::string       name;
			std::string       voice;  // the voice type folder used
			bool              gagged{ false };
			bool              female{ false };
			RE::BSSoundHandle handle;
			Clock::time_point next{};
			int               played{ 0 };
			std::string       last;  // the clip played last, never repeated back to back
		};

		struct Line
		{
			std::size_t       speaker;
			std::string       group;
			Clock::time_point at;
		};

		struct Fight
		{
			RE::FormID                            victimId{ 0 };
			Clock::time_point                     start{};
			std::vector<std::shared_ptr<Speaker>> speakers;  // [0] the victim, [1] the player
			bool                                  ending{ false };
			std::vector<Line>                     endLines;  // the closing exchange, in order
		};

		Settings                                                    g_settings;
		std::unordered_map<std::string, std::unordered_map<std::string, Clips>> g_clips;  // voice -> group -> clips
		Clips                                                       g_gagFemale;
		Clips                                                       g_gagMale;
		std::vector<Fight>                                          g_fights;  // main thread only
		bool                                                        g_running{ false };
		std::mt19937                                                g_rng{ std::random_device{}() };

		float Rand(float a_lo, float a_hi) { return std::uniform_real_distribution<float>(a_lo, a_hi)(g_rng); }

		std::string Lower(std::string a_s)
		{
			std::ranges::transform(a_s, a_s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return a_s;
		}

		// every audio file directly in Data\<a_dir>, as Data-relative game paths
		Clips Scan(const std::string& a_dir)
		{
			Clips           out;
			std::error_code ec;
			for (const auto& e : std::filesystem::directory_iterator(std::filesystem::path("Data") / a_dir, ec)) {
				const auto ext = Lower(e.path().extension().string());
				if (e.is_regular_file(ec) && (ext == ".xwm" || ext == ".wav")) {
					out.push_back(a_dir + "\\" + e.path().filename().string());
				}
			}
			std::ranges::sort(out);
			return out;
		}

		bool Gagged(RE::Actor* a_actor)
		{
			bool found = false;
			for (const auto& [item, data] : a_actor->GetInventory([](RE::TESBoundObject& a_obj) { return a_obj.IsArmor(); })) {
				if (!data.second || !data.second->IsWorn()) {
					continue;
				}
				auto* kw = item->As<RE::BGSKeywordForm>();
				if (!kw) {
					continue;
				}
				for (std::uint32_t i = 0; i < kw->numKeywords && !found; ++i) {
					const char* id = kw->keywords[i] ? kw->keywords[i]->GetFormEditorID() : nullptr;
					found = id && Lower(id).find("gag") != std::string::npos;
				}
				if (found) {
					break;
				}
			}
			return found;
		}

		std::shared_ptr<Speaker> Make(RE::Actor* a_actor, bool a_victim)
		{
			auto s = std::make_shared<Speaker>();
			s->actor = a_actor->GetHandle();
			s->name = std::format("{} {:08X}", a_actor->GetName(), a_actor->GetFormID());
			auto* base = a_actor->GetActorBase();
			s->female = base && base->GetSex() == RE::SEX::kFemale;
			RE::BGSVoiceType* vt = base ? base->GetVoiceType() : nullptr;
			if (!vt && base && base->race) {
				vt = base->race->defaultVoiceTypes[s->female ? 1 : 0];
			}
			const std::string own = vt ? Lower(vt->GetFormEditorID()) : std::string{};
			s->voice = g_clips.contains(own) ? own : (s->female ? "femaleeventoned" : "maleeventoned");
			s->gagged = a_victim && Gagged(a_actor);
			logger::info("struggle sound: {} speaks with voice '{}'{}{}", s->name, s->voice,
				own == s->voice ? "" : std::format(" (own voice type '{}' has no struggle lines)", own.empty() ? "none" : own),
				s->gagged ? ", gagged - muffled" : "");
			return s;
		}

		const Clips* ClipsFor(const Speaker& a_s, const std::string& a_group)
		{
			if (a_s.gagged) {
				const auto& gag = a_s.female ? g_gagFemale : g_gagMale;
				return gag.empty() ? nullptr : &gag;
			}
			const auto v = g_clips.find(a_s.voice);
			if (v == g_clips.end()) {
				return nullptr;
			}
			const auto g = v->second.find(a_group);
			return g == v->second.end() || g->second.empty() ? nullptr : &g->second;
		}

		// main thread
		bool Play(Speaker& a_s, const std::string& a_group, float a_volume)
		{
			const Clips* clips = ClipsFor(a_s, a_group);
			auto         ptr = a_s.actor.get();
			auto*        actor = ptr.get();
			auto*        root = actor ? actor->Get3D() : nullptr;
			auto*        audio = RE::BSAudioManager::GetSingleton();
			if (!clips || !root || !audio) {
				return false;
			}
			std::string pick = (*clips)[std::uniform_int_distribution<std::size_t>(0, clips->size() - 1)(g_rng)];
			if (pick == a_s.last && clips->size() > 1) {
				pick = (*clips)[(std::ranges::find(*clips, pick) - clips->begin() + 1) % clips->size()];
			}
			a_s.handle.Stop();
			for (const std::string& path : { pick, "Data\\" + pick }) {
				RE::BSResource::ID id;
				id.GenerateFromPath(path.c_str());
				audio->GetSoundHandleByFile(a_s.handle, id, 0x1A, 1);
				if (!a_s.handle.IsValid()) {
					continue;
				}
				// 0.20.9 (owner 26.11): every line plays from the listener - placed on each speaker's head, the volume
				// followed the third-person camera's distance to that head, so the player's own lines sounded far away
				// and the two voices came from different distances. Both are inside the struggle, at arm's length.
				auto* camera = RE::PlayerCamera::GetSingleton();
				auto* ear = camera && camera->cameraRoot ? camera->cameraRoot.get() : nullptr;
				if (ear) {
					a_s.handle.SetObjectToFollow(ear);
					a_s.handle.SetPosition(ear->world.translate);
				} else {
					auto* head = root->GetObjectByName("NPC Head [Head]");
					a_s.handle.SetObjectToFollow(head ? head : root);
					a_s.handle.SetPosition(actor->GetPosition());
				}
				a_s.handle.SetVolume(a_volume);
				if (a_s.handle.Play()) {
					a_s.last = pick;
					++a_s.played;
					return true;
				}
			}
			logger::warn("struggle sound: could not play '{}'", pick);
			return false;
		}

		bool Busy(const Speaker& a_s) { return a_s.handle.IsValid() && a_s.handle.IsPlaying(); }

		void Step()
		{
			const auto now = Clock::now();
			for (auto it = g_fights.begin(); it != g_fights.end();) {
				auto& f = *it;
				if (f.ending) {
					// the closing exchange: each line once the previous speaker is quiet and its time has come
					while (!f.endLines.empty()) {
						auto& line = f.endLines.front();
						auto& s = *f.speakers[line.speaker];
						const bool otherBusy = std::ranges::any_of(f.speakers, [&](const auto& o) { return o.get() != &s && Busy(*o); });
						if (now < line.at || Busy(s) || otherBusy) {
							break;
						}
						Play(s, line.group, line.speaker == 0 ? 1.0f : 0.9f);
						f.endLines.erase(f.endLines.begin());
					}
					const bool quiet = std::ranges::none_of(f.speakers, [](const auto& o) { return Busy(*o); });
					if ((f.endLines.empty() && quiet) || now - f.start > std::chrono::seconds(120)) {
						it = g_fights.erase(it);
					} else {
						++it;
					}
					continue;
				}
				if (now - f.start > std::chrono::seconds(90)) {  // the QTE never reported its end
					it = g_fights.erase(it);
					continue;
				}
				const float t = std::clamp(std::chrono::duration<float>(now - f.start).count() / std::max(0.5f, g_settings.ramp), 0.0f, 1.0f);
				auto& victim = *f.speakers[0];
				if (!Busy(victim) && now >= victim.next && !(f.speakers.size() > 1 && Busy(*f.speakers[1]))) {
					// words most of the time, a strained grunt now and then, more grunts as she tires
					const bool effort = !victim.gagged && Rand(0.0f, 1.0f) < 0.15f + 0.2f * t;
					Play(victim, effort ? "effort" : "struggle", 1.0f);
					victim.next = now + std::chrono::milliseconds(static_cast<int>(g_settings.victimGap * (1.0f - 0.35f * t) * Rand(0.6f, 1.6f) * 1000.0f));
				}
				if (f.speakers.size() > 1) {
					auto& player = *f.speakers[1];
					// the abductor answers in the victim's pauses only
					if (!Busy(player) && !Busy(victim) && now >= player.next && now + std::chrono::milliseconds(150) < victim.next) {
						if (Play(player, "hold", 0.9f)) {
							victim.next = std::max(victim.next, now + std::chrono::milliseconds(1800));
						}
						player.next = now + std::chrono::milliseconds(static_cast<int>(g_settings.playerGap * Rand(0.8f, 1.6f) * 1000.0f));
					}
				}
				++it;
			}
		}

		// main thread, every 50 ms while a struggle or its closing exchange runs
		bool Pump()
		{
			Step();
			if (g_fights.empty()) {
				g_running = false;
				return false;
			}
			return true;
		}
	}

	void Configure(const Settings& a_settings) { g_settings = a_settings; }

	void Load()
	{
		g_clips.clear();
		std::error_code ec;
		std::size_t     total = 0;
		for (const auto& d : std::filesystem::directory_iterator(std::filesystem::path("Data") / kRoot, ec)) {
			if (!d.is_directory(ec)) {
				continue;
			}
			const std::string voice = Lower(d.path().filename().string());
			for (const auto& clip : Scan(std::string(kRoot) + "\\" + d.path().filename().string())) {
				const auto file = Lower(std::filesystem::path(clip).stem().string());
				const auto group = file.substr(0, file.rfind('_'));
				g_clips[voice][group].push_back(clip);
				++total;
			}
		}
		// Devious Devices: plain muffled lines (5.2) for women, the mild/medium gag voices for men
		g_gagFemale = Scan("Sound\\fx\\DeviousDevices");
		std::erase_if(g_gagFemale, [](const std::string& p) { return Lower(p).find("\\gagged_") == std::string::npos; });
		g_gagMale = Scan("Sound\\fx\\DeviousDevices\\GagVoices\\male\\mild");
		for (auto& c : Scan("Sound\\fx\\DeviousDevices\\GagVoices\\male\\medium")) {
			g_gagMale.push_back(std::move(c));
		}
		logger::info("struggle sound: {} clip(s) in {} voice(s); gagged sounds {} female, {} male", total, g_clips.size(), g_gagFemale.size(), g_gagMale.size());
	}

	void Start(RE::Actor* a_victim)
	{
		if (!g_settings.enabled || !a_victim || g_clips.empty()) {
			return;
		}
		auto* player = RE::PlayerCharacter::GetSingleton();
		Fight f;
		f.victimId = a_victim->GetFormID();
		f.start = Clock::now();
		f.speakers.push_back(Make(a_victim, true));
		if (g_settings.player && player) {
			f.speakers.push_back(Make(player, false));
		}
		f.speakers[0]->next = f.start + std::chrono::milliseconds(300);
		if (f.speakers.size() > 1) {
			f.speakers[1]->next = f.start + std::chrono::milliseconds(2500);
		}
		SKSE::GetTaskInterface()->AddTask([f = std::move(f)]() mutable {
			std::erase_if(g_fights, [&](const Fight& a_f) { return a_f.victimId == f.victimId; });
			g_fights.push_back(std::move(f));
			if (!g_running) {
				g_running = true;
				RunEvery(std::chrono::milliseconds(50), Pump, true);  // only Pump clears g_running; the fights are cleared on load (Reset)
			}
		});
	}

	void Finish(RE::Actor* a_victim, bool a_escaped)
	{
		if (!a_victim) {
			return;
		}
		const auto id = a_victim->GetFormID();
		SKSE::GetTaskInterface()->AddTask([id, a_escaped]() {
			for (auto& f : g_fights) {
				if (f.victimId != id || f.ending) {
					continue;
				}
				for (auto& s : f.speakers) {
					s->handle.FadeOutAndRelease(150);
				}
				const auto now = Clock::now();
				f.ending = true;
				f.start = now;
				f.endLines.push_back({ 0, a_escaped ? "escaped" : "captured", now + std::chrono::milliseconds(200) });
				if (f.speakers.size() > 1) {
					f.endLines.push_back({ 1, a_escaped ? "lost" : "won", now + std::chrono::milliseconds(600) });
				}
				logger::info("struggle sound: {} - {} line(s) in the struggle, ends {}", f.speakers[0]->name, f.speakers[0]->played,
					a_escaped ? "breaking free" : "overpowered");
				break;
			}
		});
	}

	void Reset()
	{
		SKSE::GetTaskInterface()->AddTask([]() { g_fights.clear(); });
	}
}
