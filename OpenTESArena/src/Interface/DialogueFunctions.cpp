#include "DialogueFunctions.h"
#include "GameWorldUiState.h"
#include "../Assets/BinaryAssetLibrary.h"
#include "../Assets/TextAssetLibrary.h"
#include "../Game/Game.h"
#include "../Game/GameState.h"
#include "../Math/Random.h"
#include "../Math/ArenaMathUtils.h"
#include "../Player/Player.h"
#include "../Stats/CharacterRaceLibrary.h"
#include "../Time/ArenaDateUtils.h"
#include "../Time/Date.h"
#include "../World/MapType.h"
#include "../WorldMap/ArenaLocationUtils.h"
#include "../WorldMap/ProvinceLibrary.h"

#include "components/utilities/String.h"

#include <bit>

namespace
{
	constexpr int DialogueGenderMale = 0;

	static std::string ArtifactDungeonDisplayName(Game &game, int originalProvinceIndex, int locationIndex)
	{
		if (locationIndex < 0)
		{
			return std::string();
		}

		const WorldMapInstance &worldMapInst = game.gameState.getWorldMapInstance();
		const ProvinceLibrary &provinceLibrary = ProvinceLibrary::getInstance();
		for (const ProvinceInstance &provinceInst : worldMapInst.provinces)
		{
			const ProvinceDefinition &provinceDef = provinceLibrary.getDefinition(provinceInst.provinceDefID);
			if (provinceDef.originalProvinceIndex != originalProvinceIndex)
			{
				continue;
			}

			if (locationIndex >= provinceInst.locations.getCount())
			{
				return std::string();
			}

			const LocationInstance &locationInst = provinceInst.locations[locationIndex];
			const LocationDefinition &locationDef = provinceDef.locations[locationInst.locationDefIndex];
			return locationInst.getName(locationDef);
		}

		return std::string();
	}

	static std::string ArtifactDungeonPreviewName(const ExeData &exeData, uint32_t fdeSeed, bool forAdn, uint32_t arenaMinutes)
	{
		const uint32_t mixed = forAdn ? std::rotl(fdeSeed, 4) : (fdeSeed + arenaMinutes);
		const uint32_t nameSeed = forAdn ? std::rotr(fdeSeed, 4) : (fdeSeed + arenaMinutes);
		ArenaRandom placeRandom(mixed);
		const int placeType = std::clamp(static_cast<int>(placeRandom.next() & 7), 0, static_cast<int>(std::size(exeData.equipment.questPlaceTypes)) - 1);
		const std::string &placeWord = exeData.equipment.questPlaceTypes[placeType];
		ArenaRandom nameRandom(nameSeed);
		const std::string npcName = TextAssetLibrary::getInstance().generateNpcName(9, true, nameRandom);
		return placeWord + " of " + npcName;
	}
	constexpr int DialogueGenderFemale = 1;
	constexpr int DialogueGenderNeutral = 2;

	static std::string ProvinceQuestDungeonDisplayName(Game &game, const QuestRecord &record)
	{
		if ((record.targetProvinceDefID >= 0) && (record.targetLocationIndex >= 0))
		{
			const WorldMapInstance &worldMapInst = game.gameState.getWorldMapInstance();
			const ProvinceInstance &provInst = worldMapInst.getProvinceFromDefinition(record.targetProvinceDefID);
			if (record.targetLocationIndex < provInst.locations.getCount())
			{
				const LocationInstance &locInst = provInst.locations[record.targetLocationIndex];
				const ProvinceDefinition &provDef = ProvinceLibrary::getInstance().getDefinition(record.targetProvinceDefID);
				const LocationDefinition &locDef = provDef.locations[locInst.locationDefIndex];
				if (!locInst.nameOverride.empty())
				{
					return locInst.getName(locDef);
				}
			}
		}

		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		const int nameIndex = std::clamp(record.dungeonNameIndex, 0, static_cast<int>(std::size(exeData.equipment.questDungeonNames)) - 1);
		std::string name = exeData.equipment.questDungeonNames[nameIndex];
		const auto replace = [&name](const char *token, const std::string &value)
		{
			const size_t at = name.find(token);
			if (at != std::string::npos)
			{
				name.replace(at, std::strlen(token), value);
			}
		};

		const int placeType = std::clamp(record.placeType, 0, static_cast<int>(std::size(exeData.equipment.questPlaceTypes)) - 1);
		replace("%at", exeData.equipment.questPlaceTypes[placeType]);

		std::string firstName = GameWorldUI::getQuestPersonName(record);
		const size_t space = firstName.find(' ');
		if (space != std::string::npos)
		{
			firstName.resize(space);
		}
		replace("%dnl", firstName);

		if (name.find("%mn") != std::string::npos)
		{
			ArenaRandom monsterRandom(record.madeSeed);
			replace("%mn", TextAssetLibrary::getInstance().generateNpcName(std::clamp(9 + record.creature, 0, 23), true, monsterRandom));
		}

		return name;
	}

	static std::string PickQuestDescWord(Game &game, const ExeDataEquipment::QuestDescWordList &list, const char *fallback)
	{
		// 2DA2:10A5. Seeded from quest nameSeed (+1Eh); low bit is sex (0 = male, 1 = female).
		const QuestRecord *record = game.dialogueManager.activeQuestRecord;
		if ((record == nullptr) || list.words.empty())
		{
			return fallback;
		}

		const uint32_t seed = record->nameSeed;
		ArenaRandom rng(seed);
		game.dialogueManager.dialogueGender = ((seed & 1u) != 0) ? DialogueGenderFemale : DialogueGenderMale;
		const int total = static_cast<int>(list.sharedCount) + static_cast<int>(list.genderedCount);
		if (total <= 0)
		{
			return fallback;
		}

		int idx = static_cast<int>(rng.next() % static_cast<uint32_t>(total));
		if (idx >= static_cast<int>(list.sharedCount))
		{
			const bool isFemale = (rng.getSeed() & 1u) != 0;
			game.dialogueManager.dialogueGender = isFemale ? DialogueGenderFemale : DialogueGenderMale;
			if (isFemale)
			{
				idx += static_cast<int>(list.genderedCount);
			}
		}

		idx = std::clamp(idx, 0, static_cast<int>(list.words.size()) - 1);
		return list.words[idx];
	}
}

