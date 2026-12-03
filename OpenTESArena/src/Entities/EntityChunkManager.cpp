#include <algorithm>
#include <cmath>

#include "Jolt/Jolt.h"
#include "Jolt/Physics/Body/BodyCreationSettings.h"
#include "Jolt/Physics/Collision/Shape/CapsuleShape.h"

#include "ArenaAnimUtils.h"
#include "ArenaCitizenUtils.h"
#include "ArenaEntityUtils.h"
#include "EntityChunkManager.h"
#include "EntityObservedResult.h"
#include "../Assets/ArenaSoundName.h"
#include "../Assets/BinaryAssetLibrary.h"
#include "../Assets/MIFUtils.h"
#include "../Assets/TextAssetLibrary.h"
#include "../Assets/TextureManager.h"
#include "../Audio/AudioManager.h"
#include "../Collision/PhysicsLayer.h"
#include "../Combat/CombatLogic.h"
#include "../Game/Game.h"
#include "../Interface/GameWorldUiState.h"
#include "../Items/ItemLibrary.h"
#include "../Math/Constants.h"
#include "../Math/RandomUtils.h"
#include "../Math/Random.h"
#include "../Player/ArenaPlayerUtils.h"
#include "../Player/Player.h"
#include "../Player/PlayerLogic.h"
#include "../Player/WeaponAnimationLibrary.h"
#include "../Rendering/Renderer.h"
#include "../Spells/SpellCast.h"
#include "../Stats/ArenaStatUtils.h"
#include "../Stats/CharacterClassLibrary.h"
#include "../Voxels/ArenaVoxelUtils.h"
#include "../Voxels/VoxelChunk.h"
#include "../Voxels/VoxelChunkManager.h"
#include "../World/CardinalDirection.h"
#include "../World/ChunkUtils.h"
#include "../World/LevelDefinition.h"
#include "../World/LevelInfoDefinition.h"
#include "../World/MapDefinition.h"
#include "../World/MapType.h"

#include "components/utilities/Enum.h"
#include "components/utilities/String.h"

namespace
{
	constexpr double EnemyToPlayerDetectionCloseDistance = 4.0;
	constexpr double EnemyToPlayerDetectionCloseDistanceSqr = EnemyToPlayerDetectionCloseDistance * EnemyToPlayerDetectionCloseDistance;
	constexpr double EnemyToPlayerDetectionSightDistance = 10.0;
	constexpr double EnemyToPlayerDetectionSightDistanceSqr = EnemyToPlayerDetectionSightDistance * EnemyToPlayerDetectionSightDistance;
	constexpr double EnemyToPlayerDetectionMaxDistance = 14.0;
	constexpr double EnemyToPlayerDetectionMaxDistanceSqr = EnemyToPlayerDetectionMaxDistance * EnemyToPlayerDetectionMaxDistance;
	// 0000:1E1C (actors.rs:847): actor_close threshold is 0xAA = 170 / 128 = 1.33 voxels.
	constexpr double EnemyToPlayerMeleeAttackMinDistance = 1.33;
	constexpr double EnemyToPlayerMeleeAttackMinDistanceSqr = EnemyToPlayerMeleeAttackMinDistance * EnemyToPlayerMeleeAttackMinDistance;
	constexpr double EnemyToPlayerMeleeAttackMaxDistance = 1.45;
	constexpr double EnemyToPlayerMeleeAttackMaxDistanceSqr = EnemyToPlayerMeleeAttackMaxDistance * EnemyToPlayerMeleeAttackMaxDistance;

	// 0000:1CEE. People always lose the player. These creature ids keep attacking.
	bool CreatureIgnoresInvisibility(const EntityDefinition &entityDef)
	{
		if ((entityDef.type != EntityDefinitionType::Enemy) || (entityDef.enemy.type != EnemyEntityDefinitionType::Creature))
		{
			return false;
		}

		const int creatureID = entityDef.enemy.creatureDefID + 1;
		switch (creatureID)
		{
		case 0x0C:
		case 0x0F:
		case 0x14:
		case 0x16:
		case 0x17:
		case 0x2A:
			return true;
		default:
			return false;
		}
	}

	bool TryCreatePhysicsCollider(const WorldDouble3 &feetPosition, double colliderHeight, bool isTransformStatic, bool hasBehavior, bool isSensor, JPH::PhysicsSystem &physicsSystem, JPH::BodyID *outBodyID)
	{
		JPH::BodyInterface &bodyInterface = physicsSystem.GetBodyInterface();

		const double capsuleHalfTotalHeight = colliderHeight * 0.50;
		const double capsuleRadius = std::min(capsuleHalfTotalHeight, 0.20);
		const double capsuleCylinderHeight = std::max(colliderHeight - (capsuleRadius * 2.0), 0.0);
		const double capsuleCylinderHalfHeight = capsuleCylinderHeight * 0.50;
		DebugAssert(capsuleCylinderHalfHeight >= 0.0);

		JPH::CapsuleShapeSettings capsuleShapeSettings(static_cast<float>(capsuleCylinderHalfHeight), static_cast<float>(capsuleRadius));
		capsuleShapeSettings.SetEmbedded(); // Marked embedded to prevent it from being freed when its ref count reaches 0.
		// @todo: make sure this ^ isn't leaking when we remove/destroy the body

		JPH::ShapeSettings::ShapeResult capsuleShapeResult = capsuleShapeSettings.Create();
		if (capsuleShapeResult.HasError())
		{
			DebugLogErrorFormat("Couldn't create Jolt capsule shape settings: %s", capsuleShapeResult.GetError().c_str());
			return false;
		}

		JPH::ShapeRefC capsuleShape = capsuleShapeResult.Get();
		const JPH::RVec3 capsuleJoltPos(
			static_cast<float>(feetPosition.x),
			static_cast<float>(feetPosition.y + capsuleHalfTotalHeight),
			static_cast<float>(feetPosition.z));
		const JPH::Quat capsuleJoltQuat = JPH::Quat::sRotation(JPH::Vec3Arg::sAxisY(), 0.0f);
		
		JPH::EMotionType motionType = JPH::EMotionType::Kinematic;
		if (isTransformStatic)
		{
			motionType = JPH::EMotionType::Static;
		}
		else if (hasBehavior)
		{
			motionType = JPH::EMotionType::Dynamic;
		}

		const JPH::ObjectLayer capsuleObjectLayer = isSensor ? PhysicsLayers::SENSOR : PhysicsLayers::MOVING;
		JPH::BodyCreationSettings capsuleSettings(capsuleShape, capsuleJoltPos, capsuleJoltQuat, motionType, capsuleObjectLayer);
		capsuleSettings.mIsSensor = isSensor;

		if (hasBehavior) // Enemies/citizens.
		{
			capsuleSettings.mAllowedDOFs = JPH::EAllowedDOFs::TranslationX | JPH::EAllowedDOFs::TranslationZ; // Constant Y position.
			capsuleSettings.mAllowSleeping = false;
			capsuleSettings.mFriction = 1.0f;
			capsuleSettings.mLinearDamping = 10.0f; // Avoid sliding.
			capsuleSettings.mGravityFactor = 0.0f;
		}
		else
		{
			capsuleSettings.mLinearDamping = 0.0f; // Keep projectiles from slowing down due to air resistance.
		}

		const JPH::Body *capsule = bodyInterface.CreateBody(capsuleSettings);
		if (capsule == nullptr)
		{
			const uint32_t totalBodyCount = physicsSystem.GetNumBodies();
			DebugLogErrorFormat("Couldn't create Jolt body for entity (total: %d).", totalBodyCount);
			return false;
		}

		const JPH::BodyID &capsuleBodyID = capsule->GetID();
		bodyInterface.AddBody(capsuleBodyID, JPH::EActivation::Activate); // @todo: inefficient to add one at a time
		*outBodyID = capsuleBodyID;
		return true;
	}

	Buffer<ScopedObjectTextureRef> MakeAnimTextureRefs(const EntityAnimationDefinition &animDef, TextureManager &textureManager, Renderer &renderer)
	{
		const int keyframeCount = animDef.keyframeCount;
		Buffer<ScopedObjectTextureRef> animTextureRefs(keyframeCount);

		for (int i = 0; i < keyframeCount; i++)
		{
			const EntityAnimationDefinitionKeyframe &keyframe = animDef.keyframes[i];
			const TextureAsset &textureAsset = keyframe.textureAsset;
			const std::optional<TextureBuilderID> textureBuilderID = textureManager.tryGetTextureBuilderID(textureAsset);
			if (!textureBuilderID.has_value())
			{
				DebugLogWarningFormat("Couldn't load entity anim texture \"%s\".", textureAsset.filename.c_str());
				continue;
			}

			const TextureBuilder &textureBuilder = textureManager.getTextureBuilderHandle(*textureBuilderID);
			const ObjectTextureID textureID = renderer.createObjectTexture(textureBuilder.width, textureBuilder.height, textureBuilder.bytesPerTexel);
			if (textureID < 0)
			{
				DebugLogWarningFormat("Couldn't create entity anim texture \"%s\".", textureAsset.filename.c_str());
				continue;
			}

			if (!renderer.populateObjectTexture(textureID, textureBuilder.bytes))
			{
				DebugLogWarningFormat("Couldn't populate entity anim texture \"%s\".", textureAsset.filename.c_str());
			}

			ScopedObjectTextureRef textureRef(textureID, renderer);
			animTextureRefs.set(i, std::move(textureRef));
		}

		return animTextureRefs;
	}

	double GetElevatedPlatformHeight(const VoxelShapeDefinition &voxelShapeDef, double ceilingScale)
	{
		if (!voxelShapeDef.isElevatedPlatform)
		{
			return 0.0;
		}

		DebugAssert(voxelShapeDef.type == VoxelShapeType::Box);
		const double shapeYPos = voxelShapeDef.box.yOffset + voxelShapeDef.box.height;
		return MeshUtils::getScaledVertexY(shapeYPos, voxelShapeDef.scaleType, ceilingScale);
	}

	// 0000:234B (actors.rs): checks whether any solid wall or closed door blocks line-of-sight between two XZ points at y = 1.
	bool HasLineOfSightToPlayer(const WorldDouble2 &fromXZ, const WorldDouble2 &toXZ, const VoxelChunkManager &voxelChunkManager)
	{
		const Double2 delta = toXZ - fromXZ;
		const double dist = delta.length();
		if (dist < 0.25)
		{
			return true;
		}

		const int steps = std::max(static_cast<int>(std::ceil(dist * 3.0)), 1);
		for (int i = 1; i < steps; i++)
		{
			const double t = static_cast<double>(i) / static_cast<double>(steps);
			const WorldDouble2 sample = fromXZ + (delta * t);
			const CoordDouble2 coord = VoxelUtils::worldPointToCoord(sample);
			const VoxelChunk *chunk = voxelChunkManager.findChunkAtPosition(coord.chunk);
			if (chunk == nullptr)
			{
				continue;
			}

			const VoxelInt2 voxelXZ = VoxelUtils::pointToVoxel(coord.point);
			if (!chunk->isValidVoxel(voxelXZ.x, 1, voxelXZ.y))
			{
				continue;
			}

			const VoxelTraitsDefID traitsDefID = chunk->traitsDefIDs.get(voxelXZ.x, 1, voxelXZ.y);
			const ArenaVoxelType voxelType = chunk->traitsDefs[traitsDefID].type;
			if ((voxelType == ArenaVoxelType::Wall) || (voxelType == ArenaVoxelType::Diagonal))
			{
				return false;
			}

			if (voxelType == ArenaVoxelType::Door)
			{
				int doorAnimInstIndex = -1;
				if (!chunk->tryGetDoorAnimInstIndex(voxelXZ.x, 1, voxelXZ.y, &doorAnimInstIndex))
				{
					return false;
				}
				if (chunk->doorAnimInsts[doorAnimInstIndex].percentOpen < 0.5)
				{
					return false;
				}
			}
		}

		return true;
	}

	// 0000:1AC5 (actors.rs): enemy movement speed from Speed attribute on 256 scale: 20 + ((speed * 20) >> 8), normalized around 1.50 at speed 128.
	double GetEnemyMoveSpeed(const EntityDefinition &entityDef, const GameState &gameState, const ExeData &exeData)
	{
		int speed256 = 128;
		if (entityDef.type == EntityDefinitionType::Enemy)
		{
			if (entityDef.enemy.type == EnemyEntityDefinitionType::Creature)
			{
				const int creatureIndex = static_cast<int>(entityDef.enemy.creatureDefID);
				if ((creatureIndex >= 0) && (creatureIndex < static_cast<int>(std::size(exeData.entities.creatureAttributes))))
				{
					speed256 = static_cast<int>(exeData.entities.creatureAttributes[creatureIndex][4]);
				}
			}
			else
			{
				const int raceRow = (gameState.getProvinceDefinition().originalProvinceIndex % 8) * 2;
				speed256 = static_cast<int>(exeData.entities.raceAttributes[raceRow][4]);
			}
		}

		const int arenaUnitsPerFrame = 20 + ((speed256 * 20) >> 8);
		return 2.75 * (static_cast<double>(arenaUnitsPerFrame) / 30.0);
	}

	// 2433 / movement.rs:178: hostile enemies open closed unlocked doors in front of them; locked doors remain shut.
	void TryOpenUnlockedDoorForEnemy(const WorldDouble2 &posXZ, VoxelChunkManager &voxelChunkManager, AudioManager &audioManager, double ceilingScale)
	{
		const CoordDouble2 coord = VoxelUtils::worldPointToCoord(posXZ);
		VoxelChunk *chunk = voxelChunkManager.findChunkAtPosition(coord.chunk);
		if (chunk == nullptr)
		{
			return;
		}

		const VoxelInt2 voxelXZ = VoxelUtils::pointToVoxel(coord.point);
		const VoxelInt3 doorVoxel(voxelXZ.x, 1, voxelXZ.y);
		if (!chunk->isValidVoxel(doorVoxel.x, doorVoxel.y, doorVoxel.z))
		{
			return;
		}

		VoxelDoorDefID doorDefID;
		if (!chunk->tryGetDoorDefID(doorVoxel.x, doorVoxel.y, doorVoxel.z, &doorDefID))
		{
			return;
		}

		int doorAnimInstIndex;
		if (chunk->tryGetDoorAnimInstIndex(doorVoxel.x, doorVoxel.y, doorVoxel.z, &doorAnimInstIndex))
		{
			return; // Already opening/open.
		}

		// Locked doors (unless already unlocked via triggerInst) block enemies.
		int triggerInstIndex;
		const bool alreadyUnlocked = chunk->tryGetTriggerInstIndex(doorVoxel.x, doorVoxel.y, doorVoxel.z, &triggerInstIndex);
		VoxelLockDefID lockDefID;
		if (!alreadyUnlocked && chunk->tryGetLockDefID(doorVoxel.x, doorVoxel.y, doorVoxel.z, &lockDefID))
		{
			return;
		}

		VoxelDoorAnimationInstance newDoorAnimInst;
		newDoorAnimInst.initOpening(doorVoxel.x, doorVoxel.y, doorVoxel.z, ArenaVoxelUtils::DOOR_ANIM_SPEED);
		chunk->doorAnimInsts.emplace_back(std::move(newDoorAnimInst));

		const VoxelDoorDefinition &doorDef = chunk->doorDefs[doorDefID];
		const CoordDouble3 soundCoord(chunk->position, VoxelUtils::getVoxelCenter(doorVoxel, ceilingScale));
		const WorldDouble3 soundPosition = VoxelUtils::coordToWorldPoint(soundCoord);
		audioManager.playSoundOneShot(doorDef.openSoundDef.soundFilename, soundPosition);
	}

	bool HasAuthenticCreatureSpell(int creatureIndex, const ExeData &exeData)
	{
		if ((creatureIndex == 4) || (creatureIndex == 0x0A) || (creatureIndex == 0x0B))
		{
			return true;
		}
		else if ((creatureIndex >= 0x0E) && (creatureIndex <= 0x16))
		{
			const int tableIdx = creatureIndex - 0x0E;
			const int count = static_cast<int>(exeData.entities.creatureSpecialSpellCounts[tableIdx]);
			const int baseSpell = static_cast<int>(exeData.entities.creatureSpecialSpellIDs[tableIdx]);
			return (count > 0) && (baseSpell >= 0) && (baseSpell < Player::StandardSpellCount);
		}

		return false;
	}

	// 1194:8CEE (creature.rs:527-541): authentic per-creature spell index lookup, or -1 if non-caster.
	int PickAuthenticCreatureSpell(int creatureIndex, const ExeData &exeData, ArenaRandom &random)
	{
		int spellIndex = -1;
		if (creatureIndex == 4)
		{
			spellIndex = 0x0C;
		}
		else if (creatureIndex == 0x0A)
		{
			spellIndex = 0x10;
		}
		else if (creatureIndex == 0x0B)
		{
			spellIndex = 0x3F;
		}
		else if ((creatureIndex >= 0x0E) && (creatureIndex <= 0x16))
		{
			const int tableIdx = creatureIndex - 0x0E;
			const int count = static_cast<int>(exeData.entities.creatureSpecialSpellCounts[tableIdx]);
			if (count > 0)
			{
				const int baseSpell = static_cast<int>(exeData.entities.creatureSpecialSpellIDs[tableIdx]);
				spellIndex = baseSpell;
				if ((count > 1) && ((baseSpell + count) <= Player::StandardSpellCount))
				{
					spellIndex = baseSpell + static_cast<int>(random.next() % count);
				}
			}
		}

		if ((spellIndex >= 0) && (spellIndex < Player::StandardSpellCount))
		{
			return spellIndex;
		}

		return -1;
	}

	// For NPC name generation.
	bool GetStaticNpcPersonalityIsMale(ArenaNpcPersonalityType personalityType)
	{
		DebugAssert(personalityType != ArenaNpcPersonalityType::Citizen);

		switch (personalityType)
		{
		case ArenaNpcPersonalityType::Prostitute:
		case ArenaNpcPersonalityType::Prostitute2:
			return false;
		case ArenaNpcPersonalityType::Jester:
		case ArenaNpcPersonalityType::Firebreather:
		case ArenaNpcPersonalityType::SnakeCharmer:
		case ArenaNpcPersonalityType::Beggar:
		case ArenaNpcPersonalityType::StreetVendor:
		case ArenaNpcPersonalityType::StreetVendor2:
		case ArenaNpcPersonalityType::Thief:
		case ArenaNpcPersonalityType::Wizard:
		case ArenaNpcPersonalityType::Priest:
		case ArenaNpcPersonalityType::Musician:
		default:
			return true;
		}
	}

