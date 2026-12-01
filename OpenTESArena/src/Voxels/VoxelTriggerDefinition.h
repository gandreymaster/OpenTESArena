#pragma once

#include <string>
#include <vector>

#include "VoxelUtils.h"

struct VoxelTriggerSoundDefinition
{
	std::string filename;

	void init(const std::string &filename);
};

struct VoxelTriggerLoreTextDefinition
{
	std::string text;
	bool isDisplayedOnce;

	VoxelTriggerLoreTextDefinition();

	void init(const std::string &text, bool isDisplayedOnce);
};

struct VoxelTriggerKeyDefinition
{
	int keyID; // For texture lookup

	VoxelTriggerKeyDefinition();

	void init(int keyID);
};

struct VoxelTriggerRiddleDefinition
{
	std::vector<std::string> answers;
	std::string riddle;
	std::string correct;
	std::string wrong;
	int rightLockLevel;
	int wrongLockLevel;

	VoxelTriggerRiddleDefinition();

	void init(const std::vector<std::string> &answers, const std::string &riddle,
		const std::string &correct, const std::string &wrong,
		int rightLockLevel, int wrongLockLevel);
};

// @todo: use all these separately actually and just keep XYZ in each of them since keys aren't a physics zone like the other two

// Can have a sound and/or text definition.
struct VoxelTriggerDefinition
{
	SNInt x;
	int y;
	WEInt z;
	VoxelTriggerSoundDefinition sound;
	VoxelTriggerLoreTextDefinition loreText;
	VoxelTriggerKeyDefinition key;
	VoxelTriggerRiddleDefinition riddle;

	VoxelTriggerDefinition();

	void init(SNInt x, int y, WEInt z);

	bool hasSoundDef() const;
	bool hasLoreTextDef() const;
	bool hasKeyDef() const;
	bool hasRiddleDef() const;
	bool hasValidDefForPhysics() const;
};
