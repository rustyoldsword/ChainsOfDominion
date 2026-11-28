#include "Shim.h"

#include <nlohmann/json.hpp>

namespace CoD::Shim
{
	namespace
	{
		using json = nlohmann::json;
		using RawType = RE::BSScript::TypeInfo::RawType;

		std::vector<std::unique_ptr<Function>>                  g_functions;  // stable addresses for the natives
		std::unordered_map<std::string, std::vector<Function*>> g_bySource;   // "script.source" and "*.source", lower case
		std::string                                             g_upstream;
		std::atomic<std::size_t>                                g_bound{ 0 };
		std::atomic<std::size_t>                                g_live{ 0 };
		std::mutex                                              g_oursLock;
		std::unordered_set<const RE::BSScript::IFunction*>      g_ours;  // every native object this plugin created

		TypeDesc ReadType(const json& a_json)
		{
			TypeDesc    out;
			const auto  type = a_json.value("type", "none");
			out.array = a_json.value("array", false);
			out.cls = a_json.value("class", "");
			out.nativeCls = a_json.value("native_class", "");
			if (type == "int") {
				out.type = Type::Int;
			} else if (type == "float") {
				out.type = Type::Float;
			} else if (type == "bool") {
				out.type = Type::Bool;
			} else if (type == "string") {
				out.type = Type::String;
			} else if (type == "object") {
				out.type = Type::Object;
			}
			return out;
		}

		RawType Raw(RE::BSScript::IVirtualMachine* a_vm, const TypeDesc& a_type)
		{
			std::size_t raw = 0;
			switch (a_type.type) {
			case Type::Int:
				raw = static_cast<std::size_t>(RawType::kInt);
				break;
			case Type::Float:
				raw = static_cast<std::size_t>(RawType::kFloat);
				break;
			case Type::Bool:
				raw = static_cast<std::size_t>(RawType::kBool);
				break;
			case Type::String:
				raw = static_cast<std::size_t>(RawType::kString);
				break;
			case Type::Object:
				{
					// the declared class itself when the VM already knows it (the signature the script was compiled
					// with), else its engine class; Verify() repairs whatever the VM does not accept
					RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> info;
					const char* name = a_type.nativeCls.empty() ? "Form" : a_type.nativeCls.c_str();
					if (a_type.cls.empty() || !a_vm->GetScriptObjectTypeNoLoad(RE::BSFixedString(a_type.cls), info) || !info) {
						if (!a_vm->GetScriptObjectType(RE::BSFixedString(name), info) || !info) {
							a_vm->GetScriptObjectType(RE::BSFixedString("Form"), info);
						}
					}
					raw = info ? static_cast<std::size_t>(info->GetRawType()) : static_cast<std::size_t>(RawType::kNone);
				}
				break;
			default:
				return RawType::kNone;
			}
			if (a_type.array) {
				// literal arrays are the element type + kNoneArray; an object array is the class pointer with bit 0 set
				raw += a_type.type == Type::Object ? static_cast<std::size_t>(RawType::kObject) : static_cast<std::size_t>(RawType::kNoneArray);
			}
			return static_cast<RawType>(raw);
		}

		class Native final : public RE::BSScript::NF_util::NativeFunctionBase
		{
		public:
			explicit Native(Function& a_fn) :
				NativeFunctionBase(a_fn.name, a_fn.script, a_fn.isStatic, static_cast<std::uint16_t>(a_fn.params.size())), _fn(&a_fn)
			{
				std::scoped_lock lock(g_oursLock);
				g_ours.insert(this);
			}

