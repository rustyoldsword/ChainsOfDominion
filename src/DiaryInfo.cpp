#include "DiaryState.h"

#include "MindState.h"
#include "Personality.h"
#include "Registry.h"
#include "Settings.h"

// Diary of Mine 8.5.6f DOM_Core's info lines - what a captive (or any NPC) tells about its mood, its record, its
// feelings and its personality. The diary's last four paragraphs are these texts; the info dialogue, the status
// wheel and the slave panel show them in message boxes. Line numbers: DOM_Core.psc.
namespace CoD::Diary::detail
{
	namespace
	{
		RE::Actor* PlayerActor() { return RE::PlayerCharacter::GetSingleton(); }

		int RelationshipToPlayer(RE::Actor* a_actor)  // Actor.GetRelationshipRank(PlayerRef)
		{
			auto* npc = a_actor ? a_actor->GetActorBase() : nullptr;
			auto* player = PlayerActor();
			auto* pnpc = player ? player->GetActorBase() : nullptr;
			if (!npc || !pnpc) {
				return 0;
			}
			auto* rel = RE::BGSRelationship::GetRelationship(npc, pnpc);
			if (!rel) {
				rel = RE::BGSRelationship::GetRelationship(pnpc, npc);
			}
			return rel ? 4 - static_cast<int>(rel->level.get()) : 0;  // kLover = 0 .. kArchnemesis = 8: Papyrus 4 .. -4
		}

		bool IsSlaveActor(RE::Actor* a_actor) { return Registry::IsCaptive(a_actor); }  // isASlave / isAnActorOrASlave / IsAPlayerSlave

		std::string RaceName(RE::Actor* a_actor)
		{
			auto*       base = a_actor ? a_actor->GetActorBase() : nullptr;
			const auto* race = base ? base->GetRace() : nullptr;
			const char* name = race ? race->GetFullName() : nullptr;
			return name ? name : "";
		}

		// GetRaceMessageFirstPerson 5253: "I am a Nord" / "I am an Imperial"
		std::string RaceFirstPerson(RE::Actor* a_actor)
		{
			const auto race = RaceName(a_actor);
			if (race.empty()) {
				return "";
			}
			const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(race[0])));
			return (c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' ? "I am an " : "I am a ") + race;
		}

		std::string Mood(RE::Actor* a_actor)  // GetMood 5391
		{
			if (a_actor->IsChild()) {
				const int rank = RelationshipToPlayer(a_actor);
				return rank >= 4 ? "charmed" : rank >= 2 ? "happy" : "ok";
			}
			const auto in = [&](const char* a_faction) { return Registry::In(a_actor, a_faction); };
			const auto rank = [&](const char* a_faction) { return Registry::Rank(a_actor, a_faction); };
			if (in("DOMMoodBroken")) {
				return "broken";
			}
			if (in("DOMMoodHappy")) {
				const int r = rank("DOMMoodHappy");
				return r == 1 ? "fine" : r == 2 ? "happy" : "charmed";
			}
			if (in("DOMMoodSad")) {
				return rank("DOMMoodSad") == 1 ? "sad" : "unhappy";
			}
			if (in("DOMMoodShock")) {
				return "shocked";
			}
			if (in("DOMMoodJustCaptured")) {
				return "being abducted";
			}
			if (in("DOMMoodAshamed")) {
				const int r = rank("DOMMoodAshamed");
				return r == 1 ? "ashamed" : r == 2 ? "proud" : "insecure";
			}
			if (in("DOMMoodAngry")) {
				const int r = rank("DOMMoodAngry");
				return r == 1 ? "angry" : r == 2 ? "defiant" : "jealous";
			}
			if (in("DOMMoodAfraid")) {
				const int r = rank("DOMMoodAfraid");
				return r == 1 ? "afraid" : r == 2 ? "terrified" : "scared";
			}
			if (in("DOMMoodInlove")) {
				return "in love";
			}
			if (in("DOMMoodLoyal")) {
				return "loyal";
			}
			const int r = RelationshipToPlayer(a_actor);
			if (r == 3) {
				return "loyal";
			}
			if (r > 3) {
				return "in love";
			}
			return "ok";  // DOMPAH.GetMood: Paradise Halls slaves are not part of this mod
		}

