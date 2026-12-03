#include <algorithm>
#include <bit>
#include <cmath>
#include <cctype>
#include <cstring>
#include <functional>
#include <memory>
#include <numeric>
#include <string>
#include <vector>

#include "AutomapUiState.h"
#include "CharacterUiState.h"
#include "CommonUiMVC.h"
#include "GameWorldUiMVC.h"
#include "GameWorldUiState.h"
#include "LevelUpUiState.h"
#include "LogbookUiState.h"
#include "PauseMenuUiState.h"
#include "Spellmaker.h"
#include "WorldMapUiState.h"
#include "../Assets/ArenaSoundName.h"
#include "../Assets/ArenaTextureName.h"
#include "../Assets/TextureManager.h"
#include "../Audio/MusicLibrary.h"
#include "../Audio/MusicUtils.h"
#include "CinematicLibrary.h"
#include "CinematicUiState.h"
#include "ImageUiState.h"
#include "TextCinematicUiState.h"
#include "../Assets/ArenaPaletteName.h"
#include "../Assets/BinaryAssetLibrary.h"
#include "../Assets/MIFUtils.h"
#include "../Assets/TextAssetLibrary.h"
#include "../Combat/CombatLogic.h"
#include "../Entities/CreatureDefinitionLibrary.h"
#include "../Entities/EntityAnimationUtils.h"
#include "../Entities/EntityDefinitionLibrary.h"
#include "../Items/ItemLibrary.h"
#include "../Spells/SpellCast.h"
#include "../Game/Game.h"
#include "../Input/InputActionMapName.h"
#include "../Input/InputActionName.h"
#include "../Interface/DialogueManager.h"
#include "../Math/RandomUtils.h"
#include "../Player/CharacterLevelUpState.h"
#include "../Player/PlayerLogic.h"
#include "../Player/WeaponAnimationLibrary.h"
#include "../Stats/CharacterClassLibrary.h"
#include "../Time/ArenaClockUtils.h"
#include "../UI/FontLibrary.h"
#include "../UI/TextEntry.h"
#include "../UI/UiRenderSpace.h"
#include "../Voxels/ArenaVoxelUtils.h"
#include "../World/ArenaInteriorUtils.h"
#include "../WorldMap/ArenaLocationUtils.h"
#include "../WorldMap/ProvinceInstance.h"
#include "../WorldMap/ProvinceLibrary.h"
#include "../WorldMap/WorldMapInstance.h"
#include "../World/CardinalDirection.h"
#include "../World/MapType.h"

#include "components/utilities/String.h"

static std::string gStaffDreamRestMessage;
static void PresentStaffDreamRestMessage();
static void TickQuestFlats(Game &game);
static void ShowQuestPopup(const std::string &text);

namespace
{
	constexpr char ContextName_TextPopUp[] = "GameWorldTextPopUp";
	constexpr char ContextName_LootPopUp[] = "GameWorldLootPopUp";
	constexpr char ContextName_CampModal[] = "GameWorldCampModal";
	constexpr char ContextName_CampManualHoursModal[] = "GameWorldCampManualHoursModal";
	constexpr char ContextName_ConversationModal[] = "GameWorldConversationModal";
	constexpr char ContextName_ShopkeeperBackground[] = "GameWorldShopkeeperBackground";

	constexpr char InterfaceImageElementName[] = "GameWorldInterfaceImage";
	constexpr char NoMagicImageElementName[] = "GameWorldNoMagicImage";
	constexpr char StatusGradientImageElementName[] = "GameWorldStatusGradientImage";
	constexpr char PlayerPortraitImageElementName[] = "GameWorldPlayerPortraitImage";
	constexpr char StatusBarsImageElementName[] = "GameWorldPlayerStatusBarsImage";

	constexpr char PlayerNameTextBoxElementName[] = "GameWorldPlayerNameTextBox";

	constexpr char CompassSliderImageElementName[] = "GameWorldCompassSlider";
	constexpr char CompassFrameImageElementName[] = "GameWorldCompassFrame";
	
	constexpr char BoatImageElementName[] = "GameWorldBoatImage";

	constexpr char WeaponImageElementName[] = "GameWorldWeaponImage";
	constexpr char CastHandLeftImageElementName[] = "GameWorldCastHandLeftImage";
	constexpr char CastHandRightImageElementName[] = "GameWorldCastHandRightImage";
	constexpr double CastHandFramesPerSecond = 16.0;
	constexpr int CastHandMirrorX = 0x9F;
	const char *CastHandFilenames[] =
	{
		"FIRE.CFA",
		"ICE.CFA",
		"ACID.CFA",
		"SHOCK.CFA",
		"MAGIC.CFA"
	};
	constexpr char PlayerHurtImageElementName[] = "GameWorldPlayerHurtImage";
	constexpr char ModernModeReticleImageElementName[] = "GameWorldModernModeReticleImage";

	constexpr char TriggerTextBoxElementName[] = "GameWorldTriggerTextBox";
	constexpr char ActionTextBoxElementName[] = "GameWorldActionTextBox";
	constexpr char EffectTextBoxElementName[] = "GameWorldEffectTextBox";
	constexpr char CampingHoursTextBoxElementName[] = "GameWorldCampingHoursTextBox";

	constexpr char ConversationModalListBoxElementName[] = "GameWorldConversationModalListBox";
	constexpr char PlayerGoldTextBoxElementName[] = "GameWorldConversationModalPlayerGoldTextBox";

	constexpr const char *ButtonElementNames[] =
	{
		"GameWorldCharacterSheetButton",
		"GameWorldWeaponToggleButton",
		"GameWorldMapButton",
		"GameWorldStealButton",
		"GameWorldStatusButton",
		"GameWorldMagicButton",
		"GameWorldLogbookButton",
		"GameWorldUseItemButton",
		"GameWorldCampButton",
		"GameWorldScrollUpButton",
		"GameWorldScrollDownButton",
	};

	std::string GetKeyImageElementName(int keyIndex)
	{
		return String::format("GameWorldKey%dImage", keyIndex);
	}

	bool IsPlayerWeaponVisible(const Player &player)
	{
		const WeaponAnimationLibrary &weaponAnimLibrary = WeaponAnimationLibrary::getInstance();
		const WeaponAnimationDefinitionID weaponAnimDefID = player.getEquippedWeaponAnimationDefID();
		const WeaponAnimationDefinition &weaponAnimDef = weaponAnimLibrary.getDefinition(weaponAnimDefID);
		const WeaponAnimationInstance &weaponAnimInst = player.weaponAnimInst;
		DebugAssertIndex(weaponAnimDef.states, weaponAnimInst.currentStateIndex);
		const WeaponAnimationDefinitionState &weaponAnimDefState = weaponAnimDef.states[weaponAnimInst.currentStateIndex];
		return !WeaponAnimationUtils::isSheathed(weaponAnimDefState);
	}

	Int2 GetStatusBarsModernModePosition(const Window &window)
	{
		const Int2 windowDims = window.getPixelDimensions();
		const Int2 statusBarModernModeWindowPosition(GameWorldUiView::StatusBarModernModeXOffset, windowDims.y - GameWorldUiView::StatusBarModernModeYOffset);
		return window.nativeToOriginal(statusBarModernModeWindowPosition);
	}

	std::string GetLootItemDisplayNameWithQty(const ItemDefinition &itemDef, int stackAmount, bool identified)
	{
		std::string displayName = itemDef.getShownName(identified, stackAmount);
		if (itemDef.type == ItemType::Gold)
		{
			size_t goldCountIndex = displayName.find("%u");
			if (goldCountIndex != std::string::npos)
			{
				displayName.replace(goldCountIndex, 2, std::to_string(stackAmount));
			}
		}

		return displayName;
	}

	std::vector<DialogueDirectionsDetailEntry> GetDirectionsDetailEntries(ArenaMenuType menuType, const VoxelChunkManager &voxelChunkManager)
	{
		std::vector<DialogueDirectionsDetailEntry> detailEntries;

		const std::optional<ArenaInteriorType> interiorType = ArenaInteriorUtils::menuTypeToInteriorType(menuType);

		for (int chunkIndex = 0; chunkIndex < voxelChunkManager.getChunkCount(); chunkIndex++)
		{
			const VoxelChunk &voxelChunk = voxelChunkManager.getChunkAtIndex(chunkIndex);
			for (const std::pair<VoxelInt3, VoxelTransitionDefID> &pair : voxelChunk.transitionDefIndices)
			{
				const VoxelInt3 voxel = pair.first;
				const VoxelTransitionDefID transitionDefID = pair.second;
				const TransitionDefinition &transitionDef = voxelChunk.transitionDefs[transitionDefID];

				bool isMatch = false;
				if (transitionDef.type == TransitionType::CityGate)
				{
					isMatch = menuType == ArenaMenuType::CityGates;
				}
				else if (transitionDef.type == TransitionType::EnterInterior)
				{
					if (interiorType.has_value())
					{
						const InteriorEntranceTransitionDefinition &interiorEntranceTransitionDef = transitionDef.interiorEntrance;
						isMatch = interiorEntranceTransitionDef.interiorGenInfo.interiorType == *interiorType;
					}
				}

				if (isMatch)
				{
					std::string buildingName = "<missing building name>";
					VoxelBuildingNameID buildingNameID;
					if (voxelChunk.tryGetBuildingNameID(voxel.x, voxel.y, voxel.z, &buildingNameID))
					{
						buildingName = voxelChunk.buildingNames[buildingNameID];
					}

					const WorldInt3 worldVoxel = VoxelUtils::coordToWorldVoxel(CoordInt3(voxelChunk.position, voxel));
					DialogueDirectionsDetailEntry detailEntry(buildingName, worldVoxel);
					detailEntries.emplace_back(std::move(detailEntry));
				}
			}
		}

		std::sort(detailEntries.begin(), detailEntries.end(),
			[](const DialogueDirectionsDetailEntry &a, const DialogueDirectionsDetailEntry &b)
		{
			return a.buildingName.compare(b.buildingName) < 0;
		});

		return detailEntries;
	}

	Double2 GetDirectionsDetailEntryDirection(const DialogueDirectionsDetailEntry &detailEntry, WorldInt3 playerWorldVoxel)
	{
		const WorldDouble2 detailEntryPositionXZ = VoxelUtils::getVoxelCenter(detailEntry.entranceWorldVoxel.getXZ());
		const WorldDouble2 playerPositionXZ = VoxelUtils::getVoxelCenter(playerWorldVoxel.getXZ());
		return (detailEntryPositionXZ - playerPositionXZ).normalized();
	}

	double GetDirectionsDetailEntryDistanceSqr(const DialogueDirectionsDetailEntry &detailEntry, WorldInt3 playerWorldVoxel)
	{
		const WorldDouble2 detailEntryPositionXZ = VoxelUtils::getVoxelCenter(detailEntry.entranceWorldVoxel.getXZ());
		const WorldDouble2 playerPositionXZ = VoxelUtils::getVoxelCenter(playerWorldVoxel.getXZ());
		return (detailEntryPositionXZ - playerPositionXZ).lengthSquared();
	}

	CardinalDirectionName GetDirectionsDetailEntryCardinalDirection(Double2 direction)
	{
		DebugAssert(direction.isNormalized());
		return CardinalDirection::getDirectionName(direction);
	}

	// How far a citizen will attempt to give directions.
	constexpr double DIRECTIONS_DETAIL_ENTRY_MAX_DISTANCE = 128.0;
	constexpr double DIRECTIONS_DETAIL_ENTRY_MAX_DISTANCE_SQR = DIRECTIONS_DETAIL_ENTRY_MAX_DISTANCE * DIRECTIONS_DETAIL_ENTRY_MAX_DISTANCE;
	constexpr double DIRECTIONS_DETAIL_ENTRY_MARK_ON_MAP_DISTANCE = 16.0;
	constexpr double DIRECTIONS_DETAIL_ENTRY_MARK_ON_MAP_DISTANCE_SQR = DIRECTIONS_DETAIL_ENTRY_MARK_ON_MAP_DISTANCE * DIRECTIONS_DETAIL_ENTRY_MARK_ON_MAP_DISTANCE;

	int GetNearestDirectionsDetailEntryIndex(Span<const DialogueDirectionsDetailEntry> detailEntries, WorldInt3 playerWorldVoxel, const VoxelChunkManager &voxelChunkManager)
	{
		int closestIndex = -1;
		for (int i = 0; i < detailEntries.getCount(); i++)
		{
			if (closestIndex < 0)
			{
				closestIndex = i;
				continue;
			}

			const DialogueDirectionsDetailEntry &currentDetailEntry = detailEntries[i];
			const DialogueDirectionsDetailEntry &closestDetailEntry = detailEntries[closestIndex];
			const double currentDetailEntryDistanceSqr = GetDirectionsDetailEntryDistanceSqr(currentDetailEntry, playerWorldVoxel);
			const double closestDetailEntryDistanceSqr = GetDirectionsDetailEntryDistanceSqr(closestDetailEntry, playerWorldVoxel);
			if (currentDetailEntryDistanceSqr < closestDetailEntryDistanceSqr)
			{
				closestIndex = i;
			}
		}

		return closestIndex;
	}

	std::string GetSubstitutedTextForDirectionsEntry(const DialogueDirectionsDetailEntry *detailEntry, WorldInt3 playerWorldVoxel, DialogueManager &dialogueManager, bool *outIsEntryValidForAutomap)
	{
		*outIsEntryValidForAutomap = false;

		const TextAssetLibrary &textAssetLibrary = TextAssetLibrary::getInstance();
		const ArenaTemplateDat &templateDat = textAssetLibrary.templateDat;

		double detailEntryDistanceSqr = Constants::Infinity;
		if (detailEntry != nullptr)
		{
			detailEntryDistanceSqr = GetDirectionsDetailEntryDistanceSqr(*detailEntry, playerWorldVoxel);
		}

		int entryKey = -1;
		if (detailEntryDistanceSqr >= DIRECTIONS_DETAIL_ENTRY_MAX_DISTANCE_SQR)
		{
			// Too far away to know direction.
			entryKey = 259;
		}
		else if (detailEntryDistanceSqr <= DIRECTIONS_DETAIL_ENTRY_MARK_ON_MAP_DISTANCE_SQR)
		{
			// Close enough to mark on player's map.
			entryKey = 261;
			*outIsEntryValidForAutomap = true;
		}
		else
		{
			// Worth giving directions for.
			entryKey = 260;
		}

		const std::string entryValue = dialogueManager.getRandomTemplateDatEntryValue(entryKey);
		if (detailEntry != nullptr)
		{
			const Double2 direction = GetDirectionsDetailEntryDirection(*detailEntry, playerWorldVoxel);
			const CardinalDirectionName cardinalDirectionName = GetDirectionsDetailEntryCardinalDirection(direction);
			dialogueManager.dialogueDirection = cardinalDirectionName;
		}

		return dialogueManager.getSubstitutedText(entryValue.c_str());
	}

	UiTextureID getCastHandMirrorTexture(GameWorldUiState &state, int element, int frameIndex, UiTextureID sourceTextureID, Renderer &renderer)
	{
		DebugAssert((element >= 0) && (element < GameWorldUiState::CastHandElementCount));
		DebugAssert((frameIndex >= 0) && (frameIndex < GameWorldUiState::CastHandMaxFrames));

		const UiTextureID cachedTextureID = state.castHandMirrorTextureIDs[element][frameIndex];
		if (cachedTextureID >= 0)
		{
			return cachedTextureID;
		}

		const std::optional<Int2> dims = renderer.tryGetUiTextureDims(sourceTextureID);
		if (!dims.has_value() || (dims->x <= 0) || (dims->y <= 0))
		{
			return sourceTextureID;
		}

		const UiTextureID mirrorTextureID = renderer.createUiTexture(dims->x, dims->y);
		if (mirrorTextureID < 0)
		{
			return sourceTextureID;
		}

		LockedTexture sourceLocked = renderer.lockUiTexture(sourceTextureID);
		LockedTexture mirrorLocked = renderer.lockUiTexture(mirrorTextureID);
		if (!sourceLocked.isValid() || !mirrorLocked.isValid() || (sourceLocked.bytesPerTexel != 4) || (mirrorLocked.bytesPerTexel != 4))
		{
			if (sourceLocked.isValid())
			{
				renderer.unlockUiTexture(sourceTextureID);
			}

			if (mirrorLocked.isValid())
			{
				renderer.unlockUiTexture(mirrorTextureID);
			}

			renderer.freeUiTexture(mirrorTextureID);
			return sourceTextureID;
		}

		const Span2D<uint32_t> sourceTexels = sourceLocked.getTexels32();
		Span2D<uint32_t> mirrorTexels = mirrorLocked.getTexels32();
		for (int y = 0; y < dims->y; y++)
		{
			for (int x = 0; x < dims->x; x++)
			{
				mirrorTexels.set((dims->x - 1) - x, y, sourceTexels.get(x, y));
			}
		}

		renderer.unlockUiTexture(sourceTextureID);
		renderer.unlockUiTexture(mirrorTextureID);
		state.castHandMirrorTextureIDs[element][frameIndex] = mirrorTextureID;
		return mirrorTextureID;
	}
}

constexpr char ContextName_RepairNumber[] = "GameWorldRepairNumber";
constexpr char ContextName_Riddle[] = "GameWorldRiddle";
static std::function<void(int)> RepairNumberCallback;
static void BindRepairNumberListeners(Game &game);
static void ShowRepairNumberPrompt(const std::string &prompt, const std::function<void(int)> &onValue);
static CoordInt3 ActiveRiddleCoord;
static bool ActiveRiddleOpen = false;

void GameWorldUiInitInfo::init(const std::string &textPopUpMessage)
{
	this->textPopUpMessage = textPopUpMessage;
}

GameWorldUiState::GameWorldUiState()
{
	this->game = nullptr;
	this->contextInstID = -1;
	this->textPopUpContextInstID = -1;
	this->lootPopUpContextInstID = -1;
	this->campModalContextInstID = -1;
	this->campManualHoursModalContextInstID = -1;
	this->repairNumberContextInstID = -1;
	this->riddleContextInstID = -1;
	this->spellmakerContextInstID = -1;
	this->statusBarsTextureID = -1;
	this->playerHurtTextureID = -1;
	this->modernModeReticleTextureID = -1;
	this->currentHealth = 0.0;
	this->maxHealth = 0.0;
	this->currentStamina = 0.0;
	this->maxStamina = 0.0;
	this->currentSpellPoints = 0.0;
	this->maxSpellPoints = 0.0;
	this->interactionType = GameWorldInteractionType::Default;
	this->triggerTextRemainingSeconds = 0.0;
	this->actionTextRemainingSeconds = 0.0;
	this->effectTextRemainingSeconds = 0.0;
	this->playerHurtRemainingSeconds = 0.0;
	this->castHandElement = -1;
	this->castHandFrameCount = 0;
	this->castHandSeconds = 0.0;
	for (int element = 0; element < GameWorldUiState::CastHandElementCount; element++)
	{
		for (int frame = 0; frame < GameWorldUiState::CastHandMaxFrames; frame++)
		{
			this->castHandMirrorTextureIDs[element][frame] = -1;
		}
	}
}

void GameWorldUiState::init(Game &game)
{
	const Player &player = game.player;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;

	this->game = &game;

	this->statusBarsTextureID = GameWorldUiView::allocStatusBarsTexture(textureManager, renderer);

	const int keyTextureCount = GameWorldUiView::getKeyTextureCount(textureManager);
	this->keyTextureIDs.init(keyTextureCount);
	for (int i = 0; i < keyTextureCount; i++)
	{
		const UiTextureID keyTextureID = GameWorldUiView::allocKeyTexture(i, textureManager, renderer);
		this->keyTextureIDs.set(i, keyTextureID);
	}

	this->arrowCursorTextureIDs.init(GameWorldUiView::ArrowCursorRegionCount);
	for (int i = 0; i < GameWorldUiView::ArrowCursorRegionCount; i++)
	{
		const UiTextureID arrowTextureID = GameWorldUiView::allocArrowCursorTexture(i, textureManager, renderer);
		this->arrowCursorTextureIDs.set(i, arrowTextureID);
	}

	const Window &window = game.window;
	this->playerHurtTextureID = GameWorldUiView::allocPlayerHurtTexture(window.getSceneViewAspectRatio(), window.fullGameWindow, renderer);

	this->modernModeReticleTextureID = GameWorldUiView::allocModernModeReticleTexture(textureManager, renderer);

	const Int2 windowDims = window.getPixelDimensions();
	this->updateNativeCursorRegions(windowDims.x, windowDims.y);

	this->currentHealth = player.currentHealth;
	this->maxHealth = player.maxHealth;
	this->currentStamina = player.currentStamina;
	this->maxStamina = player.maxStamina;
	this->currentSpellPoints = player.currentSpellPoints;
	this->maxSpellPoints = player.maxSpellPoints;
	this->interactionType = GameWorldInteractionType::Default;
	this->dialogueStartPlayerEffectsState.clear();
}

void GameWorldUiState::freeTextures(Renderer &renderer)
{
	if (this->statusBarsTextureID >= 0)
	{
		renderer.freeUiTexture(this->statusBarsTextureID);
		this->statusBarsTextureID = -1;
	}

	if (this->keyTextureIDs.isValid())
	{
		for (const UiTextureID textureID : this->keyTextureIDs)
		{
			renderer.freeUiTexture(textureID);
		}

		this->keyTextureIDs.clear();
	}

	if (this->arrowCursorTextureIDs.isValid())
	{
		for (const UiTextureID textureID : this->arrowCursorTextureIDs)
		{
			renderer.freeUiTexture(textureID);
		}

		this->arrowCursorTextureIDs.clear();
	}

	if (this->playerHurtTextureID >= 0)
	{
		renderer.freeUiTexture(this->playerHurtTextureID);
		this->playerHurtTextureID = -1;
	}

	if (this->modernModeReticleTextureID >= 0)
	{
		renderer.freeUiTexture(this->modernModeReticleTextureID);
		this->modernModeReticleTextureID = -1;
	}

	for (int element = 0; element < GameWorldUiState::CastHandElementCount; element++)
	{
		for (int frame = 0; frame < GameWorldUiState::CastHandMaxFrames; frame++)
		{
			if (this->castHandMirrorTextureIDs[element][frame] >= 0)
			{
				renderer.freeUiTexture(this->castHandMirrorTextureIDs[element][frame]);
				this->castHandMirrorTextureIDs[element][frame] = -1;
			}
		}
	}
}

void GameWorldUiState::updateNativeCursorRegions(int windowWidth, int windowHeight)
{
	// @todo: maybe the classic rects should be converted to vector space then scaled by the ratio of aspect ratios?
	const double xScale = static_cast<double>(windowWidth) / ArenaRenderUtils::SCREEN_WIDTH_REAL;
	const double yScale = static_cast<double>(windowHeight) / ArenaRenderUtils::SCREEN_HEIGHT_REAL;

	for (int i = 0; i < static_cast<int>(std::size(this->nativeCursorRegions)); i++)
	{
		this->nativeCursorRegions[i] = GameWorldUiView::scaleClassicCursorRectToNative(i, xScale, yScale);
	}
}

void GameWorldUI::create(Game &game)
{
	GameWorldUiState &state = GameWorldUI::state;
	state.init(game);

	const GameState &gameState = game.gameState;
	const Options &options = game.options;
	UiManager &uiManager = game.uiManager;
	InputManager &inputManager = game.inputManager;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;

	const UiLibrary &uiLibrary = UiLibrary::getInstance();
	const UiContextDefinition &contextDef = uiLibrary.getDefinition(GameWorldUI::ContextName);
	state.contextInstID = uiManager.createContext(contextDef, inputManager, textureManager, renderer);

	UiContextInitInfo textPopUpContextInitInfo;
	textPopUpContextInitInfo.name = ContextName_TextPopUp;
	textPopUpContextInitInfo.drawOrder = 4;
	state.textPopUpContextInstID = uiManager.createContext(textPopUpContextInitInfo);
	uiManager.setContextEnabled(state.textPopUpContextInstID, false);

	UiContextInitInfo lootPopUpContextInitInfo;
	lootPopUpContextInitInfo.name = ContextName_LootPopUp;
	lootPopUpContextInitInfo.drawOrder = 2;
	state.lootPopUpContextInstID = uiManager.createContext(lootPopUpContextInitInfo);
	uiManager.setContextEnabled(state.lootPopUpContextInstID, false);

	UiContextInitInfo campModalContextInitInfo;
	campModalContextInitInfo.name = ContextName_CampModal;
	campModalContextInitInfo.drawOrder = 1;
	state.campModalContextInstID = uiManager.createContext(campModalContextInitInfo);
	uiManager.setContextEnabled(state.campModalContextInstID, false);

	UiContextInitInfo campManualHoursModalContextInitInfo;
	campManualHoursModalContextInitInfo.name = ContextName_CampManualHoursModal;
	campManualHoursModalContextInitInfo.drawOrder = 1;
	state.campManualHoursModalContextInstID = uiManager.createContext(campManualHoursModalContextInitInfo);
	uiManager.setContextEnabled(state.campManualHoursModalContextInstID, false);

	UiContextInitInfo repairNumberContextInitInfo;
	repairNumberContextInitInfo.name = ContextName_RepairNumber;
	repairNumberContextInitInfo.drawOrder = 3;
	state.repairNumberContextInstID = uiManager.createContext(repairNumberContextInitInfo);
	uiManager.setContextEnabled(state.repairNumberContextInstID, false);

	UiContextInitInfo riddleContextInitInfo;
	riddleContextInitInfo.name = ContextName_Riddle;
	riddleContextInitInfo.drawOrder = 3;
	state.riddleContextInstID = uiManager.createContext(riddleContextInitInfo);
	uiManager.setContextEnabled(state.riddleContextInstID, false);

	UiContextInitInfo conversationModalContextInitInfo;
	conversationModalContextInitInfo.name = ContextName_ConversationModal;
	conversationModalContextInitInfo.drawOrder = 2;
	state.conversationModalContextInstID = uiManager.createContext(conversationModalContextInitInfo);
	uiManager.setContextEnabled(state.conversationModalContextInstID, false);

	UiContextInitInfo shopkeeperBackgroundContextInitInfo;
	shopkeeperBackgroundContextInitInfo.name = ContextName_ShopkeeperBackground;
	shopkeeperBackgroundContextInitInfo.drawOrder = 1;
	state.shopkeeperBgContextInstID = uiManager.createContext(shopkeeperBackgroundContextInitInfo);
	uiManager.setContextEnabled(state.shopkeeperBgContextInstID, false);

	const bool isModernInterface = options.getGraphics_ModernInterface();
	const TextureAsset paletteTextureAsset = GameWorldUiView::getPaletteTextureAsset();

	UiElementInitInfo weaponAnimImageElementInitInfo;
	weaponAnimImageElementInitInfo.name = WeaponImageElementName;
	weaponAnimImageElementInitInfo.sizeType = isModernInterface ? UiTransformSizeType::Manual : UiTransformSizeType::Content;
	weaponAnimImageElementInitInfo.drawOrder = 0;
	UiContextInitInfo spellmakerContextInitInfo;
	spellmakerContextInitInfo.name = "GameWorldSpellmaker";
	spellmakerContextInitInfo.drawOrder = 3;
	state.spellmakerContextInstID = uiManager.createContext(spellmakerContextInitInfo);
	uiManager.setContextEnabled(state.spellmakerContextInstID, false);

	weaponAnimImageElementInitInfo.renderSpace = isModernInterface ? UiRenderSpace::Native : UiRenderSpace::Classic;

	const WeaponAnimationDefinition &dummyWeaponAnimDef = WeaponAnimationLibrary::getInstance().getDefinition(ArenaItemUtils::FistsWeaponID);
	const TextureAsset &dummyWeaponAnimFrameTextureAsset = dummyWeaponAnimDef.frames[0].textureAsset;
	const UiTextureID dummyWeaponAnimImageTextureID = uiManager.getOrAddTexture(dummyWeaponAnimFrameTextureAsset, paletteTextureAsset, textureManager, renderer);
	uiManager.createImage(weaponAnimImageElementInitInfo, dummyWeaponAnimImageTextureID, state.contextInstID, renderer);

	for (int i = 0; i < state.keyTextureIDs.getCount(); i++)
	{
		UiElementInitInfo keyImageElementInitInfo;
		keyImageElementInitInfo.name = GetKeyImageElementName(i);
		keyImageElementInitInfo.position = GameWorldUiView::getKeyPosition(i);
		keyImageElementInitInfo.drawOrder = 0;

		const UiTextureID keyImageTextureID = state.keyTextureIDs[i];
		uiManager.createImage(keyImageElementInitInfo, keyImageTextureID, state.contextInstID, renderer);
	}

	GameWorldUI::updateDoorKeys();

	UiElementInitInfo castHandLeftImageElementInitInfo = weaponAnimImageElementInitInfo;
	castHandLeftImageElementInitInfo.name = CastHandLeftImageElementName;
	castHandLeftImageElementInitInfo.drawOrder = 1;
	uiManager.createImage(castHandLeftImageElementInitInfo, dummyWeaponAnimImageTextureID, state.contextInstID, renderer);
	uiManager.setElementActive(uiManager.getElementByName(CastHandLeftImageElementName), false);

	UiElementInitInfo castHandRightImageElementInitInfo = weaponAnimImageElementInitInfo;
	castHandRightImageElementInitInfo.name = CastHandRightImageElementName;
	castHandRightImageElementInitInfo.drawOrder = 1;
	uiManager.createImage(castHandRightImageElementInitInfo, dummyWeaponAnimImageTextureID, state.contextInstID, renderer);
	uiManager.setElementActive(uiManager.getElementByName(CastHandRightImageElementName), false);

	UiElementInitInfo statusBarsImageElementInitInfo;
	statusBarsImageElementInitInfo.name = StatusBarsImageElementName;
	statusBarsImageElementInitInfo.position = GameWorldUiView::HealthBarRect.getBottomLeft();

	if (isModernInterface)
	{
		statusBarsImageElementInitInfo.position = GetStatusBarsModernModePosition(game.window);
	}

	statusBarsImageElementInitInfo.pivotType = GameWorldUiView::StatusBarPivotType;
	statusBarsImageElementInitInfo.drawOrder = 5;
	uiManager.createImage(statusBarsImageElementInitInfo, state.statusBarsTextureID, state.contextInstID, renderer);

	UiElementInitInfo modernModeReticleImageElementInitInfo;
	modernModeReticleImageElementInitInfo.name = ModernModeReticleImageElementName;
	modernModeReticleImageElementInitInfo.position = GameWorldUiView::getInterfaceCenter(game);
	modernModeReticleImageElementInitInfo.pivotType = UiPivotType::Middle;
	modernModeReticleImageElementInitInfo.drawOrder = 1;
	const UiElementInstanceID modernModeReticleImageElementInstID = uiManager.createImage(modernModeReticleImageElementInitInfo, state.modernModeReticleTextureID, state.contextInstID, renderer);

	UiElementInitInfo playerHurtImageElementInitInfo;
	playerHurtImageElementInitInfo.name = PlayerHurtImageElementName;
	playerHurtImageElementInitInfo.sizeType = UiTransformSizeType::Manual;
	playerHurtImageElementInitInfo.size = game.window.getSceneViewDimensions();
	playerHurtImageElementInitInfo.renderSpace = UiRenderSpace::Native;
	playerHurtImageElementInitInfo.drawOrder = 3;
	const UiElementInstanceID playerHurtImageElementInstID = uiManager.createImage(playerHurtImageElementInitInfo, state.playerHurtTextureID, state.contextInstID, renderer);
	uiManager.setElementActive(playerHurtImageElementInstID, false);

	const Player &player = game.player;
	const TextureAsset playerPortraitTextureAsset = GameWorldUiView::getPlayerPortraitTextureAsset(player.male, player.raceDefID, player.portraitID);
	const UiTextureID playerPortraitTextureID = uiManager.getOrAddTexture(playerPortraitTextureAsset, paletteTextureAsset, textureManager, renderer);
	const UiElementInstanceID playerPortraitImageElementInstID = uiManager.getElementByName(PlayerPortraitImageElementName);
	uiManager.setImageTexture(playerPortraitImageElementInstID, playerPortraitTextureID);

	const UiElementInstanceID playerNameTextBoxElementInstID = uiManager.getElementByName(PlayerNameTextBoxElementName);
	const std::string playerNameText = GameWorldUiModel::getPlayerNameText(game);
	uiManager.setTextBoxText(playerNameTextBoxElementInstID, playerNameText.c_str());

	const UiElementInstanceID triggerTextBoxElementInstID = uiManager.getElementByName(TriggerTextBoxElementName);
	const Int2 triggerTextBoxPosition = GameWorldUiView::getTriggerTextPosition(game, ArenaRenderUtils::SCENE_UI_HEIGHT);
	uiManager.setTransformPosition(triggerTextBoxElementInstID, triggerTextBoxPosition);

	const UiElementInstanceID actionTextBoxElementInstID = uiManager.getElementByName(ActionTextBoxElementName);
	const Int2 actionTextBoxPosition = GameWorldUiView::getActionTextPosition();
	uiManager.setTransformPosition(actionTextBoxElementInstID, actionTextBoxPosition);

	const UiElementInstanceID effectTextBoxElementInstID = uiManager.getElementByName(EffectTextBoxElementName);
	const Int2 effectTextBoxPosition = GameWorldUiView::getEffectTextPosition(game, ArenaRenderUtils::SCENE_UI_HEIGHT);
	uiManager.setTransformPosition(effectTextBoxElementInstID, effectTextBoxPosition);

	const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
	const bool isNoMagicIconVisible = !isModernInterface && !charClassDef.castsMagic;
	const UiElementInstanceID noMagicImageElementInstID = uiManager.getElementByName(NoMagicImageElementName);
	uiManager.setElementActive(noMagicImageElementInstID, isNoMagicIconVisible);

	if (isModernInterface)
	{
		const UiElementInstanceID interfaceImageElementInstID = uiManager.getElementByName(InterfaceImageElementName);
		uiManager.setElementActive(interfaceImageElementInstID, false);

		const UiElementInstanceID statusGradientImageElementInstID = uiManager.getElementByName(StatusGradientImageElementName);
		uiManager.setElementActive(statusGradientImageElementInstID, false);

		uiManager.setElementActive(playerPortraitImageElementInstID, false);
		uiManager.setElementActive(playerNameTextBoxElementInstID, false);

		for (const char *buttonElementName : ButtonElementNames)
		{
			const UiElementInstanceID buttonElementInstID = uiManager.getElementByName(buttonElementName);
			uiManager.setElementActive(buttonElementInstID, false);
		}

		uiManager.setElementActive(game.cursorImageElementInstID, false);

		GameWorldUiModel::setFreeLookActive(game, true);
	}
	else
	{
		uiManager.setElementActive(modernModeReticleImageElementInstID, false);
	}

	GameWorldUiView::updateStatusBarsTexture(state.statusBarsTextureID, game.player, renderer);

	const bool isCompassVisible = options.getMisc_ShowCompass() && !gameState.isCamping();
	GameWorldUI::setCompassVisible(isCompassVisible);

	const UiElementInstanceID boatImageElementInstID = uiManager.getElementByName(BoatImageElementName);
	uiManager.setElementActive(boatImageElementInstID, player.vehicleState.isInVehicle());

	uiManager.addMouseButtonChangedListener(GameWorldUI::onMouseButtonChanged, GameWorldUI::ContextName, inputManager);
	uiManager.addMouseButtonHeldListener(GameWorldUI::onMouseButtonHeld, GameWorldUI::ContextName, inputManager);
	uiManager.addWindowResizedListener(GameWorldUI::onWindowResized, GameWorldUI::ContextName, inputManager);

	game.shouldSimulateScene = true;
	game.shouldRenderScene = true;

	inputManager.setInputActionMapActive(InputActionMapName::GameWorld, true);

	if (!state.initInfo.textPopUpMessage.empty())
	{
		GameWorldUI::showTextPopUp(state.initInfo.textPopUpMessage.c_str(), GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment);
	}
}

void GameWorldUI::destroy()
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	InputManager &inputManager = game.inputManager;
	UiManager &uiManager = game.uiManager;
	DialogueManager &dialogueManager = game.dialogueManager;
	Renderer &renderer = game.renderer;

	if (state.contextInstID >= 0)
	{
		uiManager.freeContext(state.contextInstID, inputManager, renderer);
		state.contextInstID = -1;
	}

	if (state.textPopUpContextInstID >= 0)
	{
		uiManager.freeContext(state.textPopUpContextInstID, inputManager, renderer);
		state.textPopUpContextInstID = -1;
	}

	if (state.lootPopUpContextInstID >= 0)
	{
		uiManager.freeContext(state.lootPopUpContextInstID, inputManager, renderer);
		state.lootPopUpContextInstID = -1;
	}

	if (state.campModalContextInstID >= 0)
	{
		uiManager.freeContext(state.campModalContextInstID, inputManager, renderer);
		state.campModalContextInstID = -1;
	}

	if (state.campManualHoursModalContextInstID >= 0)
	{
		uiManager.freeContext(state.campManualHoursModalContextInstID, inputManager, renderer);
		state.campManualHoursModalContextInstID = -1;
	}

	RepairNumberCallback = nullptr;
	if (state.repairNumberContextInstID >= 0)
	{
		inputManager.setTextInputMode(false);
		uiManager.freeContext(state.repairNumberContextInstID, inputManager, renderer);
		state.repairNumberContextInstID = -1;
	}

	ActiveRiddleOpen = false;
	if (state.riddleContextInstID >= 0)
	{
		inputManager.setTextInputMode(false);
		uiManager.freeContext(state.riddleContextInstID, inputManager, renderer);
		state.riddleContextInstID = -1;
	}

	if (state.conversationModalContextInstID >= 0)
	{
		uiManager.freeContext(state.conversationModalContextInstID, inputManager, renderer);
		state.conversationModalContextInstID = -1;
	}

	if (state.shopkeeperBgContextInstID >= 0)
	{
		uiManager.freeContext(state.shopkeeperBgContextInstID, inputManager, renderer);
		state.shopkeeperBgContextInstID = -1;
	}

	state.freeTextures(renderer);
	state.initInfo.textPopUpMessage.clear();
	state.currentHealth = 0.0;
	state.maxHealth = 0.0;
	state.currentStamina = 0.0;
	state.maxStamina = 0.0;
	state.currentSpellPoints = 0.0;
	if (state.spellmakerContextInstID >= 0)
	{
		uiManager.freeContext(state.spellmakerContextInstID, inputManager, renderer);
		state.spellmakerContextInstID = -1;
	}

	state.maxSpellPoints = 0.0;
	state.playerHurtRemainingSeconds = 0.0;
	state.dialogueWhereIsDetailEntries.clear();

	dialogueManager.endDialogue();

	inputManager.setInputActionMapActive(InputActionMapName::GameWorld, false);

	const Options &options = game.options;
	if (options.getGraphics_ModernInterface())
	{
		uiManager.setElementActive(game.cursorImageElementInstID, true);
		GameWorldUiModel::setFreeLookActive(game, false);
	}

	game.shouldSimulateScene = false;
	game.shouldRenderScene = false;
}

void GameWorldUI::update(double dt)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	GameState &gameState = game.gameState;
	const Options &options = game.options;
	UiManager &uiManager = game.uiManager;
	TextureManager &textureManager = game.textureManager;
	const Window &window = game.window;
	Renderer &renderer = game.renderer;

	if (!game.inputManager.mouseButtonIsDown(SDL_BUTTON_LEFT))
	{
		SpellCast::releasePendingAimClick();
	}

	PresentStaffDreamRestMessage();
	if (game.shouldSimulateScene)
	{
		TickQuestFlats(game);
	}

	const bool isModernInterface = options.getGraphics_ModernInterface();
	const TextureAsset paletteTextureAsset = GameWorldUiView::getPaletteTextureAsset();

	// Compass
	const Player &player = game.player;
	const Double2 playerDirection = player.getGroundDirectionXZ();
	const Int2 compassSliderPosition = GameWorldUiView::getCompassSliderPosition(game, playerDirection);
	const UiElementInstanceID compassSliderImageElementInstID = uiManager.getElementByName(CompassSliderImageElementName);
	const UiElementInstanceID compassFrameImageElementInstID = uiManager.getElementByName(CompassFrameImageElementName);
	uiManager.setTransformPosition(compassSliderImageElementInstID, compassSliderPosition);

	const bool isCompassVisible = options.getMisc_ShowCompass() && !gameState.isCamping();
	GameWorldUI::setCompassVisible(isCompassVisible);

	// Weapon
	const UiElementInstanceID weaponImageElementInstID = uiManager.getElementByName(WeaponImageElementName);
	const bool isWeaponVisible = IsPlayerWeaponVisible(player);
	uiManager.setElementActive(weaponImageElementInstID, isWeaponVisible);
	if (isWeaponVisible)
	{
		const WeaponAnimationLibrary &weaponAnimLibrary = WeaponAnimationLibrary::getInstance();
		const WeaponAnimationDefinitionID weaponAnimDefID = player.getEquippedWeaponAnimationDefID();
		const WeaponAnimationDefinition &weaponAnimDef = weaponAnimLibrary.getDefinition(weaponAnimDefID);
		const WeaponAnimationInstance &weaponAnimInst = player.weaponAnimInst;
		const int weaponAnimFrameIndex = WeaponAnimationUtils::getFrameIndex(weaponAnimInst, weaponAnimDef);
		DebugAssertIndex(weaponAnimDef.frames, weaponAnimFrameIndex);
		const WeaponAnimationDefinitionFrame &weaponAnimFrame = weaponAnimDef.frames[weaponAnimFrameIndex];
		const UiTextureID weaponAnimTextureID = uiManager.getOrAddTexture(weaponAnimFrame.textureAsset, paletteTextureAsset, textureManager, renderer);
		const std::optional<Int2> weaponTextureDims = renderer.tryGetUiTextureDims(weaponAnimTextureID);
		DebugAssert(weaponTextureDims.has_value());

		Int2 weaponPosition;
		Int2 weaponSize;
		if (isModernInterface)
		{
			constexpr int classicViewHeight = ArenaRenderUtils::SCENE_VIEW_HEIGHT;
			const Int2 windowDims = window.getPixelDimensions();
			const Double2 windowDimsReal(
				static_cast<double>(windowDims.x),
				static_cast<double>(windowDims.y));
			const Double2 weaponOffsetPercents(
				static_cast<double>(weaponAnimFrame.xOffset) / ArenaRenderUtils::SCREEN_WIDTH_REAL,
				static_cast<double>(weaponAnimFrame.yOffset) / static_cast<double>(classicViewHeight));
			const Double2 weaponTextureScreenSizePercents(
				static_cast<double>(weaponTextureDims->x) / ArenaRenderUtils::SCREEN_WIDTH_REAL,
				static_cast<double>(weaponTextureDims->y) / static_cast<double>(classicViewHeight));

			weaponPosition = Int2(
				static_cast<int>(std::round(weaponOffsetPercents.x * windowDimsReal.x)),
				static_cast<int>(std::round(weaponOffsetPercents.y * windowDimsReal.y)));
			weaponSize = Int2(
				static_cast<int>(std::round(weaponTextureScreenSizePercents.x * windowDimsReal.x)),
				static_cast<int>(std::round(weaponTextureScreenSizePercents.y * windowDimsReal.y)));
		}
		else
		{
			weaponPosition = Int2(weaponAnimFrame.xOffset, weaponAnimFrame.yOffset);
			weaponSize = *weaponTextureDims;
		}

		uiManager.setTransformPosition(weaponImageElementInstID, weaponPosition);
		uiManager.setTransformSize(weaponImageElementInstID, weaponSize);
		uiManager.setImageTexture(weaponImageElementInstID, weaponAnimTextureID);
	}

	// Casting hands replace the weapon until the element's .CFA finishes (29CF:0A28).
	const UiElementInstanceID castHandLeftImageElementInstID = uiManager.getElementByName(CastHandLeftImageElementName);
	const UiElementInstanceID castHandRightImageElementInstID = uiManager.getElementByName(CastHandRightImageElementName);
	bool areCastHandsVisible = false;
	if ((state.castHandElement >= 0) && (state.castHandFrameCount > 0))
	{
		const int frameIndex = static_cast<int>(state.castHandSeconds * CastHandFramesPerSecond);
		if ((frameIndex >= state.castHandFrameCount) || (frameIndex >= GameWorldUiState::CastHandMaxFrames))
		{
			GameWorldUI::stopCastHands();
		}
		else
		{
			areCastHandsVisible = true;
			const char *castHandFilename = CastHandFilenames[state.castHandElement];
			const TextureAsset castHandTextureAsset(castHandFilename, frameIndex);
			const UiTextureID castHandTextureID = uiManager.getOrAddTexture(castHandTextureAsset, paletteTextureAsset, textureManager, renderer);
			if (castHandTextureID < 0)
			{
				GameWorldUI::stopCastHands();
				areCastHandsVisible = false;
			}
			else
			{
			const UiTextureID castHandMirrorTextureID = getCastHandMirrorTexture(state, state.castHandElement, frameIndex, castHandTextureID, renderer);
			const std::optional<TextureFileMetadataID> castHandMetadataID = textureManager.tryGetMetadataID(castHandFilename);
			Int2 castHandOffset = Int2::Zero;
			if (castHandMetadataID.has_value())
			{
				const TextureFileMetadata &castHandMetadata = textureManager.getMetadataHandle(*castHandMetadataID);
				if (castHandMetadata.hasOffsets())
				{
					castHandOffset = castHandMetadata.getOffset(frameIndex);
				}
			}

			const std::optional<Int2> castHandTextureDims = renderer.tryGetUiTextureDims(castHandTextureID);
			Int2 leftPosition = castHandOffset;
			Int2 rightPosition = Int2(CastHandMirrorX, castHandOffset.y);
			Int2 castHandSize = castHandTextureDims.value_or(Int2::Zero);
			if (isModernInterface && castHandTextureDims.has_value())
			{
				constexpr int classicViewHeight = ArenaRenderUtils::SCENE_VIEW_HEIGHT;
				const Int2 windowDims = window.getPixelDimensions();
				const Double2 windowDimsReal(static_cast<double>(windowDims.x), static_cast<double>(windowDims.y));
				const auto scalePoint = [windowDimsReal, classicViewHeight](Int2 classicPoint)
				{
					return Int2(
						static_cast<int>(std::round((static_cast<double>(classicPoint.x) / ArenaRenderUtils::SCREEN_WIDTH_REAL) * windowDimsReal.x)),
						static_cast<int>(std::round((static_cast<double>(classicPoint.y) / static_cast<double>(classicViewHeight)) * windowDimsReal.y)));
				};

				leftPosition = scalePoint(castHandOffset);
				rightPosition = scalePoint(Int2(CastHandMirrorX, castHandOffset.y));
				castHandSize = scalePoint(*castHandTextureDims);
			}

			uiManager.setTransformPosition(castHandLeftImageElementInstID, leftPosition);
			uiManager.setTransformSize(castHandLeftImageElementInstID, castHandSize);
			uiManager.setImageTexture(castHandLeftImageElementInstID, castHandTextureID);
			uiManager.setTransformPosition(castHandRightImageElementInstID, rightPosition);
			uiManager.setTransformSize(castHandRightImageElementInstID, castHandSize);
			uiManager.setImageTexture(castHandRightImageElementInstID, castHandMirrorTextureID);
			state.castHandSeconds += dt;
			}
		}
	}

	uiManager.setElementActive(castHandLeftImageElementInstID, areCastHandsVisible);
	uiManager.setElementActive(castHandRightImageElementInstID, areCastHandsVisible);
	uiManager.setElementActive(weaponImageElementInstID, isWeaponVisible && !areCastHandsVisible);

	// Boat
	const UiElementInstanceID boatImageElementInstID = uiManager.getElementByName(BoatImageElementName);
	uiManager.setElementActive(boatImageElementInstID, player.vehicleState.isInVehicle());

	if (isModernInterface)
	{
		constexpr int boatClassicTextureHeight = 78;
		constexpr int boatModernTextureExtraHeight = ArenaRenderUtils::SCENE_UI_HEIGHT / 4; // Original art doesn't look good stretched out.
		constexpr int boatModernTextureHeight = boatClassicTextureHeight + boatModernTextureExtraHeight;
		uiManager.setTransformPosition(boatImageElementInstID, Int2(ArenaRenderUtils::SCREEN_WIDTH / 2, ArenaRenderUtils::SCREEN_HEIGHT));
		uiManager.setTransformSize(boatImageElementInstID, Int2(ArenaRenderUtils::SCREEN_WIDTH, boatModernTextureHeight));
	}

	// Status bars
	if (isModernInterface)
	{
		const UiElementInstanceID statusBarsImageElementInstID = uiManager.getElementByName(StatusBarsImageElementName);
		const Int2 statusBarsModernModePosition = GetStatusBarsModernModePosition(game.window);
		uiManager.setTransformPosition(statusBarsImageElementInstID, statusBarsModernModePosition);
	}

	const int previousHealthBarHeight = GameWorldUiView::getStatusBarCurrentPixelHeight(state.currentHealth, state.maxHealth);
	const int previousStaminaBarHeight = GameWorldUiView::getStatusBarCurrentPixelHeight(state.currentStamina, state.maxStamina);
	const int previousSpellPointsBarHeight = GameWorldUiView::getStatusBarCurrentPixelHeight(state.currentSpellPoints, state.maxSpellPoints);
	const int currentHealthBarHeight = GameWorldUiView::getStatusBarCurrentPixelHeight(player.currentHealth, player.maxHealth);
	const int currentStaminaBarHeight = GameWorldUiView::getStatusBarCurrentPixelHeight(player.currentStamina, player.maxStamina);
	const int currentSpellPointsBarHeight = GameWorldUiView::getStatusBarCurrentPixelHeight(player.currentSpellPoints, player.maxSpellPoints);

	const bool isStatusBarsTextureDirty = (previousHealthBarHeight != currentHealthBarHeight) ||
		(previousStaminaBarHeight != currentStaminaBarHeight) ||
		(previousSpellPointsBarHeight != currentSpellPointsBarHeight);

	if (isStatusBarsTextureDirty)
	{
		state.currentHealth = player.currentHealth;
		state.maxHealth = player.maxHealth;
		state.currentStamina = player.currentStamina;
		state.maxStamina = player.maxStamina;
		state.currentSpellPoints = player.currentSpellPoints;
		state.maxSpellPoints = player.maxSpellPoints;
		GameWorldUiView::updateStatusBarsTexture(state.statusBarsTextureID, player, renderer);
	}

	// Trigger/action/effect text
	const bool isTriggerTextVisible = GameWorldUI::isTriggerTextVisible();
	const UiElementInstanceID triggerTextBoxElementInstID = uiManager.getElementByName(TriggerTextBoxElementName);
	uiManager.setElementActive(triggerTextBoxElementInstID, isTriggerTextVisible);

	const bool isActionTextVisible = GameWorldUI::isActionTextVisible();
	const UiElementInstanceID actionTextBoxElementInstID = uiManager.getElementByName(ActionTextBoxElementName);
	uiManager.setElementActive(actionTextBoxElementInstID, isActionTextVisible);

	const bool isEffectTextVisible = GameWorldUI::isEffectTextVisible();
	const UiElementInstanceID effectTextBoxElementInstID = uiManager.getElementByName(EffectTextBoxElementName);
	uiManager.setElementActive(effectTextBoxElementInstID, isEffectTextVisible);

	const bool isCampingHoursTextVisible = GameWorldUI::isCampingHoursTextVisible();
	const UiElementInstanceID campingHoursTextBoxElementInstID = uiManager.getElementByName(CampingHoursTextBoxElementName);
	uiManager.setElementActive(campingHoursTextBoxElementInstID, isCampingHoursTextVisible);

	if (!isModernInterface)
	{
		const PlayerStatusGradientType statusGradientType = GameWorldUiModel::getCurrentPlayerStatusGradientType(player);
		const TextureAsset statusGradientTextureAsset = GameWorldUiView::getStatusGradientTextureAsset(statusGradientType);
		const UiTextureID statusGradientTextureID = uiManager.getOrAddTexture(statusGradientTextureAsset, paletteTextureAsset, textureManager, renderer);
		const UiElementInstanceID statusGradientElementInstID = uiManager.getElementByName(StatusGradientImageElementName);
		uiManager.setImageTexture(statusGradientElementInstID, statusGradientTextureID);

		const InputManager &inputManager = game.inputManager;
		const Int2 cursorPosition = inputManager.getMousePosition();

		int arrowCursorRegionIndex = -1;
		for (int i = 0; i < GameWorldUiView::ArrowCursorRegionCount; i++)
		{
			const Rect &nativeCursorRegion = state.nativeCursorRegions[i];
			if (nativeCursorRegion.contains(cursorPosition))
			{
				arrowCursorRegionIndex = i;
				break;
			}
		}

		if (arrowCursorRegionIndex >= 0)
		{
			const UiTextureID cursorTextureID = state.arrowCursorTextureIDs[arrowCursorRegionIndex];

			Span<const UiPivotType> arrowCursorPivotTypes = GameWorldUiView::ArrowCursorPivotTypes;
			const UiPivotType cursorPivotType = arrowCursorPivotTypes[arrowCursorRegionIndex];
			game.setCursorOverride(UiCursorOverrideState(cursorTextureID, cursorPivotType));
		}
		else
		{
			game.setCursorOverride(std::nullopt);
		}
	}

	// Player hurt.
	const bool isPlayerHurtVisible = state.playerHurtRemainingSeconds > 0.0;
	const UiElementInstanceID playerHurtImageElementInstID = uiManager.getElementByName(PlayerHurtImageElementName);
	uiManager.setElementActive(playerHurtImageElementInstID, isPlayerHurtVisible);

	if (isPlayerHurtVisible)
	{
		state.playerHurtRemainingSeconds = std::max(state.playerHurtRemainingSeconds - dt, 0.0);
	}
}

void GameWorldUI::onScreenToWorldInteraction(Int2 windowPoint, bool isPrimaryInteraction)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	GameState &gameState = game.gameState;
	if (gameState.isCamping())
	{
		return;
	}

	const InputManager &inputManager = game.inputManager;
	const bool debugFadeVoxel = isPrimaryInteraction && inputManager.keyIsDown(SDL_SCANCODE_G);
	PlayerLogic::handleScreenToWorldInteraction(game, windowPoint, isPrimaryInteraction, debugFadeVoxel);
}

void GameWorldUI::updateDoorKeys()
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	const Player &player = game.player;
	UiManager &uiManager = game.uiManager;
	const Renderer &renderer = game.renderer;

	const Span<const int> keyInventory = player.keyInventory;
	for (int i = 0; i < state.keyTextureIDs.getCount(); i++)
	{
		const std::string keyImageElementName = GetKeyImageElementName(i);
		const UiElementInstanceID keyImageElementInstID = uiManager.getElementByName(keyImageElementName.c_str());

		const int keyID = keyInventory[i];
		const bool isKeyVisible = game.shouldSimulateScene && (keyID != ArenaItemUtils::InvalidDoorKeyID);
		uiManager.setElementActive(keyImageElementInstID, isKeyVisible);

		if (isKeyVisible)
		{
			const int keyTextureIndex = keyID % state.keyTextureIDs.getCount();
			const UiTextureID keyTextureID = state.keyTextureIDs[keyTextureIndex];
			const std::optional<Int2> keyDimensions = renderer.tryGetUiTextureDims(keyTextureID);
			DebugAssert(keyDimensions.has_value());

			uiManager.setTransformSize(keyImageElementInstID, *keyDimensions);
			uiManager.setImageTexture(keyImageElementInstID, keyTextureID);
		}
	}
}

void GameWorldUI::setCompassVisible(bool visible)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	const UiElementInstanceID compassSliderImageElementInstID = uiManager.getElementByName(CompassSliderImageElementName);
	const UiElementInstanceID compassFrameImageElementInstID = uiManager.getElementByName(CompassFrameImageElementName);
	uiManager.setElementActive(compassSliderImageElementInstID, visible);
	uiManager.setElementActive(compassFrameImageElementInstID, visible);
}

void GameWorldUI::setInteractionType(GameWorldInteractionType type)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();

	state.interactionType = type;

	switch (type)
	{
	case GameWorldInteractionType::Default:
	{
		GameWorldUI::setActionText("");
		state.actionTextRemainingSeconds = 0.0;
		break;
	}
	case GameWorldInteractionType::Thieving:
	{
		GameWorldUI::setActionText(exeData.thieving.thievingInteractionType.c_str());
		state.actionTextRemainingSeconds = Constants::Infinity;
		break;
	}
	default:
		DebugNotImplementedMsg(std::to_string(static_cast<int>(type)));
		break;
	}
}

void GameWorldUI::onPauseChanged(bool paused)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	const GameState &gameState = game.gameState;
	const Player &player = game.player;
	UiManager &uiManager = game.uiManager;
	const Options &options = game.options;
	const bool isModernInterface = options.getGraphics_ModernInterface();

	game.shouldSimulateScene = !paused;

	const bool isWeaponVisible = !paused && IsPlayerWeaponVisible(player);
	const UiElementInstanceID weaponImageElementInstID = uiManager.getElementByName(WeaponImageElementName);
	uiManager.setElementActive(weaponImageElementInstID, isWeaponVisible);

	const bool isCompassVisible = !paused && options.getMisc_ShowCompass() && !gameState.isCamping();
	GameWorldUI::setCompassVisible(isCompassVisible);

	GameWorldUI::updateDoorKeys();

	const bool isModernModeReticleVisible = !paused && isModernInterface;
	const UiElementInstanceID modernModeReticleImageElementInstID = uiManager.getElementByName(ModernModeReticleImageElementName);
	uiManager.setElementActive(modernModeReticleImageElementInstID, isModernModeReticleVisible);

	if (paused)
	{
		const UiElementInstanceID triggerTextBoxElementInstID = uiManager.getElementByName(TriggerTextBoxElementName);
		uiManager.setElementActive(triggerTextBoxElementInstID, false);

		const UiElementInstanceID actionTextBoxElementInstID = uiManager.getElementByName(ActionTextBoxElementName);
		uiManager.setElementActive(actionTextBoxElementInstID, false);

		const UiElementInstanceID effectTextBoxElementInstID = uiManager.getElementByName(EffectTextBoxElementName);
		uiManager.setElementActive(effectTextBoxElementInstID, false);

		game.setCursorOverride(std::nullopt);
	}

	if (isModernInterface)
	{
		uiManager.setElementActive(game.cursorImageElementInstID, paused);
		GameWorldUiModel::setFreeLookActive(game, !paused);
	}
}

namespace
{
	std::vector<std::string> PaginateWrappedText(const char *text, const FontDefinition &font, int maxPixelWidth, int maxLinesPerPage, bool preserveSingleNewlines)
	{
		const int safeMaxLines = std::max(maxLinesPerPage, 1);
		std::vector<std::string> pages;
		if (text == nullptr)
		{
			pages.emplace_back(" ");
			return pages;
		}

		// Split on '&' (original Arena TEMPLATE.DAT page break marker).
		std::vector<std::string> sections;
		std::string currentSection;
		for (const char *p = text; *p != '\0'; ++p)
		{
			if (*p == '&')
			{
				if (!currentSection.empty())
				{
					sections.emplace_back(std::move(currentSection));
					currentSection.clear();
				}
			}
			else
			{
				currentSection.push_back(*p);
			}
		}
		if (!currentSection.empty())
		{
			sections.emplace_back(std::move(currentSection));
		}

		auto emitSectionPages = [&pages, &font, maxPixelWidth, safeMaxLines, preserveSingleNewlines](const std::string &section)
		{
			std::vector<std::string> lines;
			auto wrapSegment = [&lines, &font, maxPixelWidth](const std::string &segment)
			{
				std::string currentLine;
				std::string word;
				auto flushWord = [&lines, &currentLine, &word, &font, maxPixelWidth]()
				{
					if (word.empty())
					{
						return;
					}

					const std::string candidate = currentLine.empty() ? word : (currentLine + " " + word);
					if (currentLine.empty() || (TextRenderUtils::getLinePixelWidth(candidate, font) <= maxPixelWidth))
					{
						currentLine = candidate;
					}
					else
					{
						lines.emplace_back(std::move(currentLine));
						currentLine = word;
					}
					word.clear();
				};

				for (const char c : segment)
				{
					if ((c == ' ') || (c == '\t') || (c == '\r') || (c == '\n'))
					{
						flushWord();
					}
					else
					{
						word.push_back(c);
					}
				}
				flushWord();

				if (!currentLine.empty())
				{
					lines.emplace_back(std::move(currentLine));
				}
			};

			if (preserveSingleNewlines)
			{
				size_t start = 0;
				while (start <= section.size())
				{
					size_t end = section.find_first_of("\r\n", start);
					if (end == std::string::npos)
					{
						end = section.size();
					}

					const std::string rawLine = section.substr(start, end - start);
					if (rawLine.empty())
					{
						if (!lines.empty() && !lines.back().empty())
						{
							lines.emplace_back();
						}
					}
					else
					{
						wrapSegment(rawLine);
					}

					if (end >= section.size())
					{
						break;
					}
					if ((section[end] == '\r') && (end + 1 < section.size()) && (section[end + 1] == '\n'))
					{
						start = end + 2;
					}
					else
					{
						start = end + 1;
					}
				}
			}
			else
			{
				// Reflow paragraphs cleanly while preserving blank-line paragraph breaks.
				std::string paragraph;
				size_t i = 0;
				while (i < section.size())
				{
					if ((section[i] == '\r') || (section[i] == '\n'))
					{
						int newlineCount = 0;
						while ((i < section.size()) && ((section[i] == '\r') || (section[i] == '\n')))
						{
							if ((section[i] == '\r') && (i + 1 < section.size()) && (section[i + 1] == '\n'))
							{
								i += 2;
							}
							else
							{
								i += 1;
							}
							newlineCount++;
						}

						if (newlineCount >= 2)
						{
							wrapSegment(paragraph);
							paragraph.clear();
							if (!lines.empty() && !lines.back().empty())
							{
								lines.emplace_back();
							}
						}
						else
						{
							paragraph.push_back(' ');
						}
					}
					else
					{
						paragraph.push_back(section[i]);
						i++;
					}
				}
				wrapSegment(paragraph);
			}

			while (!lines.empty() && lines.back().empty())
			{
				lines.pop_back();
			}

			for (size_t offset = 0; offset < lines.size();)
			{
				while ((offset < lines.size()) && lines[offset].empty())
				{
					offset++;
				}
				if (offset >= lines.size())
				{
					break;
				}

				std::string pageText;
				int lineCount = 0;
				while ((offset < lines.size()) && (lineCount < safeMaxLines))
				{
					if (lineCount > 0)
					{
						pageText.push_back('\n');
					}
					pageText += lines[offset];
					offset++;
					lineCount++;
				}

				while (!pageText.empty() && (pageText.back() == '\n'))
				{
					pageText.pop_back();
				}

				if (!pageText.empty())
				{
					pages.emplace_back(std::move(pageText));
				}
			}
		};

		for (const std::string &section : sections)
		{
			emitSectionPages(section);
		}

		if (pages.empty())
		{
			pages.emplace_back(" ");
		}

		return pages;
	}

	void ShowTextPopUpSinglePage(std::string text, std::string fontName, TextAlignment alignment, GameWorldPopUpClosedCallback callback)
	{
		GameWorldUiState &state = GameWorldUI::state;
		Game &game = *state.game;
		InputManager &inputManager = game.inputManager;
		UiManager &uiManager = game.uiManager;
		TextureManager &textureManager = game.textureManager;
		Renderer &renderer = game.renderer;
		uiManager.clearContextElements(state.textPopUpContextInstID, inputManager, renderer);

		UiElementInitInfo textPopUpTextBoxElementInitInfo;
		textPopUpTextBoxElementInitInfo.name = "GameWorldTextPopUpTextBox";
		textPopUpTextBoxElementInitInfo.position = GameWorldUiView::getStatusPopUpTextCenterPoint(game);
		textPopUpTextBoxElementInitInfo.pivotType = UiPivotType::Middle;
		textPopUpTextBoxElementInitInfo.drawOrder = 1;

		UiTextBoxInitInfo textPopUpTextBoxInitInfo;
		textPopUpTextBoxInitInfo.text = text;
		textPopUpTextBoxInitInfo.fontName = fontName;
		textPopUpTextBoxInitInfo.defaultColor = GameWorldUiView::StatusPopUpTextColor;
		textPopUpTextBoxInitInfo.alignment = alignment;
		textPopUpTextBoxInitInfo.lineSpacing = GameWorldUiView::StatusPopUpTextLineSpacing;
		const UiElementInstanceID textPopUpTextBoxElementInstID = uiManager.createTextBox(textPopUpTextBoxElementInitInfo, textPopUpTextBoxInitInfo, state.textPopUpContextInstID, renderer);
		const Rect textPopUpTextBoxRect = uiManager.getTransformGlobalRect(textPopUpTextBoxElementInstID);

		UiElementInitInfo textPopUpImageElementInitInfo;
		textPopUpImageElementInitInfo.name = "GameWorldTextPopUpImage";
		textPopUpImageElementInitInfo.position = GameWorldUiView::getStatusPopUpTextCenterPoint(game);
		textPopUpImageElementInitInfo.pivotType = UiPivotType::Middle;
		textPopUpImageElementInitInfo.drawOrder = 0;

		const int textPopUpImageTextureWidth = GameWorldUiView::getStatusPopUpTextureWidth(textPopUpTextBoxRect.width);
		const int textPopUpImageTextureHeight = GameWorldUiView::getStatusPopUpTextureHeight(textPopUpTextBoxRect.height);
		const UiTextureID textPopUpImageTextureID = uiManager.getOrAddTexture(GameWorldUiView::StatusPopUpTexturePatternType, textPopUpImageTextureWidth, textPopUpImageTextureHeight, textureManager, renderer);
		uiManager.createImage(textPopUpImageElementInitInfo, textPopUpImageTextureID, state.textPopUpContextInstID, renderer);

		UiElementInitInfo textPopUpBackButtonElementInitInfo;
		textPopUpBackButtonElementInitInfo.name = "GameWorldTextPopUpBackButton";
		textPopUpBackButtonElementInitInfo.sizeType = UiTransformSizeType::Manual;
		textPopUpBackButtonElementInitInfo.size = Int2(ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT);
		textPopUpBackButtonElementInitInfo.drawOrder = 2;

		auto popUpButtonCallback = [callback](MouseButtonType)
		{
			callback();
		};

		UiButtonInitInfo textPopUpBackButtonInitInfo;
		textPopUpBackButtonInitInfo.mouseButtonFlags = CommonUiView::PopUpMouseButtonTypeFlags;
		textPopUpBackButtonInitInfo.callback = popUpButtonCallback;
		uiManager.createButton(textPopUpBackButtonElementInitInfo, textPopUpBackButtonInitInfo, state.textPopUpContextInstID);

		auto inputActionCallback = [popUpButtonCallback](const InputActionCallbackValues &values)
		{
			if (values.performed)
			{
				popUpButtonCallback(MouseButtonType::Left);
			}
		};

		uiManager.addInputActionListener(InputActionName::Back, inputActionCallback, ContextName_TextPopUp, inputManager);
		uiManager.setContextEnabled(state.textPopUpContextInstID, true);

		GameWorldUI::onPauseChanged(true);
	}

	void ShowTextPopUpPaged(std::vector<std::string> pages, size_t pageIndex, std::string fontName, TextAlignment alignment, GameWorldPopUpClosedCallback callback)
	{
		if (pages.empty() || (pageIndex >= pages.size()))
		{
			callback();
			return;
		}

		std::string pageText = pages[pageIndex];
		const bool hasNextPage = (pageIndex + 1) < pages.size();
		if (pages.size() > 1)
		{
			pageText += "\n(" + std::to_string(pageIndex + 1) + "/" + std::to_string(pages.size()) + ")";
		}

		if (hasNextPage)
		{
			auto nextCallback = [pages = std::move(pages), nextIndex = pageIndex + 1, fontName, alignment, callback]() mutable
			{
				ShowTextPopUpPaged(std::move(pages), nextIndex, fontName, alignment, callback);
			};
			ShowTextPopUpSinglePage(std::move(pageText), std::move(fontName), alignment, std::move(nextCallback));
		}
		else
		{
			ShowTextPopUpSinglePage(std::move(pageText), std::move(fontName), alignment, std::move(callback));
		}
	}
}

void GameWorldUI::showTextPopUp(const char *str, const std::string &fontName, TextAlignment alignment, const GameWorldPopUpClosedCallback &callback)
{
	if ((GameWorldUI::state.game == nullptr) || (GameWorldUI::state.textPopUpContextInstID < 0))
	{
		if (str != nullptr)
		{
			GameWorldUI::state.initInfo.textPopUpMessage = str;
		}
		return;
	}

	const FontLibrary &fontLibrary = FontLibrary::getInstance();
	int fontDefIndex = -1;
	if ((str != nullptr) && fontLibrary.tryGetDefinitionIndex(fontName.c_str(), &fontDefIndex))
	{
		const FontDefinition &fontDef = fontLibrary.getDefinition(fontDefIndex);
		constexpr int maxPopUpWidth = 280;
		const int lineStep = std::max(fontDef.characterHeight + GameWorldUiView::StatusPopUpTextLineSpacing, 1);
		const int maxPopUpLines = std::max(1, 114 / lineStep);

		const std::string textStr(str);
		const bool hasPageBreak = textStr.find('&') != std::string::npos;
		bool needsPagination = hasPageBreak;
		if (!needsPagination)
		{
			int lineCount = 0;
			size_t start = 0;
			while (start <= textStr.size())
			{
				size_t end = textStr.find('\n', start);
				if (end == std::string::npos)
				{
					end = textStr.size();
				}

				const std::string line = textStr.substr(start, end - start);
				lineCount++;
				if ((lineCount > maxPopUpLines) || (TextRenderUtils::getLinePixelWidth(line, fontDef) > maxPopUpWidth))
				{
					needsPagination = true;
					break;
				}

				if (end >= textStr.size())
				{
					break;
				}
				start = end + 1;
			}
		}

		if (needsPagination)
		{
			const int pagedMaxLines = std::max(1, maxPopUpLines - 1); // Leave 1 line for "(1/N)" indicator.
			std::vector<std::string> pages = PaginateWrappedText(str, fontDef, maxPopUpWidth, pagedMaxLines, true);
			if (pages.size() > 1)
			{
				ShowTextPopUpPaged(std::move(pages), 0, fontName, alignment, callback);
				return;
			}
			else if (!pages.empty())
			{
				ShowTextPopUpSinglePage(std::move(pages[0]), fontName, alignment, callback);
				return;
			}
		}
	}

	ShowTextPopUpSinglePage((str != nullptr) ? std::string(str) : std::string(), fontName, alignment, callback);
}

void GameWorldUI::showTextPopUp(const char *str, const std::string &fontName, TextAlignment alignment)
{
	auto callback = []()
	{
		GameWorldUiState &state = GameWorldUI::state;
		Game &game = *state.game;
		GameWorldUiController::onPopUpSelected(game);
	};

	GameWorldUI::showTextPopUp(str, fontName, alignment, callback);
}

static bool CanPlayerCarryItem(const Player &player, ItemDefinitionID defID, int stackAmount)
{
	// 1194:4D99 (loot_window.rs): max carry weight is 2 * current Strength.
	const ItemDefinition &def = ItemLibrary::getInstance().getDefinition(defID);
	if (def.type == ItemType::Gold)
	{
		return true;
	}

	const double addedWeight = def.getWeight() * static_cast<double>(std::max(stackAmount, 1));
	if (addedWeight <= 0.0)
	{
		return true;
	}

	const double maxWeight = static_cast<double>(ArenaPlayerUtils::calculateMaxWeight(player.getAttributeCurrent(0)));
	return (player.inventory.getWeight() + addedWeight) <= maxWeight;
}

void GameWorldUI::showLootPopUp(ItemInventory &itemInventory, const GameWorldPopUpClosedCallback &callback)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	InputManager &inputManager = game.inputManager;
	UiManager &uiManager = game.uiManager;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;
	uiManager.clearContextElements(state.lootPopUpContextInstID, inputManager, renderer);

	UiElementInitInfo lootPopUpImageElementInitInfo;
	lootPopUpImageElementInitInfo.name = "GameWorldLootPopUpImage";
	lootPopUpImageElementInitInfo.position = Int2(56, 10);

	const TextureAsset lootPopUpTextureAsset = GameWorldUiView::getContainerInventoryTextureAsset();
	const TextureAsset lootPopUpPaletteTextureAsset = GameWorldUiView::getPaletteTextureAsset();
	const UiTextureID lootPopUpTextureID = uiManager.getOrAddTexture(lootPopUpTextureAsset, lootPopUpPaletteTextureAsset, textureManager, renderer);
	uiManager.createImage(lootPopUpImageElementInitInfo, lootPopUpTextureID, state.lootPopUpContextInstID, renderer);

	UiElementInitInfo lootPopUpListBoxElementInitInfo;
	lootPopUpListBoxElementInitInfo.name = "GameWorldLootPopUpListBox";
	lootPopUpListBoxElementInitInfo.position = Int2(85, 34);
	lootPopUpListBoxElementInitInfo.drawOrder = 1;

	const UiListBoxInitInfo lootPopUpListBoxInitInfo = GameWorldUiView::getLootListBoxProperties();
	const UiElementInstanceID listBoxElementInstID = uiManager.createListBox(lootPopUpListBoxElementInitInfo, lootPopUpListBoxInitInfo, state.lootPopUpContextInstID, renderer);

	UiElementInitInfo lootPopUpListBoxUpButtonElementInitInfo;
	lootPopUpListBoxUpButtonElementInitInfo.name = "GameWorldLootPopUpListBoxUpButton";
	lootPopUpListBoxUpButtonElementInitInfo.position = Int2(65, 19);
	lootPopUpListBoxUpButtonElementInitInfo.sizeType = UiTransformSizeType::Manual;
	lootPopUpListBoxUpButtonElementInitInfo.size = Int2(9, 9);

	UiButtonInitInfo lootPopUpListBoxUpButtonInitInfo;
	lootPopUpListBoxUpButtonInitInfo.callback = [&uiManager, listBoxElementInstID](MouseButtonType) { uiManager.scrollListBoxUp(listBoxElementInstID); };
	uiManager.createButton(lootPopUpListBoxUpButtonElementInitInfo, lootPopUpListBoxUpButtonInitInfo, state.lootPopUpContextInstID);

	UiElementInitInfo lootPopUpListBoxDownButtonElementInitInfo;
	lootPopUpListBoxDownButtonElementInitInfo.name = "GameWorldLootPopUpListBoxDownButton";
	lootPopUpListBoxDownButtonElementInitInfo.position = Int2(65, 92);
	lootPopUpListBoxDownButtonElementInitInfo.sizeType = UiTransformSizeType::Manual;
	lootPopUpListBoxDownButtonElementInitInfo.size = Int2(9, 9);

	UiButtonInitInfo lootPopUpListBoxDownButtonInitInfo;
	lootPopUpListBoxDownButtonInitInfo.callback = [&uiManager, listBoxElementInstID](MouseButtonType) { uiManager.scrollListBoxDown(listBoxElementInstID); };
	uiManager.createButton(lootPopUpListBoxDownButtonElementInitInfo, lootPopUpListBoxDownButtonInitInfo, state.lootPopUpContextInstID);

	UiElementInitInfo lootPopUpBackButtonElementInitInfo;
	lootPopUpBackButtonElementInitInfo.name = "GameWorldLootPopUpBackButton";
	lootPopUpBackButtonElementInitInfo.sizeType = UiTransformSizeType::Manual;
	lootPopUpBackButtonElementInitInfo.size = Int2(ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT);

	auto lootPopUpBackButtonCallback = [&state, callback](MouseButtonType)
	{
		callback();
		GameWorldUI::onPauseChanged(false);
	};

	UiButtonInitInfo lootPopUpBackButtonInitInfo;
	lootPopUpBackButtonInitInfo.mouseButtonFlags = MouseButtonTypeFlags(MouseButtonType::Right);
	lootPopUpBackButtonInitInfo.callback = lootPopUpBackButtonCallback;
	uiManager.createButton(lootPopUpBackButtonElementInitInfo, lootPopUpBackButtonInitInfo, state.lootPopUpContextInstID);

	auto lootPopUpBackInputActionCallback = [lootPopUpBackButtonCallback](const InputActionCallbackValues &values)
	{
		if (values.performed)
		{
			lootPopUpBackButtonCallback(MouseButtonType::Right);
		}
	};

	uiManager.addInputActionListener(InputActionName::Back, lootPopUpBackInputActionCallback, ContextName_LootPopUp, inputManager);

	auto lootPopUpMouseWheelScrollChangedCallback = [&uiManager, listBoxElementInstID](Game &game, MouseWheelScrollType type, Int2 position)
	{
		if (type == MouseWheelScrollType::Down)
		{
			uiManager.scrollListBoxDown(listBoxElementInstID);
		}
		else if (type == MouseWheelScrollType::Up)
		{
			uiManager.scrollListBoxUp(listBoxElementInstID);
		}
	};

	uiManager.addMouseScrollChangedListener(lootPopUpMouseWheelScrollChangedCallback, ContextName_LootPopUp, inputManager);

	for (int i = 0; i < itemInventory.getTotalSlotCount(); i++)
	{
		const ItemInstance &itemInst = itemInventory.getSlot(i);
		if (!itemInst.isValid())
		{
			continue;
		}

		const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
		const ItemDefinition &itemDef = itemLibrary.getDefinition(itemInst.defID);
		std::string itemDisplayName = GetLootItemDisplayNameWithQty(itemDef, itemInst.stackAmount, itemInst.identified);
		const int lootInventorySlotIndex = i;

		auto listBoxItemCallback = [&game, &itemInventory, &uiManager, &itemLibrary, listBoxElementInstID, lootPopUpBackButtonCallback, lootInventorySlotIndex](MouseButtonType)
		{
			ItemInstance &selectedItemInst = itemInventory.getSlot(lootInventorySlotIndex);
			const ItemDefinitionID selectedItemDefID = selectedItemInst.defID;
			DebugAssert(selectedItemDefID >= 0);
			const ItemDefinition &selectedItemDef = itemLibrary.getDefinition(selectedItemDefID);

			Player &player = game.player;
			if (selectedItemDef.type == ItemType::Gold)
			{
				player.gold += selectedItemInst.stackAmount;
			}
			else
			{
				if (!CanPlayerCarryItem(player, selectedItemDefID, selectedItemInst.stackAmount))
				{
					GameWorldUI::setActionText("You are carrying too much weight!");
					return;
				}

				// 2433:0981 copies the corpse slot, including the unidentified bit and the worn condition.
				ItemInventory &playerInventory = player.inventory;
				const bool wasIdentified = selectedItemInst.identified;
				const uint16_t condition = selectedItemInst.condition;
				const uint16_t maxCondition = selectedItemInst.maxCondition;
				const int charges = selectedItemInst.charges;
				const int slot = playerInventory.insert(selectedItemDefID, selectedItemInst.stackAmount, wasIdentified);
				if (slot >= 0)
				{
					ItemInstance &placed = playerInventory.getSlot(slot);
					if (maxCondition != 0)
					{
						placed.condition = condition;
						placed.maxCondition = maxCondition;
					}

					if (charges >= 0)
					{
						placed.charges = charges;
					}
				}
			}

			selectedItemInst.defID = -1;

			if (itemInventory.getOccupiedSlotCount() == 0)
			{
				lootPopUpBackButtonCallback(MouseButtonType::Right);
			}

			// The list box item index is the # of remaining filled slots in the loot inventory up to this slot index.
			const int listBoxItemIndex = itemInventory.getValidSlotCountBeforeIndex(lootInventorySlotIndex);
			uiManager.eraseListBoxItem(listBoxElementInstID, listBoxItemIndex);
		};

		UiListBoxItem listBoxItem;
		listBoxItem.init(itemDisplayName, std::nullopt, listBoxItemCallback);
		uiManager.insertBackListBoxItem(listBoxElementInstID, std::move(listBoxItem));
	}

	// @todo sword cursor

	uiManager.setContextEnabled(state.lootPopUpContextInstID, true);

	GameWorldUI::onPauseChanged(true);
}

static void FinishRepairNumber(int value)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	game.inputManager.setTextInputMode(false);
	if (state.repairNumberContextInstID >= 0)
	{
		game.uiManager.setContextEnabled(state.repairNumberContextInstID, false);
	}

	const std::function<void(int)> callback = std::move(RepairNumberCallback);
	RepairNumberCallback = nullptr;
	if (callback)
	{
		callback(value);
	}
}

static void SetRepairNumberDisplay()
{
	GameWorldUiState &state = GameWorldUI::state;
	const UiElementInstanceID inputElementInstID = state.game->uiManager.getElementByName("GameWorldRepairNumberInput");
	if (inputElementInstID < 0)
	{
		return;
	}

	const std::string shown = state.repairNumberInputText.empty() ? std::string("_") : state.repairNumberInputText;
	state.game->uiManager.setTextBoxText(inputElementInstID, shown.c_str());
}

static void BindRepairNumberListeners(Game &game)
{
	UiManager &uiManager = game.uiManager;
	InputManager &inputManager = game.inputManager;
	constexpr char inputElementName[] = "GameWorldRepairNumberInput";

	auto backCallback = [](const InputActionCallbackValues &values)
	{
		if (values.performed)
		{
			FinishRepairNumber(-1);
		}
	};

	auto acceptCallback = [](const InputActionCallbackValues &values)
	{
		if (!values.performed)
		{
			return;
		}

		const std::string &text = GameWorldUI::state.repairNumberInputText;
		if (text.empty())
		{
			FinishRepairNumber(0);
			return;
		}

		int value = 0;
		for (const char c : text)
		{
			if ((c < '0') || (c > '9'))
			{
				return;
			}

			value = (value * 10) + (c - '0');
			if (value > 65535)
			{
				return;
			}
		}

		FinishRepairNumber(value);
	};

	auto textCallback = [](const std::string_view text)
	{
		GameWorldUiState &state = GameWorldUI::state;
		std::string &inputText = state.repairNumberInputText;
		auto isDigit = [](char c)
		{
			return (c >= '0') && (c <= '9');
		};

		if (TextEntry::append(inputText, text, isDigit, 5))
		{
			SetRepairNumberDisplay();
		}
	};

	auto backspaceCallback = [](const InputActionCallbackValues &values)
	{
		if (!values.performed)
		{
			return;
		}

		GameWorldUiState &state = GameWorldUI::state;
		std::string &inputText = state.repairNumberInputText;
		if (TextEntry::backspace(inputText))
		{
			SetRepairNumberDisplay();
		}
	};

	uiManager.addInputActionListener(InputActionName::Back, backCallback, ContextName_RepairNumber, inputManager);
	uiManager.addInputActionListener(InputActionName::Accept, acceptCallback, ContextName_RepairNumber, inputManager);
	uiManager.addTextInputListener(textCallback, ContextName_RepairNumber, inputManager);
	uiManager.addInputActionListener(InputActionName::Backspace, backspaceCallback, ContextName_RepairNumber, inputManager);
}

static void ShowRepairNumberPrompt(const std::string &prompt, const std::function<void(int)> &onValue)
{
	RepairNumberCallback = onValue;
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	InputManager &inputManager = game.inputManager;
	UiManager &uiManager = game.uiManager;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;
	uiManager.clearContextElements(state.repairNumberContextInstID, inputManager, renderer);
	state.repairNumberInputText.clear();

	const std::string wrapped = String::distributeNewlines(prompt, 42);
	const int centerX = ArenaRenderUtils::SCREEN_WIDTH / 2;
	const int centerY = ArenaRenderUtils::SCREEN_HEIGHT / 2;

	UiElementInitInfo promptElementInitInfo;
	promptElementInitInfo.name = "GameWorldRepairNumberPrompt";
	promptElementInitInfo.position = Int2(centerX, centerY - 16);
	promptElementInitInfo.pivotType = UiPivotType::Middle;
	promptElementInitInfo.drawOrder = 1;

	UiTextBoxInitInfo promptInitInfo;
	promptInitInfo.text = wrapped;
	promptInitInfo.fontName = ArenaFontName::Teeny;
	promptInitInfo.alignment = TextAlignment::MiddleCenter;
	promptInitInfo.defaultColor = Color(231, 215, 0);
	const UiElementInstanceID promptElementInstID = uiManager.createTextBox(promptElementInitInfo, promptInitInfo, state.repairNumberContextInstID, renderer);
	const Rect promptRect = uiManager.getTransformGlobalRect(promptElementInstID);

	UiElementInitInfo inputElementInitInfo;
	inputElementInitInfo.name = "GameWorldRepairNumberInput";
	inputElementInitInfo.position = Int2(centerX, promptRect.getBottom() + 4);
	inputElementInitInfo.pivotType = UiPivotType::Top;
	inputElementInitInfo.drawOrder = 2;

	UiTextBoxInitInfo inputInitInfo;
	inputInitInfo.worstCaseText = "00000";
	inputInitInfo.fontName = ArenaFontName::Arena;
	inputInitInfo.alignment = TextAlignment::MiddleCenter;
	inputInitInfo.defaultColor = promptInitInfo.defaultColor;
	const UiElementInstanceID inputElementInstID = uiManager.createTextBox(inputElementInitInfo, inputInitInfo, state.repairNumberContextInstID, renderer);
	const Rect inputRect = uiManager.getTransformGlobalRect(inputElementInstID);

	const int panelLeft = std::min(promptRect.getLeft(), inputRect.getLeft()) - 12;
	const int panelTop = promptRect.getTop() - 8;
	const int panelRight = std::max(promptRect.getRight(), inputRect.getRight()) + 12;
	const int panelBottom = inputRect.getBottom() + 8;

	UiElementInitInfo imageElementInitInfo;
	imageElementInitInfo.name = "GameWorldRepairNumberImage";
	imageElementInitInfo.position = Int2(panelLeft, panelTop);
	imageElementInitInfo.pivotType = UiPivotType::TopLeft;
	imageElementInitInfo.drawOrder = 0;
	const UiTextureID imageTextureID = uiManager.getOrAddTexture(UiTexturePatternType::Dark, std::max(panelRight - panelLeft, 32), std::max(panelBottom - panelTop, 16), textureManager, renderer);
	uiManager.createImage(imageElementInitInfo, imageTextureID, state.repairNumberContextInstID, renderer);

	UiElementInitInfo backElementInitInfo;
	backElementInitInfo.name = "GameWorldRepairNumberBack";
	backElementInitInfo.sizeType = UiTransformSizeType::Manual;
	backElementInitInfo.size = Int2(ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT);
	backElementInitInfo.drawOrder = 0;

	UiButtonInitInfo backInitInfo;
	backInitInfo.mouseButtonFlags = MouseButtonTypeFlags(MouseButtonType::Right);
	backInitInfo.callback = [](MouseButtonType)
	{
		FinishRepairNumber(-1);
	};
	uiManager.createButton(backElementInitInfo, backInitInfo, state.repairNumberContextInstID);

	uiManager.setContextEnabled(state.repairNumberContextInstID, true);
	BindRepairNumberListeners(game);
	SetRepairNumberDisplay();
	inputManager.setTextInputMode(true);
	GameWorldUI::onPauseChanged(true);
}

static std::string CleanRiddleText(const std::string &raw)
{
	std::string out;
	out.reserve(raw.size());
	for (const char c : raw)
	{
		if (c != '\r')
		{
			out.push_back(c);
		}
	}

	while (!out.empty() && ((out.back() == '\n') || (out.back() == ' ')))
	{
		out.pop_back();
	}

	return out;
}

static bool RiddleAnswerEquals(const std::string &typed, const std::string &expectedRaw)
{
	const std::string expected = CleanRiddleText(expectedRaw);
	if (typed.size() != expected.size())
	{
		return false;
	}

	auto toUpperAscii = [](unsigned char c) -> unsigned char
	{
		return ((c >= 'a') && (c <= 'z')) ? static_cast<unsigned char>(c - 0x20) : c;
	};

	for (size_t i = 0; i < typed.size(); i++)
	{
		if (toUpperAscii(static_cast<unsigned char>(typed[i])) != toUpperAscii(static_cast<unsigned char>(expected[i])))
		{
			return false;
		}
	}

	return true;
}

static void ClearRiddleWallToAir(VoxelChunk &chunk, const VoxelInt3 &voxel)
{
	chunk.setShapeDefID(voxel.x, voxel.y, voxel.z, VoxelChunk::AIR_SHAPE_DEF_ID);
	chunk.setTextureDefID(voxel.x, voxel.y, voxel.z, VoxelChunk::AIR_TEXTURE_DEF_ID);
	chunk.setShadingDefID(voxel.x, voxel.y, voxel.z, VoxelChunk::AIR_SHADING_DEF_ID);
	chunk.setTraitsDefID(voxel.x, voxel.y, voxel.z, VoxelChunk::AIR_TRAITS_DEF_ID);

	auto tryErase = [&voxel](auto &map)
	{
		const auto iter = map.find(voxel);
		if (iter != map.end())
		{
			map.erase(iter);
		}
	};

	tryErase(chunk.transitionDefIndices);
	tryErase(chunk.triggerDefIndices);
	tryErase(chunk.lockDefIndices);
	tryErase(chunk.buildingNameIndices);
	tryErase(chunk.doorDefIndices);
	tryErase(chunk.chasmDefIndices);

	chunk.setFaceActivationDirty(voxel.x, voxel.y, voxel.z);
	const VoxelInt3 adjacentVoxels[] =
	{
		VoxelUtils::getVoxelWithOffset(voxel, VoxelInt3::UnitX),
		VoxelUtils::getVoxelWithOffset(voxel, -VoxelInt3::UnitX),
		VoxelUtils::getVoxelWithOffset(voxel, VoxelInt3::UnitY),
		VoxelUtils::getVoxelWithOffset(voxel, -VoxelInt3::UnitY),
		VoxelUtils::getVoxelWithOffset(voxel, VoxelInt3::UnitZ),
		VoxelUtils::getVoxelWithOffset(voxel, -VoxelInt3::UnitZ)
	};

	for (const VoxelInt3 &adj : adjacentVoxels)
	{
		if (chunk.isValidVoxel(adj.x, adj.y, adj.z))
		{
			chunk.setFaceActivationDirty(adj.x, adj.y, adj.z);
		}
	}
}

static void SetRiddleInputDisplay()
{
	GameWorldUiState &state = GameWorldUI::state;
	const UiElementInstanceID inputElementInstID = state.game->uiManager.getElementByName("GameWorldRiddleInput");
	if (inputElementInstID < 0)
	{
		return;
	}

	const std::string shown = state.riddleInputText.empty() ? std::string("_") : (state.riddleInputText + "_");
	state.game->uiManager.setTextBoxText(inputElementInstID, shown.c_str());
}

static void CloseRiddlePrompt(bool resumeWorld)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	ActiveRiddleOpen = false;
	game.inputManager.setTextInputMode(false);
	if (state.riddleContextInstID >= 0)
	{
		game.uiManager.setContextEnabled(state.riddleContextInstID, false);
	}

	if (resumeWorld)
	{
		GameWorldUI::onPauseChanged(false);
	}
}

static void SubmitRiddleAnswer()
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	const CoordInt3 riddleCoord = ActiveRiddleCoord;
	const std::string typedAnswer = state.riddleInputText;

	VoxelChunkManager &voxelChunkManager = game.sceneManager.voxelChunkManager;
	VoxelChunk *riddleChunk = voxelChunkManager.findChunkAtPosition(riddleCoord.chunk);
	if (riddleChunk == nullptr)
	{
		CloseRiddlePrompt(true);
		return;
	}

	VoxelTriggerDefID triggerDefID;
	if (!riddleChunk->tryGetTriggerDefID(riddleCoord.voxel.x, riddleCoord.voxel.y, riddleCoord.voxel.z, &triggerDefID))
	{
		CloseRiddlePrompt(true);
		return;
	}

	const VoxelTriggerDefinition &triggerDef = riddleChunk->triggerDefs[triggerDefID];
	if (!triggerDef.hasRiddleDef())
	{
		CloseRiddlePrompt(true);
		return;
	}

	const VoxelTriggerRiddleDefinition &riddleDef = triggerDef.riddle;
	bool isRight = false;
	for (const std::string &answer : riddleDef.answers)
	{
		if (RiddleAnswerEquals(typedAnswer, answer))
		{
			isRight = true;
			break;
		}
	}

	const int targetLockLevel = isRight ? riddleDef.rightLockLevel : riddleDef.wrongLockLevel;
	const std::string responseText = CleanRiddleText(isRight ? riddleDef.correct : riddleDef.wrong);

	// 292B:05A2: open every LOCK entry matching the right/wrong trigger number.
	const double ceilingScale = game.gameState.getActiveCeilingScale();
	bool playedSound = false;
	for (int chunkIndex = 0; chunkIndex < voxelChunkManager.getChunkCount(); chunkIndex++)
	{
		VoxelChunk &chunk = voxelChunkManager.getChunkAtIndex(chunkIndex);
		std::vector<VoxelInt3> matchedVoxels;
		for (const auto &pair : chunk.lockDefIndices)
		{
			const VoxelLockDefID lockDefID = pair.second;
			if ((lockDefID >= 0) && (lockDefID < static_cast<int>(chunk.lockDefs.size())) &&
				(chunk.lockDefs[lockDefID].lockLevel == targetLockLevel))
			{
				matchedVoxels.emplace_back(pair.first);
			}
		}

		for (const VoxelInt3 &v : matchedVoxels)
		{
			VoxelDoorDefID doorDefID;
			if (chunk.tryGetDoorDefID(v.x, v.y, v.z, &doorDefID))
			{
				int existingTriggerInstIndex;
				if (!chunk.tryGetTriggerInstIndex(v.x, v.y, v.z, &existingTriggerInstIndex))
				{
					VoxelTriggerInstance unlockInst;
					unlockInst.init(v.x, v.y, v.z);
					chunk.triggerInsts.emplace_back(std::move(unlockInst));
				}

				int existingDoorAnimIndex;
				if (!chunk.tryGetDoorAnimInstIndex(v.x, v.y, v.z, &existingDoorAnimIndex))
				{
					VoxelDoorAnimationInstance openAnim;
					openAnim.initOpening(v.x, v.y, v.z, ArenaVoxelUtils::DOOR_ANIM_SPEED);
					chunk.doorAnimInsts.emplace_back(std::move(openAnim));
				}

				chunk.lockDefIndices.erase(v);
				game.gameState.recordActiveLevelUnlockedLock(CoordInt3(chunk.position, v));

				if (!playedSound)
				{
					const VoxelDoorDefinition &doorDef = chunk.doorDefs[doorDefID];
					const CoordDouble3 soundCoord(chunk.position, VoxelUtils::getVoxelCenter(v, ceilingScale));
					game.audioManager.playSoundOneShot(doorDef.openSoundDef.soundFilename, VoxelUtils::coordToWorldPoint(soundCoord));
					playedSound = true;
				}
			}
			else
			{
				ClearRiddleWallToAir(chunk, v);
				game.gameState.recordActiveLevelClearedWall(CoordInt3(chunk.position, v));

				if (!playedSound)
				{
					const std::string soundFilename = !chunk.doorDefs.empty() ? chunk.doorDefs[0].openSoundDef.soundFilename : std::string(ArenaSoundName::Lock);
					const CoordDouble3 soundCoord(chunk.position, VoxelUtils::getVoxelCenter(v, ceilingScale));
					game.audioManager.playSoundOneShot(soundFilename, VoxelUtils::coordToWorldPoint(soundCoord));
					playedSound = true;
				}
			}
		}
	}

	if (isRight)
	{
		int existingTriggerInstIndex;
		if (!riddleChunk->tryGetTriggerInstIndex(riddleCoord.voxel.x, riddleCoord.voxel.y, riddleCoord.voxel.z, &existingTriggerInstIndex))
		{
			VoxelTriggerInstance solvedInst;
			solvedInst.init(riddleCoord.voxel.x, riddleCoord.voxel.y, riddleCoord.voxel.z);
			riddleChunk->triggerInsts.emplace_back(std::move(solvedInst));
		}
		game.gameState.recordActiveLevelTrigger(riddleCoord);
	}

	if (!responseText.empty())
	{
		CloseRiddlePrompt(false);
		const std::string wrappedResponse = String::distributeNewlines(responseText, 50);
		GameWorldUI::showTextPopUp(wrappedResponse.c_str(), ArenaFontName::Teeny, TextAlignment::MiddleCenter);
	}
	else
	{
		CloseRiddlePrompt(true);
	}
}

void GameWorldUI::showRiddlePrompt(const CoordInt3 &riddleCoord)
{
	GameWorldUiState &state = GameWorldUI::state;
	if ((state.game == nullptr) || ActiveRiddleOpen)
	{
		return;
	}

	Game &game = *state.game;
	VoxelChunkManager &voxelChunkManager = game.sceneManager.voxelChunkManager;
	VoxelChunk *riddleChunk = voxelChunkManager.findChunkAtPosition(riddleCoord.chunk);
	if (riddleChunk == nullptr)
	{
		return;
	}

	VoxelTriggerDefID triggerDefID;
	if (!riddleChunk->tryGetTriggerDefID(riddleCoord.voxel.x, riddleCoord.voxel.y, riddleCoord.voxel.z, &triggerDefID))
	{
		return;
	}

	const VoxelTriggerDefinition &triggerDef = riddleChunk->triggerDefs[triggerDefID];
	if (!triggerDef.hasRiddleDef())
	{
		return;
	}

	int existingTriggerInstIndex;
	if (riddleChunk->tryGetTriggerInstIndex(riddleCoord.voxel.x, riddleCoord.voxel.y, riddleCoord.voxel.z, &existingTriggerInstIndex))
	{
		return;
	}

	ActiveRiddleCoord = riddleCoord;
	ActiveRiddleOpen = true;
	state.riddleInputText.clear();

	InputManager &inputManager = game.inputManager;
	UiManager &uiManager = game.uiManager;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;
	uiManager.clearContextElements(state.riddleContextInstID, inputManager, renderer);

	const std::string cleanPrompt = CleanRiddleText(triggerDef.riddle.riddle);
	const std::string wrappedPrompt = String::distributeNewlines(cleanPrompt, 52);
	const int centerX = ArenaRenderUtils::SCREEN_WIDTH / 2;
	const int centerY = (ArenaRenderUtils::SCREEN_HEIGHT / 2) - 10;

	UiElementInitInfo promptElementInitInfo;
	promptElementInitInfo.name = "GameWorldRiddlePrompt";
	promptElementInitInfo.position = Int2(centerX, centerY - 12);
	promptElementInitInfo.pivotType = UiPivotType::Middle;
	promptElementInitInfo.drawOrder = 1;

	UiTextBoxInitInfo promptInitInfo;
	promptInitInfo.text = wrappedPrompt;
	promptInitInfo.fontName = ArenaFontName::Teeny;
	promptInitInfo.alignment = TextAlignment::MiddleCenter;
	promptInitInfo.defaultColor = Color(231, 215, 0);
	const UiElementInstanceID promptElementInstID = uiManager.createTextBox(promptElementInitInfo, promptInitInfo, state.riddleContextInstID, renderer);
	const Rect promptRect = uiManager.getTransformGlobalRect(promptElementInstID);

	UiElementInitInfo inputElementInitInfo;
	inputElementInitInfo.name = "GameWorldRiddleInput";
	inputElementInitInfo.position = Int2(centerX, promptRect.getBottom() + 6);
	inputElementInitInfo.pivotType = UiPivotType::Top;
	inputElementInitInfo.drawOrder = 2;

	UiTextBoxInitInfo inputInitInfo;
	inputInitInfo.worstCaseText = TextRenderUtils::makeWorstCaseText(27);
	inputInitInfo.fontName = ArenaFontName::Arena;
	inputInitInfo.alignment = TextAlignment::MiddleCenter;
	inputInitInfo.defaultColor = Color(255, 255, 255);
	const UiElementInstanceID inputElementInstID = uiManager.createTextBox(inputElementInitInfo, inputInitInfo, state.riddleContextInstID, renderer);
	const Rect inputRect = uiManager.getTransformGlobalRect(inputElementInstID);

	const int panelLeft = std::max(std::min(promptRect.getLeft(), inputRect.getLeft()) - 10, 4);
	const int panelTop = std::max(promptRect.getTop() - 8, 4);
	const int panelRight = std::min(std::max(promptRect.getRight(), inputRect.getRight()) + 10, ArenaRenderUtils::SCREEN_WIDTH - 4);
	const int panelBottom = std::min(inputRect.getBottom() + 8, ArenaRenderUtils::SCREEN_HEIGHT - 4);

	UiElementInitInfo imageElementInitInfo;
	imageElementInitInfo.name = "GameWorldRiddleImage";
	imageElementInitInfo.position = Int2(panelLeft, panelTop);
	imageElementInitInfo.pivotType = UiPivotType::TopLeft;
	imageElementInitInfo.drawOrder = 0;
	const UiTextureID imageTextureID = uiManager.getOrAddTexture(UiTexturePatternType::Dark,
		std::max(panelRight - panelLeft, 48), std::max(panelBottom - panelTop, 24), textureManager, renderer);
	uiManager.createImage(imageElementInitInfo, imageTextureID, state.riddleContextInstID, renderer);

	UiElementInitInfo backElementInitInfo;
	backElementInitInfo.name = "GameWorldRiddleBack";
	backElementInitInfo.sizeType = UiTransformSizeType::Manual;
	backElementInitInfo.size = Int2(ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT);
	backElementInitInfo.drawOrder = 0;

	UiButtonInitInfo backInitInfo;
	backInitInfo.mouseButtonFlags = MouseButtonTypeFlags(MouseButtonType::Right);
	backInitInfo.callback = [](MouseButtonType)
	{
		CloseRiddlePrompt(true);
	};
	uiManager.createButton(backElementInitInfo, backInitInfo, state.riddleContextInstID);

	auto backCallback = [](const InputActionCallbackValues &values)
	{
		if (values.performed)
		{
			CloseRiddlePrompt(true);
		}
	};

	auto acceptCallback = [](const InputActionCallbackValues &values)
	{
		if (values.performed)
		{
			SubmitRiddleAnswer();
		}
	};

	auto textCallback = [](const std::string_view text)
	{
		GameWorldUiState &uiState = GameWorldUI::state;
		auto isRiddleChar = [](char c)
		{
			const unsigned char uc = static_cast<unsigned char>(c);
			return (uc >= 0x20) && (uc <= 0x7E);
		};

		// 292B:05A2: TYPED holds up to 1Ah (26) characters.
		if (TextEntry::append(uiState.riddleInputText, text, isRiddleChar, 26))
		{
			SetRiddleInputDisplay();
		}
	};

	auto backspaceCallback = [](const InputActionCallbackValues &values)
	{
		if (values.performed && TextEntry::backspace(GameWorldUI::state.riddleInputText))
		{
			SetRiddleInputDisplay();
		}
	};

	uiManager.addInputActionListener(InputActionName::Back, backCallback, ContextName_Riddle, inputManager);
	uiManager.addInputActionListener(InputActionName::Accept, acceptCallback, ContextName_Riddle, inputManager);
	uiManager.addTextInputListener(textCallback, ContextName_Riddle, inputManager);
	uiManager.addInputActionListener(InputActionName::Backspace, backspaceCallback, ContextName_Riddle, inputManager);

	uiManager.setContextEnabled(state.riddleContextInstID, true);
	SetRiddleInputDisplay();
	inputManager.setTextInputMode(true);
	GameWorldUI::onPauseChanged(true);
}

namespace
{
	struct ChoiceListEntry
	{
		std::string text;
		std::function<void()> onSelected;
	};

	std::string GetStandardSpellName(const ArenaTypes::SpellData &spell)
	{
		const auto end = std::find(spell.name.begin(), spell.name.end(), '\0');
		return std::string(spell.name.begin(), end);
	}

	bool IsSpellNameLess(const std::string &a, const std::string &b)
	{
		const size_t count = std::min(a.size(), b.size());
		for (size_t i = 0; i < count; i++)
		{
			const int left = std::tolower(static_cast<unsigned char>(a[i]));
			const int right = std::tolower(static_cast<unsigned char>(b[i]));
			if (left != right)
			{
				return left < right;
			}
		}

		return a.size() < b.size();
	}

	std::function<void()> ChoiceListOnCancel;

	void CloseChoiceList()
	{
		ChoiceListOnCancel = nullptr;
		Game &game = *GameWorldUI::state.game;
		GameWorldUiController::onPopUpSelected(game);
	}

	void CancelChoiceList()
	{
		const std::function<void()> cancel = std::move(ChoiceListOnCancel);
		Game &game = *GameWorldUI::state.game;
		GameWorldUiController::onPopUpSelected(game);
		if (cancel)
		{
			cancel();
		}
	}

	void ShowChoiceListPopUpPage(std::string title, std::vector<ChoiceListEntry> entries, std::function<void()> onCancel, int pageIndex)
	{
		ChoiceListOnCancel = onCancel;
		GameWorldUiState &state = GameWorldUI::state;
		Game &game = *state.game;
		InputManager &inputManager = game.inputManager;
		UiManager &uiManager = game.uiManager;
		TextureManager &textureManager = game.textureManager;
		Renderer &renderer = game.renderer;
		uiManager.clearContextElements(state.lootPopUpContextInstID, inputManager, renderer);

		constexpr int panelX = 16;
		constexpr int panelWidth = 288;
		constexpr int panelPad = 8;
		constexpr int maxPanelBottom = 144;

		const FontLibrary &fontLibrary = FontLibrary::getInstance();
		int titleFontIndex = -1;
		if (!fontLibrary.tryGetDefinitionIndex(ArenaFontName::A, &titleFontIndex))
		{
			DebugLogError("Couldn't get choice list title font.");
			return;
		}

		constexpr const char *fontName = ArenaFontName::Teeny;
		int fontDefIndex = -1;
		if (!fontLibrary.tryGetDefinitionIndex(fontName, &fontDefIndex))
		{
			DebugLogError("Couldn't get choice list font.");
			return;
		}

		const FontDefinition &titleFont = fontLibrary.getDefinition(titleFontIndex);
		const FontDefinition &fontDef = fontLibrary.getDefinition(fontDefIndex);
		const int titleWidth = panelWidth - (panelPad * 2);
		const int entryCount = static_cast<int>(entries.size());
		const int lineHeight = std::max(fontDef.characterHeight, 1);
		const int titleLineHeight = std::max(titleFont.characterHeight, 1);

		const int minVisibleEntries = std::max(1, std::min(entryCount, 3));
		const int minListReserve = (minVisibleEntries * lineHeight) + ((entryCount > minVisibleEntries) ? 16 : 8) + 6;
		const int singlePageMaxLines = std::max(1, (maxPanelBottom - 22 - panelPad - minListReserve) / titleLineHeight);
		std::vector<std::string> titlePages = PaginateWrappedText(title.c_str(), titleFont, titleWidth, singlePageMaxLines, false);

		const bool hasTitlePages = titlePages.size() > 1;
		constexpr int navBarHeight = 12;
		if (hasTitlePages)
		{
			const int pagedMaxLines = std::max(1, (maxPanelBottom - 6 - panelPad - navBarHeight - minListReserve) / titleLineHeight);
			titlePages = PaginateWrappedText(title.c_str(), titleFont, titleWidth, pagedMaxLines, false);
		}

		const int pageCount = static_cast<int>(titlePages.size());
		const int clampedPageIndex = std::clamp(pageIndex, 0, std::max(pageCount - 1, 0));
		const bool showPageNav = pageCount > 1;
		const int panelY = showPageNav ? 6 : 22;

		UiElementInitInfo titleElementInitInfo;
		titleElementInitInfo.name = "GameWorldChoiceListTitle";
		titleElementInitInfo.position = showPageNav ? Int2(panelX + panelPad, panelY + panelPad) : Int2(panelX + (panelWidth / 2), panelY + panelPad);
		titleElementInitInfo.pivotType = showPageNav ? UiPivotType::TopLeft : UiPivotType::Top;
		titleElementInitInfo.drawOrder = 2;

		UiTextBoxInitInfo titleInitInfo;
		titleInitInfo.text = titlePages[clampedPageIndex];
		titleInitInfo.fontName = ArenaFontName::A;
		titleInitInfo.alignment = showPageNav ? TextAlignment::TopLeft : TextAlignment::MiddleCenter;
		titleInitInfo.defaultColor = Color(90, 24, 8);
		const UiElementInstanceID titleElementInstID = uiManager.createTextBox(titleElementInitInfo, titleInitInfo, state.lootPopUpContextInstID, renderer);
		const Rect titleRect = uiManager.getTransformGlobalRect(titleElementInstID);

		int listTop = titleRect.getBottom() + 6;
		if (showPageNav)
		{
			const int navY = titleRect.getBottom() + 3;

			auto makePageNavButton = [&uiManager, &renderer, title, entries, onCancel](const char *name, const char *label, Int2 position, int targetPage)
			{
				UiElementInitInfo textElementInitInfo;
				textElementInitInfo.name = name;
				textElementInitInfo.position = position;
				textElementInitInfo.drawOrder = 2;

				UiTextBoxInitInfo textInitInfo;
				textInitInfo.text = label;
				textInitInfo.fontName = ArenaFontName::Teeny;
				textInitInfo.defaultColor = Color(120, 28, 8);
				textInitInfo.alignment = TextAlignment::TopLeft;
				const UiElementInstanceID textElementInstID = uiManager.createTextBox(textElementInitInfo, textInitInfo, GameWorldUI::state.lootPopUpContextInstID, renderer);
				const Rect textRect = uiManager.getTransformGlobalRect(textElementInstID);

				UiElementInitInfo buttonElementInitInfo;
				buttonElementInitInfo.name = std::string(name) + "Button";
				buttonElementInitInfo.position = textRect.getTopLeft();
				buttonElementInitInfo.sizeType = UiTransformSizeType::Manual;
				buttonElementInitInfo.size = Int2(std::max(textRect.width + 6, 36), std::max(textRect.height + 4, 10));
				buttonElementInitInfo.drawOrder = 3;

				UiButtonInitInfo buttonInitInfo;
				buttonInitInfo.callback = [title, entries, onCancel, targetPage](MouseButtonType)
				{
					ShowChoiceListPopUpPage(title, entries, onCancel, targetPage);
				};
				uiManager.createButton(buttonElementInitInfo, buttonInitInfo, GameWorldUI::state.lootPopUpContextInstID);
			};

			if (clampedPageIndex > 0)
			{
				makePageNavButton("GameWorldChoiceListTitlePrev", "< Prev", Int2(panelX + panelPad, navY), clampedPageIndex - 1);
			}

			UiElementInitInfo pageLabelElementInitInfo;
			pageLabelElementInitInfo.name = "GameWorldChoiceListTitlePageLabel";
			pageLabelElementInitInfo.position = Int2(panelX + (panelWidth / 2), navY);
			pageLabelElementInitInfo.pivotType = UiPivotType::Top;
			pageLabelElementInitInfo.drawOrder = 2;

			UiTextBoxInitInfo pageLabelInitInfo;
			pageLabelInitInfo.text = "Page " + std::to_string(clampedPageIndex + 1) + "/" + std::to_string(pageCount);
			pageLabelInitInfo.fontName = ArenaFontName::Teeny;
			pageLabelInitInfo.defaultColor = Color(90, 24, 8);
			pageLabelInitInfo.alignment = TextAlignment::MiddleCenter;
			uiManager.createTextBox(pageLabelElementInitInfo, pageLabelInitInfo, state.lootPopUpContextInstID, renderer);

			if ((clampedPageIndex + 1) < pageCount)
			{
				makePageNavButton("GameWorldChoiceListTitleNext", "Next >", Int2(panelX + panelWidth - panelPad - 36, navY), clampedPageIndex + 1);

				// Clicking the text itself also advances to the next page.
				UiElementInitInfo titleClickButtonElementInitInfo;
				titleClickButtonElementInitInfo.name = "GameWorldChoiceListTitleNextAreaButton";
				titleClickButtonElementInitInfo.position = Int2(panelX + panelPad, panelY + panelPad);
				titleClickButtonElementInitInfo.sizeType = UiTransformSizeType::Manual;
				titleClickButtonElementInitInfo.size = Int2(titleWidth, std::max(titleRect.height, 10));
				titleClickButtonElementInitInfo.drawOrder = 3;

				UiButtonInitInfo titleClickButtonInitInfo;
				titleClickButtonInitInfo.callback = [title, entries, onCancel, nextPage = clampedPageIndex + 1](MouseButtonType)
				{
					ShowChoiceListPopUpPage(title, entries, onCancel, nextPage);
				};
				uiManager.createButton(titleClickButtonElementInitInfo, titleClickButtonInitInfo, state.lootPopUpContextInstID);
			}

			listTop = navY + navBarHeight;
		}

		const int roomNoScroll = std::max(lineHeight, maxPanelBottom - listTop - 8);
		int visibleEntryCount = std::max(1, std::min(entryCount, roomNoScroll / lineHeight));
		const bool needsScroll = entryCount > visibleEntryCount;
		if (needsScroll)
		{
			const int roomWithScroll = std::max(lineHeight, maxPanelBottom - listTop - 16);
			visibleEntryCount = std::max(1, std::min(entryCount, roomWithScroll / lineHeight));
		}

		const int listHeight = visibleEntryCount * lineHeight;
		const int panelBottom = std::min(maxPanelBottom, listTop + listHeight + (needsScroll ? 16 : 8));
		const int panelHeight = std::max(panelBottom - panelY, titleRect.getBottom() - panelY + panelPad);

		UiElementInitInfo panelElementInitInfo;
		panelElementInitInfo.name = "GameWorldChoiceListPanel";
		panelElementInitInfo.position = Int2(panelX, panelY);
		panelElementInitInfo.sizeType = UiTransformSizeType::Manual;
		panelElementInitInfo.size = Int2(panelWidth, panelHeight);
		const UiTextureID panelTextureID = uiManager.getOrAddTexture(UiTexturePatternType::Parchment, panelWidth, panelHeight, textureManager, renderer);
		uiManager.createImage(panelElementInitInfo, panelTextureID, state.lootPopUpContextInstID, renderer);

		UiListBoxInitInfo listBoxInitInfo;
		listBoxInitInfo.textureWidth = titleWidth;
		listBoxInitInfo.textureHeight = listHeight;
		listBoxInitInfo.fontName = fontName;
		listBoxInitInfo.defaultTextColor = Color(48, 16, 4);
		listBoxInitInfo.highlightedTextColor = Color(120, 28, 8);
		listBoxInitInfo.isHighlightEnabled = false;

		UiElementInitInfo listBoxElementInitInfo;
		listBoxElementInitInfo.name = "GameWorldChoiceListBox";
		listBoxElementInitInfo.position = Int2(panelX + panelPad, listTop);
		listBoxElementInitInfo.drawOrder = 1;
		const UiElementInstanceID listBoxElementInstID = uiManager.createListBox(listBoxElementInitInfo, listBoxInitInfo, state.lootPopUpContextInstID, renderer);

		for (const ChoiceListEntry &entry : entries)
		{
			UiListBoxItem listBoxItem;
			listBoxItem.init(entry.text, std::nullopt, [onSelected = entry.onSelected](MouseButtonType)
			{
				onSelected();
			});
			uiManager.insertBackListBoxItem(listBoxElementInstID, std::move(listBoxItem));
		}

		auto makeScrollButton = [&uiManager, &renderer, listBoxElementInstID](const char *name, const char *label, Int2 position, bool scrollUp)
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
			const UiElementInstanceID textElementInstID = uiManager.createTextBox(textElementInitInfo, textInitInfo, GameWorldUI::state.lootPopUpContextInstID, renderer);
			const Rect textRect = uiManager.getTransformGlobalRect(textElementInstID);

			UiElementInitInfo buttonElementInitInfo;
			buttonElementInitInfo.name = std::string(name) + "Button";
			buttonElementInitInfo.position = textRect.getTopLeft();
			buttonElementInitInfo.sizeType = UiTransformSizeType::Manual;
			buttonElementInitInfo.size = Int2(std::max(textRect.width, 24), std::max(textRect.height, 10));

			UiManager *const ui = &uiManager;
			UiButtonInitInfo buttonInitInfo;
			if (scrollUp)
			{
				buttonInitInfo.callback = [ui, listBoxElementInstID](MouseButtonType)
				{
					ui->scrollListBoxUp(listBoxElementInstID);
				};
			}
			else
			{
				buttonInitInfo.callback = [ui, listBoxElementInstID](MouseButtonType)
				{
					ui->scrollListBoxDown(listBoxElementInstID);
				};
			}

			uiManager.createButton(buttonElementInitInfo, buttonInitInfo, GameWorldUI::state.lootPopUpContextInstID);
		};

		if (needsScroll)
		{
			makeScrollButton("GameWorldChoiceListUp", "Up", Int2(panelX + panelPad, panelY + panelHeight - 14), true);
			makeScrollButton("GameWorldChoiceListDown", "Down", Int2(panelX + panelWidth - 40, panelY + panelHeight - 14), false);
		}

		UiElementInitInfo backButtonElementInitInfo;
		backButtonElementInitInfo.name = "GameWorldChoiceListBackButton";
		backButtonElementInitInfo.sizeType = UiTransformSizeType::Manual;
		backButtonElementInitInfo.size = Int2(ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT);

		UiButtonInitInfo backButtonInitInfo;
		backButtonInitInfo.mouseButtonFlags = MouseButtonTypeFlags(MouseButtonType::Right);
		backButtonInitInfo.callback = [](MouseButtonType) { CancelChoiceList(); };
		uiManager.createButton(backButtonElementInitInfo, backButtonInitInfo, state.lootPopUpContextInstID);

		uiManager.addInputActionListener(InputActionName::Back, [](const InputActionCallbackValues &values)
		{
			if (values.performed)
			{
				CancelChoiceList();
			}
		}, ContextName_LootPopUp, inputManager);

		uiManager.addMouseScrollChangedListener([&uiManager, listBoxElementInstID, needsScroll, showPageNav, clampedPageIndex, pageCount, title, entries, onCancel](Game&, MouseWheelScrollType type, Int2)
		{
			if (needsScroll)
			{
				if (type == MouseWheelScrollType::Down)
				{
					uiManager.scrollListBoxDown(listBoxElementInstID);
				}
				else if (type == MouseWheelScrollType::Up)
				{
					uiManager.scrollListBoxUp(listBoxElementInstID);
				}
			}
			else if (showPageNav)
			{
				if ((type == MouseWheelScrollType::Down) && ((clampedPageIndex + 1) < pageCount))
				{
					ShowChoiceListPopUpPage(title, entries, onCancel, clampedPageIndex + 1);
				}
				else if ((type == MouseWheelScrollType::Up) && (clampedPageIndex > 0))
				{
					ShowChoiceListPopUpPage(title, entries, onCancel, clampedPageIndex - 1);
				}
			}
		}, ContextName_LootPopUp, inputManager);

		uiManager.setContextEnabled(state.lootPopUpContextInstID, true);
		GameWorldUI::onPauseChanged(true);
	}

	void ShowChoiceListPopUp(const char *title, const std::vector<ChoiceListEntry> &entries, const std::function<void()> &onCancel = {})
	{
		ShowChoiceListPopUpPage((title != nullptr) ? std::string(title) : std::string(), entries, onCancel, 0);
	}

	bool IsChoiceListBlocked(Game &game)
	{
		return game.gameState.isCamping() || game.uiManager.isContextEnabled(ContextName_LootPopUp);
	}

	// 2542:06F8. The spellbook and the usable-item list sit in the bar's bottom-right corner, over the interface, with no panel of their own.
	void ShowBarList(const std::vector<ChoiceListEntry> &entries, const std::function<void()> &onCancel = {})
	{
		ChoiceListOnCancel = onCancel;
		GameWorldUiState &state = GameWorldUI::state;
		Game &game = *state.game;
		InputManager &inputManager = game.inputManager;
		UiManager &uiManager = game.uiManager;
		Renderer &renderer = game.renderer;
		uiManager.clearContextElements(state.lootPopUpContextInstID, inputManager, renderer);

		constexpr int listX = 0xDE;
		constexpr int listY = 0x99;
		constexpr int listWidth = 0x54;
		constexpr int listHeight = 0x2A;

		const FontLibrary &fontLibrary = FontLibrary::getInstance();
		int fontDefIndex = -1;
		if (!fontLibrary.tryGetDefinitionIndex(ArenaFontName::Teeny, &fontDefIndex))
		{
			DebugLogError("Couldn't get the bar list font.");
			return;
		}

		const FontDefinition &fontDef = fontLibrary.getDefinition(fontDefIndex);
		const int lineHeight = std::max(fontDef.characterHeight, 1);
		const int entryCount = static_cast<int>(entries.size());
		const int visibleEntryCount = std::max(1, std::min(entryCount, listHeight / lineHeight));
		const bool needsScroll = entryCount > visibleEntryCount;

		UiListBoxInitInfo listBoxInitInfo;
		listBoxInitInfo.textureWidth = listWidth;
		listBoxInitInfo.textureHeight = visibleEntryCount * lineHeight;
		listBoxInitInfo.fontName = ArenaFontName::Teeny;
		listBoxInitInfo.defaultTextColor = Color(255, 236, 176);
		listBoxInitInfo.highlightedTextColor = Color(255, 255, 220);
		listBoxInitInfo.isHighlightEnabled = true;

		UiElementInitInfo listBoxElementInitInfo;
		listBoxElementInitInfo.name = "GameWorldBarListBox";
		listBoxElementInitInfo.position = Int2(listX, listY);
		listBoxElementInitInfo.drawOrder = 1;
		const UiElementInstanceID listBoxElementInstID = uiManager.createListBox(listBoxElementInitInfo, listBoxInitInfo, state.lootPopUpContextInstID, renderer);

		for (const ChoiceListEntry &entry : entries)
		{
			std::string shown = entry.text;
			while ((shown.size() > 1) && (TextRenderUtils::getLinePixelWidth(shown, fontDef) > listWidth))
			{
				shown.pop_back();
			}

			UiListBoxItem listBoxItem;
			listBoxItem.init(shown, std::nullopt, [onSelected = entry.onSelected](MouseButtonType)
			{
				onSelected();
			});
			uiManager.insertBackListBoxItem(listBoxElementInstID, std::move(listBoxItem));
		}

		if (needsScroll)
		{
			auto makeArrow = [&uiManager, &renderer, listBoxElementInstID](const char *name, const char *label, Int2 position, bool scrollUp)
			{
				UiElementInitInfo textElementInitInfo;
				textElementInitInfo.name = name;
				textElementInitInfo.position = position;
				textElementInitInfo.drawOrder = 2;
				UiTextBoxInitInfo textInitInfo;
				textInitInfo.text = label;
				textInitInfo.fontName = ArenaFontName::Teeny;
				textInitInfo.defaultColor = Color(255, 236, 176);
				const UiElementInstanceID textElementInstID = uiManager.createTextBox(textElementInitInfo, textInitInfo, GameWorldUI::state.lootPopUpContextInstID, renderer);
				const Rect textRect = uiManager.getTransformGlobalRect(textElementInstID);

				UiElementInitInfo buttonElementInitInfo;
				buttonElementInitInfo.name = std::string(name) + "Button";
				buttonElementInitInfo.position = textRect.getTopLeft();
				buttonElementInitInfo.sizeType = UiTransformSizeType::Manual;
				buttonElementInitInfo.size = Int2(std::max(textRect.width, 10), std::max(textRect.height, 8));
				UiButtonInitInfo buttonInitInfo;
				buttonInitInfo.callback = [scrollUp, listBoxElementInstID](MouseButtonType)
				{
					UiManager &ui = GameWorldUI::state.game->uiManager;
					if (scrollUp)
					{
						ui.scrollListBoxUp(listBoxElementInstID);
					}
					else
					{
						ui.scrollListBoxDown(listBoxElementInstID);
					}
				};
				uiManager.createButton(buttonElementInitInfo, buttonInitInfo, GameWorldUI::state.lootPopUpContextInstID);
			};

			makeArrow("GameWorldBarListUp", "^", Int2(0xCF, 0x97), true);
			makeArrow("GameWorldBarListDown", "v", Int2(0xCF, 0xBD), false);
		}

		UiElementInitInfo backButtonElementInitInfo;
		backButtonElementInitInfo.name = "GameWorldBarListBackButton";
		backButtonElementInitInfo.sizeType = UiTransformSizeType::Manual;
		backButtonElementInitInfo.size = Int2(ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT);
		UiButtonInitInfo backButtonInitInfo;
		backButtonInitInfo.mouseButtonFlags = MouseButtonTypeFlags(MouseButtonType::Right);
		backButtonInitInfo.callback = [](MouseButtonType) { CancelChoiceList(); };
		uiManager.createButton(backButtonElementInitInfo, backButtonInitInfo, state.lootPopUpContextInstID);

		uiManager.addInputActionListener(InputActionName::Back, [](const InputActionCallbackValues &values)
		{
			if (values.performed)
			{
				CancelChoiceList();
			}
		}, ContextName_LootPopUp, inputManager);

		uiManager.addMouseScrollChangedListener([&uiManager, listBoxElementInstID](Game&, MouseWheelScrollType type, Int2)
		{
			if (type == MouseWheelScrollType::Down)
			{
				uiManager.scrollListBoxDown(listBoxElementInstID);
			}
			else if (type == MouseWheelScrollType::Up)
			{
				uiManager.scrollListBoxUp(listBoxElementInstID);
			}
		}, ContextName_LootPopUp, inputManager);

		uiManager.setContextEnabled(state.lootPopUpContextInstID, true);
		GameWorldUI::onPauseChanged(true);
	}

	void OpenSpellbook(Game &game)
	{
		if (IsChoiceListBlocked(game))
		{
			return;
		}

		const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(game.player.charClassDefID);
		if (!charClassDef.castsMagic)
		{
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
			if (!game.player.knownSpells[i])
			{
				continue;
			}

			const std::string name = game.player.getSpellDisplayName(i);
			if (name.empty())
			{
				continue;
			}

			knownSpells.push_back(KnownSpell { i, name });
		}

		for (int i = 0; i < Player::CustomSpellCount; i++)
		{
			if (!game.player.customSpellKnown[i])
			{
				continue;
			}

			const std::string name = game.player.getSpellDisplayName(Player::StandardSpellCount + i);
			if (!name.empty())
			{
				knownSpells.push_back(KnownSpell { Player::StandardSpellCount + i, name });
			}
		}

		std::sort(knownSpells.begin(), knownSpells.end(), [](const KnownSpell &a, const KnownSpell &b)
		{
			return IsSpellNameLess(a.name, b.name);
		});

		if (knownSpells.empty())
		{
			GameWorldUI::setActionText("You do not know any spells.");
			return;
		}

		std::vector<ChoiceListEntry> entries;
		entries.reserve(knownSpells.size());
		for (const KnownSpell &knownSpell : knownSpells)
		{
			ChoiceListEntry entry;
			entry.text = knownSpell.name;
			const int spellIndex = knownSpell.index;
			entry.onSelected = [spellIndex]()
			{
				Game &game = *GameWorldUI::state.game;
				CloseChoiceList();
				game.player.selectedSpellIndex = spellIndex;
				SpellCast::castSelectedSpell(game);
			};
			entries.emplace_back(std::move(entry));
		}

		ShowBarList(entries);
	}

	void OpenUsableItemList(Game &game)
	{
		if (IsChoiceListBlocked(game))
		{
			return;
		}

		const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
		const ItemInventory &inventory = game.player.inventory;
		std::vector<ChoiceListEntry> entries;
		for (int i = 0; i < inventory.getTotalSlotCount(); i++)
		{
			const ItemInstance &itemInst = inventory.getSlot(i);
			if (!itemInst.isValid())
			{
				continue;
			}

			const ItemDefinition &itemDef = itemLibrary.getDefinition(itemInst.defID);
			int gearSpell = -1;
			if (itemDef.type == ItemType::Weapon)
			{
				gearSpell = itemDef.weapon.enchantSpell;
			}
			else if (itemDef.type == ItemType::Armor)
			{
				gearSpell = itemDef.armor.enchantSpell;
			}
			else if (itemDef.type == ItemType::Shield)
			{
				gearSpell = itemDef.shield.enchantSpell;
			}

			const bool usableGear = (itemInst.isEquipped && (gearSpell >= 0)) || itemDef.isArtifact;
			if ((itemDef.type != ItemType::Consumable) && (itemDef.type != ItemType::Trinket) && !usableGear)
			{
				continue;
			}

			ChoiceListEntry entry;
			entry.text = itemDef.getShownName(itemInst.identified, itemInst.stackAmount);
			if (itemInst.charges >= 0)
			{
				entry.text += " (" + std::to_string(itemInst.charges) + ")";
			}
			if (entry.text.size() > 28)
			{
				entry.text.resize(28);
			}

			const int slotIndex = i;
			entry.onSelected = [slotIndex]()
			{
				Game &game = *GameWorldUI::state.game;
				CloseChoiceList();
				SpellCast::useInventorySlot(game, slotIndex);
			};
			entries.emplace_back(std::move(entry));
		}

		bool hasInventoryArtifact = false;
		for (int i = 0; i < inventory.getTotalSlotCount(); i++)
		{
			const ItemInstance &slotInst = inventory.getSlot(i);
			if (slotInst.isValid() && itemLibrary.getDefinition(slotInst.defID).isArtifact)
			{
				hasInventoryArtifact = true;
				break;
			}
		}

		if (game.player.artifactHeld && !hasInventoryArtifact)
		{
			const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
			int step = game.player.artifactHeldStep;
			if ((step < 0) || (step >= static_cast<int>(std::size(exeData.quests.artifactNames))))
			{
				step = 0;
			}

			ChoiceListEntry entry;
			entry.text = exeData.quests.artifactNames[step];
			if (entry.text.size() > 28)
			{
				entry.text.resize(28);
			}
			entry.onSelected = []()
			{
				Game &usedGame = *GameWorldUI::state.game;
				CloseChoiceList();
				GameWorldUI::useArtifact(usedGame);
			};
			entries.emplace_back(std::move(entry));
		}

		if (entries.empty())
		{
			GameWorldUI::setActionText("You have nothing to use.");
			return;
		}

		ShowBarList(entries);
	}

}
void GameWorldUI::showCampModal()
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	InputManager &inputManager = game.inputManager;
	UiManager &uiManager = game.uiManager;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;
	uiManager.clearContextElements(state.campModalContextInstID, inputManager, renderer);

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();

	constexpr int campModalImageTextureWidth = 156;

	constexpr int campModalImageTextureHeight = 24;
	const UiTextureID campModalImageTextureID = uiManager.getOrAddTexture(UiTexturePatternType::Dark, campModalImageTextureWidth, campModalImageTextureHeight, textureManager, renderer);

	constexpr Color campModalTextColor(215, 158, 4);

	UiElementInitInfo campModalTitleImageElementInitInfo;
	campModalTitleImageElementInitInfo.name = "GameWorldCampModalTitleImage";
	campModalTitleImageElementInitInfo.position = Int2(ArenaRenderUtils::SCREEN_WIDTH / 2, 80);
	campModalTitleImageElementInitInfo.pivotType = UiPivotType::Middle;
	uiManager.createImage(campModalTitleImageElementInitInfo, campModalImageTextureID, state.campModalContextInstID, renderer);

	UiElementInitInfo campModalTitleTextBoxElementInitInfo;
	campModalTitleTextBoxElementInitInfo.name = "GameWorldCampModalTitleTextBox";
	campModalTitleTextBoxElementInitInfo.position = campModalTitleImageElementInitInfo.position;
	campModalTitleTextBoxElementInitInfo.pivotType = UiPivotType::Middle;
	campModalTitleTextBoxElementInitInfo.drawOrder = 1;

	UiTextBoxInitInfo campModalTitleTextBoxInitInfo;
	campModalTitleTextBoxInitInfo.text = GameWorldUiModel::getCampModalTitleText(exeData);
	campModalTitleTextBoxInitInfo.fontName = ArenaFontName::A;
	campModalTitleTextBoxInitInfo.alignment = TextAlignment::MiddleCenter;
	campModalTitleTextBoxInitInfo.defaultColor = campModalTextColor;
	campModalTitleTextBoxInitInfo.tabColorPaletteID = GameWorldUiView::getCampModalTextBoxPaletteID(textureManager);
	uiManager.createTextBox(campModalTitleTextBoxElementInitInfo, campModalTitleTextBoxInitInfo, state.campModalContextInstID, renderer);

	UiElementInitInfo campModalManualHoursImageElementInitInfo;
	campModalManualHoursImageElementInitInfo.name = "GameWorldCampModalManualHoursImage";
	campModalManualHoursImageElementInitInfo.position = Int2(ArenaRenderUtils::SCREEN_WIDTH / 2, campModalTitleImageElementInitInfo.position.y + campModalImageTextureHeight);
	campModalManualHoursImageElementInitInfo.pivotType = UiPivotType::Middle;
	uiManager.createImage(campModalManualHoursImageElementInitInfo, campModalImageTextureID, state.campModalContextInstID, renderer);

	UiElementInitInfo campModalManualHoursTextBoxElementInitInfo;
	campModalManualHoursTextBoxElementInitInfo.name = "GameWorldCampModalManualHoursTextBox";
	campModalManualHoursTextBoxElementInitInfo.position = campModalManualHoursImageElementInitInfo.position;
	campModalManualHoursTextBoxElementInitInfo.pivotType = UiPivotType::Middle;
	campModalManualHoursTextBoxElementInitInfo.drawOrder = 1;

	UiTextBoxInitInfo campModalManualHoursTextBoxInitInfo;
	campModalManualHoursTextBoxInitInfo.text = GameWorldUiModel::getCampModalManualHoursText(exeData);
	campModalManualHoursTextBoxInitInfo.fontName = ArenaFontName::A;
	campModalManualHoursTextBoxInitInfo.alignment = TextAlignment::MiddleCenter;
	campModalManualHoursTextBoxInitInfo.defaultColor = campModalTextColor;
	campModalManualHoursTextBoxInitInfo.tabColorPaletteID = campModalTitleTextBoxInitInfo.tabColorPaletteID;
	uiManager.createTextBox(campModalManualHoursTextBoxElementInitInfo, campModalManualHoursTextBoxInitInfo, state.campModalContextInstID, renderer);

	UiElementInitInfo campModalManualHoursButtonElementInitInfo;
	campModalManualHoursButtonElementInitInfo.name = "GameWorldCampModalManualHoursButton";
	campModalManualHoursButtonElementInitInfo.position = campModalManualHoursImageElementInitInfo.position;
	campModalManualHoursButtonElementInitInfo.pivotType = UiPivotType::Middle;

	auto campModalManualHoursButtonCallback = [](MouseButtonType)
	{
		GameWorldUiState &state = GameWorldUI::state;
		Game &game = *state.game;
		game.uiManager.disableTopMostContext();
		game.inputManager.setInputActionMapActive(InputActionMapName::Camping, false);
		GameWorldUI::showCampManualHoursModal();
	};

	UiButtonInitInfo campModalManualHoursButtonInitInfo;
	campModalManualHoursButtonInitInfo.callback = campModalManualHoursButtonCallback;
	campModalManualHoursButtonInitInfo.contentElementName = campModalManualHoursImageElementInitInfo.name;
	uiManager.createButton(campModalManualHoursButtonElementInitInfo, campModalManualHoursButtonInitInfo, state.campModalContextInstID);

	UiElementInitInfo campModalUntilHealedImageElementInitInfo;
	campModalUntilHealedImageElementInitInfo.name = "GameWorldCampModalUntilHealedImage";
	campModalUntilHealedImageElementInitInfo.position = Int2(ArenaRenderUtils::SCREEN_WIDTH / 2, campModalManualHoursImageElementInitInfo.position.y + campModalImageTextureHeight);
	campModalUntilHealedImageElementInitInfo.pivotType = UiPivotType::Middle;
	uiManager.createImage(campModalUntilHealedImageElementInitInfo, campModalImageTextureID, state.campModalContextInstID, renderer);

	UiElementInitInfo campModalUntilHealedTextBoxElementInitInfo;
	campModalUntilHealedTextBoxElementInitInfo.name = "GameWorldCampModalUntilHealedTextBox";
	campModalUntilHealedTextBoxElementInitInfo.position = campModalUntilHealedImageElementInitInfo.position;
	campModalUntilHealedTextBoxElementInitInfo.pivotType = UiPivotType::Middle;
	campModalUntilHealedTextBoxElementInitInfo.drawOrder = 1;

	UiTextBoxInitInfo campModalUntilHealedTextBoxInitInfo;
	campModalUntilHealedTextBoxInitInfo.text = GameWorldUiModel::getCampModalUntilHealedText(exeData);
	campModalUntilHealedTextBoxInitInfo.fontName = ArenaFontName::A;
	campModalUntilHealedTextBoxInitInfo.alignment = TextAlignment::MiddleCenter;
	campModalUntilHealedTextBoxInitInfo.defaultColor = campModalTextColor;
	campModalUntilHealedTextBoxInitInfo.tabColorPaletteID = campModalManualHoursTextBoxInitInfo.tabColorPaletteID;
	uiManager.createTextBox(campModalUntilHealedTextBoxElementInitInfo, campModalUntilHealedTextBoxInitInfo, state.campModalContextInstID, renderer);

	UiElementInitInfo campModalUntilHealedButtonElementInitInfo;
	campModalUntilHealedButtonElementInitInfo.name = "GameWorldCampModalUntilHealedButton";
	campModalUntilHealedButtonElementInitInfo.position = campModalUntilHealedImageElementInitInfo.position;
	campModalUntilHealedButtonElementInitInfo.pivotType = UiPivotType::Middle;

	auto campModalUntilHealedButtonCallback = [&exeData](MouseButtonType)
	{
		GameWorldUiState &state = GameWorldUI::state;
		Game &game = *state.game;
		game.uiManager.disableTopMostContext();
		game.inputManager.setInputActionMapActive(InputActionMapName::Camping, false);

		Player &player = game.player;
		if (!player.canRestUntilHealed())
		{
			GameWorldUI::showTextPopUp(exeData.camping.alreadyFullyRested.c_str(), ArenaFontName::A, GameWorldUiView::StatusPopUpTextAlignment);
			return;
		}

		GameState &gameState = game.gameState;
		gameState.setCampingUntilHealed();

		GameWorldUI::onPauseChanged(false);
	};

	UiButtonInitInfo campModalUntilHealedButtonInitInfo;
	campModalUntilHealedButtonInitInfo.callback = campModalUntilHealedButtonCallback;
	campModalUntilHealedButtonInitInfo.contentElementName = campModalUntilHealedImageElementInitInfo.name;
	uiManager.createButton(campModalUntilHealedButtonElementInitInfo, campModalUntilHealedButtonInitInfo, state.campModalContextInstID);

	UiElementInitInfo campModalBackButtonElementInitInfo;
	campModalBackButtonElementInitInfo.name = "GameWorldCampModalBackButton";
	campModalBackButtonElementInitInfo.sizeType = UiTransformSizeType::Manual;
	campModalBackButtonElementInitInfo.size = Int2(ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT);

	auto campModalBackButtonCallback = [&state](MouseButtonType)
	{
		GameWorldUiState &state = GameWorldUI::state;
		Game &game = *state.game;
		game.uiManager.disableTopMostContext();
		game.inputManager.setInputActionMapActive(InputActionMapName::Camping, false);
		GameWorldUI::onPauseChanged(false);
	};

	UiButtonInitInfo campModalBackButtonInitInfo;
	campModalBackButtonInitInfo.mouseButtonFlags = MouseButtonTypeFlags(MouseButtonType::Right);
	campModalBackButtonInitInfo.callback = campModalBackButtonCallback;
	uiManager.createButton(campModalBackButtonElementInitInfo, campModalBackButtonInitInfo, state.campModalContextInstID);

	auto campModalBackInputActionCallback = [campModalBackButtonCallback](const InputActionCallbackValues &values)
	{
		if (values.performed)
		{
			campModalBackButtonCallback(MouseButtonType::Right);
		}
	};

	auto campModalManualHoursInputActionCallback = [campModalManualHoursButtonCallback](const InputActionCallbackValues &values)
	{
		if (values.performed)
		{
			campModalManualHoursButtonCallback(MouseButtonType::Right);
		}
	};

	auto campModalUntilHealedInputActionCallback = [campModalUntilHealedButtonCallback](const InputActionCallbackValues &values)
	{
		if (values.performed)
		{
			campModalUntilHealedButtonCallback(MouseButtonType::Right);
		}
	};

	uiManager.addInputActionListener(InputActionName::Back, campModalBackInputActionCallback, ContextName_CampModal, inputManager);
	uiManager.addInputActionListener(InputActionName::CampManualHours, campModalManualHoursInputActionCallback, ContextName_CampModal, inputManager);
	uiManager.addInputActionListener(InputActionName::CampUntilHealed, campModalUntilHealedInputActionCallback, ContextName_CampModal, inputManager);

	uiManager.setContextEnabled(state.campModalContextInstID, true);

	inputManager.setInputActionMapActive(InputActionMapName::Camping, true);

	GameWorldUI::onPauseChanged(true);
}

void GameWorldUI::showCampManualHoursModal()
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	InputManager &inputManager = game.inputManager;
	UiManager &uiManager = game.uiManager;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;
	uiManager.clearContextElements(state.campManualHoursModalContextInstID, inputManager, renderer);
	state.campManualHoursInputText.clear();

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();

	constexpr int imageTextureWidth = 231;
	constexpr int imageTextureHeight = 30;
	const UiTextureID imageTextureID = uiManager.getOrAddTexture(UiTexturePatternType::Dark, imageTextureWidth, imageTextureHeight, textureManager, renderer);

	const int imageY = game.options.getGraphics_ModernInterface() ? (ArenaRenderUtils::SCREEN_HEIGHT / 2) : (ArenaRenderUtils::SCENE_VIEW_HEIGHT / 2);

	UiElementInitInfo imageElementInitInfo;
	imageElementInitInfo.name = "GameWorldCampManualHoursModalImage";
	imageElementInitInfo.position = Int2(ArenaRenderUtils::SCREEN_WIDTH / 2, imageY);
	imageElementInitInfo.pivotType = UiPivotType::Middle;
	const UiElementInstanceID imageElementInstID = uiManager.createImage(imageElementInitInfo, imageTextureID, state.campManualHoursModalContextInstID, renderer);
	const Rect imageGlobalRect = uiManager.getTransformGlobalRect(imageElementInstID);

	UiElementInitInfo textBoxElementInitInfo;
	textBoxElementInitInfo.name = "GameWorldCampManualHoursModalTextBox";
	textBoxElementInitInfo.position = imageGlobalRect.getTopLeft() + Int2(13, 11);
	textBoxElementInitInfo.pivotType = UiPivotType::TopLeft;
	textBoxElementInitInfo.drawOrder = 1;

	UiTextBoxInitInfo textBoxInitInfo;
	textBoxInitInfo.text = GameWorldUiModel::getCampManualHoursModalText(exeData);
	textBoxInitInfo.fontName = ArenaFontName::Arena;
	textBoxInitInfo.defaultColor = Color(231, 215, 0);
	const UiElementInstanceID textBoxElementInstID = uiManager.createTextBox(textBoxElementInitInfo, textBoxInitInfo, state.campManualHoursModalContextInstID, renderer);
	const Rect textBoxGlobalRect = uiManager.getTransformGlobalRect(textBoxElementInstID);

	UiElementInitInfo inputTextBoxElementInitInfo;
	inputTextBoxElementInitInfo.name = "GameWorldCampManualHoursModalInputTextBox";
	inputTextBoxElementInitInfo.position = textBoxGlobalRect.getTopRight();
	inputTextBoxElementInitInfo.pivotType = UiPivotType::TopLeft;
	inputTextBoxElementInitInfo.drawOrder = 2;

	UiTextBoxInitInfo inputTextBoxInitInfo;
	inputTextBoxInitInfo.worstCaseText = TextRenderUtils::makeWorstCaseText(3);
	inputTextBoxInitInfo.fontName = ArenaFontName::Arena;
	inputTextBoxInitInfo.defaultColor = textBoxInitInfo.defaultColor;
	const UiElementInstanceID inputTextBoxElementInstID = uiManager.createTextBox(inputTextBoxElementInitInfo, inputTextBoxInitInfo, state.campManualHoursModalContextInstID, renderer);

	UiElementInitInfo backButtonElementInitInfo;
	backButtonElementInitInfo.name = "GameWorldCampManualHoursModalBackButton";
	backButtonElementInitInfo.sizeType = UiTransformSizeType::Manual;
	backButtonElementInitInfo.size = Int2(ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT);

	auto backButtonCallback = [&state](MouseButtonType)
	{
		GameWorldUiState &state = GameWorldUI::state;
		Game &game = *state.game;
		game.uiManager.disableTopMostContext();
		game.inputManager.setTextInputMode(false);
		GameWorldUI::onPauseChanged(false);
	};

	UiButtonInitInfo backButtonInitInfo;
	backButtonInitInfo.mouseButtonFlags = MouseButtonTypeFlags(MouseButtonType::Right);
	backButtonInitInfo.callback = backButtonCallback;
	uiManager.createButton(backButtonElementInitInfo, backButtonInitInfo, state.campManualHoursModalContextInstID);

	auto backInputActionCallback = [backButtonCallback](const InputActionCallbackValues &values)
	{
		if (values.performed)
		{
			backButtonCallback(MouseButtonType::Right);
		}
	};

	auto acceptInputActionCallback = [backButtonCallback](const InputActionCallbackValues &values)
	{
		if (values.performed)
		{
			backButtonCallback(MouseButtonType::Right);

			GameWorldUiState &state = GameWorldUI::state;
			Game &game = *state.game;
			const std::string &inputText = state.campManualHoursInputText;
			if (inputText.empty())
			{
				return;
			}

			int hoursCount = 0;
			try
			{
				size_t index = 0;
				hoursCount = std::stoi(inputText, &index);
				if (index != inputText.size())
				{
					return;
				}
			}
			catch (std::exception)
			{
				return;
			}

			if (hoursCount > 0)
			{
				GameState &gameState = game.gameState;
				gameState.setCampingManualHours(hoursCount);
			}
		}
	};

	auto textInputCallback = [inputTextBoxElementInstID](const std::string_view text)
	{
		GameWorldUiState &state = GameWorldUI::state;
		Game &game = *state.game;
		UiManager &uiManager = game.uiManager;

		std::string &inputText = state.campManualHoursInputText;
		auto isCharAllowed = [](char c)
		{
			return (c >= '0') && (c <= '9'); // Numbers only
		};

		constexpr int maxCampHourDigits = 3;
		if (TextEntry::append(inputText, text, isCharAllowed, maxCampHourDigits))
		{
			uiManager.setTextBoxText(inputTextBoxElementInstID, inputText.c_str());
		}
	};

	auto textBackspaceCallback = [inputTextBoxElementInstID](const InputActionCallbackValues &values)
	{
		if (values.performed)
		{
			GameWorldUiState &state = GameWorldUI::state;
			Game &game = *state.game;
			UiManager &uiManager = game.uiManager;

			std::string &inputText = state.campManualHoursInputText;
			if (TextEntry::backspace(inputText))
			{
				uiManager.setTextBoxText(inputTextBoxElementInstID, inputText.c_str());
			}
		}
	};

	uiManager.addInputActionListener(InputActionName::Back, backInputActionCallback, ContextName_CampManualHoursModal, inputManager);
	uiManager.addInputActionListener(InputActionName::Accept, acceptInputActionCallback, ContextName_CampManualHoursModal, inputManager);
	uiManager.addTextInputListener(textInputCallback, ContextName_CampManualHoursModal, inputManager);
	uiManager.addInputActionListener(InputActionName::Backspace, textBackspaceCallback, ContextName_CampManualHoursModal, inputManager);

	uiManager.setContextEnabled(state.campManualHoursModalContextInstID, true);

	inputManager.setTextInputMode(true);
}

void GameWorldUI::showPlayerHurt()
{
	GameWorldUiState &state = GameWorldUI::state;
	state.playerHurtRemainingSeconds = 1.0 / ArenaRenderUtils::FRAMES_PER_SECOND;
}

void GameWorldUI::startCastHands(int element)
{
	GameWorldUiState &state = GameWorldUI::state;
	if ((element < 0) || (element >= GameWorldUiState::CastHandElementCount))
	{
		return;
	}

	Game &game = *state.game;
	const std::optional<TextureFileMetadataID> metadataID = game.textureManager.tryGetMetadataID(CastHandFilenames[element]);
	if (!metadataID.has_value())
	{
		return;
	}

	const int frameCount = game.textureManager.getMetadataHandle(*metadataID).getTextureCount();
	if (frameCount <= 0)
	{
		return;
	}

	state.castHandElement = element;
	state.castHandFrameCount = frameCount;
	state.castHandSeconds = 0.0;
}

void GameWorldUI::stopCastHands()
{
	GameWorldUiState &state = GameWorldUI::state;
	state.castHandElement = -1;
	state.castHandFrameCount = 0;
	state.castHandSeconds = 0.0;
}

void GameWorldUI::setConversationMessageBoxInputActionMapActive(const char *mapName)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	InputManager &inputManager = game.inputManager;

	constexpr const char *npcMapNames[] =
	{
		InputActionMapName::EquipmentStore,
		InputActionMapName::EquipmentStoreBuy,
		InputActionMapName::MagesGuild,
		InputActionMapName::MagesGuildBuy,
		InputActionMapName::MagesGuildSteal,
		InputActionMapName::NpcGeneral,
		InputActionMapName::NpcRumors,
		InputActionMapName::Tavern,
		InputActionMapName::TavernRumors,
		InputActionMapName::Temple
	};

	for (const char *npcMapName : npcMapNames)
	{
		const bool shouldSetActive = !String::isNullOrEmpty(mapName) && StringView::equals(npcMapName, mapName);
		inputManager.setInputActionMapActive(npcMapName, shouldSetActive);
	}
}

void GameWorldUI::addConversationMessageBoxInputActionListeners(const char *mapName)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	InputManager &inputManager = game.inputManager;
	UiManager &uiManager = game.uiManager;

	const char *contextName = ContextName_ConversationModal;

	const GameState &gameState = game.gameState;
	const Player &player = game.player;
	const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);

	if (StringView::equals(mapName, InputActionMapName::EquipmentStore))
	{
		uiManager.addInputActionListener(InputActionName::EquipmentStoreBuy, GameWorldUI::onEquipmentStoreBuyInputAction, contextName, inputManager);
		uiManager.addInputActionListener(InputActionName::EquipmentStoreSell, GameWorldUI::onEquipmentStoreSellInputAction, contextName, inputManager);
		uiManager.addInputActionListener(InputActionName::EquipmentStoreRepair, GameWorldUI::onEquipmentStoreRepairInputAction, contextName, inputManager);
		uiManager.addInputActionListener(InputActionName::EquipmentStoreSteal, GameWorldUI::onEquipmentStoreStealInputAction, contextName, inputManager);
		uiManager.addInputActionListener(InputActionName::EquipmentStoreExit, GameWorldUI::onEquipmentStoreExitInputAction, contextName, inputManager);
	}
	else if (StringView::equals(mapName, InputActionMapName::EquipmentStoreBuy))
	{
		uiManager.addInputActionListener(InputActionName::EquipmentStoreBuyWeapon, GameWorldUI::onEquipmentStoreBuyWeaponInputAction, contextName, inputManager);
		uiManager.addInputActionListener(InputActionName::EquipmentStoreBuyArmor, GameWorldUI::onEquipmentStoreBuyArmorInputAction, contextName, inputManager);
	}
	else if (StringView::equals(mapName, InputActionMapName::MagesGuild))
	{
		uiManager.addInputActionListener(InputActionName::MagesGuildBuy, GameWorldUI::onMagesGuildBuyInputAction, contextName, inputManager);
		uiManager.addInputActionListener(InputActionName::MagesGuildDetectMagic, GameWorldUI::onMagesGuildDetectMagicInputAction, contextName, inputManager);

		if (charClassDef.castsMagic)
		{
			uiManager.addInputActionListener(InputActionName::MagesGuildSpellmaker, GameWorldUI::onMagesGuildSpellmakerInputAction, contextName, inputManager);
		}
		
		uiManager.addInputActionListener(InputActionName::MagesGuildSteal, GameWorldUI::onMagesGuildStealInputAction, contextName, inputManager);
		uiManager.addInputActionListener(InputActionName::MagesGuildExit, GameWorldUI::onMagesGuildExitInputAction, contextName, inputManager);
	}
	else if (StringView::equals(mapName, InputActionMapName::MagesGuildBuy))
	{
		uiManager.addInputActionListener(InputActionName::MagesGuildBuyPotions, GameWorldUI::onMagesGuildBuyPotionsInputAction, contextName, inputManager);
		uiManager.addInputActionListener(InputActionName::MagesGuildBuyMagicItems, GameWorldUI::onMagesGuildBuyMagicItemsInputAction, contextName, inputManager);

		if (charClassDef.castsMagic)
		{
			uiManager.addInputActionListener(InputActionName::MagesGuildBuySpells, GameWorldUI::onMagesGuildBuySpellsInputAction, contextName, inputManager);
		}
	}
	else if (StringView::equals(mapName, InputActionMapName::MagesGuildSteal))
	{
		uiManager.addInputActionListener(InputActionName::MagesGuildStealPotions, GameWorldUI::onMagesGuildStealPotionsInputAction, contextName, inputManager);
		uiManager.addInputActionListener(InputActionName::MagesGuildStealMagicItems, GameWorldUI::onMagesGuildStealMagicItemsInputAction, contextName, inputManager);
	}
	else if (StringView::equals(mapName, InputActionMapName::NpcGeneral))
	{
		uiManager.addInputActionListener(InputActionName::NpcWhoAreYou, GameWorldUI::onNpcWhoAreYouInputAction, contextName, inputManager);
		uiManager.addInputActionListener(InputActionName::NpcWhereIs, GameWorldUI::onNpcWhereIsInputAction, contextName, inputManager);
		uiManager.addInputActionListener(InputActionName::NpcRumors, GameWorldUI::onNpcRumorsInputAction, contextName, inputManager);
		uiManager.addInputActionListener(InputActionName::NpcExit, GameWorldUI::onNpcExitInputAction, contextName, inputManager);
	}
	else if (StringView::equals(mapName, InputActionMapName::NpcRumors))
	{
		uiManager.addInputActionListener(InputActionName::NpcRumorsGeneral, GameWorldUI::onNpcRumorsGeneralInputAction, contextName, inputManager);
		uiManager.addInputActionListener(InputActionName::NpcRumorsWork, GameWorldUI::onNpcRumorsWorkInputAction, contextName, inputManager);
	}
	else if (StringView::equals(mapName, InputActionMapName::Tavern))
	{
		uiManager.addInputActionListener(InputActionName::TavernBuyDrinks, GameWorldUI::onTavernBuyDrinksInputAction, contextName, inputManager);

		if (!gameState.canUseTavernRentedRoomForCamping())
		{
			uiManager.addInputActionListener(InputActionName::TavernGetRoom, GameWorldUI::onTavernGetRoomInputAction, contextName, inputManager);
			uiManager.addInputActionListener(InputActionName::TavernSneakIntoRoom, GameWorldUI::onTavernSneakIntoRoomInputAction, contextName, inputManager);
		}
		
		uiManager.addInputActionListener(InputActionName::TavernRumors, GameWorldUI::onTavernRumorsInputAction, contextName, inputManager);
		uiManager.addInputActionListener(InputActionName::TavernExit, GameWorldUI::onTavernExitInputAction, contextName, inputManager);
	}
	else if (StringView::equals(mapName, InputActionMapName::TavernRumors))
	{
		uiManager.addInputActionListener(InputActionName::TavernRumorsGeneral, GameWorldUI::onTavernRumorsGeneralInputAction, contextName, inputManager);
		uiManager.addInputActionListener(InputActionName::TavernRumorsWork, GameWorldUI::onTavernRumorsWorkInputAction, contextName, inputManager);
	}
	else if (StringView::equals(mapName, InputActionMapName::Temple))
	{
		uiManager.addInputActionListener(InputActionName::TempleBless, GameWorldUI::onTempleBlessInputAction, contextName, inputManager);
		uiManager.addInputActionListener(InputActionName::TempleCure, GameWorldUI::onTempleCureInputAction, contextName, inputManager);
		uiManager.addInputActionListener(InputActionName::TempleHeal, GameWorldUI::onTempleHealInputAction, contextName, inputManager);
		uiManager.addInputActionListener(InputActionName::TempleExit, GameWorldUI::onTempleExitInputAction, contextName, inputManager);
	}
}

void GameWorldUI::showConversationMessageBox(ConversationMessageBoxType messageBoxType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	InputManager &inputManager = game.inputManager;
	UiManager &uiManager = game.uiManager;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;
	uiManager.clearContextElements(state.conversationModalContextInstID, inputManager, renderer);

	const GameState &gameState = game.gameState;
	const Player &player = game.player;
	const CharacterClassDefinition &playerCharClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
	const bool canCastMagic = playerCharClassDef.castsMagic;
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();

	const bool isPaused = !game.shouldSimulateScene;
	if (!isPaused)
	{
		state.dialogueStartPlayerEffectsState = player.effectsState;
	}	

	std::string messageBoxTitleText;
	int messageBoxButtonCount = 0;
	constexpr int messageBoxMaxButtonCount = 5;
	UiButtonCallback messageBoxButtonCallbacks[messageBoxMaxButtonCount];
	std::string messageBoxButtonTexts[messageBoxMaxButtonCount];
	const char *inputActionMapName = nullptr;

	switch (messageBoxType)
	{
	case ConversationMessageBoxType::Citizen:
		messageBoxTitleText = exeData.services.citizenModalTitle;
		messageBoxButtonCount = 4;
		messageBoxButtonCallbacks[0] = GameWorldUI::onNpcWhoAreYouButtonSelected;
		messageBoxButtonCallbacks[1] = GameWorldUI::onNpcWhereIsButtonSelected;
		messageBoxButtonCallbacks[2] = GameWorldUI::onNpcRumorsButtonSelected;
		messageBoxButtonCallbacks[3] = GameWorldUI::onCloseConversationButtonSelected;
		messageBoxButtonTexts[0] = exeData.services.citizenModalWhoAreYou;
		messageBoxButtonTexts[1] = exeData.services.citizenModalWhereIs;
		messageBoxButtonTexts[2] = exeData.services.citizenModalRumors;
		messageBoxButtonTexts[3] = exeData.services.citizenModalExit;
		inputActionMapName = InputActionMapName::NpcGeneral;
		break;
	case ConversationMessageBoxType::CitizenRumors:
		messageBoxTitleText = exeData.services.citizenRumorsModalTitle;
		messageBoxButtonCount = 2;
		messageBoxButtonCallbacks[0] = GameWorldUI::onNpcRumorsGeneralButtonSelected;
		messageBoxButtonCallbacks[1] = GameWorldUI::onNpcRumorsWorkButtonSelected;
		messageBoxButtonTexts[0] = exeData.services.citizenRumorsModalGeneral;
		messageBoxButtonTexts[1] = exeData.services.citizenRumorsModalWork;
		inputActionMapName = InputActionMapName::NpcRumors;
		break;
	case ConversationMessageBoxType::Equipment:
		messageBoxTitleText = exeData.services.equipmentModalTitle;
		messageBoxButtonCount = 5;
		messageBoxButtonCallbacks[0] = GameWorldUI::onNpcEquipmentBuyButtonSelected;
		messageBoxButtonCallbacks[1] = GameWorldUI::onNpcEquipmentSellButtonSelected;
		messageBoxButtonCallbacks[2] = GameWorldUI::onNpcEquipmentRepairButtonSelected;
		messageBoxButtonCallbacks[3] = GameWorldUI::onNpcEquipmentStealButtonSelected;
		messageBoxButtonCallbacks[4] = GameWorldUI::onCloseConversationButtonSelected;
		messageBoxButtonTexts[0] = exeData.services.equipmentModalBuy;
		messageBoxButtonTexts[1] = exeData.services.equipmentModalSell;
		messageBoxButtonTexts[2] = exeData.services.equipmentModalRepair;
		messageBoxButtonTexts[3] = exeData.services.equipmentModalSteal;
		messageBoxButtonTexts[4] = exeData.services.equipmentModalExit;
		inputActionMapName = InputActionMapName::EquipmentStore;
		break;
	case ConversationMessageBoxType::EquipmentBuyItem:
		messageBoxTitleText = exeData.services.equipmentBuyModalTitle;
		messageBoxButtonCount = 2;
		messageBoxButtonCallbacks[0] = GameWorldUI::onNpcEquipmentBuyWeaponsButtonSelected;
		messageBoxButtonCallbacks[1] = GameWorldUI::onNpcEquipmentBuyArmorButtonSelected;
		messageBoxButtonTexts[0] = exeData.services.equipmentBuyModalWeapons;
		messageBoxButtonTexts[1] = exeData.services.equipmentBuyModalArmor;
		inputActionMapName = InputActionMapName::EquipmentStoreBuy;
		break;
	case ConversationMessageBoxType::MagesGuild:
		messageBoxTitleText = exeData.services.magesGuildModalTitle;

		if (canCastMagic)
		{
			messageBoxButtonCount = 5;
			messageBoxButtonCallbacks[0] = GameWorldUI::onNpcMagesGuildBuyButtonSelected;
			messageBoxButtonCallbacks[1] = GameWorldUI::onNpcMagesGuildDetectMagicButtonSelected;
			messageBoxButtonCallbacks[2] = GameWorldUI::onNpcMagesGuildSpellmakerButtonSelected;
			messageBoxButtonCallbacks[3] = GameWorldUI::onNpcMagesGuildStealButtonSelected;
			messageBoxButtonCallbacks[4] = GameWorldUI::onCloseConversationButtonSelected;
			messageBoxButtonTexts[0] = exeData.services.magesGuildModalBuy;
			messageBoxButtonTexts[1] = exeData.services.magesGuildModalDetectMagic;
			messageBoxButtonTexts[2] = exeData.services.magesGuildModalSpellmaker;
			messageBoxButtonTexts[3] = exeData.services.magesGuildModalSteal;
			messageBoxButtonTexts[4] = exeData.services.magesGuildModalExit;
		}
		else
		{
			messageBoxButtonCount = 4;
			messageBoxButtonCallbacks[0] = GameWorldUI::onNpcMagesGuildBuyButtonSelected;
			messageBoxButtonCallbacks[1] = GameWorldUI::onNpcMagesGuildDetectMagicButtonSelected;
			messageBoxButtonCallbacks[2] = GameWorldUI::onNpcMagesGuildStealButtonSelected;
			messageBoxButtonCallbacks[3] = GameWorldUI::onCloseConversationButtonSelected;
			messageBoxButtonTexts[0] = exeData.services.magesGuildModalBuy;
			messageBoxButtonTexts[1] = exeData.services.magesGuildModalDetectMagic;
			messageBoxButtonTexts[2] = exeData.services.magesGuildModalSteal;
			messageBoxButtonTexts[3] = exeData.services.magesGuildModalExit;
		}

		inputActionMapName = InputActionMapName::MagesGuild;

		break;
	case ConversationMessageBoxType::MagesGuildBuyItem:
		messageBoxTitleText = exeData.services.magesGuildPickItemModalTitle;

		if (canCastMagic)
		{
			messageBoxButtonCount = 3;
			messageBoxButtonCallbacks[0] = GameWorldUI::onNpcMagesGuildBuyPotionsButtonSelected;
			messageBoxButtonCallbacks[1] = GameWorldUI::onNpcMagesGuildBuyMagicItemsButtonSelected;
			messageBoxButtonCallbacks[2] = GameWorldUI::onNpcMagesGuildBuySpellsButtonSelected;
			messageBoxButtonTexts[0] = exeData.services.magesGuildPickItemModalPotions;
			messageBoxButtonTexts[1] = exeData.services.magesGuildPickItemModalMagicItems;
			messageBoxButtonTexts[2] = exeData.services.magesGuildPickItemModalSpells;
		}
		else
		{
			messageBoxButtonCount = 2;
			messageBoxButtonCallbacks[0] = GameWorldUI::onNpcMagesGuildBuyPotionsButtonSelected;
			messageBoxButtonCallbacks[1] = GameWorldUI::onNpcMagesGuildBuyMagicItemsButtonSelected;
			messageBoxButtonTexts[0] = exeData.services.magesGuildPickItemModalPotions;
			messageBoxButtonTexts[1] = exeData.services.magesGuildPickItemModalMagicItems;
		}
		
		inputActionMapName = InputActionMapName::MagesGuildBuy;
		break;
	case ConversationMessageBoxType::MagesGuildSteal:
		messageBoxTitleText = exeData.services.magesGuildPickItemModalTitle;
		messageBoxButtonCount = 2;
		messageBoxButtonCallbacks[0] = GameWorldUI::onNpcMagesGuildStealPotionsButtonSelected;
		messageBoxButtonCallbacks[1] = GameWorldUI::onNpcMagesGuildStealMagicItemsButtonSelected;
		messageBoxButtonTexts[0] = exeData.services.magesGuildPickItemModalPotions;
		messageBoxButtonTexts[1] = exeData.services.magesGuildPickItemModalMagicItems;
		inputActionMapName = InputActionMapName::MagesGuildSteal;
		break;
	case ConversationMessageBoxType::Tavern:
	{
		messageBoxTitleText = exeData.services.tavernModalTitle;

		if (gameState.canUseTavernRentedRoomForCamping())
		{
			messageBoxButtonCount = 3;
			messageBoxButtonCallbacks[0] = GameWorldUI::onNpcTavernBuyDrinksButtonSelected;
			messageBoxButtonCallbacks[1] = GameWorldUI::onNpcTavernRumorsButtonSelected;
			messageBoxButtonCallbacks[2] = GameWorldUI::onCloseConversationButtonSelected;
			messageBoxButtonTexts[0] = exeData.services.tavernModalBuyDrinks;
			messageBoxButtonTexts[1] = exeData.services.tavernModalRumors;
			messageBoxButtonTexts[2] = exeData.services.tavernModalExit;
		}
		else
		{
			messageBoxButtonCount = 5;
			messageBoxButtonCallbacks[0] = GameWorldUI::onNpcTavernBuyDrinksButtonSelected;
			messageBoxButtonCallbacks[1] = GameWorldUI::onNpcTavernGetARoomButtonSelected;
			messageBoxButtonCallbacks[2] = GameWorldUI::onNpcTavernSneakIntoARoomButtonSelected;
			messageBoxButtonCallbacks[3] = GameWorldUI::onNpcTavernRumorsButtonSelected;
			messageBoxButtonCallbacks[4] = GameWorldUI::onCloseConversationButtonSelected;
			messageBoxButtonTexts[0] = exeData.services.tavernModalBuyDrinks;
			messageBoxButtonTexts[1] = exeData.services.tavernModalGetARoom;
			messageBoxButtonTexts[2] = exeData.services.tavernModalSneakIntoARoom;
			messageBoxButtonTexts[3] = exeData.services.tavernModalRumors;
			messageBoxButtonTexts[4] = exeData.services.tavernModalExit;
		}

		inputActionMapName = InputActionMapName::Tavern;

		break;
	}
	case ConversationMessageBoxType::TavernRumors:
		messageBoxTitleText = exeData.services.citizenRumorsModalTitle;
		messageBoxButtonCount = 2;
		messageBoxButtonCallbacks[0] = GameWorldUI::onNpcTavernRumorsGeneralButtonSelected;
		messageBoxButtonCallbacks[1] = GameWorldUI::onNpcTavernRumorsWorkButtonSelected;
		messageBoxButtonTexts[0] = exeData.services.citizenRumorsModalGeneral;
		messageBoxButtonTexts[1] = exeData.services.citizenRumorsModalWork;
		inputActionMapName = InputActionMapName::TavernRumors;
		break;
	case ConversationMessageBoxType::Temple:
		messageBoxTitleText = exeData.services.templeModalTitle;
		messageBoxButtonCount = 4;
		messageBoxButtonCallbacks[0] = GameWorldUI::onNpcTempleBlessButtonSelected;
		messageBoxButtonCallbacks[1] = GameWorldUI::onNpcTempleCureButtonSelected;
		messageBoxButtonCallbacks[2] = GameWorldUI::onNpcTempleHealButtonSelected;
		messageBoxButtonCallbacks[3] = GameWorldUI::onCloseConversationButtonSelected;
		messageBoxButtonTexts[0] = exeData.services.templeModalBless;
		messageBoxButtonTexts[1] = exeData.services.templeModalCure;
		messageBoxButtonTexts[2] = exeData.services.templeModalHeal;
		messageBoxButtonTexts[3] = exeData.services.templeModalExit;
		inputActionMapName = InputActionMapName::Temple;
		break;
	default:
		DebugNotImplemented();
		break;
	}

	const int titleImageTextureHeight = 24;
	const int totalMessageBoxHeight = titleImageTextureHeight * (messageBoxButtonCount + 1);
	const int titleTextBoxPositionY = (ArenaRenderUtils::SCREEN_HEIGHT / 2) - (totalMessageBoxHeight / 2) + (titleImageTextureHeight / 2);
	const PaletteID paletteID = *textureManager.tryGetPaletteID(GameWorldUiView::getPaletteTextureAsset());

	UiElementInitInfo titleTextBoxElementInitInfo;
	titleTextBoxElementInitInfo.name = "GameWorldConversationModalTitleTextBox";
	titleTextBoxElementInitInfo.position = Int2(ArenaRenderUtils::SCREEN_WIDTH / 2, titleTextBoxPositionY);
	titleTextBoxElementInitInfo.pivotType = UiPivotType::Middle;
	titleTextBoxElementInitInfo.drawOrder = 1;

	UiTextBoxInitInfo titleTextBoxInitInfo;
	titleTextBoxInitInfo.text = messageBoxTitleText;
	titleTextBoxInitInfo.fontName = ArenaFontName::A;
	titleTextBoxInitInfo.tabColorPaletteID = paletteID;
	titleTextBoxInitInfo.alignment = TextAlignment::MiddleCenter;
	const UiElementInstanceID titleTextBoxElementInstID = uiManager.createTextBox(titleTextBoxElementInitInfo, titleTextBoxInitInfo, state.conversationModalContextInstID, renderer);
	const Rect titleTextBoxGlobalRect = uiManager.getTransformGlobalRect(titleTextBoxElementInstID);

	int widestButtonTextBoxWidth = titleTextBoxGlobalRect.width;
	for (int i = 0; i < messageBoxButtonCount; i++)
	{
		UiElementInitInfo messageBoxButtonTextBoxElementInitInfo;
		messageBoxButtonTextBoxElementInitInfo.name = "GameWorldConversationModalButton" + std::to_string(i) + "TextBox";
		messageBoxButtonTextBoxElementInitInfo.position = titleTextBoxElementInitInfo.position + Int2(0, titleImageTextureHeight * (i + 1));
		messageBoxButtonTextBoxElementInitInfo.pivotType = UiPivotType::Middle;
		messageBoxButtonTextBoxElementInitInfo.drawOrder = 1;

		UiTextBoxInitInfo messageBoxButtonTextBoxInitInfo;
		messageBoxButtonTextBoxInitInfo.text = messageBoxButtonTexts[i];
		messageBoxButtonTextBoxInitInfo.fontName = ArenaFontName::A;
		messageBoxButtonTextBoxInitInfo.tabColorPaletteID = paletteID;
		messageBoxButtonTextBoxInitInfo.alignment = TextAlignment::MiddleCenter;
		const UiElementInstanceID messageBoxButtonTextBoxElementInstID = uiManager.createTextBox(messageBoxButtonTextBoxElementInitInfo, messageBoxButtonTextBoxInitInfo, state.conversationModalContextInstID, renderer);
		const Rect messageBoxButtonTextBoxGlobalRect = uiManager.getTransformGlobalRect(messageBoxButtonTextBoxElementInstID);
		widestButtonTextBoxWidth = std::max(widestButtonTextBoxWidth, messageBoxButtonTextBoxGlobalRect.width);
	}

	UiElementInitInfo titleImageElementInitInfo;
	titleImageElementInitInfo.name = "GameWorldConversationModalTitleImage";
	titleImageElementInitInfo.position = titleTextBoxElementInitInfo.position;
	titleImageElementInitInfo.sizeType = UiTransformSizeType::Manual;
	titleImageElementInitInfo.size = Int2(widestButtonTextBoxWidth + 14, titleImageTextureHeight);
	titleImageElementInitInfo.pivotType = UiPivotType::Middle;

	const UiTextureID titleImageTextureID = uiManager.getOrAddTexture(UiTexturePatternType::Dark, titleImageElementInitInfo.size.x, titleImageElementInitInfo.size.y, textureManager, renderer);
	uiManager.createImage(titleImageElementInitInfo, titleImageTextureID, state.conversationModalContextInstID, renderer);

	for (int i = 0; i < messageBoxButtonCount; i++)
	{
		UiElementInitInfo messageBoxButtonImageElementInitInfo;
		messageBoxButtonImageElementInitInfo.name = "GameWorldConversationModalButton" + std::to_string(i) + "Image";
		messageBoxButtonImageElementInitInfo.position = titleTextBoxElementInitInfo.position + Int2(0, titleImageTextureHeight * (i + 1));
		messageBoxButtonImageElementInitInfo.sizeType = UiTransformSizeType::Manual;
		messageBoxButtonImageElementInitInfo.size = titleImageElementInitInfo.size;
		messageBoxButtonImageElementInitInfo.pivotType = UiPivotType::Middle;
		uiManager.createImage(messageBoxButtonImageElementInitInfo, titleImageTextureID, state.conversationModalContextInstID, renderer);

		UiElementInitInfo messageBoxButtonElementInitInfo;
		messageBoxButtonElementInitInfo.name = "GameWorldConversationModalButton" + std::to_string(i);
		messageBoxButtonElementInitInfo.position = messageBoxButtonImageElementInitInfo.position;
		messageBoxButtonElementInitInfo.pivotType = UiPivotType::Middle;

		UiButtonInitInfo messageBoxButtonInitInfo;
		messageBoxButtonInitInfo.callback = messageBoxButtonCallbacks[i];
		messageBoxButtonInitInfo.contentElementName = messageBoxButtonImageElementInitInfo.name;
		uiManager.createButton(messageBoxButtonElementInitInfo, messageBoxButtonInitInfo, state.conversationModalContextInstID);
	}

	UiElementInitInfo backButtonElementInitInfo;
	backButtonElementInitInfo.name = "GameWorldConversationModalBackButton";
	backButtonElementInitInfo.sizeType = UiTransformSizeType::Manual;
	backButtonElementInitInfo.size = Int2(ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT);

	UiButtonInitInfo backButtonInitInfo;
	backButtonInitInfo.mouseButtonFlags = MouseButtonTypeFlags(MouseButtonType::Right);
	backButtonInitInfo.callback = GameWorldUI::onCloseConversationButtonSelected;
	uiManager.createButton(backButtonElementInitInfo, backButtonInitInfo, state.conversationModalContextInstID);

	auto backInputActionCallback = [](const InputActionCallbackValues &values)
	{
		if (values.performed)
		{
			GameWorldUI::onCloseConversationButtonSelected(MouseButtonType::Right);
		}
	};

	uiManager.addInputActionListener(InputActionName::Back, backInputActionCallback, ContextName_ConversationModal, inputManager);

	GameWorldUI::setShopkeeperPlayerGoldVisible(false);
	GameWorldUI::setConversationMessageBoxInputActionMapActive(inputActionMapName);

	if (!String::isNullOrEmpty(inputActionMapName))
	{
		GameWorldUI::addConversationMessageBoxInputActionListeners(inputActionMapName);
	}

	uiManager.setContextEnabled(state.conversationModalContextInstID, true);

	if (!isPaused)
	{
		GameWorldUI::onPauseChanged(true);
	}
}

static bool ShopOffersItem(const ItemDefinition &itemDef, int shopLevel, const CharacterClassDefinition &charClass, const ExeData &exeData)
{
	const auto materialQualities = [&exeData](ArenaArmorMaterialType material) -> const uint8_t *
	{
		if (material == ArenaArmorMaterialType::Plate)
		{
			return exeData.equipment.plateArmorQualities;
		}

		if (material == ArenaArmorMaterialType::Chain)
		{
			return exeData.equipment.chainArmorQualities;
		}

		if (material == ArenaArmorMaterialType::Leather)
		{
			return exeData.equipment.leatherArmorQualities;
		}

		return nullptr;
	};

	const auto materialAllowed = [&charClass](ArenaArmorMaterialType material)
	{
		if (!charClass.isArmorMaterialAllowed(material))
		{
			return false;
		}

		// 1194:7772: a Knight cannot wear leather.
		return !((charClass.originalClassIndex == 0x11) && (material == ArenaArmorMaterialType::Leather));
	};

	if (itemDef.type == ItemType::Weapon)
	{
		const int typeID = itemDef.weapon.typeID;
		if ((typeID < 0) || (typeID >= static_cast<int>(std::size(exeData.equipment.weaponQualities))))
		{
			return false;
		}

		return (exeData.equipment.weaponQualities[typeID] <= shopLevel) && charClass.isWeaponTypeAllowed(typeID);
	}

	if (itemDef.type == ItemType::Armor)
	{
		const int typeID = itemDef.armor.typeID;
		if ((typeID < 0) || (typeID >= static_cast<int>(std::size(exeData.equipment.plateArmorQualities))))
		{
			return false;
		}

		const uint8_t *qualities = materialQualities(itemDef.armor.materialType);
		if (qualities == nullptr)
		{
			return false;
		}

		return materialAllowed(itemDef.armor.materialType) && (qualities[typeID] <= shopLevel);
	}

	if (itemDef.type == ItemType::Shield)
	{
		const int typeID = itemDef.shield.armorTypeID;
		if ((typeID < 7) || (typeID >= static_cast<int>(std::size(exeData.equipment.plateArmorQualities))))
		{
			return false;
		}

		if (!charClass.isShieldTypeAllowed(typeID))
		{
			return false;
		}

		const ArenaArmorMaterialType materials[] =
		{
			ArenaArmorMaterialType::Plate,
			ArenaArmorMaterialType::Chain,
			ArenaArmorMaterialType::Leather
		};
		for (const ArenaArmorMaterialType material : materials)
		{
			const uint8_t *qualities = materialQualities(material);
			if ((qualities != nullptr) && materialAllowed(material) && (qualities[typeID] <= shopLevel))
			{
				return true;
			}
		}
	}

	return false;
}

// 2DA2:111C / 1194:4A4A / 1194:4A6B. A holiday discounts only its own shop.
// The price is multiplied by that service's factor and divided by four.
// A factor other than 0 never leaves the price at 0.
constexpr int HolidayShopTavern = 4;
constexpr int HolidayShopTemple = 5;
constexpr int HolidayShopEquipment = 6;
constexpr int HolidayShopGuild = 7;

static const uint8_t *ShopHolidayRow(int shopKind)
{
	const Game &game = *GameWorldUI::state.game;
	const uint32_t day = (game.gameState.getArenaMinutes() % 0x7E900u) / 0x5A0u;
	if (day > 0x158)
	{
		return nullptr;
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	for (int index = 0; index < 15; index++)
	{
		const int16_t holidayDay = static_cast<int16_t>(exeData.calendar.holidayDates[index]);
		if (holidayDay == static_cast<int16_t>(day))
		{
			const uint8_t *row = exeData.calendar.holidayShopFactors + (index * 6);
			return (row[0] == static_cast<uint8_t>(shopKind)) ? row : nullptr;
		}

		if (holidayDay > static_cast<int16_t>(day))
		{
			return nullptr;
		}
	}

	return nullptr;
}

static int ApplyHolidayPrice(int price, int shopKind, int serviceIndex)
{
	if (price < 0)
	{
		price = 0;
	}

	const uint8_t *row = ShopHolidayRow(shopKind);
	if ((row == nullptr) || (serviceIndex < 0) || (serviceIndex >= 6))
	{
		return price;
	}

	const uint32_t factor = row[serviceIndex];
	uint32_t adjusted = (static_cast<uint32_t>(price) * factor) >> 2;
	if ((adjusted == 0) && (factor != 0))
	{
		adjusted = 1;
	}

	return static_cast<int>(adjusted);
}

static int RangeOf(ArenaRandom &rng, int lo, int hi)
{
	const int span = hi - lo;
	if (span <= 0)
	{
		return lo;
	}

	return lo + (rng.next() % span);
}

static int StepCount(const uint8_t *table, int count, int value)
{
	int steps = 0;
	for (int i = 0; i < count; i++)
	{
		if (value < static_cast<int>(table[i]))
		{
			break;
		}

		steps++;
	}

	return steps;
}

static bool IsGeneratedGear(ItemDefinitionID id)
{
	return id >= ItemLibrary::getInstance().getBaseCount();
}

static void WriteItemName(char *dest, size_t size, const std::string &text)
{
	size_t i = 0;
	for (; (i + 1 < size) && (i < text.size()); i++)
	{
		dest[i] = text[i];
	}

	dest[i] = '\0';
}

static uint32_t ShopDoorSeed(uint16_t door)
{
	const uint32_t seed = (door & 0xFF00) | ((door & 0x00FF) >> 1);
	return (seed == 0) ? 1u : seed;
}

static int RollShopLevel(ArenaRandom &rng, ArenaCityType cityType, const ExeData &exeData)
{
	const int roll = rng.next(101);
	int index = 0;
	while (exeData.services.serviceQualityChances[index] < roll)
	{
		index++;
	}

	const Span<const std::pair<uint8_t, uint8_t>> ranges = (cityType == ArenaCityType::CityState) ? exeData.services.cityStateServiceQualities
		: (cityType == ArenaCityType::Town) ? exeData.services.townServiceQualities
		: exeData.services.villageServiceQualities;
	const int lo = ranges[index].first;
	const int hi = ranges[index].second;
	return lo + rng.next(std::max(hi - lo, 1));
}

static ShopVisitStock &StockForCurrentShop()
{
	Game &game = *GameWorldUI::state.game;
	const uint32_t citySeed = game.gameState.getLocationDefinition().city.citySeed;
	uint16_t door = 0;
	const MapDefinitionInterior &interior = game.gameState.getActiveMapDef().getSubDefinition().interior;
	if (interior.doorVoxelOffset.has_value())
	{
		door = *interior.doorVoxelOffset;
	}

	std::vector<ShopVisitStock> &shopVisits = game.gameState.getShopVisits();
	for (ShopVisitStock &visit : shopVisits)
	{
		if ((visit.citySeed == citySeed) && (visit.door == door))
		{
			return visit;
		}
	}

	ShopVisitStock created;
	created.citySeed = citySeed;
	created.door = door;
	created.gearReady = false;
	created.guildReady = false;
	shopVisits.emplace_back(std::move(created));
	return shopVisits.back();
}

static void TakeFromCurrentStock(ItemDefinitionID id)
{
	ShopVisitStock &visit = StockForCurrentShop();
	const auto drop = [id](std::vector<ItemDefinitionID> &ids)
	{
		ids.erase(std::remove(ids.begin(), ids.end(), id), ids.end());
	};
	drop(visit.weapons);
	drop(visit.armors);
	drop(visit.guild);
}

static std::string MagicGearName(const std::string &baseName, int material, int enchant, bool weapon, const ExeData &exeData)
{
	std::string name = baseName;
	if ((material >= 0) && (material < static_cast<int>(std::size(exeData.equipment.materialNames))))
	{
		name = exeData.equipment.materialNames[material] + " " + name;
	}

	const std::string *enchantNames = weapon ? exeData.equipment.weaponEnchantmentNames : exeData.equipment.armorEnchantmentNames;
	const int enchantCount = weapon ? static_cast<int>(std::size(exeData.equipment.weaponEnchantmentNames)) : static_cast<int>(std::size(exeData.equipment.armorEnchantmentNames));
	if ((enchant >= 0) && (enchant < enchantCount))
	{
		name += std::string(" of ") + enchantNames[enchant];
	}

	return name;
}

static void RollMagicQuality(ArenaRandom &rng, int level, bool weapon, uint32_t &price, uint8_t &key, int &material, int &enchant, const ExeData &exeData)
{
	material = -1;
	enchant = -1;
	const int roll = RangeOf(rng, 1, 11);
	const int kind = StepCount(exeData.equipment.enchantmentChances, 2, roll);
	const bool wantsMaterial = (kind != 1);
	const bool wantsEnchant = (kind != 0);

	if (wantsMaterial)
	{
		key = static_cast<uint8_t>(key + 10);
		const int materialRoll = RangeOf(rng, 1, 100);
		material = StepCount(exeData.equipment.materialChances, 7, materialRoll);
		key = static_cast<uint8_t>(key + material);
		const uint32_t multiplier = exeData.equipment.materialPriceMultipliers[material];
		const uint32_t scaled = (multiplier * (price & 0xFFFF)) >> 2;
		price = (scaled == 0) ? 1u : scaled;
	}

	if (wantsEnchant)
	{
		if (!wantsMaterial)
		{
			key = static_cast<uint8_t>(key + 0x14);
		}

		const uint8_t *mins = weapon ? exeData.equipment.weaponEnchantmentQualities : exeData.equipment.armorEnchantmentQualities;
		const uint16_t *bonus = weapon ? exeData.equipment.weaponEnchantmentBonusPrices : exeData.equipment.armorEnchantmentBonusPrices;
		const int count = weapon ? static_cast<int>(std::size(exeData.equipment.weaponEnchantmentQualities)) : static_cast<int>(std::size(exeData.equipment.armorEnchantmentQualities));
		bool any = false;
		for (int i = 0; i < count; i++)
		{
			any = any || (mins[i] <= level);
		}

		if (!any)
		{
			return;
		}

		int picked = 0;
		do
		{
			picked = RangeOf(rng, 0, count);
		} while (mins[picked] > level);

		enchant = picked;
		key = static_cast<uint8_t>(key + picked);
		price += bonus[picked];
	}
}

static void EnsureEquipmentMagic()
{
	ShopVisitStock &visit = StockForCurrentShop();
	if (visit.gearReady)
	{
		return;
	}

	visit.gearReady = true;
	const Game &game = *GameWorldUI::state.game;
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const CharacterClassDefinition &charClass = CharacterClassLibrary::getInstance().getDefinition(game.player.charClassDefID);
	ArenaRandom rng(ShopDoorSeed(visit.door));
	const int level = std::max(RollShopLevel(rng, game.gameState.getLocationDefinition().city.type, exeData), 0);
	RangeOf(rng, 1, 0x65);
	RangeOf(rng, 0x1E, 0x47);
	if (level < 7)
	{
		return;
	}

	ItemLibrary &itemLibrary = ItemLibrary::getInstance();
	std::vector<uint8_t> keys;
	for (int made = 0; made < level; made++)
	{
		const bool weapon = RangeOf(rng, 0, 2) != 0;
		int retries = 0;
		while (retries < 200)
		{
			uint8_t key = weapon ? static_cast<uint8_t>(10) : static_cast<uint8_t>(100);
			const int typeCount = weapon ? 18 : 11;
			const uint8_t *mins = weapon ? exeData.equipment.weaponQualities : exeData.equipment.magicArmorMinLevels;
			bool typeAllowed = false;
			for (int i = 0; i < typeCount; i++)
			{
				typeAllowed = typeAllowed || (mins[i] <= level);
			}

			if (!typeAllowed)
			{
				break;
			}

			int typeID = 0;
			do
			{
				if (weapon)
				{
					key = 10;
				}

				typeID = RangeOf(rng, 0, typeCount);
				if (!weapon)
				{
					key = 100;
				}
			} while (mins[typeID] > level);

			key = static_cast<uint8_t>(key + typeID);
			uint32_t price = weapon ? exeData.equipment.weaponBasePrices[typeID] : exeData.equipment.plateArmorBasePrices[typeID];
			int material = -1;
			int enchant = -1;
			RollMagicQuality(rng, level, weapon, price, key, material, enchant, exeData);
			const bool duplicate = (key != 0) && (std::find(keys.begin(), keys.end(), key) != keys.end());
			if (duplicate)
			{
				retries++;
				continue;
			}

			const bool usable = weapon ? charClass.isWeaponTypeAllowed(static_cast<ArenaWeaponTypeID>(typeID))
				: ((typeID >= 7) ? charClass.isShieldTypeAllowed(static_cast<ArenaArmorTypeID>(typeID)) : charClass.isArmorMaterialAllowed(ArenaArmorMaterialType::Plate));
			if (!usable)
			{
				if (weapon)
				{
					retries++;
					continue;
				}

				break;
			}

			ItemDefinitionID baseID = -1;
			for (int id = 0; id < itemLibrary.getCount(); id++)
			{
				if (IsGeneratedGear(id))
				{
					continue;
				}

				const ItemDefinition &def = itemLibrary.getDefinition(id);
				if (weapon && (def.type == ItemType::Weapon) && (def.weapon.typeID == typeID))
				{
					baseID = id;
					break;
				}

				if (!weapon && (typeID < 7) && (def.type == ItemType::Armor) && (def.armor.materialType == ArenaArmorMaterialType::Plate) && (def.armor.typeID == typeID))
				{
					baseID = id;
					break;
				}

				if (!weapon && (typeID >= 7) && (def.type == ItemType::Shield) && (def.shield.armorTypeID == typeID))
				{
					baseID = id;
					break;
				}
			}

			if (baseID < 0)
			{
				break;
			}

			ItemDefinition madeDef = itemLibrary.getDefinition(baseID);
			const std::string baseName = madeDef.getDisplayNameWithoutQty();
			const std::string fullName = MagicGearName(baseName, material, enchant, weapon, exeData);
			if (weapon)
			{
				WriteItemName(madeDef.weapon.name, std::size(madeDef.weapon.name), fullName);
				madeDef.weapon.basePrice = static_cast<int>(price);
				madeDef.weapon.materialDefID = (material < 0) ? 1000 : material;
				if (material == 0)
				{
					madeDef.weapon.damageMax = std::max(madeDef.weapon.damageMin, madeDef.weapon.damageMax - 2);
				}
				else if (material > 0)
				{
					const int bonus = static_cast<int>(exeData.equipment.materialBonuses[material]) / 5;
					madeDef.weapon.damageMin += bonus;
					madeDef.weapon.damageMax += bonus;
					if (madeDef.weapon.damageMax < madeDef.weapon.damageMin)
					{
						madeDef.weapon.damageMax = madeDef.weapon.damageMin;
					}
				}
			}
			else if (madeDef.type == ItemType::Armor)
			{
				WriteItemName(madeDef.armor.name, std::size(madeDef.armor.name), fullName);
				madeDef.armor.basePrice = static_cast<int>(price);
				madeDef.armor.plateMaterialDefID = (material >= 0) ? material : 1000;
			}
			else
			{
				WriteItemName(madeDef.shield.name, std::size(madeDef.shield.name), fullName);
				madeDef.shield.basePrice = static_cast<int>(price);
				if ((typeID >= 7) && (typeID < 11))
				{
					int shieldRating = exeData.equipment.shieldArmorClasses[typeID - 7];
					if (material >= 0)
					{
						shieldRating += exeData.equipment.materialBonuses[material];
						if (shieldRating > 0x2D)
						{
							shieldRating = 0x2D;
						}
					}

					if (shieldRating < 0)
					{
						shieldRating = 0;
					}

					madeDef.shield.armorClass = shieldRating;
					madeDef.shield.materialIndex = material;
				}
			}

			int *enchantAttribute = nullptr;
			int *enchantSpell = nullptr;
			if (madeDef.type == ItemType::Weapon)
			{
				enchantAttribute = &madeDef.weapon.enchantAttribute;
				enchantSpell = &madeDef.weapon.enchantSpell;
			}
			else if (madeDef.type == ItemType::Armor)
			{
				enchantAttribute = &madeDef.armor.enchantAttribute;
				enchantSpell = &madeDef.armor.enchantSpell;
			}
			else if (madeDef.type == ItemType::Shield)
			{
				enchantAttribute = &madeDef.shield.enchantAttribute;
				enchantSpell = &madeDef.shield.enchantSpell;
			}

			if ((enchantAttribute != nullptr) && (enchant >= 0))
			{
				const uint8_t spellByte = (weapon ? exeData.equipment.weaponEnchantmentSpells : exeData.equipment.armorEnchantmentSpells)[enchant];
				if (spellByte == 0xFF)
				{
					if (enchant < PrimaryAttributes::COUNT)
					{
						*enchantAttribute = enchant;
					}
				}
				else if (spellByte != 0xC1)
				{
					*enchantSpell = spellByte;
				}
			}

			const ItemDefinitionID id = itemLibrary.addDefinition(std::move(madeDef));
			keys.emplace_back(key);
			(weapon ? visit.weapons : visit.armors).emplace_back(id);
			break;
		}
	}
}

static void EnsureGuildMagic()
{
	ShopVisitStock &visit = StockForCurrentShop();
	if (visit.guildReady)
	{
		return;
	}

	visit.guildReady = true;
	const Game &game = *GameWorldUI::state.game;
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	ArenaRandom rng(ShopDoorSeed(visit.door));
	const int level = std::max(RollShopLevel(rng, game.gameState.getLocationDefinition().city.type, exeData), 0);
	RangeOf(rng, 0x32, 0x65);
	RangeOf(rng, 0x28, 0x51);
	if (level < 3)
	{
		return;
	}

	ItemLibrary &itemLibrary = ItemLibrary::getInstance();
	const auto firstAbove = [](const uint8_t *table, int count, int value) -> int
	{
		for (int i = 0; i < count; i++)
		{
			if (value < static_cast<int>(table[i]))
			{
				return i;
			}
		}

		return -1;
	};
	const auto rollAllowed = [&rng](int shopLevel, const uint8_t *mins, int count) -> int
	{
		bool any = false;
		for (int i = 0; i < count; i++)
		{
			any = any || (static_cast<int>(mins[i]) <= shopLevel);
		}

		if (!any)
		{
			return -1;
		}

		int picked = 0;
		do
		{
			picked = RangeOf(rng, 0, count);
		} while (static_cast<int>(mins[picked]) > shopLevel);

		return picked;
	};

	std::vector<uint16_t> keys;
	int tries = 0;
	int left = level;
	while ((left > 0) && (tries < 200))
	{
		const int kind = RangeOf(rng, 0, 3);
		uint16_t key = 0;
		uint32_t price = 0;
		ItemDefinition def;
		bool made = false;
		if (kind == 0)
		{
			// 1194:B566. A spell trinket: kind, then one of three spell lists, then charges.
			const int sub = firstAbove(exeData.equipment.spellcastingItemCumulativeChances, static_cast<int>(std::size(exeData.equipment.spellcastingItemCumulativeChances)), rng.next(100));
			const int variant = RangeOf(rng, 0, 3);
			const uint8_t *mins = exeData.equipment.spellcastingItemAttackSpellQualities;
			const uint8_t *spells = exeData.equipment.spellcastingItemAttackSpellSpells;
			const uint16_t *perCharge = exeData.equipment.spellcastingItemAttackSpellPricesPerCharge;
			const std::string *spellNames = exeData.equipment.spellcastingItemAttackSpellNames;
			int spellCount = static_cast<int>(std::size(exeData.equipment.spellcastingItemAttackSpellQualities));
			int variantKey = 5;
			if (variant == 1)
			{
				mins = exeData.equipment.spellcastingItemDefensiveSpellQualities;
				spells = exeData.equipment.spellcastingItemDefensiveSpellSpells;
				perCharge = exeData.equipment.spellcastingItemDefensiveSpellPricesPerCharge;
				spellNames = exeData.equipment.spellcastingItemDefensiveSpellNames;
				spellCount = static_cast<int>(std::size(exeData.equipment.spellcastingItemDefensiveSpellQualities));
				variantKey = 10;
			}
			else if (variant == 2)
			{
				mins = exeData.equipment.spellcastingItemMiscSpellQualities;
				spells = exeData.equipment.spellcastingItemMiscSpellSpells;
				perCharge = exeData.equipment.spellcastingItemMiscSpellPricesPerCharge;
				spellNames = exeData.equipment.spellcastingItemMiscSpellNames;
				spellCount = static_cast<int>(std::size(exeData.equipment.spellcastingItemMiscSpellQualities));
				variantKey = 15;
			}

			const int spellIndex = (sub < 0) ? -1 : rollAllowed(level, mins, spellCount);
			if ((sub >= 0) && (spellIndex >= 0))
			{
				key = static_cast<uint16_t>(10 + sub + variantKey);
				if (variant != 2)
				{
					key = static_cast<uint16_t>(key + spellIndex);
				}

				const int charges = RangeOf(rng, exeData.equipment.spellcastingItemChargeRanges[sub].first, exeData.equipment.spellcastingItemChargeRanges[sub].second);
				const uint16_t added = static_cast<uint16_t>(static_cast<uint16_t>(charges) * perCharge[spellIndex]);
				price = static_cast<uint32_t>(exeData.equipment.spellcastingItemBasePrices[sub]) + added;
				const std::string fullName = exeData.equipment.spellcastingItemNames[sub] + " " + spellNames[spellIndex];
				def.init(ItemType::Trinket);
				def.trinket.init(fullName.c_str(), static_cast<ArenaTrinketTypeID>(sub), static_cast<int>(price), exeData.equipment.spellcastingItemNames[sub].c_str(), spells[spellIndex]);
				def.trinket.charges = charges;
				made = true;
			}
		}
		else if (kind == 1)
		{
			// 1194:B617. An attribute item. Below shop level 7 the original makes none.
			if (level >= 7)
			{
				const int sub = firstAbove(exeData.equipment.enhancementItemCumulativeChances, static_cast<int>(std::size(exeData.equipment.enhancementItemCumulativeChances)), rng.next(100));
				const int attribute = (sub < 0) ? -1 : rollAllowed(level, exeData.equipment.enhancementItemAttributeQualities, static_cast<int>(std::size(exeData.equipment.enhancementItemAttributeQualities)));
				if ((sub >= 0) && (attribute >= 0))
				{
					key = static_cast<uint16_t>(100 + sub + attribute);
					price = static_cast<uint32_t>(exeData.equipment.enhancementItemAttributePrices[attribute]) + exeData.equipment.enhancementItemBasePrices[sub];
					const std::string fullName = exeData.equipment.enhancementItemNames[sub] + " " + exeData.equipment.enhancementItemAttributeNames[attribute];
					def.init(ItemType::Accessory);
					const int grantedAttribute = (exeData.equipment.enhancementItemAttributeEffects[attribute] == 0xFF) ? attribute : -1;
					def.accessory.initAttribute(fullName.c_str(), static_cast<ArenaAccessoryTypeID>(sub), exeData.equipment.enhancementItemNames[sub].c_str(), -1, static_cast<int>(price), static_cast<PrimaryAttributeID>(grantedAttribute));
					made = true;
				}
			}
		}
		else
		{
			// 1194:B6B0. A material piece. The grade's price word times 50, kept in 16 bits.
			const int sub = std::min(RangeOf(rng, 0, 4), 3);
			int grade = firstAbove(exeData.equipment.armorClassItemGradeSteps, static_cast<int>(std::size(exeData.equipment.armorClassItemGradeSteps)), RangeOf(rng, 0x4C, 0x64));
			if (grade < 0)
			{
				grade = static_cast<int>(std::size(exeData.equipment.armorClassItemGradeSteps)) - 1;
			}

			key = static_cast<uint16_t>(1000 + sub + grade);
			const uint16_t priced = static_cast<uint16_t>(exeData.equipment.armorClassItemMaterialPriceMultipliers[grade] * 50);
			price = priced;
			const int material = grade + 3;
			const std::string fullName = exeData.equipment.materialNames[material] + " " + exeData.equipment.enhancementItemNames[sub];
			def.init(ItemType::Accessory);
			const int protection = exeData.equipment.materialBonuses[material];
			def.accessory.initArmor(fullName.c_str(), static_cast<ArenaAccessoryTypeID>(sub), exeData.equipment.enhancementItemNames[sub].c_str(), material, static_cast<int>(price), protection);
			made = true;
		}

		const bool keyNew = made && (std::find(keys.begin(), keys.end(), key) == keys.end());
		if (keyNew)
		{
			keys.emplace_back(key);
			visit.guild.emplace_back(itemLibrary.addDefinition(std::move(def)));
			left--;
		}
		else
		{
			tries++;
		}
	}

	std::sort(visit.guild.begin(), visit.guild.end(), [&itemLibrary](ItemDefinitionID a, ItemDefinitionID b)
	{
		return itemLibrary.getDefinition(a).getGoldValue() < itemLibrary.getDefinition(b).getGoldValue();
	});
}

void GameWorldUI::showConversationListBox(ConversationListBoxType listBoxType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	InputManager &inputManager = game.inputManager;
	UiManager &uiManager = game.uiManager;
	DialogueManager &dialogueManager = game.dialogueManager;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;
	uiManager.clearContextElements(state.conversationModalContextInstID, inputManager, renderer);

	const GameState &gameState = game.gameState;
	const MapType mapType = gameState.getActiveMapType();
	const Player &player = game.player;
	const BinaryAssetLibrary &binaryAssetLibrary = BinaryAssetLibrary::getInstance();
	const ArenaTypes::Spellsg &standardSpells = binaryAssetLibrary.getStandardSpells();
	const ExeData &exeData = binaryAssetLibrary.getExeData();
	const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
	const VoxelChunkManager &voxelChunkManager = game.sceneManager.voxelChunkManager;

	const GameWorldPopUpClosedCallback returnToCitizenMessageBoxCallback = GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::Citizen);
	const GameWorldPopUpClosedCallback returnToEquipmentStoreMessageBoxCallback = GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::Equipment);
	const GameWorldPopUpClosedCallback returnToMagesGuildMessageBoxCallback = GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::MagesGuild);
	const GameWorldPopUpClosedCallback returnToTavernMessageBoxCallback = GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::Tavern);
	const GameWorldPopUpClosedCallback returnToTempleMessageBoxCallback = GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::Temple);

	constexpr int sceneViewCenterY = ArenaRenderUtils::SCENE_VIEW_HEIGHT / 2;
	constexpr int barterViewCenterY = 122 / 2;

	int listBoxImageY = barterViewCenterY;
	UiPivotType listBoxImagePivotType = UiPivotType::Middle;
	std::string listBoxTextureName;
	Int2 listBoxPositionOffset;
	std::string listBoxFontName;
	int listBoxTextureWidth = 0;
	int listBoxTextureHeight = 0;
	std::vector<int> listBoxColumnPixelXOffsets = { 0 };
	Int2 listBoxButtonUpPositionOffset;
	Int2 listBoxButtonDownPositionOffset;
	std::vector<std::vector<std::string>> listBoxItemTextColumns;
	std::vector<UiListBoxItemCallback> listBoxItemCallbacks;
	bool shouldShowPlayerGold = true;

	switch (listBoxType)
	{
	case ConversationListBoxType::CitizenWhereIs:
	{
		listBoxImageY = 0;
		listBoxImagePivotType = UiPivotType::Top;
		listBoxTextureName = ArenaTextureName::PopUp11;
		listBoxPositionOffset = Int2(28, 20);
		listBoxFontName = ArenaFontName::Arena;
		listBoxTextureWidth = 185;
		listBoxTextureHeight = 81;
		listBoxButtonUpPositionOffset = Int2(9, 7);
		listBoxButtonDownPositionOffset = Int2(9, 102);
		shouldShowPlayerGold = false;

		const double ceilingScale = gameState.getActiveCeilingScale();
		const WorldInt3 playerWorldVoxel = VoxelUtils::pointToVoxel(player.getEyePosition(), ceilingScale);

		if (state.dialogueWhereIsDetailEntries.empty())
		{
			std::vector<DialogueDirectionsEntry> directionsEntries;
			if (mapType == MapType::City)
			{
				directionsEntries = dialogueManager.cityDirectionsEntries;
			}
			else if (mapType == MapType::Wilderness)
			{
				directionsEntries = dialogueManager.wildernessDirectionsEntries;
			}

			for (int i = 0; i < static_cast<int>(directionsEntries.size()); i++)
			{
				const DialogueDirectionsEntry &directionsEntry = directionsEntries[i];
				listBoxItemTextColumns.emplace_back(std::vector<std::string> { directionsEntry.displayString });
				listBoxItemCallbacks.emplace_back(GameWorldUI::makeDirectionsEntryCallback(directionsEntry));
			}

			// 1194:DF7F. While a piece is sought and its person not yet answered, the piece's place is the tenth entry (1C7E).
			if (player.staffDreamPending && !player.staffParchment && !player.staffAgreed && (player.staffPieces >= 0) && (player.staffPieces < 8))
			{
				const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
				listBoxItemTextColumns.emplace_back(std::vector<std::string> { exeData.equipment.staffDungeonNames[player.staffPieces] });
				listBoxItemCallbacks.emplace_back([](MouseButtonType)
				{
					GameWorldUI::onStaffPlaceAsked();
				});
			}
		}
		else
		{
			for (const DialogueDirectionsDetailEntry &detailEntry : state.dialogueWhereIsDetailEntries)
			{
				listBoxItemTextColumns.emplace_back(std::vector<std::string> { detailEntry.buildingName });
				listBoxItemCallbacks.emplace_back(GameWorldUI::makeDirectionsDetailEntryCallback(detailEntry));
			}

			state.dialogueWhereIsDetailEntries.clear();
		}

		break;
	}
	case ConversationListBoxType::EquipmentWeapons:
	{
		listBoxTextureName = ArenaTextureName::PopUp3;
		listBoxPositionOffset = Int2(30, 28);
		listBoxFontName = ArenaFontName::Teeny;
		listBoxTextureWidth = 275;
		listBoxTextureHeight = 72;
		listBoxColumnPixelXOffsets = { 0, 170, 197, 218, 253 };
		listBoxButtonUpPositionOffset = Int2(9, 9);
		listBoxButtonDownPositionOffset = Int2(9, 104);

		const int shopLevel = std::max(GameWorldUI::getCurrentServiceQuality(game.arenaRandom), 0);
		const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
		EnsureEquipmentMagic();
		std::vector<ItemDefinitionID> sourceItemDefIDs;
		for (int id = 0; id < itemLibrary.getCount(); id++)
		{
			if (IsGeneratedGear(id))
			{
				continue;
			}

			const ItemDefinition &itemDef = itemLibrary.getDefinition(id);
			if (ShopOffersItem(itemDef, shopLevel, charClassDef, exeData) && (itemDef.type == ItemType::Weapon))
			{
				sourceItemDefIDs.emplace_back(id);
			}
		}

		for (const ItemDefinitionID magicID : StockForCurrentShop().weapons)
		{
			sourceItemDefIDs.emplace_back(magicID);
		}
		std::sort(sourceItemDefIDs.begin(), sourceItemDefIDs.end(), [&itemLibrary](ItemDefinitionID a, ItemDefinitionID b)
		{
			return itemLibrary.getDefinition(a).getGoldValue() < itemLibrary.getDefinition(b).getGoldValue();
		});

		for (const ItemDefinitionID sourceItemDefID : sourceItemDefIDs)
		{
			const ItemDefinition &sourceItemDef = itemLibrary.getDefinition(sourceItemDefID);
			const WeaponItemDefinition &sourceWeaponDef = sourceItemDef.weapon;
			const std::string weaponDisplayName = sourceItemDef.getDisplayNameWithoutQty();
			const int weaponHandedness = sourceWeaponDef.handCount;
			const double weaponWeightKgs = sourceItemDef.getWeight();
			const int weaponPrice = ApplyHolidayPrice(sourceItemDef.getGoldValue(), HolidayShopEquipment, 2);

			const std::string weaponHandednessString = String::format("%-8d", weaponHandedness);
			const std::string weaponWeightString = String::format("%-.1f", weaponWeightKgs);
			const std::string weaponPriceString = String::format("%10d", weaponPrice);
			const std::string weaponPriceUnitString = "gp";
			std::vector<std::string> weaponTextColumns = { weaponDisplayName, weaponHandednessString, weaponWeightString, weaponPriceString, weaponPriceUnitString };
			listBoxItemTextColumns.emplace_back(std::move(weaponTextColumns));

			listBoxItemCallbacks.emplace_back(GameWorldUI::makeShopkeeperItemPurchaseCallback(sourceItemDefID, weaponPrice, ConversationMessageBoxType::Equipment));
		}

		break;
	}
	case ConversationListBoxType::EquipmentArmor:
	{
		listBoxTextureName = ArenaTextureName::PopUp4;
		listBoxPositionOffset = Int2(30, 28);
		listBoxFontName = ArenaFontName::Teeny;
		listBoxTextureWidth = 275;
		listBoxTextureHeight = 72;
		listBoxColumnPixelXOffsets = { 0, 154, 203, 218, 253 };
		listBoxButtonUpPositionOffset = Int2(9, 9);
		listBoxButtonDownPositionOffset = Int2(9, 104);

		const int shopLevel = std::max(GameWorldUI::getCurrentServiceQuality(game.arenaRandom), 0);
		const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
		EnsureEquipmentMagic();
		std::vector<ItemDefinitionID> sourceItemDefIDs;
		for (int id = 0; id < itemLibrary.getCount(); id++)
		{
			if (IsGeneratedGear(id))
			{
				continue;
			}

			const ItemDefinition &itemDef = itemLibrary.getDefinition(id);
			if (ShopOffersItem(itemDef, shopLevel, charClassDef, exeData) && ((itemDef.type == ItemType::Armor) || (itemDef.type == ItemType::Shield)))
			{
				sourceItemDefIDs.emplace_back(id);
			}
		}

		for (const ItemDefinitionID magicID : StockForCurrentShop().armors)
		{
			sourceItemDefIDs.emplace_back(magicID);
		}
		std::sort(sourceItemDefIDs.begin(), sourceItemDefIDs.end(), [&itemLibrary](ItemDefinitionID a, ItemDefinitionID b)
		{
			return itemLibrary.getDefinition(a).getGoldValue() < itemLibrary.getDefinition(b).getGoldValue();
		});

		for (const ItemDefinitionID sourceItemDefID : sourceItemDefIDs)
		{
			const ItemDefinition &sourceItemDef = itemLibrary.getDefinition(sourceItemDefID);
			const ArmorItemDefinition &sourceArmorDef = sourceItemDef.armor;
			const std::string armorDisplayName = sourceItemDef.getDisplayNameWithoutQty();
			const double armorWeightKgs = sourceItemDef.getWeight();
			const int armorPrice = ApplyHolidayPrice(sourceItemDef.getGoldValue(), HolidayShopEquipment, 3);

			DebugAssertIndex(exeData.equipment.bodyPartNames, sourceArmorDef.typeID);
			const std::string armorProtectedBodyPartString = exeData.equipment.bodyPartNames[sourceArmorDef.typeID];
			const std::string armorWeightString = String::format("%-.1f", armorWeightKgs);
			const std::string armorPriceString = String::format("%10d", armorPrice);
			const std::string armorPriceUnitString = "gp";
			std::vector<std::string> armorTextColumns = { armorDisplayName, armorProtectedBodyPartString, armorWeightString, armorPriceString, armorPriceUnitString };
			listBoxItemTextColumns.emplace_back(std::move(armorTextColumns));

			listBoxItemCallbacks.emplace_back(GameWorldUI::makeShopkeeperItemPurchaseCallback(sourceItemDefID, armorPrice, ConversationMessageBoxType::Equipment));
		}

		break;
	}
	case ConversationListBoxType::EquipmentSell:
	{
		listBoxTextureName = ArenaTextureName::ContainerInventory;
		listBoxPositionOffset = Int2(29, 24);
		listBoxFontName = ArenaFontName::Teeny;
		listBoxTextureWidth = 155;
		listBoxTextureHeight = 56;
		listBoxButtonUpPositionOffset = Int2(9, 9);
		listBoxButtonDownPositionOffset = Int2(9, 82);

		std::vector<int> playerInventorySlotIndices;
		for (int i = 0; i < player.inventory.getTotalSlotCount(); i++)
		{
			const ItemInstance &itemInst = player.inventory.getSlot(i);
			if (itemInst.isValid())
			{
				playerInventorySlotIndices.emplace_back(i);
			}
		}

		for (const int inventorySlotIndex : playerInventorySlotIndices)
		{
			const ItemInstance &sourceItemInst = player.inventory.getSlot(inventorySlotIndex);
			const ItemDefinition &sourceItemDef = itemLibrary.getDefinition(sourceItemInst.defID);
			listBoxItemTextColumns.emplace_back(std::vector<std::string> { sourceItemDef.getDisplayNameWithoutQty() });
			listBoxItemCallbacks.emplace_back(GameWorldUI::makeShopkeeperItemSellCallback(inventorySlotIndex));
		}

		break;
	}
	case ConversationListBoxType::EquipmentRepair:
	{
		listBoxTextureName = ArenaTextureName::ContainerInventory;
		listBoxPositionOffset = Int2(29, 24);
		listBoxFontName = ArenaFontName::Teeny;
		listBoxTextureWidth = 155;
		listBoxTextureHeight = 56;
		listBoxButtonUpPositionOffset = Int2(9, 9);
		listBoxButtonDownPositionOffset = Int2(9, 82);

		std::vector<int> playerInventorySlotIndices;
		for (int i = 0; i < player.inventory.getTotalSlotCount(); i++)
		{
			const ItemInstance &itemInst = player.inventory.getSlot(i);
			if (itemInst.isValid())
			{
				playerInventorySlotIndices.emplace_back(i);
			}
		}

		for (const int inventorySlotIndex : playerInventorySlotIndices)
		{
			const ItemInstance &sourceItemInst = player.inventory.getSlot(inventorySlotIndex);
			const ItemDefinition &sourceItemDef = itemLibrary.getDefinition(sourceItemInst.defID);
			listBoxItemTextColumns.emplace_back(std::vector<std::string> { sourceItemDef.getShownName(sourceItemInst.identified, sourceItemInst.stackAmount) });
			listBoxItemCallbacks.emplace_back(GameWorldUI::makeShopkeeperItemRepairCallback(inventorySlotIndex));
		}

		break;
	}
	case ConversationListBoxType::MagesGuildPotions:
	{
		listBoxTextureName = ArenaTextureName::ContainerInventory;
		listBoxPositionOffset = Int2(29, 24);
		listBoxFontName = ArenaFontName::Teeny;
		listBoxTextureWidth = 150;
		listBoxTextureHeight = 56;
		listBoxColumnPixelXOffsets = { 0, 123 };
		listBoxButtonUpPositionOffset = Int2(9, 9);
		listBoxButtonDownPositionOffset = Int2(9, 82);

		const std::vector<ItemDefinitionID> sourceItemDefIDs = itemLibrary.getDefinitionIDsIf(
			[](const ItemDefinition &itemDef)
		{
			return itemDef.type == ItemType::Consumable;
		});

		for (const ItemDefinitionID sourceItemDefID : sourceItemDefIDs)
		{
			const ItemDefinition &sourceItemDef = itemLibrary.getDefinition(sourceItemDefID);
			const std::string consumableDisplayName = String::format("%.28s", sourceItemDef.getDisplayNameWithoutQty().c_str());
			const int consumableGoldPrice = ApplyHolidayPrice(sourceItemDef.getGoldValue(), HolidayShopGuild, 5);
			const std::string consumableGoldPriceString = String::format("%d gp", consumableGoldPrice);
			listBoxItemTextColumns.emplace_back(std::vector<std::string> { consumableDisplayName, consumableGoldPriceString });
			listBoxItemCallbacks.emplace_back(GameWorldUI::makeShopkeeperItemPurchaseCallback(sourceItemDefID, consumableGoldPrice, ConversationMessageBoxType::MagesGuild));
		}

		break;
	}
	case ConversationListBoxType::MagesGuildMagicItems:
	{
		listBoxTextureName = ArenaTextureName::PopUp7;
		listBoxPositionOffset = Int2(30, 28);
		listBoxFontName = ArenaFontName::Teeny;
		listBoxTextureWidth = 270;
		listBoxTextureHeight = 72;
		listBoxColumnPixelXOffsets = { 0, 180 };
		listBoxButtonUpPositionOffset = Int2(9, 9);
		listBoxButtonDownPositionOffset = Int2(9, 104);

		EnsureGuildMagic();
		const std::vector<ItemDefinitionID> sourceItemDefIDs = StockForCurrentShop().guild;

		for (const ItemDefinitionID sourceItemDefID : sourceItemDefIDs)
		{
			const ItemDefinition &sourceItemDef = itemLibrary.getDefinition(sourceItemDefID);
			const std::string sourceItemDisplayName = String::format("%.30s", sourceItemDef.getDisplayNameWithoutQty().c_str());
			const int sourceItemGoldPrice = ApplyHolidayPrice(sourceItemDef.getGoldValue(), HolidayShopGuild, 4);

			const std::string sourceItemGoldPriceString = String::format("%d gp", sourceItemGoldPrice);
			listBoxItemTextColumns.emplace_back(std::vector<std::string> { sourceItemDisplayName, sourceItemGoldPriceString });
			listBoxItemCallbacks.emplace_back(GameWorldUI::makeShopkeeperItemPurchaseCallback(sourceItemDefID, sourceItemGoldPrice, ConversationMessageBoxType::MagesGuild));
		}

		break;
	}
	case ConversationListBoxType::MagesGuildSpells:
	{
		listBoxTextureName = ArenaTextureName::ContainerInventory;
		listBoxPositionOffset = Int2(29, 24);
		listBoxFontName = ArenaFontName::Teeny;
		listBoxTextureWidth = 150;
		listBoxTextureHeight = 56;
		listBoxColumnPixelXOffsets = { 0, 108 };
		listBoxButtonUpPositionOffset = Int2(9, 9);
		listBoxButtonDownPositionOffset = Int2(9, 82);

		// 1194:A87E. The guild sells the first 47 named spells whose price
		// (twice the cost, in 16 bits) is at most the shop level times 250.
		ArenaRandom &arenaRandom = game.arenaRandom;
		const int shopLevel = std::max(GameWorldUI::getCurrentServiceQuality(arenaRandom), 1);
		const int maxPrice = shopLevel * 250;

		struct GuildSpell
		{
			int index;
			int price;
			std::string name;
		};

		std::vector<GuildSpell> guildSpells;
		const int soldSpellCount = std::min(0x2F, Player::StandardSpellCount);
		for (int i = 0; i < soldSpellCount; i++)
		{
			const ArenaTypes::SpellData &spellData = standardSpells[i];
			if (spellData.name[0] == '\0')
			{
				continue;
			}

			const int fullPrice = static_cast<uint16_t>(spellData.cost << 1);
			if (fullPrice > maxPrice)
			{
				continue;
			}

			// 1194:A8E4. The list is filtered on the doubled cost. On the guild's
			// holiday the haggle starts at the cost itself, not at that doubled price.
			const auto nameEnd = std::find(spellData.name.begin(), spellData.name.end(), '\0');
			GuildSpell guildSpell;
			guildSpell.index = i;
			guildSpell.price = (ShopHolidayRow(HolidayShopGuild) != nullptr) ? static_cast<int>(spellData.cost) : fullPrice;
			guildSpell.name.assign(spellData.name.begin(), nameEnd);
			guildSpells.emplace_back(std::move(guildSpell));
		}

		std::sort(guildSpells.begin(), guildSpells.end(), [](const GuildSpell &a, const GuildSpell &b)
		{
			if (a.price != b.price)
			{
				return a.price < b.price;
			}

			return a.index < b.index;
		});

		for (const GuildSpell &guildSpell : guildSpells)
		{
			const std::string spellName = String::format("%.18s", guildSpell.name.c_str());
			const std::string priceText = String::format("%d gp", guildSpell.price);
			listBoxItemTextColumns.emplace_back(std::vector<std::string> { spellName, priceText });
			listBoxItemCallbacks.emplace_back(GameWorldUI::makeMagesGuildSpellPurchaseCallback(guildSpell.index, guildSpell.price));
		}

		break;
	}
	case ConversationListBoxType::TavernDrinks:
	{
		listBoxTextureName = ArenaTextureName::PopUp5;
		listBoxPositionOffset = Int2(29, 24);
		listBoxFontName = ArenaFontName::Arena;
		listBoxTextureWidth = 155;
		listBoxTextureHeight = 54;
		listBoxColumnPixelXOffsets = { 0, 120 };
		listBoxButtonUpPositionOffset = Int2(9, 9);
		listBoxButtonDownPositionOffset = Int2(9, 82);

		Span<const std::string> drinkNames = exeData.services.tavernDrinks;
		Span<const uint8_t> drinkGoldPrices = exeData.services.tavernDrinkGoldPrices;

		const LocationDefinition &locationDef = gameState.getLocationDefinition();
		const LocationCityDefinition &locationCityDef = locationDef.city;
		ArenaRandom tempRandom(locationCityDef.citySeed); // @todo use interior seed from the entrance XY

		constexpr int maxAvailableDrinkCount = 10;
		std::vector<int> availableDrinkIndices(drinkNames.getCount());
		std::iota(availableDrinkIndices.begin(), availableDrinkIndices.end(), 0);
		RandomUtils::shuffle<int>(availableDrinkIndices, tempRandom);
		availableDrinkIndices.resize(maxAvailableDrinkCount);

		for (int i = 0; i < static_cast<int>(availableDrinkIndices.size()); i++)
		{
			const int drinkIndex = availableDrinkIndices[i];
			const std::string &drinkName = drinkNames[drinkIndex];
			const int drinkGoldPrice = ApplyHolidayPrice(drinkGoldPrices[drinkIndex], HolidayShopTavern, 2);
			const std::string drinkNameTruncated = String::format("%.22s", drinkName.c_str());
			const std::string drinkGoldPriceString = String::format("%d gp", drinkGoldPrice);
			listBoxItemTextColumns.emplace_back(std::vector<std::string> { drinkNameTruncated, drinkGoldPriceString });
			listBoxItemCallbacks.emplace_back(GameWorldUI::makeTavernDrinkPurchaseCallback(drinkName, drinkGoldPrice));
		}

		break;
	}
	case ConversationListBoxType::TavernRooms:
	{
		listBoxTextureName = ArenaTextureName::ContainerInventory;
		listBoxPositionOffset = Int2(29, 36);
		listBoxFontName = ArenaFontName::A;
		listBoxTextureWidth = 170;
		listBoxTextureHeight = 44;
		listBoxColumnPixelXOffsets = { 0, 112 };
		listBoxButtonUpPositionOffset = Int2(9, 9);
		listBoxButtonDownPositionOffset = Int2(9, 82);

		Span<const std::string> roomTypeNames = exeData.services.tavernRoomTypes;
		constexpr int roomGoldPricesPerDay[] = { 10, 20, 35, 50, 75 }; // @todo get from ExeData

		for (int i = 0; i < roomTypeNames.getCount(); i++)
		{
			const int roomType = i;
			const std::string roomTypeName = String::format("%.13s", roomTypeNames[i].c_str());
			const int baseRoomGoldPrice = roomGoldPricesPerDay[i];
			const int roomRentDayCount = 1;
			const int calculatedRoomGoldPrice = ApplyHolidayPrice(baseRoomGoldPrice * roomRentDayCount, HolidayShopTavern, 3);
			const std::string roomGoldPriceString = String::format("%d gp", calculatedRoomGoldPrice);
			listBoxItemTextColumns.emplace_back(std::vector<std::string> { roomTypeName, roomGoldPriceString });
			listBoxItemCallbacks.emplace_back(GameWorldUI::makeTavernRoomPurchaseCallback(roomType, calculatedRoomGoldPrice));
		}

		break;
	}
	default:
		DebugNotImplemented();
		break;
	}

	const TextureAsset listBoxTextureAsset(listBoxTextureName);
	const TextureAsset listBoxPaletteAsset = GameWorldUiView::getPaletteTextureAsset();
	const UiTextureID listBoxTextureID = uiManager.getOrAddTexture(listBoxTextureAsset, listBoxPaletteAsset, textureManager, renderer);

	UiElementInitInfo listBoxImageElementInitInfo;
	listBoxImageElementInitInfo.name = "GameWorldConversationModalListBoxImage";
	listBoxImageElementInitInfo.position = Int2(ArenaRenderUtils::SCREEN_WIDTH / 2, listBoxImageY);
	listBoxImageElementInitInfo.pivotType = listBoxImagePivotType;
	const UiElementInstanceID listBoxImageElementInstID = uiManager.createImage(listBoxImageElementInitInfo, listBoxTextureID, state.conversationModalContextInstID, renderer);
	const Rect listBoxImageGlobalRect = uiManager.getTransformGlobalRect(listBoxImageElementInstID);

	UiElementInitInfo listBoxElementInitInfo;
	listBoxElementInitInfo.name = ConversationModalListBoxElementName;
	listBoxElementInitInfo.position = listBoxImageGlobalRect.getTopLeft() + listBoxPositionOffset;
	listBoxElementInitInfo.pivotType = UiPivotType::TopLeft;
	listBoxElementInitInfo.drawOrder = 1;

	UiListBoxInitInfo listBoxInitInfo;
	listBoxInitInfo.textureWidth = listBoxTextureWidth;
	listBoxInitInfo.textureHeight = listBoxTextureHeight;
	listBoxInitInfo.columnPixelXOffsets = listBoxColumnPixelXOffsets;
	listBoxInitInfo.itemPixelSpacing = 0;
	listBoxInitInfo.fontName = listBoxFontName;
	listBoxInitInfo.defaultTextColor = Color(190, 113, 0);
	listBoxInitInfo.highlightedTextColor = Color(251, 239, 77);
	const UiElementInstanceID listBoxElementInstID = uiManager.createListBox(listBoxElementInitInfo, listBoxInitInfo, state.conversationModalContextInstID, renderer);

	for (int i = 0; i < static_cast<int>(listBoxItemTextColumns.size()); i++)
	{
		UiListBoxItem listBoxItem;
		listBoxItem.textColumns = listBoxItemTextColumns[i];
		listBoxItem.callback = listBoxItemCallbacks[i];
		uiManager.insertBackListBoxItem(listBoxElementInstID, std::move(listBoxItem));
	}

	UiButtonCallback listBoxUpButtonCallback = [&uiManager, listBoxElementInstID](MouseButtonType)
	{
		uiManager.scrollListBoxUp(listBoxElementInstID);
	};

	UiButtonCallback listBoxDownButtonCallback = [&uiManager, listBoxElementInstID](MouseButtonType)
	{
		uiManager.scrollListBoxDown(listBoxElementInstID);
	};

	UiElementInitInfo listBoxUpButtonElementInitInfo;
	listBoxUpButtonElementInitInfo.name = "GameWorldConversationModalListBoxUpButton";
	listBoxUpButtonElementInitInfo.position = listBoxImageGlobalRect.getTopLeft() + listBoxButtonUpPositionOffset;
	listBoxUpButtonElementInitInfo.sizeType = UiTransformSizeType::Manual;
	listBoxUpButtonElementInitInfo.size = Int2(9, 9);

	UiButtonInitInfo listBoxUpButtonInitInfo;
	listBoxUpButtonInitInfo.callback = listBoxUpButtonCallback;
	uiManager.createButton(listBoxUpButtonElementInitInfo, listBoxUpButtonInitInfo, state.conversationModalContextInstID);

	UiElementInitInfo listBoxDownButtonElementInitInfo;
	listBoxDownButtonElementInitInfo.name = "GameWorldConversationModalListBoxDownButton";
	listBoxDownButtonElementInitInfo.position = listBoxImageGlobalRect.getTopLeft() + listBoxButtonDownPositionOffset;
	listBoxDownButtonElementInitInfo.sizeType = UiTransformSizeType::Manual;
	listBoxDownButtonElementInitInfo.size = listBoxUpButtonElementInitInfo.size;

	UiButtonInitInfo listBoxDownButtonInitInfo;
	listBoxDownButtonInitInfo.callback = listBoxDownButtonCallback;
	uiManager.createButton(listBoxDownButtonElementInitInfo, listBoxDownButtonInitInfo, state.conversationModalContextInstID);

	UiElementInitInfo backButtonElementInitInfo;
	backButtonElementInitInfo.name = "GameWorldConversationModalBackButton";
	backButtonElementInitInfo.sizeType = UiTransformSizeType::Manual;
	backButtonElementInitInfo.size = Int2(ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT);

	UiButtonInitInfo backButtonInitInfo;
	backButtonInitInfo.mouseButtonFlags = MouseButtonTypeFlags(MouseButtonType::Right);
	if (listBoxType == ConversationListBoxType::EquipmentRepair)
	{
		backButtonInitInfo.callback = [](MouseButtonType)
		{
			GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Equipment);
		};
	}
	else
	{
		backButtonInitInfo.callback = GameWorldUI::onCloseConversationButtonSelected;
	}
	uiManager.createButton(backButtonElementInitInfo, backButtonInitInfo, state.conversationModalContextInstID);

	InputActionCallback backInputActionCallback = [listBoxType](const InputActionCallbackValues &values)
	{
		if (values.performed)
		{
			if (listBoxType == ConversationListBoxType::EquipmentRepair)
			{
				GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Equipment);
			}
			else
			{
				GameWorldUI::onCloseConversationButtonSelected(MouseButtonType::Right);
			}
		}
	};

	uiManager.addInputActionListener(InputActionName::Back, backInputActionCallback, ContextName_ConversationModal, inputManager);

	MouseScrollChangedCallback mouseScrollChangedListener = [&uiManager, listBoxElementInstID](Game &game, MouseWheelScrollType type, Int2 position)
	{
		if (type == MouseWheelScrollType::Down)
		{
			uiManager.scrollListBoxDown(listBoxElementInstID);
		}
		else if (type == MouseWheelScrollType::Up)
		{
			uiManager.scrollListBoxUp(listBoxElementInstID);
		}
	};

	uiManager.addMouseScrollChangedListener(mouseScrollChangedListener, ContextName_ConversationModal, inputManager);

	GameWorldUI::setShopkeeperPlayerGoldVisible(shouldShowPlayerGold);

	uiManager.setContextEnabled(state.conversationModalContextInstID, true);
}

void GameWorldUI::showShopkeeperBackground(const char *titleText)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	InputManager &inputManager = game.inputManager;
	UiManager &uiManager = game.uiManager;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;
	uiManager.clearContextElements(state.shopkeeperBgContextInstID, inputManager, renderer);

	const bool shouldUseSmallerFont = std::strlen(titleText) >= 32;
	std::string fontName = ArenaFontName::C;
	if (shouldUseSmallerFont)
	{
		fontName = ArenaFontName::Arena;
	}

	UiElementInitInfo titleTextBoxElementInitInfo;
	titleTextBoxElementInitInfo.name = "GameWorldShopkeeperBackgroundTitleTextBox";
	titleTextBoxElementInitInfo.position = Int2(ArenaRenderUtils::SCREEN_WIDTH / 2, 10);
	titleTextBoxElementInitInfo.pivotType = UiPivotType::Middle;
	titleTextBoxElementInitInfo.drawOrder = 1;

	UiTextBoxInitInfo titleTextBoxInitInfo;
	titleTextBoxInitInfo.text = titleText;
	titleTextBoxInitInfo.fontName = fontName;
	titleTextBoxInitInfo.defaultColor = Color(12, 12, 24);
	titleTextBoxInitInfo.alignment = TextAlignment::MiddleCenter;
	const UiElementInstanceID titleTextBoxElementInstID = uiManager.createTextBox(titleTextBoxElementInitInfo, titleTextBoxInitInfo, state.shopkeeperBgContextInstID, renderer);
	const Rect titleTextBoxGlobalRect = uiManager.getTransformGlobalRect(titleTextBoxElementInstID);

	const int titleImageTextureWidth = titleTextBoxGlobalRect.width + 24;
	constexpr int titleImageTextureHeight = 20;
	const UiTextureID titleImageTextureID = uiManager.getOrAddTexture(UiTexturePatternType::ShopkeeperTitle, titleImageTextureWidth, titleImageTextureHeight, textureManager, renderer);

	UiElementInitInfo titleImageElementInitInfo;
	titleImageElementInitInfo.name = "GameWorldShopkeeperBackgroundTitleImage";
	titleImageElementInitInfo.position = Int2(ArenaRenderUtils::SCREEN_WIDTH / 2, 0);
	titleImageElementInitInfo.pivotType = UiPivotType::Top;
	titleImageElementInitInfo.drawOrder = 0;
	uiManager.createImage(titleImageElementInitInfo, titleImageTextureID, state.shopkeeperBgContextInstID, renderer);

	const TextureAsset barterBgTextureAsset(ArenaTextureName::BarterBackground);
	const TextureAsset barterBgPaletteTextureAsset = GameWorldUiView::getPaletteTextureAsset();
	const UiTextureID barterBgImageTextureID = uiManager.getOrAddTexture(barterBgTextureAsset, barterBgPaletteTextureAsset, textureManager, renderer);

	UiElementInitInfo barterBgImageElementInitInfo;
	barterBgImageElementInitInfo.name = "GameWorldShopkeeperBackgroundBarterImage";
	barterBgImageElementInitInfo.position = Int2(ArenaRenderUtils::SCREEN_WIDTH / 2, ArenaRenderUtils::SCREEN_HEIGHT);
	barterBgImageElementInitInfo.pivotType = UiPivotType::Bottom;
	uiManager.createImage(barterBgImageElementInitInfo, barterBgImageTextureID, state.shopkeeperBgContextInstID, renderer);

	uiManager.setContextEnabled(state.shopkeeperBgContextInstID, true);
}

int GameWorldUI::getCurrentServiceQuality(ArenaRandom &arenaRandom)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	GameState &gameState = game.gameState;

	const LocationDefinition &locationDef = gameState.getLocationDefinition();
	const LocationCityDefinition &cityDef = locationDef.city;
	const ArenaCityType cityType = cityDef.type;

	const MapDefinitionInterior &mapDefinitionInterior = gameState.getActiveMapDef().getSubDefinition().interior;
	const std::optional<uint16_t> &doorVoxelOffset = mapDefinitionInterior.doorVoxelOffset;

	uint16_t doorVoxelOffsetForServiceQuality = 0;
	if (doorVoxelOffset.has_value())
	{
		doorVoxelOffsetForServiceQuality = *doorVoxelOffset;
	}
	else
	{
		DebugLog("No door voxel offset; using default of 0 to get service quality.");
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	return ArenaInteriorUtils::getServiceQuality(doorVoxelOffsetForServiceQuality, cityType, exeData, arenaRandom);
}

GameWorldPopUpClosedCallback GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType messageBoxType)
{
	return [messageBoxType]()
	{
		GameWorldUiState &state = GameWorldUI::state;
		Game &game = *state.game;
		UiManager &uiManager = game.uiManager;
		uiManager.disableTopMostContext();
		GameWorldUI::showConversationMessageBox(messageBoxType);
	};
}

void GameWorldUI::setShopkeeperPlayerGoldVisible(bool visible)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	Renderer &renderer = game.renderer;

	UiElementInstanceID textBoxElementInstID = uiManager.getElementByName(PlayerGoldTextBoxElementName);
	if (textBoxElementInstID < 0)
	{
		UiElementInitInfo textBoxElementInitInfo;
		textBoxElementInitInfo.name = PlayerGoldTextBoxElementName;
		textBoxElementInitInfo.position = Int2(ArenaRenderUtils::SCREEN_WIDTH / 2, 160);
		textBoxElementInitInfo.pivotType = UiPivotType::Middle;
		textBoxElementInitInfo.drawOrder = 1;

		UiTextBoxInitInfo textBoxInitInfo;
		textBoxInitInfo.worstCaseText = TextRenderUtils::makeWorstCaseText(15);
		textBoxInitInfo.fontName = ArenaFontName::A;
		textBoxInitInfo.defaultColor = Color(28, 89, 125);
		textBoxInitInfo.alignment = TextAlignment::MiddleCenter;
		textBoxElementInstID = uiManager.createTextBox(textBoxElementInitInfo, textBoxInitInfo, state.shopkeeperBgContextInstID, renderer);
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const Player &player = game.player;
	const std::string text = String::format("%s%d", exeData.services.playerGoldRemaining.c_str(), player.gold);
	uiManager.setTextBoxText(textBoxElementInstID, text.c_str());
	uiManager.setElementActive(textBoxElementInstID, visible);
}

UiButtonCallback GameWorldUI::makeDirectionsEntryCallback(const DialogueDirectionsEntry &entry)
{
	return [entry](MouseButtonType)
	{
		GameWorldUiState &state = GameWorldUI::state;
		Game &game = *state.game;
		UiManager &uiManager = game.uiManager;
		uiManager.disableTopMostContext();

		GameState &gameState = game.gameState;
		const double ceilingScale = gameState.getActiveCeilingScale();
		const Player &player = game.player;
		const WorldInt3 playerWorldVoxel = VoxelUtils::pointToVoxel(player.getEyePosition(), ceilingScale);
		const MapType mapType = gameState.getActiveMapType();
		DialogueManager &dialogueManager = game.dialogueManager;
		const VoxelChunkManager &voxelChunkManager = game.sceneManager.voxelChunkManager;
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();

		const GameWorldPopUpClosedCallback popUpClosedCallback = GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::Citizen);

		if (entry.showsDetailList)
		{
			if (mapType == MapType::Wilderness)
			{
				GameWorldUI::showTextPopUp(exeData.services.citizenRumorsModalWorkAskInTown.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, popUpClosedCallback);
			}
			else
			{
				state.dialogueWhereIsDetailEntries = GetDirectionsDetailEntries(entry.menuType, voxelChunkManager);
				GameWorldUI::showConversationListBox(ConversationListBoxType::CitizenWhereIs);
			}
		}
		else
		{
			std::string text;
			if ((mapType == MapType::Wilderness) && entry.isCityOnly())
			{
				text = exeData.dialogue.directionIsCityOnly;
			}
			else
			{
				const std::vector<DialogueDirectionsDetailEntry> detailEntries = GetDirectionsDetailEntries(entry.menuType, voxelChunkManager);
				const DialogueDirectionsDetailEntry *nearestDetailEntry = nullptr;
				const int nearestDetailEntryIndex = GetNearestDirectionsDetailEntryIndex(detailEntries, playerWorldVoxel, voxelChunkManager);
				if (nearestDetailEntryIndex >= 0)
				{
					nearestDetailEntry = &detailEntries[nearestDetailEntryIndex];
				}

				bool isEntryValidForAutomap;
				text = GetSubstitutedTextForDirectionsEntry(nearestDetailEntry, playerWorldVoxel, dialogueManager, &isEntryValidForAutomap);

				if (isEntryValidForAutomap)
				{
					DebugAssert(nearestDetailEntry != nullptr);
					gameState.addAutomapDirectionsDetailEntry(nearestDetailEntry->buildingName, nearestDetailEntry->entranceWorldVoxel);
				}
			}

			GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, popUpClosedCallback);
		}
	};
}

UiButtonCallback GameWorldUI::makeDirectionsDetailEntryCallback(const DialogueDirectionsDetailEntry &detailEntry)
{
	return [detailEntry](MouseButtonType)
	{
		GameWorldUiState &state = GameWorldUI::state;
		Game &game = *state.game;
		UiManager &uiManager = game.uiManager;
		uiManager.disableTopMostContext();

		GameState &gameState = game.gameState;
		const double ceilingScale = gameState.getActiveCeilingScale();
		const Player &player = game.player;
		const WorldInt3 playerWorldVoxel = VoxelUtils::pointToVoxel(player.getEyePosition(), ceilingScale);
		DialogueManager &dialogueManager = game.dialogueManager;
		const VoxelChunkManager &voxelChunkManager = game.sceneManager.voxelChunkManager;

		const Span<const DialogueDirectionsDetailEntry> detailEntries(&detailEntry, 1);
		const DialogueDirectionsDetailEntry *nearestDetailEntry = nullptr;
		const int nearestDetailEntryIndex = GetNearestDirectionsDetailEntryIndex(detailEntries, playerWorldVoxel, voxelChunkManager);
		if (nearestDetailEntryIndex >= 0)
		{
			nearestDetailEntry = &detailEntry;
		}

		bool isEntryValidForAutomap;
		const std::string text = GetSubstitutedTextForDirectionsEntry(nearestDetailEntry, playerWorldVoxel, dialogueManager, &isEntryValidForAutomap);
		const GameWorldPopUpClosedCallback popUpClosedCallback = GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::Citizen);
		GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, popUpClosedCallback);

		if (isEntryValidForAutomap)
		{
			DebugAssert(nearestDetailEntry != nullptr);
			gameState.addAutomapDirectionsDetailEntry(nearestDetailEntry->buildingName, nearestDetailEntry->entranceWorldVoxel);
		}
	};
}

struct HaggleTalk
{
	int mode;
	uint32_t price;
	uint32_t limit;
	int16_t mood;
	uint8_t roundsLeft;
	uint8_t round;
	uint32_t firstOffer;
	uint8_t personality;
	uint8_t quality;
	std::string seller;
	std::string item;
	const ArenaTradeText::FunctionArray *lines;
	ConversationMessageBoxType returnBox;
	std::function<void(int)> onDeal;

	HaggleTalk()
	{
		this->mode = 1;
		this->price = 0;
		this->limit = 0;
		this->mood = 0;
		this->roundsLeft = 0;
		this->round = 0;
		this->firstOffer = 0;
		this->personality = 0;
		this->quality = 0;
		this->lines = nullptr;
		this->returnBox = ConversationMessageBoxType::Equipment;
	}
};

HaggleTalk gHaggle;

void HaggleShowMenu(int kind);
void HaggleAskOffer();
void HaggleFinish(int agreed);
void HaggleStop();

void HaggleShopTone(int buildingKind, uint8_t *outQuality, uint8_t *outMood)
{
	Game &game = *GameWorldUI::state.game;
	const LocationDefinition &locationDef = game.gameState.getLocationDefinition();
	const ArenaCityType cityType = locationDef.city.type;
	const MapDefinitionInterior &mapDefinitionInterior = game.gameState.getActiveMapDef().getSubDefinition().interior;
	uint16_t doorVoxelOffset = 0;
	if (mapDefinitionInterior.doorVoxelOffset.has_value())
	{
		doorVoxelOffset = *mapDefinitionInterior.doorVoxelOffset;
	}

	uint32_t seed = (doorVoxelOffset & 0xFF00) | ((doorVoxelOffset & 0x00FF) >> 1);
	if (seed == 0)
	{
		seed = 1;
	}

	ArenaRandom random(seed);
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const int roll = random.next(101);
	int serviceQualityIndex = 0;
	while ((serviceQualityIndex < 3) && (exeData.services.serviceQualityChances[serviceQualityIndex] < roll))
	{
		serviceQualityIndex++;
	}

	const std::pair<uint8_t, uint8_t> *ranges = exeData.services.villageServiceQualities;
	if (cityType == ArenaCityType::CityState)
	{
		ranges = exeData.services.cityStateServiceQualities;
	}
	else if (cityType == ArenaCityType::Town)
	{
		ranges = exeData.services.townServiceQualities;
	}

	const int levelMin = ranges[serviceQualityIndex].first;
	const int levelMax = ranges[serviceQualityIndex].second;
	const int level = levelMin + random.next(std::max(levelMax - levelMin, 1));

	int factorMin = 0x32;
	int factorMax = 0x65;
	int qualityMin = 0x28;
	int qualityMax = 0x51;
	if (buildingKind == 4)
	{
		factorMin = 1;
		factorMax = 0x65;
		qualityMin = 0x28;
		qualityMax = 0x3D;
	}
	else if (buildingKind == 6)
	{
		factorMin = 1;
		factorMax = 0x65;
		qualityMin = 0x1E;
		qualityMax = 0x47;
	}

	const int factor = factorMin + random.next(std::max(factorMax - factorMin, 1));
	const int quality = qualityMin + random.next(std::max(qualityMax - qualityMin, 1));
	*outQuality = static_cast<uint8_t>(quality + level);
	*outMood = static_cast<uint8_t>(level + factor);
}

static std::string InformantTextLine(Game &game, int step, bool useText2, int kind)
{
	// 1194:83FD / D105. Line step * 15 + kind * 3 (+ d3 unless kind == 1) from ARTFACT1.DAT or ARTFACT2.DAT.
	const TextAssetLibrary &textAssetLibrary = TextAssetLibrary::getInstance();
	const ArenaArtifactTavernTextArray &table = useText2 ? textAssetLibrary.artifactTavernText2 : textAssetLibrary.artifactTavernText1;
	const int clampedStep = std::clamp(step, 0, static_cast<int>(table.size()) - 1);
	const ArenaArtifactTavernText &block = table[clampedStep];
	const int roll = (kind == 1) ? 0 : game.arenaRandom.next(3);
	const std::string *rawPtr = &block.greetingStrs[roll];
	switch (kind)
	{
	case 0: rawPtr = &block.greetingStrs[roll]; break;
	case 1: rawPtr = &block.barterSuccessStrs[0]; break;
	case 2: rawPtr = &block.offerRefusedStrs[roll]; break;
	case 3: rawPtr = &block.barterFailureStrs[roll]; break;
	case 4: rawPtr = &block.counterOfferStrs[roll]; break;
	default: break;
	}

	std::string line = *rawPtr;
	DialogueManager &dialogueManager = game.dialogueManager;
	const bool prevUseInformant = dialogueManager.useArtifactInformantTavern;
	dialogueManager.useArtifactInformantTavern = true;
	std::string expanded = dialogueManager.getSubstitutedText(line.c_str(), 52);
	dialogueManager.useArtifactInformantTavern = prevUseInformant;
	return expanded;
}

std::string HaggleLine(int kind)
{
	Game &game = *GameWorldUI::state.game;
	if ((gHaggle.mode == 5) || (gHaggle.mode == 6))
	{
		game.player.artifactInformantPrice = gHaggle.price;
		return InformantTextLine(game, game.player.artifactStep, gHaggle.mode == 6, kind);
	}

	int tier = gHaggle.quality / 20;
	if ((gHaggle.quality % 20) != 0)
	{
		tier++;
	}

	tier -= 1;
	if (tier < 0)
	{
		tier = 0;
	}
	else if (tier > 4)
	{
		tier = 4;
	}

	const int roll = game.arenaRandom.next(3);
	std::string line;
	if (gHaggle.lines != nullptr)
	{
		line = (*gHaggle.lines)[kind][tier][roll];
	}

	if (line.empty())
	{
		line = "Only %mm gold.";
	}

	const uint32_t shownPrice = gHaggle.price;
	line = String::replace(line, "%mm", std::to_string(shownPrice));
	line = String::replace(line, "%n", gHaggle.seller);
	line = String::replace(line, "%i", gHaggle.item);
	for (char &c : line)
	{
		if ((c == '\r') || (c == '\n'))
		{
			c = ' ';
		}
	}

	return String::distributeNewlines(line, 40);
}

void HaggleStop()
{
	const ConversationMessageBoxType returnBox = gHaggle.returnBox;
	gHaggle.onDeal = nullptr;
	GameWorldUI::showConversationMessageBox(returnBox);
}

void HaggleFinish(int agreed)
{
	const std::function<void(int)> deal = std::move(gHaggle.onDeal);
	gHaggle.onDeal = nullptr;
	if (deal)
	{
		deal(agreed);
	}
	else
	{
		HaggleStop();
	}
}

void HaggleNote(const std::string &line, const std::function<void()> &next)
{
	GameWorldUI::showTextPopUp(line.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, [next]()
	{
		Game &game = *GameWorldUI::state.game;
		game.uiManager.disableTopMostContext();
		if (next)
		{
			next();
		}
	});
}

void HaggleConfirm()
{
	// 1194:8020 (modes 5, 6): the informant's confirmation has no Yes/No prompt; the deal closes directly.
	if ((gHaggle.mode == 5) || (gHaggle.mode == 6))
	{
		GameWorldUI::state.game->player.artifactInformantPrice = static_cast<int>(gHaggle.price);
		HaggleFinish(static_cast<int>(gHaggle.price));
		return;
	}

	const std::string line = HaggleLine(1);
	std::vector<ChoiceListEntry> entries;
	ChoiceListEntry yes;
	yes.text = "Yes";
	yes.onSelected = []()
	{
		CloseChoiceList();
		HaggleFinish(static_cast<int>(gHaggle.price));
	};
	ChoiceListEntry no;
	no.text = "No";
	no.onSelected = []()
	{
		CloseChoiceList();
		HaggleStop();
	};
	entries.emplace_back(std::move(yes));
	entries.emplace_back(std::move(no));
	ShowChoiceListPopUp(line.c_str(), entries, []()
	{
		HaggleStop();
	});
}

void HaggleRefuse()
{
	gHaggle.roundsLeft = static_cast<uint8_t>(gHaggle.roundsLeft - 1);
	if (gHaggle.roundsLeft == 0)
	{
		HaggleNote(HaggleLine(3), []()
		{
			HaggleStop();
		});
		return;
	}

	HaggleNote(HaggleLine(2), []()
	{
		HaggleAskOffer();
	});
}

void HaggleCounter(uint32_t offer)
{
	const uint64_t sum = static_cast<uint64_t>(gHaggle.price) + offer;
	const uint32_t midpoint = static_cast<uint32_t>(sum >> 1);
	uint32_t next = midpoint;
	if (gHaggle.mode == 4)
	{
		uint32_t stepped = (midpoint > 0) ? (midpoint - 1) : 0;
		if (stepped > offer)
		{
			HaggleFinish(static_cast<int>(stepped));
			return;
		}

		if (stepped != offer)
		{
			stepped += 1;
		}

		next = std::min(stepped, gHaggle.firstOffer);
	}
	else
	{
		const int64_t half = static_cast<int64_t>(midpoint >> 1);
		const int64_t moodTerm = (half * static_cast<int64_t>(gHaggle.mood)) >> 7;
		const int64_t probed = (midpoint > gHaggle.limit) ? static_cast<int64_t>(midpoint) : (static_cast<int64_t>(midpoint) + moodTerm);
		if (probed <= static_cast<int64_t>(offer))
		{
			HaggleFinish(static_cast<int>(midpoint));
			return;
		}

		next = std::max(midpoint, gHaggle.firstOffer);
	}

	gHaggle.price = next;
	gHaggle.roundsLeft = static_cast<uint8_t>(gHaggle.roundsLeft - 1);
	if (gHaggle.roundsLeft == 0)
	{
		HaggleNote(HaggleLine(3), []()
		{
			HaggleStop();
		});
		return;
	}

	HaggleShowMenu(4);
}

void HaggleTakeOffer(int typed)
{
	if (typed <= 0)
	{
		HaggleStop();
		return;
	}

	const uint32_t offer = static_cast<uint32_t>(typed);
	gHaggle.round = static_cast<uint8_t>(gHaggle.round + 1);
	if (gHaggle.round <= 1)
	{
		gHaggle.firstOffer = offer;
	}

	if (gHaggle.mode == 4)
	{
		if (offer <= gHaggle.price)
		{
			HaggleFinish(static_cast<int>(offer));
			return;
		}

		// The original sale drops its acceptance roll, so an offer between the price and the limit is always countered.
		if ((offer > gHaggle.firstOffer) || (offer > gHaggle.limit))
		{
			HaggleRefuse();
		}
		else
		{
			HaggleCounter(offer);
		}

		return;
	}

	if (offer >= gHaggle.price)
	{
		gHaggle.price = offer;
		HaggleConfirm();
		return;
	}

	if (offer < gHaggle.limit)
	{
		HaggleRefuse();
		return;
	}

	const int64_t qualityTerm = static_cast<int64_t>(gHaggle.quality) - 0x80;
	const int64_t personalityTerm = static_cast<int64_t>(gHaggle.personality) - 0x80;
	const int64_t span = static_cast<int64_t>(offer) - static_cast<int64_t>(gHaggle.limit);
	const uint64_t divisor = (gHaggle.price > gHaggle.limit) ? (gHaggle.price - gHaggle.limit) : 0u;
	const int64_t chance = (divisor == 0) ? 0 : (((span << 8) / static_cast<int64_t>(divisor)) - qualityTerm + personalityTerm);
	if (chance <= 0)
	{
		HaggleCounter(offer);
	}
	else if (chance >= 0x100)
	{
		HaggleFinish(static_cast<int>(offer));
	}
	else if (GameWorldUI::state.game->arenaRandom.next(0x100) <= chance)
	{
		HaggleFinish(static_cast<int>(offer));
	}
	else
	{
		HaggleCounter(offer);
	}
}

void HaggleAskOffer()
{
	ShowRepairNumberPrompt("Your offer?", [](int value)
	{
		HaggleTakeOffer(value);
	});
}

void HaggleShowMenu(int kind)
{
	const bool isInformant = (gHaggle.mode == 5) || (gHaggle.mode == 6);
	if (isInformant)
	{
		GameWorldUI::state.game->player.artifactInformantPrice = gHaggle.price;
	}

	const std::string line = HaggleLine(kind);
	const bool priceIsOne = gHaggle.price == 1;
	const auto rejectDeal = [isInformant]()
	{
		if (isInformant)
		{
			HaggleNote(HaggleLine(3), []()
			{
				HaggleStop();
			});
			return;
		}

		HaggleStop();
	};
	std::vector<ChoiceListEntry> entries;
	if (priceIsOne)
	{
		ChoiceListEntry yes;
		yes.text = "Yes";
		yes.onSelected = []()
		{
			CloseChoiceList();
			HaggleConfirm();
		};
		ChoiceListEntry no;
		no.text = "No";
		no.onSelected = [rejectDeal]()
		{
			CloseChoiceList();
			rejectDeal();
		};
		entries.emplace_back(std::move(yes));
		entries.emplace_back(std::move(no));
	}
	else
	{
		ChoiceListEntry accept;
		accept.text = "Accept";
		accept.onSelected = []()
		{
			CloseChoiceList();
			HaggleConfirm();
		};
		ChoiceListEntry counter;
		counter.text = "Counter";
		counter.onSelected = [isInformant]()
		{
			CloseChoiceList();
			if (isInformant)
			{
				// 1194:8575 sets 0FE6 bit 0 once a counter-offer is made (switches future visits to D019).
				Game &haggleGame = *GameWorldUI::state.game;
				haggleGame.player.artifactInformantPriceNamed = true;
				haggleGame.player.artifactInformantPrice = gHaggle.price;
			}
			HaggleAskOffer();
		};
		ChoiceListEntry reject;
		reject.text = "Reject";
		reject.onSelected = [rejectDeal]()
		{
			CloseChoiceList();
			rejectDeal();
		};
		entries.emplace_back(std::move(accept));
		entries.emplace_back(std::move(counter));
		entries.emplace_back(std::move(reject));
	}

	ShowChoiceListPopUp(line.c_str(), entries, [rejectDeal]()
	{
		rejectDeal();
	});
}

void StartHaggle(int mode, int askingPrice, const std::string &itemName, ConversationMessageBoxType returnBox, const std::function<void(int)> &onDeal)
{
	Game &game = *GameWorldUI::state.game;
	gHaggle = HaggleTalk();
	gHaggle.mode = mode;
	gHaggle.item = itemName;
	gHaggle.returnBox = returnBox;
	gHaggle.onDeal = onDeal;
	gHaggle.price = static_cast<uint32_t>(std::max(0, askingPrice));

	const ArenaTradeText &tradeText = TextAssetLibrary::getInstance().tradeText;
	int buildingKind = 7;
	if ((mode == 1) || (mode == 4))
	{
		buildingKind = 6;
		gHaggle.lines = (mode == 4) ? &tradeText.selling : &tradeText.equipment;
	}
	else if ((mode == 3) || (mode == 5) || (mode == 6))
	{
		buildingKind = 4;
		gHaggle.lines = &tradeText.tavern;
	}
	else
	{
		gHaggle.lines = &tradeText.magesGuild;
	}

	uint8_t moodByte = 0;
	HaggleShopTone(buildingKind, &gHaggle.quality, &moodByte);
	int personality = game.player.primaryAttributes.personality.maxValue;
	if (personality < 0)
	{
		personality = 0;
	}
	else if (personality > 100)
	{
		personality = 100;
	}

	gHaggle.personality = static_cast<uint8_t>(personality);
	gHaggle.roundsLeft = static_cast<uint8_t>(8 - (gHaggle.quality / 52));

	uint16_t doorVoxelOffset = 0;
	const MapDefinitionInterior &mapDefinitionInterior = game.gameState.getActiveMapDef().getSubDefinition().interior;
	if (mapDefinitionInterior.doorVoxelOffset.has_value())
	{
		doorVoxelOffset = *mapDefinitionInterior.doorVoxelOffset;
	}

	uint32_t nameSeed = (doorVoxelOffset & 0xFF00) | ((doorVoxelOffset & 0x00FF) >> 1);
	if (nameSeed == 0)
	{
		nameSeed = 1;
	}

	ArenaRandom nameRandom(nameSeed);
	gHaggle.seller = TextAssetLibrary::getInstance().generateNpcName(0, true, nameRandom);

	const uint32_t asking = gHaggle.price;
	const uint32_t per = gHaggle.personality;
	const uint32_t quality = gHaggle.quality;
	const uint32_t factor = (((0x100u - quality) >> 1) + 0x19u + (per >> 1)) >> 1;
	const uint32_t margin = static_cast<uint32_t>((static_cast<uint64_t>(factor) * asking) >> 8);
	gHaggle.limit = (mode == 4) ? (asking + margin) : ((asking > margin) ? (asking - margin) : 0u);
	gHaggle.mood = static_cast<int16_t>((static_cast<int16_t>(moodByte) - 0x80) >> 1);
	HaggleShowMenu(0);
}

UiButtonCallback GameWorldUI::makeShopkeeperItemPurchaseCallback(ItemDefinitionID itemDefID, int itemGoldPrice, ConversationMessageBoxType returnMessageBoxType)
{
	return [itemDefID, itemGoldPrice, returnMessageBoxType](MouseButtonType)
	{
		GameWorldUiState &state = GameWorldUI::state;
		Game &game = *state.game;
		UiManager &uiManager = game.uiManager;
		uiManager.disableTopMostContext();

		const GameWorldPopUpClosedCallback popUpClosedCallback = GameWorldUI::makeReturnToMessageBoxCallback(returnMessageBoxType);

		const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
		const ItemDefinition &selectedItemDef = itemLibrary.getDefinition(itemDefID);
		const std::string selectedItemDisplayName = selectedItemDef.getDisplayNameWithoutQty();
		const int mode = (returnMessageBoxType == ConversationMessageBoxType::MagesGuild) ? 2 : 1;
		StartHaggle(mode, itemGoldPrice, selectedItemDisplayName, returnMessageBoxType, [itemDefID, selectedItemDisplayName, popUpClosedCallback](int agreed)
		{
			Game &game = *GameWorldUI::state.game;
			Player &player = game.player;
			if (player.gold < agreed)
			{
				GameWorldUI::showTextPopUp("You don't have enough money.", GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment, popUpClosedCallback);
				return;
			}

			int existingSlot = -1;
			const ItemDefinition &boughtDef = ItemLibrary::getInstance().getDefinition(itemDefID);
			const bool hasSlotRoom = (player.inventory.getOccupiedSlotCount() < 40) ||
				(boughtDef.isStackable && player.inventory.findFirstSlot(itemDefID, &existingSlot));
			if (!hasSlotRoom)
			{
				const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
				GameWorldUI::showTextPopUp(exeData.services.equipmentInventoryFull.c_str(), GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment, popUpClosedCallback);
				return;
			}

			if (!CanPlayerCarryItem(player, itemDefID, 1))
			{
				GameWorldUI::showTextPopUp("You are carrying too much weight!", GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment, popUpClosedCallback);
				return;
			}

			player.inventory.insert(itemDefID);
			player.gold -= agreed;
			TakeFromCurrentStock(itemDefID);
			const std::string text = String::format("Bought %s for %d gold.", selectedItemDisplayName.c_str(), agreed);
			GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment, popUpClosedCallback);
		});
	};
}

std::string CleanShopLine(std::string text)
{
	std::string cleaned;
	for (size_t i = 0; i < text.size(); i++)
	{
		const unsigned char c = static_cast<unsigned char>(text[i]);
		if ((c == '\r') || (c == '\n'))
		{
			if (cleaned.empty() || (cleaned.back() != '\n'))
			{
				cleaned += '\n';
			}
		}
		else if (c == '\t')
		{
			// Arena inline color escape: \t followed by 1 palette index byte.
			if ((i + 1) < text.size())
			{
				i++;
			}
			continue;
		}
		else if (c == '`')
		{
			continue;
		}
		else if ((c >= 32) && (c < 127))
		{
			cleaned += static_cast<char>(c);
		}
	}

	while (!cleaned.empty() && (cleaned.back() == '\n'))
	{
		cleaned.pop_back();
	}

	return cleaned;
}

bool SaleIsRefused(const ItemInstance &itemInst, const ItemDefinition &itemDef)
{
	// 1194:F5DB. A special item, or a weapon or armour whose condition word is 0.
	if (itemDef.isArtifact || (itemDef.type == ItemType::Misc))
	{
		return true;
	}

	if ((itemDef.type == ItemType::Weapon) || (itemDef.type == ItemType::Armor) || (itemDef.type == ItemType::Shield))
	{
		return (itemInst.condition == 0) || (itemInst.maxCondition == 0);
	}

	return false;
}

int SaleGold(const ItemInstance &itemInst, const ItemDefinition &itemDef)
{
	// Weapons and armour: price × condition / maximum. Accessories: a quarter.
	// A stack with any price is taken as 100, then quartered. A zero result becomes 1.
	const int basePrice = std::max(itemDef.getGoldValue(), 0);
	uint32_t price = 0;
	switch (itemDef.type)
	{
	case ItemType::Weapon:
	case ItemType::Armor:
	case ItemType::Shield:
	{
		const uint64_t product = static_cast<uint64_t>(itemInst.condition) * static_cast<uint32_t>(basePrice);
		price = static_cast<uint32_t>(product / itemInst.maxCondition);
		break;
	}
	case ItemType::Consumable:
	case ItemType::Gold:
		price = (basePrice != 0) ? 25u : 0u;
		break;
	default:
		price = static_cast<uint32_t>(basePrice) >> 2;
		break;
	}

	if (price == 0)
	{
		price = 1;
	}

	// 1194:F142. A holiday scales a weapon by service 2 and armour by service 3.
	int service = 0;
	if (itemDef.type == ItemType::Weapon)
	{
		service = 2;
	}
	else if ((itemDef.type == ItemType::Armor) || (itemDef.type == ItemType::Shield))
	{
		service = 3;
	}

	if (service != 0)
	{
		return ApplyHolidayPrice(static_cast<int>(price), HolidayShopEquipment, service);
	}

	return static_cast<int>(price);
}

void CompleteSale(int inventorySlotIndex)
{
	const GameWorldPopUpClosedCallback popUpClosedCallback = GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::Equipment);
	Game &game = *GameWorldUI::state.game;
	Player &player = game.player;
	if ((inventorySlotIndex < 0) || (inventorySlotIndex >= player.inventory.getTotalSlotCount()))
	{
		popUpClosedCallback();
		return;
	}

	ItemInstance &itemInst = player.inventory.getSlot(inventorySlotIndex);
	if (!itemInst.isValid() || SaleIsRefused(itemInst, ItemLibrary::getInstance().getDefinition(itemInst.defID)))
	{
		popUpClosedCallback();
		return;
	}

	const ItemDefinition &itemDef = ItemLibrary::getInstance().getDefinition(itemInst.defID);
	const int asking = SaleGold(itemInst, itemDef);
	const std::string itemName = itemDef.getShownName(itemInst.identified, itemInst.stackAmount);
	StartHaggle(4, asking, itemName, ConversationMessageBoxType::Equipment, [inventorySlotIndex, popUpClosedCallback](int agreed)
	{
		Game &game = *GameWorldUI::state.game;
		Player &player = game.player;
		if ((inventorySlotIndex < 0) || (inventorySlotIndex >= player.inventory.getTotalSlotCount()))
		{
			popUpClosedCallback();
			return;
		}

		ItemInstance &soldItem = player.inventory.getSlot(inventorySlotIndex);
		if (!soldItem.isValid())
		{
			popUpClosedCallback();
			return;
		}

		const ItemDefinitionID soldDefID = soldItem.defID;
		const ItemDefinition &soldDef = ItemLibrary::getInstance().getDefinition(soldDefID);
		const bool equippedWeapon = soldItem.isEquipped && (soldDef.type == ItemType::Weapon);
		const std::string soldName = soldDef.getShownName(soldItem.identified, soldItem.stackAmount);
		if (soldItem.isEquipped)
		{
			player.setGearEnchantmentEquipped(soldItem, soldDef, false);
		}
		// 1194:FC02. Magic/material weapons and armor sold to a store join its stock list.
		if (IsGeneratedGear(soldDefID))
		{
			EnsureEquipmentMagic();
			ShopVisitStock &visit = StockForCurrentShop();
			if (soldDef.type == ItemType::Weapon)
			{
				visit.weapons.emplace_back(soldDefID);
			}
			else if ((soldDef.type == ItemType::Armor) || (soldDef.type == ItemType::Shield))
			{
				visit.armors.emplace_back(soldDefID);
			}
		}
		player.gold += agreed;
		soldItem.clear();
		player.inventory.compact();
		if (equippedWeapon)
		{
			player.setWeaponAnimationFromItem(player.getEquippedWeaponItemDefID());
		}

		const std::string text = String::format("Sold %s for %d gold.", soldName.c_str(), agreed);
		GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment, popUpClosedCallback);
	});
}

UiButtonCallback GameWorldUI::makeShopkeeperItemSellCallback(int playerInventorySlotIndex)
{
	return [playerInventorySlotIndex](MouseButtonType)
	{
		Game &game = *GameWorldUI::state.game;
		game.uiManager.disableTopMostContext();

		const GameWorldPopUpClosedCallback popUpClosedCallback = GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::Equipment);
		Player &player = game.player;
		if ((playerInventorySlotIndex < 0) || (playerInventorySlotIndex >= player.inventory.getTotalSlotCount()))
		{
			GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Equipment);
			return;
		}

		const ItemInstance &itemInst = player.inventory.getSlot(playerInventorySlotIndex);
		if (!itemInst.isValid())
		{
			GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Equipment);
			return;
		}

		const ItemDefinition &itemDef = ItemLibrary::getInstance().getDefinition(itemInst.defID);
		if (SaleIsRefused(itemInst, itemDef))
		{
			GameWorldUI::showTextPopUp("Sorry pal! I am not interested in that...", GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment, popUpClosedCallback);
			return;
		}

		const bool isStack = (itemDef.type == ItemType::Consumable) || (itemDef.type == ItemType::Gold);
		if (itemInst.isEquipped && !isStack)
		{
			const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
			const std::string itemName = itemDef.getShownName(itemInst.identified, itemInst.stackAmount);
			const std::string prompt = CleanShopLine(String::replace(exeData.services.equipmentItemEquippedWhenSelling, "%s", itemName));
			std::string yesText = CleanShopLine(exeData.services.equipmentItemEquippedWhenSellingYes);
			std::string noText = CleanShopLine(exeData.services.equipmentItemEquippedWhenSellingNo);
			if (yesText.empty())
			{
				yesText = "Yes";
			}
			if (noText.empty())
			{
				noText = "No";
			}

			std::vector<ChoiceListEntry> entries;
			ChoiceListEntry yes;
			yes.text = yesText;
			yes.onSelected = [playerInventorySlotIndex]()
			{
				CloseChoiceList();
				CompleteSale(playerInventorySlotIndex);
			};
			ChoiceListEntry no;
			no.text = noText;
			no.onSelected = []()
			{
				CloseChoiceList();
				GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Equipment);
			};
			entries.emplace_back(std::move(yes));
			entries.emplace_back(std::move(no));
			ShowChoiceListPopUp(prompt.c_str(), entries, []()
			{
				GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Equipment);
			});
			return;
		}

		CompleteSale(playerInventorySlotIndex);
	};
}

struct RepairDeal
{
	int slot;
	uint32_t asked;
	uint16_t cost;
	uint16_t days;

	RepairDeal()
	{
		this->slot = -1;
		this->asked = 0;
		this->cost = 0;
		this->days = 0;
	}
};

RepairDeal gRepairDeal;

uint32_t RepairMinutesNow(Game &game)
{
	return game.gameState.getArenaMinutes();
}

std::string RepairItemName(const ItemInstance &itemInst)
{
	const ItemDefinition &itemDef = ItemLibrary::getInstance().getDefinition(itemInst.defID);
	return itemDef.getShownName(itemInst.identified, itemInst.stackAmount);
}

std::string RepairTemplateText(Game &game, int key)
{
	const ArenaTemplateDatEntry &entry = TextAssetLibrary::getInstance().templateDat.getEntry(key);
	if (entry.values.empty())
	{
		return std::string();
	}

	const int index = game.arenaRandom.next(static_cast<int>(entry.values.size()));
	return entry.values[index];
}

std::string RepairFill(const std::string &text, const std::string &itemName, int gold, int days, int number)
{
	std::string filled;
	for (size_t i = 0; i < text.size(); i++)
	{
		if ((text[i] == '%') && ((i + 1) < text.size()))
		{
			const char code = text[++i];
			if ((code == 'i') || (code == 's'))
			{
				filled += itemName;
			}
			else if (code == 'a')
			{
				filled += std::to_string(gold);
			}
			else if (code == 't')
			{
				filled += std::to_string(days);
			}
			else if (code == 'u')
			{
				filled += std::to_string(number);
			}
			else
			{
				filled += '%';
				filled += code;
			}
		}
		else
		{
			filled += text[i];
		}
	}

	return filled;
}

void RepairReturnToSmith()
{
	GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Equipment);
}

void RepairSay(const std::string &text, const std::function<void()> &next)
{
	const std::string wrapped = String::distributeNewlines(text, 40);
	GameWorldUI::showTextPopUp(wrapped.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, [next]()
	{
		Game &game = *GameWorldUI::state.game;
		game.uiManager.disableTopMostContext();
		if (next)
		{
			next();
		}
	});
}

void RepairSayThenSmith(const std::string &text)
{
	RepairSay(text, []()
	{
		RepairReturnToSmith();
	});
}

int RepairFreeJob(const Player &player)
{
	for (int i = 0; i < Player::RepairJobCount; i++)
	{
		if (!player.repairJobs[i].taken)
		{
			return i;
		}
	}

	return -1;
}

void RepairRemoveJob(Player &player, int index)
{
	for (int i = index; i < (Player::RepairJobCount - 1); i++)
	{
		player.repairJobs[i] = player.repairJobs[i + 1];
	}

	player.repairJobs[Player::RepairJobCount - 1] = RepairJob();
}

void RepairAskYesNo();
void RepairShowOffer(int templateKey);
void RepairPay();
void RepairReasons();
void RepairAskNumber(bool days);
void RepairQuote(int slot);
void RepairInspect(int index);
void RepairShowJobs();
void RepairBeginNew();
void RepairBegin();

void RepairAskYesNo()
{
	std::vector<ChoiceListEntry> entries;
	ChoiceListEntry yes;
	yes.text = "Yes";
	yes.onSelected = []()
	{
		CloseChoiceList();
		RepairPay();
	};
	ChoiceListEntry no;
	no.text = "No";
	no.onSelected = []()
	{
		CloseChoiceList();
		RepairReasons();
	};
	entries.emplace_back(std::move(yes));
	entries.emplace_back(std::move(no));
	ShowChoiceListPopUp("Repair", entries, []()
	{
		RepairReturnToSmith();
	});
}

void RepairShowOffer(int templateKey)
{
	Game &game = *GameWorldUI::state.game;
	Player &player = game.player;
	if ((gRepairDeal.slot < 0) || (gRepairDeal.slot >= player.inventory.getTotalSlotCount()))
	{
		RepairReturnToSmith();
		return;
	}

	const ItemInstance &itemInst = player.inventory.getSlot(gRepairDeal.slot);
	if (!itemInst.isValid())
	{
		RepairReturnToSmith();
		return;
	}

	const std::string text = RepairFill(RepairTemplateText(game, templateKey), RepairItemName(itemInst), gRepairDeal.cost, gRepairDeal.days, 0);
	RepairSay(text, []()
	{
		RepairAskYesNo();
	});
}

void RepairPay()
{
	Game &game = *GameWorldUI::state.game;
	const std::string started = RepairTemplateText(game, 1427);
	RepairSay(started.empty() ? std::string("Then I'll get started right away...") : started, []()
	{
		Game &game = *GameWorldUI::state.game;
		Player &player = game.player;
		if ((gRepairDeal.slot < 0) || (gRepairDeal.slot >= player.inventory.getTotalSlotCount()))
		{
			RepairReturnToSmith();
			return;
		}

		ItemInstance &itemInst = player.inventory.getSlot(gRepairDeal.slot);
		if (!itemInst.isValid())
		{
			RepairReturnToSmith();
			return;
		}

		if (player.gold < static_cast<int>(gRepairDeal.cost))
		{
			RepairSayThenSmith("You don't have enough money.");
			return;
		}

		const int jobIndex = RepairFreeJob(player);
		if (jobIndex < 0)
		{
			RepairSayThenSmith("Sorry, I already have my hands full. Try another smith.");
			return;
		}

		const ItemDefinition &itemDef = ItemLibrary::getInstance().getDefinition(itemInst.defID);
		const bool equippedWeapon = itemInst.isEquipped && (itemDef.type == ItemType::Weapon);
		if (itemInst.isEquipped)
		{
			player.setGearEnchantmentEquipped(itemInst, itemDef, false);
		}
		if (itemDef.isArtifact)
		{
			player.artifactHeld = false;
		}
		player.gold -= gRepairDeal.cost;

		const uint32_t now = RepairMinutesNow(game);
		const uint32_t waitMinutes = static_cast<uint32_t>(gRepairDeal.days) * 0x5A0u;
		RepairJob &job = player.repairJobs[jobIndex];
		job.taken = true;
		job.readyAtMinute = now + waitMinutes;
		job.item = itemInst;
		job.item.isEquipped = false;
		itemInst.clear();
		player.inventory.compact();
		if (equippedWeapon)
		{
			player.setWeaponAnimationFromItem(player.getEquippedWeaponItemDefID());
		}

		RepairReturnToSmith();
	});
}

void RepairAskNumber(bool days)
{
	Game &game = *GameWorldUI::state.game;
	const int key = days ? 1417 : 1418;
	std::string prompt = RepairTemplateText(game, key);
	if (prompt.empty())
	{
		prompt = days ? "How many days can you wait?" : "How much gold do you want to spend?";
	}

	ShowRepairNumberPrompt(prompt, [days](int value)
	{
		if (value <= 0)
		{
			RepairReturnToSmith();
			return;
		}

		const uint16_t typed = static_cast<uint16_t>(value);
		const uint16_t quotient = static_cast<uint16_t>(gRepairDeal.asked / typed);
		const uint16_t other = (quotient == 0) ? 1 : quotient;
		if (days)
		{
			gRepairDeal.days = typed;
			gRepairDeal.cost = other;
			RepairShowOffer(1425);
		}
		else
		{
			gRepairDeal.cost = typed;
			gRepairDeal.days = other;
			RepairShowOffer(1426);
		}
	});
}

void RepairReasons()
{
	static const char *reasons[] =
	{
		"Can't you afford it?",
		"Can't you wait that long?",
		"Maybe you're not interested?"
	};

	std::vector<ChoiceListEntry> entries;
	for (int i = 0; i < 3; i++)
	{
		ChoiceListEntry entry;
		entry.text = reasons[i];
		entry.onSelected = [i]()
		{
			CloseChoiceList();
			if (i == 0)
			{
				RepairAskNumber(false);
			}
			else if (i == 1)
			{
				RepairAskNumber(true);
			}
			else
			{
				Game &game = *GameWorldUI::state.game;
				const std::string text = RepairTemplateText(game, 1428);
				RepairSayThenSmith(text.empty() ? std::string("I understand. You might consider dropping that broken piece and buying yourself a new replacement.") : text);
			}
		};
		entries.emplace_back(std::move(entry));
	}

	ShowChoiceListPopUp("Repair", entries, []()
	{
		RepairReturnToSmith();
	});
}

void RepairQuote(int slot)
{
	Game &game = *GameWorldUI::state.game;
	Player &player = game.player;
	if ((slot < 0) || (slot >= player.inventory.getTotalSlotCount()))
	{
		RepairReturnToSmith();
		return;
	}

	ItemInstance &itemInst = player.inventory.getSlot(slot);
	if (!itemInst.isValid())
	{
		RepairReturnToSmith();
		return;
	}

	const ItemDefinition &itemDef = ItemLibrary::getInstance().getDefinition(itemInst.defID);
	const bool depletedTrinket = (itemDef.type == ItemType::Trinket) && (itemDef.trinket.charges > 0) &&
		(itemInst.charges >= 0) && (itemInst.charges < itemDef.trinket.charges);
	const std::string name = RepairItemName(itemInst);
	if ((itemInst.condition == itemInst.maxCondition) && !depletedTrinket)
	{
		RepairSayThenSmith(String::format("Your %s does not need any repairing.", name.c_str()));
		return;
	}

	const int priceValue = std::max(ItemLibrary::getInstance().getDefinition(itemInst.defID).getGoldValue(), 0);
	const uint32_t price = static_cast<uint32_t>(priceValue);
	gRepairDeal.slot = slot;
	gRepairDeal.asked = price;
	if (price >= 10)
	{
		gRepairDeal.cost = static_cast<uint16_t>(std::min<uint32_t>(price / 10, 65535u));
		gRepairDeal.days = 10;
	}
	else
	{
		gRepairDeal.cost = 1;
		gRepairDeal.days = static_cast<uint16_t>(price);
	}

	RepairShowOffer(1424);
}

void RepairInspect(int index)
{
	Game &game = *GameWorldUI::state.game;
	Player &player = game.player;
	if ((index < 0) || (index >= Player::RepairJobCount) || !player.repairJobs[index].taken)
	{
		RepairReturnToSmith();
		return;
	}

	RepairJob &job = player.repairJobs[index];
	const std::string name = RepairItemName(job.item);
	const uint32_t now = RepairMinutesNow(game);
	if (job.readyAtMinute > now)
	{
		const uint32_t left = job.readyAtMinute - now;
		std::string text;
		if (left >= 0x5A0)
		{
			text = RepairFill(RepairTemplateText(game, 1420), name, 0, 0, static_cast<int>(static_cast<uint16_t>(left / 0x5A0)));
		}
		else if (left > 0x168)
		{
			text = RepairFill(RepairTemplateText(game, 1421), name, 0, 0, static_cast<int>(static_cast<uint16_t>(left / 0x3C)));
		}
		else
		{
			text = RepairFill(RepairTemplateText(game, 1419), name, 0, 0, static_cast<int>(static_cast<uint16_t>(left)));
		}

		if (text.empty())
		{
			text = "Your " + name + " is not ready yet.";
		}

		RepairSayThenSmith(text);
		return;
	}

	if (player.inventory.getOccupiedSlotCount() >= 40)
	{
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		RepairSayThenSmith(exeData.services.equipmentInventoryFull);
		return;
	}

	const ItemDefinition &jobItemDef = ItemLibrary::getInstance().getDefinition(job.item.defID);
	job.item.condition = job.item.maxCondition;
	if ((jobItemDef.type == ItemType::Trinket) && (jobItemDef.trinket.charges > 0))
	{
		job.item.charges = jobItemDef.trinket.charges;
	}
	if (jobItemDef.isArtifact)
	{
		player.artifactCondition = job.item.condition;
		player.artifactHeld = true;
	}
	job.item.isEquipped = false;
	player.inventory.insertCopy(job.item);
	player.inventory.compact();
	RepairRemoveJob(player, index);
	RepairSayThenSmith(String::format("Your %s is ready.", name.c_str()));
}

void RepairShowJobs()
{
	Game &game = *GameWorldUI::state.game;
	Player &player = game.player;
	std::vector<ChoiceListEntry> entries;
	for (int i = 0; i < Player::RepairJobCount; i++)
	{
		if (!player.repairJobs[i].taken)
		{
			break;
		}

		ChoiceListEntry entry;
		entry.text = RepairItemName(player.repairJobs[i].item);
		entry.onSelected = [i]()
		{
			CloseChoiceList();
			RepairInspect(i);
		};
		entries.emplace_back(std::move(entry));
	}

	if (entries.empty())
	{
		RepairBeginNew();
		return;
	}

	ShowChoiceListPopUp("Which job do you wish to inspect?", entries, []()
	{
		RepairReturnToSmith();
	});
}

void RepairBeginNew()
{
	Game &game = *GameWorldUI::state.game;
	if (RepairFreeJob(game.player) < 0)
	{
		RepairSayThenSmith("Sorry, I already have my hands full. Try another smith.");
		return;
	}

	GameWorldUI::showConversationListBox(ConversationListBoxType::EquipmentRepair);
}

void RepairBegin()
{
	Game &game = *GameWorldUI::state.game;
	if (!game.player.repairJobs[0].taken)
	{
		RepairBeginNew();
		return;
	}

	std::vector<ChoiceListEntry> entries;
	ChoiceListEntry newer;
	newer.text = "New job";
	newer.onSelected = []()
	{
		CloseChoiceList();
		RepairBeginNew();
	};
	ChoiceListEntry older;
	older.text = "Old job";
	older.onSelected = []()
	{
		CloseChoiceList();
		RepairShowJobs();
	};
	entries.emplace_back(std::move(newer));
	entries.emplace_back(std::move(older));
	ShowChoiceListPopUp("Which job do you wish to inspect?", entries, []()
	{
		RepairReturnToSmith();
	});
}

UiButtonCallback GameWorldUI::makeShopkeeperItemRepairCallback(int playerInventorySlotIndex)
{
	return [playerInventorySlotIndex](MouseButtonType)
	{
		Game &game = *GameWorldUI::state.game;
		game.uiManager.disableTopMostContext();
		RepairQuote(playerInventorySlotIndex);
	};
}

UiButtonCallback GameWorldUI::makeMagesGuildSpellPurchaseCallback(int spellIndex, int goldPrice)
{
	return [spellIndex, goldPrice](MouseButtonType)
	{
		GameWorldUiState &state = GameWorldUI::state;
		Game &game = *state.game;
		UiManager &uiManager = game.uiManager;
		uiManager.disableTopMostContext();

		const GameWorldPopUpClosedCallback popUpClosedCallback = GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::MagesGuild);
		Player &player = game.player;
		const ArenaTypes::Spellsg &spells = BinaryAssetLibrary::getInstance().getStandardSpells();
		if ((spellIndex < 0) || (spellIndex >= Player::StandardSpellCount) || (spellIndex >= static_cast<int>(spells.size())))
		{
			GameWorldUI::showTextPopUp("The spell could not be bought.", GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment, popUpClosedCallback);
			return;
		}

		const ArenaTypes::SpellData &spell = spells[spellIndex];
		const auto nameEnd = std::find(spell.name.begin(), spell.name.end(), '\0');
		const std::string spellName(spell.name.begin(), nameEnd);

		if (player.knownSpells[spellIndex])
		{
			const std::string text = String::format("You already know %s.", spellName.c_str());
			GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment, popUpClosedCallback);
			return;
		}

		StartHaggle(2, goldPrice, spellName, ConversationMessageBoxType::MagesGuild, [spellIndex, spellName, popUpClosedCallback](int agreed)
		{
			Game &game = *GameWorldUI::state.game;
			Player &player = game.player;
			if (player.gold < agreed)
			{
				GameWorldUI::showTextPopUp("You don't have enough money.", GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment, popUpClosedCallback);
				return;
			}

			player.gold -= agreed;
			player.knownSpells[spellIndex] = true;
			player.selectedSpellIndex = spellIndex;
			const std::string text = String::format("Bought %s for %d gold.", spellName.c_str(), agreed);
			GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment, popUpClosedCallback);
		});
	};
}

UiButtonCallback GameWorldUI::makeTavernDrinkPurchaseCallback(const std::string &drinkName, int drinkGoldPrice)
{
	return [drinkName, drinkGoldPrice](MouseButtonType)
	{
		GameWorldUiState &state = GameWorldUI::state;
		Game &game = *state.game;
		UiManager &uiManager = game.uiManager;
		uiManager.disableTopMostContext();

		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		const GameWorldPopUpClosedCallback returnToTavernMessageBoxCallback = GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::Tavern);

		Player &player = game.player;

		std::string text;
		GameWorldPopUpClosedCallback popUpClosedCallback;
		if (player.gold >= drinkGoldPrice)
		{
			player.gold -= drinkGoldPrice;

			std::string consumeDrinkText = String::replace(exeData.services.tavernConsumeDrink, "%s", drinkName);
			text = String::distributeNewlines(consumeDrinkText, 60);

			popUpClosedCallback = [&game, drinkGoldPrice, returnToTavernMessageBoxCallback]()
			{
				Player &player = game.player;
				const CharacterRaceDefinition &raceDef = CharacterRaceLibrary::getInstance().getDefinition(player.raceDefID);
				const bool isBreton = raceDef.originalRaceIndex == 0;
				player.effectsState.applyDrink(drinkGoldPrice, player.getAttributeCurrent(5), isBreton);

				returnToTavernMessageBoxCallback();
			};
		}
		else
		{
			text = String::format("%s is too expensive.", drinkName.c_str());
			popUpClosedCallback = returnToTavernMessageBoxCallback;
		}

		GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, popUpClosedCallback);
	};
}

UiButtonCallback GameWorldUI::makeTavernRoomPurchaseCallback(int roomType, int goldPrice)
{
	return [roomType, goldPrice](MouseButtonType)
	{
		GameWorldUiState &state = GameWorldUI::state;
		Game &game = *state.game;
		UiManager &uiManager = game.uiManager;
		uiManager.disableTopMostContext();

		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		const std::string roomTypeName = exeData.services.tavernRoomTypes[roomType];

		const GameWorldPopUpClosedCallback popUpClosedCallback = GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::Tavern);
		if (goldPrice <= 0)
		{
			game.gameState.setTavernRentedRoom(roomType, 24);
			GameWorldUI::showTextPopUp(exeData.services.tavernFreeRoom.c_str(), GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment, popUpClosedCallback);
			return;
		}

		StartHaggle(3, goldPrice, roomTypeName, ConversationMessageBoxType::Tavern, [roomType, roomTypeName, popUpClosedCallback](int agreed)
		{
			Game &dealGame = *GameWorldUI::state.game;
			Player &player = dealGame.player;
			if (player.gold < agreed)
			{
				GameWorldUI::showTextPopUp("You don't have enough money.", GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment, popUpClosedCallback);
				return;
			}

			player.gold -= agreed;
			dealGame.gameState.setTavernRentedRoom(roomType, 24);
			const ExeData &dealExeData = BinaryAssetLibrary::getInstance().getExeData();
			const std::string text = String::format(dealExeData.services.tavernRoomRented.c_str(), roomTypeName.c_str());
			GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment, popUpClosedCallback);
		});
	};
}

namespace
{
	// The original inventory is 40 slots (1194, inventory::SLOT_COUNT).
	constexpr int StealInventorySlots = 40;

	bool StealHasRoom(const ItemInventory &inventory, ItemDefinitionID defID)
	{
		if (inventory.getOccupiedSlotCount() < StealInventorySlots)
		{
			return true;
		}

		const ItemDefinition &itemDef = ItemLibrary::getInstance().getDefinition(defID);
		int existingSlot = -1;
		return itemDef.isStackable && inventory.findFirstSlot(defID, &existingSlot);
	}

	void StealSayFull(ConversationMessageBoxType mainMessageBoxType)
	{
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		const GameWorldPopUpClosedCallback callback = GameWorldUI::makeReturnToMessageBoxCallback(mainMessageBoxType);
		GameWorldUI::showTextPopUp(exeData.services.equipmentInventoryFull.c_str(), GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment, callback);
	}
}

void GameWorldUI::onPlayerStealItemSuccess(const ItemLibraryPredicate &stealableItemsPredicate, ConversationMessageBoxType mainMessageBoxType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;

	const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
	const std::vector<ItemDefinitionID> stealableItemDefIDs = itemLibrary.getDefinitionIDsIf(stealableItemsPredicate);
	if (stealableItemDefIDs.empty())
	{
		GameWorldUI::showConversationMessageBox(mainMessageBoxType);
		return;
	}

	const int stolenItemDefIdIndex = game.arenaRandom.next(static_cast<int>(stealableItemDefIDs.size()));
	const ItemDefinitionID stolenItemDefID = stealableItemDefIDs[stolenItemDefIdIndex];
	Player &player = game.player;
	if (!StealHasRoom(player.inventory, stolenItemDefID))
	{
		StealSayFull(mainMessageBoxType);
		return;
	}

	if (!CanPlayerCarryItem(player, stolenItemDefID, 1))
	{
		GameWorldUI::showTextPopUp("You are carrying too much weight!", GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment,
			GameWorldUI::makeReturnToMessageBoxCallback(mainMessageBoxType));
		return;
	}

	const ItemDefinition &stolenItemDef = itemLibrary.getDefinition(stolenItemDefID);
	const std::string itemName = stolenItemDef.getDisplayNameWithoutQty();
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const std::string text = String::replace(exeData.services.equipmentStealSuccess, "%s", itemName.c_str());
	player.inventory.insert(stolenItemDefID);
	TakeFromCurrentStock(stolenItemDefID);

	const GameWorldPopUpClosedCallback callback = GameWorldUI::makeReturnToMessageBoxCallback(mainMessageBoxType);
	GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment, callback);
}

void GameWorldUI::onPlayerStealItemFailure(int thievingChance, ConversationMessageBoxType mainMessageBoxType)
{
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const std::string &text = exeData.services.equipmentStealUnsuccessful;
	GameWorldPopUpClosedCallback callback = [thievingChance, mainMessageBoxType]()
	{
		Game &game = *GameWorldUI::state.game;
		game.uiManager.disableTopMostContext();

		// 0000:3F6E: caught when a d100 is under 100 minus the chance.
		const int caughtBelow = 100 - thievingChance;
		if (game.arenaRandom.next(100) < caughtBelow)
		{
			GameWorldUI::onCloseConversationButtonSelected(MouseButtonType::Left);
			game.gameState.queueCityGuardEncounter(game, false);
			return;
		}

		GameWorldUI::showConversationMessageBox(mainMessageBoxType);
	};

	GameWorldUI::showTextPopUp(text.c_str(), ArenaFontName::A, GameWorldUiView::StatusPopUpTextAlignment, callback);
}

bool GameWorldUI::isTriggerTextVisible()
{
	const GameWorldUiState &state = GameWorldUI::state;
	return state.triggerTextRemainingSeconds > 0.0;
}

bool GameWorldUI::isActionTextVisible()
{
	const GameWorldUiState &state = GameWorldUI::state;
	return state.actionTextRemainingSeconds > 0.0;
}

bool GameWorldUI::isEffectTextVisible()
{
	const GameWorldUiState &state = GameWorldUI::state;
	return state.effectTextRemainingSeconds > 0.0;
}

bool GameWorldUI::isCampingHoursTextVisible()
{
	const GameWorldUiState &state = GameWorldUI::state;
	const Game &game = *state.game;
	return game.gameState.isCamping();
}

void GameWorldUI::setTriggerText(const char *str)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	const UiElementInstanceID textBoxElementInstID = uiManager.getElementByName(TriggerTextBoxElementName);
	uiManager.setTextBoxText(textBoxElementInstID, str);

	const Int2 textBoxMinDimensions = uiManager.getTextBoxMinimumDimensions(textBoxElementInstID);
	uiManager.resizeTextBox(textBoxElementInstID, textBoxMinDimensions.x, textBoxMinDimensions.y, game.renderer);

	GameWorldUI::setTriggerTextDuration(str);
}

void GameWorldUI::setActionText(const char *str)
{
	GameWorldUiState &state = GameWorldUI::state;
	if ((state.game == nullptr) || (state.contextInstID < 0))
	{
		return;
	}

	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	const UiElementInstanceID textBoxElementInstID = uiManager.getElementByName(ActionTextBoxElementName);
	if (textBoxElementInstID < 0)
	{
		return;
	}

	uiManager.setTextBoxText(textBoxElementInstID, str);

	const Int2 textBoxMinDimensions = uiManager.getTextBoxMinimumDimensions(textBoxElementInstID);
	uiManager.resizeTextBox(textBoxElementInstID, textBoxMinDimensions.x, textBoxMinDimensions.y, game.renderer);

	GameWorldUI::setActionTextDuration(str);
}

void GameWorldUI::setEffectText(const char *str)
{
	GameWorldUiState &state = GameWorldUI::state;
	if ((state.game == nullptr) || (state.contextInstID < 0))
	{
		return;
	}

	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	const UiElementInstanceID textBoxElementInstID = uiManager.getElementByName(EffectTextBoxElementName);
	if (textBoxElementInstID < 0)
	{
		return;
	}

	uiManager.setTextBoxText(textBoxElementInstID, str);

	const Int2 textBoxMinDimensions = uiManager.getTextBoxMinimumDimensions(textBoxElementInstID);
	uiManager.resizeTextBox(textBoxElementInstID, textBoxMinDimensions.x, textBoxMinDimensions.y, game.renderer);

	GameWorldUI::setEffectTextDuration(str);
}

void GameWorldUI::setCampingHoursText(const char *str)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	const UiElementInstanceID textBoxElementInstID = uiManager.getElementByName(CampingHoursTextBoxElementName);
	uiManager.setTextBoxText(textBoxElementInstID, str);
}

void GameWorldUI::setTriggerTextDuration(const std::string_view text)
{
	GameWorldUiState &state = GameWorldUI::state;
	state.triggerTextRemainingSeconds = GameWorldUiView::getTriggerTextSeconds(text);
}

void GameWorldUI::setActionTextDuration(const std::string_view text)
{
	GameWorldUiState &state = GameWorldUI::state;
	state.actionTextRemainingSeconds = GameWorldUiView::getActionTextSeconds(text);
}

void GameWorldUI::setEffectTextDuration(const std::string_view text)
{
	GameWorldUiState &state = GameWorldUI::state;
	state.effectTextRemainingSeconds = GameWorldUiView::getEffectTextSeconds(text);
}

void GameWorldUI::resetTriggerTextDuration()
{
	GameWorldUiState &state = GameWorldUI::state;
	state.triggerTextRemainingSeconds = 0.0;
}

void GameWorldUI::resetActionTextDuration()
{
	GameWorldUiState &state = GameWorldUI::state;
	state.actionTextRemainingSeconds = 0.0;
}

void GameWorldUI::resetEffectTextDuration()
{
	GameWorldUiState &state = GameWorldUI::state;
	state.effectTextRemainingSeconds = 0.0;
}

void GameWorldUI::onMouseButtonChanged(Game &game, MouseButtonType type, Int2 position, bool pressed)
{
	const GameWorldUiState &state = GameWorldUI::state;
	const Rect &centerCursorRegion = state.nativeCursorRegions[GameWorldUiView::CursorMiddleIndex];

	if (pressed)
	{
		GameState &gameState = game.gameState;
		if (gameState.isCamping())
		{
			gameState.clearCampingState();
		}

		const bool isLeftClick = type == MouseButtonType::Left;
		const bool isRightClick = type == MouseButtonType::Right;

		const Options &options = game.options;
		if (options.getGraphics_ModernInterface())
		{
			if (SpellCast::handlePendingAimedSpellClick(game, position, isLeftClick, true))
			{
				return;
			}

			if (isRightClick)
			{
				Player &player = game.player;
				const WeaponAnimationInstance &weaponAnimInst = player.weaponAnimInst;
				const WeaponAnimationLibrary &weaponAnimLibrary = WeaponAnimationLibrary::getInstance();
				const WeaponAnimationDefinitionID weaponAnimDefID = player.getEquippedWeaponAnimationDefID();
				const WeaponAnimationDefinition &weaponAnimDef = weaponAnimLibrary.getDefinition(weaponAnimDefID);
				DebugAssertIndex(weaponAnimDef.states, weaponAnimInst.currentStateIndex);
				const WeaponAnimationDefinitionState &weaponAnimDefState = weaponAnimDef.states[weaponAnimInst.currentStateIndex];

				const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
				ItemDefinitionID weaponItemDefID = player.getEquippedWeaponItemDefID();
				bool isRangedWeapon = false;
				if (weaponItemDefID >= 0)
				{
					const ItemDefinition &weaponItemDef = itemLibrary.getDefinition(weaponItemDefID);
					isRangedWeapon = weaponItemDef.weapon.isRanged;
				}

				if (WeaponAnimationUtils::isIdle(weaponAnimDefState) && !isRangedWeapon)
				{
					CardinalDirectionName randomMeleeSwingDirection = PlayerLogic::getRandomMeleeSwingDirection(game.random);
					player.queuedMeleeSwingDirection = static_cast<int>(randomMeleeSwingDirection);
				}
			}
		}
		else
		{
			if (centerCursorRegion.contains(position))
			{
				if (SpellCast::handlePendingAimedSpellClick(game, position, isLeftClick, true))
				{
					return;
				}

				if (isLeftClick)
				{
					GameWorldUI::onScreenToWorldInteraction(position, true);
				}
				else if (isRightClick)
				{
					GameWorldUI::onScreenToWorldInteraction(position, false);
				}
			}
		}
	}
}

void GameWorldUI::onMouseButtonHeld(Game &game, MouseButtonType type, Int2 position, double dt)
{
	const GameWorldUiState &state = GameWorldUI::state;
	const Options &options = game.options;
	const Rect &centerCursorRegion = state.nativeCursorRegions[GameWorldUiView::CursorMiddleIndex];
	if (!options.getGraphics_ModernInterface() && !centerCursorRegion.contains(position))
	{
		if (type == MouseButtonType::Left)
		{
			// @todo: move out of PlayerLogicController::handlePlayerTurning() and handlePlayerAttack()
		}
	}
}

void GameWorldUI::onWindowResized(int width, int height)
{
	GameWorldUiState &state = GameWorldUI::state;
	state.updateNativeCursorRegions(width, height);

	Game &game = *state.game;
	Renderer &renderer = game.renderer;

	if (state.playerHurtTextureID >= 0)
	{
		renderer.freeUiTexture(state.playerHurtTextureID);
		state.playerHurtTextureID = -1;
	}

	UiManager &uiManager = game.uiManager;
	const Window &window = game.window;
	state.playerHurtTextureID = GameWorldUiView::allocPlayerHurtTexture(window.getSceneViewAspectRatio(), window.fullGameWindow, renderer);
	
	const UiElementInstanceID playerHurtImageElementInstID = uiManager.getElementByName(PlayerHurtImageElementName);
	uiManager.setTransformSize(playerHurtImageElementInstID, window.getSceneViewDimensions());
	uiManager.setImageTexture(playerHurtImageElementInstID, state.playerHurtTextureID);
}

void GameWorldUI::onCharacterSheetButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	GameState &gameState = game.gameState;
	if (gameState.isCamping())
	{
		return;
	}

	game.setNextContext(CharacterUI::ContextName);
}

void GameWorldUI::onWeaponToggleButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	GameState &gameState = game.gameState;
	if (gameState.isCamping())
	{
		return;
	}

	if (!game.canPlayerMoveAndTurn())
	{
		return;
	}

	Player &player = game.player;
	WeaponAnimationInstance &weaponAnimInst = player.weaponAnimInst;
	const WeaponAnimationLibrary &weaponAnimLibrary = WeaponAnimationLibrary::getInstance();
	const WeaponAnimationDefinitionID weaponAnimDefID = player.getEquippedWeaponAnimationDefID();
	const WeaponAnimationDefinition &weaponAnimDef = weaponAnimLibrary.getDefinition(weaponAnimDefID);
	const WeaponAnimationDefinitionState &weaponAnimDefState = weaponAnimDef.states[weaponAnimInst.currentStateIndex];

	int newStateIndex = -1;
	int nextStateIndex = -1;
	if (WeaponAnimationUtils::isSheathed(weaponAnimDefState))
	{
		weaponAnimDef.tryGetStateIndex(WeaponAnimationUtils::STATE_UNSHEATHING.c_str(), &newStateIndex);
		weaponAnimDef.tryGetStateIndex(WeaponAnimationUtils::STATE_IDLE.c_str(), &nextStateIndex);
	}
	else if (WeaponAnimationUtils::isIdle(weaponAnimDefState))
	{
		weaponAnimDef.tryGetStateIndex(WeaponAnimationUtils::STATE_SHEATHING.c_str(), &newStateIndex);
		weaponAnimDef.tryGetStateIndex(WeaponAnimationUtils::STATE_SHEATHED.c_str(), &nextStateIndex);
	}

	if (newStateIndex >= 0)
	{
		weaponAnimInst.setStateIndex(newStateIndex);
		weaponAnimInst.setNextStateIndex(nextStateIndex);
	}
}

void GameWorldUI::onMapButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	GameState &gameState = game.gameState;
	if (gameState.isCamping())
	{
		return;
	}

	if (mouseButtonType == MouseButtonType::Left)
	{
		game.setNextContext(AutomapUI::ContextName);
	}
	else if (mouseButtonType == MouseButtonType::Right)
	{
		const MapType mapType = gameState.getActiveMapType();
		const EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();

		const Player &player = game.player;
		const WorldDouble3 playerTravelPosition = player.getEyePosition();
		const bool isPlayerSafeToTravel = !entityChunkManager.anyEnemiesNearby(playerTravelPosition);
		const bool isPlayerInBoat = false; // @todo vehicle support
		const bool isPlayerAllowedToTravel = mapType != MapType::Interior;

		std::string text;
		if (!isPlayerSafeToTravel)
		{
			text = exeData.travel.notSafeToTravel;
		}
		else if (isPlayerInBoat)
		{
			text = exeData.travel.notAllowedToTravelInBoat;
		}
		else if (!isPlayerAllowedToTravel)
		{
			text = exeData.travel.notAllowedToTravel;
		}

		if (!text.empty())
		{
			GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment);
		}
		else
		{
			game.setNextContext(WorldMapUI::ContextName);
		}
	}
	else
	{
		DebugNotImplementedMsg(std::to_string(static_cast<int>(mouseButtonType)));
	}
}

void GameWorldUI::onStealButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	GameState &gameState = game.gameState;
	if (gameState.isCamping())
	{
		return;
	}

	GameWorldUI::setInteractionType(GameWorldInteractionType::Thieving);
}

void GameWorldUI::onStatusButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	GameState &gameState = game.gameState;
	if (gameState.isCamping())
	{
		return;
	}

	const std::string text = GameWorldUiModel::getStatusButtonText(game);
	GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment);
}

void GameWorldUI::onMagicButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	if (mouseButtonType == MouseButtonType::Right)
	{
		if (!IsChoiceListBlocked(game))
		{
			SpellCast::castSelectedSpell(game);
		}

		return;
	}

	OpenSpellbook(game);
}

void GameWorldUI::onLogbookInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onLogbookButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onLogbookButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	GameState &gameState = game.gameState;
	if (gameState.isCamping())
	{
		return;
	}

	game.setNextContext(LogbookUI::ContextName);
}

void GameWorldUI::onUseItemButtonSelected(MouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	OpenUsableItemList(game);
}

void GameWorldUI::onCampButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	GameState &gameState = game.gameState;
	if (gameState.isCamping())
	{
		gameState.clearCampingState();
		return;
	}

	const MapType mapType = gameState.getActiveMapType();
	const MapSubDefinition &mapSubDef = gameState.getActiveMapDef().getSubDefinition();
	const EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();

	const Player &player = game.player;
	const WorldDouble3 playerRestPosition = player.getEyePosition();
	const bool isPlayerSafeForResting = !entityChunkManager.anyEnemiesNearby(playerRestPosition);
	// 1194:46A7 / rest.rs (camp_check): inside city interiors, camping is only allowed in dungeons/crypts/towers,
	// a rented tavern room, or the final dungeon (not shops, temples, guilds, houses, or palaces).
	bool isCampableInterior = false;
	if (mapType == MapType::Interior)
	{
		const ArenaInteriorType interiorType = mapSubDef.interior.interiorType;
		isCampableInterior = (interiorType == ArenaInteriorType::Dungeon) ||
			(interiorType == ArenaInteriorType::Crypt) ||
			(interiorType == ArenaInteriorType::Tower) ||
			(interiorType == ArenaInteriorType::Tavern) ||
			mapSubDef.interior.isFinalDungeon;
	}
	const bool isPlayerAllowedToRest = ((mapType == MapType::Wilderness) || isCampableInterior) && player.groundState.onGround && !player.groundState.isSwimming;
	const bool isPlayerAttemptingRestInTavern = (mapType == MapType::Interior) && (mapSubDef.interior.interiorType == ArenaInteriorType::Tavern);

	std::string text;
	if (!isPlayerSafeForResting)
	{
		text = exeData.camping.enemiesNearbyBeforeResting;
	}
	else if (!isPlayerAllowedToRest)
	{
		text = exeData.camping.campingNotAllowed;
	}
	else if (isPlayerAttemptingRestInTavern)
	{
		if (!gameState.canUseTavernRentedRoomForCamping())
		{
			text = exeData.camping.tavernBedNotRented;
		}
	}

	if (!text.empty())
	{
		GameWorldUI::showTextPopUp(text.c_str(), ArenaFontName::A, GameWorldUiView::StatusPopUpTextAlignment);
	}
	else
	{
		GameWorldUI::showCampModal();
	}
}

void GameWorldUI::onScrollUpButtonSelected(MouseButtonType mouseButtonType)
{
	// Nothing yet.
}

void GameWorldUI::onScrollDownButtonSelected(MouseButtonType mouseButtonType)
{
	// Nothing yet.
}

void GameWorldUI::onCloseConversationButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	DialogueManager &dialogueManager = game.dialogueManager;
	state.dialogueWhereIsDetailEntries.clear();
	
	// Have to check here since the real-time effects check doesn't handle coming out of UI.
	const Player &player = game.player;
	const bool isBecomingDrunk = player.effectsState.isDrunk() && !state.dialogueStartPlayerEffectsState.isDrunk();
	if (isBecomingDrunk)
	{
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		const Span<const std::string> effectNames = exeData.status.effectNames;
		const std::string drunkText = GameWorldUiModel::getEffectTextBoxMessage(effectNames[5], exeData);
		GameWorldUI::setEffectText(drunkText.c_str());
	}

	state.dialogueStartPlayerEffectsState.clear();

	uiManager.setContextEnabled(state.conversationModalContextInstID, false);
	uiManager.setContextEnabled(state.shopkeeperBgContextInstID, false);
	dialogueManager.endDialogue();
	GameWorldUI::setConversationMessageBoxInputActionMapActive(nullptr);
	GameWorldUI::onPauseChanged(false);
}

void GameWorldUI::onNpcWhoAreYouButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	DialogueManager &dialogueManager = game.dialogueManager;
	uiManager.disableTopMostContext();

	const EntityInstance &entityInst = dialogueManager.getEntityInstance();
	EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	EntityDialogueState &dialogueState = entityChunkManager.dialogueStates.get(entityInst.dialogueStateID);
	const bool prevHasBeenIntroduced = dialogueState.hasBeenIntroduced;
	if (!prevHasBeenIntroduced)
	{
		dialogueState.hasBeenIntroduced = true;
	}

	const int hasBeenIntroducedEntryOffset = prevHasBeenIntroduced ? 15 : 0;
	const ArenaNpcPersonalityType personalityType = dialogueManager.getEntityPersonalityType();
	const int entryIndex = 100 + hasBeenIntroducedEntryOffset + static_cast<int>(personalityType);
	const std::string &entryValue = dialogueManager.getRandomTemplateDatEntryValue(entryIndex);
	const std::string text = dialogueManager.getSubstitutedText(entryValue.c_str());

	GameWorldPopUpClosedCallback callback = [&uiManager]()
	{
		uiManager.disableTopMostContext();
		GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Citizen);
	};

	GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, callback);
}

void GameWorldUI::onNpcWhereIsButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();

	const GameState &gameState = game.gameState;
	const MapType mapType = gameState.getActiveMapType();
	if (mapType == MapType::Interior)
	{
		if (gameState.isActiveMapNested())
		{
			const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
			const MapType exteriorMapType = gameState.getExteriorMapType();

			std::string text;
			if (exteriorMapType == MapType::City)
			{
				text = exeData.services.citizenRumorsModalWorkAskOutside;
			}
			else
			{
				text = exeData.services.citizenRumorsModalWorkAskInTown;
			}

			GameWorldPopUpClosedCallback callback = [&uiManager]()
			{
				uiManager.disableTopMostContext();
				GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Citizen);
			};

			GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, callback);
		}
		else
		{
			// Only in test interiors.
			DebugLogWarning("No exterior map type available for Where is...");
			GameWorldUI::onCloseConversationButtonSelected(MouseButtonType::Right);
		}
	}
	else
	{
		GameWorldUI::showConversationListBox(ConversationListBoxType::CitizenWhereIs);
	}
}

void GameWorldUI::onNpcRumorsButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();
	GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::CitizenRumors);
}

static bool ArtifactClassCanUse(int piece, const CharacterClassDefinition &charClass, const ExeData &exeData)
{
	// 1194:7C83. From 89h up the piece is allowed. Below, it is armour through 83h
	// and a weapon after that, and the class must be able to use it (7772).
	if (piece >= 0x89)
	{
		return true;
	}

	const int index = piece & 0x7F;
	if ((index < 0) || (index >= static_cast<int>(std::size(exeData.quests.artifactBaseTypes))))
	{
		return false;
	}

	const int base = static_cast<int8_t>(exeData.quests.artifactBaseTypes[index]);
	if (base < 0)
	{
		return false;
	}

	const int classIndex = charClass.originalClassIndex & 0x1F;
	if (piece <= 0x83)
	{
		if ((base >= 7) && (base <= 10))
		{
			return charClass.isShieldTypeAllowed(static_cast<ArenaArmorTypeID>(base));
		}

		// The trial item does not set the armour-kind bits, so they stay 0.
		// Only a class whose limit is 0 (plate and below) can wear that.
		if ((classIndex < 0) || (classIndex >= static_cast<int>(std::size(exeData.charClasses.allowedArmors))))
		{
			return false;
		}

		return exeData.charClasses.allowedArmors[classIndex] == 0;
	}

	return charClass.isWeaponTypeAllowed(static_cast<ArenaWeaponTypeID>(base));
}

static void RevealStaffDungeon(Game &game, int originalProvinceIndex, LocationMainQuestDungeonDefinitionType kind);

static ProvinceInstance *FindProvinceInstance(Game &game, int originalProvinceIndex)
{
	WorldMapInstance &worldMapInst = game.gameState.getWorldMapInstance();
	const ProvinceLibrary &provinceLibrary = ProvinceLibrary::getInstance();
	for (ProvinceInstance &provinceInst : worldMapInst.provinces)
	{
		if (provinceLibrary.getDefinition(provinceInst.provinceDefID).originalProvinceIndex == originalProvinceIndex)
		{
			return &provinceInst;
		}
	}

	return nullptr;
}

static std::string GenerateArtifactDungeonName(const ExeData &exeData, uint32_t fdeSeed, bool forAdn, uint32_t arenaMinutes)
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

static int PickArtifactRandomDungeon(Game &game, int originalProvinceIndex, int avoidLocationIndex = -1)
{
	ProvinceInstance *provinceInst = FindProvinceInstance(game, originalProvinceIndex);
	if (provinceInst == nullptr)
	{
		return -1;
	}

	const ProvinceDefinition &provinceDef = ProvinceLibrary::getInstance().getDefinition(provinceInst->provinceDefID);
	std::vector<int> unusedDungeons;
	std::vector<int> anyDungeons;
	for (int i = 0; i < provinceInst->locations.getCount(); i++)
	{
		if (i == avoidLocationIndex)
		{
			continue;
		}

		const LocationInstance &locationInst = provinceInst->locations[i];
		const LocationDefinition &locationDef = provinceDef.locations[locationInst.locationDefIndex];
		if (locationDef.type != LocationDefinitionType::Dungeon)
		{
			continue;
		}

		anyDungeons.push_back(i);
		if (!locationInst.mainQuestDungeonUsed)
		{
			unusedDungeons.push_back(i);
		}
	}

	const std::vector<int> &pool = unusedDungeons.empty() ? anyDungeons : unusedDungeons;
	if (pool.empty())
	{
		return -1;
	}

	return pool[game.arenaRandom.next(static_cast<int>(pool.size()))];
}

static void RevealArtifactQuestDungeon(Game &game, int originalProvinceIndex, int locationIndex, const std::string &name)
{
	ProvinceInstance *provinceInst = FindProvinceInstance(game, originalProvinceIndex);
	if ((provinceInst == nullptr) || (locationIndex < 0) || (locationIndex >= provinceInst->locations.getCount()))
	{
		return;
	}

	LocationInstance &locationInst = provinceInst->locations[locationIndex];
	locationInst.nameOverride = name;
	locationInst.visible = true;
	locationInst.mainQuestDungeonUsed = true;
	DebugLogFormat("Artifact dungeon \"%s\" in province %d.", name.c_str(), originalProvinceIndex);
}

struct CityTavernInfo
{
	uint16_t doorOffset;
	std::string displayName;
	WorldInt3 worldVoxel;
};

static std::vector<CityTavernInfo> CollectCurrentCityTaverns(const Game &game)
{
	// 1AB5 / 1387. The city's tavern doors (square key + tavern name).
	std::vector<CityTavernInfo> taverns;
	const VoxelChunkManager &voxelChunkManager = game.sceneManager.voxelChunkManager;
	for (int chunkIndex = 0; chunkIndex < voxelChunkManager.getChunkCount(); chunkIndex++)
	{
		const VoxelChunk &voxelChunk = voxelChunkManager.getChunkAtIndex(chunkIndex);
		for (const std::pair<VoxelInt3, VoxelTransitionDefID> &pair : voxelChunk.transitionDefIndices)
		{
			const VoxelInt3 voxel = pair.first;
			const TransitionDefinition &transitionDef = voxelChunk.transitionDefs[pair.second];
			if (transitionDef.type != TransitionType::EnterInterior)
			{
				continue;
			}

			const MapGenerationInteriorInfo &interiorGenInfo = transitionDef.interiorEntrance.interiorGenInfo;
			if ((interiorGenInfo.type != MapGenerationInteriorType::Prefab) ||
				(interiorGenInfo.interiorType != ArenaInteriorType::Tavern) ||
				!interiorGenInfo.prefab.doorVoxelOffset.has_value())
			{
				continue;
			}

			CityTavernInfo entry;
			entry.doorOffset = *interiorGenInfo.prefab.doorVoxelOffset;
			entry.worldVoxel = VoxelUtils::coordToWorldVoxel(CoordInt3(voxelChunk.position, voxel));
			VoxelBuildingNameID buildingNameID;
			if (voxelChunk.tryGetBuildingNameID(voxel.x, voxel.y, voxel.z, &buildingNameID))
			{
				entry.displayName = voxelChunk.buildingNames[buildingNameID];
			}
			else
			{
				entry.displayName = interiorGenInfo.prefab.displayName;
			}

			taverns.emplace_back(std::move(entry));
		}
	}

	return taverns;
}

static bool TryOfferArtifactQuest(Game &game)
{
	// 1194:CD9A. A held artifact or one already offered blocks the next step.
	Player &player = game.player;
	if (player.artifactHeld || player.artifactOffered)
	{
		return false;
	}

	if (game.gameState.getActiveMapType() != MapType::City)
	{
		return false;
	}

	const std::vector<CityTavernInfo> cityTaverns = CollectCurrentCityTaverns(game);
	if (cityTaverns.empty())
	{
		return false;
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const int hereProvince = game.gameState.getProvinceDefinition().originalProvinceIndex;
	int rolls = 0x32;
	while (rolls > 0)
	{
		const int step = game.arenaRandom.next(16);
		if ((player.artifactDone & (1u << step)) != 0)
		{
			rolls--;
			if (rolls == 0)
			{
				player.artifactDone = 0;
				rolls = 1;
			}
			continue;
		}

		const CharacterClassDefinition &charClass = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
		if (!ArtifactClassCanUse(exeData.quests.artifactPieces[step], charClass, exeData))
		{
			rolls--;
			if (rolls == 0)
			{
				return false;
			}
			continue;
		}

		player.artifactStep = step;
		player.artifactDone = static_cast<uint16_t>(player.artifactDone | (1u << step));
		const int mapProvince = exeData.quests.artifactProvinces[step];
		if (mapProvince == hereProvince)
		{
			return false;
		}

		int nextProvince = mapProvince;
		for (int attempt = 0; (attempt < 32) && ((nextProvince == mapProvince) || (nextProvince == hereProvince)); attempt++)
		{
			nextProvince = game.arenaRandom.next(8);
		}

		const int pieceDungeon = ArenaLocationUtils::dungeonToLocationID(1);
		const ProvinceDefinitionID nextProvinceID = ProvinceLibrary::getInstance().findDefinitionIdIf(
			[nextProvince](const ProvinceDefinition &province)
		{
			return province.originalProvinceIndex == nextProvince;
		});
		if ((nextProvinceID < 0) || (pieceDungeon >= static_cast<int>(ProvinceLibrary::getInstance().getDefinition(nextProvinceID).locations.size())))
		{
			return false;
		}

		// 1194:CE61. Pick a specific tavern from the current city's 1AB5 tavern table.
		const CityTavernInfo &chosenTavern = cityTaverns[game.arenaRandom.next(static_cast<int>(cityTaverns.size()))];
		player.artifactInformantProvinceDefID = game.gameState.getProvinceDefID();
		player.artifactInformantLocationIndex = game.gameState.getLocationIndex();
		player.artifactInformantDoorOffset = chosenTavern.doorOffset;
		player.artifactInformantTavernName = chosenTavern.displayName;
		player.artifactInformantMet = false;
		player.artifactInformantPriceNamed = false;
		player.artifactMapDungeonName.clear();
		player.artifactNextDungeonName.clear();

		// Set %di direction toward the chosen tavern in this city (1194:E4A3).
		const WorldDouble3 playerEyePos = player.getEyePosition();
		const WorldInt3 playerWorldVoxel = VoxelUtils::pointToVoxel(playerEyePos, game.gameState.getActiveCeilingScale());
		const DialogueDirectionsDetailEntry tavernDetail(chosenTavern.displayName, chosenTavern.worldVoxel);
		const Double2 dir = GetDirectionsDetailEntryDirection(tavernDetail, playerWorldVoxel);
		game.dialogueManager.dialogueDirection = GetDirectionsDetailEntryCardinalDirection(dir);

		player.artifactNextProvince = nextProvince;
		player.artifactNextLocation = -1;
		player.artifactMapLocation = -1;
		player.artifactInformantTold = false;
		player.artifactNameSeed = game.arenaRandom.next();
		if (player.artifactNameSeed == 0)
		{
			player.artifactNameSeed = 1;
		}

		player.artifactInformantStartMinute = game.gameState.getArenaMinutes();
		player.artifactInformantDays = 2 + game.arenaRandom.next(6);
		player.artifactInformantPrice = step * 0x1E + 0x1F4;
		player.artifactOffered = true;
		DebugLogFormat("Artifact offered: step %d, tavern \"%s\" (0x%04X), map province %d, next province %d.",
			step, chosenTavern.displayName.c_str(), chosenTavern.doorOffset, mapProvince, nextProvince);
		return true;
	}

	return false;
}

void GameWorldUI::onNpcRumorsGeneralButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();

	DialogueManager &dialogueManager = game.dialogueManager;
	const EntityInstance &entityInst = dialogueManager.getEntityInstance();
	const EntityDialogueState &dialogueState = game.sceneManager.entityChunkManager.dialogueStates.get(entityInst.dialogueStateID);

	// 1194:E26B. Someone who doesn't know says nothing (9Fh). Someone who does
	// rolls d100 against (level + 1) x 2, at most 20: above that, a rumor (B9h).
	// At or under it, the main quest is offered (CD9A, text CCh + the step).
	constexpr int uninterestingRumorEntryKey = 159;
	constexpr int randomRumorEntryKey = 185;
	int entryKey = uninterestingRumorEntryKey;
	bool offeredArtifact = false;
	if (dialogueState.knowsGeneralRumors)
	{
		const int threshold = std::min(game.player.level * 2, 20);
		const int roll = game.arenaRandom.next() % 100;
		if (roll > threshold)
		{
			entryKey = randomRumorEntryKey;
		}
		else if (TryOfferArtifactQuest(game))
		{
			entryKey = 0xCC + game.player.artifactStep;
			offeredArtifact = true;
		}
	}

	const std::string &entryValue = dialogueManager.getRandomTemplateDatEntryValue(entryKey);
	dialogueManager.useArtifactInformantTavern = offeredArtifact;
	const std::string text = dialogueManager.getSubstitutedText(entryValue.c_str());
	dialogueManager.useArtifactInformantTavern = false;

	GameWorldPopUpClosedCallback callback = [&uiManager]()
	{
		uiManager.disableTopMostContext();
		GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Citizen);
	};

	GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, callback);
}

void GameWorldUI::onNpcRumorsWorkButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();

	const GameState &gameState = game.gameState;
	DialogueManager &dialogueManager = game.dialogueManager;

	std::string dialogueStr;
	const QuestRecord *prevActiveQuest = dialogueManager.activeQuestRecord;
	const std::optional<CardinalDirectionName> prevDirection = dialogueManager.dialogueDirection;
	if (gameState.getActiveMapType() == MapType::Wilderness || (gameState.isActiveMapNested() && gameState.getExteriorMapType() == MapType::Wilderness))
	{
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		dialogueStr = exeData.services.citizenRumorsModalWorkAskInTown;
	}
	else
	{
		// 1194:E315: point to the nearest offered town errand in this city by distance, else A0h (160).
		const QuestRecord *nearestErrand = nullptr;
		int nearestDist = INT_MAX;
		const WorldInt3 playerWorldVoxel = VoxelUtils::pointToVoxel(game.player.getEyePosition(), gameState.getActiveCeilingScale());
		for (const QuestRecord &record : game.player.quests.errands)
		{
			if ((record.kind != QuestRecord::KindOffered) ||
				(record.originProvinceDefID != gameState.getProvinceDefID()) ||
				(record.originLocationIndex != gameState.getLocationIndex()) ||
				(record.giverX < 0) || (record.giverZ < 0))
			{
				continue;
			}

			const int dx = std::abs(record.giverX - playerWorldVoxel.x);
			const int dz = std::abs(record.giverZ - playerWorldVoxel.z);
			const int dist = std::max(dx, dz) + (std::min(dx, dz) / 4);
			if (dist < nearestDist)
			{
				nearestDist = dist;
				nearestErrand = &record;
			}
		}

		int entryKey = 160; // 0xA0: no work
		if (nearestErrand != nullptr)
		{
			dialogueManager.activeQuestRecord = nearestErrand;
			const Double2 dirVec(
				static_cast<double>(nearestErrand->giverX - playerWorldVoxel.x),
				static_cast<double>(nearestErrand->giverZ - playerWorldVoxel.z));
			if (dirVec.lengthSquared() >= Constants::Epsilon)
			{
				dialogueManager.dialogueDirection = CardinalDirection::getDirectionName(dirVec.normalized());
			}
			else
			{
				dialogueManager.dialogueDirection = CardinalDirectionName::North;
			}

			const int stage = std::clamp(nearestErrand->stage, 0, 3);
			if (nearestDist <= 0x28)
			{
				entryKey = 0xBF + stage;
			}
			else if (nearestDist <= 0x50)
			{
				entryKey = 0xBB + stage;
			}
			else
			{
				entryKey = 0xBA;
			}
		}

		const std::string &entryValue = dialogueManager.getRandomTemplateDatEntryValue(entryKey);
		dialogueStr = entryValue;
	}

	const std::string text = dialogueManager.getSubstitutedText(dialogueStr.c_str());
	dialogueManager.activeQuestRecord = prevActiveQuest;
	dialogueManager.dialogueDirection = prevDirection;

	GameWorldPopUpClosedCallback callback = [&uiManager]()
	{
		uiManager.disableTopMostContext();
		GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Citizen);
	};

	GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, callback);
}

void GameWorldUI::onNpcEquipmentBuyButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();
	GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::EquipmentBuyItem);
}

void GameWorldUI::onNpcEquipmentSellButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();
	GameWorldUI::showConversationListBox(ConversationListBoxType::EquipmentSell);
}

void GameWorldUI::onNpcEquipmentRepairButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();
	RepairBegin();
}

void GameWorldUI::onNpcEquipmentStealButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();

	const Player &player = game.player;
	if (player.inventory.getOccupiedSlotCount() >= StealInventorySlots)
	{
		StealSayFull(ConversationMessageBoxType::Equipment);
		return;
	}

	ArenaRandom &arenaRandom = game.arenaRandom;
	const int serviceQuality = GameWorldUI::getCurrentServiceQuality(arenaRandom);
	const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
	int thievingChance = 0;
	const bool isStealSuccessful = ArenaPlayerUtils::attemptThieving(serviceQuality, charClassDef.thievingDivisor, player.level, player.primaryAttributes, arenaRandom, &thievingChance);
	if (!isStealSuccessful)
	{
		GameWorldUI::onPlayerStealItemFailure(thievingChance, ConversationMessageBoxType::Equipment);
		return;
	}

	// 1194:FD0C: a coin chooses the weapons or the armour, then one record of that list.
	const bool weapons = arenaRandom.next(2) != 0;
	const int shopLevel = serviceQuality;
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
	EnsureEquipmentMagic();
	std::vector<ItemDefinitionID> stealableIDs;
	for (int id = 0; id < itemLibrary.getCount(); id++)
	{
		if (IsGeneratedGear(id))
		{
			continue;
		}

		const ItemDefinition &itemDef = itemLibrary.getDefinition(id);
		const bool rightKind = weapons ? (itemDef.type == ItemType::Weapon) : ((itemDef.type == ItemType::Armor) || (itemDef.type == ItemType::Shield));
		if (rightKind && ShopOffersItem(itemDef, shopLevel, charClassDef, exeData))
		{
			stealableIDs.emplace_back(id);
		}
	}

	const ShopVisitStock &visit = StockForCurrentShop();
	const std::vector<ItemDefinitionID> &magicIDs = weapons ? visit.weapons : visit.armors;
	stealableIDs.insert(stealableIDs.end(), magicIDs.begin(), magicIDs.end());
	if (stealableIDs.empty())
	{
		GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Equipment);
		return;
	}

	const ItemDefinitionID stolenID = stealableIDs[arenaRandom.next(static_cast<int>(stealableIDs.size()))];
	if (!StealHasRoom(player.inventory, stolenID))
	{
		StealSayFull(ConversationMessageBoxType::Equipment);
		return;
	}

	if (!CanPlayerCarryItem(player, stolenID, 1))
	{
		GameWorldUI::showTextPopUp("You are carrying too much weight!", GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment,
			GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::Equipment));
		return;
	}

	Player &thief = game.player;
	const std::string text = String::replace(exeData.services.equipmentStealSuccess, "%s", itemLibrary.getDefinition(stolenID).getDisplayNameWithoutQty().c_str());
	thief.inventory.insert(stolenID);
	TakeFromCurrentStock(stolenID);
	GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment,
		GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::Equipment));
}

void GameWorldUI::onNpcEquipmentBuyWeaponsButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();
	GameWorldUI::showConversationListBox(ConversationListBoxType::EquipmentWeapons);
}

void GameWorldUI::onNpcEquipmentBuyArmorButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();
	GameWorldUI::showConversationListBox(ConversationListBoxType::EquipmentArmor);
}

void GameWorldUI::onNpcMagesGuildBuyButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();
	GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::MagesGuildBuyItem);
}

void GameWorldUI::onNpcMagesGuildDetectMagicButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();

	auto returnToGuild = []()
	{
		Game &game = *GameWorldUI::state.game;
		game.uiManager.disableTopMostContext();
		GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::MagesGuild);
	};
	auto tellGuild = [returnToGuild](const std::string &text)
	{
		GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, returnToGuild);
	};

	const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
	const ItemInventory &inventory = game.player.inventory;
	std::vector<ChoiceListEntry> entries;
	for (int i = 0; i < inventory.getTotalSlotCount(); i++)
	{
		const ItemInstance &itemInst = inventory.getSlot(i);
		if (!itemInst.isValid())
		{
			continue;
		}

		const ItemDefinition &itemDef = itemLibrary.getDefinition(itemInst.defID);
		ChoiceListEntry entry;
		entry.text = itemDef.getShownName(itemInst.identified, itemInst.stackAmount);
		if (entry.text.size() > 28)
		{
			entry.text.resize(28);
		}

		const int slotIndex = i;
		entry.onSelected = [slotIndex, tellGuild]()
		{
			CloseChoiceList();
			Game &game = *GameWorldUI::state.game;
			Player &player = game.player;
			ItemInstance &itemInst = player.inventory.getSlot(slotIndex);
			if (!itemInst.isValid())
			{
				tellGuild("The item is gone.");
				return;
			}

			const ItemDefinition &itemDef = ItemLibrary::getInstance().getDefinition(itemInst.defID);
			if (itemInst.identified)
			{
				tellGuild("You already know what that is.");
				return;
			}

			const int price = ApplyHolidayPrice(std::max(itemDef.getGoldValue() / 10, 1), HolidayShopGuild, 3);
			std::vector<ChoiceListEntry> confirm;
			ChoiceListEntry pay;
			pay.text = (price == 0) ? BinaryAssetLibrary::getInstance().getExeData().services.magesGuildIdentifyFree : ("Pay " + std::to_string(price) + " gold");
			pay.onSelected = [slotIndex, price, tellGuild]()
			{
				CloseChoiceList();
				Game &game = *GameWorldUI::state.game;
				Player &player = game.player;
				if (player.gold < price)
				{
					tellGuild("You do not have enough gold.");
					return;
				}

				ItemInstance &itemInst = player.inventory.getSlot(slotIndex);
				if (!itemInst.isValid() || itemInst.identified)
				{
					tellGuild("You already know what that is.");
					return;
				}

				player.gold -= price;
				const ItemDefinitionID defID = itemInst.defID;
				const int amount = itemInst.stackAmount;
				const ItemDefinition &itemDef = ItemLibrary::getInstance().getDefinition(defID);
				if (itemDef.type == ItemType::Consumable)
				{
					for (int i = 0; i < player.inventory.getTotalSlotCount(); i++)
					{
						if (i == slotIndex)
						{
							continue;
						}

						ItemInstance &other = player.inventory.getSlot(i);
						if (other.isValid() && other.identified && (other.defID == defID))
						{
							other.stackAmount += amount;
							itemInst.clear();
							tellGuild(std::string("It is a ") + itemDef.getDisplayNameWithoutQty() + ".");
							return;
						}
					}
				}

				itemInst.identified = true;
				tellGuild(std::string("It is a ") + itemDef.getDisplayNameWithoutQty() + ".");
			};
			confirm.emplace_back(std::move(pay));
			ShowChoiceListPopUp("Detect Magic", confirm, []()
			{
				GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::MagesGuild);
			});
		};
		entries.emplace_back(std::move(entry));
	}

	if (entries.empty())
	{
		tellGuild("You have nothing to identify.");
		return;
	}

	ShowChoiceListPopUp("Detect Magic", entries, []()
	{
		GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::MagesGuild);
	});
}

void GameWorldUI::onNpcMagesGuildSpellmakerButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();
	SpellmakerUi::open(game);
}

void GameWorldUI::onNpcMagesGuildStealButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();
	GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::MagesGuildSteal);
}

void GameWorldUI::onNpcMagesGuildBuyPotionsButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();
	GameWorldUI::showConversationListBox(ConversationListBoxType::MagesGuildPotions);
}

void GameWorldUI::onNpcMagesGuildBuyMagicItemsButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();
	GameWorldUI::showConversationListBox(ConversationListBoxType::MagesGuildMagicItems);
}

void GameWorldUI::onNpcMagesGuildBuySpellsButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();
	GameWorldUI::showConversationListBox(ConversationListBoxType::MagesGuildSpells);
}

void GameWorldUI::onNpcMagesGuildStealPotionsButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();

	ArenaRandom &arenaRandom = game.arenaRandom;
	const int serviceQuality = GameWorldUI::getCurrentServiceQuality(arenaRandom);

	const Player &player = game.player;
	const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
	int thievingChance = 0;
	const bool isStealSuccessful = ArenaPlayerUtils::attemptThieving(serviceQuality, charClassDef.thievingDivisor, player.level, player.primaryAttributes, arenaRandom, &thievingChance);
	if (isStealSuccessful)
	{
		ItemLibraryPredicate stealableItemsPredicate = [](const ItemDefinition &itemDef)
		{
			return itemDef.type == ItemType::Consumable;
		};

		GameWorldUI::onPlayerStealItemSuccess(stealableItemsPredicate, ConversationMessageBoxType::MagesGuild);
	}
	else
	{
		GameWorldUI::onPlayerStealItemFailure(thievingChance, ConversationMessageBoxType::MagesGuild);
	}
}

void GameWorldUI::onNpcMagesGuildStealMagicItemsButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();

	ArenaRandom &arenaRandom = game.arenaRandom;
	const int serviceQuality = GameWorldUI::getCurrentServiceQuality(arenaRandom);

	const Player &player = game.player;
	const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
	int thievingChance = 0;
	const bool isStealSuccessful = ArenaPlayerUtils::attemptThieving(serviceQuality, charClassDef.thievingDivisor, player.level, player.primaryAttributes, arenaRandom, &thievingChance);
	if (isStealSuccessful)
	{
		EnsureGuildMagic();
		const std::vector<ItemDefinitionID> &stock = StockForCurrentShop().guild;
		if (stock.empty())
		{
			GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::MagesGuild);
			return;
		}

		const ItemDefinitionID stolenID = stock[game.arenaRandom.next(static_cast<int>(stock.size()))];
		if (!StealHasRoom(game.player.inventory, stolenID))
		{
			StealSayFull(ConversationMessageBoxType::MagesGuild);
			return;
		}

		if (!CanPlayerCarryItem(game.player, stolenID, 1))
		{
			GameWorldUI::showTextPopUp("You are carrying too much weight!", GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment,
				GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::MagesGuild));
			return;
		}

		const std::string text = String::replace(BinaryAssetLibrary::getInstance().getExeData().services.equipmentStealSuccess, "%s",
			ItemLibrary::getInstance().getDefinition(stolenID).getDisplayNameWithoutQty().c_str());
		game.player.inventory.insert(stolenID);
		TakeFromCurrentStock(stolenID);
		GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, GameWorldUiView::StatusPopUpTextAlignment,
			GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::MagesGuild));
	}
	else
	{
		GameWorldUI::onPlayerStealItemFailure(thievingChance, ConversationMessageBoxType::MagesGuild);
	}
}

void GameWorldUI::onNpcTavernBuyDrinksButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();
	GameWorldUI::showConversationListBox(ConversationListBoxType::TavernDrinks);
}

void GameWorldUI::onNpcTavernGetARoomButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();
	GameWorldUI::showConversationListBox(ConversationListBoxType::TavernRooms);
}

void GameWorldUI::onNpcTavernSneakIntoARoomButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();

	GameState &gameState = game.gameState;
	Random &random = game.random;
	ArenaRandom &arenaRandom = game.arenaRandom;
	const int serviceQuality = GameWorldUI::getCurrentServiceQuality(arenaRandom);

	const Player &player = game.player;
	const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
	int thievingChance = 0;
	const bool isSneakingSuccessful = ArenaPlayerUtils::attemptThieving(serviceQuality, charClassDef.thievingDivisor, player.level, player.primaryAttributes, arenaRandom, &thievingChance);
	
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();

	std::string text;
	std::string fontName;
	GameWorldPopUpClosedCallback callback;
	if (isSneakingSuccessful)
	{
		Span<const std::string> roomTypeNames = exeData.services.tavernRoomTypes;
		const int roomType = random.next(roomTypeNames.getCount());
		const int rentedRoomHours = 24;
		gameState.setTavernRentedRoom(roomType, rentedRoomHours);

		const std::string &roomName = roomTypeNames[roomType];
		text = String::format(exeData.services.tavernSneakIntoRoomSuccessful.c_str(), roomName.c_str());
		text = String::distributeNewlines(text, 60);

		fontName = GameWorldUiView::StatusPopUpFontName;
		callback = [&uiManager]()
		{
			uiManager.disableTopMostContext();
			GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Tavern);
		};
	}
	else
	{
		text = exeData.services.tavernSneakIntoRoomUnsuccessful;
		fontName = ArenaFontName::A;
		callback = [&game, &uiManager, &gameState, thievingChance]()
		{
			uiManager.disableTopMostContext();
			// tavern.rs:35 / 0000:3F6E: caught only if d100 < (100 - thievingChance).
			const int caughtBelow = std::clamp(100 - thievingChance, 0, 100);
			if (game.arenaRandom.next(100) < caughtBelow)
			{
				GameWorldUI::onCloseConversationButtonSelected(MouseButtonType::Left);
				gameState.queueCityGuardEncounter(game, false);
			}
			else
			{
				GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Tavern);
			}
		};
	}

	GameWorldUI::showTextPopUp(text.c_str(), fontName, TextAlignment::TopLeft, callback);
}

void GameWorldUI::onNpcTavernRumorsButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();
	GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::TavernRumors);
}

void GameWorldUI::onNpcTavernRumorsGeneralButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();

	DialogueManager &dialogueManager = game.dialogueManager;

	// 1194:E3F7. The low byte of (clock + the player's x) / 8: an odd number of
	// set bits is "nothing" (9Fh), an even number is a rumor (B9h). A quest
	// already being told would replace the rumor; there are no quests yet.
	constexpr int uninterestingRumorEntryKey = 159;
	constexpr int randomRumorEntryKey = 185;
	const uint16_t clock = static_cast<uint16_t>(game.gameState.getArenaMinutes());
	const uint16_t playerX = static_cast<uint16_t>(static_cast<int>(game.player.getFeetPosition().x * MIFUtils::ARENA_UNITS));
	const uint8_t mixed = static_cast<uint8_t>(static_cast<uint16_t>(clock + playerX) >> 3);
	int setBits = 0;
	for (uint8_t bits = mixed; bits != 0; bits = static_cast<uint8_t>(bits & (bits - 1)))
	{
		setBits++;
	}
	const int entryKey = ((setBits % 2) != 0) ? uninterestingRumorEntryKey : randomRumorEntryKey;

	const std::string &entryValue = dialogueManager.getRandomTemplateDatEntryValue(entryKey);
	const std::string text = dialogueManager.getSubstitutedText(entryValue.c_str());

	GameWorldPopUpClosedCallback callback = [&uiManager]()
	{
		uiManager.disableTopMostContext();
		GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Tavern);
	};

	GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, callback);
}

static std::string QuestTemplateText(Game &game, int key)
{
	DialogueManager &dialogueManager = game.dialogueManager;
	const std::string &entryValue = dialogueManager.getRandomTemplateDatEntryValue(key);
	return dialogueManager.getSubstitutedText(entryValue.c_str());
}

static std::string QuestTemplateTextForRecord(Game &game, const QuestRecord &record, int key)
{
	DialogueManager &dialogueManager = game.dialogueManager;
	const QuestRecord *prevRecord = dialogueManager.activeQuestRecord;
	dialogueManager.activeQuestRecord = &record;
	const std::string text = QuestTemplateText(game, key);
	dialogueManager.activeQuestRecord = prevRecord;
	return text;
}

static int ArtifactInformantDaysLeft(const Game &game)
{
	const Player &player = game.player;
	if (player.artifactInformantDays <= 0)
	{
		return 0;
	}

	const uint32_t now = game.gameState.getArenaMinutes();
	const uint32_t elapsedDays = (now - player.artifactInformantStartMinute) / 0x5A0u;
	const int left = player.artifactInformantDays - static_cast<int>(elapsedDays);
	return (left > 0) ? left : 0;
}

static void CompleteArtifactInformantDeal(Game &game, int agreed, bool useText2)
{
	const GameWorldPopUpClosedCallback returnToTavern = GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::Tavern);
	Player &player = game.player;
	if (static_cast<uint32_t>(agreed) > player.gold)
	{
		GameWorldUI::showTextPopUp("You do not have enough gold.", GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, returnToTavern);
		return;
	}

	player.gold -= static_cast<uint32_t>(agreed);
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const int questStep = player.artifactStep;
	const int mapProvince = static_cast<int>(exeData.quests.artifactProvinces[questStep]);
	const uint32_t minutes = game.gameState.getArenaMinutes();
	const std::string dungeonName = GenerateArtifactDungeonName(exeData, player.artifactNameSeed, false, minutes);
	const int locationIndex = PickArtifactRandomDungeon(game, mapProvince);
	if (locationIndex < 0)
	{
		GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Tavern);
		return;
	}

	player.artifactMapDungeonName = dungeonName;
	RevealArtifactQuestDungeon(game, mapProvince, locationIndex, dungeonName);
	player.artifactMapLocation = locationIndex;
	player.artifactInformantTold = true;
	player.artifactInformantMet = true;
	game.player.quests.logLines.emplace_back(QuestTemplateText(game, 0x1F6));
	const std::string speech = InformantTextLine(game, questStep, useText2, 1);
	GameWorldUI::showTextPopUp(speech.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, returnToTavern);
}

static void StartInformantPaidD019(Game &game)
{
	// 1194:D019. Price already named (0FE6 bit 0): ARTFACT2 row 0 with Yes/No, no haggle.
	const Player &player = game.player;
	const int step = player.artifactStep;
	const std::string offerLine = InformantTextLine(game, step, true, 0);
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const GameWorldPopUpClosedCallback returnToTavern = GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::Tavern);
	std::vector<ChoiceListEntry> entries;
	ChoiceListEntry yes;
	yes.text = exeData.services.equipmentItemEquippedWhenSellingYes;
	yes.onSelected = []()
	{
		CloseChoiceList();
		Game &dealGame = *GameWorldUI::state.game;
		CompleteArtifactInformantDeal(dealGame, dealGame.player.artifactInformantPrice, true);
	};
	ChoiceListEntry no;
	no.text = exeData.services.equipmentItemEquippedWhenSellingNo;
	no.onSelected = [step, returnToTavern]()
	{
		CloseChoiceList();
		Game &declinedGame = *GameWorldUI::state.game;
		const std::string bye = InformantTextLine(declinedGame, step, true, 3);
		GameWorldUI::showTextPopUp(bye.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, returnToTavern);
	};
	entries.emplace_back(std::move(yes));
	entries.emplace_back(std::move(no));
	ShowChoiceListPopUp(offerLine.c_str(), entries, []()
	{
		GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Tavern);
	});
}

bool GameWorldUI::tryStartArtifactInformant()
{
	// 1194:CED7, D019, and CFAF. The informant waits in the exact tavern chosen from 1AB5 in the offering city.
	if (GameWorldUI::state.game == nullptr)
	{
		return false;
	}

	Game &game = *GameWorldUI::state.game;
	Player &player = game.player;
	if (!player.artifactOffered || player.artifactInformantTold || player.artifactHeld)
	{
		return false;
	}

	const MapDefinition &mapDef = game.gameState.getActiveMapDef();
	if ((mapDef.getMapType() != MapType::Interior) ||
		(mapDef.getSubDefinition().interior.interiorType != ArenaInteriorType::Tavern))
	{
		return false;
	}

	const MapDefinitionInterior &mapDefInterior = mapDef.getSubDefinition().interior;
	if ((game.gameState.getProvinceDefID() != player.artifactInformantProvinceDefID) ||
		(game.gameState.getLocationIndex() != player.artifactInformantLocationIndex) ||
		!mapDefInterior.doorVoxelOffset.has_value() ||
		(*mapDefInterior.doorVoxelOffset != player.artifactInformantDoorOffset))
	{
		return false;
	}

	if (ArtifactInformantDaysLeft(game) <= 0)
	{
		player.artifactOffered = false;
		player.artifactInformantTold = false;
		player.artifactInformantMet = false;
		player.artifactInformantPriceNamed = false;
		player.artifactMapLocation = -1;
		return false;
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const int step = player.artifactStep;
	if ((step < 0) || (step >= static_cast<int>(std::size(exeData.quests.artifactProvinces))))
	{
		return false;
	}

	const bool alreadyMet = player.artifactInformantMet;
	player.artifactInformantMet = true;

	if (player.artifactInformantPriceNamed)
	{
		StartInformantPaidD019(game);
		return true;
	}

	const int haggleMode = alreadyMet ? 6 : 5;
	const std::string &itemName = exeData.quests.artifactNames[step];
	StartHaggle(haggleMode, player.artifactInformantPrice, itemName, ConversationMessageBoxType::Tavern,
		[alreadyMet](int agreed)
	{
		Game &dealGame = *GameWorldUI::state.game;
		if (agreed <= 0)
		{
			GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Tavern);
			return;
		}

		CompleteArtifactInformantDeal(dealGame, agreed, alreadyMet);
	});

	return true;
}

bool GameWorldUI::tryAdvanceErrand(ConversationMessageBoxType returnBox)
{
	// 1194:8F99. Stage 0 and 3 finish at the goal. Stage 1 marks the goal, then finishes back at the tavern.
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	const MapDefinition &mapDef = game.gameState.getActiveMapDef();
	if (mapDef.getMapType() != MapType::Interior)
	{
		return false;
	}

	const MapDefinitionInterior &interior = mapDef.getSubDefinition().interior;
	if (!interior.doorVoxelOffset.has_value())
	{
		return false;
	}

	const int door = *interior.doorVoxelOffset;
	const int hereProvince = game.gameState.getProvinceDefID();
	const int hereLocation = game.gameState.getLocationIndex();
	QuestBoard &board = game.player.quests;
	for (int i = 0; i < QuestBoard::SlotCount; i++)
	{
		QuestRecord &record = board.errands[i];
		if ((record.kind != QuestRecord::KindUnderway) || !record.errand ||
			(record.originProvinceDefID != hereProvince) || (record.originLocationIndex != hereLocation))
		{
			continue;
		}

		const bool atGoal = record.goalDoor == door;
		const bool atGiver = record.giverDoor == door;
		const bool finishHere = ((record.stage == 0) || (record.stage == 3)) ? atGoal
			: (record.goalReached && atGiver);
		const bool markGoal = (record.stage == 1) && !record.goalReached && atGoal;
		if (!finishHere && !markGoal)
		{
			continue;
		}

		const bool palace = interior.interiorType == ArenaInteriorType::Palace;
		const GameWorldPopUpClosedCallback afterwards = palace
			? GameWorldPopUpClosedCallback([]()
			{
				Game &game = *GameWorldUI::state.game;
				GameWorldUiController::onPopUpSelected(game);
			})
			: GameWorldUI::makeReturnToMessageBoxCallback(returnBox);
		if (markGoal)
		{
			record.goalReached = true;
			const std::string text = QuestTemplateTextForRecord(game, record, 0x5D);
			GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, afterwards);
			return true;
		}

		Player &player = game.player;
		const uint32_t rewardGold = record.rewardGold;
		player.gold += static_cast<int>(rewardGold);
		const int level = std::max(player.level, 1);
		const int experience = std::max(level * 0x32, 0xC8);
		player.experience += experience;
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		const int textIndex = record.stage + 7;
		const int textKey = ((textIndex >= 0) && (textIndex < static_cast<int>(std::size(exeData.equipment.questDoneTextIds))))
			? exeData.equipment.questDoneTextIds[textIndex] : 0;
		const std::string text = (textKey > 0) ? QuestTemplateTextForRecord(game, record, textKey) : std::string();
		record.clear();
		DebugLogFormat("Quest errand finished. +%u gold, +%d experience.", rewardGold, experience);
		GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, afterwards);
		return true;
	}

	for (int i = 0; i < QuestBoard::SlotCount; i++)
	{
		QuestRecord &record = board.provinceQuests[i];
		if ((record.kind != QuestRecord::KindUnderway) || record.errand ||
			((record.stage > 1) && (record.stage != 3) && (record.stage != 4) && (record.stage != 5) && (record.stage != 6)))
		{
			continue;
		}

		const bool atTarget = (hereProvince == record.targetProvinceDefID) && (hereLocation == record.targetLocationIndex) &&
			((record.goalDoor < 0) ? (interior.interiorType == ArenaInteriorType::Palace) : (record.goalDoor == door));
		const bool backAtPalace = record.goalReached && (interior.interiorType == ArenaInteriorType::Palace) &&
			(hereProvince == record.originProvinceDefID) && (hereLocation == record.originLocationIndex);
		const bool markGoal = (record.stage == 1) && !record.goalReached && atTarget;
		const bool finishHere = (((record.stage == 0) || (record.stage == 3)) && atTarget) || ((record.stage == 1) && backAtPalace) ||
			(((record.stage == 4) || (record.stage == 5) || (record.stage == 6)) && record.goalReached && backAtPalace);
		if (!markGoal && !finishHere)
		{
			continue;
		}

		const bool palace = interior.interiorType == ArenaInteriorType::Palace;
		const GameWorldPopUpClosedCallback afterwards = palace
			? GameWorldPopUpClosedCallback([]()
			{
				Game &closedGame = *GameWorldUI::state.game;
				GameWorldUiController::onPopUpSelected(closedGame);
			})
			: GameWorldUI::makeReturnToMessageBoxCallback(returnBox);
		if (markGoal)
		{
			record.goalReached = true;
			const std::string text = QuestTemplateTextForRecord(game, record, 0x2E);
			GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, afterwards);
			return true;
		}

		Player &player = game.player;
		const uint32_t rewardGold = record.rewardGold;
		player.gold += static_cast<int>(rewardGold);
		const int level = std::max(player.level, 1);
		const int experience = std::max(level * 0x1F4, 0xC8);
		player.experience += experience;
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		const int textKey = ((record.stage >= 0) && (record.stage < static_cast<int>(std::size(exeData.equipment.questDoneTextIds))))
			? exeData.equipment.questDoneTextIds[record.stage] : 0;
		const std::string text = (textKey > 0) ? QuestTemplateTextForRecord(game, record, textKey) : std::string();
		record.clear();
		DebugLogFormat("Province quest finished. +%u gold, +%d experience.", rewardGold, experience);
		GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, afterwards);
		return true;
	}

	return false;
}

static void ShowNextExpiredErrand(const std::vector<std::string> &texts, size_t index)
{
	if (index >= texts.size())
	{
		return;
	}

	GameWorldUI::showTextPopUp(texts[index].c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft,
		[texts, index]()
	{
		Game &closedGame = *GameWorldUI::state.game;
		if (index + 1 < texts.size())
		{
			ShowNextExpiredErrand(texts, index + 1);
		}
		else
		{
			GameWorldUiController::onPopUpSelected(closedGame);
		}
	});
}

void GameWorldUI::expireErrands()
{
	// 1194:99F8. A new day drops every errand whose deadline is already past.
	// One that was under way is told about first. An offer that was never taken goes quietly.
	if (GameWorldUI::state.game == nullptr)
	{
		return;
	}
	Game &game = *GameWorldUI::state.game;
	const uint32_t now = game.gameState.getArenaMinutes();
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	std::vector<std::string> texts;
	for (QuestRecord &record : game.player.quests.errands)
	{
		if ((record.kind == QuestRecord::KindFree) || (now <= record.deadlineMinute))
		{
			continue;
		}

		if ((record.kind == QuestRecord::KindUnderway) && (record.stage >= 0) &&
			(record.stage < static_cast<int>(std::size(exeData.equipment.errandFailTextIds))))
		{
			const int key = static_cast<int>(exeData.equipment.errandFailTextIds[record.stage]) + 0x4FA;
			texts.emplace_back(QuestTemplateTextForRecord(game, record, key));
		}

		DebugLogFormat("Quest errand expired (stage %d, kind %d).", record.stage, record.kind);
		record.clear();
	}

	ShowNextExpiredErrand(texts, 0);
}

void GameWorldUI::expireProvinceQuests()
{
	// 1194:98E8 for the find quests only. Stage 0 fails quietly. Stage 1 speaks if the goal was reached.
	if (GameWorldUI::state.game == nullptr)
	{
		return;
	}
	Game &game = *GameWorldUI::state.game;
	const uint32_t now = game.gameState.getArenaMinutes();
	QuestBoard &board = game.player.quests;
	constexpr uint32_t hundredDays = 100u * 1440u;
	for (QuestFailure &failure : board.failures)
	{
		if ((failure.stage < 0) || (now < failure.forgetAt))
		{
			continue;
		}

		for (QuestRecord &record : board.provinceQuests)
		{
			if ((record.kind == QuestRecord::KindFailed) && (record.stage == failure.stage) &&
				(record.originLocationIndex == failure.locationIndex))
			{
				record.clear();
			}
		}

		failure.stage = -1;
	}

	std::vector<std::string> texts;
	for (QuestRecord &record : board.provinceQuests)
	{
		if ((record.kind == QuestRecord::KindUnderway) && !record.errand && (record.stage == 3))
		{
			// 1194:98E8. The last day before the deadline fails the escort. Past the deadline it only warns once.
			if (now + 1440u < record.deadlineMinute)
			{
				continue;
			}

			if (now > record.deadlineMinute)
			{
				if (!record.warned)
				{
					texts.emplace_back(QuestTemplateTextForRecord(game, record, 0x19));
					record.warned = true;
				}

				continue;
			}

			texts.emplace_back(QuestTemplateTextForRecord(game, record, 0x1A));
		}
		else
		{
			// 1194:98E8. A finished guard quest does not expire.
			if ((record.stage == 6) && record.goalReached)
			{
				continue;
			}

			const uint32_t due = (record.stage == 4) ? (record.deadlineMinute + 1440u) : record.deadlineMinute;
			if ((record.kind != QuestRecord::KindUnderway) || record.errand ||
				((record.stage > 1) && (record.stage != 4) && (record.stage != 5) && (record.stage != 6)) || (now < due))
			{
				continue;
			}

			if ((record.stage == 1) && record.goalReached)
			{
				texts.emplace_back(QuestTemplateTextForRecord(game, record, 0x1E));
			}
			else if ((record.stage == 4) && record.goalReached)
			{
				texts.emplace_back(QuestTemplateTextForRecord(game, record, 0x1B));
			}
			else if ((record.stage == 5) && record.goalReached)
			{
				texts.emplace_back(QuestTemplateTextForRecord(game, record, 0x1D));
			}
		}

		int slot = -1;
		for (int i = 0; i < QuestBoard::FailureCount; i++)
		{
			if (board.failures[i].stage < 0)
			{
				slot = i;
				break;
			}
		}

		if (slot < 0)
		{
			slot = 0;
		}

		board.failures[slot].stage = record.stage;
		board.failures[slot].locationIndex = record.originLocationIndex;
		board.failures[slot].forgetAt = now + hundredDays;
		record.kind = QuestRecord::KindFailed;
		DebugLogFormat("Province quest failed (stage %d).", record.stage);
	}

	ShowNextExpiredErrand(texts, 0);
}

void GameWorldUI::tickQuestAmbush(Game &game)
{
	// 1194:86F2. Every game minute, check for an ambush on the first active province quest (unless stage 6).
	GameWorldUiState &state = GameWorldUI::state;
	GameState &gameState = game.gameState;
	if (!gameState.isActiveMapValid() || gameState.isCamping())
	{
		return;
	}

	const UiManager &uiManager = game.uiManager;
	if ((state.textPopUpContextInstID >= 0 && uiManager.isContextEnabled(ContextName_TextPopUp)) ||
		(state.lootPopUpContextInstID >= 0 && uiManager.isContextEnabled(ContextName_LootPopUp)) ||
		(state.campModalContextInstID >= 0 && uiManager.isContextEnabled(ContextName_CampModal)) ||
		(state.campManualHoursModalContextInstID >= 0 && uiManager.isContextEnabled(ContextName_CampManualHoursModal)) ||
		(state.repairNumberContextInstID >= 0 && uiManager.isContextEnabled(ContextName_RepairNumber)) ||
		(state.riddleContextInstID >= 0 && uiManager.isContextEnabled(ContextName_Riddle)) ||
		(state.conversationModalContextInstID >= 0 && uiManager.isContextEnabled(ContextName_ConversationModal)) ||
		uiManager.isContextEnabled(TextCinematicUI::ContextName) ||
		uiManager.isContextEnabled(CinematicUI::ContextName) ||
		uiManager.isContextEnabled(ImageUI::ContextName))
	{
		return;
	}

	Player &player = game.player;
	const EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	if (entityChunkManager.anyEnemiesNearby(player.getEyePosition()))
	{
		return;
	}

	const MapDefinition &activeMapDef = gameState.getActiveMapDef();
	const MapType activeMapType = activeMapDef.getMapType();
	if (activeMapType == MapType::Interior)
	{
		const ArenaInteriorType interiorType = activeMapDef.getSubDefinition().interior.interiorType;
		const bool ambushAllowedInterior =
			(interiorType == ArenaInteriorType::Dungeon) ||
			(interiorType == ArenaInteriorType::Crypt) ||
			(interiorType == ArenaInteriorType::Tavern);
		if (!ambushAllowedInterior)
		{
			return;
		}
	}

	QuestBoard &board = player.quests;
	const QuestRecord *activeQuest = nullptr;
	for (const QuestRecord &record : board.provinceQuests)
	{
		if (record.kind == QuestRecord::KindUnderway)
		{
			activeQuest = &record;
			break;
		}
	}

	// 1194:9F8A: first quest under way, unless stage 6 (guard).
	if ((activeQuest == nullptr) || (activeQuest->stage == 6))
	{
		return;
	}

	if (board.ambushCountdown <= 0)
	{
		board.ambushCountdown = 1;
	}

	board.ambushCountdown--;
	if (board.ambushCountdown > 0)
	{
		return;
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	ArenaRandom &arenaRandom = game.arenaRandom;

	bool isNight = ArenaClockUtils::isNightForEncounters(gameState.getClock().hours);
	int chanceIndex = 0;
	const bool inCityTavern = (activeMapType == MapType::Interior) &&
		(activeMapDef.getSubDefinition().interior.interiorType == ArenaInteriorType::Tavern) &&
		gameState.isActiveMapNested() &&
		(gameState.getExteriorMapType() == MapType::City);
	if (!inCityTavern)
	{
		chanceIndex = 2;
		isNight = true;
	}

	const int roll = arenaRandom.next(100);
	if (roll <= static_cast<int>(exeData.quests.ambushChances[chanceIndex]))
	{
		// 1194:8795: pick entry from DATA:4C65 by (min(level, 20) + d4) * 3 + row * 0x45.
		const int d4 = arenaRandom.next(4);
		const int levelByte = std::clamp(player.level - 1, 0, 20);
		const int row = std::clamp(activeQuest->ambushRow, 0, ExeDataQuests::AmbushRowCount - 1);
		const int tableOffset = ((levelByte + d4) * 3) + (row * ExeDataQuests::AmbushRowStride);
		const int spawnID = static_cast<int>(exeData.quests.ambushTable[tableOffset]);
		const int count = static_cast<int>(exeData.quests.ambushTable[tableOffset + 1]);
		const int enemyLevel = static_cast<int>(exeData.quests.ambushTable[tableOffset + 2]);

		bool skippedByDay = false;
		if (!isNight)
		{
			for (const uint8_t skipType : exeData.quests.ambushDaySkip)
			{
				if (static_cast<int>(skipType) == spawnID)
				{
					skippedByDay = true;
					break;
				}
			}
		}

		if (!skippedByDay && (count > 0))
		{
			EntityEncounterSpawnInfo spawnInfo;
			spawnInfo.initCreaturesOrHumans(spawnID, enemyLevel, count);
			const int spawned = gameState.spawnEncounterEnemies(game, spawnInfo);
			if (spawned > 0)
			{
				player.ambushOpponentSpawnID = spawnID;
				player.ambushFactionRow = row;
				const std::string text = QuestTemplateTextForRecord(game, *activeQuest, 0x506 + row);
				if (!text.empty())
				{
					ShowQuestPopup(text);
				}
			}
		}
	}

	// Reset countdown to 10..29 minutes (rng.range(0xA, 0x1E)).
	board.ambushCountdown = 10 + arenaRandom.next(20);
}

static bool InQuestDungeon(const Game &game, const QuestRecord &record)
{
	const MapDefinition &mapDef = game.gameState.getActiveMapDef();
	if ((mapDef.getMapType() != MapType::Interior) || (mapDef.getSubDefinition().interior.interiorType != ArenaInteriorType::Dungeon))
	{
		return false;
	}

	return (record.targetProvinceDefID == game.gameState.getProvinceDefID()) && (record.targetLocationIndex == game.gameState.getLocationIndex());
}

static bool OnLastQuestDungeonLevel(const Game &game, const QuestRecord &record)
{
	const MapDefinition &mapDef = game.gameState.getActiveMapDef();
	const int levelCount = mapDef.getLevels().getCount();
	return InQuestDungeon(game, record) && (levelCount > 0) && (game.gameState.getActiveLevelIndex() + 1 >= levelCount);
}

static void ShowQuestPopup(const std::string &text)
{
	GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, []()
	{
		Game &closedGame = *GameWorldUI::state.game;
		GameWorldUiController::onPopUpSelected(closedGame);
	});
}

// 6E0A, "%oth, a rescuer from...". 1194:9F04 shows it when the quest's person is found.
static void ShowQuestItemFoundText(Game &game, const QuestRecord *record = nullptr)
{
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	DialogueManager &dialogueManager = game.dialogueManager;
	const QuestRecord *prevRecord = dialogueManager.activeQuestRecord;
	const std::string prevPrisoner = dialogueManager.questPrisonerName;
	dialogueManager.activeQuestRecord = record;
	if (record != nullptr)
	{
		dialogueManager.questPrisonerName = GameWorldUI::getQuestPersonName(*record);
	}

	std::string text = dialogueManager.getSubstitutedText(exeData.equipment.questItemFoundText.c_str());
	dialogueManager.activeQuestRecord = prevRecord;
	dialogueManager.questPrisonerName = prevPrisoner;
	if (text.empty())
	{
		text = "You found the quest item.";
	}

	ShowQuestPopup(text);
}

// Province quest flats on this level (1194:9FAC). The rescue's person is clicked to find it.
static EntityInstanceID questPersonEntityID = -1;
static int questPersonSlot = -1;
static std::string questPrisonerName;
// The guard quest whose creature could not be placed: any creature dying on the last level counts instead.
static int questGuardFallbackSlot = -1;

// 25CA:0271 / 0233. Quest flats standing dormant until the player approaches within 320h (6.25 voxels).
struct DormantQuestFlat
{
	EntityInstanceID entityInstID;
	WorldInt2 square;
	int spawnID;
	int stage;
};
static std::vector<DormantQuestFlat> questDormantFlats;
static bool questNearbyMessageShown = false;

void GameWorldUI::noticeFetchItem()
{
	// The flats could not be placed: reaching the last level stands in for the item or the person.
	Game &game = *GameWorldUI::state.game;
	for (QuestRecord &record : game.player.quests.provinceQuests)
	{
		if ((record.kind != QuestRecord::KindUnderway) || ((record.stage != 4) && (record.stage != 5)) || record.goalReached)
		{
			continue;
		}

		if (!OnLastQuestDungeonLevel(game, record))
		{
			continue;
		}

		record.goalReached = true;
		DebugLogFormat("Quest dungeon goal found (stage %d).", record.stage);
		ShowQuestItemFoundText(game, &record);
		return;
	}
}

void GameWorldUI::noticeGuardKill(int creatureDefID)
{
	// 2AA1:06F6 and 1194:A19C. The guard quest is marked when a creature of its kind (+30h) dies.
	Game &game = *GameWorldUI::state.game;
	QuestBoard &board = game.player.quests;
	for (int i = 0; i < QuestBoard::SlotCount; i++)
	{
		QuestRecord &record = board.provinceQuests[i];
		if ((record.kind != QuestRecord::KindUnderway) || (record.stage != 6) || record.goalReached || !InQuestDungeon(game, record))
		{
			continue;
		}

		const CreatureDefinitionID wanted = CreatureDefinitionLibrary::getInstance().getDefinitionIdFromOriginalID(record.creature);
		const bool fallback = (questGuardFallbackSlot == i) && OnLastQuestDungeonLevel(game, record);
		if ((creatureDefID != wanted) && !fallback)
		{
			continue;
		}

		record.goalReached = true;
		DebugLogFormat("Quest guard target dead (creature %d).", record.creature);
		return;
	}
}

bool GameWorldUI::tryQuestSurrender(Game &game, EntityInstanceID entityInstID)
{
	// 2AA1:07A4. A person under half its maximum health gives up when a fetch quest names its class (+2Fh, 18h + class):
	// it hands over the item, stops fighting and says so (82E6). It does not die from this hit.
	EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	const EntityInstance &entityInst = entityChunkManager.entities.get(entityInstID);
	const EntityDefinition &entityDef = entityChunkManager.getEntityDef(entityInst.defID);
	if ((entityDef.type != EntityDefinitionType::Enemy) || (entityDef.enemy.type != EnemyEntityDefinitionType::Human) ||
		(entityInst.combatStateID < 0) || (entityInst.behaviorStateID < 0))
	{
		return false;
	}

	EntityCombatState &combatState = entityChunkManager.combatStates.get(entityInst.combatStateID);
	EntityBehaviorState &behaviorState = entityChunkManager.behaviorStates.get(entityInst.behaviorStateID);
	if (behaviorState.enemy.peaceful || (static_cast<double>(combatState.maxHealth >> 1) <= combatState.health))
	{
		return false;
	}

	const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(entityDef.enemy.human.charClassDefID);
	for (QuestRecord &record : game.player.quests.provinceQuests)
	{
		if ((record.kind != QuestRecord::KindUnderway) || (record.stage != 4) || record.goalReached ||
			(record.detail != (0x18 + charClassDef.originalClassIndex)) || !InQuestDungeon(game, record))
		{
			continue;
		}

		record.goalReached = true;
		combatState.health = std::max(combatState.health, 1.0);
		behaviorState.enemy.peaceful = true;
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		std::string text = exeData.equipment.questSurrenderText;
		const size_t nc = text.find("%nc");
		if (nc != std::string::npos)
		{
			text.replace(nc, 3, charClassDef.name);
		}

		text = game.dialogueManager.getSubstitutedText(text.c_str());
		DebugLogFormat("Quest target gave up (class %d).", charClassDef.originalClassIndex);
		ShowQuestPopup(text);
		return true;
	}

	return false;
}

std::string GameWorldUI::getQuestPersonName(const QuestRecord &record)
{
	int race = 0;
	if (record.originProvinceDefID >= 0)
	{
		race = ProvinceLibrary::getInstance().getDefinition(record.originProvinceDefID).originalProvinceIndex;
	}

	race = std::clamp(race, 0, 23);
	const uint32_t sum = record.nameSeed + record.startedAtMinute;
	uint16_t low = static_cast<uint16_t>(sum);
	if (record.stage == 4)
	{
		low = static_cast<uint16_t>((low & 0xFF00) | static_cast<uint8_t>(static_cast<uint8_t>(low) + static_cast<uint8_t>(record.detail)));
	}
	else
	{
		low = static_cast<uint16_t>(low + static_cast<uint16_t>(record.amount) + static_cast<uint16_t>(record.detail));
	}

	const uint32_t seed = (sum & 0xFFFF0000u) | low;
	const bool male = (record.stage == 4) || ((record.amount & 1) == 0);
	ArenaRandom nameRandom(seed);
	return TextAssetLibrary::getInstance().generateNpcName(race, male, nameRandom);
}

// 1194:8F7B with 26F7:0C0A modes 1 and 4. The dungeon gets its name from 6D27 by +32h and becomes known.
// %at is the kind of place by +31h, %dnl the quest person's first name, %mn a name of set 9 + the creature.
static void RevealProvinceQuestDungeon(Game &game, const QuestRecord &record)
{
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
		// Sets past 23 use the same chunks as 22 and 23 (1194:080B).
		ArenaRandom monsterRandom(record.madeSeed);
		replace("%mn", TextAssetLibrary::getInstance().generateNpcName(std::clamp(9 + record.creature, 0, 23), true, monsterRandom));
	}

	WorldMapInstance &worldMapInst = game.gameState.getWorldMapInstance();
	ProvinceInstance &provinceInst = worldMapInst.getProvinceFromDefinition(record.targetProvinceDefID);
	if ((record.targetLocationIndex < 0) || (record.targetLocationIndex >= provinceInst.locations.getCount()))
	{
		return;
	}

	LocationInstance &locationInst = provinceInst.locations[record.targetLocationIndex];
	locationInst.nameOverride = name;
	locationInst.visible = true;
	DebugLogFormat("Province quest dungeon \"%s\" marked.", name.c_str());
}

bool GameWorldUI::isQuestCreatureWaited(const Game &game, int spawnID)
{
	// 1194:89D4. A random encounter does not bring the guard quest's creature (+30h) or the fetch quest's person (+2Fh).
	for (const QuestRecord &record : game.player.quests.provinceQuests)
	{
		if (record.kind != QuestRecord::KindUnderway)
		{
			continue;
		}

		if (((record.stage == 6) && (record.creature == spawnID)) || ((record.stage == 4) && (record.detail == spawnID)))
		{
			return true;
		}
	}

	return false;
}

static void GiveArtifactInventoryItem(Game &game, int step)
{
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	if ((step < 0) || (step >= static_cast<int>(std::size(exeData.quests.artifactPieces))))
	{
		return;
	}

	const uint8_t piece = exeData.quests.artifactPieces[step];
	const int kind = piece & 0x7F;
	const int base = ((kind >= 0) && (kind < static_cast<int>(std::size(exeData.quests.artifactBaseTypes))))
		? static_cast<int8_t>(exeData.quests.artifactBaseTypes[kind]) : 0;
	const std::string &artifactName = exeData.quests.artifactNames[step];
	const uint8_t spellByte = ((kind >= 0) && (kind < static_cast<int>(std::size(exeData.quests.artifactSpells))))
		? exeData.quests.artifactSpells[kind] : 0xFF;
	const int enchantSpell = (spellByte != 0xFF) ? static_cast<int>(spellByte) : -1;
	const uint16_t startCondition = (piece == 0x8D) ? 10000 : 25000;

	ItemLibrary &itemLibrary = ItemLibrary::getInstance();
	ItemDefinition def;
	bool built = false;

	if (piece <= 0x83)
	{
		if ((base >= 7) && (base <= 10))
		{
			for (int i = 0; i < itemLibrary.getBaseCount(); i++)
			{
				const ItemDefinition &candidate = itemLibrary.getDefinition(i);
				if ((candidate.type == ItemType::Shield) && (candidate.shield.armorTypeID == static_cast<ArenaArmorTypeID>(base)))
				{
					def = candidate;
					std::snprintf(def.shield.name, std::size(def.shield.name), "%s", artifactName.c_str());
					def.shield.armorClass = std::min(45, def.shield.armorClass + 15);
					def.shield.materialIndex = 7; // Ebony visual tint
					def.shield.enchantSpell = enchantSpell;
					built = true;
					break;
				}
			}
		}
		else if ((base >= 0) && (base < 7))
		{
			for (int i = 0; i < itemLibrary.getBaseCount(); i++)
			{
				const ItemDefinition &candidate = itemLibrary.getDefinition(i);
				if ((candidate.type == ItemType::Armor) &&
					(candidate.armor.materialType == ArenaArmorMaterialType::Plate) &&
					(candidate.armor.typeID == static_cast<ArenaArmorTypeID>(base)))
				{
					def = candidate;
					std::snprintf(def.armor.name, std::size(def.armor.name), "%s", artifactName.c_str());
					def.armor.plateMaterialDefID = 7; // Ebony visual tint & rating bonus
					def.armor.enchantSpell = enchantSpell;
					built = true;
					break;
				}
			}
		}
	}
	else if (piece <= 0x88)
	{
		for (int i = 0; i < itemLibrary.getBaseCount(); i++)
		{
			const ItemDefinition &candidate = itemLibrary.getDefinition(i);
			if ((candidate.type == ItemType::Weapon) && (candidate.weapon.typeID == static_cast<ArenaWeaponTypeID>(base)))
			{
				def = candidate;
				std::snprintf(def.weapon.name, std::size(def.weapon.name), "%s", artifactName.c_str());
				def.weapon.materialDefID = 7; // Ebony-tier magic weapon
				def.weapon.damageMin += 5;
				def.weapon.damageMax += 5;
				def.weapon.enchantSpell = enchantSpell;
				built = true;
				break;
			}
		}
	}

	else if ((piece >= 0x8A) && (piece <= 0x8C))
	{
		// 1194:D1F1. Special jewelry artifacts (Ring of Phynaster, Ring of Khajiit, Necromancer's Amulet / Warlock's Ring)
		// carry armor rating from DGROUP 7870 + (piece - 8Ah).
		def.init(ItemType::Accessory);
		const int accBase = (piece == 0x8C) ? 3 : std::clamp(base, 0, 3);
		const ArenaAccessoryTypeID accType = static_cast<ArenaAccessoryTypeID>(accBase);
		const int armorRating = static_cast<int>(exeData.quests.artifactArmorRatings[piece - 0x8A]);
		def.accessory.initArmor(artifactName.c_str(), accType, artifactName.c_str(), -1, 100000, armorRating);
		built = true;
	}

	if (!built)
	{
		def.init(ItemType::Trinket);
		const ArenaTrinketTypeID trinketType = ((base >= 0) && (base < 8)) ? static_cast<ArenaTrinketTypeID>(base) : static_cast<ArenaTrinketTypeID>(0);
		def.trinket.init(artifactName.c_str(), trinketType, 25000, artifactName.c_str(), enchantSpell);
		def.trinket.charges = -1;
	}

	def.isArtifact = true;
	def.isEquippable = true;
	def.isStackable = false;

	const ItemDefinitionID defID = itemLibrary.findOrAddDefinition(def);
	Player &player = game.player;
	// Remove any previous artifact slot if one somehow existed.
	for (int i = 0; i < player.inventory.getTotalSlotCount(); i++)
	{
		ItemInstance &slot = player.inventory.getSlot(i);
		if (slot.isValid() && itemLibrary.getDefinition(slot.defID).isArtifact)
		{
			if (slot.isEquipped)
			{
				player.setGearEnchantmentEquipped(slot, itemLibrary.getDefinition(slot.defID), false);
			}
			slot.clear();
		}
	}

	int freeSlot = -1;
	for (int i = 0; i < player.inventory.getTotalSlotCount(); i++)
	{
		if (!player.inventory.getSlot(i).isValid())
		{
			freeSlot = i;
			break;
		}
	}
	if (freeSlot < 0)
	{
		freeSlot = player.inventory.getTotalSlotCount();
		player.inventory.insert(defID);
	}
	else
	{
		ItemInstance &slot = player.inventory.getSlot(freeSlot);
		slot.init(defID);
		slot.condition = startCondition;
		slot.maxCondition = startCondition;
		slot.identified = true;
		slot.charges = -1;
		return;
	}

	if ((freeSlot >= 0) && (freeSlot < player.inventory.getTotalSlotCount()))
	{
		ItemInstance &slot = player.inventory.getSlot(freeSlot);
		if (slot.isValid())
		{
			slot.condition = startCondition;
			slot.maxCondition = startCondition;
			slot.identified = true;
			slot.charges = -1;
		}
	}
}

static void SyncArtifactInventoryCondition(Player &player)
{
	const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
	for (int i = 0; i < player.inventory.getTotalSlotCount(); i++)
	{
		ItemInstance &slot = player.inventory.getSlot(i);
		if (slot.isValid() && itemLibrary.getDefinition(slot.defID).isArtifact)
		{
			slot.condition = static_cast<uint16_t>(std::clamp(player.artifactCondition, 0, static_cast<int>(slot.maxCondition)));
		}
	}
}

static void ArtifactGone(Game &game)
{
	Player &player = game.player;
	const std::string text = QuestTemplateText(game, 0x1F8);
	const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
	bool unequippedWeapon = false;
	for (int i = 0; i < player.inventory.getTotalSlotCount(); i++)
	{
		ItemInstance &slot = player.inventory.getSlot(i);
		if (slot.isValid())
		{
			const ItemDefinition &def = itemLibrary.getDefinition(slot.defID);
			if (def.isArtifact)
			{
				if (slot.isEquipped)
				{
					player.setGearEnchantmentEquipped(slot, def, false);
					if (def.type == ItemType::Weapon)
					{
						unequippedWeapon = true;
					}
				}
				slot.clear();
			}
		}
	}
	if (unequippedWeapon)
	{
		player.setWeaponAnimationFromItem(player.getEquippedWeaponItemDefID());
	}

	player.artifactCondition = 0;
	player.artifactHeld = false;
	DebugLog("Artifact vanished.");
	GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, []()
	{
		Game &closedGame = *GameWorldUI::state.game;
		GameWorldUiController::onPopUpSelected(closedGame);
	});
}

void GameWorldUI::wearArtifact(Game &game, int wear)
{
	// 2AA1:017C, 021B. A landed blow wears the special item by half the damage.
	// At 0 the item leaves and text 1F8h is shown.
	Player &player = game.player;
	if (!player.artifactHeld || (wear <= 0) || (player.artifactCondition <= 0))
	{
		return;
	}

	player.artifactCondition -= wear;
	SyncArtifactInventoryCondition(player);
	if (player.artifactCondition > 0)
	{
		DebugLogFormat("Artifact condition %d.", player.artifactCondition);
		return;
	}

	ArtifactGone(game);
}

void GameWorldUI::useArtifact(Game &game)
{
	// 29CF:07C3. A special item pays half the spell's cost from its condition and
	// casts at level 14h. Type 8Fh arms a sure Open. Type 8Dh yields gold once a day.
	Player &player = game.player;
	if (!player.artifactHeld)
	{
		return;
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	int step = player.artifactHeldStep;
	if ((step < 0) || (step >= static_cast<int>(std::size(exeData.quests.artifactPieces))))
	{
		step = 0;
	}

	const int kind = exeData.quests.artifactPieces[step] & 0x7F;
	const int type = kind | 0x80;
	const int day = static_cast<int>((game.gameState.getArenaMinutes() % 0x7E900u) / 0x5A0u);
	if ((type == 0x8F) || (type == 0x8D))
	{
		if (player.artifactCharmDay == day)
		{
			const std::string &used = exeData.quests.artifactCharmUsed;
			GameWorldUI::showTextPopUp(used.empty() ? "You have already used that today..." : used.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, []()
			{
				Game &closedGame = *GameWorldUI::state.game;
				GameWorldUiController::onPopUpSelected(closedGame);
			});
			return;
		}

		player.artifactCharmDay = day;
		if (type == 0x8F)
		{
			player.effectsState.armOpenSpell(0x7D0, 0x14);
			DebugLog("Skeleton's Key armed.");
			return;
		}

		const int gold = 0x0A + static_cast<int>(game.arenaRandom.next() % (0x65 - 0x0A));
		const int left = player.artifactCondition - gold;
		player.artifactCondition = left;
		SyncArtifactInventoryCondition(player);
		if (left < 0)
		{
			ArtifactGone(game);
			return;
		}

		player.gold += gold;
		const std::string format = exeData.quests.artifactCofferGold.empty() ? std::string("The magic coffer yields %d gold.") : exeData.quests.artifactCofferGold;
		GameWorldUI::setActionText(String::replace(format, "%d", std::to_string(gold)).c_str());
		DebugLogFormat("Coffer yielded %d. Condition %d.", gold, player.artifactCondition);
		return;
	}

	if ((kind < 0) || (kind >= static_cast<int>(std::size(exeData.quests.artifactSpells))))
	{
		return;
	}

	const int spellIndex = exeData.quests.artifactSpells[kind];
	const ArenaTypes::Spellsg &spells = BinaryAssetLibrary::getInstance().getStandardSpells();
	if ((spellIndex < 0) || (spellIndex >= static_cast<int>(spells.size())))
	{
		return;
	}

	const int left = player.artifactCondition - (static_cast<int>(spells[spellIndex].cost) >> 1);
	player.artifactCondition = left;
	SyncArtifactInventoryCondition(player);
	SpellCast::castItemSpell(game, spellIndex, 0x14);
	if (left < 0)
	{
		ArtifactGone(game);
		return;
	}

	DebugLogFormat("Artifact spell %d. Condition %d.", spellIndex, player.artifactCondition);
}

static EntityInstanceID questFlatEntityID = -1;
static int questFlatKind = 0;

static bool IsLastDungeonLevel(const Game &game)
{
	const MapDefinition &mapDef = game.gameState.getActiveMapDef();
	if ((mapDef.getMapType() != MapType::Interior) || (mapDef.getSubDefinition().interior.interiorType != ArenaInteriorType::Dungeon))
	{
		return false;
	}

	const int levelCount = mapDef.getLevels().getCount();
	return (levelCount > 0) && (game.gameState.getActiveLevelIndex() + 1 >= levelCount);
}

static bool ArtifactChestPending(const Game &game)
{
	if (!game.player.artifactOffered || !game.player.artifactInformantTold || !IsLastDungeonLevel(game))
	{
		return false;
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	int step = game.player.artifactStep;
	if ((step < 0) || (step >= static_cast<int>(std::size(exeData.quests.artifactProvinces))))
	{
		step = 0;
	}

	const int provinceIndex = game.gameState.getProvinceDefinition().originalProvinceIndex;
	const int hereLocation = game.gameState.getLocationIndex();
	if ((game.player.artifactNextLocation < 0) && (provinceIndex == static_cast<int>(exeData.quests.artifactProvinces[step])) &&
		(hereLocation == game.player.artifactMapLocation))
	{
		return true;
	}

	return (game.player.artifactNextLocation >= 0) && (provinceIndex == game.player.artifactNextProvince) &&
		(hereLocation == game.player.artifactNextLocation);
}

static bool StaffProvinceMatches(const Game &game)
{
	const Player &player = game.player;
	if ((player.staffPieces < 0) || (player.staffPieces >= 8))
	{
		return false;
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	return game.gameState.getProvinceDefinition().originalProvinceIndex == static_cast<int>(exeData.locations.staffProvinces[player.staffPieces]);
}

static bool IsImperialPalaceDungeon(const Game &game)
{
	const MapDefinition &mapDef = game.gameState.getActiveMapDef();
	return (mapDef.getMapType() == MapType::Interior) && mapDef.getSubDefinition().interior.isFinalDungeon;
}

static bool StaffDungeonKind(const Game &game, LocationMainQuestDungeonDefinitionType kind)
{
	const LocationDefinition &locationDef = game.gameState.getLocationDefinition();
	return (locationDef.type == LocationDefinitionType::MainQuestDungeon) && (locationDef.mainQuest.type == kind);
}

// 2433:0BF4 has no such test: it takes the flat in any dungeon. The main dungeons are marked from the start here,
// so the flat only answers on this piece's turn.
static bool StaffFlatOnTurn(const Game &game)
{
	const Player &player = game.player;
	if (IsImperialPalaceDungeon(game))
	{
		return player.staffPieces == 8;
	}

	if (!StaffProvinceMatches(game))
	{
		return false;
	}

	if (player.staffAgreed && !player.staffParchment && !player.staffPieceMarked && StaffDungeonKind(game, LocationMainQuestDungeonDefinitionType::Map))
	{
		return true;
	}

	return player.staffPieceMarked && player.staffReady && StaffDungeonKind(game, LocationMainQuestDungeonDefinitionType::Staff);
}

static bool StaffPiecePending(const Game &game)
{
	return IsLastDungeonLevel(game) && StaffFlatOnTurn(game);
}

static bool IsStaffFlatDef(const EntityDefinition &def)
{
	return (def.type == EntityDefinitionType::Item) && (def.item.type == ItemEntityDefinitionType::QuestItem);
}

// The staff's flat (C941, the INF's *ITEM 13) stands in the map of some level of the dungeon.
static bool MapHasStaffFlat(const Game &game)
{
	const MapDefinition &mapDef = game.gameState.getActiveMapDef();
	const Span<const LevelDefinition> levels = mapDef.getLevels();
	for (int i = 0; i < levels.getCount(); i++)
	{
		const LevelDefinition &levelDef = levels[i];
		const LevelInfoDefinition &levelInfo = mapDef.getLevelInfoForLevel(i);
		for (int j = 0; j < levelDef.getEntityPlacementDefCount(); j++)
		{
			const LevelEntityPlacementDefinition &placement = levelDef.getEntityPlacementDef(j);
			if (!placement.positions.empty() && IsStaffFlatDef(levelInfo.getEntityDef(placement.id)))
			{
				return true;
			}
		}
	}

	return false;
}

// 2294:0F11. The chest (C93B, *ITEM 7) goes on the last of the level's TARG squares.
static const LevelDefinition &ActiveLevelDef(const Game &game)
{
	const MapDefinition &mapDef = game.gameState.getActiveMapDef();
	return mapDef.getLevels()[game.gameState.getActiveLevelIndex()];
}

static WorldDouble2 SquareCenter(const WorldInt2 &voxel)
{
	return WorldDouble2(static_cast<SNDouble>(voxel.x) + 0.50, static_cast<WEDouble>(voxel.y) + 0.50);
}

static std::optional<WorldDouble2> ArtifactChestSquare(const Game &game)
{
	const LevelDefinition &levelDef = ActiveLevelDef(game);
	const int count = levelDef.getTargetCount();
	if (count <= 0)
	{
		return std::nullopt;
	}

	return SquareCenter(levelDef.getTarget(count - 1).position);
}

static bool IsArtifactChestDef(const EntityDefinition &def, bool locked)
{
	return (def.type == EntityDefinitionType::Container) && (def.container.type == ContainerEntityDefinitionType::Holder) &&
		(def.container.holder.locked == locked);
}

static bool SpawnArtifactChest(Game &game)
{
	EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	EntityDefID defID = -1;
	bool isHolder = false;
	const MapDefinition &mapDef = game.gameState.getActiveMapDef();
	const LevelInfoDefinition &levelInfo = mapDef.getLevelInfoForLevel(game.gameState.getActiveLevelIndex());
	for (const bool locked : { true, false })
	{
		for (int i = 0; (i < levelInfo.getEntityDefCount()) && (defID < 0); i++)
		{
			const EntityDefinition &levelDef = levelInfo.getEntityDef(i);
			if (IsArtifactChestDef(levelDef, locked))
			{
				defID = entityChunkManager.adoptEntityDef(levelDef);
				isHolder = true;
			}
		}
	}

	if (defID < 0)
	{
		EntityDefinitionKey key;
		key.initContainer(true);
		if (!EntityDefinitionLibrary::getInstance().tryGetDefinitionID(key, &defID))
		{
			return false;
		}
	}

	RenderEntityManager &renderEntityManager = game.sceneManager.renderEntityManager;
	renderEntityManager.loadMaterialsForEntity(defID, game.textureManager, game.renderer);
	const EntityDefinition &entityDef = entityChunkManager.getEntityDef(defID);
	const std::optional<int> idleState = entityDef.animDef.findStateIndex(EntityAnimationUtils::STATE_IDLE.c_str());
	if (!idleState.has_value())
	{
		return false;
	}

	const double ceilingScale = game.gameState.getActiveCeilingScale();
	std::optional<WorldDouble2> position = ArtifactChestSquare(game);
	if (position.has_value() && (entityChunkManager.findChunkAtPosition(VoxelUtils::worldPointToChunk(WorldDouble3(position->x, ceilingScale, position->y))) == nullptr))
	{
		position = std::nullopt;
	}

	if (!position.has_value())
	{
		const WorldDouble3 feet = game.player.getFeetPosition();
		Double2 forward(game.player.forward.x, game.player.forward.z);
		const double length = std::sqrt((forward.x * forward.x) + (forward.y * forward.y));
		if (length > 0.01)
		{
			forward.x /= length;
			forward.y /= length;
		}
		else
		{
			forward = Double2(1.0, 0.0);
		}

		position = WorldDouble2(feet.x + forward.x, feet.z + forward.y);
		DebugLog("Artifact chest: no TARG square, placed before the player.");
	}

	EntityInitInfo initInfo;
	initInfo.defID = defID;
	initInfo.feetPosition = WorldDouble3(position->x, ceilingScale, position->y);
	initInfo.initialAnimStateIndex = static_cast<char>(*idleState);
	initInfo.isSensorCollider = true;
	initInfo.hasInventory = true;
	if (isHolder)
	{
		initInfo.isLocked = false;
	}

	const EntityInstanceID entityInstID = entityChunkManager.createEntity(initInfo, game.random, game.physicsSystem, game.renderer);
	if (entityInstID < 0)
	{
		return false;
	}

	questFlatEntityID = entityInstID;
	questFlatKind = 1;
	DebugLogFormat("Artifact chest placed at (%.1f, %.1f), entity %d.", position->x, position->y, entityInstID);
	return true;
}

// 1194:A0FC. Random TARG squares, the RNG seeded from the quest's seed, until a usable one not yet taken comes.
// The game's own seed is not touched.
static std::optional<WorldInt2> PickQuestTarget(const LevelDefinition &levelDef, std::vector<bool> &taken, uint32_t seed)
{
	const int count = levelDef.getTargetCount();
	bool any = false;
	for (int i = 0; i < count; i++)
	{
		any = any || (levelDef.getTarget(i).usable && !taken[i]);
	}

	if (!any)
	{
		return std::nullopt;
	}

	ArenaRandom rng(seed);
	for (int attempt = 0; attempt < 0x10000; attempt++)
	{
		const int index = rng.next(count);
		if (levelDef.getTarget(index).usable && !taken[index])
		{
			taken[index] = true;
			return levelDef.getTarget(index).position;
		}
	}

	return std::nullopt;
}

static bool IsEmptyLevelSquare(const LevelDefinition &levelDef, const WorldInt2 &square)
{
	if ((square.x < 0) || (square.y < 0) || (square.x >= levelDef.getWidth()) || (square.y >= levelDef.getDepth()) || (levelDef.getHeight() < 2))
	{
		return false;
	}

	if (levelDef.getVoxelShapeID(square.x, 1, square.y) != 0)
	{
		return false;
	}

	for (int i = 0; i < levelDef.getEntityPlacementDefCount(); i++)
	{
		for (const WorldDouble2 &position : levelDef.getEntityPlacementDef(i).positions)
		{
			if ((static_cast<int>(std::floor(position.x)) == square.x) && (static_cast<int>(std::floor(position.y)) == square.y))
			{
				return false;
			}
		}
	}

	return true;
}

// 1194:A180. The first empty square around the given one, in the order of the offsets at 6DF4
// (original x and y: row above left to right, then left and right, then row below).
static std::optional<WorldInt2> NearbyEmptySquare(const LevelDefinition &levelDef, const WorldInt2 &center)
{
	constexpr int offsets[8][2] = { { -1, -1 }, { 0, -1 }, { 1, -1 }, { -1, 0 }, { 1, 0 }, { -1, 1 }, { 0, 1 }, { 1, 1 } };
	const OriginalInt2 original = VoxelUtils::worldVoxelToOriginalVoxel(center);
	for (const auto &offset : offsets)
	{
		const WorldInt2 square = VoxelUtils::originalVoxelToWorldVoxel(OriginalInt2(original.x + offset[0], original.y + offset[1]));
		if (IsEmptyLevelSquare(levelDef, square))
		{
			return square;
		}
	}

	return std::nullopt;
}

static bool IsSquareLoaded(const Game &game, const WorldDouble2 &center)
{
	const WorldDouble3 point(center.x, game.gameState.getActiveCeilingScale(), center.y);
	return game.sceneManager.entityChunkManager.findChunkAtPosition(VoxelUtils::worldPointToChunk(point)) != nullptr;
}

// 25CA:0271 brings one creature of the flat's kind at the player's level when the player comes within 320h.
static bool SpawnQuestEnemyAt(Game &game, int spawnID, const WorldInt2 &square, int stage)
{
	const WorldDouble2 center = SquareCenter(square);
	if (!IsSquareLoaded(game, center))
	{
		return false;
	}

	const int level = std::max(game.player.level - 1, 1);
	const EntityInstanceID entityInstID = game.gameState.spawnQuestEnemy(game, spawnID, level, center);
	if (entityInstID < 0)
	{
		return false;
	}

	EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	const EntityInstance &entityInst = entityChunkManager.entities.get(entityInstID);
	if (entityInst.behaviorStateID >= 0)
	{
		EntityBehaviorState &behaviorState = entityChunkManager.behaviorStates.get(entityInst.behaviorStateID);
		if (behaviorState.type == EntityBehaviorStateType::Enemy)
		{
			behaviorState.enemy.dormantFlat = true;
		}
	}

	questDormantFlats.push_back({ entityInstID, square, spawnID, stage });
	DebugLogFormat("Dormant quest flat %d at (%d, %d), entity %d.", spawnID, square.x, square.y, entityInstID);
	return true;
}

static std::string QuestFlatMonsterName(int spawnID)
{
	if (spawnID < 0x18)
	{
		const CreatureDefinitionLibrary &creatureLib = CreatureDefinitionLibrary::getInstance();
		const CreatureDefinitionID defID = creatureLib.getDefinitionIdFromOriginalID(spawnID);
		if (defID >= 0)
		{
			return creatureLib.getDefinition(defID).name;
		}
	}
	else
	{
		const int classIndex = spawnID - 0x18;
		const CharacterClassLibrary &classLib = CharacterClassLibrary::getInstance();
		for (int i = 0; i < classLib.getDefinitionCount(); i++)
		{
			const CharacterClassDefinition &def = classLib.getDefinition(i);
			if (def.originalClassIndex == classIndex)
			{
				return def.name;
			}
		}
	}

	return "creature";
}

// 25CA:0233. A waking flat takes any '+' key trigger standing on its square and holds it until looted.
static void TakeSquareKeyForWakingFlat(Game &game, EntityInstanceID entityInstID, const WorldInt2 &square)
{
	EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	const EntityInstance *entityInst = entityChunkManager.entities.tryGet(entityInstID);
	if ((entityInst == nullptr) || (entityInst->behaviorStateID < 0))
	{
		return;
	}

	EntityBehaviorState &behaviorState = entityChunkManager.behaviorStates.get(entityInst->behaviorStateID);
	if (behaviorState.type != EntityBehaviorStateType::Enemy)
	{
		return;
	}

	const CoordInt2 squareCoord = VoxelUtils::worldVoxelToCoord(square);
	VoxelChunk *voxelChunk = game.sceneManager.voxelChunkManager.findChunkAtPosition(squareCoord.chunk);
	if (voxelChunk == nullptr)
	{
		return;
	}

	int takenKeyID = -1;
	WorldInt3 takenKeyWorldVoxel = WorldInt3::Zero;
	for (const int y : { 1, 0 })
	{
		VoxelTriggerDefID triggerDefID;
		if (voxelChunk->tryGetTriggerDefID(squareCoord.voxel.x, y, squareCoord.voxel.y, &triggerDefID))
		{
			const VoxelTriggerDefinition &triggerDef = voxelChunk->triggerDefs[triggerDefID];
			if (triggerDef.hasKeyDef())
			{
				takenKeyID = triggerDef.key.keyID;
				const VoxelInt3 keyVoxel(squareCoord.voxel.x, y, squareCoord.voxel.y);
				takenKeyWorldVoxel = VoxelUtils::coordToWorldVoxel(CoordInt3(squareCoord.chunk, keyVoxel));
				voxelChunk->triggerDefIndices.erase(keyVoxel);
				break;
			}
		}
	}

	if (takenKeyID < 0)
	{
		return;
	}

	behaviorState.enemy.carriedKeyID = takenKeyID;
	behaviorState.enemy.hasCarriedKeyVoxel = true;
	behaviorState.enemy.carriedKeyVoxel = takenKeyWorldVoxel;
	DebugLogFormat("Quest flat entity %d took '+' key %d from square (%d, %d).", entityInstID, takenKeyID, square.x, square.y);

	// Remove any key entity sitting on the same square so the key isn't duplicated.
	const EntityChunk *entityChunk = entityChunkManager.findChunkAtPosition(squareCoord.chunk);
	if (entityChunk != nullptr)
	{
		for (const EntityInstanceID otherID : entityChunk->entityIDs)
		{
			if (otherID == entityInstID)
			{
				continue;
			}

			const EntityInstance &otherInst = entityChunkManager.entities.get(otherID);
			const EntityDefinition &otherDef = entityChunkManager.getEntityDef(otherInst.defID);
			if ((otherDef.type == EntityDefinitionType::Item) && (otherDef.item.type == ItemEntityDefinitionType::Key))
			{
				const WorldDouble3 otherPos = entityChunkManager.positions.get(otherInst.positionID);
				if ((static_cast<int>(std::floor(otherPos.x)) == square.x) && (static_cast<int>(std::floor(otherPos.z)) == square.y))
				{
					entityChunkManager.queueEntityDestroy(otherID, &squareCoord.chunk);
				}
			}
		}
	}
}

static void TickQuestFlats(Game &game)
{
	if (questDormantFlats.empty())
	{
		return;
	}

	EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	const WorldDouble3 playerPos = game.player.getFeetPosition();
	for (size_t i = 0; i < questDormantFlats.size();)
	{
		const DormantQuestFlat entry = questDormantFlats[i];
		const EntityInstance *entityInst = entityChunkManager.entities.tryGet(entry.entityInstID);
		if ((entityInst == nullptr) || (entityInst->behaviorStateID < 0))
		{
			questDormantFlats.erase(questDormantFlats.begin() + static_cast<ptrdiff_t>(i));
			continue;
		}

		const WorldDouble3 entityPos = entityChunkManager.positions.get(entityInst->positionID);
		const double a = std::abs(entityPos.x - playerPos.x);
		const double b = std::abs(entityPos.z - playerPos.z);
		const double approxDist = (0.25 * std::min(a, b)) + std::max(a, b);

		// 05CA bit 200h / 0000:4D00 (frame.rs:403): one-time quest message 5A6h ("You sense the %qmn is nearby.").
		// Held back by quest_carry (0000:4D00) at stage 4 for monsters (< 0x18).
		if (!questNearbyMessageShown && (approxDist < 10.0))
		{
			const bool heldBack = (entry.stage == 4) && (entry.spawnID < 0x18);
			if (!heldBack)
			{
				questNearbyMessageShown = true;
				game.dialogueManager.questNearbyMonsterName = QuestFlatMonsterName(entry.spawnID);
				const std::string msg = QuestTemplateText(game, 0x5A6);
				game.dialogueManager.questNearbyMonsterName.clear();
				ShowQuestPopup(msg);
			}
		}

		// 25CA:0271: wake up when within 320h units (800 / 128 = 6.25 voxels).
		if (approxDist < 6.25)
		{
			EntityBehaviorState &behaviorState = entityChunkManager.behaviorStates.get(entityInst->behaviorStateID);
			if (behaviorState.type == EntityBehaviorStateType::Enemy)
			{
				behaviorState.enemy.dormantFlat = false;
			}

			TakeSquareKeyForWakingFlat(game, entry.entityInstID, entry.square);
			DebugLogFormat("Quest flat entity %d woke up at approx distance %.2f.", entry.entityInstID, approxDist);
			questDormantFlats.erase(questDormantFlats.begin() + static_cast<ptrdiff_t>(i));
			continue;
		}

		i++;
	}
}

// The rescue's person (PERSON_FLATS + 0Bh + sex, the INF's *ITEM 11 or 12).
static EntityInstanceID SpawnQuestPerson(Game &game, int sex, const WorldInt2 &square)
{
	const MapDefinition &mapDef = game.gameState.getActiveMapDef();
	const LevelInfoDefinition &levelInfo = mapDef.getLevelInfoForLevel(game.gameState.getActiveLevelIndex());
	const LevelVoxelEntityDefID levelDefID = levelInfo.getQuestPersonDefID(sex);
	const WorldDouble2 center = SquareCenter(square);
	if ((levelDefID < 0) || !IsSquareLoaded(game, center))
	{
		return -1;
	}

	EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	const EntityDefID defID = entityChunkManager.adoptEntityDef(levelInfo.getEntityDef(levelDefID));
	game.sceneManager.renderEntityManager.loadMaterialsForEntity(defID, game.textureManager, game.renderer);
	const EntityDefinition &entityDef = entityChunkManager.getEntityDef(defID);
	const std::optional<int> idleState = entityDef.animDef.findStateIndex(EntityAnimationUtils::STATE_IDLE.c_str());
	if (!idleState.has_value())
	{
		return -1;
	}

	EntityInitInfo initInfo;
	initInfo.defID = defID;
	initInfo.feetPosition = WorldDouble3(center.x, game.gameState.getActiveCeilingScale(), center.y);
	initInfo.initialAnimStateIndex = static_cast<char>(*idleState);
	initInfo.isSensorCollider = true;
	return entityChunkManager.createEntity(initInfo, game.random, game.physicsSystem, game.renderer);
}

// 1194:9FAC. On the last level of its dungeon, the first province quest under way at stage 4, 5 or 6 gets its flats
// on TARG squares picked by its seed: stage 4 the creature (+30h) and the person of class +2Fh (the seed turned
// four bits), stage 6 the creature, stage 5 the creature and the person to rescue on the first empty square beside it.
static void PlaceProvinceQuestFlats(Game &game)
{
	questPersonEntityID = -1;
	questPersonSlot = -1;
	questPrisonerName.clear();
	questGuardFallbackSlot = -1;
	questDormantFlats.clear();
	questNearbyMessageShown = false;
	QuestBoard &board = game.player.quests;
	for (int i = 0; i < QuestBoard::SlotCount; i++)
	{
		const QuestRecord &record = board.provinceQuests[i];
		if ((record.kind != QuestRecord::KindUnderway) || record.goalReached || (record.goalKind != 7) || !OnLastQuestDungeonLevel(game, record))
		{
			continue;
		}

		if ((record.stage != 4) && (record.stage != 5) && (record.stage != 6))
		{
			continue;
		}

		const LevelDefinition &levelDef = ActiveLevelDef(game);
		std::vector<bool> taken(levelDef.getTargetCount(), false);
		const uint32_t seed = record.madeSeed;
		const std::optional<WorldInt2> first = PickQuestTarget(levelDef, taken, seed);
		if (record.stage == 5)
		{
			const std::optional<WorldInt2> beside = first.has_value() ? NearbyEmptySquare(levelDef, *first) : std::nullopt;
			const EntityInstanceID person = beside.has_value() ? SpawnQuestPerson(game, record.amount & 1, *beside) : -1;
			if (person >= 0)
			{
				questPersonEntityID = person;
				questPersonSlot = i;
				questPrisonerName = GameWorldUI::getQuestPersonName(record);
				DebugLogFormat("Rescue quest prisoner \"%s\" placed (entity %d).", questPrisonerName.c_str(), person);
				SpawnQuestEnemyAt(game, record.creature, *first, record.stage);
			}
			else
			{
				DebugLog("Rescue quest: no square or flat for the person; the last level finds them.");
				GameWorldUI::noticeFetchItem();
			}
		}
		else
		{
			const bool creaturePlaced = first.has_value() && SpawnQuestEnemyAt(game, record.creature, *first, record.stage);
			if (record.stage == 4)
			{
				const std::optional<WorldInt2> second = PickQuestTarget(levelDef, taken, (seed << 4) | (seed >> 28));
				if (!second.has_value() || !SpawnQuestEnemyAt(game, record.detail, *second, record.stage))
				{
					DebugLog("Fetch quest: no square for the person; the last level gives the item.");
					GameWorldUI::noticeFetchItem();
				}
			}
			else if (!creaturePlaced)
			{
				DebugLog("Guard quest: no square for the creature; any creature dying on the last level counts.");
				questGuardFallbackSlot = i;
			}
		}

		return;
	}
}

void GameWorldUI::placeQuestFlats(Game &game)
{
	questFlatEntityID = -1;
	questFlatKind = 0;
	PlaceProvinceQuestFlats(game);
	if (ArtifactChestPending(game))
	{
		if (!SpawnArtifactChest(game))
		{
			if (GameWorldUI::state.game != nullptr)
			{
				GameWorldUI::noticeArtifactChest();
			}
		}
		return;
	}

	if (StaffPiecePending(game) && !MapHasStaffFlat(game))
	{
		DebugLog("Staff dungeon has no *ITEM 13 flat; the last level gives it.");
		if (GameWorldUI::state.game != nullptr)
		{
			GameWorldUI::noticeStaffPiece();
		}
	}
}

bool GameWorldUI::tryTakeQuestFlat(Game &game, EntityInstanceID entityInstID)
{
	if (entityInstID < 0)
	{
		return false;
	}

	if ((entityInstID == questPersonEntityID) && (questPersonSlot >= 0))
	{
		// 1194:9F04. The person found: the rescue quest's goal is reached.
		QuestRecord &record = game.player.quests.provinceQuests[questPersonSlot];
		questPersonEntityID = -1;
		questPersonSlot = -1;
		if ((record.kind == QuestRecord::KindUnderway) && (record.stage == 5) && !record.goalReached)
		{
			record.goalReached = true;
			DebugLogFormat("Rescue quest: prisoner \"%s\" found.", questPrisonerName.c_str());
			ShowQuestItemFoundText(game, &record);
		}

		return true;
	}

	if ((entityInstID == questFlatEntityID) && (questFlatKind == 1))
	{
		if (GameWorldUI::noticeArtifactChest())
		{
			questFlatEntityID = -1;
			questFlatKind = 0;
		}
		return true;
	}

	EntityChunkManager &entityChunkManager = game.sceneManager.entityChunkManager;
	const EntityInstance &entityInst = entityChunkManager.entities.get(entityInstID);
	// 2433:0BF4 has no dungeon/turn gate: any *ITEM 13 flat clears keys, plays Fanfare2, and advances the staff state.
	if (!IsStaffFlatDef(entityChunkManager.getEntityDef(entityInst.defID)))
	{
		return false;
	}

	// 2433:0328. The keys are taken away and the piece's sound (FANFARE2.VOC, 4C63) plays.
	const WorldDouble3 staffFlatPos = entityChunkManager.positions.get(entityInst.positionID);
	game.gameState.recordActiveLevelTakenQuestItem(VoxelUtils::pointToVoxel(staffFlatPos, game.gameState.getActiveCeilingScale()));
	game.player.clearKeyInventory();
	game.audioManager.playSoundOneShot(ArenaSoundName::Fanfare2);
	GameWorldUI::noticeStaffPiece();
	return true;
}

bool GameWorldUI::keepsStaffFlat(const Game &game)
{
	return false;
}

bool GameWorldUI::noticeArtifactChest()
{
	// 2294:0F33. The chest is not on the map yet. The last floor stands in for it.
	// Dungeon 0 of the step's province names dungeon 1 of another province. That floor gives the artifact.
	Game &game = *GameWorldUI::state.game;
	Player &player = game.player;
	const MapDefinition &mapDef = game.gameState.getActiveMapDef();
	if ((mapDef.getMapType() != MapType::Interior) || (mapDef.getSubDefinition().interior.interiorType != ArenaInteriorType::Dungeon))
	{
		return false;
	}

	const int levelCount = mapDef.getLevels().getCount();
	if ((levelCount <= 0) || (game.gameState.getActiveLevelIndex() + 1 < levelCount))
	{
		return false;
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	int step = player.artifactStep;
	if ((step < 0) || (step >= static_cast<int>(std::size(exeData.quests.artifactProvinces))))
	{
		step = 0;
	}

	const int provinceIndex = game.gameState.getProvinceDefinition().originalProvinceIndex;
	const int hereLocation = game.gameState.getLocationIndex();
	const auto show = [](int textKey)
	{
		const std::string text = QuestTemplateText(*GameWorldUI::state.game, textKey);
		GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, []()
		{
			Game &closedGame = *GameWorldUI::state.game;
			GameWorldUiController::onPopUpSelected(closedGame);
		});
	};

	if (player.artifactOffered && player.artifactInformantTold && (player.artifactNextLocation < 0) &&
		(provinceIndex == static_cast<int>(exeData.quests.artifactProvinces[step])) && (hereLocation == player.artifactMapLocation))
	{
		int nextProvince = player.artifactNextProvince;
		if (nextProvince < 0)
		{
			nextProvince = provinceIndex;
			for (int attempt = 0; (attempt < 32) && (nextProvince == provinceIndex); attempt++)
			{
				nextProvince = game.arenaRandom.next(8);
			}
		}

		const uint32_t minutes = game.gameState.getArenaMinutes();
		const std::string nextName = GenerateArtifactDungeonName(exeData, player.artifactNameSeed, true, minutes);
		const int pieceLocation = PickArtifactRandomDungeon(game, nextProvince);
		if (pieceLocation < 0)
		{
			return false;
		}

		player.artifactNextProvince = nextProvince;
		player.artifactNextLocation = pieceLocation;
		player.artifactNextDungeonName = nextName;
		RevealArtifactQuestDungeon(game, nextProvince, pieceLocation, nextName);
		game.player.quests.logLines.emplace_back(QuestTemplateText(game, 0x1F7));
		DebugLogFormat("Artifact map: dungeon %d in province %d.", pieceLocation, nextProvince);
		show(0x1F4);
		return true;
	}

	if (player.artifactOffered && (player.artifactNextLocation >= 0) && (provinceIndex == player.artifactNextProvince) && (hereLocation == player.artifactNextLocation))
	{
		int finaleStep = -1;
		for (int i = 0; i < static_cast<int>(std::size(exeData.quests.artifactPieces)); i++)
		{
			if (exeData.quests.artifactPieces[i] == 0x8E)
			{
				finaleStep = i;
				break;
			}
		}

		if (step == finaleStep)
		{
			player.artifactOffered = false;
			player.artifactNextProvince = -1;
			player.artifactNextLocation = -1;
			player.artifactStep = 0;
			DebugLog("Artifact quest finale.");
			const std::string text = QuestTemplateText(game, 0x1FA);
			GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, []()
			{
				// 1194:1034 with step 8Eh. No level message. Attribute points are 50, then cut to the room under 100.
				Game &closedGame = *GameWorldUI::state.game;
				Player &closedPlayer = closedGame.player;
				int bonusPoints = 0x32;
				int attributeRoom = 0;
				bool attributeRoomOverflow = false;
				const Span<PrimaryAttribute> levelAttributes = closedPlayer.primaryAttributes.getView();
				for (int i = 0; (i < levelAttributes.getCount()) && !attributeRoomOverflow; i++)
				{
					attributeRoom += (100 - levelAttributes[i].maxValue) & 0xFF;
					attributeRoomOverflow = attributeRoom > 0xFF;
				}
				if (!attributeRoomOverflow && (attributeRoom < bonusPoints))
				{
					bonusPoints = attributeRoom;
				}

				DebugLogFormat("Artifact finale level-up: %d attribute points.", bonusPoints);
				DebugAssert(closedGame.charLevelUpState == nullptr);
				closedGame.charLevelUpState = std::make_unique<CharacterLevelUpState>();
				closedGame.charLevelUpState->init(closedPlayer, bonusPoints);
				closedGame.uiManager.disableTopMostContext();
				closedGame.setNextContext(LevelUpUI::ContextName);
			});
			return true;
		}

		bool hasExistingArtifactSlot = false;
		const ItemLibrary &itemLibrary = ItemLibrary::getInstance();
		for (int i = 0; i < player.inventory.getTotalSlotCount(); i++)
		{
			const ItemInstance &slot = player.inventory.getSlot(i);
			if (slot.isValid() && itemLibrary.getDefinition(slot.defID).isArtifact)
			{
				hasExistingArtifactSlot = true;
				break;
			}
		}
		if (!hasExistingArtifactSlot && (player.inventory.getOccupiedSlotCount() >= 40))
		{
			GameWorldUI::showTextPopUp(exeData.services.equipmentInventoryFull.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, []()
			{
				Game &closedGame = *GameWorldUI::state.game;
				GameWorldUiController::onPopUpSelected(closedGame);
			});
			return false;
		}

		const uint8_t piece = exeData.quests.artifactPieces[step];
		const int startCondition = (piece == 0x8D) ? 10000 : 25000;
		DebugLogFormat("Artifact found: %s.", exeData.quests.artifactNames[step].c_str());
		show(0x1F5);
		player.artifactHeld = true;
		player.artifactHeldStep = step;
		player.artifactCondition = startCondition;
		player.artifactCharmDay = -1;
		player.artifactStep = 0;
		player.artifactOffered = false;
		player.artifactNextProvince = -1;
		player.artifactNextLocation = -1;
		GiveArtifactInventoryItem(game, step);
		return true;
	}

	return false;
}

static void RestorePlaceMusic(Game &game)
{
	const MapDefinition &mapDef = game.gameState.getActiveMapDef();
	const MusicDefinition *musicDef = nullptr;
	if (mapDef.getMapType() == MapType::Interior)
	{
		const ArenaInteriorType interiorType = mapDef.getSubDefinition().interior.interiorType;
		const InteriorMusicType interiorMusicType = MusicUtils::getInteriorMusicType(interiorType);
		musicDef = MusicLibrary::getInstance().getRandomMusicDefinitionIf(MusicType::Interior, game.random,
			[interiorMusicType](const MusicDefinition &def)
		{
			return (def.type == MusicType::Interior) && (def.interior.type == interiorMusicType);
		});
	}
	else
	{
		musicDef = MusicUtils::getExteriorMusicDefinition(game.gameState.getWeatherDefinition(), game.gameState.getClock(), game.random);
	}

	if (musicDef != nullptr)
	{
		game.audioManager.setMusic(musicDef);
	}
}

static void ShowStaffRestMessage(const std::string &restMessage)
{
	RestorePlaceMusic(*GameWorldUI::state.game);
	GameWorldUI::showTextPopUp(restMessage.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, []()
	{
		Game &closedGame = *GameWorldUI::state.game;
		GameWorldUiController::onPopUpSelected(closedGame);
	});
}

static bool IsAnyFilmContextEnabled(const Game &game)
{
	return game.uiManager.isContextEnabled(TextCinematicUI::ContextName) ||
		game.uiManager.isContextEnabled(CinematicUI::ContextName) ||
		game.uiManager.isContextEnabled(ImageUI::ContextName);
}

static void PresentStaffDreamRestMessage()
{
	if (gStaffDreamRestMessage.empty())
	{
		return;
	}

	Game &game = *GameWorldUI::state.game;
	if (IsAnyFilmContextEnabled(game))
	{
		return;
	}

	const std::string restMessage = gStaffDreamRestMessage;
	gStaffDreamRestMessage.clear();
	ShowStaffRestMessage(restMessage);
}

static void QueueStaffRestMessage(const std::string &restMessage)
{
	Game &game = *GameWorldUI::state.game;
	if (IsAnyFilmContextEnabled(game))
	{
		gStaffDreamRestMessage = restMessage;
		game.setNextContext(GameWorldUI::ContextName);
		return;
	}

	ShowStaffRestMessage(restMessage);
}

static void StartStaffDreamFilm(Game &game, int templateKey, const std::string &animFilename, const std::function<void()> &done, bool setDreamMusic = true)
{
	const CinematicLibrary &cinematicLibrary = CinematicLibrary::getInstance();
	int textCinematicDefIndex = -1;
	if (!cinematicLibrary.findTextDefinitionIndexIf(
		[templateKey](const TextCinematicDefinition &def)
	{
		return def.templateDatKey == templateKey;
	}, &textCinematicDefIndex))
	{
		done();
		return;
	}

	const std::optional<TextureFileMetadataID> metadataID = game.textureManager.tryGetMetadataID(animFilename.c_str());
	if (!metadataID.has_value())
	{
		DebugLogWarning("Missing staff dream \"" + animFilename + "\".");
		done();
		return;
	}

	const TextureFileMetadata &metadata = game.textureManager.getMetadataHandle(*metadataID);
	TextCinematicUiInitInfo &textCinematicInitInfo = TextCinematicUI::state.initInfo;
	textCinematicInitInfo.init(textCinematicDefIndex, metadata.getSecondsPerFrame(), done);
	if (setDreamMusic)
	{
		const MusicDefinition *musicDef = MusicUtils::getMainQuestCinematicGoodMusicDefinition(game.random);
		if (musicDef != nullptr)
		{
			game.audioManager.setMusic(musicDef);
		}
	}

	game.setNextContext(TextCinematicUI::ContextName);
}

static void StartSilentFilm(Game &game, const std::string &animFilename, const std::function<void()> &done)
{
	const std::optional<TextureFileMetadataID> metadataID = game.textureManager.tryGetMetadataID(animFilename.c_str());
	if (!metadataID.has_value())
	{
		DebugLogWarning("Missing silent cinematic \"" + animFilename + "\".");
		done();
		return;
	}

	const TextureFileMetadata &metadata = game.textureManager.getMetadataHandle(*metadataID);
	const double secondsPerFrame = metadata.getSecondsPerFrame();
	CinematicUiInitInfo &cinematicInitInfo = CinematicUI::state.initInfo;
	cinematicInitInfo.init(animFilename, animFilename, (secondsPerFrame > 0.0) ? secondsPerFrame : (1.0 / 15.0), done);
	game.setNextContext(CinematicUI::ContextName);
}

static void StartEndHouseScreen(Game &game, const std::string &farewellText, const std::function<void()> &done)
{
	const std::string &textureName = ArenaTextureName::EndHouse;
	const std::string &paletteName = game.textureManager.tryGetPaletteID(textureName.c_str()).has_value() ? textureName : ArenaPaletteName::Default;
	const std::string wrappedText = String::distributeNewlines(farewellText, 60);
	ImageUiInitInfo &imageInitInfo = ImageUI::state.initInfo;
	imageInitInfo.init(paletteName, textureName, 1.0e9, done);
	imageInitInfo.setOverlayText(wrappedText, 0x5C, 0x32);
	game.setNextContext(ImageUI::ContextName);
}

static bool StaffNameEquals(const std::string &a, const std::string &b)
{
	if (a.size() != b.size())
	{
		return false;
	}

	for (size_t i = 0; i < a.size(); i++)
	{
		const unsigned char ca = static_cast<unsigned char>(a[i]);
		const unsigned char cb = static_cast<unsigned char>(b[i]);
		if (std::tolower(ca) != std::tolower(cb))
		{
			return false;
		}
	}

	return true;
}

static void RevealStaffDungeon(Game &game, int originalProvinceIndex, LocationMainQuestDungeonDefinitionType kind)
{
	// 26F7:0C0A. Mode 3 is the Map dungeon. Mode 2 is the Staff dungeon.
	WorldMapInstance &worldMapInst = game.gameState.getWorldMapInstance();
	const ProvinceLibrary &provinceLibrary = ProvinceLibrary::getInstance();
	for (ProvinceInstance &provinceInst : worldMapInst.provinces)
	{
		const ProvinceDefinition &provinceDef = provinceLibrary.getDefinition(provinceInst.provinceDefID);
		if (provinceDef.originalProvinceIndex != originalProvinceIndex)
		{
			continue;
		}

		for (int i = 0; i < provinceInst.locations.getCount(); i++)
		{
			LocationInstance &locationInst = provinceInst.locations[i];
			const LocationDefinition &locationDef = provinceDef.locations[locationInst.locationDefIndex];
			if ((locationDef.type == LocationDefinitionType::MainQuestDungeon) && (locationDef.mainQuest.type == kind))
			{
				locationInst.visible = true;
				DebugLogFormat("Staff dungeon kind %d marked in province %d.", static_cast<int>(kind), originalProvinceIndex);
				return;
			}
		}
	}
}

static void StartStaffEnding()
{
	// 1194:D986. WINGAME.XMI, WALK, AFLC2, NUJAGDTH (57Ch), STAFF, KING, NUKING (57Dh, 57Fh),
	// HOUSE.IMG (579h), then leave IMPPAL.MIF back to the Imperial City.
	Game &game = *GameWorldUI::state.game;
	if (game.player.staffEndingSeen)
	{
		return;
	}

	game.player.staffEndingSeen = true;
	const MusicDefinition *endingMusic = MusicUtils::getMainQuestCinematicEndingMusicDefinition(game.random);
	if (endingMusic != nullptr)
	{
		game.audioManager.setMusic(endingMusic);
	}

	const std::string closeText = QuestTemplateText(game, 0x579);
	const auto finishEnding = []()
	{
		Game &endGame = *GameWorldUI::state.game;
		if ((endGame.gameState.getActiveMapDef().getMapType() == MapType::Interior) && endGame.gameState.isActiveMapNested())
		{
			endGame.gameState.queueMapDefPop(endGame);
			endGame.gameState.queueMusicOnSceneChange([](Game &g)
			{
				return MusicUtils::getExteriorMusicDefinition(g.gameState.getWeatherDefinition(), g.gameState.getClock(), g.random);
			});
		}
		else
		{
			RestorePlaceMusic(endGame);
		}

		endGame.setNextContext(GameWorldUI::ContextName);
	};

	StartSilentFilm(game, ArenaTextureSequenceName::Walk, [closeText, finishEnding]()
	{
		StartSilentFilm(*GameWorldUI::state.game, ArenaTextureSequenceName::AFLC2, [closeText, finishEnding]()
		{
			StartStaffDreamFilm(*GameWorldUI::state.game, 0x57C, ArenaTextureSequenceName::NewJagarDeath, [closeText, finishEnding]()
			{
				StartSilentFilm(*GameWorldUI::state.game, ArenaTextureSequenceName::Staff, [closeText, finishEnding]()
				{
					StartSilentFilm(*GameWorldUI::state.game, ArenaTextureSequenceName::King, [closeText, finishEnding]()
					{
						StartStaffDreamFilm(*GameWorldUI::state.game, 0x57D, ArenaTextureSequenceName::NewKing, [closeText, finishEnding]()
						{
							StartStaffDreamFilm(*GameWorldUI::state.game, 0x57F, ArenaTextureSequenceName::NewKing, [closeText, finishEnding]()
							{
								StartEndHouseScreen(*GameWorldUI::state.game, closeText, finishEnding);
							}, false);
						}, false);
					});
				});
			}, false);
		});
	});
}

void GameWorldUI::startEmperorAudience(const std::function<void()> &enterPalace)
{
	// 0000:41A4. Clear all 12 keys, start WINGAME.XMI, play MORPH.FLC and JAGAR.FLC (5A7h), then enter IMPPAL.MIF.
	Game &game = *GameWorldUI::state.game;
	game.player.clearKeyInventory();

	const MusicDefinition *endingMusic = MusicUtils::getMainQuestCinematicEndingMusicDefinition(game.random);
	if (endingMusic != nullptr)
	{
		game.audioManager.setMusic(endingMusic);
	}

	StartSilentFilm(game, ArenaTextureSequenceName::Morph, [enterPalace]()
	{
		StartStaffDreamFilm(*GameWorldUI::state.game, 0x5A7, ArenaTextureSequenceName::Jagar, [enterPalace]()
		{
			enterPalace();
			GameWorldUI::state.game->setNextContext(GameWorldUI::ContextName);
		}, false);
	});
}

void GameWorldUI::onStaffPlaceAsked()
{
	// Not the province: 519h. The province but not the town: 51Ah or 519h. The town: 51Bh + piece or 519h.
	// The chance (1194:D8B7) is a d100 at or under (level byte + 1) * 10, at most 90.
	Game &game = *GameWorldUI::state.game;
	game.uiManager.disableTopMostContext();
	const Player &player = game.player;
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const int piece = std::clamp(player.staffPieces, 0, 7);
	const auto chance = [&game]()
	{
		const int limit = std::min(game.player.level * 10, 0x5A);
		return (1 + game.arenaRandom.next(100)) <= limit;
	};

	int key = 0x519;
	if (game.gameState.getProvinceDefinition().originalProvinceIndex == static_cast<int>(exeData.locations.staffProvinces[piece]))
	{
		if (!StaffNameEquals(game.gameState.getLocationDefinition().name, exeData.locations.staffTowns[piece]))
		{
			key = chance() ? 0x51A : 0x519;
		}
		else
		{
			key = chance() ? (0x51B + piece) : 0x519;
		}
	}

	const std::string text = QuestTemplateText(game, key);
	GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft,
		GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::Citizen));
}

bool GameWorldUI::tryStaffPerson(ArenaInteriorType interiorType, const std::string &buildingName)
{
	// 1194:D593, D67F. The dream's person asks for the parchment. Yes marks the second dungeon.
	Game &game = *GameWorldUI::state.game;
	Player &player = game.player;
	if (!player.staffDreamPending || (player.staffPieces < 0) || (player.staffPieces >= 8))
	{
		return false;
	}

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const int piece = player.staffPieces;
	if (game.gameState.getProvinceDefinition().originalProvinceIndex != static_cast<int>(exeData.locations.staffProvinces[piece]))
	{
		return false;
	}

	if (!StaffNameEquals(game.gameState.getLocationDefinition().name, exeData.locations.staffTowns[piece]))
	{
		return false;
	}

	const int building = exeData.locations.staffBuildings[piece];
	const bool here = ((building == 0) && (interiorType == ArenaInteriorType::Palace)) ||
		((building == 7) && (interiorType == ArenaInteriorType::MagesGuild)) ||
		((building == 5) && (interiorType == ArenaInteriorType::Temple) && StaffNameEquals(buildingName, exeData.locations.staffTemples[piece]));
	if (!here)
	{
		return false;
	}

	// 1194:D67F's "nothing further" (80C9). Only the palace's person says it. The guild and temple keeper do not call
	// the person once asked, spoken to and answered (talk at DB6C), so their own greeting stays.
	const auto nothingFurther = [interiorType, &exeData]()
	{
		if (interiorType != ArenaInteriorType::Palace)
		{
			return false;
		}

		GameWorldUI::showTextPopUp(exeData.locations.staffNothingFurther.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, []()
		{
			Game &closedGame = *GameWorldUI::state.game;
			GameWorldUiController::onPopUpSelected(closedGame);
		});
		return true;
	};

	if (player.staffParchment && player.staffSpoken)
	{
		return nothingFurther();
	}

	if (player.staffParchment && !player.staffSpoken)
	{
		// 2433:0BF4 cleared the spoken flag. This visit names the staff dungeon (mode 2) and logs 20Dh + piece.
		player.staffSpoken = true;
		player.staffPieceMarked = true;
		RevealStaffDungeon(game, exeData.locations.staffProvinces[piece], LocationMainQuestDungeonDefinitionType::Staff);
		const int textBase = 0x523 + (piece * 6);
		player.quests.logLines.emplace_back(QuestTemplateText(game, 0x20D + piece));
		const std::string told = QuestTemplateText(game, textBase + 4);
		GameWorldUI::showTextPopUp(told.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, []()
		{
			Game &closedGame = *GameWorldUI::state.game;
			GameWorldUiController::onPopUpSelected(closedGame);
		});
		return true;
	}

	if (player.staffAgreed)
	{
		// Asked and answered yes: before leaving the building "nothing further", after it text +5.
		if (!player.staffReady)
		{
			return nothingFurther();
		}

		if (interiorType != ArenaInteriorType::Palace)
		{
			return false;
		}

		ShowQuestPopup(QuestTemplateText(game, 0x523 + (piece * 6) + 5));
		return true;
	}

	const int textBase = 0x523 + (piece * 6);
	const int questionKey = textBase + (player.staffSpoken ? 3 : 0);
	const std::string question = QuestTemplateText(game, questionKey);
	std::vector<ChoiceListEntry> entries;
	ChoiceListEntry yes;
	yes.text = exeData.services.equipmentItemEquippedWhenSellingYes;
	yes.onSelected = [piece, textBase]()
	{
		CloseChoiceList();
		Game &agreedGame = *GameWorldUI::state.game;
		Player &agreedPlayer = agreedGame.player;
		agreedPlayer.staffSpoken = true;
		agreedPlayer.staffAgreed = true;
		const ExeData &agreedExe = BinaryAssetLibrary::getInstance().getExeData();
		RevealStaffDungeon(agreedGame, agreedExe.locations.staffProvinces[piece], LocationMainQuestDungeonDefinitionType::Map);
		agreedPlayer.quests.logLines.emplace_back(QuestTemplateText(agreedGame, 0x217 + piece));
		const std::string accepted = QuestTemplateText(agreedGame, textBase + 1);
		GameWorldUI::showTextPopUp(accepted.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, []()
		{
			Game &closedGame = *GameWorldUI::state.game;
			GameWorldUiController::onPopUpSelected(closedGame);
		});
	};
	ChoiceListEntry no;
	no.text = exeData.services.equipmentItemEquippedWhenSellingNo;
	no.onSelected = [textBase]()
	{
		CloseChoiceList();
		Game &refusedGame = *GameWorldUI::state.game;
		refusedGame.player.staffSpoken = true;
		refusedGame.player.staffAgreed = false;
		const std::string refused = QuestTemplateText(refusedGame, textBase + 2);
		GameWorldUI::showTextPopUp(refused.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, []()
		{
			Game &closedGame = *GameWorldUI::state.game;
			GameWorldUiController::onPopUpSelected(closedGame);
		});
	};
	entries.emplace_back(std::move(yes));
	entries.emplace_back(std::move(no));
	ShowChoiceListPopUp(question.c_str(), entries);
	return true;
}

bool GameWorldUI::tryStaffDream(Game &game, const std::string &restMessage)
{
	// 1194:D340, D3AF. Level byte 0 never dreams. A dream already waiting does not play again.
	// Eight pieces set the flag and show nothing. Level byte 1 plays the chaos film first.
	Player &player = game.player;
	if (player.staffDreamPending || (player.level < 2))
	{
		return false;
	}

	player.staffDreamPending = true;
	if (player.staffPieces >= 8)
	{
		return false;
	}

	const int visionKey = 0x50E + player.staffPieces;
	const std::function<void()> finish = [restMessage]()
	{
		QueueStaffRestMessage(restMessage);
	};
	if (player.level == 2)
	{
		StartStaffDreamFilm(game, 0x5DC, ArenaTextureSequenceName::ChaosVision, [visionKey, finish]()
		{
			StartStaffDreamFilm(*GameWorldUI::state.game, visionKey, ArenaTextureSequenceName::Silmane, finish);
		});
	}
	else
	{
		StartStaffDreamFilm(game, visionKey, ArenaTextureSequenceName::Silmane, finish);
	}

	return true;
}

static void ShowStaffPopup(const std::string &text, bool thenEnding)
{
	GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, [thenEnding]()
	{
		Game &closedGame = *GameWorldUI::state.game;
		GameWorldUiController::onPopUpSelected(closedGame);
		if (thenEnding)
		{
			StartStaffEnding();
		}
	});
}

void GameWorldUI::noticeStaffPiece()
{
	// 2433:0BF4 and 1194:D363. Matches original without StaffFlatOnTurn gate:
	// - 8 pieces: stage 9 and staff_end (2433:05FB).
	// - !staffParchment (0F7D == 0): sets parchment, clears spoken, shows 553h + pieces.
	// - staffParchment && staffReady (0F7C != 0): completes piece, XP, clears cycle flags, shows 55Bh + newPieces - 1.
	Game &game = *GameWorldUI::state.game;
	Player &player = game.player;

	if (player.staffPieces == 8)
	{
		player.staffPieces = 9;
		player.staffDreamPending = false;
		player.staffSpoken = false;
		player.staffAgreed = false;
		player.staffParchment = false;
		player.staffPieceMarked = false;
		player.staffReady = false;
		DebugLog("Staff made whole; starting staff ending.");
		StartStaffEnding();
		return;
	}

	if ((player.staffPieces < 0) || (player.staffPieces > 8))
	{
		return;
	}

	const int piece = player.staffPieces;
	if (!player.staffParchment)
	{
		player.staffParchment = true;
		player.staffSpoken = false;
		DebugLogFormat("Staff parchment found for piece %d.", piece);
		ShowStaffPopup(QuestTemplateText(game, 0x553 + piece), false);
		return;
	}

	if (!player.staffReady)
	{
		return;
	}

	player.staffPieces++;
	player.staffDreamPending = false;
	player.staffSpoken = false;
	player.staffAgreed = false;
	player.staffParchment = false;
	player.staffPieceMarked = false;
	player.staffReady = false;
	const int experience = std::min(1000 * std::max(player.level, 1), 65000);
	player.experience += experience;
	DebugLogFormat("Staff piece %d. +%d experience.", player.staffPieces, experience);
	ShowStaffPopup(QuestTemplateText(game, 0x55B + player.staffPieces - 1), false);
}

bool GameWorldUI::tryOfferProvinceQuest()
{
	// 1194:8F7B. The ruler of the city that made the quest offers it.
	Game &game = *GameWorldUI::state.game;
	const int hereProvince = game.gameState.getProvinceDefID();
	const int hereLocation = game.gameState.getLocationIndex();
	int slotIndex = -1;
	QuestBoard &board = game.player.quests;
	for (int i = 0; i < QuestBoard::SlotCount; i++)
	{
		const QuestRecord &record = board.provinceQuests[i];
		if ((record.kind == QuestRecord::KindOffered) && !record.errand &&
			((record.stage == 0) || (record.stage == 1) || (record.stage == 3) || (record.stage == 4) || (record.stage == 5) || (record.stage == 6)) &&
			(record.originProvinceDefID == hereProvince) && (record.originLocationIndex == hereLocation))
		{
			slotIndex = i;
		}
	}

	if (slotIndex < 0)
	{
		return false;
	}

	const int stage = board.provinceQuests[slotIndex].stage;
	const std::string intro = QuestTemplateTextForRecord(game, board.provinceQuests[slotIndex], 0xE);
	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	std::vector<ChoiceListEntry> hear;
	ChoiceListEntry yesHear;
	yesHear.text = exeData.services.equipmentItemEquippedWhenSellingYes;
	yesHear.onSelected = [slotIndex, stage]()
	{
		CloseChoiceList();
		Game &game = *GameWorldUI::state.game;
		const std::string offer = QuestTemplateTextForRecord(game, game.player.quests.provinceQuests[slotIndex], stage + 5);
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		std::vector<ChoiceListEntry> entries;
		ChoiceListEntry yes;
		yes.text = exeData.services.equipmentItemEquippedWhenSellingYes;
		yes.onSelected = [slotIndex, stage]()
		{
			CloseChoiceList();
			Game &acceptedGame = *GameWorldUI::state.game;
			QuestRecord &record = acceptedGame.player.quests.provinceQuests[slotIndex];
			if (record.kind == QuestRecord::KindOffered)
			{
				record.kind = QuestRecord::KindUnderway;
				if ((stage == 4) || (stage == 5) || (stage == 6))
				{
					RevealProvinceQuestDungeon(acceptedGame, record);
				}

				acceptedGame.player.quests.logLines.emplace_back(QuestTemplateTextForRecord(acceptedGame, record, stage + 0x27));
			}

			const int acceptedKey = ((stage == 4) || (stage == 5) || (stage == 6)) ? 0x56C : 0x56D;
			const std::string accepted = QuestTemplateTextForRecord(acceptedGame, record, acceptedKey);
			GameWorldUI::showTextPopUp(accepted.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, []()
			{
				Game &game = *GameWorldUI::state.game;
				GameWorldUiController::onPopUpSelected(game);
			});
		};
		ChoiceListEntry no;
		no.text = exeData.services.equipmentItemEquippedWhenSellingNo;
		no.onSelected = [slotIndex]()
		{
			CloseChoiceList();
			Game &refusedGame = *GameWorldUI::state.game;
			QuestRecord &record = refusedGame.player.quests.provinceQuests[slotIndex];
			const std::string refused = QuestTemplateTextForRecord(refusedGame, record, 0xF);
			record.clear();
			GameWorldUI::showTextPopUp(refused.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, []()
			{
				Game &game = *GameWorldUI::state.game;
				GameWorldUiController::onPopUpSelected(game);
			});
		};
		entries.emplace_back(std::move(yes));
		entries.emplace_back(std::move(no));
		ShowChoiceListPopUp(offer.c_str(), entries);
	};
	ChoiceListEntry noHear;
	noHear.text = exeData.services.equipmentItemEquippedWhenSellingNo;
	noHear.onSelected = [slotIndex]()
	{
		CloseChoiceList();
		Game &game = *GameWorldUI::state.game;
		const std::string refused = QuestTemplateTextForRecord(game, game.player.quests.provinceQuests[slotIndex], 0xF);
		GameWorldUI::showTextPopUp(refused.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, []()
		{
			Game &closedGame = *GameWorldUI::state.game;
			GameWorldUiController::onPopUpSelected(closedGame);
		});
	};
	hear.emplace_back(std::move(yesHear));
	hear.emplace_back(std::move(noHear));
	ShowChoiceListPopUp(intro.c_str(), hear);
	return true;
}

bool GameWorldUI::tryOfferTavernErrand()
{
	// 1194:8F50 and 90B9. The tavern keeper offers an errand whose giver is this door.
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	const MapDefinition &mapDef = game.gameState.getActiveMapDef();
	if (mapDef.getMapType() != MapType::Interior)
	{
		return false;
	}

	const MapDefinitionInterior &interior = mapDef.getSubDefinition().interior;
	if ((interior.interiorType != ArenaInteriorType::Tavern) || !interior.doorVoxelOffset.has_value())
	{
		return false;
	}

	const int door = *interior.doorVoxelOffset;
	const int hereProvince = game.gameState.getProvinceDefID();
	const int hereLocation = game.gameState.getLocationIndex();
	int slotIndex = -1;
	QuestBoard &board = game.player.quests;
	for (int i = 0; i < QuestBoard::SlotCount; i++)
	{
		const QuestRecord &record = board.errands[i];
		if ((record.kind == QuestRecord::KindOffered) && record.errand && (record.giverDoor == door) &&
			(record.originProvinceDefID == hereProvince) && (record.originLocationIndex == hereLocation))
		{
			slotIndex = i;
		}
	}

	if (slotIndex < 0)
	{
		return false;
	}

	const int stage = board.errands[slotIndex].stage;
	const std::string intro = QuestTemplateTextForRecord(game, board.errands[slotIndex], 0x56);
	GameWorldUI::showTextPopUp(intro.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, [slotIndex, stage]()
	{
		Game &game = *GameWorldUI::state.game;
		UiManager &uiManager = game.uiManager;
		uiManager.disableTopMostContext();
		const std::string offer = QuestTemplateTextForRecord(game, game.player.quests.errands[slotIndex], stage + 0x57);
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		std::vector<ChoiceListEntry> entries;
		ChoiceListEntry yes;
		yes.text = exeData.services.equipmentItemEquippedWhenSellingYes;
		yes.onSelected = [slotIndex, stage]()
		{
			CloseChoiceList();
			Game &game = *GameWorldUI::state.game;
			QuestRecord &record = game.player.quests.errands[slotIndex];
			if (record.kind == QuestRecord::KindOffered)
			{
				record.kind = QuestRecord::KindUnderway;
				game.player.quests.logLines.emplace_back(QuestTemplateTextForRecord(game, record, stage + 0x27 + 0x4D6));
			}

			const std::string accepted = QuestTemplateTextForRecord(game, record, 0x56F);
			GameWorldUI::showTextPopUp(accepted.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft,
				GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::Tavern));
		};
		ChoiceListEntry no;
		no.text = exeData.services.equipmentItemEquippedWhenSellingNo;
		no.onSelected = [slotIndex]()
		{
			CloseChoiceList();
			Game &game = *GameWorldUI::state.game;
			QuestRecord &record = game.player.quests.errands[slotIndex];
			const std::string refused = QuestTemplateTextForRecord(game, record, 0x5B);
			record.clear();
			GameWorldUI::showTextPopUp(refused.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft,
				GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::Tavern));
		};
		entries.emplace_back(std::move(yes));
		entries.emplace_back(std::move(no));
		ShowChoiceListPopUp(offer.c_str(), entries, []()
		{
			GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Tavern);
		});
	});
	return true;
}

void GameWorldUI::onNpcTavernRumorsWorkButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();

	DialogueManager &dialogueManager = game.dialogueManager;
	const GameState &gameState = game.gameState;
	// 1194:E3F7: first offered province quest in this city is told (0xC5 + stage), else 0xC4 (196).
	const QuestRecord *offeredProvinceQuest = nullptr;
	for (const QuestRecord &record : game.player.quests.provinceQuests)
	{
		if ((record.kind == QuestRecord::KindOffered) &&
			(record.originProvinceDefID == gameState.getProvinceDefID()) &&
			(record.originLocationIndex == gameState.getLocationIndex()))
		{
			offeredProvinceQuest = &record;
			break;
		}
	}

	const QuestRecord *prevActiveQuest = dialogueManager.activeQuestRecord;
	int entryKey = 196; // 0xC4: no work
	if (offeredProvinceQuest != nullptr)
	{
		dialogueManager.activeQuestRecord = offeredProvinceQuest;
		entryKey = 0xC5 + std::clamp(offeredProvinceQuest->stage, 0, 6);
	}

	const std::string &entryValue = dialogueManager.getRandomTemplateDatEntryValue(entryKey);
	const std::string text = dialogueManager.getSubstitutedText(entryValue.c_str());
	dialogueManager.activeQuestRecord = prevActiveQuest;

	GameWorldPopUpClosedCallback callback = [&uiManager]()
	{
		uiManager.disableTopMostContext();
		GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Tavern);
	};

	GameWorldUI::showTextPopUp(text.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft, callback);
}

namespace
{
	constexpr int TempleCureCount = 3;

	void TempleReturn()
	{
		GameWorldUI::showConversationMessageBox(ConversationMessageBoxType::Temple);
	}

	void TempleSay(const std::string &text)
	{
		const std::string shown = String::replace(text, '\r', '\n');
		GameWorldUI::showTextPopUp(shown.c_str(), GameWorldUiView::StatusPopUpFontName, TextAlignment::TopLeft,
			GameWorldUI::makeReturnToMessageBoxCallback(ConversationMessageBoxType::Temple));
	}

	std::string TempleNamed(const std::string &format)
	{
		const Player &player = GameWorldUI::state.game->player;
		return String::format(format.c_str(), player.displayName.c_str());
	}

	// 1194:C572. False when the gold is short: "not enough" said and nothing paid.
	bool TemplePay(int price)
	{
		Player &player = GameWorldUI::state.game->player;
		if (player.gold < price)
		{
			TempleSay("You don't have enough money.");
			return false;
		}

		player.gold -= price;
		return true;
	}

	// 1194:C36E: cures indexed as affliction bits 1 (disease), 2 (poison), 4 (curse).
	bool TempleHasAffliction(const Player &player, int cure)
	{
		switch (cure)
		{
		case 0:
			return player.effectsState.isDiseased();
		case 1:
			return player.effectsState.isPoisoned();
		case 2:
			return player.effectsState.isCursed();
		default:
			return false;
		}
	}

	void TempleCureAffliction(Player &player, int cure)
	{
		switch (cure)
		{
		case 0:
			player.effectsState.cureDisease();
			break;
		case 1:
			player.effectsState.curePoison();
			break;
		case 2:
			player.effectsState.cureCurse();
			break;
		default:
			break;
		}
	}

	// 1194:C4FF: the cure's factor times the level (at most 20) plus the maximum health.
	// The holiday scales the price that is paid for one cure. "Cure all" keeps the sum from before that.
	int TempleCureBase(const Player &player, int cure)
	{
		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		const int level = std::min(player.level, 20);
		const int maxHealth = static_cast<int>(player.maxHealth);
		return static_cast<uint16_t>((exeData.services.templeCurePrices[cure] * level) + maxHealth);
	}

	int TempleCurePrice(const Player &player, int cure)
	{
		return ApplyHolidayPrice(TempleCureBase(player, cure), HolidayShopTemple, 3);
	}

	void TempleCure(const std::vector<int> &cures, int price)
	{
		if (!TemplePay(price))
		{
			return;
		}

		Player &player = GameWorldUI::state.game->player;
		for (const int cure : cures)
		{
			TempleCureAffliction(player, cure);
		}

		TempleReturn();
	}

	void TempleTakeDonation(int typed)
	{
		Game &game = *GameWorldUI::state.game;
		Player &player = game.player;
		if (typed <= 0)
		{
			TempleReturn();
			return;
		}

		const int least = ApplyHolidayPrice(static_cast<uint16_t>(5 * player.level), HolidayShopTemple, 5);
		const int donation = static_cast<uint16_t>(typed);
		if (donation >= least)
		{
			if (!TemplePay(donation))
			{
				return;
			}

			const uint32_t now = game.gameState.getArenaMinutes();
			const int before = player.lastDonation;
			player.lastDonation = donation;

			bool blesses = false;
			if (player.donatedAtMinute == 0)
			{
				player.donatedAtMinute = now;
				blesses = true;
			}
			else if ((now - player.donatedAtMinute) > 0x5A0)
			{
				player.donatedAtMinute = 0;
				blesses = true;
			}
			else
			{
				// The original takes a second donation within the day and blesses nothing.
				blesses = donation > before;
			}

			if (blesses && (least > 0))
			{
				const int ratio = donation / least;
				const int amount = ((ratio * 256) + 50) / 100;
				player.addBlessing(amount, now);
			}
		}

		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		TempleSay(exeData.services.templeReceiveBlessing);
	}
}

void GameWorldUI::onNpcTempleBlessButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	std::string prompt = exeData.services.templeDonationAmount;
	while (!prompt.empty() && (prompt.back() == ' '))
	{
		prompt.pop_back();
	}

	ShowRepairNumberPrompt(prompt, [](int value)
	{
		TempleTakeDonation(value);
	});
}

void GameWorldUI::onNpcTempleCureButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const Player &player = game.player;

	std::vector<int> cures;
	for (int cure = 0; cure < TempleCureCount; cure++)
	{
		if (TempleHasAffliction(player, cure))
		{
			cures.emplace_back(cure);
		}
	}

	if (cures.empty())
	{
		TempleSay(TempleNamed(exeData.services.templePlayerIsNotDiseased));
		return;
	}

	std::vector<ChoiceListEntry> entries;
	int total = 0;
	for (const int cure : cures)
	{
		const int price = TempleCurePrice(player, cure);
		total = static_cast<uint16_t>(total + TempleCureBase(player, cure));

		ChoiceListEntry entry;
		entry.text = String::format("%s  %d gp", exeData.services.templeCureNames[cure].c_str(), price);
		entry.onSelected = [cure]()
		{
			CloseChoiceList();
			TempleCure({ cure }, TempleCurePrice(GameWorldUI::state.game->player, cure));
		};

		entries.emplace_back(std::move(entry));
	}

	if (cures.size() > 1)
	{
		// The original pays the list's index here and crashes after the first cure.
		ChoiceListEntry entry;
		entry.text = String::format("%s  %d gp", exeData.services.templeCureAll.c_str(), total);
		entry.onSelected = [cures, total]()
		{
			CloseChoiceList();
			TempleCure(cures, total);
		};

		entries.emplace_back(std::move(entry));
	}

	const std::string title = TempleNamed(exeData.services.templeReceiveCuring);
	ShowChoiceListPopUp(title.c_str(), entries, []()
	{
		TempleReturn();
	});
}

void GameWorldUI::onNpcTempleHealButtonSelected(MouseButtonType mouseButtonType)
{
	GameWorldUiState &state = GameWorldUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	uiManager.disableTopMostContext();

	const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
	const Player &player = game.player;
	if (player.currentHealth >= player.maxHealth)
	{
		TempleSay(TempleNamed(exeData.services.templePlayerIsFullHealth));
		return;
	}

	const int price = ApplyHolidayPrice(static_cast<uint16_t>(15 * player.level), HolidayShopTemple, 2);
	if (price == 0)
	{
		Player &healedPlayer = game.player;
		healedPlayer.currentHealth = healedPlayer.maxHealth;
		TempleSay(TempleNamed(exeData.services.templeReceiveHealing));
		return;
	}

	std::string question = String::format(exeData.services.templeServiceCost.c_str(), price);
	question = String::replace(question, '\r', '\n');
	while (!question.empty() && (question.back() == '\n'))
	{
		question.pop_back();
	}

	std::vector<ChoiceListEntry> entries;
	ChoiceListEntry yes;
	yes.text = "Yes";
	yes.onSelected = [price]()
	{
		CloseChoiceList();
		if (!TemplePay(price))
		{
			return;
		}

		Player &healedPlayer = GameWorldUI::state.game->player;
		healedPlayer.currentHealth = healedPlayer.maxHealth;
		TempleSay(TempleNamed(BinaryAssetLibrary::getInstance().getExeData().services.templeReceiveHealing));
	};

	ChoiceListEntry no;
	no.text = "No";
	no.onSelected = []()
	{
		CloseChoiceList();
		TempleReturn();
	};

	entries.emplace_back(std::move(yes));
	entries.emplace_back(std::move(no));
	ShowChoiceListPopUp(question.c_str(), entries, []()
	{
		TempleReturn();
	});
}

void GameWorldUI::onActivateInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		Game &game = values.game;
		const Options &options = game.options;
		if (options.getGraphics_ModernInterface())
		{
			const Int2 screenPoint = GameWorldUiView::getNativeWindowCenter(game.window);
			GameWorldUI::onScreenToWorldInteraction(screenPoint, true);
		}
	}
}

void GameWorldUI::onInspectInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		Game &game = values.game;
		const Options &options = game.options;
		if (options.getGraphics_ModernInterface())
		{
			const Int2 screenPoint = GameWorldUiView::getNativeWindowCenter(game.window);
			GameWorldUI::onScreenToWorldInteraction(screenPoint, false);
		}
	}
}

void GameWorldUI::onCharacterSheetInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onCharacterSheetButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onToggleWeaponInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onWeaponToggleButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onAutomapInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onMapButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onWorldMapInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onMapButtonSelected(MouseButtonType::Right);
	}
}

void GameWorldUI::onStealInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onStealButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onStatusInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onStatusButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onCastMagicInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onMagicButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onNextSpellInputAction(const InputActionCallbackValues &values)
{
	if (values.performed && !IsChoiceListBlocked(values.game))
	{
		SpellCast::castSelectedSpell(values.game);
	}
}

void GameWorldUI::onUseItemInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onUseItemButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onCampInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onCampButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onToggleCompassInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		Game &game = values.game;
		Options &options = game.options;
		const bool isCompassVisible = !options.getMisc_ShowCompass();
		options.setMisc_ShowCompass(isCompassVisible);
	}
}

void GameWorldUI::onNextPotionInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		OpenUsableItemList(values.game);
	}
}

void GameWorldUI::onPlayerPositionInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		Game &game = values.game;
		const GameState &gameState = game.gameState;
		if (gameState.isCamping())
		{
			return;
		}

		const std::string text = GameWorldUiModel::getPlayerPositionText(game);
		GameWorldUI::setActionText(text.c_str());
	}
}

void GameWorldUI::onPauseMenuInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		Game &game = values.game;
		GameState &gameState = game.gameState;
		if (gameState.isCamping())
		{
			gameState.clearCampingState();
			return;
		}

		game.setNextContext(PauseMenuUI::ContextName);
	}
}

void GameWorldUI::onEquipmentStoreBuyInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcEquipmentBuyButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onEquipmentStoreSellInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcEquipmentSellButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onEquipmentStoreRepairInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcEquipmentRepairButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onEquipmentStoreStealInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcEquipmentStealButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onEquipmentStoreExitInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onCloseConversationButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onEquipmentStoreBuyWeaponInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcEquipmentBuyWeaponsButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onEquipmentStoreBuyArmorInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcEquipmentBuyArmorButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onMagesGuildBuyInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcMagesGuildBuyButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onMagesGuildDetectMagicInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcMagesGuildDetectMagicButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onMagesGuildSpellmakerInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcMagesGuildSpellmakerButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onMagesGuildStealInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcMagesGuildStealButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onMagesGuildExitInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onCloseConversationButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onMagesGuildBuyPotionsInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcMagesGuildBuyPotionsButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onMagesGuildBuyMagicItemsInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcMagesGuildBuyMagicItemsButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onMagesGuildBuySpellsInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcMagesGuildBuySpellsButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onMagesGuildStealPotionsInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcMagesGuildStealPotionsButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onMagesGuildStealMagicItemsInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcMagesGuildStealMagicItemsButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onNpcWhoAreYouInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcWhoAreYouButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onNpcWhereIsInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcWhereIsButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onNpcRumorsInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcRumorsButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onNpcExitInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onCloseConversationButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onNpcRumorsGeneralInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcRumorsGeneralButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onNpcRumorsWorkInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcRumorsWorkButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onTavernBuyDrinksInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcTavernBuyDrinksButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onTavernGetRoomInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcTavernGetARoomButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onTavernSneakIntoRoomInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcTavernSneakIntoARoomButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onTavernRumorsInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcTavernRumorsButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onTavernExitInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onCloseConversationButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onTavernRumorsGeneralInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcTavernRumorsGeneralButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onTavernRumorsWorkInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcTavernRumorsWorkButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onTempleBlessInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcTempleBlessButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onTempleCureInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcTempleCureButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onTempleHealInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onNpcTempleHealButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::onTempleExitInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		GameWorldUI::onCloseConversationButtonSelected(MouseButtonType::Left);
	}
}

void GameWorldUI::clearSessionState()
{
	gStaffDreamRestMessage.clear();
	gHaggle = HaggleTalk();
	gRepairDeal = RepairDeal();
	questFlatEntityID = -1;
	questFlatKind = 0;
	questPersonEntityID = -1;
	questPersonSlot = -1;
	questPrisonerName.clear();
	questGuardFallbackSlot = -1;
	questDormantFlats.clear();
	questNearbyMessageShown = false;

	GameWorldUiState &state = GameWorldUI::state;
	if (state.game != nullptr)
	{
		state.game->dialogueManager.clearSession();
	}
	state.initInfo.textPopUpMessage.clear();
	state.triggerTextRemainingSeconds = 0.0;
	state.actionTextRemainingSeconds = 0.0;
	state.effectTextRemainingSeconds = 0.0;
	state.playerHurtRemainingSeconds = 0.0;
	state.castHandElement = -1;
	state.castHandFrameCount = 0;
	state.castHandSeconds = 0.0;
	state.dialogueWhereIsDetailEntries.clear();
}
