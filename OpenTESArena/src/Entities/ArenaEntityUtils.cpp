#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

#include "ArenaEntityUtils.h"
#include "../Assets/ArenaTypes.h"
#include "../Assets/BinaryAssetLibrary.h"
#include "../Assets/ExeData.h"
#include "../Assets/TextureManager.h"
#include "../Items/ItemDefinition.h"
#include "../Player/Player.h"
#include "../Voxels/VoxelUtils.h"
#include "../Sky/SkyGeneration.h"
#include "../Weather/WeatherDefinition.h"
#include "../World/ArenaLevelUtils.h"
#include "../WorldMap/ArenaLocationUtils.h"
#include "../WorldMap/ProvinceDefinition.h"
#include "../World/LevelDefinition.h"
#include "../World/LevelInfoDefinition.h"
#include "../World/MapDefinition.h"
#include "../World/TransitionDefinition.h"
#include "../Items/ItemInstance.h"
#include "../Items/ItemLibrary.h"
#include "../Math/ArenaMathUtils.h"
#include "../Math/Random.h"
#include "../Stats/CharacterClassLibrary.h"
#include "../Stats/PrimaryAttribute.h"
#include "../Time/ArenaClockUtils.h"
#include "../World/MapType.h"

namespace
{
	int GetCreatureGoldChance(uint32_t lootChance)
	{
		return lootChance & 0xFF;
	}

	int GetCreatureMagicItemChance(uint32_t lootChance)
	{
		return (lootChance >> 8) & 0xFF;
	}

	int GetCreatureNonMagicWeaponOrArmorChance(uint32_t lootChance)
	{
		return (lootChance >> 16) & 0xFF;
	}

	int GetCreatureMagicWeaponOrArmorChance(uint32_t lootChance)
	{
		return (lootChance >> 24) & 0xFF;
	}

	int LootRange(ArenaRandom &rng, int lo, int hi)
	{
		const int span = hi - lo;
		if (span <= 0)
		{
			return lo;
		}

		return lo + (rng.next() % span);
	}

	int LootSteps(const uint8_t *table, int count, int value)
	{
		int steps = 0;
		for (int i = 0; i < count; i++)
		{
			if (value < static_cast<int>(table[i]))
			{
				break;
			}

			steps++;
		}

		return steps;
	}

	void WriteLootName(char *dest, size_t size, const std::string &text)
	{
		size_t i = 0;
		for (; (i + 1 < size) && (i < text.size()); i++)
		{
			dest[i] = text[i];
		}

		dest[i] = '\0';
	}

	std::string LootMagicName(const std::string &baseName, int material, int enchant, bool weapon, const ExeData &exeData)
	{
		std::string name = baseName;
		if ((material >= 0) && (material < static_cast<int>(std::size(exeData.equipment.materialNames))))
		{
			name = exeData.equipment.materialNames[material] + " " + name;
		}

		const std::string *enchantNames = weapon ? exeData.equipment.weaponEnchantmentNames : exeData.equipment.armorEnchantmentNames;
		const int enchantCount = weapon ? static_cast<int>(std::size(exeData.equipment.weaponEnchantmentNames)) : static_cast<int>(std::size(exeData.equipment.armorEnchantmentNames));
		if ((enchant >= 0) && (enchant < enchantCount))
		{
			name += std::string(" of ") + enchantNames[enchant];
		}

		return name;
	}

	// 1194:EC67. Material, enchantment, or both. The item level for a corpse is 16.
	void RollLootMagicQuality(ArenaRandom &rng, int level, bool weapon, uint32_t &price, int &material, int &enchant, const ExeData &exeData)
	{
		material = -1;
		enchant = -1;
		const int roll = LootRange(rng, 1, 11);
		const int kind = LootSteps(exeData.equipment.enchantmentChances, 2, roll);
		const bool wantsMaterial = (kind != 1);
		const bool wantsEnchant = (kind != 0);

		if (wantsMaterial)
		{
			const int materialRoll = LootRange(rng, 1, 100);
			material = LootSteps(exeData.equipment.materialChances, 7, materialRoll);
			const uint32_t multiplier = exeData.equipment.materialPriceMultipliers[material];
			const uint32_t scaled = (multiplier * (price & 0xFFFF)) >> 2;
			price = (scaled == 0) ? 1u : scaled;
		}

		if (wantsEnchant)
		{
			const uint8_t *mins = weapon ? exeData.equipment.weaponEnchantmentQualities : exeData.equipment.armorEnchantmentQualities;
			const uint16_t *bonus = weapon ? exeData.equipment.weaponEnchantmentBonusPrices : exeData.equipment.armorEnchantmentBonusPrices;
			const int count = weapon ? static_cast<int>(std::size(exeData.equipment.weaponEnchantmentQualities)) : static_cast<int>(std::size(exeData.equipment.armorEnchantmentQualities));
			bool any = false;
			for (int i = 0; i < count; i++)
			{
				any = any || (mins[i] <= level);
			}

			if (!any)
			{
				return;
			}

			int picked = 0;
			do
			{
				picked = LootRange(rng, 0, count);
			} while (mins[picked] > level);

			enchant = picked;
			price += bonus[picked];
		}
	}

	bool CorpseClassCanUseMagicGear(bool weapon, int typeID)
	{
		const CharacterClassDefinition &wearer = CharacterClassLibrary::getInstance().getDefinition(0);
		if (weapon)
		{
			return wearer.isWeaponTypeAllowed(static_cast<ArenaWeaponTypeID>(typeID));
		}

		if (typeID >= 7)
		{
			return wearer.isShieldTypeAllowed(static_cast<ArenaArmorTypeID>(typeID));
		}

		return wearer.isArmorMaterialAllowed(ArenaArmorMaterialType::Plate);
	}

	int FindPlainGear(bool weapon, int typeID)
	{
		const ItemLibrary &library = ItemLibrary::getInstance();
		for (int id = 0; id < library.getCount(); id++)
		{
			const ItemDefinition &def = library.getDefinition(id);
			if (weapon && (def.type == ItemType::Weapon) && (def.weapon.typeID == typeID) && (def.weapon.materialDefID < 0) &&
				(def.weapon.enchantAttribute < 0) && (def.weapon.enchantSpell < 0))
			{
				return id;
			}

			if (!weapon && (typeID < 7) && (def.type == ItemType::Armor) && (def.armor.materialType == ArenaArmorMaterialType::Plate) &&
				(def.armor.typeID == typeID) && (def.armor.plateMaterialDefID < 0) && (def.armor.enchantAttribute < 0) && (def.armor.enchantSpell < 0))
			{
				return id;
			}

			if (!weapon && (typeID >= 7) && (def.type == ItemType::Shield) && (def.shield.armorTypeID == typeID) &&
				(def.shield.materialIndex < 0) && (def.shield.enchantAttribute < 0) && (def.shield.enchantSpell < 0))
			{
				return id;
			}
		}

		return -1;
	}

	int MagicItemCondition(uint16_t code, uint32_t templatePrice)
	{
		// 1194:F312. The condition word, then the template price when that is higher, capped at 50000.
		int health = ItemCondition::maxHealthFromCode(code);
		if (templatePrice > 50000)
		{
			return 50000;
		}

		const int price16 = static_cast<int>(static_cast<uint16_t>(templatePrice));
		if (price16 > health)
		{
			return price16;
		}

		return health;
	}
}

ArenaValidLootSlots::ArenaValidLootSlots()
{
	std::fill(std::begin(this->slots), std::end(this->slots), false);
}

ArenaEntitySpawnPoint::ArenaEntitySpawnPoint()
{
	this->x = 0;
	this->z = 0;
	this->tileIndex = 0;
}

ArenaEntitySpawnPoint::ArenaEntitySpawnPoint(int x, int z, uint16_t tileIndex)
{
	this->x = x;
	this->z = z;
	this->tileIndex = tileIndex;
}

ArenaEnemyEncounter::ArenaEnemyEncounter()
{
	this->count = 0;
	this->id = 0;
	this->level = 0;
}

int ArenaEntityUtils::getBaseSpeed(int speedAttribute)
{
	return ((((speedAttribute * 20) / 256) * 256) / 256) + 20;
}

int ArenaEntityUtils::getCreatureGold(int creatureLevel, uint32_t creatureLootChance, ArenaRandom &random)
{
	const int goldChance = GetCreatureGoldChance(creatureLootChance);

	const int firstRoll = 1 + random.next(100);
	if (firstRoll > goldChance)
	{
		return 0;
	}

	// The original game rolls a second time against the chance for gold (which would otherwise simply
	// function as a % chance of gold) and reverses the comparison the second time. This makes gold
	// unlikely on high-level creatures, who were probably supposed to have high chances of gold.
	const int secondRoll = random.next(101);
	if (secondRoll < goldChance)
	{
		return 0;
	}

	const int goldAmount = (1 + random.next(10)) * (creatureLevel + 1);
	return goldAmount;
}

bool ArenaEntityUtils::getCreatureHasMagicItem(int creatureLevel, uint32_t creatureLootChance, ArenaRandom &random)
{
	const bool isHighEnoughLevel = creatureLevel > 2;
	if (!isHighEnoughLevel)
	{
		return false;
	}

	const int itemChance = GetCreatureMagicItemChance(creatureLootChance);
	const int roll = 1 + random.next(100);
	return roll <= itemChance;
}

bool ArenaEntityUtils::getCreatureHasNonMagicWeaponOrArmor(uint32_t creatureLootChance, ArenaRandom &random)
{
	const int itemChance = GetCreatureNonMagicWeaponOrArmorChance(creatureLootChance);
	const int roll = 1 + random.next(100);
	return roll <= itemChance;
}

bool ArenaEntityUtils::getCreatureHasMagicWeaponOrArmor(int creatureLevel, uint32_t creatureLootChance, ArenaRandom &random)
{
	const bool isHighEnoughLevel = creatureLevel > 6;
	if (!isHighEnoughLevel)
	{
		return false;
	}

	const int itemChance = GetCreatureMagicWeaponOrArmorChance(creatureLootChance);
	const int roll = 1 + random.next(100);
	return roll <= itemChance;
}

