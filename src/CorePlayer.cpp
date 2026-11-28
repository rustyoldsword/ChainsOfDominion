#include "CorePlayer.h"

#include "ActorInternal.h"
#include "CoreFamily.h"
#include "CoreLib.h"
#include "Forms.h"
#include "MindState.h"
#include "PersonalityData.h"
#include "Registry.h"
#include "Settings.h"
#include "Shim.h"
#include "Vm.h"

// Diary of Mine 8.5.6f DOM_PlayerAlias.psc (P <line>). The script sits on DOM01's "PlayerAlias"; the same alias also
// carries the player's DOM_Actor and DOM_Mind. The player's slaver skills are the player's own mind (MindLife.cpp
// PlayerMind, co-save 'MIND' v2+); the per-skill getters / trainers are Interactions.cpp's. What the player as a slave
// did (PlayerIsEnslaved ... PlayerIsFreed, SetPlayerNewOwner, the Simple Slavery / Submissive Lola events) is not part
// of this mod (owner's decision 26.11): those natives are quiet.
namespace CoD::CorePlayer
{
	namespace
	{
		using C = Shim::Call;
		using MindT = Mind::Mind;

		RE::Actor* Player() { return RE::PlayerCharacter::GetSingleton(); }

		std::string Name(RE::Actor* a_actor)
		{
			const char* n = a_actor ? a_actor->GetDisplayFullName() : nullptr;
			return n ? n : "";
		}

		// --- the player's words (DOM_Actor fields of the player's alias, kept here) ----------------------------------
		int         g_sexOverride{ -1 };  // DOM_Actor.SetGenderByString on the player (P 678); -1 = the base's sex
		std::string g_title;              // DOM_Actor.title of the player ("" = by type)
		int         g_locationType{ -1 };  // player_location_type (P 23)
		RE::FormID  g_location{ 0 };       // player_current_location
		std::chrono::steady_clock::time_point g_selfCast{};  // the last self-cast (OnSpellCast guard)
		RE::FormID  g_selfCastSpell{ 0 };

		int BaseSex()
		{
			auto* player = Player();
			auto* base = player ? player->GetActorBase() : nullptr;
			return base && base->GetSex() == RE::SEX::kFemale ? 1 : 0;
		}

		// DOM_Core.GetActorGenderByString (C 1654) for the player (actorType 0)
		int GenderByString(std::string_view a_gender)
		{
			const auto is = [&](std::string_view a_word) { return Personality::Data::Same(a_gender, a_word); };
			if (is("male")) {
				return 0;
			}
			if (is("female")) {
				return 1;
			}
			if (is("treat as male")) {
				return 4;
			}
			if (is("treat as female")) {
				return 5;
			}
			if (is("other")) {
				return 6 + BaseSex();
			}
			return BaseSex();
		}

		// DOM_Actor.SetGender / SetGenderByString (A 785-830): the pronouns of each actorSex
		struct Words
		{
			const char *be, *pronoun, *objective, *possessive, *have;
		};
		Words WordsOf(int a_sex)
		{
			switch (a_sex) {
			case 0:
			case 2:
				return { "is", "he", "him", "his", "has" };
			case 1:
			case 3:
				return { "is", "she", "her", "her", "has" };
			default:
				return { "are", "they", "them", "their", "have" };
			}
		}

		// DOM_Actor.setTitleByType(false) (A 1430) for the player: a slaver's title by sex
		std::string TitleByType(int a_sex)
		{
			if (a_sex == 0 || a_sex == 2) {
				return "Master";
			}
			if (a_sex == 1 || a_sex == 3) {
				return "Mistress";
			}
			return a_sex % 2 == 0 ? "Mixter" : "Mixtress";
		}

		// --- locations (DOM_Core.isInDungeon 3335 / isInCity 3359) ----------------------------------------------------
		bool HasLocKw(RE::BGSLocation* a_loc, const char* a_keyword)
		{
			auto* kw = Forms::PropAs<RE::BGSKeyword>("DOM_Core", a_keyword);
			if (!kw) {
				kw = RE::TESForm::LookupByEditorID<RE::BGSKeyword>(a_keyword);
			}
			return a_loc && kw && a_loc->HasKeyword(kw);
		}

