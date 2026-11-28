#include "CoreLib.h"
#include "CoreLibDetail.h"

#include "ActorAlias.h"
#include "ActorInternal.h"
#include "DiaryState.h"
#include "Forms.h"
#include "MindState.h"
#include "Pah.h"
#include "Personality.h"
#include "PersonalityData.h"
#include "Registry.h"
#include "Settings.h"
#include "Util.h"

// Diary of Mine 8.5.6f DOM_Core.psc (C <line>): the info and message builders before line 7555 - the basic and mood
// info of the spells, the training report, personality type and difficulty, status / behaviour / mood / race lines,
// the feelings and trait texts, the counters, the date-in-days factions, the notifications. The text tables are the
// Diary module's (Descriptions.json, read once) and Descriptions.json lists read by CoreLib.cpp; the facets are
// Personality's. Main thread only.
namespace CoD::CoreLib::detail
{
	using MindT = Mind::Mind;

	namespace
	{
		std::string Pad(std::string_view a_s, int a_len, bool a_lead)  // DOM_Util LeadString 895 / TailString 913
		{
			std::string s(a_s.substr(0, a_len > 0 ? std::min<std::size_t>(a_s.size(), static_cast<std::size_t>(a_len)) : 0));
			const std::string spaces(static_cast<std::size_t>(std::max<int>(0, a_len - static_cast<int>(s.size()))), ' ');
			return a_lead ? spaces + s : s + spaces;
		}

		std::string Replace(std::string a_text, std::string_view a_what, std::string_view a_with)  // DOM_Util.ReplaceText
		{
			for (std::size_t pos = a_text.find(a_what); pos != std::string::npos && !a_what.empty(); pos = a_text.find(a_what, pos + a_with.size())) {
				a_text.replace(pos, a_what.size(), a_with);
			}
			return a_text;
		}

		std::string At(const std::vector<std::string>& a_list, int a_index)
		{
			return a_index >= 0 && static_cast<std::size_t>(a_index) < a_list.size() ? a_list[static_cast<std::size_t>(a_index)] : std::string{};
		}

		int At(const std::vector<int>& a_list, int a_index)
		{
			return a_index >= 0 && static_cast<std::size_t>(a_index) < a_list.size() ? a_list[static_cast<std::size_t>(a_index)] : 0;
		}

		float At(const std::vector<float>& a_list, int a_index)
		{
			return a_index >= 0 && static_cast<std::size_t>(a_index) < a_list.size() ? a_list[static_cast<std::size_t>(a_index)] : 0.0f;
		}

		int In(RE::Actor* a, const char* f) { return Registry::In(a, f); }
		int Rank(RE::Actor* a, const char* f) { return Registry::Rank(a, f); }

		std::string TrainingName(int a_index) { return DescAt("trainingdescs", a_index, "unknown training stat"); }  // DOM_Generator 4275
		std::string FeelingName(int a_index) { return DescAt("feelingdescs", a_index, "unknown feeling stat"); }     // 4282
		std::string FeelinvName(int a_index) { return DescAt("feelinvdescs", a_index, "unknown feeling inverse"); }  // 4289
		std::string CounterName(int a_index) { return DescAt("counterdescs", a_index, "unknown training counter"); }  // 4296
		std::string PersonalityType(int a_index) { return DescAt("personalitydescs", a_index, "uninterested"); }   // C 5071 / DOM_Generator 4251

		std::vector<float> Traits(RE::Actor* a_actor)
		{
			const auto t = Personality::Ensure(a_actor);  // DOMGenerator.GetNPCTraits
			return { t.begin(), t.end() };
		}

		// DOM_Generator.GetModifiers / GetInverseModifiers 7863 / 7881: the mind's facets, else from the traits.
		// DoM bug, fixed: GetInverseModifiers answered the mind's HEXACO_Facets instead of its HEXACO_InverseFacets.
		std::vector<float> Modifiers(RE::Actor* a_actor, const std::vector<float>& a_traits, bool a_inverse)
		{
			if (auto* m = MindOf(a_actor)) {
				const auto& f = a_inverse ? m->HEXACO_InverseFacets : m->HEXACO_Facets;
				return { f.begin(), f.end() };
			}
			std::vector<float> out(45);
			for (int i = 0; i < 45; ++i) {
				out[static_cast<std::size_t>(i)] = a_inverse ? Personality::GetInverseFacetByIndex(i, a_traits) : Personality::GetFacetByIndex(i, a_traits);
			}
			return out;
		}

		// --- personality (C 3884, 4806-5083) ----------------------------------------------------------------------
		int DifficultyLevel(float a_sum)  // C 4806
		{
			const float level = a_sum * 100.0f / 6.0f;
			return level < 8.0f ? 0 : level < 16.0f ? 1 : level < 30.0f ? 2 : level < 40.0f ? 3 : level < 50.0f ? 4 : level < 60.0f ? 5 : level < 70.0f ? 6 :
			       level <= 100.0f ? 7 : level <= 200.0f ? 8 : 9;
		}

		int Prism(int a_index)  // C 4833 GetPersonalityTraitPrism
		{
			switch (a_index) {
			case 0: return 11;
			case 1: return 9;
			case 2: return 8;
			case 3: return 6;
			case 4: return 7;
			default: return 10;
			}
		}

		// C 4852-4942: the HEXACO trait whose sum with its PRISM partner (or the partner's inverse) is lowest / highest
		int Extreme(const std::vector<float>& a_traits, bool a_inversePrism, bool a_highest)
		{
			std::array<float, 6> sums{};
			for (int i = 0; i < 6 && i < static_cast<int>(a_traits.size()); ++i) {
				const float prism = At(a_traits, Prism(i));
				sums[static_cast<std::size_t>(i)] = a_traits[static_cast<std::size_t>(i)] + (a_inversePrism ? 100.0f - prism : prism);
			}
			int best = 0;
			for (int i = 1; i < 6; ++i) {
				if (a_highest ? sums[static_cast<std::size_t>(i)] > sums[static_cast<std::size_t>(best)] : sums[static_cast<std::size_t>(i)] < sums[static_cast<std::size_t>(best)]) {
					best = i;
				}
			}
			return best;
		}

		// C 4944-5042: each HEXACO trait with its fixed PRISM partner (GetPersonalityTraitPrism) names one type
		int LowHigh(int i) { return i >= 0 && i <= 5 ? 1 + i : 0; }    // C 4944: 1..6
		int HighLow(int i) { return i >= 0 && i <= 5 ? 15 + i : 0; }   // C 4969: 15..20
		int LowLow(int i) { return i >= 0 && i <= 5 ? 8 + i : 0; }     // C 4994: 8..13
		int HighHigh(int i) { return i >= 0 && i <= 5 ? 22 + i : 0; }  // C 5019: 22..27

		int Sums(float a_hexaco, float a_prism)  // C 5044
		{
			if (a_prism > 500.0f && a_hexaco < 100.0f) {
				return 7;
			}
			if (a_prism < 100.0f && a_hexaco < 100.0f) {
				return 14;
			}
			if (a_prism < 100.0f && a_hexaco > 500.0f) {
				return 21;
			}
			if (a_prism > 500.0f && a_hexaco > 500.0f) {
				return 28;
			}
			if (a_prism > 400.0f && a_hexaco < 200.0f) {
				return 7;
			}
			if (a_prism < 200.0f && a_hexaco < 200.0f) {
				return 14;
			}
			if (a_prism < 200.0f && a_hexaco > 400.0f) {
				return 21;
			}
			return 0;
		}

