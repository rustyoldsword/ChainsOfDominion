#include "Align.h"

#include <nlohmann/json.hpp>

namespace CoD::Align
{
	namespace
	{
		// --- the touching points (tools/anchor_table.py builds the same points from the clips) ------------------------
		enum class Point : std::uint8_t
		{
			kLPalm, kRPalm, kLForearm, kRForearm, kMouth, kHeadTop, kNeck, kChest, kBelly, kPelvis, kLButt, kRButt, kLThigh, kRThigh, kTotal
		};
		constexpr std::array<std::string_view, static_cast<std::size_t>(Point::kTotal)> kPointNames{ "LPalm", "RPalm", "LForearm", "RForearm",
			"Mouth", "HeadTop", "Neck", "Chest", "Belly", "Pelvis", "LButt", "RButt", "LThigh", "RThigh" };

		std::optional<Point> PointOf(std::string_view a_name)
		{
			for (std::size_t i = 0; i < kPointNames.size(); ++i) {
				if (kPointNames[i] == a_name) {
					return static_cast<Point>(i);
				}
			}
			return std::nullopt;
		}

		enum Bone : std::uint8_t
		{
			kRoot, kLHand, kRHand, kLFinger, kRFinger, kLForearm, kRForearm, kHmag, kNeck, kHead, kSpine2, kSpine1, kPelvis, kLThigh, kRThigh,
			kAnus, kLCalf, kRCalf, kLFoot, kRFoot, kLUpper, kRUpper, kBones
		};
		constexpr std::array<const char*, kBones> kBoneNames{ "NPC Root [Root]", "NPC L Hand [LHnd]", "NPC R Hand [RHnd]", "NPC L Finger20 [LF20]",
			"NPC R Finger20 [RF20]", "NPC L Forearm [LLar]", "NPC R Forearm [RLar]", "NPC Head MagicNode [Hmag]", "NPC Neck [Neck]", "NPC Head [Head]",
			"NPC Spine2 [Spn2]", "NPC Spine1 [Spn1]", "NPC Pelvis [Pelv]", "NPC L Thigh [LThg]", "NPC R Thigh [RThg]", "NPC Anus Deep1",
			"NPC L Calf [LClf]", "NPC R Calf [RClf]", "NPC L Foot [Lft ]", "NPC R Foot [Rft ]", "NPC L UpperArm [LUar]", "NPC R UpperArm [RUar]" };

		struct Contact
		{
			Point partner{}, slave{};
			float reach{ 10.0f };
		};
		std::unordered_map<std::string, std::vector<Contact>> g_table;  // "slave event|partner event", lower case

		std::string Lower(std::string_view a_text)
		{
			std::string out(a_text);
			std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return out;
		}

		// --- per actor -------------------------------------------------------------------------------------------------
		struct Side
		{
			RE::FormID                    id{ 0 };
			RE::NiPointer<RE::NiAVObject> root;   // third-person 3D, kept while we use bones of it
			RE::NiPointer<RE::NiAVObject> npc;    // the "NPC" node we move (NiOverride lifts heels through it too)
			std::array<RE::NiAVObject*, kBones> bones{};
			RE::NiPoint3 applied{};   // the local offset we added to npc->local.translate
			RE::NiPoint3 written{};   // what we wrote there
			bool         wrote{ false };
			RE::NiPoint3 target{};    // the world offset wanted
			RE::NiPoint3 current{};   // the world offset in use (follows target smoothly)
			RE::NiPoint3 heel{};      // world lift of the heels (the node's own offset)
			float        height{ 1.0f };
			bool         standing{ false };
			bool         ready{ false };  // measured this scene
			// stage C: what is left after the body move is reached with an arm or the neck
			std::array<RE::NiPoint3, kBones> pos{};  // bone positions before this frame's arm / neck IK: what is measured
			std::array<RE::NiPoint3, 2>      armGoal{}, armDelta{};  // move of the hand (or forearm) wanted / in use, L and R
			std::array<bool, 2>              forearm{};               // the forearm touches (an arm round the neck): swing it
			RE::NiPoint3                     neckGoal{}, neckDelta{};  // move of the mouth wanted / in use
		};

