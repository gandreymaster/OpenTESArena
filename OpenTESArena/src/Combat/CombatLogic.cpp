#include <algorithm>

#include "ArenaCombatUtils.h"
#include "CombatLogic.h"
#include "../Assets/ArenaSoundName.h"
#include "../Assets/BinaryAssetLibrary.h"
#include "../Audio/AudioManager.h"
#include "../Collision/RayCastTypes.h"
#include "../Entities/ArenaEntityUtils.h"
#include "../Entities/EntityChunkManager.h"
#include "../Entities/EntityDefinitionLibrary.h"
#include "../Game/Game.h"
#include "../Spells/SpellCast.h"
#include "../Interface/GameWorldUiState.h"
#include "../Items/ArenaItemUtils.h"
#include "../Items/ItemInstance.h"
#include "../Items/ItemLibrary.h"
#include "components/utilities/String.h"
#include "../Math/BoundingBox.h"
#include "../Stats/ArenaStatUtils.h"
#include "../Stats/CharacterClassLibrary.h"
#include "../Stats/CharacterRaceLibrary.h"
#include "../Voxels/VoxelChunkManager.h"
#include "../World/MapLogic.h"
#include "../World/MapType.h"

static int CalcLuckModifier(int luck256)
{
	// 1194:3621 (fixed): ((luck - 128 + 12) / 25) * 2
	return ((luck256 - 128 + 12) / 25) * 2;
}

static int RollFistDamage(const ItemInventory &inventory, Random &random)
{
	// 2AA1:04A5 / table::FIST_DAMAGE (8270): bare 1..3, leather 1..4, chain 1..6, plate 1..8.
	const ItemInstancePredicate equippedGauntletsPredicate = [](const ItemInstance &itemInst)
	{
		if (!itemInst.isEquipped)
		{
			return false;
		}

		const ItemDefinition &itemDef = ItemLibrary::getInstance().getDefinition(itemInst.defID);
		return (itemDef.type == ItemType::Armor) && (itemDef.armor.typeID == ArenaItemUtils::HandsArmorTypeID);
	};

	int maxFistDamage = 3;
	int gauntletsSlotIndex = -1;
	if (inventory.findFirstValidSlotIf(equippedGauntletsPredicate, &gauntletsSlotIndex))
	{
		const ItemInstance &gauntletsInst = inventory.getSlot(gauntletsSlotIndex);
		const ItemDefinition &gauntletsDef = ItemLibrary::getInstance().getDefinition(gauntletsInst.defID);
		switch (gauntletsDef.armor.materialType)
		{
		case ArenaArmorMaterialType::Leather:
			maxFistDamage = 4;
			break;
		case ArenaArmorMaterialType::Chain:
			maxFistDamage = 6;
			break;
		case ArenaArmorMaterialType::Plate:
			maxFistDamage = 8;
			break;
		default:
			maxFistDamage = 3;
			break;
		}
	}

	return 1 + random.next(maxFistDamage);
}

static int CalcRacialWeaponBonus(int originalRaceIndex, int levelByte, bool isMissile)
{
	// 1194:39ED (fixed lore order): Dark Elf +level/4 all weapons, Redguard +level/3 melee, Wood Elf +level/3 bows.
	if (levelByte <= 0)
	{
		return 0;
	}

	if (originalRaceIndex == 3)
	{
		return levelByte / 4;
	}
	else if ((originalRaceIndex == 1) && !isMissile)
	{
		return levelByte / 3;
	}
	else if ((originalRaceIndex == 5) && isMissile)
	{
		return levelByte / 3;
	}

	return 0;
}

static int GetWeaponClassFromTypeID(ArenaWeaponTypeID weaponTypeID)
{
	// 1194:7316 (attack.rs): 0=staff, 1=blades (1..10), 2..4=flail/mace/axe/hammer (11..14), 5=battle axe (15), 6=bows (16..17).
	if (weaponTypeID < 0)
	{
		return 9; // Fists
	}
	if (weaponTypeID == 0)
	{
		return 0;
	}
	if (weaponTypeID < 0x0B)
	{
		return 1;
	}
	if (weaponTypeID > 0x0F)
	{
		return 6;
	}
	if (weaponTypeID == 0x0F)
	{
		return 5;
	}
	return (weaponTypeID - 0x0B) + 2;
}

static int RollCriticalMultiplier(const CharacterClassDefinition &charClassDef, int levelByte, bool isMissile, ArenaRandom &random)
{
	// 2AA1:0852: Thief (10) 2x, Assassin (11) 3x, Monk (12) 3x at half level, Archer (13) 3x missile only, other crit classes 1x melee.
	if (!charClassDef.criticalHit || (levelByte <= 0))
	{
		return 1;
	}

	const int idx = charClassDef.originalClassIndex;
	const bool isArcher = (idx == 13);
	if (isArcher)
	{
		if (!isMissile)
		{
			return 1;
		}
		const int chance = 3 * levelByte;
		return (random.next(100) < chance) ? 3 : 1;
	}

	if (isMissile)
	{
		return 1;
	}

	int mult = 1;
	int effLevel = levelByte;
	if (idx == 10)
	{
		mult = 2;
	}
	else if (idx == 11)
	{
		mult = 3;
	}
	else if (idx == 12)
	{
		mult = 3;
		effLevel >>= 1;
	}

	const int chance = mult * effLevel;
	return (random.next(100) < chance) ? 3 : 1;
}

static int PlayerArmorRatingAtLocation(const Player &player, int hitLocation)
{
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	return ArenaItemUtils::getLocationArmorRating(player, hitLocation, exeData);
}

static bool IsPlayerHitLocationArmored(const Player &player, int hitLocation)
{
	const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
	for (int i = 0; i < player.inventory.getTotalSlotCount(); i++)
	{
		const ItemInstance &itemInst = player.inventory.getSlot(i);
		if (!itemInst.isEquipped || !itemInst.isValid())
		{
			continue;
		}

		const ItemDefinition &itemDef = itemLibrary.getDefinition(itemInst.defID);
		if ((itemDef.type == ItemType::Armor) && (itemDef.armor.typeID == hitLocation))
		{
			return true;
		}
		if ((itemDef.type == ItemType::Shield) && ItemCondition::shieldCoversLocation(itemDef.shield.armorTypeID, hitLocation))
		{
			return true;
		}
	}

	return false;
}

static void WearPlayerGear(Game &game, Player &player, int slot, int damage);

static DerivedAttributes DerivedFromWornAttributes(const Player &player)
{
	PrimaryAttributes attributes = player.primaryAttributes;
	Span<PrimaryAttribute> view = attributes.getView();
	for (int i = 0; i < PrimaryAttributes::COUNT; i++)
	{
		view[i].maxValue = player.getAttributeCurrent(i);
	}

	return ArenaPlayerUtils::calculateTotalDerivedBonuses(attributes);
}

CombatHitSearchResult::CombatHitSearchResult()
{
	this->voxelCount = 0;
	std::fill(std::begin(this->entities), std::end(this->entities), -1);
	this->entityCount = 0;
}

Span<const WorldInt3> CombatHitSearchResult::getVoxels() const
{
	return Span<const WorldInt3>(this->voxels, this->voxelCount);
}

Span<const EntityInstanceID> CombatHitSearchResult::getEntities() const
{
	return Span<const EntityInstanceID>(this->entities, this->entityCount);
}

bool CombatLogic::canSourceTypeDamageDoor(CombatResultSourceType sourceType)
{
	return sourceType == CombatResultSourceType::PlayerMeleeAttack;
}

