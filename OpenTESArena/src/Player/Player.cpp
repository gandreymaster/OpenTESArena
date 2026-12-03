#include <algorithm>
#include <cmath>

#include "Jolt/Jolt.h"
#include "Jolt/Physics/Body/Body.h"
#include "Jolt/Physics/Body/BodyCreationSettings.h"
#include "Jolt/Physics/Collision/Shape/CapsuleShape.h"

#include "Player.h"
#include "WeaponAnimationLibrary.h"
#include "../Spells/SpellCast.h"
#include "../Assets/ArenaSoundName.h"
#include "../Assets/BinaryAssetLibrary.h"
#include "../Audio/MusicLibrary.h"
#include "../Audio/MusicUtils.h"
#include "../Collision/CollisionChunk.h"
#include "../Collision/CollisionChunkManager.h"
#include "../Collision/Physics.h"
#include "../Collision/PhysicsLayer.h"
#include "../Game/Game.h"
#include "../Game/GameState.h"
#include "../Game/Options.h"
#include "../Items/ArenaItemUtils.h"
#include "../Items/ItemLibrary.h"
#include "../Math/Constants.h"
#include "../Math/Quaternion.h"
#include "../Math/Random.h"
#include "../Stats/ArenaStatUtils.h"
#include "../Stats/CharacterClassDefinition.h"
#include "../Stats/CharacterClassLibrary.h"
#include "../Stats/CharacterRaceDefinition.h"
#include "../Math/Random.h"
#include "../Stats/CharacterRaceLibrary.h"
#include "../Time/ArenaClockUtils.h"
#include "../Voxels/VoxelChunkManager.h"
#include "../World/CardinalDirection.h"
#include "../World/MapType.h"

#include "components/debug/Debug.h"
#include "components/utilities/Buffer.h"
#include "components/utilities/String.h"

namespace
{
	static constexpr JPH::ObjectLayer DEFAULT_PLAYER_LAYER = PhysicsLayers::MOVING;
	static constexpr JPH::ObjectLayer GHOST_MODE_LAYER = PhysicsLayers::DEBUG_GHOST_MODE; // Hacky but mostly works. Can't create player in ghost mode or their default collision won't work upon switching back.

	bool TryCreatePhysicsCharacters(JPH::PhysicsSystem &physicsSystem, bool isGhostModeActive, JPH::Character **outCharacter,
		JPH::CharacterVirtual **outCharacterVirtual, JPH::CharacterVsCharacterCollisionSimple *outCharVsCharCollision)
	{
		DebugAssert(*outCharacter == nullptr);
		DebugAssert(*outCharacterVirtual == nullptr);

		// Create same capsule for physical and virtual collider.
		constexpr float playerColliderHeight = static_cast<float>(PlayerConstants::TOP_OF_HEAD_HEIGHT);
		constexpr float capsuleRadius = static_cast<float>(PlayerConstants::COLLIDER_RADIUS);
		constexpr float cylinderHalfHeight = static_cast<float>((playerColliderHeight / 2.0) - capsuleRadius);
		static_assert(cylinderHalfHeight >= 0.0f);
		static_assert(MathUtils::almostEqual((capsuleRadius * 2.0f) + (cylinderHalfHeight * 2.0f), playerColliderHeight));

		JPH::CapsuleShapeSettings capsuleShapeSettings(cylinderHalfHeight, capsuleRadius);
		capsuleShapeSettings.SetEmbedded(); // Marked embedded to prevent it from being freed when its ref count reaches 0.
		// @todo: make sure this ^ isn't leaking when we remove/destroy the body

		JPH::ShapeSettings::ShapeResult capsuleShapeResult = capsuleShapeSettings.Create();
		if (capsuleShapeResult.HasError())
		{
			DebugLogError("Couldn't create Jolt capsule collider settings: " + std::string(capsuleShapeResult.GetError().c_str()));
			return false;
		}

		constexpr float mass = 1.0f;
		constexpr float maxSlopeAngle = MathUtilsF::degToRad(45.0f); // Game world doesn't have slopes so this is unimportant
		const JPH::Plane supportingVolume(JPH::Vec3::sAxisY(), -1.0e10f); // Half space of the character that accepts collisions, we want 100% of them
		const JPH::ObjectLayer objectLayer = !isGhostModeActive ? DEFAULT_PLAYER_LAYER : GHOST_MODE_LAYER;

		// Jolt says "pair a CharacterVirtual with a Character that has no gravity and moves with the CharacterVirtual so other objects collide with it".
		// I just need a capsule that runs into things, jumps, and steps on stairs.
		JPH::CharacterSettings characterSettings;
		characterSettings.SetEmbedded();
		characterSettings.mMass = mass;
		characterSettings.mFriction = static_cast<float>(PlayerConstants::FRICTION);
		characterSettings.mGravityFactor = 0.0f; // Do gravity manually when paired w/ CharacterVirtual.
		characterSettings.mShape = capsuleShapeResult.Get();
		characterSettings.mLayer = objectLayer;
		characterSettings.mMaxSlopeAngle = maxSlopeAngle;
		characterSettings.mSupportingVolume = supportingVolume;

		JPH::CharacterVirtualSettings characterVirtualSettings;
		characterVirtualSettings.SetEmbedded();
		characterVirtualSettings.mMass = mass;
		characterVirtualSettings.mMaxSlopeAngle = maxSlopeAngle;
		characterVirtualSettings.mMaxStrength = 1.0f;
		characterVirtualSettings.mShape = capsuleShapeResult.Get();
		characterVirtualSettings.mBackFaceMode = JPH::EBackFaceMode::CollideWithBackFaces;
		characterVirtualSettings.mCollisionTolerance = 0.001f;
		characterVirtualSettings.mCharacterPadding = 0.025f;
		characterVirtualSettings.mPenetrationRecoverySpeed = 1.0f; // All in one update.
		characterVirtualSettings.mPredictiveContactDistance = 0.035f;
		characterVirtualSettings.mSupportingVolume = supportingVolume;
		characterVirtualSettings.mEnhancedInternalEdgeRemoval = false;
		characterVirtualSettings.mInnerBodyShape = nullptr;
		characterVirtualSettings.mInnerBodyLayer = objectLayer;

		constexpr uint64_t characterUserData = 0;
		*outCharacter = new JPH::Character(&characterSettings, JPH::Vec3Arg::sZero(), JPH::QuatArg::sIdentity(), characterUserData, &physicsSystem);
		(*outCharacter)->AddToPhysicsSystem(JPH::EActivation::Activate);

		const JPH::BodyLockInterface &bodyLockInterface = physicsSystem.GetBodyLockInterface();
		const JPH::BodyLockWrite characterBodyLock(bodyLockInterface, (*outCharacter)->GetBodyID());
		DebugAssert(characterBodyLock.Succeeded());
		JPH::Body &characterBody = characterBodyLock.GetBody();
		characterBody.SetAllowSleeping(false); // Don't refire contact added when waking up inside sensor colliders

		constexpr uint64_t characterVirtualUserData = 0;
		*outCharacterVirtual = new JPH::CharacterVirtual(&characterVirtualSettings, JPH::Vec3Arg::sZero(), JPH::QuatArg::sIdentity(), characterVirtualUserData, &physicsSystem);
		(*outCharacterVirtual)->SetCharacterVsCharacterCollision(outCharVsCharCollision);
		outCharVsCharCollision->Add(*outCharacterVirtual);
		(*outCharacterVirtual)->SetListener(nullptr); // Doesn't seem necessary, Character contact listener is working

		return true;
	}

	std::string GetFirstName(const std::string &fullName)
	{
		Buffer<std::string> nameTokens = String::split(fullName);
		return (nameTokens.getCount() > 0) ? nameTokens[0] : fullName;
	}

	void InitWeaponAnimationInstance(WeaponAnimationInstance &animInst, WeaponAnimationDefinitionID weaponAnimDefID)
	{
		const WeaponAnimationLibrary &weaponAnimLibrary = WeaponAnimationLibrary::getInstance();
		const WeaponAnimationDefinition &weaponAnimDef = weaponAnimLibrary.getDefinition(weaponAnimDefID);

		animInst.clear();
		for (int i = 0; i < weaponAnimDef.stateCount; i++)
		{
			const WeaponAnimationDefinitionState &animDefState = weaponAnimDef.states[i];
			animInst.addState(animDefState.seconds);
		}

		int defaultStateIndex = -1;
		if (!weaponAnimDef.tryGetStateIndex(WeaponAnimationUtils::STATE_SHEATHED.c_str(), &defaultStateIndex))
		{
			DebugLogErrorFormat("Couldn't get sheathed state for weapon anim def ID %s.", weaponAnimDefID);
			return;
		}

		animInst.setStateIndex(defaultStateIndex);
	}
}

PlayerGroundState::PlayerGroundState()
{
	this->onGround = false;
	this->secondsSinceOnGround = Constants::Infinity;
	this->recentlyOnGround = false;
	this->onRaisedPlatform = false;
	this->isSwimming = false;
	this->hasSplashedInChasm = false;
	this->canJump = false;
	this->isFeetInsideChasm = false;
}

PlayerClimbingState::PlayerClimbingState()
{
	this->isAccelerationValidForClimbing = false;
	this->shouldStartPercent = 0.0;
}

PlayerEffectsState::PlayerEffectsState()
{
	this->clear();
}

bool PlayerEffectsState::isDiseased() const
{
	return this->diseaseID >= 0;
}

bool PlayerEffectsState::isParalyzed() const
{
	return this->paralysisSecondsRemaining > 0.0;
}

bool PlayerEffectsState::isDrunk() const
{
	return this->drunkPercent >= 0.50; // Arbitrary
}

bool PlayerEffectsState::isDrunkToDeath() const
{
	return this->drunkPercent >= 1.0;
}

bool PlayerEffectsState::isInvisible() const
{
	return this->invisibleSeconds > 0.0;
}

bool PlayerEffectsState::hasSanctuary() const
{
	return this->sanctuarySeconds > 0.0;
}

bool PlayerEffectsState::isSilenced() const
{
	return this->silenceSeconds > 0.0;
}

bool PlayerEffectsState::isLevitating() const
{
	return this->levitateSeconds > 0.0;
}

bool PlayerEffectsState::hasLightSpell() const
{
	return (this->lightSeconds > 0.0) && (this->lightStrength > 0);
}

double PlayerEffectsState::getLightRadiusScale() const
{
	if (!this->hasLightSpell())
	{
		return 1.0;
	}

	// 0000: frame light: (strength << 8) + 0x200, against the default 0x140.
	const double radius = static_cast<double>((this->lightStrength << 8) + 0x200);
	return std::max(radius / 320.0, 1.0);
}