	double GetEnemyNextWeaponSwingSeconds(Random &random)
	{
		// 0000:1D3C (actors.rs:771): ~1/8 per frame chance at ~12 FPS (~0.28s average pause between swings).
		return 0.10 + (random.nextReal() * 0.35);
	}
}

EntityNpcName::EntityNpcName(const char *name)
{
	std::snprintf(this->name, std::size(this->name), "%s", name);
}

EntityNpcName::EntityNpcName()
{
	std::fill(std::begin(this->name), std::end(this->name), '\0');
}

EntityInitInfo::EntityInitInfo()
{
	this->defID = -1;
	this->initialAnimStateIndex = -1;
	this->isSensorCollider = false;
	this->canBeKilled = false;
	this->humanEnemyLevel = -1;
	this->hasInventory = false;
	this->hasCreatureSound = false;
	this->cityType = static_cast<ArenaCityType>(-1);
	this->interiorType = static_cast<ArenaInteriorType>(-1);
	this->interiorLevelIndex = -1;
	this->guardType = -1;
	this->spellVisualIndex = -1;
	this->isEnemySpell = false;
	this->casterEntityInstID = -1;
	this->casterLevel = 1;
	this->bowDamage = 0;
	this->bowMaterialIndex = -1;
	this->bowIsMagic = false;
	this->bowIsArtifact = false;
	this->lightBallRadius = 0.0;
	this->lightBallSeconds = -1.0;
	this->hasLevelPlacementVoxel = false;
	this->levelPlacementVoxelXZ = WorldInt2(0, 0);
}

EntityEnemyBehaviorState::EntityEnemyBehaviorState()
{
	this->type = static_cast<EntityEnemyBehaviorStateType>(-1);
	this->secondsTillNextCreatureSound = 0.0;
	this->secondsTillNextAttack = 0.0;
	this->secondsTillNextSpell = 2.0;
	this->wanderTurnSeconds = 0.0;
	this->hasAttemptedHit = false;
	this->peaceful = false;
	this->dormantFlat = false;
	this->carriedKeyID = -1;
	this->hasCarriedKeyVoxel = false;
	this->carriedKeyVoxel = WorldInt3::Zero;
}

EntityCitizenBehaviorState::EntityCitizenBehaviorState()
{
	this->type = static_cast<EntityCitizenBehaviorStateType>(-1);
	this->directionIndex = -1;
}

EntityBehaviorState::EntityBehaviorState()
	: enemy()
{
	this->type = static_cast<EntityBehaviorStateType>(-1);
}

void EntityBehaviorState::initEnemy()
{
	this->type = EntityBehaviorStateType::Enemy;
	this->enemy = EntityEnemyBehaviorState();
	this->enemy.type = EntityEnemyBehaviorStateType::Idle;
	this->enemy.secondsTillNextCreatureSound = Constants::Infinity;
}

void EntityBehaviorState::initCitizen()
{
	this->type = EntityBehaviorStateType::Citizen;
	this->citizen = EntityCitizenBehaviorState();
	this->citizen.type = EntityCitizenBehaviorStateType::Idle;
	this->citizen.directionIndex = 0;
}

bool EntityBehaviorState::isCreature() const
{
	return (this->type == EntityBehaviorStateType::Enemy) && !std::isinf(this->enemy.secondsTillNextCreatureSound);
}

bool EntityBehaviorState::isHumanEnemy() const
{
	return (this->type == EntityBehaviorStateType::Enemy) && std::isinf(this->enemy.secondsTillNextCreatureSound);
}

bool EntityBehaviorState::isCitizen() const
{
	return this->type == EntityBehaviorStateType::Citizen;
}

EntityCombatState::EntityCombatState()
{
	this->level = 0;
	this->isDying = false;
	this->isDead = false;
	this->hasBeenLootedBefore = false;
	this->health = 0.0;
	this->maxHealth = 0;
	this->currentSpellPoints = 0;
	this->regenTickSeconds = 0.0;
	this->burnDamagePerSecond = 0;
	this->burnSecondsRemaining = 0.0;
	this->burnTickSeconds = 0.0;
	this->silenceSecondsRemaining = 0.0;
	this->paralysisSecondsRemaining = 0.0;
	this->strengthDrainAmount = 0;
	this->strengthDrainSecondsRemaining = 0.0;
}

bool EntityCombatState::isInDeathState() const
{
	return this->isDying || this->isDead;
}

EntitySpellState::EntitySpellState()
{
	this->spellIndex = -1;
	this->visualIndex = 0;
	this->isEnemySpell = false;
	this->casterEntityInstID = -1;
	this->casterLevel = 1;
	this->bowDamage = 0;
	this->bowMaterialIndex = -1;
	this->bowIsMagic = false;
	this->bowIsArtifact = false;
	this->lightRadius = 0.0;
	this->secondsRemaining = -1.0;
}

bool EntitySpellState::isLightBall() const
{
	return this->secondsRemaining >= 0.0;
}

EntityDialogueState::EntityDialogueState()
{
	this->isMale = false;
	this->hasBeenIntroduced = false;
	this->knowsGeneralRumors = false;
}

EntityLockState::EntityLockState()
{
	this->isLocked = false;
}

EntityVehicleState::EntityVehicleState()
{
	this->isOccupied = false;
}

const EntityDefinition &EntityChunkManager::getEntityDef(EntityDefID defID) const
{
	const auto iter = this->entityDefs.find(defID);
	if (iter == this->entityDefs.end())
	{
		return EntityDefinitionLibrary::getInstance().getDefinition(defID);
	}

	return iter->second;
}

EntityDefID EntityChunkManager::findEntityDefIdIf(const EntityDefinitionPredicate &predicate) const
{
	for (const std::pair<EntityDefID, EntityDefinition> &pair : this->entityDefs)
	{
		if (predicate(pair.second))
		{
			return pair.first;
		}
	}

	return EntityDefinitionLibrary::getInstance().findDefinitionIdIf(predicate);
}

EntityDefID EntityChunkManager::addEntityDef(EntityDefinition &&def, const EntityDefinitionLibrary &defLibrary)
{
	const int libraryDefCount = defLibrary.getDefinitionCount();
	const EntityDefID defID = static_cast<EntityDefID>(libraryDefCount + this->entityDefs.size());
	this->entityDefs.emplace(defID, std::move(def));
	return defID;
}

EntityDefID EntityChunkManager::adoptEntityDef(const EntityDefinition &def)
{
	return this->getOrAddEntityDefID(def, EntityDefinitionLibrary::getInstance());
}

EntityDefID EntityChunkManager::getOrAddEntityDefID(const EntityDefinition &def, const EntityDefinitionLibrary &defLibrary)
{
	for (const auto &pair : this->entityDefs)
	{
		const EntityDefID currentDefID = pair.first;
		const EntityDefinition &currentDef = pair.second;
		if (currentDef == def) // There doesn't seem to be a better way than value comparisons.
		{
			return currentDefID;
		}
	}

	return this->addEntityDef(EntityDefinition(def), defLibrary);
}

int EntityChunkManager::findAvailableTransformHeapIndex() const
{
	int heapIndex = -1;

	for (int i = 0; i < static_cast<int>(this->transformHeaps.size()); i++)
	{
		const RenderTransformHeap &heap = this->transformHeaps[i];
		if (heap.pool.canAlloc())
		{
			heapIndex = i;
			break;
		}
	}

	return heapIndex;
}

