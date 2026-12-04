"""Photograph match fighters (dobok and sparring gear) holding the captured guards, in engine, to check how the gear sits.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/capture_guard_fighters.py [Fighter_Side ...] quit"

Runs a Simulate-in-Editor session in the training dojang (offscreen editors never tick actors otherwise). Each fighter
(default three) holds AS_Mocap_Guard_High and AS_Mocap_Guard_Mixed through the game's fighter animation (arms resting on
the build's protector; `noarms` plays the clips as captured), shot front three-quarter, side and back. Nothing is saved.

Images: Saved/Screenshots/GuardFighters/<fighter>_<guard>_<view>.png. Log: Saved/Logs/capture_guard_fighters.txt.
"""
import json
import math
import os
import sys
import time
import traceback

import unreal

OUT = "D:/Open-Stance-Gyeorugi/Saved/Screenshots/GuardFighters" + (("/" + os.environ["OS_CAPTURE_DIR"]) if os.environ.get("OS_CAPTURE_DIR") else "")
LOG = os.environ.get("OS_CAPTURE_LOG", "D:/Open-Stance-Gyeorugi/Saved/Logs/capture_guard_fighters.txt")
LEVEL = "/Game/Maps/L_TrainingDojang"
MATCH = "/Game/Characters/Fighters/Match"
MOCAP = "/Game/Animation/Mocap"
FIGHTERS = [x for x in sys.argv[1:] if x not in ("quit", "noarms")] or ["AikoTanaka_Chung", "DaehoKim_Hong", "MarcusBell_Chung"]
# The fighters play through the game's fighter animation (UOpenStanceFighterAnimInstance), so the arms rest on each
# build's chest protector as in a match; with `noarms` they play the clips exactly as captured.
ARM_CONTACT = "noarms" not in sys.argv[1:]
ROSTER = {f["key"]: f"{f['kind']}_{f['sex']}" for f in json.load(open("D:/Open-Stance-Gyeorugi/Tools/Blender/portrait_roster.json"))["fighters"]}
# OS_GUARDS=Low,High,... picks the guards; OS_VIEWS=all shoots every angle (front, both sides, both three-quarters, back,
# top and a low front view) instead of the default three.
# OS_CLIPS=Guard_Mixed,GuardChange_LowToHigh,... plays those AS_Mocap_<clip> assets instead of the guards. An entry can
# name the time to hold (Roundhouse_Trunk@0.66) and the guard loop whose arms the match lays over it
# (GuardChange_LowToMixed@0.70:Guard_Mixed, UOpenStanceFighterAnimInstance::ShowGuardLayer, held at the same time);
# REF holds the skeleton's reference pose (neutral).
CLIPS = [c for c in os.environ.get("OS_CLIPS", "").split(",") if c]
GUARDS = []
for g in (CLIPS or os.environ.get("OS_GUARDS", "High,Mixed").split(",")):
    name, _, layer = g.partition(":")
    name, _, at = name.partition("@")
    GUARDS.append((name, float(at) if at else 1.2, layer))
# The match's runtime adjustments, one at a time: OS_TUCK=<rear arm 0|1> tucks the elbows (SetGuardTuck), and
# OS_REST=0 turns the arms' rest on the protector off (os.ArmProtectorContact 0).
TUCK_REAR = int(os.environ["OS_TUCK"]) if os.environ.get("OS_TUCK") else None
REST = os.environ.get("OS_REST", "1") != "0"
# OS_ONLY_GEAR=Protector shows only those gear parts; OS_HIDE_BODY=1 hides the body (the dobok), to see each piece.
ONLY_GEAR = [p for p in os.environ.get("OS_ONLY_GEAR", "").split(",") if p]
HIDE_BODY = bool(os.environ.get("OS_HIDE_BODY"))
# OS_FRAMES=N: an animation preview, N shots through each clip per view (OS_SHOT_S seconds apart, default 4).
FRAMES = int(os.environ.get("OS_FRAMES", "0"))
# OS_CLIP_FPS samples the imported timeline at a fixed rate for game-speed playback.
CLIP_FPS = float(os.environ.get("OS_CLIP_FPS", "0"))
VIEWS = {"front34": (-110.0, -170.0, 125.0), "side": (-200.0, 0.0, 120.0), "back": (60.0, 190.0, 125.0)}
if os.environ.get("OS_VIEWS") == "all":
    VIEWS.update({"front": (0.0, -230.0, 120.0), "side_far": (200.0, 0.0, 120.0), "back34": (120.0, 170.0, 130.0),
                  "top": (0.0, -60.0, 360.0), "low": (-40.0, -200.0, 35.0)})
