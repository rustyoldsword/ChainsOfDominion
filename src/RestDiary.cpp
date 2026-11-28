#include "DiaryState.h"
#include "RestInternal.h"

// DOM_Diary's remaining natives (D <line>): the owner words other scripts ask (GetOwner* 3864-4001: DOM_Core and
// DOM_PlayerAlias), served by the diary's own owner helpers (Diary.cpp). The text builders (SetTextSlave* / TextSlave* /
// TextPlayer* / TextSlaves* / StartTextSlaveAbuse / TitleTextSlaveAbuse / GetMoodSlaveText) are composed natively by
// DiaryText.cpp when a memory is stored or a page is shown; only DOM_Diary's own code called them.
// NotifyFriendship (D 1352): Diary::NotifyFriendship, which ActorExtras' CreateFriendship calls natively (A 10715 / 10781).
namespace CoD::Rest::Detail
{
	void DefineDiary()
	{
		namespace d = CoD::Diary::detail;
		const auto who = [](C& c) { return d::Find(ScriptActor(c, 0), false); };
		const auto D = [](std::string_view a_fn, Shim::Handler a_handler) { Shim::On("DOM_Diary", a_fn, std::move(a_handler)); };
		D("GetOwnerPossessive", [who](C& c) { c.Return(d::OwnerPossessive(who(c))); });
		D("GetOwnerObjective", [who](C& c) { c.Return(d::OwnerObjective(who(c))); });
		D("GetOwnerPronoun", [who](C& c) { c.Return(d::OwnerPronoun(who(c))); });
		D("GetOwnerBeVerb", [who](C& c) { c.Return(d::OwnerBeVerb(who(c))); });
		D("GetOwnerHaveVerb", [who](C& c) { c.Return(d::OwnerHaveVerb(who(c))); });
		D("GetOwnerTitle", [who](C& c) { c.Return(d::OwnerTitle(who(c))); });
		D("GetOwnerTitleIfRespectful", [who](C& c) { c.Return(d::OwnerTitleIfRespectful(who(c), c.Arg<bool>(1))); });
		D("GetOwnerBadName", [who](C& c) { c.Return(d::OwnerBadName(who(c))); });
		D("GetOwnerNeutralName", [who](C& c) { c.Return(d::OwnerNeutralName(who(c))); });
		D("GetOwnerDemonstrative", [who](C& c) { c.Return(d::OwnerDemonstrative(who(c))); });
		D("NotifyFriendship", [](C& c) { Diary::NotifyFriendship(ScriptActor(c, 0), ScriptActor(c, 1), ScriptActor(c, 2), ScriptActor(c, 3)); });

		for (const char* fn : { "GetMoodSlaveText", "StartTextSlaveAbuse", "TitleTextSlaveAbuse", "SetTextPlayerFirstCapture", "SetTextPlayerLastCapture",
				 "SetTextPlayerTotalCapture", "SetTextPlayerTrainingLevel", "SetTextSlaveAbuse", "SetTextSlaveAcquiredKink", "SetTextSlaveAddicted",
				 "SetTextSlaveAshamed", "SetTextSlaveBathing", "SetTextSlaveBlindfold", "SetTextSlaveBrand", "SetTextSlaveBroken", "SetTextSlaveCapture",
				 "SetTextSlaveChat", "SetTextSlaveCheck", "SetTextSlaveCollar", "SetTextSlaveCombat", "SetTextSlaveComfort", "SetTextSlaveDiscoverKink",
				 "SetTextSlaveDrugged", "SetTextSlaveDrunk", "SetTextSlaveFlatter", "SetTextSlaveFriendship", "SetTextSlaveGag", "SetTextSlaveGivePromise",
				 "SetTextSlaveInlove", "SetTextSlaveInsult", "SetTextSlaveJail", "SetTextSlaveJournal1", "SetTextSlaveJournal2", "SetTextSlaveKeptPromise",
				 "SetTextSlaveKiss", "SetTextSlaveLostFriendship", "SetTextSlaveMasturbate", "SetTextSlaveNewCapture", "SetTextSlaveOrgasm",
				 "SetTextSlaveOrgasmControl", "SetTextSlavePlug", "SetTextSlavePose", "SetTextSlavePraise", "SetTextSlavePresentation", "SetTextSlavePricing",
				 "SetTextSlavePunishment", "SetTextSlaveRape", "SetTextSlaveRespect", "SetTextSlaverNewRecruit", "SetTextSlaverRecruit", "SetTextSlaveSalute",
				 "SetTextSlavesBehaviour", "SetTextSlavesChat", "SetTextSlaveScold", "SetTextSlavesCombat", "SetTextSlaveSex", "SetTextSlaveShock",
				 "SetTextSlaveSilent", "SetTextSlavesLocation", "SetTextSlavesMood", "SetTextSlavesOrigin", "SetTextSlavesPraise", "SetTextSlavesPunishment",
				 "SetTextSlavesRansom", "SetTextSlavesRelease", "SetTextSlavesSexualAbuse", "SetTextSlaveStrip", "SetTextSlavesValue", "SetTextSlaveSweep",
				 "SetTextSlaveTeasingKink", "SetTextSlaveThreaten", "SetTextSlaveTied", "SetTextSlaveTrainingStatusUpdate", "SetTextSlaveVirginity",
				 "SetTextSlaveWalkOnFour", "SetTextSlaveWork", "TextPlayerFirstCapture", "TextPlayerLastCapture", "TextPlayerTotalCapture", "TextSlaveAbuse",
				 "TextSlaveCapture", "TextSlaveJournal1", "TextSlaveJournal2", "TextSlavePresentation", "TextSlavesBehaviour", "TextSlavesChat", "TextSlavesCombat",
				 "TextSlavesHome", "TextSlavesLocation", "TextSlavesMaid", "TextSlavesMood", "TextSlavesOrigin", "TextSlavesPraise", "TextSlavesPunishment",
				 "TextSlavesRansom", "TextSlavesRelease", "TextSlavesSexualAbuse", "TextSlavesSlavers", "TextSlavesSold", "TextSlavesTrainingLevel", "TextSlavesValue" }) {
			Shim::Quiet("DOM_Diary", fn);
		}
	}
}
