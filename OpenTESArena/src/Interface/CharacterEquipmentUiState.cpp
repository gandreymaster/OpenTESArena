#include <algorithm>
#include <cctype>

#include "CharacterEquipmentUiState.h"
#include "GameWorldUiState.h"
#include "Spellmaker.h"
#include "CharacterSheetUiMVC.h"
#include "CharacterUiState.h"
#include "CommonUiMVC.h"
#include "InventoryUiMVC.h"
#include "../Assets/ArenaPortraitUtils.h"
#include "../Assets/BinaryAssetLibrary.h"
#include "../Assets/TextAssetLibrary.h"
#include "../Math/Random.h"
#include "../Game/Game.h"
#include "../Input/InputActionMapName.h"
#include "../Input/InputActionName.h"
#include "../Items/ArenaItemUtils.h"
#include "../Items/ItemInstance.h"
#include "../Items/ItemLibrary.h"
#include "../Stats/CharacterClassLibrary.h"
#include "../WorldMap/ProvinceLibrary.h"
#include "../UI/FontLibrary.h"
#include "../UI/TextRenderUtils.h"
#include "../UI/UiListBox.h"
#include "../World/MapType.h"

#include "components/utilities/String.h"

namespace
{
	constexpr char ContextName_ItemDetail[] = "CharacterEquipmentItemDetail";
	constexpr char ContextName_DropItemModal[] = "CharacterEquipmentDropItemModal";

	constexpr char ElementName_InventoryListBox[] = "CharacterEquipmentInventoryListBox";	
	constexpr char ElementName_InventoryListBoxHighlight[] = "CharacterEquipmentInventoryListBoxHighlight";

	const std::string &QuestListName(const std::string *names, int count, int index)
	{
		static const std::string empty;
		if ((index < 0) || (index >= count))
		{
			return empty;
		}

		return names[index];
	}

	std::string QuestItemLine(const std::string &name)
	{
		std::string line = name;
		if (!line.empty() && (line[0] >= 'a') && (line[0] <= 'z'))
		{
			line[0] = static_cast<char>(line[0] - 0x20);
		}

		return line;
	}

	std::string QuestPersonLine(const QuestRecord &record, bool chopLastLetter, int nameIndex)
	{
		std::string line = GameWorldUI::getQuestPersonName(record);
		if (chopLastLetter && !line.empty())
		{
			line.pop_back();
		}

		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		line += exeData.equipment.questPersonJoin;
		if (record.stage == 4)
		{
			line += QuestListName(exeData.equipment.questFetchNames, static_cast<int>(std::size(exeData.equipment.questFetchNames)), nameIndex);
		}
		else
		{
			line += QuestListName(exeData.equipment.questPlaceKinds, static_cast<int>(std::size(exeData.equipment.questPlaceKinds)), nameIndex);
		}

		return line;
	}

	void AppendQuestInventoryLines(Game &game, UiElementInstanceID listBoxElementInstID)
	{
		// 1194:A206. Lines after the player's items. The staff's pieces are the main quest.
		UiManager &uiManager = game.uiManager;
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		const auto addLine = [&uiManager, listBoxElementInstID](const std::string &text)
		{
			if (text.empty())
			{
				return;
			}

			UiListBoxItem listBoxItem;
			listBoxItem.init(text, InventoryUiView::ItemQuestColor, [](MouseButtonType) {});
			uiManager.insertBackListBoxItem(listBoxElementInstID, std::move(listBoxItem));
		};

		for (const QuestRecord &record : game.player.quests.errands)
		{
			if (record.kind != QuestRecord::KindUnderway)
			{
				continue;
			}

			if (record.stage == 3)
			{
				addLine(QuestPersonLine(record, false, record.amount));
			}
			else if ((record.stage == 0) || record.goalReached)
			{
				const int index = (record.goalKind * 10) + (record.amount & 0xFF);
				addLine(QuestItemLine(QuestListName(exeData.equipment.questErrandItemNames, static_cast<int>(std::size(exeData.equipment.questErrandItemNames)), index)));
			}
		}

		for (const QuestRecord &record : game.player.quests.provinceQuests)
		{
			if (record.kind != QuestRecord::KindUnderway)
			{
				continue;
			}

			if (record.stage == 6)
			{
				continue;
			}

			if (record.stage == 3)
			{
				addLine(QuestPersonLine(record, false, record.amount));
				continue;
			}

			if (((record.stage == 4) || (record.stage == 5)) && !record.goalReached)
			{
				continue;
			}

			if (record.stage == 5)
			{
				addLine(QuestPersonLine(record, false, record.amount));
			}
			else if (record.stage == 4)
			{
				addLine(QuestPersonLine(record, true, record.detail - 0x18));
			}
			else if ((record.stage == 0) || record.goalReached)
			{
				addLine(QuestItemLine(QuestListName(exeData.equipment.questProvinceItemNames, static_cast<int>(std::size(exeData.equipment.questProvinceItemNames)), record.amount)));
			}
		}

		// 2433:083D. Legacy fallback for old saves where artifact wasn't in an inventory slot yet, then the staff line.
		bool hasInventoryArtifact = false;
		const ItemLibrary &questItemLibrary = ItemLibrary::getInstance();
		for (int slotIdx = 0; slotIdx < game.player.inventory.getTotalSlotCount(); slotIdx++)
		{
			const ItemInstance &slotInst = game.player.inventory.getSlot(slotIdx);
			if (slotInst.isValid() && questItemLibrary.getDefinition(slotInst.defID).isArtifact)
			{
				hasInventoryArtifact = true;
				break;
			}
		}

		if (game.player.artifactHeld && !hasInventoryArtifact)
		{
			int step = game.player.artifactHeldStep;
			if ((step < 0) || (step >= static_cast<int>(std::size(exeData.quests.artifactNames))))
			{
				step = 0;
			}

			const std::string artifactName = exeData.quests.artifactNames[step];
			UiListBoxItem artifactItem;
			artifactItem.init(artifactName, InventoryUiView::ItemQuestColor, [step, artifactName](MouseButtonType mouseButtonType)
			{
				Game &usedGame = *CharacterEquipmentUI::state.game;
				if (mouseButtonType == MouseButtonType::Right)
				{
					// 1194:7E44. Artifact card: name, condition, and TEMPLATE.DAT 1F9h + step description.
					const ExeData &cardExeData = BinaryAssetLibrary::getInstance().getExeData();
					const int condIndex = ItemCondition::nameIndex(usedGame.player.artifactCondition, 25000);
					const std::string &condName = cardExeData.equipment.itemConditionNames[condIndex];
					const std::string condLine = String::format(cardExeData.equipment.itemDetailCondition.c_str(), condName.c_str());
					const ArenaTemplateDat &templateDat = TextAssetLibrary::getInstance().templateDat;
					const ArenaTemplateDatEntry &entry = templateDat.getEntry(0x1F9 + step);
					std::string desc = entry.values.empty() ? std::string() : usedGame.dialogueManager.getSubstitutedText(entry.values.front().c_str(), 48);
					const std::string cardText = desc.empty()
						? String::format("%s\n%s", artifactName.c_str(), condLine.c_str())
						: String::format("%s\n%s\n\n%s", artifactName.c_str(), condLine.c_str(), desc.c_str());
					CharacterEquipmentUI::showItemDetail(cardText.c_str(), CharacterEquipmentUiView::ItemDetailDefaultTextColor);
					return;
				}

				GameWorldUI::useArtifact(usedGame);
				usedGame.setNextContext(GameWorldUI::ContextName);
			});
			uiManager.insertBackListBoxItem(listBoxElementInstID, std::move(artifactItem));
		}

		if (game.player.staffPieces > 0)
		{
			std::string line = exeData.quests.staffPieces;
			const size_t mark = line.find("%d");
			if (mark != std::string::npos)
			{
				line.replace(mark, 2, std::to_string(game.player.staffPieces));
			}

			addLine(line);
		}
	}

