#pragma once

#include <functional>
#include <vector>

#include "components/utilities/Singleton.h"

#include "ItemDefinition.h"

struct ExeData;

using ItemLibraryPredicate = std::function<bool(const ItemDefinition &itemDef)>;

// Stores all item definitions for the game.
class ItemLibrary : public Singleton<ItemLibrary>
{
private:
	std::vector<ItemDefinition> itemDefs;
	int baseDefinitionCount = 0;
public:
	void init(const ExeData &exeData);

	int getCount() const;
	int getBaseCount() const;
	ItemDefinitionID addDefinition(ItemDefinition &&itemDef);
	ItemDefinitionID findOrAddDefinition(const ItemDefinition &itemDef);
	const ItemDefinition &getDefinition(ItemDefinitionID id) const;
	int getFirstDefinitionIndexIf(const ItemLibraryPredicate &predicate) const;
	std::vector<ItemDefinitionID> getDefinitionIDsIf(const ItemLibraryPredicate &predicate) const;

	// For loot containers only.
	const ItemDefinition &getGoldDefinition() const;
	ItemDefinitionID getGoldDefinitionID() const;
};
