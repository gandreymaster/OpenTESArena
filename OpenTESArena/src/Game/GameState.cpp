#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <tuple>

#include "Game.h"
#include "GameState.h"
#include "../Assets/ArenaPaletteName.h"
#include "../Assets/ArenaSoundName.h"
#include "../Assets/ArenaTextureName.h"
#include "../Assets/BinaryAssetLibrary.h"
#include "../Assets/ExeData.h"
#include "../Assets/INFFile.h"
#include "../Assets/MIFFile.h"
#include "../Assets/RMDFile.h"
#include "../Assets/TextureManager.h"
#include "../Audio/MusicLibrary.h"
#include "../Combat/CombatLogic.h"
#include "../Entities/ArenaEntityUtils.h"
#include "../Entities/EntityChunkManager.h"
#include "../Entities/EntityDefinitionLibrary.h"
#include "../Interface/GameWorldUiMVC.h"
#include "../Interface/GameWorldUiState.h"
#include "../Interface/LevelUpUiState.h"
#include "../Items/ItemLibrary.h"
#include "../Math/Constants.h"
#include "../Player/Player.h"
#include "../Player/PlayerLogic.h"
#include "../Rendering/RenderCamera.h"
#include "../Rendering/Renderer.h"
#include "../Rendering/RendererUtils.h"
#include "../Sky/SkyUtils.h"
#include "../Spells/SpellCast.h"
#include "../Stats/ArenaStatUtils.h"
#include "../Stats/CharacterClassLibrary.h"
#include "../Stats/CharacterRaceLibrary.h"
#include "../Time/ArenaClockUtils.h"
#include "../Time/ClockLibrary.h"
#include "../UI/TextAlignment.h"
#include "../UI/TextRenderUtils.h"
#include "../Voxels/ArenaVoxelUtils.h"
#include "../Weather/ArenaWeatherUtils.h"
#include "../Weather/WeatherUtils.h"
#include "../World/ArenaInteriorUtils.h"
#include "../World/CardinalDirection.h"
#include "../World/MapLogic.h"
#include "../World/MapType.h"
#include "../WorldMap/ArenaLocationUtils.h"
#include "../WorldMap/LocationDefinition.h"
#include "../WorldMap/LocationInstance.h"
#include "../WorldMap/ProvinceLibrary.h"

#include "components/debug/Debug.h"
#include "components/utilities/String.h"

namespace
{
	bool CityGuardEntityDefinitionPredicate(const EntityDefinition &entityDef)
	{
		if (entityDef.type != EntityDefinitionType::Enemy)
		{
			return false;
		}

		const EnemyEntityDefinition &enemyDef = entityDef.enemy;
		if (enemyDef.type != EnemyEntityDefinitionType::Human)
		{
			return false;
		}

		const EnemyEntityHumanDefinition &humanEnemyDef = enemyDef.human;
		const CharacterClassLibrary &charClassLibrary = CharacterClassLibrary::getInstance();
		const CharacterClassDefinition &charClassDef = charClassLibrary.getDefinition(humanEnemyDef.charClassDefID);
		constexpr int originalGuardClassNumber = 16;
		return charClassDef.originalClassIndex == originalGuardClassNumber;
	}

	EntityDefinitionPredicate MakeOriginalSpawnEntityDefinitionPredicate(int spawnID)
	{
		return [spawnID](const EntityDefinition &entityDef)
		{
			if (entityDef.type != EntityDefinitionType::Enemy)
			{
				return false;
			}

			const EnemyEntityDefinition &enemyDef = entityDef.enemy;
			if (spawnID >= ArenaEntityUtils::FinalBossCreatureID)
			{
				if (enemyDef.type != EnemyEntityDefinitionType::Human)
				{
					return false;
				}

				const EnemyEntityHumanDefinition &humanEnemyDef = enemyDef.human;
				const CharacterClassLibrary &charClassLibrary = CharacterClassLibrary::getInstance();
				const CharacterClassDefinition &charClassDef = charClassLibrary.getDefinition(humanEnemyDef.charClassDefID);
				constexpr int spawnIdToClassNumberDifference = ArenaEntityUtils::FinalBossCreatureID;
				const int originalEnemyClassNumber = spawnID - spawnIdToClassNumberDifference;
				return charClassDef.originalClassIndex == originalEnemyClassNumber;
			}
			else if (enemyDef.type != EnemyEntityDefinitionType::Creature)
			{
				return false;
			}

			const CreatureDefinitionLibrary &creatureDefLibrary = CreatureDefinitionLibrary::getInstance();
			const CreatureDefinitionID spawnCreatureDefID = creatureDefLibrary.getDefinitionIdFromOriginalID(spawnID);
			return enemyDef.creatureDefID == spawnCreatureDefID;
		};
	}
}

GuardSpawnState::GuardSpawnState()
{
	this->clearQueue();
}

bool GuardSpawnState::isQueued() const
{
	return !std::isinf(this->secondsTillSpawn);
}

void GuardSpawnState::clearQueue()
{
	this->secondsTillSpawn = Constants::Infinity;
	this->spawnFunc = []() { };
}

EntityEncounterSpawnInfo::EntityEncounterSpawnInfo()
{
	this->guardType = -1;
	this->isResponseToViolence = false;
	this->level = 0;
	this->count = 0;
}

void EntityEncounterSpawnInfo::initCreaturesOrHumans(int spawnID, int level, int count)
{
	this->guardType = -1;
	this->level = level;
	this->count = count;
	this->entityDefPredicate = MakeOriginalSpawnEntityDefinitionPredicate(spawnID);
}

void EntityEncounterSpawnInfo::initCityGuards(int guardType, bool isResponseToViolence, int level, int count)
{
	this->guardType = guardType;
	this->isResponseToViolence = isResponseToViolence;
	this->level = level;
	this->count = count;
	this->entityDefPredicate = CityGuardEntityDefinitionPredicate;
}

bool EntityEncounterSpawnInfo::isCityGuards() const
{
	return this->guardType >= 0;
}

CombatVoxelResult::CombatVoxelResult()
{
	this->sourceType = static_cast<CombatResultSourceType>(-1);
}

void CombatVoxelResult::init(WorldInt3 voxel, CombatResultSourceType sourceType)
{
	this->voxel = voxel;
	this->sourceType = sourceType;
}

CombatEntityResult::CombatEntityResult()
{
	this->entityInstID = -1;
	this->sourceType = static_cast<CombatResultSourceType>(-1);
	this->sourceEntityInstID = -1;
}

void CombatEntityResult::init(EntityInstanceID entityInstID, CombatResultSourceType sourceType, EntityInstanceID sourceEntityInstID)
{
	this->entityInstID = entityInstID;
	this->sourceType = sourceType;
	this->sourceEntityInstID = sourceEntityInstID;
}

void CombatResults::clear()
{
	this->voxelResults.clear();
	this->entityResults.clear();
}

CampingState::CampingState()
{
	this->clear();
}

bool CampingState::isCamping() const
{
	return (this->manualHoursRemaining > 0) || this->isCampingUntilHealed;
}

void CampingState::setManualHours(int hours)
{
	this->clear();
	this->manualHoursRemaining = hours;
}

void CampingState::setUntilHealed()
{
	this->clear();
	this->isCampingUntilHealed = true;
}

void CampingState::clear()
{
	this->manualHoursRemaining = 0;
	this->isCampingUntilHealed = false;
	this->untilHealedHoursAccumulated = 0;
	this->elapsedGameSeconds = 0.0;
	this->secondsUntilNextRecoveryTick = 0.0;
}

TavernRentedRoomState::TavernRentedRoomState()
{
	this->clear();
}

bool TavernRentedRoomState::hasTimeRemaining() const
{
	return (this->roomType >= 0) && (this->remainingSeconds > 0.0);
}

bool TavernRentedRoomState::matchesLocation(int provinceDefID, int locationIndex, int doorVoxelOffset) const
{
	if (!this->hasTimeRemaining())
	{
		return false;
	}

	if ((this->provinceDefID < 0) || (this->locationIndex < 0))
	{
		return true; // Backward compatibility for older saves without bound tavern coordinates.
	}

	return (this->provinceDefID == provinceDefID) &&
		(this->locationIndex == locationIndex) &&
		(this->doorVoxelOffset == doorVoxelOffset);
}

void TavernRentedRoomState::setRentedRoom(int roomType, int hours, int provinceDefID, int locationIndex, int doorVoxelOffset)
{
	this->provinceDefID = provinceDefID;
	this->locationIndex = locationIndex;
	this->doorVoxelOffset = doorVoxelOffset;
	this->roomType = roomType;
	this->remainingSeconds = hours * 60.0 * 60.0;
}

void TavernRentedRoomState::update(double dt)
{
	if (this->remainingSeconds > 0.0)
	{
		this->remainingSeconds = std::max(this->remainingSeconds - dt, 0.0);

		if (this->remainingSeconds == 0.0)
		{
			this->clear();
		}
	}
}

void TavernRentedRoomState::clear()
{
	this->provinceDefID = -1;
	this->locationIndex = -1;
	this->doorVoxelOffset = -1;
	this->roomType = -1;
	this->remainingSeconds = 0.0;
}

MapExteriorSavedGenInfo::MapExteriorSavedGenInfo()
{
	this->clear();
}

bool MapExteriorSavedGenInfo::isValid() const
{
	return (this->mapType == MapType::City) || (this->mapType == MapType::Wilderness);
}

void MapExteriorSavedGenInfo::clear()
{
	this->mapType = static_cast<MapType>(-1);
}

LevelStateKey::LevelStateKey()
{
	this->provinceDefID = -1;
	this->locationIndex = -1;
	this->isFinalDungeon = false;
	this->levelIndex = -1;
	this->mapType = static_cast<MapType>(-1);
	this->interiorType = static_cast<ArenaInteriorType>(-1);
	this->interiorIdentityHash = 0;
}

bool LevelStateKey::isLegacyWildcard() const
{
	return this->mapType == static_cast<MapType>(-1);
}

bool LevelStateKey::operator==(const LevelStateKey &other) const
{
	return (this->provinceDefID == other.provinceDefID) &&
		(this->locationIndex == other.locationIndex) &&
		(this->isFinalDungeon == other.isFinalDungeon) &&
		(this->levelIndex == other.levelIndex) &&
		(this->mapType == other.mapType) &&
		(this->interiorType == other.interiorType) &&
		(this->interiorIdentityHash == other.interiorIdentityHash);
}

PendingLoadedGameState::PendingLoadedGameState()
{
	this->clear();
}

void PendingLoadedGameState::clear()
{
	this->active = false;
	this->activeLevelIndex = 0;
	this->playerFeetPosition = WorldDouble3::Zero;
	this->playerAngleX = 0.0;
	this->playerAngleY = 0.0;
	this->hasPrevMapReturn = false;
	this->prevMapType = static_cast<MapType>(-1);
	this->prevMapReturnCoord = CoordInt3();
	this->automapDirections.clear();
	this->automapNotes.clear();
	this->fogChunks.clear();
	this->failedLockpickVoxels.clear();
}

GameState::WorldMapLocationIDs::WorldMapLocationIDs(ProvinceDefinitionID provinceDefID, int locationID)
{
	this->provinceDefID = provinceDefID;
	this->locationID = locationID;
}

GameState::GameState()
{
	DebugLog("Initializing.");

	this->activeLevelIndex = -1;
	this->nextMapClearsPrevious = false;
	this->nextLevelIndex = -1;

	this->isLevelTransitionCalculationPending = false;
	this->pendingRiddleCoord = std::nullopt;

	this->clearSession();
}

GameState::~GameState()
{
	DebugLog("Closing.");
}

void GameState::init(ArenaRandom &random)
{
	// @todo: might want a clearSession()? Seems weird.

	// Initialize world map definition and instance to default.
	const ProvinceLibrary &provinceLibrary = ProvinceLibrary::getInstance();
	this->worldMapInst.init(provinceLibrary);

	// Do initial weather update (to set each value to a valid state).
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	this->updateWeatherList(random, exeData);

	this->date = Date();
	this->clock.clear();
	this->weatherInst = WeatherInstance();
	this->levelStates.clear();
	this->shopVisits.clear();
	this->pendingLoadedState.clear();
	SpellCast::clearPendingAim();
	GameWorldUI::clearSessionState();
}

void GameState::clearSession()
{
	// @todo: this function doesn't clear everything, i.e. weather state. Might want to revise later.

	this->isLevelTransitionCalculationPending = false;
	this->pendingRiddleCoord = std::nullopt;

	// Don't have to clear on-screen text box durations.
	this->provinceDefID = -1;
	this->locationIndex = -1;

	this->chasmAnimSeconds = 0.0;

	this->travelData = std::nullopt;
	this->clearMaps();

	this->weatherDef.initClear();

	this->campingState.clear();
	this->tavernRentedRoomState.clear();
	this->automapDirectionsDetailEntries.clear();
	this->automapNoteEntries.clear();
	this->levelStates.clear();
	this->shopVisits.clear();
	this->failedLockpickVoxels.clear();
	this->pendingLoadedState.clear();
	SpellCast::clearPendingAim();
	GameWorldUI::clearSessionState();
}

bool GameState::hasPendingLevelIndexChange() const
{
	return this->nextLevelIndex >= 0;
}

bool GameState::hasPendingMapDefChange() const
{
	return this->nextMapDef.isValid();
}

bool GameState::hasPendingSceneChange() const
{
	return this->hasPendingLevelIndexChange() || this->hasPendingMapDefChange();
}

void GameState::queueLevelIndexChange(int newLevelIndex, const VoxelInt2 &transitionVoxel, const VoxelInt2 &playerStartOffset)
{
	if (this->hasPendingLevelIndexChange())
	{
		DebugLogErrorFormat("Already queued level index change to level %d.", this->nextLevelIndex);
		return;
	}

	if (this->hasPendingMapDefChange())
	{
		DebugLogErrorFormat("Already changing map definition change to %d this frame.", this->nextMapDef.getMapType());
		return;
	}

	this->nextLevelIndex = newLevelIndex;
	this->nextMapLevelTransitionVoxel = transitionVoxel;
	this->nextMapPlayerStartOffset = playerStartOffset;
}

void GameState::queueMapDefChange(MapDefinition &&newMapDef, const std::optional<CoordInt2> &startCoord,
	const std::optional<CoordInt3> &returnCoord, const VoxelInt2 &playerStartOffset,
	const std::optional<WorldMapLocationIDs> &worldMapLocationIDs, bool clearPreviousMap,
	const std::optional<WeatherDefinition> &weatherDef)
{
	if (this->hasPendingMapDefChange())
	{
		DebugLogError("Already queued map definition change to " + std::to_string(static_cast<int>(this->nextMapDef.getMapType())) + ".");
		return;
	}

	if (this->hasPendingLevelIndexChange())
	{
		DebugLogError("Already changing level index to " + std::to_string(this->nextLevelIndex) + " this frame.");
		return;
	}

	this->nextMapDef = std::move(newMapDef);
	this->nextMapStartCoord = startCoord;
	this->prevMapReturnCoord = returnCoord;
	this->nextMapPlayerStartOffset = playerStartOffset;
	this->nextMapDefLocationIDs = worldMapLocationIDs;
	this->nextMapClearsPrevious = clearPreviousMap;
	this->nextMapDefWeatherDef = weatherDef;
}

