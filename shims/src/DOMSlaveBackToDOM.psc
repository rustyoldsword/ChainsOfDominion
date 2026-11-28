; Passthrough: original Diary of Mine 8.5.6f source, compiled against the Chains of Dominion shims.
;BEGIN FRAGMENT CODE - Do not edit anything between this and the end comment
;NEXT FRAGMENT INDEX 1
Scriptname DOMSlaveBackToDOM Extends TopicInfo Hidden

;BEGIN FRAGMENT Fragment_0
Function Fragment_0(ObjectReference akSpeakerRef)
Actor akSpeaker = akSpeakerRef as Actor
;BEGIN CODE
;
ToDOM(akSpeaker)
;END CODE
EndFunction
;END FRAGMENT

;END FRAGMENT CODE - Do not edit anything between this and the begin comment



DOM_Core Property DOM01 Auto

Function ToDOM(Actor akSpeaker)
	DOM01.HSHToDOM(akSpeaker)
EndFunction
