#include "Prey.h"

#include "Forms.h"

#include "../Capture.h"
#include "../Forms.h"
#include "../Input.h"
#include "../Knockout.h"
#include "../Registry.h"
#include "../Settings.h"

#include <SKSEMenuFramework.h>

namespace DOMFW::Prey
{
	namespace
	{
		namespace im = ImGuiMCP;
		namespace dl = ImGuiMCP::ImDrawListManager;
		using ImGuiMCP::ImU32;
		using ImGuiMCP::ImVec2;
		using Clock = std::chrono::steady_clock;
		using How = CoD::Capture::How;

		enum class Band : std::uint8_t { kNone, kUnconscious, kDefeated, kAsleep, kUnseen, kLover, kAlarmOff, kCombat, kHigh, kMid, kLow, kWitness, kOpening, kBlocked };
		enum class Eye : std::uint8_t { kOut, kBlind, kWatching, kHostile };

		// how an attempt ended, as CoD::Capture tells its outcome listener
		enum Outcome : std::size_t { kCaptured = 0, kSpotted, kWitnessed, kBrokeFree, kFailed, kDead, kOutcomeCount };
		constexpr std::array<const char*, kOutcomeCount> kOutcomeKey{ "Seize", "Spotted", "Witness", "BrokeFree", "Failed", "Dead" };

		// ---- the inner voice (the old [PreyVoice] defaults; the settings system has no text editing yet) ----------
		// {name} = the target, {witness} = who would see it
		constexpr std::array<const char*, kOutcomeCount> kOutcomeLine{ "Got you, {name}.", "{name} sees through me!", "{witness} saw everything!",
			"{name} broke free!", "It went wrong. {name} slipped away.", "Too late for {name}." };

		const char* BandLine(Band a_band)
		{
			switch (a_band) {
			case Band::kUnconscious:
				return "Out cold. Nothing stands between us now.";
			case Band::kDefeated:
				return "{name} is spent. Now.";
			case Band::kAsleep:
				return "{name} sleeps. Quietly now...";
			case Band::kUnseen:
				return "{name} hasn't seen me.";
			case Band::kLover:
				return "{name} trusts me completely.";
			case Band::kAlarmOff:
				return "{name} won't see it coming.";
			case Band::kCombat:
				return "Not in the middle of a fight.";
			case Band::kHigh:
				return "{name} won't hold out long.";
			case Band::kMid:
				return "Risky. {name} is watching me.";
			case Band::kLow:
				return "{name} is too wary. Not yet.";
			case Band::kWitness:
				return "{witness} would see it. Not here.";
			case Band::kOpening:
				return "Capture!";
			default:
				return "";  // kBlocked speaks CoD::Capture's own reason
			}
		}

		// ---- settings (main thread: read from CoD::Settings on every tick) -----------------------------------------
		struct Settings
		{
			bool  enabled{ true };
			bool  always{ false };       // false: only while sneaking, or when the target is certain prey
			float maxDistance{ 600.0f };
			float scale{ 1.0f };
			float voiceSeconds{ 4.0f };
			float posX{ 0.5f };          // centre of the mark, fraction of the screen width
			float posY{ 0.115f };        // fraction of the screen height (0.115 = under the compass); below 0 = under the crosshair
		};
		Settings g_settings;
		bool     g_hud{ false };  // the HUD element is installed

		void ReadSettings()
		{
			const auto num = [](const char* a_key) { return static_cast<float>(CoD::Settings::Num(a_key)); };
			g_settings.enabled = CoD::Settings::Bool("PreyEnabled");
			g_settings.always = CoD::Settings::Bool("PreyAlways");
			g_settings.maxDistance = std::clamp(num("PreyMaxDistance"), 100.0f, 3000.0f);
			g_settings.scale = std::clamp(num("PreyScale"), 0.5f, 3.0f);
			g_settings.voiceSeconds = std::clamp(num("PreyVoiceSeconds"), 0.0f, 30.0f);
			g_settings.posX = std::clamp(num("PreyPosX"), 0.0f, 1.0f);
			g_settings.posY = std::clamp(num("PreyPosY"), -1.0f, 1.0f);
		}

