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
#include "FireTest.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <climits>
#include <deque>
#include <map>
#include "../Mod/RuleDamageType.h"
#include <fstream>
#include <sstream>
#include <vector>
#include <set>
#include <functional>
#include <typeinfo>
#include <cstdlib>
#include <chrono>
#include "../Engine/Game.h"
#include "../Engine/Screen.h"
#include "../Engine/Surface.h"
#include "../Engine/SurfaceSet.h"
#include "../Engine/Options.h"
#include "../Engine/CrossPlatform.h"
#include "../Engine/Logger.h"
#include "../Engine/RNG.h"
#include "../Engine/Yaml.h"
#include "../Engine/Language.h"
#include "../Mod/Mod.h"
#include "../Mod/Unit.h"
#include "../Mod/Armor.h"
#include "../Mod/ArticleDefinition.h"
#include "../Ufopaedia/ArticleStateTFTD.h"
#include "../Ufopaedia/ArticleStateText.h"
#include "../Mod/MapData.h"
#include "../Mod/MapDataSet.h"
#include "../Mod/RuleSoldier.h"
#include "../Mod/RuleUfo.h"
#include "../Mod/RuleCraft.h"
#include "../Mod/RuleTerrain.h"
#include "../Savegame/AlienBase.h"
#include "../Savegame/AlienStrategy.h"
#include "../Mod/RuleExodus.h"
#include "../Mod/AlienRace.h"
#include "../Mod/UfoTrajectory.h"
#include "../Engine/Collections.h"
#include "../Savegame/BaseFacility.h"
#include "../Savegame/Transfer.h"
#include "../Mod/RuleBaseFacility.h"
#include "../Savegame/SavedGame.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Base.h"
#include "../Savegame/Craft.h"
#include "../Savegame/ItemContainer.h"
#include "../Savegame/Soldier.h"
#include "../Savegame/Ufo.h"
#include "../Savegame/MissionSite.h"
#include "../Mod/AlienDeployment.h"
#include "../Mod/RuleAlienMission.h"
#include "../Savegame/Node.h"
#include "../Savegame/Tile.h"
#include "../Savegame/BattleUnit.h"
#include "BattlescapeGenerator.h"
#include "BattlescapeState.h"
#include "BattlescapeGame.h"
#include "ExplosionBState.h"
#include "../Mod/RuleItem.h"
#include "UnitWalkBState.h"
#include "Pathfinding.h"
#include "AIModule.h"
#include "Map.h"
#include "Camera.h"
#include "TileEngine.h"
#include "../Geoscape/GeoscapeState.h"
#include "../Savegame/AlienMission.h"
#include "../Geoscape/ExodusState.h"
#include "../Geoscape/GeoscapeCraftState.h"
#include "../Geoscape/SelectDestinationState.h"
#include "../Geoscape/MonthlyReportState.h"
#include "../Geoscape/Globe.h"
#include "../Mod/RuleExodus.h"
#include "../Mod/RuleEvent.h"
#include "../Interface/Text.h"
#include "../Geoscape/GeoscapeEventState.h"
#include "BriefingState.h"
#include "../Mod/RuleResearch.h"
#include "../Mod/RuleGlobe.h"
#include "../Mod/RuleRegion.h"
#include "../Mod/RuleCountry.h"
#include "../Savegame/Region.h"
#include "../Savegame/Country.h"
#include "../Savegame/ResearchProject.h"
#include "../Engine/Palette.h"
#include "../Savegame/Region.h"
#include "../Savegame/GameTime.h"
#include "../Mod/RuleRegion.h"