std::string DialogueFunctions::get_a(Game &game)
{
	// 2DA2:0179. Quest reward gold (+18h).
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if (record == nullptr)
	{
		return "%a";
	}

	return std::to_string(record->rewardGold);
}

std::string DialogueFunctions::get_adj(Game &game)
{
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	return PickQuestDescWord(game, exeData.equipment.questDescAdj, "%adj");
}

std::string DialogueFunctions::get_adn(Game &game)
{
	const Player &player = game.player;
	if (!player.artifactNextDungeonName.empty())
	{
		return player.artifactNextDungeonName;
	}

	if ((player.artifactNextProvince < 0) || (player.artifactNextLocation < 0))
	{
		return std::string();
	}

	const ProvinceDefinitionID provinceID = ProvinceLibrary::getInstance().findDefinitionIdIf(
		[&player](const ProvinceDefinition &province)
	{
		return province.originalProvinceIndex == player.artifactNextProvince;
	});
	if (provinceID < 0)
	{
		return std::string();
	}

	if (player.artifactNextLocation >= 0)
	{
		return ArtifactDungeonDisplayName(game, player.artifactNextProvince, player.artifactNextLocation);
	}

	if (player.artifactNameSeed != 0)
	{
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		return ArtifactDungeonPreviewName(exeData, player.artifactNameSeed, true, game.gameState.getArenaMinutes());
	}

	return std::string();
}

std::string DialogueFunctions::get_adv(Game &game)
{
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	return PickQuestDescWord(game, exeData.equipment.questDescAdv, "%adv");
}

