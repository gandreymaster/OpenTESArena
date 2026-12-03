#pragma once

#include <functional>

#include "Jolt/Jolt.h"
#include "Jolt/Physics/PhysicsSystem.h"

#include "CitizenUtils.h"
#include "EntityAnimationDefinition.h"
#include "EntityAnimationInstance.h"
#include "EntityChunk.h"
#include "EntityDefinitionLibrary.h"
#include "EntityGeneration.h"
#include "EntityInstance.h"
#include "EntityUtils.h"
#include "../Items/ItemInventory.h"
#include "../Math/BoundingBox.h"
#include "../Rendering/RenderMeshUtils.h"
#include "../Utilities/Palette.h"
#include "../World/SpecializedChunkManager.h"

#include "components/utilities/Buffer.h"
#include "components/utilities/KeyValuePool.h"
#include "components/utilities/Span.h"

class AudioManager;
class BinaryAssetLibrary;
class Game;
class LevelDefinition;
class LevelInfoDefinition;
class Renderer;
class TextureManager;
class VoxelChunkManager;

struct EntityObservedResult;
struct MapSubDefinition;
struct Player;
struct VoxelChunk;

struct EntityNpcName
{
	char name[64];

	EntityNpcName(const char *name);
	EntityNpcName();
};

struct EntityInitInfo
{
	EntityDefID defID;
	WorldDouble3 feetPosition;
	char initialAnimStateIndex;
	bool isSensorCollider;
	bool canBeKilled;
	std::optional<Double3> direction;
	std::optional<int8_t> citizenDirectionIndex;
	std::optional<EntityNpcName> npcName;
	std::optional<uint16_t> citizenColorSeed;
	std::optional<ProvinceDefinitionID> citizenProvinceDefID;
	std::optional<bool> dialogueGenderIsMale;
	int humanEnemyLevel;
	bool hasInventory;
	bool hasCreatureSound;
	std::optional<bool> isLocked;
	ArenaCityType cityType;
	ArenaInteriorType interiorType;
	int interiorLevelIndex;
	int guardType;
	std::optional<int> spellIndex;
	int spellVisualIndex; // fx_*.cfa / exp_*.cfa slot chosen for this spell. -1 if none.
	bool isEnemySpell;
	EntityInstanceID casterEntityInstID;
	int casterLevel;
	int bowDamage;
	int bowMaterialIndex;
	bool bowIsMagic;
	bool bowIsArtifact;
	// Wanderlight (29CF:0270). Radius in voxels, 0 uses the projectile's usual light.
	// secondsRemaining >= 0 marks a light ball: it does not strike or explode.
	double lightBallRadius;
	double lightBallSeconds;
	std::string spawnSfxName;
	bool hasLevelPlacementVoxel;
	WorldInt2 levelPlacementVoxelXZ;

	EntityInitInfo();
};

enum class EntityBehaviorStateType
{
	Enemy,
	Citizen
};

enum class EntityEnemyBehaviorStateType
{
	Idle,
	MovingToPlayer,
	AttackPlayer
};

struct EntityEnemyBehaviorState
{
	EntityEnemyBehaviorStateType type;
	double secondsTillNextCreatureSound;
	double secondsTillNextAttack;
	double secondsTillNextSpell;
	double wanderTurnSeconds;
	bool hasAttemptedHit;
	bool peaceful; // 2AA1:07A4. Actor flag 4000h: a quest target that gave up no longer fights.
	bool dormantFlat; // 25CA:0271. Quest flat standing still until the player comes within 320h.
	int carriedKeyID; // 25CA:0233. Key from a '+' trigger on the flat's square, dropped on corpse loot.
	bool hasCarriedKeyVoxel;
	WorldInt3 carriedKeyVoxel;

	EntityEnemyBehaviorState();
};

enum class EntityCitizenBehaviorStateType
{
	Idle,
	Moving,
	TalkingToPlayer
};

