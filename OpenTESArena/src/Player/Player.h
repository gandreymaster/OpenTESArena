#pragma once

#include "Jolt/Jolt.h"
#include "Jolt/Physics/Character/Character.h"
#include "Jolt/Physics/Character/CharacterVirtual.h"
#include "Jolt/Physics/PhysicsSystem.h"

#include "ArenaPlayerUtils.h"
#include "WeaponAnimation.h"
#include "../Assets/ArenaTypes.h"
#include "../Assets/MIFUtils.h"
#include "../Entities/EntityInstance.h"
#include "../Items/ArenaItemUtils.h"
#include "../Items/ItemInventory.h"
#include "../Math/MathUtils.h"
#include "../Stats/PrimaryAttribute.h"
#include "../World/Coord.h"

#include <string>
#include <vector>

class CharacterClassLibrary;
class CollisionChunkManager;
class Game;
class LevelDefinition;
class LevelInfoDefinition;
class Random;
class VoxelChunkManager;

struct ExeData;

namespace PlayerConstants
{
	constexpr double EYE_HEIGHT = static_cast<double>(ArenaPlayerUtils::EyeHeight) / MIFUtils::ARENA_UNITS;
	constexpr double TOP_OF_HEAD_HEIGHT = static_cast<double>(ArenaPlayerUtils::TopOfHeadHeight) / MIFUtils::ARENA_UNITS;
	constexpr double EYE_TO_TOP_OF_HEAD_DISTANCE = TOP_OF_HEAD_HEIGHT - EYE_HEIGHT;
	constexpr double STEPPING_HEIGHT = 0.25; // Stairsteps delta (used by Jolt CharacterVirtual::ExtendedUpdate()).
	constexpr double COLLIDER_RADIUS = 0.20; // Radius around the player they will collide at.
	constexpr double COLLIDER_CYLINDER_HALF_HEIGHT = (TOP_OF_HEAD_HEIGHT / 2.0) - COLLIDER_RADIUS;

	constexpr double MOVE_SPEED = 12.0;
	constexpr double SWIMMING_MOVE_SPEED = MOVE_SPEED * 0.5;
	constexpr double SWIMMING_VEHICLE_MOVE_SPEED = MOVE_SPEED * (4.0 / 3.0);
	constexpr double SWIMMING_STAMINA_LOSS_MULTIPLIER = 30.0;
	constexpr double CLAMPED_MOVE_SPEED_PERCENT = 0.3; // Hack, this is less than max speed to retain snappiness of acceleration at 0 velocity
	constexpr double CLIMBING_SPEED = 100.0 / MIFUtils::ARENA_UNITS;
	constexpr double CLIMBING_FINAL_PUSH_SPEED = 2.0;
	constexpr double CLIMBING_RAISED_PLATFORM_GATHER_DISTANCE = COLLIDER_RADIUS * 1.15; // Raised platforms affect final climbing height.
	constexpr double GHOST_MODE_SPEED = 15.0; // When ghost mode option is enabled.
	constexpr double JUMP_SPEED = 3.0; // Instantaneous change in Y velocity when jumping.
	constexpr double MAX_SECONDS_SINCE_ON_GROUND = 0.1; // Insulates move sound accumulation from ghost collisions.

	constexpr double FRICTION = 0.30; // Slows down when on ground.

	constexpr double MELEE_HIT_RANGE = 0.50;
	constexpr double MELEE_HIT_SEARCH_RADIUS = 0.40;

	constexpr double CREATURE_SOUND_MAX_DISTANCE = 6.0;

	constexpr double SAFE_SLEEP_DISTANCE = 8.0;
	
	constexpr double SECONDS_PER_RECOVERY_TICK = 1.0 / 6.0;
}

enum class PlayerMovementType
{
	Default,
	Climbing
};

struct PlayerGroundState
{
	bool onGround;
	double secondsSinceOnGround;
	bool recentlyOnGround;
	bool onRaisedPlatform; // For avoiding enemy encounters
	bool isSwimming; // For swimming and splash SFXs
	bool hasSplashedInChasm;
	bool canJump;
	bool isFeetInsideChasm; // For restoring music

	PlayerGroundState();
};

