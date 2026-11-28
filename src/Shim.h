#pragma once

// Every Diary of Mine script is replaced by a generated shim whose functions are all `native` (tools\gen_shims.py).
// This module binds those natives at runtime from Data\SKSE\Plugins\ChainsOfDominion\shim-table.json - one generic
// native object per declared function, no per-function C++ - and routes each call to a handler registered with On().
// A function nobody has ported yet answers with its type's default (None / 0 / false / "") and is counted, so the
// log names exactly which parts of the content reached code that is still missing.
namespace CoD::Shim
{
	enum class Type : std::uint8_t { None, Int, Float, Bool, String, Object };
	enum class Kind : std::uint8_t { Function, Event, Getter, Setter };

	struct TypeDesc
	{
		Type        type{ Type::None };
		bool        array{ false };
		std::string cls;        // declared Papyrus class
		std::string nativeCls;  // nearest engine class (Form, Actor, Quest, ReferenceAlias, ...)
	};

	struct Param
	{
		std::string name;
		TypeDesc    type;
	};

	class Call;
	using Handler = std::function<void(Call&)>;

	struct Function
	{
		std::string        script;
		std::string        name;    // declared native name (NG_OnDeath, Foo, NG_Get_Bar)
		std::string        source;  // name in the original script (OnDeath, Foo, Bar)
		Kind               kind{ Kind::Function };
		bool               isStatic{ false };
		TypeDesc           returns;
		std::vector<Param> params;
		Handler            handler;        // empty = not ported
		bool               quiet{ false }; // not ported on purpose (handled natively another way): never logged
		std::atomic<std::uint32_t> calls{ 0 };
	};

	// One call of a shim native, on the main thread (the VM runs non-tasklet natives frame-synced).
	class Call
	{
	public:
		Call(Function& a_fn, RE::BSScript::Variable& a_self, RE::BSScript::Variable& a_result, const RE::BSScript::StackFrame& a_frame,
			RE::BSScript::Internal::VirtualMachine& a_vm, RE::VMStackID a_stack) :
			fn(a_fn), vm(a_vm), stack(a_stack), _self(a_self), _result(a_result), _frame(a_frame), _page(a_frame.GetPageForFrame())
		{}

		Function&                               fn;
		RE::BSScript::Internal::VirtualMachine& vm;
		RE::VMStackID                           stack;

		[[nodiscard]] std::size_t ArgCount() const { return fn.params.size(); }

		template <class T>
		[[nodiscard]] T Arg(std::size_t a_index) const
		{
			if (a_index >= fn.params.size()) {
				return T{};
			}
			return _frame.GetStackFrameVariable(static_cast<std::uint32_t>(a_index), _page).Unpack<T>();
		}

		[[nodiscard]] RE::BSScript::Variable& ArgVar(std::size_t a_index) const
		{
			return _frame.GetStackFrameVariable(static_cast<std::uint32_t>(a_index), _page);
		}

		// the object the function was called on (member natives): a form, an alias or an active effect
		template <class T>
		[[nodiscard]] T Self() const { return fn.isStatic ? T{} : _self.Unpack<T>(); }

		// the actor behind the call: the alias's reference when the script sits on a reference alias
		[[nodiscard]] RE::Actor* SelfActor() const;

		template <class T>
		void Return(T&& a_value)
		{
			_result.Pack<T>(std::forward<T>(a_value));
			_returned = true;
		}

		// a script object (for functions whose return type is a script, e.g. DOM_Actor)
		void ReturnScript(RE::BSTSmartPointer<RE::BSScript::Object> a_object)
		{
			if (a_object) {
				_result.SetObject(std::move(a_object));
			} else {
				_result.SetNone();
			}
			_returned = true;
		}

		[[nodiscard]] bool Returned() const { return _returned; }
		void               ReturnDefault();

	private:
		RE::BSScript::Variable&         _self;
		RE::BSScript::Variable&         _result;
		const RE::BSScript::StackFrame& _frame;
		std::uint32_t                   _page;
		bool                            _returned{ false };
	};

	// plugin load: read the table (before the VM asks for natives)
	bool LoadTable();
	// SKSE Papyrus registration: one native per table entry
	bool Register(RE::BSScript::IVirtualMachine* a_vm);
	// Proof that the natives are really on the scripts: for every script of the table that the VM has loaded, each
	// native is looked up on the linked script type and must be OUR object. One that is not (the VM refused it for a
	// signature difference) is bound again with the signature copied from the linked function itself. a_load: load
	// the scripts that are not loaded yet (kDataLoaded). Logs one summary line and the first few failures.
	void Verify(const char* a_when, bool a_load);

	// Attach a handler to "Script.Function" by the ORIGINAL name (OnDeath, not NG_OnDeath). Script "*" = every script
	// that declares it. Returns how many natives took the handler (0 = no such function in this DoM version: logged).
	std::size_t On(std::string_view a_script, std::string_view a_source, Handler a_handler);
	// handled another way on purpose (native event sinks, dropped features): no "not ported" line
	std::size_t Quiet(std::string_view a_script, std::string_view a_source);

	struct Stats
	{
		std::size_t functions{ 0 }, handled{ 0 }, quiet{ 0 }, bound{ 0 }, live{ 0 };
	};
	Stats GetStats();
	// called-but-not-ported functions with their call counts, most called first
	std::vector<std::pair<std::string, std::uint32_t>> Unported();
	void WriteReport();  // <SKSE logs>\ChainsOfDominion_unported.json
}
