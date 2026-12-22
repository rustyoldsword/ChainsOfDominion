#include "ActorInternal.h"

#include "Devices.h"
#include "Forms.h"
#include "Settings.h"

// The lines a captive says by herself: DOM_Dialogue (D 143-759: the topic chooser, its three global timers) and
// DOM_Actor's ChooseComment* / ChooseAnswer* / ChooseTopic / ChoosePainTopic / ChooseFriendTopic / ChooseRivalTopic /
// ChooseWeatherTopic / ChooseYellPain / CanTalk / CanAnswer / CanMakeSound / HandleTopicAndIdleOnUpdate
// (A 7236, 12086-12735). Every line is ObjectReference.Say(topic, akRef) on one of DoM's voiced DOM02TopicAnswer*
// topics; the engine picks the INFO from her mood, training and trait factions (contract section 6).
namespace CoD::ActorAlias
{
	namespace
	{
		using C = Shim::Call;

		// D 151: the counters every actor shares, in seconds (DOM_Dialogue.OnUpdate, once a second)
		int g_dialogueGlobal = 1, g_answerGlobal = 1, g_weatherGlobal = 1;

		int DelayTopic() { return std::max(1, static_cast<int>(Setting("DelayTopic"))); }
		int DelayTopicGlobal() { return std::max(1, static_cast<int>(Setting("DelayTopicGlobal"))); }
		// D 50-60: delayWeather / delayWeatherGlobal are twice the topic delays (DOM_MCM 811 / 833), the answer delays 1
		int DelayWeather() { return 2 * DelayTopic(); }
		int DelayWeatherGlobal() { return 2 * DelayTopicGlobal(); }
		constexpr int kDelayAnswer = 1;
		constexpr int kDelayAnswerGlobal = 1;

		// D 211 SayTopic: akRef.Say(topic, akRef, false). The DOM_Dialogue property names are the DIAL EditorIDs.
		bool Say(RE::Actor* a_actor, std::string_view a_suffix, bool a_respectful)
		{
			RE::TESTopic* topic = nullptr;
			if (a_respectful) {
				topic = Forms::Get<RE::TESTopic>(std::string("DOM02TopicAnswer") + std::string(a_suffix) + "Respectful");
			}
			if (!topic) {
				topic = Forms::Get<RE::TESTopic>(std::string("DOM02TopicAnswer") + std::string(a_suffix));
			}
			if (!topic || !a_actor) {
				return false;
			}
			if (Toggle("VerboseTopics")) {
				logger::info("dialogue: {} says {}", ActorName(a_actor), topic->GetFormEditorID());
			}
			RE::Actor* self = a_actor;
			Pap(a_actor, "Say", topic, std::move(self), false);
			return true;
		}

		bool DialogueBlocked(int a_local) { return a_local > 0 || g_dialogueGlobal > 0; }  // D 185
		bool AnswerBlocked() { return g_answerGlobal > 0; }                               // D 192
		bool WeatherBlocked(int a_local) { return a_local > 0 || g_weatherGlobal > 0; }   // D 199

		bool Gagged(RE::Actor* a_actor) { return Registry::In(a_actor, "DOMHasMouthGag") || Devices::WornMouthGag(a_actor); }

		// A 12116 CanAnswer
		bool CanAnswer(RE::Actor* a_actor)
		{
			auto* m = MindOf(a_actor);
			return m && !AnswerBlocked() && !a_actor->IsPlayerRef() && a_actor->Is3DLoaded() && m->actorType == 0 && Toggle("AnswerToggle") &&
			       !Gagged(a_actor) && !m->IsPassedOut();
		}

		// A 12143 CanTalk.
		// DoM bug, fixed: the "Slave topics" toggle (topicsToggle) was read only by the slap sounds (A 12155); the
		// comments she starts herself are switched off by it here as its MCM text says.
		bool CanTalk(RE::Actor* a_actor, const Slave& a_slave)
		{
			return !DialogueBlocked(a_slave.dialogueBlocked) && !InDialogue(a_actor) && Toggle("TopicsToggle") && CanAnswer(a_actor);
		}

