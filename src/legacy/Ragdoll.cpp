#include "Ragdoll.h"

#include "Forms.h"
#include "Pump.h"
#include "../Vm.h"

namespace DOMFW::Ragdoll
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		Settings g_settings;

		struct Calm
		{
			RE::ActorHandle   actor;
			Clock::time_point until;
			std::string       hold;
			Clock::time_point start;
			float             topSpeed{ 0.0f };
			float             topSpin{ 0.0f };
			float             topAt{ 0.0f };     // seconds after death of the top speed
			std::string       topBone;
			float             movedAt{ -1.0f };  // first time any body moved faster than 0.5 m/s
			int               clamped{ 0 };
			int               bodies{ 0 };
			float             startZ{ 0.0f };   // the reference's height at death
			float             startX{ 0.0f };   // 0.19.4: and where it stood, for the sideways drift of the body
			float             startY{ 0.0f };
			std::string       layersEnd;        // 0.19.4: layers and motion types of all bodies on the last frame
			RE::NiAVObject*   lastRoot{ nullptr };  // 0.19.6: the 3D root seen last frame - a new one = the model was rebuilt
			float             nextSample{ 0.0f };
			std::string       timeline;         // 0.18.1: pelvis height/layer/motion every 0.25 s
			std::string       layers;           // collision layers of all bodies, first frame
			int               relayered{ 0 };   // 0.18.3: bodies moved from BipedNoCC to DeadBip
		};
		std::vector<Calm> g_calm;  // main thread only
		bool              g_running{ false };

		// 0.19.6: what happens to a watched corpse, with the time since death - equipment changes, animation events and
		// model rebuilds (a tied corpse lay still ~6 s, then was thrown ~2 m into the tied pose and lost its TNG slot 52,
		// owner 23.11; the cause is not in the ragdoll's own motion)
		struct Journal
		{
			Clock::time_point start;
			std::string       text;
			int               entries{ 0 };
		};
		std::mutex                             g_journalLock;
		std::unordered_map<RE::FormID, Journal> g_journal;

		void Note(RE::FormID a_id, const std::string& a_what)
		{
			std::scoped_lock lock(g_journalLock);
			const auto it = g_journal.find(a_id);
			if (it == g_journal.end() || it->second.entries >= 150) {
				return;
			}
			const float t = std::chrono::duration<float>(Clock::now() - it->second.start).count();
			it->second.text += std::format(" {:.2f}s {};", t, a_what);
			++it->second.entries;
		}

		class EquipSink final : public RE::BSTEventSink<RE::TESEquipEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::TESEquipEvent* a_event, RE::BSTEventSource<RE::TESEquipEvent>*) override
			{
				if (a_event && a_event->actor) {
					const auto  id = a_event->actor->GetFormID();
					auto*       item = RE::TESForm::LookupByID(a_event->baseObject);
					const char* name = item ? item->GetName() : "";
					Note(id, std::format("{} {:08X} {}", a_event->equipped ? "equip" : "unequip", a_event->baseObject, name ? name : ""));
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		} g_equipSink;

		class GraphSink final : public RE::BSTEventSink<RE::BSAnimationGraphEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::BSAnimationGraphEvent* a_event, RE::BSTEventSource<RE::BSAnimationGraphEvent>*) override
			{
				if (a_event && a_event->holder) {
					Note(a_event->holder->GetFormID(), std::format("anim '{}'", a_event->tag.c_str() ? a_event->tag.c_str() : ""));
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		} g_graphSink;

		float Length(const RE::hkVector4& a_v)
		{
			alignas(16) float f[4];
			_mm_store_ps(f, a_v.quad);
			return std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
		}

		RE::hkVector4 Scaled(const RE::hkVector4& a_v, float a_k)
		{
			return RE::hkVector4(_mm_mul_ps(a_v.quad, _mm_set1_ps(a_k)));
		}

		// what holds the actor in place, or "" when it is free
		std::string Hold(RE::Actor* a_actor)
		{
			std::vector<std::string> why;
			const auto& rt = a_actor->GetActorRuntimeData();
			if (rt.boolFlags.all(RE::Actor::BOOL_FLAGS::kMovementBlocked)) {
				why.emplace_back("movement blocked");
			}
			if (rt.boolBits.all(RE::Actor::BOOL_BITS::kParalyzed)) {
				why.emplace_back("paralysed");
			}
			if (const auto* state = a_actor->AsActorState(); state && state->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) {
				why.emplace_back(std::format("sit/sleep state {}", static_cast<int>(state->GetSitSleepState())));
			}
			bool synced = false;
			if (a_actor->GetGraphVariableBool("bIsSynced", synced) && synced) {
				why.emplace_back("paired animation");
			}
			if (Forms::InFaction(a_actor, Forms::Get().tied)) {
				why.emplace_back("tied");
			}
			std::string out;
			for (const auto& w : why) {
				out += out.empty() ? w : ", " + w;
			}
			return out;
		}

		// SetRestrained(false), SetDontMove(false), ClearKeepOffsetFromActor(), SetVehicle(None) on the dying actor
		void Release(RE::Actor* a_actor)
		{
			// the movement block is a flag on the actor; the life state is left alone (the actor is dying)
			a_actor->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kMovementBlocked);
			CoD::Vm::CallNative(a_actor, "ClearKeepOffsetFromActor", CoD::Vm::Callback{});
			RE::TESObjectREFR* noVehicle = nullptr;
			CoD::Vm::CallNative(a_actor, "SetVehicle", CoD::Vm::Callback{}, std::move(noVehicle));
		}

		// one frame: every rigid body of each calmed ragdoll held under the limits
		void Step()
		{
			const auto now = Clock::now();
			for (auto it = g_calm.begin(); it != g_calm.end();) {
				auto  ptr = it->actor.get();
				auto* actor = ptr.get();
				auto* root = actor ? actor->Get3D(false) : nullptr;
				if (actor && root != it->lastRoot) {
					if (it->lastRoot) {
						Note(actor->GetFormID(), "3D rebuilt");
					}
					it->lastRoot = root;
				}
				auto* cell = actor ? actor->GetParentCell() : nullptr;
				auto* world = cell ? cell->GetbhkWorld() : nullptr;
				if (!actor || now > it->until || !root || !world) {
					if (actor) {
						const auto& rt = actor->GetActorRuntimeData();
						logger::info("ragdoll: {} {:08X} {} ({}) - {} bodies, first moved {:.2f} s, top speed {:.1f} m/s at {:.2f} s on '{}', top spin "
									 "{:.1f} rad/s, {} clamp(s); afterwards movement still blocked {}",
							actor->GetName(), actor->GetFormID(), g_settings.observe ? "watched" : "calmed", it->hold, it->bodies, it->movedAt,
							it->topSpeed, it->topAt, it->topBone, it->topSpin, it->clamped,
							rt.boolFlags.all(RE::Actor::BOOL_FLAGS::kMovementBlocked));
						// height of the pelvis relative to where the actor died, its collision layer and Havok motion
						// type (2 box/4 dynamic... 5 keyframed, 6 fixed), and the layers of all bodies on the first frame
						logger::info("ragdoll: {} {:08X} layers at death: {}; at the end: {}; {} body(ies) moved BipedNoCC -> DeadBip; pelvis:{}; "
									 "reference now z{:+.0f} xy{:.0f}",
							actor->GetName(), actor->GetFormID(), it->layers, it->layersEnd.empty() ? "?" : it->layersEnd, it->relayered,
							it->timeline, actor->GetPositionZ() - it->startZ,
							std::hypot(actor->GetPositionX() - it->startX, actor->GetPositionY() - it->startY));
					}
					if (actor) {
						actor->RemoveAnimationGraphEventSink(&g_graphSink);
						std::string text;
						{
							std::scoped_lock lock(g_journalLock);
							if (const auto j = g_journal.find(actor->GetFormID()); j != g_journal.end()) {
								text = std::move(j->second.text);
								g_journal.erase(j);
							}
						}
						logger::info("ragdoll: {} {:08X} events after death:{}", actor->GetName(), actor->GetFormID(), text.empty() ? " none" : text);
					}
					it = g_calm.erase(it);
					continue;
				}
				const float t = std::chrono::duration<float>(now - it->start).count();
				int         bodies = 0;
				const bool  sample = t >= it->nextSample;
				const bool  census = it->layers.empty();
				const bool  last = now + std::chrono::milliseconds(40) > it->until;  // ~the last frame of the watch
				std::map<std::string, int> endCount;
				std::map<std::string, int> layerCount;
				std::string pelvis;
				// 0.18.3: a corpse held by DoM (tied: on a vehicle) can keep its ragdoll on BipedNoCC, the layer of a live
				// biped without a character controller; the death switch to DeadBip is skipped and the body falls through
				// the ground (farmer 19.11: BipedNoCC x18, fell 359 units; a tied bandit on DeadBip lay still). Collected
				// here, moved after the world lock is let go (the engine setter updates the world filter itself).
				std::vector<RE::NiAVObject*> relayer;
				std::optional<RE::BSReadLockGuard>  read;   // observing only reads the bodies
				std::optional<RE::BSWriteLockGuard> write;
				if (g_settings.observe) {
					read.emplace(world->worldLock);
				} else {
					write.emplace(world->worldLock);
				}
				RE::BSVisit::TraverseScenegraphCollision(root, [&](RE::bhkNiCollisionObject* a_co) {
					auto* body = a_co && a_co->body ? skyrim_cast<RE::bhkRigidBody*>(a_co->body.get()) : nullptr;
					auto* rb = body ? body->GetRigidBody() : nullptr;
					if (!rb) {
						return RE::BSVisit::BSVisitControl::kContinue;
					}
					const RE::hkVector4 v = rb->motion.linearVelocity;
					const RE::hkVector4 w = rb->motion.angularVelocity;
					const float speed = Length(v);
					const float spin = Length(w);
					++bodies;
					const char* bone = a_co->sceneObject ? a_co->sceneObject->name.c_str() : "?";
					if (census) {
						++layerCount[std::string(RE::CollisionLayerToString(rb->collidable.GetCollisionLayer()))];
					}
					if (last) {
						++endCount[std::format("{} m{}", RE::CollisionLayerToString(rb->collidable.GetCollisionLayer()), static_cast<int>(rb->motion.type.get()))];
					}
					if (g_settings.corpseLayer && it->hold != "free" && a_co->sceneObject &&
						rb->collidable.GetCollisionLayer() == RE::COL_LAYER::kBipedNoCC) {
						relayer.push_back(a_co->sceneObject);
					}
					if (sample && pelvis.empty() && (std::string_view(bone).find("Pelvis") != std::string_view::npos ||
														std::string_view(bone).find("Spine [Spn0]") != std::string_view::npos)) {
						alignas(16) float p[4];
						_mm_store_ps(p, rb->motion.motionState.transform.translation.quad);
						constexpr float kToGame = 69.99f;  // Havok metres to game units
						pelvis = std::format(" {:.2f}s z{:+.0f} xy{:.0f} {} m{}", t, p[2] * kToGame - it->startZ,
							std::hypot(p[0] * kToGame - it->startX, p[1] * kToGame - it->startY),
							RE::CollisionLayerToString(rb->collidable.GetCollisionLayer()), static_cast<int>(rb->motion.type.get()));
					}
					if (speed > it->topSpeed) {
						it->topSpeed = speed;
						it->topAt = t;
						it->topBone = a_co->sceneObject ? a_co->sceneObject->name.c_str() : "?";
					}
					it->topSpin = std::max(it->topSpin, spin);
					if (it->movedAt < 0.0f && speed > 0.5f) {
						it->movedAt = t;
					}
					if (g_settings.observe) {
						return RE::BSVisit::BSVisitControl::kContinue;
					}
					if (speed > g_settings.maxSpeed) {
						body->SetLinearVelocity(Scaled(v, g_settings.maxSpeed / speed));
						++it->clamped;
					}
					if (spin > g_settings.maxSpin) {
						body->SetAngularVelocity(Scaled(w, g_settings.maxSpin / spin));
						++it->clamped;
					}
					return RE::BSVisit::BSVisitControl::kContinue;
				});
				read.reset();
				write.reset();
				for (auto* node : relayer) {
					node->SetCollisionLayer(RE::COL_LAYER::kDeadBip);
					++it->relayered;
				}
				it->bodies = std::max(it->bodies, bodies);
				if (last && it->layersEnd.empty()) {
					for (const auto& [name, n] : endCount) {
						it->layersEnd += std::format("{}{} x{}", it->layersEnd.empty() ? "" : ", ", name, n);
					}
				}
				if (census) {
					for (const auto& [name, n] : layerCount) {
						it->layers += std::format("{}{} x{}", it->layers.empty() ? "" : ", ", name, n);
					}
					if (it->layers.empty()) {
						it->layers = "none";
					}
				}
				if (sample) {
					it->timeline += pelvis.empty() ? std::format(" {:.2f}s no pelvis body", t) : pelvis;
					it->nextSample = t + 0.25f;
				}
				++it;
			}
		}

		// main thread, about every frame while a body is calmed
		bool Pump()
		{
			Step();
			if (g_calm.empty()) {
				g_running = false;
				return false;
			}
			return true;
		}

		class DeathSink final : public RE::BSTEventSink<RE::TESDeathEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent* a_event, RE::BSTEventSource<RE::TESDeathEvent>*) override
			{
				if (!g_settings.enabled || !a_event || a_event->dead || !a_event->actorDying) {
					return RE::BSEventNotifyControl::kContinue;
				}
				auto* actor = a_event->actorDying->As<RE::Actor>();
				if (!actor || actor->IsPlayerRef()) {
					return RE::BSEventNotifyControl::kContinue;
				}
				auto hold = Hold(actor);
				if (hold.empty() && !g_settings.allDeaths) {
					return RE::BSEventNotifyControl::kContinue;
				}
				// A Diary of Mine tie keeps its looping idle running on the corpse: the ragdoll is pulled into the tied pose,
				// floats up and twitches there (Aela 18.11; IdleForceDefaultState sent to the corpse stopped it). Leave the
				// idle at the moment of death so the death ragdoll is the only thing driving the body.
				const bool tied = Forms::InFaction(actor, Forms::Get().tied);
				if (tied && g_settings.resetTiedIdle) {
					actor->NotifyAnimationGraph("IdleForceDefaultState"sv);
				}
				// 0.19.9: a tied corpse stays bound to DoM's pose marker (SetVehicle, sit state 3). Every later model rebuild -
				// Dismembering Framework re-equipping its stump on the corpse, Next-Gen Decapitations' neck cap - put the body
				// back at the marker: it hung in the air ~1.5 s at one height, was thrown ~2 m and lost TNG's slot (owner
				// 23.11, journal: equips at 0.17/3.07/4.48 s; an untied corpse never did it). Unbind it at the moment of death.
				const bool unbind = tied && g_settings.unbindTied;
				if (!hold.empty() && (!g_settings.observe || unbind)) {
					Release(actor);
				}
				const auto  furniture = actor->GetOccupiedFurniture().get();
				const char* killer = a_event->actorKiller ? a_event->actorKiller->GetName() : "";
				logger::info("ragdoll: {} {:08X} dies {}{}{}{}{} - {} for {:.1f} s", actor->GetName(), actor->GetFormID(),
					hold.empty() ? std::string("free") : "while held (" + hold + ")",
					furniture ? std::format(", in furniture {} {:08X}", furniture->GetName(), furniture->GetFormID()) : std::string{},
					killer && *killer ? std::format(", killed by {}", killer) : std::string{},
					tied && g_settings.resetTiedIdle ? ", tie idle reset" : "", unbind ? ", unbound from the tie marker" : "",
					g_settings.observe ? "watching the ragdoll" : "hold released, ragdoll calmed", g_settings.seconds);
				const auto now = Clock::now();
				Calm       c;
				c.actor = actor->GetHandle();
				c.until = now + std::chrono::milliseconds(static_cast<int>(g_settings.seconds * 1000.0f));
				c.hold = hold.empty() ? std::string("free") : hold;
				c.start = now;
				c.startZ = actor->GetPositionZ();
				c.startX = actor->GetPositionX();
				c.startY = actor->GetPositionY();
				{
					std::scoped_lock lock(g_journalLock);
					g_journal[actor->GetFormID()] = Journal{ now, {}, 0 };
				}
				actor->AddAnimationGraphEventSink(&g_graphSink);
				g_calm.push_back(std::move(c));
				if (!g_running) {
					g_running = true;
					RunEvery(std::chrono::milliseconds(8), Pump, true);  // only Pump clears g_running (Pump.h, R8)
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		} g_sink;
	}

	void Configure(const Settings& a_settings) { g_settings = a_settings; }

	void Install()
	{
		if (auto* holder = RE::ScriptEventSourceHolder::GetSingleton()) {
			holder->AddEventSink<RE::TESDeathEvent>(&g_sink);
			holder->AddEventSink<RE::TESEquipEvent>(&g_equipSink);
		}
		logger::info("ragdoll: tied actors leave the tie idle at death {}; held corpses on BipedNoCC moved to DeadBip {}", g_settings.resetTiedIdle,
			g_settings.corpseLayer);
		logger::info("ragdoll: {} {} (held actors{}, {:.1f} s, speed under {:.1f} m/s, spin under {:.1f} rad/s)",
			g_settings.observe ? "observe only, nothing changed -" : "calm death", g_settings.enabled ? "on" : "off", g_settings.allDeaths ? " and everyone" : "", g_settings.seconds, g_settings.maxSpeed, g_settings.maxSpin);
	}
	void NoteWatched(const std::string& a_what)
	{
		std::vector<RE::FormID> ids;
		{
			std::scoped_lock lock(g_journalLock);
			for (auto& [id, journal] : g_journal) {
				ids.push_back(id);
			}
		}
		for (const auto id : ids) {
			Note(id, a_what);
		}
	}
}