			// the exact signature of the function the script itself declares (taken from the linked script type)
			Native(Function& a_fn, const RE::BSScript::IFunction& a_linked) :
				NativeFunctionBase(a_fn.name, a_fn.script, a_linked.GetIsStatic(), static_cast<std::uint16_t>(a_linked.GetParamCount())), _fn(&a_fn)
			{
				for (std::uint32_t i = 0; i < a_linked.GetParamCount(); ++i) {
					RE::BSFixedString      name;
					RE::BSScript::TypeInfo type;
					a_linked.GetParam(i, name, type);
					_descTable.entries[i].first = name;
					_descTable.entries[i].second = type;
				}
				_retType = a_linked.GetReturnType();
				std::scoped_lock lock(g_oursLock);
				g_ours.insert(this);
			}

			~Native() override
			{
				std::scoped_lock lock(g_oursLock);
				g_ours.erase(this);
			}

			void SetTypes(RE::BSScript::IVirtualMachine* a_vm)
			{
				for (std::size_t i = 0; i < _fn->params.size(); ++i) {
					_descTable.entries[static_cast<std::uint32_t>(i)].first = RE::BSFixedString(_fn->params[i].name);
					_descTable.entries[static_cast<std::uint32_t>(i)].second.SetType(Raw(a_vm, _fn->params[i].type));
				}
				_retType.SetType(Raw(a_vm, _fn->returns));
			}

			bool HasStub() const override { return true; }

			bool MarshallAndDispatch(RE::BSScript::Variable& a_base, RE::BSScript::Internal::VirtualMachine& a_vm, RE::VMStackID a_stack,
				RE::BSScript::Variable& a_result, const RE::BSScript::StackFrame& a_frame) const override
			{
				Function&  fn = *_fn;
				const auto count = ++fn.calls;
				CoD::Shim::Call call(fn, a_base, a_result, a_frame, a_vm, a_stack);  // not IFunction::Call
				if (fn.handler) {
					try {
						fn.handler(call);
					} catch (const std::exception& e) {
						logger::error("shim: {}.{} threw: {}", fn.script, fn.source, e.what());
					}
				} else if (!fn.quiet && count == 1) {
					logger::info("shim: not ported yet - {}.{} ({})", fn.script, fn.source,
						fn.kind == Kind::Event ? "event" : fn.kind == Kind::Function ? "function" : "property");
				}
				if (!call.Returned()) {
					call.ReturnDefault();
				}
				return true;
			}

		private:
			Function* _fn;
		};

		std::vector<Function*>* Find(std::string_view a_script, std::string_view a_source)
		{
			const auto it = g_bySource.find(Lower(a_script) + "." + Lower(a_source));
			return it == g_bySource.end() ? nullptr : &it->second;
		}
	}

	RE::Actor* Call::SelfActor() const
	{
		if (fn.isStatic) {
			return nullptr;
		}
		if (auto* alias = _self.Unpack<RE::BGSRefAlias*>()) {
			return alias->GetActorReference();
		}
		if (auto* actor = _self.Unpack<RE::Actor*>()) {
			return actor;
		}
		if (auto* effect = _self.Unpack<RE::ActiveEffect*>()) {
			return effect->GetTargetActor();
		}
		return nullptr;
	}

	void Call::ReturnDefault()
	{
		_returned = true;
		if (fn.returns.array) {
			_result.SetNone();
			return;
		}
		switch (fn.returns.type) {
		case Type::Int:
			_result.SetSInt(0);
			break;
		case Type::Float:
			_result.SetFloat(0.0f);
			break;
		case Type::Bool:
			_result.SetBool(false);
			break;
		case Type::String:
			_result.SetString("");
			break;
		default:
			_result.SetNone();
			break;
		}
	}

