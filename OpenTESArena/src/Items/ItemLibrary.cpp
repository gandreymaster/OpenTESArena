#include <algorithm>
#include <cmath>
#include <cstring>

#include "ArenaItemUtils.h"
#include "ItemLibrary.h"
#include "../Assets/ExeData.h"

#include "components/debug/Debug.h"

void ItemLibrary::init(const ExeData &exeData)
{
	const Span<const std::string> accessoryNames = exeData.equipment.enhancementItemNames;
	const Span<const std::string> materialNames = exeData.equipment.materialNames;
	const Span<const std::string> attributeNames = exeData.equipment.enhancementItemAttributeNames;

	for (int i = 0; i < accessoryNames.getCount(); i++)
	{
		const ArenaAccessoryTypeID accessoryTypeID = static_cast<ArenaAccessoryTypeID>(i);

		for (ItemMaterialDefinitionID materialID = 3; materialID < materialNames.getCount(); materialID++) // The first 3 materials aren't used
		{
			ItemDefinition itemDef;
			itemDef.init(ItemType::Accessory);

			const std::string fullName = materialNames[materialID] + " " + accessoryNames[i];
			const int basePrice = ArenaItemUtils::getArmorClassMagicItemBasePrice(materialID, exeData);
			const int armorClass = ((materialID >= 0) && (materialID < static_cast<int>(std::size(exeData.equipment.materialBonuses))))
				? static_cast<int>(exeData.equipment.materialBonuses[materialID])
				: 0;
			itemDef.accessory.initArmor(fullName.c_str(), accessoryTypeID, accessoryNames[i].c_str(), materialID, basePrice, armorClass);

			this->itemDefs.emplace_back(std::move(itemDef));
		}

		for (PrimaryAttributeID attributeID = 0; attributeID < attributeNames.getCount(); attributeID++)
		{
			ItemDefinition itemDef;
			itemDef.init(ItemType::Accessory);

			const std::string fullName = accessoryNames[i] + " " + attributeNames[attributeID];
			const int basePrice = ArenaItemUtils::getAttributeEnhancementMagicItemBasePrice(i, attributeID, exeData);
			itemDef.accessory.initAttribute(fullName.c_str(), accessoryTypeID, accessoryNames[i].c_str(), -1, basePrice, attributeID);

			this->itemDefs.emplace_back(std::move(itemDef));
		}
	}

	constexpr double kgDivisor = ArenaItemUtils::KilogramsDivisor;
	constexpr int armorWithShieldsCount = 11;
	constexpr int armorWithoutShieldsCount = 7;
	const Span<const std::string> leatherArmorNames(exeData.equipment.leatherArmorNames, armorWithoutShieldsCount);
	const Span<const std::string> chainArmorNames(exeData.equipment.chainArmorNames, armorWithoutShieldsCount);
	const Span<const std::string> plateArmorNames(exeData.equipment.plateArmorNames, armorWithoutShieldsCount);
	const Span<const std::string> armorNames(exeData.equipment.armorNames, armorWithoutShieldsCount); // Requires an associated material.
	const Span<const uint16_t> leatherArmorWeights(exeData.equipment.leatherArmorWeights, armorWithoutShieldsCount);
	const Span<const uint16_t> chainArmorWeights(exeData.equipment.chainArmorWeights, armorWithoutShieldsCount);
	const Span<const uint16_t> plateArmorWeights(exeData.equipment.plateArmorWeights, armorWithoutShieldsCount);
	const Span<const uint8_t> leatherArmorBasePrices(exeData.equipment.leatherArmorBasePrices, armorWithoutShieldsCount);
	const Span<const uint8_t> chainArmorBasePrices(exeData.equipment.chainArmorBasePrices, armorWithoutShieldsCount);
	const Span<const uint8_t> plateArmorBasePrices(exeData.equipment.plateArmorBasePrices, armorWithoutShieldsCount);
	const Span<const uint8_t> leatherArmorClasses(exeData.equipment.leatherArmorQualities, armorWithoutShieldsCount);
	const Span<const uint8_t> chainArmorClasses(exeData.equipment.chainArmorQualities, armorWithoutShieldsCount);
	const Span<const uint8_t> plateArmorClasses(exeData.equipment.plateArmorQualities, armorWithoutShieldsCount);

	for (int i = 0; i < leatherArmorNames.getCount(); i++)
	{
		ItemDefinition itemDef;
		itemDef.init(ItemType::Armor);

		const std::string &leatherArmorName = leatherArmorNames[i];
		const ArenaArmorTypeID armorTypeID = static_cast<ArenaArmorTypeID>(i);
		const int weightOriginal = leatherArmorWeights[i];
		const double weightKg = static_cast<double>(weightOriginal) / kgDivisor;
		const int armorClass = leatherArmorClasses[i];
		const int basePrice = leatherArmorBasePrices[i];
		itemDef.armor.initLeather(leatherArmorName.c_str(), armorTypeID, weightKg, armorClass, basePrice);
		itemDef.armor.conditionCode = static_cast<uint16_t>(weightOriginal);

		this->itemDefs.emplace_back(std::move(itemDef));
	}

	for (int i = 0; i < chainArmorNames.getCount(); i++)
	{
		ItemDefinition itemDef;
		itemDef.init(ItemType::Armor);

		const std::string &chainArmorName = chainArmorNames[i];
		const ArenaArmorTypeID armorTypeID = static_cast<ArenaArmorTypeID>(i);
		const int weightOriginal = chainArmorWeights[i];
		const double weightKg = static_cast<double>(weightOriginal) / kgDivisor;
		const int armorClass = chainArmorClasses[i];
		const int basePrice = chainArmorBasePrices[i];
		itemDef.armor.initChain(chainArmorName.c_str(), armorTypeID, weightKg, armorClass, basePrice);
		itemDef.armor.conditionCode = static_cast<uint16_t>(weightOriginal);
		this->itemDefs.emplace_back(std::move(itemDef));
	}

	for (int i = 0; i < plateArmorNames.getCount(); i++)
	{
		ItemDefinition itemDef;
		itemDef.init(ItemType::Armor);

		const std::string &plateArmorName = plateArmorNames[i];
		const ArenaArmorTypeID armorTypeID = static_cast<ArenaArmorTypeID>(i);
		const int weightOriginal = plateArmorWeights[i];
		const double weightKg = static_cast<double>(weightOriginal) / kgDivisor;
		const int armorClass = plateArmorClasses[i];
		const int basePrice = plateArmorBasePrices[i];
		const ItemMaterialDefinitionID plateMaterialDefID = -1;
		itemDef.armor.initPlate(plateArmorName.c_str(), armorTypeID, weightKg, armorClass, basePrice, plateMaterialDefID);
		itemDef.armor.conditionCode = static_cast<uint16_t>(weightOriginal);
		this->itemDefs.emplace_back(std::move(itemDef));
	}

	/* @todo: These are for plate armor with a material. Commented out until those are ready.
	for (int i = 0; i < armorNames.getCount(); i++)
	{
		ItemDefinition itemDef;
		itemDef.init(ItemType::Armor);

		const int weightOriginal = plateArmorWeights[i];
		const double weightKg = static_cast<double>(weightOriginal) / kgDivisor;
		itemDef.armor.initPlate(armorNames[i].c_str(), weightKg, -1); // @todo: for loop over all materials
		this->itemDefs.emplace_back(std::move(itemDef));
	}*/

	const Span<const std::string> potionNames = exeData.equipment.potionNames;
	const Span<const uint16_t> potionGoldPrices = exeData.equipment.potionGoldPrices;
	const std::string &unidentifiedPotionName = exeData.equipment.unidentifiedPotionName;
	for (int i = 0; i < potionNames.getCount(); i++)
	{
		ItemDefinition itemDef;
		itemDef.init(ItemType::Consumable);

		const std::string &potionName = potionNames[i];
		const ArenaConsumableTypeID consumableTypeID = static_cast<ArenaConsumableTypeID>(i);
		const int potionGoldPrice = potionGoldPrices[i];
		const int potionSpellID = exeData.equipment.potionSpells[i];
		itemDef.consumable.init(potionName.c_str(), consumableTypeID, potionGoldPrice, unidentifiedPotionName.c_str(), potionSpellID);
		this->itemDefs.emplace_back(std::move(itemDef));
	}

	const Span<const std::string> mainQuestItemNames = exeData.quests.mainQuestItemNames;
	for (int i = 0; i < mainQuestItemNames.getCount(); i++)
	{
		ItemDefinition itemDef;
		itemDef.init(ItemType::Misc);

		const std::string &mainQuestItemName = mainQuestItemNames[i];
		const ArenaMiscTypeID miscTypeID = static_cast<ArenaMiscTypeID>(i);
		itemDef.misc.init(mainQuestItemName.c_str(), miscTypeID);
		this->itemDefs.emplace_back(std::move(itemDef));
	}

	constexpr int shieldCount = armorWithShieldsCount - armorWithoutShieldsCount;
	const Span<const std::string> shieldNames(exeData.equipment.armorNames + armorWithoutShieldsCount, shieldCount);
	const Span<const uint16_t> shieldWeights(exeData.equipment.plateArmorWeights + armorWithoutShieldsCount, shieldCount);
	const Span<const uint8_t> shieldBasePrices(exeData.equipment.plateArmorBasePrices + armorWithoutShieldsCount, shieldCount);
	const Span<const uint8_t> shieldArmorClasses(exeData.equipment.shieldArmorClasses, shieldCount);
	for (int i = 0; i < shieldNames.getCount(); i++)
	{
		ItemDefinition itemDef;
		itemDef.init(ItemType::Shield);

		const std::string &shieldName = shieldNames[i];
		const ArenaArmorTypeID armorTypeID = static_cast<ArenaArmorTypeID>(armorWithoutShieldsCount + i);
		const int weightOriginal = shieldWeights[i];
		const double weightKg = static_cast<double>(weightOriginal) / kgDivisor;
		const int armorClass = shieldArmorClasses[i];
		const int basePrice = shieldBasePrices[i];
		itemDef.shield.init(shieldName.c_str(), armorTypeID, weightKg, armorClass, basePrice);
		itemDef.shield.conditionCode = static_cast<uint16_t>(weightOriginal);
		this->itemDefs.emplace_back(std::move(itemDef));
	}

	const Span<const std::string> trinketNames = exeData.equipment.spellcastingItemNames;
	const Span<const std::string> attackSpellNames = exeData.equipment.spellcastingItemAttackSpellNames;
	const Span<const std::string> defensiveSpellNames = exeData.equipment.spellcastingItemDefensiveSpellNames;
	const Span<const std::string> miscSpellNames = exeData.equipment.spellcastingItemMiscSpellNames;
	const Span<const uint16_t> spellcastingItemBasePrices = exeData.equipment.spellcastingItemBasePrices;
	const Span<const uint8_t> spellcastingItemAttackSpellSpells = exeData.equipment.spellcastingItemAttackSpellSpells;
	const Span<const uint8_t> spellcastingItemDefensiveSpellSpells = exeData.equipment.spellcastingItemDefensiveSpellSpells;
	const Span<const uint8_t> spellcastingItemMiscSpellSpells = exeData.equipment.spellcastingItemMiscSpellSpells;
	const Span<const std::pair<uint8_t, uint8_t>> spellcastingItemChargeRanges = exeData.equipment.spellcastingItemChargeRanges;

	for (int i = 0; i < trinketNames.getCount(); i++)
	{
		const ArenaTrinketTypeID trinketTypeID = static_cast<ArenaTrinketTypeID>(i);
		const std::string &trinketUnidentifiedName = trinketNames[i];
		const int trinketBasePrice = spellcastingItemBasePrices[i]; // @todo verify
		const int defaultTrinketCharges = (i < spellcastingItemChargeRanges.getCount())
			? std::max(static_cast<int>(spellcastingItemChargeRanges[i].first), 1)
			: 1;

		for (int spellIndex = 0; spellIndex < attackSpellNames.getCount(); spellIndex++)
		{
			ItemDefinition itemDef;
			itemDef.init(ItemType::Trinket);

			const std::string fullName = trinketNames[i] + " " + attackSpellNames[spellIndex];
			itemDef.trinket.init(fullName.c_str(), trinketTypeID, trinketBasePrice, trinketUnidentifiedName.c_str(), spellcastingItemAttackSpellSpells[spellIndex]);
			itemDef.trinket.charges = defaultTrinketCharges;
			this->itemDefs.emplace_back(std::move(itemDef));
		}

		for (int spellIndex = 0; spellIndex < defensiveSpellNames.getCount(); spellIndex++)
		{
			ItemDefinition itemDef;
			itemDef.init(ItemType::Trinket);

			const std::string fullName = trinketNames[i] + " " + defensiveSpellNames[spellIndex];
			itemDef.trinket.init(fullName.c_str(), trinketTypeID, trinketBasePrice, trinketUnidentifiedName.c_str(), spellcastingItemDefensiveSpellSpells[spellIndex]);
			itemDef.trinket.charges = defaultTrinketCharges;
			this->itemDefs.emplace_back(std::move(itemDef));
		}

		for (int spellIndex = 0; spellIndex < miscSpellNames.getCount(); spellIndex++)
		{
			ItemDefinition itemDef;
			itemDef.init(ItemType::Trinket);

			const std::string fullName = trinketNames[i] + " " + miscSpellNames[spellIndex];
			itemDef.trinket.init(fullName.c_str(), trinketTypeID, trinketBasePrice, trinketUnidentifiedName.c_str(), spellcastingItemMiscSpellSpells[spellIndex]);
			itemDef.trinket.charges = defaultTrinketCharges;
			this->itemDefs.emplace_back(std::move(itemDef));
		}
	}

	const Span<const std::string> weaponNames = exeData.equipment.weaponNames;
	const Span<const uint16_t> weaponWeights = exeData.equipment.weaponWeights;
	const Span<const uint8_t> weaponBasePrices = exeData.equipment.weaponBasePrices;
	const Span<const std::pair<uint8_t, uint8_t>> weaponDamages = exeData.equipment.weaponDamages;
	const Span<const uint8_t> weaponHandednesses = exeData.equipment.weaponHandednesses;

	for (const int meleeWeaponID : ArenaItemUtils::MeleeWeaponIDs)
	{
		ItemDefinition itemDef;
		itemDef.init(ItemType::Weapon);

		const char *weaponName = weaponNames[meleeWeaponID].c_str();
		const ArenaWeaponTypeID weaponTypeID = static_cast<ArenaWeaponTypeID>(meleeWeaponID);
		const int weightOriginal = weaponWeights[meleeWeaponID];
		const double weightKg = static_cast<double>(weightOriginal) / kgDivisor;
		const int basePrice = weaponBasePrices[meleeWeaponID];
		const int damageMin = weaponDamages[meleeWeaponID].first;
		const int damageMax = weaponDamages[meleeWeaponID].second;
		const int handCount = weaponHandednesses[meleeWeaponID];
		const ItemMaterialDefinitionID materialDefID = -1; // @todo: for loop over all materials
		const WeaponAnimationDefinitionID weaponAnimDefID = meleeWeaponID;
		itemDef.weapon.initMelee(weaponName, weaponTypeID, weightKg, basePrice, damageMin, damageMax, handCount, materialDefID, weaponAnimDefID);
		itemDef.weapon.conditionCode = static_cast<uint16_t>(weightOriginal);

		this->itemDefs.emplace_back(std::move(itemDef));
	}

	for (const int rangedWeaponID : ArenaItemUtils::RangedWeaponIDs)
	{
		ItemDefinition itemDef;
		itemDef.init(ItemType::Weapon);

		const char *weaponName = weaponNames[rangedWeaponID].c_str();
		const ArenaWeaponTypeID weaponTypeID = static_cast<ArenaWeaponTypeID>(rangedWeaponID);
		const int weightOriginal = weaponWeights[rangedWeaponID];
		const double weightKg = static_cast<double>(weightOriginal) / kgDivisor;
		const int basePrice = weaponBasePrices[rangedWeaponID];
		const int damageMin = weaponDamages[rangedWeaponID].first;
		const int damageMax = weaponDamages[rangedWeaponID].second;
		const int handCount = weaponHandednesses[rangedWeaponID];
		const ItemMaterialDefinitionID materialDefID = -1; // @todo: for loop over all materials
		const WeaponAnimationDefinitionID weaponAnimDefID = rangedWeaponID;
		itemDef.weapon.initRanged(weaponName, weaponTypeID, weightKg, basePrice, damageMin, damageMax, materialDefID, weaponAnimDefID);
		itemDef.weapon.conditionCode = static_cast<uint16_t>(weightOriginal);

		this->itemDefs.emplace_back(std::move(itemDef));
	}

	// Used with loot containers. Player's gold is just a character sheet value.
	ItemDefinition goldItemDef;
	goldItemDef.init(ItemType::Gold);
	goldItemDef.gold.init(exeData.items.goldPiece.c_str(), exeData.items.bagOfGoldPieces.c_str());
	this->itemDefs.emplace_back(std::move(goldItemDef));

	this->baseDefinitionCount = static_cast<int>(this->itemDefs.size());
}