void EntityChunkManager::initializeEntity(EntityInstance &entityInst, EntityInstanceID instID, const EntityDefinition &entityDef,
	const EntityAnimationDefinition &animDef, const EntityInitInfo &initInfo, Random &random, JPH::PhysicsSystem &physicsSystem, Renderer &renderer)
{
	ArenaRandom arenaRandom(random.next());

	const EntityPositionID positionID = this->positions.alloc();
	if (positionID < 0)
	{
		DebugLogError("Couldn't allocate EntityPositionID.");
	}

	const EntityBoundingBoxID bboxID = this->boundingBoxes.alloc();
	if (bboxID < 0)
	{
		DebugLogError("Couldn't allocate EntityBoundingBoxID.");
	}

	int transformHeapIndex = this->findAvailableTransformHeapIndex();
	if (transformHeapIndex < 0)
	{
		transformHeapIndex = static_cast<int>(this->transformHeaps.size());

		RenderTransformHeap &newTransformHeap = this->transformHeaps.emplace_back(RenderTransformHeap());
		newTransformHeap.uniformBufferID = renderer.createUniformBufferMatrix4s(RenderTransformHeap::MAX_TRANSFORMS);
		if (newTransformHeap.uniformBufferID < 0)
		{
			DebugLogError("Couldn't create uniform buffer for entity transforms.");
		}
	}

	RenderTransformHeap &transformHeap = this->transformHeaps[transformHeapIndex];
	int transformIndex = transformHeap.alloc();
	DebugAssert(transformIndex >= 0);

	const EntityDefID defID = initInfo.defID;
	entityInst.init(instID, defID, positionID, bboxID, transformHeapIndex, transformIndex);
	entityInst.hasLevelPlacementVoxel = initInfo.hasLevelPlacementVoxel;
	entityInst.levelPlacementVoxelXZ = initInfo.levelPlacementVoxelXZ;

	WorldDouble3 &entityPosition = this->positions.get(positionID);
	entityPosition = initInfo.feetPosition;

	// Worst case 3D dimensions.
	double animMaxWidth, animMaxHeight;
	EntityUtils::getAnimationMaxDims(animDef, &animMaxWidth, &animMaxHeight);
	const double halfAnimMaxWidth = animMaxWidth * 0.50;

	// Center bbox in model space.
	const WorldDouble3 entityBBoxMin(-halfAnimMaxWidth, 0.0, -halfAnimMaxWidth);
	const WorldDouble3 entityBBoxMax(halfAnimMaxWidth, animMaxHeight, halfAnimMaxWidth);
	BoundingBox3D &entityBBox = this->boundingBoxes.get(bboxID);
	entityBBox.init(entityBBoxMin, entityBBoxMax);

	entityInst.animInstID = this->animInsts.alloc();
	if (entityInst.animInstID < 0)
	{
		DebugLogError("Couldn't allocate EntityAnimationInstanceID.");
	}

	EntityAnimationInstance &animInst = this->animInsts.get(entityInst.animInstID);
	for (int animDefStateIndex = 0; animDefStateIndex < animDef.stateCount; animDefStateIndex++)
	{
		const EntityAnimationDefinitionState &animDefState = animDef.states[animDefStateIndex];
		animInst.addState(animDefState.seconds, animDefState.isLooping);
	}

	animInst.setStateIndex(initInfo.initialAnimStateIndex);

	const bool isTransformStatic = !initInfo.direction.has_value();
	const bool hasBehavior = initInfo.canBeKilled;
	if (!TryCreatePhysicsCollider(entityPosition, animMaxHeight, isTransformStatic, hasBehavior, initInfo.isSensorCollider, physicsSystem, &entityInst.physicsBodyID))
	{
		DebugLogError("Couldn't allocate entity Jolt physics body.");
	}

	if (hasBehavior)
	{
		entityInst.behaviorStateID = this->behaviorStates.alloc();
		if (entityInst.behaviorStateID < 0)
		{
			DebugLogError("Couldn't allocate EntityBehaviorInstanceID.");
		}

		EntityBehaviorState &behaviorState = this->behaviorStates.get(entityInst.behaviorStateID);
		if (initInfo.citizenDirectionIndex.has_value())
		{
			behaviorState.initCitizen();
			behaviorState.citizen.type = EntityCitizenBehaviorStateType::Moving;
			behaviorState.citizen.directionIndex = *initInfo.citizenDirectionIndex;
		}
		else
		{
			behaviorState.initEnemy();

			if (initInfo.hasCreatureSound)
			{
				behaviorState.enemy.secondsTillNextCreatureSound = EntityUtils::nextCreatureSoundWaitSeconds(random);
			}
		}
	}

	int combatLevel = 0;
	int health = 0;
	int spellPoints = 0;
	if (entityDef.type == EntityDefinitionType::Enemy)
	{
		const EnemyEntityDefinition &enemyDef = entityDef.enemy;

		if (initInfo.humanEnemyLevel > 0)
		{
			const int humanLevel = std::max(initInfo.humanEnemyLevel, 1);
			combatLevel = humanLevel;

			const EnemyEntityHumanDefinition &humanEnemyDef = enemyDef.human;
			const CharacterClassLibrary &charClassLibrary = CharacterClassLibrary::getInstance();
			const CharacterClassDefinition &humanEnemyCharClassDef = charClassLibrary.getDefinition(humanEnemyDef.charClassDefID);
			// 1194:3869 (creature.rs:348-357): one hit die (>= 1) per level plus 25 base HP.
			const int hitDie = std::max(humanEnemyCharClassDef.healthDie, 1);
			int rolledHealth = 25;
			for (int lvl = 0; lvl < humanLevel; lvl++)
			{
				rolledHealth += 1 + random.next(hitDie);
			}
			health = rolledHealth;
			if (humanEnemyCharClassDef.castsMagic)
			{
				const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
				const int humanInt100 = ArenaStatUtils::scale256To100(static_cast<int>(exeData.entities.raceAttributes[0][1]));
				spellPoints = std::max(ArenaPlayerUtils::calculateMaxSpellPoints(humanEnemyDef.charClassDefID, humanInt100), 20);
			}
		}
		else if (initInfo.hasCreatureSound)
		{
			DebugAssert(enemyDef.type == EnemyEntityDefinitionType::Creature);
			const CreatureDefinitionLibrary &creatureDefLibrary = CreatureDefinitionLibrary::getInstance();
			const CreatureDefinition &creatureDef = creatureDefLibrary.getDefinition(enemyDef.creatureDefID);
			combatLevel = creatureDef.level;
			health = creatureDef.minHP + random.next(creatureDef.maxHP - creatureDef.minHP + 1);
		}
	}
	else if (entityDef.type == EntityDefinitionType::Citizen)
	{
		health = 1;
	}

	if (initInfo.canBeKilled)
	{
		entityInst.combatStateID = this->combatStates.alloc();
		if (entityInst.combatStateID < 0)
		{
			DebugLogError("Couldn't allocate EntityCombatStateID.");
		}

		EntityCombatState &combatState = this->combatStates.get(entityInst.combatStateID);
		combatState.level = combatLevel;
		combatState.isDying = false;
		combatState.isDead = false;
		combatState.hasBeenLootedBefore = false;
		combatState.maxHealth = health;
		combatState.health = health;
		combatState.currentSpellPoints = spellPoints;
		combatState.regenTickSeconds = 0.0;
	}

	if (initInfo.direction.has_value())
	{
		entityInst.directionID = this->directions.alloc();
		if (entityInst.directionID < 0)
		{
			DebugLogError("Couldn't allocate EntityDirectionID.");
		}

		const Double3 &direction = *initInfo.direction;
		this->directions.get(entityInst.directionID) = direction;
	}

	if (initInfo.spellIndex.has_value() || (initInfo.lightBallSeconds >= 0.0) || (initInfo.bowDamage > 0))
	{
		entityInst.spellStateID = this->spellStates.alloc();
		if (entityInst.spellStateID < 0)
		{
			DebugCrash("Couldn't allocate EntitySpellStateID.");
		}

		EntitySpellState &spellState = this->spellStates.get(entityInst.spellStateID);
		spellState.spellIndex = initInfo.spellIndex.has_value() ? *initInfo.spellIndex : -1;
		spellState.visualIndex = (initInfo.spellVisualIndex >= 0) ? initInfo.spellVisualIndex : 0;
		spellState.isEnemySpell = initInfo.isEnemySpell;
		spellState.casterEntityInstID = initInfo.casterEntityInstID;
		spellState.casterLevel = std::max(initInfo.casterLevel, 1);
		spellState.bowDamage = initInfo.bowDamage;
		spellState.bowMaterialIndex = initInfo.bowMaterialIndex;
		spellState.bowIsMagic = initInfo.bowIsMagic;
		spellState.bowIsArtifact = initInfo.bowIsArtifact;
		spellState.lightRadius = initInfo.lightBallRadius;
		spellState.secondsRemaining = initInfo.lightBallSeconds;
	}

	if (entityDef.type == EntityDefinitionType::Vfx)
	{
		JPH::BodyInterface &bodyInterface = physicsSystem.GetBodyInterface();

		double projectileSpeed = 0.0;
		Double3 projectileDirection;
		Double3 projectileVelocity;
		double projectileGravity = 0.0;

		const VfxEntityAnimationType vfxEntityAnimType = entityDef.vfx.type;
		if (vfxEntityAnimType == VfxEntityAnimationType::BowProjectile)
		{
			projectileSpeed = 3.0;
			projectileDirection = *initInfo.direction;
			projectileVelocity = projectileDirection * projectileSpeed;
			projectileGravity = 0.02;
		}
		else if (vfxEntityAnimType == VfxEntityAnimationType::SpellProjectile)
		{
			// 29CF:0270 steps a light ball twice per frame by (sin * 0x32) >> 16.
			const bool isLightBall = (entityInst.spellStateID >= 0) && this->spellStates.get(entityInst.spellStateID).isLightBall();
			constexpr double originalFramesPerSecond = 18.2;
			projectileSpeed = isLightBall ? ((0x64 / MIFUtils::ARENA_UNITS) * originalFramesPerSecond) : 2.5;
			projectileDirection = *initInfo.direction;
			projectileVelocity = projectileDirection * projectileSpeed;
		}

		if (projectileSpeed > 0.0)
		{
			const JPH::Vec3 projectilePhysicsVelocity(
				static_cast<float>(projectileVelocity.x),
				static_cast<float>(projectileVelocity.y),
				static_cast<float>(projectileVelocity.z));

			bodyInterface.SetLinearVelocity(entityInst.physicsBodyID, projectilePhysicsVelocity);
			bodyInterface.SetMotionType(entityInst.physicsBodyID, JPH::EMotionType::Dynamic, JPH::EActivation::Activate);
			bodyInterface.SetGravityFactor(entityInst.physicsBodyID, static_cast<float>(projectileGravity));
		}
	}

	if (initInfo.npcName.has_value())
	{
		entityInst.npcNameID = this->npcNames.alloc();
		if (entityInst.npcNameID < 0)
		{
			DebugLogError("Couldn't allocate EntityNpcNameID.");
		}

		const EntityNpcName &npcName = *initInfo.npcName;
		this->npcNames.get(entityInst.npcNameID) = npcName;
	}

	if (initInfo.citizenColorSeed.has_value())
	{
		entityInst.paletteIndicesInstID = this->paletteIndices.alloc();
		if (entityInst.paletteIndicesInstID < 0)
		{
			DebugLogError("Couldn't allocate EntityPaletteIndicesInstanceID.");
		}

		const BinaryAssetLibrary &binaryAssetLibrary = BinaryAssetLibrary::getInstance();

		DebugAssert(initInfo.citizenProvinceDefID.has_value());
		const ProvinceDefinition &citizenProvinceDef = ProvinceLibrary::getInstance().getDefinition(*initInfo.citizenProvinceDefID);
		const uint16_t citizenColorSeed = *initInfo.citizenColorSeed;
		PaletteIndices &paletteIndices = this->paletteIndices.get(entityInst.paletteIndicesInstID);
		paletteIndices = ArenaAnimUtils::transformCitizenColors(citizenProvinceDef.originalProvinceIndex, citizenColorSeed, binaryAssetLibrary.getExeData());
	}

	if (initInfo.dialogueGenderIsMale.has_value())
	{
		entityInst.dialogueStateID = this->dialogueStates.alloc();
		if (entityInst.dialogueStateID < 0)
		{
			DebugCrash("Couldn't allocate EntityDialogueStateID.");
		}

		EntityDialogueState &dialogueState = this->dialogueStates.get(entityInst.dialogueStateID);
		dialogueState.isMale = *initInfo.dialogueGenderIsMale;
		dialogueState.hasBeenIntroduced = false;
		if (initInfo.citizenColorSeed.has_value())
		{
			// Walking citizens keep a random record (0000:2054). Bit 8 of it is "knows a rumor".
			dialogueState.knowsGeneralRumors = (*initInfo.citizenColorSeed & 8) != 0;
		}
		else
		{
			// A map flat's record is its x with the bytes swapped, plus its y (2294:047B).
			const auto toUnits = [](double voxels) -> uint16_t
			{
				return static_cast<uint16_t>(static_cast<int>(voxels * MIFUtils::ARENA_UNITS));
			};
			const uint16_t x = toUnits(initInfo.feetPosition.x);
			const uint16_t y = toUnits(initInfo.feetPosition.z);
			const uint16_t swapped = static_cast<uint16_t>((x >> 8) | (x << 8));
			const uint16_t record = static_cast<uint16_t>(swapped + y);
			dialogueState.knowsGeneralRumors = (record & 8) != 0;
		}
	}

	if (initInfo.hasInventory)
	{
		entityInst.itemInventoryInstID = this->itemInventories.alloc();
		if (entityInst.itemInventoryInstID < 0)
		{
			DebugCrash("Couldn't allocate EntityItemInventoryInstanceID.");
		}

		ItemInventory &itemInventory = this->itemInventories.get(entityInst.itemInventoryInstID);

		const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();

		bool allowsLootGeneration = true;
		if (entityDef.type == EntityDefinitionType::Container)
		{
			if (entityDef.container.type == ContainerEntityDefinitionType::Pile)
			{
				allowsLootGeneration = entityDef.container.pile.allowsLootGeneration; // Disable loot generation for player item drop container.
			}
		}

		if (entityDef.type == EntityDefinitionType::Enemy)
		{
			const EnemyEntityDefinition &enemyDef = entityDef.enemy;
			const bool isGuard = initInfo.guardType >= 0;

			if (enemyDef.type == EnemyEntityDefinitionType::Creature)
			{
				const CreatureDefinitionLibrary &creatureDefLibrary = CreatureDefinitionLibrary::getInstance();
				const CreatureDefinition &creatureDef = creatureDefLibrary.getDefinition(enemyDef.creatureDefID);

				// Creatures have chances to have items added to their inventory according to their lootChances value.
				if (ArenaEntityUtils::getCreatureHasMagicItem(combatLevel, creatureDef.lootChances, arenaRandom))
				{
					int magicItemID;
					ItemMaterialDefinitionID materialID;
					PrimaryAttributeID attributeID;
					bool isPotion;
					SpellID spellID;
					ArenaEntityUtils::getCreatureMagicItem(combatLevel, exeData, arenaRandom, &magicItemID, &isPotion, &materialID, &attributeID, &spellID);

					ItemDefinitionID magicItemDefID = -1;
					if (isPotion)
					{
						magicItemDefID = itemLibrary.getFirstDefinitionIndexIf(
							[magicItemID](const ItemDefinition &itemDef)
						{
							return (itemDef.type == ItemType::Consumable) && (itemDef.consumable.typeID == magicItemID);
						});
					}
					else if (spellID != -1)
					{
						// @todo: Get number of spell charges from helper function.
						magicItemDefID = itemLibrary.getFirstDefinitionIndexIf(
							[magicItemID, spellID](const ItemDefinition &itemDef)
						{
							return (itemDef.type == ItemType::Trinket) && (itemDef.trinket.typeID == magicItemID) && (itemDef.trinket.spellID == spellID);
						});
					}
					else if (attributeID != -1)
					{
						magicItemDefID = itemLibrary.getFirstDefinitionIndexIf(
							[magicItemID, attributeID](const ItemDefinition &itemDef)
						{
							return (itemDef.type == ItemType::Accessory) && (itemDef.accessory.typeID == magicItemID) && (itemDef.accessory.attributeID == attributeID);
						});
					}
					else if (materialID != -1)
					{
						magicItemDefID = itemLibrary.getFirstDefinitionIndexIf(
							[magicItemID, materialID](const ItemDefinition &itemDef)
						{
							return (itemDef.type == ItemType::Accessory) && (itemDef.accessory.typeID == magicItemID) && (itemDef.accessory.materialDefID == materialID);
						});
					}

					if (magicItemDefID != -1)
					{
						const int slot = itemInventory.insert(magicItemDefID, 1, false);
						if (slot >= 0)
						{
							const ItemDefinition &insertedDef = itemLibrary.getDefinition(magicItemDefID);
							if ((insertedDef.type == ItemType::Trinket) && (insertedDef.trinket.typeID >= 0) &&
								(insertedDef.trinket.typeID < static_cast<int>(std::size(exeData.equipment.spellcastingItemChargeRanges))))
							{
								const auto &range = exeData.equipment.spellcastingItemChargeRanges[insertedDef.trinket.typeID];
								const int span = std::max(static_cast<int>(range.second) - static_cast<int>(range.first) + 1, 1);
								itemInventory.getSlot(slot).charges = std::max(static_cast<int>(range.first) + static_cast<int>(arenaRandom.next() % span), 1);
							}
						}
					}
				}

				if (ArenaEntityUtils::getCreatureHasNonMagicWeaponOrArmor(creatureDef.lootChances, arenaRandom))
				{
					int weaponOrArmorID;
					bool isArmor;
					ArenaArmorMaterialType armorMaterialType;
					ArenaEntityUtils::getCreatureNonMagicWeaponOrArmor(combatLevel, exeData, arenaRandom, &weaponOrArmorID, &isArmor, &armorMaterialType);
					// @todo: Get condition percentage from helper function

					ItemDefinitionID nonMagicItemDefID = -1;
					if (isArmor)
					{
						nonMagicItemDefID = itemLibrary.getFirstDefinitionIndexIf(
							[weaponOrArmorID, armorMaterialType](const ItemDefinition &itemDef)
						{
							if (itemDef.type == ItemType::Armor)
							{
								const ArmorItemDefinition &armorItemDef = itemDef.armor;
								return (armorItemDef.typeID == weaponOrArmorID) && (armorItemDef.materialType == armorMaterialType);
							}
							else if (itemDef.type == ItemType::Shield)
							{
								const ShieldItemDefinition &shieldItemDef = itemDef.shield;
								return shieldItemDef.armorTypeID == weaponOrArmorID;
							}
							else
							{
								return false;
							}
						});
					}
					else
					{
						nonMagicItemDefID = itemLibrary.getFirstDefinitionIndexIf(
							[weaponOrArmorID](const ItemDefinition &itemDef)
						{
							return (itemDef.type == ItemType::Weapon) && (itemDef.weapon.typeID == weaponOrArmorID);
						});
					}

					if (nonMagicItemDefID != -1)
					{
						// 2AA1:06F6. Everything on a corpse is unidentified.
						const int slot = itemInventory.insert(nonMagicItemDefID, 1, false);
						const int maxCondition = itemInventory.getSlot(slot).maxCondition;
						const int scaled = ArenaEntityUtils::getCreatureNonMagicWeaponOrArmorCondition(maxCondition, exeData, arenaRandom);
						ItemInstance &placedItem = itemInventory.getSlot(slot);
						if (placedItem.maxCondition != 0)
						{
							const int value = std::max(scaled, 1);
							placedItem.condition = static_cast<uint16_t>(std::min(value, static_cast<int>(placedItem.maxCondition)));
						}
					}
				}

				if (ArenaEntityUtils::getCreatureHasMagicWeaponOrArmor(combatLevel, creatureDef.lootChances, arenaRandom))
				{
					int magicCondition = 0;
					const int magicItemDefID = ArenaEntityUtils::rollCreatureMagicEquipment(exeData, arenaRandom, &magicCondition);
					if (magicItemDefID >= 0)
					{
						const int slot = itemInventory.insert(magicItemDefID, 1, false);
						ItemInstance &placedItem = itemInventory.getSlot(slot);
						if (magicCondition > 0)
						{
							const uint16_t value = static_cast<uint16_t>(std::min(magicCondition, 65535));
							placedItem.condition = value;
							if (value > placedItem.maxCondition)
							{
								placedItem.maxCondition = value;
							}
						}
					}
				}
			}
			else if (enemyDef.type == EnemyEntityDefinitionType::Human)
			{
				const EnemyEntityHumanDefinition &humanEnemyDef = enemyDef.human;
				const CharacterClassLibrary &charClassLibrary = CharacterClassLibrary::getInstance();
				const CharacterClassDefinition &humanEnemyCharClassDef = charClassLibrary.getDefinition(humanEnemyDef.charClassDefID);

				auto insertEquippedGear = [&itemInventory](ItemDefinitionID defID)
				{
					if (defID != -1)
					{
						const int slotIndex = itemInventory.insert(defID, 1, false);
						if (slotIndex >= 0)
						{
							itemInventory.getSlot(slotIndex).isEquipped = true;
						}
					}
				};

				if (isGuard)
				{
					std::array<ArenaArmorTypeID, 4> armorIDs;
					armorIDs.fill(-1);
					ArenaArmorMaterialType armorMaterialType;
					ArenaEntityUtils::getGuardArmor(initInfo.guardType, exeData, arenaRandom, armorIDs, &armorMaterialType);

					for (const ArenaArmorTypeID armorID : armorIDs)
					{
						const ItemDefinitionID armorItemDefID = itemLibrary.getFirstDefinitionIndexIf(
							[armorID, armorMaterialType](const ItemDefinition &itemDef)
						{
							if (itemDef.type != ItemType::Armor)
							{
								return false;
							}

							const ArmorItemDefinition &armorItemDef = itemDef.armor;
							return (armorItemDef.typeID == armorID) && (armorItemDef.materialType == armorMaterialType);
						});

						insertEquippedGear(armorItemDefID);
					}

					const ArenaWeaponTypeID weaponID = ArenaEntityUtils::getGuardWeapon(exeData, arenaRandom);

					const ItemDefinitionID weaponItemDefID = itemLibrary.getFirstDefinitionIndexIf(
						[weaponID](const ItemDefinition &itemDef)
					{
						return (itemDef.type == ItemType::Weapon) && (itemDef.weapon.typeID == weaponID);
					});

					insertEquippedGear(weaponItemDefID);

					const ArenaArmorTypeID shieldID = ArenaEntityUtils::getGuardShield(initInfo.guardType, exeData, arenaRandom);

					const ItemDefinitionID shieldItemDefID = itemLibrary.getFirstDefinitionIndexIf(
						[shieldID](const ItemDefinition &itemDef)
					{
						return (itemDef.type == ItemType::Shield) && (itemDef.shield.armorTypeID == shieldID);
					});

					insertEquippedGear(shieldItemDefID);
				}
				else
				{
					const ItemDefinitionID goldItemDefID = itemLibrary.getGoldDefinitionID();
					const int goldAmount = ArenaEntityUtils::getHumanEnemyGold(humanEnemyDef.charClassDefID, exeData, arenaRandom);
					if (goldAmount > 0)
					{
						itemInventory.insert(goldItemDefID, goldAmount);
					}

					std::array<ArenaArmorTypeID, 7> armorIDs;
					armorIDs.fill(-1);
					ArenaArmorMaterialType armorMaterialType;
					ArenaEntityUtils::getHumanEnemyArmor(humanEnemyCharClassDef.originalClassIndex, combatLevel, exeData, arenaRandom, armorIDs, &armorMaterialType);

					for (const ArenaArmorTypeID armorID : armorIDs)
					{
						const ItemDefinitionID armorItemDefID = itemLibrary.getFirstDefinitionIndexIf(
							[armorID, armorMaterialType](const ItemDefinition &itemDef)
						{
							if (itemDef.type != ItemType::Armor)
							{
								return false;
							}

							const ArmorItemDefinition &armorItemDef = itemDef.armor;
							return (armorItemDef.typeID == armorID) && (armorItemDef.materialType == armorMaterialType);
						});

						insertEquippedGear(armorItemDefID);
					}

					ArenaWeaponTypeID weaponID = -1;
					ArenaEntityUtils::getHumanEnemyWeapon(humanEnemyCharClassDef.originalClassIndex, exeData, arenaRandom, &weaponID);

					const ItemDefinitionID weaponItemDefID = itemLibrary.getFirstDefinitionIndexIf(
						[weaponID](const ItemDefinition &itemDef)
					{
						return (itemDef.type == ItemType::Weapon) && (itemDef.weapon.typeID == weaponID);
					});

					insertEquippedGear(weaponItemDefID);

					ArenaArmorTypeID shieldID = -1;
					ArenaEntityUtils::getHumanEnemyShield(humanEnemyCharClassDef.originalClassIndex, exeData, arenaRandom, weaponID, &shieldID);

					const ItemDefinitionID shieldItemDefID = itemLibrary.getFirstDefinitionIndexIf(
						[shieldID](const ItemDefinition &itemDef)
					{
						return (itemDef.type == ItemType::Shield) && (itemDef.shield.armorTypeID == shieldID);
					});

					insertEquippedGear(shieldItemDefID);
				}
			}
			else
			{
				DebugNotImplementedMsg(std::to_string(static_cast<int>(enemyDef.type)));
			}
		}
		else if (allowsLootGeneration)
		{
			const ArenaInteriorType interiorType = initInfo.interiorType;
			const int lootValuesIndex = ArenaEntityUtils::getLootValuesIndex(interiorType);

			// Decide which loot slots are to be populated.
			const ArenaValidLootSlots validLootSlots = ArenaEntityUtils::getPopulatedLootSlots(lootValuesIndex, exeData, arenaRandom);

			for (int i = 0; i < ArenaValidLootSlots::COUNT; i++)
			{
				if (!validLootSlots.slots[i])
				{
					continue;
				}

				if (i == 0)
				{
					// The first possible item is gold
					const int goldAmount = ArenaEntityUtils::getLootGoldAmount(lootValuesIndex, exeData, arenaRandom, initInfo.cityType, initInfo.interiorLevelIndex);
					const ItemDefinitionID goldItemDefID = itemLibrary.getGoldDefinitionID();
					itemInventory.insert(goldItemDefID, goldAmount);
				}
				else if (i == 1)
				{
					// The second possible item is a magic item
					int magicItemID;
					bool isPotion;
					ItemMaterialDefinitionID materialID;
					PrimaryAttributeID attributeID;
					SpellID spellID;
					ArenaEntityUtils::getLootMagicItem(lootValuesIndex, initInfo.cityType, initInfo.interiorLevelIndex, exeData, arenaRandom, &magicItemID, &isPotion, &materialID, &attributeID, &spellID);

					ItemDefinitionID magicItemDefID = -1;
					if (isPotion)
					{
						magicItemDefID = itemLibrary.getFirstDefinitionIndexIf(
							[magicItemID](const ItemDefinition &itemDef)
						{
							return (itemDef.type == ItemType::Consumable) && (itemDef.consumable.typeID == magicItemID);
						});
					}
					else if (spellID != -1)
					{
						// @todo: Get number of spell charges from helper function.
						magicItemDefID = itemLibrary.getFirstDefinitionIndexIf(
							[magicItemID, spellID](const ItemDefinition &itemDef)
						{
							return (itemDef.type == ItemType::Trinket) && (itemDef.trinket.typeID == magicItemID) && (itemDef.trinket.spellID == spellID);
						});
					}
					else if (attributeID != -1)
					{
						magicItemDefID = itemLibrary.getFirstDefinitionIndexIf(
							[magicItemID, attributeID](const ItemDefinition &itemDef)
						{
							return (itemDef.type == ItemType::Accessory) && (itemDef.accessory.typeID == magicItemID) && (itemDef.accessory.attributeID == attributeID);
						});
					}
					else if (materialID != -1)
					{
						magicItemDefID = itemLibrary.getFirstDefinitionIndexIf(
							[magicItemID, materialID](const ItemDefinition &itemDef)
						{
							return (itemDef.type == ItemType::Accessory) && (itemDef.accessory.typeID == magicItemID) && (itemDef.accessory.materialDefID == materialID);
						});
					}

					if (magicItemDefID != -1)
					{
						const int slot = itemInventory.insert(magicItemDefID, 1, false);
						if (slot >= 0)
						{
							const ItemDefinition &insertedDef = itemLibrary.getDefinition(magicItemDefID);
							if ((insertedDef.type == ItemType::Trinket) && (insertedDef.trinket.typeID >= 0) &&
								(insertedDef.trinket.typeID < static_cast<int>(std::size(exeData.equipment.spellcastingItemChargeRanges))))
							{
								const auto &range = exeData.equipment.spellcastingItemChargeRanges[insertedDef.trinket.typeID];
								const int span = std::max(static_cast<int>(range.second) - static_cast<int>(range.first) + 1, 1);
								itemInventory.getSlot(slot).charges = std::max(static_cast<int>(range.first) + static_cast<int>(arenaRandom.next() % span), 1);
							}
						}
					}
				}
				else if (i == 2)
				{
					// The third possible item is a non-magic weapon or armor
					int weaponOrArmorID;
					bool isArmor;
					ArenaArmorMaterialType armorMaterialType;
					ArenaEntityUtils::getLootNonMagicWeaponOrArmor(exeData, arenaRandom, &weaponOrArmorID, &isArmor, &armorMaterialType);

					ItemDefinitionID nonMagicItemDefID = -1;
					if (isArmor)
					{
						nonMagicItemDefID = itemLibrary.getFirstDefinitionIndexIf(
							[weaponOrArmorID, armorMaterialType](const ItemDefinition &itemDef)
						{
							if (itemDef.type == ItemType::Armor)
							{
								const ArmorItemDefinition &armorItemDef = itemDef.armor;
								return (armorItemDef.typeID == weaponOrArmorID) && (armorItemDef.materialType == armorMaterialType);
							}
							else if (itemDef.type == ItemType::Shield)
							{
								const ShieldItemDefinition &shieldItemDef = itemDef.shield;
								return shieldItemDef.armorTypeID == weaponOrArmorID;
							}
							else
							{
								return false;
							}
						});
					}
					else
					{
						nonMagicItemDefID = itemLibrary.getFirstDefinitionIndexIf(
							[weaponOrArmorID](const ItemDefinition &itemDef)
						{
							return (itemDef.type == ItemType::Weapon) && (itemDef.weapon.typeID == weaponOrArmorID);
						});
					}

					if (nonMagicItemDefID != -1)
					{
						const int slot = itemInventory.insert(nonMagicItemDefID);
						const int maxCondition = itemInventory.getSlot(slot).maxCondition;
						const int scaled = ArenaEntityUtils::getLootNonMagicWeaponOrArmorCondition(lootValuesIndex, exeData, arenaRandom, maxCondition);
						ItemInstance &placedItem = itemInventory.getSlot(slot);
						if (placedItem.maxCondition != 0)
						{
							const int value = std::max(scaled, 1);
							placedItem.condition = static_cast<uint16_t>(std::min(value, static_cast<int>(placedItem.maxCondition)));
						}
					}
				}
				else if (i == 3)
				{
					// The fourth possible item is a magic weapon or armor (piles.rs:439-456).
					int magicCondition = 0;
					const ItemDefinitionID magicItemDefID = ArenaEntityUtils::rollCreatureMagicEquipment(exeData, arenaRandom, &magicCondition);
					if (magicItemDefID >= 0)
					{
						const int slot = itemInventory.insert(magicItemDefID, 1, false);
						if (slot >= 0)
						{
							ItemInstance &placedItem = itemInventory.getSlot(slot);
							if (magicCondition > 0)
							{
								const uint16_t value = static_cast<uint16_t>(std::min(magicCondition, 65535));
								placedItem.condition = value;
								if (value > placedItem.maxCondition)
								{
									placedItem.maxCondition = value;
								}
							}
						}
					}
				}
			}
		}
	}

	if (initInfo.isLocked.has_value())
	{
		entityInst.lockStateID = this->lockStates.alloc();
		if (entityInst.lockStateID < 0)
		{
			DebugCrash("Couldn't allocate EntityLockStateID.");
		}

		EntityLockState &lockState = this->lockStates.get(entityInst.lockStateID);
		lockState.isLocked = *initInfo.isLocked;

		const std::optional<int> lockedAnimDefStateIndex = animDef.findStateIndex(EntityAnimationUtils::STATE_LOCKED.c_str());
		const std::optional<int> unlockedAnimDefStateIndex = animDef.findStateIndex(EntityAnimationUtils::STATE_UNLOCKED.c_str());
		DebugAssert(lockedAnimDefStateIndex.has_value());
		DebugAssert(unlockedAnimDefStateIndex.has_value());
		const int activeAnimDefStateIndex = *initInfo.isLocked ? *lockedAnimDefStateIndex : *unlockedAnimDefStateIndex;
		animInst.setStateIndex(activeAnimDefStateIndex);
	}

	if (entityDef.type == EntityDefinitionType::Vehicle)
	{
		entityInst.vehicleStateID = this->vehicleStates.alloc();
		if (entityInst.vehicleStateID < 0)
		{
			DebugLogError("Couldn't allocate EntityVehicleStateID.");
		}
	}

	// Cache for faster iteration if needed for this entity type.
	if (entityDef.type == EntityDefinitionType::Enemy)
	{
		this->enemyEntityInstIDs.emplace_back(entityInst.instanceID);
	}
	else if (entityDef.type == EntityDefinitionType::Citizen)
	{
		this->citizenEntityInstIDs.emplace_back(entityInst.instanceID);
	}
	else if (entityDef.type == EntityDefinitionType::Vfx)
	{
		this->vfxEntityInstIDs.emplace_back(entityInst.instanceID);
	}
}

