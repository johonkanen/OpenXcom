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
#include <fstream>
#include <sstream>
#include <vector>
#include <set>
#include <functional>
#include <typeinfo>
#include "../Engine/Game.h"
#include "../Engine/Screen.h"
#include "../Engine/Options.h"
#include "../Engine/CrossPlatform.h"
#include "../Engine/Logger.h"
#include "../Engine/RNG.h"
#include "../Engine/Yaml.h"
#include "../Mod/Mod.h"
#include "../Mod/Unit.h"
#include "../Mod/Armor.h"
#include "../Mod/MapData.h"
#include "../Mod/RuleSoldier.h"
#include "../Mod/RuleUfo.h"
#include "../Savegame/SavedGame.h"
#include "../Savegame/SavedBattleGame.h"
#include "../Savegame/Base.h"
#include "../Savegame/Craft.h"
#include "../Savegame/ItemContainer.h"
#include "../Savegame/Soldier.h"
#include "../Savegame/Ufo.h"
#include "../Savegame/Tile.h"
#include "../Savegame/BattleUnit.h"
#include "BattlescapeGenerator.h"
#include "BattlescapeState.h"
#include "BattlescapeGame.h"
#include "UnitWalkBState.h"
#include "Pathfinding.h"
#include "AIModule.h"
#include "Map.h"
#include "Camera.h"
#include "TileEngine.h"

