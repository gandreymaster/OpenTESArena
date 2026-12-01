#include "CinematicLibrary.h"
#include "../Assets/ArenaTextureName.h"

#include "components/debug/Debug.h"

namespace
{
	const Color ColorGood(105, 174, 207);
	const Color ColorBad(251, 207, 8);
}

void CinematicLibrary::init()
{
	const std::string &animFilenameDreamGood = ArenaTextureSequenceName::Silmane;
	const std::string &animFilenameDreamBad = ArenaTextureSequenceName::Jagar;

	// Main quest intro.
	TextCinematicDefinition textCinematicDef;
	textCinematicDef.initMainQuest(1400, animFilenameDreamGood, ColorGood, 0);
	this->textDefs.emplace_back(std::move(textCinematicDef));

	// 1194:D3AF. Level byte 1 plays the chaos vision, then each piece plays its own.
	textCinematicDef.initMainQuest(0x5DC, ArenaTextureSequenceName::ChaosVision, ColorGood, 0x5DC);
	this->textDefs.emplace_back(std::move(textCinematicDef));
	for (int piece = 0; piece < 8; piece++)
	{
		const int textKey = 0x50E + piece;
		textCinematicDef.initMainQuest(textKey, animFilenameDreamGood, ColorGood, textKey);
		this->textDefs.emplace_back(std::move(textCinematicDef));
	}

	// 0000:41A4. Audience with the Emperor at the Imperial Palace (stage 8): Jagar reveals himself.
	textCinematicDef.initMainQuest(0x5A7, animFilenameDreamBad, ColorBad, 0x5A7);
	this->textDefs.emplace_back(std::move(textCinematicDef));

	// 1194:D986. The staff made whole: Jagar's death, then the Emperor.
	textCinematicDef.initMainQuest(0x57C, ArenaTextureSequenceName::NewJagarDeath, ColorGood, 0x57C);
	this->textDefs.emplace_back(std::move(textCinematicDef));
	textCinematicDef.initMainQuest(0x57D, ArenaTextureSequenceName::NewKing, ColorGood, 0x57D);
	this->textDefs.emplace_back(std::move(textCinematicDef));
	textCinematicDef.initMainQuest(0x57F, ArenaTextureSequenceName::NewKing, ColorGood, 0x57F);
	this->textDefs.emplace_back(std::move(textCinematicDef));

	// Death (good).
	textCinematicDef.initDeath(1402, animFilenameDreamGood, ColorGood, DeathTextCinematicType::Good);
	this->textDefs.emplace_back(std::move(textCinematicDef));

	// Death (bad).
	textCinematicDef.initDeath(1403, animFilenameDreamBad, ColorBad, DeathTextCinematicType::Bad);
	this->textDefs.emplace_back(std::move(textCinematicDef));
}

int CinematicLibrary::getTextDefinitionCount() const
{
	return static_cast<int>(this->textDefs.size());
}

const TextCinematicDefinition &CinematicLibrary::getTextDefinition(int index) const
{
	DebugAssertIndex(this->textDefs, index);
	return this->textDefs[index];
}

bool CinematicLibrary::findTextDefinitionIndexIf(const TextPredicate &predicate, int *outIndex) const
{
	for (int i = 0; i < static_cast<int>(this->textDefs.size()); i++)
	{
		const TextCinematicDefinition &def = this->textDefs[i];
		if (predicate(def))
		{
			*outIndex = i;
			return true;
		}
	}

	return false;
}