void GameState::queueMapDefPop(Game &game)
{
	if (this->hasPendingMapDefChange())
	{
		DebugLogErrorFormat("Already queued map definition change to %d.", this->nextMapDef.getMapType());
		return;
	}

	if (this->hasPendingLevelIndexChange())
	{
		DebugLogErrorFormat("Already changing level index to %d this frame.", this->nextLevelIndex);
		return;
	}

	if (!this->isActiveMapNested())
	{
		DebugLogWarning("No exterior map to return to.");
		return;
	}

	if (!this->prevMapReturnCoord.has_value())
	{
		DebugLogWarning("Expected previous map return coord to be set.");
		return;
	}

	// 1194:D55F from 0000:44BD. Leaving a building with a piece sought and its person answered yes readies the piece (0F7C).
	Player &player = game.player;
	if (player.staffDreamPending && player.staffAgreed)
	{
		player.staffReady = true;
	}

	const int currentDay = this->date.getDay();
	const ArenaWeatherType weatherType = this->getWeatherForLocation(this->provinceDefID, this->locationIndex);
	this->nextMapDefWeatherDef = WeatherDefinition();
	this->nextMapDefWeatherDef->initFromClassic(weatherType, currentDay, game.random);

	const LocationDefinition &locationDef = this->getLocationDefinition();
	const ProvinceDefinition &provinceDef = this->getProvinceDefinition();

	DebugAssert(locationDef.type == LocationDefinitionType::City);
	const LocationCityDefinition &locationCityDef = locationDef.city;

	const int starCount = SkyUtils::getStarCountFromDensity(game.options.getMisc_StarDensity());

	SkyGenerationExteriorInfo newSkyGenExteriorInfo;
	newSkyGenExteriorInfo.init(locationCityDef.climateType, *this->nextMapDefWeatherDef, currentDay, starCount, locationCityDef.citySeed,
		locationCityDef.skySeed, provinceDef.hasAnimatedDistantLand);

	const MapType savedMapType = this->prevMapSavedGenInfo.mapType;
	MapDefinition savedMapDef;
	if (savedMapType == MapType::City)
	{
		savedMapDef.initCity(this->prevMapSavedGenInfo.cityInfo, newSkyGenExteriorInfo, game.textureManager);
	}
	else if (savedMapType == MapType::Wilderness)
	{
		savedMapDef.initWild(this->prevMapSavedGenInfo.wildInfo, newSkyGenExteriorInfo, game.textureManager);
	}
	else
	{
		DebugNotImplementedMsg(std::to_string(static_cast<int>(this->prevMapSavedGenInfo.mapType)));
	}

	this->nextMapDef = std::move(savedMapDef);
	this->prevMapSavedGenInfo.clear();

	this->nextMapPlayerStartOffset = VoxelInt2::Zero;
	this->nextMapDefLocationIDs = std::nullopt;

	this->nextMapClearsPrevious = true;
}

void GameState::queueMusicOnSceneChange(const SceneChangeMusicFunc &musicFunc, const SceneChangeMusicFunc &jingleMusicFunc)
{
	if (this->nextMusicFunc || this->nextJingleMusicFunc)
	{
		DebugLogError("Already have music queued on map change.");
		return;
	}

	this->nextMusicFunc = musicFunc;
	this->nextJingleMusicFunc = jingleMusicFunc;
}

bool GameState::hasPendingLevelTransitionCalculation() const
{
	return this->isLevelTransitionCalculationPending;
}

const CoordInt3 &GameState::getLevelTransitionCalculationPlayerCoord() const
{
	DebugAssert(this->isLevelTransitionCalculationPending);
	return this->levelTransitionCalculationPlayerCoord;
}

const CoordInt3 &GameState::getLevelTransitionCalculationTransitionCoord() const
{
	DebugAssert(this->isLevelTransitionCalculationPending);
	return this->levelTransitionCalculationTransitionCoord;
}

void GameState::queueLevelTransitionCalculation(const CoordInt3 &playerCoord, const CoordInt3 &transitionCoord)
{
	if (this->isLevelTransitionCalculationPending)
	{
		DebugLogError("Already calculating level transition.");
		return;
	}

	this->levelTransitionCalculationPlayerCoord = playerCoord;
	this->levelTransitionCalculationTransitionCoord = transitionCoord;
	this->isLevelTransitionCalculationPending = true;
}

void GameState::clearLevelTransitionCalculation()
{
	this->isLevelTransitionCalculationPending = false;
	this->levelTransitionCalculationPlayerCoord = CoordInt3();
	this->levelTransitionCalculationTransitionCoord = CoordInt3();
}

bool GameState::hasPendingRiddleTrigger() const
{
	return this->pendingRiddleCoord.has_value();
}

const CoordInt3 &GameState::getPendingRiddleCoord() const
{
	DebugAssert(this->pendingRiddleCoord.has_value());
	return *this->pendingRiddleCoord;
}

void GameState::queuePendingRiddleTrigger(const CoordInt3 &riddleCoord)
{
	if (!this->pendingRiddleCoord.has_value())
	{
		this->pendingRiddleCoord = riddleCoord;
	}
}

void GameState::clearPendingRiddleTrigger()
{
	this->pendingRiddleCoord = std::nullopt;
}

namespace
{
	uint32_t HashFnv1aBytes(uint32_t h, const void *data, size_t size)
	{
		const uint8_t *bytes = static_cast<const uint8_t*>(data);
		for (size_t i = 0; i < size; i++)
		{
			h ^= bytes[i];
			h *= 16777619u;
		}
		return h;
	}

	uint32_t ComputeInteriorIdentityHash(const MapDefinitionInterior &interiorDef)
	{
		uint32_t h = 2166136261u;
		const MapGenerationInteriorInfo &genInfo = interiorDef.savedGenInfo;
		const int32_t genType = static_cast<int32_t>(genInfo.type);
		h = HashFnv1aBytes(h, &genType, sizeof(genType));
		if (genInfo.type == MapGenerationInteriorType::Prefab)
		{
			const std::string upperMif = String::toUppercase(genInfo.prefab.mifName);
			h = HashFnv1aBytes(h, upperMif.data(), upperMif.size());
			const uint8_t hasDoor = genInfo.prefab.doorVoxelOffset.has_value() ? 1u : 0u;
			h = HashFnv1aBytes(h, &hasDoor, sizeof(hasDoor));
			if (genInfo.prefab.doorVoxelOffset.has_value())
			{
				const uint16_t doorOffset = *genInfo.prefab.doorVoxelOffset;
				h = HashFnv1aBytes(h, &doorOffset, sizeof(doorOffset));
			}
		}
		else
		{
			const uint32_t seed = genInfo.dungeon.dungeonDef.dungeonSeed;
			const int32_t w = genInfo.dungeon.dungeonDef.widthChunkCount;
			const int32_t d = genInfo.dungeon.dungeonDef.heightChunkCount;
			const uint8_t isArt = genInfo.dungeon.isArtifactDungeon ? 1u : 0u;
			h = HashFnv1aBytes(h, &seed, sizeof(seed));
			h = HashFnv1aBytes(h, &w, sizeof(w));
			h = HashFnv1aBytes(h, &d, sizeof(d));
			h = HashFnv1aBytes(h, &isArt, sizeof(isArt));
		}

		return (h == 0u) ? 1u : h;
	}

	bool LegacyLevelStateKeyMatches(const LevelStateKey &legacyKey, const LevelStateKey &currentKey)
	{
		return legacyKey.isLegacyWildcard() &&
			(currentKey.mapType == MapType::Interior) &&
			(legacyKey.provinceDefID == currentKey.provinceDefID) &&
			(legacyKey.locationIndex == currentKey.locationIndex) &&
			(legacyKey.isFinalDungeon == currentKey.isFinalDungeon) &&
			(legacyKey.levelIndex == currentKey.levelIndex);
	}
}

bool GameState::tryMakeActiveLevelStateKey(LevelStateKey *outKey) const
{
	if (!this->isActiveMapValid())
	{
		return false;
	}

	const MapType mapType = this->activeMapDef.getMapType();
	if ((mapType == MapType::Wilderness) || (mapType == MapType::City))
	{
		outKey->provinceDefID = this->provinceDefID;
		outKey->locationIndex = this->locationIndex;
		outKey->isFinalDungeon = false;
		outKey->levelIndex = -1;
		outKey->mapType = mapType;
		outKey->interiorType = static_cast<ArenaInteriorType>(-1);
		outKey->interiorIdentityHash = 0u;
		return true;
	}

	if (mapType != MapType::Interior)
	{
		return false;
	}

	const MapDefinitionInterior &interiorDef = this->activeMapDef.getSubDefinition().interior;
	const ArenaInteriorType interiorType = interiorDef.interiorType;
	if ((interiorType == ArenaInteriorType::Tavern) ||
		(interiorType == ArenaInteriorType::Temple) ||
		(interiorType == ArenaInteriorType::Equipment))
	{
		return false;
	}

	outKey->provinceDefID = this->provinceDefID;
	outKey->locationIndex = this->locationIndex;
	outKey->isFinalDungeon = interiorDef.isFinalDungeon;
	outKey->levelIndex = this->activeLevelIndex;
	outKey->mapType = MapType::Interior;
	outKey->interiorType = interiorType;
	outKey->interiorIdentityHash = ComputeInteriorIdentityHash(interiorDef);
	return true;
}

LevelStateRecord *GameState::findOrAddActiveLevelState()
{
	LevelStateKey key;
	if (!this->tryMakeActiveLevelStateKey(&key))
	{
		return nullptr;
	}

	for (LevelStateRecord &record : this->levelStates)
	{
		if (record.key == key)
		{
			return &record;
		}
	}

	// Seamless migration for v1-v6 saves whose interior LevelStateKey had no mapType/identity hash.
	for (LevelStateRecord &record : this->levelStates)
	{
		if (LegacyLevelStateKeyMatches(record.key, key))
		{
			record.key = key;
			return &record;
		}
	}

	LevelStateRecord newRecord;
	newRecord.key = key;
	this->levelStates.emplace_back(std::move(newRecord));
	return &this->levelStates.back();
}

static void AppendUniqueWorldVoxel(std::vector<WorldInt3> &list, const WorldInt3 &voxel)
{
	if (std::find(list.begin(), list.end(), voxel) == list.end())
	{
		list.emplace_back(voxel);
	}
}

static void RemoveWorldVoxel(std::vector<WorldInt3> &list, const WorldInt3 &voxel)
{
	list.erase(std::remove(list.begin(), list.end(), voxel), list.end());
}

void GameState::recordActiveLevelTrigger(const CoordInt3 &coord)
{
	LevelStateRecord *record = this->findOrAddActiveLevelState();
	if (record != nullptr)
	{
		AppendUniqueWorldVoxel(record->triggeredVoxels, VoxelUtils::coordToWorldVoxel(coord));
	}
}

void GameState::recordActiveLevelRemovedKey(const CoordInt3 &coord)
{
	LevelStateRecord *record = this->findOrAddActiveLevelState();
	if (record != nullptr)
	{
		AppendUniqueWorldVoxel(record->removedKeys, VoxelUtils::coordToWorldVoxel(coord));
	}
}

void GameState::recordActiveLevelUnlockedLock(const CoordInt3 &coord)
{
	LevelStateRecord *record = this->findOrAddActiveLevelState();
	if (record != nullptr)
	{
		const WorldInt3 worldVoxel = VoxelUtils::coordToWorldVoxel(coord);
		AppendUniqueWorldVoxel(record->unlockedLocks, worldVoxel);
		AppendUniqueWorldVoxel(record->triggeredVoxels, worldVoxel);
	}
}

void GameState::recordActiveLevelClearedWall(const CoordInt3 &coord)
{
	LevelStateRecord *record = this->findOrAddActiveLevelState();
	if (record != nullptr)
	{
		const WorldInt3 worldVoxel = VoxelUtils::coordToWorldVoxel(coord);
		RemoveWorldVoxel(record->createdWalls, worldVoxel);
		AppendUniqueWorldVoxel(record->clearedWalls, worldVoxel);
		AppendUniqueWorldVoxel(record->unlockedLocks, worldVoxel);
	}
}

void GameState::recordActiveLevelCreatedWall(const CoordInt3 &coord)
{
	LevelStateRecord *record = this->findOrAddActiveLevelState();
	if (record != nullptr)
	{
		const WorldInt3 worldVoxel = VoxelUtils::coordToWorldVoxel(coord);
		RemoveWorldVoxel(record->clearedWalls, worldVoxel);
		AppendUniqueWorldVoxel(record->createdWalls, worldVoxel);
	}
}

void GameState::recordActiveLevelCreatedFloor(const CoordInt3 &coord)
{
	LevelStateRecord *record = this->findOrAddActiveLevelState();
	if (record != nullptr)
	{
		const WorldInt3 worldVoxel = VoxelUtils::coordToWorldVoxel(coord);
		RemoveWorldVoxel(record->destroyedFloors, worldVoxel);
		AppendUniqueWorldVoxel(record->createdFloors, worldVoxel);
	}
}

void GameState::recordActiveLevelDestroyedFloor(const CoordInt3 &coord)
{
	LevelStateRecord *record = this->findOrAddActiveLevelState();
	if (record != nullptr)
	{
		const WorldInt3 worldVoxel = VoxelUtils::coordToWorldVoxel(coord);
		RemoveWorldVoxel(record->createdFloors, worldVoxel);
		AppendUniqueWorldVoxel(record->destroyedFloors, worldVoxel);
	}
}

void GameState::recordActiveLevelTakenQuestItem(const WorldInt3 &worldVoxel)
{
	LevelStateRecord *record = this->findOrAddActiveLevelState();
	if (record != nullptr)
	{
		AppendUniqueWorldVoxel(record->takenQuestItems, worldVoxel);
	}
}

namespace
{
	static bool ShouldPersistEntityRemoval(const EntityDefinition &entityDef)
	{
		if (entityDef.type == EntityDefinitionType::Enemy)
		{
			return true;
		}

		if (entityDef.type == EntityDefinitionType::Container)
		{
			return (entityDef.container.type == ContainerEntityDefinitionType::Pile) ||
				(entityDef.container.type == ContainerEntityDefinitionType::Holder);
		}

		if (entityDef.type == EntityDefinitionType::Item)
		{
			const ItemEntityDefinitionType itemType = entityDef.item.type;
			return (itemType != ItemEntityDefinitionType::Key) && (itemType != ItemEntityDefinitionType::QuestItem);
		}

		return false;
	}

	static bool EntityMatchesRemovedVoxel(const WorldInt3 &entityVoxel, const WorldInt3 &removedVoxel)
	{
		return (entityVoxel.x == removedVoxel.x) && (entityVoxel.z == removedVoxel.z);
	}

	static bool TryCopyLevelStateVoxelIds(const VoxelChunk &chunk, int searchY, ArenaVoxelType type,
		VoxelShapeDefID *outShape, VoxelTextureDefID *outTexture, VoxelShadingDefID *outShading, VoxelTraitsDefID *outTraits)
	{
		if ((searchY < 0) || (searchY >= chunk.height))
		{
			return false;
		}

		for (WEInt z = 0; z < Chunk::DEPTH; z++)
		{
			for (SNInt x = 0; x < Chunk::WIDTH; x++)
			{
				const VoxelTraitsDefID traitsID = chunk.traitsDefIDs.get(x, searchY, z);
				if (chunk.traitsDefs[traitsID].type != type)
				{
					continue;
				}

				*outShape = chunk.shapeDefIDs.get(x, searchY, z);
				*outTexture = chunk.textureDefIDs.get(x, searchY, z);
				*outShading = chunk.shadingDefIDs.get(x, searchY, z);
				*outTraits = traitsID;
				return true;
			}
		}

		return false;
	}

	static void MarkVoxelAndAdjacentDirty(VoxelChunk &chunk, const VoxelInt3 &v)
	{
		chunk.setFaceActivationDirty(v.x, v.y, v.z);
		const VoxelInt3 adjacentVoxels[] =
		{
			VoxelUtils::getVoxelWithOffset(v, VoxelInt3::UnitX),
			VoxelUtils::getVoxelWithOffset(v, -VoxelInt3::UnitX),
			VoxelUtils::getVoxelWithOffset(v, VoxelInt3::UnitY),
			VoxelUtils::getVoxelWithOffset(v, -VoxelInt3::UnitY),
			VoxelUtils::getVoxelWithOffset(v, VoxelInt3::UnitZ),
			VoxelUtils::getVoxelWithOffset(v, -VoxelInt3::UnitZ)
		};

		for (const VoxelInt3 &adj : adjacentVoxels)
		{
			if (chunk.isValidVoxel(adj.x, adj.y, adj.z))
			{
				chunk.setFaceActivationDirty(adj.x, adj.y, adj.z);
			}
		}
	}
}

void GameState::recordActiveLevelRemovedEntity(const WorldInt3 &worldVoxel)
{
	LevelStateRecord *record = this->findOrAddActiveLevelState();
	if (record != nullptr)
	{
		AppendUniqueWorldVoxel(record->removedGroundEntities, worldVoxel);
	}
}

void GameState::recordPendingDestroyedEntities(Game &game)
{
	LevelStateRecord *record = this->findOrAddActiveLevelState();
	if (record == nullptr)
	{
		return;
	}

	const double ceilingScale = this->getActiveCeilingScale();
	EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	for (const EntityInstanceID entityInstID : entityChunkManager.getPendingDestroyEntityIDs())
	{
		const EntityInstance &entityInst = entityChunkManager.entities.get(entityInstID);
		if (!entityInst.hasLevelPlacementVoxel)
		{
			continue;
		}

		const EntityDefinition &entityDef = entityChunkManager.getEntityDef(entityInst.defID);
		if (!ShouldPersistEntityRemoval(entityDef))
		{
			continue;
		}

		AppendUniqueWorldVoxel(record->removedGroundEntities, entityChunkManager.getEntityRemovalVoxel(entityInst, ceilingScale));
	}
}