if os.environ.get("OS_FACE"):
    VIEWS = {"face": (-30.0, -160.0, float(os.environ.get("OS_LOOK_Z", "170")))}
# OS_ONLY_VIEWS=front34,side keeps only those views.
if os.environ.get("OS_ONLY_VIEWS"):
    VIEWS = {k: v for k, v in VIEWS.items() if k in os.environ["OS_ONLY_VIEWS"].split(",")}
# OS_CLOSE=1 adds close shots of the shoulders and chest protector (narrow lens, aimed at shoulder height).
CLOSE = ({"back": (60.0, 190.0, 160.0), "back34_l": (150.0, 150.0, 165.0), "back34_r": (-150.0, 150.0, 165.0),
          "side": (-200.0, 0.0, 150.0), "side_far": (200.0, 0.0, 150.0), "front34": (-110.0, -170.0, 155.0),
          "front": (0.0, -230.0, 150.0)} if os.environ.get("OS_CLOSE") else {})
ROW_Y, DX, CENTRE_X = 330.0, 260.0, -140.0
W, H = 900, 1000
LOAD_SETTLE_S, SIM_START_S = 100.0, 25.0
SHOT_S = float(os.environ.get("OS_SHOT_S", "4.0"))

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
        self.clips, self.builds, self.gear, self.layers = {}, {}, {}, {}
        self.measured = set()
        self.busy = False
        self.handle = unreal.register_slate_post_tick_callback(self.tick)

    def log(self, msg):
        self.f.write(msg + "\n")
        self.f.flush()

    def tick(self, dt):
        # Mesh compilation can pump Slate while load_level or spawn is still on the stack.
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
        self.log("DONE")
        self.f.close()
        try:
            unreal.EditorLevelLibrary.editor_end_play()
        except Exception:
            pass
        if self.quit_after:
            unreal.SystemLibrary.quit_editor()

    def spawn(self, label, loc, mesh, anim):
        a = actors.spawn_actor_from_class(unreal.SkeletalMeshActor, loc)
        a.set_actor_label(label)
        a.set_actor_rotation(unreal.Rotator(0, 0, 180.0), False)
        c = a.skeletal_mesh_component
        c.set_skinned_asset_and_update(mesh)
        c.set_forced_lod(1)
        # OS_DEBUG_SLOTS=name,name: those material slots drawn in the engine's checker material, to tell parts apart.
        for slot, m in enumerate(mesh.get_editor_property("materials")):
            if os.environ.get("OS_DEBUG_SLOTS"):
                self.log(f"slot {slot} {m.get_editor_property('material_slot_name')}")
            if str(m.get_editor_property("material_slot_name")) in os.environ.get("OS_DEBUG_SLOTS", "").split(","):
                c.set_material(slot, unreal.load_asset("/Engine/EngineMaterials/DefaultMaterial"))
        if ARM_CONTACT:
            c.set_animation_mode(unreal.AnimationMode.ANIMATION_BLUEPRINT)
            c.set_anim_instance_class(unreal.OpenStanceFighterAnimInstance)
            c.set_editor_property("visibility_based_anim_tick_option",
                                  unreal.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES)
            self.clips[label] = anim
            return a
        ad = unreal.SingleAnimationPlayData()
        ad.set_editor_property("anim_to_play", anim)
        ad.set_editor_property("saved_looping", True)
        ad.set_editor_property("saved_playing", True)
        ad.set_editor_property("saved_play_rate", 1.0)
        c.set_animation_mode(unreal.AnimationMode.ANIMATION_SINGLE_NODE)
        c.set_editor_property("animation_data", ad)
        c.set_editor_property("visibility_based_anim_tick_option",
                              unreal.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES)
        return a

    def attach_gear(self, label, body, gear):
        """Each gear piece as its own actor on the body (labelled <label>__<n>); it follows the body's pose once the
        simulate world runs (setup_job). For Hong, every slot with a same-named material in the Hong folder takes it."""
        for n, (mesh, hong) in enumerate(gear):
            a = actors.spawn_actor_from_class(unreal.SkeletalMeshActor, body.get_actor_location())
            a.set_actor_label(f"{label}__{n}")
            c = a.skeletal_mesh_component
            c.set_skinned_asset_and_update(mesh)
            c.set_forced_lod(1)
            if hong:
                for slot, m in enumerate(mesh.get_editor_property("materials")):
                    mi = m.get_editor_property("material_interface")
                    path = f"{hong}/{mi.get_name()}" if mi else None
                    if path and EAL.does_asset_exist(path):
                        c.set_material(slot, EAL.load_asset(path))
            a.attach_to_actor(body, "", unreal.AttachmentRule.SNAP_TO_TARGET, unreal.AttachmentRule.SNAP_TO_TARGET,
                              unreal.AttachmentRule.SNAP_TO_TARGET, False)

    def build(self):
        world = unreal.EditorLevelLibrary.get_editor_world()
        n = 0
        for f in FIGHTERS:
            key, side = f.rsplit("_", 1)
            split = f"{MATCH}/{key}/SK_Match_{key}_Body"
            self.gear[f] = []
            if EAL.does_asset_exist(split):
                # Separate assets (import_match_split.py): the body with the dobok, and the build's gear following it.
                mesh = EAL.load_asset(split)
                build = ROSTER.get(key, "")
                for part in (ONLY_GEAR or ("Protector", "Helmet", "Gloves", "FootGuards")):
                    path = f"{MATCH}/Gear/{build}/SK_MatchGear_{build}_{part}"
                    hong = f"{MATCH}/Gear/{build}/Hong/SK_MatchGear_{build}_{part}_Hong"
                    if side == "Hong" and EAL.does_asset_exist(hong):
                        path = hong          # the red protector and helmet are meshes of their own
                    if EAL.does_asset_exist(path):
                        self.gear[f].append((EAL.load_asset(path), None))
                self.log(f"{f}: split body and {len(self.gear[f])} gear pieces")
            else:
                mesh = EAL.load_asset(f"{MATCH}/{f}/SK_Match_{f}")
            if not mesh:
                self.log(f"missing {f}")
                continue
            for g, t, layer in GUARDS:
                # Every fighter stands on the same spot in the middle of the mat and is shown alone in its shots
                # (the others are hidden), so no wall or other fighter gets in the way of any angle.
                x = CENTRE_X
                n += 1
                label = f"{f}_{g}"
                self.builds[label] = ROSTER.get(f.rsplit("_", 1)[0], "")
                anim = None if g == "REF" else EAL.load_asset(f"{MOCAP}/AS_Mocap_{g}" if CLIPS else f"{MOCAP}/AS_Mocap_Guard_{g}")
                self.layers[label] = EAL.load_asset(f"{MOCAP}/AS_Mocap_{layer}") if layer else None
                body = self.spawn(label, unreal.Vector(x, ROW_Y, 0), mesh, anim)
                if HIDE_BODY:
                    body.skeletal_mesh_component.set_editor_property("render_in_main_pass", False)
                    body.skeletal_mesh_component.set_editor_property("cast_shadow", False)
                self.attach_gear(label, body, self.gear[f])
                if (FRAMES or CLIP_FPS > 0) and anim:
                    length = anim.get_play_length()
                    count = math.ceil(length * CLIP_FPS) + 1 if CLIP_FPS > 0 else FRAMES
                    for v, (dx, dy, z) in VIEWS.items():
                        for k in range(count):
                            sample_time = min(k / CLIP_FPS, length) if CLIP_FPS > 0 else length * k / FRAMES
                            # OS_HOLD=1 holds the clip still (the game's own blinking and breathing still run in real time,
                            # one shot every OS_SHOT_S seconds); OS_LOOK_Z and OS_FOV aim and narrow the lens (a face close-up).
                            self.jobs.append((f"{label}_{v}_f{k:03d}", unreal.Vector(x + dx, ROW_Y + dy, z),
                                              unreal.Vector(x, ROW_Y, float(os.environ.get("OS_LOOK_Z", "105"))),
                                              float(os.environ.get("OS_FOV", "55")), label,
                                              1.2 if os.environ.get("OS_HOLD") else sample_time))
                    continue
                for v, (dx, dy, z) in VIEWS.items():
                    self.jobs.append((f"{label}_{v}", unreal.Vector(x + dx, ROW_Y + dy, z), unreal.Vector(x, ROW_Y, 112), 50.0, label, t))
                for v, (dx, dy, z) in CLOSE.items():
                    self.jobs.append((f"{label}_close_{v}", unreal.Vector(x + dx, ROW_Y + dy, z), unreal.Vector(x, ROW_Y, 140), 22.0, label, t))
        rt = unreal.RenderingLibrary.create_render_target2d(world, W, H, unreal.TextureRenderTargetFormat.RTF_RGBA8_SRGB)
        cam = actors.spawn_actor_from_class(unreal.SceneCapture2D, unreal.Vector(0, 0, 200), unreal.Rotator(0, 0, 0))
        c = cam.capture_component2d
        c.set_editor_property("texture_target", rt)
        c.set_editor_property("capture_source", unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR)
        c.set_editor_property("capture_every_frame", False)
        c.set_editor_property("always_persist_rendering_state", True)
        for ppv in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.PostProcessVolume):
            c.set_editor_property("post_process_settings", ppv.get_editor_property("settings"))
            c.set_editor_property("post_process_blend_weight", 1.0)

    def collect(self):
        self.world = unreal.EditorLevelLibrary.get_game_world()
        self.by_label = {a.get_actor_label(): a for a in unreal.GameplayStatics.get_all_actors_of_class(self.world, unreal.SkeletalMeshActor)}
        self.cam = unreal.GameplayStatics.get_all_actors_of_class(self.world, unreal.SceneCapture2D)[0]
        self.rt = self.cam.capture_component2d.get_editor_property("texture_target")
        self.log(f"simulate world: {len(self.by_label)} skeletal actors")

    def setup_job(self):
        name, loc, look, fov, label, t = self.jobs[0]
        for other, actor in self.by_label.items():
            owner = other.split("__")[0]
            actor.set_actor_hidden_in_game(owner != label)
            if owner in self.builds:
                actor.skeletal_mesh_component.set_component_tick_enabled(owner == label)
        c = self.by_label[label].skeletal_mesh_component
        for other, actor in self.by_label.items():
            if other.startswith(label + "__"):
                actor.skeletal_mesh_component.set_leader_pose_component(c, True, False)
        if ARM_CONTACT:
            anim = c.get_anim_instance()
            anim.set_protector_build(self.builds[label])
            anim.show_clip(self.clips[label], t, 0.0)
            layer = self.layers.get(label)
            anim.show_guard_layer(self.clips[label] if layer else None, layer, t, bool(layer) and "Guard" not in self.clips[label].get_name())
            anim.set_guard_tuck(1.0 if TUCK_REAR is not None else 0.0, TUCK_REAR if TUCK_REAR is not None else -1)
        else:
            c.set_play_rate(0.0)
            if os.environ.get("OS_FORCE_BLINK"):
                w = float(os.environ["OS_FORCE_BLINK"])
                for sd in "lr":
                    c.set_morph_target(f"Blink_{sd}_Half", 2 * w if w < .5 else 2 - 2 * w, False)
                    c.set_morph_target(f"Blink_{sd}", max(0.0, 2 * w - 1), False)
            c.set_position(t, False)
        self.cam.set_actor_location_and_rotation(loc, unreal.MathLibrary.find_look_at_rotation(loc, look), False, False)
        self.cam.capture_component2d.set_editor_property("fov_angle", fov)

    def log_arm_in_shell(self, name, label, clip_time):
        """How deep each arm's sleeve or glove is inside the protector in this shot (UOpenStanceArmShellCheck), measured on
        the meshes as drawn: "armshell <shot> L <cm> <part> R <cm> <part>"."""
        pose = (label, clip_time)
        if label not in self.by_label or pose in self.measured:
            return
        parts = {}
        for other, actor in self.by_label.items():
            if other.startswith(label + "__"):
                mesh = actor.skeletal_mesh_component.get_skinned_asset()
                for part in ("Protector", "Gloves"):
                    if mesh and part in mesh.get_name():
                        parts[part] = actor.skeletal_mesh_component
        if "Protector" not in parts:
            return
        r = unreal.OpenStanceArmShellCheck.measure_arms_in_shell(self.by_label[label].skeletal_mesh_component,
                                                                 parts["Protector"], parts.get("Gloves"))
        if r.measured:
            self.measured.add(pose)
            at = lambda v: f"(lat {v.x:.0f} fwd {v.y:.0f} up {v.z:.0f})"
            self.log(f"armshell {name} L {r.depth_left:.1f} {r.part_left or '-'} {at(r.where_left)}"
                     f" R {r.depth_right:.1f} {r.part_right or '-'} {at(r.where_right)}"
                     f" t={clip_time:.3f} build={self.builds[label]} protector={parts['Protector'].get_skinned_asset().get_path_name()}")

    def step(self):
        now = time.time()
        if self.state == "shoot":
            self.cam.capture_component2d.capture_scene()
        if now < self.until:
            return
        if self.state == "load":
            levels.load_level(LEVEL)
            self.build()
            self.state, self.until = "sim", now + LOAD_SETTLE_S
        elif self.state == "sim":
            unreal.EditorLevelLibrary.editor_play_simulate()
            unreal.SystemLibrary.execute_console_command(None, f"os.ArmProtectorContact {1 if REST else 0}")
            # OS_DEBUG_ARMS=1 logs the arms' rest on the protector (os.ArmContactDebug) into the editor log.
            unreal.SystemLibrary.execute_console_command(None, f"os.ArmContactDebug {1 if os.environ.get('OS_DEBUG_ARMS') else 0}")
            # OS_CONSOLE="cmd a;cmd b": more console commands for the run (os.ArmContactOverlap 8, to compare settings).
            for command in [c.strip() for c in os.environ.get("OS_CONSOLE", "").split(";") if c.strip()]:
                unreal.SystemLibrary.execute_console_command(None, command)
            self.state, self.until = "collect", now + SIM_START_S
        elif self.state == "collect":
            self.collect()
            self.setup_job()
            self.state, self.until = "shoot", now + SHOT_S
        elif self.state == "shoot":
            job = self.jobs.pop(0)
            name = job[0]
            unreal.RenderingLibrary.export_render_target(self.world, self.rt, OUT, f"{name}.png")
            self.log(f"shot {name}")
            self.log_arm_in_shell(name, job[4], job[5])
            if not self.jobs:
                return self.finish()
            self.setup_job()
            self.until = now + SHOT_S


_capture = Capture("quit" in sys.argv[1:])
