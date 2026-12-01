#include <functional>

#include "CommonUiMVC.h"
#include "GameWorldUiState.h"
#include "LoadSaveUiMVC.h"
#include "LoadSaveUiState.h"
#include "MainMenuUiState.h"
#include "PauseMenuUiState.h"
#include "../Game/Game.h"
#include "../Game/SaveManager.h"
#include "../Input/InputActionName.h"
#include "../UI/TextEntry.h"
#include "../UI/UiPivotType.h"

#include "components/utilities/String.h"

namespace
{
	constexpr char ContextName_PopUp[] = "LoadSavePopUp";
	constexpr char ContextName_NameInput[] = "LoadSaveNameInput";
	constexpr char NameInputTextBoxElementName[] = "LoadSaveNameInputTextBox";

	std::string GetEntryTextBoxElementName(int index)
	{
		return String::format("LoadSaveEntryTextBox%d", index);
	}

	std::string GetEntryButtonElementName(int index)
	{
		return String::format("LoadSaveEntryButton%d", index);
	}

	void RefreshSlotEntries(Game &game)
	{
		UiManager &uiManager = game.uiManager;
		const std::vector<LoadSaveUiEntry> entries = LoadSaveUiModel::getSaveEntries(game);
		for (int i = 0; i < LoadSaveUiModel::SlotCount; i++)
		{
			const std::string entryTextBoxElementName = GetEntryTextBoxElementName(i);
			const UiElementInstanceID entryTextBoxElementInstID = uiManager.getElementByName(entryTextBoxElementName.c_str());
			if (entryTextBoxElementInstID < 0)
			{
				continue;
			}

			const std::string text = (i < static_cast<int>(entries.size())) ? entries[i].text : std::string();
			uiManager.setTextBoxText(entryTextBoxElementInstID, text.c_str());
		}
	}

	void ShowLoadSavePopUp(const std::string &message, const std::function<void()> &onClose = nullptr)
	{
		LoadSaveUiState &state = LoadSaveUI::state;
		Game &game = *state.game;
		UiManager &uiManager = game.uiManager;
		InputManager &inputManager = game.inputManager;
		TextureManager &textureManager = game.textureManager;
		Renderer &renderer = game.renderer;

		uiManager.clearContextElements(state.popUpContextInstID, inputManager, renderer);
		uiManager.setContextEnabled(state.popUpContextInstID, true);

		const std::string wrapped = String::distributeNewlines(message, 42);

		UiElementInitInfo popUpTextBoxElementInitInfo;
		popUpTextBoxElementInitInfo.name = "LoadSavePopUpTextBox";
		popUpTextBoxElementInitInfo.position = Int2(ArenaRenderUtils::SCREEN_WIDTH / 2, ArenaRenderUtils::SCREEN_HEIGHT / 2);
		popUpTextBoxElementInitInfo.pivotType = UiPivotType::Middle;
		popUpTextBoxElementInitInfo.drawOrder = 1;

		UiTextBoxInitInfo popUpTextBoxInitInfo;
		popUpTextBoxInitInfo.text = wrapped;
		popUpTextBoxInitInfo.fontName = ArenaFontName::Arena;
		popUpTextBoxInitInfo.defaultColor = Color(231, 215, 0);
		popUpTextBoxInitInfo.alignment = TextAlignment::MiddleCenter;
		popUpTextBoxInitInfo.lineSpacing = 1;
		const UiElementInstanceID popUpTextBoxElementInstID = uiManager.createTextBox(popUpTextBoxElementInitInfo, popUpTextBoxInitInfo, state.popUpContextInstID, renderer);
		const Rect popUpTextBoxRect = uiManager.getTransformGlobalRect(popUpTextBoxElementInstID);

		UiElementInitInfo popUpImageElementInitInfo;
		popUpImageElementInitInfo.name = "LoadSavePopUpImage";
		popUpImageElementInitInfo.position = popUpTextBoxElementInitInfo.position;
		popUpImageElementInitInfo.pivotType = popUpTextBoxElementInitInfo.pivotType;
		popUpImageElementInitInfo.drawOrder = 0;

		const int popUpTextureWidth = popUpTextBoxRect.width + 14;
		const int popUpTextureHeight = popUpTextBoxRect.height + 12;
		const UiTextureID popUpTextureID = uiManager.getOrAddTexture(UiTexturePatternType::Dark, popUpTextureWidth, popUpTextureHeight, textureManager, renderer);
		uiManager.createImage(popUpImageElementInitInfo, popUpTextureID, state.popUpContextInstID, renderer);

		UiElementInitInfo popUpBackButtonElementInitInfo;
		popUpBackButtonElementInitInfo.name = "LoadSavePopUpBackButton";
		popUpBackButtonElementInitInfo.sizeType = UiTransformSizeType::Manual;
		popUpBackButtonElementInitInfo.size = Int2(ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT);
		popUpBackButtonElementInitInfo.drawOrder = 2;

		UiButtonCallback popUpBackButtonCallback = [onClose](MouseButtonType)
		{
			LoadSaveUiState &st = LoadSaveUI::state;
			Game &g = *st.game;
			g.uiManager.setContextEnabled(st.popUpContextInstID, false);
			if (onClose)
			{
				onClose();
			}
		};

		UiButtonInitInfo popUpBackButtonInitInfo;
		popUpBackButtonInitInfo.callback = popUpBackButtonCallback;
		popUpBackButtonInitInfo.mouseButtonFlags = CommonUiView::PopUpMouseButtonTypeFlags;
		uiManager.createButton(popUpBackButtonElementInitInfo, popUpBackButtonInitInfo, state.popUpContextInstID);

		InputActionCallback popUpBackInputActionCallback = [popUpBackButtonCallback](const InputActionCallbackValues &values)
		{
			if (values.performed)
			{
				popUpBackButtonCallback(MouseButtonType::Left);
			}
		};

		uiManager.addInputActionListener(InputActionName::Back, popUpBackInputActionCallback, ContextName_PopUp, inputManager);
		uiManager.addInputActionListener(InputActionName::Accept, popUpBackInputActionCallback, ContextName_PopUp, inputManager);
	}

