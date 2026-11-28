; Passthrough: original Diary of Mine 8.5.6f source, compiled against the Chains of Dominion shims.
Scriptname DOMMagicSummonFollowers extends activemagiceffect  


DOM_Core Property DOM01 Auto

Event OnEffectStart(Actor akTarget, Actor akCaster)
	if akCaster == None
		akCaster = Game.GetPlayer()
	endif
	DOM01.SummonAllFollowers(akCaster)
EndEvent