"""Throw every technique in the live match and check what each one did: against an idle opponent (it should land and
score) and against one holding a block (it should be blocked), with each leg.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/check_techniques.py [Row ...] quit"

Runs a Simulate session on the training dojang, waits out the opening ceremony (os.Throw only reaches a fighter once play
is live), then for each opponent mode (os.AIMode idle, block) and each DT_MoveData row and leg: levels the score (os.SetScore 0 0: a
12-point lead would end the round), starts the match again at fighting range when a throw has left the fighters out of it
(os.StartDistance OS_DISTANCE cm, default 120, then os.MatchMode Sparring; range OS_MIN_GAP to OS_MAX_GAP, 95 to 145; OS_EACH=1 before every
throw),
has Chung throw it (os.Throw <Row> Left|Right) and
shoots the game's camera and a side-on camera at the strike (the log line "shot" gives the gap between the
fighters' pelvises then). Before every throw it writes "CheckTechniques: <mode> <Row> <Leg>" to the editor log, so
each "Contact:" line the match logs belongs to the throw above it.
Images: Saved/Screenshots/Techniques/<mode>/<Row>_<Leg>_<Camera>.png; log Saved/Logs/check_techniques.txt.
"""
import os
import sys
import time
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
OUT = f"{REPO}/Saved/Screenshots/Techniques"
LOG = f"{REPO}/Saved/Logs/check_techniques.txt"
# read now: sys.argv belongs to whichever Python command ran last by the time the check finishes
QUIT = "quit" in sys.argv[1:]
ONLY = [a for a in sys.argv[1:] if a != "quit"]
LEVEL = "/Game/Maps/L_TrainingDojang"
TABLE = "/Game/Combat/DT_MoveData"
# OS_MODES=idle,block: the opponent modes to throw against (os.AIMode), in order
MODES = os.environ.get("OS_MODES", "idle,block").split(",")
LEGS = ["Right", "Left"]
WARM_S = float(os.environ.get("OS_WARM_S", "30"))
# Fighting range: the match starts with the fighters START_CM apart (os.StartDistance; the 200 cm marks are out of reach
# of every move) and starts again there whenever a throw leaves them closer than MIN_GAP_CM (the clinch, where a kick is
# cramped) or further than MAX_GAP_CM.
START_CM = float(os.environ.get("OS_DISTANCE", "120"))
MIN_GAP_CM = float(os.environ.get("OS_MIN_GAP", "95"))
MAX_GAP_CM = float(os.environ.get("OS_MAX_GAP", "145"))
# OS_EACH=1: start the match again before every throw, so each one is thrown from the same distance (slower: a ceremony
# per throw, but two runs compare throw for throw)
EACH = os.environ.get("OS_EACH") == "1"
# OS_BURST=<n>: n side-on frames spread over the whole move (from the throw to the end of recovery, <Row>_<Leg>_t<i>)
# instead of the two at the strike, to see the motion through
BURST = int(os.environ.get("OS_BURST", "0"))
# OS_FIGHTERS="chung=created hong=3": who fights (os.Fighters: roster indices or the saved Career fighter); default the menu's
FIGHTERS = os.environ.get("OS_FIGHTERS", "")
W, H = 960, 540
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)


def column(table, name):
    return [float(v) for v in unreal.DataTableFunctionLibrary.get_data_table_column_as_string(table, name)]


