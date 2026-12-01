#pragma once

#include "Jolt/Jolt.h"
#include "Jolt/Physics/PhysicsSystem.h"

#include "../Entities/EntityInstance.h"
#include "../World/Coord.h"

#include "components/utilities/Span.h"

class AudioManager;
class EntityChunkManager;
class Game;
class Random;
class Renderer;
class VoxelChunkManager;

enum class CombatResultSourceType;

struct EntityInitInfo;

// Stores voxels and entities that can be considered for attack calculation.
struct CombatHitSearchResult
{
	static constexpr int MAX_HIT_COUNT = 16;

	WorldInt3 voxels[MAX_HIT_COUNT]; // For breaking doors.
	int voxelCount;

	EntityInstanceID entities[MAX_HIT_COUNT]; // For enemy NPCs.
	int entityCount;

	CombatHitSearchResult();

	Span<const WorldInt3> getVoxels() const;
	Span<const EntityInstanceID> getEntities() const;
};

namespace CombatLogic
{
	bool canSourceTypeDamageDoor(CombatResultSourceType sourceType);

	void getHitSearchResult(const WorldDouble3 &searchPoint, double searchRadius, double ceilingScale,
		const VoxelChunkManager &voxelChunkManager, const EntityChunkManager &entityChunkManager, CombatHitSearchResult *outHitSearchResult);

	static constexpr int SPELL_PROJECTILE_TYPE_COUNT = 12; // For animation lookups
	
	EntityDefID getVfxEntityDefID(VfxEntityAnimationType vfxType, int index);

	EntityInitInfo getBowProjectileEntityInitInfo(WorldDouble3 position, Double3 direction, int bowDamage = 0, int bowMaterialIndex = -1, bool bowIsMagic = false, bool bowIsArtifact = false);
	EntityInitInfo getPhysicalHitVfxEntityInitInfo(const EntityDefinition &hitEntityDef, WorldDouble3 position);
	// spellIndex is the SPELLSG entry stored on the projectile. visualIndex selects one of SPELL_PROJECTILE_TYPE_COUNT animations.
	EntityInitInfo getSpellProjectileEntityInitInfo(int spellIndex, int visualIndex, WorldDouble3 position, Double3 direction);
	EntityInitInfo getSpellExplosionEntityInitInfo(int visualIndex, WorldDouble3 position);

	void onVoxelHitByPlayer(WorldInt3 hitWorldVoxel, CombatResultSourceType sourceType, Game &game);
	// damageOverride >= 0 replaces the computed damage. spellIndexOverride >= 0 is the SPELLSG entry when the hit has no projectile.
	void onEntityHitByPlayer(EntityInstanceID hitEntityInstID, CombatResultSourceType sourceType, EntityInstanceID sourceEntityInstID, Game &game, int damageOverride = -1, int spellIndexOverride = -1);
	void onEntityKilled(Game &game, EntityInstanceID entityInstID);
	void onPlayerHitByEntity(EntityInstanceID sourceEntityInstID, Game &game);
	void onPlayerHitBySpellProjectile(EntityInstanceID casterEntityInstID, EntityInstanceID projectileEntityInstID, Game &game);
}