void CombatLogic::getHitSearchResult(const WorldDouble3 &searchPoint, double searchRadius, double ceilingScale,
	const VoxelChunkManager &voxelChunkManager, const EntityChunkManager &entityChunkManager, CombatHitSearchResult *outHitSearchResult)
{
	const double searchDim = searchRadius * 2.0;
	BoundingBox3D searchBBox;
	searchBBox.init(searchPoint, searchDim, searchDim, searchDim);

	const WorldDouble3 searchMinWorldPoint = searchBBox.min;
	const WorldDouble3 searchMaxWorldPoint = searchBBox.max;
	const WorldInt3 searchMinWorldVoxel = VoxelUtils::pointToVoxel(searchMinWorldPoint, ceilingScale);
	const WorldInt3 searchMaxWorldVoxel = VoxelUtils::pointToVoxel(searchMaxWorldPoint, ceilingScale);

	for (WEInt z = searchMinWorldVoxel.z; z <= searchMaxWorldVoxel.z; z++)
	{
		for (int y = searchMinWorldVoxel.y; y <= searchMaxWorldVoxel.y; y++)
		{
			for (SNInt x = searchMinWorldVoxel.x; x <= searchMaxWorldVoxel.x; x++)
			{
				// Only want voxels in gameplay.
				const WorldInt3 searchWorldVoxel(x, y, z);
				const CoordInt3 searchVoxelCoord = VoxelUtils::worldVoxelToCoord(searchWorldVoxel);
				const VoxelInt3 searchVoxel = searchVoxelCoord.voxel;
				const VoxelChunk *voxelChunk = voxelChunkManager.findChunkAtPosition(searchVoxelCoord.chunk);
				if ((voxelChunk == nullptr) || !voxelChunk->isValidVoxel(searchVoxel.x, searchVoxel.y, searchVoxel.z))
				{
					continue;
				}

				if (outHitSearchResult->voxelCount == CombatHitSearchResult::MAX_HIT_COUNT)
				{
					break;
				}

				outHitSearchResult->voxels[outHitSearchResult->voxelCount] = WorldInt3(x, y, z);
				outHitSearchResult->voxelCount++;
			}
		}
	}

	const ChunkInt2 searchMinChunk = VoxelUtils::worldVoxelToChunk(searchMinWorldVoxel);
	const ChunkInt2 searchMaxChunk = VoxelUtils::worldVoxelToChunk(searchMaxWorldVoxel);

	for (WEInt chunkZ = searchMinChunk.y; chunkZ <= searchMaxChunk.y; chunkZ++)
	{
		for (SNInt chunkX = searchMinChunk.x; chunkX <= searchMaxChunk.x; chunkX++)
		{
			const ChunkInt2 searchChunkPos(chunkX, chunkZ);
			const EntityChunk *entityChunk = entityChunkManager.findChunkAtPosition(searchChunkPos);
			if (entityChunk != nullptr)
			{
				for (const EntityInstanceID entityInstID : entityChunk->entityIDs)
				{
					const EntityInstance &entityInst = entityChunkManager.entities.get(entityInstID);
					if (!entityInst.canAcceptCombatHits())
					{
						continue;
					}

					const WorldDouble3 entityPosition = entityChunkManager.positions.get(entityInst.positionID);
					const BoundingBox3D &entityBBox = entityChunkManager.boundingBoxes.get(entityInst.bboxID);
					const WorldDouble3 entityWorldBBoxMin = entityPosition + entityBBox.min;
					const WorldDouble3 entityWorldBBoxMax = entityPosition + entityBBox.max;
					BoundingBox3D entityWorldBBox;
					entityWorldBBox.init(entityWorldBBoxMin, entityWorldBBoxMax);

					if (searchBBox.intersects(entityWorldBBox))
					{
						if (outHitSearchResult->entityCount == CombatHitSearchResult::MAX_HIT_COUNT)
						{
							break;
						}

						outHitSearchResult->entities[outHitSearchResult->entityCount] = entityInstID;
						outHitSearchResult->entityCount++;
					}
				}
			}
		}
	}
}

EntityDefID CombatLogic::getVfxEntityDefID(VfxEntityAnimationType vfxType, int index)
{
	EntityDefinitionKey entityDefKey;
	entityDefKey.initVfx(vfxType, index);

	EntityDefID entityDefID;
	if (!EntityDefinitionLibrary::getInstance().tryGetDefinitionID(entityDefKey, &entityDefID))
	{
		DebugLogErrorFormat("Couldn't get entity definition ID for VFX type %d index %d.", vfxType, index);
		return -1;
	}

	return entityDefID;
}

EntityInitInfo CombatLogic::getBowProjectileEntityInitInfo(WorldDouble3 position, Double3 direction, int bowDamage, int bowMaterialIndex, bool bowIsMagic, bool bowIsArtifact)
{
	const EntityDefID bowProjectileEntityDefID = CombatLogic::getVfxEntityDefID(VfxEntityAnimationType::BowProjectile, 0);
	const EntityDefinition &bowProjectileEntityDef = EntityDefinitionLibrary::getInstance().getDefinition(bowProjectileEntityDefID);
	const EntityAnimationDefinition &bowProjectileAnimDef = bowProjectileEntityDef.animDef;

	EntityInitInfo bowProjectileEntityInitInfo;
	bowProjectileEntityInitInfo.defID = bowProjectileEntityDefID;
	bowProjectileEntityInitInfo.feetPosition = position + (direction * 0.10);
	bowProjectileEntityInitInfo.initialAnimStateIndex = *bowProjectileAnimDef.findStateIndex(EntityAnimationUtils::STATE_IDLE.c_str());
	bowProjectileEntityInitInfo.isSensorCollider = true;
	bowProjectileEntityInitInfo.canBeKilled = false;
	bowProjectileEntityInitInfo.direction = direction;
	bowProjectileEntityInitInfo.bowDamage = bowDamage;
	bowProjectileEntityInitInfo.bowMaterialIndex = bowMaterialIndex;
	bowProjectileEntityInitInfo.bowIsMagic = bowIsMagic;
	bowProjectileEntityInitInfo.bowIsArtifact = bowIsArtifact;
	return bowProjectileEntityInitInfo;
}

EntityInitInfo CombatLogic::getPhysicalHitVfxEntityInitInfo(const EntityDefinition &hitEntityDef, WorldDouble3 position)
{
	constexpr int FirstBloodIndex = 24; // Based on original game VFX array, blood is indices 24-26.
	EntityDefinitionKey key;
	int bloodIndex = FirstBloodIndex;
	if (hitEntityDef.type == EntityDefinitionType::Enemy)
	{
		if (hitEntityDef.enemy.type == EnemyEntityDefinitionType::Creature)
		{
			const CreatureDefinitionLibrary &creatureDefLibrary = CreatureDefinitionLibrary::getInstance();
			const CreatureDefinition &creatureDef = creatureDefLibrary.getDefinition(hitEntityDef.enemy.creatureDefID);
			bloodIndex = creatureDef.bloodIndex;
		}
	}

	bloodIndex -= FirstBloodIndex;
	key.initVfx(VfxEntityAnimationType::PhysicalHit, bloodIndex);

	const EntityDefinitionLibrary &entityDefLibrary = EntityDefinitionLibrary::getInstance();
	EntityDefID hitEntityVfxEntityDefID;
	if (!entityDefLibrary.tryGetDefinitionID(key, &hitEntityVfxEntityDefID))
	{
		DebugCrash("Couldn't get hit entity VFX definition ID from library.");
	}

	EntityInitInfo initInfo;
	initInfo.defID = hitEntityVfxEntityDefID;
	initInfo.feetPosition = position;
	initInfo.initialAnimStateIndex = 0; // Assuming VFX only have one state.
	initInfo.isSensorCollider = true;
	initInfo.spawnSfxName = ArenaSoundName::EnemyHit;
	return initInfo;
}

