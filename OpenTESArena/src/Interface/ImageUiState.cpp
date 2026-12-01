#include "ImageUiState.h"
#include "../Game/Game.h"
#include "../Rendering/ArenaRenderUtils.h"
#include "../UI/FontLibrary.h"
#include "../UI/UiTextBox.h"

ImageUiInitInfo::ImageUiInitInfo()
{
	this->secondsToDisplay = 0.0;
	this->callback = []() { };
	this->overlayTopY = 50;
}

void ImageUiInitInfo::init(const std::string &paletteName, const std::string &textureName, double secondsToDisplay, const ImageFinishedCallback &callback)
{
	DebugAssert(secondsToDisplay > 0.0);
	this->paletteName = paletteName;
	this->textureName = textureName;
	this->secondsToDisplay = secondsToDisplay;
	this->callback = callback;
	this->overlayText.clear();
	this->overlayPaletteColorIndex = std::nullopt;
	this->overlayTopY = 50;
}

void ImageUiInitInfo::setOverlayText(const std::string &text, int paletteColorIndex, int topY)
{
	this->overlayText = text;
	this->overlayPaletteColorIndex = paletteColorIndex;
	this->overlayTopY = topY;
}

ImageUiState::ImageUiState()
{
	this->game = nullptr;
	this->contextInstID = -1;
	this->secondsToDisplay = 0.0;
	this->currentSeconds = 0.0;
	this->callback = []() { };
}

void ImageUiState::init(Game &game)
{
	DebugAssert(this->initInfo.secondsToDisplay > 0.0);
	this->game = &game;
	this->secondsToDisplay = this->initInfo.secondsToDisplay;
	this->currentSeconds = 0.0;
	this->callback = this->initInfo.callback;
}

void ImageUI::create(Game &game)
{
	ImageUiState &state = ImageUI::state;
	state.init(game);

	UiManager &uiManager = game.uiManager;
	InputManager &inputManager = game.inputManager;
	TextureManager &textureManager = game.textureManager;
	Renderer &renderer = game.renderer;

	const UiLibrary &uiLibrary = UiLibrary::getInstance();
	const UiContextDefinition &contextDef = uiLibrary.getDefinition(ImageUI::ContextName);
	state.contextInstID = uiManager.createContext(contextDef, inputManager, textureManager, renderer);

	const TextureAsset textureTextureAsset(state.initInfo.textureName);
	const TextureAsset paletteTextureAsset(state.initInfo.paletteName);
	const UiTextureID imageTextureID = uiManager.getOrAddTexture(textureTextureAsset, paletteTextureAsset, textureManager, renderer);

	UiElementInitInfo imageElementInitInfo;
	imageElementInitInfo.name = "Image";
	uiManager.createImage(imageElementInitInfo, imageTextureID, state.contextInstID, renderer);

	if (!state.initInfo.overlayText.empty())
	{
		Color textColor = Colors::White;
		if (state.initInfo.overlayPaletteColorIndex.has_value())
		{
			const std::optional<PaletteID> paletteID = textureManager.tryGetPaletteID(state.initInfo.paletteName.c_str());
			const int colorIndex = *state.initInfo.overlayPaletteColorIndex;
			if (paletteID.has_value() && (colorIndex >= 0) && (colorIndex < 256))
			{
				const Palette &palette = textureManager.getPaletteHandle(*paletteID);
				textColor = palette[colorIndex];
			}
		}

		UiElementInitInfo textElementInitInfo;
		textElementInitInfo.name = "OverlayText";
		textElementInitInfo.position = Int2(ArenaRenderUtils::SCREEN_WIDTH / 2, state.initInfo.overlayTopY);
		textElementInitInfo.pivotType = UiPivotType::Top;
		textElementInitInfo.drawOrder = 1;

		UiTextBoxInitInfo textBoxInitInfo;
		textBoxInitInfo.text = state.initInfo.overlayText;
		textBoxInitInfo.fontName = "ARENAFNT.DAT";
		textBoxInitInfo.defaultColor = textColor;
		textBoxInitInfo.alignment = TextAlignment::TopCenter;
		textBoxInitInfo.lineSpacing = 2;
		uiManager.createTextBox(textElementInitInfo, textBoxInitInfo, state.contextInstID, renderer);
	}

	game.setCursorOverride(std::nullopt);
	uiManager.setElementActive(game.cursorImageElementInstID, false);
}

void ImageUI::destroy()
{
	ImageUiState &state = ImageUI::state;
	Game &game = *state.game;
	UiManager &uiManager = game.uiManager;
	InputManager &inputManager = game.inputManager;
	Renderer &renderer = game.renderer;

	if (state.contextInstID >= 0)
	{
		uiManager.freeContext(state.contextInstID, inputManager, renderer);
		state.contextInstID = -1;
	}

	state.secondsToDisplay = 0.0;
	state.currentSeconds = 0.0;
	state.callback = []() { };

	uiManager.setElementActive(game.cursorImageElementInstID, true);
}

void ImageUI::update(double dt)
{
	ImageUiState &state = ImageUI::state;
	state.currentSeconds += dt;
	if (state.currentSeconds > state.secondsToDisplay)
	{
		ImageUI::onSkipButtonSelected(MouseButtonType::Left);
	}
}

void ImageUI::onSkipButtonSelected(MouseButtonType mouseButtonType)
{
	ImageUiState &state = ImageUI::state;
	state.callback();
}

void ImageUI::onSkipInputAction(const InputActionCallbackValues &values)
{
	if (values.performed)
	{
		ImageUI::onSkipButtonSelected(MouseButtonType::Left);
	}
}