		std::string Times(const std::string& a_header, int a_n, int a_type)  // DOM_Util DOMTimesMessage / DOMTimesSlavesMessage / DOMTimesOtherSlavesMessage
		{
			if (a_n <= 0) {
				return "";
			}
			if (a_type == 1) {
				return a_n == 1 ? a_header + "one slave" : std::format("{}{} slaves", a_header, a_n);
			}
			if (a_type == 2) {
				return a_n == 1 ? a_header + "one other slave" : std::format("{}{} other slaves", a_header, a_n);
			}
			return a_n == 1 ? a_header + "once" : std::format("{}{} times", a_header, a_n);
		}

		// DOMTrainingCounterMessage 5982: " I was punished once, scolded 3 times and praised twice."
		std::string CounterMessage(int a_start, int a_stop, std::string a_sh, const std::array<int, 35>& a_values, int a_type)
		{
			const int n = static_cast<int>(a_values.size());
			if (a_stop <= 0) {
				a_stop = n;
			}
			const int   mid = (a_stop - a_start) / 2 + a_start;
			bool        didAnd = false;
			std::string out;
			const auto& names = Data().counterDescs;
			for (int i = a_start; i < n && i < a_stop; ++i) {
				const int value = a_values[static_cast<std::size_t>(i)];
				if (value <= 0) {
					continue;
				}
				const std::string name = i < static_cast<int>(names.size()) ? names[static_cast<std::size_t>(i)] : "";
				out += a_sh + Times(name, value, a_type);
				if (!didAnd && i >= mid && a_sh == ", ") {
					a_sh = " and ";
					didAnd = true;
				} else {
					a_sh = ", ";
				}
			}
			return out.empty() ? "" : out + ".";
		}

		std::string ChatLine(RE::Actor* a_actor, const std::string& a_who, const char* a_never)
		{
			const int n1 = Registry::Rank(a_actor, "DOMNbChatFeelings");
			const int n2 = Registry::Rank(a_actor, "DOMNbChatPersonality");
			const int n = std::max(0, n1) + std::max(0, n2);
			// DoM bug, fixed: the line was closed with ".\n" after its own "." ("... once..")
			return n > 0 ? Times(" " + a_who + " showed interest in me ", n, 0) + ".\n" : std::string(a_never) + "\n";
		}

		std::string ActorMoodMessage(RE::Actor* a_actor)  // 5964
		{
			const std::string mood = Mood(a_actor);
			std::string       msg = "My name is " + Name(a_actor) + (IsSlaveActor(a_actor) ? " and I am your slave. I am " : " and I am a free person. I am ") + mood + ".";
			const int level = a_actor->GetLevel();
			if (level > 1) {
				msg += std::format("\n I am level {}", level);
			}
			return msg;
		}

		std::string ActorStatsMessage(RE::Actor* a_actor)  // 6091
		{
			std::string msg = "My name is " + Name(a_actor) + (IsSlaveActor(a_actor) ? " and I am a slave. I am " : " and I am a free person. I am ") + Mood(a_actor) + ".\n\n";
			if (a_actor->IsChild()) {
				return msg;
			}
			// DOM_Generator.GetNPCTrainingCounters (the counters a free NPC remembers from its factions) is not ported:
			// only the chat line is told
			return msg + ChatLine(a_actor, "You", " You never showed any interest in me as a person.");
		}

		// GetFeelMessage 5557: the line of a training stat + its love / loyalty stat, <MSTR> = the owner
		std::string FeelMessage(int a_feel, int a_stat, const std::string& a_mstr, bool a_npc)
		{
			const auto& t = Data();
			const auto  pick = [&](const std::vector<std::string>* a_lists, int a_level) -> std::string {
				const auto& list = a_lists[a_level];
				return a_feel >= 0 && a_feel < static_cast<int>(list.size()) ? list[static_cast<std::size_t>(a_feel)] : "";
			};
			const auto* lo = a_npc ? t.npcs : t.feel;
			const auto* hi = a_npc ? t.npc2 : t.love;
			std::string msg;
			if (a_stat < 8) {
				msg = pick(lo, 0);
			} else if (a_stat < 16) {
				msg = pick(lo, 1);
			} else if (a_stat < 34) {
				msg = pick(lo, 2);
			} else if (a_stat >= 200) {
				msg = pick(hi, 6);
			} else if (a_stat >= 184) {
				msg = pick(hi, 5);
			} else if (a_stat >= 166) {
				msg = pick(hi, 4);
			} else if (a_stat >= 150) {
				msg = pick(hi, 3);
			} else if (a_stat >= 134) {
				msg = pick(hi, 2);
			} else if (a_stat >= 116) {
				msg = pick(hi, 1);
			} else if (a_stat >= 108) {
				msg = pick(hi, 0);
			} else if (a_stat >= 92) {
				msg = pick(lo, 6);
			} else if (a_stat >= 84) {
				msg = pick(lo, 5);
			} else if (a_stat >= 66) {
				msg = pick(lo, 4);
			} else {
				msg = pick(lo, 3);
			}
			for (std::size_t at = msg.find("<MSTR>"); at != std::string::npos; at = msg.find("<MSTR>", at + a_mstr.size())) {  // DOM_Util.ReplaceText
				msg.replace(at, 6, a_mstr);
			}
			return msg;
		}

