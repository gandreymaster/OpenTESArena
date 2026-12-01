#include <algorithm>

#include "SDL_events.h"

#include "CommonUiMVC.h"
#include "GameWorldUiMVC.h"
#include "GameWorldUiState.h"
#include "LoadSaveUiState.h"
#include "MainMenuUiState.h"
#include "OptionsUiState.h"
#include "PauseMenuUiMVC.h"
#include "PauseMenuUiState.h"
#include "../Assets/BinaryAssetLibrary.h"
#include "../Audio/MusicLibrary.h"
#include "../Game/Game.h"
#include "../Game/SaveManager.h"
#include "../Input/InputActionName.h"
#include "../Player/Player.h"
#include "../Stats/CharacterClassLibrary.h"
#include "../UI/UiPivotType.h"

#include "components/utilities/String.h"

namespace
{
	constexpr char InterfaceImageElementName[] = "PauseMenuInterfaceImage";
	constexpr char NoMagicImageElementName[] = "PauseMenuNoMagicImage";
	constexpr char StatusGradientImageElementName[] = "PauseMenuStatusGradientImage";
	constexpr char PortraitImageElementName[] = "PauseMenuPlayerPortraitImage";
	constexpr char StatusBarsImageElementName[] = "PauseMenuPlayerStatusBarsImage";
	constexpr char NameTextBoxElementName[] = "PauseMenuPlayerNameTextBox";

	constexpr char SoundTextBoxElementName[] = "PauseMenuSoundTextBox";
	constexpr char MusicTextBoxElementName[] = "PauseMenuMusicTextBox";

	constexpr char OptionsButtonImageElementName[] = "PauseMenuOptionsButtonImage";
	constexpr char ContextName_PausePopUp[] = "PauseMenuPopUp";

	constexpr double VOLUME_MIN = 0.0;
	constexpr double VOLUME_MAX = 1.0;
	constexpr double VOLUME_DELTA = 0.10;
}

PauseMenuUiState::PauseMenuUiState()
{
	this->game = nullptr;
	this->contextInstID = -1;
	this->popUpContextInstID = -1;
	this->statusBarsTextureID = -1;
	this->optionsButtonTextureID = -1;
}

void PauseMenuUiState::init(Game &game)
{
	const Player &player = game.player;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;

	this->game = &game;

	this->statusBarsTextureID = GameWorldUiView::allocStatusBarsTexture(textureManager, renderer);
	this->optionsButtonTextureID = PauseMenuUiView::allocOptionsButtonTexture(textureManager, renderer);
}

void PauseMenuUiState::freeTextures(Renderer &renderer)
{
	if (this->statusBarsTextureID >= 0)
	{
		renderer.freeUiTexture(this->statusBarsTextureID);
		this->statusBarsTextureID = -1;
	}

	if (this->optionsButtonTextureID >= 0)
	{
		renderer.freeUiTexture(this->optionsButtonTextureID);
		this->optionsButtonTextureID = -1;
	}
}

