#include <cstddef>

#include "ItemInstance.h"
#include "ItemLibrary.h"
#include "../Math/Random.h"

#include "components/debug/Debug.h"

ItemInstance::ItemInstance()
{
	this->defID = -1;
	this->stackAmount = -1;
	this->isEquipped = false;
	this->identified = true;
	this->condition = 0;
	this->maxCondition = 0;
	this->enchantmentBonusApplied = 0;
	this->charges = -1;
}

void ItemInstance::init(ItemDefinitionID defID, int stackAmount)
{
	DebugAssert(stackAmount >= 1);
	this->defID = defID;
	this->stackAmount = stackAmount;
	this->isEquipped = false;
	this->identified = true;
	this->enchantmentBonusApplied = 0;
	this->charges = -1;
	ItemCondition::assignFull(*this);
}

void ItemInstance::init(ItemDefinitionID defID)
{
	this->init(defID, 1);
}

bool ItemInstance::isValid() const
{
	return (this->defID >= 0) && (this->stackAmount >= 1);
}

void ItemInstance::clear()
{
	this->defID = -1;
	this->stackAmount = -1;
	this->isEquipped = false;
	this->identified = true;
	this->condition = 0;
	this->maxCondition = 0;
	this->enchantmentBonusApplied = 0;
	this->charges = -1;
}

uint16_t ItemCondition::maxHealthFromCode(uint16_t code)
{
	// 1194:F312. 0x80 and 0x40 are the light weapons; every other code uses its high byte.
	if (code == 0x80)
	{
		return 50;
	}

	if (code == 0x40)
	{
		return 25;
	}

	return static_cast<uint16_t>((code >> 8) * 100);
}

void ItemCondition::assignFull(ItemInstance &item)
{
	item.condition = 0;
	item.maxCondition = 0;
	if (item.defID < 0)
	{
		return;
	}

	const ItemDefinition &itemDef = ItemLibrary::getInstance().getDefinition(item.defID);
	uint16_t code = 0;
	switch (itemDef.type)
	{
	case ItemType::Weapon:
		code = itemDef.weapon.conditionCode;
		break;
	case ItemType::Armor:
		code = itemDef.armor.conditionCode;
		break;
	case ItemType::Shield:
		code = itemDef.shield.conditionCode;
		break;
	default:
		return;
	}

	uint16_t health = ItemCondition::maxHealthFromCode(code);
	const int material = ItemCondition::materialIndex(itemDef);
	int price = itemDef.getGoldValue();
	if ((material >= 0) && (price > health))
	{
		if (price > 50000)
		{
			price = 50000;
		}

		health = static_cast<uint16_t>(price);
	}

	item.condition = health;
	item.maxCondition = health;
}

int ItemCondition::nameIndex(uint16_t current, uint16_t maxHealth)
{
	// 1194:7BE7. A maximum of 0 picks the first name. Steps are DGROUP 5DEA.
	if (maxHealth == 0)
	{
		return 0;
	}

	const uint32_t percent = (static_cast<uint32_t>(current) * 100) / maxHealth;
	static const uint8_t steps[] = { 1, 5, 15, 40, 60, 75, 91 };
	int index = 0;
	while ((index < static_cast<int>(std::size(steps))) && (percent > steps[index]))
	{
		index++;
	}

	return index;
}

int ItemCondition::materialIndex(const ItemDefinition &itemDef)
{
	switch (itemDef.type)
	{
	case ItemType::Weapon:
		return itemDef.weapon.materialDefID;
	case ItemType::Armor:
		return itemDef.armor.plateMaterialDefID;
	default:
		return -1;
	}
}

bool ItemCondition::wear(ItemInstance &item, int damage, int materialIndex, bool halved)
{
	// 2AA1:017C. Unenchanted gear uses wear rate 1. A negative result that wrapped by less than 15536 breaks the item.
	if ((item.maxCondition == 0) || (damage <= 0))
	{
		return false;
	}

	static const uint8_t rates[] = { 20, 15, 10, 10, 8, 8, 5, 3 };
	int rateIndex = 1;
	if ((materialIndex >= 0) && (materialIndex < static_cast<int>(std::size(rates))))
	{
		rateIndex = materialIndex;
	}

	uint32_t amount = (static_cast<uint32_t>(damage) * rates[rateIndex] + 0x32) / 100;
	if (halved)
	{
		amount >>= 1;
	}

	if (amount == 0)
	{
		return false;
	}

	if (amount > 65535)
	{
		amount = 65535;
	}

	const uint16_t before = item.condition;
	uint16_t next = static_cast<uint16_t>(before - static_cast<uint16_t>(amount));
	if ((static_cast<int16_t>(next) < 0) && (next > 50000))
	{
		next = 0;
	}

	item.condition = next;
	return (before != 0) && (next == 0);
}

int ItemCondition::rollHitLocation(ArenaRandom &random)
{
	// 2AA1:0687. Thresholds are DGROUP 8291.
	const int roll = random.next(20);
	static const uint8_t steps[] = { 3, 7, 10, 13, 15, 16, 19 };
	int location = 0;
	while ((location < static_cast<int>(std::size(steps))) && (roll > steps[location]))
	{
		location++;
	}

	return location;
}

bool ItemCondition::shieldCoversLocation(int armorTypeId, int location)
{
	// High bit of the four coverage rows pointed at from DGROUP 5DC5. Shield types are armor 7..10.
	static const uint8_t covered[4][7] =
	{
		{ 1, 1, 0, 0, 0, 0, 0 },
		{ 1, 1, 0, 1, 0, 0, 0 },
		{ 1, 1, 1, 1, 0, 0, 0 },
		{ 1, 1, 1, 1, 0, 1, 0 }
	};

	const int index = armorTypeId - 7;
	if ((index < 0) || (index >= 4) || (location < 0) || (location >= 7))
	{
		return false;
	}

	return covered[index][location] != 0;
}
