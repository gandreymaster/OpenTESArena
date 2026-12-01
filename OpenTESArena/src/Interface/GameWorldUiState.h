#pragma once

#include <functional>
#include <vector>

#include "DialogueManager.h"
#include "../Entities/EntityInstance.h"
#include "../Items/ItemLibrary.h"
#include "../Math/Rect.h"
#include "../Player/Player.h"
#include "../Rendering/RenderTextureUtils.h"
#include "../UI/UiButton.h"
#include "../UI/UiContext.h"
#include "../UI/UiElement.h"
#include "../UI/UiLibrary.h"

#include "components/utilities/Buffer.h"

class Game;
class ItemInventory;

enum class ArenaInteriorType;

using GameWorldPopUpClosedCallback = std::function<void()>;

enum class GameWorldInteractionType
{
	Default,
	Thieving
};

enum class ConversationMessageBoxType
{
	Citizen,
	CitizenRumors,
	Equipment,
	EquipmentBuyItem,
	MagesGuild,
	MagesGuildBuyItem,
	MagesGuildSteal,
	Tavern,
	TavernRumors,
	Temple
};

enum class ConversationListBoxType
{
	CitizenWhereIs,
	EquipmentWeapons,
	EquipmentArmor,
	EquipmentSell,
	EquipmentRepair,
	MagesGuildPotions,
	MagesGuildMagicItems,
	MagesGuildSpells,
	TavernDrinks,
	TavernRooms
};

struct GameWorldUiInitInfo
{
	std::string textPopUpMessage; // For city arrival.

	void init(const std::string &textPopUpMessage);
};

struct GameWorldUiState
{
	GameWorldUiInitInfo initInfo;

	Game *game;
	UiContextInstanceID contextInstID;
	UiContextInstanceID textPopUpContextInstID;
	UiContextInstanceID lootPopUpContextInstID;
	UiContextInstanceID campModalContextInstID;
	UiContextInstanceID campManualHoursModalContextInstID;
	UiContextInstanceID repairNumberContextInstID;
	UiContextInstanceID riddleContextInstID;
	UiContextInstanceID conversationModalContextInstID;
	UiContextInstanceID spellmakerContextInstID;
	UiContextInstanceID shopkeeperBgContextInstID; // Just decoration, no interaction.

	UiTextureID statusBarsTextureID; // Health + stamina + spell points.
	Buffer<UiTextureID> keyTextureIDs;
	Buffer<UiTextureID> arrowCursorTextureIDs;
	UiTextureID playerHurtTextureID;
	UiTextureID modernModeReticleTextureID;

	// Screen regions for classic interface movement in the game world, scaled to fit the current window.
	Rect nativeCursorRegions[9];

	double currentHealth;
	double maxHealth;
	double currentStamina;
	double maxStamina;
	double currentSpellPoints;
	double maxSpellPoints;

	GameWorldInteractionType interactionType;

	// Game world interface display texts have an associated time remaining. These values are not destroyed when switching away from the game world UI.
	// Camping hours text doesn't have a duration, it's only when camping is active.
	// - Trigger text: lore message from voxel trigger
	// - Action text: description of the player's current action
	// - Effect text: effect on the player (disease, drunk, silence, etc.)
	double triggerTextRemainingSeconds, actionTextRemainingSeconds, effectTextRemainingSeconds;

	double playerHurtRemainingSeconds;

	// Casting hands (fire.cfa and the other element graphics). -1 when not playing.
	static constexpr int CastHandElementCount = 5;
	static constexpr int CastHandMaxFrames = 16;
	int castHandElement;
	int castHandFrameCount;
	double castHandSeconds;
	UiTextureID castHandMirrorTextureIDs[CastHandElementCount][CastHandMaxFrames];

	std::string campManualHoursInputText; // Number of hours to manually rest.
	std::string repairNumberInputText;
	std::string riddleInputText;

	std::vector<DialogueDirectionsDetailEntry> dialogueWhereIsDetailEntries; // After asking for all inns/temples/stores in "Where Is..." menu.
	PlayerEffectsState dialogueStartPlayerEffectsState; // Cached when beginning dialogue and checked upon leaving dialogue (for drunk effect).

	GameWorldUiState();

	void init(Game &game);
	void freeTextures(Renderer &renderer);

	void updateNativeCursorRegions(int windowWidth, int windowHeight);
};

namespace GameWorldUI
{
	DECLARE_UI_CONTEXT(GameWorld);