	void UpdateNameInputDisplay()
	{
		LoadSaveUiState &state = LoadSaveUI::state;
		const UiElementInstanceID textBoxID = state.game->uiManager.getElementByName(NameInputTextBoxElementName);
		if (textBoxID < 0)
		{
			return;
		}

		const std::string shown = state.editingSlotName + "_";
		state.game->uiManager.setTextBoxText(textBoxID, shown.c_str());
	}

	void CloseNameInput()
	{
		LoadSaveUiState &state = LoadSaveUI::state;
		Game &game = *state.game;
		game.inputManager.setTextInputMode(false);
		if (state.nameInputContextInstID >= 0)
		{
			game.uiManager.setContextEnabled(state.nameInputContextInstID, false);
		}
		state.editingSlotIndex = -1;
	}

	void OpenSaveNameInput(int slotIndex)
	{
		LoadSaveUiState &state = LoadSaveUI::state;
		Game &game = *state.game;
		UiManager &uiManager = game.uiManager;
		InputManager &inputManager = game.inputManager;
		TextureManager &textureManager = game.textureManager;
		Renderer &renderer = game.renderer;

		const std::vector<std::string> existingNames = SaveManager::readSlotNames(game);
		state.editingSlotIndex = slotIndex;
		state.editingSlotName = (slotIndex < static_cast<int>(existingNames.size())) ? existingNames[slotIndex] : std::string();

		uiManager.clearContextElements(state.nameInputContextInstID, inputManager, renderer);

		const Rect slotRect = LoadSaveUiModel::getSlotRect(slotIndex);

		UiElementInitInfo bgElementInitInfo;
		bgElementInitInfo.name = "LoadSaveNameInputBg";
		bgElementInitInfo.position = slotRect.getTopLeft();
		bgElementInitInfo.pivotType = UiPivotType::TopLeft;
		bgElementInitInfo.drawOrder = 0;
		const UiTextureID bgTextureID = uiManager.getOrAddTexture(UiTexturePatternType::Dark, slotRect.width, slotRect.height, textureManager, renderer);
		uiManager.createImage(bgElementInitInfo, bgTextureID, state.nameInputContextInstID, renderer);

		UiElementInitInfo textElementInitInfo;
		textElementInitInfo.name = NameInputTextBoxElementName;
		textElementInitInfo.position = LoadSaveUiView::getEntryCenterPoint(slotIndex);
		textElementInitInfo.pivotType = UiPivotType::Middle;
		textElementInitInfo.drawOrder = 1;

		UiTextBoxInitInfo textInitInfo;
		textInitInfo.worstCaseText = TextRenderUtils::makeWorstCaseText(SaveManager::MaxSlotNameLength + 1);
		textInitInfo.fontName = LoadSaveUiView::EntryFontName;
		textInitInfo.defaultColor = Color(231, 215, 0);
		textInitInfo.alignment = LoadSaveUiView::EntryTextAlignment;
		uiManager.createTextBox(textElementInitInfo, textInitInfo, state.nameInputContextInstID, renderer);

		UiElementInitInfo cancelButtonElementInitInfo;
		cancelButtonElementInitInfo.name = "LoadSaveNameInputCancel";
		cancelButtonElementInitInfo.sizeType = UiTransformSizeType::Manual;
		cancelButtonElementInitInfo.size = Int2(ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT);
		cancelButtonElementInitInfo.drawOrder = 0;

		UiButtonInitInfo cancelButtonInitInfo;
		cancelButtonInitInfo.mouseButtonFlags = MouseButtonTypeFlags(MouseButtonType::Right);
		cancelButtonInitInfo.callback = [](MouseButtonType)
		{
			CloseNameInput();
		};
		uiManager.createButton(cancelButtonElementInitInfo, cancelButtonInitInfo, state.nameInputContextInstID);

		uiManager.addInputActionListener(InputActionName::Back, [](const InputActionCallbackValues &values)
		{
			if (values.performed)
			{
				CloseNameInput();
			}
		}, ContextName_NameInput, inputManager);

		uiManager.addInputActionListener(InputActionName::Accept, [](const InputActionCallbackValues &values)
		{
			if (!values.performed)
			{
				return;
			}

			LoadSaveUiState &st = LoadSaveUI::state;
			Game &g = *st.game;
			const int targetSlot = st.editingSlotIndex;
			std::string finalName = st.editingSlotName;
			CloseNameInput();

			if (finalName.empty())
			{
				finalName = !g.player.displayName.empty() ? g.player.displayName : String::format("Save %d", targetSlot);
			}

			std::string errorMsg;
			if (!SaveManager::saveSlot(g, targetSlot, finalName, &errorMsg))
			{
				ShowLoadSavePopUp(errorMsg.empty() ? std::string("Could not save game.") : errorMsg);
				return;
			}

			RefreshSlotEntries(g);
			ShowLoadSavePopUp("Game saved.", [&g]()
			{
				g.setNextContext(GameWorldUI::ContextName);
			});
		}, ContextName_NameInput, inputManager);

		uiManager.addTextInputListener([](const std::string_view text)
		{
			auto isSlotNameChar = [](char c)
			{
				const unsigned char uc = static_cast<unsigned char>(c);
				return (uc >= 0x20) && (uc <= 0x7E);
			};

			if (TextEntry::append(LoadSaveUI::state.editingSlotName, text, isSlotNameChar, SaveManager::MaxSlotNameLength))
			{
				UpdateNameInputDisplay();
			}
		}, ContextName_NameInput, inputManager);

		uiManager.addInputActionListener(InputActionName::Backspace, [](const InputActionCallbackValues &values)
		{
			if (values.performed && TextEntry::backspace(LoadSaveUI::state.editingSlotName))
			{
				UpdateNameInputDisplay();
			}
		}, ContextName_NameInput, inputManager);

		uiManager.setContextEnabled(state.nameInputContextInstID, true);
		UpdateNameInputDisplay();
		inputManager.setTextInputMode(true);
	}
}

