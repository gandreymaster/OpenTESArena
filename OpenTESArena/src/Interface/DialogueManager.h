#pragma once

#include <optional>
#include <string>

#include "DialogueFunctions.h"
#include "../Entities/EntityInstance.h"
#include "../World/CardinalDirectionName.h"

#include "components/utilities/Buffer.h"

enum class ArenaMenuType;
struct QuestRecord;

// Each entry in the "Where is..." list box.
struct DialogueDirectionsEntry
{
	std::string displayString;
	ArenaMenuType menuType;
	bool showsDetailList;

	DialogueDirectionsEntry(const std::string &displayString, ArenaMenuType menuType, bool showsDetailList);

	bool isCityOnly() const;
};

// Each entry in the "Where is..." list box after selecting an entry that shows a detailed list.
struct DialogueDirectionsDetailEntry
{
	std::string buildingName;
	WorldInt3 entranceWorldVoxel;

	DialogueDirectionsDetailEntry(const std::string &buildingName, WorldInt3 entranceWorldVoxel);
};

struct DialogueManager
{
	Game *game;

	// Copies of dialogue directions for "Where is..." UI. Sometimes more entries (e.g. main quest) are appended afterwards.
	std::vector<DialogueDirectionsEntry> cityDirectionsEntries;
	std::vector<DialogueDirectionsEntry> wildernessDirectionsEntries;

	// The entity the player is talking to, or -1 if entering a building.
	EntityInstanceID entityInstID;
	int dialogueGender; // 0: male, 1: female, 2: neutral
	std::optional<CardinalDirectionName> dialogueDirection; // For NPCs giving directions.
	bool useArtifactInformantTavern; // 0AB2 == 0: %nt expands to the artifact informant's tavern.
	const QuestRecord *activeQuestRecord; // Active quest record for %tq, %fq, %qc, %da, %r, %nc.
	std::string questNearbyMonsterName; // %qmn for one-time quest message 5A6h (05CA bit 200h).
	std::string questPrisonerName; // 6DD4. Rescued prisoner name from seed.

	DialogueManager();

	void init(Game &game);

	void beginDialogue(EntityInstanceID entityInstID);
	void endDialogue();
	void clearSession();

	const EntityInstance &getEntityInstance() const;
	ArenaNpcPersonalityType getEntityPersonalityType() const;
	bool hasEntityBeenIntroduced() const;
	WorldDouble2 getEntityPosition() const;
	int getEntityOccupationIndex() const;
	bool isDialogueGenderValid() const;
	std::string getNearestEquipmentStoreName() const;
	std::string getNearestTavernName() const;
	std::string getNearestTempleName() const;
	std::string getBuildingNameAtWorldVoxel(const WorldInt2 &worldVoxel) const;
	int getOathsEntryKey() const;

	const std::string &getTemplateDatEntryValueAtIndex(int entryKey, int index) const;
	const std::string &getRandomTemplateDatEntryValue(int entryKey) const;

	// Scans the text for substitution tokens and returns a fully replaced string for display.
	std::string getSubstitutedText(const char *text, int maxCharsPerLine = 65);
};
