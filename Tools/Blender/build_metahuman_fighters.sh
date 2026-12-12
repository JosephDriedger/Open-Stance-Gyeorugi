#!/usr/bin/env bash
# The match fighters' human layer from MetaHuman Creator (Tools/Unreal/create_fighter_metahumans.py), dressed by the
# same chain as the suite bodies (build_portrait_fighters.sh, then build_match_pieces.sh's bodies step):
#   1. per build: a donor .blend from the build's MetaHuman body and head (metahuman_donor.py, from the build's first
#      fighter: every fighter of a build shares its body); swap_body_sex.py --only=Body,Head fits them to the build's
#      skeleton (its gloves, foot guards, helmets and collider stay; the suite's hair, brows and head styles go: MetaHuman
#      grooms in Unreal); prepare_portrait_fighter.py --no-warp; build_traditional_dobok.py --upto=belt (the cut-pattern
#      dobok and belt, measured off the new body); then the gear on, build_protector.py, skin_garment_to_body.py (twice)
#      and rigid_protector.py --keep-faces, as build_match_pieces.sh does -> <OUT>/<Build>/Pieces.blend
#   2. per fighter: its own head fitted onto that build (swap_body_sex.py --only=Head) and the body and head exported
#      (export_metahuman_fighter.py) -> <OUT>/Pieces/<Key>/SK_Fighter_<Key>_Body.fbx
#      per build: the garments and gear, exported as build_match_pieces.sh does -> <OUT>/Pieces/Dobok|Gear/<Build>/...
# Out: Resources/Models/FinalRefinement/MetaHuman (MH_OUT=<dir> elsewhere). Logs: Saved/Logs/mh_<name>.log.
#     bash Tools/Blender/build_metahuman_fighters.sh [bodies|export] [Key ...]   (default: both, every fighter in the looks)
set -u
ROOT=D:/Open-Stance-Gyeorugi
BLENDER="$ROOT/Saved/Tools/Blender522/blender.exe"
SRC=$ROOT/Resources/Models/FinalRefinement/TraditionalDobok
MH=$ROOT/Resources/Models/MetaHuman/Fighters
OUT=${MH_OUT:-$ROOT/Resources/Models/FinalRefinement/MetaHuman}
STEP=${1:-both}
shift || true
run() { MSYS_NO_PATHCONV=1 "$BLENDER" -b "$@" --python-exit-code 1; }
LINES=$(MSYS_NO_PATHCONV=1 "$BLENDER" -b --factory-startup --python-expr "
import json
looks = json.load(open(r'$ROOT/Tools/Unreal/fighter_metahuman_looks.json'))['fighters']
for k, f in looks.items():
    print('LOOK', k, f['kind'], f['sex'])
" 2>/dev/null | grep '^LOOK ' | cut -d' ' -f2-)
WANT=" ${*:-} "
declare -A FIRST
while read -r key kind sex; do
    [ -z "$key" ] && continue
    [ "$WANT" != "  " ] && [[ "$WANT" != *" $key "* ]] && continue
    [ -z "${FIRST[${kind}_${sex}]:-}" ] && FIRST[${kind}_${sex}]=$key
done <<< "$LINES"

body() {
    local build=$1 key=$2 kind=${1%_*} sex=${1##*_} dir=$OUT/$1
    mkdir -p "$dir"
    {
        run --factory-startup -P "$ROOT/Tools/Blender/metahuman_donor.py" -- \
            "$MH/MH_Fighter_${key}_Body.fbx" "$MH/MH_Fighter_${key}_Head.fbx" "$dir/Donor.blend" &&
        run "$SRC/$kind/Work.blend" -P "$ROOT/Tools/Blender/swap_body_sex.py" -- "$dir/Donor.blend" "$dir/Start.blend" \
            --only=Body,Head --drop=Hair_,Eyebrows_,Head_BroadJaw,Head_NarrowJaw &&
        run "$dir/Start.blend" -P "$ROOT/Tools/Blender/prepare_portrait_fighter.py" -- "$sex" "$dir/Work.blend" --no-warp &&
        run "$dir/Work.blend" -P "$ROOT/Tools/Blender/build_traditional_dobok.py" -- "$dir" --upto=belt &&
        MSYS_NO_PATHCONV=1 "$BLENDER" -b "$dir/Candidate.blend" --python-exit-code 1 --python-expr "
import bpy
rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE' and o.name.startswith('RIG_Body_'))
for key in ('Wear_Gloves', 'Wear_FootGuards', 'Wear_Protector', 'Wear_Helmet'):
    rig[key] = True
rig['ProtectorDesign'] = rig['HelmetDesign'] = 0
rig.update_tag()
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=r'$dir/Pieces.blend', compress=True)
" &&
        run "$dir/Pieces.blend" -P "$ROOT/Tools/Blender/refine_match_weights.py" -- --save &&
        run "$dir/Pieces.blend" -P "$ROOT/Tools/Blender/build_protector.py" -- --save &&
        run "$dir/Pieces.blend" -P "$ROOT/Tools/Blender/skin_garment_to_body.py" -- --save &&
        run "$dir/Pieces.blend" -P "$ROOT/Tools/Blender/skin_garment_to_body.py" -- --save --objects=Jacket,Jacket_Collar,Jacket_Skirt,Pants --above=-5 --fade=0.01 --maxinf=8 &&
        run "$dir/Pieces.blend" -P "$ROOT/Tools/Blender/rigid_protector.py" -- --save --keep-faces &&
        echo "MH BODY DONE $build" || echo "MH BODY FAILED $build"
    } > "$ROOT/Saved/Logs/mh_$build.log" 2>&1
    grep -hE "MH BODY (DONE|FAILED)" "$ROOT/Saved/Logs/mh_$build.log"
}

if [ "$STEP" != export ]; then
    running=0
    for build in "${!FIRST[@]}"; do
        body "$build" "${FIRST[$build]}" &
        running=$((running + 1))
        if [ "$running" -ge 2 ]; then wait -n; running=$((running - 1)); fi
    done
    wait
fi
if [ "$STEP" != bodies ]; then
    P=$OUT/Pieces
    running=0
    while read -r key kind sex; do
        [ -z "$key" ] && continue
        [ "$WANT" != "  " ] && [[ "$WANT" != *" $key "* ]] && continue
        build=${kind}_${sex}
        (
            mkdir -p "$P/$key" &&
            run --factory-startup -P "$ROOT/Tools/Blender/metahuman_donor.py" -- \
                "$MH/MH_Fighter_${key}_Body.fbx" "$MH/MH_Fighter_${key}_Head.fbx" "$P/$key/Donor.blend" &&
            run "$OUT/$build/Pieces.blend" -P "$ROOT/Tools/Blender/swap_body_sex.py" -- "$P/$key/Donor.blend" "$P/$key/Fighter.blend" --only=Head &&
            run "$P/$key/Fighter.blend" -P "$ROOT/Tools/Blender/export_metahuman_fighter.py" -- "$P/$key/SK_Fighter_${key}_Body.fbx" &&
            echo "MH FIGHTER DONE $key" || echo "MH FIGHTER FAILED $key"
        ) > "$ROOT/Saved/Logs/mh_$key.log" 2>&1 &
        running=$((running + 1))
        if [ "$running" -ge 3 ]; then wait -n; running=$((running - 1)); fi
    done <<< "$LINES"
    wait
    for build in "${!FIRST[@]}"; do
        f=$OUT/$build/Pieces.blend
        {
            run "$f" -P "$ROOT/Tools/Blender/export_portrait_fighter.py" -- "$P/Dobok/$build/SK_Dobok_${build}_{part}.fbx" \
                --gear MatchSide=0 --pieces --parts=Trousers,Jacket,Belt &&
            run "$f" -P "$ROOT/Tools/Blender/export_portrait_fighter.py" -- "$P/Gear/$build/Chung/SK_Gear_${build}_{part}.fbx" \
                --gear MatchSide=0 --pieces --parts=Protector,Helmet,Gloves,FootGuards &&
            run "$f" -P "$ROOT/Tools/Blender/export_portrait_fighter.py" -- "$P/Gear/$build/Hong/SK_Gear_${build}_{part}.fbx" \
                --gear MatchSide=1 --pieces --parts=Protector,Helmet &&
            echo "MH DOBOK+GEAR DONE $build" || echo "MH DOBOK+GEAR FAILED $build"
        } > "$ROOT/Saved/Logs/mh_dobok_$build.log" 2>&1
        grep -hE "MH DOBOK\+GEAR (DONE|FAILED)" "$ROOT/Saved/Logs/mh_dobok_$build.log"
    done
    grep -hE "MH FIGHTER (DONE|FAILED)" "$ROOT"/Saved/Logs/mh_*.log 2>/dev/null
fi
echo "ALL MH FIGHTERS FINISHED"
