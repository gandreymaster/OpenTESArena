#include <algorithm>
#include <sstream>

#include "GameWorldUiState.h"
#include "MainQuestSplashUiState.h"
#include "WorldMapUiMVC.h"
#include "../Assets/ArenaTextureName.h"
#include "../Assets/BinaryAssetLibrary.h"
#include "../Assets/TextAssetLibrary.h"
#include "../Audio/MusicLibrary.h"
#include "../Audio/MusicUtils.h"
#include "../Game/Game.h"
#include "../Items/ItemLibrary.h"
#include "../Math/Random.h"
#include "../Sky/SkyUtils.h"
#include "../Stats/CharacterClassLibrary.h"
#include "../Time/ArenaClockUtils.h"
#include "../Time/ArenaDateUtils.h"
#include "../UI/FontLibrary.h"
#include "../UI/Surface.h"
#include "../Weather/ArenaWeatherUtils.h"
#include "../WorldMap/ArenaLocationUtils.h"

#include "components/debug/Debug.h"
#include "components/utilities/String.h"

std::string WorldMapUiModel::getProvinceNameOffsetFilename()
{
	return "OUTPROV.CIF";
}

const WorldMapMask &WorldMapUiModel::getMask(const Game &game, int maskID)
{
	const BinaryAssetLibrary &binaryAssetLibrary = BinaryAssetLibrary::getInstance();
	const auto &worldMapMasks = binaryAssetLibrary.getWorldMapMasks();

	DebugAssertIndex(worldMapMasks, maskID);
	return worldMapMasks[maskID];
}

std::optional<int> WorldMapUiModel::getMaskID(Game &game, Int2 mousePosition, bool ignoreCenterProvince,
	bool ignoreExitButton)
{
	const Int2 classicPosition = game.window.nativeToOriginal(mousePosition);
	const auto &worldMapMasks = BinaryAssetLibrary::getInstance().getWorldMapMasks();
	const int maskCount = static_cast<int>(worldMapMasks.size());
	for (int maskID = 0; maskID < maskCount; maskID++)
	{
		constexpr int centerProvinceID = ArenaLocationUtils::CENTER_PROVINCE_INDEX;
		constexpr int exitButtonID = WorldMapUiModel::EXIT_BUTTON_MASK_ID;
		if ((ignoreCenterProvince && (maskID == centerProvinceID)) ||
			(ignoreExitButton && (maskID == exitButtonID)))
		{
			continue;
		}

		DebugAssertIndex(worldMapMasks, maskID);
		const WorldMapMask &mapMask = worldMapMasks[maskID];
		const Rect &maskRect = mapMask.getRect();

		if (maskRect.contains(classicPosition))
		{
			// See if the pixel is set in the bitmask.
			const bool success = mapMask.get(classicPosition.x, classicPosition.y);

			if (success)
			{
				return maskID;
			}
		}
	}

	// No province/button found at the given pixel.
	return std::nullopt;
}

