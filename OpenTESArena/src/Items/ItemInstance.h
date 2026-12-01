#pragma once

#include "ItemDefinition.h"

// Represents a slot in an inventory, supports stacking.
struct ItemInstance
{
	ItemDefinitionID defID;
	int stackAmount;
	bool isEquipped;
	bool identified;
	// Current and maximum condition. Weapons, armor and shields use the original word at +6/+8. Both 0 means the item is not worn down.
	uint16_t condition;
	uint16_t maxCondition;
	// How much attributeBonus was added while this enchantment is worn. 0 when it is off.
	int enchantmentBonusApplied;
	// Remaining uses of a guild spell item. -1 when the item is not charged.
	int charges;

	ItemInstance();

	void init(ItemDefinitionID defID, int stackAmount);
	void init(ItemDefinitionID defID);

	bool isValid() const;

	void clear();
};

class ArenaRandom;

// Condition words from ACD.EXE 1.07. The name steps, wear rates, hit locations and shield coverage are that executable's tables.
namespace ItemCondition
{
	uint16_t maxHealthFromCode(uint16_t code);
	void assignFull(ItemInstance &item);
	int nameIndex(uint16_t current, uint16_t maxHealth);
	int materialIndex(const ItemDefinition &itemDef);
	// Subtracts wear from condition. True when this blow is what broke it.
	bool wear(ItemInstance &item, int damage, int materialIndex, bool halved);
	int rollHitLocation(ArenaRandom &random);
	bool shieldCoversLocation(int armorTypeId, int location);
}