		// her own respect for this line. DoM bug, fixed: when she did not have to be respectful, IsNotRespectful answered
		// true but left was_respectful (the DOMIsRespectful faction the INFOs test) at true (M 9493-9529) - the plain lines,
		// which want DOMIsRespectful == 0, never matched and she said nothing
		bool Respectful(Mind::Mind& a_mind, float a_mod)
		{
			const bool respectful = !a_mind.IsNotRespectful(a_mod);
			if (a_mind.was_respectful() != respectful) {
				a_mind.set_was_respectful(respectful);
			}
			return respectful;
		}

		struct Line
		{
			const char* which;   // ChooseComment<which> / ChooseAnswer<which>
			const char* topic;   // DOM02TopicAnswer<topic>[Respectful]; nullptr = says nothing (D 479 happy / fine)
			float       mod;     // the IsNotRespectful modifier; < 0 = no respectful variant
		};
		// A 12381-12532 and D 400-500
		constexpr Line kComments[] = { { "Angry", "MoodAngry", 0.4f }, { "Defiant", "MoodAngry", 0.6f }, { "Afraid", "MoodAfraid", 0.6f },
			{ "Terror", "MoodTerror", 0.7f }, { "Scared", "MoodScared", 0.6f }, { "Ashamed", "MoodAshamed", 0.6f }, { "Proud", "MoodAshamed", 0.4f },
			{ "Sad", "MoodSad", 0.6f }, { "Crushed", "MoodSad", 0.4f }, { "Shocked", "MoodShocked", 0.7f }, { "Broken", "MoodBroken", 0.8f },
			{ "Loyal", "MoodLoyal", 0.9f }, { "Happy", nullptr, 0.9f }, { "Fine", nullptr, 0.9f }, { "Love", "MoodInlove", 0.95f },
			{ "Charmed", "MoodInlove", 0.9f }, { "Depressed", "MoodDepressed", 0.9f }, { "Insecure", "MoodInsecure", 0.95f },
			{ "Jealous", "MoodJealous", 0.95f }, { "Idle", "Idle", 0.5f }, { "SwingWeapon", "SwingWeapon", 0.5f }, { "Collide", "Collide", 0.5f } };
		// A 12534-12735
		constexpr Line kAnswers[] = { { "Sorry", "Sorry", 0.6f }, { "Bad", "Bad", 0.3f }, { "Hello", "Hello", 0.5f }, { "Goodbye", "Goodbye", 0.5f },
			{ "No", "No", 0.4f }, { "Yes", "Yes", 0.6f }, { "Thanks", "Thanks", 0.6f }, { "What", "What", 0.4f }, { "Value", "Value", 0.5f },
			{ "Strip", "Strip", 0.4f }, { "NewPromise", "NewPromise", 0.6f }, { "KeptPromise", "KeptPromise", 0.6f }, { "FailedPromise", "FailedPromise", 0.4f },
			{ "Help", "Help", -1.0f }, { "Attack", "Attack", -1.0f }, { "Orgasm", "Orgasm", -1.0f }, { "Aroused", "Aroused", -1.0f },
			{ "TouchBase", "TouchBase", -1.0f }, { "TouchBegin", "TouchBegin", -1.0f }, { "TouchBreast", "TouchBreast", -1.0f },
			{ "TouchButt", "TouchButt", -1.0f }, { "TouchNeck", "TouchNeck", -1.0f } };

