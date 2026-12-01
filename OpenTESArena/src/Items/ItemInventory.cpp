#include "ItemInventory.h"
#include "ItemLibrary.h"

#include "components/debug/Debug.h"

int ItemInventory::getTotalSlotCount() const
{
	return static_cast<int>(this->items.size());
}

int ItemInventory::getEmptySlotCount() const
{
	int count = 0;
	for (int i = 0; i < this->getTotalSlotCount(); i++)
	{
		const ItemInstance &itemInst = this->getSlot(i);
		if (!itemInst.isValid())
		{
			count++;
		}
	}

	return count;
}

int ItemInventory::getOccupiedSlotCount() const
{
	return this->getTotalSlotCount() - this->getEmptySlotCount();
}

ItemInstance &ItemInventory::getSlot(int index)
{
	DebugAssertIndex(this->items, index);
	return this->items[index];
}

const ItemInstance &ItemInventory::getSlot(int index) const
{
	DebugAssertIndex(this->items, index);
	return this->items[index];
}

double ItemInventory::getWeight() const
{
	const ItemLibrary &itemLibrary = ItemLibrary::getInstance();

	double totalWeight = 0.0;
	for (int i = 0; i < this->getTotalSlotCount(); i++)
	{
		const ItemInstance &itemInst = this->getSlot(i);
		if (!itemInst.isValid())
		{
			continue;
		}

		const ItemDefinition &itemDef = itemLibrary.getDefinition(itemInst.defID);
		totalWeight += itemDef.getWeight();
	}

	return totalWeight;
}

int ItemInventory::getCountOf(ItemDefinitionID defID) const
{
	int count = 0;
	for (int i = 0; i < this->getTotalSlotCount(); i++)
	{
		const ItemInstance &itemInst = this->getSlot(i);
		if (itemInst.isValid() && (itemInst.defID == defID))
		{
			count += itemInst.stackAmount;
		}
	}

	return count;
}

int ItemInventory::getValidSlotCountBeforeIndex(int index) const
{
	int count = 0;
	for (int i = 0; i < index; i++)
	{
		if (this->getSlot(i).isValid())
		{
			count++;
		}
	}

	return count;
}

bool ItemInventory::findFirstEmptySlot(int *outIndex) const
{
	for (int i = 0; i < this->getTotalSlotCount(); i++)
	{
		const ItemInstance &itemInst = this->getSlot(i);
		if (!itemInst.isValid())
		{
			*outIndex = i;
			return true;
		}
	}

	*outIndex = -1;
	return false;
}

bool ItemInventory::findFirstSlot(ItemDefinitionID defID, int *outIndex) const
{
	for (int i = 0; i < this->getTotalSlotCount(); i++)
	{
		const ItemInstance &itemInst = this->getSlot(i);
		if (itemInst.defID == defID)
		{
			*outIndex = i;
			return true;
		}
	}

	*outIndex = -1;
	return false;
}

bool ItemInventory::findFirstValidSlotIf(const ItemInstancePredicate &predicate, int *outIndex) const
{
	for (int i = 0; i < this->getTotalSlotCount(); i++)
	{
		const ItemInstance &itemInst = this->getSlot(i);
		if (!itemInst.isValid())
		{
			continue;
		}

		if (predicate(itemInst))
		{
			*outIndex = i;
			return true;
		}
	}

	*outIndex = -1;
	return false;
}

bool ItemInventory::findFirstValidSlotDefIf(const ItemDefinitionPredicate &predicate, int *outIndex) const
{
	for (int i = 0; i < this->getTotalSlotCount(); i++)
	{
		const ItemInstance &itemInst = this->getSlot(i);
		if (!itemInst.isValid())
		{
			continue;
		}

		const ItemDefinition &itemDef = ItemLibrary::getInstance().getDefinition(itemInst.defID);
		if (predicate(itemDef))
		{
			*outIndex = i;
			return true;
		}
	}

	*outIndex = -1;
	return false;
}

bool ItemInventory::findLastSlot(ItemDefinitionID defID, int *outIndex) const
{
	for (int i = this->getTotalSlotCount() - 1; i >= 0; i--)
	{
		const ItemInstance &itemInst = this->getSlot(i);
		if (itemInst.defID == defID)
		{
			*outIndex = i;
			return true;
		}
	}

	*outIndex = -1;
	return false;
}

int ItemInventory::insert(ItemDefinitionID defID, int stackAmount, bool identified)
{
	DebugAssert(defID >= 0);
	DebugAssert(stackAmount >= 1);

	const ItemDefinition &itemDef = ItemLibrary::getInstance().getDefinition(defID);

	int insertIndex = -1;
	int totalStackAmount = stackAmount;
	if (itemDef.isStackable)
	{
		for (int i = 0; i < this->getTotalSlotCount(); i++)
		{
			ItemInstance &existingItemInst = this->getSlot(i);
			if (existingItemInst.isValid() && (existingItemInst.defID == defID) && (existingItemInst.identified == identified))
			{
				insertIndex = i;
				totalStackAmount += existingItemInst.stackAmount;
				break;
			}
		}
	}

	if (insertIndex < 0)
	{
		if (!this->findFirstEmptySlot(&insertIndex))
		{
			insertIndex = static_cast<int>(this->items.size());
			this->items.emplace_back(ItemInstance());
		}
	}

	ItemInstance &itemInst = this->getSlot(insertIndex);
	itemInst.init(defID);
	itemInst.stackAmount = totalStackAmount;
	itemInst.identified = identified;
	if ((itemDef.type == ItemType::Trinket) && (itemDef.trinket.charges > 0))
	{
		itemInst.charges = itemDef.trinket.charges;
	}
	return insertIndex;
}

int ItemInventory::insertCopy(const ItemInstance &item)
{
	int slotIndex;
	if (!this->findFirstEmptySlot(&slotIndex))
	{
		slotIndex = static_cast<int>(this->items.size());
		this->items.emplace_back(ItemInstance());
	}

	this->getSlot(slotIndex) = item;
	return slotIndex;
}

void ItemInventory::compact()
{
	for (int i = 0; i < this->getTotalSlotCount(); i++)
	{
		ItemInstance &itemInst = this->getSlot(i);
		if (itemInst.isValid())
		{
			int emptyIndex;
			if (this->findFirstEmptySlot(&emptyIndex) && (emptyIndex < i))
			{
				ItemInstance &destinationItemInst = this->getSlot(emptyIndex);
				destinationItemInst.defID = itemInst.defID;
				destinationItemInst.stackAmount = itemInst.stackAmount;
				destinationItemInst.isEquipped = itemInst.isEquipped;
				destinationItemInst.identified = itemInst.identified;
				destinationItemInst.condition = itemInst.condition;
				destinationItemInst.maxCondition = itemInst.maxCondition;
				destinationItemInst.enchantmentBonusApplied = itemInst.enchantmentBonusApplied;
				destinationItemInst.charges = itemInst.charges;
				itemInst.clear();
			}
		}
	}
}

void ItemInventory::clear()
{
	this->items.clear();
}