int ArenaEntityUtils::rollCreatureMagicEquipment(const ExeData &exeData, ArenaRandom &random, int *outCondition)
{
	// 24FA:0150. Twenty tries. Each one forces item level 16, then a coin flip of magic weapon
	// (1194:E922) or magic plate (1194:E94E). The corpse's class byte is 0. A try that class
	// cannot use is dropped. The original does not keep the last failure.
	constexpr int itemLevel = 16;
	ItemLibrary &itemLibrary = ItemLibrary::getInstance();
	for (int attempt = 0; attempt < 20; attempt++)
	{
		const bool weapon = LootRange(random, 0, 2) != 0;
		const int typeCount = weapon ? 18 : 11;
		const uint8_t *mins = weapon ? exeData.equipment.weaponQualities : exeData.equipment.magicArmorMinLevels;
		bool typeAllowed = false;
		for (int i = 0; i < typeCount; i++)
		{
			typeAllowed = typeAllowed || (mins[i] <= itemLevel);
		}

		if (!typeAllowed)
		{
			continue;
		}

		int typeID = 0;
		do
		{
			typeID = LootRange(random, 0, typeCount);
		} while (mins[typeID] > itemLevel);

		uint32_t templatePrice = weapon ? exeData.equipment.weaponBasePrices[typeID] : exeData.equipment.plateArmorBasePrices[typeID];
		int material = -1;
		int enchant = -1;
		RollLootMagicQuality(random, itemLevel, weapon, templatePrice, material, enchant, exeData);
		if (!CorpseClassCanUseMagicGear(weapon, typeID))
		{
			continue;
		}

		const int baseID = FindPlainGear(weapon, typeID);
		if (baseID < 0)
		{
			continue;
		}

		ItemDefinition madeDef = itemLibrary.getDefinition(baseID);
		const std::string fullName = LootMagicName(madeDef.getDisplayNameWithoutQty(), material, enchant, weapon, exeData);
		uint32_t salePrice = (templatePrice * 3u) >> 2;
		if (salePrice == 0)
		{
			salePrice = 1;
		}

		uint16_t conditionCode = 0;
		if (weapon)
		{
			WriteLootName(madeDef.weapon.name, std::size(madeDef.weapon.name), fullName);
			madeDef.weapon.basePrice = static_cast<int>(salePrice);
			madeDef.weapon.materialDefID = (material < 0) ? 1000 : material;
			conditionCode = madeDef.weapon.conditionCode;
			if (material == 0)
			{
				madeDef.weapon.damageMax = std::max(madeDef.weapon.damageMin, madeDef.weapon.damageMax - 2);
			}
			else if (material > 0)
			{
				const int bonus = static_cast<int>(exeData.equipment.materialBonuses[material]) / 5;
				madeDef.weapon.damageMin += bonus;
				madeDef.weapon.damageMax += bonus;
				if (madeDef.weapon.damageMax < madeDef.weapon.damageMin)
				{
					madeDef.weapon.damageMax = madeDef.weapon.damageMin;
				}
			}
		}
		else if (madeDef.type == ItemType::Armor)
		{
			WriteLootName(madeDef.armor.name, std::size(madeDef.armor.name), fullName);
			madeDef.armor.basePrice = static_cast<int>(salePrice);
			madeDef.armor.plateMaterialDefID = (material >= 0) ? material : 1000;
			conditionCode = madeDef.armor.conditionCode;
		}
		else
		{
			WriteLootName(madeDef.shield.name, std::size(madeDef.shield.name), fullName);
			madeDef.shield.basePrice = static_cast<int>(salePrice);
			conditionCode = madeDef.shield.conditionCode;
			int shieldRating = exeData.equipment.shieldArmorClasses[typeID - 7];
			if (material >= 0)
			{
				shieldRating += exeData.equipment.materialBonuses[material];
				if (shieldRating > 0x2D)
				{
					shieldRating = 0x2D;
				}
			}

			if (shieldRating < 0)
			{
				shieldRating = 0;
			}

			madeDef.shield.armorClass = shieldRating;
			madeDef.shield.materialIndex = material;
		}

		int *enchantAttribute = nullptr;
		int *enchantSpell = nullptr;
		if (madeDef.type == ItemType::Weapon)
		{
			enchantAttribute = &madeDef.weapon.enchantAttribute;
			enchantSpell = &madeDef.weapon.enchantSpell;
		}
		else if (madeDef.type == ItemType::Armor)
		{
			enchantAttribute = &madeDef.armor.enchantAttribute;
			enchantSpell = &madeDef.armor.enchantSpell;
		}
		else if (madeDef.type == ItemType::Shield)
		{
			enchantAttribute = &madeDef.shield.enchantAttribute;
			enchantSpell = &madeDef.shield.enchantSpell;
		}

		if ((enchantAttribute != nullptr) && (enchant >= 0))
		{
			const uint8_t spellByte = (weapon ? exeData.equipment.weaponEnchantmentSpells : exeData.equipment.armorEnchantmentSpells)[enchant];
			if (spellByte == 0xFF)
			{
				if (enchant < PrimaryAttributes::COUNT)
				{
					*enchantAttribute = enchant;
				}
			}
			else if (spellByte != 0xC1)
			{
				*enchantSpell = spellByte;
			}
		}

		if (outCondition != nullptr)
		{
			*outCondition = MagicItemCondition(conditionCode, templatePrice);
		}

		return itemLibrary.addDefinition(std::move(madeDef));
	}

	return -1;
}

void ArenaEntityUtils::getHumanEnemyArmor(int classNumber, int level, const ExeData &exeData, ArenaRandom &random, Span<ArenaArmorTypeID> outArmorIDs, ArenaArmorMaterialType *outArmorMaterialType)
{
	DebugAssert(level >= 1);
	DebugAssert(outArmorIDs.getCount() == 7);

	constexpr int armorForbiddenID = 3;

	Span<const uint8_t> allowedArmors = exeData.charClasses.allowedArmors;
	if (allowedArmors[classNumber] == armorForbiddenID)
	{
		return;
	}

	ArenaArmorMaterialType armorMaterial = ArenaArmorMaterialType::Leather;
	int upgradeChance = 0;
	int classID = exeData.charClasses.classNumbersToIDs[classNumber];

	constexpr int warriorClassID = 16;
	constexpr int knightClassID = 17;

	// Warriors and Knights start at chain and can upgrade to plate.
	if ((classID == warriorClassID) || (classID == knightClassID))
	{
		armorMaterial = ArenaArmorMaterialType::Chain;
		upgradeChance = level * 10;
	}
	else
	{
		// These classes start at leather and can upgrade to chain.
		Span<const uint8_t> chainCapableClasses = exeData.entities.humanEnemyChainCapableClasses;

		const bool canUpgradeToChain = std::ranges::find(chainCapableClasses, classID) != chainCapableClasses.end();

		if (canUpgradeToChain)
		{
			upgradeChance = level * 10;
		}
	}

	// Off-by-one bonus chance as per original game only for classes eligible to upgrade armor material.
	if (upgradeChance > 0)
	{
		const int roll = random.next(100);
		if (roll <= upgradeChance)
		{
			armorMaterial = static_cast<ArenaArmorMaterialType>(static_cast<int>(armorMaterial) - 1);
		}
	}

	constexpr int dummyQualityThreshold = 1;
	for (int i = 0; i < 4; i++)
	{
		// The original executable has unreachable code to instead pick a magical or named plate material armor piece
		// if random.next(100) < 2. This also applies for the secondary slots below.
		outArmorIDs[i] = ArenaEntityUtils::pickNonMagicArmor(dummyQualityThreshold, armorMaterial, exeData.entities.humanEnemyPrimaryArmorSlots[i], exeData, random);
	}

	constexpr int minRequiredLevelForSecondaryArmor = 5;
	constexpr int secondaryArmorRequiredLevelStep = 5;
	int requiredLevel = minRequiredLevelForSecondaryArmor;
	for (int i = 0; i < 3; i++)
	{
		if (level < requiredLevel)
		{
			break;
		}

		outArmorIDs[i + 4] = ArenaEntityUtils::pickNonMagicArmor(dummyQualityThreshold, armorMaterial, exeData.entities.humanEnemySecondaryArmorSlots[i], exeData, random);
		requiredLevel += secondaryArmorRequiredLevelStep;
	}

	if (armorMaterial == ArenaArmorMaterialType::Leather)
	{
		*outArmorMaterialType = ArenaArmorMaterialType::Leather;
	}
	else if (armorMaterial == ArenaArmorMaterialType::Chain)
	{
		*outArmorMaterialType = ArenaArmorMaterialType::Chain;
	}
	else
	{
		*outArmorMaterialType = ArenaArmorMaterialType::Plate;
	}
}

void ArenaEntityUtils::getHumanEnemyWeapon(int classNumber, const ExeData &exeData, ArenaRandom &random, ArenaWeaponTypeID *outWeaponID)
{
	constexpr int archerID = 13;
	constexpr ArenaWeaponTypeID staffWeaponID = 0;
	constexpr ArenaWeaponTypeID longBowWeaponID = 17;
	constexpr int mageClassNumber = 0;

	ArenaWeaponTypeID weaponID = longBowWeaponID;
	Span<const int> allowedWeaponIndices = exeData.charClasses.allowedWeaponsIndices;
	Span<const std::vector<uint8_t>> allowedWeaponLists = exeData.charClasses.allowedWeaponsLists;

	while (true)
	{
		if (classNumber != archerID)
		{
			int allowedWeaponIndex = allowedWeaponIndices[classNumber];

			if (allowedWeaponIndex == -1)
			{
				weaponID = random.next(15) + 2;
			}
			else
			{
				const int allowedWeaponListSize = static_cast<int>(allowedWeaponLists[allowedWeaponIndex].size());
				const int allowedWeaponListRandomIndex = random.next(allowedWeaponListSize);
				weaponID = allowedWeaponLists[allowedWeaponIndex][allowedWeaponListRandomIndex];
			}
		}

		if (random.next(100) < 3)
		{
			// TODO: Pick magic/material weapon
		}
		else
		{
			constexpr int dummyQualityThreshold = 1;
			weaponID = ArenaEntityUtils::pickNonMagicWeapon(dummyQualityThreshold, weaponID, exeData, random);
		}

		// Non-mages reroll staffs.
		if (weaponID != staffWeaponID || classNumber == mageClassNumber)
		{
			break;
		}
	}

	*outWeaponID = weaponID;
}

void ArenaEntityUtils::getHumanEnemyShield(int classNumber, const ExeData &exeData, ArenaRandom &random, ArenaWeaponTypeID weaponID, ArenaArmorTypeID *outShieldID)
{
	ArenaArmorTypeID shieldID = -1;

	if (exeData.equipment.weaponHandednesses[weaponID] != 2)
	{
		Span<const int> allowedShieldsIndices = exeData.charClasses.allowedShieldsIndices;
		Span<const std::vector<uint8_t>> allowedShieldsLists = exeData.charClasses.allowedShieldsLists;

		const int allowedShieldsIndex = allowedShieldsIndices[classNumber];
		const int allowedShieldsListSize = static_cast<int>(allowedShieldsLists[allowedShieldsIndex].size());
		const bool classHasAllowedShields = allowedShieldsListSize > 0;
		if (classHasAllowedShields)
		{
			const int allowedShieldsListRandomIndex = random.next(allowedShieldsListSize);
			shieldID = allowedShieldsLists[allowedShieldsIndex][allowedShieldsListRandomIndex];

			// The original executable has unreachable code to instead pick a magical or named plate material armor piece
			// if random.next(100) < 2.
			constexpr int dummyQualityThreshold = 1;
			shieldID = ArenaEntityUtils::pickNonMagicArmor(dummyQualityThreshold, ArenaArmorMaterialType::Plate, shieldID, exeData, random);
		}
	}

	*outShieldID = shieldID;
}

ArenaArmorTypeID ArenaEntityUtils::pickNonMagicArmor(int itemQualityThreshold, ArenaArmorMaterialType baseMaterial, ArenaArmorTypeID specifiedItemID, const ExeData &exeData, ArenaRandom &random)
{
	constexpr ArenaArmorTypeID invalidArmorTypeID = -1;

	Span<const uint8_t> qualities;

	// Matches an original game bug where random armor generation always picks plate armor if no material is specified.
	if ((baseMaterial == ArenaArmorMaterialType::None) || (baseMaterial == ArenaArmorMaterialType::Plate))
	{
		qualities = exeData.equipment.plateArmorQualities;
	}
	else if (baseMaterial == ArenaArmorMaterialType::Chain)
	{
		qualities = exeData.equipment.chainArmorQualities;
	}
	else
	{
		qualities = exeData.equipment.leatherArmorQualities;
	}

	// If an armor ID is specified, the game forces the quality threshold to 20 and only does the quality check for the specified ID.
	if (specifiedItemID != invalidArmorTypeID)
	{
		itemQualityThreshold = 20;

		DebugAssertIndex(qualities, specifiedItemID);

		if (qualities[specifiedItemID] <= itemQualityThreshold)
		{
			return specifiedItemID;
		}

		return invalidArmorTypeID;
	}

	// Random generation starts from a random armor ID and scans upward until a valid item is found.
	const ArenaArmorTypeID initialItemID = random.next(11);

	for (ArenaArmorTypeID itemID = initialItemID; itemID < qualities.getCount(); itemID++)
	{
		if (qualities[itemID] <= itemQualityThreshold)
		{
			return itemID;
		}
	}

	return invalidArmorTypeID;
}