	UiListBoxItemCallback MakeInventoryListBoxItemCallback(Game &game, UiElementInstanceID listBoxElementInstID, int inventorySlotIndex)
	{
		return [&game, listBoxElementInstID, inventorySlotIndex](MouseButtonType mouseButtonType)
		{
			UiManager &uiManager = game.uiManager;
			const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();

			Player &player = game.player;
			ItemInventory &playerInventory = player.inventory;
			const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);

			const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
			ItemInstance &itemInst = playerInventory.getSlot(inventorySlotIndex);
			const ItemDefinition &itemDef = itemLibrary.getDefinition(itemInst.defID);
			const ItemType itemType = itemDef.type;

			if (mouseButtonType == MouseButtonType::Left)
			{
				if (!itemDef.isEquippable || (!itemInst.isEquipped && (itemInst.maxCondition > 0) && (itemInst.condition == 0)))
				{
					std::string unequippableItemStr = exeData.equipment.unequippableItem;
					unequippableItemStr.pop_back(); // Clean up newline
					CharacterEquipmentUI::showItemDetail(unequippableItemStr.c_str(), CharacterEquipmentUiView::ItemDetailErrorTextColor);
					return;
				}

				const bool isEquippableByClass = InventoryUiModel::isItemEquippableByClass(itemDef, charClassDef);
				if (!isEquippableByClass)
				{
					std::string forbiddenByClassStr = String::replace(exeData.equipment.classForbiddenItem, "%s", charClassDef.name);
					forbiddenByClassStr.pop_back(); // Clean up newline
					CharacterEquipmentUI::showItemDetail(forbiddenByClassStr.c_str(), CharacterEquipmentUiView::ItemDetailErrorTextColor);
					return;
				}

				bool isSimilarItemAlreadyEquipped = false; // Only matters when equipping non-artifact jewelry
				std::string similarItemBaseName;
				if (!itemInst.isEquipped && !itemDef.isArtifact)
				{
					for (int i = 0; i < playerInventory.getTotalSlotCount(); i++)
					{
						if (i == inventorySlotIndex)
						{
							continue;
						}

						ItemInstance &currentItemInst = playerInventory.getSlot(i);
						if (currentItemInst.isValid() && currentItemInst.isEquipped)
						{
							const ItemDefinition &currentItemDef = itemLibrary.getDefinition(currentItemInst.defID);
							if (currentItemDef.isArtifact)
							{
								continue;
							}

							const ItemType currentItemType = currentItemDef.type;
							if (currentItemType == itemDef.type)
							{
								if (currentItemType == ItemType::Accessory)
								{
									const ArenaAccessoryTypeID currentAccessoryTypeID = currentItemDef.accessory.typeID;
									if (currentAccessoryTypeID == itemDef.accessory.typeID)
									{
										DebugAssertIndex(exeData.equipment.enhancementItemNames, currentAccessoryTypeID);
										similarItemBaseName = exeData.equipment.enhancementItemNames[currentAccessoryTypeID];
									}
								}
								else if (currentItemType == ItemType::Trinket)
								{
									const ArenaTrinketTypeID currentTrinketTypeID = currentItemDef.trinket.typeID;
									if (currentTrinketTypeID == itemDef.trinket.typeID)
									{
										DebugAssertIndex(exeData.equipment.spellcastingItemNames, currentTrinketTypeID);
										similarItemBaseName = exeData.equipment.spellcastingItemNames[currentTrinketTypeID];
									}
								}

								if (!similarItemBaseName.empty())
								{
									isSimilarItemAlreadyEquipped = true;
									break;
								}
							}
						}
					}
				}

				if (isSimilarItemAlreadyEquipped)
				{
					std::string alreadyEquippedStr = String::replace(exeData.equipment.alreadyEquippedItem, "%s", similarItemBaseName.c_str());
					alreadyEquippedStr.pop_back(); // Clean up newline
					CharacterEquipmentUI::showItemDetail(alreadyEquippedStr.c_str(), CharacterEquipmentUiView::ItemDetailErrorTextColor);
					return;
				}

				auto unequipItemsIf = [listBoxElementInstID, &uiManager, &player, &playerInventory, &itemLibrary](const std::function<bool(const ItemDefinition&)> &predicate)
				{
					for (int currentSlotIndex = 0; currentSlotIndex < playerInventory.getTotalSlotCount(); currentSlotIndex++)
					{
						ItemInstance &currentItemInst = playerInventory.getSlot(currentSlotIndex);
						if (currentItemInst.isValid())
						{
							const ItemDefinition &currentItemDef = itemLibrary.getDefinition(currentItemInst.defID);
							if (predicate(currentItemDef))
							{
								player.setGearEnchantmentEquipped(currentItemInst, currentItemDef, false);
								currentItemInst.isEquipped = false;

								const int currentListBoxItemIndex = playerInventory.getValidSlotCountBeforeIndex(currentSlotIndex);
								const Color currentDisplayColor = InventoryUiView::getItemDisplayColor(currentSlotIndex, player);
								uiManager.setListBoxItemColorOverride(listBoxElementInstID, currentListBoxItemIndex, currentDisplayColor);
							}
						}
					}
				};

				const bool prevIsItemEquipped = itemInst.isEquipped;

				switch (itemType)
				{
				case ItemType::Accessory:
					break;
				case ItemType::Armor:
					unequipItemsIf([&itemDef](const ItemDefinition &def)
					{
						return (def.type == ItemType::Armor) && (def.armor.typeID == itemDef.armor.typeID);
					});
					break;
				case ItemType::Shield:
					unequipItemsIf([](const ItemDefinition &def)
					{
						if (def.type == ItemType::Shield)
						{
							return true;
						}
						else if (def.type == ItemType::Weapon)
						{
							return def.weapon.handCount == 2;
						}
						else
						{
							return false;
						}
					});
					break;
				case ItemType::Trinket:
					break;
				case ItemType::Weapon:
					unequipItemsIf([&itemDef](const ItemDefinition &def)
					{
						if (def.type == ItemType::Shield)
						{
							return (itemDef.type == ItemType::Weapon) && (itemDef.weapon.handCount == 2);
						}
						else if (def.type == ItemType::Weapon)
						{
							return true;
						}
						else
						{
							return false;
						}
					});					
					break;
				default:
					DebugNotImplementedMsg(std::to_string(static_cast<int>(itemType)));
					break;
				}

				player.setGearEnchantmentEquipped(itemInst, itemDef, !prevIsItemEquipped);
				itemInst.isEquipped = !prevIsItemEquipped;

				if (itemType == ItemType::Weapon)
				{
					const ItemDefinitionID equippedItemDefID = player.getEquippedWeaponItemDefID();
					player.setWeaponAnimationFromItem(equippedItemDefID); // Resets to sheathed animation state.
				}

				const int listBoxItemIndex = playerInventory.getValidSlotCountBeforeIndex(inventorySlotIndex);
				const Color displayColor = InventoryUiView::getItemDisplayColor(inventorySlotIndex, player);
				uiManager.setListBoxItemColorOverride(listBoxElementInstID, listBoxItemIndex, displayColor);
			}
			else if (mouseButtonType == MouseButtonType::Right)
			{
				if (itemDef.isArtifact)
				{
					// 1194:7E44. Artifact card: name, condition, and TEMPLATE.DAT 1F9h + step description.
					int step = player.artifactHeldStep;
					if ((step < 0) || (step >= static_cast<int>(std::size(exeData.quests.artifactNames))))
					{
						step = 0;
					}
					const std::string artifactName = itemDef.getDisplayNameWithoutQty();
					const int condIndex = ItemCondition::nameIndex(itemInst.condition, itemInst.maxCondition > 0 ? itemInst.maxCondition : 25000);
					const std::string &condName = exeData.equipment.itemConditionNames[condIndex];
					const std::string condLine = String::format(exeData.equipment.itemDetailCondition.c_str(), condName.c_str());
					const ArenaTemplateDat &templateDat = TextAssetLibrary::getInstance().templateDat;
					const ArenaTemplateDatEntry &entry = templateDat.getEntry(0x1F9 + step);
					std::string desc = entry.values.empty() ? std::string() : game.dialogueManager.getSubstitutedText(entry.values.front().c_str(), 48);
					std::string statLine;
					if (itemType == ItemType::Armor)
					{
						statLine = String::format(exeData.equipment.itemDetailArmorNoWeight.c_str(), ArenaItemUtils::getArmorRating(itemDef, exeData));
					}
					else if (itemType == ItemType::Shield)
					{
						statLine = String::format(exeData.equipment.itemDetailArmorNoWeight.c_str(), ArenaItemUtils::getArmorRating(itemDef, exeData));
					}
					else if ((itemType == ItemType::Accessory) && !itemDef.accessory.isAttributeEnhancing())
					{
						statLine = String::format(exeData.equipment.itemDetailArmorNoWeight.c_str(), ArenaItemUtils::getArmorRating(itemDef, exeData));
					}
					else if (itemType == ItemType::Weapon)
					{
						statLine = String::format("Damage: %d-%d", itemDef.weapon.damageMin, itemDef.weapon.damageMax);
					}
					std::string cardText = artifactName;
					if (!statLine.empty())
					{
						cardText += "\n" + statLine;
					}
					cardText += "\n" + condLine;
					if (!desc.empty())
					{
						cardText += "\n\n" + desc;
					}
					CharacterEquipmentUI::showItemDetail(cardText.c_str(), CharacterEquipmentUiView::ItemDetailDefaultTextColor);
					return;
				}

				if (!itemInst.identified && ((itemType == ItemType::Accessory) || (itemType == ItemType::Consumable) || (itemType == ItemType::Trinket)))
				{
					const std::string unknownName = itemDef.getShownName(false, 1);
					CharacterEquipmentUI::showItemDetail(unknownName.c_str(), CharacterEquipmentUiView::ItemDetailDefaultTextColor);
					return;
				}

				const std::string itemDisplayName = itemDef.getDisplayNameWithoutQty();
				const int itemConditionNameIndex = ItemCondition::nameIndex(itemInst.condition, itemInst.maxCondition);

				std::string itemDetailText;
				switch (itemType)
				{
				case ItemType::Accessory:
				{
					const AccessoryItemDefinition &accessoryItemDef = itemDef.accessory;
					if (accessoryItemDef.isAttributeEnhancing())
					{
						int accessoryStatBonusAmount = 0;
						if ((accessoryItemDef.typeID >= 0) &&
							(accessoryItemDef.typeID < static_cast<int>(std::size(exeData.equipment.enhancementItemAttributeGains))))
						{
							accessoryStatBonusAmount = exeData.equipment.enhancementItemAttributeGains[accessoryItemDef.typeID];
						}
						const Span<const std::string> attributeNames = exeData.entities.attributeNames;
						const std::string accessoryStatName = attributeNames[accessoryItemDef.attributeID];
						const std::string accessoryStatBonusString = String::format(exeData.equipment.itemDetailStatBonus.c_str(), accessoryStatBonusAmount, accessoryStatName.c_str());
						itemDetailText = String::format("%s\n%s", itemDisplayName.c_str(), accessoryStatBonusString.c_str());
					}
					else
					{
						const int accessoryArmorValue = ArenaItemUtils::getArmorRating(itemDef, exeData);
						const std::string accessoryArmorValueString = String::format(exeData.equipment.itemDetailArmorNoWeight.c_str(), accessoryArmorValue);
						itemDetailText = String::format("%s\n%s", itemDisplayName.c_str(), accessoryArmorValueString.c_str());
					}
					
					break;
				}
				case ItemType::Armor:
				{
					const ArmorItemDefinition &armorItemDef = itemDef.armor;
					const double armorWeightKgs = armorItemDef.weight;
					const int armorRating = ArenaItemUtils::getArmorRating(itemDef, exeData);
					
					std::string armorRatingAndWeightString;					
					if (armorWeightKgs > 0.0)
					{
						const std::string armorRatingString = String::format(exeData.equipment.itemDetailArmor.c_str(), armorRating);
						const std::string armorWeightString = String::format("%.1f kgs", armorWeightKgs);
						armorRatingAndWeightString = String::format("%s%s", armorRatingString.c_str(), armorWeightString.c_str());
					}
					else
					{
						armorRatingAndWeightString = String::format(exeData.equipment.itemDetailArmorNoWeight.c_str(), armorRating);
					}

					const std::string armorConditionName = exeData.equipment.itemConditionNames[itemConditionNameIndex];
					const std::string armorConditionString = String::format(exeData.equipment.itemDetailCondition.c_str(), armorConditionName.c_str());
					itemDetailText = String::format("%s\n%s\n%s", itemDisplayName.c_str(), armorRatingAndWeightString.c_str(), armorConditionString.c_str());
					break;
				}
				case ItemType::Consumable:
				{
					std::string potionDetailString = String::replace(exeData.equipment.itemDetailPotion, '\r', '\n');
					potionDetailString.pop_back(); // Clean up newline.
					itemDetailText = String::format("%s\n%s", itemDisplayName.c_str(), potionDetailString.c_str());
					break;
				}
				case ItemType::Misc:
					itemDetailText = String::format("%s", itemDisplayName.c_str());
					break;
				case ItemType::Shield:
				{
					const ShieldItemDefinition &shieldItemDef = itemDef.shield;
					const double shieldWeightKgs = shieldItemDef.weight;
					const int shieldArmorRating = ArenaItemUtils::getArmorRating(itemDef, exeData);
					const std::string shieldArmorRatingString = String::format(exeData.equipment.itemDetailArmor.c_str(), shieldArmorRating);
					const std::string shieldWeightString = String::format("%.1f kgs", shieldWeightKgs);
					const std::string shieldConditionName = exeData.equipment.itemConditionNames[itemConditionNameIndex];
					const std::string shieldConditionString = String::format(exeData.equipment.itemDetailCondition.c_str(), shieldConditionName.c_str());
					itemDetailText = String::format("%s\n%s%s\n%s", itemDisplayName.c_str(), shieldArmorRatingString.c_str(), shieldWeightString.c_str(), shieldConditionString.c_str());
					break;
				}
				case ItemType::Trinket:
				{
					const int trinketChargesLeft = (itemInst.charges >= 0) ? itemInst.charges : std::max(itemDef.trinket.charges, 0);
					const std::string chargesLeftString = String::format(exeData.equipment.itemDetailChargesLeft.c_str(), trinketChargesLeft);
					itemDetailText = String::format("%s\n%s", itemDisplayName.c_str(), chargesLeftString.c_str());
					break;
				}
				case ItemType::Weapon:
				{
					const WeaponItemDefinition &weaponItemDef = itemDef.weapon;
					const double weaponWeightKgs = weaponItemDef.weight;
					const std::string weaponDamageString = String::format(exeData.equipment.itemDetailWeapon.c_str(), weaponItemDef.damageMin, weaponItemDef.damageMax);
					const std::string weaponWeightString = String::format("%.1f kgs", weaponWeightKgs);
					const std::string weaponConditionName = exeData.equipment.itemConditionNames[itemConditionNameIndex];
					const std::string weaponConditionString = String::format(exeData.equipment.itemDetailCondition.c_str(), weaponConditionName.c_str());
					itemDetailText = String::format("%s\n%s%s\n%s", itemDisplayName.c_str(), weaponDamageString.c_str(), weaponWeightString.c_str(), weaponConditionString.c_str());
					break;
				}
				default:
					DebugNotImplementedMsg(std::to_string(static_cast<int>(itemType)));
					break;
				}

				CharacterEquipmentUI::showItemDetail(itemDetailText.c_str(), CharacterEquipmentUiView::ItemDetailDefaultTextColor);
			}
		};
	}
}

