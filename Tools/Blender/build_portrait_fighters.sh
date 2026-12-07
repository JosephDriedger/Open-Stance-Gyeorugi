#!/usr/bin/env bash
# Build the menu portrait fighters: every body type as a man and a woman, in the traditional dobok without sparring
# gear (prepare_portrait_fighter.py -> build_traditional_dobok.py --upto=belt -> export_portrait_fighter.py). Starts from
# each body's TraditionalDobok/<Kind>/Work.blend (build_traditional_dobok_all.sh makes it). Two builds at a time; logs
# to Saved/Logs/portrait_<Kind>_<Sex>.log, output in Resources/Models/FinalRefinement/Portrait/<Kind>_<Sex>/.
#     bash Tools/Blender/build_portrait_fighters.sh [Kind_Sex ...]
set -u
ROOT=D:/Open-Stance-Gyeorugi
BLENDER="$ROOT/Saved/Tools/Blender522/blender.exe"
SRC=$ROOT/Resources/Models/FinalRefinement/TraditionalDobok
OUT=${PORTRAIT_OUT:-$ROOT/Resources/Models/FinalRefinement/Portrait}
# DOBOK_ONLY=1 keeps each build's prepared Work.blend (body, sex, hair, face cues) and only redresses it: the dobok and
# belt layers, blinks and the export. PORTRAIT_OUT=<folder> writes the builds somewhere else (a scratch check).
DOBOK_ONLY=${DOBOK_ONLY:-0}
TARGETS=${*:-Compact_Male Compact_Female LeanTall_Male LeanTall_Female Stocky_Male Stocky_Female Tall_Male Tall_Female}
JOBS=2
# The suite has one woman's body scan (Compact, Stocky) and one man's (LeanTall, Tall), and prepare_portrait_fighter.py's
# male/female warp only changes widths. So the builds of the other sex first take a donor body type's body, heads, hair,
# gloves, foot guards and helmets, fitted bone by bone to their own skeleton (swap_body_sex.py), and every man gets
# shorter, finer eyelashes (male_face_cues.py; all heads share one face scan).
declare -A DONOR=([Compact_Male]=LeanTall [Stocky_Male]=Tall [LeanTall_Female]=Compact [Tall_Female]=Compact)
build() {
    local target=$1 kind=${1%_*} sex=${1##*_} log=$ROOT/Saved/Logs/portrait_$1.log dir=$OUT/$1
    local start=$SRC/$kind/Work.blend donor=${DONOR[$1]:-}
    mkdir -p "$dir"
    {
        if [ "$DOBOK_ONLY" = 1 ]; then
            [ -f "$dir/Work.blend" ] || cp "$ROOT/Resources/Models/FinalRefinement/Portrait/$1/Work.blend" "$dir/Work.blend"
        else
            if [ -n "$donor" ]; then
                MSYS_NO_PATHCONV=1 "$BLENDER" -b "$start" --python-exit-code 1 \
                    -P "$ROOT/Tools/Blender/swap_body_sex.py" -- "$SRC/$donor/Work.blend" "$dir/Start.blend" &&
                start=$dir/Start.blend || start=
            fi
            [ -n "$start" ] &&
            MSYS_NO_PATHCONV=1 "$BLENDER" -b "$start" --python-exit-code 1 \
                -P "$ROOT/Tools/Blender/prepare_portrait_fighter.py" -- "$sex" "$dir/Work.blend" &&
            { [ "$sex" != Male ] || MSYS_NO_PATHCONV=1 "$BLENDER" -b "$dir/Work.blend" --python-exit-code 1 \
                -P "$ROOT/Tools/Blender/male_face_cues.py" -- --save; } || false
        fi &&
        MSYS_NO_PATHCONV=1 "$BLENDER" -b "$dir/Work.blend" --python-exit-code 1 \
            -P "$ROOT/Tools/Blender/build_traditional_dobok.py" -- "$dir" --upto=belt &&
        MSYS_NO_PATHCONV=1 "$BLENDER" -b "$dir/Candidate.blend" --python-exit-code 1 \
            -P "$ROOT/Tools/Blender/add_blink_shapes.py" -- --save &&
        MSYS_NO_PATHCONV=1 "$BLENDER" -b "$dir/Candidate.blend" --python-exit-code 1 \
            -P "$ROOT/Tools/Blender/export_portrait_fighter.py" -- "$dir/SK_Portrait_${target}.fbx" &&
        echo "PORTRAIT DONE $target" || echo "PORTRAIT FAILED $target"
    } > "$log" 2>&1
    grep -hE "PORTRAIT (DONE|FAILED)" "$log"
}
running=0
for target in $TARGETS; do
    build "$target" &
    running=$((running + 1))
    if [ "$running" -ge "$JOBS" ]; then wait -n; running=$((running - 1)); fi
done
wait
echo "ALL PORTRAITS FINISHED"