EntityInitInfo CombatLogic::getSpellProjectileEntityInitInfo(int spellIndex, int visualIndex, WorldDouble3 position, Double3 direction)
{
	const EntityDefID projectileEntityDefID = CombatLogic::getVfxEntityDefID(VfxEntityAnimationType::SpellProjectile, visualIndex);
	if (projectileEntityDefID < 0)
	{
		return EntityInitInfo();
	}

	const EntityDefinition &projectileEntityDef = EntityDefinitionLibrary::getInstance().getDefinition(projectileEntityDefID);
	const EntityAnimationDefinition &projectileAnimDef = projectileEntityDef.animDef;

	EntityInitInfo projectileEntityInitInfo;
	projectileEntityInitInfo.defID = projectileEntityDefID;
	projectileEntityInitInfo.feetPosition = position + (direction * 0.10);
	projectileEntityInitInfo.initialAnimStateIndex = *projectileAnimDef.findStateIndex(EntityAnimationUtils::STATE_IDLE.c_str());
	projectileEntityInitInfo.isSensorCollider = true;
	projectileEntityInitInfo.canBeKilled = false;
	projectileEntityInitInfo.direction = direction;
	projectileEntityInitInfo.spellIndex = spellIndex;
	projectileEntityInitInfo.spellVisualIndex = visualIndex;
	projectileEntityInitInfo.spawnSfxName = ArenaSoundName::SlowBall;
	return projectileEntityInitInfo;
}

EntityInitInfo CombatLogic::getSpellExplosionEntityInitInfo(int visualIndex, WorldDouble3 position)
{
	const EntityDefID explosionEntityDefID = CombatLogic::getVfxEntityDefID(VfxEntityAnimationType::SpellExplosion, visualIndex);
	if (explosionEntityDefID < 0)
	{
		return EntityInitInfo();
	}

	const EntityDefinition &explosionEntityDef = EntityDefinitionLibrary::getInstance().getDefinition(explosionEntityDefID);
	const EntityAnimationDefinition &explosionAnimDef = explosionEntityDef.animDef;

	double maxAnimWidth, maxAnimHeight;
	EntityUtils::getAnimationMaxDims(explosionAnimDef, &maxAnimWidth, &maxAnimHeight);
	const Double3 halfHeightOffset(0.0, maxAnimHeight * 0.50, 0.0);

	EntityInitInfo entityInitInfo;
	entityInitInfo.defID = explosionEntityDefID;
	entityInitInfo.feetPosition = position - halfHeightOffset;
	entityInitInfo.initialAnimStateIndex = *explosionAnimDef.findStateIndex(EntityAnimationUtils::STATE_IDLE.c_str());
	entityInitInfo.isSensorCollider = true;
	entityInitInfo.canBeKilled = false;
	entityInitInfo.spellVisualIndex = visualIndex;
	entityInitInfo.spawnSfxName = ArenaSoundName::Explode;
	return entityInitInfo;
}

void CombatLogic::onVoxelHitByPlayer(WorldInt3 hitWorldVoxel, CombatResultSourceType sourceType, Game &game)
{
	const CoordInt3 hitVoxelCoord = VoxelUtils::worldVoxelToCoord(hitWorldVoxel);
	const VoxelInt3 hitVoxel = hitVoxelCoord.voxel;

	VoxelChunkManager &voxelChunkManager = game.sceneManager.voxelChunkManager;
	VoxelChunk &hitVoxelChunk = voxelChunkManager.getChunkAtPosition(hitVoxelCoord.chunk);

	VoxelDoorDefID doorDefID;
	if (!hitVoxelChunk.tryGetDoorDefID(hitVoxel.x, hitVoxel.y, hitVoxel.z, &doorDefID))
	{
		// 0000:3D43 (weapon.rs:386-413): bashing locked city building entrances (House/Noble or night-closed shops).
		VoxelTransitionDefID transitionDefID;
		if (CombatLogic::canSourceTypeDamageDoor(sourceType) &&
			hitVoxelChunk.tryGetTransitionDefID(hitVoxel.x, hitVoxel.y, hitVoxel.z, &transitionDefID))
		{
			const TransitionDefinition &transitionDef = hitVoxelChunk.transitionDefs[transitionDefID];
			if (transitionDef.type == TransitionType::EnterInterior)
			{
				const ArenaInteriorType interiorType = transitionDef.interiorEntrance.interiorGenInfo.interiorType;
				const int hour = game.gameState.getClock().hours;
				const bool isNight = (hour < 6) || (hour >= 18);
				const bool isAlwaysLocked = (interiorType == ArenaInteriorType::House) || (interiorType == ArenaInteriorType::Noble);
				const bool isNightLocked = (interiorType == ArenaInteriorType::Equipment) ||
					(interiorType == ArenaInteriorType::MagesGuild) ||
					(interiorType == ArenaInteriorType::Temple);
				if (isAlwaysLocked || (isNight && isNightLocked))
				{
					const double ceilingScale = game.gameState.getActiveCeilingScale();
					const WorldDouble3 hitCenter = VoxelUtils::getVoxelCenter(hitWorldVoxel, ceilingScale);
					game.audioManager.playSoundOneShot(ArenaSoundName::Bash, hitCenter);

					Player &player = game.player;
					if ((sourceType == CombatResultSourceType::PlayerMeleeAttack) && (player.getEquippedWeaponItemDefID() < 0))
					{
						player.currentHealth = std::max(player.currentHealth - static_cast<double>(ArenaPlayerUtils::getSelfDamageFromDoorBashWithFists(game.random)), 0.0);
						if (player.currentHealth == 0.0)
						{
							GameWorldUiController::onHealthDepleted(game);
							return;
						}
					}

					game.gameState.queueCityGuardEncounter(game, true);

					const int str256 = ArenaStatUtils::scale100To256(player.getAttributeCurrent(0));
					if (static_cast<int>(game.arenaRandom.next(100)) <= (str256 / 8))
					{
						game.audioManager.playSoundOneShot(ArenaSoundName::Lock);
						const WorldDouble3 toPlayer = player.getFeetPosition() - hitCenter;
						VoxelFacing3D facing = VoxelFacing3D::PositiveX;
						if (std::abs(toPlayer.x) >= std::abs(toPlayer.z))
						{
							facing = (toPlayer.x >= 0.0) ? VoxelFacing3D::PositiveX : VoxelFacing3D::NegativeX;
						}
						else
						{
							facing = (toPlayer.z >= 0.0) ? VoxelFacing3D::PositiveZ : VoxelFacing3D::NegativeZ;
						}

						RayCastHit bashHit;
						bashHit.initVoxel(1.0, hitCenter, hitVoxelCoord, facing);
						MapLogic::handleMapTransition(game, bashHit, transitionDef);
					}
				}
			}
		}

		return;
	}

	// Can't hit if already open.
	int doorAnimInstIndex;
	if (hitVoxelChunk.tryGetDoorAnimInstIndex(hitVoxel.x, hitVoxel.y, hitVoxel.z, &doorAnimInstIndex))
	{
		return;
	}

	// Can only hit if not previously unlocked.
	int triggerInstIndex;
	const bool isVoxelPreviouslyUnlocked = hitVoxelChunk.tryGetTriggerInstIndex(hitVoxel.x, hitVoxel.y, hitVoxel.z, &triggerInstIndex);
	if (isVoxelPreviouslyUnlocked)
	{
		return;
	}

	const GameState &gameState = game.gameState;
	Player &player = game.player;
	Random &random = game.random;
	const double ceilingScale = gameState.getActiveCeilingScale();

	VoxelLockDefID lockDefID;
	if (!hitVoxelChunk.tryGetLockDefID(hitVoxel.x, hitVoxel.y, hitVoxel.z, &lockDefID))
	{
		return;
	}

	const LockDefinition &lockDef = hitVoxelChunk.lockDefs[lockDefID];
	const bool isDoorBashable = lockDef.lockLevel >= 0;
	if (!isDoorBashable)
	{
		return;
	}

	const WorldDouble3 hitWorldVoxelCenter = VoxelUtils::getVoxelCenter(hitWorldVoxel, ceilingScale);

	AudioManager &audioManager = game.audioManager;

	if (CombatLogic::canSourceTypeDamageDoor(sourceType))
	{
		audioManager.playSoundOneShot(ArenaSoundName::Bash, hitWorldVoxelCenter);

		int doorBashDamage = ArenaPlayerUtils::DoorBashMinDamageRequired;
		if (sourceType == CombatResultSourceType::PlayerMeleeAttack)
		{
			const DerivedAttributes playerDerived = DerivedFromWornAttributes(player);
			const int weaponSlot = player.getEquippedWeaponInventorySlotIndex();
			const ItemDefinitionID playerEquippedWeaponItemDefID = player.getEquippedWeaponItemDefID();
			const bool isFists = playerEquippedWeaponItemDefID < 0;
			if (isFists)
			{
				if (!game.options.getMisc_ImmuneToDamage())
				{
					const double selfDamage = ArenaPlayerUtils::getSelfDamageFromDoorBashWithFists(random);
					player.currentHealth = std::max(player.currentHealth - selfDamage, 0.0);
					if (player.currentHealth == 0.0)
					{
						GameWorldUiController::onHealthDepleted(game);
						return;
					}
				}
				doorBashDamage = std::max(1, RollFistDamage(player.inventory, random) + playerDerived.bonusDamage);
			}
			else
			{
				const WeaponItemDefinition &wDef = ItemLibrary::getInstance().getDefinition(playerEquippedWeaponItemDefID).weapon;
				const int span = std::max(wDef.damageMax - wDef.damageMin + 1, 1);
				doorBashDamage = std::max(1, (wDef.damageMin + random.next(span)) + playerDerived.bonusDamage);
				WearPlayerGear(game, player, weaponSlot, doorBashDamage);
			}
		}

		if (!ArenaPlayerUtils::isDoorBashSuccessful(doorBashDamage, lockDef.lockLevel, player.getAttributeCurrent(0), random))
		{
			return;
		}

		constexpr bool isApplyingDoorKeyToLock = false;
		constexpr int doorKeyID = -1;
		constexpr bool isLockpickingSuccessful = false;
		constexpr bool isWeaponBashing = true;
		MapLogic::handleDoorOpen(game, hitVoxelChunk, hitVoxel, ceilingScale, isApplyingDoorKeyToLock, doorKeyID, isLockpickingSuccessful, isWeaponBashing);
	}
}