CharacterEquipmentUiState::CharacterEquipmentUiState()
{
	this->game = nullptr;
	this->contextInstID = -1;
	this->itemDetailContextInstID = -1;
	this->dropItemModalContextInstID = -1;
}

void CharacterEquipmentUiState::init(Game &game)
{
	this->game = &game;
}

void CharacterEquipmentUI::create(Game &game)
{
	CharacterEquipmentUiState &state = CharacterEquipmentUI::state;
	state.init(game);

	UiManager &uiManager = game.uiManager;
	InputManager &inputManager = game.inputManager;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;

	const UiLibrary &uiLibrary = UiLibrary::getInstance();
	const UiContextDefinition &contextDef = uiLibrary.getDefinition(CharacterEquipmentUI::ContextName);
	state.contextInstID = uiManager.createContext(contextDef, inputManager, textureManager, renderer);

	UiContextInitInfo itemDetailContextInitInfo;
	itemDetailContextInitInfo.name = ContextName_ItemDetail;
	itemDetailContextInitInfo.drawOrder = 1;
	state.itemDetailContextInstID = uiManager.createContext(itemDetailContextInitInfo);
	uiManager.setContextEnabled(state.itemDetailContextInstID, false);

	UiContextInitInfo dropItemModalContextInitInfo;
	dropItemModalContextInitInfo.name = ContextName_DropItemModal;
	dropItemModalContextInitInfo.drawOrder = 2;
	state.dropItemModalContextInstID = uiManager.createContext(dropItemModalContextInitInfo);
	uiManager.setContextEnabled(state.dropItemModalContextInstID, false);

	CharacterSheetUiView::createOrUpdateEquipmentUiElements(CharacterEquipmentUI::ContextName, state.contextInstID, game);

	uiManager.addMouseScrollChangedListener(CharacterEquipmentUI::onMouseScrollChanged, CharacterEquipmentUI::ContextName, inputManager);

	const std::string playerNameText = CharacterSheetUiModel::getPlayerName(game);
	const UiElementInstanceID playerNameTextBoxElementInstID = uiManager.getElementByName("CharacterEquipmentNameTextBox");
	uiManager.setTextBoxText(playerNameTextBoxElementInstID, playerNameText.c_str());

	const std::string playerRaceText = CharacterSheetUiModel::getPlayerRaceName(game);
	const UiElementInstanceID playerRaceTextBoxElementInstID = uiManager.getElementByName("CharacterEquipmentRaceTextBox");
	uiManager.setTextBoxText(playerRaceTextBoxElementInstID, playerRaceText.c_str());

	const std::string playerClassText = CharacterSheetUiModel::getPlayerClassName(game);
	const UiElementInstanceID playerClassTextBoxElementInstID = uiManager.getElementByName("CharacterEquipmentClassTextBox");
	uiManager.setTextBoxText(playerClassTextBoxElementInstID, playerClassText.c_str());

	const std::string playerLevelText = CharacterSheetUiModel::getPlayerLevel(game);
	const UiElementInstanceID levelTextBoxElementInstID = uiManager.getElementByName("CharacterEquipmentLevelTextBox");
	uiManager.setTextBoxText(levelTextBoxElementInstID, playerLevelText.c_str());

	const UiElementInstanceID inventoryListBoxElementInstID = uiManager.getElementByName(ElementName_InventoryListBox);

	const Player &player = game.player;
	const ItemInventory &playerInventory = player.inventory;
	for (int i = 0; i < playerInventory.getTotalSlotCount(); i++)
	{
		const ItemInstance &itemInst = playerInventory.getSlot(i);
		if (!itemInst.isValid())
		{
			continue;
		}

		const std::string itemText = InventoryUiModel::getItemText(i, playerInventory);
		const Color itemColor = InventoryUiView::getItemDisplayColor(i, player);

		UiListBoxItem listBoxItem;
		listBoxItem.init(itemText, itemColor, MakeInventoryListBoxItemCallback(game, inventoryListBoxElementInstID, i));

		uiManager.insertBackListBoxItem(inventoryListBoxElementInstID, std::move(listBoxItem));
	}

	AppendQuestInventoryLines(game, inventoryListBoxElementInstID);

	game.setCursorOverride(std::nullopt);

	inputManager.setInputActionMapActive(InputActionMapName::CharacterEquipment, true);
}

