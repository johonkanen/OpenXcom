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
#include "ExodusState.h"
#include <algorithm>
#include "GeoscapeState.h"
#include "BuildNewBaseState.h"
#include "Globe.h"
#include "../Engine/Game.h"
#include "../Engine/LocalizedText.h"
#include "../Engine/Options.h"
#include "../Engine/Logger.h"
#include "../Battlescape/FireTest.h"
#include "../Interface/Text.h"
#include "../Interface/TextButton.h"
#include "../Interface/Window.h"
#include "../Menu/CutsceneState.h"
#include "../Mod/Mod.h"
#include "../Mod/RuleExodus.h"
#include "../Mod/RuleCountry.h"
#include "../Mod/RuleRegion.h"
#include "../Mod/RuleVideo.h"
#include "../Savegame/AlienBase.h"
#include "../Savegame/AlienMission.h"
#include "../Savegame/Base.h"
#include "../Savegame/Country.h"
#include "../Savegame/Craft.h"
#include "../Savegame/ItemContainer.h"
#include "../Savegame/MissionSite.h"
#include "../Savegame/Production.h"
#include "../Savegame/Region.h"
#include "../Savegame/ResearchProject.h"
#include "../Savegame/SavedGame.h"
#include "../Savegame/Soldier.h"
#include "../Savegame/Transfer.h"
#include "../Savegame/Ufo.h"
#include "../Savegame/Waypoint.h"