		int DaysFromFactions(RE::Actor* a_actor, const char* a_days, const char* a_months, const char* a_years)  // GetDateInDaysFromFactions 6149
		{
			if (!Registry::In(a_actor, a_days)) {
				return -1;
			}
			int n = Registry::Rank(a_actor, a_days);
			if (Registry::In(a_actor, a_months)) {
				n += Registry::Rank(a_actor, a_months) * 30;
			}
			if (Registry::In(a_actor, a_years)) {
				n += Registry::Rank(a_actor, a_years) * 12 * 30;
			}
			return n;
		}

		// GetTraitMessage 5588: the word for one trait (low or high, sharpened by a correlated trait)
		std::string TraitMessage(int a_trait, const std::array<float, 12>& a_traits)
		{
			const auto& t = Data();
			const auto  at = [](const std::vector<std::string>& a_list, int a_i) { return a_i >= 0 && a_i < static_cast<int>(a_list.size()) ? a_list[static_cast<std::size_t>(a_i)] : std::string{}; };
			const auto  cor = [](const std::vector<int>& a_list, int a_i) { return a_i >= 0 && a_i < static_cast<int>(a_list.size()) ? a_list[static_cast<std::size_t>(a_i)] : 0; };
			const auto  tr = [&](int a_i) { return a_traits[static_cast<std::size_t>(std::clamp(a_i, 0, 11))]; };
			if (a_trait == 0 && tr(0) < 34 && tr(1) < 34 && tr(2) < 34 && tr(3) < 34) {
				return "a psycho";
			}
			if (a_trait == 11 && tr(0) < 34 && tr(11) >= 66) {
				return "machiavellian";
			}
			const auto check = [&](int a_i) { return a_i >= 0 ? tr(a_i) >= 66 : tr(-a_i) < 34; };
			if (tr(a_trait) < 34) {
				if (check(cor(t.correlLc1, a_trait))) {
					return at(t.traitLc1, a_trait);
				}
				if (check(cor(t.correlLc2, a_trait))) {
					return at(t.traitLc2, a_trait);
				}
				return at(t.traitLow, a_trait);
			}
			if (tr(a_trait) >= 66) {
				if (check(cor(t.correlHc1, a_trait))) {
					return at(t.traitHc1, a_trait);
				}
				if (check(cor(t.correlHc2, a_trait))) {
					return at(t.traitHc2, a_trait);
				}
				return at(t.traitHig, a_trait);
			}
			return "";
		}

		std::string TraitsVerbose(const std::array<float, 12>& a_traits)  // TraitsVerboseMessage 6740
		{
			std::string msg = "I am", pct = " ";
			int         nb = 0;
			for (int i = 0; i < 12; ++i) {
				if (i == 8 || i == 9) {  // avoid sensual and submissive
					continue;
				}
				const auto m = TraitMessage(i, a_traits);
				if (!m.empty()) {
					msg += pct + m;
					pct = ", ";
					if (++nb == 4) {
						pct = " but also ";
					}
				}
			}
			return nb == 0 ? "I am an average person." : msg + ".";
		}

