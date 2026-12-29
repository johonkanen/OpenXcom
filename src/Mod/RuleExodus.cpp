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
#include "RuleExodus.h"
#include "RuleGlobe.h"
#include "Mod.h"
#include "../Engine/Exception.h"

namespace OpenXcom
{

RuleExodus::RuleExodus() : _globe(new RuleGlobe()), _earthDays(180), _earthDaysMin(30)
{
	_globe->setSecondary();
}

RuleExodus::~RuleExodus()
{
	delete _globe;
}

/**
 * Loads the exodus from YAML.
 *   exodus:
 *     research: STR_X            # finishing it starts the exodus
 *     needsSpacecraft: true      # ...not at once: a fully fuelled `spacecraft: true` craft gets a button for it, as for Cydonia
 *     earthDays: 180             # Earth holds out this long with every country still on X-COM's side...
 *     earthDaysMin: 30           # ...proportionally less with fewer, but at least this long
 *     globe: {...}               # the second world's map, like the top-level globe (plus textureSet)
 *     base: {facilities: [...]}  # the new base, like startingBase (facilities only)
 *     geoscapeBand: 7            # while on the exodus world, this geoscape palette band...
 *     geoscapeColors: [[r, g, b], ...] # ...has these colours (up to 16, brightest first)
 *     finalSiteResearch: STR_Y   # granted when the pyramid is found or a commander is interrogated on the second world
 *     ruins:                     # places hidden at random on the second world, for crafts to find
 *       count: 8
 *       sites: {STR_MISSION: STR_DEPLOYMENT, ...} # what they are; their missions occupy one instead of adding a site
 *       sightRange: 1000         # nautical miles
 *       foundAlert: STR_Z        # alert title for a ruin without aliens
 *       captureEvent: STR_E      # event when a crew lands at one without aliens: its items are the loot
 *       revealEvent: STR_F       # event when an alien interrogated on the second world gives some away
 *       revealCount: [1, 2]      # how many (min, max), picked at random; all of them if not set
 *     pyramid:                   # one hidden place, always guarded, there until it is won
 *       mission: STR_MISSION
 *       deployment: STR_DEPLOYMENT
 *       sightRange: 500
 *       research: STR_R          # finds it
 *       ranks: [STR_LIVE_LEADER] # live aliens of these ranks, interrogated on the second world, give it away
 *     alienBase: {deployment: STR_ALIEN_BASE_ASSAULT, races: [STR_SECTOID], sightRange: 1000} # there from the start, hidden; range: the ruins' if not set
 *     finalSite: STR_DEPLOYMENT  # the final mission: no landing there until...
 *     finalSiteKey: STR_K        # ...this is researched
 *     finalSiteShielded: STR_M   # the message until then
 *     commanderEvent: STR_G      # event when a commander is interrogated and the key is still missing
 *     schedule:                  # events so many days after the exodus
 *       - {day: 21, every: 30, event: STR_H, popup: false, untilRuins: false}
 */
void RuleExodus::load(const YAML::YamlNodeReader& reader, Mod *mod)
{
	reader.tryRead("research", _research);
	reader.tryRead("needsSpacecraft", _needsSpacecraft);
	reader.tryRead("earthDays", _earthDays);
	reader.tryRead("earthDaysMin", _earthDaysMin);
	reader.tryRead("geoscapeBand", _geoscapeBand);
	if (const auto& colors = reader["geoscapeColors"])
	{
		_geoscapeColors.clear();
		for (const auto& c : colors.children())
		{
			std::vector<int> rgb = c.readVal<std::vector<int>>();
			if (rgb.size() == 3) _geoscapeColors.push_back({ rgb[0], rgb[1], rgb[2] });
		}
	}
	reader.tryRead("finalSiteResearch", _finalSiteResearch);
	if (const auto& ruins = reader["ruins"])
	{
		ruins.tryRead("count", _ruinCount);
		ruins.tryRead("sites", _ruins);
		ruins.tryRead("sightRange", _ruinSightRange);
		ruins.tryRead("foundAlert", _ruinFoundAlert);
		ruins.tryRead("captureEvent", _ruinCaptureEvent);
		ruins.tryRead("revealEvent", _ruinRevealEvent);
		ruins.tryRead("revealCount", _ruinRevealCount);
		if (!_ruinRevealCount.empty() && (_ruinRevealCount.size() != 2 || _ruinRevealCount[0] < 1 || _ruinRevealCount[1] < _ruinRevealCount[0]))
		{
			throw Exception("exodus: ruins: revealCount must be [min, max], at least 1.");
		}
	}
	if (const auto& pyramid = reader["pyramid"])
	{
		pyramid.tryRead("mission", _pyramidMission);
		pyramid.tryRead("deployment", _pyramidDeployment);
		pyramid.tryRead("sightRange", _pyramidSightRange);
		pyramid.tryRead("research", _pyramidResearch);
		pyramid.tryRead("ranks", _pyramidRanks);
	}
	if (const auto& alienBase = reader["alienBase"])
	{
		alienBase.tryRead("deployment", _alienBaseDeployment);
		alienBase.tryRead("races", _alienBaseRaces);
		alienBase.tryRead("sightRange", _alienBaseSightRange);
	}
	reader.tryRead("finalSite", _finalSite);
	reader.tryRead("finalSiteKey", _finalSiteKey);
	reader.tryRead("finalSiteShielded", _finalSiteShielded);
	reader.tryRead("commanderEvent", _commanderEvent);
	if (const auto& schedule = reader["schedule"])
	{
		_schedule.clear();
		for (const auto& e : schedule.children())
		{
			ExodusScheduleEntry entry;
			e.tryRead("day", entry.day);
			e.tryRead("every", entry.every);
			e.tryRead("event", entry.event);
			e.tryRead("popup", entry.popup);
			e.tryRead("untilRuins", entry.untilRuins);
			_schedule.push_back(entry);
		}
	}
	if (const auto& globe = reader["globe"])
	{
		_globe->load(globe, mod);
	}
	if (const auto& base = reader["base"])
	{
		_base = base.emitDescendants(YAML::YamlRootNodeReader(_base, "(exodus base template)"));
	}
}

/**
 * Is this deployment one of the ruins?
 */
bool RuleExodus::isRuin(const std::string &deployment) const
{
	for (const auto &pair : _ruins)
	{
		if (pair.second == deployment) return true;
	}
	return false;
}

}