std::vector<ShopVisitStock> &GameState::getShopVisits()
{
	return this->shopVisits;
}

void GameState::snapshotActiveLevelRemovedEntities(const Game &game)
{
	LevelStateRecord *record = this->findOrAddActiveLevelState();
	if (record == nullptr)
	{
		return;
	}

	const double ceilingScale = this->getActiveCeilingScale();
	const EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	for (const EntityInstance &entityInst : entityChunkManager.entities.values)
	{
		if (!entityInst.hasLevelPlacementVoxel || !entityInst.canBeKilledInCombat() ||
			!entityChunkManager.isEntityInDeathState(entityInst.instanceID))
		{
			continue;
		}

		// Keep unlooted corpses with a carried dungeon key or remaining loot items intact across reloads.
		if (entityInst.behaviorStateID >= 0)
		{
			const EntityBehaviorState &behaviorState = entityChunkManager.behaviorStates.get(entityInst.behaviorStateID);
			if ((behaviorState.type == EntityBehaviorStateType::Enemy) && (behaviorState.enemy.carriedKeyID >= 0))
			{
				continue;
			}
		}

		if ((entityInst.itemInventoryInstID >= 0) &&
			(entityChunkManager.itemInventories.get(entityInst.itemInventoryInstID).getOccupiedSlotCount() > 0))
		{
			continue;
		}

		AppendUniqueWorldVoxel(record->removedGroundEntities, entityChunkManager.getEntityRemovalVoxel(entityInst, ceilingScale));
	}
}

void GameState::snapshotActiveLevelAutomap(const Game &game)
{
	LevelStateRecord *record = this->findOrAddActiveLevelState();
	if (record == nullptr)
	{
		return;
	}

	this->snapshotActiveLevelRemovedEntities(game);
	record->automapNotes = this->automapNoteEntries;
	record->fogChunks.clear();

	const VoxelChunkManager &voxelChunkManager = game.sceneManager.voxelChunkManager;
	const int chunkCount = voxelChunkManager.getChunkCount();
	record->fogChunks.reserve(chunkCount);
	for (int ci = 0; ci < chunkCount; ci++)
	{
		const VoxelChunk &chunk = voxelChunkManager.getChunkAtIndex(ci);
		const int width = chunk.fogOfWar.getWidth();
		const int depth = chunk.fogOfWar.getHeight();
		if ((width <= 0) || (depth <= 0))
		{
			continue;
		}

		SavedFogChunk fc;
		fc.chunkPos = chunk.position;
		fc.width = width;
		fc.depth = depth;
		fc.fogBytes.resize(static_cast<size_t>(width) * static_cast<size_t>(depth));
		for (int z = 0; z < depth; z++)
		{
			for (int x = 0; x < width; x++)
			{
				const double fog = std::clamp(chunk.fogOfWar.get(x, z), 0.0, 1.0);
				fc.fogBytes[x + (z * width)] = static_cast<uint8_t>(std::lround(fog * 255.0));
			}
		}
		record->fogChunks.emplace_back(std::move(fc));
	}
}

void GameState::applyActiveLevelState(Game &game)
{
	LevelStateKey key;
	if (!this->tryMakeActiveLevelStateKey(&key))
	{
		return;
	}

	LevelStateRecord *foundRecord = nullptr;
	for (LevelStateRecord &record : this->levelStates)
	{
		if (record.key == key)
		{
			foundRecord = &record;
			break;
		}
	}

	if (foundRecord == nullptr)
	{
		for (LevelStateRecord &record : this->levelStates)
		{
			if (LegacyLevelStateKeyMatches(record.key, key))
			{
				record.key = key;
				foundRecord = &record;
				break;
			}
		}
	}

	if (foundRecord == nullptr)
	{
		return;
	}

	SceneManager &sceneManager = game.sceneManager;
	VoxelChunkManager &voxelChunkManager = sceneManager.voxelChunkManager;
	EntityChunkManager &entityChunkManager = sceneManager.entityChunkManager;
	const double ceilingScale = this->getActiveCeilingScale();
	bool anyVoxelChanged = false;

	for (const WorldInt3 &worldVoxel : foundRecord->triggeredVoxels)
	{
		const CoordInt3 coord = VoxelUtils::worldVoxelToCoord(worldVoxel);
		VoxelChunk *chunk = voxelChunkManager.findChunkAtPosition(coord.chunk);
		if (chunk == nullptr)
		{
			continue;
		}

		int existingIndex;
		if (!chunk->tryGetTriggerInstIndex(coord.voxel.x, coord.voxel.y, coord.voxel.z, &existingIndex))
		{
			VoxelTriggerInstance inst;
			inst.init(coord.voxel.x, coord.voxel.y, coord.voxel.z);
			chunk->triggerInsts.emplace_back(std::move(inst));
		}
	}

	for (const WorldInt3 &worldVoxel : foundRecord->unlockedLocks)
	{
		const CoordInt3 coord = VoxelUtils::worldVoxelToCoord(worldVoxel);
		VoxelChunk *chunk = voxelChunkManager.findChunkAtPosition(coord.chunk);
		if (chunk != nullptr)
		{
			chunk->lockDefIndices.erase(coord.voxel);
			int existingIndex;
			if (!chunk->tryGetTriggerInstIndex(coord.voxel.x, coord.voxel.y, coord.voxel.z, &existingIndex))
			{
				VoxelTriggerInstance inst;
				inst.init(coord.voxel.x, coord.voxel.y, coord.voxel.z);
				chunk->triggerInsts.emplace_back(std::move(inst));
			}
		}

		// Also unlock any locked container entity (chest) placed at this voxel.
		const EntityChunk *entityChunk = entityChunkManager.findChunkAtPosition(coord.chunk);
		if (entityChunk != nullptr)
		{
			for (const EntityInstanceID entityInstID : entityChunk->entityIDs)
			{
				const EntityInstance &entityInst = entityChunkManager.entities.get(entityInstID);
				if (!entityInst.canBeLocked() || !entityInst.hasLevelPlacementVoxel)
				{
					continue;
				}

				const WorldInt3 entityVoxel = entityChunkManager.getEntityRemovalVoxel(entityInst, ceilingScale);
				if (!EntityMatchesRemovedVoxel(entityVoxel, worldVoxel))
				{
					continue;
				}

				EntityLockState &lockState = entityChunkManager.lockStates.get(entityInst.lockStateID);
				if (lockState.isLocked)
				{
					lockState.isLocked = false;
					const EntityDefinition &entityDef = entityChunkManager.getEntityDef(entityInst.defID);
					const std::optional<int> unlockedAnimStateIndex = entityDef.animDef.findStateIndex(EntityAnimationUtils::STATE_UNLOCKED.c_str());
					if (unlockedAnimStateIndex.has_value() && (entityInst.animInstID >= 0))
					{
						entityChunkManager.animInsts.get(entityInst.animInstID).setStateIndex(*unlockedAnimStateIndex);
					}
				}
			}
		}
	}

	for (const WorldInt3 &worldVoxel : foundRecord->clearedWalls)
	{
		const CoordInt3 coord = VoxelUtils::worldVoxelToCoord(worldVoxel);
		VoxelChunk *chunk = voxelChunkManager.findChunkAtPosition(coord.chunk);
		if (chunk == nullptr)
		{
			continue;
		}

		const VoxelInt3 &v = coord.voxel;
		if (!chunk->isValidVoxel(v.x, v.y, v.z))
		{
			continue;
		}

		chunk->setShapeDefID(v.x, v.y, v.z, VoxelChunk::AIR_SHAPE_DEF_ID);
		chunk->setTextureDefID(v.x, v.y, v.z, VoxelChunk::AIR_TEXTURE_DEF_ID);
		chunk->setShadingDefID(v.x, v.y, v.z, VoxelChunk::AIR_SHADING_DEF_ID);
		chunk->setTraitsDefID(v.x, v.y, v.z, VoxelChunk::AIR_TRAITS_DEF_ID);
		chunk->transitionDefIndices.erase(v);
		chunk->triggerDefIndices.erase(v);
		chunk->lockDefIndices.erase(v);
		chunk->buildingNameIndices.erase(v);
		chunk->doorDefIndices.erase(v);
		chunk->chasmDefIndices.erase(v);
		MarkVoxelAndAdjacentDirty(*chunk, v);

		anyVoxelChanged = true;
	}

	for (const WorldInt3 &worldVoxel : foundRecord->createdWalls)
	{
		const CoordInt3 coord = VoxelUtils::worldVoxelToCoord(worldVoxel);
		VoxelChunk *chunk = voxelChunkManager.findChunkAtPosition(coord.chunk);
		if (chunk == nullptr)
		{
			continue;
		}

		const VoxelInt3 &v = coord.voxel;
		if (!chunk->isValidVoxel(v.x, v.y, v.z))
		{
			continue;
		}

		VoxelShapeDefID shape;
		VoxelTextureDefID texture;
		VoxelShadingDefID shading;
		VoxelTraitsDefID traits;
		if (TryCopyLevelStateVoxelIds(*chunk, 1, ArenaVoxelType::Wall, &shape, &texture, &shading, &traits))
		{
			chunk->setShapeDefID(v.x, v.y, v.z, shape);
			chunk->setTextureDefID(v.x, v.y, v.z, texture);
			chunk->setShadingDefID(v.x, v.y, v.z, shading);
			chunk->setTraitsDefID(v.x, v.y, v.z, traits);
			MarkVoxelAndAdjacentDirty(*chunk, v);
			anyVoxelChanged = true;
		}
	}

	for (const WorldInt3 &worldVoxel : foundRecord->createdFloors)
	{
		const CoordInt3 coord = VoxelUtils::worldVoxelToCoord(worldVoxel);
		VoxelChunk *chunk = voxelChunkManager.findChunkAtPosition(coord.chunk);
		if (chunk == nullptr)
		{
			continue;
		}

		const VoxelInt3 &v = coord.voxel;
		if (!chunk->isValidVoxel(v.x, v.y, v.z))
		{
			continue;
		}

		VoxelShapeDefID shape;
		VoxelTextureDefID texture;
		VoxelShadingDefID shading;
		VoxelTraitsDefID traits;
		if (TryCopyLevelStateVoxelIds(*chunk, 0, ArenaVoxelType::Floor, &shape, &texture, &shading, &traits))
		{
			chunk->setShapeDefID(v.x, v.y, v.z, shape);
			chunk->setTextureDefID(v.x, v.y, v.z, texture);
			chunk->setShadingDefID(v.x, v.y, v.z, shading);
			chunk->setTraitsDefID(v.x, v.y, v.z, traits);
			chunk->chasmDefIndices.erase(v);
			MarkVoxelAndAdjacentDirty(*chunk, v);
			anyVoxelChanged = true;
		}
	}

	for (const WorldInt3 &worldVoxel : foundRecord->destroyedFloors)
	{
		const CoordInt3 coord = VoxelUtils::worldVoxelToCoord(worldVoxel);
		VoxelChunk *chunk = voxelChunkManager.findChunkAtPosition(coord.chunk);
		if (chunk == nullptr)
		{
			continue;
		}

		const VoxelInt3 &v = coord.voxel;
		if (!chunk->isValidVoxel(v.x, v.y, v.z))
		{
			continue;
		}

		const VoxelTraitsDefID voxelTraitsDefID = chunk->traitsDefIDs.get(v.x, v.y, v.z);
		if (chunk->traitsDefs[voxelTraitsDefID].type == ArenaVoxelType::Floor)
		{
			chunk->setShapeDefID(v.x, v.y, v.z, chunk->floorReplacementShapeDefID);
			chunk->setTextureDefID(v.x, v.y, v.z, chunk->floorReplacementTextureDefID);
			chunk->setShadingDefID(v.x, v.y, v.z, chunk->floorReplacementShadingDefID);
			chunk->setTraitsDefID(v.x, v.y, v.z, chunk->floorReplacementTraitsDefID);
			chunk->chasmDefIndices[v] = chunk->floorReplacementChasmDefID;
			MarkVoxelAndAdjacentDirty(*chunk, v);
			anyVoxelChanged = true;
		}
	}

	std::vector<std::pair<EntityInstanceID, ChunkInt2>> entitiesToDestroy;
	for (const WorldInt3 &worldVoxel : foundRecord->removedKeys)
	{
		const CoordInt3 coord = VoxelUtils::worldVoxelToCoord(worldVoxel);
		VoxelChunk *voxelChunk = voxelChunkManager.findChunkAtPosition(coord.chunk);
		if (voxelChunk != nullptr)
		{
			voxelChunk->triggerDefIndices.erase(coord.voxel);
		}

		const EntityChunk *entityChunk = entityChunkManager.findChunkAtPosition(coord.chunk);
		if (entityChunk != nullptr)
		{
			for (const EntityInstanceID entityInstID : entityChunk->entityIDs)
			{
				const EntityInstance &entityInst = entityChunkManager.entities.get(entityInstID);
				const EntityDefinition &entityDef = entityChunkManager.getEntityDef(entityInst.defID);
				if ((entityDef.type == EntityDefinitionType::Item) && (entityDef.item.type == ItemEntityDefinitionType::Key))
				{
					const WorldDouble3 entityPos = entityChunkManager.positions.get(entityInst.positionID);
					const WorldInt3 entityVoxel = VoxelUtils::pointToVoxel(entityPos, ceilingScale);
					if ((entityVoxel.x == worldVoxel.x) && (entityVoxel.z == worldVoxel.z))
					{
						entitiesToDestroy.emplace_back(entityInstID, entityChunk->position);
					}
				}
			}
		}
	}

	for (const WorldInt3 &worldVoxel : foundRecord->takenQuestItems)
	{
		const CoordInt3 coord = VoxelUtils::worldVoxelToCoord(worldVoxel);
		const EntityChunk *entityChunk = entityChunkManager.findChunkAtPosition(coord.chunk);
		if (entityChunk != nullptr)
		{
			for (const EntityInstanceID entityInstID : entityChunk->entityIDs)
			{
				const EntityInstance &entityInst = entityChunkManager.entities.get(entityInstID);
				const EntityDefinition &entityDef = entityChunkManager.getEntityDef(entityInst.defID);
				if ((entityDef.type == EntityDefinitionType::Item) && (entityDef.item.type == ItemEntityDefinitionType::QuestItem))
				{
					const WorldDouble3 entityPos = entityChunkManager.positions.get(entityInst.positionID);
					const WorldInt3 entityVoxel = VoxelUtils::pointToVoxel(entityPos, ceilingScale);
					if ((entityVoxel.x == worldVoxel.x) && (entityVoxel.z == worldVoxel.z))
					{
						entitiesToDestroy.emplace_back(entityInstID, entityChunk->position);
					}
				}
			}
		}
	}

	for (const WorldInt3 &worldVoxel : foundRecord->removedGroundEntities)
	{
		for (const EntityInstance &entityInst : entityChunkManager.entities.values)
		{
			if (entityInst.isQueuedForDestroy || !entityInst.hasLevelPlacementVoxel)
			{
				continue;
			}

			const EntityDefinition &entityDef = entityChunkManager.getEntityDef(entityInst.defID);
			if (!ShouldPersistEntityRemoval(entityDef))
			{
				continue;
			}

			const WorldInt3 entityVoxel = entityChunkManager.getEntityRemovalVoxel(entityInst, ceilingScale);
			if (!EntityMatchesRemovedVoxel(entityVoxel, worldVoxel))
			{
				continue;
			}

			const WorldDouble3 entityPos = entityChunkManager.positions.get(entityInst.positionID);
			const ChunkInt2 entityChunkPos = VoxelUtils::worldPointToChunk(entityPos);
			entitiesToDestroy.emplace_back(entityInst.instanceID, entityChunkPos);
		}
	}

	for (const auto &pair : entitiesToDestroy)
	{
		entityChunkManager.queueEntityDestroy(pair.first, &pair.second);
	}

	if (!foundRecord->fogChunks.empty())
	{
		for (const SavedFogChunk &savedFog : foundRecord->fogChunks)
		{
			VoxelChunk *chunk = voxelChunkManager.findChunkAtPosition(savedFog.chunkPos);
			if ((chunk != nullptr) && (chunk->fogOfWar.getWidth() == savedFog.width) && (chunk->fogOfWar.getHeight() == savedFog.depth) &&
				(static_cast<int>(savedFog.fogBytes.size()) == savedFog.width * savedFog.depth))
			{
				for (int z = 0; z < savedFog.depth; z++)
				{
					for (int x = 0; x < savedFog.width; x++)
					{
						chunk->fogOfWar.set(x, z, static_cast<double>(savedFog.fogBytes[x + (z * savedFog.width)]) / 255.0);
					}
				}
			}
		}
	}

	if (!foundRecord->automapNotes.empty() && this->automapNoteEntries.empty())
	{
		this->automapNoteEntries = foundRecord->automapNotes;
	}

	if (anyVoxelChanged)
	{
		const Span<const ChunkInt2> activeChunkPositions = sceneManager.chunkManager.getActiveChunkPositions();
		const Span<const ChunkInt2> emptyChunkPositions;
		sceneManager.voxelBoxCombineChunkManager.update(activeChunkPositions, emptyChunkPositions, voxelChunkManager);
		sceneManager.voxelFaceEnableChunkManager.update(activeChunkPositions, emptyChunkPositions, voxelChunkManager);
		sceneManager.voxelFaceCombineChunkManager.update(activeChunkPositions, emptyChunkPositions, voxelChunkManager, sceneManager.voxelFaceEnableChunkManager);
	}
}

