#pragma once

class Game;

// The mages' guild spellmaker (1194:6064): the SPELLMKR.IMG screen, up to
// three effects with their original forms, and the original cost.
namespace SpellmakerUi
{
	void open(Game &game);

	// The character sheet's spell page (1194:51D1, CHARSPEL.IMG).
	void openSpellPage(Game &game, int spellIndex);
	void closeSpellPage();
}