	void onScreenToWorldInteraction(Int2 windowPoint, bool isPrimaryInteraction);
	void updateDoorKeys();
	void setCompassVisible(bool visible);
	void setInteractionType(GameWorldInteractionType type);
	void onPauseChanged(bool paused);

	void showTextPopUp(const char *str, const std::string &fontName, TextAlignment alignment, const GameWorldPopUpClosedCallback &callback);
	void showTextPopUp(const char *str, const std::string &fontName, TextAlignment alignment);
	void showLootPopUp(ItemInventory &itemInventory, const GameWorldPopUpClosedCallback &callback);
	void showCampModal();
	void showCampManualHoursModal();
	// 292B:05A2. Dungeon riddle prompt triggered by a '^' voxel trigger.
	void showRiddlePrompt(const CoordInt3 &riddleCoord);
	void showPlayerHurt();
	void startCastHands(int element);
	void stopCastHands();

	// Sets only the given map active and other conversation maps inactive.
	void setConversationMessageBoxInputActionMapActive(const char *mapName);
	void addConversationMessageBoxInputActionListeners(const char *mapName);

	void showConversationMessageBox(ConversationMessageBoxType messageBoxType);
	// 1194:8F1E. An offered errand of this tavern: its text, yes or no, then the tavern menu.
	bool tryOfferTavernErrand();
	bool tryStartArtifactInformant();
	void clearSessionState();
	// 1194:8F7B. The palace offers the province find quest made for this city.
	bool tryOfferProvinceQuest();
	// 1194:8F99. An errand under way is advanced or finished at this building.
	bool tryAdvanceErrand(ConversationMessageBoxType returnBox);
	// 1194:99F8. On a new day, errands past their deadline are dropped.
	void expireErrands();
	// 1194:98E8. Find quests (stages 0 and 1) fail when the hour passes their deadline.
	void expireProvinceQuests();
	// 1194:86F2. Every game minute, rolls a quest ambush for an active province quest.
	void tickQuestAmbush(Game &game);
	// When the fetch or rescue flats cannot be placed, reaching the last level counts as finding the item or person.
	void noticeFetchItem();
	// 2AA1:06F6, 1194:A19C. A creature of the guard quest's kind dying in its dungeon marks it done.
	void noticeGuardKill(int creatureDefID);
	// 2AA1:07A4. The fetch quest's person under half health gives up. True when it did (it must not die from this hit).
	bool tryQuestSurrender(Game &game, EntityInstanceID entityInstID);
	// 1194:89D4. Random encounters skip the kind a guard or fetch quest waits for.
	bool isQuestCreatureWaited(const Game &game, int spawnID);
	// 1194:A206. The quest person's name: race of the giving province, seed from the record.
	std::string getQuestPersonName(const QuestRecord &record);
	// 2433:0BF4 and 1194:D363. The staff's flat clicked: the parchment in the map dungeon, the piece in the staff dungeon.
	void noticeStaffPiece();
	// 1194:D340, D3AF. A finished rest may play the staff dream. True when that dream took the wake-up message.
	bool tryStaffDream(Game &game, const std::string &restMessage);
	// 1194:D593. The piece's person, in the named town's palace, guild, or temple. True when that talk takes the click.
	bool tryStaffPerson(ArenaInteriorType interiorType, const std::string &buildingName);
	// 0000:41A4. Audience with the Emperor at stage 8: clears keys, plays MORPH.FLC and Jagar's 5A7h speech, then enters IMPPAL.MIF.
	void startEmperorAudience(const std::function<void()> &enterPalace);
	// 1194:D593 away from buildings: a citizen asked about the piece's place answers 519h, 51Ah or 51Bh + piece.
	void onStaffPlaceAsked();
	// Puts the artifact chest on the level. Without a staff flat in the dungeon, its last level gives the piece.
	void placeQuestFlats(Game &game);
	// The artifact chest or the level's own staff flat, on its turn.
	bool tryTakeQuestFlat(Game &game, EntityInstanceID entityInstID);
	// A staff flat clicked off its turn stays where it is in the main-quest dungeons.
	bool keepsStaffFlat(const Game &game);
	// 2294:0F33. The artifact map chest, then the chest that gives the artifact.
	bool noticeArtifactChest();
	// 2AA1:017C and 021B. A hit wears the held artifact. At 0 it vanishes and another step can be offered.
	void wearArtifact(Game &game, int damage);
	// 24FA:07CD and 29CF:07C3. Using the artifact casts its spell, or the coffer's gold, or the key's Open.
	void useArtifact(Game &game);
	void showConversationListBox(ConversationListBoxType listBoxType);
	void showShopkeeperBackground(const char *titleText);
	int getCurrentServiceQuality(ArenaRandom &arenaRandom);
	GameWorldPopUpClosedCallback makeReturnToMessageBoxCallback(ConversationMessageBoxType messageBoxType);
	void setShopkeeperPlayerGoldVisible(bool visible);
	UiButtonCallback makeDirectionsEntryCallback(const DialogueDirectionsEntry &entry);
	UiButtonCallback makeDirectionsDetailEntryCallback(const DialogueDirectionsDetailEntry &detailEntry);
	UiButtonCallback makeShopkeeperItemPurchaseCallback(ItemDefinitionID itemDefID, int itemGoldPrice, ConversationMessageBoxType returnMessageBoxType);
	UiButtonCallback makeShopkeeperItemSellCallback(int playerInventorySlotIndex);
	UiButtonCallback makeShopkeeperItemRepairCallback(int playerInventorySlotIndex);
	UiButtonCallback makeMagesGuildSpellPurchaseCallback(int spellIndex, int goldPrice);
	UiButtonCallback makeTavernDrinkPurchaseCallback(const std::string &drinkName, int drinkGoldPrice);
	UiButtonCallback makeTavernRoomPurchaseCallback(int roomType, int goldPrice);
	void onPlayerStealItemSuccess(const ItemLibraryPredicate &stealableItemsPredicate, ConversationMessageBoxType mainMessageBoxType);
	void onPlayerStealItemFailure(int thievingChance, ConversationMessageBoxType mainMessageBoxType);

