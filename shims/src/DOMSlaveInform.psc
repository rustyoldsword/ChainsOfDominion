; Passthrough: original Diary of Mine 8.5.6f source, compiled against the Chains of Dominion shims.
;BEGIN FRAGMENT CODE - Do not edit anything between this and the end comment
;NEXT FRAGMENT INDEX 1
Scriptname DOMSlaveInform Extends TopicInfo Hidden

;BEGIN FRAGMENT Fragment_0
Function Fragment_0(ObjectReference akSpeakerRef)
Actor akSpeaker = akSpeakerRef as Actor
;BEGIN CODE
;
DOMSlaveInformCaptured(akSpeaker)
;END CODE
EndFunction
;END FRAGMENT

;END FRAGMENT CODE - Do not edit anything between this and the begin comment


DOM_Core Property DOM01 Auto

Function DOMSlaveInformCaptured(Actor akTarget)
	DOM_Actor akActor = DOM01.GetActor(akTarget)
	
	if akActor != None
		akActor.InformIsASlave()
	endif
EndFunction