struct PlayerClimbingState
{
	bool isAccelerationValidForClimbing; // Is force being applied in a direction that could start climbing?
	double shouldStartPercent; // Accumulate while pushing into wall, start climbing at 100%.

	PlayerClimbingState();
};

struct PlayerVehicleState
{
	EntityInstanceID occupiedEntityInstID; // Entity the player is pulling around.

	PlayerVehicleState();

	bool isInVehicle() const;

	void clear();
};

struct PlayerEffectsState
{
	int diseaseID;
	double diseaseSecondsRemaining;
	double diseaseTickSeconds;
	int diseaseAttributePenalty[PrimaryAttributes::COUNT];
	double paralysisSecondsRemaining;
	double drunkPercent;
	int drinksConsumed;
	double poisonSecondsRemaining;
	double poisonTickSeconds;
	int poisonDamagePerSecond;
	// 2CDD:010C / +40Dh bit 4: curse lowers INT, WIL, PER, LUK and is curable at temples.
	double curseSecondsRemaining;
	int cursePenalty;
	int spellAbsorb;
	int resistPercent[5];
	double resistSeconds[5];
	// Timed spell flags from the character record (+41A).
	double invisibleSeconds;
	// 2AA1 sets 653E to 0x14 frames after the player lands a blow. Invisibility does not pacify during it.
	double invisibilityBreakSeconds;
	double sanctuarySeconds;
	double silenceSeconds;
	double levitateSeconds;
	double lightSeconds;
	int lightStrength;
	double spellAbsorbSeconds;
	int spellAbsorbPercent;
	double reflectSeconds;
	int reflectPercent;
	double resistSpellSeconds;
	int resistSpellPercent;
	int attributeBonus[PrimaryAttributes::COUNT];
	double attributeSeconds[PrimaryAttributes::COUNT];
	int gearAttributeBonus[PrimaryAttributes::COUNT];
	int openSpellPower;
	int openSpellLevel;
	int lockSpellLevel;
	// 0DC0 / 0DC2. Positive wall charges raise a wall per click, negative remove one.
	// Positive floor charges fill a pit, negative dig one.
	int wallSpellCharges;
	int floorSpellCharges;
	int regenAmount;
	double regenPeriodSeconds;
	double regenSecondsRemaining;
	double regenTickSeconds;

	PlayerEffectsState();

	bool isDiseased() const;
	bool isParalyzed() const;
	bool isDrunk() const;
	bool isDrunkToDeath() const;
	bool isInvisible() const;
	bool hasSanctuary() const;
	bool isSilenced() const;
	bool isLevitating() const;
	bool hasLightSpell() const;

	// Player torch radius multiplier while a light spell is up. 1 when it is not.
	double getLightRadiusScale() const;

	void update(double dt);

	void applyDisease(int diseaseID, double seconds);
	void applyParalysis(double seconds);
	void applyPoison(int damagePerSecond, double seconds);
	void applyCurse(int penalty, double seconds);
	void applyResistance(int element, int percent, double seconds);
	void addSpellAbsorb(int points);
	void applyTimedFlag(double *seconds, double duration);
	void applyLight(int strength, double seconds);
	void applySpellChance(double *seconds, int *percent, int chance, double duration);
	void applyAttributeBonus(int attributeIndex, int points, double seconds);
	void restoreAttribute(int attributeIndex, int points);
	void armOpenSpell(int power, int casterLevel);
	void armLockSpell(int casterLevel);
	void clearArmedDoorSpells();
	void applyRegen(int amountPerPulse, double periodSeconds, double seconds);
	void applyDrink(int drinkPrice = 5, int endurance = 50, bool isBreton = false);
	void cureDisease();
	void cureParalysis();
	void curePoison();
	void cureCurse();
	void cureDrunk();

	bool isPoisoned() const;
	bool isCursed() const;

	// Damage this frame from poison. 0 when none is due.
	int consumePoisonDamage(double dt);

	// Periodic disease drain (2EBD:0268): lowers attributes by disease kind and optionally drains HP/stamina.
	bool consumeDiseaseTick(double dt, int *outHpLoss, int *outStaminaLoss);

	// Health change this frame from a regeneration spell. 0 when none is due.
	int consumeRegen(double dt);

