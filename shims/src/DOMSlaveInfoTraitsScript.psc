; Passthrough: original Diary of Mine 8.5.6f source, compiled against the Chains of Dominion shims.
;BEGIN FRAGMENT CODE - Do not edit anything between this and the end comment
;NEXT FRAGMENT INDEX 1
Scriptname DOMSlaveInfoTraitsScript Extends TopicInfo Hidden
Import DOM_Util

;BEGIN FRAGMENT Fragment_0
Function Fragment_0(ObjectReference akSpeakerRef)
Actor akSpeaker = akSpeakerRef as Actor
;BEGIN CODE
;
DOMSlaveInfoTraitsMessage(akspeaker)
;END CODE
EndFunction
;END FRAGMENT

;END FRAGMENT CODE - Do not edit anything between this and the begin comment

DOM_Core Property DOM01 Auto

Function DOMSlaveInfoTraitsMessage(Actor akTarget)
	string msg = DOM01.NPCTraitsMessage(akTarget)
    SendMessage2(msg);
EndFunction