ArenaWeaponTypeID ArenaEntityUtils::pickNonMagicWeapon(int weaponQualityThreshold, ArenaWeaponTypeID specifiedItemID, const ExeData &exeData, ArenaRandom &random)
{
	DebugAssert(weaponQualityThreshold >= 1);
	constexpr int maximumWeaponQuality = 20;
	const Span<const uint8_t> weaponQualities = exeData.equipment.weaponQualities;
	const int weaponQualityCount = weaponQualities.getCount();

	for (int i = 0; i < weaponQualityCount; i++)
	{
		DebugAssert(weaponQualities[i] <= maximumWeaponQuality);
	}

	ArenaWeaponTypeID itemID = -1;
	do
	{
		if (specifiedItemID != -1)
		{
			itemID = specifiedItemID;
			weaponQualityThreshold = maximumWeaponQuality; // Breaks out of the loop
		}
		else
		{
			itemID = random.next(weaponQualityCount);
		}
	} while (weaponQualityThreshold < weaponQualities[itemID]);

	return itemID;
}

void ArenaEntityUtils::getCreatureNonMagicWeaponOrArmor(int creatureLevel, const ExeData &exeData, ArenaRandom &random, int *outWeaponOrArmorID,
	bool *outIsArmor, ArenaArmorMaterialType *outArmorMaterialType)
{
	// 24FA:01C4. A normal creature's class byte is 0, the first class. Up to 20 tries,
	// armor and weapon half each. Armor is plate. A try the class cannot use is dropped,
	// except the last one, which is kept anyway.
	const CharacterClassDefinition &wearer = CharacterClassLibrary::getInstance().getDefinition(0);
	int itemID = -1;
	bool isArmor = false;

	constexpr int itemCreationAttemptCount = 20;

	for (int attempt = 0; attempt < itemCreationAttemptCount; attempt++)
	{
		const bool lastTry = (attempt + 1) == itemCreationAttemptCount;
		const int itemQualityThreshold = ArenaEntityUtils::getCreatureItemQualityThreshold(creatureLevel);
		const bool shouldPickArmor = random.next(2) == 0;
		int pickedID = -1;

		if (shouldPickArmor)
		{
			constexpr ArenaArmorMaterialType baseMaterial = ArenaArmorMaterialType::None;
			constexpr ArenaArmorTypeID specifiedArmorID = -1;
			pickedID = ArenaEntityUtils::pickNonMagicArmor(itemQualityThreshold, baseMaterial, specifiedArmorID, exeData, random);
		}
		else
		{
			constexpr ArenaWeaponTypeID specifiedWeaponID = -1;
			pickedID = ArenaEntityUtils::pickNonMagicWeapon(itemQualityThreshold, specifiedWeaponID, exeData, random);
		}

		if (pickedID < 0)
		{
			continue;
		}

		bool classCanUse = false;
		if (shouldPickArmor)
		{
			constexpr int firstShieldTypeID = 7;
			if (pickedID >= firstShieldTypeID)
			{
				classCanUse = wearer.isShieldTypeAllowed(pickedID);
			}
			else
			{
				classCanUse = wearer.isArmorMaterialAllowed(ArenaArmorMaterialType::Plate);
			}
		}
		else
		{
			classCanUse = wearer.isWeaponTypeAllowed(pickedID);
		}

		if (classCanUse || lastTry)
		{
			itemID = pickedID;
			isArmor = shouldPickArmor;
			break;
		}
	}

	*outWeaponOrArmorID = itemID;
	*outIsArmor = isArmor;
	*outArmorMaterialType = ArenaArmorMaterialType::Plate;
}

int ArenaEntityUtils::getCreatureNonMagicWeaponOrArmorCondition(int maxCondition, const ExeData &exeData, ArenaRandom &random)
{
	const Span<const uint8_t> itemConditionChances = exeData.equipment.creatureItemConditionChances;
	const Span<const uint8_t> itemConditionPercentages = exeData.equipment.creatureItemConditionPercentages;

	int roll = random.next(7);
	int condition = maxCondition;
	for (int i = 0; i < static_cast<int>(std::size(itemConditionChances)); i++)
	{
		if (itemConditionChances[i] >= roll)
		{
			DebugAssertIndex(itemConditionPercentages, i);
			const uint8_t conditionPercent = itemConditionPercentages[i];
			condition = std::max((maxCondition / 100) * conditionPercent, 1);
			break;
		}
	}

	return condition;
}

void ArenaEntityUtils::getCreatureMagicItem(int creatureLevel, const ExeData &exeData, ArenaRandom &random, int *outItemID, bool *outIsPotion,
	ItemMaterialDefinitionID *outMaterialID, PrimaryAttributeID *outAttributeID, SpellID *outSpellID)
{
	int itemID = -1;
	ItemMaterialDefinitionID materialID = -1;
	PrimaryAttributeID attributeID = -1;
	SpellID spellID = -1;
	bool isPotion;

	if (random.nextBool())
	{
		isPotion = true;
		itemID = ArenaEntityUtils::pickPotion(random);
	}
	else
	{
		isPotion = false;
		const int qualityThreshold = ArenaEntityUtils::getCreatureItemQualityThreshold(creatureLevel);
		ArenaEntityUtils::pickMagicAccessoryOrTrinket(-1, qualityThreshold, exeData, random, &itemID, &materialID, &attributeID, &spellID);
	}

	*outMaterialID = materialID;
	*outItemID = itemID;
	*outAttributeID = attributeID;
	*outIsPotion = isPotion;
	*outSpellID = spellID;
}

int ArenaEntityUtils::pickPotion(ArenaRandom &random)
{
	const int numberOfPotionTypes = 15;
	return random.next(numberOfPotionTypes);
}

void ArenaEntityUtils::pickMagicAccessoryOrTrinket(int specifiedItemID, int qualityThreshold, const ExeData &exeData, ArenaRandom &random, int *outItemID,
	ItemMaterialDefinitionID *outMaterialID, PrimaryAttributeID *outAttributeID, SpellID *outSpellID)
{
	int itemID = -1;
	ItemMaterialDefinitionID materialID = -1;
	PrimaryAttributeID attributeID = -1;
	SpellID spellID = -1;

	const int type = random.next(3);
	if (type == 0)
	{
		ArenaEntityUtils::pickSpellCastingItem(-1, qualityThreshold, exeData, random, &itemID, &spellID);
	}
	else if (type == 1)
	{
		ArenaEntityUtils::pickAttributeEnhancementItem(specifiedItemID, qualityThreshold, exeData, random, &itemID, &attributeID);
	}
	else
	{
		ArenaEntityUtils::pickArmorClassItem(specifiedItemID, exeData, random, &itemID, &materialID);
	}

	*outItemID = itemID;
	*outMaterialID = materialID;
	*outAttributeID = attributeID;
	*outSpellID = spellID;
}

void ArenaEntityUtils::pickSpellCastingItem(int specifiedItemID, int qualityThreshold, const ExeData &exeData, ArenaRandom &random, int *outItemID, SpellID *outSpellID)
{
	const Span<const uint8_t> spellcastingBaseItemChances = exeData.equipment.spellcastingItemCumulativeChances;
	const Span<const uint8_t> spellcastingItemAttackSpellQualities = exeData.equipment.spellcastingItemAttackSpellQualities;
	const Span<const uint8_t> spellcastingItemAttackSpellSpells = exeData.equipment.spellcastingItemAttackSpellSpells;
	const Span<const uint8_t> spellcastingItemDefensiveSpellQualities = exeData.equipment.spellcastingItemDefensiveSpellQualities;
	const Span<const uint8_t> spellcastingItemDefensiveSpellSpells = exeData.equipment.spellcastingItemDefensiveSpellSpells;
	const Span<const uint8_t> spellcastingItemMiscSpellQualities = exeData.equipment.spellcastingItemMiscSpellQualities;
	const Span<const uint8_t> spellcastingItemMiscSpellSpells = exeData.equipment.spellcastingItemMiscSpellSpells;

	int itemID = -1;
	SpellID spellID = -1;

	if (specifiedItemID != -1)
	{
		itemID = specifiedItemID;
	}
	else
	{
		int roll = random.next(100);
		for (itemID = 0; spellcastingBaseItemChances[itemID] <= roll; itemID++)
		{
			DebugAssertIndex(spellcastingBaseItemChances, itemID);
		}
	}

	const int spellType = random.next(3);
	if (spellType == 0)
	{
		const int spellcastingItemAttackSpellQualitiesCount = static_cast<int>(std::size(spellcastingItemAttackSpellQualities));
		bool validSpellExists = false;
		for (int i = 0; i < spellcastingItemAttackSpellQualitiesCount; i++)
		{
			if (spellcastingItemAttackSpellQualities[i] <= qualityThreshold)
			{
				validSpellExists = true;
				break;
			}
		}
		DebugAssert(validSpellExists);

		int spellIDIndex;
		do
		{
			spellIDIndex = random.next(spellcastingItemAttackSpellQualitiesCount);
		} while (qualityThreshold < (spellcastingItemAttackSpellQualities[spellIDIndex]));

		spellID = spellcastingItemAttackSpellSpells[spellIDIndex];
	}
	else if (spellType == 1)
	{
		const int spellcastingItemDefensiveSpellQualitiesCount = static_cast<int>(std::size(spellcastingItemDefensiveSpellQualities));
		bool validSpellExists = false;
		for (int i = 0; i < spellcastingItemDefensiveSpellQualitiesCount; i++)
		{
			if (spellcastingItemDefensiveSpellQualities[i] <= qualityThreshold)
			{
				validSpellExists = true;
				break;
			}
		}
		DebugAssert(validSpellExists);

		int spellIDIndex;
		do
		{
			spellIDIndex = random.next(spellcastingItemDefensiveSpellQualitiesCount);
		} while (qualityThreshold < (spellcastingItemDefensiveSpellQualities[spellIDIndex]));

		spellID = spellcastingItemDefensiveSpellSpells[spellIDIndex];
	}
	else
	{
		const int spellcastingItemMiscSpellQualitiesCount = static_cast<int>(std::size(spellcastingItemMiscSpellQualities));
		bool validSpellExists = false;
		for (int i = 0; i < spellcastingItemMiscSpellQualitiesCount; i++)
		{
			if (spellcastingItemMiscSpellQualities[i] <= qualityThreshold)
			{
				validSpellExists = true;
				break;
			}
		}
		DebugAssert(validSpellExists);

		int spellIDIndex;
		do
		{
			spellIDIndex = random.next(spellcastingItemMiscSpellQualitiesCount);
		} while (qualityThreshold < (spellcastingItemMiscSpellQualities[spellIDIndex]));

		spellID = spellcastingItemMiscSpellSpells[spellIDIndex];
	}

	*outItemID = itemID;
	*outSpellID = spellID;
}

void ArenaEntityUtils::pickAttributeEnhancementItem(int specifiedItemID, int quality, const ExeData &exeData, ArenaRandom &random, int *outItemID, PrimaryAttributeID *outAttributeID)
{
	const Span<const uint8_t> enhancementBaseItemChances = exeData.equipment.enhancementItemCumulativeChances;
	int itemID = -1;
	PrimaryAttributeID attributeID = -1;
	const int attributeCount = 8;

	if (quality > 6)
	{
		if (specifiedItemID != -1)
		{
			itemID = specifiedItemID;
		}
		else
		{
			const int roll = random.next(100);
			for (itemID = 0; enhancementBaseItemChances[itemID] <= roll; itemID++)
			{
				DebugAssertIndex(enhancementBaseItemChances, itemID);
			}
		}

		attributeID = random.next(attributeCount);
	}

	*outAttributeID = attributeID;
	*outItemID = itemID;
}

