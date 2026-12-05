"""Photograph a match fighter playing each imported mocap clip (Tools/Unreal/import_mocap_takes.py), in engine,
for the visual pass.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/capture_mocap_clips.py [Clip ...] [tag=<subfolder>] [at=0.1/0.2] quit"

Runs a Simulate-in-Editor session in the training dojang (offscreen editors never tick actors otherwise). One fighter
(MarcusBell_Chung) plays each clip through the game's fighter animation (arms resting on the build's protector), held
at 4 times through it (5%, 35%, 65%, 95%), shot front three-quarter and side. The clips are in place: travel shows in
Tools/Mocap/draw_clip_strips.py. Nothing is saved.

Images: Saved/Screenshots/MocapClips/Engine/<Clip>_<i>_<view>.png. Log: Saved/Logs/capture_mocap_clips.txt.
"""
import json
import os
import sys
import time
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
OUT = f"{REPO}/Saved/Screenshots/MocapClips/Engine"
LOG = f"{REPO}/Saved/Logs/capture_mocap_clips.txt"
LEVEL = "/Game/Maps/L_TrainingDojang"
FIGHTER = "MarcusBell_Chung"
MESH = f"/Game/Characters/Fighters/Match/{FIGHTER}/SK_Match_{FIGHTER}"
MOCAP = "/Game/Animation/Mocap"
ROSTER = {f["key"]: f"{f['kind']}_{f['sex']}" for f in json.load(open(f"{REPO}/Tools/Blender/portrait_roster.json"))["fighters"]}
PREP = json.load(open(f"{REPO}/Resources/Mocap/Session_2026-11-23/Prepared/prepared_takes.json", encoding="utf-8"))["clips"]
# clip names on the command line (any AS_Mocap_<Clip>, guards too), else every prepared clip; tag=<name> picks a subfolder
CLIPS = [a for a in sys.argv[1:] if a not in ("quit", "hands", "handclose", "noarms") and not a.startswith(("tag=", "at="))] or list(PREP)
TAG = next((a[4:] for a in sys.argv[1:] if a.startswith("tag=")), "")
if TAG:
    OUT = f"{OUT}/{TAG}"
# at=0.1/0.2 photographs those fractions of the clip instead (to look at one stretch, a repaired frame say);
# "/" not "," because -ExecCmds splits on commas
AT = next((a[3:] for a in sys.argv[1:] if a.startswith("at=")), "")
FRACTIONS = tuple(float(x) for x in AT.split("/")) if AT else (0.05, 0.35, 0.65, 0.95)
# camera offsets from the fighter (who faces +Y in mesh space; the actor is turned 180 so it faces world -Y)
VIEWS = {"front34": (-150.0, -170.0, 125.0), "side": (-260.0, 0.0, 115.0)}
# handclose: a camera that follows each hand bone from ~35 cm, to judge the wrist and the fist
HAND_CLOSE = "handclose" in sys.argv[1:]
if HAND_CLOSE:
    VIEWS = {"hand_l": (-22.0, -28.0, 8.0), "hand_r": (22.0, -28.0, 8.0)}
elif "hands" in sys.argv[1:]:
    VIEWS = {"hands": (-120.0, -120.0, 140.0)}   # close on the guard's fists
POS = unreal.Vector(0.0, 330.0, 0.0)
W, H = 800, 900
LOAD_SETTLE_S, SIM_START_S, SHOT_S = 100.0, 25.0, 1.5

levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
EAL = unreal.EditorAssetLibrary


