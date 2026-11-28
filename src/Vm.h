#pragma once

// Calls into Papyrus, by name. Used only for other mods that have no C++ interface (Struggling QTE, SexLab scenes,
// True Directional Movement) and for engine script natives that have no clean C++ entry. Nothing here waits for a
// result unless a callback is given: the call is queued on the VM and runs on a later frame.
namespace CoD::Vm
{
	using Callback = RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor>;

	inline RE::BSScript::Internal::VirtualMachine* Get() { return RE::BSScript::Internal::VirtualMachine::GetSingleton(); }

	inline RE::VMHandle HandleOf(RE::TESForm* a_form)
	{
		auto* vm = Get();
		auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
		return policy && a_form ? policy->GetHandleForObject(static_cast<RE::VMTypeID>(a_form->GetFormType()), a_form) : RE::VMHandle{};
	}

	// the value of a property of a script bound to a form, read now (no call, no wait): an auto property of another
	// mod's quest script (PAH's factions, AYGAS's furniture). nullptr when the script or the property is not there.
	inline RE::BSScript::Variable* Property(RE::TESForm* a_form, const char* a_class, const char* a_property)
	{
		auto* vm = Get();
		const auto handle = HandleOf(a_form);
		if (!vm || !handle) {
			return nullptr;
		}
		RE::BSTSmartPointer<RE::BSScript::Object> object;
		if (!vm->FindBoundObject(handle, a_class, object) || !object) {
			return nullptr;
		}
		return object->GetProperty(a_property);
	}

	// a method of a script attached to a form (a_class = that script, or one of its parents)
	template <class... Args>
	bool CallMethod(RE::TESForm* a_form, const char* a_class, const char* a_function, Callback a_then, Args... a_args)
	{
		auto* vm = Get();
		if (!vm || !a_form) {
			return false;
		}
		auto* args = RE::MakeFunctionArguments(std::move(a_args)...);
		return vm->DispatchMethodCall(HandleOf(a_form), a_class, a_function, args, a_then);
	}

	// a native method of the form's own Papyrus type (Actor.StartCombat, Scene.Stop) on a form that may carry no
	// script at all: packing the form binds an object of its native type to it, and the call goes to that object
	// (a call by handle and class name needs a script object that is already bound, which such a form does not have)
	template <class T, class... Args>
	bool CallNative(T* a_form, const char* a_function, Callback a_then, Args... a_args)
	{
		auto* vm = Get();
		if (!vm || !a_form) {
			return false;
		}
		RE::BSScript::Variable self;
		self.Pack(a_form);
		auto object = self.GetObject();
		if (!object) {
			return false;
		}
		auto* args = RE::MakeFunctionArguments(std::move(a_args)...);
		return vm->DispatchMethodCall(object, a_function, args, a_then);
	}

	template <class... Args>
	bool CallStatic(const char* a_class, const char* a_function, Callback a_then, Args... a_args)
	{
		auto* vm = Get();
		if (!vm) {
			return false;
		}
		auto* args = RE::MakeFunctionArguments(std::move(a_args)...);
		return vm->DispatchStaticCall(a_class, a_function, args, a_then);
	}

	// a result callback from a lambda
	class Then final : public RE::BSScript::IStackCallbackFunctor
	{
	public:
		explicit Then(std::function<void(RE::BSScript::Variable)> a_fn) : _fn(std::move(a_fn)) {}
		void operator()(RE::BSScript::Variable a_result) override
		{
			if (_fn) {
				_fn(std::move(a_result));
			}
		}
		void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}

	private:
		std::function<void(RE::BSScript::Variable)> _fn;
	};

	inline Callback OnResult(std::function<void(RE::BSScript::Variable)> a_fn) { return Callback{ new Then(std::move(a_fn)) }; }
}