static void WearPlayerGear(Game &game, Player &player, int slot, int damage)
{
	if ((slot < 0) || (damage <= 0))
	{
		return;
	}

	ItemInstance &itemInst = player.inventory.getSlot(slot);
	if (!itemInst.isValid() || (itemInst.maxCondition == 0))
	{
		return;
	}

	const ItemDefinition &itemDef = ItemLibrary::getInstance().getDefinition(itemInst.defID);
	if (itemDef.isArtifact)
	{
		GameWorldUI::wearArtifact(game, std::max(1, damage / 2));
		return;
	}

	const bool broke = ItemCondition::wear(itemInst, damage, ItemCondition::materialIndex(itemDef), itemDef.isArtifact);
	if (!broke)
	{
		return;
	}

	player.setGearEnchantmentEquipped(itemInst, itemDef, false);
	itemInst.isEquipped = false;
	if (itemDef.type == ItemType::Weapon)
	{
		player.setWeaponAnimationFromItem(player.getEquippedWeaponItemDefID());
	}

	const std::string text = String::format("Your %s is broken.", itemDef.getDisplayNameWithoutQty().c_str());
	GameWorldUI::setActionText(text.c_str());
}

static void WearPlayerArmor(Game &game, Player &player, int damage, int location)
{
	if (damage <= 0)
	{
		return;
	}

	int shieldSlot = -1;
	int armorSlot = -1;
	for (int i = 0; i < player.inventory.getTotalSlotCount(); i++)
	{
		const ItemInstance &itemInst = player.inventory.getSlot(i);
		if (!itemInst.isEquipped || !itemInst.isValid())
		{
			continue;
		}

		const ItemDefinition &itemDef = ItemLibrary::getInstance().getDefinition(itemInst.defID);
		if ((itemDef.type == ItemType::Shield) && ItemCondition::shieldCoversLocation(itemDef.shield.armorTypeID, location))
		{
			shieldSlot = i;
		}
		else if ((itemDef.type == ItemType::Armor) && (itemDef.armor.typeID == location))
		{
			armorSlot = i;
		}
	}

	WearPlayerGear(game, player, shieldSlot >= 0 ? shieldSlot : armorSlot, damage);
}