void EntityChunkManager::populateChunkEntities(EntityChunk &entityChunk, const VoxelChunk &voxelChunk,
	const LevelDefinition &levelDefinition, const LevelInfoDefinition &levelInfoDefinition, const WorldInt2 &levelOffset,
	const EntityGenInfo &entityGenInfo, const std::optional<CitizenGenInfo> &citizenGenInfo,
	Random &random, const EntityDefinitionLibrary &entityDefLibrary, JPH::PhysicsSystem &physicsSystem,
	TextureManager &textureManager, Renderer &renderer)
{
	const ChunkInt2 chunkPos = voxelChunk.position;
	const double ceilingScale = levelInfoDefinition.getCeilingScale();
	ArenaRandom arenaRandom(random.next()); // Don't need the one from Game, this is only a cosmetic random	

	SNInt startX, endX;
	int startY, endY;
	WEInt startZ, endZ;
	ChunkUtils::GetWritingRanges(levelOffset, levelDefinition.getWidth(), levelDefinition.getHeight(),
		levelDefinition.getDepth(), &startX, &startY, &startZ, &endX, &endY, &endZ);

	for (int i = 0; i < levelDefinition.getEntityPlacementDefCount(); i++)
	{
		const LevelEntityPlacementDefinition &placementDef = levelDefinition.getEntityPlacementDef(i);
		const LevelVoxelEntityDefID levelEntityDefID = placementDef.id;
		const EntityDefinition &entityDef = levelInfoDefinition.getEntityDef(levelEntityDefID);
		const EntityDefinitionType entityDefType = entityDef.type;

		const int entityDefArenaYOffset = EntityUtils::getYOffset(entityDef);
		const double entityDefYOffset = static_cast<double>(-entityDefArenaYOffset) / MIFUtils::ARENA_UNITS;

		const bool isDynamicEntity = EntityUtils::isDynamicEntity(entityDefType);

		const EntityAnimationDefinition &animDef = entityDef.animDef;
		const char *initialAnimStateName = animDef.initialStateName;
		if (EntityUtils::isStreetlight(entityDef) && entityGenInfo.nightLightsAreActive)
		{
			initialAnimStateName = EntityAnimationUtils::STATE_ACTIVATED.c_str();
		}

		const std::optional<int> initialAnimStateIndex = animDef.findStateIndex(initialAnimStateName);
		DebugAssert(initialAnimStateIndex.has_value());

		std::optional<EntityDefID> entityDefID; // Global entity def ID (shared across all active chunks).
		for (const WorldDouble2 &worldPosition : placementDef.positions)
		{
			const WorldInt2 worldVoxelXZ = VoxelUtils::pointToVoxel(worldPosition);
			const WorldInt3 worldVoxel(worldVoxelXZ.x, 1, worldVoxelXZ.y);
			if (!ChunkUtils::IsInWritingRange(worldVoxel, startX, endX, startY, endY, startZ, endZ))
			{
				continue;
			}

			if (!entityDefID.has_value())
			{
				entityDefID = this->getOrAddEntityDefID(entityDef, entityDefLibrary);
			}

			const CoordDouble2 coordXZ(chunkPos, ChunkUtils::MakeChunkPointFromLevel(worldPosition, startX, startZ));
			const WorldDouble2 worldPositionXZ = VoxelUtils::coordToWorldPoint(coordXZ);
			const VoxelInt3 voxel = VoxelUtils::worldVoxelToCoord(worldVoxel).voxel;
			const VoxelShapeDefID voxelShapeDefID = voxelChunk.shapeDefIDs.get(voxel.x, voxel.y, voxel.z);
			const VoxelShapeDefinition &voxelShapeDef = voxelChunk.shapeDefs[voxelShapeDefID];
			const double feetY = ceilingScale + entityDefYOffset + GetElevatedPlatformHeight(voxelShapeDef, ceilingScale);

			EntityInitInfo initInfo;
			initInfo.defID = *entityDefID;
			initInfo.feetPosition = WorldDouble3(worldPositionXZ.x, feetY, worldPositionXZ.y);
			initInfo.initialAnimStateIndex = *initialAnimStateIndex;
			initInfo.isSensorCollider = !EntityUtils::hasCollision(entityDef);

			if (isDynamicEntity)
			{
				initInfo.direction = CardinalDirection::North3D;
				
				if (entityDefType == EntityDefinitionType::Enemy)
				{
					const EnemyEntityDefinition &enemyDef = entityDef.enemy;

					initInfo.canBeKilled = true;

					if (enemyDef.type == EnemyEntityDefinitionType::Human)
					{
						initInfo.humanEnemyLevel = entityGenInfo.playerLevel;
					}

					initInfo.hasCreatureSound = enemyDef.type == EnemyEntityDefinitionType::Creature;
				}
			}

			if (entityDefType == EntityDefinitionType::StaticNPC)
			{
				const StaticNpcEntityDefinition &staticNpcEntityDef = entityDef.staticNpc;
				const StaticNpcEntityDefinitionType staticNpcEntityDefType = staticNpcEntityDef.type;
				const TextAssetLibrary &textAssetLibrary = TextAssetLibrary::getInstance();
				const ProvinceDefinition &provinceDef = ProvinceLibrary::getInstance().getDefinition(entityGenInfo.provinceDefID);
				const int originalRaceIndex = provinceDef.originalProvinceIndex;

				bool isMale = true;
				std::string npcName;
				if (staticNpcEntityDefType == StaticNpcEntityDefinitionType::General)
				{
					const StaticNpcGeneralEntityDefinition &staticNpcGeneralEntityDef = staticNpcEntityDef.general;
					isMale = GetStaticNpcPersonalityIsMale(staticNpcGeneralEntityDef.type);
					npcName = textAssetLibrary.generateNpcName(originalRaceIndex, isMale, arenaRandom);
				}
				else if (staticNpcEntityDefType == StaticNpcEntityDefinitionType::Shopkeeper)
				{
					npcName = textAssetLibrary.generateNpcName(originalRaceIndex, isMale, arenaRandom);
				}

				if (!npcName.empty())
				{
					initInfo.npcName = EntityNpcName(npcName.c_str());
					initInfo.dialogueGenderIsMale = isMale;
				}
			}

			initInfo.hasInventory = (entityDefType == EntityDefinitionType::Enemy) || (entityDefType == EntityDefinitionType::Container);

			if (entityDefType == EntityDefinitionType::Container)
			{
				const ContainerEntityDefinition &containerDef = entityDef.container;
				if (containerDef.type == ContainerEntityDefinitionType::Holder)
				{
					initInfo.isLocked = containerDef.holder.locked;
				}
			}

			initInfo.cityType = entityGenInfo.cityType;
			initInfo.interiorType = entityGenInfo.interiorType;
			initInfo.interiorLevelIndex = entityGenInfo.interiorLevelIndex;
			initInfo.hasLevelPlacementVoxel = true;
			initInfo.levelPlacementVoxelXZ = WorldInt2(worldVoxel.x, worldVoxel.z);

			const EntityInstanceID entityInstID = this->entities.alloc();
			if (entityInstID < 0)
			{
				DebugLogError("Couldn't allocate level EntityInstanceID.");
				continue;
			}

			EntityInstance &entityInst = this->entities.get(entityInstID);
			this->initializeEntity(entityInst, entityInstID, entityDef, animDef, initInfo, random, physicsSystem, renderer);
			entityChunk.entityIDs.emplace_back(entityInstID);
		}
	}

	if (citizenGenInfo.has_value())
	{
		auto tryMakeCitizenSpawnVoxel = [&voxelChunk, &random]() -> std::optional<VoxelInt2>
		{
			constexpr int maxSpawnAttemptsCount = 30;
			for (int spawnAttempt = 0; spawnAttempt < maxSpawnAttemptsCount; spawnAttempt++)
			{
				const VoxelInt2 spawnVoxel(random.next(Chunk::WIDTH), random.next(Chunk::DEPTH));
				const VoxelTraitsDefID voxelTraitsDefID = voxelChunk.traitsDefIDs.get(spawnVoxel.x, 1, spawnVoxel.y);
				const VoxelTraitsDefID groundVoxelTraitsDefID = voxelChunk.traitsDefIDs.get(spawnVoxel.x, 0, spawnVoxel.y);
				const VoxelTraitsDefinition &voxelTraitsDef = voxelChunk.traitsDefs[voxelTraitsDefID];
				const VoxelTraitsDefinition &groundVoxelTraitsDef = voxelChunk.traitsDefs[groundVoxelTraitsDefID];
				const bool isValidSpawnVoxel = (voxelTraitsDef.type == ArenaVoxelType::None) && (groundVoxelTraitsDef.type == ArenaVoxelType::Floor);
				if (isValidSpawnVoxel)
				{
					return spawnVoxel;
				}
			}

			return std::nullopt;
		};

		const TextAssetLibrary &textAssetLibrary = TextAssetLibrary::getInstance();

		const int activeChunkCount = static_cast<int>(this->activeChunks.size());
		const int maxCitizenCountInScene = CitizenUtils::getMaxCitizenCountForScene(activeChunkCount);
		const int currentCitizenCount = static_cast<int>(this->citizenEntityInstIDs.size());
		const int targetCitizensToSpawn = std::min(maxCitizenCountInScene - currentCitizenCount, CitizenUtils::MAX_CITIZENS_PER_CHUNK);
		const int remainingMaleCitizensToSpawn = targetCitizensToSpawn / 2;
		const int remainingFemaleCitizensToSpawn = targetCitizensToSpawn - remainingMaleCitizensToSpawn;
		const ProvinceDefinitionID provinceDefID = citizenGenInfo->provinceDefID;
		const ProvinceDefinition &provinceDef = ProvinceLibrary::getInstance().getDefinition(provinceDefID);

		const int citizenCountsToSpawn[] = { remainingMaleCitizensToSpawn, remainingFemaleCitizensToSpawn };
		const EntityDefID citizenDefIDs[] = { citizenGenInfo->maleEntityDefID, citizenGenInfo->femaleEntityDefID };
		const EntityDefinition *citizenDefs[] = { citizenGenInfo->maleEntityDef, citizenGenInfo->femaleEntityDef };
		for (int citizenGenderIndex = 0; citizenGenderIndex < 2; citizenGenderIndex++)
		{
			const bool isMale = citizenGenderIndex == 0;
			DebugAssertIndex(citizenCountsToSpawn, citizenGenderIndex);
			const int citizensToSpawn = citizenCountsToSpawn[citizenGenderIndex];
			const EntityDefID citizenEntityDefID = citizenDefIDs[citizenGenderIndex];
			const EntityDefinition &citizenDef = *citizenDefs[citizenGenderIndex];
			const EntityAnimationDefinition &citizenAnimDef = citizenDef.animDef;

			const std::optional<int> initialCitizenAnimStateIndex = citizenAnimDef.findStateIndex(citizenAnimDef.initialStateName);
			DebugAssert(initialCitizenAnimStateIndex.has_value());

			for (int i = 0; i < citizensToSpawn; i++)
			{
				const std::optional<VoxelInt2> citizenSpawnVoxel = tryMakeCitizenSpawnVoxel();
				if (!citizenSpawnVoxel.has_value())
				{
					continue;
				}

				const CoordDouble2 coordXZ(chunkPos, VoxelUtils::getVoxelCenter(*citizenSpawnVoxel));
				const WorldDouble2 worldPositionXZ = VoxelUtils::coordToWorldPoint(coordXZ);

				EntityInitInfo citizenInitInfo;
				citizenInitInfo.defID = citizenEntityDefID;
				citizenInitInfo.feetPosition = WorldDouble3(worldPositionXZ.x, ceilingScale, worldPositionXZ.y);
				citizenInitInfo.initialAnimStateIndex = *initialCitizenAnimStateIndex;
				citizenInitInfo.isSensorCollider = true;
				citizenInitInfo.citizenDirectionIndex = CitizenUtils::getRandomCitizenDirectionIndex(random);

				const std::string npcNameStr = textAssetLibrary.generateNpcName(provinceDef.originalProvinceIndex, isMale, arenaRandom);
				citizenInitInfo.npcName = EntityNpcName(npcNameStr.c_str());

				citizenInitInfo.direction = CitizenUtils::getCitizenDirectionByIndex(*citizenInitInfo.citizenDirectionIndex);
				citizenInitInfo.citizenColorSeed = static_cast<uint16_t>(random.next() % std::numeric_limits<uint16_t>::max());
				citizenInitInfo.citizenProvinceDefID = provinceDefID;
				citizenInitInfo.dialogueGenderIsMale = isMale;
				citizenInitInfo.canBeKilled = true;
				citizenInitInfo.hasInventory = false;
				citizenInitInfo.hasCreatureSound = false;
				citizenInitInfo.cityType = entityGenInfo.cityType;
				citizenInitInfo.interiorType = entityGenInfo.interiorType;
				citizenInitInfo.interiorLevelIndex = entityGenInfo.interiorLevelIndex;

				const EntityInstanceID entityInstID = this->entities.alloc();
				if (entityInstID < 0)
				{
					DebugLogError("Couldn't allocate citizen EntityInstanceID.");
					continue;
				}

				EntityInstance &entityInst = this->entities.get(entityInstID);
				this->initializeEntity(entityInst, entityInstID, citizenDef, citizenAnimDef, citizenInitInfo, random, physicsSystem, renderer);
				entityChunk.entityIDs.emplace_back(entityInstID);
			}
		}
	}
}