namespace OpenXcom
{

namespace FireTest
{

namespace
{

const uint64_t SEED = 20261129;

enum class Phase { Off, Static, WalkStart, WalkWait, Show, Done };

struct Runner
{
	std::string outPath;
	bool show = false;
	// show mode state
	struct Tracked { std::string label; BattleUnit *unit; Position last; int lastFire; Position start = {}; std::vector<Position> fireSteps = {}; };
	std::vector<Tracked> tracked;
	int showFrame = 0, shots = 0, finalFrame = -1;
	Uint32 showStart = 0;
	Position sceneCenter;
	bool endTurnRequested = false;
	std::ofstream out;
	Phase phase = Phase::Off;
	int passed = 0, failed = 0;
	std::set<int> usedTiles;
	// walk test state
	BattleUnit *walker = nullptr;
	Position walkStart, walkFire, walkDest;
	int waitFrames = 0;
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
bool findOpenArea(SavedBattleGame *save, int w, int h, Position &corner)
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
	  << ", fireSpreadUpDivisor " << Mod::FIRE_SPREAD_UP_DIVISOR;
	bool expect = Mod::FIRE_SPREAD_UP_DIVISOR > 0;
	if (above->getFire()) d << ", above caught fire after " << rounds << " rounds";
	else d << ", above did not catch fire in " << rounds << " rounds";
	report("spread_up", expect ? above->getFire() > 0 : above->getFire() == 0, d.str());
	below->setFire(0); below->setSmoke(0);
	above->setFire(0); above->setSmoke(0);
}

void runStaticTests(SavedBattleGame *save)
{
	// big areas first, while the map still has plenty of open ground
	testPathAroundFirewall(save);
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
	testSpreadUp(save);
}

// ---------------------------------------------------------------- walk test (needs the game loop)

bool startWalkTest(BattlescapeState *bs)
{
	SavedBattleGame *save = bs->getGame()->getSavedGame()->getSavedBattle();
	Position c;
	if (!findOpenArea(save, 7, 3, c)) { report("walk_into_fire_stops", false, "no open area"); return false; }
	for (auto *u : *save->getUnits())
	{
		if (u->getFaction() == FACTION_PLAYER && !u->isOut() && u->getArmor()->getSize() == 1)
		{
			runner.walker = u;
			break;
		}
	}
	if (!runner.walker) { report("walk_into_fire_stops", false, "no soldier"); return false; }
	runner.walkStart = c + Position(1, 1, 0);
	runner.walkFire = c + Position(3, 1, 0);
	runner.walkDest = c + Position(5, 1, 0);
	save->setUnitPosition(runner.walker, runner.walkStart);
	runner.walker->setFire(0);
	runner.walker->setTimeUnits(runner.walker->getBaseStats()->tu);
	burn(save, runner.walkFire);

	BattleAction ba;
	ba.actor = runner.walker;
	ba.type = BA_WALK;
	ba.target = runner.walkDest;
	ba.ignoreSpottedEnemies = true;
	save->getPathfinding()->calculate(runner.walker, runner.walkDest, BAM_NORMAL);
	if (save->getPathfinding()->getStartDirection() == -1)
	{
		report("walk_into_fire_stops", false, "no path");
		return false;
	}
	bs->getBattleGame()->statePushBack(new UnitWalkBState(bs->getBattleGame(), ba));
	return true;
}

void finishWalkTest(SavedBattleGame *save)
{
	Position at = runner.walker->getPosition();
	std::ostringstream d;
	d << "start " << str(runner.walkStart) << ", fire " << str(runner.walkFire) << ", dest " << str(runner.walkDest)
	  << ", stopped at " << str(at) << ", burn " << runner.walker->getFire()
	  << ", fireStopOnIgnite " << Mod::FIRE_STOP_ON_IGNITE;
	bool burning = runner.walker->getFire() > 0;
	bool pass;
	if (Mod::FIRE_IGNITE_ON_ENTER >= 100 && Mod::FIRE_STOP_ON_IGNITE)
		pass = at == runner.walkFire && burning;
	else if (Mod::FIRE_IGNITE_ON_ENTER >= 100)
		pass = at == runner.walkDest && burning;
	else
		pass = at == runner.walkDest;
	report("walk_into_fire_stops", pass, d.str());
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
	if (soldier) runner.tracked.push_back({ "soldier", soldier, {}, -1 });
	for (auto &t : runner.tracked) t.start = t.unit->getPosition();
	save->revealMap(); // not setDebugMode(): in debug mode the alien turn waits for manual play
	for (auto &t : runner.tracked) t.unit->setVisible(true);
	save->getTileEngine()->calculateLighting(LL_AMBIENT, TileEngine::invalid, 0, true);
	bs->getMap()->getCamera()->setViewLevel(0);
	bs->getMap()->getCamera()->centerOnPosition(c + Position(6, 4, 0));
	runner.sceneCenter = c + Position(6, 4, 0);
	runner.showStart = SDL_GetTicks();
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

bool requested()
{
	const auto &args = CrossPlatform::getArgs();
	for (size_t i = 1; i + 1 < args.size(); ++i)
	{
		if (args[i] == "-fireShow")
		{
			runner.show = true;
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

void startBattle(Game *game)
{
	runner.out.open(runner.outPath, std::ios::out | std::ios::trunc);
	runner.phase = Phase::Static;
	RNG::setSeed(SEED);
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
	bgame->setMissionType("STR_UFO_GROUND_ASSAULT");
	BattlescapeGenerator bgen = BattlescapeGenerator(game);
	bgen.setTerrain(game->getMod()->getTerrain("CULTA", true));
	Ufo *ufo = new Ufo(mod->getUfo("STR_SMALL_SCOUT", true), 1);
	ufo->setId(1);
	ufo->setStatus(Ufo::LANDED);
	craft->setDestination(ufo);
	save->getUfos()->push_back(ufo);
	bgen.setUfo(ufo);
	craft->setSpeed(0);
	bgen.setCraft(craft);
	bgen.setWorldShade(0);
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
	SavedBattleGame *save = bs->getGame()->getSavedGame()->getSavedBattle();
	switch (runner.phase)
	{
	case Phase::Static:
		runner.out << "{\"config\":{\"fireIgniteChance\":" << Mod::FIRE_IGNITE_CHANCE
			<< ",\"fireIgniteOnEnter\":" << Mod::FIRE_IGNITE_ON_ENTER
			<< ",\"fireStopOnIgnite\":" << (Mod::FIRE_STOP_ON_IGNITE ? "true" : "false")
			<< ",\"fireMinBurnTurns\":" << Mod::FIRE_MIN_BURN_TURNS
			<< ",\"fireAiPathCost\":" << Mod::FIRE_AI_PATH_COST
			<< ",\"fireAiPathCostScaled\":" << (Mod::FIRE_AI_PATH_COST_SCALED ? "true" : "false")
			<< ",\"fireAiEscapePenalty\":" << Mod::FIRE_AI_ESCAPE_PENALTY
			<< ",\"fireAiAvoidStanding\":" << (Mod::FIRE_AI_AVOID_STANDING ? "true" : "false")
			<< ",\"fireSpreadUpDivisor\":" << Mod::FIRE_SPREAD_UP_DIVISOR
			<< ",\"seed\":" << SEED
			<< ",\"map\":[" << save->getMapSizeX() << "," << save->getMapSizeY() << "," << save->getMapSizeZ() << "]}}" << std::endl;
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
			finish(bs);
		}
		if (runner.showFrame % 3000 == 0)
		{
			// diagnostics: who is acting and what the battle state stack looks like
			const BattleUnit *sel = save->getSelectedUnit();
			runner.out << "{\"diag\":{\"ms\":" << (SDL_GetTicks() - runner.showStart) << ",\"turn\":" << save->getTurn()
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
		if (runner.finalFrame < 0 && SDL_GetTicks() - runner.showStart > 60000)
		{
			report("show_scene", false, "timed out waiting for the alien turn");
			finish(bs);
		}
		break;
	}
	case Phase::WalkStart:
		if (bs->getBattleGame()->isBusy()) break;
		runner.phase = startWalkTest(bs) ? Phase::WalkWait : Phase::Done;
		runner.waitFrames = 0;
		if (runner.phase == Phase::Done) finish(bs);
		break;
	case Phase::WalkWait:
		if (++runner.waitFrames > 3 && !bs->getBattleGame()->isBusy() && bs->getBattleGame()->getStates().empty())
		{
			finishWalkTest(save);
			finish(bs);
		}
		else if (runner.waitFrames > 2000)
		{
			report("walk_into_fire_stops", false, "timed out waiting for the walk to finish");
			finish(bs);
		}
		break;
	default:
		break;
	}
}

} // namespace FireTest

}
