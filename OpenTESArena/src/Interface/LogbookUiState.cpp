#include "GameWorldUiState.h"
#include "LogbookUiMVC.h"
#include "LogbookUiState.h"
#include "../Game/Game.h"
#include "../Input/InputActionMapName.h"
#include "../UI/ArenaFontName.h"

#include "components/utilities/String.h"

LogbookUiState::LogbookUiState()
{
	this->game = nullptr;
	this->contextInstID = -1;
}

void LogbookUiState::init(Game &game)
{
	this->game = &game;
}

void LogbookUI::create(Game &game)
{
	LogbookUiState &state = LogbookUI::state;
	state.init(game);

	UiManager &uiManager = game.uiManager;
	InputManager &inputManager = game.inputManager;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;

	const UiLibrary &uiLibrary = UiLibrary::getInstance();
	const UiContextDefinition &contextDef = uiLibrary.getDefinition(LogbookUI::ContextName);
	state.contextInstID = uiManager.createContext(contextDef, inputManager, textureManager, renderer);

	const QuestBoard &quests = game.player.quests;
	const UiElementInstanceID noEntriesTextBoxElementInstID = uiManager.getElementByName("LogbookNoEntriesTextBox");
	if (quests.logLines.empty())
	{
		const std::string logText = LogbookUiModel::getNoEntriesText(game);
		uiManager.setTextBoxText(noEntriesTextBoxElementInstID, logText.c_str());
	}
	else
	{
		uiManager.setElementActive(noEntriesTextBoxElementInstID, false);

		UiListBoxInitInfo listBoxInitInfo;
		listBoxInitInfo.textureWidth = 264;
		listBoxInitInfo.textureHeight = 148;
		listBoxInitInfo.fontName = ArenaFontName::A;
		listBoxInitInfo.defaultTextColor = Color(255, 207, 12);
		listBoxInitInfo.highlightedTextColor = Color(255, 207, 12);
		listBoxInitInfo.isHighlightEnabled = false;

		UiElementInitInfo listBoxElementInitInfo;
		listBoxElementInitInfo.name = "LogbookEntriesListBox";
		listBoxElementInitInfo.position = Int2(28, 22);
		listBoxElementInitInfo.drawOrder = 1;
		const UiElementInstanceID listBoxElementInstID = uiManager.createListBox(listBoxElementInitInfo, listBoxInitInfo, state.contextInstID, renderer);

		for (size_t entryIndex = 0; entryIndex < quests.logLines.size(); entryIndex++)
		{
			if (entryIndex > 0)
			{
				UiListBoxItem spacer;
				spacer.init(std::string(" "), std::nullopt, UiListBoxItemCallback());
				uiManager.insertBackListBoxItem(listBoxElementInstID, std::move(spacer));
			}

			const std::string wrapped = String::distributeNewlines(quests.logLines[entryIndex], 44);
			const Buffer<std::string> lines = String::split(wrapped, '\n');
			for (const std::string &visualLine : lines)
			{
				UiListBoxItem item;
				item.init(visualLine.empty() ? std::string(" ") : visualLine, std::nullopt, UiListBoxItemCallback());
				uiManager.insertBackListBoxItem(listBoxElementInstID, std::move(item));
			}
		}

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
		}, LogbookUI::ContextName, inputManager);
	}

	game.setCursorOverride(std::nullopt);

	inputManager.setInputActionMapActive(InputActionMapName::Logbook, true);
}

void LogbookUI::destroy()
{
	LogbookUiState &state = LogbookUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	InputManager &inputManager = game.inputManager;
	Renderer &renderer = game.renderer;

	if (state.contextInstID >= 0)
	{
		uiManager.freeContext(state.contextInstID, inputManager, renderer);
		state.contextInstID = -1;
	}

	inputManager.setInputActionMapActive(InputActionMapName::Logbook, false);
}

void LogbookUI::update(double dt)
{
	// Do nothing.
}

void LogbookUI::onBackButtonSelected(MouseButtonType mouseButtonType)
{
	LogbookUiState &state = LogbookUI::state;
	Game &game = *state.game;
	game.setNextContext(GameWorldUI::ContextName);
}

void LogbookUI::onBackInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		LogbookUI::onBackButtonSelected(MouseButtonType::Left);
	}
}