void CharacterEquipmentUI::destroy()
{
	SpellmakerUi::closeSpellPage();
	CharacterEquipmentUiState &state = CharacterEquipmentUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	InputManager &inputManager = game.inputManager;
	Renderer &renderer = game.renderer;

	if (state.contextInstID >= 0)
	{
		uiManager.freeContext(state.contextInstID, inputManager, renderer);
		state.contextInstID = -1;
	}

	if (state.itemDetailContextInstID >= 0)
	{
		uiManager.freeContext(state.itemDetailContextInstID, inputManager, renderer);
		state.itemDetailContextInstID = -1;
	}

	if (state.dropItemModalContextInstID >= 0)
	{
		uiManager.freeContext(state.dropItemModalContextInstID, inputManager, renderer);
		state.dropItemModalContextInstID = -1;
	}

	Player &player = game.player;
	player.inventory.compact(); // Avoid keeping invalid slots around so newly-inserted items go at the back.

	inputManager.setInputActionMapActive(InputActionMapName::CharacterEquipment, false);
}

void CharacterEquipmentUI::update(double dt)
{
	CharacterEquipmentUiState &state = CharacterEquipmentUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;

	bool isListBoxHighlightVisible = uiManager.getListBoxItemCount(uiManager.getElementByName(ElementName_InventoryListBox)) > 0;

	const UiElementInstanceID listBoxElementInstID = uiManager.getElementByName(ElementName_InventoryListBox);
	const Rect listBoxRect = uiManager.getTransformGlobalRect(listBoxElementInstID);
	const int listBoxHighlightedItemIndex = uiManager.getListBoxHighlightedItemIndex(listBoxElementInstID);	
	const Rect listBoxHighlightedItemGlobalRect = uiManager.getListBoxItemGlobalRect(listBoxElementInstID, listBoxHighlightedItemIndex);
	isListBoxHighlightVisible &= (listBoxHighlightedItemGlobalRect.getTop() >= listBoxRect.getTop()) && (listBoxHighlightedItemGlobalRect.getBottom() <= listBoxRect.getBottom());

	const UiElementInstanceID listBoxHighlightImageElementInstID = uiManager.getElementByName(ElementName_InventoryListBoxHighlight);
	uiManager.setElementActive(listBoxHighlightImageElementInstID, isListBoxHighlightVisible);

	const Int2 listBoxHighlightPosition = listBoxHighlightedItemGlobalRect.getTopLeft() - Int2(2, 2);
	uiManager.setTransformPosition(listBoxHighlightImageElementInstID, listBoxHighlightPosition);

	CharacterSheetUiView::createOrUpdateEquipmentUiElements(CharacterEquipmentUI::ContextName, state.contextInstID, game);
}