MapType GameState::getActiveMapType() const
{
	return this->activeMapDef.getMapType();
}

bool GameState::isActiveMapValid() const
{
	return this->activeMapDef.isValid() && (this->activeLevelIndex >= 0);
}

int GameState::getActiveLevelIndex() const
{
	return this->activeLevelIndex;
}

int GameState::getActiveSkyIndex() const
{
	if (!this->isActiveMapValid())
	{
		DebugLogError("No valid map for obtaining active sky index.");
		return -1;
	}

	return this->activeMapDef.getSkyIndexForLevel(this->activeLevelIndex);
}

const MapDefinition &GameState::getActiveMapDef() const
{
	return this->activeMapDef;
}

double GameState::getActiveCeilingScale() const
{
	if (!this->isActiveMapValid())
	{
		DebugLogError("No valid map for obtaining ceiling scale.");
		return 0.0;
	}

	const LevelInfoDefinition &levelInfoDef = this->activeMapDef.getLevelInfoForLevel(this->activeLevelIndex);
	return levelInfoDef.getCeilingScale();
}

bool GameState::isActiveMapNested() const
{
	return this->prevMapSavedGenInfo.isValid();
}

MapType GameState::getExteriorMapType() const
{
	DebugAssert(this->isActiveMapNested());
	return this->prevMapSavedGenInfo.mapType;
}

ArenaEnvironmentType GameState::getEnvironmentType() const
{
	ArenaEnvironmentType environmentType = ArenaEnvironmentType::City;

	const MapType mapType = this->getActiveMapType();
	if (mapType == MapType::Wilderness)
	{
		environmentType = ArenaEnvironmentType::Wilderness;
	}
	else if (mapType == MapType::Interior)
	{
		const LocationDefinition &locationDef = this->getLocationDefinition();
		const LocationDefinitionType locationType = locationDef.type;
		if (locationType == LocationDefinitionType::MainQuestDungeon)
		{
			environmentType = ArenaEnvironmentType::MainQuestDungeon;
		}
		else if (locationType == LocationDefinitionType::Dungeon)
		{
			environmentType = ArenaEnvironmentType::WorldMapDungeon;
		}
		else if (locationType == LocationDefinitionType::City)
		{
			environmentType = ArenaEnvironmentType::BuildingInterior;
		}
	}

	return environmentType;
}

ArenaBuildingType GameState::getBuildingType() const
{
	const MapType mapType = this->getActiveMapType();
	if (mapType != MapType::Interior)
	{
		return ArenaBuildingType::None;
	}

	const MapDefinition &mapDef = this->getActiveMapDef();
	const MapSubDefinition &mapSubDef = mapDef.getSubDefinition();
	const MapDefinitionInterior &interiorDef = mapSubDef.interior;
	return ArenaTypes::interiorTypeToBuildingType(interiorDef.interiorType);
}

WorldMapInstance &GameState::getWorldMapInstance()
{
	return this->worldMapInst;
}

ProvinceDefinitionID GameState::getProvinceDefID() const
{
	return this->provinceDefID;
}

const ProvinceDefinition &GameState::getProvinceDefinition() const
{
	return ProvinceLibrary::getInstance().getDefinition(this->provinceDefID);
}

const LocationDefinition &GameState::getLocationDefinition() const
{
	const ProvinceDefinition &provinceDef = this->getProvinceDefinition();
	return provinceDef.locations[this->locationIndex];
}

int GameState::getLocationIndex() const
{
	return this->locationIndex;
}

ProvinceInstance &GameState::getProvinceInstance()
{
	return this->worldMapInst.getProvinceFromDefinition(this->provinceDefID);
}

LocationInstance &GameState::getLocationInstance()
{
	ProvinceInstance &provinceInst = this->getProvinceInstance();
	return provinceInst.locations[this->locationIndex];
}

const ProvinceMapUiTravelData *GameState::getTravelData() const
{
	return this->travelData.has_value() ? &(*this->travelData) : nullptr;
}

Span<const ArenaWeatherType> GameState::getWorldMapWeathers() const
{
	return this->worldMapWeathers;
}

int GameState::getLocationGlobalQuarter(ProvinceDefinitionID provinceDefID, int locationIndex) const
{
	const ProvinceLibrary &provinceLibrary = ProvinceLibrary::getInstance();
	const ProvinceDefinition &provinceDef = provinceLibrary.getDefinition(provinceDefID);
	const LocationDefinition &locationDef = provinceDef.locations[locationIndex];
	const Int2 localPoint(locationDef.screenX, locationDef.screenY);
	const Int2 globalPoint = ArenaLocationUtils::getGlobalPoint(localPoint, provinceDef.getGlobalRect());
	const CityDataFile &cityDataFile = BinaryAssetLibrary::getInstance().getCityDataFile();
	return ArenaLocationUtils::getGlobalQuarter(globalPoint, cityDataFile);
}

ArenaWeatherType GameState::getWeatherForLocation(ProvinceDefinitionID provinceDefID, int locationIndex) const
{
	const ProvinceLibrary &provinceLibrary = ProvinceLibrary::getInstance();
	const ProvinceDefinition &provinceDef = provinceLibrary.getDefinition(provinceDefID);
	const LocationDefinition &locationDef = provinceDef.locations[locationIndex];
	const int quarterIndex = this->getLocationGlobalQuarter(provinceDefID, locationIndex);
	DebugAssertIndex(this->worldMapWeathers, quarterIndex);
	ArenaWeatherType weatherType = this->worldMapWeathers[quarterIndex];

	if (locationDef.type == LocationDefinitionType::City)
	{
		// Filter the possible weathers in case it's trying to have snow in a desert.
		const LocationCityDefinition &locationCityDef = locationDef.city;
		const ArenaClimateType climateType = locationCityDef.climateType;
		weatherType = ArenaWeatherUtils::getFilteredWeatherType(weatherType, climateType);
	}

	return weatherType;
}

Date &GameState::getDate()
{
	return this->date;
}

Clock &GameState::getClock()
{
	return this->clock;
}

const Clock &GameState::getClock() const
{
	return this->clock;
}

uint32_t GameState::getArenaMinutes() const
{
	const int64_t days = (static_cast<int64_t>(this->date.getYear()) - 1) * 360 + static_cast<int64_t>(this->date.getMonth()) * 30 + this->date.getDay();
	const int64_t minutes = (days * 1440) + (static_cast<int64_t>(this->clock.hours) * 60) + this->clock.minutes;
	return static_cast<uint32_t>(minutes);
}

double GameState::getDayPercent() const
{
	return this->clock.getDayPercent();
}

double GameState::getChasmAnimPercent() const
{
	const double percent = this->chasmAnimSeconds / ArenaVoxelUtils::CHASM_ANIM_SECONDS;
	return std::clamp(percent, 0.0, Constants::JustBelowOne);
}

const WeatherDefinition &GameState::getWeatherDefinition() const
{
	return this->weatherDef;
}

const WeatherInstance &GameState::getWeatherInstance() const
{
	return this->weatherInst;
}

bool GameState::isFogActive() const
{
	const MapType mapType = this->getActiveMapType();
	if (mapType == MapType::Interior)
	{
		const int skyIndex = this->getActiveSkyIndex();
		const SkyInfoDefinition &skyInfoDef = this->activeMapDef.getSkyInfoForSky(skyIndex);
		return skyInfoDef.isOutdoorDungeon();
	}
	else
	{
		const bool canDaytimeFogBeActive = ArenaClockUtils::isDaytimeFogActive(this->clock);
		const WeatherType activeWeatherType = this->getWeatherDefinition().type;
		return canDaytimeFogBeActive && ((activeWeatherType == WeatherType::Overcast) || (activeWeatherType == WeatherType::Snow));
	}
}

void GameState::setTravelData(std::optional<ProvinceMapUiTravelData> travelData)
{
	this->travelData = std::move(travelData);
}

void GameState::clearMaps()
{
	this->activeMapDef.clear();
	this->activeLevelIndex = -1;
	this->prevMapSavedGenInfo.clear();
	this->prevMapReturnCoord = std::nullopt;
	this->nextMapDef.clear();
	this->nextMapPlayerStartOffset = VoxelInt2::Zero;
	this->nextMapDefLocationIDs = std::nullopt;
	this->nextMapDefWeatherDef = std::nullopt;
	this->nextMapClearsPrevious = false;
	this->nextLevelIndex = -1;
	this->nextMusicFunc = SceneChangeMusicFunc();
	this->nextJingleMusicFunc = SceneChangeMusicFunc();
	this->combatResults.clear();
	this->queuedEntityInitInfos.clear();
	this->pendingRiddleCoord = std::nullopt;
	this->guardSpawnState.clearQueue();
}

void GameState::updateWeatherList(ArenaRandom &random, const ExeData &exeData)
{
	const int seasonIndex = this->date.getSeason();

	const size_t weatherCount = std::size(this->worldMapWeathers);
	const auto &climates = exeData.locations.climates;
	DebugAssert(std::size(climates) == weatherCount);

	for (size_t i = 0; i < weatherCount; i++)
	{
		const int climateIndex = climates[i];
		const int variantIndex = [&random]()
		{
			// 40% for 2, 20% for 1, 20% for 3, 10% for 0, and 10% for 4.
			const int val = random.next() % 100;

			if (val >= 60)
			{
				return 2;
			}
			else if (val >= 40)
			{
				return 1;
			}
			else if (val >= 20)
			{
				return 3;
			}
			else if (val >= 10)
			{
				return 0;
			}
			else
			{
				return 4;
			}
		}();

		const int weatherTableIndex = (climateIndex * 20) + (seasonIndex * 5) + variantIndex;
		const auto &weatherTable = exeData.locations.weatherTable;
		DebugAssertIndex(weatherTable, weatherTableIndex);
		this->worldMapWeathers[i] = static_cast<ArenaWeatherType>(weatherTable[weatherTableIndex]);
	}
}

bool GameState::isCamping() const
{
	return this->campingState.isCamping();
}

void GameState::setCampingManualHours(int hours)
{
	this->campingState.setManualHours(hours);
}

void GameState::setCampingUntilHealed()
{
	this->campingState.setUntilHealed();
}

void GameState::clearCampingState()
{
	this->campingState.clear();
}

bool GameState::canUseTavernRentedRoomForCamping() const
{
	const MapType mapType = this->getActiveMapType();
	if (mapType != MapType::Interior)
	{
		return false;
	}

	const MapDefinitionInterior &mapDefInterior = this->activeMapDef.getSubDefinition().interior;
	if (mapDefInterior.interiorType != ArenaInteriorType::Tavern)
	{
		return false;
	}

	const int doorOffset = mapDefInterior.doorVoxelOffset.has_value() ? static_cast<int>(*mapDefInterior.doorVoxelOffset) : -1;
	return this->tavernRentedRoomState.matchesLocation(this->provinceDefID, this->locationIndex, doorOffset);
}

void GameState::setTavernRentedRoom(int roomType, int hours)
{
	int doorOffset = -1;
	if (this->getActiveMapType() == MapType::Interior)
	{
		const MapDefinitionInterior &mapDefInterior = this->activeMapDef.getSubDefinition().interior;
		if (mapDefInterior.doorVoxelOffset.has_value())
		{
			doorOffset = static_cast<int>(*mapDefInterior.doorVoxelOffset);
		}
	}

	this->tavernRentedRoomState.setRentedRoom(roomType, hours, this->provinceDefID, this->locationIndex, doorOffset);
}

void GameState::clearTavernRentedRoomState()
{
	this->tavernRentedRoomState.clear();
}

void GameState::addCombatVoxelResult(WorldInt3 voxel, CombatResultSourceType sourceType)
{
	CombatVoxelResult result;
	result.init(voxel, sourceType);
	this->combatResults.voxelResults.emplace_back(std::move(result));
}

void GameState::addCombatEntityResult(EntityInstanceID entityInstID, CombatResultSourceType sourceType, EntityInstanceID sourceEntityInstID)
{
	CombatEntityResult result;
	result.init(entityInstID, sourceType, sourceEntityInstID);
	this->combatResults.entityResults.emplace_back(std::move(result));
}

void GameState::queueEntityInstantiate(const EntityInitInfo &initInfo)
{
	this->queuedEntityInitInfos.emplace_back(initInfo);
}