void PlayerEffectsState::update(double dt)
{
	if (this->diseaseSecondsRemaining > 0.0)
	{
		this->diseaseSecondsRemaining = std::max(this->diseaseSecondsRemaining - dt, 0.0);

		if (this->diseaseSecondsRemaining == 0.0)
		{
			this->diseaseID = -1;
			this->diseaseTickSeconds = 0.0;
			std::fill(std::begin(this->diseaseAttributePenalty), std::end(this->diseaseAttributePenalty), 0);
		}
	}

	if (this->paralysisSecondsRemaining > 0.0)
	{
		this->paralysisSecondsRemaining = std::max(this->paralysisSecondsRemaining - dt, 0.0);
	}

	if (this->drunkPercent > 0.0)
	{
		const double drunkPercentLossPerSecond = 0.0035;
		this->drunkPercent = std::max(this->drunkPercent - (drunkPercentLossPerSecond * dt), 0.0);
		if (this->drunkPercent == 0.0)
		{
			this->drinksConsumed = 0;
		}
	}

	if (this->poisonSecondsRemaining > 0.0)
	{
		this->poisonSecondsRemaining = std::max(this->poisonSecondsRemaining - dt, 0.0);
		if (this->poisonSecondsRemaining == 0.0)
		{
			this->poisonDamagePerSecond = 0;
			this->poisonTickSeconds = 0.0;
		}
	}

	if (this->curseSecondsRemaining > 0.0)
	{
		this->curseSecondsRemaining = std::max(this->curseSecondsRemaining - dt, 0.0);
		if (this->curseSecondsRemaining == 0.0)
		{
			this->cursePenalty = 0;
		}
	}

	for (int element = 0; element < static_cast<int>(std::size(this->resistSeconds)); element++)
	{
		if (this->resistSeconds[element] > 0.0)
		{
			this->resistSeconds[element] = std::max(this->resistSeconds[element] - dt, 0.0);
			if (this->resistSeconds[element] == 0.0)
			{
				this->resistPercent[element] = 0;
			}
		}
	}

	auto decay = [dt](double *seconds)
	{
		if (*seconds > 0.0)
		{
			*seconds = std::max(*seconds - dt, 0.0);
		}
	};

	decay(&this->invisibleSeconds);
	decay(&this->invisibilityBreakSeconds);
	decay(&this->sanctuarySeconds);
	decay(&this->silenceSeconds);
	decay(&this->levitateSeconds);
	decay(&this->lightSeconds);
	decay(&this->spellAbsorbSeconds);
	decay(&this->reflectSeconds);
	decay(&this->resistSpellSeconds);
	decay(&this->regenSecondsRemaining);
	if (this->regenSecondsRemaining == 0.0)
	{
		this->regenAmount = 0;
		this->regenTickSeconds = 0.0;
	}

	for (int i = 0; i < PrimaryAttributes::COUNT; i++)
	{
		decay(&this->attributeSeconds[i]);
		if (this->attributeSeconds[i] == 0.0)
		{
			this->attributeBonus[i] = 0;
		}
	}
}

void PlayerEffectsState::applyDisease(int diseaseID, double seconds)
{
	DebugAssert(diseaseID >= 0);
	if (this->isDiseased())
	{
		return;
	}

	this->diseaseID = diseaseID;
	this->diseaseSecondsRemaining = std::max(seconds, 0.0);
	this->diseaseTickSeconds = 0.0;
}

void PlayerEffectsState::applyParalysis(double seconds)
{
	this->paralysisSecondsRemaining = std::max(this->paralysisSecondsRemaining, seconds);
}

void PlayerEffectsState::applyPoison(int damagePerSecond, double seconds)
{
	this->poisonDamagePerSecond = std::max(this->poisonDamagePerSecond, damagePerSecond);
	this->poisonSecondsRemaining = std::max(this->poisonSecondsRemaining, seconds);
}

void PlayerEffectsState::applyCurse(int penalty, double seconds)
{
	if ((penalty <= 0) || (seconds <= 0.0))
	{
		return;
	}

	this->cursePenalty = std::max(this->cursePenalty, penalty);
	this->curseSecondsRemaining = std::max(this->curseSecondsRemaining, seconds);
}

void PlayerEffectsState::applyResistance(int element, int percent, double seconds)
{
	if ((element < 0) || (element >= static_cast<int>(std::size(this->resistPercent))))
	{
		return;
	}

	this->resistPercent[element] = std::max(this->resistPercent[element], percent);
	this->resistSeconds[element] = std::max(this->resistSeconds[element], seconds);
}

void PlayerEffectsState::addSpellAbsorb(int points)
{
	// 2CDD:01BC (spell.rs): Shield overwrites MAGIC_SHIELD (0x41C) rather than stacking infinitely.
	if (points > 0)
	{
		this->spellAbsorb = points;
	}
}

void PlayerEffectsState::applyTimedFlag(double *seconds, double duration)
{
	DebugAssert(seconds != nullptr);
	if (duration > 0.0)
	{
		*seconds = std::max(*seconds, duration);
	}
}

void PlayerEffectsState::applyLight(int strength, double seconds)
{
	this->lightStrength = std::max(this->lightStrength, strength);
	this->applyTimedFlag(&this->lightSeconds, seconds);
}

void PlayerEffectsState::applySpellChance(double *seconds, int *percent, int chance, double duration)
{
	DebugAssert(seconds != nullptr);
	DebugAssert(percent != nullptr);
	*percent = std::max(*percent, chance);
	this->applyTimedFlag(seconds, duration);
}

void PlayerEffectsState::applyAttributeBonus(int attributeIndex, int points, double seconds)
{
	if ((attributeIndex < 0) || (attributeIndex >= PrimaryAttributes::COUNT) || (seconds <= 0.0) || (points == 0))
	{
		return;
	}

	this->attributeBonus[attributeIndex] = points;
	this->attributeSeconds[attributeIndex] = std::max(this->attributeSeconds[attributeIndex], seconds);
}

void PlayerEffectsState::restoreAttribute(int attributeIndex, int points)
{
	if ((attributeIndex < 0) || (attributeIndex >= PrimaryAttributes::COUNT) || (points <= 0))
	{
		return;
	}

	if (this->attributeBonus[attributeIndex] < 0)
	{
		this->attributeBonus[attributeIndex] = std::min(this->attributeBonus[attributeIndex] + points, 0);
		if (this->attributeBonus[attributeIndex] == 0)
		{
			this->attributeSeconds[attributeIndex] = 0.0;
		}
	}

	if (this->isCursed() && ((attributeIndex == 1) || (attributeIndex == 2) || (attributeIndex == 6) || (attributeIndex == 7)))
	{
		this->cursePenalty = std::max(this->cursePenalty - points, 0);
		if (this->cursePenalty == 0)
		{
			this->curseSecondsRemaining = 0.0;
		}
	}
}

void PlayerEffectsState::armOpenSpell(int power, int casterLevel)
{
	this->openSpellPower = std::max(power, 1);
	this->openSpellLevel = std::max(casterLevel, 1);
	this->lockSpellLevel = 0;
}

void PlayerEffectsState::armLockSpell(int casterLevel)
{
	this->lockSpellLevel = std::max(casterLevel, 1);
	this->openSpellPower = 0;
	this->openSpellLevel = 0;
}

void PlayerEffectsState::clearArmedDoorSpells()
{
	this->openSpellPower = 0;
	this->openSpellLevel = 0;
	this->lockSpellLevel = 0;
	this->wallSpellCharges = 0;
	this->floorSpellCharges = 0;
}

void PlayerEffectsState::applyRegen(int amountPerPulse, double periodSeconds, double seconds)
{
	if ((amountPerPulse == 0) || (seconds <= 0.0))
	{
		return;
	}

	this->regenAmount = amountPerPulse;
	this->regenPeriodSeconds = std::max(periodSeconds, 1.0);
	this->regenSecondsRemaining = std::max(this->regenSecondsRemaining, seconds);
}

void PlayerEffectsState::applyDrink(int drinkPrice, int endurance, bool isBreton)
{
	// 1194:BC01 / 1194:BFB1 (tavern.rs): tolerance is end256 / 25 (or / 12 for Breton).
	// Exceeding tolerance makes the player drunk with timed attribute penalties.
	this->drinksConsumed++;
	const int end256 = ArenaStatUtils::scale100To256(std::max(endurance, 1));
	const int tolerance = std::max(end256 / (isBreton ? 12 : 25), 1);
	if (this->drinksConsumed <= tolerance)
	{
		return;
	}

	const int excess = this->drinksConsumed - tolerance;
	this->drunkPercent = std::max(this->drunkPercent + 0.20, 0.55);

	// 1194:BFB1: 60 game minutes (120 for Breton) converted to real seconds, applying attribute modifiers.
	const double durationSeconds = isBreton ? 240.0 : 120.0;
	const int penalty = std::clamp(std::max(drinkPrice / 2, 1) * excess, 2, 30);
	this->applyAttributeBonus(0, std::min(penalty / 2, 8), durationSeconds); // Slight STR boost
	this->applyAttributeBonus(1, -penalty, durationSeconds); // INT penalty
	this->applyAttributeBonus(2, -penalty, durationSeconds); // WIL penalty
	this->applyAttributeBonus(3, -penalty, durationSeconds); // AGI penalty
	this->applyAttributeBonus(4, -penalty, durationSeconds); // SPD penalty
	this->applyAttributeBonus(6, -penalty, durationSeconds); // PER penalty
}

void PlayerEffectsState::cureDisease()
{
	this->diseaseID = -1;
	this->diseaseSecondsRemaining = 0.0;
	this->diseaseTickSeconds = 0.0;
	std::fill(std::begin(this->diseaseAttributePenalty), std::end(this->diseaseAttributePenalty), 0);
}

void PlayerEffectsState::cureParalysis()
{
	this->paralysisSecondsRemaining = 0.0;
}

void PlayerEffectsState::curePoison()
{
	this->poisonSecondsRemaining = 0.0;
	this->poisonTickSeconds = 0.0;
	this->poisonDamagePerSecond = 0;
}

void PlayerEffectsState::cureCurse()
{
	this->curseSecondsRemaining = 0.0;
	this->cursePenalty = 0;
}

bool PlayerEffectsState::isPoisoned() const
{
	return this->poisonSecondsRemaining > 0.0;
}

bool PlayerEffectsState::isCursed() const
{
	return (this->curseSecondsRemaining > 0.0) && (this->cursePenalty > 0);
}

int PlayerEffectsState::consumePoisonDamage(double dt)
{
	if ((this->poisonSecondsRemaining <= 0.0) || (this->poisonDamagePerSecond <= 0))
	{
		return 0;
	}

	this->poisonTickSeconds += dt;
	if (this->poisonTickSeconds < 1.0)
	{
		return 0;
	}

	this->poisonTickSeconds -= 1.0;
	return this->poisonDamagePerSecond;
}