namespace OpenXcom
{

/**
 * Creates the exodus screen.
 * @param mode BEGIN (the exodus research is done), WARNING (Earth falls soon) or FALLEN (game lost).
 * @param days Days Earth holds out (BEGIN) or has left (WARNING).
 * @param canCancel Is there a button to stay for now?
 */
ExodusState::ExodusState(Mode mode, int days, bool canCancel) : _mode(mode), _days(days)
{
	_screen = false;

	_window = new Window(this, 256, 176, 32, 12, POPUP_BOTH);
	_txtTitle = new Text(236, 32, 42, 23);
	_txtMessage = new Text(236, 96, 42, 58);
	_btnOk = canCancel ? new TextButton(110, 18, 44, 158) : new TextButton(160, 18, 80, 158);
	_btnCancel = new TextButton(110, 18, 166, 158);

	setInterface("geoscapeEvent");

	add(_window, "window", "geoscapeEvent");
	add(_txtTitle, "text1", "geoscapeEvent");
	add(_txtMessage, "text2", "geoscapeEvent");
	add(_btnOk, "button", "geoscapeEvent");
	add(_btnCancel, "button", "geoscapeEvent");

	centerAllSurfaces();

	_window->setBackground(_game->getMod()->getSurface("BACK13.SCR"));

	const char *title[] = { "STR_EXODUS", "STR_EARTH_FALLS_SOON", "STR_EARTH_HAS_FALLEN" };
	const char *text[] = { "STR_EXODUS_DESCRIPTION", "STR_EARTH_FALLS_SOON_DESCRIPTION", "STR_EARTH_HAS_FALLEN_DESCRIPTION" };
	const char *button[] = { "STR_EXODUS_LAUNCH", "STR_OK", "STR_OK" };

	_txtTitle->setAlign(ALIGN_CENTER);
	_txtTitle->setBig();
	_txtTitle->setWordWrap(true);
	_txtTitle->setText(tr(title[mode]));

	_txtMessage->setVerticalAlign(ALIGN_TOP);
	_txtMessage->setWordWrap(true);
	_txtMessage->setScrollable(true);
	_txtMessage->setText(tr(text[mode]).arg(days));

	_btnOk->setText(tr(button[mode]));
	_btnOk->onMouseClick((ActionHandler)&ExodusState::btnOkClick);
	_btnOk->onKeyboardPress((ActionHandler)&ExodusState::btnOkClick, Options::keyOk);

	_btnCancel->setText(tr("STR_CANCEL_UC"));
	_btnCancel->setVisible(canCancel);
	if (canCancel)
	{
		_btnCancel->onMouseClick((ActionHandler)&ExodusState::btnCancelClick);
		_btnCancel->onKeyboardPress((ActionHandler)&ExodusState::btnCancelClick, Options::keyCancel);
	}
}

void ExodusState::btnCancelClick(Action *)
{
	_game->popState();
}

void ExodusState::think()
{
	State::think();
	if (FireTest::running())
	{
		if (_mode == BEGIN)
		{
			// launch as the player would; the test places the base itself instead of the site picker
			Game *game = _game;
			const int days = _days;
			btnOkClick(nullptr);
			game->popState();
			FireTest::exodusShown(game, (int)BEGIN, days);
			return;
		}
		_game->popState();
		FireTest::exodusShown(_game, (int)_mode, _days);
	}
}

void ExodusState::btnOkClick(Action *)
{
	if (_mode == WARNING)
	{
		_game->popState();
		return;
	}
	if (_mode == FALLEN)
	{
		_game->popState();
		const std::string cutsceneId = _game->getMod()->getLoseRatingCutscene();
		const RuleVideo *videoRule = _game->getMod()->getVideo(cutsceneId, true);
		if (videoRule->getLoseGame())
		{
			_game->getSavedGame()->setEnding(END_LOSE);
		}
		_game->pushState(new CutsceneState(cutsceneId));
		return;
	}
	// BEGIN: as at the start of a game, the base is placed first
	Base *base = perform(_game);
	GeoscapeState *gs = new GeoscapeState;
	_game->setState(gs);
	gs->getGlobe()->center(0, 0);
	_game->pushState(new BuildNewBaseState(base, gs->getGlobe(), true));
}

int ExodusState::earthDays(const SavedGame *save, const RuleExodus *exodus)
{
	size_t total = 0, loyal = 0;
	for (const auto *country : *const_cast<SavedGame*>(save)->getCountries())
	{
		++total;
		if (!country->getPact()) ++loyal;
	}
	int days = total ? (int)(exodus->getEarthDays() * loyal / total) : exodus->getEarthDays();
	return std::max(days, exodus->getEarthDaysMin());
}

Base *ExodusState::perform(Game *game)
{
	const Mod *mod = game->getMod();
	SavedGame *save = game->getSavedGame();
	const RuleExodus *exodus = mod->getExodus();
	const int days = earthDays(save, exodus);
	const int64_t funding = save->getCountryFunding();

	// the new base: the template's facilities, nothing else
	Base *mars = new Base(mod);
	const YAML::YamlString &tmpl = exodus->getBase().yaml.empty() ? mod->getStartingBase(save->getDifficulty()) : exodus->getBase();
	mars->load(YAML::YamlRootNodeReader(tmpl, "(exodus base template)"), save, true);
	for (auto *soldier : *mars->getSoldiers()) delete soldier;
	mars->getSoldiers()->clear();
	for (auto *craft : *mars->getCrafts()) delete craft;
	mars->getCrafts()->clear();
	const std::map<const RuleItem*, int> templateItems = *mars->getStorageItems()->getContents();
	for (const auto &item : templateItems) mars->getStorageItems()->removeItem(item.first, item.second);
	mars->setScientists(0);
	mars->setEngineers(0);

	// nothing on Earth survives: crafts forget their targets first
	int soldiers = 0, crafts = 0, scientists = 0, engineers = 0;
	for (auto *base : *save->getBases())
	{
		for (auto *craft : *base->getCrafts())
		{
			craft->setDestination(nullptr);
		}
	}
	for (auto *base : *save->getBases())
	{
		std::vector<ResearchProject*> research = base->getResearch();
		for (auto *project : research) base->removeResearch(project);
		std::vector<Production*> production = base->getProductions();
		for (auto *p : production) base->removeProduction(p);
		for (auto *transfer : *base->getTransfers())
		{
			do { transfer->advance(base); } while (transfer->getHours() > 0);
			delete transfer;
		}
		base->getTransfers()->clear();
		for (auto *soldier : *base->getSoldiers())
		{
			mars->getSoldiers()->push_back(soldier);
			++soldiers;
		}
		base->getSoldiers()->clear();
		for (auto *craft : *base->getCrafts())
		{
			craft->setBase(mars, false);
			craft->setStatus("STR_READY");
			craft->setFuel(craft->getFuelMax());
			mars->getCrafts()->push_back(craft);
			++crafts;
		}
		base->getCrafts()->clear();
		for (const auto &item : *base->getStorageItems()->getContents())
		{
			mars->getStorageItems()->addItem(item.first, item.second);
		}
		scientists += base->getScientists();
		engineers += base->getEngineers();
		delete base;
	}
	save->getBases()->clear();
	mars->setScientists(scientists);
	mars->setEngineers(engineers);
	save->getBases()->push_back(mars);

	for (auto *ufo : *save->getUfos()) delete ufo;
	save->getUfos()->clear();
	for (auto *site : *save->getMissionSites()) delete site;
	save->getMissionSites()->clear();
	for (auto *alienBase : *save->getAlienBases()) delete alienBase;
	save->getAlienBases()->clear();
	for (auto *mission : save->getAlienMissions()) delete mission;
	save->getAlienMissions().clear();
	for (auto *waypoint : *save->getWaypoints()) delete waypoint;
	save->getWaypoints()->clear();

	// the exodus world's regions and countries; its countries pay what Earth's paid. Their monthly records must be as
	// long as the game's other ones (the scores and graphs read them side by side): no activity, and Earth's funding
	const size_t months = save->getFundsList().size();
	std::vector<int64_t> earthFunding(months, 0);
	for (auto *country : *save->getCountries())
	{
		const std::vector<int> &past = country->getFunding();
		for (size_t i = 0; i < std::min(months, past.size()); ++i) earthFunding[months - 1 - i] += past[past.size() - 1 - i];
	}
	for (auto *region : *save->getRegions()) delete region;
	save->getRegions()->clear();
	for (auto *country : *save->getCountries()) delete country;
	save->getCountries()->clear();
	for (const auto &name : mod->getRegionsList())
	{
		RuleRegion *rule = mod->getRegion(name);
		if (rule->isOnMars() && !rule->getLonMin().empty())
		{
			Region *region = new Region(rule);
			region->getActivityXcom().assign(months, 0);
			region->getActivityAlien().assign(months, 0);
			save->getRegions()->push_back(region);
		}
	}
	for (const auto &name : mod->getCountriesList())
	{
		RuleCountry *rule = mod->getCountry(name);
		if (rule->isOnMars() && !rule->getLonMin().empty()) save->getCountries()->push_back(new Country(rule));
	}
	for (auto *country : *save->getCountries())
	{
		const int64_t payers = save->getCountries()->size();
		country->getActivityXcom().assign(months, 0);
		country->getActivityAlien().assign(months, 0);
		country->getFunding().clear();
		for (int64_t total : earthFunding) country->getFunding().push_back((int)(total / payers / 1000 * 1000));
		country->setFunding((int)(funding / payers / 1000 * 1000));
	}

	save->setOnExodusWorld(true);
	mod->setOnExodusWorld(true);
	save->setEarthFallsDay(save->getDaysPassed() + days);
	save->setExodusDay(save->getDaysPassed());
	Log(LOG_INFO) << "Exodus: " << soldiers << " soldiers, " << crafts << " crafts, " << scientists << " scientists, " << engineers
		<< " engineers moved; " << save->getRegions()->size() << " regions, " << save->getCountries()->size() << " countries paying "
		<< save->getCountryFunding() << "; Earth falls in " << days << " days";
	return mars;
}

}