void CharacterEquipmentUI::showItemDetail(const char *text, Color textColor)
{
	CharacterEquipmentUiState &state = CharacterEquipmentUI::state;
	Game &game = *state.game;
	InputManager &inputManager = game.inputManager;
	UiManager &uiManager = game.uiManager;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;
	uiManager.clearContextElements(state.itemDetailContextInstID, inputManager, renderer);

	UiElementInitInfo textBoxElementInitInfo;
	textBoxElementInitInfo.name = "CharacterEquipmentItemDetailTextBox";
	textBoxElementInitInfo.position = CharacterEquipmentUiView::ItemDetailCenterPoint;
	textBoxElementInitInfo.pivotType = CharacterEquipmentUiView::ItemDetailPivotType;
	textBoxElementInitInfo.drawOrder = 0;

	UiTextBoxInitInfo textBoxInitInfo;
	textBoxInitInfo.text = text;
	textBoxInitInfo.fontName = CharacterEquipmentUiView::ItemDetailFontName;
	textBoxInitInfo.defaultColor = textColor;
	textBoxInitInfo.alignment = CharacterEquipmentUiView::ItemDetailTextAlignment;
	textBoxInitInfo.lineSpacing = CharacterEquipmentUiView::ItemDetailLineSpacing;
	const UiElementInstanceID textBoxElementInstID = uiManager.createTextBox(textBoxElementInitInfo, textBoxInitInfo, state.itemDetailContextInstID, renderer);
	const Rect textBoxRect = uiManager.getTransformGlobalRect(textBoxElementInstID);

	UiElementInitInfo backButtonElementInitInfo;
	backButtonElementInitInfo.name = "CharacterEquipmentItemDetailBackButton";
	backButtonElementInitInfo.sizeType = UiTransformSizeType::Manual;
	backButtonElementInitInfo.size = Int2(ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT);
	backButtonElementInitInfo.drawOrder = 1;

	auto backButtonCallback = [](MouseButtonType)
	{
		CharacterEquipmentUiState &state = CharacterEquipmentUI::state;
		Game &game = *state.game;
		UiManager &uiManager = game.uiManager;
		uiManager.disableTopMostContext();
	};

	UiButtonInitInfo backButtonInitInfo;
	backButtonInitInfo.mouseButtonFlags = CommonUiView::PopUpMouseButtonTypeFlags;
	backButtonInitInfo.callback = backButtonCallback;
	uiManager.createButton(backButtonElementInitInfo, backButtonInitInfo, state.itemDetailContextInstID);

	auto inputActionCallback = [backButtonCallback](const InputActionCallbackValues &values)
	{
		if (values.performed)
		{
			backButtonCallback(MouseButtonType::Left);
		}
	};

	uiManager.addInputActionListener(InputActionName::Back, inputActionCallback, ContextName_ItemDetail, inputManager);
	uiManager.setContextEnabled(state.itemDetailContextInstID, true);
}

void CharacterEquipmentUI::showDropItemMessageBox(const char *titleText, const std::function<void()> &confirmCallback)
{
	CharacterEquipmentUiState &state = CharacterEquipmentUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	InputManager &inputManager = game.inputManager;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;
	uiManager.clearContextElements(state.dropItemModalContextInstID, inputManager, renderer);

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	
	const char *messageBoxButtonTexts[] =
	{
		// @todo get from ExeData
		"Yes",
		"No"
	};

	const UiButtonCallback messageBoxYesButtonCallback = [&uiManager, confirmCallback](MouseButtonType)
	{
		uiManager.disableTopMostContext();
		confirmCallback();
	};

	const UiButtonCallback messageBoxNoButtonCallback = [&uiManager](MouseButtonType)
	{
		uiManager.disableTopMostContext();
	};

	const UiButtonCallback messageBoxButtonCallbacks[] = { messageBoxYesButtonCallback, messageBoxNoButtonCallback };
	constexpr int messageBoxButtonCount = static_cast<int>(std::size(messageBoxButtonTexts));

	const int titleImageTextureHeight = 30;
	const int totalMessageBoxHeight = titleImageTextureHeight * (messageBoxButtonCount + 1);
	const int titleTextBoxPositionY = (ArenaRenderUtils::SCREEN_HEIGHT / 2) - (totalMessageBoxHeight / 2) + (titleImageTextureHeight / 2);

	UiElementInitInfo titleTextBoxElementInitInfo;
	titleTextBoxElementInitInfo.name = "CharacterEquipmentDropItemModalTitleTextBox";
	titleTextBoxElementInitInfo.position = Int2(ArenaRenderUtils::SCREEN_WIDTH / 2, titleTextBoxPositionY);
	titleTextBoxElementInitInfo.pivotType = UiPivotType::Middle;
	titleTextBoxElementInitInfo.drawOrder = 1;

	UiTextBoxInitInfo titleTextBoxInitInfo;
	titleTextBoxInitInfo.text = titleText;
	titleTextBoxInitInfo.fontName = ArenaFontName::Arena;
	titleTextBoxInitInfo.defaultColor = CharacterEquipmentUiView::ItemDetailDefaultTextColor;
	titleTextBoxInitInfo.alignment = TextAlignment::MiddleCenter;
	const UiElementInstanceID titleTextBoxElementInstID = uiManager.createTextBox(titleTextBoxElementInitInfo, titleTextBoxInitInfo, state.dropItemModalContextInstID, renderer);
	const Rect titleTextBoxGlobalRect = uiManager.getTransformGlobalRect(titleTextBoxElementInstID);

	int widestButtonTextBoxWidth = titleTextBoxGlobalRect.width;
	for (int i = 0; i < messageBoxButtonCount; i++)
	{
		UiElementInitInfo messageBoxButtonTextBoxElementInitInfo;
		messageBoxButtonTextBoxElementInitInfo.name = String::format("CharacterEquipmentDropItemModalButton%dTextBox", i);
		messageBoxButtonTextBoxElementInitInfo.position = titleTextBoxElementInitInfo.position + Int2(0, titleImageTextureHeight * (i + 1));
		messageBoxButtonTextBoxElementInitInfo.pivotType = UiPivotType::Middle;
		messageBoxButtonTextBoxElementInitInfo.drawOrder = 1;

		UiTextBoxInitInfo messageBoxButtonTextBoxInitInfo;
		messageBoxButtonTextBoxInitInfo.text = messageBoxButtonTexts[i];
		messageBoxButtonTextBoxInitInfo.fontName = titleTextBoxInitInfo.fontName;
		messageBoxButtonTextBoxInitInfo.defaultColor = titleTextBoxInitInfo.defaultColor;
		messageBoxButtonTextBoxInitInfo.alignment = TextAlignment::MiddleCenter;
		const UiElementInstanceID messageBoxButtonTextBoxElementInstID = uiManager.createTextBox(messageBoxButtonTextBoxElementInitInfo, messageBoxButtonTextBoxInitInfo, state.dropItemModalContextInstID, renderer);
		const Rect messageBoxButtonTextBoxGlobalRect = uiManager.getTransformGlobalRect(messageBoxButtonTextBoxElementInstID);
		widestButtonTextBoxWidth = std::max(widestButtonTextBoxWidth, messageBoxButtonTextBoxGlobalRect.width);
	}

	UiElementInitInfo titleImageElementInitInfo;
	titleImageElementInitInfo.name = "CharacterEquipmentDropItemModalTitleImage";
	titleImageElementInitInfo.position = titleTextBoxElementInitInfo.position;
	titleImageElementInitInfo.sizeType = UiTransformSizeType::Manual;
	titleImageElementInitInfo.size = Int2(widestButtonTextBoxWidth + 14, titleImageTextureHeight);
	titleImageElementInitInfo.pivotType = UiPivotType::Middle;

	const UiTextureID titleImageTextureID = uiManager.getOrAddTexture(UiTexturePatternType::Dark, titleImageElementInitInfo.size.x, titleImageElementInitInfo.size.y, textureManager, renderer);
	uiManager.createImage(titleImageElementInitInfo, titleImageTextureID, state.dropItemModalContextInstID, renderer);

	for (int i = 0; i < messageBoxButtonCount; i++)
	{
		UiElementInitInfo messageBoxButtonImageElementInitInfo;
		messageBoxButtonImageElementInitInfo.name = "CharacterEquipmentDropItemModalButton" + std::to_string(i) + "Image";
		messageBoxButtonImageElementInitInfo.position = titleTextBoxElementInitInfo.position + Int2(0, titleImageTextureHeight * (i + 1));
		messageBoxButtonImageElementInitInfo.sizeType = UiTransformSizeType::Manual;
		messageBoxButtonImageElementInitInfo.size = titleImageElementInitInfo.size;
		messageBoxButtonImageElementInitInfo.pivotType = UiPivotType::Middle;
		uiManager.createImage(messageBoxButtonImageElementInitInfo, titleImageTextureID, state.dropItemModalContextInstID, renderer);

		UiElementInitInfo messageBoxButtonElementInitInfo;
		messageBoxButtonElementInitInfo.name = "CharacterEquipmentDropItemModalButton" + std::to_string(i);
		messageBoxButtonElementInitInfo.position = messageBoxButtonImageElementInitInfo.position;
		messageBoxButtonElementInitInfo.pivotType = UiPivotType::Middle;

		UiButtonInitInfo messageBoxButtonInitInfo;
		messageBoxButtonInitInfo.callback = messageBoxButtonCallbacks[i];
		messageBoxButtonInitInfo.contentElementName = messageBoxButtonImageElementInitInfo.name;
		uiManager.createButton(messageBoxButtonElementInitInfo, messageBoxButtonInitInfo, state.dropItemModalContextInstID);
	}

	UiElementInitInfo backButtonElementInitInfo;
	backButtonElementInitInfo.name = "CharacterEquipmentDropItemModalBackButton";
	backButtonElementInitInfo.sizeType = UiTransformSizeType::Manual;
	backButtonElementInitInfo.size = Int2(ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT);

	UiButtonInitInfo backButtonInitInfo;
	backButtonInitInfo.mouseButtonFlags = MouseButtonTypeFlags(MouseButtonType::Right);
	backButtonInitInfo.callback = messageBoxNoButtonCallback;
	uiManager.createButton(backButtonElementInitInfo, backButtonInitInfo, state.dropItemModalContextInstID);

	auto backInputActionCallback = [messageBoxNoButtonCallback](const InputActionCallbackValues &values)
	{
		if (values.performed)
		{
			messageBoxNoButtonCallback(MouseButtonType::Right);
		}
	};

	uiManager.addInputActionListener(InputActionName::Back, backInputActionCallback, ContextName_DropItemModal, inputManager);

	uiManager.setContextEnabled(state.dropItemModalContextInstID, true);
}

