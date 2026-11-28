# Port notes: the sex layer (SexLab, OStim, arousal, orgasm, virginity, bathing)

Copy: `work\DiaryOfMineNG_wt_sex`. Contract: `docs-sex-contract.md`. Nothing was run in game.
Build: `tools\build.ps1` OK, no warnings in project files (full rebuild checked), DLL MD5 see the final report.
`check_handlers.py`: 1636 handlers, 0 misses; no native handled twice (scan of every Shim::On / Shim::Quiet / wrapper).
`gen_mind_shims.py` reproduces `MindShims.cpp` (1046 handlers; skipped: the 12 memory_abuse_* getters (Diary.cpp) and
handleOnSexStart (Sex.cpp)). DOM_Sexlab 84/84, DOM_Ostim 37/37, DOM_Bathing 23/23, DOM_Mind sex block 46/46 handled.

## Files
New (only in this copy): `src\Sex.h`, `src\Sex.cpp`, `src\SexOStim.cpp`, `src\SexInternal.h`, `src\Bathing.h`,
`src\Bathing.cpp`, `src\MindSex.inl`, `src\MindSex.cpp`, `docs-sex-contract.md`, `PORT-NOTES-sex.md`.

Edited shared files (3-way merge by hand - each edit is small):
| File | Edit |
|---|---|
| `src\main.cpp` | includes Bathing.h / Sex.h; `Sex::Define`, `Bathing::Define` after Interactions::Define; `Sex::Install`, `Bathing::Install` after Interactions::Install; `Sex::OnGame`, `Bathing::OnGame` after Interactions::OnGame; `Sex::Tick` after Bridges::Tick |
| `src\Clothes.h` / `Clothes.cpp` | two public functions after EquipNow / before ToggleWeapons: `SetOrders`, `StripNoRefusal` (wrappers of the existing SetNakedFlag/SetArmorFlag/SetWeaponsFlag + EquipInventoryNow and StripNoChoice) |
| `src\MindState.h` | `#include "MindSex.inl"` in struct Mind; two comments (arousal fields, IncreaseArousal) |
| `src\Mind.h` | Save comment: 'MIND' v4 |
| `src\Mind.cpp` | 'MIND' v4 (FieldsV4: arousal_factor_, is_aroused_for_, is_enraptured_for_, block_orgasm, block_orgasm_player; v1-v3 load with defaults); `sexlab_IsAnimating` = Sex::IsAnimating or DOMAnimatingFaction 2; `aa_is_bathing` = Bathing::IsBathing; includes |
| `src\MindCore.cpp` | the IncreaseArousal / HandleArousalOnUpdate stubs removed; AfterAssign reads Sex::HandleArousalAfterAssign (M 640); BeforeClear calls HandleArousalBeforeClear (M 1255); IsArousedAfterShame in StartUndressing (M 20041) and StartUndressingForced (M 19973); include |
| `src\MindInteract.cpp` | comfort with rape / sex starts the scene (M 20325 / 20357); StartPunishing refuses sex/rape while sex_active (M 21017); StartPunishingByIndex names the act (M 21068); EndPunishing rape amount by the act's MOD (M 21177); TrainAfterPunished counts number_of_rape with the player (M 21397); include, header comment |
| `src\MindLife.cpp` | DiscoverHiddenKink: IsOrgasmingAfterArousal (M 18414) |
| `src\Interactions.cpp` | Interact_Punish "rape" -> Sex::AnimSexlab (A 17097); include |
| `src\MindShims.cpp` | regenerated |
| `tools\gen_mind_shims.py` | reads MindSex.inl; the header comment of the generated file |

## What is ported
- **Scenes DoM starts** (dialogue, hotkey functions, comfort / punishment by rape, the join dialogue for threesomes and
  foursomes): DOM_Sexlab.StartSexlabWithArrays as `StartScene`: actors made ready (DOMAnimatingFaction 2, combat stopped),
  victim, aggression, femdom / all-girls, suppressed and added tags, the scene flags of every captive's mind (dominant,
  threesome, animal / undead / creature / animunculi, interracial by DoM's race codes), the "rape" punishment start, the
  NPC act factions. Then: SexLab P+ `StartScene` (redress of the victim disallowed), or classic `GetAnimationsByTags` +
  `StartSex`, or OStim, or - without any framework, with actors not loaded or when SexLab refuses - DoM's timed scene
  (3 x 10 s: start, orgasm check, end).
- **Framework choice**: OStim when the three "Use SexLab before OStim" settings say so, or when SexLab is missing;
  SexLab when OStim is missing even for the OStim dialogue lines. Each works without the other.
- **Any SexLab thread with a captive** (also other mods' and the player's own): one native mod event sink. AnimationStart:
  actors from the thread quest's aliases, tags (`GetTags`), the captive's victim role (`IsVictim`) -> the mind's
  handleOnSexStart (when DoM did not start it: partners, the naked order before sex) and handleSexStart (arousal,
  virginity pending, training, counters, praise reasons). OrgasmStart: the first orgasm of each captive. AnimationEnd:
  orgasm (if none yet), handleSexEnd (kinks, punishment end, diary NotifyEndSex, moods OnEndSex, sad / ashamed,
  tears after anal, redress, OnSexEnd -> partners ended, join rank, resume of the held pose), TrainNPC for NPCs; the
  post-rape idles of DoM's aggressive scenes (PostRape: in, delay "PostRapeDelay", out, tied pose or IdleWipeBrow).