		// forms the old code looked up itself (the rest comes from DOMFW::Forms)
		RE::TESFaction* g_follower{ nullptr };  // PlayerFollowerFaction
		RE::TESFaction* g_excluded{ nullptr };  // DOMActorExcludedFaction
		RE::TESFaction* g_transfer{ nullptr };  // DOMActorInTransfer
		RE::BGSKeyword* g_npc{ nullptr };       // ActorTypeNPC

		// ---- the picture (render thread reads it) ------------------------------------------------------------------
		struct View
		{
			bool        visible{ false };
			Eye         eye{ Eye::kWatching };
			float       chance{ -1.0f };  // -1 unknown
			bool        certain{ false };
			std::string voice;
			float       voiceAlpha{ 0.0f };
			bool        voiceBad{ false };
			float       flash{ 0.0f };    // 1 -> 0 after an outcome
			bool        flashGood{ false };
			float       scale{ 1.0f };    // the settings the drawing needs, as they were at the tick
			float       posX{ 0.5f };
			float       posY{ 0.115f };
		};
		std::mutex g_viewLock;
		View       g_view;

		Band        g_lastBand{ Band::kNone };
		RE::FormID  g_lastTarget{ 0 };
		std::string g_lastReason;

		// the inner voice and the flash (main thread writes, Tick publishes)
		std::mutex        g_voiceLock;
		Clock::time_point g_voiceAt;
		std::string       g_voice;
		bool              g_voiceBad{ false };
		Clock::time_point g_flashAt;
		bool              g_flashGood{ false };

		// the last outcome: the mark's own lines stay quiet for a moment after it
		Clock::time_point g_outcomeAt;

		// what the mark showed last, for the log line of an outcome
		struct Shown
		{
			RE::FormID        target{ 0 };
			Band              band{ Band::kNone };
			float             chance{ 0.0f };
			bool              certain{ false };
			Clock::time_point at;
		} g_shown;

		// witnesses, refreshed for the target under the crosshair at most twice a second
		RE::FormID        g_witnessFor{ 0 };
		Clock::time_point g_witnessAt;
		std::string       g_witnessName;

		// the witness the capture's own check found last (the outcome line names it)
		RE::FormID  g_checkFor{ 0 };
		std::string g_checkName;

		std::string NameOf(RE::Actor* a_actor)
		{
			const char* n = a_actor ? a_actor->GetDisplayFullName() : nullptr;
			return n ? n : "";
		}

		std::string Fill(std::string a_line, RE::Actor* a_actor, const std::string& a_witness = {})
		{
			const std::string name = NameOf(a_actor);
			for (std::size_t pos; (pos = a_line.find("{name}")) != std::string::npos;) {
				a_line.replace(pos, 6, name);
			}
			for (std::size_t pos; (pos = a_line.find("{witness}")) != std::string::npos;) {
				a_line.replace(pos, 9, a_witness.empty() ? std::string("Someone") : a_witness);
			}
			return a_line;
		}

		void Say(const std::string& a_line, bool a_bad)
		{
			if (a_line.empty()) {
				return;
			}
			std::scoped_lock lock(g_voiceLock);
			g_voice = a_line;
			g_voiceBad = a_bad;
			g_voiceAt = Clock::now();
		}

		void Flash(bool a_good)
		{
			std::scoped_lock lock(g_voiceLock);
			g_flashAt = Clock::now();
			g_flashGood = a_good;
		}

		// Papyrus a_a.GetRelationshipRank(a_b): 4 lover .. 0 acquaintance .. -4 archnemesis
		int RelationshipRank(RE::Actor* a_a, RE::Actor* a_b)
		{
			auto* a = a_a ? a_a->GetActorBase() : nullptr;
			auto* b = a_b ? a_b->GetActorBase() : nullptr;
			auto* rel = a && b ? RE::BGSRelationship::GetRelationship(a, b) : nullptr;
			return rel ? 4 - static_cast<int>(rel->level.get()) : 0;
		}

