# Sex layer contract (Diary of Mine 8.5.6f -> Chains of Dominion)

Upstream: `PAH Diary Of Mine\Scripts\Source\` 8.5.6f. Letters: S = DOM_Sexlab.psc, O = DOM_Ostim.psc, B = DOM_Bathing.psc,
M = DOM_Mind.psc, A = DOM_Actor.psc, K = DOM_Keys.psc, I = DOM_Interactor.psc, C = DOM_Core.psc, P = DOM_API.psc.

## 1. Who calls what (entry points)

| Caller (content, kept as Papyrus) | DoM function | Port |
|---|---|---|
| DOMSlaveNiceVaginal/Oral/Anal, DOMSlaveRapeVaginal/Oral/Anal (TopicInfo) | K 4340 DOMDoSex(target, type, aggro) | Sex.cpp `DOMDoSex` -> StartSexWith / NpcSex |
| DOMOStimStart*/DOMOStimRape* (TopicInfo) | K 4382 DOMDoSexOstim | Sex.cpp `DOMDoSexOstim` |
| DOMRunawayOStim* | A 7993 Anim_OStim(player, type, true, "running away") | Sex.cpp `Anim_OStim` |
| DOMSlaveSexWith / RapeWith / Sex3With / Sex4Gang / Sex4With | A 13014 Dialogue_StartSexWith(type) | Sex.cpp (DOM_Core join slots C 10300-10380) |
| DOMSlaveSexJoin / RapeJoin / Sex3Join / Sex4Join | A 13028 Dialogue_StartSexJoin | Sex.cpp `DialogueStartSexJoin` |
| DOMSlaveOrderNoOrgasm / YesOrgasm | M 16514 set:should_be_noorgasm (already MindLife.cpp) | unchanged |
| DOMSlaveOrderShower, DOMNPCDoShower | K 4660 DOMDoEntertain("shower") / K 4261 DOMDoNPCShower | Bathing.cpp |
| comfort "rape"/"sex" (M 20320 / 20357), Interact_Punish "rape" (A 17097) | A 8059 Anim_Sexlab | MindInteract.cpp / Interactions.cpp -> Sex::AnimSexlab |
| other mods (DOM_API) | P BlockOrgasm, BlockPlayerOrgasm, TryOrgasm, InjectArousal | Sex.cpp |
| any SexLab / OStim scene with a captive (other mods, the player) | M 10079 handleSexEvent, 10732, 10937; O 353-498 | native mod event sink |

No content script calls DOM_Sexlab / DOM_Ostim / DOM_Bathing directly (grep of every non-core .psc): their natives are
handled for completeness; the ones that hand SexLab script objects back answer None and log once.

## 2. DOM_Sexlab (S) -> Sex.cpp
- Initialize 70 -> `Sex::Install` / `OnGame` (frameworks, factions; globals DOM_HasSexlab, DOM_HasOstim, DOM_UseOstim).
- IsActorActive 141, IsAnimating 154, Clear/SetAnimatingFaction 169/179, SetForbidden 189, GetGender 323, arousal
  441-523 (HandleArousalAfterAssign / BeforeClear / HandleArousal / Get/SetArousalValue / HandleErection), TrainFaction 776,
  TrainVirginity 788, TrainSex 804, TrainNPC 812, SetSexFlags 855, SetSexFlagsNPC 877, handleSexStartNPC 892,
  SetSpecialFlags 910, GetReadyForScene 948, isActorPlayer 969, tags 980-1013, StartNotSexlab 1015, QuickStart 1111/1146,
  StartSex 1179, CheckValidActors 1231 .. GetSceneVictim 1372, StartSexlabWithArrays 1445, StartSexlabPP 1680,
  StartSexlabWithAnims 1717, PostRape 1962, PostFornicate 2069.
- SexLab API used (by name, only with SexLab.esm loaded): `SexLabFramework.StartScene(Actor[], tags, submissive, center,
  furniture, hook)` (P+ 2.x, "UseSexlapPPlusSSA"), `SexLabThread.SetIsRedressAllowed`, classic `GetAnimationsByTags` +
  `StartSex(Actor[], sslBaseAnimation[], victim, center, allowBed, hook)`, `SexLabUtil.GetVersion`, `sslThreadModel.GetTags`,
  `sslThreadModel.IsVictim`, `PickVoice` + `sslBaseVoice.Moan`, `ClearCum`. Forms: SexLab.esm 000D62 framework quest,
  00E50F SexLabAnimatingFaction, 049068 SexLabForbiddenActors; SexLabAroused.esm / ArousedRedux.esm 03FC36 sla_Arousal,
  07649C sla_Arousal_Locked; keyword SexLabActive.
- Events listened (native `SKSE::ModCallbackEvent` sink, SexLab's `Form.SendModEvent` from the thread quest):
  `AnimationStart`, `OrgasmStart`, `AnimationEnd` (numArg = thread id, sender = thread quest). The thread's actors are
  read from the quest's reference aliases.

## 3. DOM_Ostim (O) -> SexOStim.cpp
- StartOStimWithArrays 275, OnSceneStart 353, BeginOStimThread 382, OnSceneChanged 403, OnActorOrgasm 425, OnOrgasm 432,
  OnThreadEnd/HandleThreadEnd 474/498, participant cache 613-781, ParseJSONActors 816, IsOralAction 965,
  IsOralPenetration 1013, CatchUpLateJoiners 1037, IsMarkedAnimating 1113, ApplySceneActs 1129, RegisterAct 1229,
  GetSLTagsToOStim 1277.
- OStim API used (only with OStim.esp loaded): `OThread.QuickStart(Actor[], scene, None)`, `OThread.GetActor(TID, i)`,
  `OThread.GetScene`, `OLibrary.GetRandomSceneWithAnyActionCSV`, `OLibrary.GetRandomSceneWithAnySceneTagCSV`,
  `OMetadata.FindAnyActionForActorCSV / FindAnyActionForTargetCSV / GetActionActor / GetActionTarget`. Factions OStim.esp
  000ECA, OSA.esm 00182E.
- Events listened (OStim's SKSE mod events): `ostim_thread_start`, `ostim_thread_scenechanged` (strArg scene),
  `ostim_actor_orgasm` (strArg scene, sender actor), `ostim_thread_end` (strArg JSON). The player-thread copies
  (`ostim_start`, `ostim_scenechanged`, `ostim_orgasm`, `ostim_end`) are not used, so a player thread is handled once.

## 4. DOM_Bathing (B) + bathing of DOM_Interactor / DOM_Actor / DOM_Keys -> Bathing.cpp
- Initialize 67, CleanDirt 181, TryFindWashProp 223, ApplyWashPropSpell 255, ApplySoapBonus 276, SetSoapy/SetUnsoapy
  300/326, BiS/KiC indices 350/384, wetness 415-444, drip 448/460, water places 475-504, IsBathing/SetBathing 507/511,
  DoNPCShower 515; I 2394 Interact_Bathing, I 1664 CheckBathingEnd, I 1700 CheckBathingDry, I 1151 WillObeyForBathing (NPC);
  A 16852-16919 Interact_Bathing / CheckBath* / is_bathing 21844; K 4261 DOMDoNPCShower, K 4660 DOMDoEntertain("shower").
- Other mods (forms by plugin, only when loaded): Bathing in Skyrim (renewed / legacy), Keep It Clean (+DOMKeepItClean),
  Dirt and Blood, WetFunction (StorageUtil `WetFunction_Actor_wetness`), Wet and Cold (+DOMWetandCold). BiS mod event
  `BiS_CleanActorDirt` sent through Papyrus `ModEvent`.

## 5. DOM_Mind (M) sex block -> MindSex.cpp (members in MindSex.inl, shims generated)
arousal_factor / is_aroused_for / is_enraptured_for 9625-9664, IsAroused 9666, HandleArousalOnUpdate 9673,
IncreaseArousal 9712, IncreaseArousalMagic 9736, RecoverVirginity 9921, RestoreVirginity 9954, Register/Unregister*
10013-10050, BlockOrgasm 10071/10075, handleOnSexStart 10150, handleSexStart 10221, armed acts 10418-10448,
SetOStimDriven 10450, BeginOStimThread 10468, HasOStimThread 10504, RegisterOStimAct 10523, PromoteVirginity 10581,
ApplyOStimSexTraining 10653, FinishOStimThread 10694, handleSeparateOrgasmEvent 10708, handleSexOrgasm 10741,
Set/GetSexTags 10952/10957, handleSexEnd 10961, StartSexualAbuse 11322, TrainAfterSex 11332, IsArousedAfterSex 11388,
IsArousedAfterShame 11429, IsArousedSpontaneously 11469, IsOrgasmingAfterArousal 11502, SetAllowOrgasm 11708,
UndressBeforeSex 16534, RedressAfterSex 16566, Undress/RedressAfterBathing 16593/16611, StartBathing 20064,
StartBathActor 20157, StartBathClient 20218. Diary notifications called: NotifyOrgasm, NotifyLostVirginity,
NotifyEndSex, NotifyBathing.

## 6. DOM_Actor (A) / DOM_Keys (K) / DOM_Core (C) / DOM_API (P) -> Sex.cpp
A: canAnimate/canAnimateSexlab/canIdleSexlab 90-165, Anim_Orgasm 7873, OnSexEnd 7902, OnSexStartAlone 7909,
OnSexStart 7921, OnSexStartNPC 7951, OnSexStartOnNPC 7973, Anim_OStim* 7993-8057, Anim_Sexlab* 8059-8328,
Dialogue_StartSexWith/Join 13014/13028, StartSexOnActor* 13114-13200, StartSexWith* 13206-13449, UndressBeforeSex 16923,
SetShouldBeNoOrgasm/Unset 18063/18090, OnOrderNoOrgasm/FreeOrgasm/UndressBeforeSex 3133/3140/3175, scene partners and
IsSceneReally* 23424-23665, SexlabPlayOrgasm 23708 (voice natives answer None). K: DOMDoSex 4340, DOMDoSexOstim 4382,
DOMDoSexWith 5397, DOMDoAllowOrgasm 6485, DOMDoSetOrgasmStatus 6500. C: Set/Get/ResetDOMActorNToJoinSexlab 10300-10380.
P: BlockOrgasm, BlockPlayerOrgasm, TryOrgasm, InjectArousal.

## 7. Engine / bus
- Scene-busy bus: bit 1 (`_SG_SceneBusy`, legacy\SceneGuard) is held while a DoM scene or a scene with a captive and
  the player runs (SexLab, OStim, timed); released at its end (and by SceneGuard's 180 s self-release).
- Factions of DoM are Registry ranks (DOMAnimating*, DOMVirgin*, DOMNbSex/NbRape, DOMSexlabLoadSlave, DOMActionBathing,
  DOMBathingMode, DOMDirtiness); other mods' factions are written on the actor (Forms::SetFaction).
- Clothes (strip / dress) through two new Clothes functions: `SetOrders` (DoM's should_* property setters, no refusal)
  and `StripNoRefusal` (Interact_StripNoChoice). Worn devices stay on (Clothes' rule).