	bool isTriggerTextVisible();
	bool isActionTextVisible();
	bool isEffectTextVisible();
	bool isCampingHoursTextVisible();
	void setTriggerText(const char *str);
	void setActionText(const char *str);
	void setEffectText(const char *str);
	void setCampingHoursText(const char *str);
	void setTriggerTextDuration(const std::string_view text);
	void setActionTextDuration(const std::string_view text);
	void setEffectTextDuration(const std::string_view text);
	void resetTriggerTextDuration();
	void resetActionTextDuration();
	void resetEffectTextDuration();

	void onMouseButtonChanged(Game &game, MouseButtonType type, Int2 position, bool pressed);
	void onMouseButtonHeld(Game &game, MouseButtonType type, Int2 position, double dt);
	void onWindowResized(int width, int height);

	void onCharacterSheetButtonSelected(MouseButtonType mouseButtonType);
	void onWeaponToggleButtonSelected(MouseButtonType mouseButtonType);
	void onMapButtonSelected(MouseButtonType mouseButtonType);
	void onStealButtonSelected(MouseButtonType mouseButtonType);
	void onStatusButtonSelected(MouseButtonType mouseButtonType);
	void onMagicButtonSelected(MouseButtonType mouseButtonType);
	void onLogbookButtonSelected(MouseButtonType mouseButtonType);
	void onUseItemButtonSelected(MouseButtonType mouseButtonType);
	void onCampButtonSelected(MouseButtonType mouseButtonType);
	void onScrollUpButtonSelected(MouseButtonType mouseButtonType);
	void onScrollDownButtonSelected(MouseButtonType mouseButtonType);