		// TraitsSlaveMessage 6844, its first part: submissive and smart. Its second part (how sensitive the captive
		// is to each kind of training: DOM_Generator.GetModifiers) is not ported.
		std::string TraitsSlave(RE::Actor* a_actor, const std::array<float, 12>& a_traits)
		{
			if (a_actor->IsChild()) {
				return "";
			}
			std::string msg, pct = " I am ";
			int         nb = 0;
			for (const int i : { 9, 11 }) {
				const auto m = TraitMessage(i, a_traits);
				if (!m.empty()) {
					msg += pct + m;
					pct = " and I am ";
					++nb;
				}
			}
			return nb > 0 ? msg + "." : msg;
		}
	}

	std::string MoodMessage(RE::Actor* a_actor)  // NPCMoodMessage 5954 -> DOMMoodMessage 5676
	{
		if (!a_actor) {
			a_actor = PlayerActor();
		}
		if (!a_actor) {
			return "";
		}
		auto who = Find(a_actor, false);
		if (a_actor->IsChild() || !IsSlaveActor(a_actor) || !who.mind) {
			return ActorMoodMessage(a_actor);
		}
		auto&             m = *who.mind;
		const std::string mstr = OwnerTitleIfRespectful(who, IsRespectfulWritings(who));
		const std::string mood = Mood(a_actor);
		std::string       msg = "I am " + mood;
		const auto        tstat = m.GetTrainingStatusName();
		msg += tstat.empty() ? "." : " and " + tstat + ".";
		if (Registry::In(a_actor, "DOMTobeComfortedFaction")) {
			msg += " I could use some comforting.";
		}
		// IsAroused: arousal is not ported (the mind keeps arousal_factor at 0); the levels of arousal_factor are told
		if (const float xa = m.arousal_factor_; xa > 0.0f) {
			msg += xa > 90.0f ? " I am very horny." : xa > 80.0f ? " I am very excited." : xa > 50.0f ? " I am slightly turned on." : xa > 30.0f ? " I am a bit excited." :
			                                                                                                                       " I am barely aroused.";
		}
		if (mood != "in shock" && mood != "shocked") {
			const float s = m.ChanceShock() * 100.0f;
			msg += s < 1.0f ? " I am emotionally stable." : s < 5.0f ? " I am a bit nervous." : s < 10.0f ? " I am nervous." : " I am hysterical.";
		}
		if (mood != "broken" && mood != "loyal" && mood != "in love") {
			const float s = m.ChanceBroken() * 100.0f;
			msg += s < 5.0f ? " I am resolute." : s < 10.0f ? " I want this to end." : " I am falling apart.";
		}
		float       inlove = m.ChanceInlove() * 100.0f;
		const float loyal = m.ChanceLoyal() * 100.0f;
		if (mood != "loyal" && mood != "in love" && loyal > inlove) {
			msg += loyal < 5.0f ? " " + mstr + " will always be my enemy." : loyal < 10.0f ? std::string(" I am not sure about anything anymore.") : " I am on " + mstr + "'s side.";
		}
		if (mood != "in love" && mood != "loyal" && inlove > 0.0f) {
			msg += inlove < 5.0f ? " " + mstr + " disgusts me." : inlove < 10.0f ? std::string(" I am confused.") : std::string(" I am falling in love.");
		}
		if (mood == "loyal" && inlove > 5.0f) {
			msg += inlove < 10.0f ? " I am confused." : " I am falling in love.";
		}
		if (mood == "in love") {
			if (inlove == 0.0f) {
				inlove = 1.0f;
			}
			float s = m.ChanceJealous() * 100.0f / inlove;
			msg += s < 0.5f ? " I trust " + mstr + " above all else." : s < 1.0f ? " " + mstr + " has all my trust." : s < 2.0f ? std::string(" I am a bit jealous.") :
			                                                                                                                         std::string(" I am deeply jealous.");
			s = m.ChanceDepressed() * 100.0f / inlove;
			msg += s < 0.5f ? " " + mstr + " makes me happy." : s < 1.0f ? " I am happy being with " + mstr + "." : s < 2.0f ? std::string(" I need more attention.") :
			                                                                                                                      std::string(" I have no will to live.");
		}
		msg += "\n";
		if (m.promiseOath != "nothing" && !m.promiseOath.empty()) {
			msg += " " + mstr + " promised me " + m.promiseOath + " " + ElapsedTimeString(m.promiseTimer);
			msg += m.promise_kept() > 0 ? ", and " + mstr + " kept " + OwnerPossessive(who) + " promise." : ".";
		}
		// the punishment and praise reasons (GetWarnPunishmentReasonString, GetLastPunishmentReasonString,
		// GetNextPunishmentReasons, GetNextPraiseReasons) belong to the punishment port and are not told yet
		auto*      player = PlayerActor();
		const int  psex = ActorSex(player);
		const int  ssex = ActorSex(a_actor);
		const int  same = m.virgin_status_same();
		if (psex == ssex && Settings::Bool("SameSexToggle")) {
			if (same == 0) {
				msg += ssex == 0 ? " I never had gay sex." : " I never had lesbian sex.";
			} else if (same == 2) {
				msg += " " + mstr + (ssex == 0 ? " was my first time with a dude." : " was my first time with a girl.");
			}
		}
		if (psex != ssex && Settings::Bool("OppositeSexToggle")) {
			const int v = m.virgin_status_vaginal(), a = m.virgin_status_anal(), o = m.virgin_status_oral(), g = m.virgin_status_gang();
			if (v == 0) {
				msg += a == 0 && o == 0 ? " I am a true virgin." : " I am a virgin.";
			} else if (a == 0 && o == 0) {
				msg += " I never had oral nor anal sex.";
			} else if (a == 0) {
				msg += " I never had anal sex.";
			} else if (o == 0) {
				msg += " I never had oral sex.";
			}
			// 2 = the player took it, 3 = someone else did. DoM bug, fixed: "someone ..." started a sentence in lower case.
			for (const int who2 : { 2, 3 }) {
				const std::string by = who2 == 2 ? " " + mstr : std::string(" Someone");
				if (v == who2) {
					msg += by + (a == who2 && o == who2 ? " took my virginity, all of it." : a == who2 ? " took my virginity, and initiated me to anal sex." :
					                                                           o == who2  ? " took my virginity, and initiated me to oral sex." :
					                                                                        " took my virginity.");
				} else if (a == who2 && o == who2) {
					msg += by + " initiated me to oral and anal sex.";
				} else if (a == who2) {
					msg += by + " initiated me to anal sex.";
				} else if (o == who2) {
					msg += by + " initiated me to oral sex.";
				}
			}
			const bool slave = m.is_slave();
			if (g == 2) {
				msg += " " + mstr + (slave ? " forced me into a gangbang." : " allowed me to experience a gangbang.");
			} else if (g == 3) {
				msg += slave ? " Someone forced me into a gangbang." : " I have experienced a gangbang.";
			} else if (g == 0 && (v != 0 || a != 0 || o != 0)) {
				msg += " I've never been in a sex party.";
			}
		}
		return msg;
	}

	std::string StatsMessage(RE::Actor* a_actor)  // NPCStatsMessage 6022 -> DOMStatsMessage 6032
	{
		if (!a_actor) {
			a_actor = PlayerActor();
		}
		if (!a_actor) {
			return "";
		}
		if (a_actor->IsChild()) {
			return ActorMoodMessage(a_actor);
		}
		auto who = Find(a_actor, false);
		if (!IsSlaveActor(a_actor) || !who.mind) {
			return ActorStatsMessage(a_actor);
		}
		const std::string mstr = OwnerTitleIfRespectful(who, IsRespectfulWritings(who));
		const auto&       c = who.mind->TRAINING_Counter;
		std::string       msg = "I am " + Mood(a_actor) + ".";
		msg += CounterMessage(0, 12, " I was ", c, 0);
		msg += CounterMessage(12, 16, " I had ", c, 0);
		msg += CounterMessage(20, 23, " I was ", c, 0);
		msg += CounterMessage(25, 32, " I saw " + mstr + " ", c, 1);
		msg += CounterMessage(32, -1, " I saw " + mstr + " ", c, 2);
		return msg + ChatLine(a_actor, mstr, (" " + mstr + " never showed any interest in me as a person.").c_str());
	}

	std::string FeelingsVerboseMessage(RE::Actor* a_actor)  // NPCFeelingsVerboseMessage 6642 / DOMFeelingsVerboseMessage 6545
	{
		if (!a_actor) {
			a_actor = PlayerActor();
		}
		if (!a_actor) {
			return "";
		}
		if (!IsSlaveActor(a_actor)) {
			// a free NPC (6646): feelings from its traits, then what it thinks of the player
			std::string msg = "My name is " + Name(a_actor) + (Registry::In(a_actor, "DOMTrainSubmission") ? ". I am feeling " : " and I am a free person. I am feeling ");
			const auto  feels = Personality::GetNPCFeelings(a_actor);
			std::string pct;
			int         nb = 0;
			for (int i = 0; i < 6; ++i) {
				const auto m = FeelMessage(i, static_cast<int>(feels[static_cast<std::size_t>(i)]), "", true);
				if (!m.empty()) {
					msg += pct + m;
					pct = ", ";
					if (++nb == 3) {
						pct = " but also ";
					}
				}
			}
			msg += nb == 0 ? " fine." : ".";
			const int rank = RelationshipToPlayer(a_actor);
			msg += rank < -3   ? " Next time we meet, I will kill you." :
			       rank == -3  ? " You are despicable." :
			       rank == -2  ? " I am not a big fan of you." :
			       rank == -1  ? " Why are you always in my way?" :
			       rank == 0   ? " I am not sure I know you." :
			       rank == 1   ? " Here we meet again." :
			       rank == 2   ? " May I call you friend?" :
			       rank == 3   ? " You are a good friend of mine." :
			       a_actor->IsChild() ? " I think I like you." :
			                            " I think I am in love with you.";
			return msg;
		}
		std::string msg = "My name is " + Name(a_actor) + ". I am " + Mood(a_actor) + ".";
		if (a_actor->IsChild()) {
			return msg;  // friends: not ported
		}
		auto              who = Find(a_actor, false);
		const std::string mstr = who.mind ? OwnerTitleIfRespectful(who, IsRespectfulWritings(who)) : OwnerTitle(who);
		const auto        r = [&](const char* a_faction) { return std::max(0, Registry::Rank(a_actor, a_faction)); };
		msg += " " + FeelMessage(0, r("DOMTrainSubmission") + r("DOMLoveDesire"), mstr, false);
		msg += " " + FeelMessage(1, r("DOMTrainFear") + r("DOMLoyalWorship"), mstr, false);
		msg += " " + FeelMessage(2, r("DOMTrainHumiliation") + r("DOMLoveFascination"), mstr, false);
		msg += " " + FeelMessage(3, r("DOMTrainAnger") + r("DOMLoyalAbsolution"), mstr, false);
		msg += " " + FeelMessage(4, r("DOMTrainResignation") + r("DOMLoyalDevotion"), mstr, false);
		msg += " " + FeelMessage(5, r("DOMTrainRespect") + r("DOMLoveAdmiration"), mstr, false);
		if (!Registry::In(a_actor, "DOMMoodInlove") && !Registry::In(a_actor, "DOMMoodLoyal")) {
			const int days = DaysFromFactions(a_actor, "DOMTraumaInDays", "DOMTraumaInMonths", "DOMTraumaInYears");
			// DoM bug, fixed: "It feels like have been feeling ..." (the "I" was missing)
			if (days == 1) {
				msg += " It feels like I have been feeling bad for a whole day.";
			} else if (days > 1) {
				msg += std::format(" It feels like I have been feeling weird for {} days.", days);
			}
		}
		const int enslaved = DaysFromFactions(a_actor, "DOMEnslavedInDays", "DOMEnslavedInMonths", "DOMEnslavedInYears");
		if (enslaved > 1) {
			msg += std::format(" I have been enslaved for {} days.", enslaved);
		} else if (enslaved > 0) {
			msg += " I have been enslaved for just over a day.";
		}
		// kinks, rivals, friends and dirt (GetKinkMessage, GetRivalMessage, GetFriendMessage, dirty_level) are not ported
		if (who.mind) {
			static constexpr const char* kDrunk[8] = { "", " I feel sober, almost.", " I feel a bit tipsy.", " I feel drunk...", " I am so drunk, I am smashed.",
				" I am so drunk, I am about to pass out.", " I am so drunk, I should be in a coma.", " I am so drunk, I should be dead." };
			const int d = who.mind->drunk_level();
			if (d > 0 && d < 8) {
				msg += kDrunk[d];
			}
		}
		return msg;
	}

	std::string TraitsVerboseMessage(RE::Actor* a_actor)  // NPCTraitsVerboseMessage 6719 / DOMTraitsVerboseMessage 6708
	{
		if (!a_actor) {
			a_actor = PlayerActor();
		}
		if (!a_actor) {
			return "";
		}
		const auto  traits = Personality::Ensure(a_actor);  // DOM_Generator.GetNPCTraits
		const auto  race = RaceFirstPerson(a_actor);
		std::string msg = "My name is " + Name(a_actor) + (race.empty() ? ". " : " and " + race + ". ") + TraitsVerbose(traits);
		// a free NPC tells its intimate side only to its lover (6727)
		if (IsSlaveActor(a_actor) || RelationshipToPlayer(a_actor) > 3) {
			msg += TraitsSlave(a_actor, traits);
		}
		return msg;
	}
}