		bool InDungeon(RE::BGSLocation* a_loc)
		{
			for (const char* kw : { "LocTypeDungeon", "LocTypeJail", "LocTypeMine", "LocTypeCemetery", "LocTypeCave" }) {
				if (HasLocKw(a_loc, kw)) {
					return true;
				}
			}
			return false;
		}

		bool InCity(RE::BGSLocation* a_loc)
		{
			if (!a_loc || HasLocKw(a_loc, "LocTypePlayerHouse")) {
				return false;
			}
			for (const char* kw : { "LocTypeCity", "LocTypeTown", "LocTypeDwelling", "LocTypeStewardsDwelling", "LocTypeInn", "LocTypeCastle", "LocTypeMilitaryFort",
					 "LocTypeMilitaryCamp" }) {
				if (HasLocKw(a_loc, kw)) {
					return true;
				}
			}
			return false;
		}

		void SetPlayerLocationType()  // P 739
		{
			auto* player = Player();
			auto* loc = player ? player->GetCurrentLocation() : nullptr;
			if (!loc) {
				g_locationType = 0;
				return;
			}
			g_locationType = InDungeon(loc) ? 1 : InCity(loc) ? 2 : 3;  // 3 = wilderness
			g_location = loc->GetFormID();
		}

		// --- the slots and their scripts ------------------------------------------------------------------------------
		RE::BGSRefAlias* AliasById(RE::TESQuest* a_quest, std::int32_t a_id)
		{
			if (!a_quest || a_id < 0) {
				return nullptr;
			}
			for (auto* alias : a_quest->aliases) {
				if (alias && static_cast<std::int32_t>(alias->aliasID) == a_id) {
					return skyrim_cast<RE::BGSRefAlias*>(alias);
				}
			}
			return nullptr;
		}

		RE::BGSRefAlias* PlayerAlias()  // DOM_Core.DOMPlayerAlias
		{
			const auto ids = Forms::PropAliasIDs("DOM_Core", "DOMPlayerAlias");
			return ids.empty() ? nullptr : AliasById(Forms::Home("DOM_Core"), ids.front());
		}

		// actorArray of a manager (DOM_SlaveManager: slave001..128; DOM_SlaverManager: the slaver slots)
		std::vector<RE::BGSRefAlias*> Slots(const char* a_manager)
		{
			std::vector<RE::BGSRefAlias*> out;
			auto*                         quest = Forms::Home(a_manager);
			for (const auto id : Forms::PropAliasIDs(a_manager, "actorAliases")) {
				if (auto* alias = AliasById(quest, id); alias && alias->GetActorReference()) {
					out.push_back(alias);
				}
			}
			return out;
		}

		RE::BGSRefAlias* SlotOf(RE::Actor* a_actor)
		{
			const auto* person = a_actor ? Registry::Find(a_actor) : nullptr;
			if (!person || !person->Is(Registry::kCaptive)) {
				return nullptr;
			}
			auto* alias = AliasById(RE::TESForm::LookupByID<RE::TESQuest>(person->aliasQuest), person->aliasID);
			return alias && alias->GetActorReference() == a_actor ? alias : nullptr;
		}

		RE::VMHandle AliasHandle(RE::BGSRefAlias* a_alias)
		{
			auto* vm = Vm::Get();
			auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
			return policy && a_alias ? policy->GetHandleForObject(RE::BGSRefAlias::VMTYPEID, a_alias) : RE::VMHandle{};
		}

		RE::BSTSmartPointer<RE::BSScript::Object> ScriptOf(RE::BGSRefAlias* a_alias, const char* a_class)
		{
			RE::BSTSmartPointer<RE::BSScript::Object> object;
			if (auto* vm = Vm::Get(); vm && a_alias) {
				vm->FindBoundObject(AliasHandle(a_alias), a_class, object);
			}
			return object;
		}

		// a DOM_Actor argument (the alias script object) -> the actor in that alias
		RE::Actor* ScriptActor(C& a_call, std::size_t a_index)
		{
			auto& var = a_call.ArgVar(a_index);
			if (!var.IsObject()) {
				return nullptr;
			}
			auto  object = var.GetObject();
			auto* policy = a_call.vm.GetObjectHandlePolicy();
			if (!object || !policy) {
				return nullptr;
			}
			auto* alias = static_cast<RE::BGSRefAlias*>(policy->GetObjectForHandle(RE::BGSRefAlias::VMTYPEID, object->GetHandle()));
			return alias ? alias->GetActorReference() : nullptr;
		}