		struct Pair
		{
			Side                         slave, partner;
			std::string                  key, slaveEvent, partnerEvent;
			const std::vector<Contact>*  contacts{ nullptr };
			std::chrono::steady_clock::time_point begun{};
			bool                         logged{ false };
			// diagnostics (05.12: two captures from behind wrote no align line at all): hook calls per side since Begin,
			// and the nearest contact when none was within reach
			std::uint32_t                slaveFrames{ 0 }, partnerFrames{ 0 };
			float                        nearest{ 1e9f };
			int                          nearestIdx{ -1 };
			bool                         diagLogged{ false };
			int                          active{ -1 };     // index of the contact in use
			float                        before{ 0.0f };   // its distance from where it belongs without us
			float                        after{ 0.0f };    // and with us
			float                        worst{ 0.0f };    // the largest 'final' of the run once settled
			float                        final{ 0.0f };    // left after the arm / neck IK too
			RE::NiPoint3                 gap{};            // the clip's gap of the contact in use (reference size)
		};

		std::mutex          g_lock;
		std::vector<Pair>   g_pairs;
		std::atomic_int     g_count{ 0 };
		bool                g_ready{ false };

		constexpr float kSmoothSeconds = 0.2f;
		constexpr float kMaxDrop = 16.0f;    // x height: how far a standing actor may sink by bending the knees
		constexpr float kMaxSide = 20.0f;    // sideways move of the partner
		constexpr float kHeelMax = 40.0f;    // a larger node offset is not a heel lift
		constexpr float kArmReach = 15.0f;   // x height: how far the IK may move a hand / forearm
		constexpr float kNeckReach = 8.0f;   // x height: how far the neck and head may move the mouth
		constexpr float kNeckAngle = 0.35f;  // radians each for the neck and the head (20 degrees)
		constexpr float kIKSmoothSeconds = 0.12f;

		bool Finite(const RE::NiPoint3& a_v) { return std::isfinite(a_v.x) && std::isfinite(a_v.y) && std::isfinite(a_v.z); }

		RE::NiPoint3 Mid(const RE::NiPoint3& a, const RE::NiPoint3& b) { return (a + b) * 0.5f; }

		RE::NiPoint3 Along(const RE::NiPoint3& a_from, const RE::NiPoint3& a_to, float a_length)
		{
			auto d = a_to - a_from;
			const float n = d.Length();
			return n > 0.001f ? a_to + d * (a_length / n) : a_to;
		}

		// world rotation turning unit vector a onto unit vector b
		RE::NiMatrix3 Between(RE::NiPoint3 a, RE::NiPoint3 b)
		{
			RE::NiMatrix3 m{};  // identity
			a.Unitize();
			b.Unitize();
			auto  axis = a.Cross(b);
			const float s = axis.Length();
			const float c = std::clamp(a.Dot(b), -1.0f, 1.0f);
			if (s < 1e-5f) {
				return m;  // parallel (opposite never happens for the small turns here)
			}
			axis = axis / s;
			const float t = 1.0f - c;
			const float x = axis.x, y = axis.y, z = axis.z;
			m.entry[0][0] = t * x * x + c;
			m.entry[0][1] = t * x * y - s * z;
			m.entry[0][2] = t * x * z + s * y;
			m.entry[1][0] = t * x * y + s * z;
			m.entry[1][1] = t * y * y + c;
			m.entry[1][2] = t * y * z - s * x;
			m.entry[2][0] = t * x * z - s * y;
			m.entry[2][1] = t * y * z + s * x;
			m.entry[2][2] = t * z * z + c;
			return m;
		}

		void Refresh(RE::NiAVObject* a_node)
		{
			RE::NiUpdateData ud{};
			a_node->Update(ud);
		}

		// turns a node in world space around its own position
		void TurnWorld(RE::NiAVObject* a_node, const RE::NiMatrix3& a_turn)
		{
			if (!a_node || !a_node->parent) {
				return;
			}
			const auto world = a_turn * a_node->world.rotate;
			a_node->local.rotate = a_node->parent->world.rotate.Transpose() * world;
			Refresh(a_node);
		}

