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
#include "../Engine/State.h"

namespace OpenXcom
{

class Window;
class Text;
class TextButton;
class Base;
class Game;
class SavedGame;
class RuleExodus;

/**
 * The exodus (fire-improvements build, see RuleExodus): the screen that announces it, warns that Earth is about
 * to fall, or tells that it has fallen.
 */
class ExodusState : public State
{
public:
	enum Mode { BEGIN, WARNING, FALLEN };
private:
	Mode _mode;
	int _days;
	Window *_window;
	Text *_txtTitle, *_txtMessage;
	TextButton *_btnOk, *_btnCancel;
public:
	/// Creates the exodus screen; canCancel: the player may still stay (BEGIN).
	ExodusState(Mode mode, int days, bool canCancel = false);
	~ExodusState() = default;
	/// BEGIN: moves everyone to the new world and asks where to build the base; FALLEN: the game is lost.
	void btnOkClick(Action *action);
	/// fire-tests harness: a test sees the popup and closes it.
	void think() override;
	/// Not yet: back to the previous screen.
	void btnCancelClick(Action *action);
	/// Days Earth would hold out if the exodus started now: earthDays scaled by the countries still on
	/// X-COM's side, at least earthDaysMin.
	static int earthDays(const SavedGame *save, const RuleExodus *exodus);
	/// Moves the campaign to the exodus world. Every Earth base is abandoned; soldiers, scientists, engineers,
	/// crafts and items go to one new base (not yet placed: its location is chosen next). Research and production
	/// in progress are cancelled, transfers arrive at once, UFOs, sites, alien bases and missions on Earth are
	/// gone, and the exodus world's regions and countries replace Earth's (its countries pay what Earth's paid).
	/// @return The new base, already in the save's base list.
	static Base *perform(Game *game);
};

}