		class VarArgs final : public RE::BSScript::IFunctionArguments
		{
		public:
			explicit VarArgs(std::vector<RE::BSScript::Variable> a_vars) : _vars(std::move(a_vars)) {}
			bool operator()(RE::BSScrapArray<RE::BSScript::Variable>& a_dst) const override
			{
				a_dst.resize(static_cast<std::uint32_t>(_vars.size()));
				for (std::uint32_t i = 0; i < _vars.size(); ++i) {
					a_dst[i] = _vars[i];
				}
				return true;
			}

		private:
			std::vector<RE::BSScript::Variable> _vars;
		};

		template <class T>
		RE::BSScript::Variable Var(T a_value)
		{
			RE::BSScript::Variable v;
			v.Pack(std::move(a_value));
			return v;
		}

		RE::BSScript::Variable ActorVar(RE::Actor* a_actor)  // a DOM_Actor value (None when not a captive)
		{
			RE::BSScript::Variable v;
			if (auto object = ScriptOf(SlotOf(a_actor), "DOM_Actor")) {
				v.SetObject(object);
			} else {
				v.SetNone();
			}
			return v;
		}

		// a DOM_Actor method of a slot (fire and forget: it lands in that native's handler on a later frame)
		void AliasCall(RE::BGSRefAlias* a_alias, const char* a_function, std::vector<RE::BSScript::Variable> a_args)
		{
			auto* vm = Vm::Get();
			if (!vm || !a_alias) {
				return;
			}
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
			vm->DispatchMethodCall(AliasHandle(a_alias), "DOM_Actor", a_function, new VarArgs(std::move(a_args)), none);
		}

		bool Together(RE::Actor* a_a, RE::Actor* a_b, float a_distance)  // DOM_Util.IsTogetherWithFast
		{
			return a_a && a_b && ActorAlias::Together(a_a, a_b, a_distance);
		}

		bool Attentive(RE::Actor* a_actor)  // DOM_Actor.IsAttentive (ActorExtras.cpp keeps the flag)
		{
			const auto* s = ActorAlias::Find(a_actor);
			return s && s->attentive;
		}

		MindT& PlayerMind() { return MindT::PlayerMind(); }

		void Kink(RE::Actor* a_slave, int a_kink, float a_weight)
		{
			if (auto* m = a_slave ? Mind::Find(a_slave) : nullptr) {
				m->CheckAndRegisterKink(a_kink, a_weight);
			}
		}

		// --- TrainSlavers / TrainSlaves (P 1088 / 1116): the others who watch learn from it -------------------------
		void TrainWatchers(const char* a_manager, RE::Actor* a_actor, std::string_view a_type, float a_amount)
		{
			if (!a_actor) {
				return;
			}
			const bool always = a_type == "public_humiliation" || a_type == "to be sacrificed";
			int        n = 0;
			for (auto* alias : Slots(a_manager)) {
				auto* other = alias->GetActorReference();
				if (!other || other == a_actor || !(always || Attentive(other)) || !Together(a_actor, other, 2000.0f)) {  // 2000 = 30 m
					continue;
				}
				// the DOMSendEvt.sendDOMEvents branch sends the same call as a mod event: the direct call is made
				AliasCall(alias, "TrainForSlaver", { ActorVar(a_actor), Var(a_amount), Var(std::int32_t{ 0 }), Var(std::string(a_type)) });
				++n;
			}
			if (n > 0) {
				logger::info("player: {} watcher(s) of {} learn from '{}' ({})", n, Name(a_actor), a_type, a_manager);
			}
		}

		void TrainSlavers(RE::Actor* a_actor, std::string_view a_type, float a_amount) { TrainWatchers("DOM_SlaverManager", a_actor, a_type, a_amount); }
		void TrainSlaves(RE::Actor* a_actor, std::string_view a_type, float a_amount) { TrainWatchers("DOM_SlaveManager", a_actor, a_type, a_amount); }