bool PlayerEffectsState::consumeDiseaseTick(double dt, int *outHpLoss, int *outStaminaLoss)
{
	*outHpLoss = 0;
	*outStaminaLoss = 0;
	if (!this->isDiseased())
	{
		return false;
	}

	// 2EBD:0268 (effects.rs:652-678): diseases pulse once per in-game day (1440 game minutes).
	constexpr double DiseaseTickPeriodSeconds = static_cast<double>(Clock::SECONDS_IN_A_DAY) / ArenaClockUtils::GameSecondsPerRealTimeSecond;
	this->diseaseTickSeconds += dt;
	if (this->diseaseTickSeconds < DiseaseTickPeriodSeconds)
	{
		return false;
	}

	this->diseaseTickSeconds -= DiseaseTickPeriodSeconds;
	const int kind = (this->diseaseID >= 10) ? ((this->diseaseID - 10) % 14) : (std::abs(this->diseaseID) % 14);
	switch (kind)
	{
	case 0: // Blood fever: STR + END
		this->diseaseAttributePenalty[0] += 2;
		this->diseaseAttributePenalty[5] += 2;
		*outHpLoss = 2;
		break;
	case 1: // Brain fever: INT + WIL
		this->diseaseAttributePenalty[1] += 2;
		this->diseaseAttributePenalty[2] += 2;
		break;
	case 2: // Consumption: STR + END + HP
		this->diseaseAttributePenalty[0] += 1;
		this->diseaseAttributePenalty[5] += 2;
		*outHpLoss = 2;
		*outStaminaLoss = 4;
		break;
	case 3: // Fever: STR + AGI + SPD
		this->diseaseAttributePenalty[0] += 1;
		this->diseaseAttributePenalty[3] += 2;
		this->diseaseAttributePenalty[4] += 2;
		break;
	case 4: // Leprosy: PER + END
		this->diseaseAttributePenalty[6] += 3;
		this->diseaseAttributePenalty[5] += 1;
		break;
	case 5: // Plague: STR + END + SPD + HP
		this->diseaseAttributePenalty[0] += 2;
		this->diseaseAttributePenalty[4] += 2;
		this->diseaseAttributePenalty[5] += 2;
		*outHpLoss = 3;
		break;
	case 6: // Stupor: INT + WIL + AGI
		this->diseaseAttributePenalty[1] += 2;
		this->diseaseAttributePenalty[2] += 2;
		this->diseaseAttributePenalty[3] += 1;
		break;
	case 7: // Swamp rot: END + SPD + Stamina
		this->diseaseAttributePenalty[4] += 2;
		this->diseaseAttributePenalty[5] += 2;
		*outStaminaLoss = 5;
		break;
	case 8: // Typhoid: STR + WIL + HP
		this->diseaseAttributePenalty[0] += 2;
		this->diseaseAttributePenalty[2] += 1;
		*outHpLoss = 2;
		break;
	case 9: // Wizard fever: INT + WIL + LUK
		this->diseaseAttributePenalty[1] += 3;
		this->diseaseAttributePenalty[2] += 2;
		this->diseaseAttributePenalty[7] += 1;
		break;
	case 10: // Yellow fever: STR + AGI + END
		this->diseaseAttributePenalty[0] += 2;
		this->diseaseAttributePenalty[3] += 1;
		this->diseaseAttributePenalty[5] += 2;
		*outHpLoss = 1;
		break;
	case 11: // Rattles: AGI + SPD
		this->diseaseAttributePenalty[3] += 2;
		this->diseaseAttributePenalty[4] += 2;
		break;
	case 12: // Cholera: END + PER + Stamina
		this->diseaseAttributePenalty[5] += 2;
		this->diseaseAttributePenalty[6] += 2;
		*outStaminaLoss = 4;
		break;
	default: // Witches' pox: PER + LUK + WIL
		this->diseaseAttributePenalty[2] += 2;
		this->diseaseAttributePenalty[6] += 2;
		this->diseaseAttributePenalty[7] += 2;
		break;
	}

	return true;
}

int PlayerEffectsState::consumeRegen(double dt)
{
	if ((this->regenSecondsRemaining <= 0.0) || (this->regenAmount == 0))
	{
		return 0;
	}

	this->regenTickSeconds += dt;
	if (this->regenTickSeconds < this->regenPeriodSeconds)
	{
		return 0;
	}

	this->regenTickSeconds -= this->regenPeriodSeconds;
	return this->regenAmount;
}

PlayerEffectsState::IncomingSpellDefense PlayerEffectsState::rollIncomingSpellDefense(ArenaRandom &random)
{
	const int roll = random.next() % 100;
	if ((this->resistSpellSeconds > 0.0) && (roll < this->resistSpellPercent))
	{
		return IncomingSpellDefense::Resisted;
	}

	if ((this->spellAbsorbSeconds > 0.0) && (roll < this->spellAbsorbPercent))
	{
		return IncomingSpellDefense::Absorbed;
	}

	if ((this->reflectSeconds > 0.0) && (roll < this->reflectPercent))
	{
		return IncomingSpellDefense::Reflected;
	}

	return IncomingSpellDefense::None;
}

int PlayerEffectsState::mitigateSpellDamage(int healthDelta, int element, ArenaRandom &random)
{
	if (healthDelta >= 0)
	{
		return healthDelta;
	}

	if ((element >= 0) && (element < static_cast<int>(std::size(this->resistPercent))) &&
		(this->resistSeconds[element] > 0.0) && (this->resistPercent[element] > 0) &&
		((random.next() % 100) < this->resistPercent[element]))
	{
		healthDelta /= 2;
	}

	if ((healthDelta < 0) && (this->spellAbsorb > 0))
	{
		const int absorbed = std::min(this->spellAbsorb, -healthDelta);
		this->spellAbsorb -= absorbed;
		healthDelta += absorbed;
	}

	return healthDelta;
}

void PlayerEffectsState::cureDrunk()
{
	this->drunkPercent = 0.0;
}

void PlayerEffectsState::clear()
{
	this->diseaseID = -1;
	this->diseaseSecondsRemaining = 0.0;
	this->diseaseTickSeconds = 0.0;
	std::fill(std::begin(this->diseaseAttributePenalty), std::end(this->diseaseAttributePenalty), 0);
	this->paralysisSecondsRemaining = 0.0;
	this->drunkPercent = 0.0;
	this->drinksConsumed = 0;
	this->poisonSecondsRemaining = 0.0;
	this->poisonTickSeconds = 0.0;
	this->poisonDamagePerSecond = 0;
	this->curseSecondsRemaining = 0.0;
	this->cursePenalty = 0;
	this->spellAbsorb = 0;
	for (int element = 0; element < static_cast<int>(std::size(this->resistPercent)); element++)
	{
		this->resistPercent[element] = 0;
		this->resistSeconds[element] = 0.0;
	}

	this->invisibleSeconds = 0.0;
	this->invisibilityBreakSeconds = 0.0;
	this->sanctuarySeconds = 0.0;
	this->silenceSeconds = 0.0;
	this->levitateSeconds = 0.0;
	this->lightSeconds = 0.0;
	this->lightStrength = 0;
	this->spellAbsorbSeconds = 0.0;
	this->spellAbsorbPercent = 0;
	this->reflectSeconds = 0.0;
	this->reflectPercent = 0;
	this->resistSpellSeconds = 0.0;
	this->resistSpellPercent = 0;
	this->openSpellPower = 0;
	this->openSpellLevel = 0;
	this->lockSpellLevel = 0;
	this->wallSpellCharges = 0;
	this->floorSpellCharges = 0;
	this->regenAmount = 0;
	this->regenPeriodSeconds = 1.0;
	this->regenSecondsRemaining = 0.0;
	this->regenTickSeconds = 0.0;
	for (int i = 0; i < PrimaryAttributes::COUNT; i++)
	{
		this->attributeBonus[i] = 0;
		this->attributeSeconds[i] = 0.0;
		this->gearAttributeBonus[i] = 0;
	}
}

PlayerVehicleState::PlayerVehicleState()
{
	this->clear();
}

bool PlayerVehicleState::isInVehicle() const
{
	return this->occupiedEntityInstID >= 0;
}

void PlayerVehicleState::clear()
{
	this->occupiedEntityInstID = -1;
}

RepairJob::RepairJob()
{
	this->taken = false;
	this->readyAtMinute = 0;
}

QuestRecord::QuestRecord()
{
	this->clear();
}

void QuestRecord::clear()
{
	this->kind = QuestRecord::KindFree;
	this->stage = 0;
	this->errand = false;
	this->goalKind = 0;
	this->madeSeed = 0;
	this->amount = 0;
	this->detail = 0;
	this->startedAtMinute = 0;
	this->deadlineMinute = 0;
	this->giverX = -1;
	this->giverZ = -1;
	this->goalX = -1;
	this->goalZ = -1;
	this->giverDoor = -1;
	this->goalDoor = -1;
	this->goalReached = false;
	this->warned = false;
	this->originProvinceDefID = -1;
	this->originLocationIndex = -1;
	this->targetProvinceDefID = -1;
	this->targetLocationIndex = -1;
	this->rewardGold = 0;
	this->nameSeed = 0;
	this->creature = -1;
	this->placeType = 0;
	this->dungeonNameIndex = 0;
	this->ambushRow = 0;
	this->goalName.clear();
}

QuestFailure::QuestFailure()
{
	this->stage = -1;
	this->locationIndex = -1;
	this->forgetAt = 0;
}

QuestBoard::QuestBoard()
{
	this->seenProvinceDefID = -1;
	this->seenLocationIndex = -1;
	this->ambushCountdown = 10;
}

void QuestBoard::clearInactive()
{
	for (QuestRecord &record : this->errands)
	{
		if ((record.kind == QuestRecord::KindUnderway) || (record.kind == QuestRecord::KindFailed))
		{
			continue;
		}

		record.clear();
	}

	for (QuestRecord &record : this->provinceQuests)
	{
		if ((record.kind == QuestRecord::KindUnderway) || (record.kind == QuestRecord::KindFailed))
		{
			continue;
		}

		record.clear();
	}
}

Player::Player()
{
	this->physicsCharacter = nullptr;
	this->physicsCharacterVirtual = nullptr;
	this->setCameraFrameFromDirection(-Double3::UnitX); // Avoids audio listener issues w/ uninitialized player.
	this->movementType = PlayerMovementType::Default;
	this->movementSoundProgress = 0.0;
	this->male = false;
	this->raceDefID = -1;
	this->charClassDefID = -1;
	this->portraitID = -1;
	this->maxHealth = 0.0;
	this->currentHealth = 0.0;
	this->maxStamina = 0.0;
	this->currentStamina = 0.0;
	this->maxSpellPoints = 0.0;
	this->currentSpellPoints = 0.0;
	this->queuedMeleeSwingDirection = -1;
	this->pendingMeleeHit = false;
	this->level = 0;
	this->experience = 0;
	this->staffPieces = 0;
	this->staffDreamPending = false;
	this->staffSpoken = false;
	this->staffAgreed = false;
	this->staffParchment = false;
	this->staffPieceMarked = false;
	this->staffReady = false;
	this->staffEndingSeen = false;
	this->artifactStep = 0;
	this->artifactDone = 0;
	this->artifactOffered = false;
	this->artifactInformantTold = false;
	this->artifactMapLocation = -1;
	this->artifactNameSeed = 0;
	this->artifactInformantStartMinute = 0;
	this->artifactInformantDays = 0;
	this->artifactInformantPrice = 0;
	this->artifactInformantProvinceDefID = -1;
	this->artifactInformantLocationIndex = -1;
	this->artifactInformantDoorOffset = 0;
	this->artifactInformantTavernName.clear();
	this->artifactInformantMet = false;
	this->artifactInformantPriceNamed = false;
	this->artifactMapDungeonName.clear();
	this->artifactNextDungeonName.clear();
	this->artifactNextProvince = -1;
	this->artifactNextLocation = -1;
	this->artifactHeld = false;
	this->artifactHeldStep = 0;
	this->artifactCondition = 0;
	this->artifactCharmDay = -1;
	this->ambushOpponentSpawnID = -1;
	this->ambushFactionRow = -1;
	std::fill(std::begin(this->knownSpells), std::end(this->knownSpells), false);
	std::fill(std::begin(this->standardSpellRenamed), std::end(this->standardSpellRenamed), false);
	for (auto &spellName : this->standardSpellNames)
	{
		std::fill(std::begin(spellName), std::end(spellName), '\0');
	}
	std::fill(std::begin(this->customSpellKnown), std::end(this->customSpellKnown), false);
	for (ArenaTypes::SpellData &customSpell : this->customSpells)
	{
		customSpell = {};
	}
	this->selectedSpellIndex = -1;
	this->selectedPotionSlot = -1;
	this->blessing = 0;
	this->blessingWeek = 0;
	this->lastDonation = 0;
	this->donatedAtMinute = 0;
	this->gold = 0;
	this->clearKeyInventory();
}