void CharacterEquipmentUI::onMouseScrollChanged(Game &game, MouseWheelScrollType type, Int2 position)
{
	if (type == MouseWheelScrollType::Down)
	{
		CharacterEquipmentUI::onInventoryListBoxDownButtonSelected(MouseButtonType::Left);
	}
	else if (type == MouseWheelScrollType::Up)
	{
		CharacterEquipmentUI::onInventoryListBoxUpButtonSelected(MouseButtonType::Left);
	}
}

void CharacterEquipmentUI::onInventoryListBoxUpButtonSelected(MouseButtonType mouseButtonType)
{
	CharacterEquipmentUiState &state = CharacterEquipmentUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	const UiElementInstanceID inventoryListBoxElementInstID = uiManager.getElementByName(ElementName_InventoryListBox);
	uiManager.scrollListBoxUp(inventoryListBoxElementInstID);
}

void CharacterEquipmentUI::onInventoryListBoxDownButtonSelected(MouseButtonType mouseButtonType)
{
	CharacterEquipmentUiState &state = CharacterEquipmentUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	const UiElementInstanceID inventoryListBoxElementInstID = uiManager.getElementByName(ElementName_InventoryListBox);
	uiManager.scrollListBoxDown(inventoryListBoxElementInstID);
}

void CharacterEquipmentUI::onExitButtonSelected(MouseButtonType mouseButtonType)
{
	CharacterEquipmentUiState &state = CharacterEquipmentUI::state;
	Game &game = *state.game;
	game.setNextContext(CharacterUI::ContextName);
}