LoadSaveUiState::LoadSaveUiState()
{
	this->game = nullptr;
	this->contextInstID = -1;
	this->popUpContextInstID = -1;
	this->nameInputContextInstID = -1;
	this->type = LoadSaveType::Load;
	this->editingSlotIndex = -1;
}

void LoadSaveUiState::init(Game &game)
{
	this->game = &game;
	this->editingSlotIndex = -1;
	this->editingSlotName.clear();
}

void LoadSaveUI::create(Game &game)
{
	LoadSaveUiState &state = LoadSaveUI::state;
	state.init(game);

	UiManager &uiManager = game.uiManager;
	InputManager &inputManager = game.inputManager;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;

	const UiLibrary &uiLibrary = UiLibrary::getInstance();
	const UiContextDefinition &contextDef = uiLibrary.getDefinition(LoadSaveUI::ContextName);
	state.contextInstID = uiManager.createContext(contextDef, inputManager, textureManager, renderer);

	UiContextInitInfo nameInputContextInitInfo;
	nameInputContextInitInfo.name = ContextName_NameInput;
	nameInputContextInitInfo.drawOrder = 1;
	state.nameInputContextInstID = uiManager.createContext(nameInputContextInitInfo);
	uiManager.setContextEnabled(state.nameInputContextInstID, false);

	UiContextInitInfo popUpContextInitInfo;
	popUpContextInitInfo.name = ContextName_PopUp;
	popUpContextInitInfo.drawOrder = 2;
	state.popUpContextInstID = uiManager.createContext(popUpContextInitInfo);
	uiManager.setContextEnabled(state.popUpContextInstID, false);

	for (int i = 0; i < LoadSaveUiModel::SlotCount; i++)
	{
		UiElementInitInfo entryTextBoxElementInitInfo;
		entryTextBoxElementInitInfo.name = GetEntryTextBoxElementName(i);
		entryTextBoxElementInitInfo.position = LoadSaveUiView::getEntryCenterPoint(i);
		entryTextBoxElementInitInfo.pivotType = UiPivotType::Middle;
		entryTextBoxElementInitInfo.drawOrder = 1;

		UiTextBoxInitInfo entryTextBoxInitInfo;
		entryTextBoxInitInfo.worstCaseText = TextRenderUtils::makeWorstCaseText(SaveManager::MaxSlotNameLength);
		entryTextBoxInitInfo.fontName = LoadSaveUiView::EntryFontName;
		entryTextBoxInitInfo.defaultColor = LoadSaveUiView::getEntryTextColor();
		entryTextBoxInitInfo.alignment = LoadSaveUiView::EntryTextAlignment;
		uiManager.createTextBox(entryTextBoxElementInitInfo, entryTextBoxInitInfo, state.contextInstID, renderer);

		const Rect entryButtonRect = LoadSaveUiModel::getSlotRect(i);
		UiElementInitInfo entryButtonElementInitInfo;
		entryButtonElementInitInfo.name = GetEntryButtonElementName(i);
		entryButtonElementInitInfo.position = entryButtonRect.getCenter();
		entryButtonElementInitInfo.sizeType = UiTransformSizeType::Manual;
		entryButtonElementInitInfo.size = entryButtonRect.getSize();
		entryButtonElementInitInfo.pivotType = UiPivotType::Middle;

		UiButtonInitInfo entryButtonInitInfo;
		entryButtonInitInfo.callback = [i](MouseButtonType) { LoadSaveUI::onEntrySelected(i); };
		uiManager.createButton(entryButtonElementInitInfo, entryButtonInitInfo, state.contextInstID);
	}

	RefreshSlotEntries(game);
}

