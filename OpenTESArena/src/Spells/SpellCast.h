#pragma once

#include "../Math/Vector2.h"

class ArenaRandom;
class Game;
struct Player;

// Casting rules taken from the verified ACD.EXE port (cast.rs, spell.rs):
// cost is the spell's base cost divided by the level (the original's 0-based byte + 1), target type chooses
// self / touch / aim / area, and each effect's magnitude uses the spell's six words.
namespace SpellCast
{
	constexpr int SpellVisualCount = 12;

	void learnStartingSpells(Player &player);
	void learnAllStandardSpells(Player &player);
	void applySpellHit(Game &game, int spellIndex, int targetEntityInstID, int casterLevel = -1);
	void applyEnemySpellHit(Game &game, int spellIndex, int casterLevel, int casterEntityInstID);
	int pickEnemyAttackSpell(int preferredElement, ArenaRandom &random);
	void selectNextSpell(Game &game);
	void castSelectedSpell(Game &game);

	// An aimed spell waits after it is chosen. The next click on the view
	// launches it through that point. A right click cancels it. True when
	// the click was used for that and should not also activate the world.
	bool handlePendingAimedSpellClick(Game &game, const Int2 &viewPoint, bool leftButton, bool pressed);

	// The click that chose the spell is not the aim click. Cleared once the button is up.
	void releasePendingAimClick();
	void clearPendingAim();
	void selectNextPotion(Game &game);
	void drinkSelectedPotion(Game &game);

	// Drinks a potion in this slot, or uses a spell trinket on the player.
	void useInventorySlot(Game &game, int inventorySlot);
	void castItemSpell(Game &game, int spellIndex, int level);

	// Positive damage a hostile hit should deal. 0 when the spell does not hurt.
	int rollHostileDamage(int spellIndex, int playerLevel, ArenaRandom &random);

	// Projectile and explosion slot (fx_*.cfa / exp_*.cfa) for a spell element.
	// 29CF:08DA reads the pair at DGROUP 7F21; element 5 is slot 5.
	int visualIndex(int element, ArenaRandom &random);
	bool isAreaAtRangeSpell(const Player &player, int spellIndex);
}