void EntityChunkManager::populateChunk(EntityChunk &entityChunk, const VoxelChunk &voxelChunk,
	const LevelDefinition &levelDef, const LevelInfoDefinition &levelInfoDef, const MapSubDefinition &mapSubDef,
	const EntityGenInfo &entityGenInfo, const std::optional<CitizenGenInfo> &citizenGenInfo,
	double ceilingScale, Random &random, JPH::PhysicsSystem &physicsSystem, TextureManager &textureManager, Renderer &renderer)
{
	const ChunkInt2 chunkPos = entityChunk.position;
	const SNInt levelWidth = levelDef.getWidth();
	const WEInt levelDepth = levelDef.getDepth();

	const EntityDefinitionLibrary &entityDefLibrary = EntityDefinitionLibrary::getInstance();

	// Populate all or part of the chunk from a level definition depending on the map type.
	const MapType mapType = mapSubDef.type;
	if (mapType == MapType::Interior)
	{
		DebugAssert(!citizenGenInfo.has_value());

		if (ChunkUtils::touchesLevelDimensions(chunkPos, levelWidth, levelDepth))
		{
			// Populate chunk from the part of the level it overlaps.
			const WorldInt2 levelOffset = chunkPos * ChunkUtils::CHUNK_DIM;
			this->populateChunkEntities(entityChunk, voxelChunk, levelDef, levelInfoDef, levelOffset, entityGenInfo,
				citizenGenInfo, random, entityDefLibrary, physicsSystem, textureManager, renderer);
		}
	}
	else if (mapType == MapType::City)
	{
		DebugAssert(citizenGenInfo.has_value());

		if (ChunkUtils::touchesLevelDimensions(chunkPos, levelWidth, levelDepth))
		{
			// Populate chunk from the part of the level it overlaps.
			const WorldInt2 levelOffset = chunkPos * ChunkUtils::CHUNK_DIM;
			this->populateChunkEntities(entityChunk, voxelChunk, levelDef, levelInfoDef, levelOffset, entityGenInfo,
				citizenGenInfo, random, entityDefLibrary, physicsSystem, textureManager, renderer);
		}
	}
	else if (mapType == MapType::Wilderness)
	{
		DebugAssert(levelDef.getWidth() == Chunk::WIDTH);
		DebugAssert(levelDef.getDepth() == Chunk::DEPTH);
		DebugAssert(citizenGenInfo.has_value());

		// Copy level definition directly into chunk.
		const WorldInt2 levelOffset = WorldInt2::Zero;
		this->populateChunkEntities(entityChunk, voxelChunk, levelDef, levelInfoDef, levelOffset, entityGenInfo,
			citizenGenInfo, random, entityDefLibrary, physicsSystem, textureManager, renderer);
	}
}

void EntityChunkManager::updateCitizenBehaviors(double dt, const WorldDouble2 &playerPositionXZ, bool isPlayerMoving, bool isPlayerWeaponSheathed,
	Random &random, JPH::PhysicsSystem &physicsSystem, const VoxelChunkManager &voxelChunkManager)
{
	JPH::BodyInterface &bodyInterface = physicsSystem.GetBodyInterface();

	for (const EntityInstanceID entityInstID : this->citizenEntityInstIDs)
	{
		const EntityInstance &entityInst = this->entities.get(entityInstID);
		WorldDouble3 &entityPosition = this->positions.get(entityInst.positionID);
		const WorldDouble2 entityPositionXZ = entityPosition.getXZ();
		const Double2 dirToPlayerXZ = playerPositionXZ - entityPositionXZ;
		const Double3 dirToPlayer(dirToPlayerXZ.x, 0.0, dirToPlayerXZ.y);
		const double distToPlayerSqr = dirToPlayerXZ.lengthSquared();

		const EntityDefinition &entityDef = this->getEntityDef(entityInst.defID);
		const EntityAnimationDefinition &animDef = entityDef.animDef;

		const std::optional<int> idleStateIndex = animDef.findStateIndex(EntityAnimationUtils::STATE_IDLE.c_str());
		if (!idleStateIndex.has_value())
		{
			DebugCrash("Couldn't get citizen idle state index.");
		}

		const std::optional<int> walkStateIndex = animDef.findStateIndex(EntityAnimationUtils::STATE_WALK.c_str());
		if (!walkStateIndex.has_value())
		{
			DebugCrash("Couldn't get citizen walk state index.");
		}

		Double3 &entityDir = this->directions.get(entityInst.directionID);
		EntityAnimationInstance &animInst = this->animInsts.get(entityInst.animInstID);
		EntityBehaviorState &behaviorState = this->behaviorStates.get(entityInst.behaviorStateID);
		DebugAssert(behaviorState.type == EntityBehaviorStateType::Citizen);
		int8_t &citizenDirIndex = behaviorState.citizen.directionIndex;

		const JPH::BodyID &physicsBodyID = entityInst.physicsBodyID;
		DebugAssert(!physicsBodyID.IsInvalid());

		if (animInst.currentStateIndex == idleStateIndex)
		{
			const bool shouldChangeToWalking = !isPlayerWeaponSheathed || (distToPlayerSqr > ArenaCitizenUtils::IDLE_DISTANCE_REAL_SQR) || isPlayerMoving;

			// @todo: need to preserve their previous direction so they stay aligned with
			// the center of the voxel. Basically need to store cardinal direction as internal state.
			if (shouldChangeToWalking)
			{
				animInst.setStateIndex(*walkStateIndex);
				entityDir = CitizenUtils::getCitizenDirectionByIndex(citizenDirIndex);
			}
			else
			{
				// Face towards player.
				// @todo: cache the previous entity dir here so it can be popped when we return to walking. Could maybe have an EntityCitizenDirectionPool that stores ints.
				entityDir = dirToPlayer;
			}
		}
		else if (animInst.currentStateIndex == walkStateIndex)
		{
			const bool shouldChangeToIdle = isPlayerWeaponSheathed && (distToPlayerSqr <= ArenaCitizenUtils::IDLE_DISTANCE_REAL_SQR) && !isPlayerMoving;
			if (shouldChangeToIdle)
			{
				animInst.setStateIndex(*idleStateIndex);
				bodyInterface.SetLinearVelocity(physicsBodyID, JPH::Vec3::sZero());
			}
		}

		// Update citizen position and change facing if about to hit something.
		const int curAnimStateIndex = animInst.currentStateIndex;
		if (curAnimStateIndex == *walkStateIndex)
		{
			auto getVoxelAtDistance = [&entityPositionXZ](Double2 checkDist) -> WorldInt2
			{
				const WorldDouble2 worldPosition = entityPositionXZ + checkDist;
				return VoxelUtils::pointToVoxel(worldPosition);
			};

			const WorldInt2 curWorldVoxel = VoxelUtils::pointToVoxel(entityPositionXZ);
			const WorldInt2 nextWorldVoxel = getVoxelAtDistance(entityDir.getXZ() * 0.50);

			if (nextWorldVoxel != curWorldVoxel)
			{
				auto isSuitableVoxel = [this, &voxelChunkManager, entityInstID](WorldInt2 worldVoxel)
				{
					const CoordInt2 coord = VoxelUtils::worldVoxelToCoord(worldVoxel);
					const VoxelChunk *voxelChunk = voxelChunkManager.findChunkAtPosition(coord.chunk);

					const bool isValidVoxel = voxelChunk != nullptr;
					if (!isValidVoxel)
					{
						return false;
					}

					const VoxelInt3 mainFloorVoxel(coord.voxel.x, 1, coord.voxel.y);
					const VoxelTraitsDefID mainFloorVoxelTraitsDefID = voxelChunk->traitsDefIDs.get(mainFloorVoxel.x, mainFloorVoxel.y, mainFloorVoxel.z);
					const VoxelTraitsDefinition &mainFloorVoxelTraitsDef = voxelChunk->traitsDefs[mainFloorVoxelTraitsDefID];
					const bool isPassableVoxel = mainFloorVoxelTraitsDef.type == ArenaVoxelType::None;
					if (!isPassableVoxel)
					{
						return false;
					}

					const VoxelInt3 floorVoxel(coord.voxel.x, 0, coord.voxel.y);
					const VoxelTraitsDefID floorVoxelTraitsDefID = voxelChunk->traitsDefIDs.get(floorVoxel.x, floorVoxel.y, floorVoxel.z);
					const VoxelTraitsDefinition &floorVoxelTraitsDef = voxelChunk->traitsDefs[floorVoxelTraitsDefID];
					const bool isWalkableVoxel = floorVoxelTraitsDef.type == ArenaVoxelType::Floor;
					if (!isWalkableVoxel)
					{
						return false;
					}

					const auto occupiedVoxelIter = this->occupiedVoxels.find(worldVoxel);
					const bool isOccupiedVoxel = occupiedVoxelIter != this->occupiedVoxels.end();
					if (isOccupiedVoxel)
					{
						const bool isOccupiedByOtherEntity = occupiedVoxelIter->second != entityInstID;
						if (isOccupiedByOtherEntity)
						{
							return false;
						}
					}

					return true;
				};

				if (!isSuitableVoxel(nextWorldVoxel))
				{
					// Need to change walking direction. Determine another safe route, or if none exist, then stop walking.
					const CardinalDirectionName curDirectionName = CardinalDirection::getDirectionName(entityDir.getXZ());

					// Shuffle citizen direction indices so they don't all switch to the same direction every time.
					constexpr auto &dirIndices = ArenaCitizenUtils::DIRECTION_INDICES;
					int8_t randomDirectionIndices[std::size(dirIndices)];
					std::copy(std::begin(dirIndices), std::end(dirIndices), std::begin(randomDirectionIndices));
					RandomUtils::shuffle<int8_t>(randomDirectionIndices, random);

					const int8_t *indicesBegin = std::begin(randomDirectionIndices);
					const int8_t *indicesEnd = std::end(randomDirectionIndices);
					const auto iter = std::find_if(indicesBegin, indicesEnd,
						[&getVoxelAtDistance, &isSuitableVoxel, curDirectionName](int8_t dirIndex)
					{
						// See if this is a valid direction to go in.
						const CardinalDirectionName cardinalDirectionName = CitizenUtils::getCitizenDirectionNameByIndex(dirIndex);
						if (cardinalDirectionName != curDirectionName)
						{
							const Double3 possibleDirection = CitizenUtils::getCitizenDirectionByIndex(dirIndex);
							const WorldInt2 possibleVoxel = getVoxelAtDistance(possibleDirection.getXZ() * 0.50);
							if (isSuitableVoxel(possibleVoxel))
							{
								return true;
							}
						}

						return false;
					});

					if (iter != indicesEnd)
					{
						citizenDirIndex = *iter;
						entityDir = CitizenUtils::getCitizenDirectionByIndex(citizenDirIndex);
					}
					else
					{
						// Couldn't find any valid direction. The citizen is probably stuck somewhere.
					}
				}
			}

			const Double2 entityVelocity = entityDir.getXZ() * ArenaCitizenUtils::MOVE_SPEED_PER_SECOND;
			const JPH::Vec3 newEntityPhysicsVelocity(static_cast<float>(entityVelocity.x), 0.0f, static_cast<float>(entityVelocity.y));
			bodyInterface.SetLinearVelocity(physicsBodyID, newEntityPhysicsVelocity);
		}
	}
}

