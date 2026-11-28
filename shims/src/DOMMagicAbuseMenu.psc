; Passthrough: original Diary of Mine 8.5.6f source, compiled against the Chains of Dominion shims.
Scriptname DOMMagicAbuseMenu extends activemagiceffect  


DOM_Keys Property DOMKeys Auto
Faction Property DOMBeingCaptured Auto

Event OnEffectStart(Actor akTarget, Actor akCaster)
	if akTarget != None &&  akTarget.IsInFaction(DOMBeingCaptured)
		return
	endif
	DOMKeys.DOMDoCallMenu(akTarget)
EndEvent