"""Renders the menu screens to PNG for comparison with the HTML prototype (Docs/Prototype/shots).

Run headless, no window:
  UnrealEditor-Cmd.exe <project> -RenderOffscreen -unattended -ExecCmds="py .../capture_menu.py [name ...] quit"

With no names it captures every screen; with names (e.g. 02_main 06_match) only those. Images go to
Saved/Screenshots/Menu/ at 1600 x 900 (the prototype's capture size) and the log to Saved/Logs/capture_menu.txt.
The names match the prototype's file names, so each image has a counterpart in Docs/Prototype/shots.
"""
import os
import sys

import unreal

SCREEN = unreal.OpenStanceMenuScreen
WIDTH, HEIGHT = 1600, 900

# (file name, screen, state) in the prototype's order; see OpenStanceMenuCaptureLibrary.h for the state keys
SHOTS = [
    ("01_title", SCREEN.TITLE, ""),
    ("02_main", SCREEN.MAIN, ""),
    ("02b_main_progress", SCREEN.MAIN, "hub=1"),
    ("02c_main_connected", SCREEN.MAIN, "hub=2"),
    ("02d_main_options", SCREEN.MAIN, "hub=3"),
    ("03_sparring", SCREEN.SPARRING, ""),
    ("04_tournament", SCREEN.TOURNAMENT, "mode=tournament"),
    # The Versus screen, step by step: controller in the middle, on a side, picking each fighter, then the Ready menu
    ("04b_versus_sides", SCREEN.VERSUS, "versus=sides"),
    ("04c_versus_side", SCREEN.VERSUS, "versus=side;side=hong"),
    ("04d_versus_pick", SCREEN.VERSUS, "versus=pick"),
    ("04e_versus_opponent", SCREEN.VERSUS, "versus=opponent;category=women"),
    ("04f_versus_ready", SCREEN.VERSUS, "versus=ready"),
    ("04g_versus_p2_joined", SCREEN.VERSUS, "versus=side;p2=middle"),
    ("04h_versus_2p_sides", SCREEN.VERSUS, "versus=side;p2=hong"),
    ("04i_versus_2p_pick", SCREEN.VERSUS, "versus=pick;p2=hong;ready=2"),
    ("04m_versus_pick_medium", SCREEN.VERSUS, "versus=pick;category=men;chung=12;hong=14"),
    ("04n_versus_ready_medium", SCREEN.VERSUS, "versus=ready;category=women;chung=12;hong=14"),
    # Referee and Spectator Mode: the pad left in the middle officiates, the others fight (or the fighter stands)
    ("04j_versus_referee_sides", SCREEN.VERSUS, "mode=referee;versus=side;p1=middle;p2=chung;p3=hong"),
    ("04k_versus_referee_p2", SCREEN.VERSUS, "mode=referee;versus=side;p1=chung;p2=middle"),
    ("04l_versus_spectator_ready", SCREEN.VERSUS, "mode=spectator;versus=ready;p1=middle;p2=hong"),
    ("05_select", SCREEN.FIGHTER_SELECT, ""),
    ("05b_select_women", SCREEN.FIGHTER_SELECT, "category=women"),
    ("05c_select_medium", SCREEN.FIGHTER_SELECT, "category=men;chung=12;hong=14"),
    ("05d_select_medium_women", SCREEN.FIGHTER_SELECT, "category=women;chung=12;hong=13"),
    ("06_match", SCREEN.MATCH, "sample=hud"),
    ("07_pause", SCREEN.MATCH, "sample=hud;dialog=pause"),
    ("08_results", SCREEN.RESULTS, "sample=results"),
    ("08b_results_career", SCREEN.RESULTS, "saves=sample;sample=career"),
    ("09_training", SCREEN.TRAINING, ""),
    # Career: the hub and the slots with two sample Careers (saves= writes them behind a capture prefix, then removes them)
    ("10_career", SCREEN.CAREER, "saves=sample"),
    ("10b_career_slots", SCREEN.CAREER_SLOTS, "saves=sample"),
    ("10c_career_slots_damaged", SCREEN.CAREER_SLOTS, "saves=damaged"),
    ("10d_career_slots_empty", SCREEN.CAREER_SLOTS, ""),
    ("11_customize", SCREEN.CUSTOMIZE, ""),
    ("11b_customize_female", SCREEN.CUSTOMIZE, "sex=female"),
    ("11c_customize_medium", SCREEN.CUSTOMIZE, "body=medium;sex=female;gear=0"),
    # The creator's Look tab (a right eye of its own), and an open Career's fighter: sex, body type and style fixed
    ("11d_customize_look", SCREEN.CUSTOMIZE, "creator_tab=1;eyes=0;righteye=3;hair=2"),
    ("11e_customize_career", SCREEN.CUSTOMIZE, "saves=sample;style=cutkicker;lead=left;guard=cross;nation=can"),
    ("11f_customize_career_look", SCREEN.CUSTOMIZE, "saves=sample;creator_tab=1;preview=hong"),
    ("12_options", SCREEN.OPTIONS, ""),
    ("12b_options_video", SCREEN.OPTIONS, "options_tab=1"),
    ("12c_options_controls", SCREEN.OPTIONS, "options_tab=2"),
    ("12d_options_accessibility", SCREEN.OPTIONS, "options_tab=3"),
    ("13_bracket", SCREEN.BRACKET, ""),
] + [("14_controls_%d" % tab, SCREEN.CONTROLS, "controls_tab=%d" % tab) for tab in range(7)] + [
    ("21_team", SCREEN.TEAM, ""),
    ("22_challenges", SCREEN.CHALLENGES, ""),
    ("23_refmode", SCREEN.REFEREE_SETUP, ""),
    ("24_refmatch", SCREEN.REFEREE_MATCH, ""),
    ("25_refrating", SCREEN.REFEREE_GRADE, ""),
    ("26_online", SCREEN.ONLINE, ""),
    ("27_replays", SCREEN.REPLAYS, ""),
    ("28_broadcast", SCREEN.BROADCAST, ""),
    ("29_longterm", SCREEN.LONG_TERM, ""),
]

out_dir = os.path.join(unreal.Paths.project_saved_dir(), "Screenshots", "Menu")
log_path = os.path.join(unreal.Paths.project_saved_dir(), "Logs", "capture_menu.txt")
os.makedirs(os.path.dirname(log_path), exist_ok=True)
args = sys.argv[1:]
quit_after = "quit" in args
wanted = set(a for a in args if a != "quit")

lines = []
failed = 0
for name, screen, state in SHOTS:
    if wanted and name not in wanted:
        continue
    path = os.path.join(out_dir, name + ".png").replace("\\", "/")
    ok = unreal.OpenStanceMenuCaptureLibrary.capture_screen(screen, path, state, WIDTH, HEIGHT)
    failed += 0 if ok else 1
    lines.append("%s %s" % ("ok  " if ok else "FAIL", name))

lines.append("%d captured, %d failed" % (len(lines) - failed, failed))
with open(log_path, "w") as log:
    log.write("\n".join(lines) + "\n")
unreal.log("\n".join(lines))
if quit_after:
    unreal.SystemLibrary.quit_editor()
