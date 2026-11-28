#pragma once

// 0.17.0 - sounds of the abduction struggle (owner 18.11: the Struggling QTE was silent).
// 0.18.0 - real struggle voices (owner 18.11: the SexLab moans of 0.17.0 sounded like pleasure, not a fight). The
// voices are now our own clips in every adult vanilla voice type (Fish Audio clones of the game's voices, see
// work\DoM_struggle_voice_2026-11-18), loose under Data\Sound\fx\DiaryOfMine\Struggle\<voicetype>\<group>_NN.xwm:
//   struggle / effort - the victim during the QTE ("No! Let go of me!", strained grunts), escaped / captured - the
//   victim's last line; hold - the abductor during the QTE ("Hold still!"), won / lost - the abductor's last line.
// Each actor speaks in its own voice type; a voice type we have no clips for falls back to the even-toned voice of
// the actor's sex. A gagged victim (any worn keyword with "Gag" in its editor ID) is muffled instead: Devious
// Devices' gagged sounds. Lines never overlap the same speaker, the abductor speaks only while the victim is quiet,
// and the endings play as a short exchange. The folder is scanned once at kDataLoaded; no plugin record is used.
namespace DOMFW::StruggleSound
{
	struct Settings
	{
		bool  enabled{ true };
		bool  player{ true };     // the abductor (the player) speaks too
		float victimGap{ 0.6f };  // seconds of quiet after each victim line (randomised, shorter as the struggle drags on)
		float playerGap{ 3.0f };
		float ramp{ 8.0f };       // seconds until the victim is at full intensity
	};
	void Configure(const Settings& a_settings);
	void Load();                                       // kDataLoaded: find the clips
	void Start(RE::Actor* a_victim);                  // the QTE has started
	void Finish(RE::Actor* a_victim, bool a_escaped);  // the QTE has ended
	void Reset();
}