- **OStim** (houseCARL v2.1 design): scene start with a chosen scene, participant cache, live sweep by position,
  act detection from OMetadata per position (vaginal, anal, tribbing, oral, oral-penetration) -> RegisterOStimAct /
  NPC factions, onboarding of late joiners and external scenes ("TrackExternalOStimScenes"), orgasm per actor -> acts
  first, then handleSexOrgasm (virginity promotion, OStim training per climax), thread end -> FinishOStimThread,
  handleSexEnd, TrainNPC; participants from the cache, else the end event's JSON.
- **Arousal and orgasm** in the mind: the property setters (SexLab Aroused faction, SOS erection events), decay and
  spontaneous arousal on the mind's update, every IncreaseArousal call already in the core now works, aroused after
  sex / shame / spontaneously, the orgasm roll with orgasm control, promises, warnings, whipping; traits change after
  an orgasm; aroused pose; SexLab's moan near the player; SetAllowOrgasm, orgasm control orders (K 6485 / 6500,
  A 18063 / 18090); lust potion (IncreaseArousalMagic); DOM_API Block/Try orgasm.
- **Virginity**: pending 1 at the act, promoted to 2 (player) / 3 (other) at the orgasm, diary NotifyLostVirginity;
  Recover / Restore; NPC virgin factions by TrainNPC.
