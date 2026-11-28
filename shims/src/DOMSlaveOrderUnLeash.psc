; Passthrough: original Diary of Mine 8.5.6f source, compiled against the Chains of Dominion shims.
;BEGIN FRAGMENT CODE - Do not edit anything between this and the end comment
;NEXT FRAGMENT INDEX 1
Scriptname DOMSlaveOrderUnLeash Extends TopicInfo Hidden

;BEGIN FRAGMENT Fragment_0
Function Fragment_0(ObjectReference akSpeakerRef)
Actor akSpeaker = akSpeakerRef as Actor
;BEGIN CODE
;
DOMSlaveOrderLeash(akSpeaker)
;END CODE
EndFunction
;END FRAGMENT

;END FRAGMENT CODE - Do not edit anything between this and the begin comment


DOM_Core Property DOM01 Auto

Function DOMSlaveOrderLeash(Actor akTarget)
	DOM01.DOMKeys.DOMDoUnleash(akTarget)
EndFunction
