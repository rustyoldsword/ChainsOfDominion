#include "Animations.h"

#include "Animator.h"
#include "Captivity.h"
#include "Devices.h"
#include "Sex.h"
#include "Util.h"
#include "Vm.h"

namespace CoD::Animations
{
	namespace
	{
		std::mutex                                                     g_lock;
		std::unordered_map<RE::FormID, std::unordered_set<std::string>> g_logged;  // actor -> events refused in its current scene
		std::set<std::pair<RE::FormID, std::string>>                   g_boundLogged;  // (actor, event) refused for bound arms

		std::string Lower(std::string_view a_text)
		{
			std::string out(a_text);
			std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return out;
		}

		// --- Restraints (owner, 18.12): a device that holds the arms rules out every reaction that needs the hands. An
		// armbinder bandit covered herself and cowered with her hands over her head - hands the binder hides, so they
		// were simply gone. The pose lists of DOM_Animator (ActorExtras.cpp kGetters / kSlaveGetters) split in two:
		// those played with free hands, and those made for a bound captive (tied up, yoke / armbinder / cuffed aroused,
		// chained, cross, post, pillory, wheel, cage), which stay allowed. A pose that is in both (IdleHandsBehindBack is
		// the default of several free lists and of every bound one) counts as bound.
		constexpr std::array kHandsLists{ "DOMPoseMusic", "DOMPoseDance", "DOMPoseDrinks", "DOMPoseChair", "DOMPoseFlowers",
			"DOMPoseMaleDisplay", "DOMPoseFemaleDisplay", "DOMPoseMaleCute", "DOMPoseFemaleCute", "DOMPoseMaleAss", "DOMPoseFemaleAss",
			"DOMPoseMaleBreast", "DOMPoseFemaleBreast", "DOMPoseMaleFront", "DOMPoseFemaleFront", "DOMPoseMaleSexy", "DOMPoseFemaleSexy",
			"DOMPoseMaleSubmissive", "DOMPoseFemaleSubmissive", "DOMPoseMaleBroom", "DOMPoseFemaleBroom", "DOMPoseMaleCleaning",
			"DOMPoseFemaleCleaning", "DOMPoseMalePickup", "DOMPoseFemalePickup", "DOMPoseMaleExercise", "DOMPoseFemaleExercise",
			"DOMIdleMaleStrip", "DOMIdleFemaleStrip", "DOMIdleCough", "DOMIdleDressBottom", "DOMIdleDressTop", "DOMIdleDrinkLashPotion",
			"DOMIdleDrinkLovePotion", "DOMIdleDrinkLustPotion", "DOMIdleDrinkMindPotion", "DOMIdleDrinkNarcotic", "DOMIdleDrinkMead",
			"DOMIdleDrinkWine", "DOMIdleMaleCovering", "DOMIdleFemaleCovering", "DOMIdleMaleShamed", "DOMIdleFemaleShamed",
			"DOMIdleMaleShocked", "DOMIdleFemaleShocked", "DOMIdleMaleAroused", "DOMIdleFemaleAroused" };
		constexpr std::array kBoundLists{ "DOMTiedUpSalute", "DOMTiedUpKneeling", "DOMTiedUpStanding", "DOMTiedUpInBed", "DOMTiedUpOnChair",
			"DOMTiedUpLaying", "DOMTiedUpHogtied", "DOMTiedUpHanging", "DOMTiedUpHeadDown", "DOMTiedUpHandsBehindBack", "DOMIdleYokeAroused",
			"DOMIdleArmbinderAroused", "DOMIdleTiedUpAroused", "DOMIdleCuffedAroused", "DOMTiedUpChained", "DOMTiedUpCaged", "DOMTiedUpCross",
			"DOMTiedUpPillory", "DOMTiedUpPost", "DOMTiedUpWheel" };
		// the lists' defaults (ActorExtras.cpp) and the single idles of the mind's reactions (Mind.cpp aa_Anim_*,
		// aa_PlayIdle), lower case
		constexpr std::array kHandsIdles{ "idlelutestart", "idleciceroDance1", "offsetcarrymq201drinkr", "domidleseat1",
			"offsetflowerbasketstart", "dombabostripmotions03idle_a01", "domwhatdoyouwishofme", "domshowyourbutt", "domlikemybody",
			"domarrok_malemasturbation_a1_s1", "domaroused_idle0", "domaintIcute", "idleloosesweepingstart", "idlepickup_ground",
			"domarrok_undress_g0", "domarrok_undress_g1", "idleuncontrollablecough", "domzapredress01", "domzapredress02",
			"domidledrinklashpotion", "domidledrinklovepotion", "domidledrinklustpotion", "domidledrinkmindpotion", "domidledrinknarcotic",
			"domidledrinkmead", "domidledrinkwine", "domzazcoverselfm", "domzazcoverselff", "domestrusexhaustedback",
			"domestrusexhaustedfront", "domarrok_malemasturbation_a1_s3", "dombilly_b_fmast3_a1_s5", "idlecoweringloose",
			"idlechildcryingstart", "idleoffsetarmscrossedstart", "idlenervous", "idlecivilwarcheer", "idlewarmarms", "idlewipebrow",
			"idledrunkstart" };

