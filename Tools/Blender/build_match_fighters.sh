#!/usr/bin/env bash
# Build the match fighters: every premade fighter (Tools/Blender/portrait_roster.json) in the full layered dobok with
# its sparring gear, once per side (Chung blue, Hong red), on the rig the placeholder technique clips are authored on.
#   1. per body type and sex: the portrait start file (prepare_portrait_fighter.py's warp and hair) with gloves and foot
#      guards on, then build_traditional_dobok.py --upto=hidden (dobok, belt, protector fit, hip lift and hidden covered layers; no belt
#      chain, whose bones are not on the production skeleton), then route_neck_weights.py (the head's neck follows
#      neck_01/neck_02 instead of blending spine_04 straight to head), refine_match_weights.py (smooths the weights
#      wherever the technique clips stretch the dobok), then build_protector.py (the WT chest protector modelled for
#      this build: a rigid foam shell over the jacket from the belt to the collarbones, armholes under the arms, laced
#      back wings), hide_covered_layers.py, restore_uncovered_jacket.py (the jacket the protector does not cover gets
#      its unpressed portrait shape back) and hide_covered_layers.py once more, add_protector_dents.py (bakes the
#      jacket's fabric thickness), rigid_protector.py (the protector on spine_04 alone, the jacket it covers riding
#      under it and the part wholly hidden removed, no dents). (add_jacket_shoulder_correctives.py is no longer run: its folds pinched
#      the cut-pattern jacket at the shoulder blades and did not help it in the guards.) The jacket otherwise keeps its own weights: reweighting it to the
#      protector or the sleeves (skin_protector_to_jacket.py, seat_jacket_sleeves.py) tore it into sheets in the guards.
#      -> FinalRefinement/Match/<Kind>_<Sex>/Candidate.blend
#      Then measure_protector_profile.py gives the game each build's protector shape (OpenStanceFighterAnimInstance).
#   2. per fighter and side: export_portrait_fighter.py --gear MatchSide=0|1 with the fighter's look
#      -> FinalRefinement/Match/Roster/<Key>_<Chung|Hong>/SK_Match_<Key>_<Chung|Hong>.fbx
# Needs build_portrait_fighters.sh run first. Logs: Saved/Logs/match_<name>.log.
#     bash Tools/Blender/build_match_fighters.sh [bodies|fighters] [Kind_Sex ...]   (default: both, every build;
#     with builds named, only those bodies and the fighters on them)
set -u
ROOT=D:/Open-Stance-Gyeorugi
BLENDER="$ROOT/Saved/Tools/Blender522/blender.exe"
# PORTRAIT_OUT / MATCH_OUT=<folder> read the portraits from and write the match builds to other folders (a scratch check;
# restore_uncovered_jacket.py finds the portrait as ../../Portrait/<build>/Candidate.blend from the match build).
PORTRAIT=${PORTRAIT_OUT:-$ROOT/Resources/Models/FinalRefinement/Portrait}
OUT=${MATCH_OUT:-$ROOT/Resources/Models/FinalRefinement/Match}
STEP=${1:-both}
shift || true
BUILDS=${*:-Compact_Male Compact_Female LeanTall_Male LeanTall_Female Stocky_Male Stocky_Female Tall_Male Tall_Female}
if [ "$STEP" != fighters ]; then
    running=0
    for target in $BUILDS; do
        (
            dir=$OUT/$target; mkdir -p "$dir"; log=$ROOT/Saved/Logs/match_$target.log
            {
                MSYS_NO_PATHCONV=1 "$BLENDER" -b "$PORTRAIT/$target/Work.blend" --python-exit-code 1 --python-expr "
import bpy
rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))
rig['Wear_Gloves'] = rig['Wear_FootGuards'] = True
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=r'$dir/Work.blend', compress=True)
" &&
                MSYS_NO_PATHCONV=1 "$BLENDER" -b "$dir/Work.blend" --python-exit-code 1 \
                    -P "$ROOT/Tools/Blender/build_traditional_dobok.py" -- "$dir" --upto=hidden &&
                MSYS_NO_PATHCONV=1 "$BLENDER" -b "$dir/Candidate.blend" --python-exit-code 1 \
                    -P "$ROOT/Tools/Blender/route_neck_weights.py" -- --save &&
                MSYS_NO_PATHCONV=1 "$BLENDER" -b "$dir/Candidate.blend" --python-exit-code 1 \
                    -P "$ROOT/Tools/Blender/refine_match_weights.py" -- --save &&
                MSYS_NO_PATHCONV=1 "$BLENDER" -b "$dir/Candidate.blend" --python-exit-code 1 \
                    -P "$ROOT/Tools/Blender/build_protector.py" -- --save &&
                MSYS_NO_PATHCONV=1 "$BLENDER" -b "$dir/Candidate.blend" --python-exit-code 1 \
                    -P "$ROOT/Tools/Blender/hide_covered_layers.py" -- "$dir" &&
                MSYS_NO_PATHCONV=1 "$BLENDER" -b "$dir/Candidate.blend" --python-exit-code 1 \
                    -P "$ROOT/Tools/Blender/restore_uncovered_jacket.py" -- --save --all &&
                MSYS_NO_PATHCONV=1 "$BLENDER" -b "$dir/Candidate.blend" --python-exit-code 1 \
                    -P "$ROOT/Tools/Blender/hide_covered_layers.py" -- "$dir" &&
                MSYS_NO_PATHCONV=1 "$BLENDER" -b "$dir/Candidate.blend" --python-exit-code 1 \
                    -P "$ROOT/Tools/Blender/add_protector_dents.py" -- --save &&
                MSYS_NO_PATHCONV=1 "$BLENDER" -b "$dir/Candidate.blend" --python-exit-code 1 \
                    -P "$ROOT/Tools/Blender/rigid_protector.py" -- --save &&
                MSYS_NO_PATHCONV=1 "$BLENDER" -b "$dir/Candidate.blend" --python-exit-code 1 \
                    -P "$ROOT/Tools/Blender/add_blink_shapes.py" -- --save &&
                echo "MATCH BODY DONE $target" || echo "MATCH BODY FAILED $target"
            } > "$log" 2>&1
            grep -hE "MATCH BODY (DONE|FAILED)" "$log"
        ) &
        running=$((running + 1))
        if [ "$running" -ge 2 ]; then wait -n; running=$((running - 1)); fi
    done
    wait