Player::~Player()
{
	DebugAssert(this->physicsCharacter == nullptr);
	DebugAssert(this->physicsCharacterVirtual == nullptr);
}

void Player::init(const std::string &displayName, bool male, CharacterRaceDefinitionID raceDefID, CharacterClassDefinitionID charClassDefID,
	int portraitID, const PrimaryAttributes &primaryAttributes, int maxHealth, int maxStamina, int maxSpellPoints, int gold,
	bool isGhostModeActive, const ExeData &exeData, JPH::PhysicsSystem &physicsSystem)
{
	this->displayName = displayName;
	this->firstName = GetFirstName(displayName);
	this->male = male;
	this->raceDefID = raceDefID;
	this->charClassDefID = charClassDefID;
	this->portraitID = portraitID;
	this->maxHealth = maxHealth;
	this->currentHealth = maxHealth;
	this->maxStamina = maxStamina;
	this->currentStamina = maxStamina;
	const CharacterClassDefinition &initCharClassDef = CharacterClassLibrary::getInstance().getDefinition(charClassDefID);
	this->maxSpellPoints = maxSpellPoints;
	// 1194:1408 / character.rs: Sorcerer (0x23, canRecoverSpellPoints == false) starts with 0 current SP.
	this->currentSpellPoints = initCharClassDef.canRecoverSpellPoints ? maxSpellPoints : 0;
	this->effectsState.clear();
	this->setWeaponAnimationFromItem(-1);
	this->queuedMeleeSwingDirection = -1;
	this->pendingMeleeHit = false;
	this->level = 1;
	this->experience = 0;
	this->staffPieces = 0;
	this->staffDreamPending = false;
	this->staffSpoken = false;
	this->staffAgreed = false;
	this->staffParchment = false;
	this->staffPieceMarked = false;
	this->staffReady = false;
	this->staffEndingSeen = false;
	this->artifactStep = 0;
	this->artifactDone = 0;
	this->artifactOffered = false;
	this->artifactInformantTold = false;
	this->artifactMapLocation = -1;
	this->artifactNameSeed = 0;
	this->artifactInformantStartMinute = 0;
	this->artifactInformantDays = 0;
	this->artifactInformantPrice = 0;
	this->artifactInformantProvinceDefID = -1;
	this->artifactInformantLocationIndex = -1;
	this->artifactInformantDoorOffset = 0;
	this->artifactInformantTavernName.clear();
	this->artifactInformantMet = false;
	this->artifactInformantPriceNamed = false;
	this->artifactMapDungeonName.clear();
	this->artifactNextDungeonName.clear();
	this->artifactNextProvince = -1;
	this->artifactNextLocation = -1;
	this->artifactHeld = false;
	this->artifactHeldStep = 0;
	this->artifactCondition = 0;
	this->artifactCharmDay = -1;
	this->ambushOpponentSpawnID = -1;
	this->ambushFactionRow = -1;
	std::fill(std::begin(this->standardSpellRenamed), std::end(this->standardSpellRenamed), false);
	for (auto &spellName : this->standardSpellNames)
	{
		std::fill(std::begin(spellName), std::end(spellName), '\0');
	}
	std::fill(std::begin(this->customSpellKnown), std::end(this->customSpellKnown), false);
	for (ArenaTypes::SpellData &customSpell : this->customSpells)
	{
		customSpell = ArenaTypes::SpellData();
	}
	SpellCast::learnStartingSpells(*this);
	this->selectedPotionSlot = -1;
	this->primaryAttributes = primaryAttributes;
	this->inventory.clear();
	for (RepairJob &repairJob : this->repairJobs)
	{
		repairJob = RepairJob();
	}
	this->blessing = 0;
	this->blessingWeek = 0;
	this->lastDonation = 0;
	this->donatedAtMinute = 0;
	this->gold = gold;
	this->clearKeyInventory();
	this->quests = QuestBoard();

	this->freePhysicsBody(physicsSystem);
	if (!TryCreatePhysicsCharacters(physicsSystem, isGhostModeActive, &this->physicsCharacter, &this->physicsCharacterVirtual, &this->physicsCharVsCharCollision))
	{
		DebugCrash("Couldn't create player physics collider.");
	}

	this->setPhysicsPositionRelativeToFeet(WorldDouble3::Zero);
	this->setPhysicsVelocity(Double3::Zero);

	this->setCameraFrameFromDirection(CardinalDirection::North3D);
	this->movementType = PlayerMovementType::Default;
	this->groundState = PlayerGroundState();
	this->prevGroundState = PlayerGroundState();
	this->climbingState = PlayerClimbingState();
	this->vehicleState.clear();
	this->movementSoundProgress = 0.0;
}

void Player::freePhysicsBody(JPH::PhysicsSystem &physicsSystem)
{
	if (this->physicsCharacter != nullptr)
	{
		const JPH::BodyID &existingBodyID = this->physicsCharacter->GetBodyID();
		if (!existingBodyID.IsInvalid() && physicsSystem.GetBodyInterface().IsAdded(existingBodyID))
		{
			this->physicsCharacter->RemoveFromPhysicsSystem();
		}

		this->physicsCharacter->Release();
		this->physicsCharacter = nullptr;
	}

	if (this->physicsCharacterVirtual != nullptr)
	{
		this->physicsCharVsCharCollision.Remove(this->physicsCharacterVirtual);
		this->physicsCharacterVirtual->SetCharacterVsCharacterCollision(nullptr);
		this->physicsCharacterVirtual->Release();
		this->physicsCharacterVirtual = nullptr;
	}
}

int Player::getEquippedWeaponInventorySlotIndex() const
{
	const ItemLibrary &itemLibrary = ItemLibrary::getInstance();

	int equippedIndex = -1;
	for (int i = 0; i < this->inventory.getTotalSlotCount(); i++)
	{
		const ItemInstance &itemInst = this->inventory.getSlot(i);
		if (!itemInst.isEquipped)
		{
			continue;
		}

		const ItemDefinition &itemDef = itemLibrary.getDefinition(itemInst.defID);
		if (itemDef.type == ItemType::Weapon)
		{
			equippedIndex = i;
			break;
		}
	}

	return equippedIndex;
}

ItemDefinitionID Player::getEquippedWeaponItemDefID() const
{
	const int inventorySlotIndex = this->getEquippedWeaponInventorySlotIndex();
	if (inventorySlotIndex < 0)
	{
		return -1;
	}

	const ItemInstance &itemInst = this->inventory.getSlot(inventorySlotIndex);
	return itemInst.defID;
}

WeaponAnimationDefinitionID Player::getEquippedWeaponAnimationDefID() const
{
	const int inventorySlotIndex = this->getEquippedWeaponInventorySlotIndex();
	if (inventorySlotIndex < 0)
	{
		return ArenaItemUtils::FistsWeaponID;
	}

	const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
	const ItemInstance &itemInst = this->inventory.getSlot(inventorySlotIndex);
	const ItemDefinition &itemDef = itemLibrary.getDefinition(itemInst.defID);
	DebugAssert(itemDef.type == ItemType::Weapon);
	const WeaponItemDefinition &weaponItemDef = itemDef.weapon;
	return weaponItemDef.weaponAnimDefID;
}

void Player::setWeaponAnimationFromItem(ItemDefinitionID itemDefID)
{
	WeaponAnimationDefinitionID weaponAnimDefID = -1;
	if (itemDefID >= 0)
	{
		const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
		const ItemDefinition &itemDef = itemLibrary.getDefinition(itemDefID);
		DebugAssert(itemDef.type == ItemType::Weapon);
		const WeaponItemDefinition &weaponItemDef = itemDef.weapon;
		weaponAnimDefID = weaponItemDef.weaponAnimDefID;
	}
	
	InitWeaponAnimationInstance(this->weaponAnimInst, weaponAnimDefID);
	this->pendingMeleeHit = false;
}

void Player::addToKeyInventory(int keyID)
{
	DebugAssert(keyID >= 0);

	int insertIndex = -1;
	for (int i = 0; i < static_cast<int>(std::size(this->keyInventory)); i++)
	{
		const int currentKeyID = this->keyInventory[i];
		if (currentKeyID == keyID)
		{
			DebugLogFormat("Already have key %d in key inventory.", keyID);
			return;
		}
		else if (currentKeyID == ArenaItemUtils::InvalidDoorKeyID)
		{
			insertIndex = i;
			break;
		}
	}

	if (insertIndex < 0)
	{
		DebugLogWarningFormat("No room in key inventory for key %d.", keyID);
		return;
	}

	this->keyInventory[insertIndex] = keyID;
}

void Player::removeFromKeyInventory(int keyID)
{
	DebugAssert(keyID >= 0);

	int removeIndex = -1;
	for (int i = 0; i < static_cast<int>(std::size(this->keyInventory)); i++)
	{
		const int currentKeyID = this->keyInventory[i];
		if (currentKeyID == keyID)
		{
			removeIndex = i;
			break;
		}
	}

	if (removeIndex < 0)
	{
		DebugLogWarningFormat("Key %d not found for removal.", keyID);
		return;
	}

	this->keyInventory[removeIndex] = ArenaItemUtils::InvalidDoorKeyID;

	// Shift other keys down.
	for (int i = removeIndex; i < (static_cast<int>(std::size(this->keyInventory)) - 1); i++)
	{
		this->keyInventory[i] = this->keyInventory[i + 1];
	}

	const int lastIndex = static_cast<int>(std::size(this->keyInventory) - 1);
	this->keyInventory[lastIndex] = ArenaItemUtils::InvalidDoorKeyID;
}

bool Player::isIdInKeyInventory(int keyID) const
{
	for (int i = 0; i < static_cast<int>(std::size(this->keyInventory)); i++)
	{
		if (this->keyInventory[i] == keyID)
		{
			return true;
		}
	}

	return false;
}

void Player::clearKeyInventory()
{
	std::fill(std::begin(this->keyInventory), std::end(this->keyInventory), ArenaItemUtils::InvalidDoorKeyID);
}

void Player::setCameraFrameFromAngles(Degrees yaw, Degrees pitch)
{
	this->angleX = yaw;
	this->angleY = pitch;
	MathUtils::populateCoordinateFrameFromAngles(yaw, pitch, &this->forward, &this->right, &this->up);
}

void Player::setCameraFrameFromDirection(const Double3 &forward)
{
	DebugAssert(forward.isNormalized());

	Radians newAngleXRadians = std::atan2(forward.x, forward.z);
	if (newAngleXRadians < 0.0)
	{
		newAngleXRadians += Constants::TwoPi;
	}

	const Radians newAngleYRadians = std::asin(-forward.y);

	const Degrees newAngleXDegrees = MathUtils::radToDeg(newAngleXRadians);
	const Degrees newAngleYDegrees = MathUtils::radToDeg(newAngleYRadians);
	this->setCameraFrameFromAngles(newAngleXDegrees, newAngleYDegrees);
}

void Player::rotateX(Degrees deltaX)
{
	const Degrees oldAngleX = this->angleX;
	Degrees newAngleX = std::fmod(oldAngleX + deltaX, 360.0);
	if (newAngleX < 0.0)
	{
		newAngleX += 360.0;
	}

	if (newAngleX != oldAngleX)
	{
		this->setCameraFrameFromAngles(newAngleX, this->angleY);
	}
}

