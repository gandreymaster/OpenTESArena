#pragma once

#include <string>

#include "../UI/UiContext.h"
#include "../UI/UiElement.h"
#include "../UI/UiLibrary.h"

class Game;

enum class LoadSaveType
{
	Load,
	Save
};

struct LoadSaveUiState
{
	Game *game;
	UiContextInstanceID contextInstID;
	UiContextInstanceID popUpContextInstID;
	UiContextInstanceID nameInputContextInstID;

	LoadSaveType type;
	int editingSlotIndex;
	std::string editingSlotName;

	LoadSaveUiState();

	void init(Game &game);
};

namespace LoadSaveUI
{
	DECLARE_UI_CONTEXT(LoadSave);

	void onEntrySelected(int index);

	void onBackInputAction(const InputActionCallbackValues &values);

	constexpr std::pair<const char*, UiButtonDefinitionCallback> ButtonCallbacks[] =
	{
		{ "", UiButtonDefinitionCallback() }
	};

	constexpr std::pair<const char*, UiInputListenerDefinitionCallback> InputActionCallbacks[] =
	{
		DECLARE_UI_FUNC(LoadSaveUI, onBackInputAction)
	};
}