		int PersonalityIndex(const std::vector<float>& t)  // C 3884 GetPersonalityIndexNPC
		{
			if (t.size() < 12) {
				return 0;
			}
			const int   ill = Extreme(t, false, false), ilh = Extreme(t, true, false), ihh = Extreme(t, false, true), ihl = Extreme(t, true, true);
			const float xll = (t[ill] + At(t, Prism(ill))) / 2.0f;
			const float xlh = (t[ilh] + 100.0f - At(t, Prism(ilh))) / 2.0f;
			const float xhh = (t[ihh] + At(t, Prism(ihh))) / 2.0f;
			const float xhl = (t[ihl] + 100.0f - At(t, Prism(ihl))) / 2.0f;
			const int   rll = xll > 34.0f ? 0 : LowLow(ill);
			const int   rlh = xlh > 34.0f ? 0 : LowHigh(ilh);
			const int   rhh = xhh < 66.0f ? 0 : HighHigh(ihh);
			const int   rhl = xhl < 66.0f ? 0 : HighLow(ihl);
			const float sumH = t[0] + t[1] + t[2] + t[3] + t[4] + t[5];
			const float sumP = t[6] + t[7] + t[8] + t[9] + t[10] + t[11];
			const float xhex = (sumH + sumP) / 12.0f;
			// DoM bug, fixed: "if x_hex > 34.0 || x_hex < 66.0" (C 3927) is always true, so the sum personalities
			// (ruthless, stolid, lambent, magnanimous) were never given; the middle band is the one without them
			const int rhex = (xhex > 34.0f && xhex < 66.0f) ? 0 : Sums(sumH, sumP);
			if (rll == 0 && rlh == 0 && rhh == 0 && rhl == 0 && rhex == 0) {
				return 0;
			}
			for (const float lo : { 8.0f, 16.0f }) {  // strong, then medium
				const float hi = 100.0f - lo;
				if (rlh > 0 && xlh < lo && xlh < xll && xlh < 100.0f - xhh && xlh < 100.0f - xhl) {
					return rlh;
				}
				if (rhl > 0 && xhl > hi && xhl > 100.0f - xll && xhl > xhh) {
					return rhl;
				}
				if (rll > 0 && xll < lo && xll < 100.0f - xhh) {
					return rll;
				}
				if (rhh > 0 && xhh > hi) {
					return rhh;
				}
				if (rhex > 0 && (xhex > 84.0f || xhex < 16.0f)) {
					return rhex;
				}
			}
			if (rlh > 0 && xlh < xll && xlh < 100.0f - xhh && xlh < 100.0f - xhl) {  // faint
				return rlh;
			}
			if (rhl > 0 && xhl > 100.0f - xll && xhl > xhh) {
				return rhl;
			}
			if (rll > 0 && xll < 100.0f - xhh) {
				return rll;
			}
			if (rhh > 0) {
				return rhh;
			}
			if (rlh > 0) {
				return rlh;
			}
			if (rhl > 0) {
				return rhl;
			}
			if (rll > 0) {
				return rll;
			}
			return rhex > 0 && rhex < 28 ? rhex : 0;
		}

		std::string Difficulty(float a_sum) { return DescAt("difficultydescs", DifficultyLevel(a_sum), "whatever"); }    // C 5075
		std::string Proficiency(float a_sum) { return DescAt("proficiencydescs", DifficultyLevel(a_sum), "unapologetic"); }  // C 5080

		std::string DifficultyMessage(RE::Actor* a_actor)  // C 5085
		{
			const std::string name = Name(a_actor);
			if (auto* m = MindOf(a_actor)) {
				if (m->is_slave()) {
					return name + " is " + m->GetPersonalityType() + ", is " + m->GetTrainingDifficulty() + " to train and would make " +
					       Mind::AddIndefiniteArticle(m->GetSlaverProficiency()) + " slaver.";
				}
				return name + " is " + m->GetPersonalityType() + ", would be " + m->GetTrainingDifficulty() + " to train and is " +
				       Mind::AddIndefiniteArticle(m->GetSlaverProficiency()) + " slaver.";
			}
			const auto  t = Traits(a_actor);
			const auto  mods = Modifiers(a_actor, t, false);
			const auto  inv = Modifiers(a_actor, t, true);
			const float sumAll = At(mods, 0) + At(mods, 7) + At(inv, 14) + At(mods, 21) + At(mods, 28) + At(inv, 35);
			const float sumSkills = At(inv, 1) + At(mods, 37) + At(mods, 13) + At(inv, 23) + At(mods, 40) + At(mods, 41);
			const auto  type = PersonalityType(PersonalityIndex(t));
			const auto  prof = Mind::AddIndefiniteArticle(Proficiency(sumSkills));
			if (IsASlave(a_actor)) {
				return name + " is " + type + ", is " + Difficulty(sumAll) + " to train and would make " + prof + " slaver.";
			}
			if (IsASlaver(a_actor)) {
				return name + " is " + type + ", would be " + Difficulty(sumAll) + " to train and is " + prof + " slaver.";
			}
			return name + " is " + type + ", would be " + Difficulty(sumAll) + " to train and would make " + prof + " slaver.";
		}

		// --- status lines (C 5146-5297) ---------------------------------------------------------------------------
		bool IsDomActor(RE::Actor* a_actor) { return Registry::IsCaptive(a_actor) || (IsAnActor(a_actor) && Registry::In(a_actor, "DOMPlayerSlaverFaction")); }

		std::string StatusMessage(RE::Actor* a_actor)  // C 5146
		{
			if (!IsDomActor(a_actor)) {
				return IsASlave(a_actor) || IsASlaver(a_actor) ? "" : "is a free person";
			}
			auto* m = MindOf(a_actor);
			if (!m) {
				return Registry::IsCaptive(a_actor) ? "" : "is a slaver";
			}
			return m->is_slave() ? m->GetTrainingStatusName() : "is a slaver";
		}

		std::string Leader(RE::Actor* a_actor, bool a_trainer, const char* a_unknown)
		{
			RE::Actor* leader = nullptr;
			if (a_trainer) {
				leader = ActorAlias::Trainer(a_actor);
			} else if (const auto* s = ActorAlias::Find(a_actor)) {
				leader = ActorAlias::ActorOf(s->target);
			}
			return leader ? "is following " + Name(leader) : a_unknown;
		}

		// C 5163. Deviation: a Paradise Halls slave's own behaviour line (DOMPAH.GetBehaviourMessage) is not asked;
		// the DoM factions answer for everyone.
		std::string BehaviourMessage(RE::Actor* a)
		{
			const int tied = Rank(a, "DOMActionTied"), following = Rank(a, "DOMActionFollowing"), waiting = Rank(a, "DOMActionWaiting");
			const int fleeing = Rank(a, "DOMActionFleeing"), posing = Rank(a, "DOMActionPosing"), punishing = Rank(a, "DOMActionPunishing");
			const int training = Rank(a, "DOMActionTraining");
			if (tied == 1) {
				return "is tied";
			}
			if (tied == 2) {
				return "is chained";
			}
			if (tied == 4) {
				return "is restrained in furniture";
			}
			if (In(a, "DOMActionTied")) {
				return In(a, "DOMActionJailed") ? "is jailed and restrained" : "is restrained";
			}
			if (following == 1) {
				return "is following you";
			}
			if (following == 2) {
				return Leader(a, true, "is following a trainer");
			}
			if (following == 3) {
				return Leader(a, false, "is following someone");
			}
			if (waiting == 2) {
				return "is busying around";
			}
			if (waiting == 3) {
				return "is on duty";
			}
			if (In(a, "DOMActionWaiting") && waiting != 4) {
				return "is waiting";
			}
			if (fleeing == 3) {
				return "is running away";
			}
			if (In(a, "DOMActionFleeing")) {
				return "is trying to flee";
			}
			if (posing == 2) {
				return "is sitting in a furniture";
			}
			if (In(a, "DOMActionPosing")) {
				return "is posing";
			}
			if (In(a, "DOMActionMasturbating")) {
				return "is masturbating";
			}
			if (In(a, "DOMActionJailed")) {
				return "is jailed";
			}
			if (punishing >= 1 && punishing <= 3) {
				return punishing == 1 ? "is training slaves" : punishing == 2 ? "is fetching a slave" : "is training a slave";
			}
			if (training >= 1 && training <= 3) {
				return training == 1 ? "is training sex slaves" : training == 2 ? "is fetching a sex slave" : "is training a sex slave";
			}
			if (In(a, "DOMActionSweeping")) {
				return "is cleaning";
			}
			if (In(a, "DOMActionWorking")) {
				const int mode = Rank(a, "DOMWorkMode");
				// DoM bug, fixed: both branches tested rank 1 (C 5233-5236), so "is cutting wood" was never said
				return mode == 1 ? "is mining" : mode == 2 ? "is cutting wood" : "is working";
			}
			if (In(a, "DOMActionGuard")) {
				return "is standing guard";
			}
			if (In(a, "DOMActionTravel")) {
				return "is travelling";
			}
			// DoM bug, fixed: DoM's plain "IsInFaction(DOMActionWaiting)" test came first, so rank 4 never reached
			// "is doing nothing" (C 5208 / 5248)
			if (waiting == 4) {
				return "is doing nothing";
			}
			return "";
		}