		// Two-bone IK (thigh - calf - foot, upper arm - forearm - hand): the end goes to a_goal, the middle joint bending in
		// the plane it already bends in, the end keeping its animated world orientation.
		void TwoBone(RE::NiAVObject* a_thigh, RE::NiAVObject* a_calf, RE::NiAVObject* a_foot, const RE::NiPoint3& a_goal)
		{
			if (!a_thigh || !a_calf || !a_foot || !a_foot->parent || !Finite(a_goal)) {
				return;
			}
			const auto T = a_thigh->world.translate;
			const auto K = a_calf->world.translate;
			const auto F = a_foot->world.translate;
			const auto footTurn = a_foot->world.rotate;
			const auto goal = a_goal;
			const float a = (K - T).Length(), b = (F - K).Length();
			auto        toGoal = goal - T;
			float       L = toGoal.Length();
			if (a < 1.0f || b < 1.0f || L < 1.0f) {
				return;
			}
			L = std::clamp(L, std::fabs(a - b) + 0.05f, a + b - 0.05f);
			const auto dir = toGoal / toGoal.Length();
			auto       pole = (K - T) - dir * (K - T).Dot(dir);
			if (pole.Length() < 0.01f) {
				return;  // a straight leg gives no bending plane; the drop is too small to matter then
			}
			pole.Unitize();
			const float x = (a * a - b * b + L * L) / (2.0f * L);
			const float y = std::sqrt(std::max(0.0f, a * a - x * x));
			const auto  knee = T + dir * x + pole * y;
			if (!Finite(knee)) {
				return;
			}
			TurnWorld(a_thigh, Between(K - T, knee - T));
			const auto K2 = a_calf->world.translate;
			TurnWorld(a_calf, Between(a_foot->world.translate - K2, T + dir * L - K2));
			a_foot->local.rotate = a_foot->parent->world.rotate.Transpose() * footTurn;
			Refresh(a_foot);
		}

		// the whole body was lowered by a_drop (world, > 0): the foot goes back up to where the animation had it
		void Leg(RE::NiAVObject* a_thigh, RE::NiAVObject* a_calf, RE::NiAVObject* a_foot, float a_drop)
		{
			if (a_foot) {
				TwoBone(a_thigh, a_calf, a_foot, a_foot->world.translate + RE::NiPoint3{ 0.0f, 0.0f, a_drop });
			}
		}

		// turns a_node around its own position so the world point a_from moves toward a_to: a_fraction of the angle,
		// at most a_max radians
		void Swing(RE::NiAVObject* a_node, const RE::NiPoint3& a_from, const RE::NiPoint3& a_to, float a_fraction, float a_max)
		{
			if (!a_node || !a_node->parent) {
				return;
			}
			const auto p = a_node->world.translate;
			auto       a = a_from - p;
			auto       b = a_to - p;
			if (a.Length() < 0.5f || b.Length() < 0.5f) {
				return;
			}
			a.Unitize();
			b.Unitize();
			const float angle = std::acos(std::clamp(a.Dot(b), -1.0f, 1.0f));
			if (angle < 1e-4f) {
				return;
			}
			const float use = std::min(angle * a_fraction, a_max);
			// slerp the direction: the turn of 'use' radians toward b
			const auto  ortho = b - a * a.Dot(b);
			const float n = ortho.Length();
			if (n < 1e-5f) {
				return;
			}
			const auto dir = a * std::cos(use) + ortho * (std::sin(use) / n);
			TurnWorld(a_node, Between(a, dir));
		}

