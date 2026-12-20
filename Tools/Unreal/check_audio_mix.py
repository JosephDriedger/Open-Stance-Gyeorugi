"""Record what each venue sounds like in a match, with no speakers and no editor window (issue #21).

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -nosplash
        -SCCProvider=None -DeterministicAudio -UseFixedTimeStep -FPS=30
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/check_audio_mix.py [club ...] [match=60] quit"

-DeterministicAudio swaps in the engine's non-realtime renderer: nothing reaches the sound card, and the mix is rendered
in step with the frames, so a recording is the game's own mix. Leave -NoSound off, or there is nothing to record.
The renderer renders the frame time it saw at start-up (1/30 s) on every frame, so the game must step at a fixed 1/30 s
too (-UseFixedTimeStep -FPS=30), or the recording runs fast or slow against the match. The script turns off the app's
focus volume itself (see below). Timings below are game seconds, so a slow editor only takes longer.

For each venue (names as in check_venues.py, all of them by default) it loads the level, starts Simulate, plays the
scripted match (os.PlayShowcase match) and records the master output for MATCH_S seconds. Then it runs the clock out,
so the round ends and the break music starts, and records BREAK_S more. The recordings go to
Saved/AudioChecks/<Level>.wav, with the venue's and the music's log lines in Saved/AudioChecks/report.txt. Listen to
them, or measure them (Tools/Audio/measure_audio_checks.py).
"""
import os
import sys
import time
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
OUT = f"{REPO}/Saved/AudioChecks"
LOG = f"{OUT}/report.txt"
ARGS = sys.argv[1:]
QUIT = "quit" in ARGS
LEVELS = {"dojang": "L_TrainingDojang", "arena": "L_CompetitionArena", "club": "L_ClubDojang", "gym": "L_SchoolGym",
          "provincial": "L_ProvincialHall", "national": "L_NationalArena", "continental": "L_ContinentalArena",
          "world": "L_WorldFinalStage"}
FIRST_SETTLE_S, SETTLE_S = 60.0, 15.0
SPAWN_TIMEOUT_S = 120.0
MATCH_S, BREAK_S = 24.0, 10.0
# match=<seconds> records longer: the showcase's kicks, and so the points and the coaches' shouts, start at about 24 s.
MATCH_S = next((float(a[6:]) for a in ARGS if a.startswith("match=")), MATCH_S)

editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
MIXER = unreal.AudioMixerLibrary   # UAudioMixerBlueprintLibrary, by its ScriptName


class Recorder:
    def __init__(self, names):
        os.makedirs(OUT, exist_ok=True)
        self.f = open(LOG, "w", encoding="utf-8")
        self.queue = list(names)
        self.state, self.until, self.first, self.busy = "next", 0.0, True, False
        self.handle = unreal.register_slate_post_tick_callback(self.tick)

    def log(self, msg):
        self.f.write(f"{time.strftime('%H:%M:%S')} {msg}\n")
        self.f.flush()
        unreal.log(f"[check_audio_mix] {msg}")

    def tick(self, dt):
        if self.busy:
            return
        self.busy = True
        try:
            self.step()
        except Exception:
            self.log("ERROR\n" + traceback.format_exc())
            self.end_sim()
            self.state, self.until = "next", time.time() + 3.0
        finally:
            self.busy = False

    def end_sim(self):
        try:
            if editor.get_game_world():
                levels.editor_request_end_play()
        except Exception:
            pass

    def finish(self):
        unreal.unregister_slate_post_tick_callback(self.handle)
        self.log("DONE")
        self.f.close()
        if QUIT:
            unreal.SystemLibrary.quit_editor()

    def step(self):
        world = editor.get_game_world()
        # Wall time until the match starts (loading, shaders); the game's own clock from then on.
        now = unreal.GameplayStatics.get_time_seconds(world) if self.state in ("break", "stop") and world else time.time()
        if now < self.until:
            return
        if self.state == "next":
            if not self.queue:
                return self.finish()
            self.lvl = self.queue.pop(0)
            self.log(f"load {self.lvl}")
            levels.load_level(f"/Game/Maps/{self.lvl}")
            self.state, self.until = "play", now + (FIRST_SETTLE_S if self.first else SETTLE_S)
            self.first = False
        elif self.state == "play":
            levels.editor_play_simulate()
            self.state, self.t0 = "spawn", now
        elif self.state == "spawn":
            if world:
                MIXER.start_recording_output(world, MATCH_S + BREAK_S + 5.0)
                unreal.SystemLibrary.execute_console_command(world, "os.PlayShowcase match")
                self.t_rec = unreal.GameplayStatics.get_time_seconds(world)
                self.log(f"{self.lvl}: recording the match")
                self.state, self.until = "break", self.t_rec + MATCH_S
            elif now - self.t0 > SPAWN_TIMEOUT_S:
                self.log(f"{self.lvl}: no game world after {SPAWN_TIMEOUT_S:g} s")
                self.state, self.until = "next", now + 3.0
        elif self.state == "break":
            # Run the round out: the end buzzer, then the break, which has music (GDD 1.10).
            unreal.SystemLibrary.execute_console_command(world, "os.SetClock 1")
            self.log(f"{self.lvl}: clock run out for the break")
            self.state, self.until = "stop", now + BREAK_S
        elif self.state == "stop":
            MIXER.stop_recording_output(world, unreal.AudioRecordingExportType.WAV_FILE, self.lvl, OUT)
            self.log(f"{self.lvl}: recorded {now - self.t_rec:.1f} game seconds to {OUT}/{self.lvl}.wav")
            self.end_sim()
            self.state, self.until = "next", time.time() + 4.0   # back on wall time


# Leaves FApp's focus volume out of the mix before anything plays: a headless editor is never focused, and Windows then
# sets that volume to [Audio] UnfocusedVolumeMultiplier, 0. Sounds started while it was 0 (the venue bed, at BeginPlay)
# would stay silent. Safe here: the non-realtime renderer has no speakers.
unreal.SystemLibrary.execute_console_command(None, "au.DisableAppVolume 1")
names = [LEVELS[a] for a in ARGS if a in LEVELS] or list(LEVELS.values())
_recorder = Recorder(names)