void ArenaEntityUtils::pickArmorClassItem(int specifiedItemID, const ExeData &exeData, ArenaRandom &random, int *outItemID, ItemMaterialDefinitionID *outMaterialID)
{
	const Span<const uint8_t> armorClassItemMaterialChances = exeData.equipment.armorClassItemMaterialChances;
	const int numberOfItemIDs = 4;

	int itemID = -1;
	if (specifiedItemID != -1)
	{
		itemID = specifiedItemID;
	}
	else
	{
		itemID = random.next(numberOfItemIDs);
	}

	int roll = random.next(24) + 76;
	ItemMaterialDefinitionID material = 0;
	for (material = 0; armorClassItemMaterialChances[material] <= roll; material++)
	{
		DebugAssertIndex(armorClassItemMaterialChances, material);
	}

	*outMaterialID = material + 3; // The first 3 materials aren't used
	*outItemID = itemID;
}

int ArenaEntityUtils::getCreatureItemQualityThreshold(int creatureLevel)
{
	return creatureLevel + 1;
}

int ArenaEntityUtils::getHumanEnemyGold(CharacterClassDefinitionID charClassDefID, const ExeData &exeData, ArenaRandom &random)
{
	// 24FA:004D. Thief bit 0x80, spellcaster bit 0x20, otherwise the middle chance.
	DebugAssertIndex(exeData.charClasses.classNumbersToIDs, charClassDefID);
	const uint8_t classByte = exeData.charClasses.classNumbersToIDs[charClassDefID];
	int goldChanceIndex = 1;
	if ((classByte & 0x80) != 0)
	{
		goldChanceIndex = 0;
	}
	else if ((classByte & 0x20) != 0)
	{
		goldChanceIndex = 2;
	}

	const Span<const uint8_t> goldChances = exeData.entities.humanEnemyGoldChances;
	DebugAssertIndex(goldChances, goldChanceIndex);
	const int goldChance = goldChances[goldChanceIndex];
	const int roll = 1 + random.next(100);
	if (roll > goldChance)
	{
		return 0;
	}

	const int goldAmount = 1 + random.next(50);
	return goldAmount;
}

int ArenaEntityUtils::getHumanEnemyExperience(int level, CharacterClassDefinitionID charClassDefID, const ExeData &exeData)
{
	// 1194:399A. The raw class byte picks the multiplier: 0..5, 6..11, otherwise the last.
	// Spellcaster and thief bits put those classes in the last group. Both products stay in 16 bits.
	DebugAssert(level >= 0);
	DebugAssertIndex(exeData.charClasses.classNumbersToIDs, charClassDefID);
	const uint8_t classByte = exeData.charClasses.classNumbersToIDs[charClassDefID];
	int group = 2;
	if (classByte <= 5)
	{
		group = 0;
	}
	else if (classByte <= 11)
	{
		group = 1;
	}

	const Span<const uint8_t> humanoidExpMultipliers = exeData.entities.humanEnemyExpMultipliers;
	DebugAssertIndex(humanoidExpMultipliers, group);
	const uint16_t levelByte = static_cast<uint16_t>(level);
	const uint16_t squared = static_cast<uint16_t>(levelByte * levelByte);
	const uint16_t experience = static_cast<uint16_t>(squared * humanoidExpMultipliers[group]);
	return experience;
}

int ArenaEntityUtils::getLootValuesIndex(ArenaInteriorType interiorType)
{
	switch (interiorType)
	{
	case ArenaInteriorType::House:
		return ArenaEntityUtils::LOOT_VALUES_INDEX_HOUSE;
	case ArenaInteriorType::Palace:
		return ArenaEntityUtils::LOOT_VALUES_INDEX_PALACE;
	case ArenaInteriorType::Noble:
		return ArenaEntityUtils::LOOT_VALUES_INDEX_NOBLE;
	case ArenaInteriorType::Dungeon:
		return ArenaEntityUtils::LOOT_VALUES_INDEX_DUNGEON;
	case ArenaInteriorType::Crypt:
	case ArenaInteriorType::Tower:
		return ArenaEntityUtils::LOOT_VALUES_INDEX_CRYPT;
	default:
		return 0;
	}
}

ArenaValidLootSlots ArenaEntityUtils::getPopulatedLootSlots(int lootValuesIndex, const ExeData &exeData, ArenaRandom &random)
{
	ArenaValidLootSlots lootSlots;

	for (int i = 0; i < ArenaValidLootSlots::COUNT; i++)
	{
		const int lootChanceIndex = (lootValuesIndex * 4) + i;
		DebugAssertIndex(exeData.items.lootChances, lootChanceIndex);
		const uint8_t lootChance = exeData.items.lootChances[lootChanceIndex];

		const int roll = random.next(100) + 1;
		lootSlots.slots[i] = roll <= lootChance;
	}

	return lootSlots;
}

int ArenaEntityUtils::getLootGoldAmount(int lootValuesIndex, const ExeData &exeData, ArenaRandom &random, ArenaCityType cityType, int levelIndex)
{
	int goldAmount = 0;

	switch (lootValuesIndex)
	{
	case ArenaEntityUtils::LOOT_VALUES_INDEX_HOUSE:
	{
		goldAmount = random.next(9) + 2;
		if (cityType == ArenaCityType::Village)
		{
			goldAmount /= 2;
		}
		else
		{
			goldAmount *= 2;
		}

		break;
	}
	case ArenaEntityUtils::LOOT_VALUES_INDEX_PALACE:
	{
		const int cityTypeIndex = static_cast<int>(cityType);
		DebugAssertIndex(exeData.items.palaceGoldValues, cityTypeIndex);
		goldAmount = exeData.items.palaceGoldValues[cityTypeIndex];
		break;
	}
	case ArenaEntityUtils::LOOT_VALUES_INDEX_NOBLE:
	{
		goldAmount = random.next(9) + 2;
		if (cityType == ArenaCityType::Village)
		{
			goldAmount /= 2;
		}
		else
		{
			goldAmount *= 2;
		}

		goldAmount *= 10;
		break;
	}
	case ArenaEntityUtils::LOOT_VALUES_INDEX_DUNGEON:
	case ArenaEntityUtils::LOOT_VALUES_INDEX_CRYPT: // and TOWER
		goldAmount = (levelIndex * levelIndex) + (random.next(100) + 1);
		break;
	default:
		break;
	}

	return goldAmount;
}

void ArenaEntityUtils::getLootMagicItem(int lootValuesIndex, ArenaCityType cityType, int levelIndex, const ExeData &exeData, ArenaRandom &random,
	int *outItemID, bool *outIsPotion, ItemMaterialDefinitionID *outMaterialID, PrimaryAttributeID *outAttributeID, SpellID *outSpellID)
{
	int itemID = -1;
	ItemMaterialDefinitionID materialID = -1;
	PrimaryAttributeID attributeID = -1;
	bool isPotion;
	SpellID spellID = -1;

	if (random.nextBool())
	{
		isPotion = true;
		itemID = ArenaEntityUtils::pickPotion(random);
	}
	else
	{
		isPotion = false;

		const int qualityThreshold = ArenaEntityUtils::getLootItemQualityThreshold(lootValuesIndex, random, cityType, levelIndex);
		if (qualityThreshold >= 3)
		{
			ArenaEntityUtils::pickMagicAccessoryOrTrinket(-1, qualityThreshold, exeData, random, &itemID, &materialID, &attributeID, &spellID);
		}
	}

	*outItemID = itemID;
	*outMaterialID = materialID;
	*outAttributeID = attributeID;
	*outIsPotion = isPotion;
	*outSpellID = spellID;
}

int ArenaEntityUtils::getLootItemQualityThreshold(int lootValuesIndex, ArenaRandom &random, ArenaCityType cityType, int levelIndex)
{
	int itemQualityThreshold = 0;
	switch (lootValuesIndex)
	{
	case ArenaEntityUtils::LOOT_VALUES_INDEX_HOUSE:
		itemQualityThreshold = random.next(5) + 1;
		break;
	case ArenaEntityUtils::LOOT_VALUES_INDEX_PALACE:
		if (cityType == ArenaCityType::CityState)
		{
			itemQualityThreshold = 16;
		}
		else if (cityType == ArenaCityType::Town)
		{
			itemQualityThreshold = 14;
		}
		else
		{
			itemQualityThreshold = 12;
		}
		break;
	case ArenaEntityUtils::LOOT_VALUES_INDEX_NOBLE:
		itemQualityThreshold = random.next(9) + 2;
		break;
	case ArenaEntityUtils::LOOT_VALUES_INDEX_DUNGEON:
		itemQualityThreshold = 5 * (levelIndex + 1);
		break;
	case ArenaEntityUtils::LOOT_VALUES_INDEX_CRYPT: // and TOWER
		itemQualityThreshold = 3 * levelIndex;
		break;
	default:
		break;
	}

	return itemQualityThreshold;
}

void ArenaEntityUtils::getLootNonMagicWeaponOrArmor(const ExeData &exeData, ArenaRandom &random, int *outWeaponOrArmorID, bool *outIsArmor,
	ArenaArmorMaterialType *outArmorMaterialType)
{
	int itemID = -1;
	bool isArmor = false;

	// The original game gets itemQualityThreshold with GetLootItemQualityThreshold but then overwrites it with 16
	const int itemQualityThreshold = 16;
	const bool shouldPickArmor = random.nextBool();

	if (shouldPickArmor)
	{
		constexpr ArenaArmorMaterialType baseMaterial = ArenaArmorMaterialType::None;
		constexpr ArenaArmorTypeID specifiedArmorID = -1;
		itemID = ArenaEntityUtils::pickNonMagicArmor(itemQualityThreshold, baseMaterial, specifiedArmorID, exeData, random);
	}
	else
	{
		constexpr ArenaWeaponTypeID specifiedWeaponID = -1;
		itemID = ArenaEntityUtils::pickNonMagicWeapon(itemQualityThreshold, specifiedWeaponID, exeData, random);
	}

	if (itemID >= 0)
	{
		isArmor = shouldPickArmor;
	}

	*outWeaponOrArmorID = itemID;
	*outIsArmor = isArmor;
	*outArmorMaterialType = ArenaArmorMaterialType::Plate;
}

int ArenaEntityUtils::getLootNonMagicWeaponOrArmorCondition(int lootValuesIndex, const ExeData &exeData, ArenaRandom &random, int itemMaxHealth)
{
	const Span<const uint8_t> itemConditionPercentages = exeData.equipment.lootItemConditionPercentages;
	const Span<const uint8_t> itemConditionUsesFavorablePercentages = exeData.equipment.lootItemConditionUsesFavorablePercentages;

	DebugAssertIndex(itemConditionUsesFavorablePercentages, lootValuesIndex);
	const uint8_t itemConditionUsesFavorablePercentage = itemConditionUsesFavorablePercentages[lootValuesIndex];

	int lootConditionsIndex;
	if (itemConditionUsesFavorablePercentage != 0)
	{
		lootConditionsIndex = random.next(3) + 1;
		if (lootConditionsIndex == 3)
		{
			lootConditionsIndex = 2;
		}
	}
	else
	{
		lootConditionsIndex = random.next(3);
	}

	DebugAssertIndex(itemConditionPercentages, lootConditionsIndex);
	int condition = itemConditionPercentages[lootConditionsIndex] * itemMaxHealth / 100;
	if (condition == 0)
	{
		condition = 1;
	}

	return condition;
}

