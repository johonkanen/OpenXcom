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
#include <map>
#include <string>
#include <vector>
#include <array>
#include "../Engine/Yaml.h"

namespace OpenXcom
{

class RuleGlobe;
class Mod;

/// Something that happens a number of days after the exodus.
struct ExodusScheduleEntry
{
	int day = 0;               ///< Days after the exodus.
	int every = 0;             ///< ...and again every so many days (0: once).
	std::string event;         ///< The event.
	bool popup = false;        ///< Show the event? Otherwise only its missions (adhocMissionScriptTags) start.
	bool untilRuins = false;   ///< Not any more once X-COM has entered a ruin.
	/// Does it happen this many days after the exodus?
	bool isDue(int days) const { return days == day || (every > 0 && days > day && (days - day) % every == 0); }
};

/**
 * The exodus (fire-improvements build): a research project after which the campaign moves to a second world
 * (Mars). Every Earth base is abandoned; the soldiers, scientists, engineers, crafts and items move to one new
 * base on the second world's map, and Earth holds out for a limited time.
 * Only a mod with an `exodus:` section has one; without it the game is stock.
 */
class RuleExodus
{
private:
	std::string _research;
	bool _needsSpacecraft = false;
	RuleGlobe *_globe;
	int _earthDays, _earthDaysMin;
	YAML::YamlString _base;
	int _geoscapeBand = -1;
	std::vector<std::array<int, 3>> _geoscapeColors;
	std::string _finalSiteResearch;
	std::map<std::string, std::string> _ruins;
	int _ruinCount = 0, _ruinSightRange = 1000;
	std::vector<int> _ruinRevealCount;
	std::string _ruinFoundAlert, _ruinCaptureEvent, _ruinRevealEvent;
	std::string _pyramidMission, _pyramidDeployment, _pyramidResearch;
	std::vector<std::string> _pyramidRanks;
	int _pyramidSightRange = 500;
	std::string _alienBaseDeployment;
	std::vector<std::string> _alienBaseRaces;
	int _alienBaseSightRange = -1;
	std::string _finalSite, _finalSiteKey, _finalSiteShielded, _commanderEvent;
	std::vector<ExodusScheduleEntry> _schedule;
public:
	RuleExodus();
	~RuleExodus();
	/// Loads the exodus from YAML.
	void load(const YAML::YamlNodeReader& reader, Mod *mod);
	/// The research project that starts the exodus.
	const std::string &getResearch() const { return _research; }
	/// Is the exodus launched from a fuelled spacecraft's destination screen (like Cydonia) instead of by the research itself?
	bool needsSpacecraft() const { return _needsSpacecraft; }
	/// The second world's map (polygons, textures, colours, texture set).
	RuleGlobe *getGlobe() const { return _globe; }
	/// Days Earth holds out after the exodus with every country still on X-COM's side.
	int getEarthDays() const { return _earthDays; }
	/// The fewest days Earth holds out, however many countries have left.
	int getEarthDaysMin() const { return _earthDaysMin; }
	/// The new base's template (facilities; same format as startingBase), empty for the default.
	const YAML::YamlString &getBase() const { return _base; }
	/// A geoscape palette band (0-15) the exodus world recolours (its map needs colours Earth's palette lacks),
	/// -1 for none; and its colours, brightest first.
	int getGeoscapeBand() const { return _geoscapeBand; }
	const std::vector<std::array<int, 3>> &getGeoscapeColors() const { return _geoscapeColors; }
	/// The research granted when the final mission's place becomes known (the pyramid found, a commander interrogated).
	const std::string &getFinalSiteResearch() const { return _finalSiteResearch; }
	/// The hidden ruins: alien mission that may occupy one -> its deployment.
	const std::map<std::string, std::string> &getRuins() const { return _ruins; }
	/// Is this deployment one of the ruins?
	bool isRuin(const std::string &deployment) const;
	/// How many ruins are hidden on the exodus world.
	int getRuinCount() const { return _ruinCount; }
	/// From how far a flying craft can spot a hidden ruin (nautical miles).
	int getRuinSightRange() const { return _ruinSightRange; }
	/// The alert's title when a craft finds a ruin without aliens.
	const std::string &getRuinFoundAlert() const { return _ruinFoundAlert; }
	/// The event when a craft with a crew reaches such a ruin (its items are the loot).
	const std::string &getRuinCaptureEvent() const { return _ruinCaptureEvent; }
	/// How many hidden ruins an interrogated alien gives away, at least and at most; empty: all of them.
	const std::vector<int> &getRuinRevealCount() const { return _ruinRevealCount; }
	/// The event when an interrogated alien gives ruins away.
	const std::string &getRuinRevealEvent() const { return _ruinRevealEvent; }
	/// The pyramid, one hidden and always guarded place that stays until it is won (or, with placedItems, until its item is out): its mission and deployment.
	const std::string &getPyramidMission() const { return _pyramidMission; }
	const std::string &getPyramidDeployment() const { return _pyramidDeployment; }
	/// The research that finds it, and the ranks of live aliens that give it away.
	const std::string &getPyramidResearch() const { return _pyramidResearch; }
	const std::vector<std::string> &getPyramidRanks() const { return _pyramidRanks; }
	/// From how far a flying craft can spot it (nautical miles).
	int getPyramidSightRange() const { return _pyramidSightRange; }
	/// The alien base that is there from the start, and the races it may have.
	const std::string &getAlienBaseDeployment() const { return _alienBaseDeployment; }
	const std::vector<std::string> &getAlienBaseRaces() const { return _alienBaseRaces; }
	/// From how far a flying craft can spot a hidden alien base (nautical miles); the ruins' range unless set.
	int getAlienBaseSightRange() const { return _alienBaseSightRange < 0 ? _ruinSightRange : _alienBaseSightRange; }
	/// The final mission's deployment: no landing there (message) until the key is researched.
	const std::string &getFinalSite() const { return _finalSite; }
	const std::string &getFinalSiteKey() const { return _finalSiteKey; }
	const std::string &getFinalSiteShielded() const { return _finalSiteShielded; }
	/// The event when a commander is interrogated and the key is not known yet.
	const std::string &getCommanderEvent() const { return _commanderEvent; }
	/// What happens when after the exodus.
	const std::vector<ExodusScheduleEntry> &getSchedule() const { return _schedule; }
};

}
