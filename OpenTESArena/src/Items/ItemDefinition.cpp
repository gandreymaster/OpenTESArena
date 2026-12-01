#include <algorithm>
#include <cstring>

#include "ItemDefinition.h"
#include "ItemLibrary.h"

#include "components/debug/Debug.h"
#include "components/utilities/String.h"

namespace
{
	bool IsItemTypeStackable(ItemType type)
	{
		switch (type)
		{
		case ItemType::Accessory:
			return false;
		case ItemType::Armor:
			return false;
		case ItemType::Consumable:
			return true;
		case ItemType::Gold:
			return true;
		case ItemType::Misc:
			return true;
		case ItemType::Shield:
			return false;
		case ItemType::Trinket:
			return false;
		case ItemType::Weapon:
			return false;
		default:
			DebugUnhandledReturnMsg(bool, std::to_string(static_cast<int>(type)));
		}
	}

	bool IsItemTypeEquippable(ItemType type)
	{
		switch (type)
		{
		case ItemType::Accessory:
			return true;
		case ItemType::Armor:
			return true;
		case ItemType::Consumable:
			return false;
		case ItemType::Gold:
			return false;
		case ItemType::Misc:
			return false;
		case ItemType::Shield:
			return true;
		case ItemType::Trinket:
			return true;
		case ItemType::Weapon:
			return true;
		default:
			DebugUnhandledReturnMsg(bool, std::to_string(static_cast<int>(type)));
		}
	}
}

ItemConditionDefinition::ItemConditionDefinition()
{
	std::fill(std::begin(this->name), std::end(this->name), '\0');
	this->current = 0;
	this->max = 0;
	this->degradeRate = 0;
}

void ItemConditionDefinition::init(const char *name, int current, int max, int degradeRate)
{
	std::snprintf(std::begin(this->name), std::size(this->name), "%s", name);
	this->current = current;
	this->max = max;
	this->degradeRate = degradeRate;
}

ItemMaterialDefinition::ItemMaterialDefinition()
{
	std::fill(std::begin(this->name), std::end(this->name), '\0');
	this->ratingMultiplier = 0;
	this->conditionMultiplier = 0;
	this->weightMultiplier = 0;
}

void ItemMaterialDefinition::init(const char *name, int ratingMultiplier, int conditionMultiplier, int weightMultiplier)
{
	std::snprintf(std::begin(this->name), std::size(this->name), "%s", name);
	this->ratingMultiplier = ratingMultiplier;
	this->conditionMultiplier = conditionMultiplier;
	this->weightMultiplier = weightMultiplier;
}

void AccessoryItemDefinition::initAttribute(const char *name, ArenaAccessoryTypeID typeID, const char *unidentifiedName, ItemMaterialDefinitionID materialDefID, int basePrice, PrimaryAttributeID attributeID)
{
	std::snprintf(std::begin(this->name), std::size(this->name), "%s", name);
	this->typeID = typeID;
	std::snprintf(std::begin(this->unidentifiedName), std::size(this->unidentifiedName), "%s", unidentifiedName);
	this->materialDefID = materialDefID;
	this->basePrice = basePrice;
	this->attributeID = attributeID;
	this->armorClass = -1;
}

void AccessoryItemDefinition::initArmor(const char *name, ArenaAccessoryTypeID typeID, const char *unidentifiedName, ItemMaterialDefinitionID materialDefID, int basePrice, int armorClass)
{
	std::snprintf(std::begin(this->name), std::size(this->name), "%s", name);
	this->typeID = typeID;
	std::snprintf(std::begin(this->unidentifiedName), std::size(this->unidentifiedName), "%s", unidentifiedName);
	this->materialDefID = materialDefID;
	this->basePrice = basePrice;
	this->attributeID = -1;
	this->armorClass = armorClass;
}

bool AccessoryItemDefinition::isAttributeEnhancing() const
{
	return this->attributeID >= 0;
}

void ArmorItemDefinition::initLeather(const char *name, ArenaArmorTypeID typeID, double weight, int armorClass, int basePrice)
{
	std::snprintf(std::begin(this->name), std::size(this->name), "%s", name);
	this->typeID = typeID;
	this->weight = weight;
	this->materialType = ArenaArmorMaterialType::Leather;
	this->armorClass = armorClass;
	this->basePrice = basePrice;
	this->plateMaterialDefID = -1;
	this->enchantAttribute = -1;
	this->enchantSpell = -1;
	this->conditionCode = 0;
}