std::string ArenaEntityUtils::getArmorNameFromItemID(int itemID, const ExeData &exeData)
{
	// Currently this is just for armor in loot or on creatures, which is always plate.
	DebugAssertIndex(exeData.equipment.plateArmorNames, itemID);
	const std::string name = exeData.equipment.plateArmorNames[itemID];
	return name;
}

std::string ArenaEntityUtils::getWeaponNameFromItemID(int itemID, const ExeData &exeData)
{
	DebugAssertIndex(exeData.equipment.weaponNames, itemID);
	return exeData.equipment.weaponNames[itemID];
}

bool ArenaEntityUtils::doGuardsAppearForViolence(int playerLevel, ArenaRandom &random)
{
	const int chance = std::max((playerLevel * -10) + 100, 50);
	return random.next(100) < chance;
}

bool ArenaEntityUtils::doGuardsAppearForTheft(int chance, ArenaRandom &random)
{
	return random.next(100) < (100 - chance);
}

int ArenaEntityUtils::getGuardType(const ExeData &exeData, ArenaRandom &random)
{
	Span<const uint8_t> guardTypeChances = exeData.entities.guardTypeChances;

	const int roll = random.next(100);

	int guardType = 0;
	while (guardTypeChances[guardType] < roll)
	{
		guardType++;
		DebugAssertIndex(exeData.entities.guardTypeChances, guardType);
	}

	return guardType;
}

int ArenaEntityUtils::getGuardLevel(ArenaCityType cityType, int tierBonus, const ExeData &exeData, ArenaRandom &random)
{
	const int cityTypeIndex = static_cast<int>(cityType);
	DebugAssertIndex(exeData.entities.guardLevelMinimums, cityTypeIndex);
	const int minimumLevel = exeData.entities.guardLevelMinimums[cityTypeIndex] + tierBonus;
	return random.next(3) + minimumLevel;
}

int ArenaEntityUtils::getNumberOfGuardsToSpawn(ArenaRandom &random)
{
	return random.next(3) + 1;
}

void ArenaEntityUtils::getGuardArmor(int guardType, const ExeData &exeData, ArenaRandom &random, Span<ArenaArmorTypeID> outArmorIDs, ArenaArmorMaterialType *outArmorMaterialType)
{
	DebugAssert(outArmorIDs.getCount() == 4);

	const ArenaArmorMaterialType guardMaterialType = static_cast<ArenaArmorMaterialType>(guardType);
	const Span<const uint8_t> guardArmorIDs = exeData.entities.guardArmorIDs;
	for (int i = 0; i < outArmorIDs.getCount(); i++)
	{
		constexpr int dummyQualityThreshold = 1;
		outArmorIDs[i] = ArenaEntityUtils::pickNonMagicArmor(dummyQualityThreshold, guardMaterialType, guardArmorIDs[i], exeData, random);
	}

	if (guardMaterialType == ArenaArmorMaterialType::Leather)
	{
		*outArmorMaterialType = ArenaArmorMaterialType::Leather;
	}
	else if (guardMaterialType == ArenaArmorMaterialType::Chain)
	{
		*outArmorMaterialType = ArenaArmorMaterialType::Chain;
	}
	else
	{
		*outArmorMaterialType = ArenaArmorMaterialType::Plate;
	}
}

ArenaWeaponTypeID ArenaEntityUtils::getGuardWeapon(const ExeData &exeData, ArenaRandom &random)
{
	constexpr int dummyQualityThreshold = 1;
	constexpr ArenaWeaponTypeID longSwordID = 5;
	return ArenaEntityUtils::pickNonMagicWeapon(dummyQualityThreshold, longSwordID, exeData, random);
}

ArenaArmorTypeID ArenaEntityUtils::getGuardShield(int guardType, const ExeData &exeData, ArenaRandom &random)
{
	constexpr int dummyQualityThreshold = 1;
	const Span<const uint8_t> guardShieldIDs = exeData.entities.guardShieldIDs;
	return ArenaEntityUtils::pickNonMagicArmor(dummyQualityThreshold, ArenaArmorMaterialType::Plate, guardShieldIDs[guardType], exeData, random);
}

bool ArenaEntityUtils::isEnemyEncounterAllowedOnMinuteChanged(ArenaEnvironmentType environmentType, bool areCitizensPresent,
	bool isPlayerCamping, bool isPlayerOnRaisedPlatform)
{
	if (isPlayerOnRaisedPlatform)
	{
		return false;
	}

	if (environmentType == ArenaEnvironmentType::City)
	{
		return !areCitizensPresent; // During night
	}

	if (environmentType != ArenaEnvironmentType::Wilderness)
	{
		return (!isPlayerCamping || environmentType == ArenaEnvironmentType::BuildingInterior);
	}

	return false;
}

bool ArenaEntityUtils::isEnemyEncounterAllowedOnHourChanged(ArenaEnvironmentType environmentType, bool isPlayerCamping, bool isPlayerOnRaisedPlatform)
{
	if (isPlayerOnRaisedPlatform)
	{
		return false;
	}

	if (environmentType == ArenaEnvironmentType::Wilderness)
	{
		return true;
	}

	if (isPlayerCamping)
	{
		return true;
	}

	return false;
}

void ArenaEntityUtils::getEncounterParameters(ArenaEnvironmentType currentEnvironmentType, ArenaBuildingType currentBuildingType,
	bool playerTrespassing, bool playerResting, int terrainType, int hour, int dayOfYear, const ExeData &exeData,
	int *outEncounterChance, int *outEncounterTableIndex)
{
	constexpr ArenaEnvironmentType cityEnvironmentType = ArenaEnvironmentType::City;
	constexpr ArenaEnvironmentType wildernessEnvironmentType = ArenaEnvironmentType::Wilderness;
	constexpr ArenaEnvironmentType buildingEnvironmentType = ArenaEnvironmentType::BuildingInterior;

	constexpr ArenaBuildingType magesGuildBuildingType = ArenaBuildingType::MagesGuild;
	constexpr ArenaBuildingType cryptBuildingType = ArenaBuildingType::Crypt;

	Span<const uint8_t> enemyEncounterChances = exeData.entities.enemyEncounterChances;

	int encounterChance = 0;
	int encounterTableIndex = 7;
	int encounterChancesIndex;
	const bool isNightTime = (hour <= 5) || (hour >= 18);
	bool allowNightEncounters = isNightTime;

	if (currentEnvironmentType == buildingEnvironmentType)
	{
		if (currentBuildingType < cryptBuildingType)
		{
			if (playerTrespassing)
			{
				if (currentBuildingType != magesGuildBuildingType)
				{
					encounterTableIndex = 6;
				}

				allowNightEncounters = false;
				encounterChance = 20;
			}
		}
		else if (currentBuildingType == cryptBuildingType)
		{
			if (playerResting)
			{
				encounterChancesIndex = 7;
				encounterChance = enemyEncounterChances[encounterChancesIndex];
				allowNightEncounters = false;
			}
		}
		else // Tower
		{
			encounterChancesIndex = 3;
			if (!playerResting)
			{
				encounterChance = enemyEncounterChances[encounterChancesIndex];
			}
			else
			{
				encounterChancesIndex += 5;
				encounterChance = enemyEncounterChances[encounterChancesIndex];
			}

			allowNightEncounters = false;
		}
	}
	else if (currentEnvironmentType == cityEnvironmentType || currentEnvironmentType == wildernessEnvironmentType)
	{
		if (currentEnvironmentType == wildernessEnvironmentType)
		{
			encounterTableIndex = terrainType;
		}
		else
		{
			encounterTableIndex = 6;
		}

		encounterChancesIndex = static_cast<int>(currentEnvironmentType);
		if (allowNightEncounters)
		{
			encounterChancesIndex += 5;
		}

		encounterChance = enemyEncounterChances[encounterChancesIndex];

		if (currentEnvironmentType == cityEnvironmentType)
		{
			// City environment adds 5 to the chances index at night but then turns off this bool.
			// If it didn't, encounterTableIndex would become 13 below and no encounter would happen.
			allowNightEncounters = false;
		}
	}
	else // Main quest dungeon or random dungeon
	{
		encounterChancesIndex = static_cast<int>(currentEnvironmentType);
		if (playerResting)
		{
			encounterChancesIndex += 5;
		}

		encounterChance = enemyEncounterChances[encounterChancesIndex];
		allowNightEncounters = false;
	}

	if (allowNightEncounters)
	{
		encounterTableIndex += 7;
	}

	if (encounterTableIndex >= 13)
	{
		encounterChance = 0;
	}

	// Override encounterChance for night time for specific holidays.
	// One day later than the dates in holidayDates are used.
	constexpr int dayAfterTalesAndTallow = 243;
	constexpr int dayAfterWitchesFestival = 283;

	if (encounterChance != 0 && isNightTime && (dayOfYear == dayAfterTalesAndTallow || dayOfYear == dayAfterWitchesFestival))
	{
		encounterChance = 25;
	}

	*outEncounterChance = encounterChance;
	*outEncounterTableIndex = encounterTableIndex;
}

int ArenaEntityUtils::rollWeightedEncounterLevel(int encounterLevel, ArenaRandom &random)
{
	int rolledValue = ArenaMathUtils::rollBoundedDice(encounterLevel * 2, random);
	if (rolledValue > encounterLevel)
	{
		rolledValue = (encounterLevel * 2) - rolledValue;
	}

	return rolledValue;
}

ArenaEnemyEncounter ArenaEntityUtils::chooseEncounterEnemy(int encounterTableIndex, int encounterLevel, int playerLevel, bool mainQuestEncounter,
	ArenaRandom &random, const ExeData &exeData)
{
	constexpr int maxEncounterScalingLevel = 20;
	encounterLevel = std::min(encounterLevel + 1, maxEncounterScalingLevel);
	encounterLevel = encounterLevel + random.next(4);

	while (true)
	{
		const int r = ArenaEntityUtils::rollWeightedEncounterLevel(encounterLevel, random);
		if (r >= (encounterLevel / 2))
		{
			encounterLevel = std::max(r, 1);
			break;
		}

		encounterLevel = (encounterLevel >> 1) * 2;
	}

	if (playerLevel == 0 && encounterLevel >= 2)
	{
		encounterLevel = random.next(3);
	}

	if (mainQuestEncounter && encounterLevel < playerLevel)
	{
		encounterLevel = playerLevel - random.next(3);
	}

	DebugAssertIndex(exeData.entities.enemyEncounterTableIndices, encounterTableIndex);
	const Span<const uint8_t> chosenEncounterTableIndices = exeData.entities.enemyEncounterTableIndices[encounterTableIndex];
	int matches[] = { -1, -1 };
	int count = 0;
	for (int i = 0; (i < chosenEncounterTableIndices.getCount()) && (count < 2); i++)
	{
		if (chosenEncounterTableIndices[i] == encounterLevel)
		{
			matches[count] = i;
			count++;
		}
	}

	DebugAssert(count == 2);
	const int chosen = matches[random.next() & 1];
	DebugAssert(chosen != -1);

	DebugAssertIndex(exeData.entities.enemyEncounterTable, chosen);
	const Span<const uint8_t> chosenEncounterTable = exeData.entities.enemyEncounterTable[chosen];

	ArenaEnemyEncounter chosenEnemyEncounter;
	chosenEnemyEncounter.count = chosenEncounterTable[0];
	chosenEnemyEncounter.id = chosenEncounterTable[1];
	chosenEnemyEncounter.level = chosenEncounterTable[2];
	return chosenEnemyEncounter;
}