int GameState::spawnEncounterEnemies(Game &game, const EntityEncounterSpawnInfo &spawnInfo) const
{
	const Player &player = game.player;
	ArenaRandom &arenaRandom = game.arenaRandom;
	SceneManager &sceneManager = game.sceneManager;
	const VoxelChunkManager &voxelChunkManager = sceneManager.voxelChunkManager;
	const MapType mapType = this->getActiveMapType();
	const double ceilingScale = this->getActiveCeilingScale();
	const WorldDouble3 playerFeetPosition = player.getFeetPosition();
	const WorldInt3 playerFeetVoxel = VoxelUtils::pointToVoxel(playerFeetPosition, ceilingScale);
	const OriginalInt2 playerFeetVoxelOriginalXZ = VoxelUtils::worldVoxelToOriginalVoxel(playerFeetVoxel.getXZ());
	const OriginalInt2 originalPlayerPositionArenaUnits = GameWorldUiModel::getOriginalPlayerPositionArenaUnits(playerFeetPosition, mapType);
	const int16_t originalPlayerPositionArenaUnitsX = static_cast<int16_t>(originalPlayerPositionArenaUnits.y);
	const int16_t originalPlayerPositionArenaUnitsZ = static_cast<int16_t>(originalPlayerPositionArenaUnits.x);

	const EntityDefinitionLibrary &entityDefLibrary = EntityDefinitionLibrary::getInstance();
	const EntityDefID spawnEntityDefID = entityDefLibrary.findDefinitionIdIf(spawnInfo.entityDefPredicate);
	const EntityDefinition &spawnEntityDef = entityDefLibrary.getDefinition(spawnEntityDefID);
	const EntityAnimationDefinition &spawnAnimDef = spawnEntityDef.animDef;

	DebugAssert(spawnEntityDef.type == EntityDefinitionType::Enemy);
	const bool isCreature = spawnEntityDef.enemy.type == EnemyEntityDefinitionType::Creature;

	int actualSpawnCount = 0;
	for (int i = 0; i < spawnInfo.count; i++)
	{
		bool foundValidSpawnVoxel = false;
		WorldInt2 spawnWorldVoxelXZ;
		for (int attempt = 0; attempt < 16; attempt++)
		{
			const ArenaEntitySpawnPoint spawnPositionArenaUnits = ArenaEntityUtils::findRandomSpawnLocationAroundPlayer(originalPlayerPositionArenaUnitsX, originalPlayerPositionArenaUnitsZ, arenaRandom);
			const OriginalInt2 playerToSpawnOriginalVoxel(
				(spawnPositionArenaUnits.x - originalPlayerPositionArenaUnitsX) / 128,
				(spawnPositionArenaUnits.z - originalPlayerPositionArenaUnitsZ) / 128);
			const OriginalInt2 spawnOriginalVoxel(
				playerFeetVoxelOriginalXZ.x + playerToSpawnOriginalVoxel.x,
				playerFeetVoxelOriginalXZ.y + playerToSpawnOriginalVoxel.y);
			const WorldInt2 candidateWorldVoxelXZ = VoxelUtils::originalVoxelToWorldVoxel(spawnOriginalVoxel);
			const WorldInt3 candidateWorldVoxel(candidateWorldVoxelXZ.x, 1, candidateWorldVoxelXZ.y);
			const CoordInt3 candidateVoxelCoord = VoxelUtils::worldVoxelToCoord(candidateWorldVoxel);
			const VoxelChunk *candidateVoxelChunk = voxelChunkManager.findChunkAtPosition(candidateVoxelCoord.chunk);
			if (candidateVoxelChunk == nullptr)
			{
				continue;
			}

			const VoxelInt3 candidateVoxel = candidateVoxelCoord.voxel;
			const VoxelShapeDefID candidateVoxelShapeDefID = candidateVoxelChunk->shapeDefIDs.get(candidateVoxel.x, 1, candidateVoxel.z);
			const VoxelTraitsDefID candidateFloorVoxelTraitsDefID = candidateVoxelChunk->traitsDefIDs.get(candidateVoxel.x, 0, candidateVoxel.z);
			const VoxelShapeDefinition &candidateVoxelShapeDef = candidateVoxelChunk->shapeDefs[candidateVoxelShapeDefID];
			const VoxelTraitsDefinition &candidateFloorVoxelTraitsDef = candidateVoxelChunk->traitsDefs[candidateFloorVoxelTraitsDefID];
			const bool isCandidateValid = candidateVoxelShapeDef.mesh.isEmpty() && (candidateFloorVoxelTraitsDef.type == ArenaVoxelType::Floor);
			if (isCandidateValid)
			{
				spawnWorldVoxelXZ = candidateWorldVoxelXZ;
				foundValidSpawnVoxel = true;
				break;
			}
		}

		if (!foundValidSpawnVoxel)
		{
			continue;
		}

		const WorldDouble2 spawnFeetPositionXZ = VoxelUtils::getVoxelCenter(spawnWorldVoxelXZ);
		const WorldDouble3 spawnFeetPosition(spawnFeetPositionXZ.x, ceilingScale, spawnFeetPositionXZ.y);

		EntityInitInfo spawnEntityInitInfo;
		spawnEntityInitInfo.defID = spawnEntityDefID;
		spawnEntityInitInfo.feetPosition = spawnFeetPosition;
		spawnEntityInitInfo.initialAnimStateIndex = *spawnAnimDef.findStateIndex(spawnAnimDef.initialStateName);
		spawnEntityInitInfo.isSensorCollider = false;
		spawnEntityInitInfo.canBeKilled = true;
		spawnEntityInitInfo.direction = CardinalDirection::North3D;

		if (!isCreature)
		{
			spawnEntityInitInfo.humanEnemyLevel = spawnInfo.level;
		}
		
		spawnEntityInitInfo.hasInventory = true;
		spawnEntityInitInfo.hasCreatureSound = isCreature;

		if (spawnInfo.isCityGuards())
		{
			spawnEntityInitInfo.guardType = spawnInfo.guardType;
		}

		Renderer &renderer = game.renderer;
		EntityChunkManager &entityChunkManager = sceneManager.entityChunkManager;
		entityChunkManager.createEntity(spawnEntityInitInfo, game.random, game.physicsSystem, renderer);

		RenderEntityManager &renderEntityManager = sceneManager.renderEntityManager;
		renderEntityManager.loadMaterialsForEntity(spawnEntityDefID, game.textureManager, renderer);

		if (spawnInfo.isCityGuards())
		{
			const bool isFirstSpawnedGuard = actualSpawnCount == 0;
			if (isFirstSpawnedGuard)
			{
				const char *guardSpawnSfxName = spawnInfo.isResponseToViolence ? ArenaSoundName::Halt : ArenaSoundName::StopThief;

				AudioManager &audioManager = game.audioManager;
				audioManager.playSoundOneShot(guardSpawnSfxName);
			}
		}

		actualSpawnCount++;
	}

	return actualSpawnCount;
}

EntityInstanceID GameState::spawnQuestEnemy(Game &game, int spawnID, int level, const WorldDouble2 &feetPositionXZ) const
{
	const EntityDefinitionLibrary &entityDefLibrary = EntityDefinitionLibrary::getInstance();
	const EntityDefID spawnEntityDefID = entityDefLibrary.findDefinitionIdIf(MakeOriginalSpawnEntityDefinitionPredicate(spawnID));
	if (spawnEntityDefID < 0)
	{
		return -1;
	}

	const EntityDefinition &spawnEntityDef = entityDefLibrary.getDefinition(spawnEntityDefID);
	const EntityAnimationDefinition &spawnAnimDef = spawnEntityDef.animDef;
	const std::optional<int> initialStateIndex = spawnAnimDef.findStateIndex(spawnAnimDef.initialStateName);
	if ((spawnEntityDef.type != EntityDefinitionType::Enemy) || !initialStateIndex.has_value())
	{
		return -1;
	}

	const bool isCreature = spawnEntityDef.enemy.type == EnemyEntityDefinitionType::Creature;
	EntityInitInfo initInfo;
	initInfo.defID = spawnEntityDefID;
	initInfo.feetPosition = WorldDouble3(feetPositionXZ.x, this->getActiveCeilingScale(), feetPositionXZ.y);
	initInfo.initialAnimStateIndex = *initialStateIndex;
	initInfo.isSensorCollider = false;
	initInfo.canBeKilled = true;
	initInfo.direction = CardinalDirection::North3D;
	if (!isCreature)
	{
		initInfo.humanEnemyLevel = level;
	}

	initInfo.hasInventory = true;
	initInfo.hasCreatureSound = isCreature;

	SceneManager &sceneManager = game.sceneManager;
	const EntityInstanceID entityInstID = sceneManager.entityChunkManager.createEntity(initInfo, game.random, game.physicsSystem, game.renderer);
	sceneManager.renderEntityManager.loadMaterialsForEntity(spawnEntityDefID, game.textureManager, game.renderer);
	return entityInstID;
}

void GameState::queueCityGuardEncounter(Game &game, bool isViolence)
{
	if (this->guardSpawnState.isQueued())
	{
		return;
	}

	constexpr double originalSecondsPerFrame = 1.0 / static_cast<double>(ArenaRenderUtils::FRAMES_PER_SECOND);
	constexpr int originalGameUpdatesTillGuardSpawn = 15;
	constexpr double originalSecondsTillGuardSpawn = originalSecondsPerFrame * static_cast<double>(originalGameUpdatesTillGuardSpawn);
	this->guardSpawnState.secondsTillSpawn = originalSecondsTillGuardSpawn;

	this->guardSpawnState.spawnFunc = [this, &game, isViolence]()
	{
		const Player &player = game.player;
		EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		ArenaRandom &arenaRandom = game.arenaRandom;

		if (isViolence)
		{
			if (!ArenaEntityUtils::doGuardsAppearForViolence(player.level - 1, arenaRandom))
			{
				DebugLog("Not spawning guards for violence because of random chance.");
				return;
			}
		}
		else
		{
			if (!ArenaEntityUtils::doGuardsAppearForTheft(exeData.thieving.thievingEntranceNoGuardsChance, arenaRandom))
			{
				DebugLog("Not spawning guards for theft because of random chance.");
				return;
			}
		}		

		const LocationDefinition &locationDef = this->getLocationDefinition();
		const LocationCityDefinition &cityDef = locationDef.city;
		const ArenaCityType cityType = cityDef.type;
		const int guardType = ArenaEntityUtils::getGuardType(exeData, arenaRandom);
		const int guardLevel = ArenaEntityUtils::getGuardLevel(cityType, guardType, exeData, arenaRandom);
		const int guardCount = ArenaEntityUtils::getNumberOfGuardsToSpawn(arenaRandom);

		EntityEncounterSpawnInfo encounterSpawnInfo;
		encounterSpawnInfo.initCityGuards(guardType, isViolence, guardLevel, guardCount);
		const int successfulSpawnCount = this->spawnEncounterEnemies(game, encounterSpawnInfo);

		if (successfulSpawnCount > 0)
		{
			const EntityInstancePredicate removeEntityForCrimePredicate = [&entityChunkManager](const EntityInstance &entityInst)
			{
				const EntityDefinition &entityDef = entityChunkManager.getEntityDef(entityInst.defID);
				const EntityDefinitionType entityDefType = entityDef.type;
				bool shouldDestroyEntity = false;
				if (entityDefType == EntityDefinitionType::Citizen)
				{
					shouldDestroyEntity = true;
				}
				else if (entityDefType == EntityDefinitionType::StaticNPC)
				{
					const StaticNpcEntityDefinition &staticNpcEntityDef = entityDef.staticNpc;
					const StaticNpcEntityDefinitionType staticNpcEntityDefType = staticNpcEntityDef.type;
					shouldDestroyEntity = (staticNpcEntityDefType == StaticNpcEntityDefinitionType::Shopkeeper) || (staticNpcEntityDefType == StaticNpcEntityDefinitionType::TavernPatron);
				}

				return shouldDestroyEntity;
			};

			// Clear entities who are sensitive to crime.
			entityChunkManager.queueEntitiesDestroyIf(removeEntityForCrimePredicate);
		}
	};
}

Span<const DialogueDirectionsDetailEntry> GameState::getAutomapDirectionsDetailEntries() const
{
	return this->automapDirectionsDetailEntries;
}

void GameState::addAutomapDirectionsDetailEntry(const std::string &buildingName, WorldInt3 worldVoxel)
{
	DialogueDirectionsDetailEntry entry(buildingName, worldVoxel);
	const auto existingIter = std::find_if(this->automapDirectionsDetailEntries.begin(), this->automapDirectionsDetailEntries.end(),
		[&entry](const DialogueDirectionsDetailEntry &currentEntry)
	{
		return currentEntry.entranceWorldVoxel == entry.entranceWorldVoxel;
	});

	if (existingIter == this->automapDirectionsDetailEntries.end())
	{
		this->automapDirectionsDetailEntries.emplace_back(std::move(entry));
	}
}

void GameState::clearAutomapDirectionsDetailEntries()
{
	this->automapDirectionsDetailEntries.clear();
}

Span<const AutomapNoteEntry> GameState::getAutomapNoteEntries() const
{
	return this->automapNoteEntries;
}

void GameState::addAutomapNoteEntry(Int2 position, const std::string &text, bool inGameWorld)
{
	AutomapNoteEntry entry;
	entry.position = position;
	entry.text = text;
	entry.inGameWorld = inGameWorld;
	this->automapNoteEntries.emplace_back(std::move(entry));
}

void GameState::clearAutomapNoteEntries()
{
	this->automapNoteEntries.clear();
}

bool GameState::hasFailedLockpick(const WorldInt3 &worldVoxel) const
{
	return std::find(this->failedLockpickVoxels.begin(), this->failedLockpickVoxels.end(), worldVoxel) != this->failedLockpickVoxels.end();
}

void GameState::recordFailedLockpick(const WorldInt3 &worldVoxel)
{
	constexpr size_t MaxFailedLockpickSlots = 32;
	if (!this->hasFailedLockpick(worldVoxel) && (this->failedLockpickVoxels.size() < MaxFailedLockpickSlots))
	{
		this->failedLockpickVoxels.emplace_back(worldVoxel);
	}
}

void GameState::clearFailedLockpicks()
{
	this->failedLockpickVoxels.clear();
}