		// a_live: the bones as they are now; else as they were before this frame's arm / neck IK (Side::pos)
		RE::NiPoint3 PointAt(const Side& a_side, Point a_point, bool& a_ok, bool a_live = false)
		{
			const auto& b = a_side.bones;
			auto        at = [&](Bone i) -> RE::NiPoint3 {
                if (!b[i]) {
                    a_ok = false;
                    return {};
                }
                return a_live ? b[i]->world.translate : a_side.pos[i];
			};
			switch (a_point) {
			case Point::kLPalm:    return Mid(at(kLHand), at(kLFinger));
			case Point::kRPalm:    return Mid(at(kRHand), at(kRFinger));
			case Point::kLForearm: return Mid(at(kLForearm), at(kLHand));
			case Point::kRForearm: return Mid(at(kRForearm), at(kRHand));
			case Point::kMouth:    return at(kHmag);
			case Point::kHeadTop:  return Along(at(kNeck), at(kHead), 13.0f * a_side.height);
			case Point::kNeck:     return Mid(at(kNeck), at(kHead));
			case Point::kChest:    return at(kSpine2);
			case Point::kBelly:    return at(kSpine1);
			case Point::kPelvis:   return at(kPelvis);
			case Point::kLButt:    return Mid(at(kLThigh), b[kAnus] ? at(kAnus) : at(kPelvis));
			case Point::kRButt:    return Mid(at(kRThigh), b[kAnus] ? at(kAnus) : at(kPelvis));
			case Point::kLThigh:   return at(kLThigh);
			case Point::kRThigh:   return at(kRThigh);
			default:               a_ok = false; return {};
			}
		}

		// the point where it would be on the reference-size actor without heels and without our offset
		RE::NiPoint3 Reference(const Side& a_side, const RE::NiPoint3& a_p)
		{
			const auto root = a_side.root->world.translate;
			return root + (a_p - root - a_side.heel - a_side.current) / a_side.height;
		}

		void Release(Side& a_side)
		{
			if (a_side.npc && a_side.wrote) {
				auto& t = a_side.npc->local.translate;
				if ((t - a_side.written).Length() < 0.01f) {
					t = a_side.written - a_side.applied;
				}
			}
			a_side.wrote = false;
			a_side.applied = {};
		}

		// --- each actor, right after its pose was written ----------------------------------------------------------------
		void Pose(Side& a_side, RE::Actor* a_actor, float a_delta)
		{
			auto* root = a_actor->Get3D(false);
			auto* npc = root ? root->GetObjectByName("NPC") : nullptr;
			if (!npc || !npc->parent) {
				a_side.ready = false;
				return;
			}
			if (npc != a_side.npc.get() || root != a_side.root.get()) {  // (re)loaded 3D: start over on the new skeleton
				a_side.root.reset(root);
				a_side.npc.reset(npc);
				a_side.wrote = false;
				a_side.applied = {};
				a_side.current = {};
				for (std::size_t i = 0; i < kBones; ++i) {
					a_side.bones[i] = root->GetObjectByName(kBoneNames[i]);
				}
			}
			// the node's own offset: NiOverride's heel lift (ours taken out; if someone rewrote it, ours is gone already)
			auto&      t = npc->local.translate;
			const bool ours = a_side.wrote && (t - a_side.written).Length() < 0.01f;
			const auto base = ours ? a_side.written - a_side.applied : t;
			auto*      parent = npc->parent;
			const auto heelLocal = base.Length() > kHeelMax ? RE::NiPoint3{} : base;
			a_side.heel = (parent->world.rotate * heelLocal) * parent->world.scale;
			a_side.height = a_side.bones[kRoot] ? a_side.bones[kRoot]->world.scale : npc->world.scale;
			if (!std::isfinite(a_side.height) || a_side.height < 0.05f) {
				a_side.height = 1.0f;
			}
			// follow the wanted offset smoothly
			const float k = 1.0f - std::exp(-std::max(a_delta, 0.0f) / kSmoothSeconds);
			a_side.current = a_side.current + (a_side.target - a_side.current) * k;
			if (!Finite(a_side.current)) {
				a_side.current = a_side.target = {};
			}
			const auto local = (parent->world.rotate.Transpose() * a_side.current) / std::max(parent->world.scale, 0.01f);
			t = base + local;
			a_side.written = t;
			a_side.applied = local;
			a_side.wrote = true;
			Refresh(npc);
			// standing: hips and knees well above the floor (the heel lift and our offset taken out)
			const float floor = root->world.translate.z + a_side.heel.z + a_side.current.z;
			const auto& b = a_side.bones;
			a_side.standing = b[kPelvis] && b[kLCalf] && b[kRCalf] && b[kPelvis]->world.translate.z - floor > 55.0f * a_side.height &&
			                  std::min(b[kLCalf]->world.translate.z, b[kRCalf]->world.translate.z) - floor > 25.0f * a_side.height;
			// lowered: the knees bend so the feet stay on the floor
			if (a_side.current.z < -0.25f && a_side.standing) {
				Leg(b[kLThigh], b[kLCalf], b[kLFoot], -a_side.current.z);
				Leg(b[kRThigh], b[kRCalf], b[kRFoot], -a_side.current.z);
			}
			for (std::size_t i = 0; i < kBones; ++i) {
				a_side.pos[i] = b[i] ? b[i]->world.translate : RE::NiPoint3{};
			}
			a_side.ready = true;
		}