void CharacterEquipmentUI::showSpellbook()
{
	CharacterEquipmentUiState &state = CharacterEquipmentUI::state;
	Game &game = *state.game;
	const Player &player = game.player;
	const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
	if (!charClassDef.castsMagic)
	{
		CharacterEquipmentUI::showItemDetail("You cannot cast spells.", CharacterEquipmentUiView::ItemDetailDefaultTextColor);
		return;
	}

	struct KnownSpell
	{
		int index;
		std::string name;
	};

	std::vector<KnownSpell> knownSpells;
	for (int i = 0; i < Player::StandardSpellCount; i++)
	{
		if (!player.knownSpells[i])
		{
			continue;
		}

		const std::string name = player.getSpellDisplayName(i);
		if (!name.empty())
		{
			knownSpells.push_back(KnownSpell { i, name });
		}
	}

	for (int i = 0; i < Player::CustomSpellCount; i++)
	{
		if (!player.customSpellKnown[i])
		{
			continue;
		}

		const std::string name = player.getSpellDisplayName(Player::StandardSpellCount + i);
		if (!name.empty())
		{
			knownSpells.push_back(KnownSpell { Player::StandardSpellCount + i, name });
		}
	}

	std::sort(knownSpells.begin(), knownSpells.end(), [](const KnownSpell &a, const KnownSpell &b)
	{
		const size_t count = std::min(a.name.size(), b.name.size());
		for (size_t i = 0; i < count; i++)
		{
			const int left = std::tolower(static_cast<unsigned char>(a.name[i]));
			const int right = std::tolower(static_cast<unsigned char>(b.name[i]));
			if (left != right)
			{
				return left < right;
			}
		}

		return a.name.size() < b.name.size();
	});

	if (knownSpells.empty())
	{
		CharacterEquipmentUI::showItemDetail("You do not know any spells.", CharacterEquipmentUiView::ItemDetailDefaultTextColor);
		return;
	}

	UiManager &uiManager = game.uiManager;
	InputManager &inputManager = game.inputManager;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;
	uiManager.clearContextElements(state.dropItemModalContextInstID, inputManager, renderer);

	constexpr int panelX = 28;
	constexpr int panelY = 12;
	constexpr int panelWidth = 264;
	constexpr int panelHeight = 150;

	UiElementInitInfo panelElementInitInfo;
	panelElementInitInfo.name = "CharacterEquipmentSpellbookPanel";
	panelElementInitInfo.position = Int2(panelX, panelY);
	panelElementInitInfo.sizeType = UiTransformSizeType::Manual;
	panelElementInitInfo.size = Int2(panelWidth, panelHeight);
	const UiTextureID panelTextureID = uiManager.getOrAddTexture(UiTexturePatternType::Parchment, panelWidth, panelHeight, textureManager, renderer);
	uiManager.createImage(panelElementInitInfo, panelTextureID, state.dropItemModalContextInstID, renderer);

	UiElementInitInfo titleElementInitInfo;
	titleElementInitInfo.name = "CharacterEquipmentSpellbookTitle";
	titleElementInitInfo.position = Int2(panelX + (panelWidth / 2), panelY + 12);
	titleElementInitInfo.pivotType = UiPivotType::Middle;
	titleElementInitInfo.drawOrder = 2;

	UiTextBoxInitInfo titleInitInfo;
	titleInitInfo.text = "Spellbook";
	titleInitInfo.fontName = ArenaFontName::A;
	titleInitInfo.alignment = TextAlignment::MiddleCenter;
	titleInitInfo.defaultColor = Color(90, 24, 8);
	uiManager.createTextBox(titleElementInitInfo, titleInitInfo, state.dropItemModalContextInstID, renderer);

	const FontLibrary &fontLibrary = FontLibrary::getInstance();
	int fontDefIndex;
	if (!fontLibrary.tryGetDefinitionIndex(ArenaFontName::Teeny, &fontDefIndex))
	{
		DebugLogError("Couldn't get spellbook font.");
		return;
	}

	constexpr int maxDisplayedItemCount = 8;
	std::string dummyText;
	for (int i = 0; i < maxDisplayedItemCount; i++)
	{
		if (i > 0)
		{
			dummyText += '\n';
		}

		dummyText += std::string(28, TextRenderUtils::LARGEST_CHAR);
	}

	const FontDefinition &fontDef = fontLibrary.getDefinition(fontDefIndex);
	const TextRenderTextureGenInfo textureGenInfo = TextRenderUtils::makeTextureGenInfo(dummyText, fontDef);

	UiListBoxInitInfo listBoxInitInfo;
	listBoxInitInfo.textureWidth = textureGenInfo.width;
	listBoxInitInfo.textureHeight = textureGenInfo.height;
	listBoxInitInfo.fontName = ArenaFontName::Teeny;
	listBoxInitInfo.defaultTextColor = Color(48, 16, 4);
	listBoxInitInfo.highlightedTextColor = Color(120, 28, 8);
	listBoxInitInfo.isHighlightEnabled = false;

	UiElementInitInfo listBoxElementInitInfo;
	listBoxElementInitInfo.name = "CharacterEquipmentSpellbookListBox";
	listBoxElementInitInfo.position = Int2(panelX + 16, panelY + 24);
	listBoxElementInitInfo.drawOrder = 1;
	const UiElementInstanceID listBoxElementInstID = uiManager.createListBox(listBoxElementInitInfo, listBoxInitInfo, state.dropItemModalContextInstID, renderer);

	for (const KnownSpell &knownSpell : knownSpells)
	{
		const int spellIndex = knownSpell.index;
		const std::string spellName = knownSpell.name;
		UiListBoxItem listBoxItem;
		listBoxItem.init(spellName, std::nullopt, [spellIndex](MouseButtonType)
		{
			CharacterEquipmentUiState &state = CharacterEquipmentUI::state;
			Game &game = *state.game;
			game.uiManager.disableTopMostContext();
			SpellmakerUi::openSpellPage(game, spellIndex);
		});
		uiManager.insertBackListBoxItem(listBoxElementInstID, std::move(listBoxItem));
	}

	UiManager *const ui = &uiManager;
	auto makeScrollButton = [&uiManager, &renderer, ui, listBoxElementInstID](const char *name, const char *label, Int2 position, bool scrollUp)
	{
		UiElementInitInfo textElementInitInfo;
		textElementInitInfo.name = name;
		textElementInitInfo.position = position;
		textElementInitInfo.drawOrder = 2;

		UiTextBoxInitInfo textInitInfo;
		textInitInfo.text = label;
		textInitInfo.fontName = ArenaFontName::Teeny;
		textInitInfo.defaultColor = Color(90, 24, 8);
		textInitInfo.alignment = TextAlignment::TopLeft;
		const UiElementInstanceID textElementInstID = uiManager.createTextBox(textElementInitInfo, textInitInfo, CharacterEquipmentUI::state.dropItemModalContextInstID, renderer);

		UiElementInitInfo buttonElementInitInfo;
		buttonElementInitInfo.name = std::string(name) + "Button";
		buttonElementInitInfo.position = position;
		buttonElementInitInfo.sizeType = UiTransformSizeType::Manual;
		buttonElementInitInfo.size = Int2(36, 12);

		UiButtonInitInfo buttonInitInfo;
		buttonInitInfo.callback = [ui, listBoxElementInstID, scrollUp](MouseButtonType)
		{
			if (scrollUp)
			{
				ui->scrollListBoxUp(listBoxElementInstID);
			}
			else
			{
				ui->scrollListBoxDown(listBoxElementInstID);
			}
		};
		uiManager.createButton(buttonElementInitInfo, buttonInitInfo, CharacterEquipmentUI::state.dropItemModalContextInstID);
		(void)textElementInstID;
	};

	makeScrollButton("CharacterEquipmentSpellbookUp", "Up", Int2(panelX + 18, panelY + panelHeight - 16), true);
	makeScrollButton("CharacterEquipmentSpellbookDown", "Down", Int2(panelX + panelWidth - 52, panelY + panelHeight - 16), false);

	UiElementInitInfo backButtonElementInitInfo;
	backButtonElementInitInfo.name = "CharacterEquipmentSpellbookBackButton";
	backButtonElementInitInfo.sizeType = UiTransformSizeType::Manual;
	backButtonElementInitInfo.size = Int2(ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT);

	UiButtonInitInfo backButtonInitInfo;
	backButtonInitInfo.mouseButtonFlags = MouseButtonTypeFlags(MouseButtonType::Right);
	backButtonInitInfo.callback = [](MouseButtonType)
	{
		CharacterEquipmentUI::state.game->uiManager.disableTopMostContext();
	};
	uiManager.createButton(backButtonElementInitInfo, backButtonInitInfo, state.dropItemModalContextInstID);

	uiManager.addInputActionListener(InputActionName::Back, [](const InputActionCallbackValues &values)
	{
		if (values.performed)
		{
			values.game.uiManager.disableTopMostContext();
		}
	}, ContextName_DropItemModal, inputManager);

	uiManager.addMouseScrollChangedListener([ui, listBoxElementInstID](Game&, MouseWheelScrollType type, Int2)
	{
		if (type == MouseWheelScrollType::Down)
		{
			ui->scrollListBoxDown(listBoxElementInstID);
		}
		else if (type == MouseWheelScrollType::Up)
		{
			ui->scrollListBoxUp(listBoxElementInstID);
		}
	}, ContextName_DropItemModal, inputManager);

	uiManager.setContextEnabled(state.dropItemModalContextInstID, true);
}

void CharacterEquipmentUI::onSpellbookButtonSelected(MouseButtonType mouseButtonType)
{
	CharacterEquipmentUI::showSpellbook();
	(void)mouseButtonType;
}