	// Negative spell damage after a resistance roll and the shield pool.
	int mitigateSpellDamage(int healthDelta, int element, class ArenaRandom &random);

	// Incoming harmful spell: resist, then absorb, then reflect. None lets it land.
	enum class IncomingSpellDefense
	{
		None,
		Resisted,
		Absorbed,
		Reflected
	};

	IncomingSpellDefense rollIncomingSpellDefense(class ArenaRandom &random);

	void clear();
};

// One smith job: the item leaves the inventory until the ready minute.
struct RepairJob
{
	bool taken;
	uint32_t readyAtMinute;
	ItemInstance item;

	RepairJob();
};

// 1194:9358. Four town errands (0DCA) and four province quests (0E6E).
// Kind: 0 free, 1 under way, 2 offered, 3 failed.
struct QuestRecord
{
	static constexpr int KindFree = 0;
	static constexpr int KindUnderway = 1;
	static constexpr int KindOffered = 2;
	static constexpr int KindFailed = 3;

	int kind;
	int stage;
	bool errand;
	int goalKind;
	uint32_t madeSeed;
	int amount;
	int detail;
	uint32_t startedAtMinute;
	uint32_t deadlineMinute;
	int giverX;
	int giverZ;
	int goalX;
	int goalZ;
	int giverDoor;
	int goalDoor;
	bool goalReached;
	bool warned;
	int originProvinceDefID;
	int originLocationIndex;
	int targetProvinceDefID;
	int targetLocationIndex;
	uint32_t rewardGold;
	uint32_t nameSeed;
	int creature; // +30h of sorts 4, 5 and 6: the creature on the dungeon's last level. -1 otherwise.
	int placeType; // +31h, %at of the dungeon's name (1194:97C0).
	int dungeonNameIndex; // +32h, which of the names at 6D27 the dungeon gets.
	int ambushRow; // +22h, row in DATA:4C65 ambush table (0..7) and %o faction/rival index.
	std::string goalName; // Building display name for %tl when talking inside an interior or another city.

	QuestRecord();

	void clear();
};

struct QuestFailure
{
	int stage;
	int locationIndex;
	uint32_t forgetAt;

	QuestFailure();
};

struct QuestBoard
{
	static constexpr int SlotCount = 4;
	static constexpr int FailureCount = 8;

	QuestRecord errands[SlotCount];
	QuestRecord provinceQuests[SlotCount];
	QuestFailure failures[FailureCount];
	std::vector<std::string> logLines;
	int seenProvinceDefID;
	int seenLocationIndex;
	int ambushCountdown; // 1194:86F2 (DGROUP 1404), minutes until next ambush roll.

	QuestBoard();

	void clearInactive();
};

struct Player
{
	// Physics state.
	JPH::Character *physicsCharacter;
	JPH::CharacterVirtual *physicsCharacterVirtual;
	JPH::CharacterVsCharacterCollisionSimple physicsCharVsCharCollision;

	// Camera direction
	Double3 forward;
	Double3 right;
	Double3 up;
	Degrees angleX; // Horizontal angle (0-360)
	Degrees angleY; // Vertical angle (-90 to 90)

	PlayerMovementType movementType;
	PlayerGroundState groundState, prevGroundState;
	PlayerClimbingState climbingState;
	PlayerVehicleState vehicleState;
	double movementSoundProgress;

	std::string displayName;
	std::string firstName;
	bool male;
	CharacterRaceDefinitionID raceDefID;
	CharacterClassDefinitionID charClassDefID;
	int portraitID;

	double maxHealth;
	double currentHealth;
	double maxStamina;
	double currentStamina;
	double maxSpellPoints;
	double currentSpellPoints;

	PlayerEffectsState effectsState;

	WeaponAnimationInstance weaponAnimInst; // Weapon animation is determined from inventory items, otherwise fists.
	int queuedMeleeSwingDirection; // Non-negative if player is attempting attack this frame.
	bool pendingMeleeHit; // 0000:3988 (weapon.rs:309): melee strike lands near end of swing (frame 4), not frame 0.