void GameState::applyPendingSceneChange(Game &game, JPH::PhysicsSystem &physicsSystem, double dt)
{
	this->clearFailedLockpicks();
	Player &player = game.player;
	const PendingLoadedGameState loadedState = std::move(this->pendingLoadedState);
	this->pendingLoadedState.clear();

	if (!loadedState.active && this->isActiveMapValid())
	{
		this->snapshotActiveLevelAutomap(game);
	}

	const VoxelDouble2 startOffsetReal(
		static_cast<SNDouble>(this->nextMapPlayerStartOffset.x),
		static_cast<WEDouble>(this->nextMapPlayerStartOffset.y));

	if (this->hasPendingMapDefChange())
	{
		if (!this->nextMapClearsPrevious)
		{
			if (this->activeMapDef.isValid())
			{
				this->prevMapSavedGenInfo.mapType = this->activeMapDef.getMapType();

				const LocationDefinition &locationDef = this->getLocationDefinition();
				const ProvinceDefinition &provinceDef = this->getProvinceDefinition();

				DebugAssert(locationDef.type == LocationDefinitionType::City);
				const LocationCityDefinition &locationCityDef = locationDef.city;				

				if (this->prevMapSavedGenInfo.mapType == MapType::City)
				{
					this->prevMapSavedGenInfo.cityInfo.init(locationCityDef, provinceDef.originalProvinceIndex);
				}
				else
				{
					this->prevMapSavedGenInfo.wildInfo.init(locationCityDef, locationCityDef.citySeed);
				}
			}
		}

		this->activeMapDef.clear();

		const bool shouldPopReturnCoord = this->prevMapReturnCoord.has_value() && this->nextMapClearsPrevious;
		this->nextMapClearsPrevious = false;

		if (this->nextMapDefLocationIDs.has_value())
		{
			this->provinceDefID = this->nextMapDefLocationIDs->provinceDefID;
			this->locationIndex = this->nextMapDefLocationIDs->locationID;
			this->nextMapDefLocationIDs = std::nullopt;
		}

		const std::optional<int> &nextMapStartLevelIndex = this->nextMapDef.getStartLevelIndex();
		this->activeLevelIndex = nextMapStartLevelIndex.value_or(0);

		this->activeMapDef = std::move(this->nextMapDef);
		this->nextMapDef.clear();

		if (loadedState.active)
		{
			const int maxLevelIndex = std::max(0, this->activeMapDef.getLevels().getCount() - 1);
			this->activeLevelIndex = std::clamp(loadedState.activeLevelIndex, 0, maxLevelIndex);
		}

		if (this->activeMapDef.getMapType() == MapType::City)
		{
			const ProvinceDefinition &arrivedProvinceDef = this->getProvinceDefinition();
			ArenaEntityUtils::refreshCityQuests(player, this->activeMapDef, this->provinceDefID, this->locationIndex,
				arrivedProvinceDef.originalProvinceIndex, player.level, this->getArenaMinutes(), arrivedProvinceDef,
				game.textureManager, this->date.getMonth(), this->getWorldMapWeathers());
		}

		if (this->nextMapDefWeatherDef.has_value())
		{
			this->weatherDef = std::move(*this->nextMapDefWeatherDef);
			this->nextMapDefWeatherDef = std::nullopt;
		}

		CoordDouble2 startCoord;
		if (this->nextMapStartCoord.has_value())
		{
			const VoxelInt2 startVoxelXZ = this->nextMapStartCoord->voxel;
			startCoord = CoordDouble2(this->nextMapStartCoord->chunk, VoxelUtils::getVoxelCenter(startVoxelXZ));
			this->nextMapStartCoord = std::nullopt;
		}
		else if (shouldPopReturnCoord)
		{
			const VoxelInt2 returnVoxelXZ = this->prevMapReturnCoord->voxel.getXZ();
			startCoord = CoordDouble2(this->prevMapReturnCoord->chunk, VoxelUtils::getVoxelCenter(returnVoxelXZ));
			this->prevMapReturnCoord = std::nullopt;
		}
		else if (this->activeMapDef.getStartPointCount() > 0)
		{
			const WorldDouble2 startPoint = this->activeMapDef.getStartPoint(0);
			startCoord = VoxelUtils::worldPointToCoord(startPoint);
		}
		else
		{
			DebugLogWarning("No valid start coord for map definition change.");
		}

		const double ceilingScale = this->getActiveCeilingScale();

		if (loadedState.active)
		{
			player.setPhysicsPositionRelativeToFeet(loadedState.playerFeetPosition);
			player.setCameraFrameFromAngles(loadedState.playerAngleX, loadedState.playerAngleY);

			if (loadedState.hasPrevMapReturn)
			{
				const LocationDefinition &locDef = this->getLocationDefinition();
				const ProvinceDefinition &provDef = this->getProvinceDefinition();
				if (locDef.type == LocationDefinitionType::City)
				{
					this->prevMapSavedGenInfo.mapType = loadedState.prevMapType;
					if (loadedState.prevMapType == MapType::City)
					{
						this->prevMapSavedGenInfo.cityInfo.init(locDef.city, provDef.originalProvinceIndex);
					}
					else if (loadedState.prevMapType == MapType::Wilderness)
					{
						this->prevMapSavedGenInfo.wildInfo.init(locDef.city, locDef.city.citySeed);
					}
					this->prevMapReturnCoord = loadedState.prevMapReturnCoord;
				}
			}
		}
		else
		{
			const CoordDouble3 newPlayerFeetCoord(
				startCoord.chunk,
				VoxelDouble3(startCoord.point.x + startOffsetReal.x, ceilingScale, startCoord.point.y + startOffsetReal.y));
			player.setPhysicsPositionRelativeToFeet(VoxelUtils::coordToWorldPoint(newPlayerFeetCoord));
		}

		this->nextMapPlayerStartOffset = VoxelInt2::Zero;
	}
	else if (this->hasPendingLevelIndexChange())
	{
		this->activeLevelIndex = this->nextLevelIndex;
		this->nextLevelIndex = -1;

		const double ceilingScale = this->getActiveCeilingScale();

		// Can't rely on player being inside transition voxel now due to physics simulation/colliders.
		// Manually set position based on transition voxel + start offset.
		const CoordDouble3 oldPlayerEyeCoord = player.getEyeCoord();
		const ChunkInt2 oldPlayerChunk = player.getEyeCoord().chunk;
		const CoordInt2 newPlayerVoxelCoord = ChunkUtils::recalculateCoord(oldPlayerChunk, this->nextMapLevelTransitionVoxel + this->nextMapPlayerStartOffset);
		const VoxelDouble2 newPlayerPositionXZ = VoxelUtils::getVoxelCenter(newPlayerVoxelCoord.voxel);
		const CoordDouble3 newPlayerFeetCoord(
			newPlayerVoxelCoord.chunk,
			VoxelDouble3(newPlayerPositionXZ.x, ceilingScale, newPlayerPositionXZ.y));

		player.setPhysicsPositionRelativeToFeet(VoxelUtils::coordToWorldPoint(newPlayerFeetCoord));

		const WorldDouble3 newPlayerEyePosition = player.getEyePosition();
		player.lookAt(newPlayerEyePosition + Double3(startOffsetReal.x, 0.0, startOffsetReal.y));

		this->nextMapLevelTransitionVoxel = VoxelInt2::Zero;
		this->nextMapPlayerStartOffset = VoxelInt2::Zero;
	}
	else
	{
		DebugNotImplementedMsg("Unhandled scene change case.");
	}

	player.setPhysicsVelocity(Double3::Zero);

	TextureManager &textureManager = game.textureManager;
	const Window &window = game.window;
	Renderer &renderer = game.renderer;
	SceneManager &sceneManager = game.sceneManager;

	const WorldDouble3 playerPosition = player.getEyePosition();
	const ChunkInt2 playerChunk = VoxelUtils::worldPointToChunk(playerPosition);

	// Clear and re-populate scene immediately so it's ready for rendering this frame (otherwise we get a black frame).
	const Options &options = game.options;
	ChunkManager &chunkManager = sceneManager.chunkManager;
	chunkManager.clear();
	chunkManager.update(playerChunk, options.getMisc_ChunkDistance());

	sceneManager.voxelChunkManager.clear();
	sceneManager.entityChunkManager.clear(physicsSystem, renderer);
	player.vehicleState.clear();
	sceneManager.voxelBoxCombineChunkManager.recycleAllChunks();
	sceneManager.voxelFaceEnableChunkManager.recycleAllChunks();
	sceneManager.voxelFaceCombineChunkManager.recycleAllChunks();
	sceneManager.collisionChunkManager.clear(physicsSystem);
	sceneManager.voxelFrustumCullingChunkManager.recycleAllChunks();
	sceneManager.entityVisChunkManager.recycleAllChunks();
	sceneManager.renderVoxelChunkManager.unloadScene(renderer);
	sceneManager.renderEntityManager.unloadScene(renderer);
	
	sceneManager.skyInstance.clear();
	sceneManager.skyVisManager.clear();
	sceneManager.renderLightManager.unloadScene(renderer);
	sceneManager.renderSkyManager.unloadScene(renderer);
	sceneManager.renderWeatherManager.unloadScene();

	const MapType activeMapType = this->getActiveMapType();
	const int activeSkyIndex = this->getActiveSkyIndex();
	const SkyDefinition &activeSkyDef = this->activeMapDef.getSky(activeSkyIndex);
	const SkyInfoDefinition &activeSkyInfoDef = this->activeMapDef.getSkyInfoForSky(activeSkyIndex);

	sceneManager.skyInstance.init(activeSkyDef, activeSkyInfoDef, this->date.getDay(), textureManager);
	sceneManager.renderEntityManager.loadScene(textureManager, renderer);
	sceneManager.renderLightManager.loadScene(renderer);
	sceneManager.renderSkyManager.loadScene(sceneManager.skyInstance, activeSkyInfoDef, textureManager, renderer);
	sceneManager.renderWeatherManager.loadScene();

	const BinaryAssetLibrary &binaryAssetLibrary = BinaryAssetLibrary::getInstance();
	this->weatherInst.init(this->weatherDef, this->clock, binaryAssetLibrary.getExeData(), game.random, textureManager);

	this->queuedEntityInitInfos.clear();
	this->pendingRiddleCoord = std::nullopt;
	this->guardSpawnState.clearQueue();
	this->automapDirectionsDetailEntries.clear();
	this->automapNoteEntries.clear();
	if (loadedState.active)
	{
		this->automapDirectionsDetailEntries = loadedState.automapDirections;
		this->automapNoteEntries = loadedState.automapNotes;
		this->failedLockpickVoxels = loadedState.failedLockpickVoxels;
	}

	const double tallPixelRatio = RendererUtils::getTallPixelRatio(options.getGraphics_TallPixelCorrection());
	RenderCamera renderCamera;
	renderCamera.init(playerPosition, player.angleX, player.angleY, options.getGraphics_VerticalFOV(), window.getSceneViewAspectRatio(), tallPixelRatio);

	constexpr bool isFloatingOriginChanged = false; // Don't need special handling when everything is already dirty.

	this->tickVoxels(0.0, game);
	if (loadedState.active && !loadedState.fogChunks.empty())
	{
		VoxelChunkManager &voxelChunkManager = sceneManager.voxelChunkManager;
		for (const SavedFogChunk &savedFog : loadedState.fogChunks)
		{
			VoxelChunk *chunk = voxelChunkManager.findChunkAtPosition(savedFog.chunkPos);
			if ((chunk != nullptr) && (chunk->fogOfWar.getWidth() == savedFog.width) && (chunk->fogOfWar.getHeight() == savedFog.depth) &&
				(static_cast<int>(savedFog.fogBytes.size()) == savedFog.width * savedFog.depth))
			{
				for (int z = 0; z < savedFog.depth; z++)
				{
					for (int x = 0; x < savedFog.width; x++)
					{
						chunk->fogOfWar.set(x, z, static_cast<double>(savedFog.fogBytes[x + (z * savedFog.width)]) / 255.0);
					}
				}
			}
		}
	}
	this->tickEntitiesPrePhysicsStep(0.0, game);
	GameWorldUI::placeQuestFlats(game);
	this->applyActiveLevelState(game);
	this->tickEntitiesPostPhysicsStep(game);
	this->tickCollision(0.0, physicsSystem, game);
	this->tickSky(0.0, game);
	this->tickVisibility(renderCamera, game);
	this->tickRendering(0.0, renderCamera, isFloatingOriginChanged, game);

	if (this->nextMusicFunc)
	{
		const MusicDefinition *musicDef = this->nextMusicFunc(game);
		const MusicDefinition *jingleMusicDef = nullptr;
		if (this->nextJingleMusicFunc)
		{
			jingleMusicDef = this->nextJingleMusicFunc(game);
		}

		AudioManager &audioManager = game.audioManager;
		audioManager.setMusic(musicDef, jingleMusicDef);

		this->nextMusicFunc = SceneChangeMusicFunc();
		this->nextJingleMusicFunc = SceneChangeMusicFunc();
	}
}

void GameState::tickGameClock(double dt, Game &game)
{
	DebugAssert(dt >= 0.0);

	const Clock prevClock = this->clock;
	const bool isPlayerCamping = this->isCamping();
	const double timeScale = ArenaClockUtils::GameSecondsPerRealTimeSecond * (isPlayerCamping ? ArenaClockUtils::CampingTimeScale : 1.0);
	const double scaledDt = dt * timeScale;
	this->clock.incrementTime(scaledDt);
	const int prevHour = prevClock.hours;
	const int newHour = this->clock.hours;

	if (this->clock.isDayChanged)
	{
		this->date.incrementDay();
		this->updateWeatherList(game.arenaRandom, BinaryAssetLibrary::getInstance().getExeData());
		GameWorldUI::expireErrands();

		// 0000:172E: Knight (originalClassIndex 0x11) repairs non-accessory, non-stackable, non-artifact gear by level * 10 daily.
		Player &mutPlayer = game.player;
		const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(mutPlayer.charClassDefID);
		if (charClassDef.originalClassIndex == 0x11)
		{
			const int repairAmount = std::max(mutPlayer.level, 1) * 10;
			const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
			for (int i = 0; i < mutPlayer.inventory.getTotalSlotCount(); i++)
			{
				ItemInstance &slot = mutPlayer.inventory.getSlot(i);
				if (!slot.isValid() || (slot.maxCondition == 0) || (slot.condition >= slot.maxCondition))
				{
					continue;
				}

				const ItemDefinition &def = itemLibrary.getDefinition(slot.defID);
				if (def.isStackable || def.isArtifact || (def.type == ItemType::Accessory) || (def.type == ItemType::Trinket))
				{
					continue;
				}

				const int gap = static_cast<int>(slot.maxCondition) - static_cast<int>(slot.condition);
				slot.condition = static_cast<uint16_t>(slot.condition + std::min(repairAmount, gap));
			}
		}
	}

	const int currentDay = this->date.getDay();
	const bool isNightForEncounters = ArenaClockUtils::isNightForEncounters(newHour);
	const ArenaEnvironmentType environmentType = this->getEnvironmentType();
	const ArenaBuildingType buildingType = this->getBuildingType();
	const Player &player = game.player;
	const WorldDouble3 playerPosition = player.getEyePosition();
	const MapDefinition &activeMapDef = this->getActiveMapDef();
	const MapType activeMapType = activeMapDef.getMapType();
	const EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	ArenaRandom &arenaRandom = game.arenaRandom;

	bool canAttemptEnemyEncounterThisHour = false;
	if (this->clock.isHourChanged)
	{
		canAttemptEnemyEncounterThisHour = ArenaEntityUtils::isEnemyEncounterAllowedOnHourChanged(environmentType, isPlayerCamping, player.groundState.onRaisedPlatform);

		GameWorldUI::expireProvinceQuests();
	}

	// Advance camping by full elapsed in-game hours (3600 game seconds each) so rest heals 1x/hour and manual hours don't truncate at clock hour boundaries.
	const bool hadRentedRoomInThisTavern = this->canUseTavernRentedRoomForCamping();
	const int activeTavernRoomType = hadRentedRoomInThisTavern ? this->tavernRentedRoomState.roomType : 0;
	if (this->isCamping())
	{
		this->campingState.elapsedGameSeconds += scaledDt;
		while (this->isCamping() && (this->campingState.elapsedGameSeconds >= 3600.0))
		{
			this->campingState.elapsedGameSeconds -= 3600.0;
			game.player.applyRestHealing(1, activeTavernRoomType, exeData);

			if (this->campingState.manualHoursRemaining > 0)
			{
				this->campingState.manualHoursRemaining--;
				if (this->campingState.manualHoursRemaining == 0)
				{
					if (!GameWorldUI::tryStaffDream(game, exeData.camping.doneRestingWakeUp))
					{
						GameWorldUI::showTextPopUp(exeData.camping.doneRestingWakeUp.c_str(), ArenaFontName::A, GameWorldUiView::StatusPopUpTextAlignment);
					}

					this->campingState.clear();
				}
			}
			else if (this->campingState.isCampingUntilHealed)
			{
				this->campingState.untilHealedHoursAccumulated++;
				if (!game.player.canRestUntilHealed())
				{
					if (!GameWorldUI::tryStaffDream(game, exeData.camping.doneRestingHealed))
					{
						GameWorldUI::showTextPopUp(exeData.camping.doneRestingHealed.c_str(), ArenaFontName::A, GameWorldUiView::StatusPopUpTextAlignment);
					}

					this->campingState.clear();
				}
			}
		}
	}

	bool canAttemptEnemyEncounterThisMinute = false;
	if (this->clock.isMinuteChanged)
	{
		const bool areCitizensPresent = !isNightForEncounters || entityChunkManager.anyCitizensNearby(playerPosition);
		canAttemptEnemyEncounterThisMinute = ArenaEntityUtils::isEnemyEncounterAllowedOnMinuteChanged(environmentType, areCitizensPresent, isPlayerCamping, player.groundState.onRaisedPlatform);
		GameWorldUI::tickQuestAmbush(game);

		// 29CF:0C81: Creatures with aura flag (creatureDiseaseChances == -2 / 0xFE, e.g. Fire Daemon) burn nearby player.
		if (!isPlayerCamping && !game.options.getMisc_ImmuneToDamage())
		{
			constexpr double AuraRadiusSqr = 9.0; // ~3 voxels
			for (const EntityInstanceID enemyID : entityChunkManager.enemyEntityInstIDs)
			{
				const EntityInstance &enemyInst = entityChunkManager.entities.get(enemyID);
				const EntityCombatState &combatState = entityChunkManager.combatStates.get(enemyInst.combatStateID);
				if (combatState.isInDeathState())
				{
					continue;
				}

				if (enemyInst.behaviorStateID >= 0)
				{
					const EntityBehaviorState &beh = entityChunkManager.behaviorStates.get(enemyInst.behaviorStateID);
					if ((beh.type == EntityBehaviorStateType::Enemy) && (beh.enemy.peaceful || beh.enemy.dormantFlat))
					{
						continue;
					}
				}

				const EntityDefinition &enemyDef = entityChunkManager.getEntityDef(enemyInst.defID);
				if ((enemyDef.type != EntityDefinitionType::Enemy) || (enemyDef.enemy.type != EnemyEntityDefinitionType::Creature))
				{
					continue;
				}

				const int creatureIndex = static_cast<int>(enemyDef.enemy.creatureDefID);
				if ((creatureIndex < 0) || (creatureIndex >= static_cast<int>(std::size(exeData.entities.creatureDiseaseChances))) ||
					(exeData.entities.creatureDiseaseChances[creatureIndex] != -2))
				{
					continue;
				}

				const WorldDouble3 enemyPos = entityChunkManager.positions.get(enemyInst.positionID);
				if ((enemyPos - playerPosition).lengthSquared() <= AuraRadiusSqr)
				{
					Player &mutPlayer = game.player;
					const int wilReduction = ArenaStatUtils::scale100To256(mutPlayer.getAttributeCurrent(2)) / 26;
					const int rawBurn = std::max(3 - wilReduction, 0);
					if (rawBurn > 0)
					{
						const int delta = mutPlayer.effectsState.mitigateSpellDamage(-rawBurn, 4, arenaRandom);
						if (delta < 0)
						{
							mutPlayer.currentHealth = std::max(mutPlayer.currentHealth + static_cast<double>(delta), 0.0);
							GameWorldUI::showPlayerHurt();
							if (mutPlayer.currentHealth == 0.0)
							{
								GameWorldUiController::onHealthDepleted(game);
								break;
							}
						}
					}
					break;
				}
			}
		}
	}

	const bool canAttemptEnemyEncounter = (canAttemptEnemyEncounterThisHour || canAttemptEnemyEncounterThisMinute) && !entityChunkManager.anyEnemiesNearby(playerPosition);
	if (canAttemptEnemyEncounter)
	{
		// Roll for random encounter.
		const bool isTrespassing = ArenaInteriorUtils::isPlayerTrespassing(buildingType, isNightForEncounters);
		int terrainType = 0;
		const LocationDefinition &curLocationDef = this->getLocationDefinition();
		if (curLocationDef.type == LocationDefinitionType::City)
		{
			terrainType = std::clamp(static_cast<int>(curLocationDef.city.climateType), 0, 2);
		}
		int encounterChance;
		int encounterChanceTableIndex;
		ArenaEntityUtils::getEncounterParameters(environmentType, buildingType, isTrespassing, isPlayerCamping, terrainType, newHour, currentDay, exeData, &encounterChance, &encounterChanceTableIndex);

		if (encounterChance > arenaRandom.next(100))
		{
			const int playerLevelByte = player.level - 1;
			const ArenaEnemyEncounter encounter = ArenaEntityUtils::chooseEncounterEnemy(encounterChanceTableIndex, playerLevelByte, playerLevelByte, false, arenaRandom, exeData);
			if (!GameWorldUI::isQuestCreatureWaited(game, encounter.id))
			{
				EntityEncounterSpawnInfo encounterSpawnInfo;
				encounterSpawnInfo.initCreaturesOrHumans(encounter.id, encounter.level, encounter.count);
				this->spawnEncounterEnemies(game, encounterSpawnInfo);
			}

			if (this->isCamping() && entityChunkManager.anyEnemiesNearby(playerPosition))
			{
				GameWorldUI::showTextPopUp(exeData.camping.enemiesNearbyAfterResting.c_str(), ArenaFontName::A, GameWorldUiView::StatusPopUpTextAlignment);
				this->campingState.clear();
			}
		}
	}

	// See if the clock passed the boundary between night and day, and vice versa.
	const double oldClockTime = prevClock.getTotalSeconds();
	const double newClockTime = this->clock.getTotalSeconds();

	const ClockLibrary &clockLibrary = ClockLibrary::getInstance();
	const Clock &lamppostActivateClock = clockLibrary.getClock(ArenaClockUtils::LamppostActivate);
	const Clock &lamppostDeactivateClock = clockLibrary.getClock(ArenaClockUtils::LamppostDeactivate);
	const double lamppostActivateTime = lamppostActivateClock.getTotalSeconds();
	const double lamppostDeactivateTime = lamppostDeactivateClock.getTotalSeconds();
	const bool activateNightLights = (oldClockTime < lamppostActivateTime) && (newClockTime >= lamppostActivateTime);
	const bool deactivateNightLights = (oldClockTime < lamppostDeactivateTime) && (newClockTime >= lamppostDeactivateTime);

	if (activateNightLights)
	{
		MapLogic::handleNightLightChange(game, true);
	}
	else if (deactivateNightLights)
	{
		MapLogic::handleNightLightChange(game, false);
	}

	// Check for changes in exterior music depending on the time.
	if ((activeMapType != MapType::Interior) && !player.groundState.isSwimming)
	{
		const Clock &dayMusicStartClock = clockLibrary.getClock(ArenaClockUtils::MusicSwitchToDay);
		const Clock &nightMusicStartClock = clockLibrary.getClock(ArenaClockUtils::MusicSwitchToNight);
		const double dayMusicStartTime = dayMusicStartClock.getTotalSeconds();
		const double nightMusicStartTime = nightMusicStartClock.getTotalSeconds();
		const bool changeToDayMusic = (oldClockTime < dayMusicStartTime) && (newClockTime >= dayMusicStartTime);
		const bool changeToNightMusic = (oldClockTime < nightMusicStartTime) && (newClockTime >= nightMusicStartTime);
		
		AudioManager &audioManager = game.audioManager;
		const MusicLibrary &musicLibrary = MusicLibrary::getInstance();
		const MusicDefinition *musicDef = nullptr;
		if (changeToDayMusic)
		{
			musicDef = musicLibrary.getRandomMusicDefinitionIf(MusicType::Weather, game.random,
				[this](const MusicDefinition &def)
			{
				DebugAssert(def.type == MusicType::Weather);
				const WeatherMusicDefinition &weatherMusicDef = def.weather;
				return weatherMusicDef.weatherDef == this->weatherDef;
			});

			if (musicDef == nullptr)
			{
				DebugLogWarning("Missing weather music.");
			}
		}
		else if (changeToNightMusic)
		{
			musicDef = musicLibrary.getRandomMusicDefinition(MusicType::Night, game.random);

			if (musicDef == nullptr)
			{
				DebugLogWarning("Missing night music.");
			}
		}

		if (musicDef != nullptr)
		{
			audioManager.setMusic(musicDef);
		}
	}

	this->tavernRentedRoomState.update(scaledDt);
	if (hadRentedRoomInThisTavern && !this->tavernRentedRoomState.hasTimeRemaining() && this->isCamping())
	{
		if (!GameWorldUI::tryStaffDream(game, exeData.camping.doneRestingWakeUp))
		{
			GameWorldUI::showTextPopUp(exeData.camping.doneRestingWakeUp.c_str(), ArenaFontName::A, GameWorldUiView::StatusPopUpTextAlignment);
		}
		this->campingState.clear();
	}
}