void CharacterEquipmentUI::onDropButtonSelected(MouseButtonType mouseButtonType)
{
	CharacterEquipmentUiState &state = CharacterEquipmentUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;

	Player &player = game.player;
	ItemInventory &playerInventory = player.inventory;
	if (playerInventory.getOccupiedSlotCount() == 0)
	{
		return;
	}

	const UiElementInstanceID listBoxElementInstID = uiManager.getElementByName(ElementName_InventoryListBox);
	const int listBoxHighlightedItemIndex = uiManager.getListBoxHighlightedItemIndex(listBoxElementInstID);

	int highlightedSlotIndex = -1;
	int validSlotCount = 0;
	for (int i = 0; i < playerInventory.getTotalSlotCount(); i++)
	{
		if (playerInventory.getSlot(i).isValid())
		{
			if (validSlotCount == listBoxHighlightedItemIndex)
			{
				highlightedSlotIndex = i;
				break;
			}

			validSlotCount++;
		}
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	if (highlightedSlotIndex < 0)
	{
		CharacterEquipmentUI::showItemDetail(exeData.equipment.dropItemNotDroppable.c_str(), CharacterEquipmentUiView::ItemDetailErrorTextColor);
		return;
	}

	ItemInstance &highlightedItemInst = playerInventory.getSlot(highlightedSlotIndex);
	DebugAssert(highlightedItemInst.isValid());
	const bool isHighlightedItemEquipped = highlightedItemInst.isEquipped;
	const ItemDefinitionID highlightedItemDefID = highlightedItemInst.defID;
	const ItemDefinition &highlightedItemDef = ItemLibrary::getInstance().getDefinition(highlightedItemDefID);
	const ItemType highlightedItemType = highlightedItemDef.type;
	
	const bool canItemTypeBeDropped = (highlightedItemType != ItemType::Misc) && !highlightedItemDef.isArtifact;
	if (!canItemTypeBeDropped)
	{
		CharacterEquipmentUI::showItemDetail(exeData.equipment.dropItemNotDroppable.c_str(), CharacterEquipmentUiView::ItemDetailErrorTextColor);
		return;
	}

	const std::string highlightedItemDisplayName = highlightedItemDef.getDisplayNameWithoutQty();
	const bool isUnequippingWeapon = isHighlightedItemEquipped && (highlightedItemType == ItemType::Weapon);

	auto removeItemFromInventoryCallback = [&uiManager, &player, listBoxElementInstID, listBoxHighlightedItemIndex, &highlightedItemInst, &highlightedItemDef, isUnequippingWeapon]()
	{
		if (highlightedItemInst.stackAmount > 1)
		{
			highlightedItemInst.stackAmount--;

			const std::string newHighlightedItemDisplayName = highlightedItemDef.getDisplayNameWithQty(highlightedItemInst.stackAmount);
			uiManager.setListBoxItemText(listBoxElementInstID, listBoxHighlightedItemIndex, newHighlightedItemDisplayName.c_str());
		}
		else
		{
			if (highlightedItemInst.isEquipped)
			{
				player.setGearEnchantmentEquipped(highlightedItemInst, highlightedItemDef, false);
			}
			highlightedItemInst.clear();
			uiManager.eraseListBoxItem(listBoxElementInstID, listBoxHighlightedItemIndex);

			if (isUnequippingWeapon)
			{
				player.setWeaponAnimationFromItem(ArenaItemUtils::FistsWeaponID);
			}
		}
	};

	const GameState &gameState = game.gameState;
	const MapType mapType = gameState.getActiveMapType();
	const bool isPlacingItemInContainerAllowed = mapType == MapType::Interior;
	if (!isPlacingItemInContainerAllowed)
	{
		std::string text = String::replace(exeData.equipment.dropItemPermanent, '\r', '\n');
		text.pop_back(); // Clean up newline
		CharacterEquipmentUI::showDropItemMessageBox(text.c_str(), removeItemFromInventoryCallback);
		return;
	}

	const double ceilingScale = gameState.getActiveCeilingScale();
	const WorldInt3 playerWorldVoxel = VoxelUtils::pointToVoxel(player.getEyePosition(), ceilingScale);
	const WorldInt2 playerWorldVoxelXZ = playerWorldVoxel.getXZ();
	const CoordInt3 playerVoxelCoord = VoxelUtils::worldVoxelToCoord(playerWorldVoxel);
	const VoxelInt3 playerVoxel = playerVoxelCoord.voxel;
	const VoxelChunkManager &voxelChunkManager = game.sceneManager.voxelChunkManager;
	const VoxelChunk &playerVoxelChunk = voxelChunkManager.getChunkAtPosition(playerVoxelCoord.chunk);
	
	bool isVoxelTypeValidForItemDrop = playerVoxelChunk.isValidVoxel(playerVoxel.x, playerVoxel.y, playerVoxel.z) && (playerVoxel.y == 1);
	if (isVoxelTypeValidForItemDrop)
	{
		const VoxelShapeDefID playerVoxelShapeDefID = playerVoxelChunk.shapeDefIDs.get(playerVoxel.x, playerVoxel.y, playerVoxel.z);
		const VoxelShapeDefinition &playerVoxelShapeDef = playerVoxelChunk.shapeDefs[playerVoxelShapeDefID];
		isVoxelTypeValidForItemDrop &= playerVoxelShapeDef.mesh.isEmpty();

		const VoxelTraitsDefID floorVoxelTraitsDefID = playerVoxelChunk.traitsDefIDs.get(playerVoxel.x, 0, playerVoxel.z);
		const VoxelTraitsDefinition &floorVoxelTraitsDef = playerVoxelChunk.traitsDefs[floorVoxelTraitsDefID];
		isVoxelTypeValidForItemDrop &= floorVoxelTraitsDef.type == ArenaVoxelType::Floor;
	}

	if (!isVoxelTypeValidForItemDrop)
	{
		CharacterEquipmentUI::showItemDetail(exeData.equipment.dropItemNoRoom.c_str(), CharacterEquipmentUiView::ItemDetailErrorTextColor);
		return;
	}

	EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	EntityInstanceID occupyingEntityInstID = -1;
	bool isOccupyingEntityValidContainer = false;

	std::unordered_map<WorldInt2, EntityInstanceID> &occupiedVoxels = entityChunkManager.occupiedVoxels;
	const auto occupiedVoxelIter = occupiedVoxels.find(playerWorldVoxelXZ);
	if (occupiedVoxelIter != occupiedVoxels.end())
	{
		occupyingEntityInstID = occupiedVoxelIter->second;

		const EntityInstance &occupyingEntityInst = entityChunkManager.entities.get(occupyingEntityInstID);
		isOccupyingEntityValidContainer = occupyingEntityInst.isTransformStatic() && occupyingEntityInst.hasInventory();
		if (occupyingEntityInst.canBeLocked())
		{
			const EntityLockState &lockState = entityChunkManager.lockStates.get(occupyingEntityInst.lockStateID);
			isOccupyingEntityValidContainer &= !lockState.isLocked;
		}
	}
	
	if (occupyingEntityInstID >= 0 && !isOccupyingEntityValidContainer)
	{
		CharacterEquipmentUI::showItemDetail(exeData.equipment.dropItemNoRoom.c_str(), CharacterEquipmentUiView::ItemDetailErrorTextColor);
		return;
	}

	ItemInstance droppedItemInst = highlightedItemInst;
	droppedItemInst.stackAmount = 1;
	droppedItemInst.isEquipped = false;
	droppedItemInst.enchantmentBonusApplied = 0;

	auto dropItemIntoContainerCallback = [&game, ceilingScale, droppedItemInst, playerWorldVoxelXZ, &entityChunkManager, occupyingEntityInstID,
		&occupiedVoxels, occupiedVoxelIter, removeItemFromInventoryCallback]()
	{
		EntityInstanceID containerEntityInstID = occupyingEntityInstID;

		if (occupyingEntityInstID < 0)
		{
			EntityDefinitionKey containerEntityDefKey;
			containerEntityDefKey.initContainer(true);

			EntityDefID containerEntityDefID;
			if (!EntityDefinitionLibrary::getInstance().tryGetDefinitionID(containerEntityDefKey, &containerEntityDefID))
			{
				DebugLogError("Couldn't find entity def ID for player item drop container.");
				return;
			}

			RenderEntityManager &renderEntityManager = game.sceneManager.renderEntityManager;
			renderEntityManager.loadMaterialsForEntity(containerEntityDefID, game.textureManager, game.renderer);

			const EntityDefinition &containerEntityDef = entityChunkManager.getEntityDef(containerEntityDefID);
			const EntityAnimationDefinition &containerAnimDef = containerEntityDef.animDef;
			const WorldDouble2 containerPositionXZ = VoxelUtils::getVoxelCenter(playerWorldVoxelXZ);

			EntityInitInfo containerEntityInitInfo;
			containerEntityInitInfo.defID = containerEntityDefID;
			containerEntityInitInfo.feetPosition = WorldDouble3(containerPositionXZ.x, ceilingScale, containerPositionXZ.y);
			containerEntityInitInfo.initialAnimStateIndex = *containerAnimDef.findStateIndex(EntityAnimationUtils::STATE_IDLE.c_str());
			containerEntityInitInfo.isSensorCollider = true;
			containerEntityInitInfo.hasInventory = true;
			containerEntityInstID = entityChunkManager.createEntity(containerEntityInitInfo, game.random, game.physicsSystem, game.renderer);

			// Manually update occupied voxels while in the UI in case player drops multiple items at once, otherwise we get N piles.
			DebugAssert(occupiedVoxelIter == occupiedVoxels.end());
			occupiedVoxels.emplace(playerWorldVoxelXZ, containerEntityInstID);
		}

		const EntityInstance &containerEntityInst = entityChunkManager.entities.get(containerEntityInstID);
		ItemInventory &containerInventory = entityChunkManager.itemInventories.get(containerEntityInst.itemInventoryInstID);
		containerInventory.insertCopy(droppedItemInst);
		removeItemFromInventoryCallback();
	};

	std::string text = String::replace(exeData.equipment.dropItem, "%s", highlightedItemDisplayName.c_str());
	text = String::replace(text, '\r', '\n');
	text.pop_back(); // Clean up newline
	CharacterEquipmentUI::showDropItemMessageBox(text.c_str(), dropItemIntoContainerCallback);
}

void CharacterEquipmentUI::onBackInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		CharacterEquipmentUI::onExitButtonSelected(MouseButtonType::Left);
	}
}
