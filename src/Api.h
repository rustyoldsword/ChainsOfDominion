#pragma once

// Diary of Mine 8.5.6f's public face for other mods, native: DOM_API (API <line>) and DOM_SendEvt (EV <line>), plus
// DOM_Actor's SendExternalEvent* / SetSendExternalEvents* (A 2016-2178). Names, signatures and the mod events are
// DoM's: a mod written against DoM's DOM_API keeps working.
//
// Mod events are sent with SKSE's own ModEvent (Create / Push* / Send, called by name), so a listener registered with
// RegisterForModEvent gets exactly the arguments DoM pushed. The switches DoM kept on its scripts stay there (the
// auto properties of the DOM_SendEvt and DOM_Actor shims, saved with the game): SetSendExternalEvents* write them,
// every send reads them.
namespace CoD::Api
{
	void Define();  // plugin load: shim handlers

	// one argument of a mod event, pushed in order after the sender
	struct Arg
	{
		enum class Type : std::uint8_t { Form, String, Float, Int, Bool } type{ Type::String };
		RE::FormID  form{ 0 };
		std::string text;
		float       number{ 0.0f };
		std::int32_t integer{ 0 };
		bool        flag{ false };

		static Arg Of(const RE::TESForm* a_form) { return { Type::Form, a_form ? a_form->GetFormID() : 0 }; }
		static Arg Of(std::string_view a_text) { Arg a; a.type = Type::String; a.text = a_text; return a; }
		static Arg Of(const char* a_text) { return Of(std::string_view(a_text ? a_text : "")); }
		static Arg Of(float a_value) { Arg a; a.type = Type::Float; a.number = a_value; return a; }
		static Arg Of(std::int32_t a_value) { Arg a; a.type = Type::Int; a.integer = a_value; return a; }
		static Arg Of(bool a_value) { Arg a; a.type = Type::Bool; a.flag = a_value; return a; }
	};

	// ModEvent.Create(name), Push* each argument, Send (one Papyrus call after the other, never waiting here)
	void SendModEvent(std::string a_name, std::vector<Arg> a_args);

	// DOM_Actor.SendExternalEvent<Sig>(the_event, ...) (A 2042-2178): the global "DOMOn<event>" when DOM_SendEvt's switch
	// of that signature is on, and the actor's own "DOMOn<event><formid>" when the actor's switch is on. a_args after the
	// sender, in DoM's order; a_sig the signature letters after S (e.g. "SSB" for SendExternalEventSSB).
	void ActorEvent(RE::Actor* a_actor, std::string_view a_sig, std::string_view a_event, std::vector<Arg> a_args);

	// the events the native parts of the plugin raise where DoM raised them
	void OnCaptured(RE::Actor* a_actor);         // A 1502 "Captured" (mood, is player slave)
	void OnReleased(RE::Actor* a_actor);         // A 1314 / 1322 / 1336 "Released" (mood, obedient), before the mind lets go
	void OnBehaviourChange(RE::Actor* a_actor);  // A 18224 "BehaviourChange" (behaviour)
}