void CombatLogic::onEntityHitByPlayer(EntityInstanceID hitEntityInstID, CombatResultSourceType sourceType, EntityInstanceID sourceEntityInstID, Game &game, int damageOverride, int spellIndexOverride)
{
	GameState &gameState = game.gameState;
	Player &player = game.player;
	Random &random = game.random;
	AudioManager &audioManager = game.audioManager;
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();

	EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	const EntityInstance &hitEntityInst = entityChunkManager.entities.get(hitEntityInstID);
	const WorldDouble3 hitEntityPosition = entityChunkManager.positions.get(hitEntityInst.positionID);
	const BoundingBox3D &hitEntityBBox = entityChunkManager.boundingBoxes.get(hitEntityInst.bboxID);
	const WorldDouble3 hitEntityMiddlePosition(hitEntityPosition.x, hitEntityPosition.y + hitEntityBBox.halfHeight, hitEntityPosition.z);

	const bool isPhysicalImpact = (sourceType == CombatResultSourceType::PlayerMeleeAttack) || (sourceType == CombatResultSourceType::PlayerBowProjectile);
	const bool isMagicalImpact = sourceType == CombatResultSourceType::PlayerSpellProjectile;
	if (isPhysicalImpact)
	{
		player.effectsState.invisibilityBreakSeconds = 20.0 / 18.0;
	}

	const DerivedAttributes playerDerivedAttributes = DerivedFromWornAttributes(game.player);

	int sourceDamage = 0;
	ArenaWeaponTypeID playerAttackWeaponTypeID = ArenaItemUtils::FistsWeaponID;
	bool playerAttackUsesWeapon = false;
	bool playerAttackIsArtifactWeapon = false;
	if (sourceType == CombatResultSourceType::PlayerMeleeAttack)
	{
		const ItemDefinitionID playerEquippedWeaponItemDefID = player.getEquippedWeaponItemDefID();
		if (playerEquippedWeaponItemDefID >= 0)
		{
			const ItemDefinition &playerEquippedWeaponItemDef = ItemLibrary::getInstance().getDefinition(playerEquippedWeaponItemDefID);
			const WeaponItemDefinition &weaponItemDef = playerEquippedWeaponItemDef.weapon;
			const int span = std::max(weaponItemDef.damageMax - weaponItemDef.damageMin + 1, 1);
			sourceDamage = weaponItemDef.damageMin + random.next(span);
			playerAttackWeaponTypeID = weaponItemDef.typeID;
			playerAttackUsesWeapon = true;
			playerAttackIsArtifactWeapon = playerEquippedWeaponItemDef.isArtifact;
		}
		else
		{
			sourceDamage = RollFistDamage(player.inventory, random);
		}

		const CharacterRaceDefinition &playerRaceDef = CharacterRaceLibrary::getInstance().getDefinition(player.raceDefID);
		if (playerAttackUsesWeapon)
		{
			sourceDamage += CalcRacialWeaponBonus(playerRaceDef.originalRaceIndex, player.level - 1, false);
		}

		sourceDamage = std::max(1, sourceDamage + playerDerivedAttributes.bonusDamage);
	}
	else if (sourceType == CombatResultSourceType::PlayerBowProjectile)
	{
		sourceDamage = 3 + random.next(8);
		playerAttackWeaponTypeID = 16; // Short/Long Bow (weaponClass 6)
		playerAttackUsesWeapon = true;
		const EntityInstance *projInst = entityChunkManager.entities.tryGet(sourceEntityInstID);
		if ((projInst != nullptr) && (projInst->spellStateID >= 0))
		{
			const EntitySpellState &projSpellState = entityChunkManager.spellStates.get(projInst->spellStateID);
			if (projSpellState.bowDamage > 0)
			{
				sourceDamage = projSpellState.bowDamage;
			}
		}

		const CharacterRaceDefinition &playerRaceDef = CharacterRaceLibrary::getInstance().getDefinition(player.raceDefID);
		sourceDamage += CalcRacialWeaponBonus(playerRaceDef.originalRaceIndex, player.level - 1, true);
		sourceDamage = std::max(1, sourceDamage + playerDerivedAttributes.bonusDamage);
	}
	else if (sourceType == CombatResultSourceType::PlayerSpellProjectile)
	{
		int spellIndex = spellIndexOverride;
		int casterLevel = player.level;
		if ((spellIndex < 0) && (sourceEntityInstID >= 0))
		{
			const EntityInstance &sourceEntityInst = entityChunkManager.entities.get(sourceEntityInstID);
			const EntitySpellState &sourceEntitySpellState = entityChunkManager.spellStates.get(sourceEntityInst.spellStateID);
			spellIndex = sourceEntitySpellState.spellIndex;
			if (sourceEntitySpellState.casterLevel > 0)
			{
				casterLevel = sourceEntitySpellState.casterLevel;
			}
		}

		if ((damageOverride < 0) && (spellIndex >= 0))
		{
			SpellCast::applySpellHit(game, spellIndex, hitEntityInstID, casterLevel);
			return;
		}

		if (damageOverride >= 0)
		{
			sourceDamage = damageOverride;
		}
	}

	const EntityDefinition &hitEntityDef = entityChunkManager.getEntityDef(hitEntityInst.defID);
	const EntityAnimationDefinition &hitEntityAnimDef = hitEntityDef.animDef;
	EntityAnimationInstance &hitEntityAnimInst = entityChunkManager.animInsts.get(hitEntityInst.animInstID);

	EntityCombatState *hitEntityCombatState = nullptr;
	bool canHitEntityBeKilled = false;
	if (hitEntityInst.canBeKilledInCombat())
	{
		hitEntityCombatState = &entityChunkManager.combatStates.get(hitEntityInst.combatStateID);
		canHitEntityBeKilled = !hitEntityCombatState->isInDeathState();
	}

	EntityLockState *hitEntityLockState = nullptr;
	bool canHitEntityLockBeBroken = false;
	if (hitEntityInst.canBeLocked())
	{
		hitEntityLockState = &entityChunkManager.lockStates.get(hitEntityInst.lockStateID);
		canHitEntityLockBeBroken = hitEntityLockState->isLocked;
	}

	if (canHitEntityBeKilled)
	{
		bool isHitEntityTakingDamage = true;

		if (hitEntityDef.type == EntityDefinitionType::Enemy)
		{
			// 2AA1:0298 & 2AA1:02DB: check weapon material vs creature resistance, silver x2 vs undead, and material hit bonus.
			int weaponMaterialIndex = -1;
			bool weaponIsMagic = false;
			if (sourceType == CombatResultSourceType::PlayerBowProjectile)
			{
				const EntityInstance *projInst = entityChunkManager.entities.tryGet(sourceEntityInstID);
				if ((projInst != nullptr) && (projInst->spellStateID >= 0))
				{
					const EntitySpellState &projSpellState = entityChunkManager.spellStates.get(projInst->spellStateID);
					weaponMaterialIndex = projSpellState.bowMaterialIndex;
					weaponIsMagic = projSpellState.bowIsMagic;
					playerAttackIsArtifactWeapon = projSpellState.bowIsArtifact;
				}
			}
			else if (isPhysicalImpact)
			{
				const ItemDefinitionID equippedWeaponDefID = player.getEquippedWeaponItemDefID();
				if (equippedWeaponDefID >= 0)
				{
					const ItemDefinition &wDef = ItemLibrary::getInstance().getDefinition(equippedWeaponDefID);
					if (wDef.type == ItemType::Weapon)
					{
						if ((wDef.weapon.materialDefID >= 0) && (wDef.weapon.materialDefID < 8))
						{
							weaponMaterialIndex = wDef.weapon.materialDefID;
						}
						weaponIsMagic = (wDef.weapon.materialDefID >= 0) || (wDef.weapon.enchantAttribute >= 0) || (wDef.weapon.enchantSpell >= 0) || wDef.isArtifact;
					}
				}
			}

			if (isPhysicalImpact && (hitEntityDef.enemy.type == EnemyEntityDefinitionType::Creature))
			{
				const int creatureID = static_cast<int>(hitEntityDef.enemy.creatureDefID) + 1; // 1-based original creature type
				bool weaponCanHurt = true;
				if ((creatureID >= 0x11) && (creatureID <= 0x13))
				{
					const int minMat = (creatureID - 0x11) + 3;
					weaponCanHurt = weaponIsMagic && (weaponMaterialIndex >= minMat);
				}
				else if ((creatureID >= 0x14) && (creatureID <= 0x17))
				{
					const int idx = creatureID - 0x14;
					if (!weaponIsMagic)
					{
						weaponCanHurt = false;
					}
					else if ((idx == 2) && (weaponMaterialIndex == 2))
					{
						weaponCanHurt = true;
					}
					else
					{
						const int minMat = static_cast<int>(static_cast<int8_t>(exeData.entities.creatureMinWeaponMaterials[idx]));
						weaponCanHurt = (weaponMaterialIndex >= minMat);
					}
				}

				if (!weaponCanHurt)
				{
					audioManager.playSoundOneShot(ArenaSoundName::Clank, hitEntityMiddlePosition);
					return;
				}
			}

			// 1194:3621 & 2AA1:060F: ATTACK_MOD and DEFENCE_MOD are (agi256 - 128) on the 256 scale.
			const int playerHitBonus = ArenaStatUtils::scale100To256(player.getAttributeCurrent(3)) - 128;
			const int playerLuckBonus = CalcLuckModifier(ArenaStatUtils::scale100To256(player.getAttributeCurrent(7)));

			int hitEntityOriginalClassIndex = -1;
			int blessingBonus = 0;
			int hitEntityDefenseBonus = 0;
			int hitEntityLuckBonus = 0;
			int hitEntityArmorRating = 0;
			if (hitEntityDef.enemy.type == EnemyEntityDefinitionType::Human)
			{
				const CharacterClassDefinitionID hitHumanEnemyCharClassDefID = hitEntityDef.enemy.human.charClassDefID;
				const CharacterClassDefinition &hitEntityCharClassDef = CharacterClassLibrary::getInstance().getDefinition(hitHumanEnemyCharClassDefID);
				hitEntityOriginalClassIndex = hitEntityCharClassDef.originalClassIndex;

				// The original also adds it when the player is the one hit; only the player's blows get it here.
				blessingBonus = player.getBlessing(game.gameState.getArenaMinutes());

				const int humanRaceIdx = (game.gameState.getProvinceDefinition().originalProvinceIndex % 8) * 2;
				const int humanAgi = static_cast<int>(exeData.entities.raceAttributes[humanRaceIdx][3]);
				const int humanLck = static_cast<int>(exeData.entities.raceAttributes[humanRaceIdx][7]);
				hitEntityDefenseBonus = humanAgi - 128;
				hitEntityLuckBonus = CalcLuckModifier(humanLck);

				if (hitEntityInst.itemInventoryInstID >= 0)
				{
					const ItemInventory &humanInv = entityChunkManager.itemInventories.get(hitEntityInst.itemInventoryInstID);
					hitEntityArmorRating = ArenaItemUtils::getLocationArmorRating(humanInv, ItemCondition::rollHitLocation(game.arenaRandom), exeData);
				}
			}
			else if (hitEntityDef.enemy.type == EnemyEntityDefinitionType::Creature)
			{
				const int creatureIndex = static_cast<int>(hitEntityDef.enemy.creatureDefID);
				if ((creatureIndex >= 0) && (creatureIndex < static_cast<int>(std::size(exeData.entities.creatureAttributes))))
				{
					const int creatureAgi = static_cast<int>(exeData.entities.creatureAttributes[creatureIndex][3]);
					const int creatureLck = static_cast<int>(exeData.entities.creatureAttributes[creatureIndex][7]);
					hitEntityDefenseBonus = creatureAgi - 128;
					hitEntityLuckBonus = CalcLuckModifier(creatureLck);
				}
			}

			int weaponWearDamage = sourceDamage;
			if (isPhysicalImpact)
			{
				const CharacterRaceDefinition &playerRaceDef = CharacterRaceLibrary::getInstance().getDefinition(player.raceDefID);
				const CharacterClassDefinition &playerCharClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
				const int playerLevelByte = std::max(player.level - 1, 0);
				const int defenderLevelByte = std::max(hitEntityCombatState->level - 1, 0);
				isHitEntityTakingDamage = ArenaCombatUtils::isMeleeHitSuccessful(playerLevelByte, playerRaceDef.originalRaceIndex, playerHitBonus, playerLuckBonus, defenderLevelByte, hitEntityOriginalClassIndex, hitEntityDefenseBonus, hitEntityLuckBonus, playerLevelByte, blessingBonus, hitEntityArmorRating, game.arenaRandom);
				if (isHitEntityTakingDamage)
				{
					const bool isMissile = (sourceType == CombatResultSourceType::PlayerBowProjectile);
					const int critMult = RollCriticalMultiplier(playerCharClassDef, playerLevelByte, isMissile, game.arenaRandom);
					if (critMult > 1)
					{
						sourceDamage *= critMult;
						GameWorldUI::setActionText("Critical hit!");
					}

					// 2AA1:0525: Ranger (originalClassIndex 0x0E) adds level to weapon damage.
					if ((playerCharClassDef.originalClassIndex == 0x0E) && playerAttackUsesWeapon)
					{
						sourceDamage += player.level;
					}

					// 2AA1:017C: Silver (material 2) deals double damage to creatures in the slay table (DGROUP 8298) after hit succeeds.
					if ((weaponMaterialIndex == 2) && (hitEntityDef.enemy.type == EnemyEntityDefinitionType::Creature))
					{
						const int creatureID = static_cast<int>(hitEntityDef.enemy.creatureDefID) + 1;
						for (const uint8_t slayID : exeData.entities.undeadCreatureIDs)
						{
							if (static_cast<int>(slayID) == creatureID)
							{
								sourceDamage *= 2;
								break;
							}
						}
					}

					// Weapon wear uses damage before Skeleton 1/2 and Artifact x3 multipliers.
					weaponWearDamage = sourceDamage;

					// 2AA1:0325: Skeleton (creature ID 7) takes half damage from edged/piercing/bow weapons (weaponClass 1, 5, 6).
					if (hitEntityDef.enemy.type == EnemyEntityDefinitionType::Creature)
					{
						const int creatureID = static_cast<int>(hitEntityDef.enemy.creatureDefID) + 1;
						const int weaponClass = GetWeaponClassFromTypeID(playerAttackWeaponTypeID);
						if ((creatureID == 7) && ((weaponClass == 1) || (weaponClass == 5) || (weaponClass == 6)))
						{
							sourceDamage = std::max(1, sourceDamage >> 1);
						}
					}

					// 2AA1:0956 & weapon_enchantments (effects.rs): passive effects of equipped artifact weapons (0x84, 0x85, 0x88).
					if (playerAttackIsArtifactWeapon && player.artifactHeld)
					{
						const int step = player.artifactHeldStep;
						if ((step >= 0) && (step < static_cast<int>(std::size(exeData.quests.artifactPieces))))
						{
							const uint8_t piece = exeData.quests.artifactPieces[step];
							if (piece == 0x84)
							{
								// Ebony Blade: vampiric heal for half damage dealt.
								const int heal = std::max(1, sourceDamage >> 1);
								player.currentHealth = std::min(player.currentHealth + static_cast<double>(heal), player.maxHealth);
							}
							else if (piece == 0x85)
							{
								sourceDamage *= 3;
							}
							else if (piece == 0x88)
							{
								sourceDamage *= 3;
								const bool targetIsKnight = (hitEntityDef.enemy.type == EnemyEntityDefinitionType::Human) && (hitEntityOriginalClassIndex == 0x11);
								int targetTierC = 12;
								if (hitEntityDef.enemy.type == EnemyEntityDefinitionType::Creature)
								{
									const int creatureIndex = static_cast<int>(hitEntityDef.enemy.creatureDefID);
									if ((creatureIndex >= 0) && (creatureIndex < static_cast<int>(std::size(exeData.entities.creatureAttributes))))
									{
										targetTierC = ArenaStatUtils::scale256To100(static_cast<int>(exeData.entities.creatureAttributes[creatureIndex][2])) / 4;
									}
								}
								else if (hitEntityDef.enemy.type == EnemyEntityDefinitionType::Human)
								{
									const int humanRaceIdx = (game.gameState.getProvinceDefinition().originalProvinceIndex % 8) * 2;
									targetTierC = ArenaStatUtils::scale256To100(static_cast<int>(exeData.entities.raceAttributes[humanRaceIdx][2])) / 4;
								}

								if (!targetIsKnight && (static_cast<int>(game.arenaRandom.next() % 100) >= targetTierC))
								{
									hitEntityCombatState->paralysisSecondsRemaining = std::max(hitEntityCombatState->paralysisSecondsRemaining, 10.0);
									GameWorldUI::wearArtifact(game, 800);
								}
							}
						}
					}
				}
			}
			else if (isMagicalImpact)
			{
				isHitEntityTakingDamage = true;
			}

			if (isHitEntityTakingDamage && isPhysicalImpact && playerAttackUsesWeapon)
			{
				const int gearSlot = player.getEquippedWeaponInventorySlotIndex();
				WearPlayerGear(game, player, gearSlot, weaponWearDamage);
			}
		}

		if (isHitEntityTakingDamage)
		{
			hitEntityCombatState->health = std::max(hitEntityCombatState->health - sourceDamage, 0.0);
			GameWorldUI::tryQuestSurrender(game, hitEntityInstID);

			// Arbitrary height where the swing is hitting.
			const double hitVfxHeightBias = std::min(PlayerConstants::TOP_OF_HEAD_HEIGHT * 0.60, hitEntityBBox.halfHeight);

			// Avoid z-fighting with entity.
			const Double2 hitVfxPositionBias = -player.getGroundDirectionXZ() * 0.05;

			const WorldDouble3 hitVfxPosition(
				hitEntityPosition.x + hitVfxPositionBias.x,
				hitEntityPosition.y + hitVfxHeightBias,
				hitEntityPosition.z + hitVfxPositionBias.y);

			EntityInitInfo hitVfxEntityInitInfo;
			if (isPhysicalImpact)
			{
				hitVfxEntityInitInfo = CombatLogic::getPhysicalHitVfxEntityInitInfo(hitEntityDef, hitVfxPosition);
			}
			else if (isMagicalImpact)
			{
				int spellIndex = spellIndexOverride;
				if ((spellIndex < 0) && (sourceEntityInstID >= 0))
				{
					const EntityInstance &sourceEntityInst = entityChunkManager.entities.get(sourceEntityInstID);
					const EntitySpellState &sourceEntitySpellState = entityChunkManager.spellStates.get(sourceEntityInst.spellStateID);
					spellIndex = sourceEntitySpellState.spellIndex;
				}

				int visualIndex = 0;
				if (sourceEntityInstID >= 0)
				{
					const EntityInstance &sourceEntityInst = entityChunkManager.entities.get(sourceEntityInstID);
					const EntitySpellState &sourceEntitySpellState = entityChunkManager.spellStates.get(sourceEntityInst.spellStateID);
					visualIndex = sourceEntitySpellState.visualIndex;
				}
				else if (spellIndex >= 0)
				{
					const ArenaTypes::SpellData *spell = nullptr;
					if ((spellIndex >= 0) && (spellIndex < Player::StandardSpellCount))
					{
						spell = &BinaryAssetLibrary::getInstance().getStandardSpells()[spellIndex];
					}
					else
					{
						const int slot = spellIndex - Player::StandardSpellCount;
						if ((slot >= 0) && (slot < Player::CustomSpellCount) && game.player.customSpellKnown[slot])
						{
							spell = &game.player.customSpells[slot];
						}
					}

					const int element = (spell != nullptr) ? spell->element : 0;
					visualIndex = SpellCast::visualIndex(element, game.arenaRandom);
				}

				hitVfxEntityInitInfo = CombatLogic::getSpellExplosionEntityInitInfo(visualIndex, hitVfxPosition);
			}

			if (hitVfxEntityInitInfo.defID >= 0)
			{
				gameState.queueEntityInstantiate(hitVfxEntityInitInfo);
			}

			if (hitEntityCombatState->health == 0.0)
			{
				CombatLogic::onEntityKilled(game, hitEntityInstID);
			}
		}
		else
		{
			if (isPhysicalImpact)
			{
				audioManager.playSoundOneShot(ArenaSoundName::Clank, hitEntityMiddlePosition);
			}
		}
	}
	else if (canHitEntityLockBeBroken)
	{
		// weapon.rs:420: chest bash toughness is 0x32 (50 = lockLevel 10 * 5).
		if (sourceType == CombatResultSourceType::PlayerMeleeAttack)
		{
			if (!playerAttackUsesWeapon)
			{
				if (!game.options.getMisc_ImmuneToDamage())
				{
					const double selfDamage = ArenaPlayerUtils::getSelfDamageFromDoorBashWithFists(random);
					player.currentHealth = std::max(player.currentHealth - selfDamage, 0.0);
					if (player.currentHealth == 0.0)
					{
						GameWorldUiController::onHealthDepleted(game);
						return;
					}
				}
			}
			else
			{
				WearPlayerGear(game, player, player.getEquippedWeaponInventorySlotIndex(), std::max(sourceDamage, 1));
			}
		}

		const bool isLockBashSuccessful = ArenaPlayerUtils::isDoorBashSuccessful(std::max(sourceDamage, 1), 10, player.getAttributeCurrent(0), random);

		if (isLockBashSuccessful)
		{
			hitEntityLockState->isLocked = false;

			const std::optional<int> unlockedAnimDefStateIndex = hitEntityAnimDef.findStateIndex(EntityAnimationUtils::STATE_UNLOCKED.c_str());
			DebugAssert(unlockedAnimDefStateIndex.has_value());
			hitEntityAnimInst.setStateIndex(*unlockedAnimDefStateIndex);
			audioManager.playSoundOneShot(ArenaSoundName::Lock, hitEntityMiddlePosition);
		}

		audioManager.playSoundOneShot(ArenaSoundName::Bash, hitEntityMiddlePosition);
		if (gameState.getActiveMapType() == MapType::City)
		{
			gameState.queueCityGuardEncounter(game, true);
		}
	}
}