struct EntityCitizenBehaviorState
{
	EntityCitizenBehaviorStateType type;
	int8_t directionIndex; // Cardinal direction, must be remembered when talking to player so they can continue afterwards.

	EntityCitizenBehaviorState();
};

struct EntityBehaviorState
{
	EntityBehaviorStateType type;

	union
	{
		EntityEnemyBehaviorState enemy;
		EntityCitizenBehaviorState citizen;
	};

	EntityBehaviorState();

	void initEnemy();
	void initCitizen();

	bool isCreature() const;
	bool isHumanEnemy() const;
	bool isCitizen() const;
};

struct EntityCombatState
{
	int level;
	bool isDying; // Begins their death animation (if any) and removal from play.
	bool isDead;
	bool hasBeenLootedBefore; // For awarding gold from creature corpse.

	double health;
	int maxHealth; // Rolled hit points. Creature experience uses this, not the table maximum.
	int currentSpellPoints; // 0000:1FA2: human enemy spellcaster SP pool.
	double regenTickSeconds; // 1194:8EA9: Troll / Lich / Vampire HP regeneration accumulator.
	int burnDamagePerSecond;
	double burnSecondsRemaining;
	double burnTickSeconds;
	double silenceSecondsRemaining;
	double paralysisSecondsRemaining;
	int strengthDrainAmount;
	double strengthDrainSecondsRemaining;

	EntityCombatState();

	bool isInDeathState() const;
};

struct EntitySpellState
{
	int spellIndex;
	int visualIndex;
	bool isEnemySpell;
	EntityInstanceID casterEntityInstID;
	int casterLevel;
	int bowDamage;
	int bowMaterialIndex;
	bool bowIsMagic;
	bool bowIsArtifact;
	double lightRadius;
	double secondsRemaining; // >= 0: a Wanderlight ball counting down. -1 otherwise.

	EntitySpellState();

	bool isLightBall() const;
};

struct EntityDialogueState
{
	bool isMale;
	bool hasBeenIntroduced;
	// 0000:2054: bit 8 of the person's record. General rumors need it set.
	bool knowsGeneralRumors;

	EntityDialogueState();
};

struct EntityLockState
{
	bool isLocked;

	EntityLockState();
};

struct EntityVehicleState
{
	bool isOccupied; // Whether this vehicle is attached to player.

	EntityVehicleState();
};

using EntityInstancePredicate = std::function<bool(const EntityInstance&)>;

class EntityChunkManager final : public SpecializedChunkManager<EntityChunk>
{
public:
	using EntityPool = KeyValuePool<EntityInstanceID, EntityInstance>;
	using EntityPositionPool = KeyValuePool<EntityPositionID, WorldDouble3>;
	using EntityBoundingBoxPool = KeyValuePool<EntityBoundingBoxID, BoundingBox3D>;
	using EntityDirectionPool = KeyValuePool<EntityDirectionID, Double3>;
	using EntityAnimationInstancePool = KeyValuePool<EntityAnimationInstanceID, EntityAnimationInstance>;
	using EntityBehaviorStatePool = KeyValuePool<EntityBehaviorStateID, EntityBehaviorState>;
	using EntityCombatStatePool = KeyValuePool<EntityCombatStateID, EntityCombatState>;
	using EntitySpellStatePool = KeyValuePool<EntitySpellStateID, EntitySpellState>;
	using EntityNpcNamePool = KeyValuePool<EntityNpcNameID, EntityNpcName>;
	using EntityDialogueStatePool = KeyValuePool<EntityDialogueStateID, EntityDialogueState>;
	using EntityPaletteIndicesInstancePool = KeyValuePool<EntityPaletteIndicesInstanceID, PaletteIndices>;
	using EntityItemInventoryInstancePool = KeyValuePool<EntityItemInventoryInstanceID, ItemInventory>;
	using EntityLockStatePool = KeyValuePool<EntityLockStateID, EntityLockState>;
	using EntityVehicleStatePool = KeyValuePool<EntityVehicleStateID, EntityVehicleState>;

