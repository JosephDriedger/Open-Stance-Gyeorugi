#!/usr/bin/env bash
# Build the match fighters as separate pieces, each layer its own asset worn over the ones under it, for the game to put
# together at run time (Tools/Unreal/import_fighter_pieces.py, setup_fighter_pieces.py): the animation drives the bare
# body; the trousers, jacket, belt and chest protector are cloth that collides with what is under them; nothing is
# hidden or cut away.
#   1. per body type and sex: the portrait build (build_portrait_fighters.sh: the cut-pattern dobok, then the belt over
#      it) with gloves, foot guards, protector and headgear on -> Match/<Kind>_<Sex>/Pieces.blend; route_neck_weights.py,
#      refine_match_weights.py; build_protector.py (the WT trunk protector, fitted over the jacket as it hangs, not
#      pressed); skin_garment_to_body.py (the jacket above the belt takes the skin weights of the body under it, so the
#      shoulder cannot come out through it); skin_garment_to_body.py again on every garment, all of it, with 8 influences (each
#      piece moves with the skin under it: the body came out through the smoothed weights in game); then rigid_protector.py
#      --keep-faces (the shell rides spine_04 and the jacket under it rides with it, tucked under the foam: re-skinned after it,
#      the covered jacket bent with the chest and came out through the rigid protector; no face removed, no skin hidden);
#      add_blink_shapes.py (the head's blink morphs).
#   2. per premade fighter: the bare body with the fighter's look
#        -> FinalRefinement/Match/Pieces/<Key>/SK_Fighter_<Key>_Body.fbx
#      per build: the garments -> Pieces/Dobok/<Kind>_<Sex>/SK_Dobok_<Kind>_<Sex>_<Trousers|Jacket|Belt>.fbx
#      per build and side: the gear -> Pieces/Gear/<Kind>_<Sex>/<Chung|Hong>/SK_Gear_<Kind>_<Sex>_<Part>.fbx
# Logs: Saved/Logs/pieces_<name>.log.
#     bash Tools/Blender/build_match_pieces.sh [bodies|export] [Kind_Sex ...]   (default: both, every build)
set -u
ROOT=D:/Open-Stance-Gyeorugi
BLENDER="$ROOT/Saved/Tools/Blender522/blender.exe"
PORTRAIT=${PORTRAIT_OUT:-$ROOT/Resources/Models/FinalRefinement/Portrait}
OUT=${MATCH_OUT:-$ROOT/Resources/Models/FinalRefinement/Match}
STEP=${1:-both}
shift || true
BUILDS=${*:-Compact_Male Compact_Female LeanTall_Male LeanTall_Female Stocky_Male Stocky_Female Tall_Male Tall_Female}
run() { MSYS_NO_PATHCONV=1 "$BLENDER" -b "$@" --python-exit-code 1; }
if [ "$STEP" != export ]; then
    running=0
    for target in $BUILDS; do
        (
            dir=$OUT/$target; mkdir -p "$dir"; file=$dir/Pieces.blend
            {
                MSYS_NO_PATHCONV=1 "$BLENDER" -b "$PORTRAIT/$target/Candidate.blend" --python-exit-code 1 --python-expr "
import bpy
rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))
for key in ('Wear_Gloves', 'Wear_FootGuards', 'Wear_Protector', 'Wear_Helmet'):
    rig[key] = True
rig['ProtectorDesign'] = rig['HelmetDesign'] = 0
rig.update_tag()
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=r'$file', compress=True)
" &&
                run "$file" -P "$ROOT/Tools/Blender/route_neck_weights.py" -- --save &&
                run "$file" -P "$ROOT/Tools/Blender/refine_match_weights.py" -- --save &&
                run "$file" -P "$ROOT/Tools/Blender/build_protector.py" -- --save &&
                run "$file" -P "$ROOT/Tools/Blender/skin_garment_to_body.py" -- --save &&
                run "$file" -P "$ROOT/Tools/Blender/skin_garment_to_body.py" -- --save --objects=Jacket,Jacket_Collar,Jacket_Skirt,Pants --above=-5 --fade=0.01 --maxinf=8 &&
                run "$file" -P "$ROOT/Tools/Blender/rigid_protector.py" -- --save --keep-faces &&
                run "$file" -P "$ROOT/Tools/Blender/add_blink_shapes.py" -- --save &&
                echo "PIECES BODY DONE $target" || echo "PIECES BODY FAILED $target"
            } > "$ROOT/Saved/Logs/pieces_$target.log" 2>&1
            grep -hE "PIECES BODY (DONE|FAILED)" "$ROOT/Saved/Logs/pieces_$target.log"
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
    P=$OUT/Pieces
    running=0
    while read -r key kind sex look; do
        [ -z "$key" ] && continue
        [[ " $BUILDS " != *" ${kind}_${sex} "* ]] && continue
        (
            run "$OUT/${kind}_${sex}/Pieces.blend" -P "$ROOT/Tools/Blender/export_portrait_fighter.py" -- \
                "$P/$key/SK_Fighter_${key}_{part}.fbx" --gear MatchSide=0 --pieces --parts=Body $look \
                > "$ROOT/Saved/Logs/pieces_$key.log" 2>&1 && echo "BODY DONE $key" || echo "BODY FAILED $key"
        ) &
        running=$((running + 1))
        if [ "$running" -ge 3 ]; then wait -n; running=$((running - 1)); fi
    done <<< "$LINES"
    for build in $BUILDS; do
        (
            f=$OUT/$build/Pieces.blend
            run "$f" -P "$ROOT/Tools/Blender/export_portrait_fighter.py" -- "$P/Dobok/$build/SK_Dobok_${build}_{part}.fbx" \
                --gear MatchSide=0 --pieces --parts=Trousers,Jacket,Belt > "$ROOT/Saved/Logs/pieces_dobok_$build.log" 2>&1 &&
            run "$f" -P "$ROOT/Tools/Blender/export_portrait_fighter.py" -- "$P/Gear/$build/Chung/SK_Gear_${build}_{part}.fbx" \
                --gear MatchSide=0 --pieces --parts=Protector,Helmet,Gloves,FootGuards > "$ROOT/Saved/Logs/pieces_gear_${build}_Chung.log" 2>&1 &&
            run "$f" -P "$ROOT/Tools/Blender/export_portrait_fighter.py" -- "$P/Gear/$build/Hong/SK_Gear_${build}_{part}.fbx" \
                --gear MatchSide=1 --pieces --parts=Protector,Helmet > "$ROOT/Saved/Logs/pieces_gear_${build}_Hong.log" 2>&1 &&
            echo "DOBOK+GEAR DONE $build" || echo "DOBOK+GEAR FAILED $build"
        ) &
        running=$((running + 1))
        if [ "$running" -ge 3 ]; then wait -n; running=$((running - 1)); fi
    done
    wait
fi
echo "ALL PIECES FINISHED"