	int level;
	int experience;
	// 0F77. Staff of Chaos pieces held. The person and the two dungeons are still ahead.
	int staffPieces;
	// 0F76. A staff dream is waiting, so the next rest does not play another.
	bool staffDreamPending;
	// 0F7B and 0F79. The piece's person has been asked, and has been answered yes.
	bool staffSpoken;
	bool staffAgreed;
	// 0F7D. The marked dungeon gave the parchment. The person can now name the staff dungeon.
	bool staffParchment;
	// The return visit marked the dungeon that holds the piece.
	bool staffPieceMarked;
	// 0F7C. Set by leaving a building after the person was answered yes (1194:D55F). 1194:D363 wants it for the piece.
	bool staffReady;
	// The staff is whole. The ending scenes have been shown.
	bool staffEndingSeen;
	// 0FDD. Artifact quest step. The chest in 2294:0F33 zeroes it after the item.
	int artifactStep;
	// 0FE7. Bits of the steps already rolled (1194:CE7F).
	uint16_t artifactDone;
	// 0FE6 bit 2. A step has been offered and is not finished.
	bool artifactOffered;
	// 0FE6 bit 4. The informant named the first dungeon (CFAF).
	bool artifactInformantTold;
	// 0FE2. The first artifact dungeon in its province. -1 until the informant.
	int artifactMapLocation;
	// 0FDE. Seeds %amn and %adn (1194:0184 / 01F9).
	uint32_t artifactNameSeed;
	// 0FE9 and 0FED. The informant leaves after this many whole days.
	uint32_t artifactInformantStartMinute;
	int artifactInformantDays;
	int artifactInformantPrice;
	// 0FDE / 1AB5. The exact tavern in the offering city where the informant waits.
	int artifactInformantProvinceDefID;
	int artifactInformantLocationIndex;
	uint16_t artifactInformantDoorOffset;
	std::string artifactInformantTavernName;
	// 0FE6 bit 3 (met: switches ARTFACT1 -> ARTFACT2) and bit 0 (price named: D019 fixed price without haggle).
	bool artifactInformantMet;
	bool artifactInformantPriceNamed;
	// Cached %amn and %adn dungeon names so dialogue, map, and logbook stay identical.
	std::string artifactMapDungeonName;
	std::string artifactNextDungeonName;
	// 0FE5 and 0FE4. The dungeon named by the map chest. -1 until then.
	int artifactNextProvince;
	int artifactNextLocation;
	bool artifactHeld;
	// The step whose name is in the inventory. The quest step itself is cleared after the find.
	int artifactHeldStep;
	// 13E0. A special item starts at 25000. At 0 it leaves (2AA1:021B).
	int artifactCondition;
	// The day a charm was used (2294:1051, 0FFA). -1 until then.
	int artifactCharmDay;
	// Active quest ambush opponent spawnID (%opp) and faction row (%o). -1 when none.
	int ambushOpponentSpawnID;
	int ambushFactionRow;

	// Standard spellbook (SPELLSG.65) and the 32 spells made at the guild (SPELLS).
	// A custom spell's index is StandardSpellCount + slot.
	static constexpr int StandardSpellCount = 128;
	static constexpr int CustomSpellCount = 32;
	bool knownSpells[StandardSpellCount];
	// A renamed standard spell keeps its name here. The shared spell list stays as it was.
	bool standardSpellRenamed[StandardSpellCount];
	char standardSpellNames[StandardSpellCount][33];
	ArenaTypes::SpellData customSpells[CustomSpellCount];
	bool customSpellKnown[CustomSpellCount];
	int selectedSpellIndex;
	int selectedPotionSlot; // Inventory slot of the potion U will drink. -1 if none.
	PrimaryAttributes primaryAttributes;
	ItemInventory inventory;
	// Up to five jobs at the equipment store (1194:C6AC). Packed from the front.
	static constexpr int RepairJobCount = 5;
	RepairJob repairJobs[RepairJobCount];
	// The temple's blessing (05C6), 256ths of hit chance. The week's turn (10080 minutes) zeroes it.
	int blessing;
	uint32_t blessingWeek;
	// The temple's last paid donation (13D1) and the minute of the day's first (13CD), 0 for none.
	int lastDonation;
	uint32_t donatedAtMinute;
	int gold;
	int keyInventory[ArenaItemUtils::DoorKeyCount];
	QuestBoard quests;