void GameState::tickChasmAnimation(double dt)
{
	this->chasmAnimSeconds += dt;
	if (this->chasmAnimSeconds >= ArenaVoxelUtils::CHASM_ANIM_SECONDS)
	{
		this->chasmAnimSeconds = std::fmod(this->chasmAnimSeconds, ArenaVoxelUtils::CHASM_ANIM_SECONDS);
	}
}

void GameState::tickSky(double dt, Game &game)
{
	SceneManager &sceneManager = game.sceneManager;
	const LocationDefinition &locationDef = this->getLocationDefinition();

	SkyInstance &skyInst = sceneManager.skyInstance;
	skyInst.update(dt, locationDef.latitude, this->getDayPercent(), this->weatherInst, game.random);
}

void GameState::tickWeather(double dt, Game &game)
{
	const Window &window = game.window;
	const double windowAspectRatio = window.getAspectRatio();
	this->weatherInst.update(dt, this->clock, windowAspectRatio, game.random, game.audioManager);
}

void GameState::tickUiMessages(double dt)
{
	if (GameWorldUI::isTriggerTextVisible())
	{
		GameWorldUI::state.triggerTextRemainingSeconds  -= dt;
	}

	if (GameWorldUI::isActionTextVisible())
	{
		GameWorldUI::state.actionTextRemainingSeconds -= dt;
	}

	if (GameWorldUI::isEffectTextVisible())
	{
		GameWorldUI::state.effectTextRemainingSeconds -= dt;
	}

	if (GameWorldUI::isCampingHoursTextVisible())
	{
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();

		std::string campingHoursStr;
		if (this->campingState.isCampingUntilHealed)
		{
			if (this->campingState.untilHealedHoursAccumulated == 1)
			{
				campingHoursStr = exeData.camping.singularHourPassed;
			}
			else
			{
				campingHoursStr = exeData.camping.pluralHoursPassed;
			}

			campingHoursStr = String::replace(campingHoursStr, "%u", std::to_string(this->campingState.untilHealedHoursAccumulated));
		}
		else
		{
			if (this->campingState.manualHoursRemaining == 1)
			{
				campingHoursStr = exeData.camping.singularHourRemaining;
			}
			else
			{
				campingHoursStr = exeData.camping.pluralHoursRemaining;
			}

			campingHoursStr = String::replace(campingHoursStr, "%u", std::to_string(this->campingState.manualHoursRemaining));
		}

		if (!campingHoursStr.empty())
		{
			GameWorldUI::setCampingHoursText(campingHoursStr.c_str());
		}
	}
}

void GameState::tickPlayerHealth(double dt, Game &game)
{
	if (this->isCamping())
	{
		return;
	}

	constexpr double LAVA_HEALTH_LOSS_PER_SECOND = 10.0;

	Player &player = game.player;
	double healthChange = 0.0;

	static double lavaShieldDamageAccum = 0.0;
	bool inDamagingLava = false;
	if (player.groundState.isSwimming && !game.options.getMisc_ImmuneToDamage())
	{
		const double ceilingScale = this->getActiveCeilingScale();
		const WorldDouble3 feetPosition = player.getFeetPosition();
		const CoordDouble3 feetCoord = VoxelUtils::worldPointToCoord(feetPosition);
		const CoordInt3 feetVoxelCoord = feetCoord.toVoxelScaled(ceilingScale);
		const VoxelInt3 feetVoxel = feetVoxelCoord.voxel;
		const VoxelChunkManager &voxelChunkManager = game.sceneManager.voxelChunkManager;
		const VoxelChunk &voxelChunk = voxelChunkManager.getChunkAtPosition(feetVoxelCoord.chunk);
		
		VoxelChasmDefID chasmDefID;
		if (voxelChunk.tryGetChasmDefID(feetVoxel.x, feetVoxel.y, feetVoxel.z, &chasmDefID))
		{
			const VoxelChasmDefinition &chasmDef = voxelChunkManager.getChasmDef(chasmDefID);
			// 0000:4A40 (frame.rs:547-569): lava damage is blocked by Resist Fire (0x05BE & 4) and absorbed by Magic Shield (0x05C0).
			if (chasmDef.isDamaging && (player.effectsState.resistSeconds[0] <= 0.0))
			{
				inDamagingLava = true;
				double lavaDamage = LAVA_HEALTH_LOSS_PER_SECOND * dt;
				if ((player.effectsState.spellAbsorb > 0) && (lavaDamage > 0.0))
				{
					lavaShieldDamageAccum += lavaDamage;
					const int wholeShieldLoss = static_cast<int>(std::floor(lavaShieldDamageAccum));
					if (wholeShieldLoss > 0)
					{
						const int absorbed = std::min(player.effectsState.spellAbsorb, wholeShieldLoss);
						player.effectsState.spellAbsorb -= absorbed;
						lavaShieldDamageAccum -= static_cast<double>(absorbed);
					}
					if (player.effectsState.spellAbsorb == 0)
					{
						lavaDamage = lavaShieldDamageAccum;
						lavaShieldDamageAccum = 0.0;
					}
					else
					{
						lavaDamage = 0.0;
					}
				}
				healthChange += lavaDamage;
			}
		}
	}

	if (!inDamagingLava || (player.effectsState.spellAbsorb <= 0))
	{
		lavaShieldDamageAccum = 0.0;
	}

	player.currentHealth = std::max(player.currentHealth - healthChange, 0.0);

	if (player.currentHealth == 0.0)
	{
		GameWorldUiController::onHealthDepleted(game);
	}
}

void GameState::tickPlayerStamina(double dt, Game &game)
{
	if (this->isCamping())
	{
		return;
	}

	constexpr double baseStaminaLossPerMinute = 11;
	constexpr double arenaStaminaScale = 1.0 / 64.0;
	constexpr double secondsPerMinute = 60.0;

	Player &player = game.player;
	const CharacterRaceDefinition &charRaceDef = CharacterRaceLibrary::getInstance().getDefinition(player.raceDefID);

	constexpr double awakeStaminaLossPerSecond = (baseStaminaLossPerMinute * arenaStaminaScale * ArenaClockUtils::GameSecondsPerRealTimeSecond) / secondsPerMinute;
	const double swimmingStaminaLossPerSecond = awakeStaminaLossPerSecond * charRaceDef.swimmingStaminaLossMultiplier;

	double staminaChange = awakeStaminaLossPerSecond * dt;

	const bool isSwimming = player.groundState.isSwimming && !player.vehicleState.isInVehicle();
	if (isSwimming)
	{
		staminaChange += swimmingStaminaLossPerSecond * dt;
	}

	const double scaledStaminaChange = (staminaChange * 100.0) / 256.0;
	player.currentStamina = std::max(player.currentStamina - scaledStaminaChange, 0.0);

	const bool isParalyzed = player.effectsState.isParalyzed();
	if (player.currentStamina == 0.0 || (isSwimming && isParalyzed))
	{
		// 1194:46A7 (levelup.rs): passing out kills if enemies are nearby or in water; otherwise rests 1 hour.
		const bool anyEnemiesNearby = game.sceneManager.entityChunkManager.anyEnemiesNearby(player.getEyePosition());
		GameWorldUiController::onStaminaExhausted(game, isSwimming, isParalyzed, anyEnemiesNearby);
	}
}

void GameState::tickPlayerEffects(double dt, Game &game)
{
	Player &player = game.player;
	const double effectDt = this->isCamping() ? (dt * ArenaClockUtils::CampingTimeScale) : dt;
	player.effectsState.update(effectDt);
	const int poisonDamage = player.effectsState.consumePoisonDamage(effectDt);
	if (poisonDamage > 0)
	{
		player.currentHealth = std::max(player.currentHealth - poisonDamage, 0.0);
		if (player.currentHealth == 0.0)
		{
			GameWorldUiController::onHealthDepleted(game);
		}
	}

	int diseaseHpLoss = 0;
	int diseaseStaminaLoss = 0;
	if (player.effectsState.consumeDiseaseTick(effectDt, &diseaseHpLoss, &diseaseStaminaLoss))
	{
		if (diseaseHpLoss > 0 && !game.options.getMisc_ImmuneToDamage())
		{
			player.currentHealth = std::max(player.currentHealth - static_cast<double>(diseaseHpLoss), 0.0);
		}
		if (diseaseStaminaLoss > 0)
		{
			player.currentStamina = std::max(player.currentStamina - static_cast<double>(diseaseStaminaLoss), 0.0);
		}
	}

	// 2686: attribute drain death check — if any primary attribute drops to 0 or below (from disease, drain spell, or curse), player dies.
	if (!game.options.getMisc_ImmuneToDamage() && (player.currentHealth > 0.0))
	{
		bool attributeDrainedToZero = false;
		const Span<const PrimaryAttribute> baseAttrs = static_cast<const PrimaryAttributes&>(player.primaryAttributes).getView();
		for (int i = 0; i < baseAttrs.getCount(); i++)
		{
			const int rawValue = baseAttrs[i].maxValue +
				player.effectsState.attributeBonus[i] +
				player.effectsState.gearAttributeBonus[i] -
				player.effectsState.diseaseAttributePenalty[i] -
				((player.effectsState.isCursed() && ((i == 1) || (i == 2) || (i == 6) || (i == 7))) ? player.effectsState.cursePenalty : 0);
			if (rawValue <= 0)
			{
				attributeDrainedToZero = true;
				break;
			}
		}

		if (attributeDrainedToZero)
		{
			player.currentHealth = 0.0;
		}
	}

	if (player.currentHealth == 0.0)
	{
		GameWorldUiController::onHealthDepleted(game);
	}

	const int regenAmount = player.effectsState.consumeRegen(effectDt);
	if (regenAmount != 0)
	{
		player.currentHealth = std::clamp(player.currentHealth + static_cast<double>(regenAmount), 0.0, player.maxHealth);
		if (player.currentHealth == 0.0)
		{
			GameWorldUiController::onHealthDepleted(game);
		}
	}

	if (player.effectsState.isDrunkToDeath())
	{
		DebugLog("Player died from being too drunk.");
		GameWorldUiController::onShowPlayerDeathCinematic(game);
	}
}

void GameState::tickPlayerEffectChanges(const PlayerEffectsState &currentEffectsState, const PlayerEffectsState &prevEffectsState)
{
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const Span<const std::string> effectNames = exeData.status.effectNames;

	const bool isCatchingNewDisease = currentEffectsState.isDiseased() && (currentEffectsState.diseaseID != prevEffectsState.diseaseID);
	const bool isBecomingCursed = currentEffectsState.isCursed() && !prevEffectsState.isCursed();
	const bool isBecomingParalyzed = currentEffectsState.isParalyzed() && !prevEffectsState.isParalyzed();
	//const bool isBecomingDrunk = currentEffectsState.isDrunk() && !prevEffectsState.isDrunk(); // Doesn't catch the moment player leaves bartender dialogue

	std::string effectText;
	if (isCatchingNewDisease)
	{
		effectText = GameWorldUiModel::getEffectTextBoxMessage(effectNames[0], exeData);
	}
	else if (isBecomingCursed)
	{
		effectText = GameWorldUiModel::getEffectTextBoxMessage(effectNames[2], exeData);
	}
	else if (isBecomingParalyzed)
	{
		effectText = GameWorldUiModel::getEffectTextBoxMessage(effectNames[6], exeData);
	}
	/*else if (isBecomingDrunk)
	{
		effectText = GameWorldUiModel::getEffectTextBoxMessage(effectNames[5], exeData);
	}*/

	if (!effectText.empty())
	{
		GameWorldUI::setEffectText(effectText.c_str());
	}
}

void GameState::tickPlayerAttack(double dt, Game &game)
{
	Player &player = game.player;
	player.weaponAnimInst.update(dt);

	const InputManager &inputManager = game.inputManager;

	// Use a frame-rate independent mouse delta
	const Int2 mousePosition = inputManager.getMousePosition();
	const Int2 previousCombatMousePosition = inputManager.getPreviousCombatMousePosition();
	const Int2 combatMouseDelta = mousePosition - previousCombatMousePosition;

	PlayerLogic::handleAttack(game, combatMouseDelta);

	player.queuedMeleeSwingDirection = -1;
}

