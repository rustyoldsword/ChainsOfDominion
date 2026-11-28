#include "ActorInternal.h"
#include "RestInternal.h"

#include "Forms.h"
#include "Vm.h"

// The small scripts with natives that are not core scripts (their sources did not compile in pass-through mode, or
// they carry engine events): the two quest notes and Drela of DOM03 (Kimli's quest), the Necromancer's oath book, and
// DOM_Mind's leftovers (the state events the generator of MindShims.cpp leaves out).
namespace CoD::Rest::Detail
{
	using namespace CoD::ActorAlias;

	namespace
	{
		void StageAtLeast(RE::TESQuest* a_quest, std::uint16_t a_stage)  // DOMQuestNote1 / 2: if GetStage() < n, SetStage(n)
		{
			if (a_quest && a_quest->GetCurrentStageID() < a_stage) {
				Vm::CallNative(a_quest, "SetStage", Vm::Callback{}, static_cast<std::int32_t>(a_stage));
				logger::info("rest: {} stage {} (note read)", a_quest->GetFormEditorID(), a_stage);
			}
		}
	}

	void DefineFragments()
	{
		Shim::On("DOMQuestNote1", "OnRead", [](C&) { StageAtLeast(Forms::PropAs<RE::TESQuest>("DOMQuestNote1", "DOM03Quest"), 20); });
		Shim::On("DOMQuestNote2", "OnRead", [](C&) { StageAtLeast(Forms::PropAs<RE::TESQuest>("DOMQuestNote2", "DOM03Quest"), 30); });

		// DOMBookNecromancersOath.OnRead: take the oath (button 0) -> the player joins the necromancers and the draugr;
		// any other answer leaves the book unread
		Shim::On("DOMBookNecromancersOath", "OnRead", [](C& c) {
			auto* msg = Forms::PropAs<RE::BGSMessage>("DOMBookNecromancersOath", "DOMTakeOathMessage");
			auto* ref = c.Self<RE::TESObjectREFR*>();
			const RE::FormID book = ref && ref->GetBaseObject() ? ref->GetBaseObject()->GetFormID() : 0;
			const auto answer = [book](RE::BSScript::Variable a_button) {
				const int button = a_button.IsInt() ? a_button.GetSInt() : 0;
				if (button > 0) {
					if (auto* b = RE::TESForm::LookupByID<RE::TESObjectBOOK>(book)) {
						Vm::CallStatic("PO3_SKSEFunctions", "ClearReadFlag", Vm::Callback{}, b);
					}
					return;
				}
				auto* player = Player();
				for (const char* p : { "NecromancerFaction", "DraugrAllyFaction" }) {
					if (auto* f = Forms::PropAs<RE::TESFaction>("DOM_Generator", p); f && player) {
						Forms::SetFaction(player, f, 1);
					}
				}
				logger::info("rest: the player took the Necromancer's oath");
			};
			if (msg) {
				Vm::CallNative(msg, "Show", Vm::OnResult(answer), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
			}
		});

		// DOMDrelaScript.OnDeath: a noise upstairs, then Kimli calls for help (1 s + 1 s)
		Shim::On("DOMDrelaScript", "OnDeath", [](C& c) {
			auto*      alias = c.Self<RE::BGSRefAlias*>();
			auto*      quest = alias ? alias->owningQuest : nullptr;
			const auto ids = Forms::PropAliasIDs("DOMDrelaScript", "Kimli");
			const RE::FormID questId = quest ? quest->GetFormID() : 0;
			const std::int32_t kimli = ids.empty() ? -1 : ids.front();
			Rest::After(1.0f, [questId, kimli] {
				CoD::Notify("You hear some strange noise from upstairs");
				Rest::After(1.0f, [questId, kimli] {
					auto* q = RE::TESForm::LookupByID<RE::TESQuest>(questId);
					auto* topic = Forms::PropAs<RE::TESTopic>("DOMDrelaScript", "DOM03QuestKimliHelp");
					if (!q || !topic || kimli < 0) {
						return;
					}
					for (auto* a : q->aliases) {
						if (a && static_cast<std::int32_t>(a->aliasID) == kimli && a->GetVMTypeID() == RE::BGSRefAlias::VMTYPEID) {
							if (auto* k = static_cast<RE::BGSRefAlias*>(a)->GetActorReference()) {
								Pap(k, "Say", topic, static_cast<RE::Actor*>(k), false);
							}
						}
					}
				});
			});
		});

		// DOM_Mind's state events (M 366 / 369 / 9306 / 9316): DoM called them on the mind directly
		const auto mind = [](C& c) { return Mind::Find(c.SelfActor()); };
		Shim::On("DOM_Mind", "OnEndPunishment", [mind](C& c) { if (auto* m = mind(c)) { m->OnEndPunishment(c.Arg<float>(0)); } });
		Shim::On("DOM_Mind", "OnEndSex", [mind](C& c) { if (auto* m = mind(c)) { m->OnEndSex(c.Arg<bool>(0)); } });
		Shim::On("DOM_Mind", "OnExperiencePain", [mind](C& c) { if (auto* m = mind(c)) { m->OnExperiencePain(); } });
		Shim::On("DOM_Mind", "OnToldOff", [mind](C& c) { if (auto* m = mind(c)) { m->OnToldOff(c.Arg<std::int32_t>(0)); } });
		// the bool[] views of the memory store (M 2919 / 2929): a bool[] cannot be packed by the shim's Return; the
		// diary keeps both flags per memory (DiaryState.h Entry) and its own code reads them
		Shim::Quiet("DOM_Mind", "get:memory_abuse_flag");
		Shim::Quiet("DOM_Mind", "get:memory_abuse_respectful");
	}
}
