#pragma once

struct ArenaRandom;

namespace ArenaCombatUtils
{
	// Levels are the original's 0-based level bytes (the player's is Player::level - 1). The floor is always
	// worked out from the player's level, whoever is fighting. chanceBonus is added before a Monk's or
	// Acrobat's scaling, on the 256 scale.
	bool isMeleeHitSuccessful(int attackerLevel, int attackerRaceID, int attackerHitBonus, int attackerLuckBonus,
		int defenderLevel, int defenderClassID, int defenderDefenseBonus, int defenderLuckBonus, int playerLevel, int chanceBonus, int defenderArmorRating, ArenaRandom &random);
}