void Player::rotateY(Degrees deltaY, Degrees pitchLimit)
{
	DebugAssert(pitchLimit >= 0.0);
	DebugAssert(pitchLimit <= 90.0);

	const Degrees oldAngleY = this->angleY;
	const Degrees newAngleY = std::clamp(oldAngleY + deltaY, -pitchLimit, pitchLimit);
	if (newAngleY != oldAngleY)
	{
		this->setCameraFrameFromAngles(this->angleX, newAngleY);
	}
}

void Player::lookAt(const WorldDouble3 &targetPosition)
{
	const Double3 newForward = (targetPosition - this->getEyePosition()).normalized();
	this->setCameraFrameFromDirection(newForward);
}

void Player::setDirectionToHorizon()
{
	this->setCameraFrameFromAngles(this->angleX, 0.0);
}

bool Player::isPhysicsInited() const
{
	return (this->physicsCharacter != nullptr) && (this->physicsCharacterVirtual != nullptr);
}

WorldDouble3 Player::getPhysicsPosition() const
{
	if (!this->isPhysicsInited())
	{
		return WorldDouble3::Zero;
	}

	const JPH::RVec3 physicsPosition = this->physicsCharacter->GetPosition();
	return WorldDouble3(
		static_cast<SNDouble>(physicsPosition.GetX()),
		static_cast<double>(physicsPosition.GetY()),
		static_cast<WEDouble>(physicsPosition.GetZ()));
}

Double3 Player::getPhysicsVelocity() const
{
	if (!this->isPhysicsInited())
	{
		return Double3::Zero;
	}

	const JPH::RVec3 physicsVelocity = this->physicsCharacter->GetLinearVelocity();
	return WorldDouble3(
		static_cast<SNDouble>(physicsVelocity.GetX()),
		static_cast<double>(physicsVelocity.GetY()),
		static_cast<WEDouble>(physicsVelocity.GetZ()));
}

void Player::setPhysicsPosition(const WorldDouble3 &position)
{
	DebugAssert(this->isPhysicsInited());
	const JPH::RVec3 physicsPosition(
		static_cast<float>(position.x),
		static_cast<float>(position.y),
		static_cast<float>(position.z));
	this->physicsCharacter->SetPosition(physicsPosition);
	this->physicsCharacterVirtual->SetPosition(physicsPosition);
}

void Player::setPhysicsPositionRelativeToFeet(const WorldDouble3 &feetPosition)
{
	DebugAssert(this->isPhysicsInited());
	const JPH::Shape *colliderShape = this->physicsCharacter->GetShape();
	const JPH::AABox colliderBBox = colliderShape->GetLocalBounds();
	const float colliderHeight = colliderBBox.GetSize().GetY();
	const WorldDouble3 newPhysicsPosition(
		feetPosition.x,
		feetPosition.y + (static_cast<double>(colliderHeight) * 0.5),
		feetPosition.z);
	this->setPhysicsPosition(newPhysicsPosition);
}

void Player::setPhysicsVelocity(const Double3 &velocity)
{
	DebugAssert(this->isPhysicsInited());
	const JPH::RVec3 physicsVelocity(
		static_cast<float>(velocity.x),
		static_cast<float>(velocity.y),
		static_cast<float>(velocity.z));
	this->physicsCharacter->SetLinearVelocity(physicsVelocity);
	this->physicsCharacterVirtual->SetLinearVelocity(physicsVelocity);
}

void Player::setPhysicsVelocityY(double velocityY)
{
	const Double3 currentVelocity = this->getPhysicsVelocity();
	this->setPhysicsVelocity(Double3(currentVelocity.x, velocityY, currentVelocity.z));
}

WorldDouble3 Player::getEyePosition() const
{
	const WorldDouble3 physicsPosition = this->getPhysicsPosition();
	const double topOfHeadY = physicsPosition.y + (PlayerConstants::TOP_OF_HEAD_HEIGHT * 0.50);
	return WorldDouble3(physicsPosition.x, topOfHeadY - PlayerConstants::EYE_TO_TOP_OF_HEAD_DISTANCE, physicsPosition.z);
}

CoordDouble3 Player::getEyeCoord() const
{
	const WorldDouble3 eyePosition = this->getEyePosition();
	return VoxelUtils::worldPointToCoord(eyePosition);
}

WorldDouble3 Player::getFeetPosition() const
{
	const WorldDouble3 physicsPosition = this->getPhysicsPosition();
	return WorldDouble3(physicsPosition.x, physicsPosition.y - (PlayerConstants::TOP_OF_HEAD_HEIGHT * 0.50), physicsPosition.z);
}

Double3 Player::getGroundDirection() const
{
	const Radians angleXRadians = MathUtils::degToRad(this->angleX);
	const double sineYaw = std::sin(angleXRadians);
	const double cosineYaw = std::cos(angleXRadians);
	return Double3(sineYaw, 0.0, cosineYaw).normalized();
}

Double2 Player::getGroundDirectionXZ() const
{
	const Double3 groundDir = this->getGroundDirection();
	return groundDir.getXZ();
}

double Player::getJumpMagnitude() const
{
	// controls.rs:594 / ArenaPlayerUtils: Acrobat (class 9) gets enhanced jump, scaled with Strength.
	const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(this->charClassDefID);
	const double classScale = (charClassDef.originalClassIndex == 9) ? 1.45 : 1.0;
	const double strengthScale = std::clamp(0.85 + (static_cast<double>(this->getAttributeCurrent(0)) / 250.0), 0.85, 1.25);
	return PlayerConstants::JUMP_SPEED * classScale * strengthScale;
}

int Player::getAttributeCurrent(int attributeIndex) const
{
	const Span<const PrimaryAttribute> attributes = this->primaryAttributes.getView();
	if ((attributeIndex < 0) || (attributeIndex >= attributes.getCount()))
	{
		return 1;
	}

	int value = attributes[attributeIndex].maxValue;
	if ((attributeIndex >= 0) && (attributeIndex < PrimaryAttributes::COUNT))
	{
		value += this->effectsState.attributeBonus[attributeIndex];
		value += this->effectsState.gearAttributeBonus[attributeIndex];
		value -= this->effectsState.diseaseAttributePenalty[attributeIndex];
		if (this->effectsState.isCursed() && ((attributeIndex == 1) || (attributeIndex == 2) || (attributeIndex == 6) || (attributeIndex == 7)))
		{
			value -= this->effectsState.cursePenalty;
		}
	}

	return std::clamp(value, 1, 100);
}

void Player::setGearEnchantmentEquipped(ItemInstance &item, const ItemDefinition &itemDef, bool equipped)
{
	int attribute = -1;
	int gainMax = 10;
	switch (itemDef.type)
	{
	case ItemType::Weapon:
		attribute = itemDef.weapon.enchantAttribute;
		break;
	case ItemType::Armor:
		attribute = itemDef.armor.enchantAttribute;
		break;
	case ItemType::Shield:
		attribute = itemDef.shield.enchantAttribute;
		break;
	case ItemType::Accessory:
		attribute = itemDef.accessory.attributeID;
		if ((itemDef.accessory.typeID >= 0) && (itemDef.accessory.typeID < static_cast<int>(std::size(BinaryAssetLibrary::getInstance().getExeData().equipment.enhancementItemAttributeGains))))
		{
			gainMax = BinaryAssetLibrary::getInstance().getExeData().equipment.enhancementItemAttributeGains[itemDef.accessory.typeID];
		}
		break;
	default:
		break;
	}

	if ((attribute < 0) || (attribute >= PrimaryAttributes::COUNT))
	{
		if (!equipped)
		{
			item.enchantmentBonusApplied = 0;
		}
		return;
	}

	if (equipped)
	{
		if (item.enchantmentBonusApplied != 0)
		{
			return;
		}

		const int gain = std::min(gainMax, 100 - this->getAttributeCurrent(attribute));
		if (gain <= 0)
		{
			return;
		}

		this->effectsState.gearAttributeBonus[attribute] += gain;
		item.enchantmentBonusApplied = gain;
		return;
	}

	if (item.enchantmentBonusApplied != 0)
	{
		this->effectsState.gearAttributeBonus[attribute] -= item.enchantmentBonusApplied;
		item.enchantmentBonusApplied = 0;
	}
}

std::string Player::getSpellDisplayName(int spellIndex) const
{
	const std::array<char, 33> *stored = nullptr;
	if ((spellIndex >= StandardSpellCount) && (spellIndex < (StandardSpellCount + CustomSpellCount)))
	{
		stored = &this->customSpells[spellIndex - StandardSpellCount].name;
	}
	else if ((spellIndex >= 0) && (spellIndex < StandardSpellCount) && this->standardSpellRenamed[spellIndex])
	{
		stored = nullptr;
		const char *renamed = this->standardSpellNames[spellIndex];
		return std::string(renamed, std::find(renamed, renamed + 33, '\0'));
	}
	else if ((spellIndex >= 0) && (spellIndex < StandardSpellCount))
	{
		stored = &BinaryAssetLibrary::getInstance().getStandardSpells()[spellIndex].name;
	}

	if (stored == nullptr)
	{
		return std::string();
	}

	const auto end = std::find(stored->begin(), stored->end(), '\0');
	return std::string(stored->begin(), end);
}

void Player::setSpellDisplayName(int spellIndex, const std::string &name)
{
	char *destination = nullptr;
	int limit = 0;
	if ((spellIndex >= StandardSpellCount) && (spellIndex < (StandardSpellCount + CustomSpellCount)))
	{
		destination = this->customSpells[spellIndex - StandardSpellCount].name.data();
		limit = static_cast<int>(this->customSpells[spellIndex - StandardSpellCount].name.size());
	}
	else if ((spellIndex >= 0) && (spellIndex < StandardSpellCount))
	{
		this->standardSpellRenamed[spellIndex] = true;
		destination = this->standardSpellNames[spellIndex];
		limit = static_cast<int>(std::size(this->standardSpellNames[spellIndex]));
	}

	if (destination == nullptr)
	{
		return;
	}

	std::fill(destination, destination + limit, '\0');
	const int count = std::min(static_cast<int>(name.size()), limit - 1);
	for (int i = 0; i < count; i++)
	{
		destination[i] = name[i];
	}
}

int Player::getBlessing(uint32_t nowMinute) const
{
	return (this->blessingWeek == (nowMinute / 10080)) ? this->blessing : 0;
}

void Player::addBlessing(int amount, uint32_t nowMinute)
{
	const uint32_t week = nowMinute / 10080;
	if (this->blessingWeek != week)
	{
		this->blessing = 0;
		this->blessingWeek = week;
	}

	this->blessing = static_cast<uint16_t>(this->blessing + amount);
}