void PauseMenuUI::create(Game &game)
{
	PauseMenuUiState &state = PauseMenuUI::state;
	state.init(game);

	const Options &options = game.options;
	UiManager &uiManager = game.uiManager;
	InputManager &inputManager = game.inputManager;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;

	const UiLibrary &uiLibrary = UiLibrary::getInstance();
	const UiContextDefinition &contextDef = uiLibrary.getDefinition(PauseMenuUI::ContextName);
	state.contextInstID = uiManager.createContext(contextDef, inputManager, textureManager, renderer);

	UiContextInitInfo popUpContextInitInfo;
	popUpContextInitInfo.name = ContextName_PausePopUp;
	popUpContextInitInfo.drawOrder = 3;
	state.popUpContextInstID = uiManager.createContext(popUpContextInitInfo);
	uiManager.setContextEnabled(state.popUpContextInstID, false);

	UiElementInitInfo statusBarsImageElementInitInfo;
	statusBarsImageElementInitInfo.name = StatusBarsImageElementName;
	statusBarsImageElementInitInfo.position = GameWorldUiView::HealthBarRect.getBottomLeft();
	statusBarsImageElementInitInfo.pivotType = GameWorldUiView::StatusBarPivotType;
	statusBarsImageElementInitInfo.drawOrder = 2;
	uiManager.createImage(statusBarsImageElementInitInfo, state.statusBarsTextureID, state.contextInstID, renderer);

	const Player &player = game.player;
	const PlayerStatusGradientType statusGradientType = GameWorldUiModel::getCurrentPlayerStatusGradientType(player);
	const TextureAsset statusGradientTextureAsset = GameWorldUiView::getStatusGradientTextureAsset(statusGradientType);
	const TextureAsset paletteTextureAsset = GameWorldUiView::getPaletteTextureAsset();
	const UiTextureID statusGradientTextureID = uiManager.getOrAddTexture(statusGradientTextureAsset, paletteTextureAsset, textureManager, renderer);
	const UiElementInstanceID statusGradientImageElementInstID = uiManager.getElementByName(StatusGradientImageElementName);
	uiManager.setImageTexture(statusGradientImageElementInstID, statusGradientTextureID);

	const TextureAsset playerPortraitTextureAsset = GameWorldUiView::getPlayerPortraitTextureAsset(player.male, player.raceDefID, player.portraitID);
	const UiTextureID playerPortraitTextureID = uiManager.getOrAddTexture(playerPortraitTextureAsset, paletteTextureAsset, textureManager, renderer);
	const UiElementInstanceID playerPortraitImageElementInstID = uiManager.getElementByName(PortraitImageElementName);
	uiManager.setImageTexture(playerPortraitImageElementInstID, playerPortraitTextureID);

	const std::string playerNameText = GameWorldUiModel::getPlayerNameText(game);
	const UiElementInstanceID playerNameTextBoxElementInstID = uiManager.getElementByName(NameTextBoxElementName);
	uiManager.setTextBoxText(playerNameTextBoxElementInstID, playerNameText.c_str());

	const CharacterClassDefinition &charClassDef = CharacterClassLibrary::getInstance().getDefinition(player.charClassDefID);
	const bool isNoMagicIconVisible = !options.getGraphics_ModernInterface() && !charClassDef.castsMagic;
	const UiElementInstanceID noMagicImageElementInstID = uiManager.getElementByName(NoMagicImageElementName);
	uiManager.setElementActive(noMagicImageElementInstID, isNoMagicIconVisible);

	GameWorldUiView::updateStatusBarsTexture(state.statusBarsTextureID, game.player, renderer);

	PauseMenuUI::setSoundText(options.getAudio_SoundVolume());
	PauseMenuUI::setMusicText(options.getAudio_MusicVolume());

	game.setCursorOverride(std::nullopt);
}

void PauseMenuUI::destroy()
{
	PauseMenuUiState &state = PauseMenuUI::state;
	Game &game = *state.game;
	InputManager &inputManager = game.inputManager;
	UiManager &uiManager = game.uiManager;
	Renderer &renderer = game.renderer;

	if (state.contextInstID >= 0)
	{
		uiManager.freeContext(state.contextInstID, inputManager, renderer);
		state.contextInstID = -1;
	}

	if (state.popUpContextInstID >= 0)
	{
		uiManager.freeContext(state.popUpContextInstID, inputManager, renderer);
		state.popUpContextInstID = -1;
	}

	state.freeTextures(renderer);
}

void PauseMenuUI::update(double dt)
{
	// Do nothing.
}

void PauseMenuUI::setSoundText(double volumePercent)
{
	PauseMenuUiState &state = PauseMenuUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	const UiElementInstanceID textBoxElementInstID = uiManager.getElementByName(SoundTextBoxElementName);
	const std::string volumeText = PauseMenuUiModel::getVolumeString(volumePercent);
	uiManager.setTextBoxText(textBoxElementInstID, volumeText.c_str());
}

void PauseMenuUI::setMusicText(double volumePercent)
{
	PauseMenuUiState &state = PauseMenuUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	const UiElementInstanceID musicTextBoxElementInstID = uiManager.getElementByName(MusicTextBoxElementName);
	const std::string volumeText = PauseMenuUiModel::getVolumeString(volumePercent);
	uiManager.setTextBoxText(musicTextBoxElementInstID, volumeText.c_str());
}