void EntityChunkManager::updateEnemyBehaviors(double dt, const WorldDouble3 &playerPosition, Player &player, Game &game)
{
	const VoxelChunkManager &voxelChunkManager = game.sceneManager.voxelChunkManager;
	Random &random = game.random;
	JPH::PhysicsSystem &physicsSystem = game.physicsSystem;
	JPH::BodyInterface &bodyInterface = physicsSystem.GetBodyInterface();

	for (const EntityInstanceID entityInstID : this->enemyEntityInstIDs)
	{
		const EntityInstance &entityInst = this->entities.get(entityInstID);
		EntityCombatState &combatState = this->combatStates.get(entityInst.combatStateID);
		if (combatState.isInDeathState())
		{
			continue;
		}

		if (combatState.burnSecondsRemaining > 0.0)
		{
			combatState.burnSecondsRemaining = std::max(combatState.burnSecondsRemaining - dt, 0.0);
			combatState.burnTickSeconds += dt;
			if (combatState.burnTickSeconds >= 1.0)
			{
				combatState.burnTickSeconds -= 1.0;
				combatState.health = std::max(combatState.health - static_cast<double>(combatState.burnDamagePerSecond), 0.0);
				GameWorldUI::tryQuestSurrender(game, entityInstID);
				if (combatState.health == 0.0)
				{
					CombatLogic::onEntityKilled(game, entityInstID);
					continue;
				}
			}

			if (combatState.burnSecondsRemaining == 0.0)
			{
				combatState.burnDamagePerSecond = 0;
				combatState.burnTickSeconds = 0.0;
			}
		}

		if (combatState.silenceSecondsRemaining > 0.0)
		{
			combatState.silenceSecondsRemaining = std::max(combatState.silenceSecondsRemaining - dt, 0.0);
		}

		if (combatState.strengthDrainSecondsRemaining > 0.0)
		{
			combatState.strengthDrainSecondsRemaining = std::max(combatState.strengthDrainSecondsRemaining - dt, 0.0);
			if (combatState.strengthDrainSecondsRemaining == 0.0)
			{
				combatState.strengthDrainAmount = 0;
			}
		}

		// 1194:8EA9 (creature.rs:520-525): Troll (0x0E: +1 HP/tick), Vampire (0x16: +1 HP/tick), Lich (0x17: +2 HP/tick).
		const EntityDefinition &regenDef = this->getEntityDef(entityInst.defID);
		if ((regenDef.type == EntityDefinitionType::Enemy) &&
			(regenDef.enemy.type == EnemyEntityDefinitionType::Creature) &&
			(combatState.health < static_cast<double>(combatState.maxHealth)))
		{
			const int regenCreatureID = static_cast<int>(regenDef.enemy.creatureDefID) + 1;
			double regenPeriod = 0.0;
			int regenAmount = 0;
			if (regenCreatureID == 0x0E) // Troll: 1 HP per tick
			{
				regenPeriod = 2.5;
				regenAmount = 1;
			}
			else if (regenCreatureID == 0x16) // Vampire: 1 HP per tick
			{
				regenPeriod = 2.5;
				regenAmount = 1;
			}
			else if (regenCreatureID == 0x17) // Lich: 2 HP per tick
			{
				regenPeriod = 2.5;
				regenAmount = 2;
			}

			if (regenAmount > 0)
			{
				combatState.regenTickSeconds += dt;
				if (combatState.regenTickSeconds >= regenPeriod)
				{
					combatState.regenTickSeconds -= regenPeriod;
					combatState.health = std::min(combatState.health + static_cast<double>(regenAmount), static_cast<double>(combatState.maxHealth));
				}
			}
		}

		if (combatState.paralysisSecondsRemaining > 0.0)
		{
			combatState.paralysisSecondsRemaining = std::max(combatState.paralysisSecondsRemaining - dt, 0.0);
			const JPH::BodyID &physicsBodyID = entityInst.physicsBodyID;
			if (!physicsBodyID.IsInvalid())
			{
				bodyInterface.SetLinearVelocity(physicsBodyID, JPH::RVec3::sZero());
			}
			continue;
		}

		WorldDouble3 &entityPosition = this->positions.get(entityInst.positionID);
		const WorldDouble2 entityPositionXZ = entityPosition.getXZ();
		const Double3 entityToPlayerDiff = playerPosition - entityPosition;
		const Double2 entityToPlayerDiffXZ = entityToPlayerDiff.getXZ();
		const double distToPlayerXZSqr = entityToPlayerDiffXZ.lengthSquared();
		const double distToPlayerYSqr = entityToPlayerDiff.y * entityToPlayerDiff.y;
		
		Double2 dirToPlayerXZ;
		if (distToPlayerXZSqr >= Constants::Epsilon)
		{
			dirToPlayerXZ = entityToPlayerDiff.getXZ().normalized();
		}
		else
		{
			dirToPlayerXZ = CardinalDirection::North2D; // In case player is standing on top of them
		}

		const Double3 dirToPlayer(dirToPlayerXZ.x, 0.0, dirToPlayerXZ.y);

		const EntityDefinition &entityDef = this->getEntityDef(entityInst.defID);
		const EntityAnimationDefinition &animDef = entityDef.animDef;
		EntityAnimationInstance &animInst = this->animInsts.get(entityInst.animInstID);
		const int currentAnimStateIndex = animInst.currentStateIndex;

		const std::optional<int> idleStateIndex = animDef.findStateIndex(EntityAnimationUtils::STATE_IDLE.c_str());
		if (!idleStateIndex.has_value())
		{
			DebugCrash("Couldn't get enemy idle state index.");
		}

		const std::optional<int> walkStateIndex = animDef.findStateIndex(EntityAnimationUtils::STATE_WALK.c_str());
		if (!walkStateIndex.has_value())
		{
			DebugCrash("Couldn't get enemy walk state index.");
		}

		const std::optional<int> attackStateIndex = animDef.findStateIndex(EntityAnimationUtils::STATE_ATTACK.c_str());
		if (!attackStateIndex.has_value())
		{
			DebugCrash("Couldn't get enemy attack state index.");
		}

		Double3 &entityDir = this->directions.get(entityInst.directionID);
		EntityBehaviorState &behaviorState = this->behaviorStates.get(entityInst.behaviorStateID);
		DebugAssert(behaviorState.type == EntityBehaviorStateType::Enemy);
		EntityEnemyBehaviorState &enemyBehaviorState = behaviorState.enemy;
		const EntityEnemyBehaviorStateType prevEnemyBehaviorStateType = enemyBehaviorState.type;

		if (enemyBehaviorState.dormantFlat)
		{
			enemyBehaviorState.type = EntityEnemyBehaviorStateType::Idle;
			enemyBehaviorState.secondsTillNextAttack = 0.0;
			enemyBehaviorState.hasAttemptedHit = false;
			animInst.setStateIndex(*idleStateIndex);
			const JPH::BodyID &physicsBodyID = entityInst.physicsBodyID;
			if (!physicsBodyID.IsInvalid())
			{
				bodyInterface.SetLinearVelocity(physicsBodyID, JPH::RVec3::sZero());
			}
			continue;
		}

		// Treat XZ and Y distances separately so the enemy doesn't move closer if the player jumps.
		const bool isWithinCloseDetect = (distToPlayerXZSqr <= EnemyToPlayerDetectionCloseDistanceSqr) && (distToPlayerYSqr <= (EnemyToPlayerDetectionCloseDistanceSqr * 2.0));
		const bool isWithinSightDetect = (distToPlayerXZSqr <= EnemyToPlayerDetectionSightDistanceSqr) && (distToPlayerYSqr <= (EnemyToPlayerDetectionSightDistanceSqr * 2.0));
		const bool isCloseEnoughToStartDetectPlayer = isWithinCloseDetect || (isWithinSightDetect && HasLineOfSightToPlayer(entityPositionXZ, playerPosition.getXZ(), voxelChunkManager));
		const bool isFarEnoughToStopDetectPlayer = (distToPlayerXZSqr > EnemyToPlayerDetectionMaxDistanceSqr) || (distToPlayerYSqr > (EnemyToPlayerDetectionMaxDistanceSqr * 2.0));
		const bool isCloseEnoughToStartAttackPlayer = (distToPlayerXZSqr <= EnemyToPlayerMeleeAttackMinDistanceSqr) && (distToPlayerYSqr <= (EnemyToPlayerMeleeAttackMinDistanceSqr * 2.0));
		const bool isFarEnoughToStopAttackPlayer = (distToPlayerXZSqr > EnemyToPlayerMeleeAttackMaxDistanceSqr) || (distToPlayerYSqr > (EnemyToPlayerMeleeAttackMaxDistanceSqr * 2.0));

		const bool invisible = player.effectsState.isInvisible() && (player.effectsState.invisibilityBreakSeconds <= 0.0);
		const bool ignoresInvisibility = invisible && CreatureIgnoresInvisibility(entityDef);
		const bool wander = enemyBehaviorState.peaceful || player.effectsState.hasSanctuary() || (invisible && !ignoresInvisibility);
		if (wander)
		{
			// 0000:1D3C: Sanctuary, and invisibility for anyone it fools, walks a random heading instead of closing in.
			enemyBehaviorState.type = EntityEnemyBehaviorStateType::Idle;
			enemyBehaviorState.secondsTillNextAttack = 0.0;
			enemyBehaviorState.hasAttemptedHit = false;
			animInst.setStateIndex(*walkStateIndex);

			enemyBehaviorState.wanderTurnSeconds -= dt;
			if ((enemyBehaviorState.wanderTurnSeconds <= 0.0) || (entityDir.getXZ().lengthSquared() < Constants::Epsilon))
			{
				enemyBehaviorState.wanderTurnSeconds = 0.75 + (static_cast<double>(random.next() % 100) / 100.0);
				const double turn = (static_cast<int>(random.next() % 180) - 90) * (Constants::Pi / 180.0);
				const double cosine = std::cos(turn);
				const double sine = std::sin(turn);
				Double2 facing = entityDir.getXZ();
				if (facing.lengthSquared() < Constants::Epsilon)
				{
					facing = CardinalDirection::North2D;
				}

				facing = facing.normalized();
				const Double2 turned((facing.x * cosine) - (facing.y * sine), (facing.x * sine) + (facing.y * cosine));
				entityDir = Double3(turned.x, 0.0, turned.y);
			}

			const JPH::BodyID &physicsBodyID = entityInst.physicsBodyID;
			constexpr double entityMoveSpeed = 1.50;
			const Double2 entityVelocity = entityDir.getXZ().normalized() * entityMoveSpeed;
			const WorldDouble2 attemptedNextPosition = entityPositionXZ + (entityVelocity * dt);
			const CoordDouble2 attemptedNextCoord = VoxelUtils::worldPointToCoord(attemptedNextPosition);
			const VoxelChunk *attemptedNextVoxelChunk = voxelChunkManager.findChunkAtPosition(attemptedNextCoord.chunk);
			bool isAttemptedNextPositionValid = false;
			if (attemptedNextVoxelChunk != nullptr)
			{
				const VoxelInt2 attemptedNextVoxelXZ = VoxelUtils::pointToVoxel(attemptedNextCoord.point);
				const VoxelInt3 attemptedNextFloorVoxel(attemptedNextVoxelXZ.x, 0, attemptedNextVoxelXZ.y);
				const VoxelTraitsDefID attemptedNextFloorVoxelTraitsDefID = attemptedNextVoxelChunk->traitsDefIDs.get(attemptedNextFloorVoxel.x, attemptedNextFloorVoxel.y, attemptedNextFloorVoxel.z);
				DebugAssertIndex(attemptedNextVoxelChunk->traitsDefs, attemptedNextFloorVoxelTraitsDefID);
				const VoxelTraitsDefinition &attemptedNextFloorVoxelTraitsDef = attemptedNextVoxelChunk->traitsDefs[attemptedNextFloorVoxelTraitsDefID];
				isAttemptedNextPositionValid = attemptedNextFloorVoxelTraitsDef.type == ArenaVoxelType::Floor;
			}

			if (!isAttemptedNextPositionValid)
			{
				enemyBehaviorState.wanderTurnSeconds = 0.0;
				if (!physicsBodyID.IsInvalid())
				{
					bodyInterface.SetLinearVelocity(physicsBodyID, JPH::RVec3::sZero());
				}
			}
			else if (!physicsBodyID.IsInvalid())
			{
				const JPH::RVec3 physicsVelocity(static_cast<float>(entityVelocity.x), 0.0f, static_cast<float>(entityVelocity.y));
				bodyInterface.SetLinearVelocity(physicsBodyID, physicsVelocity);
			}

			continue;
		}

		if (prevEnemyBehaviorStateType == EntityEnemyBehaviorStateType::Idle)
		{
			if (!isCloseEnoughToStartDetectPlayer)
			{
				continue;
			}

			enemyBehaviorState.type = EntityEnemyBehaviorStateType::MovingToPlayer;
			animInst.setStateIndex(*walkStateIndex);
		}
		else if (prevEnemyBehaviorStateType == EntityEnemyBehaviorStateType::MovingToPlayer)
		{
			entityDir = dirToPlayer;

			const JPH::BodyID &physicsBodyID = entityInst.physicsBodyID;
			DebugAssert(!physicsBodyID.IsInvalid());

			if (isFarEnoughToStopDetectPlayer)
			{
				enemyBehaviorState.type = EntityEnemyBehaviorStateType::Idle;
				animInst.setStateIndex(*idleStateIndex);
				bodyInterface.SetLinearVelocity(physicsBodyID, JPH::RVec3::sZero());
				continue;
			}

			if (!isCloseEnoughToStartAttackPlayer)
			{
				const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();

				// 0000:1FA2 / 29CF:0145 (actors.rs): spellcasting humans & magical creatures cast ranged spells when not silenced and with clear LOS.
				if ((combatState.silenceSecondsRemaining <= 0.0) && HasLineOfSightToPlayer(entityPositionXZ, playerPosition.getXZ(), voxelChunkManager))
				{
					int preferredElement = -1;
					bool isHumanCaster = false;
					bool isCreatureCaster = false;
					int creatureIndex = -1;
					const int casterLevel = std::max(combatState.level, 1);

					if (entityDef.enemy.type == EnemyEntityDefinitionType::Human)
					{
						const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(entityDef.enemy.human.charClassDefID);
						const int minSpThreshold = 200 / casterLevel;
						isHumanCaster = charClassDef.castsMagic && (combatState.currentSpellPoints >= minSpThreshold);
					}
					else if (entityDef.enemy.type == EnemyEntityDefinitionType::Creature)
					{
						creatureIndex = static_cast<int>(entityDef.enemy.creatureDefID);
						const int creatureID = creatureIndex + 1;
						// 0000:1D3C (actors.rs:820): Medusa (0x15) stops casting while player is paralyzed.
						const bool medusaPaused = (creatureID == 0x15) && player.effectsState.isParalyzed();
						const bool hasMagic = (creatureIndex < static_cast<int>(std::size(exeData.entities.creatureMagicEffects))) &&
							(exeData.entities.creatureMagicEffects[creatureIndex] != 0);
						const bool hasSpecialSpell = HasAuthenticCreatureSpell(creatureIndex, exeData);
						if (!medusaPaused && (hasSpecialSpell || hasMagic || (creatureID == 0x05) || (creatureID == 0x06) ||
							(creatureID == 0x0D) || (creatureID == 0x10) || (creatureID == 0x11) ||
							(creatureID == 0x13) || (creatureID == 0x14) || (creatureID == 0x15) || (creatureID == 0x17) || (creatureID == 0x18)))
						{
							isCreatureCaster = true;
							if ((creatureID == 0x06) || (creatureID == 0x13)) preferredElement = 0; // Fire
							else if (creatureID == 0x11) preferredElement = 1; // Cold
							else if (creatureID == 0x17) preferredElement = 3; // Shock
						}
					}

					if (isHumanCaster || isCreatureCaster)
					{
						enemyBehaviorState.secondsTillNextSpell -= dt;
						if (enemyBehaviorState.secondsTillNextSpell <= 0.0)
						{
							enemyBehaviorState.secondsTillNextSpell = 3.0 + (static_cast<double>(random.next(250)) / 100.0);
							const ArenaTypes::Spellsg &stdSpells = BinaryAssetLibrary::getInstance().getStandardSpells();
							int chosenSpell = -1;
							int spentSp = 0;

							if (isHumanCaster)
							{
								// 0000:1FA2 (actors.rs:863-884): pick from DGROUP 6259 (16 spells) affordable by current SP.
								for (int attempt = 0; attempt < 16; attempt++)
								{
									const int candidate = static_cast<int>(exeData.entities.humanEnemySpells[game.arenaRandom.next() % 16]);
									if ((candidate >= 0) && (candidate < Player::StandardSpellCount))
									{
										const int spellCost = std::max(static_cast<int>(stdSpells[candidate].cost) / casterLevel, 1);
										if (combatState.currentSpellPoints >= spellCost)
										{
											chosenSpell = candidate;
											spentSp = spellCost;
											break;
										}
									}
								}
							}
							else
							{
								chosenSpell = PickAuthenticCreatureSpell(creatureIndex, exeData, game.arenaRandom);
								if (chosenSpell < 0)
								{
									chosenSpell = SpellCast::pickEnemyAttackSpell(preferredElement, game.arenaRandom);
								}
							}

							if (chosenSpell >= 0)
							{
								if (isHumanCaster && (spentSp > 0))
								{
									combatState.currentSpellPoints = std::max(combatState.currentSpellPoints - spentSp, 0);
								}

								const int visualIdx = SpellCast::visualIndex(stdSpells[chosenSpell].element, game.arenaRandom);
								const BoundingBox3D &enemyBBox = this->boundingBoxes.get(entityInst.bboxID);
								const WorldDouble3 launchPos(entityPosition.x, entityPosition.y + enemyBBox.halfHeight, entityPosition.z);
								Double3 launchDir = playerPosition - launchPos;
								if (launchDir.lengthSquared() >= Constants::Epsilon)
								{
									launchDir = launchDir.normalized();
									EntityInitInfo projInfo = CombatLogic::getSpellProjectileEntityInitInfo(chosenSpell, visualIdx, launchPos, launchDir);
									if (projInfo.defID >= 0)
									{
										projInfo.isEnemySpell = true;
										projInfo.casterEntityInstID = entityInstID;
										projInfo.casterLevel = casterLevel;
										game.gameState.queueEntityInstantiate(projInfo);
									}
								}
							}
						}
					}
				}

				const double entityMoveSpeed = GetEnemyMoveSpeed(entityDef, game.gameState, exeData);
				const Double2 entityVelocity = entityDir.getXZ() * entityMoveSpeed;

				// 2433 / movement.rs:178: open closed unlocked doors directly ahead of pursuing enemies.
				const WorldDouble2 doorProbePosition = entityPositionXZ + (entityDir.getXZ() * 0.75);
				TryOpenUnlockedDoorForEnemy(doorProbePosition, game.sceneManager.voxelChunkManager, game.audioManager, game.gameState.getActiveCeilingScale());

				const WorldDouble2 attemptedNextPosition = entityPositionXZ + (entityVelocity * dt);
				const CoordDouble2 attemptedNextCoord = VoxelUtils::worldPointToCoord(attemptedNextPosition);
				const VoxelChunk *attemptedNextVoxelChunk = voxelChunkManager.findChunkAtPosition(attemptedNextCoord.chunk);

				bool isAttemptedNextPositionValid = false;
				if (attemptedNextVoxelChunk != nullptr)
				{
					const VoxelInt2 attemptedNextVoxelXZ = VoxelUtils::pointToVoxel(attemptedNextCoord.point);
					const VoxelInt3 attemptedNextFloorVoxel(attemptedNextVoxelXZ.x, 0, attemptedNextVoxelXZ.y);

					const VoxelTraitsDefID attemptedNextFloorVoxelTraitsDefID = attemptedNextVoxelChunk->traitsDefIDs.get(attemptedNextFloorVoxel.x, attemptedNextFloorVoxel.y, attemptedNextFloorVoxel.z);
					DebugAssertIndex(attemptedNextVoxelChunk->traitsDefs, attemptedNextFloorVoxelTraitsDefID);
					const VoxelTraitsDefinition &attemptedNextFloorVoxelTraitsDef = attemptedNextVoxelChunk->traitsDefs[attemptedNextFloorVoxelTraitsDefID];
					isAttemptedNextPositionValid = attemptedNextFloorVoxelTraitsDef.type == ArenaVoxelType::Floor;
				}

				if (!isAttemptedNextPositionValid)
				{
					// Okay to stay in walk animation if being kept from going into chasm.
					bodyInterface.SetLinearVelocity(physicsBodyID, JPH::RVec3::sZero());
					continue;
				}

				const JPH::RVec3 physicsVelocity(static_cast<float>(entityVelocity.x), 0.0f, static_cast<float>(entityVelocity.y));
				bodyInterface.SetLinearVelocity(physicsBodyID, physicsVelocity);
				continue;
			}

			enemyBehaviorState.type = EntityEnemyBehaviorStateType::AttackPlayer;
			enemyBehaviorState.secondsTillNextAttack = random.nextReal() * 0.15;
			animInst.setStateIndex(*idleStateIndex);
			bodyInterface.SetLinearVelocity(physicsBodyID, JPH::RVec3::sZero());
		}
		else if (prevEnemyBehaviorStateType == EntityEnemyBehaviorStateType::AttackPlayer)
		{
			entityDir = dirToPlayer;

			if (currentAnimStateIndex != *attackStateIndex)
			{
				if (isFarEnoughToStopAttackPlayer)
				{
					enemyBehaviorState.secondsTillNextAttack = 0.0;
					enemyBehaviorState.type = EntityEnemyBehaviorStateType::MovingToPlayer;
					animInst.setStateIndex(*walkStateIndex);
					continue;
				}

				enemyBehaviorState.secondsTillNextAttack -= dt;
				if (enemyBehaviorState.secondsTillNextAttack > 0.0)
				{
					continue;
				}

				enemyBehaviorState.secondsTillNextAttack = 0.0;
				enemyBehaviorState.hasAttemptedHit = false;
				animInst.setStateIndex(*attackStateIndex);
				continue;
			}

			const bool isHitAllowed = !enemyBehaviorState.hasAttemptedHit && (animInst.progressPercent >= 0.50);
			if (isHitAllowed)
			{
				enemyBehaviorState.hasAttemptedHit = true;

				if (!isFarEnoughToStopAttackPlayer)
				{
					CombatLogic::onPlayerHitByEntity(entityInstID, game);
				}
			}

			const bool isSwingFinished = animInst.isFinished();
			if (!isSwingFinished)
			{
				continue;
			}

			if (isFarEnoughToStopAttackPlayer)
			{
				enemyBehaviorState.type = EntityEnemyBehaviorStateType::MovingToPlayer;
				enemyBehaviorState.hasAttemptedHit = false;
				animInst.setStateIndex(*walkStateIndex);
				continue;
			}

			enemyBehaviorState.secondsTillNextAttack = GetEnemyNextWeaponSwingSeconds(random);
			enemyBehaviorState.hasAttemptedHit = false;
			animInst.setStateIndex(*idleStateIndex);
		}
		else
		{
			DebugNotImplementedMsg(std::to_string(static_cast<int>(prevEnemyBehaviorStateType)));
		}
	}
}

std::string EntityChunkManager::getCreatureSoundFilename(const EntityDefID defID) const
{
	const EntityDefinition &entityDef = this->getEntityDef(defID);
	if (entityDef.type != EntityDefinitionType::Enemy)
	{
		return std::string();
	}

	const EnemyEntityDefinition &enemyDef = entityDef.enemy;
	if (enemyDef.type != EnemyEntityDefinitionType::Creature)
	{
		return std::string();
	}

	const CreatureDefinitionLibrary &creatureDefLibrary = CreatureDefinitionLibrary::getInstance();
	const CreatureDefinition &creatureDef = creatureDefLibrary.getDefinition(enemyDef.creatureDefID);
	const std::string_view creatureSoundName = creatureDef.soundName;
	return String::toUppercase(std::string(creatureSoundName));
}

EntityInstanceID EntityChunkManager::getEntityFromPhysicsBodyID(JPH::BodyID bodyID) const
{
	if (bodyID.IsInvalid())
	{
		return -1;
	}

	// @todo: probably want a smarter lookup than this
	for (const EntityInstance &entityInst : this->entities.values)
	{
		if (entityInst.physicsBodyID == bodyID)
		{
			return entityInst.instanceID;
		}
	}

	return -1;
}

void EntityChunkManager::getEntityObservedResult(EntityInstanceID id, const WorldDouble3 &eyePosition, EntityObservedResult &result) const
{
	const EntityInstance &entityInst = this->entities.get(id);
	const EntityDefinition &entityDef = this->getEntityDef(entityInst.defID);
	const EntityAnimationDefinition &animDef = entityDef.animDef;
	const EntityAnimationInstance &animInst = this->animInsts.get(entityInst.animInstID);

	const WorldDouble2 eyePositionXZ = eyePosition.getXZ();
	const WorldDouble3 entityPosition = this->positions.get(entityInst.positionID);
	const WorldDouble2 entityPositionXZ = entityPosition.getXZ();

	const int stateIndex = animInst.currentStateIndex;
	DebugAssert(stateIndex >= 0);
	DebugAssert(stateIndex < animDef.stateCount);
	const EntityAnimationDefinitionState &animDefState = animDef.states[stateIndex];
	const int angleCount = animDefState.keyframeListCount;

	// Get animation angle based on relative facing to camera. Static entities always face the camera.
	Radians animAngle = 0.0;
	if (!entityInst.isTransformStatic())
	{
		const Double3 &entityDir = this->directions.get(entityInst.directionID);
		const Double2 diffDir = (eyePositionXZ - entityPositionXZ).normalized();
		const Radians entityAngle = MathUtils::fullAtan2(entityDir.getXZ());
		const Radians diffAngle = MathUtils::fullAtan2(diffDir);
		const Radians relativeAngle = Constants::TwoPi + (entityAngle - diffAngle);

		// Keep final direction centered within its angle range.
		const Radians angleBias = (Constants::TwoPi / static_cast<double>(angleCount)) * 0.50;

		animAngle = std::fmod(relativeAngle + angleBias, Constants::TwoPi);
	}

	// Get current keyframe list.
	const double angleCountReal = static_cast<double>(angleCount);
	const double anglePercent = animAngle / Constants::TwoPi;
	const int unclampedAngleIndex = static_cast<int>(angleCountReal * anglePercent);
	const int angleIndex = std::clamp(unclampedAngleIndex, 0, angleCount - 1);
	const int animDefKeyframeListIndex = animDefState.keyframeListsIndex + angleIndex;
	DebugAssert(angleIndex >= 0);
	DebugAssert(angleIndex < animDefState.keyframeListCount);
	DebugAssert(animDefKeyframeListIndex < animDef.keyframeListCount);
	const EntityAnimationDefinitionKeyframeList &animDefKeyframeList = animDef.keyframeLists[animDefKeyframeListIndex];

	// Get current keyframe.
	const int frameCount = animDefKeyframeList.keyframeCount;
	const double frameCountReal = static_cast<double>(frameCount);
	const int unclampedFrameIndex = static_cast<int>(frameCountReal * animInst.progressPercent);
	const int frameIndex = std::clamp(unclampedFrameIndex, 0, frameCount - 1);
	const int animDefKeyframeIndex = animDefKeyframeList.keyframesIndex + frameIndex;
	DebugAssert(frameIndex >= 0);
	DebugAssert(frameIndex < frameCount);
	DebugAssert(animDefKeyframeIndex < animDef.keyframeCount);
	const EntityAnimationDefinitionKeyframe &animDefKeyframe = animDef.keyframes[animDefKeyframeIndex];
	const int linearizedKeyframeIndex = animDefKeyframe.linearizedIndex;
	DebugAssert(linearizedKeyframeIndex >= 0);
	DebugAssert(linearizedKeyframeIndex < animDef.keyframeCount);

	result.init(id, linearizedKeyframeIndex);
}