double Player::getMaxMoveSpeed() const
{
	if (this->groundState.isSwimming)
	{
		if (this->vehicleState.isInVehicle())
		{
			return PlayerConstants::SWIMMING_VEHICLE_MOVE_SPEED;
		}
		else
		{
			const CharacterRaceDefinition &raceDef = CharacterRaceLibrary::getInstance().getDefinition(this->raceDefID);
			return raceDef.swimmingMoveSpeed;
		}
	}

	const int speedAttribute = this->getAttributeCurrent(4);
	const int speedAttributeAs256 = ArenaStatUtils::scale100To256(speedAttribute);

	// 1194:4D99 (loot_window.rs): LOAD = 0 up to 1.5 * STR; above 1.5 * STR scales (excess / (0.75 * STR)) * 256.
	const double currentWeight = this->inventory.getWeight();
	const int strengthAttribute = this->getAttributeCurrent(0);
	const double freeWeightLimit = static_cast<double>(strengthAttribute) * 1.5;
	int encumbranceMod = 0;
	if ((currentWeight > freeWeightLimit) && (freeWeightLimit > 0.0))
	{
		const double excess = currentWeight - freeWeightLimit;
		const double loadScale = excess / (freeWeightLimit * 0.5);
		encumbranceMod = std::clamp(static_cast<int>(std::round(loadScale * 256.0)), 0, 256);
	}

	const int arenaUnitsPerFrame = ArenaPlayerUtils::getBaseSpeed(speedAttributeAs256, encumbranceMod);
	const int arenaUnitsPerSecond = arenaUnitsPerFrame * ArenaRenderUtils::FRAMES_PER_SECOND;
	const double voxelsPerSecond = static_cast<double>(arenaUnitsPerSecond) / MIFUtils::ARENA_UNITS;

	constexpr double modernSpeedMultiplier = 2.0; // Added this due to modern physics/friction not being identical to classic.
	return voxelsPerSecond * modernSpeedMultiplier;
}

bool Player::canMoveAndTurn() const
{
	return !this->effectsState.isParalyzed();
}

bool Player::isMoving() const
{
	const JPH::RVec3 physicsVelocity = this->physicsCharacter->GetLinearVelocity();
	return physicsVelocity.LengthSq() >= ConstantsF::Epsilon;
}

void Player::accelerate(const Double3 &direction, double magnitude, double dt)
{
	DebugAssert(dt >= 0.0);
	DebugAssert(magnitude >= 0.0);
	DebugAssert(std::isfinite(magnitude));
	DebugAssert(direction.isNormalized());

	const Double2 directionXZ = Double2(direction.x, direction.z).normalized();
	const Double2 forwardXZ = this->getGroundDirectionXZ();
	const bool isAccelerationForward = directionXZ.dot(forwardXZ) >= 0.90;
	const bool isPushingEnoughToClimb = magnitude >= 1.0;

	if (this->movementType == PlayerMovementType::Default)
	{
		const Double3 oldVelocity = this->getPhysicsVelocity();
		Double3 newVelocity = oldVelocity + (direction * (magnitude * dt));
		if (!std::isfinite(newVelocity.length()))
		{
			return;
		}

		const double moveSpeed = this->getMaxMoveSpeed();
		const double clampedSpeed = moveSpeed * PlayerConstants::CLAMPED_MOVE_SPEED_PERCENT;
		Double2 newVelocityXZ = newVelocity.getXZ();
		if (newVelocityXZ.length() > clampedSpeed)
		{
			newVelocityXZ = newVelocityXZ.normalized() * clampedSpeed;
		}

		newVelocity.x = newVelocityXZ.x;
		newVelocity.z = newVelocityXZ.y;
		if (newVelocity.length() < Constants::Epsilon)
		{
			newVelocity = Double3::Zero;
		}

		this->climbingState.isAccelerationValidForClimbing = this->groundState.onGround && !this->vehicleState.isInVehicle() && isAccelerationForward && isPushingEnoughToClimb;

		this->setPhysicsVelocity(newVelocity);
	}
	else if (this->movementType == PlayerMovementType::Climbing)
	{
		this->climbingState.isAccelerationValidForClimbing = isAccelerationForward && isPushingEnoughToClimb;
	}
	else
	{
		DebugNotImplemented();
	}
}

void Player::accelerateInstant(const Double3 &direction, double magnitude)
{
	DebugAssert(direction.isNormalized());
	DebugAssert(magnitude >= 0.0);

	const Double3 oldVelocity = this->getPhysicsVelocity();
	const Double3 newVelocity = oldVelocity + (direction * magnitude);
	if (!std::isfinite(newVelocity.length()))
	{
		return;
	}

	this->setPhysicsVelocity(newVelocity);
}

void Player::setGhostModeActive(bool active, JPH::PhysicsSystem &physicsSystem)
{
	JPH::ObjectLayer objectLayer;
	if (active)
	{
		objectLayer = GHOST_MODE_LAYER;
	}
	else
	{
		objectLayer = DEFAULT_PLAYER_LAYER;
	}

	JPH::BodyInterface &bodyInterface = physicsSystem.GetBodyInterface();
	bodyInterface.SetObjectLayer(this->physicsCharacter->GetBodyID(), objectLayer);

	// Prevent leftover momentum.
	this->setPhysicsVelocity(Double3::Zero);
}

bool Player::isHealthCriticallyLow() const
{
	// 2686:0158 (status.rs:172): critically hurt at <= 10% max HP.
	const double healthPercent = std::clamp(this->currentHealth / this->maxHealth, 0.0, 1.0);
	return healthPercent <= 0.10;
}

bool Player::canRestUntilHealed() const
{
	const bool needsHealth = this->currentHealth < this->maxHealth;

	constexpr double lostStaminaBias = 1.0; // Slight bias due to natural stamina loss over time.
	const bool needsStamina = this->currentStamina < (this->maxStamina - lostStaminaBias);

	const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(this->charClassDefID);
	const bool needsSpellPoints = charClassDef.canRecoverSpellPoints && (this->currentSpellPoints < this->maxSpellPoints);

	return needsHealth || needsStamina || needsSpellPoints;
}

void Player::applyRestHealing(int restFactor, int tavernRoomType, const ExeData &exeData)
{
	// 2901:026E (rest.rs): each drained attribute recovers toward base by endurance / 10 per hour.
	const int currentEndurance = this->getAttributeCurrent(5);
	const int attrRecovery = (currentEndurance * restFactor) / 10;
	if (attrRecovery > 0)
	{
		for (int i = 0; i < PrimaryAttributes::COUNT; i++)
		{
			if (this->effectsState.attributeBonus[i] < 0)
			{
				this->effectsState.attributeBonus[i] = std::min(this->effectsState.attributeBonus[i] + attrRecovery, 0);
			}
			if (this->effectsState.diseaseAttributePenalty[i] > 0)
			{
				this->effectsState.diseaseAttributePenalty[i] = std::max(this->effectsState.diseaseAttributePenalty[i] - attrRecovery, 0);
			}
		}
	}

	// Health recovery
	const int bonusHealing = ArenaPlayerUtils::calculateEnduranceDerivedBonuses(this->primaryAttributes.endurance.maxValue).healMod;

	const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(this->charClassDefID);
	const int healingMultiplier = (bonusHealing * 5) + 60 + charClassDef.restHealingBonus;
	int healAmount = (static_cast<int>(this->maxHealth) * restFactor * healingMultiplier) / 1000;

	// 2901:026E (rest.rs:240-245): Barbarian (class 0x0F) adds positive healMod per hour during rest.
	const int barbarianBonus = ((charClassDef.originalClassIndex == 0x0F) && (bonusHealing > 0)) ? (bonusHealing * restFactor) : 0;

	const Span<const int8_t> tavernRoomHealModifiers = exeData.services.tavernRoomHealModifiers;
	const int roomModifier = tavernRoomHealModifiers[tavernRoomType];
	const int roomRestHealAmount = roomModifier * restFactor;
	healAmount += roomRestHealAmount + barbarianBonus;
	healAmount = std::max(healAmount, 1);
	this->currentHealth = std::min(this->currentHealth + healAmount, this->maxHealth);

	// Stamina recovery
	const int staminaCap = ArenaPlayerUtils::calculateMaxStamina(this->primaryAttributes.strength.maxValue, this->primaryAttributes.endurance.maxValue);
	const int staminaGainMultiplier = (bonusHealing * 5) + 70;
	const int staminaGainAmount256 = ((ArenaStatUtils::scale100To256(staminaCap) << 6) * restFactor) / 1000;
	const int staminaGainAmount = ArenaStatUtils::scale256To100((staminaGainAmount256 * staminaGainMultiplier) >> 6);
	this->currentStamina = std::min(this->currentStamina + staminaGainAmount, this->maxStamina);

	// Spell points recovery
	if (charClassDef.canRecoverSpellPoints && (this->currentSpellPoints < this->maxSpellPoints))
	{
		const int spellPointsGainAmount = (static_cast<int>(this->maxSpellPoints) * restFactor) >> 3;
		this->currentSpellPoints = std::min(this->currentSpellPoints + spellPointsGainAmount, this->maxSpellPoints);
	}

	if (this->effectsState.drunkPercent > 0.0)
	{
		constexpr double drunkPercentLossPerRestTick = 0.05; // Arbitrary
		this->effectsState.drunkPercent = std::max(this->effectsState.drunkPercent - drunkPercentLossPerRestTick, 0.0);
	}
}

void Player::updateGroundState(double dt, Game &game, const JPH::PhysicsSystem &physicsSystem)
{
	PlayerGroundState newGroundState;

	if (this->physicsCharacter->IsSupported())
	{
		const JPH::Vec3 groundNormal = this->physicsCharacter->GetGroundNormal();
		const JPH::Vec3 upVector = JPH::Vec3::sAxisY();
		const bool isOnFlatGround = groundNormal.Dot(upVector) >= 0.95f;
		if (isOnFlatGround)
		{
			const JPH::BodyID groundBodyID = this->physicsCharacter->GetGroundBodyID();
			if (!groundBodyID.IsInvalid())
			{
				const JPH::BodyLockInterface &bodyInterface = physicsSystem.GetBodyLockInterface();
				const JPH::BodyLockRead groundBodyLock(bodyInterface, groundBodyID);
				if (groundBodyLock.Succeeded())
				{
					const JPH::Body &groundBody = groundBodyLock.GetBody();
					newGroundState.onGround = !groundBody.IsSensor();
				}
			}
		}
	}

	if (newGroundState.onGround)
	{
		newGroundState.secondsSinceOnGround = 0.0;
	}
	else
	{
		newGroundState.secondsSinceOnGround = this->groundState.secondsSinceOnGround + dt;
	}

	newGroundState.recentlyOnGround = newGroundState.secondsSinceOnGround <= PlayerConstants::MAX_SECONDS_SINCE_ON_GROUND;

	const double ceilingScale = game.gameState.getActiveCeilingScale();
	const WorldDouble3 playerFeetPosition = this->getFeetPosition();
	const CoordDouble3 playerFeetCoord = VoxelUtils::worldPointToCoord(playerFeetPosition);
	const CoordInt3 playerFeetVoxelCoord(playerFeetCoord.chunk, VoxelUtils::pointToVoxel(playerFeetCoord.point, ceilingScale));
	const VoxelInt3 playerFeetVoxel = playerFeetVoxelCoord.voxel;
	const JPH::RVec3 physicsVelocity = this->physicsCharacter->GetLinearVelocity();

	const VoxelChunkManager &voxelChunkManager = game.sceneManager.voxelChunkManager;
	const VoxelChunk *voxelChunk = voxelChunkManager.findChunkAtPosition(playerFeetVoxelCoord.chunk);
	if (voxelChunk != nullptr)
	{
		if (voxelChunk->isValidVoxel(playerFeetVoxel.x, playerFeetVoxel.y, playerFeetVoxel.z))
		{
			const VoxelShapeDefID shapeDefID = voxelChunk->shapeDefIDs.get(playerFeetVoxel.x, playerFeetVoxel.y, playerFeetVoxel.z);
			const VoxelShapeDefinition &shapeDef = voxelChunk->shapeDefs[shapeDefID];
			newGroundState.onRaisedPlatform = newGroundState.onGround && shapeDef.isElevatedPlatform;
		}

		const VoxelInt3 clampedPlayerFeetVoxel(playerFeetVoxel.x, std::max(playerFeetVoxel.y, 0), playerFeetVoxel.z);
		VoxelChasmDefID chasmDefID;
		if (voxelChunk->tryGetChasmDefID(playerFeetVoxel.x, clampedPlayerFeetVoxel.y, playerFeetVoxel.z, &chasmDefID))
		{
			const VoxelChasmDefinition &chasmDef = voxelChunkManager.getChasmDef(chasmDefID);
			const VoxelShapeDefID chasmFloorShapeDefID = voxelChunk->shapeDefIDs.get(playerFeetVoxel.x, clampedPlayerFeetVoxel.y, playerFeetVoxel.z);
			const VoxelShapeDefinition &chasmFloorShapeDef = voxelChunk->shapeDefs[chasmFloorShapeDefID];
			DebugAssert(chasmFloorShapeDef.type == VoxelShapeType::Box);
			const double chasmFloorShapeYPos = chasmFloorShapeDef.box.yOffset + chasmFloorShapeDef.box.height;
			const double chasmBottomY = static_cast<double>(clampedPlayerFeetVoxel.y) + MeshUtils::getScaledVertexY(chasmFloorShapeYPos, chasmFloorShapeDef.scaleType, ceilingScale);
			const double chasmTopY = static_cast<double>(clampedPlayerFeetVoxel.y + 1) * ceilingScale;
			const double chasmMiddleY = chasmBottomY + ((chasmTopY - chasmBottomY) * 0.50);
			const double chasmLowerPortionY = chasmBottomY + ((chasmMiddleY - chasmBottomY) * 0.50);
			const bool areFeetInChasm = playerFeetPosition.y <= chasmMiddleY; // Arbitrary "deep enough"
			const bool areFeetInWater = (playerFeetPosition.y <= chasmLowerPortionY) && chasmDef.allowsSwimming;

			newGroundState.isSwimming = !this->vehicleState.isInVehicle() && newGroundState.recentlyOnGround && chasmDef.allowsSwimming && areFeetInWater;
			newGroundState.hasSplashedInChasm = this->groundState.hasSplashedInChasm;
			newGroundState.isFeetInsideChasm = areFeetInChasm;
		}
	}

	newGroundState.canJump = newGroundState.onGround && (!newGroundState.isSwimming || this->vehicleState.isInVehicle());

	this->prevGroundState = this->groundState;
	this->groundState = newGroundState;
}