		RE::NiPoint3 Capped(const RE::NiPoint3& a_v, float a_max)
		{
			const float len = a_v.Length();
			return len > a_max && len > 0.0f ? a_v * (a_max / len) : a_v;
		}

		// stage C, each actor in its own update after Pose: the hand / forearm and the mouth are carried the rest of the way
		void Reach(Side& a_side, float a_delta)
		{
			if (!a_side.ready) {
				return;
			}
			const float k = 1.0f - std::exp(-std::max(a_delta, 0.0f) / kIKSmoothSeconds);
			const auto& b = a_side.bones;
			for (std::size_t arm = 0; arm < 2; ++arm) {
				auto& d = a_side.armDelta[arm];
				d = d + (a_side.armGoal[arm] - d) * k;
				if (!Finite(d)) {
					d = a_side.armGoal[arm] = {};
				}
				if (d.Length() < 0.2f) {
					continue;
				}
				auto* upper = b[arm == 0 ? kLUpper : kRUpper];
				auto* lower = b[arm == 0 ? kLForearm : kRForearm];
				auto* hand = b[arm == 0 ? kLHand : kRHand];
				if (!upper || !lower || !hand) {
					continue;
				}
				if (a_side.forearm[arm]) {
					// an arm round her neck: the whole arm swings at the shoulder so the forearm comes to her
					const auto mid = Mid(lower->world.translate, hand->world.translate);
					Swing(upper, mid, mid + d, 1.0f, 0.6f);
				} else {
					TwoBone(upper, lower, hand, hand->world.translate + d);
				}
			}
			auto& n = a_side.neckDelta;
			n = n + (a_side.neckGoal - n) * k;
			if (!Finite(n)) {
				n = a_side.neckGoal = {};
			}
			if (n.Length() >= 0.2f && b[kNeck] && b[kHead] && b[kHmag]) {
				const auto goal = b[kHmag]->world.translate + n;
				Swing(b[kNeck], b[kHmag]->world.translate, goal, 0.5f, kNeckAngle);  // the neck takes half the turn
				Swing(b[kHead], b[kHmag]->world.translate, goal, 1.0f, kNeckAngle);  // the head the rest
			}
		}