	// Containers for all currently-allocated entity data in the scene. Do not manually allocate/free these.
	EntityPool entities;
	EntityPositionPool positions;
	EntityBoundingBoxPool boundingBoxes;
	EntityDirectionPool directions;
	EntityAnimationInstancePool animInsts;
	EntityBehaviorStatePool behaviorStates;
	EntityCombatStatePool combatStates;
	EntitySpellStatePool spellStates;
	EntityNpcNamePool npcNames;
	EntityDialogueStatePool dialogueStates;
	EntityPaletteIndicesInstancePool paletteIndices;
	EntityItemInventoryInstancePool itemInventories;
	EntityLockStatePool lockStates;
	EntityVehicleStatePool vehicleStates;

	// Weak references to certain entity types for ease of iterating. Does not contain destroyed entities.
	// These containers are modified upon queuing an entity for destruction.
	std::vector<EntityInstanceID> enemyEntityInstIDs;
	std::vector<EntityInstanceID> citizenEntityInstIDs;
	std::vector<EntityInstanceID> vfxEntityInstIDs;

	// One uniform buffer of model matrices per heap. Each entity tracks which heap its transform belongs to.
	std::vector<RenderTransformHeap> transformHeaps;

	// Entities scheduled for destruction from memory this frame. These should not be simulated or rendered.
	std::vector<EntityInstanceID> destroyedEntityIDs;

	// Voxels treated as solid for pathfinding due to the presence of an entity.
	std::unordered_map<WorldInt2, EntityInstanceID> occupiedVoxels;
private:
	// Entity definitions for this currently-active level. Their definition IDs CANNOT be assumed
	// to be zero-based because these are in addition to ones in the entity definition library.
	// @todo: separate EntityAnimationDefinition from EntityDefinition?
	std::unordered_map<EntityDefID, EntityDefinition> entityDefs;
	double creatureSoundGlobalCooldown = 0.0;

	EntityDefID addEntityDef(EntityDefinition &&def, const EntityDefinitionLibrary &defLibrary);
	EntityDefID getOrAddEntityDefID(const EntityDefinition &def, const EntityDefinitionLibrary &defLibrary);

	int findAvailableTransformHeapIndex() const;

	void initializeEntity(EntityInstance &entityInst, EntityInstanceID instID, const EntityDefinition &entityDef,
		const EntityAnimationDefinition &animDef, const EntityInitInfo &initInfo, Random &random, JPH::PhysicsSystem &physicsSystem,
		Renderer &renderer);

	void populateChunkEntities(EntityChunk &entityChunk, const VoxelChunk &chunk, const LevelDefinition &levelDefinition,
		const LevelInfoDefinition &levelInfoDefinition, const WorldInt2 &levelOffset, const EntityGenInfo &entityGenInfo,
		const std::optional<CitizenGenInfo> &citizenGenInfo, Random &random, const EntityDefinitionLibrary &entityDefLibrary,
		JPH::PhysicsSystem &physicsSystem, TextureManager &textureManager, Renderer &renderer);
	void populateChunk(EntityChunk &entityChunk, const VoxelChunk &voxelChunk, const LevelDefinition &levelDef,
		const LevelInfoDefinition &levelInfoDef, const MapSubDefinition &mapSubDef, const EntityGenInfo &entityGenInfo,
		const std::optional<CitizenGenInfo> &citizenGenInfo, double ceilingScale, Random &random,
		JPH::PhysicsSystem &physicsSystem, TextureManager &textureManager, Renderer &renderer);

	void updateCitizenBehaviors(double dt, const WorldDouble2 &playerPositionXZ, bool isPlayerMoving, bool isPlayerWeaponSheathed,
		Random &random, JPH::PhysicsSystem &physicsSystem, const VoxelChunkManager &voxelChunkManager);