std::string DialogueFunctions::get_amn(Game &game)
{
	const Player &player = game.player;
	if (!player.artifactMapDungeonName.empty())
	{
		return player.artifactMapDungeonName;
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	int step = player.artifactStep;
	if ((step < 0) || (step >= static_cast<int>(std::size(exeData.quests.artifactProvinces))))
	{
		step = 0;
	}

	if (player.artifactMapLocation >= 0)
	{
		return ArtifactDungeonDisplayName(game, static_cast<int>(exeData.quests.artifactProvinces[step]), player.artifactMapLocation);
	}

	if (player.artifactNameSeed != 0)
	{
		return ArtifactDungeonPreviewName(exeData, player.artifactNameSeed, false, game.gameState.getArenaMinutes());
	}

	return std::string();
}

std::string DialogueFunctions::get_an(Game &game)
{
	// 2DA2:02B3. Informant's name: province's race, male, seed from 0FDE rotated left 3.
	const uint32_t seed = std::rotl(game.player.artifactNameSeed, 3);
	const int originalProvinceIndex = game.gameState.getProvinceDefinition().originalProvinceIndex;
	ArenaRandom nameRandom((seed != 0) ? seed : 1u);
	return TextAssetLibrary::getInstance().generateNpcName(originalProvinceIndex, true, nameRandom);
}

std::string DialogueFunctions::get_at(Game &game)
{
	// 2DA2:0290. Quest dungeon place type (+31h, DATA 730F).
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if (record == nullptr)
	{
		return "%at";
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const int idx = std::clamp(record->placeType, 0, static_cast<int>(std::size(exeData.equipment.questPlaceTypes)) - 1);
	return exeData.equipment.questPlaceTypes[idx];
}

std::string DialogueFunctions::get_art(Game &game)
{
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	int step = game.player.artifactStep;
	if ((step < 0) || (step >= static_cast<int>(std::size(exeData.quests.artifactNames))))
	{
		step = 0;
	}

	return exeData.quests.artifactNames[step];
}

static std::string ArtifactProvinceName(int originalProvinceIndex)
{
	if (originalProvinceIndex < 0)
	{
		return std::string();
	}

	const ProvinceDefinitionID provinceID = ProvinceLibrary::getInstance().findDefinitionIdIf(
		[originalProvinceIndex](const ProvinceDefinition &province)
	{
		return province.originalProvinceIndex == originalProvinceIndex;
	});
	if (provinceID < 0)
	{
		return std::string();
	}

	return ProvinceLibrary::getInstance().getDefinition(provinceID).name;
}

std::string DialogueFunctions::get_apr(Game &game)
{
	return ArtifactProvinceName(game.player.artifactNextProvince);
}

std::string DialogueFunctions::get_arc(Game &game)
{
	if (!game.player.artifactHeld)
	{
		return std::string();
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	int step = game.player.artifactHeldStep;
	if ((step < 0) || (step >= static_cast<int>(std::size(exeData.quests.artifactNames))))
	{
		step = 0;
	}

	return exeData.quests.artifactNames[step];
}

std::string DialogueFunctions::get_ba(Game &game)
{
	return "%ba";
}

std::string DialogueFunctions::get_ccs(Game &game)
{
	// 2DA2:03F2. Town of the current staff piece (DGROUP 80F4).
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const int piece = std::clamp(game.player.staffPieces, 0, 7);
	return exeData.locations.staffTowns[piece];
}

std::string DialogueFunctions::get_cll(Game &game)
{
	// 2DA2:03D1. Clue location name of the current staff piece (DGROUP 81B9).
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const int piece = std::clamp(game.player.staffPieces, 0, 7);
	return exeData.locations.staffClueLocationNames[piece];
}

std::string DialogueFunctions::get_cn(Game &game)
{
	const GameState &gameState = game.gameState;
	const MapType mapType = gameState.getActiveMapType();

	if (mapType == MapType::Wilderness || (gameState.isActiveMapNested() && gameState.getExteriorMapType() == MapType::Wilderness))
	{
		const ProvinceDefinition &provinceDef = gameState.getProvinceDefinition();
		return provinceDef.name;
	}
	else
	{
		const LocationDefinition &locationDef = gameState.getLocationDefinition();
		return locationDef.name;
	}
}

std::string DialogueFunctions::get_cn2(Game &game)
{
	const GameState &gameState = game.gameState;

	auto getLocationGlobalPoint = [](const LocationDefinition &locationDef, const ProvinceDefinition &provinceDef)
	{
		const Int2 localPoint(locationDef.screenX, locationDef.screenY);
		return ArenaLocationUtils::getGlobalPoint(localPoint, provinceDef.getGlobalRect());
	};

	const ProvinceDefinition &playerProvinceDef = gameState.getProvinceDefinition();
	const LocationDefinition &playerLocationDef = gameState.getLocationDefinition();
	const LocationCityDefinition &playerCityDef = playerLocationDef.city;
	const Int2 playerGlobalPoint = getLocationGlobalPoint(playerLocationDef, playerProvinceDef);

	const ProvinceLibrary &provinceLibrary = ProvinceLibrary::getInstance();
	const ProvinceDefinition *closestProvinceDef = nullptr;
	const LocationDefinition *closestLocationDef = nullptr;
	for (int provinceIndex = 0; provinceIndex < provinceLibrary.getProvinceCount(); provinceIndex++)
	{
		const ProvinceDefinition &provinceDef = provinceLibrary.getDefinition(provinceIndex);
		for (const LocationDefinition &locationDef : provinceDef.locations)
		{
			if (locationDef.type != LocationDefinitionType::City)
			{
				continue;
			}

			const LocationCityDefinition &locationCityDef = locationDef.city;
			if (locationCityDef.type != playerCityDef.type)
			{
				continue;
			}

			if (&locationDef == &playerLocationDef)
			{
				continue;
			}

			if (closestLocationDef == nullptr)
			{
				closestProvinceDef = &provinceDef;
				closestLocationDef = &locationDef;
				continue;
			}

			const Int2 globalPoint = getLocationGlobalPoint(locationDef, provinceDef);
			const Int2 closestGlobalPoint = getLocationGlobalPoint(*closestLocationDef, *closestProvinceDef);
			const int distance = ArenaMathUtils::getApproximateEuclideanDistance(globalPoint, playerGlobalPoint);
			const int closestDistance = ArenaMathUtils::getApproximateEuclideanDistance(closestGlobalPoint, playerGlobalPoint);
			if (distance < closestDistance)
			{
				closestProvinceDef = &provinceDef;
				closestLocationDef = &locationDef;
			}
		}
	}

	if (closestLocationDef == nullptr)
	{
		DebugLogErrorFormat("Couldn't find closest matching location to %s.", playerLocationDef.name.c_str());
		return std::string();
	}

	return closestLocationDef->name;
}

std::string DialogueFunctions::get_cp(Game &game)
{
	// 2DA2:03DF. Province of the current staff piece (80EC -> 2F06).
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const int piece = std::clamp(game.player.staffPieces, 0, 7);
	return ArtifactProvinceName(static_cast<int>(exeData.locations.staffProvinces[piece]));
}

std::string DialogueFunctions::get_ct(Game &game)
{
	const GameState &gameState = game.gameState;
	const LocationDefinition &locationDef = gameState.getLocationDefinition();
	if (locationDef.type != LocationDefinitionType::City)
	{
		return std::string();
	}

	const LocationCityDefinition &cityDef = locationDef.city;
	return cityDef.typeDisplayNameLowercase;
}

std::string DialogueFunctions::get_da(Game &game)
{
	// 2DA2:0400. Quest deadline date (+0Ch), " in the year..." trimmed.
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if (record == nullptr)
	{
		return "%da";
	}

	const uint32_t totalDays = record->deadlineMinute / 1440u;
	const int year = static_cast<int>(totalDays / 360u) + 1;
	const int month = static_cast<int>((totalDays % 360u) / 30u);
	const int day = static_cast<int>(totalDays % 30u);
	const Date deadlineDate(year, month, day);
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	std::string dateStr = ArenaDateUtils::makeDateString(deadlineDate, exeData);
	const size_t yearPos = dateStr.find(" in the year");
	if (yearPos != std::string::npos)
	{
		dateStr.resize(yearPos);
	}

	return dateStr;
}

std::string DialogueFunctions::get_de(Game &game)
{
	// 2DA2:0446. Quest days (+0Ch - +8h) / 1440 + 1.
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if (record == nullptr)
	{
		return "%de";
	}

	const uint32_t diff = (record->deadlineMinute >= record->startedAtMinute) ? (record->deadlineMinute - record->startedAtMinute) : 0u;
	return std::to_string((diff / 1440u) + 1u);
}

std::string DialogueFunctions::get_des(Game &game)
{
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	return PickQuestDescWord(game, exeData.equipment.questDescDes, "%des");
}

std::string DialogueFunctions::get_di(Game &game)
{
	const DialogueManager &dialogueManager = game.dialogueManager;
	const std::optional<CardinalDirectionName> &directionName = dialogueManager.dialogueDirection;
	if (!directionName.has_value())
	{
		DebugLogError("Dialogue direction is not set for %di.");
		return "<missing direction>";
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const Span<const std::string> cardinalDirectionStrings = exeData.dialogue.cardinalDirections;
	const int index = static_cast<int>(*directionName);
	return cardinalDirectionStrings[index];
}

std::string DialogueFunctions::get_dit(Game &game)
{
	// 2DA2:04A9. Informant's days left (1194:CFF7).
	const Player &player = game.player;
	if (player.artifactInformantDays <= 0)
	{
		return "0";
	}

	const uint32_t elapsedDays = (game.gameState.getArenaMinutes() - player.artifactInformantStartMinute) / 0x5A0u;
	const int left = std::max(0, player.artifactInformantDays - static_cast<int>(elapsedDays));
	return std::to_string(left);
}

std::string DialogueFunctions::get_doc(Game &game)
{
	const DialogueManager &dialogueManager = game.dialogueManager;
	constexpr int baseEntryKey = 263;
	const int keyOffset = dialogueManager.getEntityOccupationIndex();
	return dialogueManager.getRandomTemplateDatEntryValue(baseEntryKey + keyOffset);
}

std::string DialogueFunctions::get_ds(Game &game)
{
	// 2DA2:0513. Quest person description template (DATA 7388) seeded from nameSeed (+1Eh).
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	if ((record == nullptr) || exeData.equipment.questDescFormat.empty())
	{
		return "%ds";
	}

	std::string templ = exeData.equipment.questDescFormat;
	const std::string blank = (exeData.equipment.questDescBlank.size() == 4) ? exeData.equipment.questDescBlank : std::string("%non");
	ArenaRandom rng(record->nameSeed);
	auto roll = [&rng]() -> int { return static_cast<int>(rng.next() % 100u); };
	auto putBlank = [&templ, &blank](size_t pos)
	{
		if ((pos != std::string::npos) && (pos + 4 <= templ.size()))
		{
			templ.replace(pos, 4, blank);
		}
	};

	if (roll() < 0x1E)
	{
		int bx = 0;
		if ((roll() & 1) != 0)
		{
			bx = roll();
		}
		putBlank(0);
		if ((bx & 1) == 0)
		{
			putBlank(5);
		}
	}

	const size_t prePos = templ.find("%pre");
	if (roll() >= 0x28)
	{
		putBlank(prePos);
	}

	const size_t sufPos = templ.find("%suf");
	if (roll() >= 0x14)
	{
		putBlank(sufPos);
	}

	// Expand nested %adv/%adj/%des/%pre/%suf/%non and normalize spaces just like 1194:A559.
	std::string expanded = game.dialogueManager.getSubstitutedText(templ.c_str(), 1000);
	std::string cleaned;
	cleaned.reserve(expanded.size());
	bool prevSpace = true;
	for (const char ch : expanded)
	{
		if ((ch == ' ') || (ch == '\n') || (ch == '\r'))
		{
			if (!prevSpace)
			{
				cleaned.push_back(' ');
				prevSpace = true;
			}
		}
		else
		{
			cleaned.push_back(ch);
			prevSpace = false;
		}
	}

	while (!cleaned.empty() && (cleaned.back() == ' '))
	{
		cleaned.pop_back();
	}

	return cleaned;
}

std::string DialogueFunctions::get_du(Game &game)
{
	// 2DA2:058A. Quest duration in days (+0Ch - +8h) / 1440.
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if (record == nullptr)
	{
		return "%du";
	}

	const uint32_t diff = (record->deadlineMinute >= record->startedAtMinute) ? (record->deadlineMinute - record->startedAtMinute) : 0u;
	return std::to_string(diff / 1440u);
}

std::string DialogueFunctions::get_dnl(Game &game)
{
	// 2DA2:04C5. Quest person's first name.
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if (record == nullptr)
	{
		return "%dnl";
	}

	std::string fullName = GameWorldUI::getQuestPersonName(*record);
	const size_t space = fullName.find(' ');
	return (space != std::string::npos) ? fullName.substr(0, space) : fullName;
}

std::string DialogueFunctions::get_ef(Game &game)
{
	return "%ef";
}

std::string DialogueFunctions::get_en(Game &game)
{
	const GameState &gameState = game.gameState;
	const MapDefinition &mapDef = gameState.getActiveMapDef();
	if (mapDef.getMapType() == MapType::Interior)
	{
		const MapDefinitionInterior &interior = mapDef.getSubDefinition().interior;
		if ((interior.interiorType == ArenaInteriorType::Equipment) && !interior.displayName.empty())
		{
			return interior.displayName;
		}
		return "the equipment store";
	}

	const DialogueManager &dialogueManager = game.dialogueManager;
	return dialogueManager.getNearestEquipmentStoreName();
}

std::string DialogueFunctions::get_fq(Game &game)
{
	// 2DA2:06A1. Quest giver's first name.
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if ((record == nullptr) || (record->originProvinceDefID < 0))
	{
		return "%fq";
	}

	const ProvinceDefinition &prov = ProvinceLibrary::getInstance().getDefinition(record->originProvinceDefID);
	const bool isMale = (record->nameSeed & 3u) != 0;
	game.dialogueManager.dialogueGender = isMale ? DialogueGenderMale : DialogueGenderFemale;
	ArenaRandom rng(record->nameSeed);
	const std::string fullName = TextAssetLibrary::getInstance().generateNpcName(prov.originalProvinceIndex, isMale, rng);
	const size_t space = fullName.find(' ');
	return (space != std::string::npos) ? fullName.substr(0, space) : fullName;
}

std::string DialogueFunctions::get_fn(Game &game)
{
	DialogueManager &dialogueManager = game.dialogueManager;
	const EntityInstance &entityInst = dialogueManager.getEntityInstance();
	const EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	const EntityDialogueState &dialogueState = entityChunkManager.dialogueStates.get(entityInst.dialogueStateID);
	dialogueManager.dialogueGender = dialogueState.isMale ? DialogueGenderMale : DialogueGenderFemale;

	const std::string entityName = DialogueFunctions::get_n(game);
	return String::split(entityName)[0];
}

std::string DialogueFunctions::get_g(Game &game)
{
	const DialogueManager &dialogueManager = game.dialogueManager;
	if (!dialogueManager.isDialogueGenderValid())
	{
		DebugLogError("Dialogue gender is not set for %g.");
		return "<missing subject gender>";
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const Span<const std::string> pronouns = exeData.dialogue.subjectPronouns;
	return pronouns[dialogueManager.dialogueGender];
}

std::string DialogueFunctions::get_g2(Game &game)
{
	const DialogueManager &dialogueManager = game.dialogueManager;
	if (!dialogueManager.isDialogueGenderValid())
	{
		DebugLogError("Dialogue gender is not set for %g2.");
		return "<missing object gender>";
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const Span<const std::string> pronouns = exeData.dialogue.objectPronouns;
	return pronouns[dialogueManager.dialogueGender];
}

std::string DialogueFunctions::get_g3(Game &game)
{
	const DialogueManager &dialogueManager = game.dialogueManager;
	if (!dialogueManager.isDialogueGenderValid())
	{
		DebugLogError("Dialogue gender is not set for %g3.");
		return "<missing possessive gender>";
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const Span<const std::string> pronouns = exeData.dialogue.possessivePronouns;
	return pronouns[dialogueManager.dialogueGender];
}

std::string DialogueFunctions::get_hc(Game &game)
{
	const Player &player = game.player;
	const CharacterRaceDefinition &raceDef = CharacterRaceLibrary::getInstance().getDefinition(player.raceDefID);
	const ProvinceDefinition &playerHomeProvince = ProvinceLibrary::getInstance().getDefinition(raceDef.provinceDefID);
	return playerHomeProvince.name;
}

std::string DialogueFunctions::get_hod(Game &game)
{
	return "%hod";
}

std::string DialogueFunctions::get_jok(Game &game)
{
	const DialogueManager &dialogueManager = game.dialogueManager;
	return dialogueManager.getRandomTemplateDatEntryValue(363);
}

std::string DialogueFunctions::get_lp(Game &game)
{
	const GameState &gameState = game.gameState;
	const ProvinceDefinition &provinceDef = gameState.getProvinceDefinition();
	return provinceDef.name;
}

std::string DialogueFunctions::get_mi(Game &game)
{
	// 2DA2:0786. Province quest item name (+6, DATA 4A3B).
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if (record == nullptr)
	{
		return "%mi";
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const int idx = std::clamp(record->amount, 0, static_cast<int>(std::size(exeData.equipment.questProvinceItemNames)) - 1);
	return exeData.equipment.questProvinceItemNames[idx];
}

std::string DialogueFunctions::get_mn(Game &game)
{
	// 2DA2:079F. Quest monster's name (set 9 + creature, seed madeSeed, SEX = 2).
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if (record == nullptr)
	{
		return "%mn";
	}

	game.dialogueManager.dialogueGender = DialogueGenderNeutral;
	ArenaRandom monsterRandom(record->madeSeed);
	return TextAssetLibrary::getInstance().generateNpcName(std::clamp(9 + record->creature, 0, 23), true, monsterRandom);
}

std::string DialogueFunctions::get_mpr(Game &game)
{
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	int step = game.player.artifactStep;
	if ((step < 0) || (step >= static_cast<int>(std::size(exeData.quests.artifactProvinces))))
	{
		step = 0;
	}

	return ArtifactProvinceName(exeData.quests.artifactProvinces[step]);
}

std::string DialogueFunctions::get_mt(Game &game)
{
	// 2DA2:07E2. Quest monster kind (+30h, DATA 465D).
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if ((record == nullptr) || (record->creature < 0))
	{
		return "%mt";
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const int idx = std::clamp(record->creature, 0, static_cast<int>(std::size(exeData.entities.creatureNames)) - 1);
	return exeData.entities.creatureNames[idx];
}

std::string DialogueFunctions::get_n(Game &game)
{
	DialogueManager &dialogueManager = game.dialogueManager;

	const EntityInstance &entityInst = dialogueManager.getEntityInstance();
	const EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	const EntityDialogueState &dialogueState = entityChunkManager.dialogueStates.get(entityInst.dialogueStateID);
	dialogueManager.dialogueGender = dialogueState.isMale ? DialogueGenderMale : DialogueGenderFemale;

	const EntityNpcName &npcName = entityChunkManager.npcNames.get(entityInst.npcNameID);
	return npcName.name;
}

std::string DialogueFunctions::get_nap(Game &game)
{
	// 2DA2:0840. Informant's negotiated asking price (0FEE).
	return std::to_string(std::max(0, game.player.artifactInformantPrice));
}

std::string DialogueFunctions::get_nc(Game &game)
{
	// 2DA2:0866. Quest person / prisoner name (6DD4).
	if (!game.dialogueManager.questPrisonerName.empty())
	{
		return game.dialogueManager.questPrisonerName;
	}

	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if (record != nullptr)
	{
		const bool isMale = (record->stage == 4) || ((record->amount & 1) == 0);
		game.dialogueManager.dialogueGender = isMale ? DialogueGenderMale : DialogueGenderFemale;
		return GameWorldUI::getQuestPersonName(*record);
	}

	return "%nc";
}

std::string DialogueFunctions::get_ne(Game &game)
{
	// 2DA2:08A4. Quest's other person (escort/rescue/delivery recipient).
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if (record == nullptr)
	{
		return "%ne";
	}

	const bool isMale = (record->stage == 4) || ((record->amount & 1) == 0);
	game.dialogueManager.dialogueGender = isMale ? DialogueGenderMale : DialogueGenderFemale;
	return GameWorldUI::getQuestPersonName(*record);
}

std::string DialogueFunctions::get_nh(Game &game)
{
	return "%nh";
}

std::string DialogueFunctions::get_nhd(Game &game)
{
	return "%nhd";
}

std::string DialogueFunctions::get_non(Game &game)
{
	return std::string();
}

std::string DialogueFunctions::get_nr(Game &game)
{
	// 2DA2:08A4. Alias of %ne.
	return DialogueFunctions::get_ne(game);
}

std::string DialogueFunctions::get_nt(Game &game)
{
	const GameState &gameState = game.gameState;
	const DialogueManager &dialogueManager = game.dialogueManager;
	if (dialogueManager.useArtifactInformantTavern && !game.player.artifactInformantTavernName.empty())
	{
		return game.player.artifactInformantTavernName;
	}

	if ((dialogueManager.activeQuestRecord != nullptr) &&
		dialogueManager.activeQuestRecord->errand &&
		(dialogueManager.activeQuestRecord->giverX >= 0) &&
		(dialogueManager.activeQuestRecord->giverZ >= 0) &&
		(gameState.getActiveMapType() == MapType::City))
	{
		const std::string questTavern = dialogueManager.getBuildingNameAtWorldVoxel(
			WorldInt2(dialogueManager.activeQuestRecord->giverX, dialogueManager.activeQuestRecord->giverZ));
		if (!questTavern.empty())
		{
			return questTavern;
		}
	}

	const MapDefinition &mapDef = gameState.getActiveMapDef();

	std::string nearestTavernName;
	if (mapDef.getMapType() == MapType::Interior)
	{
		const MapDefinitionInterior &mapDefInterior = mapDef.getSubDefinition().interior;
		nearestTavernName = mapDefInterior.displayName;
	}
	else
	{
		nearestTavernName = dialogueManager.getNearestTavernName();
	}

	return nearestTavernName;
}

std::string DialogueFunctions::get_o(Game &game)
{
	// 2DA2:0A72 / 1193. Quest opponent faction/rival name by +22h (ambushRow).
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const Player &player = game.player;
	int row = player.ambushFactionRow;
	const QuestRecord *activeQuest = nullptr;
	for (const QuestRecord &record : player.quests.provinceQuests)
	{
		if (record.kind == QuestRecord::KindUnderway)
		{
			activeQuest = &record;
			if (row < 0)
			{
				row = record.ambushRow;
			}
			break;
		}
	}

	if (row < 0)
	{
		row = 0;
	}

	if (row == 7)
	{
		DialogueManager &dialogueManager = game.dialogueManager;
		if (activeQuest != nullptr)
		{
			dialogueManager.dialogueGender = ((activeQuest->nameSeed & 1u) != 0) ? DialogueGenderFemale : DialogueGenderMale;
		}

		const std::string &rivalFmt = exeData.quests.rivalFormat;
		if (!rivalFmt.empty())
		{
			if (rivalFmt.find('%') != std::string::npos)
			{
				return dialogueManager.getSubstitutedText(rivalFmt.c_str());
			}
			return rivalFmt;
		}

		return (activeQuest != nullptr) ? GameWorldUI::getQuestPersonName(*activeQuest) : std::string("a rival");
	}

	if ((row >= 0) && (row < static_cast<int>(std::size(exeData.quests.factionNames))))
	{
		return exeData.quests.factionNames[row];
	}

	return exeData.quests.factionNames[0];
}

std::string DialogueFunctions::get_oap(Game &game)
{
	// 2DA2:0A8E. Informant's original asking price (0FEE).
	return std::to_string(std::max(0, game.player.artifactInformantPrice));
}

std::string DialogueFunctions::get_oc(Game &game)
{
	const DialogueManager &dialogueManager = game.dialogueManager;
	constexpr int entryKey = 262;
	const int index = dialogueManager.getEntityOccupationIndex();
	return dialogueManager.getTemplateDatEntryValueAtIndex(entryKey, index);
}

std::string DialogueFunctions::get_omq(Game &game)
{
	// 2DA2:0AC8. Errand item name (goalKind * 10 + amount, DATA 4A58).
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if (record == nullptr)
	{
		return "%omq";
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const int idx = std::clamp((record->goalKind * 10) + record->amount, 0, static_cast<int>(std::size(exeData.equipment.questErrandItemNames)) - 1);
	return exeData.equipment.questErrandItemNames[idx];
}

std::string DialogueFunctions::get_opp(Game &game)
{
	// 2DA2:0AF3. Opponent creature or human class name for quest ambush text.
	const int spawnID = game.player.ambushOpponentSpawnID;
	if (spawnID < 0)
	{
		return "foe";
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	if (spawnID >= 0x18)
	{
		const int classIndex = spawnID - 0x18;
		if ((classIndex >= 0) && (classIndex < static_cast<int>(std::size(exeData.equipment.questFetchNames))))
		{
			return exeData.equipment.questFetchNames[classIndex];
		}
	}
	else if (spawnID < static_cast<int>(std::size(exeData.entities.creatureNames)))
	{
		return exeData.entities.creatureNames[spawnID];
	}

	return "foe";
}

std::string DialogueFunctions::get_oth(Game &game)
{
	DialogueManager &dialogueManager = game.dialogueManager;
	const int oathsEntryKey = dialogueManager.getOathsEntryKey();
	return dialogueManager.getRandomTemplateDatEntryValue(oathsEntryKey);
}

std::string DialogueFunctions::get_pcn(Game &game)
{
	const Player &player = game.player;
	DialogueManager &dialogueManager = game.dialogueManager;
	dialogueManager.dialogueGender = player.male ? DialogueGenderMale : DialogueGenderFemale;

	return player.displayName;
}

std::string DialogueFunctions::get_pcf(Game &game)
{
	const Player &player = game.player;
	DialogueManager &dialogueManager = game.dialogueManager;
	dialogueManager.dialogueGender = player.male ? DialogueGenderMale : DialogueGenderFemale;

	return game.player.firstName;
}

std::string DialogueFunctions::get_pre(Game &game)
{
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	return PickQuestDescWord(game, exeData.equipment.questDescPre, "%pre");
}

std::string DialogueFunctions::get_qc(Game &game)
{
	// 2DA2:0C0C. Quest giver's city (+25h).
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if ((record == nullptr) || (record->originProvinceDefID < 0))
	{
		return "%qc";
	}

	const ProvinceDefinition &prov = ProvinceLibrary::getInstance().getDefinition(record->originProvinceDefID);
	if ((record->originLocationIndex < 0) || (record->originLocationIndex >= static_cast<int>(prov.locations.size())))
	{
		return "%qc";
	}

	return prov.locations[record->originLocationIndex].name;
}

std::string DialogueFunctions::get_qt(Game &game)
{
	return "%qt";
}

std::string DialogueFunctions::get_qf(Game &game)
{
	return "%qf";
}

std::string DialogueFunctions::get_qmn(Game &game)
{
	// 2DA2:0C20. Nearby quest monster/target name for 5A6h (05CA bit 200h).
	if (!game.dialogueManager.questNearbyMonsterName.empty())
	{
		return game.dialogueManager.questNearbyMonsterName;
	}

	return "%qmn";
}

std::string DialogueFunctions::get_r(Game &game)
{
	// 2DA2:0C50. Quest person's relationship (+27h, DATA 4931).
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if (record == nullptr)
	{
		return "%r";
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const int idx = std::clamp(record->amount, 0, static_cast<int>(std::size(exeData.equipment.questPlaceKinds)) - 1);
	const bool isMale = (record->amount & 1) == 0;
	game.dialogueManager.dialogueGender = isMale ? DialogueGenderMale : DialogueGenderFemale;
	return exeData.equipment.questPlaceKinds[idx];
}

std::string DialogueFunctions::get_ra(Game &game)
{
	const Player &player = game.player;
	const CharacterRaceDefinition &raceDef = CharacterRaceLibrary::getInstance().getDefinition(player.raceDefID);
	return raceDef.singularName;
}

std::string DialogueFunctions::get_rcn(Game &game)
{
	const GameState &gameState = game.gameState;
	const ProvinceDefinition &provinceDef = gameState.getProvinceDefinition();
	ArenaRandom tempRandom(game.arenaRandom.getSeed());
	const int randomCityStateIndex = tempRandom.next(8);
	const LocationDefinition &selectedLocationDef = provinceDef.locations[randomCityStateIndex];
	return selectedLocationDef.name;
}

std::string DialogueFunctions::get_rf(Game &game)
{
	const GameState &gameState = game.gameState;
	const int originalProvinceIndex = gameState.getProvinceDefinition().originalProvinceIndex;
	const LocationDefinition &locationDef = gameState.getLocationDefinition();
	const LocationCityDefinition &cityDef = locationDef.city;
	const bool isRulerMale = cityDef.rulerIsMale;
	ArenaRandom tempRandom(cityDef.rulerSeed);

	std::string str;
	if (originalProvinceIndex == ArenaLocationUtils::CENTER_PROVINCE_INDEX)
	{
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		str = exeData.locations.centerProvinceRulerName;
	}
	else
	{
		const TextAssetLibrary &textAssetLibrary = TextAssetLibrary::getInstance();
		const std::string fullName = textAssetLibrary.generateNpcName(originalProvinceIndex, isRulerMale, tempRandom);
		const Buffer<std::string> tokens = String::split(fullName, ' ');
		str = tokens[0];
	}

	DialogueManager &dialogueManager = game.dialogueManager;
	dialogueManager.dialogueGender = isRulerMale ? DialogueGenderMale : DialogueGenderFemale;

	return str;
}

std::string DialogueFunctions::get_rpn(Game &game)
{
	ArenaRandom tempRandom(game.arenaRandom.getSeed());
	const ProvinceLibrary &provinceLibrary = ProvinceLibrary::getInstance();
	const int randomProvinceIndex = tempRandom.next(provinceLibrary.getProvinceCount());
	const ProvinceDefinition &selectedProvinceDef = provinceLibrary.getDefinition(randomProvinceIndex);
	return selectedProvinceDef.name;
}

std::string DialogueFunctions::get_sn(Game &game)
{
	const GameState &gameState = game.gameState;
	const DialogueManager &dialogueManager = game.dialogueManager;
	const int originalProvinceIndex = gameState.getProvinceDefinition().originalProvinceIndex;
	ArenaRandom tempRandom(dialogueManager.entityInstID);
	const TextAssetLibrary &textAssetLibrary = TextAssetLibrary::getInstance();
	const std::string fullName = textAssetLibrary.generateNpcName(originalProvinceIndex, false, tempRandom);
	const Buffer<std::string> tokens = String::split(fullName, ' ');
	return tokens[0];
}

std::string DialogueFunctions::get_st(Game &game)
{
	const GameState &gameState = game.gameState;
	const DialogueManager &dialogueManager = game.dialogueManager;
	const LocationDefinition &locationDef = gameState.getLocationDefinition();
	const LocationCityDefinition &cityDef = locationDef.city;
	const Span<const ArenaWeatherType> globalWeathers = gameState.getWorldMapWeathers();

	// War/peace depends on weather which in theory is a slow-changing global variable.
	const int originalProvinceIndex = gameState.getProvinceDefinition().originalProvinceIndex;
	const int locationIndex = gameState.getLocationIndex();
	const int quarterIndex = gameState.getLocationGlobalQuarter(originalProvinceIndex, locationIndex);
	const ArenaWeatherType quarterWeather = globalWeathers[quarterIndex];
	const uint32_t seed1 = cityDef.citySeed;
	const uint32_t seed2 = (seed1 & 0xFF) + (static_cast<int>(quarterWeather) & 0x7);
	const uint32_t seed = (seed1 & 0xFFFFFF00) | (seed2 & 0xFF);
	ArenaRandom tempRandom(seed);
	
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const int index = tempRandom.next(2);
	DebugAssertIndex(exeData.dialogue.neighborWarPeace, index);
	return exeData.dialogue.neighborWarPeace[index];
}

std::string DialogueFunctions::get_suf(Game &game)
{
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	return PickQuestDescWord(game, exeData.equipment.questDescSuf, "%suf");
}

std::string DialogueFunctions::get_t(Game &game)
{
	const GameState &gameState = game.gameState;
	const int originalProvinceIndex = gameState.getProvinceDefinition().originalProvinceIndex;
	const LocationDefinition &locationDef = gameState.getLocationDefinition();
	const LocationCityDefinition &cityDef = locationDef.city;
	const int localCityID = gameState.getLocationIndex();
	const ArenaLocationType locationType = ArenaLocationUtils::getCityType(localCityID);
	const BinaryAssetLibrary &binaryAssetLibrary = BinaryAssetLibrary::getInstance();
	ArenaRandom random(game.arenaRandom.getSeed());
	return binaryAssetLibrary.getRulerTitle(originalProvinceIndex, locationType, cityDef.rulerIsMale, random);
}

std::string DialogueFunctions::get_tan(Game &game)
{
	// 2DA2:0D68. Province quest dungeon name (DGROUP 6D49).
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if (record == nullptr)
	{
		return "%tan";
	}

	return ProvinceQuestDungeonDisplayName(game, *record);
}

std::string DialogueFunctions::get_tc(Game &game)
{
	// 2DA2:0D7A. Quest target city (+24h).
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if (record == nullptr)
	{
		return "%tc";
	}

	const int provID = (record->targetProvinceDefID >= 0) ? record->targetProvinceDefID : record->originProvinceDefID;
	const int locIdx = (record->targetLocationIndex >= 0) ? record->targetLocationIndex : record->originLocationIndex;
	if ((provID < 0) || (locIdx < 0))
	{
		return DialogueFunctions::get_cn(game);
	}

	const WorldMapInstance &worldMapInst = game.gameState.getWorldMapInstance();
	const ProvinceInstance &provInst = worldMapInst.getProvinceFromDefinition(provID);
	const ProvinceDefinition &provDef = ProvinceLibrary::getInstance().getDefinition(provID);
	if (locIdx < provInst.locations.getCount())
	{
		const LocationInstance &locInst = provInst.locations[locIdx];
		const LocationDefinition &locDef = provDef.locations[locInst.locationDefIndex];
		return locInst.getName(locDef);
	}

	if (locIdx < static_cast<int>(provDef.locations.size()))
	{
		return provDef.locations[locIdx].name;
	}

	return "%tc";
}

std::string DialogueFunctions::get_tem(Game &game)
{
	const GameState &gameState = game.gameState;
	const MapDefinition &mapDef = gameState.getActiveMapDef();
	if (mapDef.getMapType() == MapType::Interior)
	{
		const MapDefinitionInterior &interior = mapDef.getSubDefinition().interior;
		if ((interior.interiorType == ArenaInteriorType::Temple) && !interior.displayName.empty())
		{
			return interior.displayName;
		}
		return "the temple";
	}

	const DialogueManager &dialogueManager = game.dialogueManager;
	return dialogueManager.getNearestTempleName();
}

std::string DialogueFunctions::get_tg(Game &game)
{
	return "%tg";
}

std::string DialogueFunctions::get_ti(Game &game)
{
	// 2DA2:058A. Alias of %du (quest duration in days).
	return DialogueFunctions::get_du(game);
}

std::string DialogueFunctions::get_tl(Game &game)
{
	// 2DA2:0EB4. Quest's target place (building or dungeon).
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if (record == nullptr)
	{
		return "%tl";
	}

	if (record->goalKind == 7)
	{
		return ProvinceQuestDungeonDisplayName(game, *record);
	}

	if (!record->goalName.empty())
	{
		return record->goalName;
	}

	if ((record->goalKind != 2) && (record->goalX >= 0) && (record->goalZ >= 0) &&
		(game.gameState.getActiveMapType() == MapType::City) &&
		(record->targetProvinceDefID == game.gameState.getProvinceDefID()) &&
		(record->targetLocationIndex == game.gameState.getLocationIndex()))
	{
		const std::string name = game.dialogueManager.getBuildingNameAtWorldVoxel(WorldInt2(record->goalX, record->goalZ));
		if (!name.empty())
		{
			return name;
		}
	}

	switch (record->goalKind)
	{
	case 0: return "the tavern";
	case 1: return "the equipment store";
	case 2: return "the Palace";
	case 3: return "the temple";
	default: return "%tl";
	}
}

std::string DialogueFunctions::get_tq(Game &game)
{
	// 2DA2:0FF7. Quest giver's ruler title.
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if ((record == nullptr) || (record->originProvinceDefID < 0))
	{
		return "%tq";
	}

	const ProvinceDefinition &prov = ProvinceLibrary::getInstance().getDefinition(record->originProvinceDefID);
	const ArenaLocationType locType = ArenaLocationUtils::getCityType(record->originLocationIndex);
	const bool isMale = (record->nameSeed & 3u) != 0;
	game.dialogueManager.dialogueGender = isMale ? DialogueGenderMale : DialogueGenderFemale;
	ArenaRandom rng(record->nameSeed);
	return BinaryAssetLibrary::getInstance().getRulerTitle(prov.originalProvinceIndex, locType, isMale, rng);
}

std::string DialogueFunctions::get_tt(Game &game)
{
	// 2DA2:1029. Quest target class (+2Fh - 18h, DGROUP 2A62).
	const QuestRecord *record = game.dialogueManager.activeQuestRecord;
	if (record == nullptr)
	{
		return "%tt";
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const int classIndex = record->detail - 0x18;
	if ((classIndex >= 0) && (classIndex < static_cast<int>(std::size(exeData.equipment.questFetchNames))))
	{
		return exeData.equipment.questFetchNames[classIndex];
	}

	return "%tt";
}