void ArmorItemDefinition::initChain(const char *name, ArenaArmorTypeID typeID, double weight, int armorClass, int basePrice)
{
	std::snprintf(std::begin(this->name), std::size(this->name), "%s", name);
	this->typeID = typeID;
	this->weight = weight;
	this->materialType = ArenaArmorMaterialType::Chain;
	this->armorClass = armorClass;
	this->basePrice = basePrice;
	this->plateMaterialDefID = -1;
	this->enchantAttribute = -1;
	this->enchantSpell = -1;
	this->conditionCode = 0;
}

void ArmorItemDefinition::initPlate(const char *name, ArenaArmorTypeID typeID, double weight, int armorClass, int basePrice, ItemMaterialDefinitionID materialDefID)
{
	std::snprintf(std::begin(this->name), std::size(this->name), "%s", name);
	this->typeID = typeID;
	this->weight = weight;
	this->materialType = ArenaArmorMaterialType::Plate;
	this->armorClass = armorClass;
	this->basePrice = basePrice;
	this->plateMaterialDefID = materialDefID;
	this->conditionCode = 0;
	this->enchantAttribute = -1;
	this->enchantSpell = -1;
}

void ConsumableItemDefinition::init(const char *name, ArenaConsumableTypeID typeID, int basePrice, const char *unidentifiedName, int spellID)
{
	std::snprintf(std::begin(this->name), std::size(this->name), "%s", name);
	this->typeID = typeID;
	this->basePrice = basePrice;
	std::snprintf(std::begin(this->unidentifiedName), std::size(this->unidentifiedName), "%s", unidentifiedName);
	this->spellID = spellID;
}

void GoldItemDefinition::init(const char *nameSingular, const char *namePlural)
{
	std::snprintf(std::begin(this->nameSingular), std::size(this->nameSingular), "%s", nameSingular);
	std::snprintf(std::begin(this->namePlural), std::size(this->namePlural), "%s", namePlural);
}

void MiscItemDefinition::init(const char *name, ArenaMiscTypeID typeID)
{
	std::snprintf(std::begin(this->name), std::size(this->name), "%s", name);
	this->typeID = typeID;
}

void ShieldItemDefinition::init(const char *name, ArenaArmorTypeID armorTypeID, double weight, int armorClass, int basePrice)
{
	std::snprintf(std::begin(this->name), std::size(this->name), "%s", name);
	this->armorTypeID = armorTypeID;
	this->weight = weight;
	this->armorClass = armorClass;
	this->basePrice = basePrice;
	this->conditionCode = 0;
	this->enchantAttribute = -1;
	this->enchantSpell = -1;
	this->materialIndex = -1;
}

void TrinketItemDefinition::init(const char *name, ArenaTrinketTypeID typeID, int basePrice, const char *unidentifiedName, SpellID spellID)
{
	std::snprintf(std::begin(this->name), std::size(this->name), "%s", name);
	this->typeID = typeID;
	this->basePrice = basePrice;
	std::snprintf(std::begin(this->unidentifiedName), std::size(this->unidentifiedName), "%s", unidentifiedName);
	this->spellID = spellID;
	this->charges = -1;
}

void WeaponItemDefinition::initMelee(const char *name, ArenaWeaponTypeID typeID, double weight, int basePrice, int damageMin, int damageMax,
	int handCount, ItemMaterialDefinitionID materialDefID, WeaponAnimationDefinitionID weaponAnimDefID)
{
	DebugAssert((handCount == 1) || (handCount == 2));
	std::snprintf(std::begin(this->name), std::size(this->name), "%s", name);
	this->typeID = typeID;
	this->weight = weight;
	this->basePrice = basePrice;
	this->damageMin = damageMin;
	this->damageMax = damageMax;
	this->handCount = handCount;
	this->isRanged = false;
	this->materialDefID = materialDefID;
	this->weaponAnimDefID = weaponAnimDefID;
	this->conditionCode = 0;
	this->enchantAttribute = -1;
	this->enchantSpell = -1;
}