	void updateEnemyBehaviors(double dt, const WorldDouble3 &playerPosition, Player &player, Game &game);

	std::string getCreatureSoundFilename(const EntityDefID defID) const;
	void updateCreatureSounds(double dt, const WorldDouble3 &playerPosition, Random &random, AudioManager &audioManager);
	void updateFadedElevatedPlatforms(EntityChunk &entityChunk, const VoxelChunk &voxelChunk, double ceilingScale, JPH::PhysicsSystem &physicsSystem);
	void updateDeathStates(JPH::PhysicsSystem &physicsSystem, AudioManager &audioManager, Game &game);

	void updateVfx(double dt, WorldDouble3 playerPosition, double ceilingScale, const VoxelChunkManager &voxelChunkManager);
public:
	Span<const EntityInstanceID> getPendingDestroyEntityIDs() const;
	bool isEntityInDeathState(EntityInstanceID entityInstID) const;
	WorldInt3 getEntityRemovalVoxel(const EntityInstance &entityInst, double ceilingScale) const;

	const EntityDefinition &getEntityDef(EntityDefID defID) const;
	// Copies a level-info definition into this scene so another instance can be spawned.
	EntityDefID adoptEntityDef(const EntityDefinition &def);
	EntityDefID findEntityDefIdIf(const EntityDefinitionPredicate &predicate) const;
	EntityInstanceID getEntityFromPhysicsBodyID(JPH::BodyID bodyID) const;

	// Gets the entity visibility state necessary for rendering and ray cast selection.
	void getEntityObservedResult(EntityInstanceID id, const WorldDouble3 &eyePosition, EntityObservedResult &result) const;

	// Creates a fully-initialized entity in the scene that is immediately ready to simulate.
	EntityInstanceID createEntity(const EntityInitInfo &initInfo, Random &random, JPH::PhysicsSystem &physicsSystem, Renderer &renderer);

	void setEnemyBehaviorState(EntityInstanceID id, EntityEnemyBehaviorStateType stateType);
	void setCitizenBehaviorState(EntityInstanceID id, EntityCitizenBehaviorStateType stateType);

	bool anyCitizensNearby(WorldDouble3 position) const;
	bool anyEnemiesNearby(WorldDouble3 position) const;

	void setVehicleOccupied(EntityInstanceID id, bool isOccupied);
	void setVehicleSideViewEnabled(bool enabled); // @todo new chunks don't apply this if player is already swimming

	void updatePrePhysicsStep(double dt, Span<const ChunkInt2> activeChunkPositions,
		Span<const ChunkInt2> newChunkPositions, Span<const ChunkInt2> freedChunkPositions,
		Player &player, const LevelDefinition *activeLevelDef, const LevelInfoDefinition *activeLevelInfoDef,
		const MapSubDefinition &mapSubDef, Span<const LevelDefinition> levelDefs,
		Span<const int> levelInfoDefIndices, Span<const LevelInfoDefinition> levelInfoDefs,
		const EntityGenInfo &entityGenInfo, const std::optional<CitizenGenInfo> &citizenGenInfo,
		double ceilingScale, Game &game);

	void updatePostPhysicsStep(const VoxelChunkManager &voxelChunkManager, JPH::PhysicsSystem &physicsSystem);

	// Prepares an entity for destruction later this frame, optionally notifying its chunk to remove its reference.
	// Don't need to notify the chunk if the chunk is being freed this frame.
	void queueEntityDestroy(EntityInstanceID entityInstID, const ChunkInt2 *chunkToNotify);
	void queueEntityDestroy(EntityInstanceID entityInstID, bool notifyChunk);

	void queueEntitiesDestroyIf(const EntityInstancePredicate &predicate);

	void endFrame(JPH::PhysicsSystem &physicsSystem, Renderer &renderer);
	void clear(JPH::PhysicsSystem &physicsSystem, Renderer &renderer);
};
