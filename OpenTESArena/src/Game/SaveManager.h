#pragma once

#include <string>
#include <vector>

class Game;

class SaveManager
{
public:
	static constexpr int SlotCount = 10;
	static constexpr int MaxSlotNameLength = 47;

	// 25FD:0002. Returns false inside a tavern, temple, or equipment store (and when no active map is loaded).
	static bool canSaveHere(const Game &game);

	// Resolves the directory where NAMES.DAT and OTESA_SAVE.00..09 live.
	static std::string getSavesDirectory(const Game &game);

	// Reads all 10 slot names from NAMES.DAT (empty strings where absent).
	static std::vector<std::string> readSlotNames(const Game &game);

	// Returns true when OTESA_SAVE.0x exists for the slot.
	static bool hasSaveSlot(const Game &game, int slotIndex);

	// Saves full game state to OTESA_SAVE.0x and updates NAMES.DAT.
	static bool saveSlot(Game &game, int slotIndex, const std::string &slotName, std::string *outError = nullptr);

	// Loads OTESA_SAVE.0x, restores player/world state, and queues transition to GameWorldUI.
	static bool loadSlot(Game &game, int slotIndex, std::string *outError = nullptr);
};