void EntityChunkManager::updateCreatureSounds(double dt, const WorldDouble3 &playerPosition, Random &random, AudioManager &audioManager)
{
	this->creatureSoundGlobalCooldown = std::max(this->creatureSoundGlobalCooldown - dt, 0.0);

	for (const EntityInstanceID entityInstID : this->enemyEntityInstIDs)
	{
		const EntityInstance &entityInst = this->entities.get(entityInstID);
		EntityBehaviorState &behaviorState = this->behaviorStates.get(entityInst.behaviorStateID);
		if (!behaviorState.isCreature())
		{
			continue;
		}

		const EntityCombatState &combatState = this->combatStates.get(entityInst.combatStateID);
		if (combatState.isInDeathState())
		{
			continue;
		}

		double &secondsTillCreatureSound = behaviorState.enemy.secondsTillNextCreatureSound;
		secondsTillCreatureSound -= dt;
		if (secondsTillCreatureSound <= 0.0)
		{
			// Always reset the timer even when out of earshot so creatures don't all yell at once when approached.
			secondsTillCreatureSound = EntityUtils::nextCreatureSoundWaitSeconds(random);

			if (this->creatureSoundGlobalCooldown > 0.0)
			{
				continue;
			}

			const WorldDouble3 entityPosition = this->positions.get(entityInst.positionID);
			const BoundingBox3D &entityBBox = this->boundingBoxes.get(entityInst.bboxID);
			const WorldDouble3 entitySoundPosition(entityPosition.x, entityPosition.y + entityBBox.halfHeight, entityPosition.z);
			if (PlayerLogic::canHearCreatureSound(playerPosition, entitySoundPosition))
			{
				// @todo: store some kind of sound def ID w/ the secondsTillCreatureSound instead of generating the sound filename here.
				const std::string creatureSoundFilename = this->getCreatureSoundFilename(entityInst.defID);
				if (creatureSoundFilename.empty() || audioManager.anyPlayingSounds(creatureSoundFilename))
				{
					continue;
				}

				// Center the sound inside the creature.
				audioManager.playSoundOneShot(creatureSoundFilename, entitySoundPosition);
				this->creatureSoundGlobalCooldown = 3.0;
			}
		}
	}
}

void EntityChunkManager::updateFadedElevatedPlatforms(EntityChunk &entityChunk, const VoxelChunk &voxelChunk, double ceilingScale, JPH::PhysicsSystem &physicsSystem)
{
	for (const VoxelFadeAnimationInstance &fadeAnimInst : voxelChunk.fadeAnimInsts)
	{
		if (fadeAnimInst.isDoneFading())
		{
			for (int i = static_cast<int>(entityChunk.entityIDs.size()) - 1; i >= 0; i--)
			{
				const EntityInstanceID entityInstID = entityChunk.entityIDs[i];
				const EntityInstance &entityInst = this->entities.get(entityInstID);
				WorldDouble3 &entityPosition = this->positions.get(entityInst.positionID);
				WorldInt3 entityWorldVoxel = VoxelUtils::pointToVoxel(entityPosition, ceilingScale);
				const CoordInt3 entityVoxelCoord = VoxelUtils::worldVoxelToCoord(entityWorldVoxel);
				const VoxelInt3 entityVoxel = entityVoxelCoord.voxel;
				const bool matchesFadedVoxel = (entityVoxel.x == fadeAnimInst.x) && (entityVoxel.y == fadeAnimInst.y) && (entityVoxel.z == fadeAnimInst.z);

				// @todo: we don't know if this was a raised platform because the voxel shape has already changed this frame, so just assume yes for "can be elevated" entities
				if (matchesFadedVoxel && entityInst.canUseElevatedPlatforms())
				{
					JPH::BodyInterface &bodyInterface = physicsSystem.GetBodyInterface();
					const JPH::BodyID entityPhysicsBodyID = entityInst.physicsBodyID;
					const JPH::RVec3 oldEntityPhysicsPosition = bodyInterface.GetPosition(entityPhysicsBodyID);
					const JPH::ShapeRefC entityPhysicsShape = bodyInterface.GetShape(entityPhysicsBodyID);
					const JPH::AABox entityColliderBBox = entityPhysicsShape->GetLocalBounds();
					const float entityColliderHeight = entityColliderBBox.GetSize().GetY();
					const double newEntityFeetY = ceilingScale;
					entityPosition.y = newEntityFeetY; // Probably don't need entity def Y offset

					const double newEntityPhysicsCenterY = newEntityFeetY + (entityColliderHeight * 0.50);
					const JPH::RVec3 newEntityPhysicsPosition(oldEntityPhysicsPosition.GetX(), static_cast<float>(newEntityPhysicsCenterY), oldEntityPhysicsPosition.GetZ());
					bodyInterface.SetPosition(entityPhysicsBodyID, newEntityPhysicsPosition, JPH::EActivation::Activate);
				}
			}
		}
	}
}

Span<const EntityInstanceID> EntityChunkManager::getPendingDestroyEntityIDs() const
{
	return this->destroyedEntityIDs;
}

bool EntityChunkManager::isEntityInDeathState(EntityInstanceID entityInstID) const
{
	const EntityInstance &entityInst = this->entities.get(entityInstID);
	if (entityInst.combatStateID < 0)
	{
		return false;
	}

	return this->combatStates.get(entityInst.combatStateID).isInDeathState();
}

WorldInt3 EntityChunkManager::getEntityRemovalVoxel(const EntityInstance &entityInst, double ceilingScale) const
{
	const EntityDefinition &entityDef = this->getEntityDef(entityInst.defID);
	if (entityInst.hasLevelPlacementVoxel &&
		((entityDef.type == EntityDefinitionType::Enemy) || (entityDef.type == EntityDefinitionType::Container)))
	{
		return WorldInt3(entityInst.levelPlacementVoxelXZ.x, 1, entityInst.levelPlacementVoxelXZ.y);
	}

	const WorldDouble3 entityPosition = this->positions.get(entityInst.positionID);
	return VoxelUtils::pointToVoxel(entityPosition, ceilingScale);
}

void EntityChunkManager::updateDeathStates(JPH::PhysicsSystem &physicsSystem, AudioManager &audioManager, Game &game)
{
	JPH::BodyInterface &bodyInterface = physicsSystem.GetBodyInterface();

	// @todo citizens should actually leave a corpse but it's removed a moment afterwards when guards are called
	// @todo maybe split this loop into citizenEntityInstIDs and enemyEntityInstIDs

	for (EntityInstance &entityInst : this->entities.values)
	{
		if (!entityInst.canBeKilledInCombat())
		{
			continue;
		}

		EntityCombatState &combatState = this->combatStates.get(entityInst.combatStateID);
		if (!combatState.isDying)
		{
			continue;
		}

		const EntityInstanceID entityInstID = entityInst.instanceID;
		const EntityDefinition &entityDef = this->getEntityDef(entityInst.defID);
		const EntityAnimationDefinition &animDef = entityDef.animDef;
		const std::optional<int> deathAnimStateIndex = animDef.findStateIndex(EntityAnimationUtils::STATE_DEATH.c_str());
		if (!deathAnimStateIndex.has_value())
		{
			// No death animation.
			if (entityInst.hasLevelPlacementVoxel)
			{
				const double ceilingScale = game.gameState.getActiveCeilingScale();
				game.gameState.recordActiveLevelRemovedEntity(this->getEntityRemovalVoxel(entityInst, ceilingScale));
			}
			this->queueEntityDestroy(entityInstID, true);
			continue;
		}

		const bool entityLeavesCorpse = EntityUtils::leavesCorpse(entityDef);
		EntityAnimationInstance &animInst = this->animInsts.get(entityInst.animInstID);
		const bool inDeathAnim = animInst.currentStateIndex == *deathAnimStateIndex;
		if (!inDeathAnim)
		{
			// Start death animation.
			animInst.setStateIndex(*deathAnimStateIndex);

			if (entityLeavesCorpse)
			{
				const WorldDouble3 entityPosition = this->positions.get(entityInst.positionID);
				audioManager.playSoundOneShot(ArenaSoundName::BodyFall, entityPosition);
			}

			continue;
		}

		if (animInst.isFinished())
		{
			if (!combatState.isDead)
			{
				// Entity is now a corpse.
				combatState.isDying = false;
				combatState.isDead = true;

				bool hasCarriedKey = false;
				if (entityInst.behaviorStateID >= 0)
				{
					const EntityBehaviorState &behaviorState = this->behaviorStates.get(entityInst.behaviorStateID);
					hasCarriedKey = (behaviorState.type == EntityBehaviorStateType::Enemy) && (behaviorState.enemy.carriedKeyID >= 0);
				}

				const bool hasUnlootedItems = (entityInst.itemInventoryInstID >= 0) &&
					(this->itemInventories.get(entityInst.itemInventoryInstID).getOccupiedSlotCount() > 0);
				if (entityInst.hasLevelPlacementVoxel && (!entityLeavesCorpse || (!hasCarriedKey && !hasUnlootedItems)))
				{
					const double ceilingScale = game.gameState.getActiveCeilingScale();
					game.gameState.recordActiveLevelRemovedEntity(this->getEntityRemovalVoxel(entityInst, ceilingScale));
				}

				if (entityLeavesCorpse)
				{
					JPH::BodyID &physicsBodyID = entityInst.physicsBodyID;
					if (!physicsBodyID.IsInvalid())
					{
						bodyInterface.RemoveBody(physicsBodyID);
						bodyInterface.DestroyBody(physicsBodyID);
						physicsBodyID = Physics::INVALID_BODY_ID;
					}
				}
				else
				{
					this->queueEntityDestroy(entityInstID, true);
				}
			}
		}
	}
}

void EntityChunkManager::updateVfx(double dt, WorldDouble3 playerPosition, double ceilingScale, const VoxelChunkManager &voxelChunkManager)
{
	std::vector<EntityInstanceID> vfxEntitiesToDestroy;
	for (const EntityInstanceID entityInstID : this->vfxEntityInstIDs)
	{
		const EntityInstance &entityInst = this->entities.get(entityInstID);
		const EntityAnimationInstance &animInst = this->animInsts.get(entityInst.animInstID);
		if (animInst.isFinished())
		{
			vfxEntitiesToDestroy.emplace_back(entityInstID);
			continue;
		}

		const WorldDouble3 entityPosition = this->positions.get(entityInst.positionID);
		const EntityDefinition &entityDef = this->getEntityDef(entityInst.defID);
		const VfxEntityDefinition &vfxEntityDef = entityDef.vfx;

		bool isProjectileOutsidePlayArea = false;
		if (vfxEntityDef.type == VfxEntityAnimationType::BowProjectile)
		{
			if (entityPosition.y < 0.0)
			{
				isProjectileOutsidePlayArea = true;
			}
		}
		else if (vfxEntityDef.type == VfxEntityAnimationType::SpellProjectile)
		{
			if (entityInst.spellStateID >= 0)
			{
				EntitySpellState &spellState = this->spellStates.get(entityInst.spellStateID);
				if (spellState.isLightBall())
				{
					spellState.secondsRemaining -= dt;
					if (spellState.secondsRemaining <= 0.0)
					{
						isProjectileOutsidePlayArea = true;
					}
				}
			}

			constexpr double maxSpellProjectileDistance = 100.0;
			constexpr double maxSpellProjectileDistanceSqr = maxSpellProjectileDistance * maxSpellProjectileDistance;

			const double spellProjectileDistanceSqr = (entityPosition - playerPosition).lengthSquared();
			if (spellProjectileDistanceSqr > maxSpellProjectileDistanceSqr)
			{
				isProjectileOutsidePlayArea = true;
			}
		}

		if (isProjectileOutsidePlayArea)
		{
			vfxEntitiesToDestroy.emplace_back(entityInstID);
		}
	}

	for (const EntityInstanceID entityInstID : vfxEntitiesToDestroy)
	{
		this->queueEntityDestroy(entityInstID, true); // @todo shouldn't need to notify chunk, it should just be a loose entity in entitychunkmanager
	}
}

EntityInstanceID EntityChunkManager::createEntity(const EntityInitInfo &initInfo, Random &random, JPH::PhysicsSystem &physicsSystem, Renderer &renderer)
{
	const EntityInstanceID entityInstID = this->entities.alloc();
	if (entityInstID < 0)
	{
		DebugLogError("Couldn't allocate EntityInstanceID.");
		return -1;
	}

	EntityInstance &entityInst = this->entities.get(entityInstID);

	// Register with chunk if possible.
	// @todo: not all entities should need registering, like vfx
	const ChunkInt2 chunkPos = VoxelUtils::worldPointToChunk(initInfo.feetPosition);
	EntityChunk *entityChunk = this->findChunkAtPosition(chunkPos);
	if (entityChunk != nullptr)
	{
		entityChunk->entityIDs.emplace_back(entityInstID);
	}

	const EntityDefinition &entityDef = this->getEntityDef(initInfo.defID);
	this->initializeEntity(entityInst, entityInstID, entityDef, entityDef.animDef, initInfo, random, physicsSystem, renderer);

	return entityInstID;
}

void EntityChunkManager::setEnemyBehaviorState(EntityInstanceID id, EntityEnemyBehaviorStateType stateType)
{
	EntityInstance &entityInst = this->entities.get(id);
	DebugAssert(entityInst.behaviorStateID >= 0);

	EntityBehaviorState &behaviorState = this->behaviorStates.get(entityInst.behaviorStateID);
	DebugAssert(behaviorState.type == EntityBehaviorStateType::Enemy);

	DebugNotImplemented();

	switch (stateType)
	{
	case EntityEnemyBehaviorStateType::Idle:
		break;
	case EntityEnemyBehaviorStateType::MovingToPlayer:
		// @todo change animation state to moving, let updateEnemyBehaviorStates() do the animation checks/changes in case of distance etc
		break;
	default:
		DebugNotImplemented();
		break;
	}
}

void EntityChunkManager::setCitizenBehaviorState(EntityInstanceID id, EntityCitizenBehaviorStateType stateType)
{
	EntityInstance &entityInst = this->entities.get(id);
	DebugAssert(entityInst.behaviorStateID >= 0);

	EntityBehaviorState &behaviorState = this->behaviorStates.get(entityInst.behaviorStateID);
	DebugAssert(behaviorState.type == EntityBehaviorStateType::Citizen);

	DebugNotImplemented();

	switch (stateType)
	{
	case EntityCitizenBehaviorStateType::Idle:
		// Idle is the "don't do anything at all" state, they just sit there until returned to a normal state like moving or talking.
		break;
	case EntityCitizenBehaviorStateType::Moving:
		// @todo change animation to moving, let updateCitizenBehaviorStates() do the animation checks/changes in case of distance etc
		break;
	case EntityCitizenBehaviorStateType::TalkingToPlayer:
		break;
	default:
		DebugNotImplemented();
		break;
	}
}

bool EntityChunkManager::anyCitizensNearby(WorldDouble3 position) const
{
	constexpr double distanceLimitSqr = PlayerConstants::SAFE_SLEEP_DISTANCE * PlayerConstants::SAFE_SLEEP_DISTANCE;

	for (const EntityInstanceID entityInstID : this->citizenEntityInstIDs)
	{
		const EntityInstance &entityInst = this->entities.get(entityInstID);
		const WorldDouble3 entityPosition = this->positions.get(entityInst.positionID);
		const double distanceSqr = (entityPosition - position).lengthSquared();
		if (distanceSqr <= distanceLimitSqr)
		{
			return true;
		}
	}

	return false;
}

bool EntityChunkManager::anyEnemiesNearby(WorldDouble3 position) const
{
	constexpr double distanceLimitSqr = PlayerConstants::SAFE_SLEEP_DISTANCE * PlayerConstants::SAFE_SLEEP_DISTANCE;

	for (const EntityInstanceID entityInstID : this->enemyEntityInstIDs)
	{
		const EntityInstance &entityInst = this->entities.get(entityInstID);
		const EntityCombatState &entityCombatState = this->combatStates.get(entityInst.combatStateID);
		if (entityCombatState.isInDeathState())
		{
			continue;
		}

		if (entityInst.behaviorStateID >= 0)
		{
			const EntityBehaviorState &behaviorState = this->behaviorStates.get(entityInst.behaviorStateID);
			if ((behaviorState.type == EntityBehaviorStateType::Enemy) && (behaviorState.enemy.dormantFlat || behaviorState.enemy.peaceful))
			{
				continue;
			}
		}

		if ((entityInst.behaviorStateID >= 0) && this->behaviorStates.get(entityInst.behaviorStateID).enemy.peaceful)
		{
			continue;
		}

		const WorldDouble3 entityPosition = this->positions.get(entityInst.positionID);
		const double distanceSqr = (entityPosition - position).lengthSquared();
		if (distanceSqr <= distanceLimitSqr)
		{
			return true;
		}
	}

	return false;
}