int ItemLibrary::getBaseCount() const
{
	return this->baseDefinitionCount;
}

ItemDefinitionID ItemLibrary::addDefinition(ItemDefinition &&itemDef)
{
	const ItemDefinitionID id = static_cast<ItemDefinitionID>(this->itemDefs.size());
	this->itemDefs.emplace_back(std::move(itemDef));
	return id;
}

ItemDefinitionID ItemLibrary::findOrAddDefinition(const ItemDefinition &itemDef)
{
	for (int i = this->baseDefinitionCount; i < static_cast<int>(this->itemDefs.size()); i++)
	{
		const ItemDefinition &existing = this->itemDefs[i];
		if ((existing.type != itemDef.type) ||
			(existing.isStackable != itemDef.isStackable) ||
			(existing.isEquippable != itemDef.isEquippable) ||
			(existing.isArtifact != itemDef.isArtifact))
		{
			continue;
		}

		if (itemDef.isArtifact)
		{
			if ((std::strcmp(existing.artifact.flavorText, itemDef.artifact.flavorText) != 0) ||
				(existing.artifact.provinceCount != itemDef.artifact.provinceCount))
			{
				continue;
			}
			const int provCount = std::clamp(itemDef.artifact.provinceCount, 0, 8);
			bool provsMatch = true;
			for (int pi = 0; pi < provCount; pi++)
			{
				if (existing.artifact.provinceDefIDs[pi] != itemDef.artifact.provinceDefIDs[pi])
				{
					provsMatch = false;
					break;
				}
			}
			if (!provsMatch)
			{
				continue;
			}
		}

		auto sameWeight = [](double a, double b) { return std::abs(a - b) <= 1e-6; };

		bool same = false;
		switch (itemDef.type)
		{
		case ItemType::Accessory:
			same = (std::strcmp(existing.accessory.name, itemDef.accessory.name) == 0) &&
				(existing.accessory.typeID == itemDef.accessory.typeID) &&
				(std::strcmp(existing.accessory.unidentifiedName, itemDef.accessory.unidentifiedName) == 0) &&
				(existing.accessory.materialDefID == itemDef.accessory.materialDefID) &&
				(existing.accessory.basePrice == itemDef.accessory.basePrice) &&
				(existing.accessory.attributeID == itemDef.accessory.attributeID) &&
				(existing.accessory.armorClass == itemDef.accessory.armorClass);
			break;
		case ItemType::Armor:
			same = (std::strcmp(existing.armor.name, itemDef.armor.name) == 0) &&
				(existing.armor.typeID == itemDef.armor.typeID) &&
				sameWeight(existing.armor.weight, itemDef.armor.weight) &&
				(existing.armor.materialType == itemDef.armor.materialType) &&
				(existing.armor.armorClass == itemDef.armor.armorClass) &&
				(existing.armor.basePrice == itemDef.armor.basePrice) &&
				(existing.armor.plateMaterialDefID == itemDef.armor.plateMaterialDefID) &&
				(existing.armor.conditionCode == itemDef.armor.conditionCode) &&
				(existing.armor.enchantAttribute == itemDef.armor.enchantAttribute) &&
				(existing.armor.enchantSpell == itemDef.armor.enchantSpell);
			break;
		case ItemType::Consumable:
			same = (std::strcmp(existing.consumable.name, itemDef.consumable.name) == 0) &&
				(existing.consumable.typeID == itemDef.consumable.typeID) &&
				(existing.consumable.basePrice == itemDef.consumable.basePrice) &&
				(std::strcmp(existing.consumable.unidentifiedName, itemDef.consumable.unidentifiedName) == 0) &&
				(existing.consumable.spellID == itemDef.consumable.spellID);
			break;
		case ItemType::Gold:
			same = (std::strcmp(existing.gold.nameSingular, itemDef.gold.nameSingular) == 0) &&
				(std::strcmp(existing.gold.namePlural, itemDef.gold.namePlural) == 0);
			break;
		case ItemType::Misc:
			same = (std::strcmp(existing.misc.name, itemDef.misc.name) == 0) &&
				(existing.misc.typeID == itemDef.misc.typeID);
			break;
		case ItemType::Shield:
			same = (std::strcmp(existing.shield.name, itemDef.shield.name) == 0) &&
				(existing.shield.armorTypeID == itemDef.shield.armorTypeID) &&
				sameWeight(existing.shield.weight, itemDef.shield.weight) &&
				(existing.shield.armorClass == itemDef.shield.armorClass) &&
				(existing.shield.basePrice == itemDef.shield.basePrice) &&
				(existing.shield.conditionCode == itemDef.shield.conditionCode) &&
				(existing.shield.enchantAttribute == itemDef.shield.enchantAttribute) &&
				(existing.shield.enchantSpell == itemDef.shield.enchantSpell) &&
				(existing.shield.materialIndex == itemDef.shield.materialIndex);
			break;
		case ItemType::Trinket:
			same = (std::strcmp(existing.trinket.name, itemDef.trinket.name) == 0) &&
				(existing.trinket.typeID == itemDef.trinket.typeID) &&
				(existing.trinket.basePrice == itemDef.trinket.basePrice) &&
				(std::strcmp(existing.trinket.unidentifiedName, itemDef.trinket.unidentifiedName) == 0) &&
				(existing.trinket.spellID == itemDef.trinket.spellID) &&
				(existing.trinket.charges == itemDef.trinket.charges);
			break;
		case ItemType::Weapon:
			same = (std::strcmp(existing.weapon.name, itemDef.weapon.name) == 0) &&
				(existing.weapon.typeID == itemDef.weapon.typeID) &&
				sameWeight(existing.weapon.weight, itemDef.weapon.weight) &&
				(existing.weapon.basePrice == itemDef.weapon.basePrice) &&
				(existing.weapon.damageMin == itemDef.weapon.damageMin) &&
				(existing.weapon.damageMax == itemDef.weapon.damageMax) &&
				(existing.weapon.handCount == itemDef.weapon.handCount) &&
				(existing.weapon.isRanged == itemDef.weapon.isRanged) &&
				(existing.weapon.materialDefID == itemDef.weapon.materialDefID) &&
				(existing.weapon.weaponAnimDefID == itemDef.weapon.weaponAnimDefID) &&
				(existing.weapon.conditionCode == itemDef.weapon.conditionCode) &&
				(existing.weapon.enchantAttribute == itemDef.weapon.enchantAttribute) &&
				(existing.weapon.enchantSpell == itemDef.weapon.enchantSpell);
			break;
		}

		if (same)
		{
			return i;
		}
	}

	ItemDefinition copy = itemDef;
	return this->addDefinition(std::move(copy));
}