		// in the partner's update: how far the touching points are from where the clip puts them, and who moves
		void Measure(Pair& a_pair)
		{
			auto& S = a_pair.slave;
			auto& P = a_pair.partner;
			const auto age = std::chrono::steady_clock::now() - a_pair.begun;
			const bool late = age > std::chrono::milliseconds(1200) && !a_pair.logged && !a_pair.diagLogged;
			if (!a_pair.contacts || !S.ready || !P.ready || !S.root || !P.root) {
				if (late) {
					a_pair.diagLogged = true;
					logger::info("align: {} {} - not measured: contacts {}, slave ready {} ({} update(s)), partner ready {} ({} update(s))", a_pair.key,
						a_pair.partnerEvent, a_pair.contacts != nullptr, S.ready, a_pair.slaveFrames, P.ready, a_pair.partnerFrames);
				}
				return;
			}
			int          chosen = -1;
			RE::NiPoint3 error{};
			for (std::size_t i = 0; i < a_pair.contacts->size(); ++i) {
				const auto& c = (*a_pair.contacts)[i];
				bool        ok = true;
				const auto  pe = PointAt(P, c.partner, ok);
				const auto  st = PointAt(S, c.slave, ok);
				if (!ok) {
					continue;
				}
				const auto gap = Reference(P, pe) - Reference(S, st);
				if (gap.Length() / c.reach < a_pair.nearest) {
					a_pair.nearest = gap.Length() / c.reach;
					a_pair.nearestIdx = static_cast<int>(i);
				}
				if (gap.Length() > c.reach * 1.5f) {
					continue;  // not touching at this moment of the clip
				}
				// where his point belongs: her point plus the clip's gap at her size
				error = st + gap * S.height - pe;
				chosen = static_cast<int>(i);
				a_pair.gap = gap;
				break;
			}
			if (chosen < 0 && late) {
				a_pair.diagLogged = true;
				const auto* c = a_pair.nearestIdx >= 0 ? &(*a_pair.contacts)[static_cast<std::size_t>(a_pair.nearestIdx)] : nullptr;
				logger::info("align: {} {} - no touching point within reach so far: nearest {} -> {} at {:.1f} unit(s) (reach {:.0f}); updates slave {} partner {}; "
							 "slave root ({:.0f}, {:.0f}) partner root ({:.0f}, {:.0f}), heights {:.3f} / {:.3f}",
					a_pair.key, a_pair.partnerEvent, c ? kPointNames[static_cast<std::size_t>(c->partner)] : "-", c ? kPointNames[static_cast<std::size_t>(c->slave)] : "-",
					c ? a_pair.nearest * c->reach : 0.0f, c ? c->reach : 0.0f, a_pair.slaveFrames, a_pair.partnerFrames, S.root->world.translate.x,
					S.root->world.translate.y, P.root->world.translate.x, P.root->world.translate.y, S.height, P.height);
			}
			if (chosen < 0 || !Finite(error)) {
				// nothing touches now: the body offsets stay as they are, the arms and necks go back to the animation
				P.armGoal = {};
				S.armGoal = {};
				P.neckGoal = S.neckGoal = {};
				a_pair.active = -1;
				return;
			}
			// the offsets that remove the whole error, from the error left with the current ones
			const auto need = error + P.current - S.current;  // partner minus slave
			RE::NiPoint3 side{ need.x, need.y, 0.0f };
			if (const float len = side.Length(); len > kMaxSide) {
				side = side * (kMaxSide / len);
			}
			P.target = side;
			S.target = {};
			if (need.z < 0.0f) {
				P.target.z = P.standing ? std::max(need.z, -kMaxDrop * P.height) : 0.0f;  // he is the taller one: he bends
			} else {
				S.target.z = S.standing ? -std::min(need.z, kMaxDrop * S.height) : 0.0f;  // she is: she bends
			}
			a_pair.active = chosen;
			a_pair.before = need.Length();
			a_pair.after = error.Length();
			// stage C: what the body move leaves (the error now) is reached with the touching arm or the neck
			const auto& c = (*a_pair.contacts)[static_cast<std::size_t>(chosen)];
			P.armGoal = {};
			S.armGoal = {};
			P.neckGoal = S.neckGoal = {};
			switch (c.partner) {
			case Point::kLPalm:
			case Point::kRPalm:
			case Point::kLForearm:
			case Point::kRForearm:
				{
					const std::size_t arm = (c.partner == Point::kLPalm || c.partner == Point::kLForearm) ? 0 : 1;
					P.forearm[arm] = c.partner == Point::kLForearm || c.partner == Point::kRForearm;
					P.armGoal[arm] = Capped(error, kArmReach * P.height);
					break;
				}
			case Point::kMouth:
				if (c.slave == Point::kMouth) {
					// a kiss: both bend, the taller more
					const float hp = P.height * P.height, hs = S.height * S.height;
					const float share = hp / (hp + hs);
					P.neckGoal = Capped(error * share, kNeckReach * P.height);
					S.neckGoal = Capped(error * -(1.0f - share), kNeckReach * S.height);
				} else {
					P.neckGoal = Capped(error, kNeckReach * P.height);
				}
				break;
			default:
				break;
			}
		}