void FastTravelUiModel::tickTravelTime(Game &game, int travelDays)
{
	DebugAssert(travelDays >= 0);

	GameState &gameState = game.gameState;
	Player &player = game.player;
	Random &random = game.random;
	const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
	const bool isKnight = charClassDef.originalClassIndex == 0x11;
	const bool immuneToDamage = game.options.getMisc_ImmuneToDamage();

	auto runKnightDailyRepair = [&player, isKnight]()
	{
		if (!isKnight)
		{
			return;
		}
		const int repairAmount = std::max(player.level, 1) * 10;
		const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
		for (int i = 0; i < player.inventory.getTotalSlotCount(); i++)
		{
			ItemInstance &slot = player.inventory.getSlot(i);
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
	};

	// Advance timed player effects (poison, disease, regen, buffs) in game-hour chunks without building a tick backlog.
	auto tickTravelEffectsHours = [&player, immuneToDamage](int hours) -> bool
	{
		constexpr double realSecondsPerGameHour = 3600.0 / ArenaClockUtils::GameSecondsPerRealTimeSecond;
		for (int h = 0; h < hours; h++)
		{
			PlayerEffectsState &effects = player.effectsState;

			// 1. Poison ticks over the active portion of this hour.
			if (effects.isPoisoned() && (effects.poisonDamagePerSecond > 0))
			{
				const double activePoisonDt = std::min(realSecondsPerGameHour, effects.poisonSecondsRemaining);
				const double totalPoisonTime = effects.poisonTickSeconds + activePoisonDt;
				const int poisonTicks = static_cast<int>(std::floor(totalPoisonTime));
				effects.poisonTickSeconds = totalPoisonTime - static_cast<double>(poisonTicks);
				if ((poisonTicks > 0) && !immuneToDamage)
				{
					const double totalPoisonDamage = static_cast<double>(poisonTicks) * static_cast<double>(effects.poisonDamagePerSecond);
					player.currentHealth = std::max(player.currentHealth - totalPoisonDamage, 0.0);
				}
			}

			// 2. Regeneration ticks over the active portion of this hour.
			if ((effects.regenSecondsRemaining > 0.0) && (effects.regenAmount != 0) && (effects.regenPeriodSeconds > 0.0))
			{
				const double activeRegenDt = std::min(realSecondsPerGameHour, effects.regenSecondsRemaining);
				const double totalRegenTime = effects.regenTickSeconds + activeRegenDt;
				const int regenTicks = static_cast<int>(std::floor(totalRegenTime / effects.regenPeriodSeconds));
				effects.regenTickSeconds = totalRegenTime - (static_cast<double>(regenTicks) * effects.regenPeriodSeconds);
				if (regenTicks > 0)
				{
					const double totalRegen = static_cast<double>(regenTicks) * static_cast<double>(effects.regenAmount);
					player.currentHealth = std::clamp(player.currentHealth + totalRegen, 0.0, player.maxHealth);
				}
			}

			// 3. Disease pulses (once per in-game day; diseaseSecondsRemaining == 0.0 means permanent).
			if (effects.isDiseased())
			{
				double remainingDiseaseDt = (effects.diseaseSecondsRemaining > 0.0)
					? std::min(realSecondsPerGameHour, effects.diseaseSecondsRemaining)
					: realSecondsPerGameHour;
				int diseaseHpLoss = 0;
				int diseaseStaminaLoss = 0;
				while (effects.consumeDiseaseTick(remainingDiseaseDt, &diseaseHpLoss, &diseaseStaminaLoss))
				{
					remainingDiseaseDt = 0.0;
					if ((diseaseHpLoss > 0) && !immuneToDamage)
					{
						player.currentHealth = std::max(player.currentHealth - static_cast<double>(diseaseHpLoss), 0.0);
					}
					if (diseaseStaminaLoss > 0)
					{
						player.currentStamina = std::max(player.currentStamina - static_cast<double>(diseaseStaminaLoss), 0.0);
					}
				}
			}

			// 4. Expire timed durations after consuming all due ticks for this hour.
			effects.update(realSecondsPerGameHour);

			if (!immuneToDamage)
			{
				const Span<const PrimaryAttribute> baseAttrs = static_cast<const PrimaryAttributes&>(player.primaryAttributes).getView();
				for (int a = 0; a < baseAttrs.getCount(); a++)
				{
					const int rawValue = baseAttrs[a].maxValue +
						effects.attributeBonus[a] +
						effects.gearAttributeBonus[a] -
						effects.diseaseAttributePenalty[a] -
						((effects.isCursed() && ((a == 1) || (a == 2) || (a == 6) || (a == 7))) ? effects.cursePenalty : 0);
					if (rawValue <= 0)
					{
						player.currentHealth = 0.0;
						return false;
					}
				}
			}

			if (player.currentHealth <= 0.0)
			{
				return false;
			}
		}

		return true;
	};

	Date &date = gameState.getDate();
	for (int i = 0; i < travelDays; i++)
	{
		date.incrementDay();
		GameWorldUI::expireErrands();
		GameWorldUI::expireProvinceQuests();
		runKnightDailyRepair();
		if (!tickTravelEffectsHours(24))
		{
			return;
		}
	}

	Clock &clock = gameState.getClock();
	const int randomHours = 1 + random.next(23);
	for (int i = 0; i < randomHours; i++)
	{
		clock.incrementHour();

		if (clock.hours == 0)
		{
			date.incrementDay();
			GameWorldUI::expireErrands();
			runKnightDailyRepair();
		}

		GameWorldUI::expireProvinceQuests();
		if (!tickTravelEffectsHours(1))
		{
			return;
		}
	}
}

std::string FastTravelUiModel::getCityArrivalMessage(Game &game, ProvinceDefinitionID targetProvinceDefID, int targetLocationID, int travelDays)
{
	GameState &gameState = game.gameState;
	const BinaryAssetLibrary &binaryAssetLibrary = BinaryAssetLibrary::getInstance();
	const ExeData &exeData = binaryAssetLibrary.getExeData();

	const int localCityID = targetLocationID;

	const ProvinceDefinition &provinceDef = ProvinceLibrary::getInstance().getDefinition(targetProvinceDefID);
	const LocationDefinition &locationDef = provinceDef.locations[localCityID];

	const std::string locationString = [travelDays, &gameState, &exeData, localCityID, &provinceDef, &locationDef]()
	{
		if (provinceDef.originalProvinceIndex != ArenaLocationUtils::CENTER_PROVINCE_INDEX)
		{
			// The <city type> of <city name> in <province> Province.
			// Replace first %s with location type.
			const std::string &locationTypeName = [&exeData, localCityID]()
			{
				int locationTypeIndex = -1;
				if (localCityID < 8)
				{
					// City.
					locationTypeIndex = 0;
				}
				else if (localCityID < 16)
				{
					// Town.
					locationTypeIndex = 1;
				}
				else
				{
					// Village.
					locationTypeIndex = 2;
				}

				return exeData.locations.locationTypes[locationTypeIndex];
			}();

			std::string text = exeData.travel.locationFormatTexts[2];

			// Replace first %s with location type name.
			size_t index = text.find("%s");
			text.replace(index, 2, locationTypeName);

			// Replace second %s with location name.
			index = text.find("%s", index);
			text.replace(index, 2, locationDef.name);

			// Replace third %s with province name.
			index = text.find("%s", index);
			text.replace(index, 2, provinceDef.name);

			return exeData.travel.arrivalPopUpLocation + text;
		}
		else
		{
			// Center province displays only the city name.
			return exeData.travel.arrivalPopUpLocation + exeData.travel.arrivalCenterProvinceLocation;
		}
	}();

	const std::string dateString = exeData.travel.arrivalPopUpDate + ArenaDateUtils::makeDateString(gameState.getDate(), exeData);

	const std::string daysString = [travelDays, &exeData]()
	{
		std::string text = exeData.travel.arrivalPopUpDays;

		// Replace %d with travel days.
		size_t index = text.find("%d");
		text.replace(index, 2, std::to_string(travelDays));

		return text;
	}();

	const std::string locationDescriptionString = [&game, &gameState, &binaryAssetLibrary, &exeData, localCityID, &provinceDef, &locationDef]()
	{
		const ArenaLocationType locationType = ArenaLocationUtils::getCityType(localCityID);

		// Get the description for the local location. If it's a town or village, choose
		// one of the three substrings randomly. Otherwise, get the city description text
		// directly.
		const std::string description = [&game, &binaryAssetLibrary, &exeData, localCityID, &provinceDef, &locationDef, locationType]()
		{
			// City descriptions start at #0600. The three town descriptions are at #1422,
			// and the three village descriptions are at #1423.
			const int templateDatEntryKey = [localCityID, &provinceDef, locationType]()
			{
				if (locationType == ArenaLocationType::CityState)
				{
					return 600 + localCityID + (8 * provinceDef.originalProvinceIndex);
				}
				else if (locationType == ArenaLocationType::Town)
				{
					return 1422;
				}
				else if (locationType == ArenaLocationType::Village)
				{
					return 1423;
				}
				else
				{
					DebugUnhandledReturnMsg(int, std::to_string(static_cast<int>(locationType)));
				}
			}();

			const TextAssetLibrary &textAssetLibrary = TextAssetLibrary::getInstance();
			const ArenaTemplateDat &templateDat = textAssetLibrary.templateDat;
			const ArenaTemplateDatEntry &entry = templateDat.getEntry(templateDatEntryKey);
			const Span<const std::string> templateDatTexts = entry.values;

			if (locationType == ArenaLocationType::CityState)
			{
				return templateDatTexts[0];
			}
			else
			{
				ArenaRandom &random = game.arenaRandom;
				std::string description = [&random, &templateDatTexts]()
				{
					const int templateDatTextIndex = random.next() % templateDatTexts.getCount();
					return templateDatTexts[templateDatTextIndex];
				}();

				// Replace %cn with city name.
				size_t index = description.find("%cn");
				description.replace(index, 3, locationDef.name);

				const CityDataFile &cityData = binaryAssetLibrary.getCityDataFile();
				const ArenaProvinceData &province = cityData.getProvinceData(provinceDef.originalProvinceIndex);
				const uint32_t rulerSeed = [localCityID, &cityData, &province]()
				{
					const auto &location = province.getLocationData(localCityID);
					const Int2 localPoint(location.x, location.y);
					return ArenaLocationUtils::getRulerSeed(localPoint, province.getGlobalRect());
				}();

				const bool isMale = ArenaLocationUtils::isRulerMale(localCityID, province);

				// Replace %t with ruler title (if it exists).
				random.srand(rulerSeed);
				index = description.find("%t");
				if (index != std::string::npos)
				{
					const std::string &rulerTitle = binaryAssetLibrary.getRulerTitle(provinceDef.originalProvinceIndex, locationType, isMale, random);
					description.replace(index, 2, rulerTitle);
				}

				// Replace %rf with ruler first name (if it exists). Make sure to reset the random seed.
				random.srand(rulerSeed);
				index = description.find("%rf");
				if (index != std::string::npos)
				{
					const std::string rulerFirstName = [&provinceDef, &random, isMale]()
					{
						const TextAssetLibrary &textAssetLibrary = TextAssetLibrary::getInstance();
						const std::string fullName = textAssetLibrary.generateNpcName(provinceDef.originalProvinceIndex, isMale, random);
						const Buffer<std::string> tokens = String::split(fullName, ' ');
						return tokens[0];
					}();

					description.replace(index, 3, rulerFirstName);
				}

				return description;
			}
		}();

		return description;
	}();

	std::string fullText = locationString + dateString + daysString + locationDescriptionString;

	// Replace all line breaks with spaces and compress spaces into one.
	std::string trimmedText = [&fullText]()
	{
		std::string str;
		char prev = -1;
		for (char c : fullText)
		{
			if (c == '\r')
			{
				c = ' ';
			}

			if (prev != ' ' || c != ' ')
			{
				str += c;
			}

			prev = c;
		}

		return str;
	}();

	// Re-distribute newlines.
	fullText = String::distributeNewlines(trimmedText, 50);

	return fullText;
}

Int2 WorldMapUiView::getProvinceNameOffset(int originalProvinceIndex, TextureManager &textureManager)
{
	const std::string provinceNameOffsetFilename = WorldMapUiModel::getProvinceNameOffsetFilename();
	const std::optional<TextureFileMetadataID> metadataID = textureManager.tryGetMetadataID(provinceNameOffsetFilename.c_str());
	if (!metadataID.has_value())
	{
		DebugCrash("Couldn't get texture file metadata for \"" + provinceNameOffsetFilename + "\".");
	}

	const TextureFileMetadata &textureFileMetadata = textureManager.getMetadataHandle(*metadataID);
	return textureFileMetadata.getOffset(originalProvinceIndex);
}

TextureAsset WorldMapUiView::getPaletteTextureAsset()
{
	return TextureAsset(ArenaTextureName::WorldMap);
}

std::string WorldMapUiView::getProvinceNamesFilename()
{
	return ArenaTextureName::ProvinceNames;
}

UiTextureID WorldMapUiView::allocHighlightedTextTexture(int originalProvinceIndex, TextureManager &textureManager, Renderer &renderer)
{
	const TextureAsset paletteTextureAsset = WorldMapUiView::getPaletteTextureAsset();

	const std::string provinceNamesFilename = WorldMapUiView::getProvinceNamesFilename();
	const TextureAsset textureAsset(provinceNamesFilename, originalProvinceIndex);

	UiTextureID textureID;
	if (!TextureUtils::tryAllocUiTexture(textureAsset, paletteTextureAsset, textureManager, renderer, &textureID))
	{
		DebugCrash("Couldn't create UI texture for highlighted text for province " + std::to_string(originalProvinceIndex) + ".");
	}

	return textureID;
}

Int2 FastTravelUiView::getAnimationTextureCenter()
{
	return Int2(ArenaRenderUtils::SCREEN_WIDTH / 2, ArenaRenderUtils::SCREEN_HEIGHT / 2);
}

std::string FastTravelUiView::getAnimationFilename()
{
	return ArenaTextureName::FastTravel;
}

TextureAsset FastTravelUiView::getPaletteTextureAsset()
{
	return TextureAsset(ArenaTextureName::WorldMap);
}

void FastTravelUiController::onAnimationFinished(Game &game, ProvinceDefinitionID targetProvinceDefID, int targetLocationID, int travelDays)
{
	// Clear selected map location.
	GameState &gameState = game.gameState;
	gameState.setTravelData(std::nullopt);

	// Update game clock.
	// @todo: maybe move this to a WorldMapLogicController namespace
	FastTravelUiModel::tickTravelTime(game, travelDays);

	// Update weathers.
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	gameState.updateWeatherList(game.arenaRandom, exeData);

	// Clear just the lore text (action text and effect text are unchanged).
	GameWorldUI::resetTriggerTextDuration();

	// Clear keys inventory in case we're leaving a main quest dungeon.
	Player &player = game.player;
	player.clearKeyInventory();

	gameState.clearTavernRentedRoomState();
	gameState.clearAutomapDirectionsDetailEntries();
	gameState.clearAutomapNoteEntries();

	if (player.currentHealth <= 0.0)
	{
		DebugLog("Player died from disease or poison while fast traveling.");
		GameWorldUiController::onShowPlayerDeathCinematic(game);
		return;
	}

	Random &random = game.random;

	const ProvinceLibrary &provinceLibrary = ProvinceLibrary::getInstance();
	const ProvinceDefinition &travelProvinceDef = provinceLibrary.getDefinition(targetProvinceDefID);
	const LocationDefinition &travelLocationDef = travelProvinceDef.locations[targetLocationID];

	TextureManager &textureManager = game.textureManager;

	// Decide how to load the location.
	if (travelLocationDef.type == LocationDefinitionType::City)
	{
		// Get weather type from game state.
		const LocationCityDefinition &cityDef = travelLocationDef.city;
		const ArenaWeatherType weatherType = [&game, &gameState, &travelProvinceDef, &travelLocationDef, &cityDef]()
		{
			const Int2 localPoint(travelLocationDef.screenX, travelLocationDef.screenY);
			const Int2 globalPoint = ArenaLocationUtils::getGlobalPoint(localPoint, travelProvinceDef.getGlobalRect());

			const CityDataFile &cityData = BinaryAssetLibrary::getInstance().getCityDataFile();
			const int globalQuarter = ArenaLocationUtils::getGlobalQuarter(globalPoint, cityData);

			Span<const ArenaWeatherType> worldMapWeathers = gameState.getWorldMapWeathers();
			DebugAssertIndex(worldMapWeathers, globalQuarter);
			return ArenaWeatherUtils::getFilteredWeatherType(worldMapWeathers[globalQuarter], cityDef.climateType);
		}();

		const int starCount = SkyUtils::getStarCountFromDensity(game.options.getMisc_StarDensity());

		// Get city generation values.
		MapGenerationCityInfo cityGenInfo;
		cityGenInfo.init(cityDef, travelProvinceDef.originalProvinceIndex);

		const int currentDay = gameState.getDate().getDay();
		const WeatherDefinition overrideWeather = [&game, &random, weatherType, currentDay]()
		{
			WeatherDefinition weatherDef;
			weatherDef.initFromClassic(weatherType, currentDay, random);
			return weatherDef;
		}();

		SkyGenerationExteriorInfo skyGenInfo;
		skyGenInfo.init(cityDef.climateType, overrideWeather, currentDay, starCount, cityDef.citySeed,
			cityDef.skySeed, travelProvinceDef.hasAnimatedDistantLand);

		const GameState::WorldMapLocationIDs worldMapLocationIDs(targetProvinceDefID, targetLocationID);

		MapDefinition mapDefinition;
		if (!mapDefinition.initCity(cityGenInfo, skyGenInfo, textureManager))
		{
			DebugCrashFormat("Couldn't init MapDefinition for city \"%s\".", travelLocationDef.name.c_str());
			return;
		}

		GameState::SceneChangeMusicFunc musicFunc = [&random](Game &game)
		{
			// Choose time-based music and enter the game world.
			const MusicLibrary &musicLibrary = MusicLibrary::getInstance();
			const GameState &gameState = game.gameState;
			const MusicDefinition *musicDef = MusicUtils::getExteriorMusicDefinition(gameState.getWeatherDefinition(), gameState.getClock(), random);
			if (musicDef == nullptr)
			{
				DebugLogWarning("Missing exterior music.");
			}

			return musicDef;
		};

		const ArenaCityType cityDefType = cityDef.type;
		const ArenaClimateType cityDefClimateType = cityDef.climateType;
		GameState::SceneChangeMusicFunc jingleMusicFunc = [&random, cityDefType, cityDefClimateType](Game &game)
		{
			const MusicLibrary &musicLibrary = MusicLibrary::getInstance();
			const MusicDefinition *jingleMusicDef = musicLibrary.getRandomMusicDefinitionIf(MusicType::Jingle, random,
				[cityDefType, cityDefClimateType](const MusicDefinition &def)
			{
				DebugAssert(def.type == MusicType::Jingle);
				const JingleMusicDefinition &jingleMusicDef = def.jingle;
				return (jingleMusicDef.cityType == cityDefType) && (jingleMusicDef.climateType == cityDefClimateType);
			});

			if (jingleMusicDef == nullptr)
			{
				DebugLogWarning("Missing jingle music.");
			}

			return jingleMusicDef;
		};

		// Load the destination city.
		gameState.queueMapDefChange(std::move(mapDefinition), std::nullopt, std::nullopt, VoxelInt2::Zero, worldMapLocationIDs, true, overrideWeather);
		gameState.queueMusicOnSceneChange(musicFunc, jingleMusicFunc);

		GameWorldUiInitInfo &gameWorldInitInfo = GameWorldUI::state.initInfo;
		gameWorldInitInfo.init(FastTravelUiModel::getCityArrivalMessage(game, targetProvinceDefID, targetLocationID, travelDays));
		game.setNextContext(GameWorldUI::ContextName);
	}
	else if (travelLocationDef.type == LocationDefinitionType::Dungeon)
	{
		// Named dungeon. Artifact quest dungeons generate 4 floors (isArtifactDungeon = true).
		const ProvinceDefinition &travelProvinceDef = provinceLibrary.getDefinition(targetProvinceDefID);
		const LocationDefinition &travelLocationDef = travelProvinceDef.locations[targetLocationID];
		const LocationDungeonDefinition &dungeonDef = travelLocationDef.dungeon;
		const Player &player = game.player;
		const int origProv = travelProvinceDef.originalProvinceIndex;
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		const int mapStep = std::clamp(player.artifactStep, 0, static_cast<int>(std::size(exeData.quests.artifactProvinces)) - 1);
		const int mapProv = static_cast<int>(exeData.quests.artifactProvinces[mapStep]);
		const bool isArtifactDungeon = player.artifactOffered &&
			(((player.artifactMapLocation == targetLocationID) && (origProv == mapProv)) ||
			 ((player.artifactNextLocation == targetLocationID) && (origProv == player.artifactNextProvince)));

		MapGenerationInteriorInfo interiorGenInfo;
		interiorGenInfo.initDungeon(dungeonDef, isArtifactDungeon);

		const VoxelInt2 playerStartOffset(
			ArenaLevelUtils::RANDOM_DUNGEON_PLAYER_START_OFFSET_X,
			ArenaLevelUtils::RANDOM_DUNGEON_PLAYER_START_OFFSET_Z);

		const GameState::WorldMapLocationIDs worldMapLocationIDs(targetProvinceDefID, targetLocationID);

		MapDefinition mapDefinition;
		if (!mapDefinition.initInterior(interiorGenInfo, textureManager))
		{
			DebugCrashFormat("Couldn't init MapDefinition for named dungeon \"%s\".", travelLocationDef.name.c_str());
			return;
		}

		GameState::SceneChangeMusicFunc musicFunc = [&random](Game &game)
		{
			const MusicDefinition *musicDef = MusicUtils::getRandomDungeonMusicDefinition(random);
			if (musicDef == nullptr)
			{
				DebugLogWarning("Missing dungeon music.");
			}

			return musicDef;
		};

		// Always use clear weather in interiors.
		WeatherDefinition overrideWeather;
		overrideWeather.initClear();

		gameState.queueMapDefChange(std::move(mapDefinition), std::nullopt, std::nullopt, playerStartOffset, worldMapLocationIDs, true, overrideWeather);
		gameState.queueMusicOnSceneChange(musicFunc);

		game.setNextContext(GameWorldUI::ContextName);
	}
	else if (travelLocationDef.type == LocationDefinitionType::MainQuestDungeon)
	{
		// Main quest dungeon. The staff dungeons have a splash image before going to the game world UI.
		const LocationMainQuestDungeonDefinition &mainQuestDungeonDef = travelLocationDef.mainQuest;

		constexpr std::optional<bool> rulerIsMale; // Not needed.
		const std::string interiorDisplayName; // Unused.
		constexpr std::optional<uint16_t> doorVoxelOffset; // Not needed.

		MapGenerationInteriorInfo interiorGenInfo;
		interiorGenInfo.initPrefab(mainQuestDungeonDef.mapFilename, ArenaInteriorType::Dungeon, rulerIsMale, interiorDisplayName, doorVoxelOffset);

		const std::optional<VoxelInt2> playerStartOffset; // Unused for main quest dungeon.
		const GameState::WorldMapLocationIDs worldMapLocationIDs(targetProvinceDefID, targetLocationID);

		MapDefinition mapDefinition;
		if (!mapDefinition.initInterior(interiorGenInfo, textureManager))
		{
			DebugLogErrorFormat("Couldn't init MapDefinition for main quest interior \"%s\".", travelLocationDef.name.c_str());
			return;
		}

		// Always use clear weather in interiors.
		WeatherDefinition overrideWeather;
		overrideWeather.initClear();

		gameState.queueMapDefChange(std::move(mapDefinition), std::nullopt, std::nullopt, VoxelInt2::Zero, worldMapLocationIDs, true, overrideWeather);

		if (mainQuestDungeonDef.type == LocationMainQuestDungeonDefinitionType::Staff)
		{
			// Go to staff dungeon splash image first.
			MainQuestSplashUI::state.provinceDefID = targetProvinceDefID;
			game.setNextContext(MainQuestSplashUI::ContextName);
		}
		else
		{
			GameState::SceneChangeMusicFunc musicFunc = [&random](Game &game)
			{
				const MusicDefinition *musicDef = MusicUtils::getRandomDungeonMusicDefinition(random);
				if (musicDef == nullptr)
				{
					DebugLogWarning("Missing dungeon music.");
				}

				return musicDef;
			};

			gameState.queueMusicOnSceneChange(musicFunc);
			game.setNextContext(GameWorldUI::ContextName);
		}
	}
	else
	{
		DebugNotImplementedMsg(std::to_string(static_cast<int>(travelLocationDef.type)));
	}
}