- **Bathing**: a captive or NPC washes in a waterfall / inn shower / water (DoM's lists, Keep It Clean's keyword, the
  engine's water test), the mind's StartBathing (obedience, kinks, shame, slaver skill), undress / redress through
  Clothes, soap (BiS, Keep It Clean, Dirt and Blood, DoM soap), dirt removal (DOMDirtiness), wetness (WetFunction),
  drip (Wet and Cold), the BiS bath spell path, CheckBathingEnd / CheckBathingDry.
- **Co-save**: 'MIND' v4 adds the arousal state. Old records (v1-v3) still load; scenes are never saved (a load drops
  running scenes and baths).

## DoM bugs fixed (each marked "DoM bug, fixed" in the code)
1. S 80: `Beds` read from SexLab.esm 049068 (the forbidden-actors faction) as a FormList - always None (not used here).
2. S 1479 / 1755: `actorsSex[i]` read after the loop (one past the actors) - femdom without the player never set; the
   first actor decides.
3. S 1127: QuickStart without DoM actors started the scene twice (SexLab, then StartSexlabWithArrays).
4. S 1553-1677: StartNotSexlab after the scene builder ran the flags, the "rape" punishment start and the NPC flags a
   second time.
5. S 1680: the P+ path never sent the undress order for a captive victim.
6. S 1709: P+ redress disallowed for the first actor instead of the victim.
7. S 1967: PostRape used the controller's VictimRef without a check.
8. S 1500: with SexLab missing DoM ran its no-animation scene although OStim was installed.
9. O 174: DOM_UseOstim followed the SexLab preference without OStim installed, and stayed 0 with OStim alone.
10. O 316: GetRandomSceneWithSceneTag got a comma list of action types ("vaginalsex,...") as one scene tag - never matched;
    now any-action CSV, then any-scene-tag CSV, then OStim's own start.
11. O 306: OnSexStart(None) cleared the partner Anim_OStimWithActor had just set.
12. O CatchUpLateJoiners: onboarded captives never got handleSexStart (an external OStim scene was not counted).
13. M 9691: `RandomFloat() < PRISM_Sensuality*0.5` always true; now sensuality / 200.
14. M 10239: consensual sex used the predator modifier (copy of the rape branch); now the deceiver's.
15. M 10894: `(virgin_results % 4)/2 == 2` never true - lost oral virginity never reached the diary.
16. M 11543: `RandomFloat() < PRISM_Submissivity` always true; now in percent.
17. M 11596: `abuse_type == "sex"` can never be true (types are physical / sexual / ...); now any sexual type.
18. M 16530: `__was_should_*` never cleared - a later scene that did not undress restored stale orders; only orders saved
    for this scene / bath are restored.
19. A 7986: OnSexStartOnNPC made the partner its own partner.
20. A 23471: IsSceneReallyInMouth answered scenes without the player by the player's sex.
21. DOM_Animator 1627: GetArmbinderArousedPose read the yoke list.
22. B 290: Keep It Clean's soap bonus tested BiS' list.
23. I 2454 / 2457 / 2513: is_bathing left set (dry / swimming / BiS path) - every later bath refused; BiS path never redressed.

## Deviations (marked "Deviation:")
- GetGender = the base sex (SexLab's treat-as / creature genders need a call that answers later).
- SexLab stats are neither read nor written (GetStat 0, ClearStats / ResetSexuality / CopyStat not passed through) -
  consistent with the core's ResetSexLabStats / IntegrateSexLabStats.
- StartSexlabWithAnims / StartSex: given animations are not passed through; tags choose. DoM's random extra-tag loop
  ("DefaultSexlabExtraTags", not in the settings) is not done; the fallback chain of GetAnimationsByTagsNoExtra is.
- Classic SexLab path: no start / end animation events or DisableRedress on the model (StartSex API); the post-rape idles
  run from the end event.
- GetFriendshipType (taboo / in-law / relative) not read (DoM's family factions are not ported).
- No SetDontMove around the post-rape idles (Captivity owns a held captive's movement).
- NPCs that are not captives: no answer by facets (AnswerWhatToSex / WillObeyForSex / WillObeyForBathing) - they go along;
  no DOMDoNPCUnDress before gentle sex (the framework strips).
- OStim: handleSexOrgasm from `ostim_actor_orgasm` for every thread (DoM: player thread only, via `ostim_orgasm`).
- DOM_API.InjectArousal raises arousal (DoM: empty TODO).
- RestoreVirginity sets every status to virgin (the generator is not re-run).
- Bathing: idle timers of the JSON are not read (3 s x "AnimSpeedSec" apart); the slave waits in place during the bath
  (DOMActionWaiting 7, the old rank restored); wetness read back is the value this module set.
- DOM_Keys.DOMDoSexWith (I Interact_Sex) is done as the captive's StartSexWith.

## Not ported (logged where called)
Masturbation (DoMasturbate, Masturbate idles, StartSex with one captive), kissing and grabbing (Interact_Kiss / Grab,
CheckKiss*/CheckGrab*), Interact_ShowerHose / BathActor / BathClient sequences (the mind parts StartBathActor /
StartBathClient are ported; the water-spell hit still only logs in Interactions.cpp), sex trainers and trainee
behaviours, the sex menus / wheels (ShowDOMSexMenu ...), DOM_Core.DoActorToJoinSexlab (an NPC joining), SLSO separate
orgasm events (the toggle is read; no per-captive registration), SexLab voices kept per captive (SexlabPlayMoan,
Get/SetSexlabVoice), lip sync, the blush / drool / mascara overlays, ForceOrgasm (DOM_API), DOMDoEntertain other than
"shower", HDT heels, OCum, Paradise Halls / ZaZ slaver checks in GetSceneVictim, DOM_Ostim's Papyrus out-buffers
(CollectThreadParticipants / ParseJSONActors return counts only).

## Log lines that prove it in game (`ChainsOfDominion.log`)
- start: `sex: SexLab found (framework quest true, animating faction true), OStim ...`, `sex: SexLab version N (P+ true)`,
  `bathing: Bathing in Skyrim ..., water lists true / true`.
- DoM scene: `sex: DoM scene for 2 actor(s) to SexLab P+ (...)`, then `sex: SexLab thread N started with 2 actor(s),
  1 captive(s), started by DoM, with the player`, `mind: <name> <id> sex started (victim ...)`,
  `mind: <name> <id> orgasm check: chance ... -> orgasm ...`, `mind: <name> <id> sex ended (...)`,
  `sex: SexLab thread N ended (1 captive(s))`, after aggressive scenes `sex: <name> <id> post-rape idles done`.
- other mods' scenes: the same thread lines without "started by DoM".
- OStim: `ostim: DoM scene for 2 actor(s) (...)`, `ostim: DoM scene '<id>' started as thread N`,
  `ostim: thread N started with K participant(s)`, `ostim: thread N ended (K participant(s))`.
- no framework: `sex: timed scene without an animation framework for 2 actor(s) (...)`.
- NPC: `sex: <name> <id> (not a captive) learned from the scene`.
- bath: `mind: <name> <id> ordered to bath -> obeys`, `bathing: <name> <id> washes (...)`, `bathing: ... finished (dirt N)`.
- bus: `scene guard: bit 1 held (sex scene with a captive)` / `released`.

## Risks
1. **The thread events**: assumes SexLab's `Form.SendModEvent(HookEvent, tid)` reaches a native ModCallbackEvent sink
   with the thread quest as sender (verified in P+ 2.19 source sslThreadModel 2064; not in game). If not, no captive
   reacts to SexLab scenes - the thread lines are missing from the log.
2. P+ StartScene arguments and the classic StartSex call (hand-packed arguments with the animation array) are untested.
3. OStim: the act detection is ~6-12 async OMetadata calls per position per scene change; OStim's mod event argument
   layout (`ostim_thread_start` strArg not used) is taken from DoM's houseCARL notes, not verified here.
4. The undress before sex now goes through Clothes::SetOrders (bag moves): a scene with a slave that had armor / weapons
   orders moves items between the bundle and the inventory twice; RedressAfterSex runs while the framework redresses.
5. Scene-busy bit 1 is shared with the capture attempt and self-releases after 180 s; a long scene loses it early.
6. Bathing sets DOMActionWaiting 7 on a captive for the bath and restores the old rank after; a behaviour change during
   the bath is overwritten by the restore.
7. Mind fields `act_*` (DOM_Actor scene state) are not saved: a save made mid-scene loads with the captive not in a scene.