		// after the partner's IK: how far the touching points are apart now (her bones as her last update left them)
		void Final(Pair& a_pair)
		{
			auto& S = a_pair.slave;
			auto& P = a_pair.partner;
			if (a_pair.active < 0 || !a_pair.contacts || static_cast<std::size_t>(a_pair.active) >= a_pair.contacts->size()) {
				return;
			}
			const auto& c = (*a_pair.contacts)[static_cast<std::size_t>(a_pair.active)];
			bool        ok = true;
			const auto  pe = PointAt(P, c.partner, ok, true);
			const auto  st = PointAt(S, c.slave, ok, true);
			if (!ok) {
				return;
			}
			a_pair.final = (st + a_pair.gap * S.height - pe).Length();
			const auto age = std::chrono::steady_clock::now() - a_pair.begun;
			if (age <= std::chrono::milliseconds(1200)) {
				return;
			}
			a_pair.worst = std::max(a_pair.worst, a_pair.final);
			if (!a_pair.logged) {
				a_pair.logged = true;
				logger::info("align: {} {} - {} -> {}: {:.1f} unit(s) off without us, {:.1f} after the body move, {:.1f} after arm / neck IK; "
							 "partner heel {:.1f} height {:.3f} moved ({:.1f}, {:.1f}, {:.1f}){}; slave heel {:.1f} height {:.3f} lowered {:.1f}{}",
					a_pair.key, a_pair.partnerEvent, kPointNames[static_cast<std::size_t>(c.partner)], kPointNames[static_cast<std::size_t>(c.slave)],
					a_pair.before, a_pair.after, a_pair.final, P.heel.z, P.height, P.current.x, P.current.y, P.current.z, P.standing ? "" : " (not standing)",
					S.heel.z, S.height, -S.current.z, S.standing ? "" : " (not standing)");
			}
		}

		void OnAnimated(RE::Actor* a_actor, float a_delta)
		{
			if (g_count.load(std::memory_order_relaxed) == 0 || !a_actor) {
				return;
			}
			const auto       id = a_actor->GetFormID();
			std::scoped_lock lock(g_lock);
			for (auto& pair : g_pairs) {
				if (pair.slave.id == id) {
					++pair.slaveFrames;
					Pose(pair.slave, a_actor, a_delta);
					Reach(pair.slave, a_delta);
				} else if (pair.partner.id == id) {
					++pair.partnerFrames;
					Pose(pair.partner, a_actor, a_delta);
					Measure(pair);
					Reach(pair.partner, a_delta);
					Final(pair);
				}
			}
		}

		template <class T>
		struct UpdateAnimationHook
		{
			static void thunk(T* a_this, float a_delta)
			{
				func(a_this, a_delta);
				OnAnimated(a_this, a_delta);
			}
			static inline REL::Relocation<decltype(thunk)> func;

			static void Install(REL::VariantID a_vtbl)
			{
				REL::Relocation<std::uintptr_t> vtbl{ a_vtbl };
				func = vtbl.write_vfunc(0x7D, thunk);
			}
		};

		Pair* Find(RE::FormID a_slave, RE::FormID a_partner)
		{
			for (auto& p : g_pairs) {
				if (p.slave.id == a_slave && p.partner.id == a_partner) {
					return &p;
				}
			}
			return nullptr;
		}
	}