int ItemLibrary::getCount() const
{
	return static_cast<int>(this->itemDefs.size());
}

const ItemDefinition &ItemLibrary::getDefinition(ItemDefinitionID id) const
{
	DebugAssertIndex(this->itemDefs, id);
	return this->itemDefs[id];
}

int ItemLibrary::getFirstDefinitionIndexIf(const ItemLibraryPredicate &predicate) const
{
	int index = -1;
	for (int i = 0; i < this->getCount(); i++)
	{
		if (predicate(this->getDefinition(i)))
		{
			index = i;
			break;
		}
	}

	return index;
}

std::vector<ItemDefinitionID> ItemLibrary::getDefinitionIDsIf(const ItemLibraryPredicate &predicate) const
{
	std::vector<ItemDefinitionID> ids;
	for (int i = 0; i < this->getCount(); i++)
	{
		if (predicate(this->getDefinition(i)))
		{
			ids.emplace_back(i);
		}
	}

	return ids;
}

const ItemDefinition &ItemLibrary::getGoldDefinition() const
{
	const ItemDefinition *itemDef = nullptr;
	for (int i = 0; i < this->getCount(); i++)
	{
		const ItemDefinition &curItemDef = this->itemDefs[i];
		if (curItemDef.type == ItemType::Gold)
		{
			itemDef = &curItemDef;
			break;
		}
	}

	DebugAssertMsg(itemDef != nullptr, "Couldn't find gold item definition.");
	return *itemDef;
}

ItemDefinitionID ItemLibrary::getGoldDefinitionID() const
{
	ItemDefinitionID itemDefID = -1;
	for (int i = 0; i < this->getCount(); i++)
	{
		const ItemDefinition &curItemDef = this->itemDefs[i];
		if (curItemDef.type == ItemType::Gold)
		{
			itemDefID = i;
			break;
		}
	}

	DebugAssertMsg(itemDefID != -1, "Couldn't find gold item definition ID.");
	return itemDefID;
}
