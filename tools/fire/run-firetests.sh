#!/usr/bin/env bash
# Automated fire tests, headless (SDL dummy video driver), native Linux build.
#
#   ./run-firetests.sh            Fire_Overhaul on and stock, checks + firewall scene
#   ./run-firetests.sh overhaul   only Fire_Overhaul on
#   ./run-firetests.sh stock      only stock settings
#   ./run-firetests.sh spread [TERRAIN...]
#                                 spread study (both modes): incendiary throws at random spots of
#                                 each terrain (default CULTA FOREST JUNGLE), grouped by vegetation
#   ./run-firetests.sh support [CASE...]
#                                 building support scan (groundwork for collapse): for intact maps,
#                                 how many tiles above ground would hang unsupported per span limit.
#                                 CASE = TERRAIN or TERRAIN:UFO or TERRAIN:none:MISSION;
#                                 SUPPORT_SEEDS (default 5) maps per case
#
# Both modes also run the craftStaysAfterMission checks (assault_*.jsonl, chained ground missions): after a win
# the craft heads home with its wounded and the gear that came back, is redirected to a second UFO and is restocked at
# home (win); a retreat sends it home (abort); with the option off it is stock (stock).
# Both modes also run the Mars_Ruins campaign checks (mars.jsonl) when that mod's maps are imported.
# "overhaul" turns on Fire_Overhaul and Building_Collapse; "stock" leaves both off.
# Output per mode in testenv/user-<mode>/: firetest.jsonl (checks), show.jsonl (scene
# trace + firewall check), show_00_scene.png / show_99_turn2.png (screenshots).
# Needs the fire-tests branch; builds into OXCE/build-linux.
set -euo pipefail
ROOT=$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")/../../.." && pwd)   # the folder holding OXCE and openxcom-mods
UFO_DIR=${UFO_DIR:-/mnt/c/Games/OpenXcom/UFO}   # your UFO game files
T=$ROOT/testenv
BIN=$ROOT/OXCE/build-linux/bin/openxcom
MODES=${1:-overhaul stock}
SPREAD=""
SUPPORT=""
if [ "${1:-}" = support ]; then
  shift
  SUPPORT=${*:-CULTA FOREST JUNGLE DESERT MOUNT POLAR URBAN:none:STR_TERROR_MISSION CULTA:STR_LARGE_SCOUT CULTA:STR_ABDUCTOR FOREST:STR_TERROR_SHIP CULTA:STR_BATTLESHIP DESERT:STR_SUPPLY_SHIP}
  MODES=${SUPPORT_MODES:-overhaul}
fi
if [ "${1:-}" = spread ]; then
  shift
  SPREAD=${*:-CULTA FOREST JUNGLE}
  MODES=${SPREAD_MODES:-overhaul stock}
fi

make -C "$ROOT/OXCE/build-linux" -j"$(nproc)" >/dev/null

# data folder: OXCE data + local copy of the UFO game files
mkdir -p "$T/data/TFTD"
ln -sfn "$ROOT/OXCE/bin/common" "$T/data/common"
ln -sfn "$ROOT/OXCE/bin/standard" "$T/data/standard"
[ -d "$T/data/UFO" ] || cp -r "$UFO_DIR" "$T/data/UFO"