	void onCloseConversationButtonSelected(MouseButtonType mouseButtonType);
	void onNpcWhoAreYouButtonSelected(MouseButtonType mouseButtonType);
	void onNpcWhereIsButtonSelected(MouseButtonType mouseButtonType);
	void onNpcRumorsButtonSelected(MouseButtonType mouseButtonType);
	void onNpcRumorsGeneralButtonSelected(MouseButtonType mouseButtonType);
	void onNpcRumorsWorkButtonSelected(MouseButtonType mouseButtonType);
	void onNpcEquipmentBuyButtonSelected(MouseButtonType mouseButtonType);
	void onNpcEquipmentSellButtonSelected(MouseButtonType mouseButtonType);
	void onNpcEquipmentRepairButtonSelected(MouseButtonType mouseButtonType);
	void onNpcEquipmentStealButtonSelected(MouseButtonType mouseButtonType);
	void onNpcEquipmentBuyWeaponsButtonSelected(MouseButtonType mouseButtonType);
	void onNpcEquipmentBuyArmorButtonSelected(MouseButtonType mouseButtonType);
	void onNpcMagesGuildBuyButtonSelected(MouseButtonType mouseButtonType);
	void onNpcMagesGuildDetectMagicButtonSelected(MouseButtonType mouseButtonType);
	void onNpcMagesGuildSpellmakerButtonSelected(MouseButtonType mouseButtonType);
	void onNpcMagesGuildStealButtonSelected(MouseButtonType mouseButtonType);
	void onNpcMagesGuildBuyPotionsButtonSelected(MouseButtonType mouseButtonType);
	void onNpcMagesGuildBuyMagicItemsButtonSelected(MouseButtonType mouseButtonType);
	void onNpcMagesGuildBuySpellsButtonSelected(MouseButtonType mouseButtonType);
	void onNpcMagesGuildStealPotionsButtonSelected(MouseButtonType mouseButtonType);
	void onNpcMagesGuildStealMagicItemsButtonSelected(MouseButtonType mouseButtonType);
	void onNpcTavernBuyDrinksButtonSelected(MouseButtonType mouseButtonType);
	void onNpcTavernGetARoomButtonSelected(MouseButtonType mouseButtonType);
	void onNpcTavernSneakIntoARoomButtonSelected(MouseButtonType mouseButtonType);
	void onNpcTavernRumorsButtonSelected(MouseButtonType mouseButtonType);
	void onNpcTavernRumorsGeneralButtonSelected(MouseButtonType mouseButtonType);
	void onNpcTavernRumorsWorkButtonSelected(MouseButtonType mouseButtonType);
	void onNpcTempleBlessButtonSelected(MouseButtonType mouseButtonType);
	void onNpcTempleCureButtonSelected(MouseButtonType mouseButtonType);
	void onNpcTempleHealButtonSelected(MouseButtonType mouseButtonType);

	void onActivateInputAction(const InputActionCallbackValues &values);
	void onInspectInputAction(const InputActionCallbackValues &values);
	void onCharacterSheetInputAction(const InputActionCallbackValues &values);
	void onToggleWeaponInputAction(const InputActionCallbackValues &values);
	void onAutomapInputAction(const InputActionCallbackValues &values);
	void onWorldMapInputAction(const InputActionCallbackValues &values);
	void onStealInputAction(const InputActionCallbackValues &values);
	void onStatusInputAction(const InputActionCallbackValues &values);
	void onCastMagicInputAction(const InputActionCallbackValues &values);
	void onNextSpellInputAction(const InputActionCallbackValues &values);
	void onLogbookInputAction(const InputActionCallbackValues &values);
	void onUseItemInputAction(const InputActionCallbackValues &values);
	void onCampInputAction(const InputActionCallbackValues &values);
	void onToggleCompassInputAction(const InputActionCallbackValues &values);
	void onNextPotionInputAction(const InputActionCallbackValues &values);
	void onPlayerPositionInputAction(const InputActionCallbackValues &values);
	void onPauseMenuInputAction(const InputActionCallbackValues &values);

	void onNpcWhoAreYouInputAction(const InputActionCallbackValues &values);
	void onNpcWhereIsInputAction(const InputActionCallbackValues &values);
	void onNpcRumorsInputAction(const InputActionCallbackValues &values);
	void onNpcExitInputAction(const InputActionCallbackValues &values);
	void onNpcRumorsGeneralInputAction(const InputActionCallbackValues &values);
	void onNpcRumorsWorkInputAction(const InputActionCallbackValues &values);
	void onEquipmentStoreBuyInputAction(const InputActionCallbackValues &values);
	void onEquipmentStoreSellInputAction(const InputActionCallbackValues &values);
	void onEquipmentStoreRepairInputAction(const InputActionCallbackValues &values);
	void onEquipmentStoreStealInputAction(const InputActionCallbackValues &values);
	void onEquipmentStoreExitInputAction(const InputActionCallbackValues &values);
	void onEquipmentStoreBuyWeaponInputAction(const InputActionCallbackValues &values);
	void onEquipmentStoreBuyArmorInputAction(const InputActionCallbackValues &values);
	void onMagesGuildBuyInputAction(const InputActionCallbackValues &values);
	void onMagesGuildDetectMagicInputAction(const InputActionCallbackValues &values);
	void onMagesGuildSpellmakerInputAction(const InputActionCallbackValues &values);
	void onMagesGuildStealInputAction(const InputActionCallbackValues &values);
	void onMagesGuildExitInputAction(const InputActionCallbackValues &values);
	void onMagesGuildBuyPotionsInputAction(const InputActionCallbackValues &values);
	void onMagesGuildBuyMagicItemsInputAction(const InputActionCallbackValues &values);
	void onMagesGuildBuySpellsInputAction(const InputActionCallbackValues &values);
	void onMagesGuildStealPotionsInputAction(const InputActionCallbackValues &values);
	void onMagesGuildStealMagicItemsInputAction(const InputActionCallbackValues &values);
	void onTavernBuyDrinksInputAction(const InputActionCallbackValues &values);
	void onTavernGetRoomInputAction(const InputActionCallbackValues &values);
	void onTavernSneakIntoRoomInputAction(const InputActionCallbackValues &values);
	void onTavernRumorsInputAction(const InputActionCallbackValues &values);
	void onTavernExitInputAction(const InputActionCallbackValues &values);
	void onTavernRumorsGeneralInputAction(const InputActionCallbackValues &values);
	void onTavernRumorsWorkInputAction(const InputActionCallbackValues &values);
	void onTempleBlessInputAction(const InputActionCallbackValues &values);
	void onTempleCureInputAction(const InputActionCallbackValues &values);
	void onTempleHealInputAction(const InputActionCallbackValues &values);
	void onTempleExitInputAction(const InputActionCallbackValues &values);