void WeaponItemDefinition::initRanged(const char *name, ArenaWeaponTypeID typeID, double weight, int basePrice, int damageMin, int damageMax,
	ItemMaterialDefinitionID materialDefID, WeaponAnimationDefinitionID weaponAnimDefID)
{
	std::snprintf(std::begin(this->name), std::size(this->name), "%s", name);
	this->typeID = typeID;
	this->weight = weight;
	this->basePrice = basePrice;
	this->damageMin = damageMin;
	this->damageMax = damageMax;
	this->handCount = 2;
	this->isRanged = true;
	this->materialDefID = materialDefID;
	this->weaponAnimDefID = weaponAnimDefID;
	this->conditionCode = 0;
	this->enchantAttribute = -1;
	this->enchantSpell = -1;
}

ArtifactItemDefinition::ArtifactItemDefinition()
{
	std::fill(std::begin(this->flavorText), std::end(this->flavorText), '\0');
	std::fill(std::begin(this->provinceDefIDs), std::end(this->provinceDefIDs), -1);
	this->provinceCount = 0;
}

void ArtifactItemDefinition::init(const char *flavorText, Span<const ProvinceDefinitionID> provinceDefIDs)
{
	std::snprintf(std::begin(this->flavorText), std::size(this->flavorText), "%s", flavorText);
	
	DebugAssert(provinceDefIDs.getCount() <= static_cast<int>(std::size(this->provinceDefIDs)));
	std::copy(provinceDefIDs.begin(), provinceDefIDs.end(), std::begin(this->provinceDefIDs));
	this->provinceCount = provinceDefIDs.getCount();
}

ItemDefinition::ItemDefinition()
{
	this->type = static_cast<ItemType>(-1);
	this->isStackable = false;
	this->isEquippable = false;
	this->isArtifact = false;
}

void ItemDefinition::init(ItemType type)
{
	this->type = type;	
	this->isStackable = IsItemTypeStackable(type);
	this->isEquippable = IsItemTypeEquippable(type);
	this->isArtifact = false;
}

std::string ItemDefinition::getDisplayNameWithQty(int stackAmount) const
{
	// @todo eventually this will need stack counts from ItemInstance, so may as well move this there sometime

	switch (this->type)
	{
	case ItemType::Accessory:
		return this->accessory.name;
	case ItemType::Armor:
		return this->armor.name;
	case ItemType::Consumable:
		return String::format("%s (%d)", this->consumable.name, stackAmount);
	case ItemType::Gold:
		return (stackAmount == 1) ? this->gold.nameSingular : this->gold.namePlural;
	case ItemType::Misc:
		return this->misc.name;
	case ItemType::Shield:
		return this->shield.name;
	case ItemType::Trinket:
		return this->trinket.name;
	case ItemType::Weapon:
		return this->weapon.name;
	default:
		DebugUnhandledReturnMsg(std::string, std::to_string(static_cast<int>(this->type)));
	}
}