		struct TopicFn
		{
			const char* fn;
			const char* topic;  // "" = says nothing
		};
		// D 380-500 (Proud says the ashamed lines, Crushed the sad ones, Charmed the love ones: DoM's own choice)
		constexpr TopicFn kTopics[] = { { "ChooseAfraidTopic", "MoodAfraid" }, { "ChooseAngryTopic", "MoodAngry" }, { "ChooseAshamedTopic", "MoodAshamed" },
			{ "ChooseBrokenTopic", "MoodBroken" }, { "ChooseCharmedTopic", "MoodInlove" }, { "ChooseCollideTopic", "Collide" }, { "ChooseCrushedTopic", "MoodSad" },
			{ "ChooseDefiantTopic", "MoodAngry" }, { "ChooseDepressedTopic", "MoodDepressed" }, { "ChooseFineTopic", "" }, { "ChooseHappyTopic", "" },
			{ "ChooseIdleTopic", "Idle" }, { "ChooseInsecureTopic", "MoodInsecure" }, { "ChooseJealousTopic", "MoodJealous" }, { "ChooseLoveTopic", "MoodInlove" },
			{ "ChooseLoyalTopic", "MoodLoyal" }, { "ChooseProudTopic", "MoodAshamed" }, { "ChooseSadTopic", "MoodSad" }, { "ChooseScaredTopic", "MoodScared" },
			{ "ChooseShockedTopic", "MoodShocked" }, { "ChooseSwingWeaponTopic", "SwingWeapon" }, { "ChooseTerrorTopic", "MoodTerror" } };

		const Line* FindLine(std::span<const Line> a_table, std::string_view a_which)
		{
			for (const auto& line : a_table) {
				if (_stricmp(std::string(a_which).c_str(), line.which) == 0) {
					return &line;
				}
			}
			return nullptr;
		}

		void SetTopicTimers(Slave& a_slave)  // a comment: 10 ticks here, 10 s for everyone
		{
			a_slave.dialogueBlocked = DelayTopic();
			g_dialogueGlobal = DelayTopicGlobal();
		}

		// A 12236 ChoosePainTopic
		void PainTopic(RE::Actor* a_actor, Slave& a_slave, RE::Actor* a_target)
		{
			auto* m = MindOf(a_actor);
			if (!m || !CanTalk(a_actor, a_slave) || Mind::RandomFloat() > 0.25f) {
				return;
			}
			if (a_target && a_actor->GetPosition().GetDistance(a_target->GetPosition()) > 800.0f) {
				return;
			}
			// DoM bug, fixed: WillTalkUnderPain was rolled twice on the way from ChooseTopic (A 12185 and 12245)
			if (m->WillNotTalk()) {
				return;
			}
			const int subject = std::clamp(m->GetPainTopicSubject(), 0, 4);
			if (Say(a_actor, std::format("Pain{}", subject + 1), Respectful(*m, 0.5f))) {
				SetTopicTimers(a_slave);
			}
		}

		void FriendTopic(RE::Actor* a_actor, Slave& a_slave, RE::Actor* a_target, bool a_rival)  // A 12261 / 12320
		{
			auto* m = MindOf(a_actor);
			if (!m || !CanTalk(a_actor, a_slave) || (a_target && a_actor->GetPosition().GetDistance(a_target->GetPosition()) > 800.0f)) {
				return;
			}
			if (!(a_rival ? m->WillTalkForRival() : m->WillTalkForFriend()) || m->WillNotTalk()) {
				return;
			}
			const int subject = std::clamp(a_rival ? m->GetRivalTopicSubject() : m->GetFriendTopicSubject(), 0, 4);
			if (Say(a_actor, std::format("{}{}", a_rival ? "Rival" : "Friend", subject), !a_rival && Respectful(*m, 0.6f))) {
				SetTopicTimers(a_slave);
			}
			Registry::Remove(a_actor, a_rival ? "DOMActorRivalIsVictim" : "DOMActorFriendIsVictim");
		}