	void Install()
	{
		g_table.clear();
		try {
			std::ifstream in(std::filesystem::current_path() / L"Data" / L"SKSE" / L"Plugins" / L"ChainsOfDominion" / L"anchors.json");
			if (!in) {
				logger::warn("align: anchors.json is missing - paired scenes rescale the slave as Diary of Mine does");
				return;
			}
			const auto doc = nlohmann::json::parse(in, nullptr, false, true);
			const auto pairs = doc.is_object() ? doc.find("pairs") : doc.end();
			if (!doc.is_object() || pairs == doc.end() || !pairs->is_object()) {
				logger::warn("align: anchors.json has no pairs - paired scenes rescale the slave as Diary of Mine does");
				return;
			}
			std::size_t contacts = 0;
			for (const auto& [key, list] : pairs->items()) {
				if (!list.is_array()) {
					continue;
				}
				std::vector<Contact> out;
				for (const auto& c : list) {
					if (!c.is_object()) {
						continue;
					}
					const auto pe = PointOf(c.value("partner", std::string{}));
					const auto st = PointOf(c.value("slave", std::string{}));
					if (!pe || !st) {
						continue;
					}
					out.push_back(Contact{ *pe, *st, c.value("reach", 10.0f) });
				}
				contacts += out.size();
				if (!out.empty()) {
					g_table.emplace(Lower(key), std::move(out));
				}
			}
			static bool hooked = false;
			if (!hooked) {
				hooked = true;
				UpdateAnimationHook<RE::Character>::Install(RE::VTABLE_Character[0]);
				UpdateAnimationHook<RE::PlayerCharacter>::Install(RE::VTABLE_PlayerCharacter[0]);
			}
			g_ready = !g_table.empty();
			logger::info("align: {} paired clip(s) with {} touching point(s) read from anchors.json; heels and height are matched natively", g_table.size(), contacts);
		} catch (const std::exception& e) {
			logger::error("align: anchors.json could not be read ({})", e.what());
		}
	}

	bool Ready() { return g_ready; }

	void Begin(RE::Actor* a_slave, RE::Actor* a_partner, std::string_view a_slaveEvent, std::string_view a_partnerEvent, std::string_view a_key)
	{
		if (!g_ready || !a_slave || !a_partner) {
			return;
		}
		const auto       it = g_table.find(Lower(std::string(a_slaveEvent) + "|" + std::string(a_partnerEvent)));
		std::scoped_lock lock(g_lock);
		auto*            pair = Find(a_slave->GetFormID(), a_partner->GetFormID());
		if (!pair) {
			auto& p = g_pairs.emplace_back();
			p.slave.id = a_slave->GetFormID();
			p.partner.id = a_partner->GetFormID();
			pair = &p;
		}
		pair->key = std::string(a_key);
		pair->slaveEvent = std::string(a_slaveEvent);
		pair->partnerEvent = std::string(a_partnerEvent);
		pair->contacts = it != g_table.end() ? &it->second : nullptr;
		pair->begun = std::chrono::steady_clock::now();
		pair->logged = false;
		pair->diagLogged = false;
		pair->slaveFrames = pair->partnerFrames = 0;
		pair->nearest = 1e9f;
		pair->nearestIdx = -1;
		pair->active = -1;
		if (!pair->contacts) {
			logger::info("align: {} {} - the clips do not touch; both stay on the slave's spot as they are", a_key, a_partnerEvent);
		}
		g_count = static_cast<int>(g_pairs.size());
	}

	void Stop(RE::Actor* a_slave, RE::Actor* a_partner)
	{
		if (!a_slave || !a_partner) {
			return;
		}
		std::scoped_lock lock(g_lock);
		const auto       sid = a_slave->GetFormID(), pid = a_partner->GetFormID();
		for (auto it = g_pairs.begin(); it != g_pairs.end(); ++it) {
			if (it->slave.id == sid && it->partner.id == pid) {
				if (!it->logged && !it->diagLogged) {
					logger::info("align: {} {} over before anything was measured - updates slave {} partner {} in the last stage", it->key, it->partnerEvent,
						it->slaveFrames, it->partnerFrames);
				}
				if (it->worst > 0.0f || it->partner.current.Length() > 0.0f || it->slave.current.Length() > 0.0f) {
					logger::info("align: {} over - touching points at most {:.1f} unit(s) off once settled (after the arm / neck IK)", it->key, it->worst);
				}
				Release(it->slave);
				Release(it->partner);
				g_pairs.erase(it);
				break;
			}
		}
		g_count = static_cast<int>(g_pairs.size());
	}

	void Reset()
	{
		std::scoped_lock lock(g_lock);
		g_pairs.clear();
		g_count = 0;
	}
}
