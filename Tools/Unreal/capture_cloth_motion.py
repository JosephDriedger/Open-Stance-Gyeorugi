"""Record a match fighter's cloth (belt tails, jacket skirt, trouser hems) in motion, in engine, as frame sequences.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/capture_cloth_motion.py [Fighter_Side] quit"

Runs a Simulate-in-Editor session in the training dojang (offscreen editors never tick actors otherwise). One fighter
(default MarcusBell_Chung) plays CLIPS through the game's fighter animation, with arm contact on its build's protector.
Each clip holds its first pose for SETTLE seconds, so the cloth hangs still, then plays at real time while a scene
capture records every tick. The frames are taken from front three-quarter and side at waist height. Each frame's
time and the cloth's largest movement that tick (OpenStanceClothLibrary.describe_cloth_simulation) go to the log.
Nothing is saved. Tools/Unreal/assemble_cloth_gifs.py (or any image tool) turns the frames into animations.

Frames: Saved/Screenshots/ClothMotion/<Fighter>/<clip>_<view>_<nnn>.png. Log: Saved/Logs/capture_cloth_motion.txt.
"""
import json
import os
import sys
import time
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
LOG = f"{REPO}/Saved/Logs/capture_cloth_motion.txt"
LEVEL = "/Game/Maps/L_TrainingDojang"
MATCH = "/Game/Characters/Fighters/Match"
FIGHTER = next((a for a in sys.argv[1:] if a != "quit"), "MarcusBell_Chung")
OUT = f"{REPO}/Saved/Screenshots/ClothMotion/{FIGHTER}"
ROSTER = {f["key"]: f"{f['kind']}_{f['sex']}" for f in json.load(open(f"{REPO}/Tools/Blender/portrait_roster.json"))["fighters"]}
# (asset, seconds to play from its start)
CLIPS = [("/Game/Animation/Mocap/AS_Mocap_GuardChange_LowToHigh", None),
         ("/Game/Animation/Moves/Placeholder/AS_Placeholder_Roundhouse", None),
         ("/Game/Animation/Moves/Placeholder/AS_Placeholder_SideKick", None),
         ("/Game/Animation/Mocap/AS_Mocap_Guard_High", 2.5)]
VIEWS = {"front34": (-150.0, -230.0, 105.0), "side": (-280.0, 0.0, 100.0)}
LOOK_Z = 95.0
W, H = 640, 720
SETTLE = 1.5
LOAD_SETTLE_S, SIM_START_S = 100.0, 25.0

levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
EAL = unreal.EditorAssetLibrary
POS = unreal.Vector(-100.0, 330.0, 0.0)


class Recorder:
    def __init__(self, quit_after):
        os.makedirs(OUT, exist_ok=True)
        self.f = open(LOG, "w", encoding="utf-8")
        self.quit_after = quit_after
        self.state, self.until = "load", 0.0
        self.jobs = [(c, length, v) for c, length in CLIPS for v in VIEWS]
        self.handle = unreal.register_slate_post_tick_callback(self.tick)

    def log(self, msg):
        self.f.write(msg + "\n")
        self.f.flush()

    def tick(self, dt):
        try:
            self.step(dt)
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
        # Load the clips here, in the editor world: loading after Simulate starts returned nothing.
        self.loaded = {path: EAL.load_asset(path) for path, _ in CLIPS}
        self.log("clips " + ", ".join(f"{p.rsplit('/', 1)[-1]}={'ok' if a else 'MISSING'}" for p, a in self.loaded.items()))
        mesh = EAL.load_asset(f"{MATCH}/{FIGHTER}/SK_Match_{FIGHTER}")
        a = actors.spawn_actor_from_class(unreal.SkeletalMeshActor, POS)
        a.set_actor_label("ClothFighter")
        a.set_actor_rotation(unreal.Rotator(0, 0, 180.0), False)
        c = a.skeletal_mesh_component
        c.set_skinned_asset_and_update(mesh)
        c.set_forced_lod(1)
        c.set_animation_mode(unreal.AnimationMode.ANIMATION_BLUEPRINT)
        c.set_anim_instance_class(unreal.OpenStanceFighterAnimInstance)
        c.set_editor_property("visibility_based_anim_tick_option", unreal.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES)
        rt = unreal.RenderingLibrary.create_render_target2d(world, W, H, unreal.TextureRenderTargetFormat.RTF_RGBA8_SRGB)
        cam = actors.spawn_actor_from_class(unreal.SceneCapture2D, unreal.Vector(0, 0, 200), unreal.Rotator(0, 0, 0))
        cc = cam.capture_component2d
        cc.set_editor_property("texture_target", rt)
        cc.set_editor_property("capture_source", unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR)
        cc.set_editor_property("capture_every_frame", False)
        cc.set_editor_property("always_persist_rendering_state", True)
        cc.set_editor_property("fov_angle", 45.0)
        for ppv in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.PostProcessVolume):
            cc.set_editor_property("post_process_settings", ppv.get_editor_property("settings"))
            cc.set_editor_property("post_process_blend_weight", 1.0)

    def collect(self):
        self.world = unreal.EditorLevelLibrary.get_game_world()
        self.actor = next(a for a in unreal.GameplayStatics.get_all_actors_of_class(self.world, unreal.SkeletalMeshActor)
                          if a.get_actor_label() == "ClothFighter")
        self.comp = self.actor.skeletal_mesh_component
        self.anim = self.comp.get_anim_instance()
        self.anim.set_protector_build(ROSTER.get(FIGHTER.rsplit("_", 1)[0], ""))
        self.cam = unreal.GameplayStatics.get_all_actors_of_class(self.world, unreal.SceneCapture2D)[0]
        self.rt = self.cam.capture_component2d.get_editor_property("texture_target")
        self.log(f"cloth: {unreal.OpenStanceClothLibrary.describe_cloth(self.comp.get_skeletal_mesh_asset())}")

    def start_job(self, now):
        path, length, view = self.jobs[0]
        self.clip = self.loaded[path]
        self.length = length or self.clip.get_play_length()
        self.name = f"{path.rsplit('_', 1)[-1] if 'Placeholder' in path else path.split('AS_Mocap_')[-1]}_{view}"
        dx, dy, z = VIEWS[view]
        loc = unreal.Vector(POS.x + dx, POS.y + dy, z)
        self.cam.set_actor_location_and_rotation(loc, unreal.MathLibrary.find_look_at_rotation(loc, unreal.Vector(POS.x, POS.y, LOOK_Z)), False, False)
        self.anim.show_clip(self.clip, 0.0, 0.0)
        self.t, self.frame, self.play_from = 0.0, 0, now + SETTLE
        self.log(f"job {self.name} length {self.length:.2f}s")

    def step(self, dt):
        now = time.time()
        if self.state == "play":
            if now < self.play_from:
                self.anim.show_clip(self.clip, 0.0, 0.0)
                return
            self.t += dt
            self.anim.show_clip(self.clip, min(self.t, self.clip.get_play_length()), 0.0)
            self.cam.capture_component2d.capture_scene()
            unreal.RenderingLibrary.export_render_target(self.world, self.rt, OUT, f"{self.name}_{self.frame:03d}.png")
            move = unreal.OpenStanceClothLibrary.describe_cloth_simulation(self.comp)
            self.log(f"frame {self.name} {self.frame:03d} t {self.t:.3f} | {move}")
            self.frame += 1
            if self.t >= self.length:
                self.jobs.pop(0)
                if not self.jobs:
                    return self.finish()
                self.start_job(now)
            return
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
            self.start_job(now)
            self.state = "play"


_recorder = Recorder("quit" in sys.argv[1:])