		bool NeedsHands(std::string_view a_what)
		{
			const auto what = Lower(a_what);
			if (std::ranges::any_of(kBoundLists, [&](const char* key) { return Animator::InList(key, what); })) {
				return false;
			}
			return std::ranges::any_of(kHandsIdles, [&](const char* idle) { return Lower(idle) == what; }) || Animator::IsGSPose(what) ||
			       std::ranges::any_of(kHandsLists, [&](const char* key) { return Animator::InList(key, what); });
		}
	}

	bool InScene(RE::Actor* a_actor) { return a_actor && Sex::IsAnimating(a_actor); }

	bool HandsFree(RE::Actor* a_actor, std::string_view a_what)
	{
		if (!a_actor || !NeedsHands(a_what) || !Devices::ArmsBound(a_actor)) {
			return true;
		}
		bool first = false;
		{
			std::scoped_lock lock(g_lock);
			first = g_boundLogged.emplace(a_actor->GetFormID(), std::string(a_what)).second;
		}
		if (first) {
			logger::info("anim: skipped {} on {} {:08X}: her arms are bound", a_what, a_actor->GetDisplayFullName(), a_actor->GetFormID());
		}
		return false;
	}

	bool Allowed(RE::Actor* a_actor, std::string_view a_what)
	{
		if (!a_actor) {
			return false;
		}
		const auto id = a_actor->GetFormID();
		if (!InScene(a_actor)) {
			// out of the scene: the next scene logs its refusals again
			{
				std::scoped_lock lock(g_lock);
				g_logged.erase(id);
			}
			return HandsFree(a_actor, a_what);
		}
		bool first = false;
		{
			std::scoped_lock lock(g_lock);
			first = g_logged[id].emplace(a_what).second;
		}
		if (first) {
			logger::info("anim: skipped {} on {} {:08X}: in a SexLab/OStim scene", a_what, a_actor->GetDisplayFullName(), id);
		}
		return false;
	}

	namespace
	{
		// the vetoes, then the play step - at once, or once the weapon is away
		void Run(RE::Actor* a_actor, std::string_view a_what, std::function<void(RE::Actor*)> a_play)
		{
			if (!a_actor || a_what.empty() || !Allowed(a_actor, a_what) || !Captivity::AnimationAllowed(a_actor, a_what)) {
				return;
			}
			if (a_what != "IdleForceDefaultState" && Util::WeaponOut(a_actor)) {
				const auto        handle = a_actor->GetHandle();
				const std::string what(a_what);
				Util::AfterSheathe(a_actor, what.c_str(), [handle, play = std::move(a_play)] {
					if (auto a = handle.get()) {
						play(a.get());
					}
				});
				return;
			}
			a_play(a_actor);
		}
	}

	void Send(RE::Actor* a_actor, std::string_view a_event)
	{
		const std::string event(a_event);
		Run(a_actor, a_event, [event](RE::Actor* a) { a->NotifyAnimationGraph(RE::BSFixedString(event)); });
	}

	void PlayIdle(RE::Actor* a_actor, RE::TESIdleForm* a_idle, std::string_view a_what)
	{
		if (!a_idle) {
			return;
		}
		Run(a_actor, a_what, [a_idle](RE::Actor* a) {
			RE::TESIdleForm* idle = a_idle;
			Vm::CallNative(a, "PlayIdle", Vm::Callback{}, std::move(idle));
		});
	}

	void OnGame()
	{
		std::scoped_lock lock(g_lock);
		g_logged.clear();
		g_boundLogged.clear();
	}
}