		// A 12173 ChooseTopic: the spontaneous line
		void Topic(RE::Actor* a_actor, Slave& a_slave, RE::Actor* a_target)
		{
			auto* m = MindOf(a_actor);
			if (!m || !CanTalk(a_actor, a_slave)) {
				return;
			}
			if (Registry::In(a_actor, "DOMActorFriendIsVictim")) {
				FriendTopic(a_actor, a_slave, a_target, false);
				return;
			}
			if (Registry::In(a_actor, "DOMActorRivalIsVictim")) {
				FriendTopic(a_actor, a_slave, a_target, true);
				return;
			}
			if (m->whipping_active && m->WillTalkUnderPain()) {
				PainTopic(a_actor, a_slave, a_target);
				return;
			}
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (a_actor->GetPosition().GetDistance(player->GetPosition()) > 400.0f || !m->WillTalkSpontaneously() || m->WillNotTalk()) {
				return;
			}
			if (!m->WillTalkAboutFeelingsOrEmotions()) {
				m->ChooseTopic();  // the mood's own comment (M 583 per mood state -> ChooseComment<mood>)
				return;
			}
			static constexpr const char* subjects[] = { "Submission", "Fear", "Humiliation", "Angry", "Resignation", "Respect" };
			const int subject = std::clamp(m->GetMainEmotion(), 0, 5);
			if (Say(a_actor, subjects[subject], Respectful(*m, 0.6f))) {
				SetTopicTimers(a_slave);
			}
		}

		// A 12286 ChooseWeatherTopic
		void WeatherTopic(RE::Actor* a_actor, Slave& a_slave, int a_type)
		{
			auto* m = MindOf(a_actor);
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (!m || !CanTalk(a_actor, a_slave) || WeatherBlocked(a_slave.weatherBlocked) || a_type < 1 || a_type > 3 ||
				a_actor->GetPosition().GetDistance(player->GetPosition()) > 1000.0f || !m->WillTalkForWeather() || m->WillNotTalk()) {
				return;
			}
			if (Say(a_actor, std::format("Weather{}", a_type), Respectful(*m, 0.6f))) {
				// DoM bug, fixed: the shared weather counter was increased (+=) on every line instead of set (D 740)
				g_weatherGlobal = DelayWeatherGlobal();
				a_slave.weatherBlocked = DelayWeather();
				++a_slave.dialogueBlocked;
			}
		}

		// A 12215 ChooseYellPain: a slap moan (a sound, not a topic)
		void YellPain(RE::Actor* a_actor, Slave& a_slave)
		{
			auto* m = MindOf(a_actor);
			if (!m || !Toggle("TopicsToggle") || !a_actor->Is3DLoaded() || DialogueBlocked(a_slave.dialogueBlocked) || InDialogue(a_actor)) {
				return;
			}
			if (Mind::RandomFloat() > m->MOD_Sincerity() || Mind::RandomFloat() * 100.0f < m->PRISM_Toughness()) {
				return;
			}
			m->TrainHumiliation(0.5f);
			const bool gag = Gagged(a_actor);
			if (auto* sound = Forms::Get<RE::TESSound>(gag ? "DOMSlapGaggedSound" : "DOMSlapMoanSound")) {
				RE::TESObjectREFR* at = a_actor;
				Vm::CallNative(sound, "Play", Vm::Callback{}, std::move(at));
			}
			++a_slave.dialogueBlocked;
			if (!gag) {
				m->SetNextPunishmentReasonSilent(6);
			}
		}
	}

	// ============================================================================================ public / shared
	void ChooseYellPain(RE::Actor* a_actor)  // A 12215
	{
		if (IsCaptive(a_actor)) {
			YellPain(a_actor, Ensure(a_actor));
		}
	}