		// --- HasFlingWith / HasSexWith / HasChatWith (P 1013-1086): the jealous ones nearby take note ----------------
		void TellOthers(RE::Actor* a_actor, const char* a_function, float a_distance, bool a_inLoveOnly)
		{
			if (!a_actor) {
				return;
			}
			for (auto* alias : Slots("DOM_SlaveManager")) {
				auto* other = alias->GetActorReference();
				if (!other || other == a_actor || !Together(other, a_actor, a_distance)) {
					continue;
				}
				if (a_inLoveOnly) {
					auto* m = Mind::Find(other);
					if (!m || !m->IsInLove()) {
						continue;
					}
				}
				AliasCall(alias, a_function, { ActorVar(a_actor) });
			}
		}

		// one trade of the ledger (P 899-1011): the player's skill, the player's counter, the slave's kink, the watchers
		void Trade(RE::Actor* a_slave, int a_skill, float a_amount, int a_kink, const char* a_type, void (MindT::*a_set)(int), int (MindT::*a_get)())
		{
			auto& p = PlayerMind();
			MindT::player_TrainSkill(a_skill, a_amount);
			(p.*a_set)((p.*a_get)() + 1);
			if (!a_slave) {
				logger::info("player: {} (no slave named)", a_type);
				return;
			}
			if (a_kink > 0) {
				Kink(a_slave, a_kink, 2.0f);
			}
			TrainSlavers(a_slave, a_type, 0.1f);
			TrainSlaves(a_slave, a_type, 0.1f);
			logger::info("player: {} {} {:08X}", a_type, Name(a_slave), a_slave->GetFormID());
		}

		// OnVampireFeed (P 1143)
		void VampireFeed(RE::Actor* a_target)
		{
			auto* player = Player();
			if (!a_target || !player) {
				return;
			}
			MindT::player_TrainSkill(15, 2.0f);  // TrainSkillPredator(2.0)
			std::string name;
			int         trait = 0;
			if (auto* m = Registry::IsCaptive(a_target) ? Mind::Find(a_target) : nullptr) {
				name = m->name;
				trait = m->TrainForVampireFed(player);
			} else {
				name = Name(a_target);
				trait = CoreLib::NpcTrainingRandom(a_target, 5.0f);  // DOM_Core.DOMNPCTrainingRandom (C 4286)
			}
			// DoM bug, fixed: the fifth case tested hexaco_trait == 3 again, so "flaccid" (4) was never said (P 1167)
			static constexpr const char* how[] = { "a docile ", "a shaking ", "an innocent ", "a tamed ", "a flaccid " };
			const std::string line = std::string("You feed on ") + (trait >= 0 && trait < 5 ? how[trait] : "a compliant ") + name;
			CoD::Notify(line);
			logger::info("player: vampire feed on {} {:08X} (trait {})", name, a_target->GetFormID(), trait);
		}

		// OnSpellCast (P 58): DoM's info / mood / diary / menu spells aimed at nothing are cast on the player instead
		void SpellCast(RE::TESForm* a_spell)
		{
			auto* player = Player();
			auto* spell = a_spell ? a_spell->As<RE::SpellItem>() : nullptr;
			if (!player || !spell) {
				return;
			}
			auto* pick = RE::CrosshairPickData::GetSingleton();
			auto  ref = pick ? pick->GetActiveTarget().get() : RE::TESObjectREFRPtr{};
			if (ref && ref->As<RE::Actor>()) {
				return;
			}
			bool ours = false;
			for (const char* prop : { "DOMInfoSpell", "DOMMoodInfoSpell", "DOMDiarySpell", "DOMMenuSpell" }) {
				if (Forms::Prop("DOM_PlayerAlias", prop) == spell) {
					ours = true;
				}
			}
			if (!ours) {
				return;
			}
			// the self-cast below may itself reach OnSpellCast on a later frame: one self-cast per spell and second
			const auto now = std::chrono::steady_clock::now();
			if (g_selfCastSpell == spell->GetFormID() && now - g_selfCast < std::chrono::seconds(1)) {
				return;
			}
			g_selfCast = now;
			g_selfCastSpell = spell->GetFormID();
			if (auto* caster = player->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant)) {
				caster->CastSpellImmediate(spell, false, player, 1.0f, false, 0.0f, player);  // Spell.Cast(PlayerRef, PlayerRef)
				logger::info("player: {} aimed at nothing - cast on the player", spell->GetName());
			}
		}