		std::string RaceMessage(RE::Actor* a_actor, bool a_first)  // C 5253 / 5276
		{
			auto*       base = a_actor ? a_actor->GetActorBase() : nullptr;
			const auto* race = base ? base->GetRace() : nullptr;
			const char* name = race ? race->GetFullName() : nullptr;
			if (!name || !*name) {
				return "";
			}
			const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(name[0])));  // Papyrus == ignores case
			const bool vowel = c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u';
			return std::string(a_first ? (vowel ? "I am an " : "I am a ") : (vowel ? " is an " : " is a ")) + name;
		}

		// C 5299. Deviation: DOMPAH.GetMoodMessage (Paradise Halls' own mood line) is not asked.
		std::string MoodMessage(RE::Actor* a)
		{
			if (In(a, "DOMMoodJustCaptured")) {
				return " was just captured";
			}
			if (In(a, "DOMMoodNeutral")) {
				return " is ok";
			}
			if (In(a, "DOMMoodHappy")) {
				const int r = Rank(a, "DOMMoodHappy");
				return r == 1 ? " is fine" : r == 2 ? " is happy" : " is under your charm";
			}
			if (In(a, "DOMMoodAngry")) {
				const int r = Rank(a, "DOMMoodAngry");
				return r == 1 ? " is angry" : r == 2 ? " is defiant" : In(a, "DOMMoodInlove") ? " is jealous" : " seems angry";
			}
			if (In(a, "DOMMoodAfraid")) {
				const int r = Rank(a, "DOMMoodAfraid");
				// DoM bug, fixed: a rank above 3 matched no line and fell through to the relationship text (C 5323-5330)
				return r == 1 ? " is afraid" : r == 2 ? " is terrified" : " is scared";
			}
			if (In(a, "DOMMoodAshamed")) {
				const int r = Rank(a, "DOMMoodAshamed");
				return r == 1 ? " is ashamed" : r == 2 ? " is proud" : In(a, "DOMMoodInlove") ? " is insecure" : " seems ashamed";
			}
			if (In(a, "DOMMoodSad")) {
				const int r = Rank(a, "DOMMoodSad");
				return r == 1 ? " is sad" : r == 2 ? " is crushed" : In(a, "DOMMoodInlove") ? " is depressed" : " seems sad";
			}
			if (In(a, "DOMMoodShock")) {
				return " is shocked";
			}
			if (In(a, "DOMMoodBroken")) {
				return " is broken";
			}
			if (In(a, "DOMMoodLoyal")) {
				return " is loyal";
			}
			if (In(a, "DOMMoodInlove")) {
				return " is in love";
			}
			const int rank = RelationshipToPlayer(a);
			switch (rank) {
			case 3: return " really likes you";
			case 2: return " is a good friend";
			case 1: return " is a friend";
			case -1: return " is not very friendly";
			case -2: return " doesn't like you";
			case -3: return " hates you";
			default: return rank >= 4 ? " is in love with you" : rank <= -4 ? " hates your guts" : "";
			}
		}

		std::string Mood(RE::Actor* a)  // C 5391. Deviation: DOMPAH.GetMood is not asked.
		{
			if (a->IsChild()) {
				const int rank = RelationshipToPlayer(a);
				return rank >= 4 ? "charmed" : rank >= 2 ? "happy" : "ok";
			}
			if (In(a, "DOMMoodBroken")) {
				return "broken";
			}
			if (In(a, "DOMMoodHappy")) {
				const int r = Rank(a, "DOMMoodHappy");
				return r == 1 ? "fine" : r == 2 ? "happy" : "charmed";
			}
			if (In(a, "DOMMoodSad")) {
				return Rank(a, "DOMMoodSad") == 1 ? "sad" : "unhappy";
			}
			if (In(a, "DOMMoodShock")) {
				return "shocked";
			}
			if (In(a, "DOMMoodJustCaptured")) {
				return "being abducted";
			}
			if (In(a, "DOMMoodAshamed")) {
				const int r = Rank(a, "DOMMoodAshamed");
				return r == 1 ? "ashamed" : r == 2 ? "proud" : "insecure";
			}
			if (In(a, "DOMMoodAngry")) {
				const int r = Rank(a, "DOMMoodAngry");
				return r == 1 ? "angry" : r == 2 ? "defiant" : "jealous";
			}
			if (In(a, "DOMMoodAfraid")) {
				const int r = Rank(a, "DOMMoodAfraid");
				return r == 1 ? "afraid" : r == 2 ? "terrified" : "scared";
			}
			if (In(a, "DOMMoodInlove")) {
				return "in love";
			}
			if (In(a, "DOMMoodLoyal")) {
				return "loyal";
			}
			const int rank = RelationshipToPlayer(a);
			return rank == 3 ? "loyal" : rank > 3 ? "in love" : "ok";
		}

		std::string BasicInfo(RE::Actor* a_actor)  // C 3796
		{
			if (!a_actor) {
				a_actor = Player();
			}
			if (!a_actor) {
				return "";
			}
			const auto  race = RaceMessage(a_actor, false);
			const auto  mood = MoodMessage(a_actor);
			std::string msg = SlaveType(a_actor) + " " + Name(a_actor);
			if (!race.empty()) {
				msg += race;
				if (!mood.empty()) {
					msg += " and" + mood;
				}
			} else {
				msg += mood;
			}
			return msg + ".";
		}

		std::string MoodInfo(RE::Actor* a_actor)  // C 3819 DOMMoodInfo (the "mood info" spell)
		{
			auto* m = MindOf(a_actor);
			if (!m) {
				return "";
			}
			const auto p = [](float a_chance) { return std::to_string(static_cast<int>(a_chance * 100.0f)); };
			std::string msg = BasicInfo(a_actor) + " (" + p(m->GetMoodChance()) + "%)\n";
			msg += "Runaway " + p(m->GetChanceRunAway()) + " / Gang " + p(m->GetChanceRunAwayGang()) + " / Yell " + p(m->ChanceCallForHelp()) + "%\n";
			msg += "Angry " + p(m->GetChanceAngry()) + " / Defiant " + p(m->GetChanceDefiant()) + "%\n";
			msg += "Afraid " + p(m->GetChanceAfraid()) + " / Terrified " + p(m->GetChanceTerrified()) + " / Scared " + p(m->GetChanceScared()) + "%\n";
			msg += "Proud " + p(m->GetChanceProud()) + " / Ashamed " + p(m->GetChanceAshamed()) + "%\n";
			msg += "Crushed " + p(m->GetChanceCrushed()) + " / Sad " + p(m->GetChanceSad()) + "%\n";
			msg += "Shock " + p(m->GetChanceShock()) + " / Broken " + p(m->GetChanceBroken()) + "%\n";
			msg += "In-love " + p(m->GetChanceInlove()) + " / Loyal " + p(m->GetChanceLoyal()) + "%\n";
			msg += "Jealous " + p(m->GetChanceJealous()) + " / Depressed " + p(m->GetChanceDepressed()) + " / Insecure " + p(m->GetChanceInsecure()) + "%\n";
			msg += "Greed " + p(m->ChanceAngryForGreed()) + " / Unfairness " + p(m->ChanceAngryForUnfairness()) + " / Injustice " + p(m->ChanceAngryForInjustice()) + "%\n";
			msg += "Happy " + p(m->GetChanceHappy()) + " / Charmed " + p(m->GetChanceCharmed()) + "%\n";
			msg += "Respectful " + p(m->GetChanceRespectful()) + " / Fight " + p(m->GetChanceFightForPlayer()) + "%\n";
			return msg;
		}

		// --- the training report (C 4657-4804) ----------------------------------------------------------------------
		std::string TrainingMessage(RE::Actor* a_actor, const std::vector<float>& a_training)  // C 4723 GetTrainingMessage
		{
			std::string       msg = BasicInfo(a_actor);
			const std::string msgb = BehaviourMessage(a_actor);
			const std::string msgt = StatusMessage(a_actor);
			const auto*       base = a_actor->GetActorBase();
			const bool        male = base && base->GetSex() != RE::SEX::kFemale;
			if (!msgt.empty()) {
				if (!msgb.empty()) {
					if (msg.empty() || msg == "\n") {
						msg = Name(a_actor) + " is " + msgb + " and " + msgt + ".\n";
					} else {
						msg += std::string(male ? " He " : " She ") + msgb + " and " + msgt + ".\n";
					}
				}
			} else if (!msgb.empty()) {
				if (msg.empty() || msg == "\n") {
					msg = Name(a_actor) + " is " + msgb + ".\n";
				} else {
					msg += std::string(male ? " He " : " She ") + msgb + ".\n";
				}
			} else if (msg == "\n") {
				msg.clear();
			} else if (!msg.empty()) {
				msg += "\n";
			}
			int        n = static_cast<int>(a_training.size());
			const auto stats = static_cast<int>(Personality::Data::Get().trainingNames.size());  // DOMGenerator.GetNumberOfTrainingStats
			bool       feelings = false;
			if (n > stats) {
				n -= 6;
				feelings = true;
			}
			bool first = true;
			for (int i = 0; i < n;) {
				const int x = static_cast<int>(At(a_training, i));
				const int y = i < 6 ? static_cast<int>(At(a_training, i + 6)) : 0;
				const int z = i < 6 && feelings ? static_cast<int>(At(a_training, n + i)) : 0;
				if (y > 0) {
					if (first) {
						msg += "\n";
						first = false;
					}
					msg += TrainingName(i + 6) + ": " + std::to_string(y) + ".\n";
				} else if (x > 0 || (i == 0 && !feelings)) {
					first = false;
					msg += TrainingName(i) + ": " + std::to_string(x) + ".\n";
				} else if (z > 0 || i == 0) {
					if (first) {
						msg += "\n";
						first = false;
					}
					msg += "Feeling " + FeelingName(i) + ": " + std::to_string(z) + ".\n";
				}
				++i;
				if (i >= 6 && i < 12) {
					i = 12;
				}
			}
			if (!a_actor->IsChild()) {
				msg += DifficultyMessage(a_actor);
			}
			return msg;
		}

		std::string NpcTrainingMessage(RE::Actor* a_actor)  // C 4661
		{
			const bool feelings = !IsAnActorOrASlave(a_actor);
			if (!feelings && MindOf(a_actor)) {
				const auto& s = MindOf(a_actor)->TRAINING_Stats;
				return TrainingMessage(a_actor, { s.begin(), s.end() });
			}
			std::vector<float> t(feelings ? 34 : 28, 0.0f);
			for (int i = 0; i < 26; ++i) {
				if (i < 6 || i >= 18) {
					t[static_cast<std::size_t>(i)] = static_cast<float>(Pah::TrainingRank(a_actor, i));  // DOMPAH.Get<stat>FromFaction
				} else {
					auto* list = Forms::Get<RE::BGSListForm>("DOMListTrainingFactions");
					auto* form = list && static_cast<std::size_t>(i) < list->forms.size() ? list->forms[static_cast<std::uint32_t>(i)] : nullptr;
					auto* faction = form ? form->As<RE::TESFaction>() : nullptr;
					t[static_cast<std::size_t>(i)] = faction ? static_cast<float>(Registry::Rank(a_actor, faction)) : -2.0f;
				}
			}
			t[26] = static_cast<float>(DateInDays(a_actor, "DOMTraumaInDays", "DOMTraumaInMonths", "DOMTraumaInYears"));
			t[27] = static_cast<float>(DateInDays(a_actor, "DOMEnslavedInDays", "DOMEnslavedInMonths", "DOMEnslavedInYears"));
			if (feelings) {
				const auto f = Personality::GetNPCFeelings(a_actor);
				for (std::size_t i = 0; i < 6; ++i) {
					t[28 + i] = f[i];
				}
			}
			return TrainingMessage(a_actor, t);
		}

		// --- feelings / traits texts (C 5525-5627, Descriptions.json via the Diary tables) --------------------------
		int FeelBand(int a_stat)  // 08 16 34 50 66 84 92 -> 0..6, the love / npc2 rows above 100 -> 7..13
		{
			if (a_stat < 8) return 0;
			if (a_stat < 16) return 1;
			if (a_stat < 34) return 2;
			if (a_stat >= 200) return 13;
			if (a_stat >= 184) return 12;
			if (a_stat >= 166) return 11;
			if (a_stat >= 150) return 10;
			if (a_stat >= 134) return 9;
			if (a_stat >= 116) return 8;
			if (a_stat >= 108) return 7;
			if (a_stat >= 92) return 6;
			if (a_stat >= 84) return 5;
			if (a_stat >= 66) return 4;
			return 3;
		}

		std::string NpcFeelMessage(int a_feel, int a_stat)  // C 5525
		{
			const auto& d = Diary::detail::Data();
			const int   b = FeelBand(a_stat);
			return At(b < 7 ? d.npcs[b] : d.npc2[b - 7], a_feel);
		}

		std::string FeelMessage(int a_feel, int a_stat, const std::string& a_mstr)  // C 5557
		{
			const auto& d = Diary::detail::Data();
			const int   b = FeelBand(a_stat);
			return Replace(At(b < 7 ? d.feel[b] : d.love[b - 7], a_feel), "<MSTR>", a_mstr);
		}

		std::string TraitMessage(int a_trait, const std::vector<float>& t)  // C 5588
		{
			const auto& d = Diary::detail::Data();
			const auto  v = [&](int i) { return At(t, i); };
			if (a_trait == 0 && v(0) < 34 && v(1) < 34 && v(2) < 34 && v(3) < 34) {
				return "a psycho";
			}
			if (a_trait == 11 && v(0) < 34 && v(11) >= 66) {
				return "machiavellian";
			}
			const auto correl = [&](int a_index) { return a_index >= 0 ? v(a_index) >= 66 : v(-a_index) < 34; };
			if (v(a_trait) < 34) {
				if (correl(At(d.correlLc1, a_trait))) {
					return At(d.traitLc1, a_trait);
				}
				if (correl(At(d.correlLc2, a_trait))) {
					return At(d.traitLc2, a_trait);
				}
				return At(d.traitLow, a_trait);
			}
			if (v(a_trait) >= 66) {
				if (correl(At(d.correlHc1, a_trait))) {
					return At(d.traitHc1, a_trait);
				}
				if (correl(At(d.correlHc2, a_trait))) {
					return At(d.traitHc2, a_trait);
				}
				return At(d.traitHig, a_trait);
			}
			return "";
		}

		std::string Times(const std::string& a_header, int a_n, int a_type)  // DOM_Util DOMTimes*Message 544-569
		{
			if (a_n <= 0) {
				return "";
			}
			if (a_type == 1) {
				return a_n == 1 ? a_header + "one slave" : a_header + std::to_string(a_n) + " slaves";
			}
			if (a_type == 2) {
				return a_n == 1 ? a_header + "one other slave" : a_header + std::to_string(a_n) + " other slaves";
			}
			return a_n == 1 ? a_header + "once" : a_header + std::to_string(a_n) + " times";
		}

		std::string CounterMessage(int a_start, int a_stop, std::string a_sh, const std::vector<int>& a_values, int a_type)  // C 5982
		{
			const int n = static_cast<int>(a_values.size());
			if (a_stop <= 0) {
				a_stop = n;
			}
			const int   mid = (a_stop - a_start) / 2 + a_start;
			bool        didAnd = false;
			std::string out;
			for (int i = a_start; i < n && i < a_stop; ++i) {
				const int value = a_values[static_cast<std::size_t>(i)];
				if (value <= 0) {
					continue;
				}
				out += a_sh + Times(CounterName(i), value, a_type);
				if (!didAnd && i >= mid && a_sh == ", ") {
					a_sh = " and ";
					didAnd = true;
				} else {
					a_sh = ", ";
				}
			}
			return out.empty() ? "" : out + ".";
		}

		std::string ActorMoodMessage(RE::Actor* a_actor)  // C 5964
		{
			const std::string who = IsAPlayerSlave(a_actor) ? " and I am your slave. I am " : IsASlave(a_actor) ? " and I am a slave. I am " : " and I am a free person. I am ";
			std::string       msg = "My name is " + Name(a_actor) + who + Mood(a_actor) + ".";
			if (const int level = a_actor->GetLevel(); level > 1) {
				msg += "\n I am level " + std::to_string(level);
			}
			return msg;
		}

		std::string ActorStatsMessage(RE::Actor* a_actor)  // C 6091
		{
			std::string msg = "My name is " + Name(a_actor) + (IsASlave(a_actor) ? " and I am a slave. I am " : " and I am a free person. I am ") + Mood(a_actor) + ".\n\n";
			if (a_actor->IsChild()) {
				return msg;
			}
			const auto        c = TrainingCounters(a_actor);
			const std::vector<int> v(c.begin(), c.end() - 1);  // 34 counters
			msg += CounterMessage(0, 12, " I was ", v, 0);
			msg += CounterMessage(12, 16, " I had ", v, 0);
			msg += CounterMessage(20, 23, " I was ", v, 0);
			msg += CounterMessage(25, 32, " I saw you ", v, 1);
			msg += CounterMessage(32, -1, " I saw you ", v, 2);
			const int nchat = std::max(Rank(a_actor, "DOMNbChatFeelings"), 0) + std::max(Rank(a_actor, "DOMNbChatPersonality"), 0);
			// DoM bug, fixed: both lines ended in ".." (the sentence's own period and then ".\n", C 6130-6136)
			msg += nchat > 0 ? Times(" You showed interest in me ", nchat, 0) + ".\n" : std::string(" You never showed any interest in me as a person.\n");
			return msg;
		}

		// --- date in days (C 6141-6208) -------------------------------------------------------------------------------
		int DateInDaysF(RE::Actor* a_actor, RE::TESFaction* a_days, RE::TESFaction* a_months, RE::TESFaction* a_years)
		{
			if (!a_actor || !a_days || !Registry::In(a_actor, a_days)) {
				return -1;
			}
			int ndays = Registry::Rank(a_actor, a_days);
			if (a_months && Registry::In(a_actor, a_months)) {
				ndays += Registry::Rank(a_actor, a_months) * 30;
			}
			if (a_years && Registry::In(a_actor, a_years)) {
				ndays += Registry::Rank(a_actor, a_years) * 12 * 30;
			}
			return ndays;
		}

		void DateToFactions(RE::Actor* a_actor, RE::TESFaction* a_days, RE::TESFaction* a_months, RE::TESFaction* a_years, float a_value)  // C 6171
		{
			if (!a_actor || !a_days || !a_months || !a_years) {
				return;
			}
			int ndays = static_cast<int>(a_value);
			if (ndays < 0) {
				Util::RemoveFromFaction(a_actor, a_days);
				Util::RemoveFromFaction(a_actor, a_months);
				Util::RemoveFromFaction(a_actor, a_years);
				return;
			}
			if (ndays < 31) {
				Util::SetFactionRank(a_actor, a_days, ndays);
				Util::RemoveFromFaction(a_actor, a_months);
				Util::RemoveFromFaction(a_actor, a_years);
				return;
			}
			int nmonths = ndays / 30;
			ndays -= nmonths * 30;
			if (nmonths <= 12) {
				Util::SetFactionRank(a_actor, a_days, ndays);
				Util::SetFactionRank(a_actor, a_months, nmonths);
				Util::RemoveFromFaction(a_actor, a_years);
				return;
			}
			const int nyears = std::min(nmonths / 12, 127);
			nmonths = std::min(nmonths - nyears * 12, 127);
			// DoM bug, fixed: DoM subtracted the months and years from the days again (C 6196), though ndays is already
			// the rest below one month (the same fix as Mind.cpp's DateToFactions)
			Util::SetFactionRank(a_actor, a_days, std::min(ndays, 127));
			Util::SetFactionRank(a_actor, a_months, nmonths);
			Util::SetFactionRank(a_actor, a_years, nyears);
		}

		// --- the stats pages (C 6210-6310, 6382-6396) ------------------------------------------------------------------
		RE::TESFaction* TrainingFaction(int a_index)
		{
			auto* list = Forms::Get<RE::BGSListForm>("DOMListTrainingFactions");
			auto* form = list && a_index >= 0 && static_cast<std::size_t>(a_index) < list->forms.size() ? list->forms[static_cast<std::uint32_t>(a_index)] : nullptr;
			return form ? form->As<RE::TESFaction>() : nullptr;
		}

		std::string TrainingStatsMessage(RE::Actor* a_actor)  // C 6210
		{
			auto*       list = Forms::Get<RE::BGSListForm>("DOMListTrainingFactions");
			const int   n = list ? static_cast<int>(list->forms.size()) : 0;
			std::string msg = Util::FeelingsLine2(a_actor, TrainingName(0) + ": ", TrainingFaction(0), TrainingName(6) + ": ", TrainingFaction(6), true);
			for (int i = 1; i < 6 && i < n; ++i) {
				msg += Util::FeelingsLine2(a_actor, TrainingName(i) + ": ", TrainingFaction(i), TrainingName(i + 6) + ": ", TrainingFaction(i + 6), false);
			}
			int i = 12;
			for (; i < 26 && i < n; ++i) {
				msg += Util::FeelingsLine(a_actor, TrainingName(i) + ": ", TrainingFaction(i));
			}
			msg += Util::FeelingsLineInt(TrainingName(i) + ": ", DateInDays(a_actor, "DOMTraumaInDays", "DOMTraumaInMonths", "DOMTraumaInYears"));
			msg += Util::FeelingsLineInt(TrainingName(i + 1) + ": ", DateInDays(a_actor, "DOMEnslavedInDays", "DOMEnslavedInMonths", "DOMEnslavedInYears"));
			return msg;
		}

		std::string FeelingStatsMessage(RE::Actor* a_actor)  // C 6283
		{
			const auto  feels = Personality::GetNPCFeelings(a_actor);
			std::string msg;
			for (int i = 0; i < 6; ++i) {
				auto* faction = TrainingFaction(i);
				auto* love = TrainingFaction(i + 6);
				if (love && Registry::In(a_actor, love)) {
					msg += TrainingName(i + 6) + ": " + std::to_string(Registry::Rank(a_actor, love)) + ".\n";
				} else if (faction && Registry::In(a_actor, faction)) {
					msg += TrainingName(i) + ": " + std::to_string(Registry::Rank(a_actor, faction)) + ".\n";
				} else {
					msg += Pad(FeelinvName(i), 14, true) + " " + std::to_string(static_cast<int>(feels[static_cast<std::size_t>(i)])) + " " + Pad(FeelingName(i), 14, false) + ".\n";
				}
			}
			return msg;
		}

		std::string TraitsMessage(RE::Actor* a_actor, const std::vector<float>& a_traits)  // C 6382
		{
			const bool  child = a_actor && a_actor->IsChild();
			std::string msg;
			for (int i = 0; i < static_cast<int>(a_traits.size()); ++i) {
				// DoM bug, fixed: "!is_child || i != 8 || i != 9 || i != 12" is always true (C 6389): a child's
				// sensuality / submissivity lines are left out as the comment there says
				if (child && (i == 8 || i == 9)) {
					continue;
				}
				msg += Pad(Personality::TraitName(i), 14, false) + ": " + std::to_string(static_cast<int>(a_traits[static_cast<std::size_t>(i)])) + "\n";
			}
			return msg;
		}

		std::string KinkMessage(RE::Actor* a_actor, bool a_showHidden)  // C 6434
		{
			auto* m = MindOf(a_actor);
			if (!m) {
				return "";
			}
			const int n = m->GetNumberOfHiddenKinks();
			if (n <= 0) {
				return "";
			}
			const auto        who = Diary::detail::Find(a_actor, false);
			const std::string mstr = Diary::detail::OwnerTitleIfRespectful(who, m->IsRespectfulWritings());
			const int         k = m->GetNumberOfKnownKinks();
			const int         j = n - k;
			std::string       msg;
			if (j > 0 && j <= 2) {
				msg += " I might have a hidden kink or two.";
			} else if (j > 2) {
				msg += " I might have a few hidden kinks.";
			}
			if (a_showHidden) {
				msg += (n == 1 ? " My hidden kink is " : " My hidden kinks are ") + m->GetListOfHiddenKinks() + ".";
			}
			if (k > 0) {
				msg += " " + mstr + (k == 1 ? " knows my kink is " : " knows my kinks are ") + m->GetListOfKnownKinks() + ".";
			}
			const float teased = m->GetMaxTeasedLevel();
			const int   idx = teased > 5.0f ? m->GetMaxTeasedKink() : 0;
			if (idx > 0 && idx < 127) {
				const char* how = teased > 50.0f ? " driving me crazy with " : teased > 40.0f ? " exciting me with " : teased > 30.0f ? " turning me on with " :
				                  teased > 20.0f                            ? " triggering me with " :
				                                                              " teasing me with ";
				msg += " " + mstr + " " + Diary::detail::OwnerBeVerb(who) + how + Personality::Data::KinkNameByIndex(idx, m->actorSex) + ".";
			}
			return msg;
		}

		std::string FriendMessage(RE::Actor* a_actor)  // C 6487 (the friends of DOM_Actor, ActorAlias)
		{
			const auto* s = a_actor ? ActorAlias::Find(a_actor) : nullptr;
			if (!s) {
				return "";
			}
			// GetBestFriend (A): the strongest of strength >= 0.84 among friends (type 0, 5, 8, > 10)
			int   best = -1;
			float level = 0.0f;
			int   plain = 0;
			for (int i = 0; i < 16; ++i) {
				const auto f = static_cast<std::size_t>(i);
				if (!s->friends[f] || !ActorAlias::ActorOf(s->friends[f])) {
					continue;
				}
				const int type = s->friendT[f];
				plain += type == 0 ? 1 : 0;
				if ((type == 0 || type == 5 || type == 8 || type > 10) && s->friendX[f] > level && s->friendX[f] >= 0.84f) {
					level = s->friendX[f];
					best = i;
				}
			}
			std::string msg;
			if (best >= 0) {
				msg += " " + Name(ActorAlias::ActorOf(s->friends[static_cast<std::size_t>(best)])) + (plain > 1 ? " is my best friend." : " is my only friend.");
			}
			std::string pct = " I am friends with ";
			bool        any = false;
			for (int i = 0; i < 16; ++i) {
				const auto f = static_cast<std::size_t>(i);
				auto*      other = s->friends[f] ? ActorAlias::ActorOf(s->friends[f]) : nullptr;
				if (other && i != best && s->friendT[f] == 0) {
					msg += pct + Name(other);
					pct = ", ";
					any = true;
				}
			}
			if (any) {
				msg += ".";
			}
			pct = " ";
			any = false;
			const auto& d = Diary::detail::Data();
			for (int i = 0; i < 16; ++i) {
				const auto f = static_cast<std::size_t>(i);
				auto*      other = s->friends[f] ? ActorAlias::ActorOf(s->friends[f]) : nullptr;
				const int  rel = s->friendT[f];
				if (!other || rel == 0) {
					continue;
				}
				const auto* base = other->GetActorBase();
				const auto& names = base && base->GetSex() == RE::SEX::kFemale ? d.femaleRelation : d.maleRelation;  // DOM_Generator.GetFriendshipString 4030
				const auto  type = names.empty() ? std::string{} : names[static_cast<std::size_t>(std::min<int>(rel, static_cast<int>(names.size()) - 1))];
				msg += pct + Name(other) + " is my " + type;
				pct = ", ";
				any = true;
			}
			if (any) {
				msg += ".";
			}
			return msg;
		}

		std::string TraitsVerbose(const std::vector<float>& a_traits)  // C 6740
		{
			std::string msg = "I am", pct = " ";
			int         nb = 0;
			for (int i = 0; i < 12; ++i) {
				if (i == 8 || i == 9) {
					continue;  // not sensual and submissive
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

		std::string MainModifiers(const std::vector<float>& a_mods, const std::vector<float>& a_inv, float a_max, float a_min, std::string a_pct)  // C 6772
		{
			const auto& data = Personality::Data::Get();
			std::string msg;
			int         nb = 0;
			const auto  scan = [&](const std::vector<float>& a_list, const std::vector<std::string>& a_names) {
                for (int i = 0; i < static_cast<int>(a_list.size()) && i < 36; i += 7) {  // one per HEXACO trait
                    const auto name = At(a_names, i);
                    const float stat = a_list[static_cast<std::size_t>(i)];
                    if (!name.empty() && stat >= a_min && stat < a_max) {
                        msg += a_pct + name;
                        a_pct = ", ";
                        if (++nb == 4) {
                            a_pct = " but also to ";
                        }
                    }
                }
			};
			scan(a_mods, data.modifierNames);
			scan(a_inv, data.invmodNames);
			return nb > 0 ? msg + "." : msg;
		}

		std::string SexModifiers(const std::vector<float>& a_mods, const std::vector<float>&, float a_max, float a_min, std::string a_pct)  // C 6818
		{
			const auto& names = Personality::Data::Get().modifierNames;
			std::string msg;
			int         nb = 0;
			for (int i = 35; i < static_cast<int>(a_mods.size()) && i <= 39; ++i) {
				if (i == 37) {
					continue;
				}
				const auto  name = At(names, i);
				const float stat = a_mods[static_cast<std::size_t>(i)];
				if (!name.empty() && stat >= a_min && stat < a_max) {
					msg += a_pct + name;
					a_pct = ", ";
					if (++nb == 4) {
						a_pct = " but also to ";
					}
				}
			}
			return msg;
		}

		std::string Grade(float a_stat, const std::string& a_pct, std::array<std::string, 6> a_lines)
		{
			// > 2, > 1, >= 0.66, < 0.08, < 0.16, < 0.34 (C 6908-7050)
			const int k = a_stat > 2.0f ? 0 : a_stat > 1.0f ? 1 : a_stat >= 0.66f ? 2 : a_stat < 0.08f ? 3 : a_stat < 0.16f ? 4 : a_stat < 0.34f ? 5 : -1;
			return k < 0 ? std::string{} : a_pct + a_lines[static_cast<std::size_t>(k)];
		}

		std::string TraitsSlaveMessage(RE::Actor* a_actor, const std::vector<float>& a_traits)  // C 6844
		{
			if (!a_actor || a_actor->IsChild()) {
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
			if (nb > 0) {
				msg += ".";
			}
			const auto  mods = Modifiers(a_actor, a_traits, false);
			const auto  inv = Modifiers(a_actor, a_traits, true);
			std::string mod = MainModifiers(mods, inv, 1000000.0f, 2.0f, " I am extremely sensitive to ");
			mod += MainModifiers(mods, inv, 2.0f, 1.0f, " I am very sensitive to ");
			mod += MainModifiers(mods, inv, 1.0f, 0.66f, " I am sensitive to ");
			if (mod.empty()) {
				pct.clear();
			} else {
				msg += mod;
				pct = ", but";
			}
			msg += MainModifiers(mods, inv, 0.34f, 0.16f, pct + " I am unresponsive to ");
			msg += MainModifiers(mods, inv, 0.16f, 0.08f, " I am resistant to ");
			msg += MainModifiers(mods, inv, 0.08f, -1.0f, " I am impervious to ");
			pct = msg.empty() ? "" : " ";
			const auto& names = Personality::Data::Get().modifierNames;
			const auto& inames = Personality::Data::Get().invmodNames;
			if (mods.size() > 43) {
				const auto n = [&](int i) { return At(names, i); };
				msg += Grade(mods[20], pct, { "I love to " + n(20) + ".", "I learn fast to " + n(20) + ".", "I am not against posing.", "I hate to " + n(20) + ".",
												"I am against posing.", "I prefer not to " + n(20) + "." });
				msg += Grade(mods[27], pct, { "I am an excellent " + n(27) + ".", "I am a good " + n(27) + ".", "I could be a " + n(27) + ".", "I hate cleaning and stuff.",
												"I am messy with cleaning.", "I am always late with cleaning." });
				msg += Grade(mods[37], pct, { "I am a born " + n(37) + ".", "I am a very good " + n(37) + ".", "I am a good " + n(37) + ".", "I am a very bad " + n(37) + ".",
												"I am not a " + n(37) + ".", "I am not a very good " + n(37) + "." });
				msg += Grade(mods[43], pct, { "I am learning extremely fast in " + n(43) + ".", "I am learning very fast in " + n(43) + ".",
												"I am learning fast in " + n(43) + ".", "I am extremely hesitant in " + n(43) + ".", "I am hesitant in " + n(43) + ".",
												"I am kind of hesitant in " + n(43) + "." });
				const auto in5 = At(inames, 5);
				msg += Grade(At(inv, 5), pct, { "I am excellent at " + in5 + ".", "I am very good at " + in5 + ".", "I am good at " + in5 + " others.",
												  "I am extremely bad at " + in5 + " others.", "I am bad at " + in5 + " others.", "I am not good at " + in5 + " others." });
				msg += Grade(mods[13], pct, { "I am a born " + n(13) + ".", "I am very good at revealing others sensuality.", "I am a good sex teacher.",
												"I am extremely uncomfortable with sex.", "I am bad at sex.", "I am not very good with my body." });
				const auto in23 = At(inames, 23);
				msg += Grade(At(inv, 23), pct, { "I am a born stalker.", "I am very good at " + in23 + ".", "I am good at " + in23 + " people.",
												   "I am extremely uncomfortable looking at someone in the eyes.", "I wish I could be more confident.",
												   "I am not very confident." });
				msg += Grade(mods[40], pct, { "I could be a " + n(40) + ".", "I am very good at managing slaves.", "I wish I could invest in the slave trade.",
												"I believe all beings should be free.", "I hope the slave trade will stop.", "I don't think people should be enslaved." });
				msg += Grade(mods[41], pct, { "I have deceived more people than I can count.", "I am very good at making people love me.", "I am good at pleasing people.",
												"I never lied once in my life.", "I can't stand lies.", "Just don't ask me to lie for you." });
				pct = msg.empty() ? "" : " ";
			}
			// DoM bug, fixed: the last three bands were appended without their " sex." and the band texts started with
			// a doubled space (C 7067-7105)
			for (const auto& [max, min, text] : { std::tuple{ 1000000.0f, 2.0f, "I am extremely sensitive to " }, std::tuple{ 2.0f, 1.0f, "I am very sensitive to " },
					 std::tuple{ 1.0f, 0.66f, "I am responsive to " }, std::tuple{ 0.34f, 0.16f, "I am not very sensitive to " },
					 std::tuple{ 0.16f, 0.08f, "I am unresponsive to " }, std::tuple{ 0.08f, -1.0f, "I am oblivious to " } }) {
				const auto part = SexModifiers(mods, inv, max, min, pct + text);
				if (!part.empty()) {
					msg += part + " sex.";
					pct = " ";
				}
			}
			return msg;
		}

		std::vector<float> FloatsArg(C& c, std::size_t a_index) { return c.Arg<std::vector<float>>(a_index); }
	}

	void DefineInfo()
	{
		const auto Co = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Core", a_fn, std::move(a_handler)); };

		// --- the info spells and their pieces (C 3796-3840, 4657-4804) ---------------------------------------------
		Co("DOMBasicInfo", [](C& c) { c.Return(BasicInfo(c.Arg<RE::Actor*>(0))); });
		Co("DOMMoodInfo", [](C& c) { c.Return(MoodInfo(ScriptActor(c, 0))); });  // DOMMoodInfoEffect
		Co("DOMTrainingMessage", [](C& c) {  // DOMTrainingInfoEffectScript: the captive's TRAINING_Stats
			auto* actor = ScriptActor(c, 0);
			auto* m = MindOf(actor);
			c.Return(m ? TrainingMessage(actor, { m->TRAINING_Stats.begin(), m->TRAINING_Stats.end() }) : (actor ? NpcTrainingMessage(actor) : std::string{}));
		});
		Co("NPCTrainingMessage", [](C& c) {
			auto* actor = c.Arg<RE::Actor*>(0);
			c.Return(actor ? NpcTrainingMessage(actor) : std::string{});
		});
		Co("GetTrainingMessage", [](C& c) {
			auto* actor = c.Arg<RE::Actor*>(0);
			c.Return(actor ? TrainingMessage(actor, FloatsArg(c, 1)) : std::string{});
		});

		// --- personality (C 3884, 4806-5143) --------------------------------------------------------------------------
		Co("GetPersonalityIndexNPC", [](C& c) {
			auto* actor = c.Arg<RE::Actor*>(0);
			c.Return(static_cast<std::int32_t>(actor ? PersonalityIndex(Traits(actor)) : 0));
		});
		Co("GetDifficultyLevel", [](C& c) { c.Return(static_cast<std::int32_t>(DifficultyLevel(c.Arg<float>(0)))); });
		Co("GetPersonalityTraitPrism", [](C& c) { c.Return(static_cast<std::int32_t>(Prism(c.Arg<std::int32_t>(0)))); });
		Co("GetLowLowestTrait", [](C& c) { c.Return(static_cast<std::int32_t>(Extreme(FloatsArg(c, 0), false, false))); });
		Co("GetLowHighestTrait", [](C& c) { c.Return(static_cast<std::int32_t>(Extreme(FloatsArg(c, 0), true, false))); });
		Co("GetHighHighestTrait", [](C& c) { c.Return(static_cast<std::int32_t>(Extreme(FloatsArg(c, 0), false, true))); });
		Co("GetHighLowestTrait", [](C& c) { c.Return(static_cast<std::int32_t>(Extreme(FloatsArg(c, 0), true, true))); });
		Co("GetPersonalityLowHigh", [](C& c) { c.Return(static_cast<std::int32_t>(LowHigh(c.Arg<std::int32_t>(0)))); });
		Co("GetPersonalityHighLow", [](C& c) { c.Return(static_cast<std::int32_t>(HighLow(c.Arg<std::int32_t>(0)))); });
		Co("GetPersonalityLowLow", [](C& c) { c.Return(static_cast<std::int32_t>(LowLow(c.Arg<std::int32_t>(0)))); });
		Co("GetPersonalityHighHigh", [](C& c) { c.Return(static_cast<std::int32_t>(HighHigh(c.Arg<std::int32_t>(0)))); });
		Co("GetPersonalitySums", [](C& c) { c.Return(static_cast<std::int32_t>(Sums(c.Arg<float>(0), c.Arg<float>(1)))); });
		Co("GetPersonalityType", [](C& c) { c.Return(PersonalityType(c.Arg<std::int32_t>(0))); });
		Co("GetTrainingDifficulty", [](C& c) { c.Return(Difficulty(c.Arg<float>(0))); });
		Co("GetSlaverProficiency", [](C& c) { c.Return(Proficiency(c.Arg<float>(0))); });
		Co("DifficultyMessage", [](C& c) {
			auto* actor = c.Arg<RE::Actor*>(0);
			c.Return(actor ? DifficultyMessage(actor) : std::string{});
		});

		// --- status, behaviour, race, mood lines (C 5146-5473) --------------------------------------------------------
		Co("GetStatusMessage", [](C& c) {
			auto* actor = c.Arg<RE::Actor*>(0);
			c.Return(actor ? StatusMessage(actor) : std::string{});
		});
		Co("GetBehaviourMessage", [](C& c) {
			auto* actor = c.Arg<RE::Actor*>(0);
			c.Return(actor ? BehaviourMessage(actor) : std::string{});
		});
		Co("GetRaceMessageFirstPerson", [](C& c) { c.Return(RaceMessage(c.Arg<RE::Actor*>(0), true)); });
		Co("GetRaceMessageThirdPerson", [](C& c) { c.Return(RaceMessage(c.Arg<RE::Actor*>(0), false)); });
		Co("GetMoodMessage", [](C& c) {
			auto* actor = c.Arg<RE::Actor*>(0);
			c.Return(actor ? MoodMessage(actor) : std::string{});
		});
		Co("GetMood", [](C& c) {
			auto* actor = c.Arg<RE::Actor*>(0);
			c.Return(actor ? Mood(actor) : std::string{ "ok" });
		});

		// --- feelings and traits texts (C 5525-5672) -------------------------------------------------------------------
		Co("GetNPCFeelMessage", [](C& c) { c.Return(NpcFeelMessage(c.Arg<std::int32_t>(0), c.Arg<std::int32_t>(1))); });
		Co("GetFeelMessage", [](C& c) { c.Return(FeelMessage(c.Arg<std::int32_t>(0), c.Arg<std::int32_t>(1), c.Arg<std::string>(2))); });
		Co("GetTraitMessage", [](C& c) { c.Return(TraitMessage(c.Arg<std::int32_t>(0), FloatsArg(c, 1))); });
		// C 5629: DOM_Generator filled DOM_Core's text tables from Descriptions.json; here the Diary module reads them
		// once at data load (Diary.cpp LoadTables), so a call has nothing to fill
		Co("SetStrMessagesFromFile", [](C&) {});

		// --- counters and stats pages (C 5964-6396) --------------------------------------------------------------------
		Co("ActorMoodMessage", [](C& c) {
			auto* actor = c.Arg<RE::Actor*>(0);
			c.Return(actor ? ActorMoodMessage(actor) : std::string{});
		});
		Co("DOMTrainingCounterMessage", [](C& c) {
			c.Return(CounterMessage(c.Arg<std::int32_t>(1), c.Arg<std::int32_t>(2), c.Arg<std::string>(3), c.Arg<std::vector<std::int32_t>>(4), c.Arg<std::int32_t>(5)));
		});
		Co("ActorStatsMessage", [](C& c) {
			auto* actor = c.Arg<RE::Actor*>(0);
			c.Return(actor ? ActorStatsMessage(actor) : std::string{});
		});
		Co("GetEnslavedInDaysFromFactions", [](C& c) {
			c.Return(static_cast<std::int32_t>(DateInDays(c.Arg<RE::Actor*>(0), "DOMEnslavedInDays", "DOMEnslavedInMonths", "DOMEnslavedInYears")));
		});
		Co("GetTraumaInDaysFromFactions", [](C& c) {
			c.Return(static_cast<std::int32_t>(DateInDays(c.Arg<RE::Actor*>(0), "DOMTraumaInDays", "DOMTraumaInMonths", "DOMTraumaInYears")));
		});
		Co("GetDateInDaysFromFactions", [](C& c) {
			c.Return(static_cast<std::int32_t>(DateInDaysF(c.Arg<RE::Actor*>(0), c.Arg<RE::TESFaction*>(1), c.Arg<RE::TESFaction*>(2), c.Arg<RE::TESFaction*>(3))));
		});
		Co("SetFactionsTraumaInDays", [](C& c) {
			auto* actor = c.Arg<RE::Actor*>(0);
			if (auto* m = MindOf(actor)) {
				m->core_SetFactionsTraumaInDays(c.Arg<float>(1));
				return;
			}
			DateToFactions(actor, Fac("DOMTraumaInDays"), Fac("DOMTraumaInMonths"), Fac("DOMTraumaInYears"), c.Arg<float>(1));
		});
		Co("SetFactionsEnslavedInDays", [](C& c) {
			auto* actor = c.Arg<RE::Actor*>(0);
			if (auto* m = MindOf(actor)) {
				m->core_SetFactionsEnslavedInDays(c.Arg<float>(1));
				return;
			}
			DateToFactions(actor, Fac("DOMEnslavedInDays"), Fac("DOMEnslavedInMonths"), Fac("DOMEnslavedInYears"), c.Arg<float>(1));
		});
		Co("SetDateInDaysToFactions", [](C& c) {
			DateToFactions(c.Arg<RE::Actor*>(0), c.Arg<RE::TESFaction*>(1), c.Arg<RE::TESFaction*>(2), c.Arg<RE::TESFaction*>(3), c.Arg<float>(4));
		});
		Co("DOMTrainingStatsMessage", [](C& c) {
			auto* actor = c.Arg<RE::Actor*>(0);
			if (!actor) {
				actor = Player();
			}
			c.Return(actor ? TrainingStatsMessage(actor) : std::string{});
		});
		Co("DOMFeelingStatsMessage", [](C& c) {
			auto* actor = c.Arg<RE::Actor*>(0);
			if (!actor) {
				actor = Player();
			}
			c.Return(actor ? FeelingStatsMessage(actor) : std::string{});
		});
		Co("GetTraitsMessage", [](C& c) { c.Return(TraitsMessage(c.Arg<RE::Actor*>(0), FloatsArg(c, 1))); });
		Co("GetKinkMessage", [](C& c) { c.Return(KinkMessage(ScriptActor(c, 0), c.Arg<bool>(1))); });
		Co("GetFriendMessage", [](C& c) { c.Return(FriendMessage(ScriptActor(c, 0))); });
		Co("TraitsVerboseMessage", [](C& c) { c.Return(TraitsVerbose(FloatsArg(c, 0))); });
		Co("CheckMainModifiersToString", [](C& c) {
			c.Return(MainModifiers(FloatsArg(c, 0), FloatsArg(c, 1), c.Arg<float>(2), c.Arg<float>(3), c.Arg<std::string>(4)));
		});
		Co("CheckSexModifiersToString", [](C& c) {
			c.Return(SexModifiers(FloatsArg(c, 0), FloatsArg(c, 1), c.Arg<float>(2), c.Arg<float>(3), c.Arg<std::string>(4)));
		});
		Co("TraitsSlaveMessage", [](C& c) { c.Return(TraitsSlaveMessage(c.Arg<RE::Actor*>(0), FloatsArg(c, 1))); });

		// --- notifications (C 7109-7196) -----------------------------------------------------------------------------
		for (const auto& [fn, level] : { std::pair{ "SendNotificationFriends", 0 }, std::pair{ "SendNotificationAction", 1 }, std::pair{ "SendNotificationEmotion", 2 },
				 std::pair{ "SendNotificationAbuse", 3 }, std::pair{ "SendNotificationOrder", 4 }, std::pair{ "SendNotification", 5 } }) {
			const int l = level;
			Co(fn, [l](C& c) { Notification(l, c.Arg<std::string>(1), c.Arg<bool>(3)); });
		}
		Co("DisplayMessage", [](C& c) {  // C 7187. Deviation: the HUD line instead of DoM's message widget
			const auto msg = c.Arg<std::string>(1);
			if (!msg.empty()) {
				Hud(msg);
			}
		});
		// C 7202-7552: the layout of DoM's 20 message widgets (anchors, sections, positions). This plugin draws no
		// message widget - every DOM_Core message goes to the HUD line above - so there is nothing to lay out.
		for (const char* name : { "InitMessageWidgets", "ClearWidgetSections", "FindWidget", "UpdateAllWidgetPositions", "UpdateWidgetPosition", "GetReferencePos",
				 "GetOffsetPos" }) {
			Shim::Quiet("DOM_Core", name);
		}
	}
}