class Check:
    def __init__(self):
        self.f = open(LOG, "w", encoding="utf-8")
        table = unreal.load_asset(TABLE)
        names = [str(n) for n in unreal.DataTableFunctionLibrary.get_data_table_row_names(table)]
        startup, active, recovery = column(table, "StartupSeconds"), column(table, "ActiveSeconds"), column(table, "RecoverySeconds")
        self.rows = [(n, s, a, r) for n, s, a, r in zip(names, startup, active, recovery) if not ONLY or n in ONLY]
        self.jobs = [(m, row, leg) for m in MODES for row in self.rows for leg in LEGS]
        self.log(f"{len(self.rows)} rows, {len(self.jobs)} throws")
        self.state, self.until, self.job, self.busy = "load", 0.0, 0, False
        self.handle = unreal.register_slate_post_tick_callback(self.tick)

    def log(self, msg):
        self.f.write(msg + "\n")
        self.f.flush()

    def tick(self, dt):
        if self.busy:
            return
        self.busy = True
        try:
            self.step()
        except Exception:
            self.log("ERROR\n" + traceback.format_exc())
            self.finish()
        finally:
            self.busy = False

    def finish(self):
        unreal.unregister_slate_post_tick_callback(self.handle)
        unreal.log("CheckTechniques: DONE")
        self.log("DONE")
        self.f.close()
        if QUIT:
            unreal.SystemLibrary.execute_console_command(None, "QUIT_EDITOR")   # ends the Simulate session too
            return
        try:
            unreal.EditorLevelLibrary.editor_end_play()
        except Exception:
            pass

    def command(self, text):
        unreal.SystemLibrary.execute_console_command(unreal.EditorLevelLibrary.get_game_world(), text)

    def spawn_cameras(self):
        world = unreal.EditorLevelLibrary.get_editor_world()
        pps = [p.get_editor_property("settings") for p in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.PostProcessVolume)]
        for name in ("Game", "Side", "High"):
            rt = unreal.RenderingLibrary.create_render_target2d(world, W, H, unreal.TextureRenderTargetFormat.RTF_RGBA8_SRGB)
            cam = actors.spawn_actor_from_class(unreal.SceneCapture2D, unreal.Vector(0, 0, 200))
            cam.set_actor_label(f"CT_{name}")
            cc = cam.capture_component2d
            cc.set_editor_property("texture_target", rt)
            cc.set_editor_property("capture_source", unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR)
            cc.set_editor_property("capture_every_frame", False)
            cc.set_editor_property("always_persist_rendering_state", True)
            if pps:
                cc.set_editor_property("post_process_settings", pps[0])
                cc.set_editor_property("post_process_blend_weight", 1.0)

    def capture(self, folder, moment, cameras=("Game", "Side")):
        world = unreal.EditorLevelLibrary.get_game_world()
        bodies = [c for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor)
                  for c in a.get_components_by_class(unreal.SkeletalMeshComponent) if c.get_name() == "FighterBody"]
        follow = next((x for x in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.CameraActor)), None)
        if len(bodies) < 2 or follow is None:
            self.log(f"{moment}: fighters {len(bodies)} follow camera {follow}")
            return
        fl = follow.get_actor_location()
        a, b = (body.get_socket_location("pelvis") for body in bodies[:2])
        mid = (a + b) * 0.5
        line = b - a
        line.z = 0
        gap = line.length()
        line = line.normal()
        side = unreal.Vector(-line.y, line.x, 0)
        if (fl - mid).dot(side) < 0:
            side = side * -1.0
        os.makedirs(f"{OUT}/{folder}", exist_ok=True)
        for name in cameras:
            cam = next(x for x in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.SceneCapture2D)
                       if x.get_actor_label() == f"CT_{name}")
            cc = cam.capture_component2d
            if name == "Game":
                loc, rot, fov = fl, follow.get_actor_rotation(), follow.camera_component.field_of_view
            elif name == "High":
                # From above, a little to the side: shows whether legs that cross in the side view really meet.
                loc = mid + side * 160
                loc.z = 290
                rot = unreal.MathLibrary.find_look_at_rotation(loc, unreal.Vector(mid.x, mid.y, 60))
                fov = 40
            else:
                loc = mid + side * 480
                loc.z = 130
                rot = unreal.MathLibrary.find_look_at_rotation(loc, unreal.Vector(mid.x, mid.y, 110))
                fov = 45
            cam.set_actor_location_and_rotation(loc, rot, False, False)
            cc.set_editor_property("fov_angle", fov)
            cc.capture_scene()
            unreal.RenderingLibrary.export_render_target(world, cc.get_editor_property("texture_target"), f"{OUT}/{folder}", f"{moment}_{name}.png")
        return gap

    def restart(self):
        """The match again from START_CM apart, after its ceremony. This respawns the fighters and clears the AI mode and
        the stamina setting, so the next throw sets both again."""
        self.command("os.MatchMode Sparring")
        self.mode = None
        self.fresh = True
        self.until = time.time() + WARM_S

    def gap(self):
        """The distance between the fighters' pelvises, or None before they are spawned."""
        world = unreal.EditorLevelLibrary.get_game_world()
        bodies = [c for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor)
                  for c in a.get_components_by_class(unreal.SkeletalMeshComponent) if c.get_name() == "FighterBody"] if world else []
        if len(bodies) < 2:
            return None
        line = bodies[0].get_socket_location("pelvis") - bodies[1].get_socket_location("pelvis")
        line.z = 0
        return line.length()

    def step(self):
        now = time.time()
        if now < self.until:
            return
        if self.state == "load":
            levels.load_level(LEVEL)
            self.spawn_cameras()
            self.state, self.until = "play", now + 30
        elif self.state == "play":
            unreal.EditorLevelLibrary.editor_play_simulate()
            self.state, self.until = "warm", now + WARM_S
        elif self.state == "warm":
            self.command(f"os.StartDistance {START_CM:.0f}")
            if FIGHTERS:
                self.command(f"os.Fighters {FIGHTERS}")
            self.restart()
            self.state = "throw"
        elif self.state == "throw":
            if self.job >= len(self.jobs):
                return self.finish()
            mode, (row, startup, active, recovery), leg = self.jobs[self.job]
            gap = self.gap()
            if gap is not None and (not MIN_GAP_CM <= gap <= MAX_GAP_CM or EACH and not self.fresh):
                self.log(f"restart at gap {gap:.0f}")
                return self.restart()
            self.fresh = False
            if self.mode != mode:
                self.command("os.InfiniteStamina 1")
                self.command(f"os.AIMode {mode}")
                self.mode = mode
            # 12 points ahead wins the round and the match goes to the break (and the pause menu): keep it level
            self.command("os.SetScore 0 0")
            unreal.log(f"CheckTechniques: {mode} {row} {leg} gap {gap:.0f}" if gap is not None else f"CheckTechniques: {mode} {row} {leg}")
            self.command(f"os.Throw {row} {leg}")
            length = startup + active + recovery
            self.shots = [now + length * (i + 1) / (BURST + 1) for i in range(BURST)] if BURST else [now + startup + active * 0.5]
            self.end = now + length + 1.2
            self.state = "shoot"
        elif self.state == "shoot":
            if now >= self.shots[0]:
                mode, (row, *_), leg = self.jobs[self.job]
                index = (BURST - len(self.shots)) if BURST else None
                gap = self.capture(mode, f"{row}_{leg}" + (f"_t{index}" if BURST else ""), tuple(os.environ.get("OS_CAMS", "Side").split(",")) if BURST else ("Game", "Side"))
                self.log(f"shot {mode} {row} {leg} gap {gap:.0f}" if gap else f"shot {mode} {row} {leg} (no fighters)")
                self.shots.pop(0)
                if not self.shots:
                    self.state, self.until = "throw", self.end
                    self.job += 1


_check = Check()