namespace OpenXcom
{

namespace FireTest
{

namespace
{

const uint64_t SEED = 20261129;

/// Milliseconds on a monotonic clock, for the real-time timeouts. Not SDL_GetTicks(): SDL 1.2 reads the wall clock
/// (gettimeofday), and when WSL corrects that clock backwards, now - start wraps to ~4 billion and every wait times out.
Uint32 nowMs()
{
	using namespace std::chrono;
	static const steady_clock::time_point start = steady_clock::now();
	return (Uint32)duration_cast<milliseconds>(steady_clock::now() - start).count();
}

enum class Phase { Off, Static, WalkStart, WalkWait, CyberStart, CyberWait, Show, PumpWait, RegentWait, Look, Turns, AssaultBattle, AssaultGeo, AssaultLand, AssaultHome, MarsBattle, MarsGeo, MarsShot, MarsWait, Done };

struct Runner
{
	std::string outPath;
	bool show = false;
	std::string spreadTerrain; // -fireSpread <terrain>: only the spread study, on that terrain
	bool pump = false;         // -firePump 1: gas station test on an URBAN map
	uint64_t seed = 0;         // -fireSeed <n>: override the battle seed (to find a map with a gas station)
	uint64_t pumpRng = 0;      // -firePumpRng <n>: reseed after map generation, to repeat the pump test with other dice
	std::string supportTerrain; // -fireSupport <terrain>: only the building support scan, on that terrain
	std::string ufoType = "STR_SMALL_SCOUT"; // -fireUfo <type|none>: UFO on the map (none: no UFO, mission from -fireMission)
	std::string missionType = "STR_UFO_GROUND_ASSAULT"; // -fireMission <type>: used when -fireUfo none
	bool deck = false;         // -fireDeck 1|2|3|4: the breakable floors of the cargo ship's part one or two, the cruise ship's part one or two
	int deckPart = 1;          // (TFTD_Terror_Sites), then screenshots of the holes
	bool collapse = false;     // -fireCollapse 1|<terrain>: building collapse tests (1 = URBAN)
	std::string collapseTerrain = "URBAN";
	std::vector<std::string> trunksDone;
	bool breach = false;       // -fireBreach 1: UFO interior walls vs high explosive and heavy lasers (on -fireUfo, default abductor)
	std::string makeSave;      // -fireMakeSave <file>: write a new-game save with terror sites next to the base, then quit
	bool civilians = false;    // -fireCivilians 1 with -fireLook and -fireTurns: fires beside every civilian, then watch them
	int fleeRange = -1;        // -fireFleeRange <n>: overrides fireAiCivilianFleeRange
	int civSteps = 0, civIntoFire = 0;                       // steps of civilians, those from safe ground into fire
	std::set<int> civIds, civBurnt;
	int turns = 0;             // -fireTurns <n> with -fireLook: then play n full turns, the aliens moving and fighting
	int turnsPlayed = 0;
	Uint32 turnsStart = 0;
	bool touch = false;        // -fireGuardians touch: only a Tentaculat against the squad
	bool regentShot = false;    // -fireGuardians more2: as more, with the Regent out of its robe
	bool regentTest = false;    // -fireGuardians regent: the Regent's two fights
	int regentCase = 0, regentStep = 0;
	Position regentPos;
	bool grasp = false;         // -fireGuardians grasp: a Grasper and a soldier on every side of it
	bool moreGuardians = false; // -fireGuardians more: the aliens from other mods instead
	bool guardians = false;    // -fireGuardians 1 with -fireLook: also line up the Mars guardians and their corpses
	std::string lookTerrain;   // -fireLook <terrain>: screenshots of a generated map (mission from -fireMission with -fireUfo none)
	int shade = 0;             // -fireShade <0-15>: world shade for the battle (0 day, 15 darkest night)
	std::string assault;       // -fireAssault win|abort|stock: chained missions (craftStaysAfterMission), checked on the geoscape
	bool mars = false;         // -fireMars 1: Mars_Ruins campaign chain (site spawning, research gates, bounties, the 2-stage pyramid)
	std::string marsStep;      // which Mars battle is running: ruins, pyramid
	bool marsVaultSeen = false;
	std::string marsTitle;     // the last debriefing's title
	bool marsShots = false;    // -fireMarsShots 1: pictures of the briefings, the interrogation message and the debriefings
	bool marsWinVault = false; // -fireMarsVault win: clear the pyramid and its vault instead of sneaking the keystone out
	bool marsRetreat = false;  // leave the next Mars battle by retreat, a soldier carrying the tablet
	int marsTablets = 0;       // glyph tablets on the map of that battle
	GeoscapeState *marsGeo = nullptr; // the geoscape under the Mars battles
	int marsFrames = 0;
	bool marsGeoCenter = false;
	int marsExodusPopups = 0;
	struct { int soldiers = 0, crafts = 0, scientists = 0, engineers = 0, days = 0; size_t polygons = 0, bases = 0; int64_t funding = 0;
		std::map<std::string, int> items; } beforeExodus;
	Craft *assaultCraft = nullptr;
	int assaultUfoId = 0, assaultUfo2Id = 0, assaultFrames = 0;
	std::map<std::string, int> assaultCraftBefore; // craft items before the battle
	int assaultBaseGrenades = 0, assaultWoundDays = 0, assaultDay = 0;
	Soldier *assaultHurt = nullptr;
	int lookFrame = 0;
	std::vector<Position> lookSpots;
	int pumpsLast = 0;
	std::string pumpGone;
	// gas pump test state
	Tile *pumpTile = nullptr;
	Position pumpPos;
	BattleUnit *pumpVictim = nullptr, *pumpWitness = nullptr;
	int pumpVictimHealth = 0, pumpRound = -1, pumpsBefore = 0, pumpExplosions = 0, firstFire = 0, firstSmokeFar = 0, maxFire = 0;
	bool pumpSawExplosion = false;
	Uint32 pumpTicks = 0;
	std::ostringstream pumpLog;
	// show mode state
	struct Tracked { std::string label; BattleUnit *unit; Position last; int lastFire; Position start = {}; std::vector<Position> fireSteps = {}; bool moved = false; bool firstMoveSafe = false; int shots = 0; bool shooting = false; };
	std::vector<Tracked> tracked;
	int showFrame = 0, shots = 0, finalFrame = -1;
	Uint32 showStart = 0;
	Position sceneCenter;
	bool endTurnRequested = false;
	std::ofstream out;
	Phase phase = Phase::Off;
	int passed = 0, failed = 0;
	std::set<int> usedTiles;
	// walk tests (need the game loop): one case at a time
	struct WalkCase { std::string name; std::string unitType; BattleUnit *walker; Position start, fire, dest; bool panicking = false; UnitFaction faction = FACTION_PLAYER; };
	std::vector<WalkCase> walks;
	size_t walkIndex = 0;
	std::vector<std::pair<BattleUnit*, int>> frozenTUs;
	int waitFrames = 0;
	Uint32 walkStartTicks = 0;
	// Cyberdisc death-explosion tests: 0 = killed by standing in fire, 1 = killed by its own burn tick
	int cyberCase = 0;
	BattleUnit *cyber = nullptr, *witness = nullptr;
	int witnessHealthBefore = 0;
	bool sawExplosion = false;
	Uint32 cyberStartTicks = 0;
};

Runner runner;

std::string str(Position p)
{
	std::ostringstream ss;
	ss << "[" << p.x << "," << p.y << "," << p.z << "]";
	return ss.str();
}

std::string jsonEscape(const std::string &s)
{
	std::string r;
	for (char c : s)
	{
		if (c == '"' || c == '\\') r += '\\';
		r += c;
	}
	return r;
}

void report(const std::string &name, bool pass, const std::string &detail)
{
	(pass ? runner.passed : runner.failed)++;
	runner.out << "{\"test\":\"" << name << "\",\"pass\":" << (pass ? "true" : "false")
		<< ",\"detail\":\"" << jsonEscape(detail) << "\"}" << std::endl;
	Log(LOG_INFO) << "[FIRETEST] " << (pass ? "PASS " : "FAIL ") << name << ": " << detail;
}

/// Can this tile become part of a test clearing? Needs flat ground, no unit, nothing burning.
bool usableTile(SavedBattleGame *save, Position p)
{
	Tile *t = save->getTile(p);
	if (!t || t->getUnit() || !t->getMapData(O_FLOOR) || t->hasNoFloor(save)
		|| t->getTerrainLevel() != 0 || t->getFire() || t->getSmoke())
	{
		return false;
	}
	// keep clear of buildings: nothing standing on the level above
	Tile *above = save->getTile(p + Position(0, 0, 1));
	if (above && (above->getMapData(O_FLOOR) || above->getMapData(O_OBJECT)))
	{
		return false;
	}
	return runner.usedTiles.count(save->getTileIndex(p)) == 0;
}

/// Find a w x h patch of flat ground on level 0, away from live units, and clear it
/// (remove crops, fences and walls) so every scenario starts from the same open field.
bool findOpenArea(SavedBattleGame *save, int w, int h, Position &corner, bool clear = true)
{
	const int margin = 2;
	for (int y = margin; y + h + margin < save->getMapSizeY(); ++y)
	{
		for (int x = margin; x + w + margin < save->getMapSizeX(); ++x)
		{
			bool ok = true;
			for (int dy = -1; dy <= h && ok; ++dy)
				for (int dx = -1; dx <= w && ok; ++dx)
					ok = usableTile(save, Position(x + dx, y + dy, 0));
			if (!ok) continue;
			Position c(x + w / 2, y + h / 2, 0);
			for (auto *u : *save->getUnits())
			{
				if (!u->isOut() && u->getTile() && Position::distance2d(u->getPosition(), c) < 8)
				{
					ok = false;
					break;
				}
			}
			if (!ok) continue;
			for (int dy = -1; dy <= h; ++dy)
				for (int dx = -1; dx <= w; ++dx)
				{
					Position p(x + dx, y + dy, 0);
					runner.usedTiles.insert(save->getTileIndex(p));
					if (!clear) continue;
					Tile *t = save->getTile(p);
					t->setMapData(nullptr, -1, -1, O_OBJECT);
					t->setMapData(nullptr, -1, -1, O_WESTWALL);
					t->setMapData(nullptr, -1, -1, O_NORTHWALL);
				}
			corner = Position(x, y, 0);
			return true;
		}
	}
	return false;
}

/// Like findOpenArea, but when no patch that big is free, flatten one: everything standing on it (walls, objects,
/// the upper floors of buildings) is removed. Needs ground on every tile and no unit nearby; picks the patch
/// with the least to remove, so the buildings other tests use are spared where possible.
bool forceOpenArea(SavedBattleGame *save, int w, int h, Position &corner)
{
	if (findOpenArea(save, w, h, corner)) return true;
	const int margin = 2;
	int best = INT_MAX;
	Position bestCorner;
	for (int y = margin; y + h + margin < save->getMapSizeY(); ++y)
		for (int x = margin; x + w + margin < save->getMapSizeX(); ++x)
		{
			bool ok = true;
			int cost = 0;
			for (int dy = -1; dy <= h && ok; ++dy)
				for (int dx = -1; dx <= w && ok; ++dx)
				{
					Tile *t = save->getTile(Position(x + dx, y + dy, 0));
					ok = t && t->getMapData(O_FLOOR) && t->getTerrainLevel() == 0 && !t->getFire() && !t->getSmoke();
					for (int z = 0; ok && z < save->getMapSizeZ(); ++z)
					{
						Tile *u = save->getTile(Position(x + dx, y + dy, z));
						for (TilePart part : { O_OBJECT, O_WESTWALL, O_NORTHWALL, O_FLOOR })
							if ((z > 0 || part != O_FLOOR) && u->getMapData(part)) cost += z > 0 ? 10 : 1; // buildings cost most
					}
				}
			for (auto *u : *save->getUnits())
				if (ok && !u->isOut() && u->getTile())
				{
					Position q = u->getPosition();
					ok = !(q.x >= x - 3 && q.x <= x + w + 2 && q.y >= y - 3 && q.y <= y + h + 2);
				}
			if (ok && cost < best) { best = cost; bestCorner = Position(x, y, 0); }
		}
	if (best == INT_MAX) return false;
	for (int z = 0; z < save->getMapSizeZ(); ++z)
		for (int dy = -1; dy <= h; ++dy)
			for (int dx = -1; dx <= w; ++dx)
			{
				Position p = bestCorner + Position(dx, dy, z);
				Tile *t = save->getTile(p);
				for (TilePart part : { O_OBJECT, O_WESTWALL, O_NORTHWALL, O_FLOOR })
					if (z > 0 || part != O_FLOOR) t->setMapData(nullptr, -1, -1, part);
				if (z == 0) runner.usedTiles.insert(save->getTileIndex(p));
			}
	corner = bestCorner;
	return true;
}

BattleUnit *spawn(SavedBattleGame *save, const std::string &type, UnitFaction faction, Position pos)
{
	const Unit *rule = save->getMod()->getUnit(type, true);
	BattleUnit *u = save->createTempUnit(rule, faction);
	save->getUnits()->push_back(u);
	save->initUnit(u);
	if (!save->setUnitPosition(u, pos))
	{
		Log(LOG_ERROR) << "[FIRETEST] could not place " << type << " at " << str(pos);
	}
	u->setTimeUnits(u->getBaseStats()->tu);
	u->setFire(0);
	return u;
}

void retire(SavedBattleGame *save, BattleUnit *u)
{
	u->setFire(0);
	u->goToTimeOut();
	u->setTile(nullptr, save);
}

void burn(SavedBattleGame *save, Position p, int turns = 5, int smoke = 10)
{
	Tile *t = save->getTile(p);
	t->setFire(turns);
	t->setSmoke(smoke);
}

void extinguish(SavedBattleGame *save, Position corner, int w, int h)
{
	runner.usedTiles.clear(); // the patch is clean again and its units are retired: later tests may reuse it
	for (int dy = -1; dy <= h; ++dy)
		for (int dx = -1; dx <= w; ++dx)
		{
			Tile *t = save->getTile(corner + Position(dx, dy, 0));
			if (t) { t->setFire(0); t->setSmoke(0); }
		}
}

/// Positions visited by the path the pathfinder last calculated for this unit.
std::vector<Position> walkPath(SavedBattleGame *save, BattleUnit *u)
{
	std::vector<Position> cells;
	Position pos = u->getPosition();
	std::vector<int> path = save->getPathfinding()->getPath();
	for (auto it = path.rbegin(); it != path.rend(); ++it)
	{
		pos = save->getPathfinding()->getTUCost(pos, *it, u, 0, BAM_NORMAL).pos;
		cells.push_back(pos);
	}
	return cells;
}

bool anyBurning(SavedBattleGame *save, const std::vector<Position> &cells)
{
	for (auto &p : cells)
	{
		Tile *t = save->getTile(p);
		if (t && t->getFire()) return true;
	}
	return false;
}

// ---------------------------------------------------------------- static tests

void testRoundStartIgnite(SavedBattleGame *save, const std::string &type, bool expectIgnite)
{
	Position c;
	if (!findOpenArea(save, 3, 3, c)) { report("round_start_ignite_" + type, false, "no open area"); return; }
	Position p = c + Position(1, 1, 0);
	BattleUnit *u = spawn(save, type, FACTION_HOSTILE, p);
	burn(save, p, 5, 10);
	int hp = u->getHealth();
	save->prepareNewTurn();
	std::ostringstream d;
	d << "health " << hp << "->" << u->getHealth() << ", burn turns " << u->getFire()
	  << ", fireMinBurnTurns " << Mod::FIRE_MIN_BURN_TURNS << ", fireIgniteChance " << Mod::FIRE_IGNITE_CHANCE;
	bool pass;
	if (!expectIgnite)
		pass = u->getFire() == 0 && u->getHealth() == hp;
	else if (Mod::FIRE_IGNITE_CHANCE >= 100)
		pass = u->getFire() >= std::max(1, Mod::FIRE_MIN_BURN_TURNS) && u->getHealth() < hp;
	else
	{
		pass = u->getHealth() < hp; // ignition itself is a dice roll below 100%
		d << " (ignition is random below 100%, only damage checked)";
	}
	report("round_start_ignite_" + type, pass, d.str());
	retire(save, u);
	extinguish(save, c, 3, 3);
}

void testEnterIgnite(SavedBattleGame *save, const std::string &type, bool expectIgnite)
{
	Position c;
	if (!findOpenArea(save, 3, 3, c)) { report("enter_ignite_" + type, false, "no open area"); return; }
	Position p = c + Position(1, 1, 0);
	BattleUnit *u = spawn(save, type, FACTION_HOSTILE, p);
	burn(save, p);
	const int tries = 20;
	int ignited = 0, minBurn = 999;
	for (int i = 0; i < tries; ++i)
	{
		u->setFire(0);
		if (u->catchFireFromTerrain(save))
		{
			++ignited;
			minBurn = std::min(minBurn, u->getFire());
		}
	}
	std::ostringstream d;
	d << ignited << "/" << tries << " ignited";
	if (ignited) d << ", shortest burn " << minBurn;
	d << ", fireIgniteOnEnter " << Mod::FIRE_IGNITE_ON_ENTER;
	bool pass = expectIgnite
		? (ignited == tries && minBurn >= std::max(1, Mod::FIRE_MIN_BURN_TURNS))
		: ignited == 0;
	report("enter_ignite_" + type, pass, d.str());
	retire(save, u);
	extinguish(save, c, 3, 3);
}

void testLargeUnitEnter(SavedBattleGame *save)
{
	Position c;
	if (!findOpenArea(save, 4, 4, c)) { report("enter_ignite_2x2_one_tile", false, "no open area"); return; }
	Position p = c + Position(1, 1, 0);
	BattleUnit *u = spawn(save, "STR_CYBERDISC_TERRORIST", FACTION_HOSTILE, p);
	burn(save, p + Position(1, 1, 0)); // only the far corner tile burns
	bool ignited = u->catchFireFromTerrain(save);
	std::ostringstream d;
	d << "fire only on corner " << str(p + Position(1, 1, 0)) << ", ignited " << ignited << ", burn " << u->getFire();
	report("enter_ignite_2x2_one_tile", Mod::FIRE_IGNITE_ON_ENTER >= 100 ? ignited : !ignited, d.str());
	retire(save, u);
	extinguish(save, c, 4, 4);
}

void testPathPenalty(SavedBattleGame *save)
{
	Position c;
	if (!findOpenArea(save, 3, 3, c)) { report("path_penalty", false, "no open area"); return; }
	Position from = c + Position(0, 1, 0), fire = c + Position(1, 1, 0);
	burn(save, fire);
	struct Case { std::string type; int expect; };
	std::vector<Case> cases;
	auto expected = [&](const std::string &t) {
		const Unit *r = save->getMod()->getUnit(t, true);
		if (!r->avoidsFire()) return 0;
		float m = r->getArmor()->getDamageModifier(DT_IN);
		return Mod::FIRE_AI_PATH_COST_SCALED ? (int)std::lround(Mod::FIRE_AI_PATH_COST * std::max(0.0f, m)) : Mod::FIRE_AI_PATH_COST;
	};
	std::ostringstream d;
	bool pass = true;
	for (std::string t : { "STR_SECTOID_SOLDIER", "STR_REAPER_TERRORIST", "STR_SNAKEMAN_SOLDIER", "STR_SILACOID_TERRORIST" })
	{
		BattleUnit *u = spawn(save, t, FACTION_HOSTILE, from);
		save->getPathfinding()->setUnit(u);
		int got = save->getPathfinding()->getTUCost(from, 2, u, 0, BAM_NORMAL).penalty.time; // direction 2 = +x
		int want = expected(t);
		d << t << " " << got << " (want " << want << "); ";
		pass = pass && got == want;
		retire(save, u);
	}
	report("path_penalty", pass, d.str());
	extinguish(save, c, 3, 3);
}

void testPathAroundFirewall(SavedBattleGame *save)
{
	const int w = 11, h = 9;
	Position c;
	if (!findOpenArea(save, w, h, c)) { report("path_around_firewall", false, "no open area"); return; }
	Position a = c + Position(1, 4, 0), b = c + Position(9, 4, 0);
	for (int dy = 2; dy <= 6; ++dy) burn(save, c + Position(5, dy, 0)); // 5-tile wall, open at both ends
	std::ostringstream d;
	bool pass = true;
	for (std::string t : { "STR_SECTOID_SOLDIER", "STR_SILACOID_TERRORIST" })
	{
		BattleUnit *u = spawn(save, t, FACTION_HOSTILE, a);
		save->getPathfinding()->calculate(u, b, BAM_NORMAL);
		std::vector<Position> cells = walkPath(save, u);
		bool crosses = anyBurning(save, cells);
		bool fears = u->avoidsFire() && !u->isFireImmune();
		d << t << ": " << cells.size() << " steps, " << (crosses ? "through fire" : "around fire") << "; ";
		if (fears) pass = pass && !crosses && !cells.empty();
		retire(save, u);
	}
	report("path_around_firewall", pass, d.str());
	extinguish(save, c, w, h);
}

int fireDistanceSq(SavedBattleGame *save, Position p)
{
	int best = 1000000;
	for (int i = 0; i < save->getMapSizeXYZ(); ++i)
		if (save->getTile(i)->getFire() > 0)
		{
			const Position f = save->getTileCoords(i);
			best = std::min(best, Position::distance2dSq(p, f) + 9 * (p.z - f.z) * (p.z - f.z));
		}
	return best;
}

/// fireAiCivilianFleeRange: civilians run from a fire nearby, never step into one, and find the way out of one.
void testCiviliansAndFire(SavedBattleGame *save)
{
	const int w = 13, h = 9;
	Position c;
	if (!findOpenArea(save, w, h, c)) { report("civilian_runs_from_fire", false, "no open area"); return; }
	const int range = Mod::FIRE_AI_CIVILIAN_FLEE_RANGE;
	const bool on = range > 0;
	auto think = [&](BattleUnit *u) { BattleAction a; a.actor = u; a.number = 0; u->getAIModule()->think(&a); return a; };
	auto pathTo = [&](BattleUnit *u, Position to) { save->getPathfinding()->calculate(u, to, BAM_NORMAL); std::vector<Position> cells = walkPath(save, u); save->getPathfinding()->abortPath(); return cells; };
	{
		// a burning line two tiles away
		for (int dy = 1; dy <= 7; ++dy) burn(save, c + Position(3, dy, 0));
		BattleUnit *u = spawn(save, "MALE_CIVILIAN", FACTION_NEUTRAL, c + Position(5, 4, 0));
		const BattleAction a = think(u);
		const Position to = a.type == BA_WALK ? a.target : u->getPosition();
		const std::vector<Position> cells = pathTo(u, to);
		const double dist = std::sqrt((double)fireDistanceSq(save, to));
		std::ostringstream d;
		d << "flee range " << range << ": from 2 tiles beside a fire " << (a.type == BA_WALK ? "walks to " + str(to) : std::string("stays")) << ", " << dist << " tiles from it"
		  << (anyBurning(save, cells) ? ", through fire" : "") << (a.finalAction ? ", and stays there" : "") << (on ? "" : " (off: informational)");
		report("civilian_runs_from_fire", !on || (a.type == BA_WALK && dist > range && !anyBurning(save, cells) && a.finalAction), d.str());
		retire(save, u);
		extinguish(save, c, w, h);
	}
	{
		// a ring of fire: nobody walks through it, in either direction; aliens and stock civilians do
		for (int dy = -2; dy <= 2; ++dy)
			for (int dx = -2; dx <= 2; ++dx)
				if (std::max(std::abs(dx), std::abs(dy)) == 2) burn(save, c + Position(6 + dx, 4 + dy, 0));
		std::ostringstream d;
		bool pass = true;
		for (bool inside : { true, false })
		{
			const Position in = c + Position(6, 4, 0), out = c + Position(11, 4, 0);
			BattleUnit *u = spawn(save, "FEMALE_CIVILIAN", FACTION_NEUTRAL, inside ? in : out);
			const size_t steps = pathTo(u, inside ? out : in).size();
			const BattleAction a = think(u);
			const std::vector<Position> cells = a.type == BA_WALK ? pathTo(u, a.target) : std::vector<Position>();
			d << (inside ? "inside" : "outside") << " a ring of fire: path across " << (steps ? "yes" : "none") << ", own move " << (cells.empty() ? "none" : "to " + str(cells.back()))
			  << (anyBurning(save, cells) ? " through fire; " : "; ");
			pass = pass && (on ? steps == 0 && !anyBurning(save, cells) : steps > 0);
			u->setStatusForTest(STATUS_PANICKING);
			const size_t panic = pathTo(u, inside ? out : in).size();
			u->setStatusForTest(STATUS_STANDING);
			d << "in panic " << (panic ? "yes" : "none") << "; ";
			pass = pass && (on ? panic == 0 : panic > 0);
			retire(save, u);
		}
		BattleUnit *alien = spawn(save, "STR_SECTOID_SOLDIER", FACTION_HOSTILE, c + Position(6, 4, 0));
		const size_t steps = pathTo(alien, c + Position(11, 4, 0)).size();
		d << "a sectoid " << (steps ? "still can" : "cannot");
		report("civilian_never_enters_fire", pass && steps > 0, d.str());
		retire(save, alien);
		extinguish(save, c, w, h);
	}
	{
		// in the middle of a 5 x 5 blaze
		for (int dy = -2; dy <= 2; ++dy) for (int dx = -2; dx <= 2; ++dx) burn(save, c + Position(6 + dx, 4 + dy, 0));
		BattleUnit *u = spawn(save, "MALE_CIVILIAN", FACTION_NEUTRAL, c + Position(6, 4, 0));
		const BattleAction a = think(u);
		const std::vector<Position> cells = a.type == BA_WALK ? pathTo(u, a.target) : std::vector<Position>();
		int burning = 0;
		bool backIn = false, wasOut = false;
		for (const Position &p : cells) { const bool f = save->getTile(p)->getFire() > 0; burning += f; backIn = backIn || (f && wasOut); wasOut = wasOut || !f; }
		std::ostringstream d;
		d << "from the middle of a 5 x 5 blaze " << (cells.empty() ? "stays" : "to " + str(cells.back())) << ", " << burning << " burning tiles on the way" << (on ? "" : " (off: informational)");
		report("civilian_leaves_blaze", !on || (!cells.empty() && wasOut && !backIn && burning <= 2 && !save->getTile(cells.back())->getFire()), d.str());
		retire(save, u);
		extinguish(save, c, w, h);
	}
}

/// -fireCivilians: a 3 x 3 fire two tiles from every civilian, on the side with room; one alien stays to keep the battle going
void setupCivilians(SavedBattleGame *save)
{
	bool one = false;
	for (auto *u : *save->getUnits())
	{
		if (u->isOut()) continue;
		if (u->getFaction() == FACTION_HOSTILE) { if (one) u->instaKill(); one = true; }
	}
	save->reviveUnconsciousUnits(false);
	int fires = 0;
	for (auto *u : *save->getUnits())
	{
		if (u->isOut() || u->getFaction() != FACTION_NEUTRAL) continue;
		runner.civIds.insert(u->getId());
		const Position p = u->getPosition();
		for (const Position &side : { Position(1, 0, 0), Position(0, 1, 0), Position(-1, 0, 0), Position(0, -1, 0) })
		{
			const Position m = p + Position(side.x * 3, side.y * 3, 0);
			const Tile *t = save->getTile(m);
			if (!t || t->hasNoFloor(save) || t->getUnit()) continue;
			for (int dy = -1; dy <= 1; ++dy)
				for (int dx = -1; dx <= 1; ++dx)
				{
					Tile *b = save->getTile(m + Position(dx, dy, 0));
					if (b && !b->hasNoFloor(save) && !b->getUnit()) { b->setFire(8); b->setSmoke(8); ++fires; }
				}
			break;
		}
	}
	report("civilians_setup", !runner.civIds.empty() && fires > 0, std::to_string(runner.civIds.size()) + " civilians, " + std::to_string(fires) + " burning tiles, flee range " + std::to_string(Mod::FIRE_AI_CIVILIAN_FLEE_RANGE));
}

void testAiLeavesFire(SavedBattleGame *save, const std::string &type, int fireRadius)
{
	const std::string name = "ai_leaves_fire_" + type + "_r" + std::to_string(fireRadius);
	const int w = 7, h = 7;
	Position c;
	if (!findOpenArea(save, w, h, c)) { report(name, false, "no open area"); return; }
	Position p = c + Position(3, 3, 0);
	BattleUnit *u = spawn(save, type, FACTION_HOSTILE, p);
	const int size = u->getArmor()->getSize();
	for (int dy = -fireRadius; dy < size + fireRadius; ++dy)
		for (int dx = -fireRadius; dx < size + fireRadius; ++dx)
			burn(save, p + Position(dx, dy, 0));
	BattleAction action;
	action.actor = u;
	action.number = 0;
	u->getAIModule()->think(&action);
	std::ostringstream d;
	d << "action " << (int)action.type << " target " << str(action.target);
	bool targetBurning = false;
	for (int x = 0; x < size; ++x)
		for (int y = 0; y < size; ++y)
		{
			Tile *t = save->getTile(action.target + Position(x, y, 0));
			targetBurning = targetBurning || (t && t->getFire());
		}
	bool pass = action.type == BA_WALK && action.target != p && !targetBurning && !action.finalAction;
	d << (targetBurning ? " (burning)" : " (safe)") << ", final " << action.finalAction;
	report(name, pass, d.str());
	retire(save, u);
	extinguish(save, c, w, h);
}

void testSpreadUp(SavedBattleGame *save)
{
	// look for a burnable tile with a burnable floor directly above it (barn, farmhouse)
	Tile *below = nullptr, *above = nullptr;
	for (int i = 0; i < save->getMapSizeXYZ() && !below; ++i)
	{
		Tile *t = save->getTile(i);
		Position p = t->getPosition();
		if (p.z != 0 || !t->getMapData(O_FLOOR) || t->getFlammability() == 255 || !t->getFuel()) continue;
		Tile *u = save->getTile(p + Position(0, 0, 1));
		if (!u || !u->getMapData(O_FLOOR) || u->getFlammability() == 255 || !u->getFuel() || u->getFire()) continue;
		below = t;
		above = u;
	}
	if (!below)
	{
		report("spread_up", false, "no two-storey burnable building on this map");
		return;
	}
	int rounds = 0;
	const int maxRounds = 30;
	while (rounds < maxRounds && above->getFire() == 0)
	{
		below->setFire(20);
		below->setSmoke(12);
		save->prepareNewTurn();
		++rounds;
	}
	std::ostringstream d;
	d << "below " << str(below->getPosition()) << " flam " << below->getFlammability()
	  << ", above flam " << above->getFlammability() << " fuel " << above->getFuel()
	  << ", fireSpreadUpDivisor " << Mod::FIRE_SPREAD_UP_DIVISOR << ", fireBurnsWalls " << Mod::FIRE_BURNS_WALLS;
	bool expect = Mod::FIRE_SPREAD_UP_DIVISOR > 0;
	if (above->getFire()) d << ", above caught fire after " << rounds << " rounds";
	else d << ", above did not catch fire in " << rounds << " rounds";
	report("spread_up", expect ? above->getFire() > 0 : above->getFire() == 0, d.str());
	below->setFire(0); below->setSmoke(0);
	above->setFire(0); above->setSmoke(0);
}

void testFirePointAvoidsFire(SavedBattleGame *save)
{
	const std::string name = "fire_point_avoids_fire";
	const int w = 9, h = 13;
	Position c;
	if (!findOpenArea(save, w, h, c)) { report(name, false, "no open area"); return; }
	BattleUnit *target = nullptr;
	for (auto *u : *save->getUnits())
		if (u->getFaction() == FACTION_PLAYER && !u->isOut() && u->getArmor()->getSize() == 1) { target = u; break; }
	if (!target) { report(name, false, "no soldier"); return; }
	Position alienPos = c + Position(4, 3, 0);
	Position oldTargetPos = target->getPosition();
	save->setUnitPosition(target, c + Position(4, 11, 0));
	target->setTurnsSinceSpottedByFaction(FACTION_HOSTILE, 0); // the aliens know where the soldier is
	BattleUnit *u = spawn(save, "STR_SECTOID_SOLDIER", FACTION_HOSTILE, alienPos);
	const Mod *mod = save->getMod();
	save->createItemForUnit(mod->getItem("STR_PLASMA_PISTOL", true), u);
	save->createItemForUnit(mod->getItem("STR_PLASMA_PISTOL_CLIP", true), u);
	BattleItem *weapon = u->getMainHandWeapon(false);
	// everything within 3 tiles burns except the alien's own tile: the only cheap firing spots are in the fire
	for (int dy = -3; dy <= 3; ++dy)
		for (int dx = -3; dx <= 3; ++dx)
			if (dx || dy) burn(save, alienPos + Position(dx, dy, 0), 10, 10);
	Position spot;
	bool found = weapon && u->getAIModule()->testFindFirePoint(spot);
	Tile *t = found ? save->getTile(spot) : nullptr;
	bool spotBurning = t && t->getFire() > 0;
	std::ostringstream d;
	d << "weapon " << (weapon ? "yes" : "no") << ", target " << str(target->getPosition());
	if (found) d << ", picked " << str(spot) << (spotBurning ? " (burning)" : " (safe)");
	else d << ", no firing spot chosen";
	bool pass;
	if (Mod::FIRE_AI_AVOID_STANDING)
		pass = weapon && !spotBurning;
	else
	{
		pass = weapon != nullptr && found; // stock AI happily shoots from fire; only check that a spot was chosen
		d << " (stock: informational)";
	}
	report(name, pass, d.str());
	retire(save, u);
	save->setUnitPosition(target, oldTargetPos);
	extinguish(save, c, w, h);
}

/// A ground-floor tile inside a two-storey building: walls or furniture on it, burnable floor
/// above, and at least 3 of its 4 neighbours also roofed - i.e. not an edge or an awning.
/// With destructibleFloor the upper floor must also be destructible (armor below 255).
bool findBuildingPair(SavedBattleGame *save, Tile *&below, Tile *&above, bool destructibleFloor)
{
	below = above = nullptr;
	int bestScore = -1;
	for (int i = 0; i < save->getMapSizeXYZ(); ++i)
	{
		Tile *t = save->getTile(i);
		Position p = t->getPosition();
		if (p.z != 0 || p.x < 1 || p.y < 1 || p.x >= save->getMapSizeX() - 1 || p.y >= save->getMapSizeY() - 1) continue;
		if (!t->getMapData(O_FLOOR) || t->getFlammability() == 255 || !t->getFuel()) continue;
		if (!t->getMapData(O_OBJECT) && !t->getMapData(O_WESTWALL) && !t->getMapData(O_NORTHWALL)) continue;
		Tile *u = save->getTile(p + Position(0, 0, 1));
		if (!u || !u->getMapData(O_FLOOR) || u->getFlammability() == 255 || !u->getFuel() || u->getFire()) continue;
		// the burn-out destroys the floor only if the floor itself burns (a burning wall on it is not enough)
		if (destructibleFloor && (u->getMapData(O_FLOOR)->getArmor() == 255 || u->getMapData(O_FLOOR)->getFlammable() == 255 || !u->getMapData(O_FLOOR)->getFuel())) continue;
		int roofed = 0;
		for (int dir = 0; dir <= 6; dir += 2)
		{
			Position v;
			Pathfinding::directionToVector(dir, &v);
			Tile *n = save->getTile(p + v + Position(0, 0, 1));
			if (n && n->getMapData(O_FLOOR)) ++roofed;
		}
		if (roofed < 3) continue;
		int score = roofed * 10 + (t->getMapData(O_OBJECT) ? 1 : 0);
		if (score > bestScore) { bestScore = score; below = t; above = u; }
	}
	return below != nullptr;
}

void testSpreadUpBuilding(SavedBattleGame *save)
{
	Tile *below, *above;
	if (!findBuildingPair(save, below, above, false))
	{
		report("spread_up_building", false, "no suitable two-storey building on this map");
		return;
	}
	// one round of fire per trial, upper floor reset each time: measure how often fire climbs
	const int trials = 200, smoke = 12;
	int caught = 0;
	for (int i = 0; i < trials; ++i)
	{
		above->setFire(0);
		above->setSmoke(0);
		below->setFire(20);
		below->setSmoke(smoke);
		save->prepareNewTurn();
		if (above->getFire() > 0) ++caught;
	}
	// Tile::ignite: chance = power - flammability/10 + 15 (%), power = smoke / divisor
	int expected = 0;
	if (Mod::FIRE_SPREAD_UP_DIVISOR > 0)
	{
		expected = std::max(0, std::min(100, smoke / Mod::FIRE_SPREAD_UP_DIVISOR + Mod::FIRE_SPREAD_UP_BONUS - above->getFlammability() / 10 + 15));
	}
	const int measured = caught * 100 / trials;
	std::ostringstream d;
	d << "inside building at " << str(below->getPosition()) << " (floor flam " << below->getFlammability()
	  << ", fuel " << below->getFuel() << " -> a fire here burns ~" << below->getFuel() + 1 << " rounds"
	  << "), upper floor flam " << above->getFlammability() << " fuel " << above->getFuel()
	  << ", fireSpreadUpDivisor " << Mod::FIRE_SPREAD_UP_DIVISOR << ", fireSpreadUpBonus " << Mod::FIRE_SPREAD_UP_BONUS
	  << ": climbed in " << caught << "/" << trials << " rounds = " << measured << "% per round (formula " << expected << "%)";
	// a tile burns fuel + 1 rounds and tries to spread on each round it is still burning afterwards
	const int attempts = std::max(1, below->getFuel());
	double never = 1.0;
	for (int i = 0; i < attempts; ++i) never *= 1.0 - caught / (double)trials;
	d << "; over the " << attempts << " spread rounds of a fire here: ~" << (int)std::lround(100.0 * (1.0 - never)) << "% chance to climb";
	bool pass = Mod::FIRE_SPREAD_UP_DIVISOR > 0 ? std::abs(measured - expected) <= 7 && caught > 0 : caught == 0;
	report("spread_up_building", pass, d.str());
	below->setFire(0); below->setSmoke(0);
	above->setFire(0); above->setSmoke(0);
}

void testLargeUnitHitOnce(SavedBattleGame *save)
{
	const std::string name = "fire_2x2_hit_once_per_round";
	Position c;
	if (!findOpenArea(save, 4, 4, c)) { report(name, false, "no open area"); return; }
	Position p = c + Position(1, 1, 0);
	BattleUnit *u = spawn(save, "STR_CYBERDISC_TERRORIST", FACTION_HOSTILE, p);
	const int smoke = 10;
	burn(save, p, 5, smoke);                    // two of its four tiles burn
	burn(save, p + Position(1, 0, 0), 5, smoke);
	int hp = u->getHealth();
	save->prepareNewTurn();
	int loss = hp - u->getHealth();
	int perHit = (int)std::lround(smoke * u->getArmor()->getDamageModifier(DT_IN));
	std::ostringstream d;
	d << "2 of 4 tiles burning (smoke " << smoke << "), health " << hp << "->" << u->getHealth()
	  << ", one hit = " << perHit << ", lost " << loss;
	report(name, loss > 0 && loss <= perHit, d.str());
	retire(save, u);
	extinguish(save, c, 4, 4);
}

void testBurnLengthByArmor(SavedBattleGame *save)
{
	const std::string name = "burn_length_by_armor";
	Position c;
	if (!findOpenArea(save, 5, 3, c)) { report(name, false, "no open area"); return; }
	std::ostringstream d;
	double lastMean = -1;
	bool increasing = true;
	int slot = 0;
	// armor fire modifiers 0.7, 1.0, 1.7
	for (std::string t : { "STR_SNAKEMAN_SOLDIER", "STR_SECTOID_SOLDIER", "STR_REAPER_TERRORIST" })
	{
		BattleUnit *u = spawn(save, t, FACTION_HOSTILE, c + Position(slot * 2, 1, 0));
		++slot;
		const int trials = 400;
		long total = 0;
		int shortest = 999, longest = 0;
		for (int i = 0; i < trials; ++i)
		{
			int b = u->rollFireBurnTime();
			total += b;
			shortest = std::min(shortest, b);
			longest = std::max(longest, b);
		}
		double mean = total / (double)trials;
		d << t << " (modifier " << u->getArmor()->getDamageModifier(DT_IN) << "): mean " << (int)std::lround(mean * 10) / 10.0
		  << " turns, range " << shortest << "-" << longest << "; ";
		increasing = increasing && mean > lastMean && shortest >= Mod::FIRE_MIN_BURN_TURNS;
		lastMean = mean;
		retire(save, u);
	}
	report(name, increasing, d.str());
	extinguish(save, c, 5, 3);
}

void testSaveRoundTrip(SavedBattleGame *save)
{
	const std::string name = "save_roundtrip_keeps_fire";
	Game *game = save->getBattleState()->getGame();
	Position c;
	if (!findOpenArea(save, 3, 3, c)) { report(name, false, "no open area"); return; }
	Position firePos = c + Position(0, 1, 0), unitPos = c + Position(2, 1, 0);
	burn(save, firePos, 4, 9);
	BattleUnit *u = spawn(save, "STR_SECTOID_SOLDIER", FACTION_HOSTILE, unitPos);
	u->setFire(3);
	const std::string file = "firetest_roundtrip.sav";
	game->getSavedGame()->save(file, game->getMod());
	SavedGame *copy = new SavedGame();
	copy->load(file, game->getMod(), game->getLanguage());
	SavedBattleGame *b = copy->getSavedBattle();
	std::ostringstream d;
	bool pass = false;
	if (b)
	{
		Tile *t = b->getTile(firePos);
		BattleUnit *cu = nullptr;
		for (auto *x : *b->getUnits()) if (x->getId() == u->getId()) cu = x;
		d << "tile fire/smoke 4/9 -> " << (t ? t->getFire() : -1) << "/" << (t ? t->getSmoke() : -1)
		  << ", unit burn 3 -> " << (cu ? cu->getFire() : -1);
		pass = t && t->getFire() == 4 && t->getSmoke() == 9 && cu && cu->getFire() == 3;
	}
	else
	{
		d << "loaded save has no battle";
	}
	d << "; fire-improvements adds no saved fields, so stock OXCE saves load the same way";
	// deliberately not deleted: ~SavedBattleGame unloads the terrain data the live battle shares
	(void)copy;
	report(name, pass, d.str());
	retire(save, u);
	extinguish(save, c, 3, 3);
}

void testBarnFloorCollapses(SavedBattleGame *save)
{
	const std::string name = "barn_floor_collapses";
	Tile *below, *above;
	if (!findBuildingPair(save, below, above, true))
	{
		report(name, false, "no two-storey building with a destructible upper floor");
		return;
	}
	std::ostringstream d;
	d << "below " << str(below->getPosition()) << ", upper floor fuel " << above->getFuel();
	const MapData *floorBefore = above->getMapData(O_FLOOR);
	// feed the ground-floor fire until the floor above catches
	int rounds = 0;
	while (rounds < 30 && above->getFire() == 0)
	{
		if (Mod::FIRE_SPREAD_UP_DIVISOR <= 0 && rounds == 5)
		{
			// stock fire never climbs: light the upper floor by hand to check the collapse itself
			above->setFire(above->getFuel() + 1);
			above->setSmoke(10);
			d << ", lit upper floor by hand (no upward spread)";
			break;
		}
		below->setFire(20);
		below->setSmoke(12);
		save->prepareNewTurn();
		++rounds;
	}
	if (above->getFire() == 0)
	{
		d << ", upper floor never caught fire in " << rounds << " rounds";
		report(name, false, d.str());
		return;
	}
	d << ", upper floor caught after " << rounds << " rounds";
	// let both fires burn out
	below->setFire(0);
	below->setSmoke(0);
	int burnRounds = 0;
	while (burnRounds < 15 && above->getFire() > 0)
	{
		save->prepareNewTurn();
		++burnRounds;
	}
	bool collapsed = above->getMapData(O_FLOOR) != floorBefore; // gone, or replaced by its destroyed version
	d << ", burned " << burnRounds << " rounds, upper floor " << (collapsed ? "destroyed" : "still there");
	report(name, collapsed, d.str());
}

/// Share of AI modes (patrol, ambush, combat, escape) over many fresh decisions.
struct ModeShare { int counts[4] = { 0, 0, 0, 0 }; int total = 0; int pct(int m) const { return total ? counts[m] * 100 / total : 0; } };

ModeShare decideModes(SavedBattleGame *save, const std::string &type, bool burning, Position pos, BattleUnit *target)
{
	ModeShare share;
	BattleUnit *u = spawn(save, type, FACTION_HOSTILE, pos);
	save->createItemForUnit(save->getMod()->getItem("STR_PLASMA_PISTOL", true), u);
	save->createItemForUnit(save->getMod()->getItem("STR_PLASMA_PISTOL_CLIP", true), u);
	for (int i = 0; i < 150; ++i)
	{
		u->setTimeUnits(u->getBaseStats()->tu);
		u->setFire(burning ? 3 : 0);
		target->setTurnsSinceSpottedByFaction(FACTION_HOSTILE, 0);
		BattleAction action;
		action.actor = u;
		action.number = 0;
		int mode = u->getAIModule()->testDecideMode(&action);
		if (mode >= 0 && mode < 4) { share.counts[mode]++; share.total++; }
	}
	u->setFire(0);
	retire(save, u);
	return share;
}

void testFireReactions(SavedBattleGame *save)
{
	const std::string name = "fire_reaction_modes";
	Position c;
	if (!findOpenArea(save, 9, 11, c)) { report(name, false, "no open area"); return; }
	BattleUnit *target = nullptr;
	for (auto *u : *save->getUnits())
		if (u->getFaction() == FACTION_PLAYER && !u->isOut() && u->getArmor()->getSize() == 1) { target = u; break; }
	if (!target) { report(name, false, "no soldier"); return; }
	Position oldTargetPos = target->getPosition();
	save->setUnitPosition(target, c + Position(4, 9, 0));
	Position alienPos = c + Position(4, 2, 0);
	const Mod *mod = save->getMod();
	auto reactionOf = [&](const std::string &t) { return mod->getUnit(t, true)->getFireReaction(); };
	std::ostringstream d;
	bool pass = true;
	// mode indexes: 0 patrol, 1 ambush, 2 combat, 3 escape
	for (std::string t : { "STR_SECTOID_SOLDIER", "STR_SNAKEMAN_SOLDIER", "STR_MUTON_SOLDIER", "STR_FLOATER_SOLDIER", "STR_CHRYSSALID_TERRORIST", "STR_REAPER_TERRORIST" })
	{
		ModeShare calm = decideModes(save, t, false, alienPos, target);
		ModeShare hot = decideModes(save, t, true, alienPos, target);
		int r = reactionOf(t);
		const char *rn = r == FIRE_REACTION_FLEE ? "flee" : r == FIRE_REACTION_CHARGE ? "charge" : "normal";
		d << t << " (" << rn << "): escape " << calm.pct(3) << "% -> " << hot.pct(3) << "% when burning, combat "
		  << calm.pct(2) << "% -> " << hot.pct(2) << "%; ";
		if (r == FIRE_REACTION_FLEE) pass = pass && hot.pct(3) >= 50 && hot.pct(3) > calm.pct(3) + 20;
		if (r == FIRE_REACTION_CHARGE) pass = pass && hot.pct(3) == 0 && hot.counts[1] == 0 && hot.pct(2) >= 60;
	}
	report(name, pass, d.str());
	save->setUnitPosition(target, oldTargetPos);
	extinguish(save, c, 9, 11);
}

/// An incendiary grenade lands in a crop field (crops left standing). Every tile in its blast circle takes
/// incendiary damage through TileEngine::hitTile, the same call an explosion makes; then rounds pass.
/// Reports how long the blast area stays lit (fire = light radius 9 at night) and how the fire grows.
void testIncendiaryFlare(SavedBattleGame *save)
{
	const std::string name = "incendiary_flare_and_spread";
	const int radius = 3;
	Position c;
	if (!findOpenArea(save, 2 * radius + 1, 2 * radius + 1, c, false)) { report(name, false, "no field"); return; }
	Position centre = c + Position(radius, radius, 0);
	for (int i = 0; i < save->getMapSizeX() * save->getMapSizeY() * save->getMapSizeZ(); ++i)
	{
		save->getTile(i)->setFire(0); // earlier tests may have left fires elsewhere on the map
		save->getTile(i)->setSmoke(0);
	}
	int crops = 0, fuelSum = 0;
	for (int dy = -radius - 3; dy <= radius + 3; ++dy)
		for (int dx = -radius - 3; dx <= radius + 3; ++dx)
		{
			Tile *t = save->getTile(centre + Position(dx, dy, 0));
			if (!t) continue;
			if (t->getMapData(O_OBJECT)) ++crops;
			fuelSum += t->getFuel();
		}
	const RuleDamageType *dt = save->getMod()->getDamageType(DT_IN);
	std::vector<Tile*> blast;
	for (int dy = -radius; dy <= radius; ++dy)
		for (int dx = -radius; dx <= radius; ++dx)
			if (dx * dx + dy * dy <= radius * radius)
			{
				Tile *t = save->getTile(centre + Position(dx, dy, 0));
				if (t) { save->getTileEngine()->hitTile(t, 60, dt); blast.push_back(t); }
			}
	auto countBurning = [&](int &blastLit, int &outside)
	{
		blastLit = 0; outside = 0;
		for (int i = 0; i < save->getMapSizeX() * save->getMapSizeY() * save->getMapSizeZ(); ++i)
		{
			Tile *t = save->getTile(i);
			if (!t->getFire()) continue;
			if (std::find(blast.begin(), blast.end(), t) != blast.end()) ++blastLit; else ++outside;
		}
	};
	std::ostringstream d;
	d << "fireBurnTimePercent " << Mod::FIRE_BURN_TIME_PERCENT << ", fireIncendiaryMinTurns " << Mod::FIRE_INCENDIARY_MIN_TURNS
	  << ", fireSpreadBonus " << Mod::FIRE_SPREAD_BONUS << "; field around blast: " << crops << "/169 tiles with crops or objects, mean fuel "
	  << fuelSum / 169.0 << "; burning tiles (blast area of " << blast.size() << " + spread outside) by round:";
	int litRounds = 0, minBlastLit = 1000;
	for (int round = 0; round < 10; ++round)
	{
		int b, o;
		countBurning(b, o);
		d << " " << b << "+" << o;
		if (b == 0 && o == 0) break;
		if (b * 2 >= (int)blast.size()) ++litRounds; // at least half the blast circle still burning
		if (round < Mod::FIRE_INCENDIARY_MIN_TURNS) minBlastLit = std::min(minBlastLit, b);
		save->prepareNewTurn();
	}
	d << "; half or more of the blast area lit for " << litRounds << " rounds (round 0 = the turn it was thrown)";
	bool pass = true;
	if (Mod::FIRE_INCENDIARY_MIN_TURNS > 0)
	{
		// every blast tile keeps burning for the minimum time (a few may lose their floor to the fire early)
		pass = minBlastLit * 10 >= (int)blast.size() * 9;
		d << "; within the first " << Mod::FIRE_INCENDIARY_MIN_TURNS << " rounds at least " << minBlastLit << "/" << blast.size() << " blast tiles burning";
	}
	report(name, pass, d.str());
	// put out everything this started
	for (int i = 0; i < save->getMapSizeX() * save->getMapSizeY() * save->getMapSizeZ(); ++i)
	{
		save->getTile(i)->setFire(0);
		save->getTile(i)->setSmoke(0);
	}
	runner.usedTiles.clear();
}

// ---------------------------------------------------------------- spread study (-fireSpread <terrain>)

/// Share of the tiles in a (2r+1)^2 square that hold a burnable object (crops, trees, bushes, furniture).
double vegetation(SavedBattleGame *save, Position centre, int r)
{
	int n = 0, veg = 0;
	for (int dy = -r; dy <= r; ++dy)
		for (int dx = -r; dx <= r; ++dx)
		{
			Tile *t = save->getTile(centre + Position(dx, dy, 0));
			if (!t) continue;
			++n;
			MapData *o = t->getMapData(O_OBJECT);
			if (o && o->getFuel() > 0 && o->getFlammable() < 255) ++veg;
		}
	return n ? double(veg) / n : 0.0;
}

/// Throw incendiary grenades (blast radius 3, every tile through TileEngine::hitTile) at random spots of the map,
/// let the fire run its course and measure it. The map is restored to its original state between throws.
/// Spots are grouped by how much burnable vegetation surrounds them (7x7 square).
void runSpreadStudy(SavedBattleGame *save)
{
	const int radius = 3, maxRounds = 40, perGroup = 12;
	const int tiles = save->getMapSizeX() * save->getMapSizeY() * save->getMapSizeZ();
	for (auto *u : *save->getUnits()) if (!u->isOut() && u->getTile()) retire(save, u);
	// snapshot the terrain
	std::vector<std::array<std::pair<int, int>, O_MAX>> snap(tiles);
	for (int i = 0; i < tiles; ++i)
		for (int part = O_FLOOR; part < O_MAX; ++part)
			save->getTile(i)->getMapData(&snap[i][part].first, &snap[i][part].second, (TilePart)part);
	auto restore = [&]()
	{
		auto *sets = save->getMapDataSets();
		for (int i = 0; i < tiles; ++i)
		{
			Tile *t = save->getTile(i);
			for (int part = O_FLOOR; part < O_MAX; ++part)
			{
				int id = snap[i][part].first, set = snap[i][part].second;
				t->setMapData(id != -1 && set != -1 ? sets->at(set)->getObject(id) : nullptr, id, set, (TilePart)part);
			}
			t->setFire(0);
			t->setSmoke(0);
		}
	};
	// candidate spots, by group
	const char *groupName[3] = { "dense (40%+ of the 7x7 around the throw has crops/trees)", "patchy (10-40%)", "open (under 10%)" };
	std::vector<Position> spots[3];
	for (int y = radius; y < save->getMapSizeY() - radius; ++y)
		for (int x = radius; x < save->getMapSizeX() - radius; ++x)
		{
			Position p(x, y, 0);
			Tile *t = save->getTile(p);
			if (!t->getMapData(O_FLOOR) || t->getTerrainLevel() != 0) continue;
			double v = vegetation(save, p, radius);
			spots[v >= 0.4 ? 0 : v >= 0.1 ? 1 : 2].push_back(p);
		}
	const RuleDamageType *dt = save->getMod()->getDamageType(DT_IN);
	std::ostringstream all;
	all << "terrain " << runner.spreadTerrain << ", map " << save->getMapSizeX() << "x" << save->getMapSizeY()
	    << ", fireBurnTimePercent " << Mod::FIRE_BURN_TIME_PERCENT << ", fireIncendiaryMinTurns " << Mod::FIRE_INCENDIARY_MIN_TURNS
	    << ", fireSpreadBonus " << Mod::FIRE_SPREAD_BONUS << ", fireSpreadUpDivisor " << Mod::FIRE_SPREAD_UP_DIVISOR << ", fireBurnsWalls " << Mod::FIRE_BURNS_WALLS;
	report("spread_study_config", true, all.str());
	for (int g = 0; g < 3; ++g)
	{
		if (spots[g].empty()) { report(std::string("spread_") + runner.spreadTerrain + "_" + std::to_string(g), true, std::string(groupName[g]) + ": no spots on this map"); continue; }
		int n = std::min<int>(perGroup, spots[g].size());
		double sumRounds = 0, sumPeak = 0, sumBurnt = 0, sumReach = 0, sumLit = 0, sumAt[3] = { 0, 0, 0 };
		const int checkpoints[3] = { 5, 10, 20 };
		int maxRoundsSeen = 0, maxPeak = 0, maxBurnt = 0, maxReach = 0, neverOut = 0;
		std::vector<int> picked;
		for (int k = 0; k < n; ++k)
		{
			Position centre = spots[g][RNG::generate(0, (int)spots[g].size() - 1)];
			restore();
			std::set<int> blast, burnt;
			for (int dy = -radius; dy <= radius; ++dy)
				for (int dx = -radius; dx <= radius; ++dx)
					if (dx * dx + dy * dy <= radius * radius)
					{
						Tile *t = save->getTile(centre + Position(dx, dy, 0));
						if (!t) continue;
						save->getTileEngine()->hitTile(t, 60, dt);
						blast.insert(save->getTileIndex(t->getPosition()));
					}
			int rounds = 0, peak = 0, lit = 0, reach = 0;
			bool out = false;
			for (; rounds < maxRounds; ++rounds)
			{
				int burning = 0, blastBurning = 0;
				for (int i = 0; i < tiles; ++i)
				{
					Tile *t = save->getTile(i);
					if (!t->getFire()) continue;
					++burning;
					if (blast.count(i)) ++blastBurning;
					burnt.insert(i);
					reach = std::max(reach, (int)std::lround(std::sqrt((double)Position::distance2dSq(t->getPosition(), centre))));
				}
				for (int c = 0; c < 3; ++c) if (rounds == checkpoints[c]) sumAt[c] += burnt.size();
				if (burning == 0) { out = true; for (int c = 0; c < 3; ++c) if (rounds < checkpoints[c]) sumAt[c] += burnt.size(); break; }
				peak = std::max(peak, burning);
				if (blastBurning * 2 >= (int)blast.size()) ++lit;
				save->prepareNewTurn();
			}
			if (!out) ++neverOut;
			sumRounds += rounds; sumPeak += peak; sumBurnt += burnt.size(); sumReach += reach; sumLit += lit;
			maxRoundsSeen = std::max(maxRoundsSeen, rounds); maxPeak = std::max(maxPeak, peak);
			maxBurnt = std::max<int>(maxBurnt, burnt.size()); maxReach = std::max(maxReach, reach);
		}
		std::ostringstream d;
		d.setf(std::ios::fixed); d.precision(1);
		d << groupName[g] << ", " << n << " throws (of " << spots[g].size() << " spots): blast area lit " << sumLit / n
		  << " rounds; fire out after " << sumRounds / n << " rounds (max " << maxRoundsSeen << (neverOut ? ", " + std::to_string(neverOut) + " still burning at round 40" : std::string()) << ")"
		  << "; peak burning tiles " << sumPeak / n << " (max " << maxPeak << ")"
		  << "; tiles burnt by round 5/10/20: " << sumAt[0] / n << " / " << sumAt[1] / n << " / " << sumAt[2] / n
		  << "; tiles burnt in total " << sumBurnt / n << " (max " << maxBurnt << ", blast itself ~29)"
		  << "; reached " << sumReach / n << " tiles from the throw (max " << maxReach << ")";
		report(std::string("spread_") + runner.spreadTerrain + "_" + (g == 0 ? "dense" : g == 1 ? "patchy" : "open"), true, d.str());
		runner.out.flush();
	}
	restore();
}


/// The real incendiary grenade blast (item damage type, power and blast radius through TileEngine::explode):
/// how far the flames reach on open ground.
// ---------------------------------------------------------------- building support scan (-fireSupport <terrain>)
// Groundwork for building collapse: which parts of an UNDAMAGED map the engine's collapse rule
// (TileEngine::supportMap) would leave hanging, for each span limit. UFO and craft parts hold themselves.
// A span is only usable where intact maps have 0 hanging tiles (the engine keeps any that do hang up anyway).

bool hasParts(Tile *t)
{
	if (!t) return false;
	for (int p = O_FLOOR; p < O_MAX; ++p) if (t->getMapData((TilePart)p)) return true;
	return false;
}

int armourOf(Tile *t)
{
	int a = 0;
	for (int p = O_FLOOR; p < O_MAX; ++p) if (t->getMapData((TilePart)p)) a = std::max(a, t->getMapData((TilePart)p)->getArmor());
	return a;
}

std::string partName(MapData *m)
{
	if (!m) return "-";
	MapDataSet *set = m->getDataset();
	int i = 0;
	for (; i < (int)set->getSize(); ++i) if (set->getObject(i) == m) break;
	return set->getName() + "#" + std::to_string(i);
}

void runSupportScan(SavedBattleGame *save)
{
	const int X = save->getMapSizeX(), Y = save->getMapSizeY(), Z = save->getMapSizeZ();
	TileEngine *te = save->getTileEngine();
	const std::vector<char> vehicle = te->vehicleTiles(), none;
	auto supportMap = [&](int span, bool vehicles) { return te->supportMap(span, vehicles ? vehicle : none); };
	int upper = 0;
	for (int z = 1; z < Z; ++z) for (int y = 0; y < Y; ++y) for (int x = 0; x < X; ++x) if (hasParts(save->getTile(Position(x, y, z)))) ++upper;
	const std::string name = "support_" + runner.supportTerrain + (runner.ufoType == "none" ? "" : "_" + runner.ufoType);
	std::ostringstream d;
	d << "map " << X << "x" << Y << "x" << Z << ", " << upper << " tiles with parts above ground; unsupported by span (UFO and craft parts hold themselves):";
	const int spans[] = { 0, 1, 2, 3, 4, 5, 6, 8, 10, 15, 1000 };
	int minSpan = -1;
	for (int span : spans)
	{
		std::vector<char> sup = supportMap(span, true);
		int bad = 0;
		for (int i = X * Y; i < X * Y * Z; ++i) if (!sup[i] && hasParts(save->getTile(i))) ++bad;
		d << " " << (span == 1000 ? std::string("inf") : std::to_string(span)) << ":" << bad;
		if (bad == 0 && minSpan < 0) minSpan = span;
	}
	{
		std::vector<char> sup = supportMap(1000, false);
		int bad = 0;
		for (int i = X * Y; i < X * Y * Z; ++i) if (!sup[i] && hasParts(save->getTile(i))) ++bad;
		d << "; without UFO/craft exemption, span inf: " << bad;
	}
	d << "; smallest clean span " << (minSpan < 0 ? std::string("none") : minSpan == 1000 ? std::string("inf") : std::to_string(minSpan));
	// what is still hanging at span 6 (or at inf if that is clean but 6 is not): samples
	for (int span : { 6, 1000 })
	{
		std::vector<char> sup = supportMap(span, true);
		std::map<std::string, int> kinds;
		std::vector<std::string> samples;
		for (int i = X * Y; i < X * Y * Z; ++i)
		{
			Tile *t = save->getTile(i);
			if (sup[i] || !hasParts(t)) continue;
			std::string k = partName(t->getMapData(O_FLOOR)) + "/" + partName(t->getMapData(O_WESTWALL)) + "/" + partName(t->getMapData(O_NORTHWALL)) + "/" + partName(t->getMapData(O_OBJECT));
			if (kinds[k]++ == 0 && samples.size() < 8)
			{
				Tile *b = save->getBelowTile(t);
				std::string below = partName(b->getMapData(O_FLOOR)) + "/" + partName(b->getMapData(O_WESTWALL)) + "/" + partName(b->getMapData(O_NORTHWALL)) + "/" + partName(b->getMapData(O_OBJECT));
				samples.push_back(str(t->getPosition()) + " " + k + " (armour " + std::to_string(armourOf(t)) + ", below " + below + ")");
			}
		}
		if (samples.empty()) continue;
		d << "; hanging at span " << (span == 1000 ? std::string("inf") : std::to_string(span)) << " (floor/west/north/object), e.g.:";
		for (auto &s : samples) d << " " << s << ";";
	}
	if (getenv("SUPPORT_DUMP"))
	{
		std::vector<char> sup = supportMap(1000, true);
		for (int i = X * Y; i < X * Y * Z; ++i)
		{
			Tile *t = save->getTile(i);
			if (sup[i] || !hasParts(t)) continue;
			Position c = t->getPosition();
			for (int z = 0; z <= c.z; ++z)
			{
				runner.out << "{\"dump_z\":" << z << "}" << std::endl;
				for (int y = c.y - 3; y <= c.y + 3; ++y)
				{
					std::string row;
					for (int x = c.x - 3; x <= c.x + 3; ++x)
					{
						Tile *u = (x < 0 || y < 0 || x >= X || y >= Y) ? nullptr : save->getTile(Position(x, y, z));
						std::string cell = u ? partName(u->getMapData(O_FLOOR)) + "/" + partName(u->getMapData(O_WESTWALL)) + "/" + partName(u->getMapData(O_NORTHWALL)) + "/" + partName(u->getMapData(O_OBJECT)) : "out";
						if (u && z == c.z) cell += sup[u->getPosition().z * X * Y + u->getPosition().y * X + u->getPosition().x] ? "+" : "!";
						row += cell + std::string(28 - std::min<size_t>(27, cell.size()), ' ');
					}
					runner.out << "\"" << row << "\"" << std::endl;
				}
			}
			break;
		}
	}
	report(name, minSpan >= 0, d.str());
	runner.out << "{\"support\":{\"terrain\":\"" << runner.supportTerrain << "\",\"ufo\":\"" << runner.ufoType << "\",\"seed\":" << (runner.seed ? runner.seed : SEED)
		<< ",\"minSpan\":" << minSpan << "}}" << std::endl;
}

// ---------------------------------------------------------------- building collapse (-fireCollapse 1)

// An upper floor tile of a building (not a UFO, nobody on it, walkable, with a free walkable tile under it),
// at least `away` tiles from `avoid`.
bool findUpperFloor(SavedBattleGame *save, Position &pos, Position avoid, int away)
{
	const int X = save->getMapSizeX(), Y = save->getMapSizeY(), m = Mod::BUILDING_COLLAPSE_SPAN + 2;
	for (int y = m; y < Y - m; ++y)
		for (int x = m; x < X - m; ++x)
		{
			Position p(x, y, 1);
			if (Position::distance2d(p, avoid) < away) continue;
			Tile *t = save->getTile(p), *b = save->getTile(Position(x, y, 0));
			MapData *f = t->getMapData(O_FLOOR);
			if (!f || f->getDataset()->getName() != "URBAN" || f->getArmor() >= 255 || t->getMapData(O_OBJECT) || t->getUnit()) continue;
			if (!b->getMapData(O_FLOOR) || b->getMapData(O_OBJECT) || b->getUnit()) continue;
			if (!save->getTile(Position(x, y, 2)) || !save->getTile(Position(x, y, 2))->hasNoFloor(save)) continue; // room to stand
			pos = p;
			return true;
		}
	return false;
}

std::string loftTop(MapData *m)
{
	if (!m) return "-";
	std::string r;
	for (int l = 0; l < 12; ++l) r += m->getLoftID(l) ? '#' : '.';
	return r;
}

// Trees and lamp posts: an object on the upper level standing on an object below (trunk / post). Destroy the
// trunk (it turns into its wreck, e.g. a stump) and the crown or lamp head must come down.
void testCollapseTrunk(SavedBattleGame *save, const std::string &label)
{
	const int X = save->getMapSizeX(), Y = save->getMapSizeY();
	const std::vector<char> vehicle = save->getTileEngine()->vehicleTiles();
	for (int y = 1; y < Y - 1; ++y)
		for (int x = 1; x < X - 1; ++x)
		{
			Tile *top = save->getTile(Position(x, y, 1)), *base = save->getTile(Position(x, y, 0));
			MapData *head = top->getMapData(O_OBJECT), *trunk = base->getMapData(O_OBJECT);
			if (!head || top->getMapData(O_FLOOR) || !trunk || trunk->getArmor() >= 255 || trunk->getLoftID(11) == 0 || vehicle[base->getPosition().z * X * Y + y * X + x]) continue;
			if (std::find(runner.trunksDone.begin(), runner.trunksDone.end(), label) != runner.trunksDone.end()) return;
			// the crown/head pieces around it on the upper level that hang off this trunk
			std::vector<Position> crown;
			for (int dy = -2; dy <= 2; ++dy)
				for (int dx = -2; dx <= 2; ++dx)
				{
					Tile *c = save->getTile(Position(x + dx, y + dy, 1));
					if (c && c->getMapData(O_OBJECT) && !c->getMapData(O_FLOOR)) crown.push_back(c->getPosition());
				}
			std::ostringstream d;
			d << "trunk " << partName(trunk) << " loft " << loftTop(trunk) << " at " << str(base->getPosition()) << ", head " << partName(head) << "; trunk dies into ";
			MapData *dead = trunk->getDieMCD() ? trunk->getDataset()->getObject(trunk->getDieMCD()) : nullptr;
			d << partName(dead) << " loft " << loftTop(dead);
			base->destroy(O_OBJECT, save->getObjectiveType());
			const int fell = save->getTileEngine()->collapseUnsupported();
			int left = 0;
			for (auto &c : crown) if (save->getTile(c)->getMapData(O_OBJECT)) ++left;
			d << "; " << fell << " tiles fell, " << left << " of " << crown.size() << " upper-level objects within 2 tiles still up, head " << (top->getMapData(O_OBJECT) ? "still up" : "gone");
			const bool pass = Mod::BUILDING_COLLAPSE ? !top->getMapData(O_OBJECT) : top->getMapData(O_OBJECT) != nullptr;
			report("collapse_trunk_" + label, pass, d.str());
			runner.trunksDone.push_back(label);
			return;
		}
	report("collapse_trunk_" + label, false, "no object standing on an object on this map");
}

/// UFO_Interior_Breach: a high explosive pack opens interior walls and doors but not the hull; heavy lasers
/// damage terrain like heavy plasma. With the stock rules the pack leaves both standing.
void runBreachTests(SavedBattleGame *save)
{
	const Mod *mod = save->getMod();
	TileEngine *te = save->getTileEngine();
	const RuleItem *bomb = mod->getItem("STR_HIGH_EXPLOSIVE", true);
	const bool modded = bomb->getDamageType()->ToTile > 0.55f;
	struct Wall { Tile *tile; TilePart part; int armour; };
	auto walls = [&](std::initializer_list<const char*> sets, int minArmour)
	{
		std::vector<Wall> out;
		for (int i = 0; i < save->getMapSizeXYZ(); ++i)
			for (TilePart part : { O_WESTWALL, O_NORTHWALL })
			{
				MapData *m = save->getTile(i)->getMapData(part);
				if (!m || m->getArmor() < minArmour) continue;
				for (const char *set : sets)
					if (m->getDataset()->getName() == set) out.push_back({ save->getTile(i), part, m->getArmor() });
			}
		return out;
	};
	auto blowUp = [&](const std::string &name, const Wall &w, bool wantGone, const std::string &what)
	{
		MapData *before = w.tile->getMapData(w.part);
		const std::string id = partName(before);
		te->explode(BattleActionAttack{ }, w.tile->getPosition().toVoxel() + Position(8, 8, 2), bomb->getPower(), bomb->getDamageType(), bomb->getExplosionRadius(BattleActionAttack{ }));
		const bool gone = w.tile->getMapData(w.part) != before;
		std::ostringstream d;
		d << "high explosive power " << bomb->getPower() << " x ToTile " << bomb->getDamageType()->ToTile << " = " << int(bomb->getPower() * bomb->getDamageType()->ToTile)
		  << " on " << what << " " << id << " (armour " << w.armour << ") at " << str(w.tile->getPosition()) << ": " << (gone ? "destroyed" : "still standing");
		report(name, gone == wantGone, d.str());
	};

	auto interior = walls({ "U_WALL02", "U_OPER2" }, 80);
	auto hull = walls({ "U_EXT02" }, 100);
	if (interior.empty() || hull.empty())
	{
		report("breach_he_interior", false, "no interior wall of armour 80+ or hull wall on this map (" + runner.ufoType + ")");
		return;
	}
	blowUp("breach_he_interior", interior.front(), modded, "interior wall");
	blowUp("breach_he_hull", hull.back(), false, "hull wall");

	// heavy laser vs heavy plasma against an armour 80 wall
	const RuleItem *laser = mod->getItem("STR_HEAVY_LASER", true), *plasma = mod->getItem("STR_HEAVY_PLASMA_CLIP", true);
	auto odds = [](const RuleItem *item)
	{
		const RuleDamageType *t = item->getDamageType();
		int hits = 0, best = 0;
		for (int i = 0; i < 20000; ++i)
		{
			int dmg = t->getTileFinalDamage(t->getRandomDamageForTile(item->getPower(), t->getRandomDamage(item->getPower())));
			best = std::max(best, dmg);
			if (dmg >= 80) ++hits;
		}
		return std::make_pair(hits / 200.0, best);
	};
	auto l = odds(laser), pl = odds(plasma);
	std::ostringstream d;
	d << "chance a shot breaks an armour 80 wall: heavy laser (power " << laser->getPower() << ", ToTile " << laser->getDamageType()->ToTile << ", max " << l.second << ") "
	  << l.first << "%, heavy plasma (power " << plasma->getPower() << ", ToTile " << plasma->getDamageType()->ToTile << ", max " << pl.second << ") " << pl.first << "%";
	d << "; hull (100) breakable by plasma: " << (pl.second >= 100 ? "yes" : "no") << ", by laser: " << (l.second >= 100 ? "yes" : "no")
	  << "; heavy laser accuracy/TUs snap " << laser->getAccuracySnap() << "/" << laser->getCostSnap().Time << ", auto " << laser->getAccuracyAuto() << "/"
	  << laser->getCostAuto().Time << ", aimed " << laser->getAccuracyAimed() << "/" << laser->getCostAimed().Time;
	report("breach_heavy_weapons", modded ? l.first >= 10 && pl.first >= 2 * l.first && pl.second < 100 && l.second < 100 : l.first < pl.first, d.str());
}

/// TFTD_Terror_Sites: the floors of the cargo ship and the cruise ship (two parts each) break open
/// where there is somewhere safe to fall (tools/tftd_import.py, open_ship_floors).
void runDeckTests(SavedBattleGame *save)
{
	const Mod *mod = save->getMod();
	TileEngine *te = save->getTileEngine();
	const int level = save->getMapSizeX() * save->getMapSizeY();
	const std::string part = runner.deckPart == 4 ? "cruise2_" : runner.deckPart == 3 ? "cruise_" : runner.deckPart == 2 ? "deck2_" : "deck_";
	typedef std::map<std::string, std::vector<int> > Plates;   // terrain set -> floor plates (SHIP_PLATES in tftd_import.py)
	const Plates opens = { { "CARGO1", { 98, 30, 32 } }, { "LINERA", { 99, 101, 103, 105, 107, 109 } }, { "LINERD", { 23, 25 } } };
	const Plates stays = { { "CARGO1", { 55, 46, 48 } }, { "LINERA", { 49, 62, 53, 87, 67, 24 } }, { "LINERD", { 8, 0 } } };
	auto isAny = [&](const Tile *t, const Plates &plates)
	{
		const MapData *m = t->getMapData(O_FLOOR);
		auto set = m ? plates.find(m->getDataset()->getName()) : plates.end();
		if (set == plates.end()) return false;
		for (int index : set->second) if (index < (int)m->getDataset()->getSize() && m == m->getDataset()->getObject(index)) return true;
		return false;
	};
	auto breakable = [&](const Tile *t) { return isAny(t, opens); };
	// where one lands when the floor of tile i goes
	auto landing = [&](int i) { do i -= level; while (i >= level && !save->getTile(i)->getMapData(O_FLOOR)); return i; };
	auto scorched = [&]() { int n = 0; for (int i = 0; i < level; ++i) if (save->getTile(i)->getMapData(O_FLOOR) == MapDataSet::getScorchedEarthTile()) ++n; return n; };
	std::vector<int> deck;
	for (int i = level; i < save->getMapSizeXYZ(); ++i) if (breakable(save->getTile(i))) deck.push_back(i);
	{
		int plain = 0;
		std::map<int, int> perLevel;
		for (int i : deck) ++perLevel[i / level];
		for (int i = level; i < save->getMapSizeXYZ(); ++i) if (isAny(save->getTile(i), stays)) ++plain;
		const int fell = te->collapseUnsupported();
		report(part + "plates", deck.size() > 400 && fell == 0, std::to_string(deck.size()) + " floor tiles can break open (level 1: " + std::to_string(perLevel[1]) + ", 2: " + std::to_string(perLevel[2])
			+ ", 3: " + std::to_string(perLevel[3]) + "), " + std::to_string(plain) + " cannot; "
			+ std::to_string(fell) + " tiles fell on the intact ship");
		if (deck.empty()) return;
	}
	Position squad(-1, -1, -1);
	for (auto *u : *save->getUnits()) if (u->getFaction() == FACTION_PLAYER && !u->isOut()) { squad = u->getPosition(); break; }
	for (auto *u : *save->getUnits()) if (!u->isOut()) retire(save, u);

	// 1. from every spot one can fall to, there is a way on foot to where the squad starts
	{
		const Uint32 begin = SDL_GetTicks();
		BattleUnit *man = spawn(save, "STR_SECTOID_SOLDIER", FACTION_HOSTILE, squad);
		BattleActionCost cost;
		cost.Time = -20000;
		cost.Energy = -20000;
		std::map<int, bool> out;   // landing -> can get out
		int cut = 0, floors = 0;
		std::string first;
		for (int i : deck)
		{
			const int l = landing(i);
			floors = std::max(floors, i / level - l / level);
			auto known = out.find(l);
			if (known == out.end())
			{
				man->setTile(nullptr, save);
				bool ok = save->setUnitPosition(man, save->getTile(l)->getPosition());
				const MapData *object = save->getTile(l)->getMapData(O_OBJECT);
				if (!ok && object && object->getTerrainLevel() < 0 && object->getTUCost(MT_WALK) < 255)
				{
					// a stair step: nobody is placed there, but one can fall on it
					man->setTile(save->getTile(l), save);
					man->setPosition(save->getTile(l)->getPosition());
					ok = true;
				}
				if (ok)
				{
					save->getPathfinding()->setUnit(man);
					const std::vector<int> r = save->getPathfinding()->findReachable(man, cost);
					ok = std::find(r.begin(), r.end(), save->getTileIndex(squad)) != r.end();
				}
				known = out.insert({ l, ok }).first;
			}
			if (!known->second && !cut++) first = str(save->getTile(l)->getPosition());
		}
		report(part + "way_out", cut == 0, std::to_string(out.size()) + " spots to fall to (up to " + std::to_string(floors) + " levels down), no way back to the squad's start " + str(squad)
			+ " from under " + std::to_string(cut) + " of " + std::to_string(deck.size()) + " tiles" + (cut ? " (first " + first + ")" : "") + ", " + std::to_string(SDL_GetTicks() - begin) + " ms");
		retire(save, man);
	}

	// 2. shots: a unit on the tile falls when the deck gives way
	{
		std::ostringstream d;
		bool pass = true;
		for (const char *type : { "STR_HEAVY_LASER", "STR_LASER_RIFLE" })
		{
			const RuleItem *gun = mod->getItem(type, true);
			int shots = 0, holes = 0, fallen = 0, tried = 0;
			for (size_t k = 7; k < deck.size() && tried < 12; k += deck.size() / 40)
			{
				Tile *t = save->getTile(deck[k + (gun->getPower() > 60 ? 0 : 1)]);
				if (!breakable(t) || t->getMapData(O_OBJECT) || t->getUnit()) continue;
				++tried;
				BattleUnit *man = spawn(save, "STR_SECTOID_SOLDIER", FACTION_HOSTILE, t->getPosition());
				int n = 0;
				while (t->getMapData(O_FLOOR) && n < 200)
				{
					te->hit(BattleActionAttack{ }, t->getPosition().toVoxel() + Position(1, 1, 0), gun->getPower(), gun->getDamageType(), true);
					++n;
				}
				shots += n;
				if (!t->getMapData(O_FLOOR)) ++holes;
				auto *falling = save->getFallingUnits();
				if (std::find(falling->begin(), falling->end(), man) != falling->end()) ++fallen;
				falling->clear();
				save->setUnitsFalling(false);
				retire(save, man);
			}
			pass = pass && tried > 5 && holes == tried && fallen == tried;
			d << type << ": " << holes << " of " << tried << " tiles opened, " << (tried ? double(shots) / tried : 0) << " hits each on average, " << fallen << " units fell; ";
		}
		report(part + "shots", pass, d.str());
	}

	// 3. high explosive packs on the deck and in the hold: holes in the deck, no scorched earth in the hold
	{
		const RuleItem *bomb = mod->getItem("STR_HIGH_EXPLOSIVE", true);
		const int full = int(bomb->getPower() * bomb->getDamageType()->ToTile);
		const int scorchedBefore = scorched();
		auto open = [&]() { int n = 0; for (int i : deck) if (!save->getTile(i)->getMapData(O_FLOOR)) ++n; return n; };
		std::ostringstream d;
		bool pass = true;
		int done = 0;
		runner.lookSpots.clear();
		// open floor two tiles around, or one where the rooms are too small for that
		for (int around = 2; around > 0 && done < 2; --around)
		for (size_t k = deck.size() / 3; k < deck.size() && done < 4; ++k)
		{
			const Position p = save->getTile(deck[k])->getPosition();
			bool clear = true;
			for (int dy = -around; dy <= around && clear; ++dy)
				for (int dx = -around; dx <= around && clear; ++dx)
				{
					const Tile *t = save->getTile(p + Position(dx, dy, 0)), *b = save->getTile(p + Position(dx, dy, -1));
					clear = t && b && breakable(t) && !b->getMapData(O_OBJECT) && !b->getMapData(O_WESTWALL) && !b->getMapData(O_NORTHWALL);
				}
			for (const Position &q : runner.lookSpots) if (Position::distance2d(p, q) < 7) clear = false;
			if (!clear) continue;
			const bool below = done % 2;
			const int before = open();
			te->explode(BattleActionAttack{ }, (p - Position(0, 0, below ? 1 : 0)).toVoxel() + Position(8, 8, 2), bomb->getPower(), bomb->getDamageType(), bomb->getExplosionRadius(BattleActionAttack{ }));
			const int made = open() - before;
			d << "pack " << (below ? "in the hold" : "on the deck") << " at " << str(p) << ": " << made << " tiles open; ";
			pass = pass && (full >= 80 ? made >= 1 && made <= 30 : made == 0);
			runner.lookSpots.push_back(p);
			++done;
		}
		const int burnt = scorched() - scorchedBefore;
		d << "does " << full << " to terrain, scorched earth in the hold " << burnt;
		report(part + "he", pass && done >= 2 && burnt == 0, d.str());
		save->getFallingUnits()->clear();
		save->setUnitsFalling(false);
		if (runner.lookSpots.empty()) runner.lookSpots.push_back(save->getTile(deck[0])->getPosition());

		// the worst a squad can do: blaster bombs between crates and pillars, and inside the cabins, must not bring a whole floor down
		const RuleItem *blaster = mod->getItem("STR_BLASTER_BOMB", true);
		const std::vector<Position> spots[] = { { Position(16, 35, 1), Position(6, 33, 2) }, { Position(19, 29, 2) }, { Position(19, 48, 1), Position(15, 45, 2) }, { Position(15, 31, 2), Position(15, 49, 3) } };
		for (const Position &want : spots[runner.deckPart - 1])
		{
			Position p(-1, -1, -1);
			for (int i : deck)
			{
				const Position q = save->getTile(i)->getPosition();
				if (q.z == want.z && save->getTile(i)->getMapData(O_FLOOR) && (p.x < 0 || Position::distance2dSq(q, want) < Position::distance2dSq(p, want))) p = q;
			}
			const int before = open(), scorchedThen = scorched();
			te->explode(BattleActionAttack{ }, (p - Position(0, 0, 1)).toVoxel() + Position(8, 8, 2), blaster->getPower(), blaster->getDamageType(), blaster->getExplosionRadius(BattleActionAttack{ }));
			const int made = open() - before, more = te->collapseUnsupported();
			report(part + "blaster", p.x >= 0 && made > 0 && made < 150 && more == 0 && scorched() == scorchedThen, "blaster bomb under " + str(p) + " (power " + std::to_string(blaster->getPower()) + "): "
				+ std::to_string(made) + " of " + std::to_string(deck.size() - before) + " floor tiles open, scorched earth in the hold " + std::to_string(scorched() - scorchedThen));
			save->getFallingUnits()->clear();
			save->setUnitsFalling(false);
			runner.lookSpots.push_back(p);
		}
	}
	te->calculateLighting(LL_AMBIENT, TileEngine::invalid, 0, true);
}

void runCollapseTests(SavedBattleGame *save)
{
	TileEngine *te = save->getTileEngine();
	const bool on = Mod::BUILDING_COLLAPSE;
	auto countParts = [&]() { int n = 0; for (int i = 0; i < save->getMapSizeXYZ(); ++i) for (int p = O_FLOOR; p < O_MAX; ++p) if (save->getTile(i)->getMapData((TilePart)p)) ++n; return n; };
	std::ostringstream cfg;
	cfg << "buildingCollapse " << on << ", span " << Mod::BUILDING_COLLAPSE_SPAN << ", damage " << Mod::BUILDING_COLLAPSE_DAMAGE << ", smoke " << Mod::BUILDING_COLLAPSE_SMOKE;

	// 1. nothing falls on an intact map
	{
		const int before = countParts();
		const int fell = te->collapseUnsupported();
		report("collapse_intact_map", fell == 0 && countParts() == before, cfg.str() + "; " + std::to_string(fell) + " tiles fell on the intact map");
	}

	// 2. a tree or lamp post loses its trunk
	testCollapseTrunk(save, runner.collapseTerrain);
	if (runner.collapseTerrain != "URBAN") return;

	// 3. knock out every wall and object on the ground floor under a building: its upper floor comes down
	Position top;
	if (!findUpperFloor(save, top, Position(-100, -100, 0), 0))
	{
		report("collapse_building", false, "no building with an upper floor on this map");
		return;
	}
	{
		Position below = top - Position(0, 0, 1);
		BattleUnit *upstairs = spawn(save, "STR_SECTOID_SOLDIER", FACTION_HOSTILE, top);
		BattleUnit *downstairs = spawn(save, "STR_SECTOID_SOLDIER", FACTION_HOSTILE, below);
		const int hpUp = upstairs->getHealth(), hpDown = downstairs->getHealth();
		const int r = Mod::BUILDING_COLLAPSE_SPAN + 1;
		int removed = 0;
		for (int y = top.y - r; y <= top.y + r; ++y)
			for (int x = top.x - r; x <= top.x + r; ++x)
			{
				Tile *t = save->getTile(Position(x, y, 0));
				if (!t) continue;
				for (TilePart part : { O_WESTWALL, O_NORTHWALL, O_OBJECT })
					if (t->getMapData(part)) { t->setMapData(nullptr, -1, -1, part); ++removed; }
			}
		int upperBefore = 0;
		for (int i = save->getMapSizeX() * save->getMapSizeY(); i < save->getMapSizeXYZ(); ++i) if (hasParts(save->getTile(i))) ++upperBefore;
		const int fell = te->collapseUnsupported();
		Tile *topTile = save->getTile(top);
		auto *falling = save->getFallingUnits();
		const bool upFalls = std::find(falling->begin(), falling->end(), upstairs) != falling->end();
		std::ostringstream d;
		d << cfg.str() << "; building at " << str(top) << ": removed " << removed << " ground-floor walls/objects within " << r
		  << " tiles, " << fell << " of " << upperBefore << " upper tiles fell; upper floor there " << (topTile->getMapData(O_FLOOR) ? "still up" : "gone")
		  << "; sectoid upstairs " << hpUp << "->" << upstairs->getHealth() << (upFalls ? " and falling" : " not falling")
		  << ", sectoid below " << hpDown << "->" << downstairs->getHealth() << ", dust on the ground " << save->getTile(below)->getSmoke();
		bool pass;
		if (on)
			pass = fell > 0 && !topTile->getMapData(O_FLOOR) && upFalls && upstairs->getHealth() < hpUp && downstairs->getHealth() < hpDown
				&& (Mod::BUILDING_COLLAPSE_SMOKE == 0 || save->getTile(below)->getSmoke() > 0);
		else
			pass = fell == 0 && topTile->getMapData(O_FLOOR) && upstairs->getHealth() == hpUp; // stock: the floor hovers
		report("collapse_building", pass, d.str());
		save->getFallingUnits()->clear();
		save->setUnitsFalling(false);
		retire(save, upstairs);
		retire(save, downstairs);
	}

	// 4. a real HE blast inside another building
	Position top2;
	if (!findUpperFloor(save, top2, top, Mod::BUILDING_COLLAPSE_SPAN + 5))
	{
		report("collapse_by_explosion", true, "no second building far enough away (informational)");
		return;
	}
	{
		int upperBefore = 0;
		for (int i = save->getMapSizeX() * save->getMapSizeY(); i < save->getMapSizeXYZ(); ++i) if (hasParts(save->getTile(i))) ++upperBefore;
		Position ground = top2 - Position(0, 0, 1);
		const RuleItem *bomb = save->getMod()->getItem("STR_HIGH_EXPLOSIVE", true);
		te->explode(BattleActionAttack{ }, ground.toVoxel() + Position(8, 8, 2), bomb->getPower(), bomb->getDamageType(), bomb->getExplosionRadius(BattleActionAttack{ }));
		int upperAfter = 0;
		for (int i = save->getMapSizeX() * save->getMapSizeY(); i < save->getMapSizeXYZ(); ++i) if (hasParts(save->getTile(i))) ++upperAfter;
		std::ostringstream d;
		d << cfg.str() << "; high explosive (power " << bomb->getPower() << ") on the ground floor under " << str(top2) << ": upper tiles " << upperBefore << " -> " << upperAfter
		  << ", upper floor there " << (save->getTile(top2)->getMapData(O_FLOOR) ? "still up" : "gone") << " (informational)";
		report("collapse_by_explosion", true, d.str());
		save->getFallingUnits()->clear();
		save->setUnitsFalling(false);
	}
}

void testGrenadeReach(SavedBattleGame *save)
{
	const std::string name = "incendiary_grenade_reach";
	const RuleItem *item = save->getMod()->getItem("STR_INCENDIARY_GRENADE");
	if (!item) { report(name, true, "no STR_INCENDIARY_GRENADE (Incendiary_Grenade mod off)"); return; }
	Position c;
	if (!findOpenArea(save, 13, 13, c)) { report(name, false, "no open area"); return; }
	Position centre = c + Position(6, 6, 0);
	for (int i = 0; i < save->getMapSizeXYZ(); ++i) { save->getTile(i)->setFire(0); save->getTile(i)->setSmoke(0); }
	save->getTileEngine()->explode(BattleActionAttack{ }, centre.toVoxel() + Position(8, 8, 2), item->getPower(), item->getDamageType(), item->getExplosionRadius(BattleActionAttack{ }));
	int burning = 0, reachStraight = 0, reachAny = 0;
	for (int i = 0; i < save->getMapSizeXYZ(); ++i)
	{
		Tile *t = save->getTile(i);
		if (!t->getFire()) continue;
		++burning;
		Position d = t->getPosition() - centre;
		if (d.y == 0 || d.x == 0) reachStraight = std::max(reachStraight, std::abs(d.x) + std::abs(d.y));
		reachAny = std::max<int>(reachAny, std::lround(std::sqrt(double(d.x * d.x + d.y * d.y))));
	}
	std::ostringstream d;
	d << "power " << item->getPower() << ", blastRadius " << item->getExplosionRadius(BattleActionAttack{ }) << ", RadiusReduction " << item->getDamageType()->RadiusReduction
	  << ": " << burning << " tiles alight, flames reach " << reachStraight << " tiles straight out (" << reachAny << " at most in any direction)";
	report(name, burning > 0, d.str());
	for (int i = 0; i < save->getMapSizeXYZ(); ++i) { save->getTile(i)->setFire(0); save->getTile(i)->setSmoke(0); }
	extinguish(save, c, 13, 13);
}

/// An incendiary blast just in front of a one-tile gap in a wall: straight rays put a narrow wedge through it,
/// fireBlastFlow lets it spread out on the far side. Runs both on the same spot and reports the setting in force.
void testFireThroughDoorway(SavedBattleGame *save)
{
	const std::string name = "fire_through_doorway";
	const RuleItem *item = save->getMod()->getItem("STR_INCENDIARY_GRENADE");
	if (!item) { report(name, true, "no STR_INCENDIARY_GRENADE (Incendiary_Grenade mod off)"); return; }
	MapData *wall = nullptr;
	int wallSet = -1, wallId = -1;
	auto *sets = save->getMapDataSets();
	for (int si = 0; si < (int)sets->size(); ++si)
		for (int oi = 0; oi < (int)sets->at(si)->getSize(); ++oi)
		{
			MapData *m = sets->at(si)->getObject(oi);
			if (m->getObjectType() != O_NORTHWALL || m->isDoor() || m->isUFODoor()) continue;
			if (!wall || m->getBlock(DT_IN) > wall->getBlock(DT_IN)) { wall = m; wallSet = si; wallId = oi; }
		}
	if (!wall) { report(name, false, "no north wall piece on this map"); return; }
	const int W = 13, H = 10;
	Position c;
	if (!findOpenArea(save, W, H, c)) { report(name, false, "no open area"); return; }
	const int doorX = c.x + 6, wallY = c.y + 5; // the north wall of row wallY separates it from the row above
	for (int x = c.x; x < c.x + W; ++x)
		if (x != doorX) save->getTile(Position(x, wallY, c.z))->setMapData(wall, wallId, wallSet, O_NORTHWALL);
	const Position grenade(doorX, wallY - 1, c.z);
	auto clear = [&]() { for (int i = 0; i < save->getMapSizeXYZ(); ++i) { save->getTile(i)->setFire(0); save->getTile(i)->setSmoke(0); } };
	auto blast = [&](bool flow, int &beyond, int &widest)
	{
		clear();
		const bool keep = Mod::FIRE_BLAST_FLOW;
		Mod::FIRE_BLAST_FLOW = flow;
		save->getTileEngine()->explode(BattleActionAttack{ }, grenade.toVoxel() + Position(8, 8, 2), item->getPower(), item->getDamageType(), item->getExplosionRadius(BattleActionAttack{ }));
		Mod::FIRE_BLAST_FLOW = keep;
		beyond = 0; widest = 0;
		for (int y = wallY; y < c.y + H; ++y)
			for (int x = c.x; x < c.x + W; ++x)
				if (save->getTile(Position(x, y, c.z))->getFire()) { ++beyond; widest = std::max(widest, std::abs(x - doorX)); }
	};
	int rayBeyond, rayWide, flowBeyond, flowWide;
	blast(false, rayBeyond, rayWide);
	blast(true, flowBeyond, flowWide);
	clear();
	for (int x = c.x; x < c.x + W; ++x) save->getTile(Position(x, wallY, c.z))->setMapData(nullptr, -1, -1, O_NORTHWALL);
	extinguish(save, c, W, H);
	std::ostringstream d;
	d << "fireBlastFlow " << Mod::FIRE_BLAST_FLOW << "; wall " << partName(wall) << " (fire block " << wall->getBlock(DT_IN) << "), grenade 1 tile in front of the gap; beyond the wall: straight rays "
	  << rayBeyond << " tiles burning, out to " << rayWide << " either side of the gap; flowing fire " << flowBeyond << " tiles, out to " << flowWide;
	report(name, flowBeyond > rayBeyond && flowWide > rayWide, d.str());
}

/// Each incendiary round set off on open ground, flames measured straight out, next to the reach of its HE
/// counterpart (power minus RadiusReduction per tile, capped by the blast radius). Fire_Overhaul wants fire farther.
void testFireOutreachesHe(SavedBattleGame *save)
{
	const std::string name = "fire_outreaches_he";
	const Mod *mod = save->getMod();
	const std::pair<const char*, const char*> pairs[] = {
		{ "STR_AC_I_AMMO", "STR_AC_HE_AMMO" }, { "STR_HC_I_AMMO", "STR_HC_HE_AMMO" },
		{ "STR_INCENDIARY_ROCKET", "STR_LARGE_ROCKET" }, { "STR_INCENDIARY_GRENADE", "STR_GRENADE" },
		{ "STR_INCENDIARY_BLASTER_BOMB", "STR_BLASTER_BOMB" }, { "STR_ALIEN_INCENDIARY_GRENADE", "STR_ALIEN_GRENADE" } };
	const int S = 25; // room for the blaster bomb's 11 tiles
	Position c;
	if (!forceOpenArea(save, S, S, c)) { report(name, false, "no open area"); return; }
	const Position centre = c + Position(S / 2, S / 2, 0);
	auto clear = [&]() { for (int i = 0; i < save->getMapSizeXYZ(); ++i) { save->getTile(i)->setFire(0); save->getTile(i)->setSmoke(0); } };
	std::ostringstream d;
	bool all = true;
	for (const auto &pr : pairs)
	{
		const RuleItem *fire = mod->getItem(pr.first), *he = mod->getItem(pr.second);
		if (!fire || !he) continue;
		clear();
		save->getTileEngine()->explode(BattleActionAttack{ }, centre.toVoxel() + Position(8, 8, 2), fire->getPower(), fire->getDamageType(), fire->getExplosionRadius(BattleActionAttack{ }));
		int reach = 0, tiles = 0;
		for (int dy = -S / 2; dy <= S / 2; ++dy)
			for (int dx = -S / 2; dx <= S / 2; ++dx)
				if (save->getTile(centre + Position(dx, dy, 0))->getFire())
				{
					++tiles;
					if (!dx || !dy) reach = std::max(reach, std::abs(dx) + std::abs(dy));
				}
		const RuleDamageType *t = he->getDamageType();
		const int heReach = std::min(he->getExplosionRadius(BattleActionAttack{ }), (int)std::ceil(he->getPower() / t->RadiusReduction) - 1);
		d << pr.first << " " << reach << " tiles (" << tiles << " alight, drop " << fire->getDamageType()->RadiusReduction << ") vs " << pr.second << " " << heReach << "; ";
		all = all && reach > heReach;
	}
	clear();
	extinguish(save, c, S, S);
	report(name, Mod::FIRE_BLAST_FLOW ? all : true, d.str() + (Mod::FIRE_BLAST_FLOW ? "" : "(stock rules: informational)"));
}

/// Incendiary_Grenade's orange sprites (made by tools/incendiary_sprites.py) are loaded for the grenade and the
/// incendiary blaster bomb: every frame exists and is mostly the orange ramp (palette 16-31), unlike the HE originals.
void testIncendiarySprites(SavedBattleGame *save)
{
	const std::string name = "incendiary_sprites";
	Mod *mod = save->getBattleState()->getGame()->getMod();
	std::ostringstream d;
	bool all = true;
	auto orangeShare = [&](const char *set, int index, int &pixels) -> int
	{
		pixels = 0;
		const Surface *f = index >= 0 ? mod->getSurfaceSet(set)->getFrame(index) : nullptr;
		if (!f) return -1;
		int orange = 0;
		for (int y = 0; y < f->getHeight(); ++y)
			for (int x = 0; x < f->getWidth(); ++x)
			{
				Uint8 c = f->getPixel(x, y);
				if (!c) continue;
				++pixels;
				if (c >= 16 && c < 32) ++orange;
			}
		return pixels ? orange * 100 / pixels : 0;
	};
	for (const char *type : { "STR_INCENDIARY_GRENADE", "STR_INCENDIARY_BLASTER_BOMB", "STR_ALIEN_INCENDIARY_GRENADE", "STR_SMALL_INCENDIARY_BOMB" })
	{
		const RuleItem *item = mod->getItem(type);
		if (!item) { d << type << " missing; "; all = false; continue; }
		d << type << ":";
		std::vector<std::pair<const char*, int>> sprites = { { "BIGOBS.PCK", item->getBigSprite() }, { "FLOOROB.PCK", item->getFloorSprite() } };
		if (item->getBattleType() == BT_GRENADE)
			for (int dir = 0; dir < 8; ++dir) sprites.push_back({ "HANDOB.PCK", item->getHandSprite() + dir });
		for (const auto &sp : sprites)
		{
			int pixels;
			int pct = orangeShare(sp.first, sp.second, pixels);
			d << " " << sp.first << "#" << sp.second << " " << (pct < 0 ? std::string("missing") : std::to_string(pct) + "% orange of " + std::to_string(pixels));
			all = all && pct >= 60;
		}
		d << "; ";
	}
	report(name, all, d.str());
}

/// The alien incendiaries against the human round they improve on: power, reach, turns the bare ground burns,
/// and turns a unit caught in the blast burns.
void testAlienIncendiaries(SavedBattleGame *save)
{
	const std::string name = "alien_incendiaries";
	const Mod *mod = save->getMod();
	const std::pair<const char*, const char*> pairs[] = {
		{ "STR_ALIEN_INCENDIARY_GRENADE", "STR_INCENDIARY_GRENADE" }, { "STR_SMALL_INCENDIARY_BOMB", "STR_INCENDIARY_ROCKET" },
		{ "STR_INCENDIARY_BLASTER_BOMB", "STR_INCENDIARY_ROCKET" } };
	const int S = 25;
	Position c;
	if (!forceOpenArea(save, S, S, c)) { report(name, false, "no open area"); return; }
	const Position centre = c + Position(S / 2, S / 2, 0);
	auto clear = [&]() { for (int i = 0; i < save->getMapSizeXYZ(); ++i) { save->getTile(i)->setFire(0); save->getTile(i)->setSmoke(0); } };
	struct Result { int power = 0, reach = 0, ground = 0; double unit = 0; };
	auto measure = [&](const char *type)
	{
		Result res;
		const RuleItem *item = mod->getItem(type);
		if (!item) return res;
		res.power = item->getPower();
		clear();
		save->getTileEngine()->explode(BattleActionAttack{ }, centre.toVoxel() + Position(8, 8, 2), item->getPower(), item->getDamageType(), item->getExplosionRadius(BattleActionAttack{ }));
		res.ground = save->getTile(centre)->getFire();
		for (int dx = -S / 2; dx <= S / 2; ++dx) if (save->getTile(centre + Position(dx, 0, 0))->getFire()) res.reach = std::max(res.reach, std::abs(dx));
		clear();
		BattleUnit *u = spawn(save, "STR_SECTOID_SOLDIER", FACTION_HOSTILE, centre);
		const int trials = 600;
		long total = 0;
		for (int i = 0; i < trials; ++i)
		{
			u->setFire(0);
			u->damage(Position(0, 0, 0), 1, item->getDamageType(), save, BattleActionAttack{ });
			total += u->getFire();
			u->setHealthForTest(u->getBaseStats()->health);
		}
		res.unit = std::lround(total * 10.0 / trials) / 10.0;
		retire(save, u);
		return res;
	};
	std::ostringstream d;
	bool all = true;
	for (const auto &pr : pairs)
	{
		const Result a = measure(pr.first), h = measure(pr.second);
		d << pr.first << " power " << a.power << ", reach " << a.reach << ", ground " << a.ground << " turns, unit " << a.unit << " vs " << pr.second << " "
		  << h.power << ", " << h.reach << ", " << h.ground << ", " << h.unit << "; ";
		all = all && a.power > h.power && a.reach > h.reach && a.ground == h.ground + 2 && a.unit > h.unit + 1;
	}
	clear();
	extinguish(save, c, S, S);
	report(name, all, d.str());
}

/// Heavy_Laser_Auto_Shot: three Laser Rifle bursts fit in a full turn whatever the soldier's time units.
void testLaserRifleBursts(SavedBattleGame *save)
{
	const std::string name = "laser_rifle_three_bursts";
	const RuleItem *item = save->getMod()->getItem("STR_LASER_RIFLE", true);
	int units = 0, fit = 0, lo = 999, hi = 0;
	for (auto *u : *save->getUnits())
	{
		const int tu = u->getBaseStats()->tu, cost = u->getActionTUs(BA_AUTOSHOT, item).Time;
		++units;
		fit += 3 * cost <= tu;
		lo = std::min(lo, tu);
		hi = std::max(hi, tu);
	}
	report(name, units > 0 && fit == units, "auto shot " + std::to_string(item->getCostAuto().Time) + "%: three bursts fit for " + std::to_string(fit) + " of "
		+ std::to_string(units) + " units (" + std::to_string(lo) + "-" + std::to_string(hi) + " TUs)");
}

/// battleUnmovedUnits: the units that have not spent time units this turn are counted, and only those are cycled.
void testUnmovedUnits(SavedBattleGame *save)
{
	BattleUnit *selected = save->getSelectedUnit();
	std::vector<BattleUnit*> squad;
	std::vector<int> tus;
	for (auto *u : *save->getUnits())
		if (u->isSelectable(FACTION_PLAYER, false, false)) { squad.push_back(u); tus.push_back(u->getTimeUnits()); u->prepareNewTurn(false); }
	const int n = (int)squad.size();
	if (n < 4 || save->getSide() != FACTION_PLAYER) { report("unmoved_units", false, "needs a squad of 4 in the player's turn"); return; }
	const int all = save->countUnmovedUnits();
	squad[0]->spendTimeUnits(0);
	const int nothing = save->countUnmovedUnits();
	squad[0]->spendTimeUnits(1);  // acted
	squad[1]->clearTimeUnits();   // cannot act (panicked, "zero TUs")
	squad[2]->dontReselect();     // marked as done
	const int left = save->countUnmovedUnits();
	auto cycle = [&](int dir)
	{
		std::vector<BattleUnit*> seen;
		save->setSelectedUnit(squad[0]);
		for (int i = 0; i < n - 3; ++i) seen.push_back(save->selectUnmovedUnit(dir));
		return seen;
	};
	auto forth = cycle(1), back = cycle(-1);
	std::reverse(back.begin(), back.end());
	const bool order = forth == std::vector<BattleUnit*>(squad.begin() + 3, squad.end()) && back == forth;
	for (int i = 3; i < n; ++i) squad[i]->spendTimeUnits(1);
	save->setSelectedUnit(squad[0]);
	const bool none = save->countUnmovedUnits() == 0 && !save->selectUnmovedUnit(1) && save->getSelectedUnit() == squad[0];
	for (auto *u : squad) u->prepareNewTurn(false);
	const int again = save->countUnmovedUnits();
	for (int i = 0; i < n; ++i) squad[i]->setTimeUnits(tus[i]);
	save->setSelectedUnit(selected);
	report("unmoved_units", all == n && nothing == n && left == n - 3 && order && none && again == n, std::to_string(n) + " soldiers: unmoved " + std::to_string(all) + ", after one acted, one has no TUs and one is marked done "
		+ std::to_string(left) + "; cycling both ways visits just those " + (order ? "yes" : "no") + "; all moved: nobody selected " + (none ? "yes" : "no") + "; next turn " + std::to_string(again));
}

void runStaticTests(SavedBattleGame *save)
{
	testUnmovedUnits(save);
	testLaserRifleBursts(save);
	// big areas first, while the map still has plenty of open ground
	testFireOutreachesHe(save); // 25 x 25: the biggest
	testAlienIncendiaries(save);
	testIncendiarySprites(save);
	testFirePointAvoidsFire(save);
	testFireReactions(save);
	testGrenadeReach(save);
	testFireThroughDoorway(save);
	testPathAroundFirewall(save);
	testCiviliansAndFire(save);
	if (Mod::FIRE_AI_AVOID_STANDING)
	{
		testAiLeavesFire(save, "STR_CYBERDISC_TERRORIST", 0);
		testAiLeavesFire(save, "STR_SECTOID_SOLDIER", 1);
		testAiLeavesFire(save, "STR_SECTOID_SOLDIER", 0);
	}
	testRoundStartIgnite(save, "STR_SECTOID_SOLDIER", true);
	testRoundStartIgnite(save, "STR_SILACOID_TERRORIST", false);
	testEnterIgnite(save, "STR_SECTOID_SOLDIER", Mod::FIRE_IGNITE_ON_ENTER >= 100);
	testEnterIgnite(save, "STR_SILACOID_TERRORIST", false);
	testLargeUnitEnter(save);
	testPathPenalty(save);
	testLargeUnitHitOnce(save);
	testBurnLengthByArmor(save);
	testSaveRoundTrip(save);
	testSpreadUpBuilding(save);
	testBarnFloorCollapses(save); // destroys part of a building
	testIncendiaryFlare(save); // last: burns a crop field
}

// ---------------------------------------------------------------- walk test (needs the game loop)

void freezeOthers(SavedBattleGame *save, BattleUnit *walker)
{
	// no reaction fire during scripted walks: everyone else gets 0 TU until the walk is done
	runner.frozenTUs.clear();
	for (auto *u : *save->getUnits())
	{
		if (u == walker || u->isOut()) continue;
		runner.frozenTUs.push_back({ u, u->getTimeUnits() });
		u->setTimeUnits(0);
	}
}

void unfreezeOthers()
{
	for (auto &f : runner.frozenTUs) f.first->setTimeUnits(f.second);
	runner.frozenTUs.clear();
}

/// Queue the walk cases. Each walks 4 tiles in a straight line with one burning tile in the middle.
void planWalks(SavedBattleGame *save)
{
	runner.walks.clear();
	runner.walkIndex = 0;
	BattleUnit *soldier = nullptr;
	for (auto *u : *save->getUnits())
		if (u->getFaction() == FACTION_PLAYER && !u->isOut() && u->getArmor()->getSize() == 1) { soldier = u; break; }
	runner.walks.push_back({ "walk_into_fire_stops", "", soldier, {}, {}, {} });
	runner.walks.push_back({ "walk_immune_through_fire", "STR_SILACOID_TERRORIST", nullptr, {}, {}, {} });
	runner.walks.push_back({ "walk_panicking_alien_through_fire", "STR_SECTOID_SOLDIER", nullptr, {}, {}, {}, true, FACTION_HOSTILE });
}

bool startWalk(BattlescapeState *bs)
{
	SavedBattleGame *save = bs->getGame()->getSavedGame()->getSavedBattle();
	auto &w = runner.walks[runner.walkIndex];
	Position c;
	if (!findOpenArea(save, 7, 3, c)) { report(w.name, false, "no open area"); return false; }
	w.start = c + Position(1, 1, 0);
	w.fire = c + Position(3, 1, 0);
	w.dest = c + Position(5, 1, 0);
	if (!w.unitType.empty())
	{
		w.walker = spawn(save, w.unitType, w.faction, w.start);
	}
	if (!w.walker) { report(w.name, false, "no unit to walk"); return false; }
	save->setUnitPosition(w.walker, w.start);
	w.walker->setFire(0);
	w.walker->setTimeUnits(w.walker->getBaseStats()->tu);
	burn(save, w.fire);
	freezeOthers(save, w.walker);

	BattleAction ba;
	ba.actor = w.walker;
	ba.type = BA_WALK;
	ba.target = w.dest;
	ba.ignoreSpottedEnemies = true;
	ba.panicking = w.panicking; // as BattlescapeGame::handlePanickingUnit sets it for a panic flee
	if (w.panicking) w.walker->setStatusForTest(STATUS_PANICKING); // the flee path is planned while panicking
	save->getPathfinding()->calculate(w.walker, w.dest, BAM_NORMAL);
	if (w.panicking) w.walker->setStatusForTest(STATUS_STANDING);
	if (save->getPathfinding()->getStartDirection() == -1)
	{
		unfreezeOthers();
		report(w.name, false, "no path");
		return false;
	}
	bs->getBattleGame()->statePushBack(new UnitWalkBState(bs->getBattleGame(), ba));
	runner.walkStartTicks = nowMs();
	return true;
}

void finishWalk(SavedBattleGame *save)
{
	unfreezeOthers();
	auto &w = runner.walks[runner.walkIndex];
	Position at = w.walker->getPosition();
	bool burning = w.walker->getFire() > 0;
	std::ostringstream d;
	d << w.walker->getType() << " start " << str(w.start) << ", fire " << str(w.fire) << ", dest " << str(w.dest)
	  << ", ended at " << str(at) << ", burn " << w.walker->getFire();
	bool pass;
	if (w.walker->isFireImmune())
	{
		pass = at == w.dest && !burning; // fire never stops or ignites immune units
	}
	else if (w.panicking)
	{
		// with firewalls on, a panicking unit runs straight through: catches fire but keeps going.
		// stock: it routes around the fire like any alien, and just needs to arrive.
		pass = at == w.dest && (Mod::FIRE_STOP_ON_IGNITE && Mod::FIRE_IGNITE_ON_ENTER >= 100 ? burning : true);
		d << ", panicking";
	}
	else if (Mod::FIRE_IGNITE_ON_ENTER >= 100 && Mod::FIRE_STOP_ON_IGNITE)
		pass = at == w.fire && burning;
	else if (Mod::FIRE_IGNITE_ON_ENTER >= 100)
		pass = at == w.dest && burning;
	else
		pass = at == w.dest;
	d << ", fireStopOnIgnite " << Mod::FIRE_STOP_ON_IGNITE;
	report(w.name, pass, d.str());
	if (!w.unitType.empty()) retire(save, w.walker);
}

bool explosionQueued(BattlescapeState *bs)
{
	for (auto *st : bs->getBattleGame()->getStates())
	{
		if (st && std::string(typeid(*st).name()).find("ExplosionBState") != std::string::npos) return true;
	}
	return false;
}

const char *cyberName(int n) { return n == 0 ? "cyberdisc_fire_death_in_fire" : "cyberdisc_fire_death_burn_tick"; }

/// Set up a dying Cyberdisc with a Sectoid witness two tiles away.
/// Case 0: Cyberdisc on burning tiles; the round-start fire damage (as SavedBattleGame::endTurn runs it) kills it.
/// Case 1: Cyberdisc already burning on clean ground; a real end of turn runs its burn tick, which kills it.
bool startCyber(BattlescapeState *bs)
{
	SavedBattleGame *save = bs->getGame()->getSavedGame()->getSavedBattle();
	const char *name = cyberName(runner.cyberCase);
	Position c;
	if (!findOpenArea(save, 8, 4, c)) { report(name, false, "no open area"); return false; }
	Position cpos = c + Position(1, 1, 0);
	runner.cyber = spawn(save, "STR_CYBERDISC_TERRORIST", FACTION_HOSTILE, cpos);
	runner.witness = spawn(save, "STR_SECTOID_SOLDIER", FACTION_HOSTILE, c + Position(5, 1, 0));
	runner.witnessHealthBefore = runner.witness->getHealth();
	runner.sawExplosion = false;
	runner.cyberStartTicks = nowMs();
	if (runner.cyberCase == 0)
	{
		runner.cyber->setHealthForTest(2);
		for (int x = 0; x < 2; ++x)
			for (int y = 0; y < 2; ++y)
				burn(save, cpos + Position(x, y, 0), 5, 12);
		// the same calls BattlescapeGame::endTurn makes at the start of a round
		save->prepareNewTurn();
		bs->getBattleGame()->checkForCasualties(nullptr, BattleActionAttack{ }, false, false);
	}
	else
	{
		runner.cyber->setHealthForTest(1);
		runner.cyber->setFire(3);
		bs->getBattleGame()->requestEndTurn(false);
	}
	return true;
}

/// Called every frame while waiting; returns true when the case is decided.
bool checkCyber(BattlescapeState *bs)
{
	if (explosionQueued(bs)) runner.sawExplosion = true;
	bool settled = runner.cyber->isOut() && !bs->getBattleGame()->isBusy() && bs->getBattleGame()->getStates().empty();
	bool timedOut = nowMs() - runner.cyberStartTicks > 90000;
	if (!settled && !timedOut) return false;
	const char *name = cyberName(runner.cyberCase);
	int witnessLoss = runner.witnessHealthBefore - runner.witness->getHealth();
	std::ostringstream d;
	d << "cyberdisc dead " << runner.cyber->isOut() << ", explosion " << runner.sawExplosion
	  << ", witness sectoid health " << runner.witnessHealthBefore << "->" << runner.witness->getHealth()
	  << ", fireTriggersSelfDestruct " << Mod::FIRE_TRIGGERS_SELF_DESTRUCT;
	if (timedOut && !settled) d << " (timed out)";
	bool pass = runner.cyber->isOut() && (Mod::FIRE_TRIGGERS_SELF_DESTRUCT
		? (runner.sawExplosion && witnessLoss > 0)
		: !runner.sawExplosion); // stock: fire deaths never explode
	report(name, pass, d.str());
	return true;
}

// ---------------------------------------------------------------- gas pump test (-firePump 1)

bool isPump(Tile *t)
{
	MapData *o = t->getMapData(O_OBJECT);
	return o && o->getExplosive() > 0 && o->getDataset() && o->getDataset()->getName() == "URBAN";
}

int countPumps(SavedBattleGame *save)
{
	int n = 0;
	for (int i = 0; i < save->getMapSizeXYZ(); ++i) if (isPump(save->getTile(i))) ++n;
	return n;
}

void pushTerrainExplosion(BattlescapeState *bs, Tile *t)
{
	bs->getBattleGame()->statePushBack(new ExplosionBState(bs->getBattleGame(), t->getPosition().toVoxel(), BattleActionAttack{ }, t));
}

/// Shoot a gas pump (destroy it the way a hit does) and follow the explosion and the fire for 15 rounds.
bool startPump(BattlescapeState *bs)
{
	SavedBattleGame *save = bs->getGame()->getSavedGame()->getSavedBattle();
	runner.pumpsBefore = countPumps(save);
	if (runner.pumpsBefore == 0) { report("gas_pump", false, "no gas station on this map (try another -fireSeed)"); return false; }
	// the pump farthest from every live unit
	int best = -1;
	for (int i = 0; i < save->getMapSizeXYZ(); ++i)
	{
		Tile *t = save->getTile(i);
		if (!isPump(t)) continue;
		int nearest = 1000;
		for (auto *u : *save->getUnits())
			if (!u->isOut() && u->getTile()) nearest = std::min(nearest, Position::distance2d(u->getPosition(), t->getPosition()));
		if (nearest > best) { best = nearest; runner.pumpTile = t; }
	}
	runner.pumpPos = runner.pumpTile->getPosition();
	MapData *o = runner.pumpTile->getMapData(O_OBJECT);
	runner.pumpLog << "pump " << str(runner.pumpPos) << " (explosive " << o->getExplosive() << ", type " << o->getExplosiveType()
	               << ", smoke " << o->getExplosiveSmoke() << ", fuel " << o->getFuel() << "), " << runner.pumpsBefore << " pumps on the map";
	// a Sectoid on the next tile, a second one 6 tiles away
	auto freeNear = [&](int dist) -> Position
	{
		for (int r = dist; r < dist + 4; ++r)
			for (int dy = -r; dy <= r; ++dy)
				for (int dx = -r; dx <= r; ++dx)
				{
					if (std::max(std::abs(dx), std::abs(dy)) != r) continue;
					Position p = runner.pumpPos + Position(dx, dy, 0);
					Tile *t = save->getTile(p);
					if (t && !t->getUnit() && t->getMapData(O_FLOOR) && !t->getMapData(O_OBJECT) && t->getTUCost(O_FLOOR, MT_WALK) < 255) return p;
				}
		return Position(-1, -1, -1);
	};
	Position vp = freeNear(1), wp = freeNear(6);
	if (vp.x >= 0) { runner.pumpVictim = spawn(save, "STR_SECTOID_SOLDIER", FACTION_HOSTILE, vp); runner.pumpVictimHealth = runner.pumpVictim->getHealth(); }
	if (wp.x >= 0) runner.pumpWitness = spawn(save, "STR_SECTOID_SOLDIER", FACTION_HOSTILE, wp);
	if (runner.pumpRng) RNG::setSeed(runner.pumpRng);
	runner.pumpsLast = runner.pumpsBefore;
	runner.pumpTile->damage(O_OBJECT, 1000, save->getObjectiveType());
	pushTerrainExplosion(bs, runner.pumpTile);
	runner.pumpRound = 0;
	runner.pumpTicks = nowMs();
	return true;
}

bool checkPump(BattlescapeState *bs)
{
	SavedBattleGame *save = bs->getGame()->getSavedGame()->getSavedBattle();
	if (explosionQueued(bs)) { if (!runner.pumpSawExplosion) ++runner.pumpExplosions; runner.pumpSawExplosion = true; }
	if (bs->getBattleGame()->isBusy() || !bs->getBattleGame()->getStates().empty())
	{
		if (nowMs() - runner.pumpTicks < 90000) return false; // real time: a loaded machine can take a while
		report("gas_pump", false, runner.pumpLog.str() + "; timed out waiting for the explosion");
		return true;
	}
	runner.pumpSawExplosion = false;
	int fire = 0, smoke = 0, fireNear = 0, smokeFar = 0;
	for (int i = 0; i < save->getMapSizeXYZ(); ++i)
	{
		Tile *t = save->getTile(i);
		int d = Position::distance2d(t->getPosition(), runner.pumpPos);
		if (t->getFire()) { ++fire; if (d <= 4) ++fireNear; }
		else if (t->getSmoke()) { ++smoke; if (d > 4) ++smokeFar; }
	}
	if (runner.pumpRound == 0)
	{
		runner.pumpLog << "; right after the burst: " << fire << " tiles burning (" << fireNear << " within 4), " << smoke << " smoking (" << smokeFar << " beyond 4)";
		if (runner.pumpVictim)
			runner.pumpLog << ", Sectoid next to it health " << runner.pumpVictimHealth << "->" << runner.pumpVictim->getHealth() << " burning " << runner.pumpVictim->getFire();
		if (runner.pumpWitness)
			runner.pumpLog << ", Sectoid 6 tiles away " << (save->getTile(runner.pumpWitness->getPosition())->getSmoke() ? "in smoke" : "not in smoke");
		runner.pumpLog << "; by round: fire/smoke/pumps left";
	}
	int pumpsNow = countPumps(save);
	runner.pumpLog << " " << fire << "/" << smoke << "/" << pumpsNow;
	for (int k = pumpsNow; k < runner.pumpsLast; ++k) runner.pumpGone += (runner.pumpGone.empty() ? "" : ",") + std::to_string(runner.pumpRound);
	runner.pumpsLast = pumpsNow;
	if (runner.pumpRound == 0) { runner.firstFire = fire; runner.firstSmokeFar = smokeFar; }
	runner.maxFire = std::max(runner.maxFire, fire);
	if (++runner.pumpRound > 15)
	{
		int left = countPumps(save);
		runner.pumpLog << "; " << runner.pumpsBefore - left << " of " << runner.pumpsBefore << " pumps gone, most tiles burning at once " << runner.maxFire << "; rounds the pumps went off: " << runner.pumpGone;
		bool patched = Mod::FIRE_INCENDIARY_MIN_TURNS > 0; // Fire_Overhaul on (it carries the pump patch)
		bool pass = patched ? (runner.firstFire > 10 && runner.firstSmokeFar > 0) : (runner.firstFire == 0);
		report("gas_pump", pass, runner.pumpLog.str());
		return true;
	}
	// next round: fire, smoke and burn-outs, then any pump that burnt out goes off
	save->prepareNewTurn();
	bs->getBattleGame()->checkForCasualties(nullptr, BattleActionAttack{ }, false, false);
	if (Tile *t = save->getTileEngine()->checkForTerrainExplosions()) pushTerrainExplosion(bs, t);
	runner.pumpTicks = nowMs();
	return false;
}

std::string outDir()
{
	auto slash = runner.outPath.find_last_of("/\\");
	return slash == std::string::npos ? std::string() : runner.outPath.substr(0, slash + 1);
}

void shot(BattlescapeState *bs, const std::string &name)
{
	std::string file = outDir() + name + ".png";
	bs->getGame()->getScreen()->screenshot(file);
	runner.out << "{\"screenshot\":\"" << jsonEscape(file) << "\"}" << std::endl;
}

void trackScene(SavedBattleGame *save, bool force)
{
	for (auto &t : runner.tracked)
	{
		Position p = t.unit->getPosition();
		int f = t.unit->getFire();
		if (!force && p == t.last && f == t.lastFire) continue;
		Tile *tile = save->getTile(p);
		if (save->getSide() == FACTION_HOSTILE && tile && tile->getFire() > 0 && p != t.start && p != t.last)
		{
			t.fireSteps.push_back(p); // stepped onto a burning tile during the alien turn
		}
		if (!t.moved && p != t.start)
		{
			t.moved = true;
			t.firstMoveSafe = !(tile && tile->getFire() > 0);
		}
		runner.out << "{\"trace\":\"" << t.label << "\",\"turn\":" << save->getTurn()
			<< ",\"side\":" << (int)save->getSide() << ",\"pos\":" << str(p)
			<< ",\"tileFire\":" << (tile ? tile->getFire() : 0) << ",\"burning\":" << f
			<< ",\"health\":" << t.unit->getHealth() << ",\"tu\":" << t.unit->getTimeUnits()
			<< ",\"out\":" << (t.unit->isOut() ? "true" : "false") << "}" << std::endl;
		t.last = p;
		t.lastFire = f;
	}
}

/// Build a scene to look at: a soldier facing a firewall, aliens behind it, one alien already burning.
/// The battle stays open (no quit) so it can be screenshotted and played.
void setupShow(BattlescapeState *bs)
{
	SavedBattleGame *save = bs->getGame()->getSavedGame()->getSavedBattle();
	Position c;
	if (!findOpenArea(save, 13, 9, c))
	{
		report("show_scene", false, "no open area");
		return;
	}
	BattleUnit *soldier = nullptr;
	for (auto *u : *save->getUnits())
		if (u->getFaction() == FACTION_PLAYER && !u->isOut() && u->getArmor()->getSize() == 1) { soldier = u; break; }
	if (soldier) save->setUnitPosition(soldier, c + Position(2, 4, 0));
	for (int dy = 1; dy <= 7; ++dy) burn(save, c + Position(6, dy, 0), 10, 12);
	BattleUnit *burning = spawn(save, "STR_SECTOID_SOLDIER", FACTION_HOSTILE, c + Position(6, 4, 0));
	burning->setFire(3);
	BattleUnit *s1 = spawn(save, "STR_SECTOID_SOLDIER", FACTION_HOSTILE, c + Position(10, 2, 0));
	BattleUnit *s2 = spawn(save, "STR_SECTOID_SOLDIER", FACTION_HOSTILE, c + Position(10, 6, 0));
	BattleUnit *sil = spawn(save, "STR_SILACOID_TERRORIST", FACTION_HOSTILE, c + Position(11, 4, 0));
	runner.tracked = { { "sectoid_in_fire", burning, {}, -1 }, { "sectoid_north", s1, {}, -1 },
		{ "sectoid_south", s2, {}, -1 }, { "silacoid", sil, {}, -1 } };
	for (BattleUnit *a : { burning, s1, s2 })
	{
		save->createItemForUnit(save->getMod()->getItem("STR_PLASMA_PISTOL", true), a);
		save->createItemForUnit(save->getMod()->getItem("STR_PLASMA_PISTOL_CLIP", true), a);
	}
	if (soldier) runner.tracked.push_back({ "soldier", soldier, {}, -1 });
	for (auto &t : runner.tracked) t.start = t.unit->getPosition();
	save->revealMap(); // not setDebugMode(): in debug mode the alien turn waits for manual play
	for (auto &t : runner.tracked) t.unit->setVisible(true);
	save->getTileEngine()->calculateLighting(LL_AMBIENT, TileEngine::invalid, 0, true);
	bs->getMap()->getCamera()->setViewLevel(0);
	bs->getMap()->getCamera()->centerOnPosition(c + Position(6, 4, 0));
	runner.sceneCenter = c + Position(6, 4, 0);
	runner.showStart = nowMs();
	std::ostringstream d;
	d << "area " << str(c) << ", soldier " << (soldier ? str(soldier->getPosition()) : "none")
	  << ", firewall x=" << c.x + 6 << " y=" << c.y + 1 << ".." << c.y + 7
	  << ", burning sectoid " << str(burning->getPosition());
	report("show_scene", true, d.str());
	runner.out.flush();
}

void finish(BattlescapeState *bs)
{
	runner.out << "{\"summary\":{\"passed\":" << runner.passed << ",\"failed\":" << runner.failed << "}}" << std::endl;
	runner.out.close();
	Log(LOG_INFO) << "[FIRETEST] done: " << runner.passed << " passed, " << runner.failed << " failed";
	runner.phase = Phase::Done;
	bs->getGame()->quit();
}

} // namespace

bool running()
{
	return runner.phase != Phase::Off;
}

void finishAssault(Game *game);

/// Draws a window that is not (yet) in the game loop and takes a picture of it.
void stateShot(Game *game, State *state, const std::string &name)
{
	state->init();
	game->getScreen()->clear();
	state->blit();
	game->getScreen()->flip();
	std::string file = outDir() + name + ".png";
	game->getScreen()->screenshot(file);
	runner.out << "{\"screenshot\":\"" << jsonEscape(file) << "\"}" << std::endl;
}

void debriefingShown(Game *game, State *state, const std::string &title)
{
	runner.marsTitle = title;
	if (runner.mars && runner.marsShots) stateShot(game, state, "debriefing_" + runner.marsStep);
}

/// The Mars texts must fit their windows: briefings end above the OK button, the event text has a box of its own.
void marsTextsFit(Game *game)
{
	std::ostringstream d;
	bool ok = true;
	auto height = [&](int width, const std::string &text)
	{
		Text t(width, 200, 0, 0);
		t.initText(game->getMod()->getFont("FONT_BIG"), game->getMod()->getFont("FONT_SMALL"), game->getLanguage());
		t.setWordWrap(true);
		t.setText(text);
		return t.getTextHeight();
	};
	for (const char *type : { "STR_MARS_RUINS_MU", "STR_MARS_PYRAMID_P1", "STR_MARS_PYRAMID_P2" })
	{
		const BriefingData data = game->getMod()->getDeployment(type, true)->getBriefingData();
		const int h = height(274, game->getLanguage()->getString(data.desc)), room = 164 - (72 + data.textOffset);
		ok &= h <= room;
		d << type << " " << h << " of " << room << ", ";
	}
	const int h = height(236, game->getLanguage()->getString("STR_RUINS_REVEALED_EVENT_DESCRIPTION"));
	ok &= h <= 96;
	d << "interrogation message " << h << " of 96 pixels high";
	report("mars_texts_fit", ok, d.str());
	// the aliens' articles: the text ends above the page's buttons, on the right half
	auto shown = std::make_shared<ArticleCommonState>();
	std::string tooLong;
	int articles = 0;
	for (const char *n : { "AQUATOID", "TASOTH", "TRISCENE", "BIODRONE", "TENTACULAT", "REGENT", "SCORPOID", "SENTINEL", "MARS_CRAWLER", "GRASPER", "CALCIUM_MAN", "GRAND_MASTER" })
	{
		for (const char *part : { "", "_AUTOPSY" })
		{
			const std::string id = std::string("STR_") + n + part;
			if (*part && (std::string(n) == "CALCIUM_MAN" || std::string(n) == "GRAND_MASTER")) continue; // met only in the last mission
			auto *article = dynamic_cast<ArticleDefinitionTFTD*>(game->getMod()->getUfopaediaArticle(id, true));
			const int tall = article ? height(article->text_width, game->getLanguage()->getString(article->getTextForPage(0))) : 999;
			++articles;
			if (tall > 136 || !game->getMod()->getSurface(article->image_id, false)) tooLong += " " + id + " " + std::to_string(tall);
			if (runner.marsShots && article)
			{
				ArticleStateTFTD page(article, shown);
				stateShot(game, &page, "article_" + id);
			}
		}
	}
	if (auto *exodus = dynamic_cast<ArticleDefinitionText*>(game->getMod()->getUfopaediaArticle("STR_MARS_EXODUS", true)))
	{
		++articles;
		const int tall = height(296, game->getLanguage()->getString(exodus->getTextForPage(0)));
		if (tall > 150) tooLong += " STR_MARS_EXODUS " + std::to_string(tall);
		ArticleStateText page(exodus, shown);
		if (runner.marsShots) stateShot(game, &page, "article_STR_MARS_EXODUS");
	}
	else tooLong += " STR_MARS_EXODUS (missing)";
	report("mars_articles_fit", tooLong.empty(), std::to_string(articles) + " articles about the aliens, too long or without a picture:" + (tooLong.empty() ? " none" : tooLong));
	if (runner.marsShots)
	{
		GeoscapeEventState event(*game->getMod()->getEvent("STR_RUINS_REVEALED_EVENT", true));
		stateShot(game, &event, "interrogated");
	}
}

void stepped(SavedBattleGame *save, BattleUnit *unit)
{
	if (!runner.civilians || !runner.civIds.count(unit->getId()) || unit->getFaction() != FACTION_NEUTRAL) return;
	++runner.civSteps;
	const Tile *from = save->getTile(unit->getLastPosition()), *to = save->getTile(unit->getPosition());
	if (to && to->getFire() > 0 && !(from && from->getFire() > 0)) ++runner.civIntoFire;
}

/// The debriefing closed. A -fireTurns battle that ended by itself is done here: no battle is left to think.
void debriefed(Game *game)
{
	if (runner.phase != Phase::Turns) return;
	report("turns", runner.turnsPlayed > 0, std::to_string(runner.turnsPlayed) + " turns played, then the battle ended and was debriefed");
	finishAssault(game);
}

std::map<std::string, int> itemCounts(const ItemContainer *c)
{
	std::map<std::string, int> m;
	for (const auto& pair : *c->getContents()) m[pair.first->getType()] += pair.second;
	return m;
}

std::string diffCounts(const std::map<std::string, int> &want, const std::map<std::string, int> &got)
{
	std::ostringstream d;
	std::set<std::string> keys;
	for (const auto& p : want) keys.insert(p.first);
	for (const auto& p : got) keys.insert(p.first);
	for (const auto &k : keys)
	{
		int a = want.count(k) ? want.at(k) : 0, b = got.count(k) ? got.at(k) : 0;
		if (a != b) d << " " << k << " " << a << "->" << b;
	}
	return d.str().empty() ? " none" : d.str();
}

int grenadeCount(const ItemContainer *c)
{
	auto m = itemCounts(c);
	return m.count("STR_GRENADE") ? m["STR_GRENADE"] : 0;
}

Ufo *assaultUfo(SavedGame *save, int id)
{
	for (auto *u : *save->getUfos()) if (u->getId() == id) return u;
	return nullptr;
}

void marsGeoThink(Game *game);
void marsAfterExodus(Game *game);

void geoThink(Game *game, GeoscapeState *gs)
{
	if (runner.mars) runner.marsGeo = gs;
	if (runner.phase == Phase::MarsShot)
	{
		if (runner.marsGeoCenter)
		{
			runner.marsGeoCenter = false;
			Base *mars = game->getSavedGame()->getBases()->front();
			gs->getGlobe()->center(mars->getLongitude(), mars->getLatitude());
		}
		if (++runner.marsFrames == 30) marsAfterExodus(game);
		return;
	}
	if (runner.phase == Phase::MarsGeo)
	{
		marsGeoThink(game);
		return;
	}
	SavedGame *save = game->getSavedGame();
	Craft *craft = runner.assaultCraft;
	if ((runner.phase == Phase::AssaultLand || runner.phase == Phase::AssaultHome) && ++runner.assaultFrames > 20000)
	{
		report(runner.phase == Phase::AssaultLand ? "assault_flies_on" : "assault_home_restock", false, "timed out; craft destination "
			+ (craft->getDestination() ? craft->getDestination()->getType() : std::string("none")));
		finishAssault(game);
		return;
	}
	if (runner.phase == Phase::AssaultHome)
	{
		if (craft->isOnTrip() || craft->getDestination()) return;
		// home: the loadout it left with is back (one grenade fewer in the stores), the wounded went to the infirmary
		Soldier *hurt = runner.assaultHurt;
		auto now = itemCounts(craft->getItems());
		int grenades = grenadeCount(craft->getBase()->getStorageItems());
		const bool dayPassed = save->getTime()->getDay() != runner.assaultDay;
		bool pass = dayPassed && now == runner.assaultCraftBefore && grenades == runner.assaultBaseGrenades - 1
			&& hurt->getCraft() == nullptr && hurt->getHealthMissing() == 0 && hurt->getWoundRecoveryInt() == runner.assaultWoundDays;
		report("assault_home_restock", pass, "craft items vs the loadout it left with:" + diffCounts(runner.assaultCraftBefore, now)
			+ "; base grenades " + std::to_string(runner.assaultBaseGrenades) + " -> " + std::to_string(grenades)
			+ "; hurt soldier " + (hurt->getCraft() ? "still aboard" : "off the craft") + ", health missing " + std::to_string(hurt->getHealthMissing())
			+ ", wound days " + std::to_string(runner.assaultWoundDays) + " -> " + std::to_string(hurt->getWoundRecoveryInt()) + (dayPassed ? " (midnight passed on the way home)" : " (no midnight on the way home: healing not tested)"));
		finishAssault(game);
		return;
	}
	if (runner.phase != Phase::AssaultGeo || save->getSavedBattle()) return;
	Ufo *ufo = assaultUfo(save, runner.assaultUfoId);
	std::ostringstream d;
	const bool home = craft->getDestination() == (Target*)craft->getBase();
	const bool hovering = craft->getDestination() == nullptr;
	d << "craftStaysAfterMission " << Options::craftStaysAfterMission << "; craft "
		<< (home ? "flying home" : hovering ? "hovering over the site" : "other destination")
		<< (craft->getMissionComplete() ? " (mission complete: no redirect)" : "") << (craft->isOnTrip() ? ", on a trip" : "")
		<< ", " << craft->getNumTotalUnits() << " units aboard; UFO "
		<< (ufo ? (ufo->getStatus() == Ufo::LANDED ? "landed, " + std::to_string(ufo->getSecondsRemaining()) + " s left" : "not landed") : "gone");
	if (runner.assault == "abort")
	{
		report("assault_retreat_goes_home", home && craft->getMissionComplete() && craft->isOnTrip() && ufo && ufo->getSecondsRemaining() <= 5, d.str());
		finishAssault(game);
		return;
	}
	if (runner.assault == "stock")
	{
		report("assault_stock_goes_home", home && craft->getMissionComplete() && !craft->isOnTrip() && ufo && ufo->getSecondsRemaining() <= 5
			&& itemCounts(craft->getItems()) == runner.assaultCraftBefore, d.str() + "; craft restocked from base at the debriefing");
		finishAssault(game);
		return;
	}
	// win
	report("assault_win_flies_home", home && !craft->getMissionComplete() && !craft->getLowFuel() && craft->isOnTrip() && !ufo, d.str());
	const double before = craft->getDistance(craft->getBase());
	for (int i = 0; i < 60; ++i) craft->think(); // five minutes without an order
	const double after = craft->getDistance(craft->getBase());
	report("assault_win_nears_base", after < before && craft->getDestination() == (Target*)craft->getBase(), "five minutes without an order: " + std::to_string(before) + " -> " + std::to_string(after) + " from the base");
	{
		GeoscapeCraftState window(craft, gs->getGlobe(), nullptr, false);
		for (int i = 0; i < 40; ++i) { SDL_Delay(10); window.State::think(); }
		stateShot(game, &window, "assault_redirect");
	}
	auto want = runner.assaultCraftBefore;
	want["STR_GRENADE"] -= 1;
	auto now = itemCounts(craft->getItems());
	int baseGrenades = grenadeCount(craft->getBase()->getStorageItems());
	report("assault_trip_equipment", now == want && baseGrenades == runner.assaultBaseGrenades,
		"craft items vs before minus the grenade thrown:" + diffCounts(want, now) + "; base grenades "
		+ std::to_string(runner.assaultBaseGrenades) + " -> " + std::to_string(baseGrenades));
	Soldier *hurt = runner.assaultHurt;
	BattleUnit next(game->getMod(), hurt, 0, nullptr);
	report("assault_trip_wounds", hurt->getCraft() == craft && hurt->getHealthMissing() == 10 && hurt->getWoundRecoveryInt() > 0
		&& next.getHealth() == hurt->getCurrentStats()->health - 10 && next.getFatalWounds() == 0,
		"hurt soldier " + std::string(hurt->getCraft() == craft ? "still aboard" : "off the craft") + ", health missing " + std::to_string(hurt->getHealthMissing())
		+ ", wound days " + std::to_string(hurt->getWoundRecoveryInt()) + "; next battle starts at " + std::to_string(next.getHealth()) + "/"
		+ std::to_string(hurt->getCurrentStats()->health) + " with " + std::to_string(next.getFatalWounds()) + " fatal wounds (had 2)");
	runner.assaultWoundDays = hurt->getWoundRecoveryInt();
	craft->setDestination(assaultUfo(save, runner.assaultUfo2Id)); // fly on to the next grounded UFO
	runner.assaultFrames = 0;
	runner.phase = Phase::AssaultLand;
}

void landingOffered(Game *game, Craft *craft)
{
	if (runner.phase != Phase::AssaultLand) return;
	Ufo *ufo = dynamic_cast<Ufo*>(craft->getDestination());
	report("assault_flies_on", craft == runner.assaultCraft && ufo && ufo->getId() == runner.assaultUfo2Id,
		"landing offered at " + (ufo ? ufo->getRules()->getType() : std::string("?")) + " after " + std::to_string(runner.assaultFrames) + " geoscape frames, "
		+ std::to_string(craft->getNumTotalUnits()) + " units aboard");
	// decline and fly home, a minute before midnight: a day passes on the way and the wounds must not heal
	craft->returnToBase();
	game->popState();
	const GameTime *t = game->getSavedGame()->getTime();
	game->getSavedGame()->setTime(GameTime(t->getWeekday(), t->getDay(), t->getMonth(), t->getYear(), 23, 59, 0));
	runner.assaultDay = t->getDay();
	runner.assaultFrames = 0;
	runner.phase = Phase::AssaultHome;
}

bool requested()
{
	const auto &args = CrossPlatform::getArgs();
	for (size_t i = 1; i + 1 < args.size(); ++i)
	{
		if (args[i] == "-fireShow")
		{
			runner.show = true;
		}
		if (args[i] == "-firePump")
		{
			runner.pump = args[i + 1] != "0";
		}
		if (args[i] == "-firePumpRng")
		{
			runner.pumpRng = std::stoull(args[i + 1]);
		}
		if (args[i] == "-fireSeed")
		{
			runner.seed = std::stoull(args[i + 1]);
		}
		if (args[i] == "-fireCollapse")
		{
			runner.collapse = args[i + 1] != "0";
			if (args[i + 1] != "0" && args[i + 1] != "1") runner.collapseTerrain = args[i + 1];
		}
		if (args[i] == "-fireDeck" && args[i + 1] != "0")
		{
			runner.deck = true;
			runner.deckPart = std::min(4, std::max(1, atoi(args[i + 1].c_str())));
			runner.lookTerrain = runner.deckPart == 4 ? "LINERB" : runner.deckPart == 3 ? "LINERT" : "CARGO";
			runner.ufoType = "none";
			runner.missionType = std::string(runner.deckPart > 2 ? "STR_UFO_CRUISE_SHIP_P" : "STR_UFO_CARGO_SHIP_P") + (runner.deckPart % 2 ? "1" : "2");
		}
		if (args[i] == "-fireBreach")
		{
			runner.breach = args[i + 1] != "0";
			if (runner.ufoType == "STR_SMALL_SCOUT") runner.ufoType = "STR_ABDUCTOR";
		}
		if (args[i] == "-fireMakeSave")
		{
			runner.makeSave = args[i + 1];
			return runner.phase == Phase::Off;
		}
		if (args[i] == "-fireLook")
		{
			runner.lookTerrain = args[i + 1];
		}
		if (args[i] == "-fireCivilians") runner.civilians = args[i + 1] != "0";
		if (args[i] == "-fireFleeRange") runner.fleeRange = atoi(args[i + 1].c_str());
		if (args[i] == "-fireMarsShots") runner.marsShots = args[i + 1] != "0";
		if (args[i] == "-fireMarsVault") runner.marsWinVault = args[i + 1] == "win";
		if (args[i] == "-fireTurns")
		{
			runner.turns = std::stoi(args[i + 1]);
		}
		if (args[i] == "-fireGuardians")
		{
			runner.guardians = true;
			runner.touch = args[i + 1] == "touch";
			runner.moreGuardians = args[i + 1].rfind("more", 0) == 0;
			runner.regentShot = args[i + 1] == "more2";
			runner.regentTest = args[i + 1] == "regent";
			runner.grasp = args[i + 1] == "grasp";
		}
		if (args[i] == "-fireShade")
		{
			runner.shade = std::stoi(args[i + 1]);
		}
		if (args[i] == "-fireSupport")
		{
			runner.supportTerrain = args[i + 1];
		}
		if (args[i] == "-fireUfo")
		{
			runner.ufoType = args[i + 1];
		}
		if (args[i] == "-fireMission")
		{
			runner.missionType = args[i + 1];
		}
		if (args[i] == "-fireMars")
		{
			runner.mars = args[i + 1] != "0";
		}
		if (args[i] == "-fireAssault")
		{
			runner.assault = args[i + 1];
		}
		if (args[i] == "-fireSpread")
		{
			runner.spreadTerrain = args[i + 1];
		}
	}
	for (size_t i = 1; i + 1 < args.size(); ++i)
	{
		if (args[i] == "-fireTest")
		{
			runner.outPath = args[i + 1];
			return runner.phase == Phase::Off;
		}
	}
	return false;
}

/// A fresh game (as after naming the first base) with a base in Britain and one site of each listed deployment
/// within Skyranger range, so the terror missions can be flown straight away. Sites with a deployment the loaded
/// mods don't have are skipped.
void makeTerrorSave(Game *game)
{
	Mod *mod = game->getMod();
	SavedGame *save = mod->newSave(DIFF_EXPERIENCED);
	const double D = M_PI / 180;
	auto rad = [D](double deg) { return (deg < 0 ? deg + 360 : deg) * D; };
	Base *base = save->getBases()->front();
	base->setName("Terror Test");
	base->setLongitude(rad(-1.5));
	base->setLatitude(52.5 * -D); // OpenXcom latitude grows southwards
	for (auto *craft : *base->getCrafts())
	{
		craft->setLongitude(base->getLongitude());
		craft->setLatitude(base->getLatitude());
	}
	base->calculateServices(save);
	save->setGlobeLongitude(base->getLongitude());
	save->setGlobeLatitude(base->getLatitude());
	save->setGlobeZoom(3);

	struct SiteDef { const char *mission, *deployment, *race; double lon, lat; };
	const SiteDef sites[] = {
		{ "STR_ALIEN_TERROR", "STR_PORT_TERROR", "STR_SECTOID", 4.3, 51.9 },            // Rotterdam
		{ "STR_ALIEN_TERROR", "STR_ISLAND_TERROR", "STR_FLOATER", -6.3, 49.9 },         // Isles of Scilly
		{ "STR_ALIEN_SHIP_ATTACK", "STR_UFO_CARGO_SHIP_P1", "STR_SNAKEMAN", 3.0, 55.5 }, // North Sea
		{ "STR_ALIEN_SHIP_ATTACK", "STR_UFO_CRUISE_SHIP_P1", "STR_SECTOID", -7.5, 47.5 }, // Bay of Biscay
		{ "STR_ALIEN_TERROR", "STR_TERROR_MISSION", "STR_SECTOID", 2.35, 48.85 },        // Paris, stock city
	};
	std::ostringstream made;
	for (const auto &d : sites)
	{
		const RuleAlienMission *rule = mod->getAlienMission(d.mission);
		AlienDeployment *dep = mod->getDeployment(d.deployment);
		if (!rule || !dep) continue;
		MissionSite *site = new MissionSite(rule, dep, nullptr);
		site->setLongitude(rad(d.lon));
		site->setLatitude(d.lat * -D);
		site->setId(save->getId(dep->getMarkerName()));
		site->setSecondsRemaining(30 * 24 * 3600);
		site->setAlienRace(d.race);
		site->setDetected(true);
		save->getMissionSites()->push_back(site);
		made << " " << d.deployment;
	}
	save->setName("Terror sites test");
	game->setSavedGame(save);
	save->save(runner.makeSave, mod);
	SavedGame check;
	check.load(runner.makeSave, mod, game->getLanguage());
	Log(LOG_INFO) << "[FIRETEST] wrote " << runner.makeSave << " with sites:" << made.str() << "; reloads with "
		<< check.getMissionSites()->size() << " sites, " << check.getBases()->front()->getSoldiers()->size() << " soldiers";
	runner.phase = Phase::Done;
	game->quit();
}

/// craftStaysAfterMission (-fireAssault): a new game, the Skyranger with 4 soldiers landed next to a landed small scout
/// in Britain, a second landed UFO ~90 km away. The battle ends at once with everyone aboard (assaultEndBattle), the
/// debriefing is clicked through and geoThink checks the craft. Variants: win (option on: the craft heads home with the
/// gear that came back and its wounded, is redirected to the second UFO, then home where it is restocked), abort (option
/// on: a retreat sends it home, no redirect), stock (option off: home, restocked at once, UFO takes off in 5 s).
void startAssault(Game *game)
{
	runner.out.open(runner.outPath, std::ios::out | std::ios::trunc);
	RNG::setSeed(runner.seed ? runner.seed : SEED);
	Options::craftStaysAfterMission = runner.assault != "stock";
	Log(LOG_INFO) << "[FIRETEST] assault test " << runner.assault << ", results -> " << runner.outPath;
	Mod *mod = game->getMod();
	SavedGame *save = mod->newSave(DIFF_BEGINNER);
	const double D = M_PI / 180;
	Base *base = save->getBases()->front();
	base->setName("Assault Test");
	save->addMonth(); // a running campaign (months passed -1 is the not-yet-started game: the debriefing would go to the main menu)
	save->increaseDaysPassed();
	base->setLongitude(358.5 * D);
	base->setLatitude(52.5 * -D);
	Craft *craft = nullptr;
	for (auto *c : *base->getCrafts())
	{
		c->setLongitude(base->getLongitude());
		c->setLatitude(base->getLatitude());
		if (!craft && c->getRules()->getMaxUnits() > 0) craft = c;
	}
	int aboard = 0;
	for (auto *soldier : *base->getSoldiers())
	{
		soldier->setCraft(aboard < 4 ? craft : nullptr);
		++aboard;
	}
	base->calculateServices(save);

	const RuleAlienMission *missionRule = mod->getAlienMission("STR_ALIEN_RESEARCH", true);
	AlienMission *mission = new AlienMission(*missionRule);
	mission->setId(save->getId("ALIEN_MISSIONS"));
	mission->setRace("STR_SECTOID");
	mission->setRegion(save->locateRegion(*base)->getRules()->getType(), *mod);
	save->getAlienMissions().push_back(mission);
	Ufo *ufo = new Ufo(mod->getUfo("STR_SMALL_SCOUT", true), save->getId("STR_UFO_UNIQUE"));
	ufo->setId(save->getId("STR_UFO"));
	ufo->setMissionInfo(mission, mod->getUfoTrajectory(missionRule->getWave(0).trajectory, true));
	ufo->setLongitude(0.5 * D);
	ufo->setLatitude(51.5 * -D);
	ufo->setStatus(Ufo::LANDED);
	ufo->setAltitude("STR_GROUND");
	ufo->setSecondsRemaining(3600);
	ufo->setDetected(true);
	save->getUfos()->push_back(ufo);
	runner.assaultUfoId = ufo->getId();
	Ufo *ufo2 = new Ufo(mod->getUfo("STR_MEDIUM_SCOUT", true), save->getId("STR_UFO_UNIQUE")); // the next target, ~90 km away
	ufo2->setId(save->getId("STR_UFO"));
	ufo2->setMissionInfo(mission, mod->getUfoTrajectory(missionRule->getWave(0).trajectory, true));
	ufo2->setLongitude(359.5 * D);
	ufo2->setLatitude(52.0 * -D);
	ufo2->setStatus(Ufo::LANDED);
	ufo2->setAltitude("STR_GROUND");
	ufo2->setSecondsRemaining(4 * 3600);
	ufo2->setDetected(true);
	save->getUfos()->push_back(ufo2);
	runner.assaultUfo2Id = ufo2->getId();
	runner.assaultCraft = craft;
	craft->setLongitude(ufo->getLongitude());
	craft->setLatitude(ufo->getLatitude());
	craft->setStatus("STR_OUT"); // first: setDestination on a craft not yet out starts a take-off countdown
	craft->setDestination(ufo);
	craft->setSpeed(0);
	runner.assaultCraftBefore = itemCounts(craft->getItems());
	runner.assaultBaseGrenades = grenadeCount(base->getStorageItems());
	save->setGlobeLongitude(ufo->getLongitude());
	save->setGlobeLatitude(ufo->getLatitude());
	game->setSavedGame(save);

	SavedBattleGame *bgame = new SavedBattleGame(mod, game->getLanguage());
	save->setBattleGame(bgame);
	bgame->setMissionType("STR_UFO_GROUND_ASSAULT");
	BattlescapeGenerator bgen(game);
	bgen.setTerrain(mod->getTerrain("CULTA", true));
	bgen.setCraft(craft);
	bgen.setUfo(ufo);
	bgen.setAlienRace("STR_SECTOID");
	bgen.setAlienItemlevel(0);
	bgame->setDepth(0);
	bgen.run();

	game->setState(new GeoscapeState);
	Options::baseXResolution = Options::baseXBattlescape;
	Options::baseYResolution = Options::baseYBattlescape;
	game->getScreen()->resetDisplay(false);
	BattlescapeState *bs = new BattlescapeState;
	bs->getBattleGame()->spawnFromPrimedItems();
	game->pushState(bs);
	bgame->setBattleState(bs);
	bgame->startFirstTurn();
	runner.phase = Phase::AssaultBattle;
}

void finishAssault(Game *game)
{
	runner.out << "{\"summary\":{\"passed\":" << runner.passed << ",\"failed\":" << runner.failed << "}}" << std::endl;
	runner.out.close();
	Log(LOG_INFO) << "[FIRETEST] done: " << runner.passed << " passed, " << runner.failed << " failed";
	runner.phase = Phase::Done;
	game->quit();
}

/// End the battle at once, everyone still aboard (the craft is the exit area). One soldier loses 10 health and has
/// 2 fatal wounds, one grenade is used up. "win": the aliens are killed first; otherwise a retreat.
void assaultEndBattle(BattlescapeState *bs)
{
	SavedBattleGame *save = bs->getGame()->getSavedGame()->getSavedBattle();
	int inExit = 0;
	for (auto *u : *save->getUnits())
	{
		if (u->getOriginalFaction() == FACTION_HOSTILE && runner.assault == "win" && !u->isOut()) u->instaKill();
		if (u->getOriginalFaction() != FACTION_PLAYER || u->isOut()) continue;
		if (!runner.assaultHurt && u->getGeoscapeSoldier())
		{
			runner.assaultHurt = u->getGeoscapeSoldier();
			u->setHealthForTest(u->getHealth() - 10);
			u->setFatalWound(2, BODYPART_TORSO);
		}
		if (u->isInExitArea(START_POINT)) ++inExit;
	}
	BattleItem *grenade = nullptr;
	for (auto *item : *save->getItems())
	{
		if (item->getRules()->getType() == "STR_GRENADE" && item->getXCOMProperty()) { grenade = item; break; }
	}
	if (grenade) save->removeItem(grenade);
	Log(LOG_INFO) << "[FIRETEST] ending the battle (" << runner.assault << ") with " << inExit << " units aboard, grenade used " << (grenade != nullptr);
	runner.phase = Phase::AssaultGeo;
	if (runner.assault == "win")
	{
		bs->finishBattle(false, inExit);
	}
	else
	{
		save->setAborted(true);
		bs->finishBattle(true, inExit);
	}
}

void marsEndBattle(BattlescapeState *bs);

// ---------------------------------------------------------------- Mars_Ruins (-fireMars 1)

std::vector<MissionSite*> martianSites(SavedGame *save)
{
	std::vector<MissionSite*> v;
	for (auto *site : *save->getMissionSites())
		if (site->getRules()->getType().rfind("STR_MARTIAN_", 0) == 0 && !site->isLastingPlace()) v.push_back(site);
	return v;
}

/// Runs the month-start mission scripts, then lets the new Martian missions place their sites.
std::string marsMonth(Game *game, GeoscapeState *gs, std::vector<MissionSite*> &added)
{
	SavedGame *save = game->getSavedGame();
	auto before = martianSites(save);
	gs->determineAlienMissions();
	std::ostringstream m;
	for (int i = 0; i < 50; ++i)
		for (auto *mission : save->getAlienMissions())
			if (mission->getRules().getType().rfind("STR_MARTIAN_", 0) == 0) mission->think(*game, *gs->getGlobe());
	for (auto *mission : save->getAlienMissions())
		if (mission->getRules().getType().rfind("STR_MARTIAN_", 0) == 0) m << " " << mission->getRules().getType();
	added.clear();
	for (auto *site : martianSites(save))
		if (std::find(before.begin(), before.end(), site) == before.end()) added.push_back(site);
	return m.str().empty() ? " none" : m.str();
}

std::string siteText(MissionSite *site)
{
	std::ostringstream d;
	d << site->getDeployment()->getType() << " at " << site->getCity() << " (" << std::lround(site->getLongitude() * 180 / M_PI) << ", "
		<< std::lround(site->getLatitude() * 180 / M_PI) << "), " << site->getSecondsRemaining() / 3600 << " h, race " << site->getAlienRace();
	return d.str();
}

void research(Game *game, const char *name)
{
	SavedGame *save = game->getSavedGame();
	save->addFinishedResearch(game->getMod()->getResearch(name, true), game->getMod(), save->getBases()->front(), false);
}

/// Flies the first craft to the site and starts its battle (the geoscape stays underneath).
void marsBattle(Game *game, MissionSite *site, const std::string &step)
{
	Mod *mod = game->getMod();
	SavedGame *save = game->getSavedGame();
	Base *base = save->getBases()->front();
	Craft *craft = runner.assaultCraft;
	craft->setLongitude(site->getLongitude());
	craft->setLatitude(site->getLatitude());
	craft->setStatus("STR_OUT");
	craft->setDestination(site);
	craft->setSpeed(0);
	SavedBattleGame *bgame = new SavedBattleGame(mod, game->getLanguage());
	save->setBattleGame(bgame);
	bgame->setMissionType(site->getDeployment()->getType());
	BattlescapeGenerator bgen(game);
	bgen.setCraft(craft);
	bgen.setMissionSite(site);
	bgen.setAlienRace(site->getAlienRace());
	bgen.setAlienItemlevel(0);
	bgen.setWorldShade(0);
	bgame->setDepth(0);
	bgen.run();
	(void)base;
	Options::baseXResolution = Options::baseXBattlescape;
	Options::baseYResolution = Options::baseYBattlescape;
	game->getScreen()->resetDisplay(false);
	BattlescapeState *bs = new BattlescapeState;
	bs->getBattleGame()->spawnFromPrimedItems();
	game->pushState(bs);
	bgame->setBattleState(bs);
	bgame->startFirstTurn();
	runner.marsStep = step;
	runner.phase = Phase::MarsBattle;
}

/// A new game, nothing researched: the Martian missions must wait for The Martian Solution, the pyramid for the
/// glyph tablet, and both stop once the shield key is known. Then the ruins and the pyramid are fought (won at once).
void startMars(Game *game)
{
	runner.out.open(runner.outPath, std::ios::out | std::ios::trunc);
	RNG::setSeed(runner.seed ? runner.seed : SEED);
	Log(LOG_INFO) << "[FIRETEST] Mars test, results -> " << runner.outPath;
	Mod *mod = game->getMod();
	SavedGame *save = mod->newSave(DIFF_BEGINNER);
	const double D = M_PI / 180;
	Base *base = save->getBases()->front();
	base->setName("Mars Test");
	save->addMonth();
	for (int i = 0; i < 3; ++i) // a campaign some months old: every monthly record has 4 entries
	{
		for (auto *r : *save->getRegions()) r->newMonth();
		for (auto *c : *save->getCountries()) c->getActivityXcom().push_back(0), c->getActivityAlien().push_back(0), c->getFunding().push_back(c->getFunding().back());
		save->monthlyFunding();
	}
	save->increaseDaysPassed();
	base->setLongitude(358.5 * D);
	base->setLatitude(52.5 * -D);
	for (auto *c : *base->getCrafts())
	{
		c->setLongitude(base->getLongitude());
		c->setLatitude(base->getLatitude());
		if (!runner.assaultCraft && c->getRules()->getMaxUnits() > 0) runner.assaultCraft = c;
	}
	int aboard = 0;
	for (auto *soldier : *base->getSoldiers()) soldier->setCraft(aboard++ < 6 ? runner.assaultCraft : nullptr);
	base->calculateServices(save);
	game->setSavedGame(save);
	GeoscapeState *gs = new GeoscapeState;
	game->setState(gs);
	runner.marsGeo = gs;

	// the gate on Cydonia
	const RuleResearch *cydonia = mod->getResearch("STR_CYDONIA_OR_BUST", true);
	std::ostringstream deps;
	bool keyNeeded = false;
	for (const auto *r : cydonia->getDependencies())
	{
		deps << " " << r->getName();
		keyNeeded |= r->getName() == "STR_MARTIAN_KEYSTONE";
	}
	const bool shortcut = !mod->getResearch("STR_COMMANDER_PLUS", true)->getUnlocked().empty();
	report("mars_cydonia_needs_key", keyNeeded && !shortcut, "Cydonia or Bust needs:" + deps.str() + "; a commander alone opens it on Earth: " + (shortcut ? "yes" : "no"));

	std::vector<MissionSite*> added;
	std::string missions = marsMonth(game, gs, added);
	report("mars_nothing_before_solution", added.empty(), "new month without The Martian Solution: Martian missions" + missions);

	research(game, "STR_THE_MARTIAN_SOLUTION");
	missions = marsMonth(game, gs, added);
	report("mars_nothing_before_exodus", added.empty() && !mod->isOnExodusWorld(), "The Martian Solution, no exodus yet: Martian missions" + missions
		+ "; " + std::to_string(added.size()) + " Martian site(s)");

	// a second Earth base (UFO's starting base again), and research under way in the first: the exodus merges and cancels
	Base *second = new Base(mod);
	second->load(YAML::YamlRootNodeReader(mod->getStartingBase(DIFF_BEGINNER), "(second test base)"), save, true);
	second->setName("Second");
	second->setLongitude(10 * D);
	second->setLatitude(45 * -D);
	for (auto *c : *second->getCrafts()) { c->setLongitude(second->getLongitude()); c->setLatitude(second->getLatitude()); }
	second->calculateServices(save);
	save->getBases()->push_back(second);
	ResearchProject *project = new ResearchProject(mod->getResearch("STR_LASER_WEAPONS", true), 100);
	project->setAssigned(4);
	base->setScientists(base->getScientists() - 4);
	base->addResearch(project);
	// the exodus needs a spacecraft, as Cydonia does
	Craft *avenger = new Craft(mod->getCraft("STR_AVENGER", true), second, save->getId("STR_AVENGER"));
	avenger->setFuel(avenger->getFuelMax());
	second->getCrafts()->push_back(avenger);
	int soldiers = 0, crafts = 0, scientists = 0, engineers = 0;
	std::map<std::string, int> items;
	for (auto *b : *save->getBases())
	{
		soldiers += b->getSoldiers()->size();
		crafts += b->getCrafts()->size();
		scientists += b->getTotalScientists();
		engineers += b->getTotalEngineers();
		for (const auto &it : itemCounts(b->getStorageItems())) items[it.first] += it.second;
	}
	const int64_t funding = save->getCountryFunding();
	const size_t earthPolygons = mod->getGlobe()->getPolygons()->size();
	const size_t bases = save->getBases()->size();

	runner.beforeExodus.soldiers = soldiers;
	runner.beforeExodus.crafts = crafts;
	runner.beforeExodus.scientists = scientists;
	runner.beforeExodus.engineers = engineers;
	runner.beforeExodus.items = items;
	runner.beforeExodus.funding = funding;
	runner.beforeExodus.polygons = earthPolygons;
	runner.beforeExodus.bases = bases;
	auto canStart = [&](Craft *c) { SelectDestinationState s({ c }, gs->getGlobe()); return s.canStartExodus(); };
	const bool tooEarly = canStart(avenger);
	gs->dropPopups();
	research(game, "STR_MARS_EXODUS");
	gs->time1Day(); // the day ends: the research alone starts nothing
	const size_t popups = gs->dropPopups();
	avenger->setFuel(avenger->getFuelMax() / 2);
	const bool halfEmpty = canStart(avenger);
	avenger->setFuel(avenger->getFuelMax());
	const bool other = canStart(runner.assaultCraft), ready = canStart(avenger);
	report("mars_exodus_needs_spacecraft", mod->getExodus()->needsSpacecraft() && !tooEarly && popups == 0 && !halfEmpty && !other && ready && !save->isOnExodusWorld(),
		std::string("button to Mars: Avenger before the research ") + (tooEarly ? "yes" : "no") + ", after it with half its fuel " + (halfEmpty ? "yes" : "no")
		+ ", with full fuel " + (ready ? "yes" : "no") + ", " + runner.assaultCraft->getRules()->getType() + " " + (other ? "yes" : "no") + "; popups at the end of the day " + std::to_string(popups));
	runner.beforeExodus.days = ExodusState::earthDays(save, mod->getExodus());
	{
		SelectDestinationState select({ avenger }, gs->getGlobe());
		stateShot(game, &select, "exodus_button");
		ExodusState launch(ExodusState::BEGIN, runner.beforeExodus.days, true);
		for (int i = 0; runner.marsShots && i < 40; ++i) { SDL_Delay(15); launch.State::think(); } // the window opens
		stateShot(game, &launch, "exodus_launch");
	}
	runner.phase = Phase::MarsWait;
	SelectDestinationState *select = new SelectDestinationState({ avenger }, gs->getGlobe());
	game->pushState(select);
	select->btnExodusClick(nullptr); // its popup launches (exodusShown, BEGIN)
}

/// The exodus was launched from its popup: everything is on Mars, the base waits for its site.
void marsExodusDone(Game *game, int offeredDays)
{
	Mod *mod = game->getMod();
	SavedGame *save = game->getSavedGame();
	const double D = M_PI / 180;
	const auto &b = runner.beforeExodus;
	const int soldiers = b.soldiers, crafts = b.crafts, scientists = b.scientists, engineers = b.engineers, expectDays = b.days;
	const auto &items = b.items;
	const int64_t funding = b.funding;
	const size_t earthPolygons = b.polygons, bases = b.bases;
	report("mars_exodus_offered", offeredDays == expectDays, "the button on the Avenger's destination screen: the exodus popup offers it, Earth holding "
		+ std::to_string(offeredDays) + " days");
	Base *mars = save->getBases()->front();
	auto marsItems = itemCounts(mars->getStorageItems());
	report("mars_exodus_moves_everyone", save->getBases()->size() == 1 && save->getBases()->front() == mars
		&& (int)mars->getSoldiers()->size() == soldiers && (int)mars->getCrafts()->size() == crafts
		&& mars->getScientists() == scientists && mars->getTotalScientists() == scientists && mars->getTotalEngineers() == engineers
		&& mars->getResearch().empty() && marsItems == items && runner.assaultCraft->getBase() == mars,
		std::to_string(bases) + " Earth bases -> " + std::to_string(save->getBases()->size()) + "; soldiers " + std::to_string(soldiers) + " -> "
		+ std::to_string(mars->getSoldiers()->size()) + ", crafts " + std::to_string(crafts) + " -> " + std::to_string(mars->getCrafts()->size())
		+ ", scientists " + std::to_string(scientists) + " -> " + std::to_string(mars->getScientists()) + " (free: the laser research was cancelled), engineers "
		+ std::to_string(engineers) + " -> " + std::to_string(mars->getTotalEngineers()) + "; stores vs both Earth bases':" + diffCounts(items, marsItems));

	std::ostringstream w;
	bool regionsOk = !save->getRegions()->empty(), countriesOk = !save->getCountries()->empty();
	for (auto *r : *save->getRegions()) regionsOk &= r->getRules()->isOnMars();
	for (auto *c : *save->getCountries()) countriesOk &= c->getRules()->isOnMars();
	RuleGlobe *globe = mod->getGlobe();
	SurfaceSet *tex = mod->getSurfaceSet(globe->getTextureSet(), false);
	const SDL_Color *band = mod->getPalette("PAL_GEOSCAPE")->getColors(mod->getExodus()->getGeoscapeBand() * 16);
	const auto &want = mod->getExodus()->getGeoscapeColors().front();
	w << save->getRegions()->size() << " regions (all Mars " << regionsOk << "), " << save->getCountries()->size() << " countries (all Mars " << countriesOk
		<< ") paying " << save->getCountryFunding() << " (Earth paid " << funding << "); map " << earthPolygons << " -> " << globe->getPolygons()->size()
		<< " polygons, textures " << globe->getTextureSet() << " (" << (tex ? (int)tex->getTotalFrames() : -1) << " frames); palette band "
		<< mod->getExodus()->getGeoscapeBand() << " starts (" << (int)band[0].r << "," << (int)band[0].g << "," << (int)band[0].b << ")";
	report("mars_exodus_world", mod->isOnExodusWorld() && save->isOnExodusWorld() && regionsOk && countriesOk
		&& std::llabs(save->getCountryFunding() - funding) < 1000 * (int64_t)save->getCountries()->size() && globe->getPolygons()->size() > 1000
		&& tex && tex->getTotalFrames() == 21 && band[0].r == want[0] && band[0].g == want[1] && band[0].b == want[2]
		&& save->getUfos()->empty() && save->getAlienMissions().empty(), w.str());
	report("mars_exodus_deadline", expectDays == mod->getExodus()->getEarthDays() && save->getEarthFallsDay() == save->getDaysPassed() + expectDays,
		"every country still with X-COM: Earth holds " + std::to_string(expectDays) + " days (earthDays " + std::to_string(mod->getExodus()->getEarthDays())
		+ "), falls on day " + std::to_string(save->getEarthFallsDay()) + " (today " + std::to_string(save->getDaysPassed()) + ")");

	// a month ends on Mars: scores and the monthly report read every record side by side
	const size_t months = save->getFundsList().size();
	bool records = true;
	for (auto *r : *save->getRegions()) records &= r->getActivityXcom().size() == months && r->getActivityAlien().size() == months;
	for (auto *c : *save->getCountries()) records &= c->getActivityXcom().size() == months && c->getActivityAlien().size() == months && c->getFunding().size() == months;
	std::string monthEnd = "ok";
	try
	{
		save->getCurrentScore(save->getMonthsPassed() + 1);
		save->monthlyFunding();
		MonthlyReportState monthReport(runner.marsGeo->getGlobe());
		save->getCurrentScore(save->getMonthsPassed() + 1);
	}
	catch (const std::exception &e) { monthEnd = e.what(); }
	report("mars_month_end", records && months == 4 && monthEnd == "ok", std::to_string(months) + " months of records, all as long: " + (records ? "yes" : "no") + "; score and monthly report: " + monthEnd);

	// placed as the player would: by Olympus Mons
	mars->setName("Olympus");
	mars->setLongitude(226.2 * D);
	mars->setLatitude(-18.6 * D);
	for (auto *c : *mars->getCrafts()) { c->setLongitude(mars->getLongitude()); c->setLatitude(mars->getLatitude()); }
	mars->calculateServices(save);
	const std::string region = save->locateRegion(*mars) ? save->locateRegion(*mars)->getRules()->getType() : "none";

	// save and load
	save->save("mars_exodus_test.sav", mod);
	SavedGame check;
	check.load("mars_exodus_test.sav", mod, game->getLanguage());
	report("mars_exodus_save", check.isOnExodusWorld() && check.getEarthFallsDay() == save->getEarthFallsDay() && mod->isOnExodusWorld()
		&& check.getRegions()->size() == save->getRegions()->size() && check.getBases()->size() == 1
		&& check.getBases()->front()->getSoldiers()->size() == mars->getSoldiers()->size(),
		std::string("reloaded: on Mars ") + (check.isOnExodusWorld() ? "yes" : "no") + ", Earth falls on day " + std::to_string(check.getEarthFallsDay())
		+ ", " + std::to_string(check.getRegions()->size()) + " regions, base in " + region);

	// the geoscape on Mars (made by the popup's button): a screenshot once it has drawn
	runner.marsGeoCenter = true;
	runner.marsFrames = 0;
	runner.phase = Phase::MarsShot;
}

std::vector<MissionSite*> emptyRuins(SavedGame *save, bool hiddenOnly)
{
	std::vector<MissionSite*> v;
	for (auto *site : *save->getMissionSites())
		if (site->isEmptyRuin() && !(hiddenOnly && site->getDetected())) v.push_back(site);
	return v;
}

/// Occupies a ruin as the schedule's 21st day does; null if none was.
MissionSite *marsOccupy(Game *game, int days = 21)
{
	SavedGame *save = game->getSavedGame();
	auto before = martianSites(save);
	runner.marsGeo->exodusSchedule(days);
	for (int i = 0; i < 50; ++i)
		for (auto *mission : save->getAlienMissions())
			if (mission->getRules().getType().rfind("STR_MARTIAN_", 0) == 0) mission->think(*game, *runner.marsGeo->getGlobe());
	for (auto *site : martianSites(save))
		if (std::find(before.begin(), before.end(), site) == before.end()) return site;
	return nullptr;
}

int stores(Game *game, const char *item)
{
	auto m = itemCounts(game->getSavedGame()->getBases()->front()->getStorageItems());
	return m.count(item) ? m[item] : 0;
}

/// Stores and transfers.
int owned(Game *game, const char *item)
{
	int n = stores(game, item);
	for (auto *t : *game->getSavedGame()->getBases()->front()->getTransfers())
		if (t->getType() == TRANSFER_ITEM && t->getItems()->getType() == item) n += t->getQuantity();
	return n;
}

void clearOwned(Game *game, const char *item)
{
	Base *base = game->getSavedGame()->getBases()->front();
	auto &transfers = *base->getTransfers();
	for (auto it = transfers.begin(); it != transfers.end();)
	{
		if ((*it)->getType() == TRANSFER_ITEM && (*it)->getItems()->getType() == item) { delete *it; it = transfers.erase(it); }
		else ++it;
	}
	const int n = stores(game, item);
	if (n) base->getStorageItems()->removeItem(game->getMod()->getItem(item, true), n);
}

/// The hidden places: placed once, found from the air, given away by prisoners; the shield and the schedule.
void marsRuins(Game *game)
{
	Mod *mod = game->getMod();
	SavedGame *save = game->getSavedGame();
	GeoscapeState *gs = runner.marsGeo;
	Base *base = save->getBases()->front();
	const RuleResearch *finalSite = mod->getResearch("STR_CYDONIA_OR_BUST", true);
	auto known = [&] { return save->isResearched(finalSite, false); };

	int containment = 0;
	for (auto *f : *base->getFacilities()) containment += f->getRules()->getType() == "STR_ALIEN_CONTAINMENT" && f->getBuildTime() == 0;
	report("mars_base_containment", containment == 1, "alien containment in the Mars base: " + std::to_string(containment));

	gs->findRuins();
	gs->findRuins();
	auto ruins = emptyRuins(save, true);
	MissionSite *pyramid = save->getExodusPyramid();
	AlienBase *alienBase = save->getAlienBases()->empty() ? nullptr : save->getAlienBases()->front();
	report("mars_places", pyramid && !pyramid->getDetected() && !pyramid->getAlienRace().empty() && save->getAlienBases()->size() == 1
		&& !alienBase->isDiscovered() && save->getDaysSinceExodus() == 0,
		std::string("hidden once: the pyramid ") + (pyramid ? siteText(pyramid) : "missing") + "; alien bases " + std::to_string(save->getAlienBases()->size())
		+ (alienBase ? ", " + alienBase->getAlienRace() : ""));
	if (!pyramid || !alienBase || ruins.empty()) return;
	double closest = 10;
	bool named = true;
	std::ostringstream where;
	std::vector<Target*> places(ruins.begin(), ruins.end());
	places.push_back(pyramid);
	places.push_back(alienBase);
	for (auto *a : places)
	{
		where << " (" << std::lround(a->getLongitude() * 180 / M_PI) << ", " << std::lround(a->getLatitude() * 180 / M_PI) << ")";
		named &= a->getMarker() == -1;
		for (auto *b : places) if (a != b) closest = std::min(closest, a->getDistance(b));
	}
	for (auto *a : ruins) named &= !a->getCity().empty();
	report("mars_ruins_hidden", ruins.size() == 8 && closest > 0.2 && named, std::to_string(ruins.size()) + " ruins, the pyramid and the base hidden, closest pair "
		+ std::to_string(std::lround(closest * 180 / M_PI)) + " degrees:" + where.str());

	save->save("mars_ruins_test.sav", mod);
	{
		SavedGame check;
		check.load("mars_ruins_test.sav", mod, game->getLanguage());
		check.placeExodusRuins(mod);
		auto again = emptyRuins(&check, true);
		report("mars_ruins_save", again.size() == 8 && again.front()->getCity() == ruins.front()->getCity()
			&& std::fabs(again.front()->getLongitude() - ruins.front()->getLongitude()) < 1e-6
			&& check.getExodusPyramid() && !check.getExodusPyramid()->getDetected() && check.getExodusPyramid()->getAlienRace() == pyramid->getAlienRace()
			&& check.getAlienBases()->size() == 1, std::to_string(again.size()) + " hidden ruins, the pyramid and " + std::to_string(check.getAlienBases()->size()) + " alien base after a reload");
	}

	for (int i = 0; i < 1000; ++i) { gs->processMissionSite(ruins.front()); gs->processMissionSite(pyramid); }
	Craft *craft = runner.assaultCraft;
	const std::string status = craft->getStatus();
	const double lon = craft->getLongitude(), lat = craft->getLatitude();
	auto fly = [&](const Target *over, double awayNm)
	{
		craft->setLongitude(over->getLongitude());
		craft->setLatitude(over->getLatitude() + (over->getLatitude() > 0 ? -1 : 1) * awayNm / 60 * M_PI / 180);
		for (int i = 0; i < 60; ++i) gs->findRuins();
	};
	fly(ruins.front(), 0);
	const bool grounded = !ruins.front()->getDetected();
	craft->setStatus("STR_OUT");
	craft->setDestination(base);
	fly(ruins.front(), 350);
	const bool ruinFar = ruins.front()->getDetected();
	fly(ruins.front(), 0);
	const bool seen = ruins.front()->getDetected();
	const size_t left = emptyRuins(save, true).size();
	fly(pyramid, 700);
	const bool pyramidFar = pyramid->getDetected(), knownBefore = known();
	fly(pyramid, 200);
	const bool pyramidNear = pyramid->getDetected(), knownAfter = known();
	fly(alienBase, 600); // farther than a ruin is seen
	const bool baseSeen = alienBase->isDiscovered();
	report("mars_found_flying", grounded && !ruinFar && seen && left >= 5 && !pyramidFar && pyramidNear && baseSeen && !knownBefore && knownAfter,
		std::string("over a ruin: seen from the hangar ") + (grounded ? "no" : "yes") + ", from 350 nm " + (ruinFar ? "yes" : "no") + ", flying " + (seen ? "yes" : "no") + "; the pyramid from 700 nm "
		+ (pyramidFar ? "yes" : "no") + ", from 200 nm " + (pyramidNear ? "yes" : "no") + "; the alien base from 600 nm " + (baseSeen ? "yes" : "no")
		+ "; Cydonia known before the pyramid " + (knownBefore ? "yes" : "no") + ", after " + (knownAfter ? "yes" : "no"));

	// capture of an empty ruin
	pyramid->setDetected(false);
	save->removeDiscoveredResearch(finalSite);
	craft->setDestination(ruins.front());
	const auto before = itemCounts(base->getStorageItems());
	gs->captureRuin(ruins.front());
	const bool turnsHome = craft->getDestination() == base && !craft->getMissionComplete();
	std::ostringstream got;
	bool weapon = false;
	for (const auto &type : mod->getItemsList())
	{
		const int n = owned(game, type.c_str()) - (before.count(type) ? before.at(type) : 0);
		if (n <= 0) continue;
		got << " " << n << " " << type << ",";
		weapon |= mod->getItem(type, true)->getBattleType() == BT_FIREARM;
	}
	report("mars_ruins_captured", emptyRuins(save, false).size() == 7 && !save->getSavedBattle() && owned(game, "STR_ALIEN_ALLOYS") >= 30 && weapon
		&& owned(game, "STR_MARTIAN_GLYPH_TABLET") == 1 && !known() && save->isExodusRuinEntered() && turnsHome,
		std::string("no battle; the craft heads home, free to be redirected: ") + (turnsHome ? "yes" : "no") + "; loot:" + got.str() + " Cydonia known: " + (known() ? "yes" : "no"));
	clearOwned(game, "STR_MARTIAN_GLYPH_TABLET");
	for (auto *t : *base->getTransfers()) delete t;
	base->getTransfers()->clear();

	// route A: the tablet researched finds the pyramid
	const RuleResearch *tablet = mod->getResearch("STR_MARTIAN_GLYPH_TABLET", true);
	craft->setStatus("STR_READY");
	gs->findRuins();
	const bool noTablet = pyramid->getDetected();
	research(game, "STR_MARTIAN_GLYPH_TABLET");
	gs->findRuins();
	report("mars_tablet_finds_pyramid", !noTablet && pyramid->getDetected() && known(), std::string("the pyramid known without the tablet ") + (noTablet ? "yes" : "no")
		+ ", with it studied " + (pyramid->getDetected() ? "yes" : "no") + "; Cydonia known " + (known() ? "yes" : "no"));
	save->removeDiscoveredResearch(tablet);

	// interrogations, of kinds already studied on Earth
	auto offered = [&](const char *name)
	{
		std::vector<RuleResearch*> v;
		save->getAvailableResearchProjects(v, mod, base);
		return std::any_of(v.begin(), v.end(), [&](const RuleResearch *x) { return x->getName() == name; });
	};
	const char *keystone = "STR_MARTIAN_KEYSTONE";
	research(game, "STR_ALIEN_ORIGINS");
	const char *kinds[] = { "STR_SECTOID_SOLDIER", "STR_SECTOID_NAVIGATOR", "STR_SECTOID_LEADER", "STR_SECTOID_COMMANDER" };
	for (const char *name : kinds)
	{
		for (int i = 0; i < 60; ++i) research(game, name); // everything a kind can tell on Earth
		base->getStorageItems()->addItem(mod->getItem(name, true), 1);
	}
	for (const char *name : kinds)
	{
		for (auto *ruin : emptyRuins(save, false)) ruin->setDetected(false);
		pyramid->setDetected(false);
		save->removeDiscoveredResearch(finalSite);
		clearOwned(game, keystone);
		const std::string rank = SavedGame::getExodusPrisonerRank(mod->getResearch(name, true), mod);
		const bool leader = rank == "STR_LIVE_NAVIGATOR" || rank == "STR_LIVE_LEADER", commander = rank == "STR_LIVE_COMMANDER";
		const bool offeredBefore = offered(name);
		const size_t hiddenBefore = emptyRuins(save, true).size();
		gs->exodusInterrogated(mod->getResearch(name, true));
		const size_t told = hiddenBefore - emptyRuins(save, true).size();
		const bool offeredMore = offered(name); // ruins are still hidden: the next one of its kind is worth asking
		const bool more = save->hasUndiscoveredGetOneFree(mod->getResearch(name, true), true); // stock: it can still tell something else
		const int keys = owned(game, keystone);
		const bool ok = told >= 1 && told <= 2 && hiddenBefore > 2 && offeredMore && pyramid->getDetected() == leader && known() == (leader || commander) && keys == (commander ? 1 : 0) && offeredBefore;
		// more prisoners, until every ruin is known
		int prisoners = 1;
		bool fair = true;
		while (!emptyRuins(save, true).empty() && prisoners < 20)
		{
			const size_t left = emptyRuins(save, true).size();
			gs->exodusInterrogated(mod->getResearch(name, true));
			const size_t n = left - emptyRuins(save, true).size();
			fair &= n >= 1 && n <= 2;
			++prisoners;
		}
		clearOwned(game, keystone);
		if (commander) base->getStorageItems()->addItem(mod->getItem(keystone, true), 1);
		const bool offeredAfter = offered(name);
		report(std::string("mars_interrogate_") + rank, ok && fair && prisoners >= 4 && prisoners <= 7 && offeredAfter == more, std::string(name) + ": ruins told " + std::to_string(told) + " of " + std::to_string(hiddenBefore) + ", all after " + std::to_string(prisoners) + " prisoners" + ", pyramid found " + (pyramid->getDetected() ? "yes" : "no")
			+ ", Cydonia known " + (known() ? "yes" : "no") + ", keystones " + std::to_string(keys) + "; offered before " + (offeredBefore ? "yes" : "no") + ", after all are known " + (offeredAfter ? "yes" : "no"));
	}
	for (const char *name : kinds) base->getStorageItems()->removeItem(mod->getItem(name, true), 1);
	clearOwned(game, keystone);

	// the shield
	{
		MissionSite cydonia(mod->getAlienMission("STR_MARS_CYDONIA_MISSION", true), mod->getDeployment("STR_MARS_CYDONIA_LANDING", true), nullptr);
		craft->setStatus("STR_OUT");
		craft->setDestination(&cydonia);
		const bool closed = gs->isShielded(&cydonia, craft), home = craft->getDestination() == base;
		const bool other = gs->isShielded(pyramid, craft);
		research(game, keystone);
		craft->setDestination(&cydonia);
		const bool open = !gs->isShielded(&cydonia, craft) && craft->getDestination() == &cydonia;
		save->removeDiscoveredResearch(mod->getResearch(keystone, true));
		craft->setDestination(0);
		report("mars_shield", closed && home && open && !other, std::string("Cydonia without the keystone: turned back ") + (closed && home ? "yes" : "no")
			+ ", with it researched: open " + (open ? "yes" : "no") + "; the pyramid shielded " + (other ? "yes" : "no"));
	}

	// the schedule
	{
		std::ostringstream days[2];
		for (int entered = 0; entered < 2; ++entered)
			for (int day = 0; day <= 110; ++day)
				for (const auto &e : mod->getExodus()->getSchedule())
					if (e.isDue(day) && !(e.untilRuins && entered)) days[entered] << " " << day << (e.event == "STR_MARS_RUINS_OCCUPIED" ? "r" : e.popup ? "w" : "a");
		save->setExodusRuinEntered(false);
		gs->dropPopups();
		gs->exodusSchedule(35);
		const size_t warned = gs->dropPopups();
		gs->exodusSchedule(42);
		for (int i = 0; i < 3; ++i)
			for (size_t m = 0; m < save->getAlienMissions().size(); ++m)
				if (save->getAlienMissions()[m]->getRules().getType() == "STR_MARS_BASE_ATTACK") save->getAlienMissions()[m]->think(*game, *gs->getGlobe());
		std::string ship = "none";
		bool atBase = false, commander = false;
		for (auto *ufo : *save->getUfos())
		{
			if (ufo->getMission()->getRules().getType() != "STR_MARS_BASE_ATTACK") continue;
			ship = ufo->getRules()->getType() + ", " + ufo->getAlienRace();
			atBase = ufo->getDistance(base) < 0.02 && ufo->getTrajectory().getID() == UfoTrajectory::RETALIATION_ASSAULT_RUN;
			const Unit *first = mod->getUnit(mod->getAlienRace(ufo->getAlienRace(), true)->getMember(0));
			const auto &force = *mod->getDeployment("STR_BASE_DEFENSE", true)->getDeploymentData();
			for (const auto &d : force) commander |= d.alienRank == 0 && d.lowQty > 0 && first && first->getRank() == "STR_LIVE_COMMANDER";
		}
		Collections::deleteIf(*save->getUfos(), [](Ufo *u) { return u->getMission()->getRules().getType() == "STR_MARS_BASE_ATTACK"; });
		Collections::deleteIf(save->getAlienMissions(), [](AlienMission *m) { return m->getRules().getType() == "STR_MARS_BASE_ATTACK"; });
		save->setExodusRuinEntered(true);
		gs->exodusSchedule(35);
		const size_t warnedLater = gs->dropPopups();
		report("mars_schedule", days[0].str() == " 21r 35w 42a 51r 65w 72a 81r 95w 102a" && days[1].str() == " 21r 51r 81r" && warned == 1 && warnedLater == 0,
			"no ruin entered:" + days[0].str() + "; entered:" + days[1].str() + " (r ruin occupied, w warning, a attack); warnings shown " + std::to_string(warned) + " and " + std::to_string(warnedLater));
		report("mars_base_attack", atBase && commander, "the attack: " + ship + ", at the base " + (atBase ? "yes" : "no") + ", with a commander " + (commander ? "yes" : "no"));
	}

	pyramid->setDetected(false);
	save->removeDiscoveredResearch(finalSite);
	craft->setDestination(0);
	craft->setLongitude(lon);
	craft->setLatitude(lat);
	craft->setStatus(status);
	gs->dropPopups();
}

/// Alien Incendiaries: offered after the alien grenade, stun bomb or blaster bomb; opens the munition of each one known.
void incendiaryResearch(Game *game)
{
	Mod *mod = game->getMod();
	SavedGame *save = game->getSavedGame();
	Base *base = save->getBases()->front();
	auto offered = [&](const char *name)
	{
		std::vector<RuleResearch*> v;
		save->getAvailableResearchProjects(v, mod, base);
		return std::any_of(v.begin(), v.end(), [&](const RuleResearch *x) { return x->getName() == name; });
	};
	auto buildable = [&](const char *name)
	{
		std::vector<RuleManufacture*> v;
		save->getAvailableProductions(v, mod, base);
		return std::any_of(v.begin(), v.end(), [&](const RuleManufacture *x) { return x->getName() == name; });
	};
	const char *tech = "STR_ALIEN_INCENDIARIES";
	const std::pair<const char*, const char*> rounds[] = { { "STR_ALIEN_INCENDIARY_GRENADE", "STR_ALIEN_GRENADE" },
		{ "STR_SMALL_INCENDIARY_BOMB", "STR_STUN_BOMB" }, { "STR_INCENDIARY_BLASTER_BOMB", "STR_BLASTER_BOMB" } };
	for (const char *n : { "STR_ALIEN_GRENADE", "STR_STUN_BOMB", "STR_BLASTER_BOMB", "STR_SMALL_LAUNCHER", "STR_BLASTER_LAUNCHER" }) save->removeDiscoveredResearch(mod->getResearch(n, true));
	std::ostringstream d;
	bool all = !offered(tech);
	d << "tech offered with nothing known " << (all ? "no" : "yes");
	for (const char *n : { "STR_SMALL_LAUNCHER", "STR_BLASTER_LAUNCHER" }) research(game, n);
	all &= !offered(tech);
	// any one of the three originals opens the tech, and the tech then opens only that one's munition
	for (const auto &x : rounds)
	{
		research(game, x.second);
		const bool now = offered(tech);
		int before = 0, after = 0;
		for (const auto &y : rounds) before += offered(y.first);
		research(game, tech);
		for (const auto &y : rounds) after += offered(y.first);
		const bool own = offered(x.first);
		d << ", with only " << x.second << " " << (now ? "yes" : "no") << " (munitions before the tech " << before << ", after " << after << ")";
		all &= now && !before && after == 1 && own;
		save->removeDiscoveredResearch(mod->getResearch(tech, true));
		save->removeDiscoveredResearch(mod->getResearch(x.second, true));
	}
	for (const auto &x : rounds) research(game, x.second);
	research(game, tech);
	d << ";";
	for (const auto &x : rounds)
	{
		const bool o = offered(x.first), b0 = buildable(x.first);
		research(game, x.first);
		const bool b1 = buildable(x.first);
		d << " " << x.first << ": research " << (o ? "yes" : "no") << ", built before/after " << (b0 ? "yes" : "no") << "/" << (b1 ? "yes" : "no") << ";";
		all &= o && !b0 && b1;
	}
	const bool fits = mod->getItem("STR_SMALL_LAUNCHER", true)->getSlotForAmmo(mod->getItem("STR_SMALL_INCENDIARY_BOMB", true)) >= 0
		&& mod->getItem("STR_SMALL_LAUNCHER", true)->getSlotForAmmo(mod->getItem("STR_STUN_BOMB", true)) >= 0
		&& mod->getItem("STR_BLASTER_LAUNCHER", true)->getSlotForAmmo(mod->getItem("STR_INCENDIARY_BLASTER_BOMB", true)) >= 0;
	report("incendiary_research", all && fits, d.str() + " rounds fit their launchers: " + (fits ? "yes" : "no"));
}

void marsAfterExodus(Game *game)
{
	incendiaryResearch(game);
	SavedGame *save = game->getSavedGame();
	GeoscapeState *gs = runner.marsGeo;
	marsRuins(game);
	std::string file = outDir() + "mars_globe.png";
	game->getScreen()->screenshot(file);
	runner.out << "{\"screenshot\":\"" << jsonEscape(file) << "\"}" << std::endl;

	std::vector<MissionSite*> added;
	std::string missions = marsMonth(game, gs, added);
	bool patrols = false, terror = false;
	for (auto *mission : save->getAlienMissions())
	{
		const RuleRegion *r = game->getMod()->getRegion(mission->getRegion(), false);
		if (mission->getRules().getType() == "STR_ALIEN_RESEARCH") patrols |= r && r->isOnMars();
		if (mission->getRules().getType() == "STR_ALIEN_TERROR") terror = true;
	}
	report("mars_missions_on_mars", patrols && !terror && added.empty(), std::string("a new month: UFO patrols over Mars ") + (patrols ? "yes" : "no") + ", terror on Earth " + (terror ? "yes" : "no")
		+ ", Martian sites " + std::to_string(added.size()));

	MissionSite *ruins = marsOccupy(game);
	const std::string rd = ruins ? ruins->getDeployment()->getType() : "";
	report("mars_ruins_occupied", ruins && !ruins->getDetected() && emptyRuins(save, false).size() == 6 && (rd == "STR_MARS_RUINS_MU" || rd == "STR_MARS_RUINS_ATLAN")
		&& ruins->getSecondsRemaining() >= 240 * 3600 && ruins->getSecondsRemaining() <= 336 * 3600 && !ruins->getAlienRace().empty(),
		"day 21: " + (ruins ? siteText(ruins) : std::string("nothing")) + "; empty ruins left " + std::to_string(emptyRuins(save, false).size()) + " of 7");
	if (!ruins)
	{
		finishAssault(game);
		return;
	}
	ruins->setDetected(true);
	save->setExodusRuinEntered(false);
	runner.marsRetreat = true;
	marsBattle(game, ruins, "ruins_retreat");
}

void marsGeoThink(Game *game)
{
	SavedGame *save = game->getSavedGame();
	if (save->getSavedBattle()) return;
	GeoscapeState *gs = runner.marsGeo;
	if (!gs)
	{
		report("mars_geoscape", false, "no geoscape under the battle");
		finishAssault(game);
		return;
	}
	gs->dropPopups();
	const int tablets = stores(game, "STR_MARTIAN_GLYPH_TABLET");
	MissionSite *pyramid = save->getExodusPyramid();
	if (runner.marsStep == "ruins_retreat")
	{
		marsTextsFit(game);
		report("mars_retreat_with_tablet", runner.marsTitle == (std::string)game->getLanguage()->getString("STR_GLYPH_TABLET_RECOVERED") && runner.marsTablets == 1 && tablets == 1 && martianSites(save).empty() && save->isExodusRuinEntered(),
			runner.marsTitle + ": tablets on the map " + std::to_string(runner.marsTablets) + ", in the stores after a retreat with a soldier carrying it " + std::to_string(tablets));
		clearOwned(game, "STR_MARTIAN_GLYPH_TABLET");
		MissionSite *ruins = marsOccupy(game, 51);
		if (!ruins)
		{
			report("mars_ruins_again", false, "day 51: no ruin occupied");
			finishAssault(game);
			return;
		}
		ruins->setDetected(true);
		marsBattle(game, ruins, "ruins");
		return;
	}
	if (runner.marsStep == "ruins")
	{
		report("mars_ruins_bounty", runner.marsTablets == 1 && tablets == 1 && martianSites(save).empty(), "tablets on the map " + std::to_string(runner.marsTablets)
			+ ", in the stores after the win " + std::to_string(tablets) + "; Martian sites left " + std::to_string(martianSites(save).size()));
		research(game, "STR_MARTIAN_GLYPH_TABLET");
		gs->findRuins();
		gs->dropPopups();
		if (!pyramid || !pyramid->getDetected())
		{
			report("mars_pyramid_found", false, "no pyramid after the tablet");
			finishAssault(game);
			return;
		}
		runner.marsRetreat = true;
		marsBattle(game, pyramid, "pyramid_retreat");
		return;
	}
	if (runner.marsStep == "pyramid_retreat")
	{
		report("mars_pyramid_stays", pyramid && pyramid->getDetected() && !pyramid->isInBattlescape() && stores(game, "STR_MARTIAN_KEYSTONE") == 0,
			std::string("after a retreat the pyramid is still on the map: ") + (pyramid && pyramid->getDetected() ? "yes" : "no"));
		if (!pyramid)
		{
			finishAssault(game);
			return;
		}
		marsBattle(game, pyramid, "vault_retreat");
		return;
	}
	if (runner.marsStep == "vault_retreat")
	{
		report("mars_vault_retreat", pyramid && pyramid->getDetected() && !pyramid->isInBattlescape() && runner.marsVaultSeen && stores(game, "STR_MARTIAN_KEYSTONE") == 0,
			std::string("left the vault without the keystone: the pyramid is ") + (pyramid && pyramid->getDetected() ? "still there" : "gone") + ", keystones " + std::to_string(stores(game, "STR_MARTIAN_KEYSTONE")));
		if (!pyramid)
		{
			finishAssault(game);
			return;
		}
		runner.marsVaultSeen = false;
		marsBattle(game, pyramid, "pyramid");
		return;
	}
	// back from the pyramid
	const int keystones = stores(game, "STR_MARTIAN_KEYSTONE");
	report("mars_pyramid_bounty", runner.marsTitle == (std::string)game->getLanguage()->getString("STR_KEYSTONE_RECOVERED") && keystones == 1 && runner.marsVaultSeen && !pyramid, runner.marsTitle + (runner.marsWinVault ? ": vault cleared" : ": keystone carried out past living guards") + ", keystones in the stores: " + std::to_string(keystones)
		+ (runner.marsVaultSeen ? ", via the vault" : ", vault stage never reached") + "; the pyramid is " + (pyramid ? "still there" : "gone"));
	research(game, "STR_MARTIAN_KEYSTONE");
	// the aliens dig in on Mars: an alien base mission over a Mars region, 40% a month
	std::vector<MissionSite*> added;
	std::string baseRegion;
	const int runsBefore = save->getAlienStrategy().getMissionsRun("marsAlienBases"); // at most 3 in a game, and the months before count
	for (int month = 0; month < 40 && baseRegion.empty(); ++month)
	{
		marsMonth(game, gs, added);
		for (auto *mission : save->getAlienMissions())
			if (mission->getRules().getType() == "STR_ALIEN_BASE") baseRegion = mission->getRegion();
	}
	const RuleRegion *br = game->getMod()->getRegion(baseRegion, false);
	report("mars_alien_base", br && br->isOnMars(), "an alien base mission on Mars: " + (baseRegion.empty() ? std::string("none in 40 months") : baseRegion) + "; started before " + std::to_string(runsBefore));
	// Earth's countdown: 30 days left warns (exodusShown takes it from there)
	save->setEarthFallsDay(save->getDaysPassed() + 31);
	runner.phase = Phase::Done;
	gs->time1Day();
}

void exodusShown(Game *game, int mode, int days)
{
	if (!runner.mars) return;
	SavedGame *save = game->getSavedGame();
	if (mode == ExodusState::BEGIN)
	{
		marsExodusDone(game, days);
		return;
	}
	if (++runner.marsExodusPopups == 1)
	{
		report("mars_earth_warning", mode == ExodusState::WARNING && days == 30, "a day passes with 31 days left: popup mode " + std::to_string(mode) + ", " + std::to_string(days) + " days");
		save->setEarthFallsDay(save->getDaysPassed() + 1);
		runner.marsGeo->time1Day();
		return;
	}
	report("mars_earth_falls", mode == ExodusState::FALLEN, "the last day passes: popup mode " + std::to_string(mode) + " (2 = Earth has fallen, the game is lost)");
	// Cydonia: its research raises an event that places the final mission at Cydonia Mensae
	const Mod *mod = game->getMod();
	research(game, "STR_CYDONIA_OR_BUST");
	const RuleResearch *cob = mod->getResearch("STR_CYDONIA_OR_BUST", true);
	const RuleEvent *event = mod->getEvent(cob->getSpawnedEvent(), false);
	auto before = martianSites(save);
	std::vector<MissionSite*> sites;
	if (event) runner.marsGeo->determineAlienMissions(false, event);
	for (int i = 0; i < 50; ++i)
		for (auto *mission : save->getAlienMissions())
			if (mission->getRules().getType() == "STR_MARS_CYDONIA_MISSION") mission->think(*game, *runner.marsGeo->getGlobe());
	MissionSite *cydonia = nullptr;
	for (auto *site : *save->getMissionSites())
		if (site->getDeployment()->getType() == "STR_MARS_CYDONIA_LANDING") cydonia = site;
	const double D = M_PI / 180;
	report("mars_cydonia_site", event && cydonia && std::fabs(cydonia->getLongitude() - 350.5 * D) < 0.01 && std::fabs(cydonia->getLatitude() + 40.7 * D) < 0.01
		&& cydonia->getSecondsRemaining() > 10000 * 3600,
		"Cydonia or Bust raises " + (event ? event->getName() : std::string("no event")) + "; " + (cydonia ? siteText(cydonia) : std::string("no Cydonia site")));
	if (!cydonia)
	{
		finishAssault(game);
		return;
	}
	cydonia->setDetected(true);
	marsBattle(game, cydonia, "cydonia");
}

/// The aliens of a battle by type; armed: does every one have a weapon?
std::map<std::string, int> alienCounts(SavedBattleGame *save, bool &armed)
{
	std::map<std::string, int> n;
	armed = true;
	for (auto *u : *save->getUnits())
	{
		if (u->getOriginalFaction() != FACTION_HOSTILE || u->isOut()) continue; // the first stage's dead stay on the list
		++n[u->getType()];
		const bool has = std::any_of(u->getInventory()->begin(), u->getInventory()->end(), [](const BattleItem *i) { return i->getRules()->getBattleType() == BT_FIREARM || i->getRules()->getBattleType() == BT_MELEE; });
		armed &= has;
		if (!has)
		{
			std::string items;
			for (auto *i : *u->getInventory()) items += " " + i->getRules()->getType();
			Log(LOG_INFO) << "[FIRETEST] unarmed: " << u->getType() << " at " << str(u->getPosition()) << " size " << u->getArmor()->getSize() << " out " << u->isOut() << " items" << items;
		}
	}
	return n;
}

std::string countsText(const std::map<std::string, int> &n)
{
	std::string t;
	for (const auto &x : n) t += (t.empty() ? "" : ", ") + std::to_string(x.second) + " " + x.first;
	return t;
}

/// The pyramid holds the old colony's guardians only, each with its weapon and its sprites.
/// placedItems: can a soldier walk from where they start to every place where the item may lie?
void placedItemsReachable(SavedBattleGame *save, const std::string &type)
{
	const AlienDeployment *deployment = save->getMod()->getDeployment(type);
	if (!deployment || deployment->getPlacedItems().empty()) return;
	BattleUnit *walker = nullptr;
	for (auto *u : *save->getUnits()) if (!walker && u->getOriginalFaction() == FACTION_PLAYER && !u->isOut() && u->getArmor()->getSize() == 1) walker = u;
	int places = 0, unreachable = 0;
	std::string where, item = "none";
	auto reachable = [&](Position p)
	{
		save->getPathfinding()->calculate(walker, p, BAM_NORMAL, nullptr, 10000);
		const bool yes = save->getPathfinding()->getStartDirection() != -1 || p == walker->getPosition();
		save->getPathfinding()->abortPath();
		return yes;
	};
	for (auto *node : *save->getNodes())
	{
		Tile *t = node->isDummy() ? nullptr : save->getTile(node->getPosition());
		if (!walker || !t || !t->getMapData(O_FLOOR) || t->getMapData(O_OBJECT) || t->getUnit() || Position::distance2d(walker->getPosition(), t->getPosition()) < 18) continue;
		++places;
		if (!reachable(t->getPosition())) { ++unreachable; if (unreachable <= 12) where += " " + str(t->getPosition()); }
	}
	bool itemOk = false;
	for (auto *i : *save->getItems())
		if (walker && deployment->getPlacedItems().count(i->getRules()->getType()) && i->getTile())
		{
			itemOk = reachable(i->getTile()->getPosition());
			item = str(i->getTile()->getPosition()) + (itemOk ? " reachable" : " NOT reachable");
		}
	report("mars_item_reachable_" + runner.marsStep, itemOk && places > 0, type + ": item at " + item + "; " + std::to_string(places) + " possible places, " + std::to_string(unreachable) + " out of reach on foot" + where);
}

void marsGuardians(SavedBattleGame *save, bool vault)
{
	bool armed;
	auto n = alienCounts(save, armed);
	Mod *mod = save->getBattleState()->getGame()->getMod();
	bool sprites = true;
	int total = 0;
	for (const auto &x : n)
	{
		total += x.second;
		SurfaceSet *set = mod->getSurfaceSet(mod->getUnit(x.first, true)->getArmor()->getSpriteSheet(), false);
		sprites &= set && set->getFrame(0);
	}
	const bool ok = vault
		? n["STR_REGENT_ROBED"] == 1 && n["STR_SENTINEL_TERRORIST"] == 2 && n["STR_BIODRONE_TERRORIST"] >= 1 && n["STR_TENTACULAT_TERRORIST"] >= 1 && n["STR_AQUATOID_SEER"] == 2 && n["STR_AQUATOID_SOLDIER"] >= 5
		: n["STR_TRISCENE_TERRORIST"] == 1 && n["STR_SCORPOID_GUARD"] >= 3 && n["STR_TASOTH_HIGH_GUARD"] == 2 && n["STR_TASOTH_SOLDIER"] >= 5 && n["STR_GRASPER_TERRORIST"] >= 6;
	if (vault)
	{
		Position ruler(-1, -1, -1), key(-1, -1, -1);
		int fromSoldiers = 1000;
		for (auto *u : *save->getUnits()) if (u->getType() == "STR_REGENT_ROBED") ruler = u->getPosition();
		for (auto *i : *save->getItems()) if (i->getRules()->getType() == "STR_MARTIAN_KEYSTONE" && i->getTile()) key = i->getTile()->getPosition();
		for (auto *u : *save->getUnits()) if (u->getOriginalFaction() == FACTION_PLAYER && !u->isOut()) fromSoldiers = std::min(fromSoldiers, Position::distance2d(u->getPosition(), key));
		report("mars_keystone_near_ruler", key.x >= 0 && ruler.x >= 0 && Position::distance2d(ruler, key) <= 8, "ruler at " + str(ruler) + ", keystone at " + str(key) + ", "
			+ std::to_string(fromSoldiers) + " tiles from the nearest soldier");
	}
	report(vault ? "mars_vault_guardians" : "mars_pyramid_guardians", ok && armed && sprites && n.size() == (vault ? 6u : 5u), countsText(n) + " (" + std::to_string(total)
		+ "); all armed " + (armed ? "yes" : "no") + ", sprites " + (sprites ? "yes" : "no"));
}

/// A Grasper strikes a soldier next to it on every side, whichever way it faces, in its own turn and in reaction; it never
/// strikes farther and never moves.
void testGrasper(BattlescapeState *bs, SavedBattleGame *save)
{
	Position c;
	BattleUnit *soldier = nullptr;
	for (auto *u : *save->getUnits())
	{
		if (u->getFaction() == FACTION_HOSTILE && !u->isOut()) u->instaKill();
		else if (!soldier && u->getFaction() == FACTION_PLAYER && !u->isOut() && u->getArmor()->getSize() == 1) soldier = u;
	}
	if (!soldier || !forceOpenArea(save, 7, 7, c)) { report("grasper", false, "no soldier or no open area"); return; }
	const Position middle = c + Position(3, 3, 0);
	BattleUnit *grasper = spawn(save, "STR_GRASPER_TERRORIST", FACTION_HOSTILE, middle);
	int strikes = 0, reactions = 0, distant = 0, farReactions = 0, stays = 0;
	for (int away = 1; away <= 2; ++away)
	{
		for (int side = 0; side < 8; ++side)
		{
			Position v;
			Pathfinding::directionToVector(side, &v);
			soldier->setTile(nullptr, save);
			save->setUnitPosition(soldier, middle + Position(v.x * away, v.y * away, 0));
			grasper->setDirection((side + 4) % 8); // its back to the soldier
			grasper->setTimeUnits(grasper->getBaseStats()->tu);
			soldier->setTimeUnits(1);
			save->getTileEngine()->calculateFOV(middle, 20);
			BattleAction walked;
			walked.actor = soldier;
			walked.type = BA_WALK;
			walked.target = soldier->getPosition();
			(away == 1 ? reactions : farReactions) += save->getTileEngine()->checkReactionFire(soldier, walked);
			grasper->setDirection((side + 4) % 8);
			grasper->setTimeUnits(grasper->getBaseStats()->tu);
			if (!grasper->getAIModule()) grasper->setAIModule(new AIModule(save, grasper, nullptr));
			BattleAction action;
			action.actor = grasper;
			action.number = 1;
			grasper->think(&action);
			(away == 1 ? strikes : distant) += action.type == BA_HIT && action.target == soldier->getPosition();
			stays += action.type == BA_HIT || action.type == BA_NONE;
		}
	}
	report("grasper", strikes == 8 && reactions == 8 && distant == 0 && farReactions == 0 && stays == 16, "a soldier next to it, behind its back: struck from " + std::to_string(strikes) + " of 8 sides in its turn, "
		+ std::to_string(reactions) + " in reaction; two tiles away " + std::to_string(distant) + " and " + std::to_string(farReactions) + "; tried to move " + std::to_string(16 - stays) + " times");
	report("grasper_not_counted", bs->getBattleGame()->tallyUnits().liveAliens == 0, "aliens left to kill with only a Grasper alive: " + std::to_string(bs->getBattleGame()->tallyUnits().liveAliens));
}

/// The Regent falls twice: shot, stunned or blown up in its robe it steps out of it as another unit on the same tile, alive,
/// unhurt and armed; the battle goes on until that one is down too, leaving one body.
bool regentThink(BattlescapeState *bs)
{
	SavedBattleGame *save = bs->getGame()->getSavedGame()->getSavedBattle();
	BattlescapeGame *bg = bs->getBattleGame();
	if (bg->isBusy() || !bg->getStates().empty()) return false;
	const char *names[] = { "shot", "stunned", "blown_up" };
	const ItemDamageType types[] = { DT_AP, DT_STUN, DT_HE };
	const std::string name = names[runner.regentCase];
	const RuleDamageType *type = save->getMod()->getDamageType(types[runner.regentCase]);
	auto find = [&](const std::string &t) { BattleUnit *f = nullptr; for (auto *u : *save->getUnits()) if (u->getType() == t && !u->isOut()) f = u; return f; };
	auto bodies = [&]() { int n = 0; for (auto *i : *save->getItems()) n += i->getRules()->getType() == "STR_REGENT_CORPSE" && i->getTile(); return n; };
	auto hit = [&](BattleUnit *u)
	{
		// far more than it takes
		u->damage(Position(0, 0, 0), 1000, type, save, BattleActionAttack{ });
		bg->checkForCasualties(type, BattleActionAttack{ }, false, false);
	};
	if (runner.regentStep == 0)
	{
		Position c;
		if (!forceOpenArea(save, 5, 5, c)) { report("regent", false, "no open area"); return true; }
		runner.regentPos = c + Position(2, 2, 0);
		hit(spawn(save, "STR_REGENT_ROBED", FACTION_HOSTILE, runner.regentPos));
		runner.regentStep = 1;
		return false;
	}
	if (runner.regentStep == 1)
	{
		BattleUnit *second = find("STR_REGENT_RULER");
		const BattleItem *weapon = second ? second->getMainHandWeapon(false) : nullptr;
		const bool ok = second && !find("STR_REGENT_ROBED") && second->getPosition() == runner.regentPos && second->getFaction() == FACTION_HOSTILE
			&& second->getHealth() == second->getBaseStats()->health && second->getStunlevel() == 0 && weapon && weapon->getRules()->getType() == "REGENT_WEAPON"
			&& bodies() == 0 && bg->tallyUnits().liveAliens == 1;
		report("regent_" + name + "_steps_out", ok, second ? "second form at " + str(second->getPosition()) + " (fell at " + str(runner.regentPos) + "), health " + std::to_string(second->getHealth()) + " of "
			+ std::to_string(second->getBaseStats()->health) + ", weapon " + (weapon ? weapon->getRules()->getType() : "none") + ", bodies " + std::to_string(bodies()) + ", aliens left " + std::to_string(bg->tallyUnits().liveAliens) : "no second form");
		if (!second) return true;
		hit(second);
		runner.regentStep = 2;
		return false;
	}
	BattleUnit *last = nullptr;
	for (auto *u : *save->getUnits()) if (u->getType() == "STR_REGENT_RULER") last = u;
	const bool stunned = types[runner.regentCase] == DT_STUN;
	report("regent_" + name + "_second_falls", !find("STR_REGENT_RULER") && !find("STR_REGENT_ROBED") && bodies() == 1 && bg->tallyUnits().liveAliens == 0
		&& last->getStatus() == (stunned ? STATUS_UNCONSCIOUS : STATUS_DEAD), std::string(last->getStatus() == STATUS_UNCONSCIOUS ? "unconscious" : "dead") + ", bodies "
		+ std::to_string(bodies()) + ", aliens left " + std::to_string(bg->tallyUnits().liveAliens));
	std::vector<BattleItem*> gone;
	for (auto *i : *save->getItems()) if (i->getRules()->getType() == "STR_REGENT_CORPSE") gone.push_back(i);
	for (auto *i : gone) save->removeItem(i);
	if (stunned) last->instaKill();
	runner.regentStep = 0;
	return ++runner.regentCase == 3;
}

/// Graspers grow in place of objects, on tiles of their own, and don't count among the aliens left to kill.
void graspersRooted(SavedBattleGame *save)
{
	int graspers = 0, bad = 0, others = 0;
	for (auto *u : *save->getUnits())
	{
		if (u->isOut() || u->getOriginalFaction() != FACTION_HOSTILE) continue;
		if (!u->isRooted()) { ++others; continue; }
		++graspers;
		if (!u->getTile() || u->getTile()->getMapData(O_OBJECT) || u->getTile()->hasNoFloor(save)) ++bad;
	}
	if (!graspers) return;
	const int left = save->getBattleGame()->tallyUnits().liveAliens;
	report("mars_graspers_" + runner.marsStep, bad == 0 && left == others, std::to_string(graspers) + " Graspers, " + std::to_string(bad) + " on a bad tile; aliens to kill " + std::to_string(left)
		+ " of " + std::to_string(graspers + others));
}

/// Win at once: every alien dies, the battle ends with the squad alive. A next stage is checked when it loads.
void marsEndBattle(BattlescapeState *bs)
{
	SavedBattleGame *save = bs->getGame()->getSavedGame()->getSavedBattle();
	const std::string type = save->getMissionType();
	int soldiers = 0, aliens = 0;
	if (!runner.marsRetreat && runner.marsStep != "vault_retreat" && type.rfind("STR_MARS_PYRAMID_P", 0) == 0) marsGuardians(save, type == "STR_MARS_PYRAMID_P2");
	graspersRooted(save);
	if (type == "STR_MARS_CYDONIA_LANDING" || type == "STR_MARS_THE_FINAL_ASSAULT")
	{
		bool armed;
		auto n = alienCounts(save, armed);
		report("mars_cydonia_aliens_" + type, armed && (type == "STR_MARS_CYDONIA_LANDING" ? n["STR_CALCIUM_MAN_SOLDIER"] >= 3 : n["STR_ETHEREAL_GRAND_MASTER"] == 1 && n["STR_ETHEREAL_LEGATE"] >= 2 && !n.count("STR_ETHEREAL_COMMANDER")
			&& n["STR_ETHEREAL_LEADER"] >= 1 && n["STR_ETHEREAL_SOLDIER"] >= 2), countsText(n));
	}
	if (type.rfind("STR_MARS_RUINS_", 0) == 0)
	{
		bool armed;
		auto n = alienCounts(save, armed);
		report("mars_ruin_crawler_" + runner.marsStep, n["STR_MARS_CRAWLER_TERRORIST"] == 1 && n.size() >= 2 && (type != "STR_MARS_RUINS_MU" || n["STR_GRASPER_TERRORIST"] >= 1), type + ": " + countsText(n));
	}
	if (runner.marsShots)
	{
		{
			BriefingState briefing(nullptr, nullptr, true);
			stateShot(bs->getGame(), &briefing, "briefing_" + type);
		}
		Options::baseXResolution = Options::baseXBattlescape;
		Options::baseYResolution = Options::baseYBattlescape;
		bs->getGame()->getScreen()->resetDisplay(false);
	}
	runner.marsTablets = 0;
	BattleItem *tablet = nullptr;
	for (auto *item : *save->getItems())
		if (item->getRules()->getType() == "STR_MARTIAN_GLYPH_TABLET") { ++runner.marsTablets; tablet = item; }
	if (runner.marsRetreat)
	{
		runner.marsRetreat = false;
		int inExit = 0;
		for (auto *u : *save->getUnits())
		{
			if (u->getOriginalFaction() != FACTION_PLAYER || u->isOut() || !u->isInExitArea(START_POINT)) continue;
			++inExit;
			if (tablet)
			{
				if (tablet->getTile()) tablet->getTile()->removeItem(tablet);
				tablet->setTile(nullptr);
				tablet->moveToOwner(u);
				tablet = nullptr;
			}
		}
		report("mars_battle_" + runner.marsStep, inExit > 0, type + ": retreating with " + std::to_string(inExit) + " soldiers aboard");
		runner.phase = Phase::MarsGeo;
		save->setAborted(true);
		bs->finishBattle(true, type == "STR_MARS_PYRAMID_P1" ? 0 : inExit); // two stages: only the way down counts as the exit (AbortMissionState)
		return;
	}
	// the pyramid without clearing it: down through the exit of the surface, out of the vault through the room they came in by
	const bool sneak = type.rfind("STR_MARS_PYRAMID_P", 0) == 0 && (runner.marsStep == "vault_retreat" || !runner.marsWinVault);
	placedItemsReachable(save, type);
	for (auto *u : *save->getUnits())
	{
		if (u->getOriginalFaction() == FACTION_HOSTILE && !u->isOut()) { ++aliens; if (!sneak) u->instaKill(); }
		if (u->getOriginalFaction() == FACTION_PLAYER && !u->isOut()) ++soldiers;
	}
	if (sneak && type == "STR_MARS_PYRAMID_P1")
	{
		std::vector<Tile*> way;
		for (int i = 0; i < save->getMapSizeXYZ(); ++i)
		{
			Tile *t = save->getTile(i);
			if (t->getFloorSpecialTileType() == END_POINT && !t->getUnit() && !t->getMapData(O_OBJECT)) way.push_back(t);
		}
		int down = 0;
		for (auto *u : *save->getUnits())
			if (u->getOriginalFaction() == FACTION_PLAYER && !u->isOut() && u->getArmor()->getSize() == 1 && down < (int)way.size()) save->setUnitPosition(u, way[down++]->getPosition());
		report("mars_way_down_" + runner.marsStep, down > 0 && down == soldiers && aliens > 0, std::to_string(way.size()) + " exit tiles, " + std::to_string(down) + " of " + std::to_string(soldiers) + " soldiers go down, " + std::to_string(aliens) + " guards still alive above");
		save->setAborted(true);
		bs->finishBattle(true, down);
		return;
	}
	if (type == "STR_MARS_THE_FINAL_ASSAULT")
	{
		report("mars_cydonia_final_stage", soldiers > 0 && aliens > 0, type + ": " + std::to_string(soldiers) + " soldiers carried over, " + std::to_string(aliens) + " aliens");
		bs->finishBattle(false, soldiers);
		const bool won = bs->getGame()->getSavedGame()->getEnding() == END_WIN;
		report("mars_cydonia_victory", won, std::string("the final assault won: game ending ") + (won ? "victory" : "not set"));
		finishAssault(bs->getGame());
		return;
	}
	if (type == "STR_MARS_PYRAMID_P2")
	{
		std::ostringstream sets;
		for (auto *set : *save->getMapDataSets()) sets << " " << set->getName();
		runner.marsVaultSeen = true;
		report("mars_vault_stage", save->getMapSizeX() == 60 && save->getMapSizeY() == 60 && save->getMapSizeZ() == 2 && soldiers > 0 && aliens > 0
			&& sets.str().find("MR_CRYPT1") != std::string::npos,
			"stage 2 map " + std::to_string(save->getMapSizeX()) + "x" + std::to_string(save->getMapSizeY()) + "x" + std::to_string(save->getMapSizeZ())
			+ ", sets" + sets.str() + "; " + std::to_string(soldiers) + " soldiers carried over, " + std::to_string(aliens) + " aliens");
	}
	else
	{
		report("mars_battle_" + runner.marsStep, soldiers > 0 && aliens > 0, type + ": " + std::to_string(soldiers) + " soldiers, " + std::to_string(aliens)
			+ " aliens, map " + std::to_string(save->getMapSizeX()) + "x" + std::to_string(save->getMapSizeY()) + "x" + std::to_string(save->getMapSizeZ()));
	}
	if (sneak)
	{
		int inExit = 0;
		BattleItem *key = nullptr;
		for (auto *item : *save->getItems()) if (item->getRules()->getType() == "STR_MARTIAN_KEYSTONE") key = item;
		const bool lies = key && key->getTile();
		for (auto *u : *save->getUnits())
		{
			if (u->getOriginalFaction() != FACTION_PLAYER || u->isOut() || !u->isInExitArea(END_POINT)) continue;
			++inExit;
			if (!lies || runner.marsStep == "vault_retreat" || !key->getTile()) continue;
			key->getTile()->removeItem(key);
			key->setTile(nullptr);
			key->moveToOwner(u);
		}
		report("mars_vault_way_out_" + runner.marsStep, inExit == soldiers && lies, std::to_string(inExit) + " of " + std::to_string(soldiers) + " soldiers arrive in the way out, the keystone " + (lies ? "lies in the vault" : "is missing"));
		runner.phase = Phase::MarsGeo;
		save->setAborted(true);
		bs->finishBattle(true, inExit);
		return;
	}
	Log(LOG_INFO) << "[FIRETEST] Mars: winning " << type;
	runner.phase = type == "STR_MARS_PYRAMID_P1" || type == "STR_MARS_CYDONIA_LANDING" ? Phase::MarsBattle : Phase::MarsGeo;
	bs->finishBattle(false, soldiers);
}

void startBattle(Game *game)
{
	if (runner.mars)
	{
		startMars(game);
		return;
	}
	if (!runner.assault.empty())
	{
		startAssault(game);
		return;
	}
	if (!runner.makeSave.empty())
	{
		makeTerrorSave(game);
		return;
	}
	runner.out.open(runner.outPath, std::ios::out | std::ios::trunc);
	runner.phase = Phase::Static;
	RNG::setSeed(runner.seed ? runner.seed : SEED);
	Log(LOG_INFO) << "[FIRETEST] starting, results -> " << runner.outPath;

	const Mod *mod = game->getMod();
	SavedGame *save = new SavedGame();
	Base *base = new Base(mod);
	YAML::YamlRootNodeReader startingBaseReader(mod->getDefaultStartingBase(), "(starting base template)");
	base->load(startingBaseReader, save, true, true);
	save->getBases()->push_back(base);
	for (auto *s : *base->getSoldiers()) delete s;
	base->getSoldiers()->clear();
	for (auto *c : *base->getCrafts()) delete c;
	base->getCrafts()->clear();
	base->getStorageItems()->clear();

	Craft *craft = new Craft(mod->getCraft("STR_SKYRANGER", true), base, 1);
	base->getCrafts()->push_back(craft);
	RuleSoldier *ruleSoldier = mod->getSoldier(mod->getSoldiersList().front(), true);
	for (int i = 0; i < 4; ++i)
	{
		Soldier *soldier = mod->genSoldier(save, ruleSoldier, -1);
		base->getSoldiers()->push_back(soldier);
		soldier->setCraft(craft);
	}
	save->makeAllResearchDiscovered(mod);
	save->setDifficulty(DIFF_BEGINNER);
	game->setSavedGame(save);

	SavedBattleGame *bgame = new SavedBattleGame(game->getMod(), game->getLanguage());
	save->setBattleGame(bgame);
	const bool noUfo = runner.ufoType == "none";
	bgame->setMissionType(noUfo ? runner.missionType : "STR_UFO_GROUND_ASSAULT");
	BattlescapeGenerator bgen = BattlescapeGenerator(game);
	bgen.setTerrain(game->getMod()->getTerrain(runner.pump ? "URBAN" : !runner.lookTerrain.empty() ? runner.lookTerrain : runner.collapse ? runner.collapseTerrain : !runner.supportTerrain.empty() ? runner.supportTerrain
		: runner.spreadTerrain.empty() ? "CULTA" : runner.spreadTerrain, true));
	if (!noUfo)
	{
		Ufo *ufo = new Ufo(mod->getUfo(runner.ufoType, true), 1);
		ufo->setId(1);
		ufo->setStatus(Ufo::LANDED);
		craft->setDestination(ufo);
		save->getUfos()->push_back(ufo);
		bgen.setUfo(ufo);
	}
	craft->setSpeed(0);
	bgen.setCraft(craft);
	bgen.setWorldShade(runner.shade);
	bgen.setAlienRace("STR_SECTOID");
	bgen.setAlienItemlevel(0);
	bgame->setDepth(0);
	bgen.run();

	Options::baseXResolution = Options::baseXBattlescape;
	Options::baseYResolution = Options::baseYBattlescape;
	game->getScreen()->resetDisplay(false);
	BattlescapeState *bs = new BattlescapeState;
	bs->getBattleGame()->spawnFromPrimedItems();
	game->pushState(bs);
	bgame->setBattleState(bs);
	bgame->startFirstTurn();
}

void think(BattlescapeState *bs)
{
	if (runner.phase == Phase::AssaultBattle)
	{
		assaultEndBattle(bs);
		return;
	}
	if (runner.phase == Phase::MarsBattle)
	{
		marsEndBattle(bs);
		return;
	}
	SavedBattleGame *save = bs->getGame()->getSavedGame()->getSavedBattle();
	switch (runner.phase)
	{
	case Phase::Static:
		if (runner.fleeRange >= 0) Mod::FIRE_AI_CIVILIAN_FLEE_RANGE = runner.fleeRange;
		runner.out << "{\"config\":{\"fireIgniteChance\":" << Mod::FIRE_IGNITE_CHANCE
			<< ",\"fireIgniteOnEnter\":" << Mod::FIRE_IGNITE_ON_ENTER
			<< ",\"fireStopOnIgnite\":" << (Mod::FIRE_STOP_ON_IGNITE ? "true" : "false")
			<< ",\"fireMinBurnTurns\":" << Mod::FIRE_MIN_BURN_TURNS
			<< ",\"fireAiPathCost\":" << Mod::FIRE_AI_PATH_COST
			<< ",\"fireAiPathCostScaled\":" << (Mod::FIRE_AI_PATH_COST_SCALED ? "true" : "false")
			<< ",\"fireAiEscapePenalty\":" << Mod::FIRE_AI_ESCAPE_PENALTY
			<< ",\"fireAiAvoidStanding\":" << (Mod::FIRE_AI_AVOID_STANDING ? "true" : "false")
			<< ",\"fireSpreadUpDivisor\":" << Mod::FIRE_SPREAD_UP_DIVISOR
			<< ",\"fireSpreadUpBonus\":" << Mod::FIRE_SPREAD_UP_BONUS
			<< ",\"seed\":" << SEED
			<< ",\"map\":[" << save->getMapSizeX() << "," << save->getMapSizeY() << "," << save->getMapSizeZ() << "]}}" << std::endl;
		if (runner.pump)
		{
			if (startPump(bs)) runner.phase = Phase::PumpWait;
			else finish(bs);
			break;
		}
		if (!runner.lookTerrain.empty())
		{
			const int X = save->getMapSizeX(), Y = save->getMapSizeY();
			runner.lookSpots = { Position(X / 2, Y / 2, 0), Position(X / 4, Y / 4, 0), Position(3 * X / 4, Y / 4, 0), Position(X / 4, 3 * Y / 4, 0), Position(3 * X / 4, 3 * Y / 4, 0) };
			for (int i = 0; i < save->getMapSizeXYZ(); ++i)
				for (TilePart part : { O_WESTWALL, O_NORTHWALL, O_FLOOR })
					save->getTile(i)->setDiscovered(true, part);
			int craftTiles = 0, soldiers = 0, civilians = 0, aliens = 0;
			for (int i = 0; i < save->getMapSizeXYZ(); ++i)
				for (int p = O_FLOOR; p < O_MAX; ++p)
				{
					MapData *m = save->getTile(i)->getMapData((TilePart)p);
					if (m && m->getDataset()->getName() == "PLANE") { ++craftTiles; break; }
				}
			for (auto *u : *save->getUnits())
			{
				if (u->isOut()) continue;
				if (u->getFaction() == FACTION_PLAYER) ++soldiers;
				else if (u->getFaction() == FACTION_NEUTRAL) ++civilians;
				else ++aliens;
			}
			{
				bool armed;
				const auto n = alienCounts(save, armed);
				report("look_aliens", armed || runner.missionType.rfind("STR_MARS_", 0) != 0, countsText(n) + (armed ? "" : " (some unarmed)"));
			}
			Position c;
			if (runner.regentTest)
			{
				for (auto *u : *save->getUnits()) if (u->getFaction() == FACTION_HOSTILE && !u->isOut()) u->instaKill();
				runner.phase = Phase::RegentWait;
				break;
			}
			if (runner.grasp)
			{
				testGrasper(bs, save);
				finish(bs);
				break;
			}
			if (runner.moreGuardians && forceOpenArea(save, 15, 7, c))
			{
				int i = 0;
				bool whole = true;
				std::string blank;
				for (const char *type : { runner.regentShot ? "STR_REGENT_RULER" : "STR_REGENT_ROBED", "STR_CALCIUM_MAN_SOLDIER", "STR_ETHEREAL_GRAND_MASTER", "STR_GRASPER_TERRORIST", "STR_ETHEREAL_LEGATE", "STR_MARS_CRAWLER_TERRORIST" })
				{
					BattleUnit *u = spawn(save, type, FACTION_HOSTILE, c + Position(1 + 2 * i, 1, 0));
					u->setDirection(3);
					u->setVisible(true);
					if (u->getArmor()->getSize() == 1) // the same kind falling, half way
					{
						BattleUnit *f = spawn(save, type, FACTION_HOSTILE, c + Position(1 + 2 * i, 5, 0));
						f->setVisible(true);
						f->setHealthForTest(0);
						f->startFalling();
						for (int k = 0; k < u->getArmor()->getDeathFrames() / 2; ++k) f->keepFalling();
					}
					const SurfaceSet *set = bs->getGame()->getMod()->getSurfaceSet(u->getArmor()->getSpriteSheet());
					const int routine = u->getArmor()->getDrawingRoutine(), first = routine == 1 ? 64 : routine == 4 ? 72 : routine == 9 ? 25 : 264;
					for (int k = 0; u->getArmor()->getSize() == 1 && k < u->getArmor()->getDeathFrames(); ++k)
						if (!set->getFrame(first + k)) { whole = false; blank += std::string(" ") + type; }
					++i;
				}
				i = 0;
				for (const char *type : { "STR_REGENT_CORPSE", "STR_CALCIUM_MAN_CORPSE", "STR_GRAND_MASTER_CORPSE", "STR_GRASPER_CORPSE", "STR_LEGATE_CORPSE" })
					save->createItemForTile(type, save->getTile(c + Position(1 + 2 * i++, 3, 0)));
				const Position at[] = { Position(0, 0, 0), Position(1, 0, 0), Position(0, 1, 0), Position(1, 1, 0) };
				for (int k = 0; k < 4; ++k) save->createItemForTile("MARS_CRAWLER_CORPSE_" + std::to_string(k + 1), save->getTile(c + Position(11, 4, 0) + at[k]));
				report("guardians_more_frames", whole, "death frames missing:" + (blank.empty() ? " none" : blank));
				runner.lookSpots = { c + Position(4, 3, 0), c + Position(4, 3, 0), c + Position(10, 3, 0) };
				save->setGlobalShade(1);
				save->getTileEngine()->calculateLighting(LL_AMBIENT, TileEngine::invalid, 0, true);
			}
			else if (runner.guardians && forceOpenArea(save, 15, 7, c))
			{
				int i = 0;
				for (const char *type : { "STR_AQUATOID_SOLDIER", "STR_TASOTH_SOLDIER", "STR_BIODRONE_TERRORIST", "STR_TENTACULAT_TERRORIST", "STR_TRISCENE_TERRORIST", "STR_SECTOID_SOLDIER" })
				{
					BattleUnit *u = spawn(save, type, FACTION_HOSTILE, c + Position(1 + 2 * i, 1, 0));
					u->setDirection(3);
					u->setVisible(true);
					i += u->getArmor()->getSize();
				}
				i = 0;
				for (const char *type : { "STR_AQUATOID_CORPSE", "STR_TASOTH_CORPSE", "STR_BIODRONE_CORPSE", "STR_TENTACULAT_CORPSE" })
					save->createItemForTile(type, save->getTile(c + Position(1 + 2 * i++, 4, 0)));
				const Position at[] = { Position(0, 0, 0), Position(1, 0, 0), Position(0, 1, 0), Position(1, 1, 0) };
				for (int k = 0; k < 4; ++k) save->createItemForTile("TRISCENE_CORPSE_" + std::to_string(k + 1), save->getTile(c + Position(9, 4, 0) + at[k]));
				// a Tentaculat's victim: a zombie with its own kind inside
				const Unit *zombie = save->getMod()->getUnit(save->getMod()->getItem("TENTACULAT_WEAPON", true)->getZombieUnit(save->getUnits()->front()), false);
				BattleUnit *z = zombie ? spawn(save, zombie->getType(), FACTION_HOSTILE, c + Position(13, 5, 0)) : nullptr;
				BattleUnit *hatched = z ? save->convertUnit(z) : nullptr;
				report("guardians_zombie", hatched && hatched->getType() == "STR_TENTACULAT_TERRORIST", "a Tentaculat's victim turns into " + (zombie ? zombie->getType() : std::string("nothing"))
					+ ", which hatches " + (hatched ? hatched->getType() : std::string("nothing")));
				if (hatched) hatched->setVisible(true);
				runner.lookSpots = { c + Position(4, 3, 0), c + Position(4, 3, 0), c + Position(10, 3, 0) };
				save->setGlobalShade(1);
				save->getTileEngine()->calculateLighting(LL_AMBIENT, TileEngine::invalid, 0, true);
			}
			std::ostringstream snd;
			bool soundsOk = true;
			for (auto *set : *save->getMapDataSets())
			{
				if (set->getWalkOffset() < 0 && set->getDoorSound() < 0) continue;
				snd << set->getName() << " " << set->getWalkOffset() << "/" << set->getDoorSound() << "/" << set->getSlidingDoorSound() << " ";
				for (int id : { set->getWalkOffset(), set->getWalkOffset() + 13, set->getDoorSound(), set->getSlidingDoorSound() })
					if (id >= 0 && !bs->getGame()->getMod()->getSoundByDepth(0, id)) soundsOk = false;
			}
			report("look_sounds_" + runner.lookTerrain, soundsOk, snd.str().empty() ? std::string("all sets play the global sounds") : "walkOffset/door/sliding door per set (sound ids): " + snd.str());
			report("look_" + runner.lookTerrain, true, "skyranger tiles " + std::to_string(craftTiles) + ", soldiers " + std::to_string(soldiers)
				+ ", civilians " + std::to_string(civilians) + ", aliens " + std::to_string(aliens) + ", map " + std::to_string(X) + "x" + std::to_string(Y) + "x" + std::to_string(save->getMapSizeZ()) + ", shade " + std::to_string(runner.shade));
			if (runner.deck) runDeckTests(save);
			runner.phase = Phase::Look;
			break;
		}
		if (runner.breach)
		{
			runBreachTests(save);
			finish(bs);
			break;
		}
		if (runner.collapse)
		{
			runCollapseTests(save);
			finish(bs);
			break;
		}
		if (!runner.supportTerrain.empty())
		{
			runSupportScan(save);
			finish(bs);
			break;
		}
		if (!runner.spreadTerrain.empty())
		{
			runSpreadStudy(save);
			finish(bs);
			break;
		}
		if (runner.show)
		{
			setupShow(bs);
			runner.phase = Phase::Show;
			break;
		}
		runStaticTests(save);
		runner.phase = Phase::WalkStart;
		break;
	case Phase::Show:
	{
		++runner.showFrame;
		trackScene(save, runner.showFrame == 1);
		{
			bool projectile = false;
			for (auto *st : bs->getBattleGame()->getStates())
				if (st && std::string(typeid(*st).name()).find("ProjectileFlyBState") != std::string::npos) projectile = true;
			const BattleUnit *sel = save->getSelectedUnit();
			for (auto &t : runner.tracked)
			{
				bool now = projectile && sel == t.unit;
				if (now && !t.shooting) ++t.shots;
				t.shooting = now;
			}
		}
		if (runner.showFrame == 20)
		{
			shot(bs, "show_00_scene");
		}
		else if (runner.showFrame == 25 && !runner.endTurnRequested)
		{
			runner.endTurnRequested = true;
			bs->getBattleGame()->requestEndTurn(false);
		}
		else if (runner.finalFrame < 0 && runner.endTurnRequested && save->getSide() == FACTION_PLAYER && save->getTurn() >= 2
			&& !bs->getBattleGame()->isBusy() && runner.showFrame > 40)
		{
			// back to the player: recentre on the scene, let it redraw, then take the final shot
			bs->getMap()->getCamera()->setViewLevel(0);
			bs->getMap()->getCamera()->centerOnPosition(runner.sceneCenter);
			runner.finalFrame = runner.showFrame;
		}
		else if (runner.finalFrame >= 0 && runner.showFrame > runner.finalFrame + 30)
		{
			shot(bs, "show_99_turn2");
			trackScene(save, true);
			std::ostringstream d;
			bool pass = true;
			for (auto &t : runner.tracked)
			{
				if (t.unit->getFaction() != FACTION_HOSTILE) continue;
				bool fears = t.unit->avoidsFire() && !t.unit->isFireImmune();
				d << t.label << " " << str(t.start) << "->" << str(t.unit->getPosition()) << " fire steps " << t.fireSteps.size() << "; ";
				if (fears && Mod::FIRE_AI_AVOID_STANDING) pass = pass && t.fireSteps.empty();
			}
			report("ai_turn_respects_firewall", pass, d.str());
			{
				auto &t = runner.tracked.front(); // sectoid_in_fire
				std::ostringstream e;
				const int tuMax = t.unit->getBaseStats()->tu;
				const bool keptActing = t.shots > 0 || t.unit->getTimeUnits() < tuMax - 8; // more than the one exit step
				e << "first move " << (t.moved ? (t.firstMoveSafe ? "out of the fire" : "onto fire") : "none")
				  << ", kept acting " << keptActing << ", shots fired " << t.shots
				  << ", ended at " << str(t.unit->getPosition()) << " with " << t.unit->getTimeUnits() << "/" << tuMax << " TU";
				bool ok;
				if (Mod::FIRE_AI_AVOID_STANDING)
					ok = t.moved && t.firstMoveSafe && keptActing; // shooting afterwards is the normal AI's choice
				else
				{
					ok = true;
					e << " (stock: informational)";
				}
				report("fire_exit_then_acts", ok, e.str());
			}
			finish(bs);
		}
		if (runner.showFrame % 3000 == 0)
		{
			// diagnostics: who is acting and what the battle state stack looks like
			const BattleUnit *sel = save->getSelectedUnit();
			runner.out << "{\"diag\":{\"ms\":" << (nowMs() - runner.showStart) << ",\"turn\":" << save->getTurn()
				<< ",\"side\":" << (int)save->getSide() << ",\"busy\":" << bs->getBattleGame()->isBusy();
			if (sel)
			{
				runner.out << ",\"selected\":{\"id\":" << sel->getId() << ",\"type\":\"" << sel->getType()
					<< "\",\"pos\":" << str(sel->getPosition()) << ",\"status\":" << (int)sel->getStatus()
					<< ",\"tu\":" << sel->getTimeUnits() << "}";
			}
			runner.out << ",\"states\":[";
			bool first = true;
			for (auto *st : bs->getBattleGame()->getStates())
			{
				runner.out << (first ? "" : ",") << "\"" << typeid(*st).name() << "\"";
				first = false;
			}
			runner.out << "]}}" << std::endl;
		}
		if (runner.finalFrame < 0 && nowMs() - runner.showStart > 90000)
		{
			report("show_scene", false, "timed out waiting for the alien turn");
			finish(bs);
		}
		break;
	}
	case Phase::WalkStart:
		if (bs->getBattleGame()->isBusy()) break;
		if (runner.walks.empty()) planWalks(save);
		if (runner.walkIndex >= runner.walks.size())
		{
			runner.phase = Phase::CyberStart;
			break;
		}
		runner.waitFrames = 0;
		if (startWalk(bs))
			runner.phase = Phase::WalkWait;
		else
			++runner.walkIndex;
		break;
	case Phase::WalkWait:
		if (++runner.waitFrames > 3 && !bs->getBattleGame()->isBusy() && bs->getBattleGame()->getStates().empty())
		{
			finishWalk(save);
			++runner.walkIndex;
			runner.phase = Phase::WalkStart;
		}
		else if (nowMs() - runner.walkStartTicks > 90000)
		{
			unfreezeOthers();
			report(runner.walks[runner.walkIndex].name, false, "timed out waiting for the walk to finish");
			++runner.walkIndex;
			runner.phase = Phase::WalkStart;
		}
		break;
	case Phase::Look:
	{
		const int spot = runner.lookFrame / 20, step = runner.lookFrame % 20;
		++runner.lookFrame;
		if (spot >= (int)runner.lookSpots.size())
		{
			if (runner.turns > 0)
			{
				if (runner.guardians) // the squad a few steps from the line-up, tough enough to last
				{
					int i = 0;
					for (auto *u : *save->getUnits())
					{
						if (u->getFaction() != FACTION_PLAYER || u->isOut()) continue;
						u->setTile(nullptr, save);
						save->setUnitPosition(u, runner.lookSpots[0] + Position(-3 + 3 * i++, 3, 0));
						u->setHealthForTest(250);
					}
					if (runner.touch)
						for (auto *u : *save->getUnits())
							if (u->getFaction() == FACTION_HOSTILE && !u->isOut() && (u->getType() != "STR_TENTACULAT_TERRORIST" || Position::distance2d(u->getPosition(), runner.lookSpots[0]) > 6)) u->instaKill();
				}
				if (runner.civilians) setupCivilians(save);
				runner.turnsStart = nowMs();
				runner.phase = Phase::Turns;
				break;
			}
			finish(bs);
			break;
		}
		if (step == 0)
		{
			bs->getMap()->getCamera()->setViewLevel(0);
			bs->getMap()->getCamera()->centerOnPosition(runner.lookSpots[spot]);
		}
		else if (step == 15)
		{
			shot(bs, "look_" + runner.lookTerrain + "_s" + std::to_string(runner.shade) + "_" + std::to_string(spot));
		}
		break;
	}
	case Phase::Turns:
	{
		if (runner.civilians)
			for (auto *u : *save->getUnits()) if (runner.civIds.count(u->getId()) && u->getFire() > 0) runner.civBurnt.insert(u->getId());
		if (save->getSide() != FACTION_PLAYER || bs->getBattleGame()->isBusy() || !bs->getBattleGame()->getStates().empty()) break;
		if (runner.civilians)
		{
			int alive = 0, closeToFire = 0;
			for (auto *u : *save->getUnits())
				if (runner.civIds.count(u->getId()) && !u->isOut()) { ++alive; closeToFire += fireDistanceSq(save, u->getPosition()) <= 16; }
			const bool on = Mod::FIRE_AI_CIVILIAN_FLEE_RANGE > 0;
			std::ostringstream d;
			d << "after " << runner.turnsPlayed << " turns " << alive << " of " << runner.civIds.size() << " civilians up, " << closeToFire << " within 4 tiles of fire, " << runner.civBurnt.size() << " have burnt, "
			  << runner.civSteps << " steps, " << runner.civIntoFire << " from safe ground into fire";
			report("civilians_turn_" + std::to_string(runner.turnsPlayed), !on || runner.civIntoFire == 0, d.str());
		}
		std::map<std::string, int> alive;
		int soldiers = 0;
		for (auto *u : *save->getUnits())
			if (!u->isOut()) { ++alive[u->getType()]; soldiers += u->getFaction() == FACTION_PLAYER; }
		report("turns_" + std::to_string(runner.turnsPlayed), true, "alive: " + countsText(alive));
		if (runner.turnsPlayed == runner.turns || soldiers < 2)
		{
			report("turns", runner.turnsPlayed > 0, std::to_string(runner.turnsPlayed) + " turns played in " + std::to_string((nowMs() - runner.turnsStart) / 1000) + " s, no crash");
			finish(bs);
			break;
		}
		++runner.turnsPlayed;
		bs->getBattleGame()->requestEndTurn(false);
		break;
	}
	case Phase::RegentWait:
		if (regentThink(bs)) finish(bs);
		break;
	case Phase::PumpWait:
		if (checkPump(bs)) finish(bs);
		break;
	case Phase::CyberStart:
		if (bs->getBattleGame()->isBusy() || !bs->getBattleGame()->getStates().empty()) break;
		if (runner.cyberCase > 1)
		{
			finish(bs);
			break;
		}
		if (startCyber(bs))
			runner.phase = Phase::CyberWait;
		else
			++runner.cyberCase;
		break;
	case Phase::CyberWait:
		if (checkCyber(bs))
		{
			// the burn-tick case ends the player turn, so it runs last and the test quits from the alien turn
			if (++runner.cyberCase > 1)
				finish(bs);
			else
			{
				retire(save, runner.witness);
				runner.phase = Phase::CyberStart;
			}
		}
		break;
	default:
		break;
	}
}

} // namespace FireTest

}
