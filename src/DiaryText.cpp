#include "DiaryState.h"

#include "MindState.h"
#include "Personality.h"
#include "Registry.h"

// The texts of Diary of Mine 8.5.6f DOM_Diary: what a captive writes about each memory (SetTextSlave* 4003-7775) and
// the player's ledger (2353-3545). Line numbers: DOM_Diary.psc. The texts are DoM's own; a sentence DoM garbled (a
// missing space, a doubled space, a typo, a word in the wrong person) is written correctly, and every bug of the
// logic is commented "DoM bug, fixed".
namespace CoD::Diary::detail
{
	namespace
	{
		std::string Player() { return Name(RE::PlayerCharacter::GetSingleton()); }

		std::string Cap(std::string a_text)
		{
			if (!a_text.empty()) {
				a_text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(a_text[0])));
			}
			return a_text;
		}

		std::string Trim(std::string a_text)
		{
			const auto b = a_text.find_first_not_of(' ');
			return b == std::string::npos ? std::string{} : a_text.substr(b);
		}

		bool Has(std::string_view a_text, std::string_view a_part) { return a_text.find(a_part) != std::string_view::npos; }

		int ParseInt(const std::string& a_text)
		{
			try {
				return static_cast<int>(std::stof(a_text));
			} catch (...) {
				return 0;
			}
		}

		// ", twice" / ", three times" / ", many times" (repeated in every SetTextSlave*)
		std::string Times(int a_ntimes)
		{
			if (a_ntimes > 3) {
				return ", many times";
			}
			if (a_ntimes > 2) {
				return ", three times";
			}
			return a_ntimes > 1 ? ", twice" : "";
		}

		// GetMoodSlaveText 7764. DoM bug, fixed: the defiant and crushed texts started with a space, so every caller
		// (" It " + text) wrote a double space.
		std::string MoodText(const Who& a_who, int a_mood)
		{
			switch (a_mood) {
			case 1:
				return "made me feel so helpless";
			case 18:
				return "made me feel even more defiant";
			case 19:
				return "made me feel like my world was crumbling";
			case 20:
				return "really annoyed me, how dare " + OwnerPronoun(a_who);
			default:
				return "made me so " + MoodStatus(a_mood);
			}
		}

		// the current and the previous memory, as every SetTextSlave* reads them first
		struct Ctx
		{
			Who&        w;
			Memory&     m;
			Entry&      e;
			int         idx;
			int         prev_mood{ 0 }, prev_level{ 0 };
			std::string prev_type, prev_reason, prev2_type;
		};

		Ctx Prologue(Who& a_who, int a_idx)
		{
			auto& m = *a_who.mem;
			Ctx   c{ a_who, m, m.entries[static_cast<std::size_t>(a_idx)], a_idx };
			if (a_idx == 0) {
				c.prev_mood = m.capture_mood;
				c.prev_level = 0;
				c.prev_type = m.capture_type;
				c.prev_reason = "capture";
				c.prev2_type = "nothing";
			} else {
				const auto& p = m.entries[static_cast<std::size_t>(a_idx - 1)];
				c.prev_mood = p.mood;
				c.prev_level = p.level;
				c.prev_type = p.type;
				c.prev_reason = p.reason;
				c.prev2_type = a_idx > 1 ? m.entries[static_cast<std::size_t>(a_idx - 2)].type : "nothing";
			}
			return c;
		}

		bool MoodChanged(const Ctx& c) { return c.e.mood != 10 && c.e.mood != 11 && c.e.mood > 1 && c.e.mood != c.prev_mood; }

		// StartTextSlaveAbuse 4080: the opening of a memory (when, where); true = the next words start a sentence
		bool Start(Ctx& c, bool a_aggressive)
		{
			auto&       m = c.m;
			const auto& e = c.e;
			const int   idx = c.idx;
			const float prevTime = idx == 0 ? m.capture_time : m.entries[static_cast<std::size_t>(idx - 1)].time;
			const auto& prevLoc = idx == 0 ? m.capture_location : m.entries[static_cast<std::size_t>(idx - 1)].loc;
			std::string txt;
			// DoM bug, fixed: GetDifferenceTimeString(prev_time, time) measured from the later to the earlier moment,
			// a negative time - every memory began "Immediately after". The time since the previous memory is used.
			if (idx == 0) {
				c.e.txt = DifferenceTimeString(e.time, prevTime) + " while we were in " + e.loc;
				return false;
			}
			const bool sameDay = (e.time - prevTime) < 1.0f;
			const bool sameLoc = prevLoc == e.loc;
			bool       nextCaps = true;
			const int  r = idx % 10;
			if ((e.mood > 8 && e.mood < 18) || e.respectful || !IsSlave(c.w)) {
				const auto t = OwnerTitleIfRespectful(c.w, e.respectful);
				static constexpr const char* kAngry[10] = { "Today %s came angrily to me.", "%s was not happy today.", "Today %s confronted me.",
					"%s came up to me with a displeased expression.", "%s addressed me in a stern manner.", "%s approached me with dissatisfaction.",
					"%s engaged me with a critical tone.", "%s confronted me angrily today.", "Today %s lashed out at me.", "%s approached me, seething with anger." };
				static constexpr const char* kCalm[10] = { "", "%s came to me today.", "%s came to see me.", "%s approached me today.", "%s reached out to me.",
					"%s sought me out today.", "Today %s came to talk to me.", "%s came up to me today.", "Today %s came my way.", "Today %s addressed me directly." };
				const std::string pattern = a_aggressive ? kAngry[r] : kCalm[r];
				if (pattern.empty()) {
					txt = "Today";
					nextCaps = false;
				} else {
					const auto at = pattern.find("%s");
					txt = Cap(pattern.substr(0, at) + t + pattern.substr(at + 2));
				}
				if (nextCaps && !sameDay) {
					txt += " It was on " + GameTimeToString(e.time);
					nextCaps = false;
				}
			} else {
				static constexpr const char* kDespair[10] = { "", "No! It started again! This is a nightmare!", "Someone has to come and rescue me! Please!",
					"I can't take it anymore...", "Not again! Why is this happening to me?", "How can this be possible!", "This will never end...",
					"Just when I thought there was still hope.", "Am I in hell already?", "No, no, no, no! This can't be happening again!" };
				if (r == 0) {
					txt = "Today";
					nextCaps = false;
				} else {
					txt = kDespair[r];
					if (!sameDay) {
						txt += (r == 1 || r == 3 || r == 5) ? " " + DifferenceTimeString(e.time, prevTime) : " On " + GameTimeToString(e.time);
						nextCaps = false;
					}
				}
			}
			if (!sameLoc) {
				txt += nextCaps ? " While we were in " + e.loc : ", while we were in " + e.loc;
				nextCaps = false;
			}
			c.e.txt = txt;
			return nextCaps;
		}

		// TitleTextSlaveAbuse 4228: who did it. DoM bug, fixed: a respectful title ignored has_comma (", Master" after
		// "by"); the title always starts with a space here and the callers no longer add one.
		std::string Title(const Ctx& c, bool a_caps, bool a_comma)
		{
			const int mood = c.e.mood;
			if ((mood > 8 && mood < 18) || c.e.respectful) {
				return (a_caps || !a_comma ? " " : ", ") + OwnerTitle(c.w);
			}
			static constexpr const char* kAdj[6] = { "", "crazy ", "horrible ", "disgusting ", "furious ", "mad " };
			const std::string adj = c.idx == 0 ? "" : kAdj[c.idx % 6];
			const std::string neutral = OwnerNeutralName(c.w);
			const std::string txt = adj + neutral;
			const bool        plural = neutral == "persons";
			if (a_caps) {
				return (plural ? " These " : " This ") + txt;
			}
			return (a_comma ? ", " : " ") + std::string(plural ? "these " : "this ") + txt;
		}

		std::string Opening(Ctx& c, bool a_aggressive)  // StartTextSlaveAbuse + TitleTextSlaveAbuse(has_comma = true)
		{
			const bool caps = Start(c, a_aggressive);
			return c.e.txt + Title(c, caps, true);
		}

		// the closing of scold / punishment / rape / sex / capture (" It made me so ...", ", it made me ...")
		void Ending(Ctx& c, std::string& txt, std::string punc, bool a_angryMore, const char* a_angryWords = " made me even more ")
		{
			const int mood = c.e.mood;
			if (MoodChanged(c)) {
				if (a_angryMore && (mood == 2 || mood == 18 || mood == 17) && c.e.reason == "being angry") {  // angry, defiant, jealous
					txt += punc + a_angryWords + MoodStatus(mood);
				} else {
					txt += punc + " " + MoodText(c.w, mood);
				}
			} else if (c.e.level != c.prev_level) {
				txt += punc + " made me feel completely " + TrainingStatusName(c.e.level);
			} else if (punc == ", it") {
				txt += ".";
				punc.clear();
			} else {
				punc.clear();
			}
			if (!punc.empty()) {
				txt += ".";
			}
		}

		// " It made me so ..." / " I felt completely ..." as a new sentence
		void EndingSentence(const Ctx& c, std::string& txt)
		{
			if (MoodChanged(c)) {
				txt += " It " + MoodText(c.w, c.e.mood) + ".";
			} else if (c.e.level != c.prev_level) {
				txt += " I felt completely " + TrainingStatusName(c.e.level) + ".";
			}
		}

		// ", and it made me so ..." / ", and I felt completely ..." / "!"
		void EndingAnd(const Ctx& c, std::string& txt, const char* a_felt = ", and I felt completely ")
		{
			if (MoodChanged(c)) {
				txt += ", and it " + MoodText(c.w, c.e.mood) + ".";
			} else if (c.e.level != c.prev_level) {
				txt += a_felt + TrainingStatusName(c.e.level) + ".";
			} else {
				txt += "!";
			}
		}

		// "... for <reason>." / "... because I <reason>." (scold, punishment, rape)
		std::string ReasonTail(const Ctx& c, const std::string& a_none)
		{
			const auto& reason = c.e.reason;
			if (reason == "no reason" || reason.empty()) {
				return a_none;
			}
			const std::string said = " or so " + OwnerPronoun(c.w) + " said.";
			if (Has(reason, "didnt")) {
				return " because I " + reason + (c.idx == 0 ? said : ".");
			}
			return " for " + reason + (c.idx == 0 ? said : ".");
		}

		const char* Verb10(int a_idx)
		{
			static constexpr const char* kVerb[10] = { " proceeded to ", " started to ", " decided to ", " was determined to ", " began to ",
				" wanted to make a point and tried to ", " came to me with a weird grin on %s face and started to ", " thought it would be funny to ",
				" tried to break me and proceeded to ", " unleashed %s anger on me and began to " };
			return kVerb[a_idx % 10];
		}

		std::string Verb(const Ctx& c)
		{
			std::string v = Verb10(c.idx);
			if (const auto at = v.find("%s"); at != std::string::npos) {
				v = v.substr(0, at) + OwnerPossessive(c.w) + v.substr(at + 2);
			}
			return v;
		}

		std::string RaceName(RE::Actor* a_actor)
		{
			auto*       base = a_actor ? a_actor->GetActorBase() : nullptr;
			const auto* race = base ? base->GetRace() : nullptr;
			const char* name = race ? race->GetFullName() : nullptr;
			return name ? name : "";
		}

		// ======================================================================================= the memories

		void NewCapture(Ctx& c)  // 4275
		{
			const int   mood = c.e.mood;
			// DoM bug, fixed: "Today " + title with a comma wrote "Today , Master decided"
			std::string txt = "Today" + Title(c, false, false) + " decided to enslave me";
			txt += c.m.capture_ntimes > 1 ? " again!" : " after all I did for " + OwnerObjective(c.w) + "!";
			if (mood == 2 || mood == 18) {
				txt += " I swear I am going to kill " + OwnerObjective(c.w) + ". I just need to find a weapon.";
			} else if (mood == 6 || mood == 20) {
				txt += " I am not a merchandise, this " + OwnerBadName(c.w) + " will pay for this!";
			} else if (mood == 7 || mood == 19) {
				txt += " This can't be true, I don't think I can stand anymore abuse from " + OwnerDemonstrative(c.w) + " " + OwnerBadName(c.w) + ".";
			} else if (mood <= 9) {
				txt += " I will never trust " + OwnerDemonstrative(c.w) + " " + OwnerBadName(c.w) + " again!";
			} else if (mood >= 14 && mood < 18) {
				txt += " I am so in love with " + OwnerTitle(c.w) + " " + Player() + ", I felt completely empty without " + OwnerObjective(c.w) + ".";
			} else if (mood == 13) {
				txt += " I am so proud to be back at " + OwnerTitle(c.w) + " " + Player() + "'s service.";
			} else {
				txt += " " + OwnerTitle(c.w) + " " + Player() + " told me I am forever " + OwnerPossessive(c.w) + " slave.";
				if (mood != 10) {
					txt += " At least I am back to something I am used to, I am " + MoodStatus(mood) + ".";
				}
			}
			// DoM bug, fixed: neutral mood appended a second "." after the sentence above
			Ending(c, txt, " It", true, " made me very ");
			c.e.txt = txt;
		}

		void NewRecruit(Ctx& c)  // 4371
		{
			const int   mood = c.e.mood;
			std::string txt = "It was " + GameTimeToString(c.e.time) + " in " + c.e.loc + ", I was " + c.e.type + ".";
			if (mood <= 9 || (mood >= 18 && mood < 21)) {
				txt += " " + OwnerTitle(c.w) + " " + Player() + " told me I should join " + OwnerObjective(c.w) + " as a slaver.";
				txt += " I was so " + MoodStatus(mood) + ".";
			} else if (mood >= 14 && mood < 18) {
				txt += " " + OwnerTitle(c.w) + " " + Player() + " came and told me " + OwnerPronoun(c.w) + " wants me to be one of " + OwnerPossessive(c.w) +
				       " slavers. I am so in love with " + OwnerObjective(c.w) + " I could not refuse!";
			} else if (mood == 13) {
				txt += " " + OwnerTitle(c.w) + " " + Player() + " came and told me " + OwnerPronoun(c.w) + " wants me to work for " + OwnerObjective(c.w) +
				       " as a slaver. I could not refuse!";
			} else {
				txt += " " + OwnerTitle(c.w) + " " + Player() + " told me I should work for " + OwnerObjective(c.w) + " and be a slaver.";
				txt += " It did sound very interesting, and certainly something I would enjoy.";
				if (mood != 10) {
					txt += " A new life is starting for me and I am " + MoodStatus(mood) + ".";
				}
			}
			txt += c.m.capture_rtimes > 1 ? " Finally everything is back to normal!" : " This is the reward I was hoping for!";
			c.e.txt = txt;
		}

		void Scold(Ctx& c)  // 4449
		{
			std::string txt = Opening(c, true) + " scolded me" + Times(c.e.ntimes) + ReasonTail(c, " for no apparent reason!");
			if (c.prev_type == c.e.type && c.prev2_type != c.prev_type && c.e.reason == c.prev_reason) {
				txt += " AGAIN!";
			}
			std::string punc = " It";
			const int   mood = c.e.mood;
			if (c.prev_reason == c.e.reason) {
				if (c.idx < 32) {
					txt += " " + Cap(OwnerPronoun(c.w)) + " said that's a warning";
					punc = ", it";
				} else {
					// DoM bug, fixed: this sentence had no full stop before the next one
					txt += " " + Cap(OwnerPronoun(c.w)) + " said next time there will be consequences.";
				}
			} else if (mood == 7 || mood == 8 || mood == 15 || mood == 16) {
				txt += " " + Cap(OwnerPronoun(c.w)) + " said I am hopeless";
				punc = ", it";
			}
			Ending(c, txt, punc, true);
			c.e.txt = txt;
		}

		void Punishment(Ctx& c)  // 4557
		{
			std::string txt = Opening(c, true) + Verb(c) + PunishmentTypeText(c.e.type) + Times(c.e.ntimes) + ReasonTail(c, "!");
			if (c.prev_type == c.e.type && c.prev2_type != c.prev_type) {
				txt += " AGAIN!";
			}
			std::string punc = " It";
			const int   mood = c.e.mood;
			if (c.prev_reason == c.e.reason) {
				if (c.idx < 32) {
					txt += " " + Cap(OwnerPronoun(c.w)) + " said that will teach me";
					punc = ", it";
				} else {
					txt += " " + Cap(OwnerPronoun(c.w)) + " said I should have learned by now.";
				}
			} else if (mood == 7 || mood == 8 || mood == 15 || mood == 16) {
				txt += " " + Cap(OwnerPronoun(c.w)) + " said I am useless";
				punc = ", it";
			}
			Ending(c, txt, punc, true);
			c.e.txt = txt;
		}

		void Rape(Ctx& c)  // 4687
		{
			// DoM bug, fixed: without a reason the text read "...rape me! for no apparent reason!"
			std::string txt = Opening(c, true) + Verb(c) + PunishmentTypeText(c.e.type) + Times(c.e.ntimes) + ReasonTail(c, " for no apparent reason!");
			if (c.prev_type == c.e.type && c.prev2_type != c.prev_type) {
				txt += " AGAIN!";
			}
			const int mood = c.e.mood;
			if (c.e.flag) {  // had an orgasm
				if (mood < 8 || mood > 17) {
					txt += " I am so ashamed of what happened, it was... special.";
				} else if (mood > 11) {
					const float sub = Trait(c.w, 9);
					txt += sub > 80.0f ? " I love to be handled like that!" :
					       sub > 60.0f ? " I must admit I like it rough." :
					       sub < 20.0f ? " I wish I was not on the receiving end though..." :
					                     " I was so aroused, I couldn't hide it.";
				} else {
					txt += " The worst part is it turned me on! I wish I could control my body.";
				}
			}
			std::string punc = " It";
			if (c.prev_reason == c.e.reason) {
				if (c.idx < 8) {
					txt += " " + Cap(OwnerPronoun(c.w)) + " said that will teach me";
					punc = ", it";
				} else {
					txt += " " + Cap(OwnerPronoun(c.w)) + " said I should have learned by now.";
				}
			} else if (mood == 7 || mood == 8 || mood == 15 || mood == 16) {
				txt += " " + Cap(OwnerPronoun(c.w)) + " said I am useless";
				punc = ", it";
			}
			Ending(c, txt, punc, false);
			c.e.txt = txt;
		}

		void Sex(Ctx& c)  // 4830
		{
			std::string txt = Opening(c, true) + Verb(c) + PunishmentTypeText(c.e.type) + Times(c.e.ntimes);
			std::string punc = ", it";
			const int   mood = c.e.mood;
			if (c.e.flag) {
				if (mood < 8 || mood > 17) {
					txt += ". I am so ashamed for what happened.";
				} else if (mood > 11) {
					txt += Trait(c.w, 9) > 80.0f ? ". I love it when it gets a bit rough!" : ". I was so aroused, I couldn't hide it.";
				} else {
					txt += ". I wish I could control my body, because I was indeed turned on.";
				}
				punc = " It";  // DoM bug, fixed: these sentences followed the act without a full stop
			}
			Ending(c, txt, punc, false);
			c.e.txt = txt;
		}

		void Virginity(Ctx& c)  // 4940
		{
			std::string txt = Opening(c, true);
			const auto& type = c.e.type;
			if (type == "vaginal") {
				txt += " took my virginity";
			} else if (type == "oral") {
				txt += " initiated me to oral sex";
			} else if (type == "anal") {
				txt += " initiated me to anal sex";
			} else if (type == "same") {
				txt += ActorSex(c.w.actor) == 1 ? " initiated me to lesbian sex" : " initiated me to gay sex";
			} else if (type == "gang") {
				txt += " initiated me to party sex";
			}
			const int mood = c.e.mood;
			if (c.e.reason == "orgasm") {
				txt += ", I felt something warm coming over me like I never did before. This was really not what I expected.";
			} else if (mood < 13 || mood > 17) {
				txt += ", it was weird to say the least and now I feel soiled.";
			} else {
				txt += ", I wish " + OwnerTitleIfRespectful(c.w, c.e.respectful) + " would be more considerate.";
			}
			EndingSentence(c, txt);
			c.e.txt = txt;
		}

		void KinkText(Ctx& c, int a_kind)  // DiscoverKink 5003 / TeasingKink 5072 / AcquiredKink 5141
		{
			static constexpr const char* kVerb[3] = { " uncovered my kink of ", " was teasing me with ", " finally got me into " };
			std::string txt = Opening(c, true) + kVerb[a_kind] + c.e.reason + ".";
			const int   mood = c.e.mood;
			if (mood > 11 && mood < 18) {
				static constexpr const char* k[3] = { " I am starting to feel very hot!", " Could I be turned on by that?", " I admit I am starting to like it!" };
				txt += k[a_kind];
			} else if (mood == 6 || mood == 20 || mood == 9) {
				txt += a_kind == 0 ? " There is no way " + OwnerPronoun(c.w) + " could not have noticed something was weird. I feel so ashamed!" :
				       a_kind == 1 ? std::string(" Really? This is just disgusting.") :
				                     " What did you do to me? Oh, " + OwnerTitleIfRespectful(c.w, c.e.respectful) + ", I feel so ashamed!";
			} else if (mood > 7) {
				static constexpr const char* k[3] = { " This is so embarrassing!", " I need to think about something else.", " How could this happen to me? I was so embarrassed!" };
				txt += k[a_kind];
			} else {
				txt += a_kind == 0 ? " I hope " + OwnerPronoun(c.w) + " didn't notice I was blushing." :
				       a_kind == 1 ? std::string(" I need to stop this nonsense.") :
				                     " There is no way " + OwnerPronoun(c.w) + " didn't notice I was blushing.";
			}
			if (mood == 20) {
				static constexpr const char* k[3] = { " Still, I manage to keep my composure.", " I am above all this.", " So what? It's not a defect, it's an asset." };
				txt += k[a_kind];
			} else if (MoodChanged(c)) {
				txt += " I am so " + MoodStatus(mood) + ".";
			} else if (c.e.level != c.prev_level) {
				txt += (a_kind == 1 ? " I felt so " : " I felt completely ") + TrainingStatusName(c.e.level) + ".";
			}
			c.e.txt = txt;
		}

		std::string Restraint(const std::string& a_pose, bool a_jail)  // the pose descriptions of Tied 5241 / Jail 5317
		{
			if (Has(a_pose, "ZapWriPose")) {
				return a_jail ? " restrained with ropes and I had to stand on my knees" : " decided to tie me and forced me to stand on my knees";
			}
			if (Has(a_pose, "ZazAPCAO3")) {
				return a_jail ? " tightly restrained with those big chains" : " decided to restrain me with those big chains";
			}
			if (Has(a_pose, "ZazAPCAO00")) {
				return a_jail ? " locked into a cage" : " decided to lock me into a cage";
			}
			if (Has(a_pose, "ZazAPCAO01") || Has(a_pose, "ZazAPCAO20")) {
				return a_jail ? " tied to a whipping post" : " decided to tie me to a whipping post";
			}
			if (Has(a_pose, "ZazAPCA")) {
				return a_jail ? " tied to some weird furniture" : " decided to tie me to some weird furniture";
			}
			return a_jail ? " completely unable to move" : " decided to tie me";
		}

		void Tied(Ctx& c)  // 5210
		{
			// DoM bug, fixed: "...decided to tie me, twice I felt so exposed" had no full stop before the second sentence
			std::string txt = Opening(c, true) + Restraint(c.e.reason, false) + Times(c.e.ntimes) + ". I felt so exposed";
			EndingAnd(c, txt, ", and I felt completely ");
			c.e.txt = txt;
		}

		void Jail(Ctx& c)  // 5278
		{
			std::string txt = Opening(c, true);
			if (c.e.type == "jail_stand") {
				txt += " put me in jail. I was not even allowed to wander in my cell, I had to stand still,";
			} else if (c.e.type == "jail_restrained") {
				txt += " took me to a jail cell and tied me up. I was";
			} else {
				txt += " decided to send me to jail,";
			}
			txt += Restraint(c.e.reason, true) + Times(c.e.ntimes);
			EndingAnd(c, txt, ", and I felt completely ");
			c.e.txt = txt;
		}

		void Sweep(Ctx& c)  // 5353
		{
			std::string txt = Opening(c, true) + " decided I was " + OwnerPossessive(c.w) + (ActorSex(c.w.actor) == 0 ? " servant" : " maid");
			if (c.e.flag) {
				txt += ", I am so honored";
			} else if (c.e.respectful) {
				txt += " and told me to clean the mess in " + OwnerPossessive(c.w) + " hideout";
			} else {
				txt += " and told me to clean the mess in " + OwnerPossessive(c.w) + " filthy lair";
			}
			txt += Times(c.e.ntimes);
			EndingAnd(c, txt);
			c.e.txt = txt;
		}

		void Work(Ctx& c)  // 5418
		{
			std::string txt = Opening(c, true) + (c.e.reason == "mine" ? " forced me to work in the mines" : " forced me to do work for " + OwnerObjective(c.w));
			if (c.e.flag) {
				txt += ", I will make " + OwnerObjective(c.w) + " rich";
			}
			txt += Times(c.e.ntimes);
			EndingAnd(c, txt);
			c.e.txt = txt;
		}

		void Masturbate(Ctx& c)  // 5480
		{
			std::string txt = Opening(c, true) + " forced me to masturbate";
			// DoM bug, fixed: StringUtil.AsOrd of the pose id ("3") is its character code (51), never 1-3: every memory
			// said "while standing up". The number itself is read.
			const int x = ParseInt(c.e.reason);
			txt += x == 3 ? " while kneeling down" : x == 2 ? " while laying down" : " while standing up";
			txt += Times(c.e.ntimes);
			if (MoodChanged(c)) {
				txt += ", it " + MoodText(c.w, c.e.mood) + ".";
			} else if (c.e.level != c.prev_level) {
				txt += ", I felt completely " + TrainingStatusName(c.e.level) + ".";
			} else {
				txt += ".";
			}
			c.e.txt = txt;
		}

		void Pose(Ctx& c)  // 5542
		{
			Start(c, true);
			const auto& id = c.e.reason;
			std::string pose = id == "99"  ? "pose holding a torch" :
			                   id == "100" ? "dance" :
			                   id == "101" ? "play music" :
			                   id == "102" ? "stand still with a cute pose" :
			                   id == "110" ? "stand still showing my breasts" :
			                   id == "111" ? "stand still moving my ass" :
			                   id == "112" ? (ActorSex(c.w.actor) == 1 ? "stand still while presenting my pussy" : "stand still while presenting my crotch") :
			                   id == "113" ? "stand still with a sexy pose" :
			                   id == "20"  ? "serve drinks like a tavern whore" :
			                   id == "21"  ? "hold flowers like I am a stupid vase" :
			                   id == "30"  ? "get on my fours and serve as a living chair" :
			                   id == "10"  ? "stand still with a respectful pose" :
			                                 "stand still with a weird pose";
			// DoM bug, fixed: the text was assigned over the opening StartTextSlaveAbuse had just written (txt = ...)
			c.e.txt += " I was forced to " + pose + Times(c.e.ntimes) + " by" + Title(c, false, false) + ".";
		}

		void Combat(Ctx& c)  // 5607
		{
			Start(c, false);
			if (c.e.reason == "fight") {
				c.e.txt += " I was asked to fight for " + OwnerTitleIfRespectful(c.w, c.e.respectful) + ". At least it could mean I get to have my weapons and armor back.";
			} else {
				c.e.txt += " I was asked to not fight for " + OwnerTitleIfRespectful(c.w, c.e.respectful) + ". Did I do something wrong?";
			}
		}

		// the kink sentence of Ashamed / Orgasm: every hidden kink already known, or one that is not
		void KinkEnding(Ctx& c, std::string& txt, const std::string& a_allKnownSlave, const std::string& a_allKnownDevoted, const std::string& a_kinkSlave,
			const std::string& a_kinkDevoted, bool a_interesting)
		{
			const int ikink = AnyHiddenKink(c.w.actor);
			if (ikink < 0) {
				txt += c.e.flag ? a_allKnownDevoted : a_allKnownSlave;
				return;
			}
			const std::string kink = KinkReasonName(ikink, ActorSex(c.w.actor));
			if (!c.e.flag) {
				txt += a_kinkSlave + kink + "!";
			} else {
				if (a_interesting) {
					txt += " " + ThisIsInteresting();
				}
				txt += a_kinkDevoted + kink + "!";
			}
		}

		void TrainingStatusUpdate(Ctx& c)  // 5631
		{
			const auto& level = c.e.type;
			std::string txt = " On " + GameTimeToString(c.e.time) + " while I was in " + c.e.loc + ", I felt I had to adapt to my new situation.";
			if (HiddenKinkCount(c.w.actor) <= 0) {
				txt += !c.e.flag ? " I am strong and pure. There is still hope, even though I feel " + level + "." :
				                   " This experience will prove to be good for me and I feel " + level + ".";
			} else {
				const int ikink = AnyHiddenKink(c.w.actor);
				if (ikink < 0) {
					txt += !c.e.flag ? " I need to find a way out, even though I feel " + level + "." : " I learned a lot about myself, and now I feel " + level + ".";
				} else {
					const std::string kink = KinkReasonName(ikink, ActorSex(c.w.actor));
					if (!c.e.flag) {
						txt += " I feel " + level + " and I know it could get worse... Imagine what would happen if " + OwnerDemonstrative(c.w) + " " + OwnerBadName(c.w) +
						       " discovers my kink for " + kink + "!";
					} else {
						txt += " I feel weirdly " + level + "... I really wish " + OwnerTitleIfRespectful(c.w, c.e.respectful) + " would discover my kink for " + kink + "!";
					}
				}
			}
			c.e.txt = txt;
		}

		void Ashamed(Ctx& c)  // 5681
		{
			std::string txt = " On " + GameTimeToString(c.e.time) + " while I was in " + c.e.loc + ", I suddenly felt so ashamed about this whole situation.";
			if (HiddenKinkCount(c.w.actor) <= 0) {
				txt += " But there is no reason why I should be ashamed of myself.";
				txt += ActorSex(c.w.actor) == 1 ? " After all, I am a strong and confident " + RaceName(c.w.actor) + " woman!" : std::string(" I am void of any impure thoughts.");
			} else {
				KinkEnding(c, txt, " It couldn't be worse, now " + OwnerDemonstrative(c.w) + " " + OwnerBadName(c.w) + " knows everything about my kinks!",
					" It couldn't be better, " + OwnerTitleIfRespectful(c.w, c.e.respectful) + " knows everything about my kinks!",
					" I know it could get worse... Imagine what would happen if " + OwnerDemonstrative(c.w) + " " + OwnerBadName(c.w) + " discovers my kink for ",
					" I wish " + OwnerTitleIfRespectful(c.w, c.e.respectful) + " would discover my kink for ", true);
			}
			c.e.txt = txt;
		}

		void Drunk(Ctx& c)  // 5734
		{
			std::string txt = " On " + GameTimeToString(c.e.time);
			if (c.e.reason == "wasted") {
				txt += " I somehow got to drink more than I can admit, I was so wasted.";
				txt += c.e.flag ? " I couldn't feel my legs anymore. So I decided to lay down, and after that everything went black." :
				                  " I could barely hold myself together. I don't remember what happened after that, but I don't think I passed out.";
			} else if (c.e.reason == "smashed") {
				txt += " I was forced to drink more than my usual, I was really smashed.";
				const int ikink = AnyHiddenKink(c.w.actor);
				txt += ikink >= 0 ? " I don't remember exactly what I said, but hopefully I didn't say anything about my kink for " + KinkReasonName(ikink, ActorSex(c.w.actor)) + "." :
				                    std::string(" I don't remember exactly what I said, but hopefully I didn't say anything I should be ashamed of.");
			} else {
				txt += " I was forced to drink and I definitely felt a bit more than tipsy.";
				txt += c.e.ntimes > 1 ? " Nothing to worry about, but it's not the first time and I might not be able to deal with it much longer." :
				                        " Nothing to worry about, but I hope I will be able to hold myself together if it happens again.";
			}
			c.e.txt = txt;
		}

		void Order(Ctx& c, const std::string& a_on, const std::string& a_off)  // Silent 5786 / Respect 5817 / WalkOnFour 5849 / OrgasmControl 5960
		{
			c.e.txt = " On " + GameTimeToString(c.e.time) + " " + OwnerTitleIfRespectful(c.w, c.e.respectful) + (c.e.flag ? a_on : a_off);
		}

		void Drugged(Ctx& c, bool a_addicted)  // Drugged 5881 / Addicted 5921
		{
			std::string txt = " On " + GameTimeToString(c.e.time);
			const bool  khajiit = Personality::RaceIndexOf(c.w.actor) == 7;
			const auto  title = OwnerTitleIfRespectful(c.w, c.e.respectful);
			const auto& type = c.e.type;
			if (!a_addicted) {
				if (khajiit) {
					txt += c.e.flag ? " " + title + " gave me a lot of " + type + ". I don't really remember what happened next." : " " + title + " gave me some " + type + ". It was soothing.";
				} else {
					txt += c.e.flag ? " " + title + " forced me to take a lot of " + type + ". I don't really remember what happened next." :
					                  " " + title + " forced me to take " + type + ". It was weird.";
				}
			} else if (khajiit) {
				txt += c.e.flag ? " I had so much " + type + ", Sheogorath reached out to me and congratulated me for my achievements." :
				                  " I had a bit of " + type + ", I wish I could have more, Khajiit needs to pray Sheogorath for more " + type + ".";
			} else {
				txt += c.e.flag ? " I think I had a little bit too much " + type + ", and completely lost track of reality. I must have more soon." :
				                  " I had a bit of " + type + ", just a tiny bit. It felt great.";
			}
			c.e.txt = txt;
		}

		void Orgasm(Ctx& c)  // 6036
		{
			const auto& type = c.e.type;
			const auto& reason = c.e.reason;
			const int   mood = c.e.mood;
			const std::string doing = type == "rape" ? "being raped" : type == "masturbate" ? "masturbating" : type + "d";
			std::string txt = " On " + GameTimeToString(c.e.time) + " while I was " + doing + ", a wave of pleasure came over me. It was so strong I couldn't help it!";
			if (!reason.empty()) {
				txt += " Apparently I " + reason;
				if (mood > 10 && mood < 18) {
					txt += reason == "was not allowed to orgasm" ? ". Oops!" : ". Thank you " + OwnerTitle(c.w) + "!";
				} else {
					txt += reason == "was not allowed to orgasm" ? ". So, it was my own choice after all." : ". I am so angry at myself, I couldn't hold it in.";
				}
			}
			if (HiddenKinkCount(c.w.actor) <= 0) {
				txt += " I wish I could control my body next time.";
				txt += ActorSex(c.w.actor) == 1 ? " After all, I am a strong and confident " + RaceName(c.w.actor) + " woman!" :
				                                  std::string(" It should be easy, as I am void of any impure thoughts.");
			} else {
				KinkEnding(c, txt, " I sincerely wish " + OwnerDemonstrative(c.w) + " " + OwnerBadName(c.w) + " didn't know everything about my kinks!",
					" Everything got more interesting now that " + OwnerTitle(c.w) + " knows everything about my kinks!",
					" I got so excited, I couldn't help but think about my kink for ", " Maybe I should talk to " + OwnerTitle(c.w) + " about my kink for ", true);
			}
			c.e.txt = txt;
		}

		// the first of the trait checks that passes: RandomFloat()*200 < trait, in DoM's order
		int PickByTraits(const Who& a_who, std::initializer_list<int> a_traits)
		{
			int i = 0;
			for (const int t : a_traits) {
				if (RandomFloat() * 200.0f < Trait(a_who, t)) {
					return i;
				}
				++i;
			}
			return -1;
		}

		enum : int { kHon = 0, kEmo, kExt, kAgr, kCon, kOpe, kWil, kTou, kSen, kSub, kBol, kSma };

		void Shock(Ctx& c)  // 6114
		{
			static constexpr const char* k[] = {
				" I just stopped listening to all the shouting and crying. It was just so unbearable, I believe I stopped thinking.",
				" I don't know what happened to me, I became all crying and stopped talking completely. This is so not me, I hope nothing is broken in my brain.",
				" everything became so overwhelming, I couldn't stop crying to the point where all I could think about was how this is so sad and how much I want to cry.",
				" my whole world collapsed. Nothing is ever going to be like before. I am doomed.",
				" I realized this world is crazy, and I think I am becoming crazy myself. How can someone inflict so much pain to others?",
				" my mind decided to stop processing.",
				" all the beating and abuse finally got the better of me. I lost control of my mind, shut down all lights and stopped thinking.",
				" my body took control of my brain. I turned into a mindless doll, stupidly begging for more beating and abuse.",
				" it was so hard for me to admit I couldn't endure more of this abuse. But once I accepted it, the pain suddenly disappeared.",
				" I just needed to go deep into myself to recover. I know I will find the strength to fight for my freedom, this is not even a setback.",
				" I realized sometimes the mind needs to take a break. This is what happened to me today, just a small tiny momentary lapse of reason.",
				" my mind just disconnected. Sometimes the brain just shuts down, I guess that's what happened today." };
			const int pick = PickByTraits(c.w, { kAgr, kExt, kEmo, kCon, kHon, kOpe, kSen, kSub, kBol, kWil, kTou, kSma });
			c.e.txt = " On " + GameTimeToString(c.e.time) + " while I was in " + c.e.loc +
			          (pick >= 0 ? k[pick] : " everything suddenly became dark. I could feel my eyes were still open, but I couldn't see anything, I couldn't hear and couldn't feel anything either.");
		}

		void Broken(Ctx& c)  // 6164
		{
			const auto  title = OwnerTitle(c.w);
			const auto  titleR = OwnerTitleIfRespectful(c.w, c.e.respectful);
			std::string txt = " On " + GameTimeToString(c.e.time) + " while I was in " + c.e.loc;
			// the order of DoM's checks; Submissivity is followed by a check of its inverse ("RandomFloat()*50.0 > Submissivity")
			const int pick = PickByTraits(c.w, { kAgr, kExt, kEmo, kCon, kHon, kOpe, kSen, kSub });
			switch (pick) {
			case 0:
				txt += " I realized, this is my life now, to serve and be used.";
				break;
			case 1:
				txt += " I did everything as ordered. My mind says no, but my body does it anyway.";
				break;
			case 2:
				txt += " I managed to stop crying today. I think I just had to accept, this is my fate, I am doomed to be a slave.";
				break;
			case 3:
				txt += " I could not help but act like a slave. Yes " + title + "! I am at your service " + title + "! It seems there is no point fighting it anymore.";
				break;
			case 4:
				txt += " I did what " + titleR + " told me to do. With tears in my eyes, I realized I would never escape this nightmare.";
				break;
			case 5:
				txt += " it became all clear to me, there will never be an end to the beating and abuse, unless I do as I am told.";
				break;
			case 6:
				txt += " I could not control my body anymore. The truth is " + titleR + " is totally in control of my senses and emotions. I am hopeless.";
				break;
			case 7:
				txt += ActorSex(c.w.actor) == 1 ?
				           " I finally admitted it! Yes, I admit the discipline is hitting me in the right spot. At this very moment, realizing I am a slave made me wet myself." :
				           " I finally admitted it! Yes, I admit the discipline is hitting me in the right spot. At this very moment, realizing I am a slave made me hard.";
				break;
			default:
				if (RandomFloat() * 50.0f > Trait(c.w, kSub)) {
					txt += " I must admit there can be only one " + title + ". I just hope " + OwnerPronoun(c.w) + " will allow me to take out my anger on the other slaves!";
				} else {
					switch (PickByTraits(c.w, { kBol, kWil, kTou, kSma })) {
					case 0:
						txt += " I realized if I want to survive, I just have to accept my fate, for now...";
						break;
					case 1:
						txt += " I recognized I just have to hope someone will come and rescue me, because my will is completely broken.";
						break;
					case 2:
						txt += " I found my match. I give up, " + titleR + " managed to tame me. I tried hard but I could not take it anymore.";
						break;
					case 3:
						txt += " I thought I should be like the reed and bend as much as I can to avoid breaking completely.";
						break;
					default:
						txt += " I fully embraced my condition as a slave. I am now nothing more than a merchandise. This is so sad, I couldn't stop crying!";
						break;
					}
				}
				break;
			}
			c.e.txt = txt;
		}

		void InLove(Ctx& c)  // 6220
		{
			const auto  t = OwnerTitle(c.w);
			const auto  o = OwnerObjective(c.w);
			const auto  p = OwnerPronoun(c.w);
			const auto  P = Cap(p);
			const auto  be = OwnerBeVerb(c.w);
			const auto  pos = OwnerPossessive(c.w);
			std::string txt;
			switch (PickByTraits(c.w, { kAgr, kExt, kEmo, kCon, kHon, kOpe, kSen, kSub, kBol, kWil, kTou, kSma })) {
			case 0:
				txt = t + " has been hard on me, but I must admit, I am not that easy. I start to understand what this is all about. It's about me learning my place and taking care of my beloved " + t + ".";
				break;
			case 1:
				txt = "Love! Love is everywhere and I am but a vessel for true love to be delivered to the praiseworthy. " + t + " has proven " + p + " " + be + " the chosen one. " + P +
				      " has been chosen by Dibella herself. My destiny is to serve " + o + " and shower " + o + " with love!";
				break;
			case 2:
				txt = "I am so in love, I am so happy I found my soul mate. If only " + t + " would see me. I truly hope " + p + " has feelings for me! " + P + " " + be +
				      " my reason to live, " + p + " " + be + " the one and only one.";
				break;
			case 3:
				txt = t + " is everything to me. " + Cap(pos) + " orders are my desires, " + pos + " slaps are my rewards, " + pos + " words are my food. I am " + pos +
				      " slave and that is all I have ever wished for.";
				break;
			case 4:
				txt = "The best love makes us reach for more and ultimately makes us a better person. The best love is the fire I feel in my heart for " + t + ". Only " + o +
				      " can put it out, and even so it will rise again from its ashes and will burn over and over again.";
				break;
			case 5:
				txt = "I know " + t + " is perfect, and I love " + o + ". Then I realized " + p + " was not so perfect, and I loved " + o + " even more. Whatever happens, I would choose " +
				      o + " and I will choose " + o + " over and over and over.";
				break;
			case 6:
				txt = "I would give anything to feel " + pos + " touch, to feel " + pos + " hands on me. Please Dibella, I pray to you, make " + t +
				      " burn with desire for me. I promise I will worship you, almost as much as I worship " + o + ", for the rest of my life.";
				break;
			case 7:
				txt = "I have only one wish, and that is to be with " + t + " forever. I would do anything, yes really anything for " + o + ", whatever the cost, and I want " + o +
				      " to punish me for that. I want " + o + " to use me in all possible ways!";
				break;
			case 8:
				txt = "I have only one wish, and that is to be with " + t + " forever. I would do anything, yes really anything for " + o + ". Everybody hear me, " + t +
				      " is the greatest. Anyone saying otherwise should be put to death.";
				break;
			case 9:
				txt = "Sometimes the love of your life appears to you after the greatest mistake of your life. I might have misjudged " + t +
				      " and the daedra know I was amply punished for my mistake. Nevertheless, I will eagerly endure more punishment, for as long as I am with " + o + ".";
				break;
			case 10:
				txt = "Today I realized someone needs me more than I had expected. " + t + " might seem tough but " + p + " needs me to take care of " + o +
				      ". Actually, it might be possible I need " + o + " just as much...";
				break;
			case 11:
				txt = "I must admit I didn't know what love was, before meeting " + t + ". Thanks to " + t + ", now I know, and everyday I love " + o +
				      " more, if that's even possible. It was a hard journey, but I finally understand my only purpose in life was to find " + t + " and cherish " + o + ".";
				break;
			default:
				txt = "My dear diary, today I found love! I have been looking for it for so long, and it was right here in front of me. I thought it was fearsome and vicious. "
				      "But fearsome and vicious was what I needed! I can't wait to admit my love to " +
				      t + ". I hope " + p + " will take me and keep me forever.";
				break;
			}
			c.e.txt = txt;
		}

		std::string Relation(bool a_female, int a_type)  // DOM_Generator.GetFriendshipString 4030
		{
			const auto& list = a_female ? Data().femaleRelation : Data().maleRelation;
			if (a_type < 0 || list.empty()) {
				return "";
			}
			return list[static_cast<std::size_t>(std::min(a_type, static_cast<int>(list.size()) - 1))];
		}

		void Friendship(Ctx& c)  // 6293
		{
			const int  type = c.e.level;
			const bool female = c.e.flag;  // the friend's gender
			std::string txt;
			// DoM bug, fixed: the relation word ("daughter" / "son") was chosen by the writer's sex, not the friend's
			txt = type == 0 ? "Today I befriended " + c.e.type + "." + (female ? " I am so happy to be her friend." : " I am so happy to be his friend.") :
			                  "Today I was reunited with my " + Relation(female, type) + " " + c.e.type + "." + (female ? " I am so happy to be with her." : " I am so happy to be with him.");
			if (RandomFloat() * 50.0f > Trait(c.w, kBol)) {
				txt += type == 0 ? " I am glad I found someone to share my fears with." : " I am glad I have someone to share my fears with.";
			} else if (RandomFloat() * 50.0f > Trait(c.w, kAgr)) {
				txt += type == 0 ? " This is much unlike me." : " I didn't think I would come to that.";
			} else if (RandomFloat() * 50.0f > Trait(c.w, kExt)) {
				txt += " At least someone gets me.";
			} else {
				txt += " I am sure we will be able to support each other.";
			}
			c.e.txt = txt;
		}

		void LostFriendship(Ctx& c)  // 6346
		{
			const int  type = c.e.level;
			const bool female = c.e.flag;
			std::string txt = "On " + GameTimeToString(c.e.time) + " " + c.e.type + " told me ";
			// DoM bug, fixed: "<friend> told me <my own pronoun> needs to focus on ..." - the friend's pronoun is meant
			txt += type == 0 ? c.e.reason + " is a better friend than me." : std::string(female ? "she" : "he") + " needs to focus on " + c.e.reason + ".";
			if (female) {
				txt += type == 0 ? " So I am no longer her friend. Anyhow, I don't need her!" : " I guess it means I will see her less often now.";
			} else {
				txt += type == 0 ? " So I am no longer his friend. Anyhow, I don't need him!" : " I guess it means I will see him less often now.";
			}
			c.e.txt = txt;
		}

		void Praise(Ctx& c)  // 6384
		{
			std::string txt = Opening(c, false);
			const auto& type = c.e.type;
			const auto& reason = c.e.reason;
			const bool  didnt = Has(reason, "didnt");
			if (type == "tell") {
				// DoM bug, fixed: "praised mebecause I ..." (no space)
				txt += " praised me" + Times(c.e.ntimes) + (didnt ? " because I " : " for ") + reason + ".";
			} else {
				txt += " praised me " + PraisingTypeText(type) + (didnt ? " because I " : " for ") + reason + ".";
			}
			const int mood = c.e.mood;
			if (c.e.flag) {  // praise success
				if (reason == "crying") {
					txt += mood > 8 && mood < 14  ? " I am trying my best, I just don't know why it makes me so sad." :
					       mood > 13 && mood < 18 ? " I am trying my best to please my " + OwnerTitle(c.w) + "!" :
					                                std::string(" What is that supposed to mean?");
				} else if (mood == 2 || mood == 18) {
					// DoM bug, fixed: the test was mood == 10 (neutral) for "angry, defiant" as its comment says
					txt += " I hate it when " + OwnerPronoun(c.w) + " " + OwnerBeVerb(c.w) + " right.";
				} else if (mood > 13 && mood < 18) {
					txt += " I love it when " + OwnerTitle(c.w) + " acknowledges me.";
				} else if (mood >= 9 && mood != 20) {
					txt += " I guess " + OwnerTitleIfRespectful(c.w, c.e.respectful) + " " + OwnerBeVerb(c.w) + " not that bad after all.";
				} else if (Trait(c.w, kHon) > RandomFloat() * 100.0f) {
					txt += " I think there is hope, things have to get better.";
				} else if (Trait(c.w, kEmo) > RandomFloat() * 100.0f) {
					txt += " This is so confusing.";
				} else if (Trait(c.w, kExt) > RandomFloat() * 100.0f) {
					txt += " Maybe my charm starts to have an effect on " + OwnerTitleIfRespectful(c.w, c.e.respectful) + ".";
				} else if (Trait(c.w, kAgr) > RandomFloat() * 100.0f) {
					txt += " I am sure even the worst monster has a heart, somewhere.";
				} else if (Trait(c.w, kCon) > RandomFloat() * 100.0f) {
					txt += " I hope " + OwnerPronoun(c.w) + " sees I am trying my best.";
				} else if (Trait(c.w, kOpe) > RandomFloat() * 100.0f) {
					txt += " I feel like " + OwnerPronoun(c.w) + " " + OwnerBeVerb(c.w) + " trying to mess with my head.";
				}
			} else {
				txt += " What's that even supposed to mean?";
			}
			EndingSentence(c, txt);
			c.e.txt = txt;
		}

		void Chat(Ctx& c)  // 6495
		{
			std::string txt = Opening(c, false) + (c.e.type == "personality" ? " asked me about myself" : " asked me about my feelings") + Times(c.e.ntimes) + ".";
			const int   mood = c.e.mood;
			const auto  p = OwnerPronoun(c.w);
			if (c.e.flag) {
				if (mood == 2 || mood == 18) {  // DoM bug, fixed: mood == 10 for "angry, defiant" (as in Praise)
					txt += " I guess at least " + p + " tries.";
				} else if (mood == 20) {
					txt += " Maybe " + OwnerTitleIfRespectful(c.w, c.e.respectful) + " will realize " + OwnerPossessive(c.w) + " mistake.";
				} else if (mood > 8 && mood < 14) {
					txt += " I guess it's nice " + p + " tries.";
				} else if (mood > 13 && mood < 18) {
					txt += " I am so happy " + OwnerTitle(c.w) + " came to talk to me!";
				} else if (Trait(c.w, kHon) > RandomFloat() * 100.0f) {
					txt += " I am still not sure " + p + " " + OwnerHaveVerb(c.w) + " feelings of " + OwnerPossessive(c.w) + " own.";
				} else if (Trait(c.w, kEmo) > RandomFloat() * 100.0f) {
					txt += " I don't know why I got so emotional.";
				} else if (Trait(c.w, kExt) > RandomFloat() * 100.0f) {
					txt += " I think I can manage to charm " + OwnerTitleIfRespectful(c.w, c.e.respectful) + ".";
				} else if (Trait(c.w, kAgr) > RandomFloat() * 100.0f) {
					txt += " I knew there was something more to " + OwnerObjective(c.w) + ".";
				} else if (Trait(c.w, kCon) > RandomFloat() * 100.0f) {
					txt += " I hope " + p + " finally sees I am worth something.";
				} else if (Trait(c.w, kOpe) > RandomFloat() * 100.0f) {
					txt += " I am sure " + p + " will soon realize I'd be more useful as a friend and free citizen.";
				}
			} else if (Trait(c.w, kHon) > RandomFloat() * 100.0f) {
				txt += " It's a first step toward redemption, but the trail is long for " + OwnerObjective(c.w) + ".";
			} else if (Trait(c.w, kEmo) > RandomFloat() * 100.0f) {
				txt += " I know " + p + " " + OwnerBeVerb(c.w) + " messing with my head, I hate it!";
			} else if (Trait(c.w, kExt) > RandomFloat() * 100.0f) {
				txt += " I guess I could use my charm to get a better treatment.";
			} else if (Trait(c.w, kAgr) > RandomFloat() * 100.0f) {
				txt += " It's a small thing, but there is still hope in this world!";
			} else if (Trait(c.w, kCon) > RandomFloat() * 100.0f) {
				txt += " Let's see if those words are followed by actions.";
			} else if (Trait(c.w, kOpe) > RandomFloat() * 100.0f) {
				txt += " If " + p + " wants to talk to me " + p + " first needs to treat me as an equal.";
			} else {
				txt += " It's just words, I hate those pretenders.";
			}
			EndingSentence(c, txt);
			c.e.txt = txt;
		}

		void Insult(Ctx& c)  // 6603
		{
			const auto& reason = c.e.reason;
			std::string txt = Opening(c, false);
			txt += reason == "useless" || reason == "worthless" ? " insulted me and told me I am " + reason + "." :
			       reason == "disgrace"                         ? " insulted me and called me a " + reason + "." :
			                                                      " insulted me and told me " + reason + " words.";
			const int n = c.e.ntimes;
			txt += n > 3 ? " Many times in a row!" : n > 2 ? " Three times, because who knows, maybe I didn't get it the first two times?" : n > 1 ? " Twice, like one time was not enough." : "";
			txt += c.e.flag ? std::string(" It was indeed hurtful. I guess I should try to work on my behaviour.") : " Does " + OwnerPronoun(c.w) + " really think I care?";
			EndingSentence(c, txt);
			c.e.txt = txt;
		}

		void Salute(Ctx& c)  // 6668
		{
			std::string txt = Opening(c, false) + (c.e.reason == "group" ? " made all of us " : " made me ") + c.e.type + " in front of " + OwnerObjective(c.w) + ".";
			txt += c.e.flag ? " I hope " + OwnerPronoun(c.w) + " sees I am trying my best." :
			                  " I made my point and refused to obey, " + OwnerPronoun(c.w) + " didn't seem so pleased about that.";
			const int n = c.e.ntimes;
			txt += n > 3 ? " Not only once, but many times in a row!" : n > 2 ? " Three times, because who knows, maybe we didn't get it the first two times?" : n > 1 ? " Twice, like one time was not enough." : "";
			EndingSentence(c, txt);
			c.e.txt = txt;
		}

		void Flatter(Ctx& c)  // 6732
		{
			const auto& reason = c.e.reason;
			std::string txt = Opening(c, false);
			if (reason == "dirty" || reason == "sexy") {
				txt += " flattered me using " + reason + " words.";
				const int n = c.e.ntimes;
				txt += n > 3 ? " Many times in a row!" : n > 2 ? " Three times..." : n > 1 ? " Twice, I heard it the first time, but ok." : "";
				txt += c.e.flag ? std::string(" That was a nice change. I guess I am not so worthless after all.") :
				                  " Who does " + OwnerPronoun(c.w) + " think " + OwnerPronoun(c.w) + " is?";
			} else if (reason == "romance") {
				txt += c.e.flag ? std::string(" talked nice to me, it was pretty much romantic, I must admit.") :
				                  " talked about how cute I am and something about butterflies... What is wrong with " + OwnerDemonstrative(c.w) + " " + OwnerNeutralName(c.w) + "?";
			} else {
				txt += c.e.flag ? std::string(" said I have been doing good recently. I hope it means things will get better for me in a very near future.") :
				                  " talked bullshit about me being good and what not. Does " + OwnerPronoun(c.w) + " really think I am doing this willingly?";
			}
			EndingSentence(c, txt);
			c.e.txt = txt;
		}

		void Comfort(Ctx& c)  // 6805
		{
			Start(c, false);
			std::string txt = c.e.txt;
			// DoM bug, fixed: "Then " + title (" this crazy guy") wrote a double space
			const std::string title = Trim(Title(c, false, false));
			const auto&       reason = c.e.reason;
			txt += " I was so sad, tears started rolling down my cheeks.";
			if (c.e.ntimes > 1) {
				txt += " Unfortunately, it has become a habit recently.";
			}
			if (reason == "guilt") {
				txt += c.e.flag ? " Then " + title + " came to me and made me realize I can not blame anybody else but me. " + Cap(OwnerPronoun(c.w)) + " " + OwnerBeVerb(c.w) +
				                      " not completely wrong." :
				                  " Then " + title + " came to me and started bullying me, telling me it's all my fault. How could it be my fault? Of course it's " +
				                      OwnerPossessive(c.w) + " fault!";
			} else if (reason == "insult") {
				txt += c.e.flag ? " Then " + title + " came and talked to me. The words were harsh and it was mean, but so true. I need to get my shit together and stop whining." :
				                  " Then " + title + " came and started to insult me. Does " + OwnerPronoun(c.w) + " really think that's how you comfort someone?";
			} else if (reason == "threat") {
				txt += " Then " + title + " came and told me to stop whining or face the consequences.";
				txt += c.e.flag ? " I wish I could stop. I promised " + OwnerObjective(c.w) + " I will try." : std::string(" What consequences? I don't think it can get worse than what it is!");
			} else {  // care
				txt += " Then " + title + " came to give me a hug.";
				txt += c.e.flag ? " That was so cute, I really didn't expect " + OwnerObjective(c.w) + " to care at all." :
				                  " Of course I told " + OwnerObjective(c.w) + " to go and penetrate " + OwnerObjective(c.w) + "self anally with a splintered broom handle.";
			}
			const int mood = c.e.mood;
			if (MoodChanged(c)) {
				if (c.e.flag) {
					txt += mood != 7 && mood != 8 && mood != 15 ? " I actually felt much better after that." :
					       mood == 8                           ? std::string(" I became so emotional, it made me collapse completely, and even more tears ran down my eyes.") :
					                                             " It " + MoodText(c.w, mood) + ".";
				} else {
					txt += " Oh! It " + MoodText(c.w, mood) + ".";
				}
			} else if (c.e.level != c.prev_level) {
				txt += " I felt completely " + TrainingStatusName(c.e.level) + ".";
			}
			c.e.txt = txt;
		}

		void Threaten(Ctx& c)  // 6893
		{
			std::string txt = Opening(c, false) + " threatened me against " + c.e.reason + ".";
			const int   n = c.e.ntimes;
			if (n > 3) {
				txt += " " + Cap(OwnerPronoun(c.w)) + " keeps repeating " + OwnerObjective(c.w) + "self!";
			} else if (n > 2) {
				txt += " It was the third time, maybe I should start paying attention.";
			} else if (n > 1) {
				txt += " Apparently it's important to " + OwnerObjective(c.w) + " because that's not the first time.";
			}
			txt += c.e.flag ? " I guess I have to pay attention to not anger " + OwnerObjective(c.w) + " again." :
			                  " Really? This " + OwnerBadName(c.w) + " " + OwnerBeVerb(c.w) + " just out of " + OwnerPossessive(c.w) + " mind!";
			c.e.txt = txt;
		}

		void Pricing(Ctx& c)  // 6931
		{
			std::string txt = Opening(c, false);
			const int   mood = c.e.mood;
			const auto& price = c.e.reason;
			if (c.e.flag) {
				if (mood > 8 && mood < 18) {
					txt += " put me on display like a fine slave to sell.";
					const bool love = c.w.mind && c.w.mind->is_love_interest();
					txt += love ? " I tried my best to look sexy, but I hope " + OwnerTitle(c.w) + " " + OwnerBeVerb(c.w) + " not planning to get rid of me. Hopefully no one can ever afford " + price + " gold." :
					              " I tried my best to look like prime merchandise and make " + OwnerTitle(c.w) + " proud. Apparently I am worth " + price + " gold.";
				} else if (c.e.respectful) {
					txt += " put me on display, it seems I might be up for sale. I guess I have to look my best if I want to find a better owner. Is anyone willing to pay " + price +
					       " gold to rescue me?";
				} else {
					txt += " put me on display like a piece of meat to sell. " + Cap(OwnerDemonstrative(c.w)) + " " + OwnerBadName(c.w) +
					       " treats us like nothing but cattle. I am not sure anyone wants to know, but supposedly the cattle is worth " + price + " gold.";
				}
			} else {
				txt += " wanted to put me on display like I was a lowly slave. " + Cap(OwnerDemonstrative(c.w)) + " " + OwnerBadName(c.w) +
				       " treats us like nothing but cattle. Well, no one will buy me, I am a free person!";
			}
			const int n = c.e.ntimes;
			if (n > 3) {
				txt += " " + Cap(OwnerPronoun(c.w)) + " " + OwnerHaveVerb(c.w) + " something on " + OwnerPossessive(c.w) + " mind, because it's far from the first time.";
			} else if (n > 2) {
				txt += " It was the third time in a row, I think I heard about potential buyers.";
			} else if (n > 1) {
				txt += " It's the second time, something is happening...";
			}
			c.e.txt = txt;
		}

		std::string Sentence(const std::string& a_text)  // the free text DOM_Actor passed in (local_level_type), as its own sentence
		{
			const auto t = Trim(a_text);
			return t.empty() ? "" : " " + t;
		}

		void Check(Ctx& c)  // 6984
		{
			std::string txt = Opening(c, false);
			const int   n = c.e.ntimes;
			if (c.e.flag) {
				txt += " approached me to check " + OwnerPossessive(c.w) + " sex slave";
				txt += n > 1 ? "." : c.e.type == "back" ? ", from the back." : c.e.type == "floor" ? ", and lay next to me." : ".";
				txt += Sentence(c.e.reason);
				txt += n > 3 ? " It has been like that for many times now, and I am starting to enjoy it. What's wrong with me?" :
				       n > 2 ? " It was the third time in a row. Am I starting to enjoy it?" :
				       n > 1 ? " It's the second time, what's wrong with me?" :
				               "";
			} else {
				txt += " approached me with " + OwnerPossessive(c.w) + " dirty hands. I immediately set boundaries, " + OwnerDemonstrative(c.w) + " " + OwnerBadName(c.w) +
				       " better keeps " + OwnerPossessive(c.w) + " hands to " + OwnerObjective(c.w) + "self.";
				txt += n > 3 ? " It has been like that for many times now, but I keep pushing " + OwnerObjective(c.w) + " away." :
				       n > 2 ? " It was the third time in a row, " + OwnerPronoun(c.w) + " doesn't seem to understand." :
				       n > 1 ? " It's the second time, " + OwnerPronoun(c.w) + " " + OwnerHaveVerb(c.w) + " to stop now!" :
				               "";
			}
			c.e.txt = txt;
		}

		void Kiss(Ctx& c)  // 7043
		{
			std::string txt = Opening(c, false);
			const int   n = c.e.ntimes;
			if (c.e.flag) {
				txt += n > 1 ? " came to give me a kiss." : " came to give me a " + c.e.type + " kiss.";
				txt += Sentence(c.e.reason);
				txt += n > 3 ? " It has been like that for many times now." : n > 2 ? " It was the third time in a row." : n > 1 ? " It's the second time, what's going on?" : "";
			} else {
				txt += " approached me trying to put " + OwnerPossessive(c.w) + " dirty lips on mine. I immediately set boundaries, " + OwnerDemonstrative(c.w) + " " +
				       OwnerBadName(c.w) + " better not try anything like that again.";
				txt += n > 3 ? " It has been like that for many times now, but I keep pushing " + OwnerObjective(c.w) + " away." :
				       n > 2 ? " It was the third time in a row, " + OwnerPronoun(c.w) + " doesn't seem to understand." :
				       n > 1 ? " It's the second time, " + OwnerPronoun(c.w) + " " + OwnerHaveVerb(c.w) + " to stop now!" :
				               "";
			}
			c.e.txt = txt;
		}

		void GivePromise(Ctx& c)  // 7097
		{
			const auto& reason = c.e.reason;
			std::string txt = Opening(c, false) + " promised me " + reason + ".";
			const auto  p = OwnerPronoun(c.w);
			txt += reason == "rapture"   ? " Apparently, " + p + " " + OwnerHaveVerb(c.w) + " a very high opinion of " + OwnerObjective(c.w) + "self." :
			       reason == "pain"      ? std::string(" I guess that's only if I don't behave. It could be worth a shot.") :
			       reason == "sacrifice" ? " I guess " + p + " meant figuratively, or " + p + " " + OwnerBeVerb(c.w) + " crazier than I thought." :
			                               std::string(" I guess that's only if I behave. It could be worth a shot.");
			const int n = c.e.ntimes;
			txt += n > 3 ? std::string(" It has been too many times, I am not sure I trust those promises anymore.") :
			       n > 2 ? " It was the third time in a row, should I still believe " + OwnerObjective(c.w) + "?" :
			       n > 1 ? std::string(" It's the second time. Are we still talking about the same promise?") :
			               std::string();
			c.e.txt = txt;
		}

		void KeptPromise(Ctx& c)  // 7138
		{
			const auto& reason = c.e.reason;
			std::string txt = Opening(c, false) + " kept " + OwnerPossessive(c.w) + " promise of giving me " + reason + ".";
			if (reason == "pain" || reason == "sacrifice") {
				txt += " I guess I deserved it.";
			} else {
				switch (c.idx % 4) {
				case 0:
					txt += " I am honestly quite surprised!";
					break;
				case 1:
					txt += " I wonder what's going on in " + OwnerPossessive(c.w) + " mind.";
					break;
				case 2:
					txt += " Maybe there is still some hope in there.";
					break;
				default:
					txt += " " + Cap(OwnerBeVerb(c.w)) + " " + OwnerPronoun(c.w) + " trying to mess with my mind?";
					break;
				}
			}
			EndingSentence(c, txt);
			c.e.txt = txt;
		}

		void Bathing(Ctx& c)  // 7193
		{
			const auto& type = c.e.type;
			const bool  bathed = Has(type, "target");
			const bool  bathing = Has(type, "client");
			std::string txt = Opening(c, false);
			// DoM bug, fixed: the dirt level was StringUtil.AsOrd(text)*10 for a short text and 100 for a long one: the
			// float DOM_Actor.dirty_level converted to text is always long, so every slave was "really filthy". The
			// number is read.
			const int dirt = ParseInt(c.e.reason);
			const auto p = OwnerPronoun(c.w);
			if (!c.e.flag) {
				txt += bathed  ? " told me " + p + " will give me a bath. Really?" :
				       bathing ? " told me I should give " + OwnerObjective(c.w) + " a bath. Why would I do that?" :
				                 " told me to clean myself. In this cold, " + OwnerBeVerb(c.w) + " " + p + " crazy?";
				if (!bathing) {
					txt += dirt >= 100 ? " Though, " + p + " " + OwnerBeVerb(c.w) + " right, I smell worse than a dirty mammoth." :
					       dirt >= 50  ? std::string(" Though, I must admit, I could use a nice bath.") :
					                     std::string(" I am not sure the water was even cleaner than me.");
				}
				EndingSentence(c, txt);
			} else {
				txt += bathed  ? " proceeded to give me a bath. Is " + p + " prepping me for a sale?" :
				       bathing ? " ordered me to give " + OwnerObjective(c.w) + " a bath. I had no choice but to do it" :
				                 std::string(" forced me to clean myself");
				if (!bathing) {
					txt += dirt >= 100 ? ". It could have been in a brown puddle, but I didn't care so much because I was really filthy" :
					       dirt >= 50  ? ". The water was crystal clear. Plus, I must admit I needed it" :
					                     ". Was the water even clean? I felt so exposed";
				}
				EndingAnd(c, txt);
			}
			const int  n = c.e.ntimes;
			const bool r = c.e.respectful;
			const auto who = r ? OwnerTitle(c.w) : OwnerBadName(c.w);
			if (n > 3) {
				txt += bathing    ? " It has been too many times, " + who + " " + OwnerBeVerb(c.w) + " not that dirty." :
				       dirt < 50  ? (r ? " It has been too many times, I am not that dirty " + who + "." : " It has been too many times, I am not that dirty, you " + who + ".") :
				                    (r ? " It has been too many times, get used to the smell " + who + "!" : " It has been too many times, get used to the smell, you " + who + "!");
			} else if (n > 2) {
				txt += bathing    ? " It was the third time in a row, " + who + " starts to have a weird smell, is that soap?" :
				       c.e.flag   ? std::string(" It was the third time in a row, I start to have a weird smell, is that soap?") :
				                    std::string(" It was the third time in a row, and yes, I know, I don't smell like roses.");
			} else if (n > 1) {
				if (c.e.flag) {
					txt += bathing ? " It was the second time, " + who + " really likes taking baths, heh!" : std::string(" It was the second time, was that really useful?");
				} else {
					txt += r ? " It was the second time, please do not insist " + who + "!" : " It was the second time, mind your own business, you " + who + "!";
				}
			}
			c.e.txt = txt;
		}

		std::string PlaceText(const std::string& a_place, bool a_brand, bool a_success)
		{
			if (a_place == "city") {
				return a_brand ? " It was in the middle of a city. With all those people around" :
				                 std::string(", in the middle of a city. With all those people around") + (a_success ? ", I felt so exposed" : ", like I was going to put on a show");
			}
			if (a_place == "dungeon") {
				return a_brand ? " It was in a damp and scary dungeon" : std::string(", in a damp and scary dungeon") + (a_success ? "" : ", in front of who knows what");
			}
			return a_brand ? " It was somewhere, lost in the wilderness" : std::string(", right there, out in the wilderness") + (a_success ? "" : ", I would have caught a cold for sure");
		}

		void Strip(Ctx& c)  // 7343
		{
			std::string txt = Opening(c, false);
			if (c.e.type == "strip") {
				txt += c.e.flag ? " forced me to strip" : " told me to strip";
			} else {
				static constexpr const char* k[10] = { " and proceeded to", " and started to", " and decided to", " and seemed determined to", " and began to",
					" and suddenly tried to", " with a weird grin on %s face and started to", " and tried to", " and without warning proceeded to", " angrily and began to" };
				std::string v = k[c.idx % 10];
				if (const auto at = v.find("%s"); at != std::string::npos) {
					v = v.substr(0, at) + OwnerPossessive(c.w) + v.substr(at + 2);
				}
				txt += " came to me" + v + " rip my clothes off";  // DoM bug, fixed: "came to me  and proceeded to  rip"
			}
			txt += PlaceText(c.e.reason, false, c.e.flag);
			EndingAnd(c, txt);
			const int n = c.e.ntimes;
			txt += n > 3 ? " Then I got to put my clothes back on and take them off again, and again, finally I lost count!" :
			       n > 2 ? " Then I got to put my clothes back on and take them off again, and on and off again!" :
			       n > 1 ? " Then I got to put my clothes back on, but soon after I was asked to take them off again!" :
			               "";
			c.e.txt = txt;
		}

		void Brand(Ctx& c)  // 7447
		{
			static constexpr const char* k[5] = { " and began approaching it to my ", " and started approaching it to my ", " and decided to aim for my ",
				" and seemed determined to aim for my ", " and without warning approached it to my " };
			std::string txt = Opening(c, false) + " came to me with a hot branding iron" + k[c.idx % 5] + c.e.type + ", that was VERY painful!";
			txt += PlaceText(c.e.reason, true, true);
			EndingAnd(c, txt);
			const int n = c.e.ntimes;
			txt += n > 3 ? " I might not have a single square inch of skin left, because apparently one branding was not enough, now I am all covered in branding iron marks." :
			       n > 2 ? " My whole body is sore, because apparently I needed three branding iron marks." :
			       n > 1 ? " Apparently one branding was not enough, so I got two." :
			               "";
			c.e.txt = txt;
		}

		// Collar 7523 / Gag 7577 / Blindfold 7631 / Plug 7694
		void Device(Ctx& c, const std::string& a_did, const char* a_kink, const char* a_done)
		{
			std::string txt = Opening(c, false) + a_did;
			EndingAnd(c, txt);
			const int  n = c.e.ntimes;
			const auto p = OwnerPronoun(c.w);
			// DoM bug, fixed: the "many times" sentence had no leading space, "Why would I need to collared ...", and
			// the plug's texts were copies of the blindfold's
			txt += n > 3 ? " " + Cap(p) + " might have a kink of " + a_kink + " people, because " + p + " would not stop taking it on and off." :
			       n > 2 ? std::string(" Why would I need to be ") + a_done + " three times?" :
			       n > 1 ? " Later I thought " + p + " would remove it, but no, I got " + a_done + " again." :
			               "";
			c.e.txt = txt;
		}

		const char* Verb4(int a_idx)
		{
			static constexpr const char* k[4] = { " proceeded to", " started to", " decided to", " began to" };
			return k[a_idx % 4];
		}
	}

	// ========================================================================================== entry points

	void SetEntryText(Who& a_who, int a_idx)  // SetTextSlaveAbuse 3574
	{
		if (!a_who.mem || a_idx < 0 || a_idx >= static_cast<int>(a_who.mem->entries.size())) {
			return;
		}
		Ctx c = Prologue(a_who, a_idx);
		switch (c.e.cat) {
		case 0:
			Salute(c);
			break;
		case 2:
			Praise(c);
			break;
		case 3:
			Insult(c);
			break;
		case 4:
			Flatter(c);
			break;
		case 5:
			Comfort(c);
			break;
		case 6:
			GivePromise(c);
			break;
		case 7:
			KeptPromise(c);
			break;
		case 8:
			Threaten(c);
			break;
		case 9:
			Scold(c);
			break;
		case 10:
			Bathing(c);
			break;
		case 11:
			Rape(c);
			break;
		case 12:
			Sex(c);
			break;
		case 13:
			Check(c);
			break;
		case 14:
			Kiss(c);
			break;
		case 15:
			Masturbate(c);
			break;
		case 16:
			Pose(c);
			break;
		case 17:
			Combat(c);
			break;
		case 18:
			Tied(c);
			break;
		case 19:
			Pricing(c);
			break;
		case 20:
			Friendship(c);
			break;
		case 21:
			LostFriendship(c);
			break;
		case 23:
			Drunk(c);
			break;
		case 24:
			Order(c, " told me to be silent.", " told me I was now allowed to speak again.");
			break;
		case 25:
			Order(c, " told me to be respectful.", " told me I was now allowed to address " + OwnerObjective(a_who) + " as I want.");
			break;
		case 26:
			Order(c, " told me I was now subject to orgasm control.", " told me I was now allowed to orgasm as I wished.");
			break;
		case 27:
			Orgasm(c);
			break;
		case 28:
			Ashamed(c);
			break;
		case 29:
			Shock(c);
			break;
		case 30:
			Broken(c);
			break;
		case 31:
			InLove(c);
			break;
		case 32:
			Chat(c);
			break;
		case 33:
			Order(c, " told me to walk like a dog.", " told me I was now allowed to walk as a human being.");  // DoM: "to be walk like a dog"
			break;
		case 36:
			Drugged(c, false);
			break;
		case 37:
			Drugged(c, true);
			break;
		case 38:
			NewCapture(c);
			break;
		case 39:
			NewRecruit(c);
			break;
		case 40:
			TrainingStatusUpdate(c);
			break;
		case 41:
			KinkText(c, 0);
			break;
		case 42:
			KinkText(c, 1);
			break;
		case 43:
			KinkText(c, 2);
			break;
		case 44:
			Jail(c);
			break;
		case 45:
			Sweep(c);
			break;
		case 46:
			Work(c);
			break;
		case 49:
			Strip(c);
			break;
		case 50:
			Device(c, " forced me to wear a collar. I felt so degraded", "collaring", "collared");
			break;
		case 51:
			Device(c, " forced me to wear a gag. I felt so powerless", "gagging", "gagged");
			break;
		case 52:
			// DoM bug, fixed: "proceeded to  blinded me"
			Device(c, std::string(Verb4(c.idx)) + " blind me with a piece of cloth. I was utterly helpless", "blindfolding", "blindfolded");
			break;
		case 53:
			Brand(c);
			break;
		case 54:
		case 55:
			// DoM bug, fixed: "insert anal into my ass" - the reason (anal / vaginal) was written as the object
			Device(c, std::string(Verb4(c.idx)) + (c.e.reason == "anal" ? " insert a plug into my ass. It kind of hurt" : " insert a plug into my most intimate parts. It was so degrading"),
				"plugging", "plugged");
			break;
		case 60:
			Virginity(c);
			break;
		default:  // 1 and anything unknown (3692)
			Punishment(c);
			break;
		}
	}

	std::string EntryText(Who& a_who, int a_idx)  // TextSlaveAbuse 3553
	{
		if (!a_who.mem || a_idx < 0 || a_idx >= static_cast<int>(a_who.mem->entries.size())) {
			return "";
		}
		auto& e = a_who.mem->entries[static_cast<std::size_t>(a_idx)];
		if (e.txt.empty()) {
			SetEntryText(a_who, a_idx);
		}
		return e.txt;
	}

	void SetCaptureText(Who& a_who)  // SetTextSlaveCapture 4003
	{
		if (!a_who.mem) {
			return;
		}
		auto&       m = *a_who.mem;
		const int   mood = m.capture_mood;
		std::string txt = "On " + GameTimeToString(m.capture_time) + " in " + m.capture_location + ", I was " + m.capture_type + ".";
		if (mood <= 9 || (mood >= 18 && mood < 21)) {  // broken or below, or defiant, proud, crushed
			txt += " Then " + OwnerDemonstrative(a_who) + " crazy " + OwnerBadName(a_who) + ", named " + Player() + ", tells me I am " + OwnerPossessive(a_who) + " slave!";
			// DoM bug, fixed: before the slave was told (capture mood -1, 0) the text said "I was so unknown mood" /
			// "I was so empty minded"
			if (mood > 0) {
				txt += " I was so " + MoodStatus(mood) + ".";
			}
		} else if (mood >= 14 && mood < 18) {
			txt += " Then " + OwnerTitle(a_who) + " " + Player() + " came and told me " + OwnerPronoun(a_who) + " wants me as " + OwnerPossessive(a_who) +
			       " slave. I am so in love with " + OwnerObjective(a_who) + " I could not refuse!";
		} else if (mood == 13) {
			txt += " Then " + OwnerTitle(a_who) + " " + Player() + " came and told me " + OwnerPronoun(a_who) + " wants me at " + OwnerPossessive(a_who) +
			       " service. I could not refuse!";
		} else {
			txt += " Then " + OwnerDemonstrative(a_who) + " " + OwnerBadName(a_who) + ", named " + Player() + ", tells me I am " + OwnerPossessive(a_who) + " slave!";
			txt += " I was a bit surprised to say the least";
			txt += mood == 10 ? "." : ", but I am " + MoodStatus(mood) + ".";
		}
		m.capture_txt = txt;
	}

	std::string CaptureText(Who& a_who)  // TextSlaveCapture 3844 (the recruit text of a slaver: SetTextSlaverRecruit 4039)
	{
		if (!a_who.mem) {
			return "This is my diary.";
		}
		if (a_who.mem->capture_txt.empty()) {
			SetCaptureText(a_who);
		}
		return a_who.mem->capture_txt;
	}

	std::string PresentationText(Who& a_who)  // TextSlavePresentation 3772 / SetTextSlavePresentation 3789
	{
		if (!a_who.mem) {
			return "My name is " + Name(a_who.actor);
		}
		auto& m = *a_who.mem;
		if (!m.origin_txt.empty()) {
			return m.origin_txt;
		}
		const auto  name = Name(a_who.actor);
		std::string txt;
		static constexpr const char* k[] = { "If you're not me, please return this diary to %s.", "This is where I will write about all my fears and hopes.", "My dear diary,",
			"Dear reader, welcome to my diary,", "Let's start with the beginning,", "This is my diary, read if you dare.",
			"To the stranger who found my diary, please do not read further!", "This diary will contain everything about my most unfathomable side.",
			"My diary from my first days of adventuring,", "A diary about me and everything else,", "Let's start the journey,", "My diary, with one entry per day," };
		const int pick = PickByTraits(a_who, { kExt, kHon, kEmo, kAgr, kCon, kOpe, kSen, kSub, kTou, kBol, kSma, kWil });
		if (pick >= 0) {
			txt = k[pick];
			if (const auto at = txt.find("%s"); at != std::string::npos) {
				txt = txt.substr(0, at) + name + txt.substr(at + 2);
			}
		} else {
			txt = RandomFloat() < 0.5f ? "This is my diary," : "This is the diary of " + name + ",";
		}
		txt += " I am " + name + " from " + (m.capture_origin.empty() ? m.capture_location : m.capture_origin) + ".";
		if (!m.capture_occupation.empty()) {
			txt += " I am " + m.capture_occupation + ".";
		}
		m.origin_txt = txt;
		return txt;
	}

	// TextSlaveJournal1 3697 / TextSlaveJournal2 3709: the actor's journal (JSON or default) split in two at the
	// sentence nearest the middle
	std::string Journal1(Who& a_who)
	{
		if (!a_who.mem) {
			return "";
		}
		auto& m = *a_who.mem;
		if (m.journal1_txt.empty()) {
			const auto msg = Personality::ActorJournal(a_who.actor, false);
			const int  split = FindSplitPoint(msg);
			m.journal1_txt = split < 0 ? msg : msg.substr(0, static_cast<std::size_t>(split) + 1);
			m.description_txt = Personality::ActorJournal(a_who.actor, true);
		}
		return m.journal1_txt;
	}

	std::string Journal2(Who& a_who)
	{
		if (!a_who.mem) {
			return "";
		}
		auto& m = *a_who.mem;
		if (m.journal2_txt.empty()) {
			const auto msg = Personality::ActorJournal(a_who.actor, false);
			const int  split = FindSplitPoint(msg);
			if (split < 0) {
				m.journal2_txt = " ";
			} else {
				std::size_t start = static_cast<std::size_t>(split) + 1;
				while (start < msg.size() && msg[start] == ' ') {
					++start;
				}
				m.journal2_txt = msg.substr(start);
				if (m.journal2_txt.empty()) {
					m.journal2_txt = " ";
				}
			}
		}
		return Trim(m.journal2_txt);
	}

	std::string ThisIsInteresting()  // 5992
	{
		static constexpr const char* k[20] = { "I wasn't expecting this...", "There's something there...", "It felt... different.", "This was... unexpected.",
			"Well... this is new.", "Now, that was a strange feeling...", "Something felt different...", "What was this...?", "It felt strangely nice...",
			"I could get used to it...", "Maybe this isn't so bad...", "I didn't expect this...", "Why did it feel so... right?", "Something's changing...",
			"This was interesting...", "Now this was something new...", "This was different...", "I think I kind of liked it...", "Maybe there's something to this...",
			"So this is what it's like..." };
		return k[RandomInt(0, 19)];
	}

	// ========================================================================================== the ledger

	void ClearLedgerCache()  // ClearPlayerMemory 628
	{
		auto& q = TheLedger();
		q.training_txt.clear();
		q.value_txt.clear();
		q.location_txt.clear();
	}

	namespace
	{
		std::string HeShe(int a_gender) { return (a_gender % 2) == 1 ? "she" : "he"; }
		std::string HimHer(int a_gender) { return (a_gender % 2) == 1 ? "her" : "him"; }
		std::string HisHer(int a_gender) { return (a_gender % 2) == 1 ? "her" : "his"; }

		// "she was so <mood>" for a mood worth telling (everywhere: mood > 0 && mood != 10)
		std::string SoMood(int a_gender, int a_mood, const char* a_lead = ", ")
		{
			return a_mood > 0 && a_mood != 10 ? std::string(a_lead) + HeShe(a_gender) + " was so " + MoodStatus(a_mood) : "";
		}

		std::string FirstCapture()  // TextPlayerFirstCapture 2353 / SetTextPlayerFirstCapture 2365
		{
			auto& q = TheLedger();
			if (!q.start_txt.empty()) {
				return q.start_txt;
			}
			if (q.start_time == 0.0f) {
				return "I don't have any slave yet. I should probably go hunting.";
			}
			std::string txt = "My first capture was on " + GameTimeToString(q.start_time) + ".";
			if (q.start_actor) {
				txt += " " + Cap(HisHer(q.start_gender)) + " name was " + q.start_name + ", I found " + HimHer(q.start_gender) + " while I was in " + q.start_loc;
				// DoM bug, fixed: "if quest_start_mood <= 0" told the mood only when it was unknown ("so unknown mood")
				txt += SoMood(q.start_gender, q.start_mood) + ".";
			}
			q.start_txt = txt;
			return txt;
		}

		std::string LastCapture()  // TextPlayerLastCapture 2392 / SetTextPlayerLastCapture 2484
		{
			auto& q = TheLedger();
			if (!q.last_txt.empty()) {
				return q.last_txt;
			}
			if (q.last_time == 0.0f) {
				return q.start_time != 0.0f ? "That was fun, let's try it again." : "";
			}
			std::string txt = "My last capture was " + ElapsedTimeString(q.last_time) + ".";
			if (q.last_actor) {
				// DoM bug, fixed: the last capture was told with the FIRST capture's gender and place, "she" for a man,
				// and only when the mood was unknown
				txt += " " + Cap(HisHer(q.last_gender)) + " name was " + q.last_name + ", I found " + HimHer(q.last_gender) + " in " + q.last_loc;
				txt += SoMood(q.last_gender, q.last_mood) + ".";
			}
			q.last_txt = txt;
			return txt;
		}

		std::string TotalCapture()  // TextPlayerTotalCapture 2510 / SetTextPlayerTotalCapture 2519
		{
			auto& q = TheLedger();
			if (!q.total_txt.empty()) {
				return q.total_txt;
			}
			if (q.start_time == 0.0f) {
				return "";
			}
			const auto  slaves = Slaves();
			const int   n = static_cast<int>(slaves.size());
			std::string txt;
			if (n == 0) {
				txt = "It seems like I got rid of all my slaves.";
			} else if (n == 1) {
				// DoM bug, fixed: the one slave was named from the LAST capture, who may be gone; the slave held is named
				txt = "I have one slave. " + Cap(HisHer(ActorSex(slaves[0]))) + " name is " + Name(slaves[0]) + ". It's a good start.";
			} else {
				txt = std::format("I am the proud owner of {} slaves.", n);
			}
			if (q.total_capture > 1) {
				txt += std::format(" I captured a total of {} slaves.", q.total_capture);
			}
			if (q.total_capture >= 6) {
				if (q.total_male == 0) {
					txt += " All females, it seems I have a soft spot for them.";
				} else if (q.total_female == 0) {
					txt += " All males, it seems I have a soft spot for them.";
				} else if (q.total_female == 1) {
					txt += std::format(" One female and {} males.", q.total_male);
				} else if (q.total_male == 1) {
					txt += std::format(" {} females and one male.", q.total_female);
				} else {
					txt += std::format(" {} females and {} males.", q.total_female, q.total_male);
				}
			} else if (q.total_capture >= 3) {
				if (q.total_female == n) {
					txt += " All females.";
				} else if (q.total_male == n) {
					txt += " All males.";
				}
			}
			q.total_txt = txt;
			return txt;
		}

		// the "I have one ... / I have 3 ..., 2 ... slaves." summary of SetTextPlayerTrainingLevel 2573,
		// SetTextSlavesBehaviour 2677 and SetTextSlavesMood 2752
		struct Count
		{
			std::map<int, int> n;
			std::string        firstName;
			int                first{ -1 };
			bool               mult{ false };
			void               Add(int a_index, RE::Actor* a_actor)
			{
				if (a_index < 0) {
					return;
				}
				n[a_index] += 1;
				if (first < 0) {
					first = a_index;
					firstName = Name(a_actor);
				} else if (first != a_index) {
					mult = true;
				}
			}
			std::string List(const std::function<std::string(int)>& a_name) const
			{
				std::string txt = "I have";
				bool        firstItem = true;
				for (const auto& [idx, ns] : n) {
					txt += firstItem ? "" : ",";
					firstItem = false;
					txt += ns == 1 ? " one " + a_name(idx) : std::format(" {} ", ns) + a_name(idx);
				}
				return txt + " slaves.";
			}
		};

		std::string TrainingLevel()  // 2565 / 2573
		{
			auto& q = TheLedger();
			if (!q.training_txt.empty()) {
				return q.training_txt;
			}
			const auto slaves = Slaves();
			if (slaves.empty()) {
				return q.training_txt = "Here I will write a short status of my progression.";
			}
			Count c;
			bool  fresh = true, trained = true, ready = true;
			for (auto* a : slaves) {
				auto      w = Find(a, false);
				const int s = TrainingStatus(w);
				c.Add(s, a);
				fresh = fresh && s <= 1;
				trained = trained && s >= 20;
				ready = ready && s >= 27;
			}
			std::string txt;
			if (!c.mult) {
				const int idx = c.first;
				txt = slaves.size() == 1 ? "I have one " + TrainingStatusName(idx) + " slave, " + c.firstName + "." :
				                           std::format("I have {} ", slaves.size()) + TrainingStatusName(idx) + " slaves.";
				txt += idx >= 27 ? " It can not get better than that!" : idx >= 20 ? " A bit more effort and they will all be enraptured." :
				       idx <= 1  ? " I still have a lot of training to do." :
				                   " It's coming into shape.";
			} else {
				txt = c.List([](int i) { return TrainingStatusName(i); });
				txt += ready ? " It can not get better than that!" : trained ? " A bit more training and they will all be enraptured." :
				       fresh ? " I still have a lot of training to do." :
				               " It's coming into shape.";
			}
			return q.training_txt = txt;
		}

		int BehaviourIndex(RE::Actor* a_actor)  // DOM_Actor.GetBehaviourIndex per behaviour state (behaviourstatus list)
		{
			using B = Registry::Behaviour;
			const auto* person = Registry::Find(a_actor);
			switch (person ? person->behaviour : B::None) {
			case B::Tied:
				return 39;  // do_nothing_tied
			case B::Follow:
				return 7;
			case B::Wait:
				return 6;
			case B::Sandbox:
				return 5;
			case B::Pose:
				return 12;
			case B::Work:
				return 36;
			case B::Caged:
				return 38;
			case B::Fleeing:
				return 10;
			case B::Bagged:
				return 3;
			case B::Chained:
				return 15;
			case B::Restrained:
				return 17;
			default:
				return 0;
			}
		}

		std::string Behaviour()  // 2668 / 2677
		{
			auto& q = TheLedger();
			if (!q.behaviour_txt.empty()) {
				return q.behaviour_txt;
			}
			const auto slaves = Slaves();
			if (slaves.empty()) {
				return q.behaviour_txt = "Here I will write what I do with my stock.";
			}
			Count c;
			for (auto* a : slaves) {
				c.Add(BehaviourIndex(a), a);
			}
			if (!c.mult) {
				return q.behaviour_txt = slaves.size() == 1 ? "I have one slave " + BehaviourStatus(c.first) + ", " + c.firstName + "." :
				                                             std::format("I have {} slaves ", slaves.size()) + BehaviourStatus(c.first) + ".";
			}
			// DoM bug, fixed: the mixed list read "I have one waiting, 2 following slaves." - the status words describe
			// slaves ("slaves waiting"), so each count names its slaves
			std::string txt = "I have";
			bool        first = true;
			for (const auto& [idx, ns] : c.n) {
				txt += first ? "" : ",";
				first = false;
				txt += ns == 1 ? " one slave " + BehaviourStatus(idx) : std::format(" {} slaves ", ns) + BehaviourStatus(idx);
			}
			return q.behaviour_txt = txt + ".";
		}

		std::string Moods()  // 2743 / 2752
		{
			auto& q = TheLedger();
			if (!q.mood_txt.empty()) {
				return q.mood_txt;
			}
			const auto slaves = Slaves();
			if (slaves.empty()) {
				return q.mood_txt = "Here I will write how my slaves are doing.";
			}
			Count c;
			for (auto* a : slaves) {
				c.Add(MoodIndex(Find(a, false)), a);
			}
			if (c.first < 0) {
				return q.mood_txt = "Here I will write how my slaves are doing.";
			}
			if (!c.mult) {
				return q.mood_txt = slaves.size() == 1 ? "I have one slave " + MoodStatus(c.first) + ", " + c.firstName + "." :
				                                        std::format("I have {} slaves ", slaves.size()) + MoodStatus(c.first) + ".";
			}
			return q.mood_txt = c.List([](int i) { return MoodStatus(i); });
		}

		int Price(RE::Actor* a_actor)  // DOM_Generator.getActorPrice 8371
		{
			auto* av = a_actor->AsActorValueOwner();
			if (!av) {
				return 100;
			}
			const float base = (av->GetBaseActorValue(RE::ActorValue::kHealth) + av->GetBaseActorValue(RE::ActorValue::kStamina) +
			                    av->GetBaseActorValue(RE::ActorValue::kMagicka));  // (h/100 + s/100 + m/100) * 100
			const auto rank = [&](const char* a_faction) { return static_cast<float>(std::max(0, Registry::Rank(a_actor, a_faction))); };
			float train = 1.0f;
			train *= rank("DOMTrainSubmission") / 60.0f + 0.34f;
			train *= rank("DOMTrainResignation") / 60.0f + 0.34f;
			train *= rank("DOMTrainHumiliation") / 60.0f + 0.34f;
			train *= rank("DOMTrainRespect") / 60.0f + 0.34f;
			train += rank("DOMTrainAnal") / 200.0f + rank("DOMTrainOral") / 200.0f + rank("DOMTrainVaginal") / 200.0f;
			const int combat = Registry::Rank(a_actor, "DOMTrainCombat");  // GetFactionRankFloat: a negative rank is 256 + rank
			train += (combat < 0 && combat != Registry::kNotMember ? 256.0f + combat : static_cast<float>(std::max(0, combat))) / 100.0f;
			train += rank("DOMTrainPose") / 150.0f + rank("DOMTrainHouse") / 200.0f + rank("DOMTrainAnger") / 200.0f + rank("DOMTrainFear") / 200.0f +
			         rank("DOMTrainWorking") / 200.0f;
			train += 1.0f;
			const auto* npc = a_actor->GetActorBase();
			const float weight = (npc ? npc->GetWeight() : 50.0f) / 50.0f + 0.5f;
			float       mood = 0.25f;
			if (Registry::In(a_actor, "DOMMoodBroken")) {
				mood = 0.5f;
			} else if (Registry::In(a_actor, "DOMMoodLoyal")) {
				mood = 0.75f;
			} else if (Registry::In(a_actor, "DOMMoodInlove")) {
				mood = 1.0f;
			}
			const float value = base * Personality::RaceSexMultiplier(a_actor) * train * weight;
			return std::max(100, static_cast<int>(mood * value) + 100);
		}

		std::string Value()  // TextSlavesValue 2820 / SetTextSlavesValue 2829
		{
			auto& q = TheLedger();
			if (!q.value_txt.empty()) {
				return q.value_txt;
			}
			const auto slaves = Slaves();
			if (slaves.empty()) {
				return q.value_txt = "Here I will write the value of my stock.";
			}
			struct V
			{
				int         value;
				int         sex;
				std::string name;
			};
			std::vector<V> all;
			int            total = 0;
			for (auto* a : slaves) {
				const int v = Price(a);
				total += v;
				all.push_back({ v, ActorSex(a), Name(a) });
			}
			std::ranges::stable_sort(all, [](const V& l, const V& r) { return l.value > r.value; });
			if (all.size() == 1) {
				return q.value_txt = std::format("The value of my slave {} is {} gold.", all[0].name, all[0].value);
			}
			std::string txt = std::format("My best slave is {}, {} is worth {} gold.", all[0].name, HeShe(all[0].sex), all[0].value);
			txt += std::format(" Next to best is {} and {} is worth {} gold.", all[1].name, HeShe(all[1].sex), all[1].value);
			if (all.size() > 2) {
				txt += std::format(" Also worth mentioning is {} with a value of {} gold", all[2].name, all[2].value);
				txt += all.size() > 3 ? std::format(" and {} who is worth {} gold.", all[3].name, all[3].value) : ".";
			}
			// DoM bug, fixed: without a third slave the text closed with a lone "." after the second sentence's own
			txt += std::format(" For my {} slaves, I could get {} gold.", all.size(), total);
			return q.value_txt = txt;
		}

		// SetTextSlavesLocation 2931 / SetTextSlavesOrigin 2997: "I have 2 slaves in X, one in Y and 3 in Z."
		std::string Places(const std::vector<std::string>& a_places, const char* a_word)
		{
			std::vector<std::pair<std::string, int>> counts;
			for (const auto& p : a_places) {
				const auto it = std::ranges::find_if(counts, [&](const auto& c) { return c.first == p; });
				if (it != counts.end()) {
					it->second += 1;
				} else if (counts.size() < 12) {
					counts.emplace_back(p, 1);
				}
			}
			std::string txt;
			for (std::size_t i = 0; i < counts.size(); ++i) {
				const auto& [place, n] = counts[i];
				const std::string what = n == 1 ? "one" : std::to_string(n);
				if (i == 0) {
					txt += n == 1 ? std::string("I have one slave ") + a_word + " " + place : std::format("I have {} slaves {} {}", n, a_word, place);
				} else if (i + 1 == counts.size()) {
					txt += " and " + what + " " + a_word + " " + place;
				} else {
					txt += ", " + what + " " + a_word + " " + place;
				}
			}
			return txt + ".";
		}

		std::string Location()  // 2923
		{
			auto& q = TheLedger();
			if (!q.location_txt.empty()) {
				return q.location_txt;
			}
			const auto slaves = Slaves();
			if (slaves.empty()) {
				return q.location_txt = "Here I will write where my slaves are stored.";
			}
			std::vector<std::string> places;
			for (auto* a : slaves) {
				places.push_back(LocationName(a));
			}
			return q.location_txt = Places(places, "in");
		}

		std::string Origin()  // 2987
		{
			auto& q = TheLedger();
			if (!q.origin_txt.empty()) {
				return q.origin_txt;
			}
			const auto slaves = Slaves();
			if (slaves.empty() || q.start_time == 0.0f) {
				return q.origin_txt = "Here I will write where I hunt my future slaves.";
			}
			std::vector<std::string> places;
			for (auto* a : slaves) {
				auto w = Find(a, false);
				places.push_back(w.mem && !w.mem->capture_origin.empty() ? w.mem->capture_origin : PlaceOfOrigin(a));
			}
			return q.origin_txt = Places(places, "from");
		}

		std::string Combat()  // TextSlavesCombat 3060 / SetTextSlavesCombat 3073
		{
			auto& q = TheLedger();
			if (!q.combat_txt.empty()) {
				return q.combat_txt;
			}
			if (q.start_time == 0.0f) {
				return "Here I will write about my fighting slaves.";
			}
			int        follow = 0, stand = 0;
			RE::Actor *soloFollow = nullptr, *soloStand = nullptr;
			for (auto* a : Slaves()) {
				auto w = Find(a, false);
				if (!w.mind || !w.mind->should_fight_for_player()) {
					continue;
				}
				const auto* person = Registry::Find(a);
				if (person && person->behaviour == Registry::Behaviour::Follow) {
					soloFollow = a;
					++follow;
				} else {
					soloStand = a;
					++stand;
				}
			}
			std::string txt;
			if (follow == 1) {
				txt = Name(soloFollow) + " is my bodyguard.";
			} else if (follow > 0) {
				txt = std::format("I have {} bodyguards.", follow);
			}
			// DoM bug, fixed: the second sentence followed the first without a space ("bodyguard.Lydia should ...")
			if (stand == 1) {
				txt += (txt.empty() ? "" : " ") + Name(soloStand) + (follow > 0 ? " should also fight for me" : " should fight for me") + ", but is not following me for the moment.";
			} else if (stand > 0) {
				txt += (txt.empty() ? "" : " ") + std::format("I have {} combat slaves, not following me for the moment.", stand);
			}
			if (txt.empty()) {
				txt = "Here I will write about my fighting slaves.";
			}
			return q.combat_txt = txt;
		}

		std::string SexualAbuse()  // TextSlavesSexualAbuse 3145 / SetTextSlavesSexualAbuse 3157
		{
			auto& q = TheLedger();
			if (!q.sex_txt.empty()) {
				return q.sex_txt;
			}
			if (q.sex_total == 0) {
				return "Here I will write about my sexual achievements.";
			}
			if (q.sex_mood <= 0 && q.sex_actor) {
				if (auto* a = RE::TESForm::LookupByID<RE::Actor>(q.sex_actor)) {
					q.sex_mood = MoodIndex(Find(a, false));
				}
			}
			const int   g = q.sex_gender;
			std::string txt;
			if (q.sex_total == 1) {
				// DoM bug, fixed: the single act listed "and in his ass" whenever it was anal (the condition tested
				// anal twice) and its pussy clause was written for oral + vaginal in the wrong order; the parts are joined
				// properly now
				std::vector<std::string> parts;
				if (q.sex_oral > 0) {
					parts.push_back("with " + HisHer(g) + " mouth");
				}
				if (q.sex_vaginal > 0 && g == 1) {
					parts.push_back("in her pussy");
				}
				if (q.sex_anal > 0) {
					parts.push_back("in " + HisHer(g) + " ass");
				}
				txt = "I had sex with my slave " + q.sex_name + " once";
				for (std::size_t i = 0; i < parts.size(); ++i) {
					txt += (i == 0 ? ", " : (i + 1 == parts.size() ? " and " : ", ")) + parts[i];
				}
				txt += SoMood(g, q.sex_mood) + ".";
			} else {
				if (q.total_capture == 1) {
					txt = std::format("I had sex with my slave {} {} times", q.sex_name, q.sex_total) + SoMood(g, q.sex_mood) + ".";
				} else {
					txt = std::format("I had sex with my slaves {} times.", q.sex_total);
				}
				const auto times = [&](int a_n, const char* a_where) {
					if (a_n == 1) {
						txt += std::string(" Once in the ") + a_where + ".";
					} else if (a_n > 1) {
						txt += std::format(" {} times in the {}.", a_n, a_where);
					}
				};
				times(q.sex_oral, "mouth");
				times(q.sex_vaginal, "pussy");
				times(q.sex_anal, "ass");
			}
			if (q.sex_total > 1 && q.total_capture > 1) {
				txt += " Last one to get raped was " + q.sex_name + SoMood(g, q.sex_mood) + ".";
			}
			return q.sex_txt = txt;
		}

		std::string Punishments()  // TextSlavesPunishment 3251 / SetTextSlavesPunishment 3270
		{
			auto& q = TheLedger();
			if (!q.punish_txt.empty()) {
				return q.punish_txt;
			}
			if (q.punish_time == 0.0f) {
				if (q.start_time != 0.0f) {
					const auto n = Slaves().size();
					if (n == 1) {
						return "I guess some kind of punishment is in order. So now, what could be the reason?";
					}
					if (n > 1) {
						return "I guess some kind of punishment is in order. If I don't find a good reason, they will.";
					}
				}
				return "";
			}
			std::string txt = "Last punishment was for " + q.punish_name + " " + ElapsedTimeString(q.punish_time) + ".";
			if (q.punish_actor) {
				txt += q.punish_strokes > 1 ? std::format(" {} was punished with {} strokes for {}", q.punish_name, q.punish_strokes, q.punish_reason) :
				                              " " + q.punish_name + " was punished " + PunishmentTypeDesc(q.punish_type) + " for " + q.punish_reason;
				txt += SoMood(q.punish_gender, q.punish_mood) + ".";
			}
			return q.punish_txt = txt;
		}

		std::string Praises()  // TextSlavesPraise 3296 / SetTextSlavesPraise 3315
		{
			auto& q = TheLedger();
			if (!q.praise_txt.empty()) {
				return q.praise_txt;
			}
			if (q.praise_time == 0.0f) {
				if (q.start_time != 0.0f) {
					const auto n = Slaves().size();
					if (n == 1) {
						return "I guess I could just be nice for once. Oh, who am I kidding?!";
					}
					if (n > 1) {
						return "I guess I could also be nice to them. Oh, who am I kidding?!";
					}
				}
				return "";
			}
			std::string txt = "I tried to be nice to " + q.praise_name + " " + ElapsedTimeString(q.praise_time) + ".";
			if (q.praise_actor) {
				txt += " " + q.praise_name + " was " + PraisingTypeDesc(q.praise_type) + " for " + q.praise_reason + SoMood(q.praise_gender, q.praise_mood) + ".";
			}
			return q.praise_txt = txt;
		}

		std::string Chats()  // TextSlavesChat 3337 / SetTextSlavesChat 3352
		{
			auto& q = TheLedger();
			if (!q.chat_txt.empty()) {
				return q.chat_txt;
			}
			if (q.chat_time == 0.0f) {
				return q.start_time != 0.0f ? "They say chatting with your slave is important too." : "";
			}
			// DoM bug, fixed: NotifyEndInsult / Flatter / Comforted stored the reason where the text expected the act
			// ("I useless Lydia ... Lydia was useless and told insulted"); the act and its words are told apart now
			std::string txt = "I " + q.chat_reason + " " + q.chat_name + " " + ElapsedTimeString(q.chat_time) + ".";
			if (q.chat_actor) {
				txt += " " + q.chat_name + " was " + q.chat_reason;
				if (!q.chat_type.empty()) {
					txt += q.chat_reason == "talked to" ? " about " + HisHer(q.chat_gender) + " " + q.chat_type : " (" + q.chat_type + ")";
				}
				txt += SoMood(q.chat_gender, q.chat_mood);
				txt += q.chat_status ? " and seemed to be receptive." : " but didn't seem to be receptive.";
			}
			return q.chat_txt = txt;
		}

		std::string Releases()  // TextSlavesRelease 3377 / SetTextSlavesRelease 3389
		{
			auto& q = TheLedger();
			if (!q.release_txt.empty()) {
				return q.release_txt;
			}
			// DoM bug, fixed: before the first capture the release page said "They say chatting with your slave is
			// important too." (the chat page's text)
			if (q.start_time == 0.0f) {
				return "Here I will write about the slaves I set free.";
			}
			std::string txt;
			if (q.release_time == 0.0f) {
				const auto n = Slaves().size();
				if (n == 1) {
					// DoM bug, fixed: a male first slave was "not planning on freeing <the player's own pronoun>"
					txt = "I have captured only one slave, " + q.start_name + " and I am not planning on freeing " + HimHer(q.start_gender) + ".";
				} else if (n > 1) {
					txt = "I have never freed a slave.";
				}
				return q.release_txt = txt;
			}
			if (q.release_total == 1) {
				txt = "I was nice to " + q.release_name + " and I chose to free " + HimHer(q.release_gender) + ". " + Cap(HeShe(q.release_gender)) + " was so " +
				      MoodStatus(q.release_mood) + ". I still wonder if that was the right thing to do.";
			} else if (q.release_total > 0) {
				txt = std::format("I decided to free {} slaves. Last one to be freed was {}, {} was so {}. I still wonder if that was the right thing to do.", q.release_total,
					q.release_name, HeShe(q.release_gender), MoodStatus(q.release_mood));
			}
			return q.release_txt = txt;
		}

		// Actor.HasFamilyRelationship(None): a relationship record of the base whose association type is a family one
		bool HasFamily(RE::Actor* a_actor)
		{
			auto* npc = a_actor ? a_actor->GetActorBase() : nullptr;
			if (!npc || !npc->relationships) {
				return false;
			}
			for (auto* rel : *npc->relationships) {
				if (rel && rel->assocType && rel->assocType->flags.any(RE::BGSAssociationType::FLAGS::kFamily)) {
					return true;
				}
			}
			return false;
		}

		std::string Ransoms()  // TextSlavesRansom 3432 / SetTextSlavesRansom 3447
		{
			auto& q = TheLedger();
			if (!q.ransom_txt.empty()) {
				return q.ransom_txt;
			}
			if (q.ransom_time == 0.0f && q.start_time == 0.0f) {
				return "";
			}
			std::string txt;
			if (q.ransom_total == 1) {
				txt = "I was nice to " + q.ransom_name + " and I chose to ransom " + HimHer(q.ransom_gender) + ". " + Cap(HeShe(q.ransom_gender)) + " was so " +
				      MoodStatus(q.ransom_mood) + ". I still wonder if that was the right thing to do.";
			} else if (q.ransom_total > 0) {
				txt = std::format("I decided to ransom {} slaves. Last one to be ransomed was {}, {} was so {}. That was easy earned money.", q.ransom_total, q.ransom_name,
					HeShe(q.ransom_gender), MoodStatus(q.ransom_mood));
			}
			const auto slaves = Slaves();
			if (txt.empty()) {
				if (slaves.size() == 1) {
					txt = "I have captured only one slave, " + q.start_name + " and I am not done with " + HimHer(q.start_gender) + ".";
				} else if (slaves.size() > 1) {
					txt = "I kept all the slaves I have captured for my own.";
				}
			}
			if (slaves.empty()) {
				return q.ransom_txt = txt;
			}
			// DoM bug, fixed: the one-slave family sentence was built but never added, and the many-slaves sentence was
			// added even when nobody had family ("... their freedom: ")
			std::vector<std::string> family;
			for (auto* a : slaves) {
				if (HasFamily(a)) {
					family.push_back(Name(a));
				}
			}
			if (slaves.size() == 1) {
				if (!family.empty()) {
					txt += " My slave " + family[0] + " has family who could pay a nice ransom in exchange of " + HisHer(ActorSex(slaves[0])) + " freedom.";
				}
			} else if (!family.empty()) {
				txt += " Among my slaves I know a few who could have family ready to pay a ransom in exchange of their freedom:";
				for (std::size_t i = 0; i < family.size(); ++i) {
					txt += (i == 0 ? " " : (i + 1 == family.size() ? " and " : ", ")) + family[i];
				}
				txt += ".";
			}
			return q.ransom_txt = txt;
		}
	}

	std::string LedgerParagraph(int a_index)  // GetNextParagraphTextPlayer 532
	{
		switch (a_index) {
		case 0:
			return FirstCapture();
		case 1:
			return TotalCapture();
		case 2:
			return TrainingLevel();
		case 3:
			return Behaviour();
		case 4:
			return Moods();
		case 5:
			return Value();
		case 6:
			return Location();
		case 7:
			return Origin();
		case 8:
			return SexualAbuse();
		case 9:
			return Punishments();
		case 10:
			return Praises();
		case 11:
			return Chats();
		case 12:
			return "Here I will write about my slavers.";  // TextSlavesSlavers 3137
		case 13:
			return "Here I will write about my home sweet home.";  // TextSlavesHome 3129
		case 14:
			return Ransoms();
		case 15:
			return "Here I will write about selling slaves to customers.";  // TextSlavesSold 3543
		case 16:
			return Releases();
		case 17:
			return "Here I will write about my maids, servants and workers.";  // TextSlavesMaid 3052
		case 18:
			return Combat();
		case 19:
			return LastCapture();
		default:
			return "";
		}
	}
}

namespace CoD::Diary
{
	int ActorPrice(RE::Actor* a_actor) { return a_actor ? detail::Price(a_actor) : 0; }
}