	bool LoadTable()
	{
		const auto path = DataFile("shim-table.json");
		std::ifstream in(path);
		if (!in) {
			logger::error("shim: {} is missing - no Diary of Mine script will work", path.string());
			return false;
		}
		json doc;
		try {
			doc = json::parse(in);
		} catch (const std::exception& e) {
			logger::error("shim: {} is not valid JSON: {}", path.string(), e.what());
			return false;
		}
		std::size_t scripts = 0;
		try {  // a table of the wrong shape must end in a log line, never in an exception thrown through plugin load
		g_upstream = doc.value("upstream", "?");
		for (const auto& script : doc.value("scripts", json::array())) {
			const auto name = script.value("name", "");
			if (name.empty()) {
				continue;
			}
			++scripts;
			for (const auto& f : script.value("functions", json::array())) {
				auto fn = std::make_unique<Function>();
				fn->script = name;
				fn->name = f.value("name", "");
				fn->source = f.value("source", fn->name);
				const auto kind = f.value("kind", "function");
				fn->kind = kind == "event" ? Kind::Event : kind == "getter" ? Kind::Getter : kind == "setter" ? Kind::Setter : Kind::Function;
				fn->isStatic = f.value("static", false);
				if (f.contains("returns")) {
					fn->returns = ReadType(f["returns"]);
				}
				for (const auto& p : f.value("params", json::array())) {
					fn->params.push_back({ p.value("name", ""), ReadType(p) });
				}
				if (fn->name.empty()) {
					continue;
				}
				// getters and setters share the property's name: keep them apart in the lookup
				const std::string source = fn->kind == Kind::Getter ? "get:" + fn->source : fn->kind == Kind::Setter ? "set:" + fn->source : fn->source;
				g_bySource[Lower(name) + "." + Lower(source)].push_back(fn.get());
				g_bySource["*." + Lower(source)].push_back(fn.get());
				g_functions.push_back(std::move(fn));
			}
		}
		} catch (const std::exception& e) {
			logger::error("shim: {} has an unexpected shape ({}) - {} natives were read before the error", path.string(), e.what(), g_functions.size());
		}
		logger::info("shim: table for Diary of Mine {} - {} scripts, {} natives", g_upstream, scripts, g_functions.size());
		return !g_functions.empty();
	}

	namespace
	{
		bool Ours(const RE::BSScript::IFunction* a_fn)
		{
			std::scoped_lock lock(g_oursLock);
			return g_ours.contains(a_fn);
		}

		// the function a linked script type holds under this name (empty state)
		RE::BSScript::IFunction* Linked(RE::BSScript::ObjectTypeInfo& a_info, const Function& a_fn)
		{
			if (a_fn.isStatic) {
				auto* it = a_info.GetGlobalFuncIter();
				for (std::uint32_t i = 0; it && i < a_info.GetNumGlobalFuncs(); ++i) {
					if (it[i].func && _stricmp(it[i].func->GetName().c_str(), a_fn.name.c_str()) == 0) {
						return it[i].func.get();
					}
				}
			} else {
				auto* it = a_info.GetMemberFuncIter();
				for (std::uint32_t i = 0; it && i < a_info.GetNumMemberFuncs(); ++i) {
					if (it[i].func && _stricmp(it[i].func->GetName().c_str(), a_fn.name.c_str()) == 0) {
						return it[i].func.get();
					}
				}
			}
			return nullptr;
		}
	}

