#pragma once

// A captive stays the same NPC (no copy), so it kept the lines and the quest roles of its old life: an enslaved quest
// NPC still offered its quest dialogue (proved 28.11, Troubles of Heroine's "Spirit of a Warrior": four lines gated on
// GetIsID of that NPC). Diary of Mine made a copy, which none of those lines name. Here the same effect, two ways:
//   - lines: every dialogue line of another mod that names its speaker (GetIsID of an NPC, GetIsReference of an
//     actor, GetIsAliasRef) gets a leading "speaker is not a slave" condition in memory, so a slave never offers it;
//     lines written for Diary of Mine (its plugins, or conditions on its forms) are left alone. Free NPCs see no change.
//   - roles: the captive is cleared from the aliases of other mods' quests when it is enslaved (their packages,
//     scripts and alias dialogue stop) and put back into those that still run and are still empty when it is freed.
namespace CoD::QuestLines
{
	void Install();  // kDataLoaded: guard the lines
	void OnGame();   // new game / load: guard lines that were created since (idempotent)

	struct Role
	{
		RE::FormID    quest{ 0 };
		std::uint32_t alias{ 0 };
	};
	// clear the actor from every alias of a quest that is not Diary of Mine's; returns what it held (to give back)
	std::vector<Role> Leave(RE::Actor* a_actor);
	// put a freed actor back into the roles it left, where the quest still runs and the alias is still empty
	void Return(RE::Actor* a_actor, const std::vector<Role>& a_roles);
}