	constexpr std::pair<const char*, UiButtonDefinitionCallback> ButtonCallbacks[] =
	{
		DECLARE_UI_FUNC(GameWorldUI, onCharacterSheetButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onWeaponToggleButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onMapButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onStealButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onStatusButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onMagicButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onLogbookButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onUseItemButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onCampButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onScrollUpButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onScrollDownButtonSelected),

		DECLARE_UI_FUNC(GameWorldUI, onCloseConversationButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcWhoAreYouButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcWhereIsButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcRumorsButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcRumorsGeneralButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcRumorsWorkButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcEquipmentBuyButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcEquipmentSellButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcEquipmentRepairButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcEquipmentStealButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcEquipmentBuyWeaponsButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcEquipmentBuyArmorButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcMagesGuildBuyButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcMagesGuildDetectMagicButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcMagesGuildSpellmakerButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcMagesGuildStealButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcMagesGuildBuyPotionsButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcMagesGuildBuyMagicItemsButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcMagesGuildBuySpellsButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcMagesGuildStealPotionsButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcMagesGuildStealMagicItemsButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcTavernBuyDrinksButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcTavernGetARoomButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcTavernSneakIntoARoomButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcTavernRumorsButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcTavernRumorsGeneralButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcTavernRumorsWorkButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcTempleBlessButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcTempleCureButtonSelected),
		DECLARE_UI_FUNC(GameWorldUI, onNpcTempleHealButtonSelected)
	};

	constexpr std::pair<const char*, UiInputListenerDefinitionCallback> InputActionCallbacks[] =
	{
		DECLARE_UI_FUNC(GameWorldUI, onActivateInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onInspectInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onCharacterSheetInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onToggleWeaponInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onAutomapInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onWorldMapInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onStealInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onStatusInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onCastMagicInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onNextSpellInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onLogbookInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onUseItemInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onCampInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onToggleCompassInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onNextPotionInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onPlayerPositionInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onPauseMenuInputAction),

		DECLARE_UI_FUNC(GameWorldUI, onNpcWhoAreYouInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onNpcWhereIsInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onNpcRumorsInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onNpcExitInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onNpcRumorsGeneralInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onNpcRumorsWorkInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onEquipmentStoreBuyInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onEquipmentStoreSellInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onEquipmentStoreRepairInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onEquipmentStoreStealInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onEquipmentStoreExitInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onEquipmentStoreBuyWeaponInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onEquipmentStoreBuyArmorInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onMagesGuildBuyInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onMagesGuildDetectMagicInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onMagesGuildSpellmakerInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onMagesGuildStealInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onMagesGuildExitInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onMagesGuildBuyPotionsInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onMagesGuildBuyMagicItemsInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onMagesGuildBuySpellsInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onMagesGuildStealPotionsInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onMagesGuildStealMagicItemsInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onTavernBuyDrinksInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onTavernGetRoomInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onTavernSneakIntoRoomInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onTavernRumorsInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onTavernExitInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onTavernRumorsGeneralInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onTavernRumorsWorkInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onTempleBlessInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onTempleCureInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onTempleHealInputAction),
		DECLARE_UI_FUNC(GameWorldUI, onTempleExitInputAction)
	};
}