	void Comment(RE::Actor* a_actor, std::string_view a_which, RE::Actor* a_target)
	{
		auto* m = MindOf(a_actor);
		auto* s = IsCaptive(a_actor) ? &Ensure(a_actor) : nullptr;
		const auto* line = FindLine(kComments, a_which);
		if (!m || !s || !line || !CanTalk(a_actor, *s)) {
			return;
		}
		const bool respectful = Respectful(*m, line->mod);
		if (line->topic && Say(a_actor, line->topic, respectful)) {
			SetTopicTimers(*s);
		}
		// A 12345 ChooseCommentCollide: a disrespectful slave bumped into crosses her arms
		if (_stricmp(std::string(a_which).c_str(), "Collide") == 0 && !respectful && Mind::RandomFloat() * 100.0f >= m->respect_training() &&
			Mind::RandomFloat() >= m->MOD_Discipline()) {
			m->aa_Anim_CrossArms();
		}
		(void)a_target;
	}

	// DOM_Dialogue.Choose<X>Answer (D 674 ChooseAttackAnswer and its siblings): SayTopic on any actor, captive or not,
	// then the shared answer block (D 676). Answers delayAnswer.
	int DialogueAnswer(RE::Actor* a_actor, std::string_view a_which, bool a_respectful)
	{
		Say(a_actor, a_which, a_respectful);
		g_answerGlobal = kDelayAnswerGlobal;
		return kDelayAnswer;
	}

	void Answer(RE::Actor* a_actor, std::string_view a_which, RE::Actor* a_target)
	{
		auto* m = MindOf(a_actor);
		auto* s = IsCaptive(a_actor) ? &Ensure(a_actor) : nullptr;
		const auto* line = FindLine(kAnswers, a_which);
		if (!m || !s || !line) {
			return;
		}
		// A 12571 / 12592: No and Yes nod or shake first
		if (!a_actor->IsPlayerRef() && (line->which == std::string_view("No") || line->which == std::string_view("Yes"))) {
			Anim(a_actor, line->which == std::string_view("No") ? "LooseDialogueResponseNegative" : "LooseDialogueResponsePositive");
		}
		if (!CanAnswer(a_actor)) {
			return;
		}
		const bool respectful = line->mod >= 0.0f && Respectful(*m, line->mod);
		if (Say(a_actor, line->topic, respectful)) {
			s->dialogueBlocked = kDelayAnswer;
			g_answerGlobal = kDelayAnswerGlobal;
		}
		(void)a_target;
	}

	// A 7236 HandleTopicAndIdleOnUpdate + A 3925 HandleWeatherOnUpdate (the topic part; the mind trains the weather)
	void CommentTick(RE::Actor* a_actor, Slave& a_slave)
	{
		auto* m = MindOf(a_actor);
		if (!m || !a_actor->Is3DLoaded()) {
			return;
		}
		if (a_slave.dialogueBlocked == 0 && !Gagged(a_actor) && Mind::RandomFloat() < 0.25f) {
			Topic(a_actor, a_slave, RE::PlayerCharacter::GetSingleton());
		}
		if (CanIdle(a_actor) && Mind::RandomFloat() < 0.05f) {  // A 7245 canIdle
			m->ChooseIdle();
		}
		if (Registry::In(a_actor, "DOMIsNaked")) {
			const int type = m->GetWeatherType();
			if (type != a_slave.lastWeather) {
				a_slave.lastWeather = type;
				a_slave.weatherBlocked = Mind::RandomInt(1, DelayWeather());
			}
			WeatherTopic(a_actor, a_slave, type);
		}
	}

	void DialogueTick()  // D 151
	{
		g_answerGlobal = std::min(std::max(0, g_answerGlobal - 1), kDelayAnswerGlobal);
		g_dialogueGlobal = std::min(std::max(0, g_dialogueGlobal - 1), DelayTopicGlobal() * 2);
		// DoM bug, fixed: the weather counter was capped with the topic delay (delayTopicGlobal * 4, D 171)
		g_weatherGlobal = std::min(std::max(0, g_weatherGlobal - 1), DelayWeatherGlobal() * 2);
	}

