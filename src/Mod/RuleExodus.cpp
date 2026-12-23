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
 *     earthDays: 180             # Earth holds out this long with every country still on X-COM's side...
 *     earthDaysMin: 30           # ...proportionally less with fewer, but at least this long
 *     globe: {...}               # the second world's map, like the top-level globe (plus textureSet)
 *     base: {facilities: [...]}  # the new base, like startingBase (facilities only)
 *     geoscapeBand: 7            # while on the exodus world, this geoscape palette band...
 *     geoscapeColors: [[r, g, b], ...] # ...has these colours (up to 16, brightest first)
 *     finalSiteResearch: STR_Y   # granted when ruins are entered or a commander is interrogated on the second world
 *     ruins:                     # places hidden at random on the second world, for crafts to find
 *       count: 8
 *       sites: {STR_MISSION: STR_DEPLOYMENT, ...} # what they are; their missions occupy one instead of adding a site
 *       sightRange: 1000         # nautical miles
 *       foundAlert: STR_Z        # alert title for a ruin without aliens
 *       captureEvent: STR_E      # event when a crew lands at one without aliens: its items are the loot
 *       revealEvent: STR_F       # event when an alien interrogated on the second world gives them all away
 */
void RuleExodus::load(const YAML::YamlNodeReader& reader, Mod *mod)
{
	reader.tryRead("research", _research);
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