status=0
for mode in $MODES; do
  U=$T/user-$mode
  rm -rf "$U" && mkdir -p "$U/mods"
  for m in "$ROOT"/openxcom-mods/*/; do [ -f "$m/metadata.yml" ] && cp -r "$m" "$U/mods/"; done
  tftd=$([ -d "$ROOT/openxcom-mods/TFTD_Terror_Sites/MAPS" ] && echo true || echo false)   # maps imported from your TFTD
  mars=$([ -d "$ROOT/openxcom-mods/Mars_Ruins/MAPS" ] && echo true || echo false)
  overhaul=$([ "$mode" = stock ] && echo false || echo true)
  cat > "$U/options.cfg" <<EOF
mods:
  - active: true
    id: xcom1
  - active: true
    id: Heavy_Laser_Auto_Shot
  - active: true
    id: Incendiary_Grenade
  - active: $overhaul
    id: Fire_Overhaul
  - active: $overhaul
    id: Building_Collapse
  - active: $tftd
    id: TFTD_Terror_Sites
  - active: $overhaul
    id: UFO_Interior_Breach
  - active: $mars
    id: Mars_Ruins
options:
  playIntro: false
  skipNextTurnScreen: true
  musicVolume: 0
  soundVolume: 0
  uiVolume: 0
EOF
  run() { (cd "$T" && SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy timeout 180 "$BIN" -data "$T/data" -user "$U" -cfg "$U" "$@" >/dev/null 2>&1) || true; }
  outs=()
  if [ -n "$SUPPORT" ]; then
    for c in $SUPPORT; do
      IFS=: read -r terrain ufo mission <<<"$c"
      args=(-fireSupport "$terrain")
      [ -n "$ufo" ] && args+=(-fireUfo "$ufo")
      [ -n "$mission" ] && args+=(-fireMission "$mission")
      for seed in $(seq 1 "${SUPPORT_SEEDS:-5}"); do
        f="$U/support_${c//:/_}_$seed.jsonl"
        run "${args[@]}" -fireSeed "$seed" -fireTest "$f"
        outs+=("$f")
      done
    done
  elif [ -n "$SPREAD" ]; then
    for terrain in $SPREAD; do
      run -fireSpread "$terrain" -fireTest "$U/spread_$terrain.jsonl"
      outs+=("$U/spread_$terrain.jsonl")
    done
  else
    run -fireTest "$U/firetest.jsonl"
    run -fireShow 1 -fireTest "$U/show.jsonl"
    run -firePump 1 -fireSeed 2 -fireTest "$U/pump.jsonl"   # seed 2: URBAN map with the gas station block
    run -fireCollapse 1 -fireSeed 2 -fireTest "$U/collapse.jsonl"
    run -fireCollapse FOREST -fireSeed 2 -fireTest "$U/collapse_forest.jsonl"
    run -fireCollapse JUNGLE -fireSeed 2 -fireTest "$U/collapse_jungle.jsonl"
    run -fireBreach 1 -fireTest "$U/breach.jsonl"
    outs=("$U/firetest.jsonl" "$U/show.jsonl" "$U/pump.jsonl" "$U/collapse.jsonl" "$U/collapse_forest.jsonl" "$U/collapse_jungle.jsonl" "$U/breach.jsonl")
    # craftStaysAfterMission (a game option, not a mod): retreat from a landed UFO, check the craft on the geoscape
    for v in win abort stock; do
      run -fireAssault $v -fireTest "$U/assault_$v.jsonl"
      outs+=("$U/assault_$v.jsonl")
    done
    # fireAiCivilianFleeRange: fires beside every civilian of a city, then 6 turns: nobody steps into fire (overhaul)
    run -fireUfo none -fireLook URBAN -fireMission STR_TERROR_MISSION -fireCivilians 1 -fireTurns 6 -fireSeed 2 -fireTest "$U/civilians.jsonl"
    outs+=("$U/civilians.jsonl")
    # TFTD_Terror_Sites (if imported): the floors of the cargo ship (1, 2) and the cruise ship (3, 4) break open
    if [ "$tftd" = true ]; then
      for part in 1 2 3 4; do
        run -fireDeck $part -fireSeed 3 -fireTest "$U/deck$part.jsonl"
        outs+=("$U/deck$part.jsonl")
      done
    fi
    # Mars_Ruins (if imported): ruin sites and the pyramid spawn on their research, give their bounty, stop at the key
    if [ "$mars" = true ]; then
      # overhaul: the keystone is carried out past living guards; stock: pyramid and vault are cleared
      run -fireMars 1 -fireMarsVault "$([ "$mode" = stock ] && echo win || echo carry)" -fireTest "$U/mars.jsonl"
      outs+=("$U/mars.jsonl")
      # the rooted Grasper: strikes on every side, only next to it, and need not be killed
      run -fireUfo none -fireLook MARS_CRYPT -fireMission STR_MARS_PYRAMID_P2 -fireGuardians grasp -fireSeed 4 -fireTest "$U/grasper.jsonl"
      outs+=("$U/grasper.jsonl")
      # the Ethereal Regent's two fights: shot, stunned and blown up
      run -fireUfo none -fireLook MARS_CRYPT -fireMission STR_MARS_PYRAMID_P2 -fireGuardians regent -fireSeed 4 -fireTest "$U/regent.jsonl"
      outs+=("$U/regent.jsonl")
    fi
  fi

  echo "=== $mode"
  python3 -I - "${outs[@]}" <<'PY' || status=1
import sys, json
fails = total = 0
for path in sys.argv[1:]:
    try:
        lines = open(path).read().splitlines()
    except FileNotFoundError:
        print(f"FAIL {path}: no output (game crashed or timed out)"); fails += 1; continue
    for line in lines:
        d = json.loads(line)
        if "test" in d and (d["test"] != "show_scene" or not d["pass"]):
            total += 1
            fails += not d["pass"]
            print(("PASS " if d["pass"] else "FAIL ") + d["test"] + ": " + d["detail"])
        elif "screenshot" in d:
            print("shot " + d["screenshot"])
print(f"== {total - fails}/{total} passed")
sys.exit(1 if fails else 0)
PY
done
exit $status