void Player::prePhysicsStep(double dt, Game &game)
{
	if (game.options.getMisc_GhostMode())
	{
		return;
	}

	if (this->effectsState.isLevitating())
	{
		// 0000:F9C4 skips the fall while levitating. Horizontal movement is unchanged.
		Double3 velocity = this->getPhysicsVelocity();
		velocity.y = 0.0;
		this->setPhysicsVelocity(velocity);
	}
	else if (this->movementType == PlayerMovementType::Default && !this->groundState.onGround)
	{
		// Apply gravity to Character as gravity factor is 0 when with CharacterVirtual.
		this->accelerate(-Double3::UnitY, Physics::GRAVITY, dt);
	}

	if (this->groundState.onGround && !game.canPlayerMoveAndTurn())
	{
		// Prevent leftover velocity.
		this->setPhysicsVelocity(Double3::Zero);
	}

	// Auto step-up onto walkable raised platforms / niches / stairsteps without requiring a jump.
	if ((this->movementType == PlayerMovementType::Default) &&
		!this->effectsState.isLevitating() &&
		this->groundState.recentlyOnGround &&
		!this->groundState.isSwimming &&
		!this->vehicleState.isInVehicle() &&
		game.canPlayerMoveAndTurn())
	{
		Double3 velocity = this->getPhysicsVelocity();
		const Double2 velocityXZ = velocity.getXZ();
		const double speedXZ = velocityXZ.length();
		if ((speedXZ > 0.05) && (velocity.y <= 0.15))
		{
			const GameState &gameState = game.gameState;
			const double ceilingScale = gameState.getActiveCeilingScale();
			const MapType activeMapType = gameState.getActiveMapType();
			const VoxelChunkManager &voxelChunkManager = game.sceneManager.voxelChunkManager;
			const CollisionChunkManager &collisionChunkManager = game.sceneManager.collisionChunkManager;

			const WorldDouble3 feetPosition = this->getFeetPosition();
			const double feetY = feetPosition.y;
			const double maxAutoStepHeight = std::max(0.55, 0.50 * ceilingScale);
			const Double2 moveDirXZ = velocityXZ / speedXZ;
			const Double2 perpXZ(-moveDirXZ.y, moveDirXZ.x);
			const double probeDist = PlayerConstants::COLLIDER_RADIUS + std::max(speedXZ * dt, 0.06);

			const Double2 probePointsXZ[3] =
			{
				Double2(feetPosition.x, feetPosition.z) + (moveDirXZ * probeDist),
				Double2(feetPosition.x, feetPosition.z) + (moveDirXZ * probeDist) + (perpXZ * 0.06),
				Double2(feetPosition.x, feetPosition.z) + (moveDirXZ * probeDist) - (perpXZ * 0.06)
			};

			auto isHeadClearAt = [&collisionChunkManager, ceilingScale, activeMapType](double worldX, double worldZ, double candidateFeetY) -> bool
			{
				const double headTopY = candidateFeetY + PlayerConstants::TOP_OF_HEAD_HEIGHT;
				const WorldInt3 headWorldVoxel = VoxelUtils::pointToVoxel(WorldDouble3(worldX, headTopY, worldZ), ceilingScale);
				const CoordInt3 headVoxelCoord = VoxelUtils::worldVoxelToCoord(headWorldVoxel);
				const CollisionChunk *collisionChunk = collisionChunkManager.findChunkAtPosition(headVoxelCoord.chunk);
				if (collisionChunk == nullptr)
				{
					return false;
				}

				if (headVoxelCoord.voxel.y >= 2)
				{
					if (!collisionChunk->isValidVoxel(headVoxelCoord.voxel.x, headVoxelCoord.voxel.y, headVoxelCoord.voxel.z))
					{
						return activeMapType != MapType::Interior;
					}

					if (collisionChunk->enabledColliders.get(headVoxelCoord.voxel.x, headVoxelCoord.voxel.y, headVoxelCoord.voxel.z))
					{
						return false;
					}
				}

				if ((activeMapType == MapType::Interior) && (headTopY > (2.0 * ceilingScale) - 0.01))
				{
					if (collisionChunk->isValidVoxel(headVoxelCoord.voxel.x, 2, headVoxelCoord.voxel.z) &&
						collisionChunk->enabledColliders.get(headVoxelCoord.voxel.x, 2, headVoxelCoord.voxel.z))
					{
						return false;
					}
				}

				return true;
			};

			double chosenTargetFeetY = -1.0;
			for (int probeIdx = 0; probeIdx < 3; probeIdx++)
			{
				const Double2 probeXZ = probePointsXZ[probeIdx];
				const CoordDouble2 probeCoordXZ = VoxelUtils::worldPointToCoord(probeXZ);
				const VoxelChunk *voxelChunk = voxelChunkManager.findChunkAtPosition(probeCoordXZ.chunk);
				if (voxelChunk == nullptr)
				{
					continue;
				}

				const VoxelInt2 probeVoxelXZ = VoxelUtils::pointToVoxel(probeCoordXZ.point);
				if (!voxelChunk->isValidVoxel(probeVoxelXZ.x, 1, probeVoxelXZ.y))
				{
					continue;
				}

				const VoxelShapeDefID shapeDefID = voxelChunk->shapeDefIDs.get(probeVoxelXZ.x, 1, probeVoxelXZ.y);
				const VoxelShapeDefinition &shapeDef = voxelChunk->shapeDefs[shapeDefID];
				if (!shapeDef.isElevatedPlatform || (shapeDef.type != VoxelShapeType::Box))
				{
					continue;
				}

				const VoxelBoxShapeDefinition &boxShape = shapeDef.box;
				const double boxBottomY = ceilingScale + MeshUtils::getScaledVertexY(boxShape.yOffset, shapeDef.scaleType, ceilingScale);
				const double boxTopY = ceilingScale + MeshUtils::getScaledVertexY(boxShape.yOffset + boxShape.height, shapeDef.scaleType, ceilingScale);
				const double rise = boxTopY - feetY;
				if ((boxBottomY > (feetY + 0.15)) || (rise <= 0.005) || (rise > maxAutoStepHeight))
				{
					continue;
				}

				const double candidateFeetY = boxTopY + 0.01;
				if (isHeadClearAt(feetPosition.x, feetPosition.z, candidateFeetY) &&
					isHeadClearAt(probeXZ.x, probeXZ.y, candidateFeetY))
				{
					chosenTargetFeetY = candidateFeetY;
					break;
				}
			}

			if (chosenTargetFeetY > feetY)
			{
				this->setPhysicsPositionRelativeToFeet(WorldDouble3(feetPosition.x, chosenTargetFeetY, feetPosition.z));
				if (velocity.y < 0.0)
				{
					velocity.y = 0.0;
					this->setPhysicsVelocity(velocity);
				}
				this->groundState.onGround = true;
				this->groundState.recentlyOnGround = true;
			}
		}
	}

	// @todo: disabling ExtendedUpdate() fixes the "drift" on level start, not sure if we'll ever need
	// CharacterVirtual. Keeping around until stairstepping is figured out.
	/*const JPH::PhysicsSystem &physicsSystem = game.physicsSystem;
	const JPH::Vec3Arg physicsGravity = -this->physicsCharacter->GetUp() * physicsSystem.GetGravity().Length();
	JPH::CharacterVirtual::ExtendedUpdateSettings extendedUpdateSettings; // @todo: for stepping up/down stairs
	const JPH::BroadPhaseLayerFilter &broadPhaseLayerFilter = physicsSystem.GetDefaultBroadPhaseLayerFilter(PhysicsLayers::MOVING);
	const JPH::ObjectLayerFilter &objectLayerFilter = physicsSystem.GetDefaultLayerFilter(PhysicsLayers::MOVING);
	const JPH::BodyFilter bodyFilter; // Nothing
	const JPH::ShapeFilter shapeFilter; // Nothing

	// Update + stick to floor + walk stairs
	// @todo pretty sure CharacterVirtual is contributing to all the ghost collisions, probably need to configure this better
	this->physicsCharacterVirtual->ExtendedUpdate(
		static_cast<float>(dt),
		physicsGravity,
		extendedUpdateSettings,
		broadPhaseLayerFilter,
		objectLayerFilter,
		bodyFilter,
		shapeFilter,
		*game.physicsTempAllocator);*/
}