fi
if [ "$STEP" != bodies ]; then
    LINES=$(MSYS_NO_PATHCONV=1 "$BLENDER" -b --factory-startup --python-expr "
import json
for f in json.load(open(r'$ROOT/Tools/Blender/portrait_roster.json'))['fighters']:
    print('ROSTER', f['key'], f['kind'], f['sex'], ' '.join(f'{k}={f[k]}' for k in ('SkinTone', 'HairStyle', 'HairColor', 'EyeColor', 'EyebrowStyle', 'HeadStyle')))
" 2>/dev/null | grep '^ROSTER ' | cut -d' ' -f2-)
    running=0
    while read -r key kind sex look; do
        [ -z "$key" ] && continue
        [[ " $BUILDS " != *" ${kind}_${sex} "* ]] && continue
        for side in 0 1; do
            name=${key}_$([ $side = 0 ] && echo Chung || echo Hong)
            (
                dir=$OUT/Roster/$name; mkdir -p "$dir"
                MSYS_NO_PATHCONV=1 "$BLENDER" -b "$OUT/${kind}_${sex}/Candidate.blend" --python-exit-code 1 \
                    -P "$ROOT/Tools/Blender/export_portrait_fighter.py" -- "$dir/SK_Match_$name.fbx" --gear MatchSide=$side $look \
                    > "$ROOT/Saved/Logs/match_$name.log" 2>&1 && echo "MATCH DONE $name" || echo "MATCH FAILED $name"
            ) &
            running=$((running + 1))
            if [ "$running" -ge 3 ]; then wait -n; running=$((running - 1)); fi
        done
    done <<< "$LINES"
    wait
fi
if [ "$STEP" != bodies ]; then
    # The same fighters as separate assets (Tools/Unreal/import_match_split.py; the game uses them when they are there):
    # each fighter's body with its dobok (one for both sides), and each build's gear, Chung, plus the Hong protector and
    # helmet for their team-coloured materials -> FinalRefinement/Match/Split/<Key>/ and Split/Gear/<Build>/<Side>/.
    running=0
    while read -r key kind sex look; do
        [ -z "$key" ] && continue
        [[ " $BUILDS " != *" ${kind}_${sex} "* ]] && continue
        (
            MSYS_NO_PATHCONV=1 "$BLENDER" -b "$OUT/${kind}_${sex}/Candidate.blend" --python-exit-code 1 \
                -P "$ROOT/Tools/Blender/export_portrait_fighter.py" -- "$OUT/Split/$key/SK_Match_${key}_{part}.fbx" --gear MatchSide=0 --split --parts=Body $look \
                > "$ROOT/Saved/Logs/split_$key.log" 2>&1 && echo "SPLIT DONE $key" || echo "SPLIT FAILED $key"
        ) &
        running=$((running + 1))
        if [ "$running" -ge 3 ]; then wait -n; running=$((running - 1)); fi
    done <<< "$LINES"
    for build in $BUILDS; do
        (
            MSYS_NO_PATHCONV=1 "$BLENDER" -b "$OUT/$build/Candidate.blend" --python-exit-code 1 \
                -P "$ROOT/Tools/Blender/export_portrait_fighter.py" -- "$OUT/Split/Gear/$build/Chung/SK_MatchGear_${build}_{part}.fbx" --gear MatchSide=0 --split --parts=Protector,Helmet,Gloves,FootGuards \
                > "$ROOT/Saved/Logs/split_gear_${build}_Chung.log" 2>&1 &&
            MSYS_NO_PATHCONV=1 "$BLENDER" -b "$OUT/$build/Candidate.blend" --python-exit-code 1 \
                -P "$ROOT/Tools/Blender/export_portrait_fighter.py" -- "$OUT/Split/Gear/$build/Hong/SK_MatchGear_${build}_{part}.fbx" --gear MatchSide=1 --split --parts=Protector,Helmet \
                > "$ROOT/Saved/Logs/split_gear_${build}_Hong.log" 2>&1 && echo "GEAR DONE $build" || echo "GEAR FAILED $build"
        ) &
        running=$((running + 1))
        if [ "$running" -ge 3 ]; then wait -n; running=$((running - 1)); fi
    done
    wait
fi
echo "ALL MATCH FIGHTERS FINISHED"