void EntityChunkManager::setVehicleOccupied(EntityInstanceID id, bool isOccupied)
{
	EntityInstance &entityInst = this->entities.get(id);
	EntityVehicleState &vehicleState = this->vehicleStates.get(entityInst.vehicleStateID);
	DebugAssert(vehicleState.isOccupied != isOccupied);
	vehicleState.isOccupied = isOccupied;
}

void EntityChunkManager::setVehicleSideViewEnabled(bool enabled)
{
	for (const EntityInstance &entityInst : this->entities.values)
	{
		if (!entityInst.isVehicle())
		{
			continue;
		}

		EntityAnimationInstance &animInst = this->animInsts.get(entityInst.animInstID);
		constexpr int idleStateIndex = 0;
		constexpr int idleSideStateIndex = 1;
		const int newStateIndex = enabled ? idleSideStateIndex : idleStateIndex;
		animInst.setStateIndex(newStateIndex);
	}
}

void EntityChunkManager::updatePrePhysicsStep(double dt, Span<const ChunkInt2> activeChunkPositions, Span<const ChunkInt2> newChunkPositions,
	Span<const ChunkInt2> freedChunkPositions, Player &player, const LevelDefinition *activeLevelDef, const LevelInfoDefinition *activeLevelInfoDef,
	const MapSubDefinition &mapSubDef, Span<const LevelDefinition> levelDefs, Span<const int> levelInfoDefIndices,
	Span<const LevelInfoDefinition> levelInfoDefs, const EntityGenInfo &entityGenInfo, const std::optional<CitizenGenInfo> &citizenGenInfo,
	double ceilingScale, Game &game)
{
	const VoxelChunkManager &voxelChunkManager = game.sceneManager.voxelChunkManager;
	JPH::PhysicsSystem &physicsSystem = game.physicsSystem;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;
	AudioManager &audioManager = game.audioManager;
	Random &random = game.random;

	for (const ChunkInt2 chunkPos : freedChunkPositions)
	{
		const int chunkIndex = this->getChunkIndex(chunkPos);
		const EntityChunk &entityChunk = this->getChunkAtIndex(chunkIndex);
		for (const EntityInstanceID entityInstID : entityChunk.entityIDs)
		{
			this->queueEntityDestroy(entityInstID, false);
		}

		this->recycleChunk(chunkIndex);
	}

	const MapType mapType = mapSubDef.type;
	for (const ChunkInt2 chunkPos : newChunkPositions)
	{
		const VoxelChunk &voxelChunk = voxelChunkManager.getChunkAtPosition(chunkPos);
		const int spawnIndex = this->spawnChunk();
		EntityChunk &entityChunk = this->getChunkAtIndex(spawnIndex);
		entityChunk.init(chunkPos, voxelChunk.height);

		// Default to the active level def unless it's the wilderness which relies on this chunk coordinate.
		const LevelDefinition *levelDefPtr = activeLevelDef;
		const LevelInfoDefinition *levelInfoDefPtr = activeLevelInfoDef;
		if (mapType == MapType::Wilderness)
		{
			const MapDefinitionWild &mapDefWild = mapSubDef.wild;
			const int levelDefIndex = mapDefWild.getLevelDefIndex(chunkPos);
			levelDefPtr = &levelDefs[levelDefIndex];

			const int levelInfoDefIndex = levelInfoDefIndices[levelDefIndex];
			levelInfoDefPtr = &levelInfoDefs[levelInfoDefIndex];
		}

		this->populateChunk(entityChunk, voxelChunk, *levelDefPtr, *levelInfoDefPtr, mapSubDef, entityGenInfo, citizenGenInfo, ceilingScale, random, physicsSystem, textureManager, renderer);
	}

	// Free any unneeded chunks for memory savings in case the chunk distance was once large
	// and is now small. This is significant even for chunk distance 2->1, or 25->9 chunks.
	this->chunkPool.clear();

	const WorldDouble3 playerPosition = player.getEyePosition();
	const WorldDouble2 playerPositionXZ = playerPosition.getXZ();
	const bool isPlayerMoving = player.isMoving();

	const WeaponAnimationLibrary &weaponAnimLibrary = WeaponAnimationLibrary::getInstance();
	const WeaponAnimationDefinitionID weaponAnimDefID = player.getEquippedWeaponAnimationDefID();
	const WeaponAnimationDefinition &weaponAnimDef = weaponAnimLibrary.getDefinition(weaponAnimDefID);
	const WeaponAnimationInstance &weaponAnimInst = player.weaponAnimInst;
	const WeaponAnimationDefinitionState &weaponAnimDefState = weaponAnimDef.states[weaponAnimInst.currentStateIndex];
	const bool isPlayerWeaponSheathed = WeaponAnimationUtils::isSheathed(weaponAnimDefState);

	// @todo: this could support entities not registered to a chunk if we iterate over categories of entityInstIDs instead (all citizens, then all creatures, etc)
	// - at some point may want to store an EntityInstance bool like "isArbitrarySpawn" or something that says "I don't despawn with a chunk" for vfx and temporaries

	for (const ChunkInt2 chunkPos : activeChunkPositions)
	{
		const int chunkIndex = this->getChunkIndex(chunkPos);
		EntityChunk &entityChunk = this->getChunkAtIndex(chunkIndex);
		const VoxelChunk &voxelChunk = voxelChunkManager.getChunkAtPosition(chunkPos);
		this->updateFadedElevatedPlatforms(entityChunk, voxelChunk, ceilingScale, physicsSystem);
	}

	for (const EntityInstance &entityInst : this->entities.values)
	{
		EntityAnimationInstance &animInst = this->animInsts.get(entityInst.animInstID);
		animInst.update(dt);
	}

	this->occupiedVoxels.clear();
	for (const EntityInstance &entityInst : this->entities.values)
	{
		const EntityDefinition &entityDef = this->getEntityDef(entityInst.defID);
		const bool canOccupyVoxel = entityDef.type != EntityDefinitionType::Vfx;
		if (!canOccupyVoxel)
		{
			continue;
		}

		const WorldDouble3 entityPosition = this->positions.get(entityInst.positionID);
		const WorldDouble2 entityPositionXZ = entityPosition.getXZ();
		const WorldInt2 entityWorldVoxelXZ = VoxelUtils::pointToVoxel(entityPositionXZ);
		this->occupiedVoxels.emplace(entityWorldVoxelXZ, entityInst.instanceID);
	}

	this->updateCitizenBehaviors(dt, playerPositionXZ, isPlayerMoving, isPlayerWeaponSheathed, random, physicsSystem, voxelChunkManager);
	this->updateEnemyBehaviors(dt, playerPosition, player, game);

	if (player.vehicleState.isInVehicle())
	{
		const EntityInstance *vehicleEntityInst = this->entities.tryGet(player.vehicleState.occupiedEntityInstID);
		if (vehicleEntityInst != nullptr)
		{
			WorldDouble3 &vehiclePosition = this->positions.get(vehicleEntityInst->positionID);
			vehiclePosition.x = playerPosition.x;
			vehiclePosition.z = playerPosition.z;
		}
		else
		{
			game.player.vehicleState.clear();
		}
	}

	this->updateCreatureSounds(dt, playerPosition, random, audioManager);
	this->updateDeathStates(physicsSystem, audioManager, game);
	this->updateVfx(dt, playerPosition, ceilingScale, voxelChunkManager);
}

void EntityChunkManager::updatePostPhysicsStep(const VoxelChunkManager &voxelChunkManager, JPH::PhysicsSystem &physicsSystem)
{
	JPH::BodyInterface &bodyInterface = physicsSystem.GetBodyInterface();

	for (const EntityInstanceID entityInstID : this->enemyEntityInstIDs)
	{
		EntityInstance &entityInst = this->entities.get(entityInstID);
		const EntityCombatState &combatState = this->combatStates.get(entityInst.combatStateID);
		if (combatState.isInDeathState())
		{
			continue;
		}

		const JPH::BodyID &physicsBodyID = entityInst.physicsBodyID;
		const JPH::RVec3 physicsPosition = bodyInterface.GetPosition(physicsBodyID);
		const JPH::ShapeRefC physicsShape = bodyInterface.GetShape(physicsBodyID);
		const JPH::AABox physicsColliderBBox = physicsShape->GetLocalBounds();
		const float physicsColliderHeight = physicsColliderBBox.GetSize().GetY();
		const float physicsColliderCenterToFeetDistance = physicsColliderHeight * 0.50f;

		const CoordDouble2 physicsCoord = VoxelUtils::worldPointToCoord(WorldDouble2(physicsPosition.GetX(), physicsPosition.GetZ()));
		const VoxelChunk *physicsVoxelChunk = voxelChunkManager.findChunkAtPosition(physicsCoord.chunk);

		bool isPhysicsPositionOverChasm = false;
		if (physicsVoxelChunk != nullptr)
		{
			const VoxelInt2 physicsVoxelXZ = VoxelUtils::pointToVoxel(physicsCoord.point);
			const VoxelInt3 physicsFloorVoxel(physicsVoxelXZ.x, 0, physicsVoxelXZ.y);

			const VoxelTraitsDefID physicsFloorVoxelTraitsDefID = physicsVoxelChunk->traitsDefIDs.get(physicsFloorVoxel.x, physicsFloorVoxel.y, physicsFloorVoxel.z);
			DebugAssertIndex(physicsVoxelChunk->traitsDefs, physicsFloorVoxelTraitsDefID);
			const VoxelTraitsDefinition &attemptedNextFloorVoxelTraitsDef = physicsVoxelChunk->traitsDefs[physicsFloorVoxelTraitsDefID];
			isPhysicsPositionOverChasm = attemptedNextFloorVoxelTraitsDef.type == ArenaVoxelType::Chasm;
		}

		WorldDouble3 &entityPosition = this->positions.get(entityInst.positionID);
		if (isPhysicsPositionOverChasm)
		{
			const JPH::RVec3 rewindedPhysicsPosition(entityPosition.x, physicsPosition.GetY(), entityPosition.z);
			bodyInterface.SetPosition(physicsBodyID, rewindedPhysicsPosition, JPH::EActivation::Activate);
		}
		else
		{
			const WorldDouble3 oldPosition = entityPosition;
			const WorldDouble3 newPosition(
				static_cast<SNDouble>(physicsPosition.GetX()),
				static_cast<double>(physicsPosition.GetY() - physicsColliderCenterToFeetDistance),
				static_cast<WEDouble>(physicsPosition.GetZ()));
			entityPosition = newPosition;
		}
	}

	auto updateEntityPositionToPhysicsPosition = [this, &bodyInterface](EntityInstanceID entityInstID)
	{
		const EntityInstance &entityInst = this->entities.get(entityInstID);
		const JPH::BodyID &physicsBodyID = entityInst.physicsBodyID;
		const JPH::RVec3 physicsPosition = bodyInterface.GetPosition(physicsBodyID);
		const JPH::ShapeRefC physicsShape = bodyInterface.GetShape(physicsBodyID);
		const JPH::AABox physicsColliderBBox = physicsShape->GetLocalBounds();
		const float physicsColliderHeight = physicsColliderBBox.GetSize().GetY();
		const float physicsColliderCenterToFeetDistance = physicsColliderHeight * 0.50f;

		WorldDouble3 &entityPosition = this->positions.get(entityInst.positionID);
		const WorldDouble3 oldPosition = entityPosition;
		const WorldDouble3 newPosition(
			static_cast<SNDouble>(physicsPosition.GetX()),
			static_cast<double>(physicsPosition.GetY() - physicsColliderCenterToFeetDistance),
			static_cast<WEDouble>(physicsPosition.GetZ()));
		entityPosition = newPosition;
	};

	for (const EntityInstanceID entityInstID : this->citizenEntityInstIDs)
	{
		updateEntityPositionToPhysicsPosition(entityInstID);
	}

	for (const EntityInstanceID entityInstID : this->vfxEntityInstIDs)
	{
		updateEntityPositionToPhysicsPosition(entityInstID);
	}

	// Refresh entity chunk caches. Doing it this way because managing transfer results was annoying.
	for (ChunkPtr &chunkPtr : this->activeChunks)
	{
		chunkPtr->entityIDs.clear();
	}

	EntityChunk *currentEntityChunk = nullptr;
	for (const EntityInstance &entityInst : this->entities.values)
	{
		if (entityInst.isQueuedForDestroy)
		{
			continue;
		}

		const EntityInstanceID entityInstID = entityInst.instanceID;
		const WorldDouble3 &entityPosition = this->positions.get(entityInst.positionID);
		const ChunkInt2 entityChunkPos = VoxelUtils::worldPointToChunk(entityPosition);
		if ((currentEntityChunk == nullptr) || (currentEntityChunk->position != entityChunkPos))
		{
			currentEntityChunk = this->findChunkAtPosition(entityChunkPos);
			if (currentEntityChunk == nullptr)
			{
				continue;
			}
		}

		currentEntityChunk->entityIDs.emplace_back(entityInstID);
	}
}

void EntityChunkManager::queueEntityDestroy(EntityInstanceID entityInstID, const ChunkInt2 *chunkToNotify)
{
	EntityInstance &entityInst = this->entities.get(entityInstID);
	if (entityInst.isQueuedForDestroy)
	{
		return;
	}

	entityInst.isQueuedForDestroy = true;
	this->destroyedEntityIDs.emplace_back(entityInstID);

	if (chunkToNotify != nullptr)
	{
		EntityChunk *entityChunk = this->findChunkAtPosition(*chunkToNotify);
		if (entityChunk != nullptr)
		{
			const auto cacheIter = std::find(entityChunk->entityIDs.begin(), entityChunk->entityIDs.end(), entityInstID);
			if (cacheIter != entityChunk->entityIDs.end())
			{
				entityChunk->entityIDs.erase(cacheIter);
			}
		}
	}

	const EntityDefinition &entityDef = this->getEntityDef(entityInst.defID);
	const EntityDefinitionType entityDefType = entityDef.type;

	std::vector<EntityInstanceID> *entityInstIDsToUpdate = nullptr;
	if (entityDefType == EntityDefinitionType::Enemy)
	{
		entityInstIDsToUpdate = &this->enemyEntityInstIDs;
	}
	else if (entityDefType == EntityDefinitionType::Citizen)
	{
		entityInstIDsToUpdate = &this->citizenEntityInstIDs;
	}
	else if (entityDefType == EntityDefinitionType::Vfx)
	{
		entityInstIDsToUpdate = &this->vfxEntityInstIDs;
	}

	if (entityInstIDsToUpdate != nullptr)
	{
		const auto idIter = std::find(entityInstIDsToUpdate->begin(), entityInstIDsToUpdate->end(), entityInstID);
		DebugAssert(idIter != entityInstIDsToUpdate->end());
		entityInstIDsToUpdate->erase(idIter);
	}
}

void EntityChunkManager::queueEntityDestroy(EntityInstanceID entityInstID, bool notifyChunk)
{
	const ChunkInt2 *chunkToNotify = nullptr;

	ChunkInt2 chunkPos;
	if (notifyChunk)
	{
		const EntityInstance &entityInst = this->entities.get(entityInstID);
		const WorldDouble3 entityPosition = this->positions.get(entityInst.positionID);
		chunkPos = VoxelUtils::worldPointToChunk(entityPosition);
		chunkToNotify = &chunkPos;
	}

	this->queueEntityDestroy(entityInstID, chunkToNotify);
}

void EntityChunkManager::queueEntitiesDestroyIf(const EntityInstancePredicate &predicate)
{
	for (const EntityInstance &entityInst : this->entities.values)
	{
		if (predicate(entityInst))
		{
			this->queueEntityDestroy(entityInst.instanceID, true);
		}
	}
}

void EntityChunkManager::endFrame(JPH::PhysicsSystem &physicsSystem, Renderer &renderer)
{
	JPH::BodyInterface &bodyInterface = physicsSystem.GetBodyInterface();

	for (const EntityInstanceID entityInstID : this->destroyedEntityIDs)
	{
		const EntityInstance &entityInst = this->entities.get(entityInstID);

		if (entityInst.positionID >= 0)
		{
			this->positions.free(entityInst.positionID);
		}

		if (entityInst.bboxID >= 0)
		{
			this->boundingBoxes.free(entityInst.bboxID);
		}

		if (entityInst.directionID >= 0)
		{
			this->directions.free(entityInst.directionID);
		}

		if (entityInst.animInstID >= 0)
		{
			this->animInsts.free(entityInst.animInstID);
		}

		if (entityInst.behaviorStateID >= 0)
		{
			this->behaviorStates.free(entityInst.behaviorStateID);
		}

		if (entityInst.combatStateID >= 0)
		{
			this->combatStates.free(entityInst.combatStateID);
		}

		if (entityInst.spellStateID >= 0)
		{
			this->spellStates.free(entityInst.spellStateID);
		}

		if (entityInst.npcNameID >= 0)
		{
			this->npcNames.free(entityInst.npcNameID);
		}

		if (entityInst.dialogueStateID >= 0)
		{
			this->dialogueStates.free(entityInst.dialogueStateID);
		}

		if (entityInst.paletteIndicesInstID >= 0)
		{
			this->paletteIndices.free(entityInst.paletteIndicesInstID);
		}

		if (entityInst.itemInventoryInstID >= 0)
		{
			this->itemInventories.free(entityInst.itemInventoryInstID);
		}

		if (entityInst.lockStateID >= 0)
		{
			this->lockStates.free(entityInst.lockStateID);
		}

		if (entityInst.vehicleStateID >= 0)
		{
			this->vehicleStates.free(entityInst.vehicleStateID);
		}

		const JPH::BodyID physicsBodyID = entityInst.physicsBodyID;
		if (!physicsBodyID.IsInvalid())
		{
			bodyInterface.RemoveBody(physicsBodyID);
			bodyInterface.DestroyBody(physicsBodyID);
		}

		if (entityInst.transformIndex >= 0)
		{
			RenderTransformHeap &transformHeap = this->transformHeaps[entityInst.transformHeapIndex];
			transformHeap.free(entityInst.transformIndex);
		}

		this->entities.free(entityInstID);
	}

	this->destroyedEntityIDs.clear();
}

void EntityChunkManager::clear(JPH::PhysicsSystem &physicsSystem, Renderer &renderer)
{
	for (const EntityInstanceID entityInstID : this->entities.keys)
	{
		this->queueEntityDestroy(entityInstID, false);
	}

	this->endFrame(physicsSystem, renderer);

	for (RenderTransformHeap &transformHeap : this->transformHeaps)
	{
		renderer.freeUniformBuffer(transformHeap.uniformBufferID);
	}

	this->transformHeaps.clear();
	this->entityDefs.clear();

	this->recycleAllChunks();
}
