#include <algorithm>
#include <iterator>

#include "ArenaItemUtils.h"
#include "ItemDefinition.h"
#include "ItemInstance.h"
#include "ItemLibrary.h"
#include "../Assets/ExeData.h"
#include "../Math/Random.h"
#include "../Player/Player.h"

bool ArenaItemUtils::isFistsWeapon(ArenaWeaponTypeID weaponID)
{
	return weaponID == ArenaItemUtils::FistsWeaponID;
}

bool ArenaItemUtils::isMeleeWeapon(ArenaWeaponTypeID weaponID)
{
	const auto meleeWeaponsBegin = std::begin(ArenaItemUtils::MeleeWeaponIDs);
	const auto meleeWeaponsEnd = std::end(ArenaItemUtils::MeleeWeaponIDs);
	return std::find(meleeWeaponsBegin, meleeWeaponsEnd, weaponID) != meleeWeaponsEnd;
}

bool ArenaItemUtils::isRangedWeapon(ArenaWeaponTypeID weaponID)
{
	const auto rangedWeaponsBegin = std::begin(ArenaItemUtils::RangedWeaponIDs);
	const auto rangedWeaponsEnd = std::end(ArenaItemUtils::RangedWeaponIDs);
	return std::find(rangedWeaponsBegin, rangedWeaponsEnd, weaponID) != rangedWeaponsEnd;
}

int ArenaItemUtils::getArmorRating(const ItemDefinition &itemDef, const ExeData &exeData)
{
	if (itemDef.type == ItemType::Armor)
	{
		int rating = 15;
		if (itemDef.armor.materialType == ArenaArmorMaterialType::Chain)
		{
			rating = 30;
		}
		else if (itemDef.armor.materialType == ArenaArmorMaterialType::Plate)
		{
			rating = 45;
		}

		const int material = itemDef.armor.plateMaterialDefID;
		if (material == 1000)
		{
			return 45;
		}

		if ((material >= 0) && (material < static_cast<int>(std::size(exeData.equipment.materialBonuses))))
		{
			rating = 45 + exeData.equipment.materialBonuses[material];
			if (rating < 0)
			{
				rating = 0;
			}
			else if (rating > 255)
			{
				rating = 255;
			}
		}

		return rating;
	}

	if (itemDef.type == ItemType::Shield)
	{
		return itemDef.shield.armorClass;
	}

	if ((itemDef.type == ItemType::Accessory) && !itemDef.accessory.isAttributeEnhancing())
	{
		return itemDef.accessory.armorClass;
	}

	return 0;
}

int ArenaItemUtils::getLocationArmorRating(const ItemInventory &inventory, int location, const ExeData &exeData)
{
	int rating = 0;
	bool shieldAdded = false;
	bool accessoryAdded[4] = { false, false, false, false };
	for (int i = 0; i < inventory.getTotalSlotCount(); i++)
	{
		const ItemInstance &itemInst = inventory.getSlot(i);
		if (!itemInst.isEquipped || !itemInst.isValid())
		{
			continue;
		}

		const ItemDefinition &itemDef = ItemLibrary::getInstance().getDefinition(itemInst.defID);
		if ((itemDef.type == ItemType::Armor) && (itemDef.armor.typeID == location))
		{
			rating += ArenaItemUtils::getArmorRating(itemDef, exeData);
		}
		else if (!shieldAdded && (itemDef.type == ItemType::Shield) && ItemCondition::shieldCoversLocation(itemDef.shield.armorTypeID, location))
		{
			rating += ArenaItemUtils::getArmorRating(itemDef, exeData);
			shieldAdded = true;
		}
		else if ((itemDef.type == ItemType::Accessory) && !itemDef.accessory.isAttributeEnhancing())
		{
			if (itemDef.isArtifact)
			{
				// 1194:7BB1. Special jewelry artifacts (8Ah..8Ch) add their armor rating independently.
				rating += ArenaItemUtils::getArmorRating(itemDef, exeData);
			}
			else
			{
				const int typeID = itemDef.accessory.typeID;
				if ((typeID >= 0) && (typeID < 4) && !accessoryAdded[typeID])
				{
					rating += ArenaItemUtils::getArmorRating(itemDef, exeData);
					accessoryAdded[typeID] = true;
				}
			}
		}
	}

	return rating;
}

int ArenaItemUtils::getLocationArmorRating(const Player &player, int location, const ExeData &exeData)
{
	int rating = ArenaItemUtils::getLocationArmorRating(player.inventory, location, exeData);

	// 1194:7BB1. Special artifact armor bonuses: Chrysamere (85h) grants +15 while equipped;
	// fallback for older saves where 8Ah..8Ch artifacts were stored as Trinkets.
	if (player.artifactHeld && (player.artifactHeldStep >= 0) && (player.artifactHeldStep < static_cast<int>(std::size(exeData.quests.artifactPieces))))
	{
		const uint8_t piece = exeData.quests.artifactPieces[player.artifactHeldStep];
		for (int i = 0; i < player.inventory.getTotalSlotCount(); i++)
		{
			const ItemInstance &itemInst = player.inventory.getSlot(i);
			if (!itemInst.isEquipped || !itemInst.isValid())
			{
				continue;
			}

			const ItemDefinition &itemDef = ItemLibrary::getInstance().getDefinition(itemInst.defID);
			if (!itemDef.isArtifact)
			{
				continue;
			}

			if ((piece == 0x85) && (itemDef.type == ItemType::Weapon))
			{
				rating += 15;
				break;
			}

			if ((piece >= 0x8A) && (piece <= 0x8C) && (itemDef.type == ItemType::Trinket))
			{
				rating += exeData.quests.artifactArmorRatings[piece - 0x8A];
				break;
			}
		}
	}

	return rating;
}

int ArenaItemUtils::getLocationArmorClass(const Player &player, int location, const ExeData &exeData)
{
	// 1194:7719 (inventory.rs): 10 - (to100(AGI_MOD_4B) + armor) / 5, where AGI_MOD_4B = agi256 - 128 => agi100 - 50.
	const int armor = ArenaItemUtils::getLocationArmorRating(player, location, exeData);
	const int agilityMod = player.getAttributeCurrent(3) - 50;
	const int value = 10 - ((agilityMod + armor) / 5);
	return static_cast<int8_t>(static_cast<uint8_t>(value));
}

int ArenaItemUtils::getArmorClassMagicItemBasePrice(int materialID, const ExeData &exeData)
{
	const Span<const uint16_t> materialPriceMultipliers = exeData.equipment.armorClassItemMaterialPriceMultipliers;
	return materialPriceMultipliers[materialID] * 50;
}

int ArenaItemUtils::getAttributeEnhancementMagicItemBasePrice(int baseItemID, int attributeID, const ExeData &exeData)
{
	const Span<const uint16_t> attributeItemBasePrices = exeData.equipment.enhancementItemBasePrices;
	const Span<const uint16_t> attributeEnhancementPrices = exeData.equipment.enhancementItemAttributePrices;
	return attributeItemBasePrices[baseItemID] + attributeEnhancementPrices[attributeID];
}

ArenaArmorMaterialType ArenaItemUtils::getRandomArmorMaterialType(Random &random)
{
	return static_cast<ArenaArmorMaterialType>(random.next(ARMOR_MATERIAL_TYPE_COUNT));
}