	void DefineComments()
	{
		const auto A = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Actor", a_fn, std::move(a_handler)); };
		const auto self = [](C& c) -> RE::Actor* {
			auto* actor = c.SelfActor();
			return IsCaptive(actor) ? actor : nullptr;
		};
		for (const auto& line : kComments) {
			Shim::On("DOM_Actor", std::string("ChooseComment") + line.which, [&line](C& c) {
				if (auto* a = c.SelfActor(); IsCaptive(a)) {
					Comment(a, line.which, c.Arg<RE::Actor*>(0));
				}
			});
		}
		for (const auto& line : kAnswers) {
			Shim::On("DOM_Actor", std::string("ChooseAnswer") + line.which, [&line](C& c) {
				if (auto* a = c.SelfActor(); IsCaptive(a)) {
					Answer(a, line.which, c.Arg<RE::Actor*>(0));
				}
			});
		}
		A("ChooseTopic", [self](C& c) { if (auto* a = self(c)) { Topic(a, Ensure(a), c.Arg<RE::Actor*>(0)); } });
		A("ChoosePainTopic", [self](C& c) { if (auto* a = self(c)) { PainTopic(a, Ensure(a), c.Arg<RE::Actor*>(0)); } });
		A("ChooseFriendTopic", [self](C& c) { if (auto* a = self(c)) { FriendTopic(a, Ensure(a), c.Arg<RE::Actor*>(0), false); } });
		A("ChooseRivalTopic", [self](C& c) { if (auto* a = self(c)) { FriendTopic(a, Ensure(a), c.Arg<RE::Actor*>(0), true); } });
		A("ChooseWeatherTopic", [self](C& c) { if (auto* a = self(c)) { WeatherTopic(a, Ensure(a), c.Arg<std::int32_t>(1)); } });
		A("ChooseYellPain", [self](C& c) { if (auto* a = self(c)) { YellPain(a, Ensure(a)); } });
		A("CanTalk", [self](C& c) { auto* a = self(c); c.Return(a && CanTalk(a, Ensure(a))); });
		A("CanAnswer", [self](C& c) { auto* a = self(c); c.Return(a && CanAnswer(a)); });
		A("CanMakeSound", [self](C& c) {  // A 12154
			auto* a = self(c);
			auto* m = MindOf(a);
			c.Return(a && m && Toggle("TopicsToggle") && a->Is3DLoaded() && !DialogueBlocked(Ensure(a).dialogueBlocked) && !InDialogue(a) && !m->IsPassedOut());
		});
		A("HandleTopicAndIdleOnUpdate", [self](C& c) { if (auto* a = self(c)) { CommentTick(a, Ensure(a)); } });
		A("ResetDialogue", [self](C& c) {  // A 12089
			if (auto* a = self(c)) {
				auto& s = Ensure(a);
				s.dialogueBlocked = s.weatherBlocked = 0;
				// DoM bug, fixed: one slave's reset zeroed the counters every slave shares (A 12095); only her own here
				Pap(a, "ClearLookAt");
				a->AllowPCDialogue(true);
				a->AllowBleedoutDialogue(true);
			}
		});

		// --- DOM_Dialogue (D 143-759): the same chooser for its direct callers (DOM_Interactor, DOM_Keys) ---
		const auto D = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Dialogue", a_fn, std::move(a_handler)); };
		for (const auto& t : kTopics) {
			D(t.fn, [t](C& c) {
				if (t.topic[0]) {
					Say(c.Arg<RE::Actor*>(0), t.topic, c.Arg<bool>(2));
					g_dialogueGlobal = DelayTopicGlobal();
					c.Return(static_cast<std::int32_t>(DelayTopic()));
				} else {
					c.Return(std::int32_t{ 0 });  // D 479: happy and fine say nothing
				}
			});
		}
		for (const auto& line : kAnswers) {
			const std::string topic = line.topic;
			const bool        split = line.mod >= 0.0f;
			D(std::string("Choose") + line.which + "Answer", [topic, split](C& c) {
				c.Return(static_cast<std::int32_t>(DialogueAnswer(c.Arg<RE::Actor*>(0), topic, split && c.Arg<bool>(2))));
			});
		}
		D("ChooseRandomTopic", [](C& c) {
			static constexpr const char* subjects[] = { "Submission", "Fear", "Humiliation", "Angry", "Resignation", "Respect" };
			Say(c.Arg<RE::Actor*>(0), subjects[std::clamp(c.Arg<std::int32_t>(2), 0, 5)], c.Arg<bool>(3));
			g_dialogueGlobal = DelayTopicGlobal();
			c.Return(static_cast<std::int32_t>(DelayTopic()));
		});
		D("ChoosePainTopic", [](C& c) {
			Say(c.Arg<RE::Actor*>(0), std::format("Pain{}", std::clamp(c.Arg<std::int32_t>(2), 0, 4) + 1), c.Arg<bool>(3));
			g_dialogueGlobal = DelayTopicGlobal();
			c.Return(static_cast<std::int32_t>(DelayTopic()));
		});
		D("ChooseFriendTopic", [](C& c) {
			Say(c.Arg<RE::Actor*>(0), std::format("Friend{}", std::clamp(c.Arg<std::int32_t>(2), 0, 4)), c.Arg<bool>(3));
			g_dialogueGlobal = DelayTopicGlobal();
			c.Return(static_cast<std::int32_t>(DelayTopic()));
		});
		D("ChooseRivalTopic", [](C& c) {
			Say(c.Arg<RE::Actor*>(0), std::format("Rival{}", std::clamp(c.Arg<std::int32_t>(2), 0, 4)), false);
			g_dialogueGlobal = DelayTopicGlobal();
			c.Return(static_cast<std::int32_t>(DelayTopic()));
		});
		D("ChooseWeatherTopic", [](C& c) {
			const int type = c.Arg<std::int32_t>(2);
			if (type >= 1 && type <= 3) {
				Say(c.Arg<RE::Actor*>(0), std::format("Weather{}", type), c.Arg<bool>(3));
			}
			g_weatherGlobal = DelayWeatherGlobal();
			c.Return(static_cast<std::int32_t>(DelayWeather()));
		});
		D("SayTopic", [](C& c) {
			auto* a = c.Arg<RE::Actor*>(0);
			auto* topic = c.Arg<RE::TESTopic*>(1);
			if (a && topic) {
				RE::Actor* self = a;
				Pap(a, "Say", topic, std::move(self), false);
			}
		});
		D("isDialogueBlocked", [](C& c) { c.Return(DialogueBlocked(c.Arg<std::int32_t>(0))); });
		D("isWeatherDialogueBlocked", [](C& c) { c.Return(WeatherBlocked(c.Arg<std::int32_t>(0))); });
		D("isAnswerBlocked", [](C& c) { c.Return(AnswerBlocked()); });
		D("ResetDialogueTimers", [](C&) { g_dialogueGlobal = g_answerGlobal = g_weatherGlobal = 0; });
		const auto slap = [](C& c, const char* a_sound) {
			if (auto* sound = Forms::Get<RE::TESSound>(a_sound)) {
				RE::TESObjectREFR* at = c.Arg<RE::Actor*>(0);
				Vm::CallNative(sound, "Play", Vm::Callback{}, std::move(at));
			}
		};
		D("PlaySlapGagged", [slap](C& c) { slap(c, "DOMSlapGaggedSound"); });
		D("PlaySlapMoan", [slap](C& c) { slap(c, "DOMSlapMoanSound"); });
		// the quest's own update loop and logging: the main ticker runs DialogueTick, logs go to ChainsOfDominion.log
		for (const char* name : { "OnUpdate", "Initialize", "LogInfo", "LogTrace", "LogTopic" }) {
			Shim::Quiet("DOM_Dialogue", name);
		}
	}
}