void PauseMenuUI::onNewGameButtonSelected(MouseButtonType mouseButtonType)
{
	PauseMenuUiState &state = PauseMenuUI::state;
	Game &game = *state.game;
	PauseMenuUiController::onNewGameButtonSelected(game);
}

void PauseMenuUI::onLoadGameButtonSelected(MouseButtonType mouseButtonType)
{
	PauseMenuUiState &state = PauseMenuUI::state;
	Game &game = *state.game;
	LoadSaveUI::state.type = LoadSaveType::Load;
	game.setNextContext(LoadSaveUI::ContextName);
}

void PauseMenuUI::onSaveGameButtonSelected(MouseButtonType mouseButtonType)
{
	PauseMenuUiState &state = PauseMenuUI::state;
	Game &game = *state.game;

	// 25FD:0002: refuse saving in a tavern, temple, or store.
	if (!SaveManager::canSaveHere(game))
	{
		UiManager &uiManager = game.uiManager;
		InputManager &inputManager = game.inputManager;
		TextureManager &textureManager = game.textureManager;
		Renderer &renderer = game.renderer;

		const ExeData &exeData = BinaryAssetLibrary::getInstance().getExeData();
		const std::string &rawText = exeData.ui.cannotSaveInBuilding;
		const std::string wrappedText = String::distributeNewlines(rawText.empty() ? std::string("You cannot save here.") : rawText, 40);

		uiManager.clearContextElements(state.popUpContextInstID, inputManager, renderer);
		uiManager.setContextEnabled(state.popUpContextInstID, true);

		UiElementInitInfo textElementInitInfo;
		textElementInitInfo.name = "PauseMenuPopUpTextBox";
		textElementInitInfo.position = Int2(ArenaRenderUtils::SCREEN_WIDTH / 2, ArenaRenderUtils::SCREEN_HEIGHT / 2);
		textElementInitInfo.pivotType = UiPivotType::Middle;
		textElementInitInfo.drawOrder = 1;

		UiTextBoxInitInfo textInitInfo;
		textInitInfo.text = wrappedText;
		textInitInfo.fontName = ArenaFontName::Arena;
		textInitInfo.defaultColor = Color(231, 215, 0);
		textInitInfo.alignment = TextAlignment::MiddleCenter;
		textInitInfo.lineSpacing = 1;
		const UiElementInstanceID textElemID = uiManager.createTextBox(textElementInitInfo, textInitInfo, state.popUpContextInstID, renderer);
		const Rect textRect = uiManager.getTransformGlobalRect(textElemID);

		UiElementInitInfo bgElementInitInfo;
		bgElementInitInfo.name = "PauseMenuPopUpImage";
		bgElementInitInfo.position = textElementInitInfo.position;
		bgElementInitInfo.pivotType = UiPivotType::Middle;
		bgElementInitInfo.drawOrder = 0;
		const UiTextureID bgTexID = uiManager.getOrAddTexture(UiTexturePatternType::Dark, textRect.width + 14, textRect.height + 12, textureManager, renderer);
		uiManager.createImage(bgElementInitInfo, bgTexID, state.popUpContextInstID, renderer);

		UiElementInitInfo backBtnElemInitInfo;
		backBtnElemInitInfo.name = "PauseMenuPopUpBackButton";
		backBtnElemInitInfo.sizeType = UiTransformSizeType::Manual;
		backBtnElemInitInfo.size = Int2(ArenaRenderUtils::SCREEN_WIDTH, ArenaRenderUtils::SCREEN_HEIGHT);
		backBtnElemInitInfo.drawOrder = 2;

		UiButtonCallback closeCallback = [](MouseButtonType)
		{
			PauseMenuUiState &st = PauseMenuUI::state;
			st.game->uiManager.setContextEnabled(st.popUpContextInstID, false);
		};

		UiButtonInitInfo backBtnInitInfo;
		backBtnInitInfo.callback = closeCallback;
		backBtnInitInfo.mouseButtonFlags = CommonUiView::PopUpMouseButtonTypeFlags;
		uiManager.createButton(backBtnElemInitInfo, backBtnInitInfo, state.popUpContextInstID);

		uiManager.addInputActionListener(InputActionName::Back, [closeCallback](const InputActionCallbackValues &values)
		{
			if (values.performed)
			{
				closeCallback(MouseButtonType::Left);
			}
		}, ContextName_PausePopUp, inputManager);
		return;
	}

	LoadSaveUI::state.type = LoadSaveType::Save;
	game.setNextContext(LoadSaveUI::ContextName);
}