class Capture:
    def __init__(self, quit_after):
        os.makedirs(OUT, exist_ok=True)
        self.f = open(LOG, "w", encoding="utf-8")
        self.quit_after = quit_after
        self.state, self.until = "load", 0.0
        self.jobs = []
        self.anims = {}
        self.handle = unreal.register_slate_post_tick_callback(self.tick)

    def log(self, msg):
        self.f.write(msg + "\n")
        self.f.flush()

    def tick(self, dt):
        try:
            self.step()
        except Exception:
            self.log("ERROR\n" + traceback.format_exc())
            self.finish()

    def finish(self):
        unreal.unregister_slate_post_tick_callback(self.handle)
        self.log("DONE")
        self.f.close()
        try:
            unreal.EditorLevelLibrary.editor_end_play()
        except Exception:
            pass
        if self.quit_after:
            unreal.SystemLibrary.quit_editor()

    def build(self):
        world = unreal.EditorLevelLibrary.get_editor_world()
        a = actors.spawn_actor_from_class(unreal.SkeletalMeshActor, POS)
        a.set_actor_label("ClipFighter")
        a.set_actor_rotation(unreal.Rotator(0, 0, 180.0), False)
        c = a.skeletal_mesh_component
        c.set_skinned_asset_and_update(EAL.load_asset(MESH))
        c.set_forced_lod(1)
        c.set_animation_mode(unreal.AnimationMode.ANIMATION_BLUEPRINT)
        c.set_anim_instance_class(unreal.OpenStanceFighterAnimInstance)
        c.set_editor_property("visibility_based_anim_tick_option", unreal.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES)
        for clip in CLIPS:
            anim = EAL.load_asset(f"{MOCAP}/AS_Mocap_{clip}")
            if not anim:
                self.log(f"missing {clip}")
                continue
            self.anims[clip] = anim
            for i, fr in enumerate(FRACTIONS):
                for v, (dx, dy, z) in VIEWS.items():
                    loc = unreal.Vector(POS.x + dx, POS.y + dy, z)
                    look, fov = (unreal.Vector(POS.x - 5, POS.y - 25, 118), 34.0) if v == "hands" else (unreal.Vector(POS.x, POS.y, 100), 55.0)
                    self.jobs.append((f"{clip}_{i}_{v}", loc, look, fov, clip, fr * anim.get_play_length()))
        rt = unreal.RenderingLibrary.create_render_target2d(world, W, H, unreal.TextureRenderTargetFormat.RTF_RGBA8_SRGB)
        cam = actors.spawn_actor_from_class(unreal.SceneCapture2D, unreal.Vector(0, 0, 200), unreal.Rotator(0, 0, 0))
        cc = cam.capture_component2d
        cc.set_editor_property("texture_target", rt)
        cc.set_editor_property("capture_source", unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR)
        cc.set_editor_property("capture_every_frame", False)
        cc.set_editor_property("always_persist_rendering_state", True)
        for ppv in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.PostProcessVolume):
            cc.set_editor_property("post_process_settings", ppv.get_editor_property("settings"))
            cc.set_editor_property("post_process_blend_weight", 1.0)
        self.log(f"{len(self.jobs)} shots of {len(self.anims)} clips")

    def collect(self):
        self.world = unreal.EditorLevelLibrary.get_game_world()
        by = {a.get_actor_label(): a for a in unreal.GameplayStatics.get_all_actors_of_class(self.world, unreal.SkeletalMeshActor)}
        self.comp = by["ClipFighter"].skeletal_mesh_component
        # noarms: the clip exactly as stored (no arm contact with the protector)
        self.comp.get_anim_instance().set_protector_build("" if "noarms" in sys.argv[1:] else ROSTER.get(FIGHTER.rsplit("_", 1)[0], ""))
        self.cam = unreal.GameplayStatics.get_all_actors_of_class(self.world, unreal.SceneCapture2D)[0]
        self.rt = self.cam.capture_component2d.get_editor_property("texture_target")

    def setup_job(self):
        name, loc, look, fov, clip, t = self.jobs[0]
        self.comp.get_anim_instance().show_clip(self.anims[clip], t, 0.0)
        self.aim = name.rsplit("_", 2)[-2] + "_" + name.rsplit("_", 1)[-1] if HAND_CLOSE else None
        self.cam.set_actor_location_and_rotation(loc, unreal.MathLibrary.find_look_at_rotation(loc, look), False, False)
        self.cam.capture_component2d.set_editor_property("fov_angle", fov)

    def step(self):
        now = time.time()
        if self.state == "shoot":
            if getattr(self, "aim", None):
                bone = self.aim
                at = self.comp.get_socket_location(bone)
                dx, dy, dz = VIEWS[bone]
                cl = unreal.Vector(at.x + dx, at.y + dy, at.z + dz)
                self.cam.set_actor_location_and_rotation(cl, unreal.MathLibrary.find_look_at_rotation(cl, at), False, False)
                self.cam.capture_component2d.set_editor_property("fov_angle", 45.0)
            self.cam.capture_component2d.capture_scene()
        if now < self.until:
            return
        if self.state == "load":
            levels.load_level(LEVEL)
            self.build()
            self.state, self.until = "sim", now + LOAD_SETTLE_S
        elif self.state == "sim":
            unreal.EditorLevelLibrary.editor_play_simulate()
            self.state, self.until = "collect", now + SIM_START_S
        elif self.state == "collect":
            self.collect()
            self.setup_job()
            self.state, self.until = "shoot", now + SHOT_S
        elif self.state == "shoot":
            name = self.jobs.pop(0)[0]
            unreal.RenderingLibrary.export_render_target(self.world, self.rt, OUT, f"{name}.png")
            self.log(f"shot {name}")
            if not self.jobs:
                return self.finish()
            self.setup_job()
            self.until = now + SHOT_S


_capture = Capture("quit" in sys.argv[1:])
