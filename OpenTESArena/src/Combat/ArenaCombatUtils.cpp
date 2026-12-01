#include <algorithm>

#include "ArenaCombatUtils.h"
#include "../Math/Random.h"
#include "../Stats/ArenaStatUtils.h"
#include "../Stats/CharacterRaceLibrary.h"

bool ArenaCombatUtils::isMeleeHitSuccessful(int attackerLevel, int attackerRaceID, int attackerHitBonus, int attackerLuckBonus,
	int defenderLevel, int defenderClassID, int defenderDefenseBonus, int defenderLuckBonus, int playerLevel, int chanceBonus, int defenderArmorRating, ArenaRandom &random)
{
	int racialChanceBonus = 0;
	
	const bool attackerHasRacialBonus = (attackerRaceID == 1) || (attackerRaceID == 3) || (attackerRaceID == 5);
	if (attackerHasRacialBonus)
	{
		racialChanceBonus = ArenaStatUtils::scale100To256(attackerLevel);
	}

	// 2AA1:060F. The armour rating is one body piece, a covering shield and worn material trinkets, then put on the 256 scale.
	const int defenderArmorClassValue = ArenaStatUtils::scale100To256(defenderArmorRating);
	int chance1 = 128 + ArenaStatUtils::scale100To256((attackerLevel - defenderLevel) * 5) + (attackerLuckBonus - defenderLuckBonus) + racialChanceBonus + (attackerHitBonus - defenderDefenseBonus) - defenderArmorClassValue;
	chance1 += chanceBonus;

	const bool defenderHasClassBonus = (defenderClassID == 9) || (defenderClassID == 12);
	if (defenderHasClassBonus)
	{
		chance1 = (chance1 * 8 / 256) * (defenderLevel + 1);
	}

	const int chance2 = ArenaStatUtils::scale100To256(playerLevel) + 51;
	return random.next(256) < std::max(chance1, chance2);
}
