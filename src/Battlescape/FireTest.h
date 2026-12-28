#pragma once
/*
 * Copyright 2010-2026 OpenXcom Developers.
 *
 * This file is part of OpenXcom.
 *
 * OpenXcom is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * OpenXcom is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with OpenXcom.  If not, see <http://www.gnu.org/licenses/>.
 */

#include <string>
namespace OpenXcom
{

class Game;
class State;
class BattlescapeState;
class Craft;
class GeoscapeState;

/**
 * Automated fire behaviour tests (test branch only).
 * Run the game with "-fireTest <results file>": it builds a quick battle,
 * runs the fire scenarios, writes one JSON line per check and quits.
 */
class SavedBattleGame;
class BattleUnit;
namespace FireTest
{
	/// Was the game started with -fireTest?
	bool requested();
	/// Build the test battle and enter the battlescape.
	void startBattle(Game *game);
	/// Is a test battle under way?
	bool running();
	/// A unit arrived on the next tile of its walk.
	void stepped(SavedBattleGame *save, BattleUnit *unit);
	/// A debriefing is on the screen, under this title.
	void debriefingShown(Game *game, State *state, const std::string &title);
	/// Tells the runner that a debriefing was closed.
	void debriefed(Game *game);
	/// Drive the tests; called once per battlescape frame.
	void think(BattlescapeState *bs);
	/// -fireAssault: check the craft after the debriefing; called once per geoscape frame.
	void geoThink(Game *game, GeoscapeState *gs);
	/// -fireAssault: the landing question came up for this craft.
	void landingOffered(Game *game, Craft *craft);
	/// An exodus popup (ExodusState mode, days) came up during a test.
	void exodusShown(Game *game, int mode, int days);
}

}