void LoadSaveUI::destroy()
{
	LoadSaveUiState &state = LoadSaveUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	InputManager &inputManager = game.inputManager;
	Renderer &renderer = game.renderer;

	inputManager.setTextInputMode(false);
	state.editingSlotIndex = -1;
	state.editingSlotName.clear();

	if (state.contextInstID >= 0)
	{
		uiManager.freeContext(state.contextInstID, inputManager, renderer);
		state.contextInstID = -1;
	}

	if (state.nameInputContextInstID >= 0)
	{
		uiManager.freeContext(state.nameInputContextInstID, inputManager, renderer);
		state.nameInputContextInstID = -1;
	}

	if (state.popUpContextInstID >= 0)
	{
		uiManager.freeContext(state.popUpContextInstID, inputManager, renderer);
		state.popUpContextInstID = -1;
	}
}

void LoadSaveUI::update(double dt)
{
	// Do nothing.
}

void LoadSaveUI::onEntrySelected(int index)
{
	LoadSaveUiState &state = LoadSaveUI::state;
	Game &game = *state.game;
	if (game.uiManager.isContextEnabled(ContextName_NameInput) || game.uiManager.isContextEnabled(ContextName_PopUp))
	{
		return;
	}

	if (state.type == LoadSaveType::Save)
	{
		OpenSaveNameInput(index);
		return;
	}

	if (!SaveManager::hasSaveSlot(game, index))
	{
		ShowLoadSavePopUp(String::format("No saved game in slot %d.", index));
		return;
	}

	std::string errorMsg;
	if (!SaveManager::loadSlot(game, index, &errorMsg))
	{
		ShowLoadSavePopUp(errorMsg.empty() ? std::string("Could not load saved game.") : errorMsg);
	}
}

void LoadSaveUI::onBackInputAction(const InputActionCallbackValues &values)
{
	if (!values.performed)
	{
		return;
	}

	Game &game = values.game;
	if (game.uiManager.isContextEnabled(ContextName_NameInput) || game.uiManager.isContextEnabled(ContextName_PopUp))
	{
		return;
	}

	const GameState &gameState = game.gameState;
	if (gameState.isActiveMapValid())
	{
		game.setNextContext(PauseMenuUI::ContextName);
	}
	else
	{
		game.setNextContext(MainMenuUI::ContextName);
	}
}