		void Hud(const std::string& a_text) { CoD::Notify(a_text); }  // P 1177 HudNotification
	}

	// ===================================================================================================== public API
	int PlayerSex() { return g_sexOverride >= 0 ? g_sexOverride : BaseSex(); }  // P 718

	std::string PlayerTitle() { return g_title.empty() ? TitleByType(PlayerSex()) : g_title; }  // P 694 (DOM_Actor.getTitle)

	std::string PlayerBadName()  // P 725 SetPlayerStrings
	{
		const int s = PlayerSex();
		return s == 0 || s == 2 ? "bastard" : s == 1 || s == 3 ? "bitch" : "bitchard";
	}

	std::string PlayerNeutralName()
	{
		const int s = PlayerSex();
		return s == 0 || s == 2 ? "guy" : s == 1 || s == 3 ? "girl" : "person";
	}

	int PlayerLocationType()  // P 687
	{
		if (g_locationType == -1) {
			SetPlayerLocationType();
		}
		return g_locationType;
	}

	// HasSold 945 / HasSoldAtAuction 959 / HasBought 973 / HasBoughtAtAuction 987
	void HasSold(RE::Actor* a_slave, bool a_auction)
	{
		// DoM bug, fixed: HasSoldAtAuction registered kink 97 "being enslaved" under the comment "standing on the auction
		// block" (95, as OnSimpleSlaveryAuction uses it); HasSold's own 96 "being sold as a slave" is kept (P 966)
		Trade(a_slave, 16, 0.5f, a_auction ? 95 : 96, "sold", &MindT::set_number_of_soldslaves, &MindT::number_of_soldslaves);
	}

	void HasBought(RE::Actor* a_slave, bool a_auction)
	{
		// DoM bug, fixed: HasBoughtAtAuction registered 97 under "standing on the auction block" (95) (P 994). Kept: the
		// auction trains the slaver skill by 2.0 instead of 0.5 - but only when a slave is named, as DoM (P 989-993)
		Trade(a_slave, 16, a_auction && a_slave ? 2.0f : 0.5f, a_auction ? 95 : 97, "bought", &MindT::set_number_of_boughtslaves, &MindT::number_of_boughtslaves);
	}

	void HasRansomed(RE::Actor* a_slave)  // P 1001
	{
		if (!a_slave) {
			return;
		}
		Trade(a_slave, 17, 0.5f, 94, "ransomed", &MindT::set_number_of_ransomedslaves, &MindT::number_of_ransomedslaves);
	}

	void HasWhored(RE::Actor* a_slave)  // P 921
	{
		if (!a_slave) {
			return;
		}
		// DoM bug, fixed: a whored slave counted as a recruited slaver (number_of_recruitedslavers += 1, P 927); the mind
		// has number_of_whoredslaves for it. The kink 67 "being whored" weighs 1.0 in DoM (not the 2.0 of the others).
		auto& p = PlayerMind();
		MindT::player_TrainSkill(14, 0.5f);
		p.set_number_of_whoredslaves(p.number_of_whoredslaves() + 1);
		Kink(a_slave, 67, 1.0f);
		TrainSlavers(a_slave, "whored", 0.1f);
		TrainSlaves(a_slave, "whored", 0.1f);
		logger::info("player: whored {} {:08X}", Name(a_slave), a_slave->GetFormID());
	}

	void HasRecruited(RE::Actor* a_slave)  // P 910
	{
		if (!a_slave) {
			return;
		}
		Trade(a_slave, 13, 0.5f, 0, "recruited", &MindT::set_number_of_recruitedslavers, &MindT::number_of_recruitedslavers);
	}

	void HasBroken(RE::Actor* a_slave)  // P 899
	{
		if (!a_slave) {
			return;
		}
		Trade(a_slave, 12, 0.5f, 0, "broken", &MindT::set_number_of_brokenslaves, &MindT::number_of_brokenslaves);
	}

	void OnGame()
	{
		g_sexOverride = -1;
		g_title.clear();
		g_locationType = -1;
		g_location = 0;
		g_selfCastSpell = 0;
	}

	void Define()
	{
		const auto P = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_PlayerAlias", a_fn, std::move(a_handler)); };

		// --- start-up: the native start-up is main.cpp OnGame (kNewGame / kPostLoadGame); the player's mind is made on
		// first use (MindLife.cpp PlayerMind), the ledger by Diary.cpp (RetrieveDiaries). DoM's waits for the race menu,
		// its "creation successful" message box and the RegisterForMenu plumbing have no meaning natively.
		for (const char* name : { "OnInit", "OnPlayerLoadGame", "Initialize", "InitializePlayer", "PreInitializePlayer", "ResetInitializePlayer" }) {
			Shim::Quiet("DOM_PlayerAlias", name);
		}
		// RetrieveSkills (P 823): the legacy DOM_Core.__skill_* (always 0 on a new game) into the player's mind, once,
		// and DOM_Core.playerTitle (never set in 8.5.6f). New game only: nothing to copy.
		P("RetrieveSkills", [](C&) {});
		// the player as a slave (owner's decision 26.11): the Simple Slavery / Submissive Lola registrations, the player's
		// enslavement, owner, tied / untied / stripped / freed states, the player's own mood check
		for (const char* name : { "InitializeEvts", "PlayerIsEnslaved", "SetPlayerNewOwner", "PlayerIsTied", "PlayerIsUnTied", "PlayerIsStripped", "PlayerIsFreed",
				 "CheckMood" }) {
			Shim::Quiet("DOM_PlayerAlias", name);
		}

		// --- engine events of the player's alias ----------------------------------------------------------------------
		P("OnLocationChange", [](C&) {  // P 661
			SetPlayerLocationType();
			CoreFamily::DoLocationChange();  // DOM_Core.DoLocationChange (C 10858)
		});
		P("OnSpellCast", [](C& c) { SpellCast(c.Arg<RE::TESForm*>(0)); });
		P("OnVampireFeed", [](C& c) { VampireFeed(c.Arg<RE::Actor*>(0)); });

		// --- identity and words (P 94, 129, 671-737) -------------------------------------------------------------------
		P("UpdatePlayerIdentity", [](C&) {  // P 94: the base name back on the player (a "Prisoner" start keeps its name)
			auto* player = Player();
			auto* base = player ? player->GetActorBase() : nullptr;
			const char* baseName = base ? base->GetName() : nullptr;
			if (player && baseName && *baseName && std::string_view(baseName) != "Prisoner" && Name(player) != baseName) {
				player->SetDisplayName(baseName, true);
				logger::info("player: display name set back to the base name '{}'", baseName);
			}
			if (player) {
				PlayerMind().SetDisplayName(Name(player));
			}
		});
		P("GetDiaryBook", [](C& c) {  // P 129: the ledger (the journal is the player-as-slave diary)
			auto* book = Forms::Prop("DOM_PlayerAlias", "DiaryLedgerPlayer");
			RE::BSTSmartPointer<RE::BSScript::Object> object;
			if (auto* vm = Vm::Get(); vm && book) {
				vm->FindBoundObject(Vm::HandleOf(book), "DOM_DiaryBook", object);
			}
			c.ReturnScript(object);
		});
		P("GetPlayerTitleIfRespectful", [](C& c) { c.Return(c.Arg<bool>(0) ? PlayerTitle() : "this " + PlayerBadName()); });  // P 671
		P("SetPlayerGenderByString", [](C& c) {  // P 678 (+ SetPlayerStrings, which PlayerBadName derives)
			const auto gender = c.Arg<std::string>(0);
			if (gender.empty()) {
				return;  // DOM_Actor.SetGenderByString returns on ""
			}
			g_sexOverride = GenderByString(gender);
			if (auto* player = Player()) {
				Registry::SetRank(player, "DOMActorGender", g_sexOverride);  // A 861
			}
			logger::info("player: gender '{}' -> actorSex {}", gender, g_sexOverride);
		});
		P("SetPlayerTitleByString", [](C& c) {  // P 683 -> DOM_Actor.setTitle (A 1413): a set title ends with a space
			auto title = c.Arg<std::string>(0);
			if (!title.empty() && title.back() != ' ') {
				title += ' ';
			}
			g_title = title;
		});
		P("GetPlayerLocationType", [](C& c) { c.Return(static_cast<std::int32_t>(PlayerLocationType())); });
		P("SetPlayerLocationType", [](C&) { SetPlayerLocationType(); });
		P("GetPlayerTitle", [](C& c) { c.Return(PlayerTitle()); });
		P("GetPlayerPossessive", [](C& c) { c.Return(std::string(WordsOf(PlayerSex()).possessive)); });
		P("GetPlayerObjective", [](C& c) { c.Return(std::string(WordsOf(PlayerSex()).objective)); });
		P("GetPlayerPronoun", [](C& c) { c.Return(std::string(WordsOf(PlayerSex()).pronoun)); });
		P("GetPlayerBeVerb", [](C& c) { c.Return(std::string(WordsOf(PlayerSex()).be)); });
		P("GetPlayerHaveVerb", [](C& c) { c.Return(std::string(WordsOf(PlayerSex()).have)); });
		P("GetPlayerSex", [](C& c) { c.Return(static_cast<std::int32_t>(PlayerSex())); });
		P("SetPlayerStrings", [](C&) {});  // P 725: playerBadName / playerNeutralName are derived from the sex on read

		// --- the player's face: tears through the player's DOM_Actor (Bridges.cpp), blush and drool are DOM_Actor's -----
		P("RemoveTears", [](C&) { AliasCall(PlayerAlias(), "TryRemoveTears", { Var(std::int32_t{ 10 }) }); });  // P 589
		P("RemoveBlush", [](C&) { AliasCall(PlayerAlias(), "TryRemoveBlush", {}); });                           // P 596
		P("RemoveDrool", [](C&) { AliasCall(PlayerAlias(), "TryRemoveDrool", {}); });                           // P 603

		// --- the slave trade (P 899-1011) --------------------------------------------------------------------------------
		P("HasBroken", [](C& c) { HasBroken(ScriptActor(c, 0)); });
		P("HasRecruited", [](C& c) { HasRecruited(ScriptActor(c, 0)); });
		P("HasWhored", [](C& c) { HasWhored(ScriptActor(c, 0)); });
		P("HasCaptured", [](C& c) {  // P 933 (a capture through Captivity does this in Mind::OnCaptured already)
			auto* slave = ScriptActor(c, 0);
			if (!slave) {
				return;
			}
			Trade(slave, 15, 0.5f, 97, "captured", &MindT::set_number_of_capturedslaves, &MindT::number_of_capturedslaves);
		});
		P("HasSold", [](C& c) { HasSold(ScriptActor(c, 0), false); });
		P("HasSoldAtAuction", [](C& c) { HasSold(ScriptActor(c, 0), true); });
		P("HasBought", [](C& c) { HasBought(ScriptActor(c, 0), false); });
		P("HasBoughtAtAuction", [](C& c) { HasBought(ScriptActor(c, 0), true); });
		P("HasRansomed", [](C& c) { HasRansomed(ScriptActor(c, 0)); });
		// the jealousy of the others (DOM_Actor.IncrementFling / IncrementRape / IncrementChat on their slots)
		P("HasFlingWith", [](C& c) { TellOthers(ScriptActor(c, 0), "IncrementFling", 3000.0f, true); });  // P 1013: 3000 = 42 m
		P("HasSexWith", [](C& c) {  // P 1037: only a non-consensual one
			if (c.Arg<bool>(1)) {
				TellOthers(ScriptActor(c, 0), "IncrementRape", 3000.0f, false);
			}
		});
		P("HasChatWith", [](C& c) { TellOthers(ScriptActor(c, 0), "IncrementChat", 1500.0f, true); });  // P 1064: 1500 = 21 m
		P("TrainSlavers", [](C& c) { TrainSlavers(ScriptActor(c, 0), c.Arg<std::string>(1), c.Arg<float>(2)); });
		P("TrainSlaves", [](C& c) { TrainSlaves(ScriptActor(c, 0), c.Arg<std::string>(1), c.Arg<float>(2)); });

		// --- logs (P 1177-1191) ----------------------------------------------------------------------------------------
		P("HudNotification", [](C& c) { Hud(c.Arg<std::string>(0)); });
		P("LogInfo", [](C& c) { logger::info("DOM_PlayerAlias: {}", c.Arg<std::string>(0)); });
		P("LogTrace", [](C& c) {
			if (Settings::Bool("VerboseMode")) {
				logger::info("DOM_PlayerAlias: {}", c.Arg<std::string>(0));
			}
		});
	}
}