void CombatLogic::onEntityKilled(Game &game, EntityInstanceID entityInstID)
{
	EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	const EntityInstance *entityInst = entityChunkManager.entities.tryGet(entityInstID);
	if ((entityInst == nullptr) || (entityInst->combatStateID < 0))
	{
		return;
	}

	EntityCombatState &combatState = entityChunkManager.combatStates.get(entityInst->combatStateID);
	if (combatState.isInDeathState())
	{
		return;
	}

	combatState.health = 0.0;
	combatState.isDying = true;

	if (entityInst->behaviorStateID < 0)
	{
		return;
	}

	const EntityDefinition &entityDef = entityChunkManager.getEntityDef(entityInst->defID);
	const EntityBehaviorState &behaviorState = entityChunkManager.behaviorStates.get(entityInst->behaviorStateID);
	Player &player = game.player;
	GameState &gameState = game.gameState;
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();

	if (behaviorState.isCitizen())
	{
		GameWorldUiController::onCitizenKilled(game);
		gameState.queueCityGuardEncounter(game, true);
	}
	else if (behaviorState.isCreature())
	{
		DebugAssert(entityDef.enemy.type == EnemyEntityDefinitionType::Creature);
		const CreatureDefinition &creatureDef = CreatureDefinitionLibrary::getInstance().getDefinition(entityDef.enemy.creatureDefID);
		// 1194:8CEE. Base dword plus the per-hit-point byte times this creature's rolled hit points. The product is 16-bit.
		const int rolledHitPoints = std::max(combatState.maxHealth, 0);
		const uint16_t experiencePerHitPoint = static_cast<uint16_t>(creatureDef.expMultiplier);
		const uint16_t hitPointExperience = static_cast<uint16_t>(experiencePerHitPoint * static_cast<uint16_t>(rolledHitPoints));
		const int creatureCalculatedExperience = creatureDef.baseExp + hitPointExperience;
		player.experience += creatureCalculatedExperience;
		DebugLogFormat("%s gave %d XP.", creatureDef.name, creatureCalculatedExperience);
		GameWorldUI::noticeGuardKill(entityDef.enemy.creatureDefID);
	}
	else if (behaviorState.isHumanEnemy())
	{
		const int hitHumanEnemyLevel = std::max(combatState.level, 1);
		DebugAssert(entityDef.enemy.type == EnemyEntityDefinitionType::Human);
		const CharacterClassDefinitionID hitHumanEnemyCharClassDefID = entityDef.enemy.human.charClassDefID;
		const CharacterClassDefinition &hitEntityCharClassDef = CharacterClassLibrary::getInstance().getDefinition(hitHumanEnemyCharClassDefID);
		const int humanEnemyCalculatedExperience = ArenaEntityUtils::getHumanEnemyExperience(hitHumanEnemyLevel, hitHumanEnemyCharClassDefID, exeData);
		player.experience += humanEnemyCalculatedExperience;
		DebugLogFormat("%s gave %d XP.", hitEntityCharClassDef.name, humanEnemyCalculatedExperience);
	}
}