void Player::postPhysicsStep(double dt, Game &game)
{
	constexpr float maxSeparationDistance = 1e-5f;
	this->physicsCharacter->PostSimulation(maxSeparationDistance);
	const Double3 physicsVelocity = this->getPhysicsVelocity();

	const JPH::PhysicsSystem &physicsSystem = game.physicsSystem;
	this->updateGroundState(dt, game, physicsSystem);

	EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	AudioManager &audioManager = game.audioManager;
	const GameState &gameState = game.gameState;
	const double ceilingScale = gameState.getActiveCeilingScale();
	const MapType activeMapType = gameState.getActiveMapType();
	const MusicLibrary &musicLibrary = MusicLibrary::getInstance();

	if (this->groundState.isSwimming)
	{
		if (!this->groundState.hasSplashedInChasm)
		{
			this->groundState.hasSplashedInChasm = true;
			audioManager.playSoundOneShot(ArenaSoundName::Splash);

			if (activeMapType != MapType::Interior)
			{
				const MusicDefinition *swimmingMusicDef = musicLibrary.getRandomMusicDefinition(MusicType::Swimming, game.random);
				audioManager.setMusic(swimmingMusicDef);
			}

			entityChunkManager.setVehicleSideViewEnabled(true);
		}
	}
	else
	{
		if (!this->groundState.isFeetInsideChasm)
		{
			this->groundState.hasSplashedInChasm = false;
		}

		if (this->prevGroundState.isSwimming)
		{
			if (activeMapType != MapType::Interior)
			{
				const MusicDefinition *exteriorMusicDef = MusicUtils::getExteriorMusicDefinition(gameState.getWeatherDefinition(), gameState.getClock(), game.random);
				audioManager.setMusic(exteriorMusicDef);
			}

			entityChunkManager.setVehicleSideViewEnabled(false);
		}
	}

	const bool isMovementSoundAccumulating = (this->movementType != PlayerMovementType::Climbing) && !this->effectsState.isLevitating() && this->groundState.recentlyOnGround && this->isMoving();
	if (isMovementSoundAccumulating)
	{
		const Double2 physicsVelocityXZ = physicsVelocity.getXZ();

		const double clampedMoveSpeed = this->getMaxMoveSpeed() * PlayerConstants::CLAMPED_MOVE_SPEED_PERCENT;
		const double movementSoundAccumulationRate = physicsVelocityXZ.length() / clampedMoveSpeed; // ~2 steps/second

		constexpr double maxMovementSoundProgress = 1.0;
		constexpr double leftStepSoundProgress = maxMovementSoundProgress / 2.0;
		constexpr double rightStepSoundProgress = maxMovementSoundProgress;
		const double prevMovementSoundProgress = this->movementSoundProgress;
		this->movementSoundProgress = std::min(this->movementSoundProgress + (movementSoundAccumulationRate * dt), maxMovementSoundProgress);

		const bool isLeftStepReady = (prevMovementSoundProgress < leftStepSoundProgress) && (this->movementSoundProgress >= leftStepSoundProgress);
		const bool isRightStepReady = (prevMovementSoundProgress < rightStepSoundProgress) && (this->movementSoundProgress >= rightStepSoundProgress);

		if (isLeftStepReady || isRightStepReady)
		{
			// Always left step sound in original game
			constexpr const char *movementSoundNames[] =
			{
				nullptr, // Exterior (no sound)
				ArenaSoundName::DirtLeft, // Interior
				ArenaSoundName::MudLeft, // Exterior rain
				ArenaSoundName::SnowLeft, // Exterior snow
				ArenaSoundName::Swim // Swimming
			};

			int movementSoundNameIndex = 0;
			if (this->groundState.isSwimming)
			{
				// 0000:FD77 (steps.rs): skip every other stroke while in a boat/vehicle on water.
				if (!this->vehicleState.isInVehicle() || isRightStepReady)
				{
					movementSoundNameIndex = 4;
				}
			}
			else if (activeMapType == MapType::Interior)
			{
				movementSoundNameIndex = 1;
			}
			else
			{
				const WeatherType weatherType = gameState.getWeatherDefinition().type;
				if (weatherType == WeatherType::Rain)
				{
					movementSoundNameIndex = 2;
				}
				else if (weatherType == WeatherType::Snow)
				{
					movementSoundNameIndex = 3;
				}
			}

			DebugAssertIndex(movementSoundNames, movementSoundNameIndex);
			const char *movementSoundName = movementSoundNames[movementSoundNameIndex];
			if (!String::isNullOrEmpty(movementSoundName))
			{
				audioManager.playSoundOneShot(movementSoundName);
			}
		}

		const bool shouldResetMovementSoundProgress = isRightStepReady;
		if (shouldResetMovementSoundProgress)
		{
			this->movementSoundProgress = std::fmod(this->movementSoundProgress, maxMovementSoundProgress);
		}
	}
	else
	{
		this->movementSoundProgress = 0.0;
	}

	const WorldDouble3 feetPosition = this->getFeetPosition();
	const CoordDouble3 feetCoord = VoxelUtils::worldPointToCoord(feetPosition);
	if (this->movementType == PlayerMovementType::Default)
	{
		const double isSlowEnoughToStartClimbing = physicsVelocity.length() < 0.01;
		if (!isSlowEnoughToStartClimbing)
		{
			this->climbingState.isAccelerationValidForClimbing = false;
		}

		if (this->climbingState.isAccelerationValidForClimbing)
		{
			const VoxelInt3 feetVoxel = VoxelUtils::pointToVoxel(feetCoord.point, ceilingScale);
			const bool feetInChasmVoxel = feetVoxel.y <= 0; // Dry chasms might be -1

			const bool canAccumulateStartClimbing = this->groundState.onGround && feetInChasmVoxel;
			if (canAccumulateStartClimbing)
			{
				constexpr double startClimbingAccumulationRate = 20.0;
				this->climbingState.shouldStartPercent += startClimbingAccumulationRate * dt;

				if (this->climbingState.shouldStartPercent >= 1.0)
				{
					this->movementType = PlayerMovementType::Climbing;
					this->climbingState.shouldStartPercent = 0.0;
				}
			}
		}
		else
		{
			this->climbingState.shouldStartPercent = 0.0;
		}
	}
	else if (this->movementType == PlayerMovementType::Climbing)
	{
		Double3 newVelocity = Double3::Zero;

		if (this->climbingState.isAccelerationValidForClimbing)
		{
			const VoxelChunkManager &voxelChunkManager = game.sceneManager.voxelChunkManager;
			const CollisionChunkManager &collisionChunkManager = game.sceneManager.collisionChunkManager;
			const Double3 groundDirection = this->getGroundDirection();
			double climbingFeetTargetY = ceilingScale;

			// If there's a raised platform close by, set its top as the target. Assume they only exist in Y=1.
			constexpr double raisedPlatformGatherDistance = PlayerConstants::CLIMBING_RAISED_PLATFORM_GATHER_DISTANCE;
			constexpr Double3 raisedPlatformGatherDistanceVector(raisedPlatformGatherDistance, 0.0, raisedPlatformGatherDistance);
			const WorldDouble3 raisedPlatformGatherMin = feetPosition - raisedPlatformGatherDistanceVector;
			const WorldDouble3 raisedPlatformGatherMax = raisedPlatformGatherMin + (raisedPlatformGatherDistanceVector * 2.0);
			const WorldInt3 raisedPlatformGatherWorldVoxelMin = VoxelUtils::pointToVoxel(raisedPlatformGatherMin, ceilingScale);
			const WorldInt3 raisedPlatformGatherWorldVoxelMax = VoxelUtils::pointToVoxel(raisedPlatformGatherMax, ceilingScale);
			for (WEInt gatherWorldVoxelZ = raisedPlatformGatherWorldVoxelMin.z; gatherWorldVoxelZ <= raisedPlatformGatherWorldVoxelMax.z; gatherWorldVoxelZ++)
			{
				for (SNInt gatherWorldVoxelX = raisedPlatformGatherWorldVoxelMin.x; gatherWorldVoxelX <= raisedPlatformGatherWorldVoxelMax.x; gatherWorldVoxelX++)
				{
					const WorldInt3 gatherWorldVoxel(gatherWorldVoxelX, 1, gatherWorldVoxelZ);
					const CoordInt3 gatherVoxelCoord = VoxelUtils::worldVoxelToCoord(gatherWorldVoxel);
					const VoxelInt3 gatherVoxel = gatherVoxelCoord.voxel;
					const VoxelChunk &gatherVoxelChunk = voxelChunkManager.getChunkAtPosition(gatherVoxelCoord.chunk);
					const VoxelShapeDefID gatherVoxelShapeDefID = gatherVoxelChunk.shapeDefIDs.get(gatherVoxel.x, gatherVoxel.y, gatherVoxel.z);
					const VoxelShapeDefinition &gatherVoxelShapeDef = gatherVoxelChunk.shapeDefs[gatherVoxelShapeDefID];
					if (gatherVoxelShapeDef.isElevatedPlatform)
					{
						DebugAssert(gatherVoxelShapeDef.type == VoxelShapeType::Box);
						const VoxelBoxShapeDefinition &boxShape = gatherVoxelShapeDef.box;
						const bool isPlatformOnFloor = boxShape.yOffset == 0.0;
						if (isPlatformOnFloor)
						{
							climbingFeetTargetY = std::max(ceilingScale + boxShape.height, climbingFeetTargetY);
						}
					}
				}
			}

			// Extra bias to allow final push to have some air time.
			climbingFeetTargetY += 0.05;

			const WorldDouble3 eyePosition = this->getEyePosition();
			const WorldInt3 eyeWorldVoxel = VoxelUtils::pointToVoxel(eyePosition, ceilingScale);
			const double ceilingCheckY = eyePosition.y + PlayerConstants::EYE_TO_TOP_OF_HEAD_DISTANCE + Constants::Epsilon;
			const WorldInt3 ceilingCheckWorldVoxel = VoxelUtils::pointToVoxel(VoxelDouble3(eyePosition.x, ceilingCheckY, eyePosition.z), ceilingScale);
			const CoordInt3 ceilingCheckVoxelCoord = VoxelUtils::worldVoxelToCoord(ceilingCheckWorldVoxel);
			const VoxelInt3 ceilingCheckVoxel = ceilingCheckVoxelCoord.voxel;
			const CollisionChunk &ceilingCheckCollisionChunk = collisionChunkManager.getChunkAtPosition(ceilingCheckVoxelCoord.chunk);
			const bool isCeilingCheckColliderEnabled = ceilingCheckCollisionChunk.enabledColliders.get(ceilingCheckVoxel.x, ceilingCheckVoxel.y, ceilingCheckVoxel.z);
			const bool isHeadHittingCeiling = (ceilingCheckWorldVoxel.y > eyeWorldVoxel.y) && isCeilingCheckColliderEnabled;
			const bool isDoneClimbing = feetCoord.point.y >= climbingFeetTargetY;

			if (isHeadHittingCeiling)
			{
				this->movementType = PlayerMovementType::Default;
				this->climbingState.isAccelerationValidForClimbing = false;
			}
			else if (!isDoneClimbing)
			{
				const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(this->charClassDefID);
				const CharacterRaceDefinition &raceDef = CharacterRaceLibrary::getInstance().getDefinition(this->raceDefID);

				constexpr double baseClimbingSpeed = PlayerConstants::CLIMBING_SPEED;
				const double climbingSpeedScale = std::max(charClassDef.climbingSpeedScale, raceDef.climbingSpeedScale);
				const Double3 climbingVelocity(0.0, baseClimbingSpeed * climbingSpeedScale, 0.0);
				newVelocity = climbingVelocity;
			}
			else
			{
				// Done climbing.
				this->movementType = PlayerMovementType::Default;
				this->climbingState.isAccelerationValidForClimbing = false;

				const Double3 finalPushVelocity = groundDirection * PlayerConstants::CLIMBING_FINAL_PUSH_SPEED;
				newVelocity = finalPushVelocity;
			}
		}
		else
		{
			this->movementType = PlayerMovementType::Default;
			this->climbingState.isAccelerationValidForClimbing = false;
		}

		this->setPhysicsVelocity(newVelocity);
	}
}