ArenaEntitySpawnPoint ArenaEntityUtils::findRandomSpawnLocationAroundPlayer(int16_t playerX, int16_t playerZ, /*const uint16_t *map1, const uint16_t *floorMap, uint16_t invalidFloorThreshold, const std::array<uint16_t, 23> &occupiedTiles,*/ ArenaRandom &random)
{
	int shift = 6;

	while (true)
	{
		int attempts = 0;

		while (attempts < 40)
		{
			const int16_t randomXDelta = static_cast<int16_t>(static_cast<int16_t>(random.next()) >> shift);
			int16_t x = playerX + randomXDelta;
			const int16_t randomZDelta = static_cast<int16_t>(static_cast<int16_t>(random.next()) >> shift);
			int16_t z = playerZ + randomZDelta;

			x = snapToTileCenter(x);
			z = snapToTileCenter(z);

			const uint16_t tileIndex = makeTileIndex(x, z);
			const uint16_t playerTileIndex = makeTileIndex(playerX, playerZ);

			bool failed = false;

			if (tileIndex == playerTileIndex)
			{
				failed = true;
			}/*
			else if (ArenaEntityUtils::isTileOccupied(tileIndex, occupiedTiles))
			{
				failed = true;
			}
			else if (!ArenaEntityUtils::isSpawnTileValid(tileIndex, map1, floorMap, invalidFloorThreshold))
			{
				failed = true;
			}*/

			if (!failed)
			{
				return ArenaEntitySpawnPoint(x, z, tileIndex);
			}

			attempts++;
		}

		// Expand search radius
		shift >>= 1;
		DebugAssert(shift > 0);
	}

	DebugUnhandledReturn(ArenaEntitySpawnPoint);
}

bool ArenaEntityUtils::isTileOccupied(uint16_t tileIndex, Span<const uint16_t> occupiedTiles)
{
	DebugAssert(occupiedTiles.getCount() == 23);

	for (const uint16_t occupied : occupiedTiles)
	{
		if (occupied == tileIndex)
		{
			return true;
		}
	}

	return false;
}

bool ArenaEntityUtils::isSpawnTileValid(uint16_t tileIndex, Span<const uint16_t> map1, Span<const uint16_t> flor, uint16_t invalidFloorThreshold)
{
	const bool isWallOrObjectPresent = map1[tileIndex >> 1] != 0;
	if (isWallOrObjectPresent)
	{
		return false;
	}

	const bool isFloorValid = flor[tileIndex >> 1] < invalidFloorThreshold;
	if (!isFloorValid)
	{
		return false;
	}

	return true;
}

int ArenaEntityUtils::snapToTileCenter(int16_t coord)
{
	return (coord & ~127) + 64;
}

uint16_t ArenaEntityUtils::makeTileIndex(int16_t x, int16_t z)
{
	const int16_t tileX = x >> 7;
	const int16_t tileZ = z >> 7;
	return static_cast<uint16_t>((tileZ << 8) + (tileX << 1));
}

void ArenaEntityUtils::paralysisOrDiseaseOnHit(int creatureIndex, int playerRace, int playerClass, bool isPlayerPoisonResistEffectActive,
	bool isHitLocationArmored, int playerPoisonSavingThrow, ArenaRandom &random, const ExeData &exeData, int *outAppliedDiseaseID,
	double *outAppliedDiseaseSeconds, double *outAppliedParalysisSeconds)
{
	*outAppliedDiseaseID = -1;
	*outAppliedDiseaseSeconds = 0.0;
	*outAppliedParalysisSeconds = 0.0;

	constexpr ArenaCreatureID lizardmanID = 3;
	constexpr ArenaCreatureID spiderID = 9;
	constexpr ArenaCreatureID vampireID = 22;
	constexpr int highElfRaceID = 4;
	constexpr int barbarianClassID = 15;
	constexpr int knightClassID = 17;

	Span<const int8_t> chances = exeData.entities.creatureDiseaseChances;
	Span<const uint8_t> diseaseGivingCreatureIDs = exeData.entities.diseaseGivingCreatureIDs;
	Span<const std::vector<uint8_t>> creatureDiseaseLists = exeData.entities.creatureDiseaseLists;

	const ArenaCreatureID creatureID = creatureIndex + 1;

	int chance;
	if (creatureID == vampireID)
	{
		chance = 5;
	}
	else
	{
		chance = chances[creatureIndex];

		if (chance <= 0)
		{
			return;
		}
	}

	if (random.next(100) <= chance)
	{
		const int roll = random.next(100);

		const bool isPlayerImmuneToParalysis = isPlayerPoisonResistEffectActive || (playerRace == highElfRaceID) || (playerClass == knightClassID);
		const bool isCreatureCapableOfParalysis = creatureID == lizardmanID || creatureID == spiderID;
		if (!isPlayerImmuneToParalysis && isCreatureCapableOfParalysis && (roll < playerPoisonSavingThrow))
		{
			const int paralysisRounds = random.next(6) + 1;
			const double paralysisSeconds = static_cast<double>(paralysisRounds) * ArenaClockUtils::RealTimeSecondsPerRound;
			DebugLogFormat("Player paralyzed %.1f seconds.", paralysisSeconds);
			*outAppliedParalysisSeconds = paralysisSeconds;
			return;
		}

		const bool isPlayerImmuneToDisease = isPlayerPoisonResistEffectActive || (playerClass == barbarianClassID);
		if (!isPlayerImmuneToDisease && (roll < playerPoisonSavingThrow))
		{
			// 2AA1:03FC (effects.rs): ARMOUR_STOPS (DGROUP 8298, same 7 bytes as undeadCreatureIDs) blocks disease when hit location is armored.
			if (isHitLocationArmored)
			{
				const Span<const uint8_t> armourStops = exeData.entities.undeadCreatureIDs;
				for (int i = 0; i < armourStops.getCount(); i++)
				{
					if (creatureID == static_cast<int>(armourStops[i]))
					{
						return;
					}
				}
			}

			for (int i = 0; i < diseaseGivingCreatureIDs.getCount(); i++)
			{
				if (creatureID == diseaseGivingCreatureIDs[i])
				{
					Span<const uint8_t> diseaseList = creatureDiseaseLists[i];
					const int randomDiseaseIndex = random.next(diseaseList.getCount());
					const int diseaseID = diseaseList[randomDiseaseIndex];
					*outAppliedDiseaseID = diseaseID;
					ArenaEntityUtils::causeDisease(diseaseID, random, exeData, outAppliedDiseaseSeconds);
					return;
				}
			}
		}
	}
}

void ArenaEntityUtils::causeDisease(int diseaseID, ArenaRandom &random, const ExeData &exeData, double *outAppliedDiseaseSeconds)
{
	// 2EBD:0573 (effects.rs:652-659): three timed diseases last 3..17 in-game days; all others are permanent (0.0 sentinel) until cured.
	Span<const uint8_t> randomHealingTimeDiseaseIDs = exeData.entities.randomHealingTimeDiseaseIDs;

	constexpr double realSecondsPerGameDay = static_cast<double>(Clock::SECONDS_IN_A_DAY) / ArenaClockUtils::GameSecondsPerRealTimeSecond;
	double lengthInRealSeconds = 0.0;
	for (const uint8_t currentDiseaseID : randomHealingTimeDiseaseIDs)
	{
		if (currentDiseaseID == diseaseID)
		{
			const int days = random.next(15) + 3;
			lengthInRealSeconds = static_cast<double>(days) * realSecondsPerGameDay;
			break;
		}
	}

	*outAppliedDiseaseSeconds = lengthInRealSeconds;
}

namespace
{
	struct CityDoorList
	{
		struct Door
		{
			int x;
			int z;
			int offset;
			std::string name;
		};

		std::vector<Door> taverns;
		std::vector<Door> stores;
		std::vector<Door> temples;
		std::vector<Door> palaces;
	};

	void CollectCityDoors(const MapDefinition &cityMap, CityDoorList &doors)
	{
		const Span<const LevelDefinition> levels = cityMap.getLevels();
		if (levels.getCount() <= 0)
		{
			return;
		}

		const LevelDefinition &level = levels[0];
		const LevelInfoDefinition &info = cityMap.getLevelInfoForLevel(0);
		for (int i = 0; i < level.getTransitionPlacementDefCount(); i++)
		{
			const LevelTransitionPlacementDefinition &placement = level.getTransitionPlacementDef(i);
			if (placement.positions.empty())
			{
				continue;
			}

			const TransitionDefinition &transition = info.getTransitionDef(placement.id);
			if (transition.type != TransitionType::EnterInterior)
			{
				continue;
			}

			CityDoorList::Door door;
			door.x = placement.positions[0].x;
			door.z = placement.positions[0].z;
			const OriginalInt2 originalPos = VoxelUtils::worldVoxelToOriginalVoxel(placement.positions[0].getXZ());
			door.offset = ArenaLevelUtils::getDoorVoxelOffset(originalPos.x, originalPos.y);
			door.name = transition.interiorEntrance.interiorGenInfo.prefab.displayName;
			const ArenaInteriorType kind = transition.interiorEntrance.interiorGenInfo.interiorType;
			if (kind == ArenaInteriorType::Tavern)
			{
				doors.taverns.emplace_back(door);
			}
			else if (kind == ArenaInteriorType::Equipment)
			{
				doors.stores.emplace_back(door);
			}
			else if (kind == ArenaInteriorType::Temple)
			{
				doors.temples.emplace_back(door);
			}
			else if (kind == ArenaInteriorType::Palace)
			{
				doors.palaces.emplace_back(door);
			}
		}
	}

	int PickRisingList(ArenaRandom &rng, const uint8_t *list, int cap)
	{
		int end = 0;
		while ((end < cap) && (list[end] != 0))
		{
			end++;
		}

		if (end <= 0)
		{
			return 0;
		}

		const int last = list[end - 1];
		if (last <= 0)
		{
			return 0;
		}

		const int roll = rng.next(last);
		int index = 0;
		while ((index < end) && (roll > static_cast<int>(list[index])))
		{
			index++;
		}

		return index;
	}

	// 1194:9719 and 9760. Days times the level's daily pay times the level.
	uint32_t QuestDailyGold(ArenaRandom &rng, int levelByte, int days, int *personCode, int *payByte)
	{
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		int row = 0;
		while ((row < static_cast<int>(std::size(exeData.equipment.questPayLevels))) &&
			(levelByte < static_cast<int>(exeData.equipment.questPayLevels[row])))
		{
			row++;
		}

		if (row >= static_cast<int>(std::size(exeData.equipment.questPayLevels)))
		{
			row = static_cast<int>(std::size(exeData.equipment.questPayLevels)) - 1;
		}

		const int flag = (rng.next(100) >= 0x1E) ? 1 : 0;
		const int roll = rng.next(3);
		const int bx = (row * 3) + roll;
		const int pay = exeData.equipment.questPayPerDay[bx];
		if (personCode != nullptr)
		{
			*personCode = (bx * 2) + flag;
		}

		if (payByte != nullptr)
		{
			*payByte = pay;
		}

		return static_cast<uint32_t>(days) * static_cast<uint32_t>(pay) * static_cast<uint32_t>(levelByte + 1);
	}

	// 1194:9867. The creature a guard quest waits for, from the level pairs at 6D0B.
	int QuestRank(ArenaRandom &rng, int levelByte)
	{
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		const uint8_t *pairs = exeData.equipment.questRankPairs;
		constexpr int pairCount = static_cast<int>(std::size(exeData.equipment.questRankPairs) / 2);
		int level = levelByte + 1;
		if (level >= 0x14)
		{
			level = 0x13;
		}

		int index = 0;
		while ((index + 1 < pairCount) && (level > static_cast<int8_t>(pairs[index * 2])))
		{
			index++;
		}

		const uint8_t seed = static_cast<uint8_t>(rng.getSeed());
		int bits = 0;
		for (int bit = 0; bit < 8; bit++)
		{
			bits += (seed >> bit) & 1;
		}

		if ((level == static_cast<int8_t>(pairs[index * 2])) && ((bits % 2) == 1) && (index + 1 < pairCount))
		{
			index++;
		}

		return pairs[(index * 2) + 1];
	}