void CombatLogic::onPlayerHitByEntity(EntityInstanceID sourceEntityInstID, Game &game)
{
	const EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	AudioManager &audioManager = game.audioManager;
	Random &random = game.random;
	ArenaRandom &arenaRandom = game.arenaRandom;
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();

	const EntityInstance &entityInst = entityChunkManager.entities.get(sourceEntityInstID);
	const EntityDefinition &entityDef = entityChunkManager.getEntityDef(entityInst.defID);

	int entityCombatLevel = 0;
	int entityStrengthDrain = 0;
	if (entityInst.canBeKilledInCombat())
	{
		const EntityCombatState &entityCombatState = entityChunkManager.combatStates.get(entityInst.combatStateID);
		entityCombatLevel = std::max(entityCombatState.level - 1, 0);
		if (entityCombatState.strengthDrainSecondsRemaining > 0.0)
		{
			entityStrengthDrain = entityCombatState.strengthDrainAmount;
		}
	}

	int entityRaceID = -1; // -1 for creatures (no human racial bonus)
	int entityHitBonus = 0;
	int entityLuckBonus = 0;
	int humanDamageMod = 0;
	if (entityDef.type == EntityDefinitionType::Enemy)
	{
		if (entityDef.enemy.type == EnemyEntityDefinitionType::Creature)
		{
			const int creatureIndex = static_cast<int>(entityDef.enemy.creatureDefID);
			if ((creatureIndex >= 0) && (creatureIndex < static_cast<int>(std::size(exeData.entities.creatureAttributes))))
			{
				const int creatureAgi = static_cast<int>(exeData.entities.creatureAttributes[creatureIndex][3]);
				const int creatureLck = static_cast<int>(exeData.entities.creatureAttributes[creatureIndex][7]);
				entityHitBonus = creatureAgi - 128;
				entityLuckBonus = CalcLuckModifier(creatureLck);
			}
		}
		else
		{
			entityRaceID = game.gameState.getProvinceDefinition().originalProvinceIndex % 8;
			const int humanRaceRow = entityRaceID * 2;
			const int humanStr = static_cast<int>(exeData.entities.raceAttributes[humanRaceRow][0]);
			const int humanAgi = static_cast<int>(exeData.entities.raceAttributes[humanRaceRow][3]);
			const int humanLck = static_cast<int>(exeData.entities.raceAttributes[humanRaceRow][7]);
			entityHitBonus = humanAgi - 128;
			entityLuckBonus = CalcLuckModifier(humanLck);
			humanDamageMod = (humanStr - 128 + 6) / 13;
		}
	}

	Player &player = game.player;
	const CharacterClassDefinition &playerCharClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
	const int originalPlayerClassIndex = playerCharClassDef.originalClassIndex;

	// 1194:3621 & 2AA1:060F: DEFENCE_MOD is (agi256 - 128) on the 256 scale.
	const int playerDefenseBonus = ArenaStatUtils::scale100To256(player.getAttributeCurrent(3)) - 128;
	const int playerLuckBonus = CalcLuckModifier(ArenaStatUtils::scale100To256(player.getAttributeCurrent(7)));

	const int playerLevelByte = std::max(player.level - 1, 0);
	const int hitLocation = ItemCondition::rollHitLocation(arenaRandom);
	const int playerArmorRating = PlayerArmorRatingAtLocation(player, hitLocation);
	const bool isPlayerHit = ArenaCombatUtils::isMeleeHitSuccessful(entityCombatLevel, entityRaceID, entityHitBonus, entityLuckBonus, playerLevelByte, originalPlayerClassIndex, playerDefenseBonus, playerLuckBonus, playerLevelByte, 0, playerArmorRating, arenaRandom);
	if (!isPlayerHit)
	{
		// 2AA1:00D8 (attack.rs:53): a missed enemy blow plays no metallic weapon clank.
		return;
	}

	int damageAmount = 0;

	DebugAssert(entityDef.type == EntityDefinitionType::Enemy);
	const EnemyEntityDefinition &enemyDef = entityDef.enemy;

	if (enemyDef.type == EnemyEntityDefinitionType::Human)
	{
		const ItemInventory &humanEnemyItemInventory = entityChunkManager.itemInventories.get(entityInst.itemInventoryInstID);

		int humanEnemyEquippedWeaponInventorySlotIndex;
		const bool humanEnemyHasWeaponEquipped = humanEnemyItemInventory.findFirstValidSlotDefIf(
			[](const ItemDefinition &itemDef)
		{
			return itemDef.type == ItemType::Weapon;
		}, &humanEnemyEquippedWeaponInventorySlotIndex);

		if (humanEnemyHasWeaponEquipped)
		{
			const ItemDefinitionID humanEnemyEquippedWeaponItemDefID = humanEnemyItemInventory.getSlot(humanEnemyEquippedWeaponInventorySlotIndex).defID;
			const ItemDefinition &humanEnemyEquippedWeaponItemDef = ItemLibrary::getInstance().getDefinition(humanEnemyEquippedWeaponItemDefID);
			const WeaponItemDefinition &humanEnemyEquippedWeaponDef = humanEnemyEquippedWeaponItemDef.weapon;
			const int span = std::max(humanEnemyEquippedWeaponDef.damageMax - humanEnemyEquippedWeaponDef.damageMin + 1, 1);
			damageAmount = humanEnemyEquippedWeaponDef.damageMin + random.next(span);
			damageAmount += CalcRacialWeaponBonus(entityRaceID, std::max(entityCombatLevel, 0), false);
		}
		else
		{
			damageAmount = RollFistDamage(humanEnemyItemInventory, random);
		}

		damageAmount = std::max(1, damageAmount + humanDamageMod);

		const CharacterClassDefinition &humanEnemyClassDef = CharacterClassLibrary::getInstance().getDefinition(enemyDef.human.charClassDefID);
		const int enemyCritMult = RollCriticalMultiplier(humanEnemyClassDef, std::max(entityCombatLevel, 0), false, arenaRandom);
		if (enemyCritMult > 1)
		{
			damageAmount *= enemyCritMult;
		}
		if (humanEnemyHasWeaponEquipped && (humanEnemyClassDef.originalClassIndex == 0x0E))
		{
			damageAmount += std::max(entityCombatLevel + 1, 1);
		}
	}
	else
	{
		const CreatureDefinition &creatureDef = CreatureDefinitionLibrary::getInstance().getDefinition(enemyDef.creatureDefID);
		damageAmount = creatureDef.minDamage + random.next(creatureDef.maxDamage - creatureDef.minDamage + 1);

		const int originalCreatureIndex = static_cast<int>(enemyDef.creatureDefID);
		const CharacterRaceDefinition &playerRaceDef = CharacterRaceLibrary::getInstance().getDefinition(player.raceDefID);

		const bool isPlayerPoisonResistEffectActive = (player.effectsState.resistSeconds[2] > 0.0) && (player.effectsState.resistPercent[2] > 0);
		// 1194:1408 / 2AA1:03B3 (character.rs, effects.rs): TIER_B = to100(end256 >> 2) = current Endurance / 4.
		const int playerPoisonSavingThrow = std::max(player.getAttributeCurrent(5) / 4, 1);
		const bool isHitLocationArmored = IsPlayerHitLocationArmored(player, hitLocation);

		int diseaseID;
		double diseaseSecondsRemaining;
		double paralysisSecondsRemaining;
		ArenaEntityUtils::paralysisOrDiseaseOnHit(originalCreatureIndex, playerRaceDef.originalRaceIndex, originalPlayerClassIndex,
			isPlayerPoisonResistEffectActive, isHitLocationArmored, playerPoisonSavingThrow, arenaRandom, exeData, &diseaseID, &diseaseSecondsRemaining,
			&paralysisSecondsRemaining);

		if (diseaseID >= 0)
		{
			player.effectsState.applyDisease(diseaseID, diseaseSecondsRemaining);
		}

		if (paralysisSecondsRemaining > 0.0)
		{
			player.effectsState.applyParalysis(paralysisSecondsRemaining);
		}
	}

	if (entityStrengthDrain > 0 && damageAmount > 0)
	{
		const int penalty = std::max(1, entityStrengthDrain / 5);
		damageAmount = std::max(1, damageAmount - penalty);
	}

	WearPlayerArmor(game, player, damageAmount, hitLocation);
	// Wear held non-equipped (or accessory/trinket) artifact if not already worn as armor/shield.
	bool artifactIsEquippedArmorOrShield = false;
	for (int i = 0; i < player.inventory.getTotalSlotCount(); i++)
	{
		const ItemInstance &inst = player.inventory.getSlot(i);
		if (inst.isValid() && inst.isEquipped)
		{
			const ItemDefinition &def = ItemLibrary::getInstance().getDefinition(inst.defID);
			if (def.isArtifact && ((def.type == ItemType::Armor) || (def.type == ItemType::Shield)))
			{
				artifactIsEquippedArmorOrShield = true;
				break;
			}
		}
	}
	if (!artifactIsEquippedArmorOrShield)
	{
		GameWorldUI::wearArtifact(game, std::max(1, damageAmount / 2));
	}

	if (game.options.getMisc_ImmuneToDamage())
	{
		damageAmount = 0;
	}

	// 2AA1:0142 / effects.rs:632: Magic Shield (+41Ch / spellAbsorb) absorbs physical melee damage too.
	if ((damageAmount > 0) && (player.effectsState.spellAbsorb > 0))
	{
		const int absorbed = std::min(player.effectsState.spellAbsorb, damageAmount);
		player.effectsState.spellAbsorb -= absorbed;
		damageAmount -= absorbed;
	}

	if (damageAmount > 0)
	{
		player.currentHealth = std::max(player.currentHealth - damageAmount, 0.0);
		GameWorldUI::showPlayerHurt();
	}

	audioManager.playSoundOneShot(ArenaSoundName::PlayerHit);
}

void CombatLogic::onPlayerHitBySpellProjectile(EntityInstanceID casterEntityInstID, EntityInstanceID projectileEntityInstID, Game &game)
{
	const EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	int spellIndex = -1;
	int casterLevel = 1;
	const EntityInstance *projInst = entityChunkManager.entities.tryGet(projectileEntityInstID);
	if ((projInst != nullptr) && (projInst->spellStateID >= 0))
	{
		const EntitySpellState &spellState = entityChunkManager.spellStates.get(projInst->spellStateID);
		spellIndex = spellState.spellIndex;
		casterLevel = spellState.casterLevel;
	}

	if (spellIndex >= 0)
	{
		SpellCast::applyEnemySpellHit(game, spellIndex, casterLevel, casterEntityInstID);
	}
}