	Player();
	~Player();

	void init(const std::string &displayName, bool male, CharacterRaceDefinitionID raceDefID, CharacterClassDefinitionID charClassDefID,
		int portraitID, const PrimaryAttributes &primaryAttributes, int maxHealth, int maxStamina, int maxSpellPoints, int gold,
		bool isGhostModeActive, const ExeData &exeData, JPH::PhysicsSystem &physicsSystem);

	void freePhysicsBody(JPH::PhysicsSystem &physicsSystem);

	int getEquippedWeaponInventorySlotIndex() const;
	ItemDefinitionID getEquippedWeaponItemDefID() const;
	WeaponAnimationDefinitionID getEquippedWeaponAnimationDefID() const;
	void setWeaponAnimationFromItem(ItemDefinitionID itemDefID);
	// 1194:5074 / 511A. An equipped attribute enchantment adds up to 10, and takes it back off.
	void setGearEnchantmentEquipped(ItemInstance &item, const ItemDefinition &itemDef, bool equipped);

	void addToKeyInventory(int keyID);
	void removeFromKeyInventory(int keyID);
	bool isIdInKeyInventory(int keyID) const;
	void clearKeyInventory();

	void setCameraFrameFromAngles(Degrees yaw, Degrees pitch);
	void setCameraFrameFromDirection(const Double3 &forward);

	// Pitches and yaws relative to global up vector.
	void rotateX(Degrees deltaX);
	void rotateY(Degrees deltaY, Degrees pitchLimit);

	// Recalculates the player's view so they look at a point. The global up vector is used when generating the new 3D frame,
	// so don't give a point directly above or below the camera.
	void lookAt(const WorldDouble3 &targetPosition);

	// Flattens direction vector to the horizon (used when switching classic/modern camera mode).
	void setDirectionToHorizon();

	bool isPhysicsInited() const;
	WorldDouble3 getPhysicsPosition() const; // Center of the character collider (halfway between eyes and feet).
	Double3 getPhysicsVelocity() const;
	void setPhysicsPosition(const WorldDouble3 &position); // Instantly sets collider position. Drives where camera eye is next.
	void setPhysicsPositionRelativeToFeet(const WorldDouble3 &feetPosition); // Instantly sets collider position using new feet as reference.
	void setPhysicsVelocity(const Double3 &velocity);
	void setPhysicsVelocityY(double velocityY); // For jumping
	WorldDouble3 getEyePosition() const;
	CoordDouble3 getEyeCoord() const;
	WorldDouble3 getFeetPosition() const;

	// Gets the bird's eye view of the player's direction.
	Double3 getGroundDirection() const;
	Double2 getGroundDirectionXZ() const;

	// Gets the strength of the player's jump (i.e., instantaneous change in Y velocity).
	double getJumpMagnitude() const;

	double getMaxMoveSpeed() const;
	bool canMoveAndTurn() const;
	bool isMoving() const;
	// Changes the velocity (as a force) given a normalized direction, magnitude, and delta time.
	void accelerate(const Double3 &direction, double magnitude, double dt); // @todo: this will give CharacterVirtual a force probably?

	// Base attribute plus a running spell bonus, clamped to 1..100.
	int getAttributeCurrent(int attributeIndex) const;

	// The name shown in the spellbook. A renamed spell uses the player's own name.
	std::string getSpellDisplayName(int spellIndex) const;
	void setSpellDisplayName(int spellIndex, const std::string &name);

	int getBlessing(uint32_t nowMinute) const;
	void addBlessing(int amount, uint32_t nowMinute);

	// Changes the velocity instantly. Intended for instantaneous acceleration like jumping.
	void accelerateInstant(const Double3 &direction, double magnitude); // @todo: CharacterVirtual should treat this like a jump

	void setGhostModeActive(bool active, JPH::PhysicsSystem &physicsSystem);

	bool isHealthCriticallyLow() const;
	bool canRestUntilHealed() const;
	void applyRestHealing(int restFactor, int tavernRoomType, const ExeData &exeData);

	void updateGroundState(double dt, Game &game, const JPH::PhysicsSystem &physicsSystem);
	void prePhysicsStep(double dt, Game &game);
	void postPhysicsStep(double dt, Game &game);
};