	bool MakeProvinceFindQuest(Player &player, QuestBoard &board, ArenaRandom &rng, int provinceDefID, int locationIndex,
		int playerLevel, int levelByte, uint32_t minutes, uint32_t ticks, const ProvinceDefinition &province,
		TextureManager &textureManager, int month, Span<const ArenaWeatherType> weathers)
	{
		std::vector<int> others;
		for (int i = 0; i < static_cast<int>(province.locations.size()); i++)
		{
			if ((i != locationIndex) && (province.locations[i].type == LocationDefinitionType::City))
			{
				others.push_back(i);
			}
		}

		std::vector<int> dungeons;
		for (int i = 0; i < static_cast<int>(province.locations.size()); i++)
		{
			if (province.locations[i].type == LocationDefinitionType::Dungeon)
			{
				dungeons.push_back(i);
			}
		}

		if (others.empty() && dungeons.empty())
		{
			return false;
		}

		QuestRecord *slot = nullptr;
		for (int i = 0; i < QuestBoard::SlotCount; i++)
		{
			if (board.provinceQuests[i].kind == QuestRecord::KindFree)
			{
				slot = &board.provinceQuests[i];
				break;
			}
		}

		if (slot == nullptr)
		{
			return false;
		}

		int sort = 2;
		for (int attempt = 0; attempt < 32; attempt++)
		{
			sort = rng.next(7);
			if (((sort == 0) || (sort == 1) || (sort == 3)) && !others.empty())
			{
				break;
			}

			if (((sort == 4) || (sort == 5) || (sort == 6)) && !dungeons.empty())
			{
				break;
			}
		}

		const bool findSort = (((sort == 0) || (sort == 1) || (sort == 3)) && !others.empty());
		const bool dungeonSort = (((sort == 4) || (sort == 5) || (sort == 6)) && !dungeons.empty());
		if (!findSort && !dungeonSort)
		{
			return false;
		}

		if (dungeonSort)
		{
			if (dungeons.empty())
			{
				return false;
			}

			const int dungeonIndex = dungeons[rng.next(static_cast<int>(dungeons.size()))];
			const LocationDefinition &dungeon = province.locations[dungeonIndex];
			const LocationDefinition &here = province.locations[locationIndex];
			const Int2 hereGlobal = ArenaLocationUtils::getGlobalPoint(Int2(here.screenX, here.screenY), province.getGlobalRect());
			const Int2 thereGlobal = ArenaLocationUtils::getGlobalPoint(Int2(dungeon.screenX, dungeon.screenY), province.getGlobalRect());
			int travelDays = ArenaLocationUtils::getTravelDays(hereGlobal, thereGlobal, month, weathers, rng, BinaryAssetLibrary::getInstance());
			if (sort != 6)
			{
				travelDays += travelDays;
			}

			travelDays += levelByte + 1;
			constexpr uint32_t dayMinutes = 1440;
			const uint32_t noon = ((minutes / dayMinutes) * dayMinutes) + 0x2D0;
			int placeSize = 0;
			const int place = locationIndex % 32;
			if (place <= 8)
			{
				placeSize = 2;
			}
			else if (place <= 16)
			{
				placeSize = 1;
			}

			uint32_t reward = static_cast<uint32_t>(placeSize + 3) * 10u * static_cast<uint32_t>(levelByte + 1);
			int personCode = 0;
			int payByte = 0;
			if (sort == 5)
			{
				// 1194:9760 runs before the dungeon is chosen, so the gold uses the next place, there and back.
				int rewardDays = levelByte + 1;
				if (static_cast<int>(province.locations.size()) > 1)
				{
					const int nextIndex = (locationIndex + 1) % static_cast<int>(province.locations.size());
					const LocationDefinition &next = province.locations[nextIndex];
					const Int2 nextGlobal = ArenaLocationUtils::getGlobalPoint(Int2(next.screenX, next.screenY), province.getGlobalRect());
					int nextDays = ArenaLocationUtils::getTravelDays(hereGlobal, nextGlobal, month, weathers, rng, BinaryAssetLibrary::getInstance());
					rewardDays = nextDays + nextDays + levelByte + 1;
				}

				reward = QuestDailyGold(rng, levelByte, rewardDays, &personCode, &payByte);
			}
			else if (sort == 6)
			{
				// 1194:98A9. Twice (place size * 25 + 50) times the level.
				const uint32_t level = static_cast<uint32_t>(levelByte + 1);
				reward = ((static_cast<uint32_t>(placeSize) * 25u) + 50u) * level * 2u;
			}

			slot->clear();
			slot->kind = QuestRecord::KindOffered;
			slot->errand = false;
			slot->stage = sort;
			slot->goalKind = 7;
			slot->amount = (sort == 6) ? QuestRank(rng, levelByte) : ((sort == 5) ? personCode : rng.next(14));
			slot->detail = (sort == 5) ? payByte : ((sort == 4) ? (rng.next(0x12) + 0x18) : 0);
			// 1194:97AD. Sorts 4 and 5 take +30h from the second bytes of the pairs at 6D0B by a d14.
			const uint8_t *rankPairs = BinaryAssetLibrary::getInstance().getExeData().equipment.questRankPairs;
			if (sort == 6)
			{
				slot->creature = slot->amount;
			}
			else if (sort == 4)
			{
				slot->creature = rankPairs[(slot->amount * 2) + 1];
			}
			else
			{
				slot->creature = rankPairs[(rng.next(14) * 2) + 1];
			}

			// 1194:97C0 for sorts 4 and 5: +31h a d8, +32h 1 unless bit 1 of the seed is set. 1194:9849 gives sort 6 +32h 2.
			if (sort == 6)
			{
				slot->dungeonNameIndex = 2;
			}
			else
			{
				slot->placeType = rng.next(8);
				slot->dungeonNameIndex = ((rng.getSeed() & 2) == 0) ? 1 : 0;
			}
			slot->madeSeed = ticks;
			slot->nameSeed = rng.getSeed();
			slot->startedAtMinute = noon;
			slot->deadlineMinute = noon + (static_cast<uint32_t>(travelDays) * dayMinutes);
			slot->rewardGold = reward;
			slot->originProvinceDefID = provinceDefID;
			slot->originLocationIndex = locationIndex;
			slot->targetProvinceDefID = provinceDefID;
			slot->targetLocationIndex = dungeonIndex;
			if (sort == 5)
			{
				// 1194:9786. Rescue picks +22h via quest_size + quest_sized.
				const ExeData &rescueExeData = BinaryAssetLibrary::getInstance().getExeData();
				const int rescueSize = PickRisingList(rng, rescueExeData.equipment.questSizeSteps, static_cast<int>(std::size(rescueExeData.equipment.questSizeSteps)));
				const int rescueOddsRoll = rng.next(20);
				const uint8_t *rescueOdds = (rescueSize == 7) ? rescueExeData.equipment.questOddsSize7 : rescueExeData.equipment.questOdds;
				const int rescueOddsCount = (rescueSize == 7) ? static_cast<int>(std::size(rescueExeData.equipment.questOddsSize7)) : static_cast<int>(std::size(rescueExeData.equipment.questOdds));
				int rescueOddsStep = 0;
				for (int i = 0; i < rescueOddsCount; i++)
				{
					if (rescueOddsRoll < static_cast<int>(rescueOdds[i]))
					{
						rescueOddsStep = i;
						break;
					}
				}
				const int rescueSizedIndex = (rescueSize * 3) + rescueOddsStep;
				slot->ambushRow = ((rescueSizedIndex >= 0) && (rescueSizedIndex < static_cast<int>(std::size(rescueExeData.equipment.questSizedValues))))
					? static_cast<int>(rescueExeData.equipment.questSizedValues[rescueSizedIndex]) : 0;
			}
			else
			{
				slot->ambushRow = 0;
			}
			board.ambushCountdown = 10;
			DebugLogFormat("Quests: province %s in %s, gold %u, travel days %d.",
				(sort == 6) ? "guard" : ((sort == 5) ? "rescue" : "fetch"), dungeon.name.c_str(), reward, travelDays);
			return true;
		}

		const int targetIndex = others[rng.next(static_cast<int>(others.size()))];
		const LocationDefinition &target = province.locations[targetIndex];
		MapGenerationCityInfo cityGenInfo;
		cityGenInfo.init(target.city, province.originalProvinceIndex);
		WeatherDefinition weather;
		weather.initClear();
		SkyGenerationExteriorInfo sky;
		sky.init(target.city.climateType, weather, 0, 0, target.city.citySeed, target.city.skySeed, province.hasAnimatedDistantLand);
		MapDefinition targetMap;
		if (!targetMap.initCity(cityGenInfo, sky, textureManager))
		{
			return false;
		}

		CityDoorList doors;
		CollectCityDoors(targetMap, doors);
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		const int goalRoll = rng.next(25);
		int goal = 6;
		for (int i = 0; i + 1 < static_cast<int>(std::size(exeData.equipment.questGoalSteps)); i += 2)
		{
			if (goalRoll <= static_cast<int>(exeData.equipment.questGoalSteps[i]))
			{
				goal = exeData.equipment.questGoalSteps[i + 1];
				break;
			}
		}

		const std::vector<CityDoorList::Door> *list = nullptr;
		if (goal == 0)
		{
			list = &doors.taverns;
		}
		else if (goal == 1)
		{
			list = &doors.stores;
		}
		else if (goal == 3)
		{
			list = &doors.temples;
		}

		int goalX = -1;
		int goalZ = -1;
		int goalDoor = -1;
		std::string goalName;
		if (list != nullptr)
		{
			if (list->empty())
			{
				goal = 2;
			}
			else
			{
				const CityDoorList::Door &door = (*list)[rng.next(static_cast<int>(list->size()))];
				goalX = door.x;
				goalZ = door.z;
				goalDoor = door.offset;
				goalName = door.name;
			}
		}

		if ((goal == 2) || (goal == 6))
		{
			goal = 2;
			if (!doors.palaces.empty())
			{
				goalX = doors.palaces[0].x;
				goalZ = doors.palaces[0].z;
				goalDoor = doors.palaces[0].offset;
				goalName = doors.palaces[0].name;
			}
			if (goalName.empty())
			{
				goalName = "the Palace";
			}
		}

		const LocationDefinition &here = province.locations[locationIndex];
		const Int2 hereGlobal = ArenaLocationUtils::getGlobalPoint(Int2(here.screenX, here.screenY), province.getGlobalRect());
		const Int2 thereGlobal = ArenaLocationUtils::getGlobalPoint(Int2(target.screenX, target.screenY), province.getGlobalRect());
		int travelDays = ArenaLocationUtils::getTravelDays(hereGlobal, thereGlobal, month, weathers, rng, BinaryAssetLibrary::getInstance());
		if (sort == 1)
		{
			travelDays += travelDays;
		}

		travelDays += levelByte + 1;
		constexpr uint32_t dayMinutes = 1440;
		const uint32_t noon = ((minutes / dayMinutes) * dayMinutes) + 0x2D0;
		const int amount = PickRisingList(rng, exeData.equipment.questAmountSteps, static_cast<int>(std::size(exeData.equipment.questAmountSteps)));
		const int size = PickRisingList(rng, exeData.equipment.questSizeSteps, static_cast<int>(std::size(exeData.equipment.questSizeSteps)));
		const int oddsRoll = rng.next(20);
		const uint8_t *odds = (size == 7) ? exeData.equipment.questOddsSize7 : exeData.equipment.questOdds;
		const int oddsCount = (size == 7) ? static_cast<int>(std::size(exeData.equipment.questOddsSize7)) : static_cast<int>(std::size(exeData.equipment.questOdds));
		int oddsStep = 0;
		for (int i = 0; i < oddsCount; i++)
		{
			if (oddsRoll < static_cast<int>(odds[i]))
			{
				oddsStep = i;
				break;
			}
		}

		const int sizedIndex = (size * 3) + oddsStep;
		const int payScale = (here.type == LocationDefinitionType::City)
			? ((here.city.type == ArenaCityType::CityState) ? 0x140 : ((here.city.type == ArenaCityType::Town) ? 0xE6 : 0xC0))
			: 0xC0;
		const uint16_t lo = static_cast<uint16_t>(static_cast<uint8_t>(amount + 1) * 100);
		const uint16_t hi = static_cast<uint16_t>(static_cast<uint16_t>(static_cast<uint8_t>(amount + 2) * 25) + lo + 1);
		const uint16_t rolled = (hi > lo) ? static_cast<uint16_t>(lo + rng.next(hi - lo)) : lo;
		const uint16_t scaled = static_cast<uint16_t>(rolled * static_cast<uint16_t>(levelByte + 1));
		uint32_t reward = (static_cast<uint32_t>(scaled) * static_cast<uint32_t>(payScale)) >> 8;
		int personCode = 0;
		int payByte = 0;
		if (sort == 3)
		{
			reward = QuestDailyGold(rng, levelByte, travelDays, &personCode, &payByte);
		}

		slot->clear();
		slot->kind = QuestRecord::KindOffered;
		slot->errand = false;
		slot->stage = sort;
		slot->goalKind = goal;
		slot->amount = (sort == 3) ? personCode : amount;
		slot->detail = (sort == 3) ? payByte : 0;
		slot->madeSeed = ticks;
		slot->nameSeed = rng.getSeed();
		slot->startedAtMinute = noon;
		slot->deadlineMinute = noon + (static_cast<uint32_t>(travelDays) * dayMinutes);
		slot->rewardGold = reward;
		slot->goalX = goalX;
		slot->goalZ = goalZ;
		slot->goalDoor = goalDoor;
		slot->goalName = goalName;
		slot->originProvinceDefID = provinceDefID;
		slot->originLocationIndex = locationIndex;
		slot->targetProvinceDefID = provinceDefID;
		slot->targetLocationIndex = targetIndex;
		slot->ambushRow = ((sizedIndex >= 0) && (sizedIndex < static_cast<int>(std::size(exeData.equipment.questSizedValues))))
			? static_cast<int>(exeData.equipment.questSizedValues[sizedIndex]) : 0;
		board.ambushCountdown = 10;
		(void)playerLevel;
		const char *sortName = "find";
		if (sort == 1)
		{
			sortName = "find and return";
		}
		else if (sort == 3)
		{
			sortName = "escort";
		}

		DebugLogFormat("Quests: province %s in %s, goal kind %d door %d, gold %u, travel days %d.",
			sortName, target.name.c_str(), goal, goalDoor, reward, travelDays);
		return true;
	}
}