	void Verify(const char* a_when, bool a_load)
	{
		auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
		if (!vm) {
			return;
		}
		std::unordered_map<std::string, RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo>> types;
		std::size_t              loaded = 0, notLoaded = 0, live = 0, repaired = 0, dead = 0, missing = 0;
		std::vector<std::string> failures;
		for (auto& fn : g_functions) {
			auto it = types.find(fn->script);
			if (it == types.end()) {
				RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> info;
				const RE::BSFixedString                           name(fn->script);
				const bool ok = a_load ? vm->GetScriptObjectType(name, info) : vm->GetScriptObjectTypeNoLoad(name, info);
				if (!ok || !info || !info->IsLinked()) {
					info.reset();
					++notLoaded;
				} else {
					++loaded;
				}
				it = types.emplace(fn->script, std::move(info)).first;
			}
			if (!it->second) {
				continue;
			}
			auto* linked = Linked(*it->second, *fn);
			if (!linked) {
				++missing;
				if (failures.size() < 12) {
					failures.push_back(fn->script + "." + fn->name + " (not declared by the loaded script)");
				}
				continue;
			}
			if (Ours(linked)) {
				++live;
				continue;
			}
			// the VM holds the script's own unbound native: bind ours with exactly its signature
			vm->BindNativeMethod(new Native(*fn, *linked));
			auto* now = Linked(*it->second, *fn);
			if (now && Ours(now)) {
				++repaired;
			} else {
				++dead;
				if (failures.size() < 12) {
					failures.push_back(fn->script + "." + fn->name);
				}
			}
		}
		g_live = live + repaired;
		logger::info("shim check ({}): {} script(s) loaded, {} not loaded yet; natives live {}, bound now with the script's own signature {}, NOT bound {}, "
					 "not declared {}",
			a_when, loaded, notLoaded, live, repaired, dead, missing);
		for (const auto& name : failures) {
			logger::warn("shim check ({}): {}", a_when, name);
		}
		if (dead) {
			logger::error("shim check ({}): {} native(s) could not be bound - the functions above do nothing in game. Send this log.", a_when, dead);
		}
	}

	bool Register(RE::BSScript::IVirtualMachine* a_vm)
	{
		std::size_t bound = 0;
		for (auto& fn : g_functions) {
			auto* native = new Native(*fn);
			native->SetTypes(a_vm);
			if (a_vm->BindNativeMethod(native)) {
				++bound;
			}
		}
		g_bound = bound;
		const auto stats = GetStats();
		logger::info("shim: {} of {} natives bound; {} have native code, {} are handled elsewhere, {} answer with a default until ported", bound,
			stats.functions, stats.handled, stats.quiet, stats.functions - stats.handled - stats.quiet);
		return true;
	}

	std::size_t On(std::string_view a_script, std::string_view a_source, Handler a_handler)
	{
		auto* list = Find(a_script, a_source);
		if (!list) {
			logger::warn("shim: no function {}.{} in Diary of Mine {} - its native code is unused", a_script, a_source, g_upstream);
			return 0;
		}
		for (auto* fn : *list) {
			fn->handler = a_handler;
		}
		return list->size();
	}

	std::size_t Quiet(std::string_view a_script, std::string_view a_source)
	{
		auto* list = Find(a_script, a_source);
		if (!list) {
			return 0;
		}
		for (auto* fn : *list) {
			fn->quiet = true;
		}
		return list->size();
	}

	Stats GetStats()
	{
		Stats out;
		out.functions = g_functions.size();
		out.bound = g_bound;
		out.live = g_live;
		for (const auto& fn : g_functions) {
			if (fn->handler) {
				++out.handled;
			} else if (fn->quiet) {
				++out.quiet;
			}
		}
		return out;
	}

	std::vector<std::pair<std::string, std::uint32_t>> Unported()
	{
		std::vector<std::pair<std::string, std::uint32_t>> out;
		for (const auto& fn : g_functions) {
			const auto calls = fn->calls.load();
			if (calls && !fn->handler && !fn->quiet) {
				out.emplace_back(fn->script + "." + fn->source, calls);
			}
		}
		std::ranges::sort(out, [](const auto& a, const auto& b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
		return out;
	}

	void WriteReport()
	{
		auto dir = logger::log_directory();
		if (!dir) {
			return;
		}
		const auto list = Unported();
		json       doc;
		doc["upstream"] = g_upstream;
		doc["note"] = "Diary of Mine functions the game called this session that Chains of Dominion has not ported yet";
		auto& items = doc["called_not_ported"] = json::array();
		for (const auto& [name, calls] : list) {
			items.push_back({ { "function", name }, { "calls", calls } });
		}
		std::ofstream out(*dir / "ChainsOfDominion_unported.json", std::ios::trunc);
		if (out) {
			out << doc.dump(1);
		}
	}
}