namespace
{
	const char *PlainGearName(const ItemDefinition &itemDef)
	{
		const ItemLibrary &library = ItemLibrary::getInstance();
		const int count = library.getCount();
		if (itemDef.type == ItemType::Weapon)
		{
			const bool enchanted = (itemDef.weapon.materialDefID >= 0) || (itemDef.weapon.enchantAttribute >= 0) || (itemDef.weapon.enchantSpell >= 0);
			if (!enchanted)
			{
				return nullptr;
			}

			for (int i = 0; i < count; i++)
			{
				const ItemDefinition &other = library.getDefinition(i);
				if ((other.type == ItemType::Weapon) && (other.weapon.typeID == itemDef.weapon.typeID) && (other.weapon.materialDefID < 0) &&
					(other.weapon.enchantAttribute < 0) && (other.weapon.enchantSpell < 0))
				{
					return other.weapon.name;
				}
			}
		}
		else if (itemDef.type == ItemType::Armor)
		{
			const bool enchanted = (itemDef.armor.plateMaterialDefID >= 0) || (itemDef.armor.enchantAttribute >= 0) || (itemDef.armor.enchantSpell >= 0);
			if (!enchanted)
			{
				return nullptr;
			}

			for (int i = 0; i < count; i++)
			{
				const ItemDefinition &other = library.getDefinition(i);
				if ((other.type == ItemType::Armor) && (other.armor.typeID == itemDef.armor.typeID) && (other.armor.materialType == ArenaArmorMaterialType::Plate) &&
					(other.armor.plateMaterialDefID < 0) && (other.armor.enchantAttribute < 0) && (other.armor.enchantSpell < 0))
				{
					return other.armor.name;
				}
			}
		}
		else if (itemDef.type == ItemType::Shield)
		{
			const bool enchanted = (itemDef.shield.materialIndex >= 0) || (itemDef.shield.enchantAttribute >= 0) || (itemDef.shield.enchantSpell >= 0);
			if (!enchanted)
			{
				return nullptr;
			}

			for (int i = 0; i < count; i++)
			{
				const ItemDefinition &other = library.getDefinition(i);
				if ((other.type == ItemType::Shield) && (other.shield.armorTypeID == itemDef.shield.armorTypeID) && (other.shield.materialIndex < 0) &&
					(other.shield.enchantAttribute < 0) && (other.shield.enchantSpell < 0))
				{
					return other.shield.name;
				}
			}
		}

		return nullptr;
	}
}

std::string ItemDefinition::getShownName(bool identified, int stackAmount) const
{
	if (!identified)
	{
		switch (this->type)
		{
		case ItemType::Accessory:
			if (this->accessory.unidentifiedName[0] != '\0')
			{
				return this->accessory.unidentifiedName;
			}
			break;
		case ItemType::Consumable:
			if (this->consumable.unidentifiedName[0] != '\0')
			{
				return String::format("%s (%d)", this->consumable.unidentifiedName, stackAmount);
			}
			break;
		case ItemType::Trinket:
			if (this->trinket.unidentifiedName[0] != '\0')
			{
				return this->trinket.unidentifiedName;
			}
			break;
		case ItemType::Weapon:
		case ItemType::Armor:
		case ItemType::Shield:
		{
			// 1194:7390. An enchanted weapon or armor that is not yet identified uses the plain type name.
			const char *plainName = PlainGearName(*this);
			if (plainName != nullptr)
			{
				return plainName;
			}
			break;
		}
		default:
			break;
		}
	}

	return this->getDisplayNameWithQty(stackAmount);
}

std::string ItemDefinition::getDisplayNameWithoutQty() const
{
	switch (this->type)
	{
	case ItemType::Accessory:
	case ItemType::Armor:
	case ItemType::Gold:
	case ItemType::Misc:
	case ItemType::Shield:
	case ItemType::Trinket:
	case ItemType::Weapon:
		return this->getDisplayNameWithQty(1);
	case ItemType::Consumable:
		return this->consumable.name;
	default:
		DebugUnhandledReturnMsg(std::string, std::to_string(static_cast<int>(this->type)));
	}
}

double ItemDefinition::getWeight() const
{
	switch (this->type)
	{
	case ItemType::Accessory:
		return 0.0;
	case ItemType::Armor:
		return this->armor.weight;
	case ItemType::Consumable:
		return 0.0;
	case ItemType::Gold:
		return 0.0;
	case ItemType::Misc:
		return 0.0;
	case ItemType::Shield:
		return this->shield.weight;
	case ItemType::Trinket:
		return 0.0;
	case ItemType::Weapon:
		return this->weapon.weight;
	default:
		DebugUnhandledReturnMsg(double, std::to_string(static_cast<int>(this->type)));
	}
}

int ItemDefinition::getGoldValue() const
{
	switch (this->type)
	{
	case ItemType::Accessory:
		return this->accessory.basePrice;
	case ItemType::Armor:
		return this->armor.basePrice;
	case ItemType::Consumable:
		return this->consumable.basePrice;
	case ItemType::Gold:
		return 1;
	case ItemType::Misc:
		return 1; // @todo
	case ItemType::Shield:
		return this->shield.basePrice;
	case ItemType::Trinket:
		return this->trinket.basePrice;
	case ItemType::Weapon:
		return this->weapon.basePrice;
	default:
		DebugUnhandledReturnMsg(double, std::to_string(static_cast<int>(this->type)));
	}
}