void PauseMenuUI::onExitGameButtonSelected(MouseButtonType mouseButtonType)
{
	SDL_Event evt;
	evt.quit.type = SDL_QUIT;
	evt.quit.timestamp = 0;
	SDL_PushEvent(&evt);
}

void PauseMenuUI::onResumeGameButtonSelected(MouseButtonType mouseButtonType)
{
	PauseMenuUiState &state = PauseMenuUI::state;
	Game &game = *state.game;
	game.setNextContext(GameWorldUI::ContextName);
}

void PauseMenuUI::onOptionsButtonSelected(MouseButtonType mouseButtonType)
{
	PauseMenuUiState &state = PauseMenuUI::state;
	Game &game = *state.game;
	game.setNextContext(OptionsUI::ContextName);
}

void PauseMenuUI::onSoundUpButtonSelected(MouseButtonType mouseButtonType)
{
	PauseMenuUiState &state = PauseMenuUI::state;
	Game &game = *state.game;
	Options &options = game.options;
	options.setAudio_SoundVolume(std::min(options.getAudio_SoundVolume() + VOLUME_DELTA, VOLUME_MAX));

	AudioManager &audioManager = game.audioManager;
	audioManager.setSoundVolume(options.getAudio_SoundVolume());

	PauseMenuUI::setSoundText(options.getAudio_SoundVolume());
}

void PauseMenuUI::onSoundDownButtonSelected(MouseButtonType mouseButtonType)
{
	PauseMenuUiState &state = PauseMenuUI::state;
	Game &game = *state.game;
	Options &options = game.options;
	const double newVolume = [&options]()
	{
		const double volume = std::max(options.getAudio_SoundVolume() - VOLUME_DELTA, VOLUME_MIN);

		// Clamp very small values to zero to avoid precision issues with tiny numbers.
		return volume < Constants::Epsilon ? VOLUME_MIN : volume;
	}();

	options.setAudio_SoundVolume(newVolume);

	AudioManager &audioManager = game.audioManager;
	audioManager.setSoundVolume(options.getAudio_SoundVolume());

	PauseMenuUI::setSoundText(options.getAudio_SoundVolume());
}

void PauseMenuUI::onMusicUpButtonSelected(MouseButtonType mouseButtonType)
{
	PauseMenuUiState &state = PauseMenuUI::state;
	Game &game = *state.game;
	Options &options = game.options;
	options.setAudio_MusicVolume(std::min(options.getAudio_MusicVolume() + VOLUME_DELTA, VOLUME_MAX));

	AudioManager &audioManager = game.audioManager;
	audioManager.setMusicVolume(options.getAudio_MusicVolume());

	PauseMenuUI::setMusicText(options.getAudio_MusicVolume());
}

void PauseMenuUI::onMusicDownButtonSelected(MouseButtonType mouseButtonType)
{
	PauseMenuUiState &state = PauseMenuUI::state;
	Game &game = *state.game;
	Options &options = game.options;
	const double newVolume = [&options]()
	{
		const double volume = std::max(options.getAudio_MusicVolume() - VOLUME_DELTA, VOLUME_MIN);

		// Clamp very small values to zero to avoid precision issues with tiny numbers.
		return volume < Constants::Epsilon ? VOLUME_MIN : volume;
	}();

	options.setAudio_MusicVolume(newVolume);

	AudioManager &audioManager = game.audioManager;
	audioManager.setMusicVolume(options.getAudio_MusicVolume());

	PauseMenuUI::setMusicText(options.getAudio_MusicVolume());
}

void PauseMenuUI::onBackInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		if (values.game.uiManager.isContextEnabled(ContextName_PausePopUp))
		{
			return;
		}

		PauseMenuUI::onResumeGameButtonSelected(MouseButtonType::Left);
	}
}