void ArenaEntityUtils::refreshCityQuests(Player &player, const MapDefinition &cityMap, int provinceDefID, int locationIndex, int originalProvinceIndex, int playerLevel, uint32_t minutes, const ProvinceDefinition &province, TextureManager &textureManager, int month, Span<const ArenaWeatherType> weathers)
{
	// 1194:9358. The same city keeps the records it already made.
	QuestBoard &board = player.quests;
	if ((board.seenProvinceDefID == provinceDefID) && (board.seenLocationIndex == locationIndex))
	{
		return;
	}

	board.clearInactive();
	board.seenProvinceDefID = provinceDefID;
	board.seenLocationIndex = locationIndex;

	if (originalProvinceIndex == 8)
	{
		DebugLog("Quests: imperial province, no side quests.");
		return;
	}

	struct CityDoor
	{
		int x;
		int z;
		int offset;
		std::string name;
	};

	std::vector<CityDoor> taverns;
	std::vector<CityDoor> stores;
	std::vector<CityDoor> temples;
	std::vector<CityDoor> palaces;
	const Span<const LevelDefinition> levels = cityMap.getLevels();
	if (levels.getCount() > 0)
	{
		const LevelDefinition &level = levels[0];
		const LevelInfoDefinition &info = cityMap.getLevelInfoForLevel(0);
		for (int i = 0; i < level.getTransitionPlacementDefCount(); i++)
		{
			const LevelTransitionPlacementDefinition &placement = level.getTransitionPlacementDef(i);
			if (placement.positions.empty())
			{
				continue;
			}

			const TransitionDefinition &transition = info.getTransitionDef(placement.id);
			if (transition.type != TransitionType::EnterInterior)
			{
				continue;
			}

			CityDoor door;
			door.x = placement.positions[0].x;
			door.z = placement.positions[0].z;
			const OriginalInt2 originalPos = VoxelUtils::worldVoxelToOriginalVoxel(placement.positions[0].getXZ());
			door.offset = ArenaLevelUtils::getDoorVoxelOffset(originalPos.x, originalPos.y);
			door.name = transition.interiorEntrance.interiorGenInfo.prefab.displayName;
			const ArenaInteriorType kind = transition.interiorEntrance.interiorGenInfo.interiorType;
			if (kind == ArenaInteriorType::Tavern)
			{
				taverns.emplace_back(door);
			}
			else if (kind == ArenaInteriorType::Equipment)
			{
				stores.emplace_back(door);
			}
			else if (kind == ArenaInteriorType::Temple)
			{
				temples.emplace_back(door);
			}
			else if (kind == ArenaInteriorType::Palace)
			{
				palaces.emplace_back(door);
			}
		}
	}

	uint32_t ticks = static_cast<uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count());
	if (ticks == 0)
	{
		ticks = 1;
	}

	ArenaRandom rng(ticks);
	const int levelByte = std::max(playerLevel - 1, 0);
	const int provinceRoll = rng.next(20);
	if (provinceRoll < levelByte)
	{
		if (MakeProvinceFindQuest(player, board, rng, provinceDefID, locationIndex, playerLevel, levelByte, minutes, ticks, province, textureManager, month, weathers))
		{
			return;
		}

		DebugLog("Quests: province find quest could not be made. Town errands are used instead.");
	}

	int errandCount = static_cast<int>(taverns.size());
	if (errandCount >= QuestBoard::SlotCount)
	{
		errandCount = QuestBoard::SlotCount;
	}
	else
	{
		for (const QuestRecord &record : board.errands)
		{
			if ((record.kind == QuestRecord::KindUnderway) || (record.kind == QuestRecord::KindOffered))
			{
				errandCount--;
			}
		}

		if (errandCount < 0)
		{
			errandCount = 0;
		}
	}

	const auto findFree = [](QuestRecord *records) -> QuestRecord *
	{
		for (int i = 0; i < QuestBoard::SlotCount; i++)
		{
			if (records[i].kind == QuestRecord::KindFree)
			{
				return &records[i];
			}
		}

		return nullptr;
	};

	const auto giverTaken = [&board](int x, int z)
	{
		for (const QuestRecord &record : board.errands)
		{
			if ((record.kind != QuestRecord::KindFree) && (record.giverX == x) && (record.giverZ == z))
			{
				return true;
			}
		}

		return false;
	};

	constexpr uint32_t dayMinutes = 1440;
	const uint32_t noon = ((minutes / dayMinutes) * dayMinutes) + 0x2D0;
	const uint32_t levelPay = static_cast<uint32_t>(static_cast<uint8_t>(levelByte + 1));

	for (int made = 0; made < errandCount; made++)
	{
		QuestRecord *slot = findFree(board.errands);
		if ((slot == nullptr) || taverns.empty())
		{
			break;
		}

		bool anyFreeTavern = false;
		for (const CityDoor &door : taverns)
		{
			anyFreeTavern = anyFreeTavern || !giverTaken(door.x, door.z);
		}

		if (!anyFreeTavern)
		{
			DebugLog("Quests: every tavern already has an errand.");
			break;
		}

		const CityDoor *giver = nullptr;
		for (int attempt = 0; (attempt < 64) && (giver == nullptr); attempt++)
		{
			const CityDoor &door = taverns[rng.next(static_cast<int>(taverns.size()))];
			if (!giverTaken(door.x, door.z))
			{
				giver = &door;
			}
		}

		if (giver == nullptr)
		{
			break;
		}

		int sort = 2;
		for (int attempt = 0; attempt < 32; attempt++)
		{
			sort = rng.next(4);
			if (sort != 2)
			{
				break;
			}
		}

		if (sort == 2)
		{
			break;
		}

		slot->kind = QuestRecord::KindOffered;
		slot->errand = true;
		slot->originProvinceDefID = provinceDefID;
		slot->originLocationIndex = locationIndex;
		slot->targetProvinceDefID = provinceDefID;
		slot->targetLocationIndex = locationIndex;
		slot->stage = (sort == 3) ? 3 : sort;
		slot->madeSeed = ticks;
		slot->giverX = giver->x;
		slot->giverZ = giver->z;
		slot->giverDoor = giver->offset;
		slot->startedAtMinute = noon;
		slot->deadlineMinute = noon + dayMinutes;

		const int nameRoll = rng.next(100);
		slot->nameSeed = (rng.getSeed() << 2) | ((nameRoll <= 0x28) ? 1u : 0u);
		if (slot->stage == 3)
		{
			const int flagRoll = rng.next(100);
			const int flag = (flagRoll <= 0x46) ? 1 : 0;
			slot->amount = (rng.next(0xC) * 2) + flag;
		}

		bool goalFound = false;
		for (int attempt = 0; (attempt < 64) && !goalFound; attempt++)
		{
			const int goal = rng.next(4);
			if (goal == 2)
			{
				if (palaces.empty())
				{
					continue;
				}
				slot->goalKind = 2;
				slot->goalX = palaces[0].x;
				slot->goalZ = palaces[0].z;
				slot->goalDoor = palaces[0].offset;
				slot->goalName = !palaces[0].name.empty() ? palaces[0].name : std::string("the Palace");
				goalFound = true;
				break;
			}

			const std::vector<CityDoor> *list = &taverns;
			if (goal == 1)
			{
				list = &stores;
			}
			else if (goal == 3)
			{
				list = &temples;
			}

			if (list->empty())
			{
				continue;
			}

			const CityDoor &door = (*list)[rng.next(static_cast<int>(list->size()))];
			if ((door.x == slot->giverX) && (door.z == slot->giverZ))
			{
				continue;
			}

			slot->goalKind = goal;
			slot->goalX = door.x;
			slot->goalZ = door.z;
			slot->goalDoor = door.offset;
			slot->goalName = door.name;
			goalFound = true;
		}

		if (!goalFound)
		{
			slot->clear();
			DebugLog("Quests: an errand found no building.");
			break;
		}

		if (slot->stage != 3)
		{
			slot->amount = rng.next(10);
		}

		slot->rewardGold = static_cast<uint32_t>(15 + rng.next(6)) * levelPay;
		const char *sortName = (slot->stage == 3) ? "escort" : ((slot->stage == 1) ? "second plain" : "plain");
		const char *goalName = "tavern";
		if (slot->goalKind == 1)
		{
			goalName = "equipment";
		}
		else if (slot->goalKind == 2)
		{
			goalName = "palace";
		}
		else if (slot->goalKind == 3)
		{
			goalName = "temple";
		}

		DebugLogFormat("Quests: errand %s from tavern %d,%d to %s %d,%d, amount %d, gold %u.",
			sortName, slot->giverX, slot->giverZ, goalName, slot->goalX, slot->goalZ, slot->amount, slot->rewardGold);
	}
}