		// ---- witnesses ---------------------------------------------------------------------------------------------
		// DoM's isRescuedByWitness walked every NPC of the player's cell in Papyrus (each call a frame). Here, in one
		// frame: the NPCs that share the victim's crime faction or have a relationship record with it, are not dead / a
		// ghost / out cold / asleep / paralysed, are not excluded, in transfer, a captive, a DoM actor, a follower or
		// the player's lover (unless family of the victim), and see the player. A tied-up member ends the search with
		// nobody, as DoM gives up there.
		std::vector<RE::Actor*> Witnesses(RE::Actor* a_victim)
		{
			std::vector<RE::Actor*> out;
			auto*                   player = RE::PlayerCharacter::GetSingleton();
			auto*                   cell = player ? player->GetParentCell() : nullptr;
			auto*                   crime = a_victim ? a_victim->GetCrimeFaction() : nullptr;
			if (!cell || !crime) {
				return out;
			}
			std::vector<RE::NiPointer<RE::TESObjectREFR>> refs;
			cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
				if (a_ref && a_ref->GetBaseObject() && a_ref->GetBaseObject()->GetFormType() == RE::FormType::NPC) {
					refs.emplace_back(a_ref);
				}
				return RE::BSContainer::ForEachResult::kContinue;
			});
			auto*       victimBase = a_victim->GetActorBase();
			auto*       playerBase = player->GetActorBase();
			const auto& forms = Forms::Get();
			for (auto& ref : refs) {
				auto* a = ref ? ref->As<RE::Actor>() : nullptr;
				if (!a || a == player || a == a_victim) {
					continue;
				}
				auto* base = a->GetActorBase();
				auto* family = base && victimBase ? RE::BGSRelationship::GetRelationship(base, victimBase) : nullptr;
				if (a->GetCrimeFaction() != crime && !family) {
					continue;
				}
				const auto* state = a->AsActorState();
				if (!state || a->IsGhost() || Forms::IsDeadState(a) || state->GetLifeState() == RE::ACTOR_LIFE_STATE::kUnconcious ||
					state->GetSitSleepState() == RE::SIT_SLEEP_STATE::kIsSleeping) {
					continue;
				}
				if (Forms::InFaction(a, forms.tied)) {
					return {};  // DoM gives up the witness search at a tied-up member
				}
				auto* av = a->AsActorValueOwner();
				if ((av && av->GetActorValue(RE::ActorValue::kParalysis) != 0.0f) || Forms::InFaction(a, g_excluded) || Forms::InFaction(a, g_transfer) ||
					CoD::Registry::IsCaptive(a) || Forms::InFaction(a, forms.actor) || Forms::InFaction(a, g_follower)) {
					continue;
				}
				auto* love = base && playerBase ? RE::BGSRelationship::GetRelationship(base, playerBase) : nullptr;
				if (love && love->level == RE::BGSRelationship::RELATIONSHIP_LEVEL::kLover && !family) {
					continue;
				}
				bool unused = false;
				if (a->HasLineOfSight(player, unused)) {
					out.push_back(a);
				}
			}
			return out;
		}

		std::vector<RE::Actor*> WitnessList(RE::Actor* a_victim)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (!a_victim || !player) {
				return {};
			}
			// DoM's exemption: the victim's lover who was broken in has no witnesses
			if (RelationshipRank(a_victim, player) >= 4 && Forms::FactionRank(a_victim, Forms::Get().submission).value_or(0) >= 84) {
				return {};
			}
			return Witnesses(a_victim);
		}

		// the eye's witness by name
		std::string HudWitness(RE::Actor* a_target)
		{
			auto* witness = Witness(a_target);
			return !witness ? std::string{} : (NameOf(witness).empty() ? std::string("Someone") : NameOf(witness));
		}

		// the check CoD::Capture asks before every attempt (main thread)
		RE::Actor* CaptureWitness(RE::Actor* a_victim)
		{
			const auto t0 = Clock::now();
			const auto list = WitnessList(a_victim);
			auto*      witness = list.empty() ? nullptr : list.front();
			g_checkFor = a_victim ? a_victim->GetFormID() : 0;
			g_checkName = NameOf(witness);
			logger::info("prey: witness search for {} - {} witness(es) in {:.1f} ms{}", NameOf(a_victim), list.size(),
				std::chrono::duration<float, std::milli>(Clock::now() - t0).count(), witness ? " - " + NameOf(witness) : std::string{});
			return witness;
		}

		// ---- reading a target --------------------------------------------------------------------------------------
		struct Eval
		{
			Band  band{ Band::kNone };
			Eye   eye{ Eye::kWatching };
			float chance{ 1.0f };
			bool  certain{ false };
			bool  combat{ false };
		};

		RE::Actor* CrosshairPrey()
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* pick = RE::CrosshairPickData::GetSingleton();
			if (!player || !pick) {
				return nullptr;
			}
			auto  ref = pick->GetActiveTarget().get();
			auto* target = ref ? ref->As<RE::Actor>() : nullptr;
			if (!target || !target->AsActorState() || target->IsPlayerRef() || target->IsChild() || Forms::IsDeadState(target) ||
				(g_npc && !target->HasKeyword(g_npc)) || Forms::InFaction(target, Forms::Get().playerSlave) || CoD::Registry::IsCaptive(target) ||
				player->GetPosition().GetDistance(target->GetPosition()) > g_settings.maxDistance) {
				return nullptr;
			}
			return target;
		}

		// CoD::Capture's outlook, put into the old picture
		Eval Evaluate(RE::Actor* a_target, const CoD::Capture::Outlook& a_outlook, const std::string& a_witness)
		{
			Eval        e;
			auto*       player = RE::PlayerCharacter::GetSingleton();
			const auto* state = a_target->AsActorState();
			const auto  life = state->GetLifeState();
			const bool  seen = a_outlook.seesPlayer || (player && a_target->RequestDetectionLevel(player) > 0);
			e.combat = a_target->IsInCombat();
			e.eye = e.combat ? Eye::kHostile : (seen ? Eye::kWatching : Eye::kBlind);
			if (!a_outlook.possible) {  // cannot be taken: the empty ring, the reason is the voice line
				e.band = Band::kBlocked;
				e.chance = 0.0f;
				return e;
			}
			e.chance = std::clamp(a_outlook.chance, 0.0f, 1.0f);
			e.certain = a_outlook.certain;
			const bool alarmOff = !CoD::Settings::Bool("AlarmToggleAbduction");
			switch (a_outlook.how) {
			case How::Unconscious:
				if (CoD::Knockout::IsKnockedOut(a_target) || life == RE::ACTOR_LIFE_STATE::kUnconcious) {
					e.band = Band::kUnconscious;
				} else if (CoD::Knockout::IsDefeated(a_target) || life == RE::ACTOR_LIFE_STATE::kBleedout) {
					e.band = Band::kDefeated;
				} else {
					e.band = Band::kUnconscious;  // paralysed
				}
				e.eye = Eye::kOut;
				break;
			case How::Wounded:  // bleeding out
				e.band = Band::kDefeated;
				e.eye = Eye::kOut;
				break;
			case How::Asleep:
				e.band = Band::kAsleep;
				e.eye = Eye::kOut;
				break;
			case How::Trusting:
				e.band = Band::kLover;
				break;
			case How::FromBehind:
				e.band = alarmOff ? Band::kAlarmOff : Band::kUnseen;
				break;
			case How::ByForce:
			default:
				if (a_outlook.certain && alarmOff) {
					e.band = Band::kAlarmOff;
				} else if (a_outlook.chance >= 1.0f && a_outlook.reason.empty()) {
					e.band = Band::kOpening;  // weak enough to be taken by force: no roll (the struggle, when there is one, decides)
				} else {
					// The target sees the player: Capture's chance already holds both of DoM's steps, the Predator skill
					// roll and isOverwhelmed against the target's personality (CoD::Capture::Peek).
					e.band = e.combat ? Band::kCombat : e.chance >= 0.75f ? Band::kHigh : e.chance >= 0.4f ? Band::kMid : Band::kLow;
				}
				break;
			}
			if (!a_witness.empty()) {  // the witness check comes before every capture, certain prey or not
				e.band = Band::kWitness;
				e.chance = 0.0f;
				e.certain = false;
			}
			return e;
		}

		// ---- how an attempt ended (CoD::Capture's outcome listener, main thread) -----------------------------------
		Outcome OutcomeOf(bool a_done, std::string_view a_what)
		{
			if (a_done) {
				return kCaptured;
			}
			// the reasons CoD::Capture gives (Capture.cpp)
			if (a_what == "sees you coming"sv) {
				return kSpotted;
			}
			if (a_what == "a witness saw it"sv) {
				return kWitnessed;
			}
			if (a_what == "broke free of the struggle"sv) {
				return kBrokeFree;
			}
			if (a_what == "the victim died"sv) {
				return kDead;
			}
			return kFailed;  // "could not be enslaved" and anything newer
		}

		void OnOutcome(RE::Actor* a_target, bool a_done, std::string_view a_what)
		{
			const auto code = OutcomeOf(a_done, a_what);
			const auto id = a_target ? a_target->GetFormID() : 0;
			const auto now = Clock::now();
			if (g_hud && g_settings.enabled) {
				// taken - the chain snaps shut and flies outward in blood; fails - the links scatter, with the reason
				Flash(a_done);
				if (a_target) {
					Say(Fill(kOutcomeLine[code], a_target, code == kWitnessed && g_checkFor == id ? g_checkName : std::string{}), !a_done);
				}
				g_outcomeAt = now;
			}
			// (the mark is not refreshed while an attempt runs, so what it showed can be as old as the struggle)
			if (id != 0 && id == g_shown.target && now - g_shown.at < std::chrono::seconds(120)) {
				if ((g_shown.certain && !a_done) || (g_shown.band == Band::kBlocked && a_done)) {
					logger::warn("prey: the eye showed {} for {} but the attempt ended '{}'", g_shown.certain ? "certain prey" : "no way", NameOf(a_target), a_what);
				}
				logger::info("prey: outcome '{}' ({}) for {} {:08X} - the eye showed band {}, chance {:.0f}%{}", kOutcomeKey[code], a_what, NameOf(a_target), id,
					static_cast<int>(g_shown.band), g_shown.chance * 100.0f, g_shown.certain ? ", certain" : "");
			} else {
				logger::info("prey: outcome '{}' ({}) for {} {:08X}", kOutcomeKey[code], a_what, NameOf(a_target), id);
			}
		}

		// ---- HUD ---------------------------------------------------------------------------------------------------
		constexpr ImU32 kInk = IM_COL32(232, 216, 182, 235);
		constexpr ImU32 kShadow = IM_COL32(0, 0, 0, 170);
		constexpr ImU32 kLinkOff = IM_COL32(120, 110, 95, 120);
		constexpr ImU32 kBlood = IM_COL32(170, 24, 24, 245);
		constexpr ImU32 kVoiceBad = IM_COL32(214, 92, 76, 240);

		ImU32 Fade(ImU32 a_col, float a_alpha)
		{
			const auto a = static_cast<std::uint32_t>(((a_col >> IM_COL32_A_SHIFT) & 0xFF) * std::clamp(a_alpha, 0.0f, 1.0f));
			return (a_col & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
		}

		void __stdcall Render()
		{
			if (!WorldSession::ready.load()) {
				return;  // loading: the ticker that keeps the picture current is not running
			}
			View v;
			{
				std::scoped_lock lock(g_viewLock);
				v = g_view;
			}
			if (!v.visible && v.voiceAlpha <= 0.0f && v.flash <= 0.0f) {
				return;
			}
			auto* io = im::GetIO();
			auto* list = im::GetForegroundDrawList();
			if (!io || !list) {
				return;
			}
			const float s = v.scale * io->DisplaySize.y / 1080.0f;
			// PreyPosX / PreyPosY: where the mark sits (default under the compass); PreyPosY below 0 = under the crosshair
			const ImVec2 c = v.posY < 0.0f ? ImVec2{ io->DisplaySize.x * 0.5f, io->DisplaySize.y * 0.5f + 70.0f * s }
			                               : ImVec2{ io->DisplaySize.x * v.posX, io->DisplaySize.y * v.posY };
			SKSEMenuFramework::PushFont("Cinzel-SemiBold");
			auto* display = im::GetFont();
			im::PopFont();
			SKSEMenuFramework::PushFont("fa-solid-900");
			auto* icons = im::GetFont();
			im::PopFont();

			const float r = 20.0f * s;
			const int   links = 12;
			if (v.flash > 0.0f) {
				// an outcome: taken - the chain snaps shut and flies outward in blood; fails - the links scatter
				const float t = 1.0f - v.flash;
				for (int i = 0; i < links; ++i) {
					const float a0 = -1.5708f + i * 6.2832f / links + 0.09f;
					const float a1 = a0 + 6.2832f / links - 0.18f;
					if (v.flashGood) {
						dl::PathArcTo(list, c, r * (1.0f + 0.6f * t), a0, a1, 6);
						dl::PathStroke(list, Fade(kBlood, v.flash), 0, (3.0f + 3.0f * v.flash) * s);
					} else {
						const float mid = (a0 + a1) * 0.5f;
						const ImVec2 off{ std::cos(mid) * 14.0f * s * t, std::sin(mid) * 14.0f * s * t };
						dl::PathArcTo(list, { c.x + off.x, c.y + off.y + 10.0f * s * t * t }, r, a0 + 0.1f * t, a1 - 0.1f * t, 4);
						dl::PathStroke(list, Fade(kLinkOff, v.flash * 1.6f), 0, 3.0f * s);
					}
				}
			} else if (v.visible) {
				// the ring: 12 chain links, lit up to the chance; certain prey glows blood red and pulses
				const float pulse = v.certain ? 0.75f + 0.25f * std::sin(static_cast<float>(ImGuiMCP::GetTime()) * 5.0f) : 1.0f;
				const int   lit = v.chance < 0.0f ? 0 : static_cast<int>(std::round(v.chance * links));
				for (int i = 0; i < links; ++i) {
					const float a0 = -1.5708f + i * 6.2832f / links + 0.09f;
					const float a1 = a0 + 6.2832f / links - 0.18f;
					const ImU32 col = i < lit ? (v.certain || v.chance >= 0.75f ? Fade(kBlood, pulse) : kInk) : kLinkOff;
					dl::PathArcTo(list, c, r, a0, a1, 6);
					dl::PathStroke(list, col, 0, 3.0f * s);
				}
			}
			if ((v.visible || v.flash > 0.0f) && icons && icons != display) {
				// the eye; red when the target fights or the attempt has just failed
				const std::uint32_t glyph = v.eye == Eye::kOut ? 0xf186 : v.eye == Eye::kBlind ? 0xf070 : 0xf06e;  // moon, eye-slash, eye
				const ImU32         col = v.eye == Eye::kHostile || (v.flash > 0.0f && !v.flashGood) ? kBlood : kInk;
				const auto          text = FontAwesome::UnicodeToUtf8(glyph);
				const float         size = 18.0f * s;
				const auto          ext = im::ImFontManger::CalcTextSizeA(icons, size, FLT_MAX, 0.0f, text.c_str(), nullptr, nullptr);
				const ImVec2        p{ std::floor(c.x - ext.x * 0.5f), std::floor(c.y - ext.y * 0.5f) };
				dl::AddText(list, icons, size, { p.x + 1, p.y + 1 }, kShadow, text.c_str());
				dl::AddText(list, icons, size, p, col, text.c_str());
			}
			if (v.voiceAlpha > 0.0f && !v.voice.empty() && display) {
				const float size = 17.0f * s;
				const auto  ext = im::ImFontManger::CalcTextSizeA(display, size, FLT_MAX, 0.0f, v.voice.c_str(), nullptr, nullptr);
				const ImVec2 p{ std::floor(c.x - ext.x * 0.5f), std::floor(c.y + 30.0f * s) };
				dl::AddText(list, display, size, { p.x + 1, p.y + 1 }, Fade(kShadow, v.voiceAlpha), v.voice.c_str());
				dl::AddText(list, display, size, p, Fade(v.voiceBad ? kVoiceBad : kInk, v.voiceAlpha), v.voice.c_str());
			}
		}

		void Hide()
		{
			std::scoped_lock lock(g_viewLock);
			g_view = {};
		}
	}

	RE::Actor* Witness(RE::Actor* a_victim)
	{
		const auto list = WitnessList(a_victim);
		return list.empty() ? nullptr : list.front();
	}

	void Define()
	{
		const char* page = "Chains of Dominion";
		const char* sec = "Predator's eye";
		CoD::Settings::Define("PreyEnabled", page, sec, "Show the predator's eye",
			"A mark on the HUD that shows how an abduction of the person under the crosshair would go, with a line of your inner voice.", "bool", 1);
		CoD::Settings::Define("PreyAlways", page, sec, "Show it even when not sneaking", "Off: only while sneaking, or when the target is certain prey.", "bool", 0);
		CoD::Settings::Define("PreyMaxDistance", page, sec, "Farthest target", "How far away a target may be, in game units.", "float", 600.0, 100.0, 3000.0, 50.0);
		CoD::Settings::Define("PreyScale", page, sec, "Size of the mark", "", "float", 1.0, 0.5, 3.0, 0.05);
		CoD::Settings::Define("PreyVoiceSeconds", page, sec, "Seconds an inner voice line stays", "0 = no voice lines.", "float", 4.0, 0.0, 30.0, 0.5);
		CoD::Settings::Define("PreyPosX", page, sec, "Position: across", "Centre of the mark as a share of the screen width.", "float", 0.5, 0.0, 1.0, 0.005);
		CoD::Settings::Define("PreyPosY", page, sec, "Position: down",
			"Centre of the mark as a share of the screen height (0.115 = under the compass). Below 0 = under the crosshair.", "float", 0.115, -0.05, 1.0,
			0.005);
	}

	void Install()
	{
		g_follower = CoD::Forms::Get<RE::TESFaction>("PlayerFollowerFaction");
		g_excluded = CoD::Forms::Get<RE::TESFaction>("DOMActorExcludedFaction");
		g_transfer = CoD::Forms::Get<RE::TESFaction>("DOMActorInTransfer");
		g_npc = CoD::Forms::Get<RE::BGSKeyword>("ActorTypeNPC");
		ReadSettings();
		// the witness rule belongs to the capture whether the mark is drawn or not
		CoD::Capture::SetWitnessCheck([](RE::Actor* a_victim) -> RE::Actor* { return CaptureWitness(a_victim); });
		CoD::Capture::SetOutcomeListener([](RE::Actor* a_target, bool a_done, std::string_view a_what) { OnOutcome(a_target, a_done, a_what); });
		g_hud = SKSEMenuFramework::IsInstalled();
		if (g_hud) {
			SKSEMenuFramework::AddHudElement(Render);
		}
		logger::info("prey: predator's eye {} (enabled {}, always {}, distance {:.0f}), witness check installed",
			g_hud ? "on" : "off - SKSE Menu Framework is not installed", g_settings.enabled, g_settings.always, g_settings.maxDistance);
	}

	void Tick()
	{
		if (!g_hud) {
			return;
		}
		ReadSettings();
		if (!g_settings.enabled) {
			g_lastTarget = 0;
			Hide();
			return;
		}
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* ui = RE::UI::GetSingleton();
		const auto now = Clock::now();
		// the inner voice and the flash fade on their own, the mark only shows while it applies
		float voiceAlpha = 0.0f;
		float flash = 0.0f;
		std::string voice;
		bool voiceBad = false;
		bool flashGood = false;
		{
			std::scoped_lock lock(g_voiceLock);
			const float voiceAge = std::chrono::duration<float>(now - g_voiceAt).count();
			voiceAlpha = voiceAge < g_settings.voiceSeconds ? std::min(1.0f, (g_settings.voiceSeconds - voiceAge) / 0.8f) : 0.0f;
			flash = std::max(0.0f, 1.0f - std::chrono::duration<float>(now - g_flashAt).count() / 0.7f);
			voice = g_voice;
			voiceBad = g_voiceBad;
			flashGood = g_flashGood;
		}
		auto publish = [&](bool a_visible, Eye a_eye, float a_chance, bool a_certain) {
			std::scoped_lock lock(g_viewLock);
			g_view = { a_visible, a_eye, a_chance, a_certain, voice, voiceAlpha, voiceBad, flash, flashGood, g_settings.scale, g_settings.posX, g_settings.posY };
		};
		// nothing over menus: dialogue, any menu with a cursor (an activation choice, inventory, the settings), and the
		// full-screen menus by name (UI::GameIsPaused() answers true all the time in this load order - see Input.cpp).
		// The struggle is a menu of its own: while an attempt runs only dialogue and a cursor hide the mark.
		const bool busy = CoD::Capture::InProgress();
		if (!player || !ui || ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) || ui->IsMenuOpen(RE::CursorMenu::MENU_NAME) ||
			(!busy && !CoD::Input::GameAcceptsKeys())) {
			Hide();
			return;
		}
		if (busy) {
			// an attempt is running (the struggle): the chain is closing - the full pulsing ring round a red eye, and
			// no new lines until CoD::Capture reports how it ended
			g_lastTarget = 0;
			publish(true, Eye::kHostile, 1.0f, true);
			return;
		}
		auto* target = CrosshairPrey();
		if (!target) {
			g_lastTarget = 0;
			publish(false, Eye::kWatching, -1.0f, false);
			return;
		}
		const auto id = target->GetFormID();
		const bool wanted = g_settings.always || player->IsSneaking();
		const auto outlook = CoD::Capture::Peek(target);
		// witnesses: a line-of-sight test per candidate, so at most twice a second and only while the mark is wanted;
		// asked under the same conditions as CoD::Capture asks its witness check
		const bool asked = wanted && outlook.possible && outlook.how != How::Trusting && CoD::Settings::Bool("AlarmToggleWitness");
		if (id != g_witnessFor || now - g_witnessAt > std::chrono::milliseconds(500)) {
			g_witnessFor = id;
			g_witnessAt = now;
			g_witnessName = asked ? HudWitness(target) : std::string{};
		}
		const std::string witness = asked ? g_witnessName : std::string{};
		const Eval e = Evaluate(target, outlook, witness);
		const bool visible = wanted || e.certain || e.band == Band::kOpening;

		if (visible && (id != g_lastTarget || e.band != g_lastBand || (e.band == Band::kBlocked && outlook.reason != g_lastReason)) &&
			now - g_outcomeAt > std::chrono::seconds(3)) {
			if (e.band == Band::kBlocked) {
				std::string line = outlook.reason;
				if (!line.empty()) {
					line[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(line[0])));
				}
				Say(line, true);
			} else {
				Say(Fill(BandLine(e.band), target, witness), e.band == Band::kWitness);
			}
		}
		g_lastTarget = visible ? id : 0;
		g_lastBand = e.band;
		g_lastReason = outlook.reason;
		g_shown = { id, e.band, e.chance, e.certain, now };
		publish(visible, e.eye, e.chance, e.certain);
	}

	void Reset()
	{
		g_lastTarget = 0;
		g_lastBand = Band::kNone;
		g_lastReason.clear();
		g_witnessFor = 0;
		g_witnessName.clear();
		g_checkFor = 0;
		g_checkName.clear();
		g_shown = {};
		g_outcomeAt = {};
		{
			std::scoped_lock lock(g_voiceLock);
			g_voice.clear();
			g_voiceAt = {};
			g_flashAt = {};
		}
		Hide();
	}
}