void GameState::tickPlayerLevel(Game &game)
{
	// 0000:1644: level-up is checked on the minute tick, skipped during camping, combat, cinematics, or open popups/menus.
	if (!this->clock.isMinuteChanged)
	{
		return;
	}

	if (this->isCamping() || (game.charLevelUpState != nullptr) || !game.uiManager.isContextTopMostActive(GameWorldUI::ContextName))
	{
		return;
	}

	Player &player = game.player;
	const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
	const WorldDouble3 playerPosition = player.getEyePosition();

	const EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	if (entityChunkManager.anyEnemiesNearby(playerPosition))
	{
		return;
	}

	const int prevPlayerLevel = player.level;
	while (player.level < 255)
	{
		const int cap = charClassDef.getExperienceCap(player.level);
		if ((cap == std::numeric_limits<int>::max()) || (player.experience < cap))
		{
			break;
		}
		player.level++;
	}

	const int earnedLevelUps = player.level - prevPlayerLevel;
	const bool hasEarnedLevelUp = earnedLevelUps > 0;
	if (!hasEarnedLevelUp)
	{
		return;
	}

	ArenaRandom &arenaRandom = game.arenaRandom;
	uint8_t bonusPoints = 0;
	int maxHealthIncrease = 0;
	for (int i = 0; i < earnedLevelUps; i++)
	{
		// The total is kept in a byte, as 1194:1034 stores it.
		bonusPoints = static_cast<uint8_t>(bonusPoints + arenaRandom.next(4) + 3);

		// 2686:02D8: 1..hit die, plus (endurance on the 256 scale - 116) / 25.
		const int endurance256 = ArenaStatUtils::scale100To256(player.primaryAttributes.endurance.maxValue);
		const int healthModifier = (endurance256 - 128 + 12) / 25;
		const int healthDie = std::max(charClassDef.healthDie, 1);
		maxHealthIncrease += (1 + arenaRandom.next(healthDie)) + healthModifier;
	}

	// 1194:11A9: points beyond the room under 100 are dropped, so a full character can leave.
	int attributeRoom = 0;
	bool attributeRoomOverflow = false;
	const Span<PrimaryAttribute> levelAttributes = player.primaryAttributes.getView();
	for (int i = 0; (i < levelAttributes.getCount()) && !attributeRoomOverflow; i++)
	{
		attributeRoom += (100 - levelAttributes[i].maxValue) & 0xFF;
		attributeRoomOverflow = attributeRoom > 0xFF;
	}
	if (!attributeRoomOverflow && (attributeRoom < bonusPoints))
	{
		bonusPoints = static_cast<uint8_t>(attributeRoom);
	}
	
	AudioManager &audioManager = game.audioManager;
	audioManager.playSoundOneShot(ArenaSoundName::Fanfare1);
	DebugLogFormat("Player is now level %d (+%d attribute points, +%d max health).", player.level, bonusPoints, maxHealthIncrease);

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const std::string &readyToLevelUpStr = exeData.status.readyToLevelUp;
	GameWorldUI::showTextPopUp(readyToLevelUpStr.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::MiddleCenter,
		[&game, bonusPoints, maxHealthIncrease]()
	{
		Player &player = game.player;
		player.maxHealth = std::max(std::round(player.maxHealth + maxHealthIncrease), 1.0);
		player.currentHealth = std::min(player.currentHealth, player.maxHealth);

		DebugAssert(game.charLevelUpState == nullptr);
		game.charLevelUpState = std::make_unique<CharacterLevelUpState>();
		game.charLevelUpState->init(player, bonusPoints);

		game.uiManager.disableTopMostContext(); // Close pop-up so the game world becomes the top-most active context for Game::handleContextChanges().
		game.setNextContext(LevelUpUI::ContextName);
	});
}

void GameState::tickVoxels(double dt, Game &game)
{
	SceneManager &sceneManager = game.sceneManager;
	const ChunkManager &chunkManager = sceneManager.chunkManager;
	const Span<const ChunkInt2> activeChunkPositions = chunkManager.getActiveChunkPositions();
	const Span<const ChunkInt2> newChunkPositions = chunkManager.getNewChunkPositions();
	const Span<const ChunkInt2> freedChunkPositions = chunkManager.getFreedChunkPositions();

	const Player &player = game.player;

	const MapDefinition &mapDef = this->getActiveMapDef();
	const int levelIndex = this->getActiveLevelIndex();
	const Span<const LevelDefinition> levelDefs = mapDef.getLevels();
	const Span<const int> levelInfoDefIndices = mapDef.getLevelInfoIndices();
	const Span<const LevelInfoDefinition> levelInfoDefs = mapDef.getLevelInfos();
	const LevelDefinition &levelDef = levelDefs[levelIndex];
	const int levelInfoIndex = levelInfoDefIndices[levelIndex];
	const LevelInfoDefinition &levelInfoDef = levelInfoDefs[levelInfoIndex];
	const MapSubDefinition &mapSubDef = mapDef.getSubDefinition();

	VoxelChunkManager &voxelChunkManager = sceneManager.voxelChunkManager;
	voxelChunkManager.update(dt, newChunkPositions, freedChunkPositions, player.getEyeCoord(), &levelDef, &levelInfoDef,
		mapSubDef, levelDefs, levelInfoDefIndices, levelInfoDefs, this->getActiveCeilingScale(), game.audioManager);

	VoxelBoxCombineChunkManager &voxelBoxCombineChunkManager = sceneManager.voxelBoxCombineChunkManager;
	voxelBoxCombineChunkManager.updateActiveChunks(newChunkPositions, freedChunkPositions, voxelChunkManager);
	voxelBoxCombineChunkManager.update(activeChunkPositions, newChunkPositions, voxelChunkManager);

	VoxelFaceEnableChunkManager &voxelFaceEnableChunkManager = sceneManager.voxelFaceEnableChunkManager;
	voxelFaceEnableChunkManager.updateActiveChunks(newChunkPositions, freedChunkPositions, voxelChunkManager);
	voxelFaceEnableChunkManager.update(activeChunkPositions, newChunkPositions, voxelChunkManager);

	VoxelFaceCombineChunkManager &voxelFaceCombineChunkManager = sceneManager.voxelFaceCombineChunkManager;
	voxelFaceCombineChunkManager.updateActiveChunks(newChunkPositions, freedChunkPositions, voxelChunkManager);
	voxelFaceCombineChunkManager.update(activeChunkPositions, newChunkPositions, voxelChunkManager, voxelFaceEnableChunkManager);
}

void GameState::tickEntitiesPrePhysicsStep(double dt, Game &game)
{
	SceneManager &sceneManager = game.sceneManager;
	const ChunkManager &chunkManager = sceneManager.chunkManager;
	const VoxelChunkManager &voxelChunkManager = sceneManager.voxelChunkManager;

	Player &player = game.player;

	const MapDefinition &mapDef = this->getActiveMapDef();
	const MapType mapType = mapDef.getMapType();
	const int levelIndex = this->getActiveLevelIndex();
	const Span<const LevelDefinition> levelDefs = mapDef.getLevels();
	const Span<const int> levelInfoDefIndices = mapDef.getLevelInfoIndices();
	const Span<const LevelInfoDefinition> levelInfoDefs = mapDef.getLevelInfos();
	const LevelDefinition &levelDef = levelDefs[levelIndex];
	const int levelInfoIndex = levelInfoDefIndices[levelIndex];
	const LevelInfoDefinition &levelInfoDef = levelInfoDefs[levelInfoIndex];
	const MapSubDefinition &mapSubDef = mapDef.getSubDefinition();

	const LocationDefinition &locationDef = this->getLocationDefinition();
	const std::optional<CitizenGenInfo> citizenGenInfo = CitizenUtils::tryMakeCitizenGenInfo(mapType, this->provinceDefID, locationDef);

	// For loot generation.
	const LocationDefinitionType locationDefType = locationDef.type;
	ArenaCityType lootCityType = ArenaCityType::CityState;
	ArenaInteriorType lootInteriorType = ArenaInteriorType::Crypt;

	if (locationDefType == LocationDefinitionType::City)
	{
		lootCityType = locationDef.city.type;
	}

	if (mapSubDef.type == MapType::Interior)
	{
		lootInteriorType = mapSubDef.interior.interiorType;
	}

	EntityGenInfo entityGenInfo;
	entityGenInfo.init(player.level, ArenaClockUtils::nightLightsAreActive(this->clock), lootCityType, lootInteriorType, levelIndex, this->provinceDefID);

	const double ceilingScale = this->getActiveCeilingScale();

	EntityChunkManager &entityChunkManager = sceneManager.entityChunkManager;
	entityChunkManager.updatePrePhysicsStep(dt, chunkManager.getActiveChunkPositions(), chunkManager.getNewChunkPositions(),
		chunkManager.getFreedChunkPositions(), player, &levelDef, &levelInfoDef, mapSubDef, levelDefs, levelInfoDefIndices,
		levelInfoDefs, entityGenInfo, citizenGenInfo, ceilingScale, game);

	if (this->guardSpawnState.isQueued())
	{
		this->guardSpawnState.secondsTillSpawn -= dt;

		if (this->guardSpawnState.secondsTillSpawn <= 0.0)
		{
			this->guardSpawnState.spawnFunc();
			this->guardSpawnState.clearQueue();
		}
	}
}

void GameState::tickEntitiesPostPhysicsStep(Game &game)
{
	SceneManager &sceneManager = game.sceneManager;
	const VoxelChunkManager &voxelChunkManager = sceneManager.voxelChunkManager;

	EntityChunkManager &entityChunkManager = sceneManager.entityChunkManager;
	entityChunkManager.updatePostPhysicsStep(voxelChunkManager, game.physicsSystem);
}

void GameState::tickCollision(double dt, JPH::PhysicsSystem &physicsSystem, Game &game)
{
	SceneManager &sceneManager = game.sceneManager;
	const ChunkManager &chunkManager = sceneManager.chunkManager;
	const VoxelChunkManager &voxelChunkManager = sceneManager.voxelChunkManager;
	const VoxelBoxCombineChunkManager &boxCombineChunkManager = sceneManager.voxelBoxCombineChunkManager;
	const double ceilingScale = this->getActiveCeilingScale();

	CollisionChunkManager &collisionChunkManager = sceneManager.collisionChunkManager;
	collisionChunkManager.update(dt, chunkManager.getActiveChunkPositions(), chunkManager.getNewChunkPositions(),
		chunkManager.getFreedChunkPositions(), ceilingScale, voxelChunkManager, boxCombineChunkManager, physicsSystem);
}

void GameState::tickCombatResults(Game &game)
{
	// These are applied after physics simulation since contact added handlers may create bodies for hit VFX etc. which is disallowed.
	for (const CombatVoxelResult &result : this->combatResults.voxelResults)
	{
		CombatLogic::onVoxelHitByPlayer(result.voxel, result.sourceType, game);
	}

	for (const CombatEntityResult &result : this->combatResults.entityResults)
	{
		if (result.sourceType == CombatResultSourceType::EnemySpellProjectile)
		{
			CombatLogic::onPlayerHitBySpellProjectile(result.entityInstID, result.sourceEntityInstID, game);
		}
		else
		{
			CombatLogic::onEntityHitByPlayer(result.entityInstID, result.sourceType, result.sourceEntityInstID, game);
		}
	}

	this->combatResults.clear();
}

void GameState::tickEntityInstantiations(Game &game)
{
	EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;

	for (const EntityInitInfo &initInfo : this->queuedEntityInitInfos)
	{
		entityChunkManager.createEntity(initInfo, game.random, game.physicsSystem, game.renderer);

		if (!initInfo.spawnSfxName.empty())
		{
			AudioManager &audioManager = game.audioManager;
			audioManager.playSoundOneShot(initInfo.spawnSfxName, initInfo.feetPosition);
		}
	}

	this->queuedEntityInitInfos.clear();
}

void GameState::tickVisibility(const RenderCamera &renderCamera, Game &game)
{
	SceneManager &sceneManager = game.sceneManager;
	const ChunkManager &chunkManager = sceneManager.chunkManager;
	const Span<const ChunkInt2> activeChunkPositions = chunkManager.getActiveChunkPositions();
	const Span<const ChunkInt2> newChunkPositions = chunkManager.getNewChunkPositions();
	const Span<const ChunkInt2> freedChunkPositions = chunkManager.getFreedChunkPositions();

	const VoxelChunkManager &voxelChunkManager = sceneManager.voxelChunkManager;
	const EntityChunkManager &entityChunkManager = sceneManager.entityChunkManager;
	const double ceilingScale = this->getActiveCeilingScale();

	VoxelFrustumCullingChunkManager &voxelFrustumCullingChunkManager = sceneManager.voxelFrustumCullingChunkManager;
	voxelFrustumCullingChunkManager.update(newChunkPositions, freedChunkPositions, renderCamera, ceilingScale, voxelChunkManager);

	EntityVisibilityChunkManager &entityVisChunkManager = sceneManager.entityVisChunkManager;
	entityVisChunkManager.update(activeChunkPositions, newChunkPositions, freedChunkPositions, renderCamera, ceilingScale,
		voxelChunkManager, entityChunkManager);

	const SkyInstance &skyInst = sceneManager.skyInstance;
	SkyVisibilityManager &skyVisManager = sceneManager.skyVisManager;
	skyVisManager.update(renderCamera, skyInst);
}

void GameState::tickRendering(double dt, const RenderCamera &renderCamera, bool isFloatingOriginChanged, Game &game)
{
	SceneManager &sceneManager = game.sceneManager;
	const ChunkManager &chunkManager = sceneManager.chunkManager;
	const Span<const ChunkInt2> activeChunkPositions = chunkManager.getActiveChunkPositions();
	const Span<const ChunkInt2> newChunkPositions = chunkManager.getNewChunkPositions();
	const Span<const ChunkInt2> freedChunkPositions = chunkManager.getFreedChunkPositions();

	const VoxelChunkManager &voxelChunkManager = sceneManager.voxelChunkManager;
	EntityChunkManager &entityChunkManager = sceneManager.entityChunkManager;
	const VoxelFaceCombineChunkManager &voxelFaceCombineChunkManager = sceneManager.voxelFaceCombineChunkManager;
	const SkyInstance &skyInst = sceneManager.skyInstance;

	const double ceilingScale = this->getActiveCeilingScale();
	const double chasmAnimPercent = this->getChasmAnimPercent();

	const Player &player = game.player;
	const Double2 playerDirXZ = player.getGroundDirectionXZ();

	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;

	const bool isFoggy = this->isFogActive();
	const bool nightLightsAreActive = ArenaClockUtils::nightLightsAreActive(this->clock);	
	const Options &options = game.options;

	const VoxelFrustumCullingChunkManager &voxelFrustumCullingChunkManager = sceneManager.voxelFrustumCullingChunkManager;
	RenderVoxelChunkManager &renderVoxelChunkManager = sceneManager.renderVoxelChunkManager;
	renderVoxelChunkManager.updateActiveChunks(newChunkPositions, freedChunkPositions, voxelChunkManager, renderer);
	renderVoxelChunkManager.update(activeChunkPositions, newChunkPositions, ceilingScale, chasmAnimPercent, renderCamera.floatingOriginPoint,
		isFloatingOriginChanged, voxelChunkManager, voxelFaceCombineChunkManager, voxelFrustumCullingChunkManager, textureManager, renderer);

	const EntityVisibilityChunkManager &entityVisChunkManager = sceneManager.entityVisChunkManager;
	Span<RenderTransformHeap> entityTransformHeaps = entityChunkManager.transformHeaps;
	RenderEntityManager &renderEntityManager = sceneManager.renderEntityManager;
	renderEntityManager.update(activeChunkPositions, newChunkPositions, renderCamera, playerDirXZ, ceilingScale,
		entityChunkManager, entityVisChunkManager, entityTransformHeaps, textureManager, renderer);

	RenderLightManager &renderLightManager = sceneManager.renderLightManager;
	const bool spellLight = player.effectsState.hasLightSpell();
	renderLightManager.update(renderCamera, nightLightsAreActive, isFoggy, options.getMisc_PlayerHasLight() || spellLight,
		player.effectsState.getLightRadiusScale(), entityChunkManager, renderer);

	const bool isInterior = this->getActiveMapType() == MapType::Interior;
	const WeatherType weatherType = this->weatherDef.type;
	const double dayPercent = this->getDayPercent();
	sceneManager.updateGameWorldPalette(isInterior, weatherType, isFoggy, dayPercent, textureManager);

	const SkyVisibilityManager &skyVisManager = sceneManager.skyVisManager;
	const double distantAmbientPercent = ArenaRenderUtils::getDistantAmbientPercent(this->clock);
	RenderSkyManager &renderSkyManager = sceneManager.renderSkyManager;
	renderSkyManager.update(skyInst, skyVisManager, this->weatherInst, renderCamera, isInterior, dayPercent, isFoggy, distantAmbientPercent, renderer);

	const MapType mapType = this->getActiveMapType();
	const WeatherInstance &weatherInst = game.gameState.getWeatherInstance();
	RenderWeatherManager &renderWeatherManager = sceneManager.renderWeatherManager;
	renderWeatherManager.update(dt, weatherInst, renderCamera, playerDirXZ, mapType, renderer);
}
