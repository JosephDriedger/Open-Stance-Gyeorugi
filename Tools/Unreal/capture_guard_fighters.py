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
# OS_PIECES=1: the fighter as separate pieces (import_fighter_pieces.py), with cloth that collides. The clips play as
# captured (no rest on a protector), and each fighter moves into the pose instead of starting in it: from the reference pose
# (the pose the pieces were built in, so no cloth starts inside a body) through charyeot and joonbi into the guard, each
# blended (OS_TRANSITION, "clip@time/blend/hold;...", REF the reference pose), the cloth colliding all the way.
PIECES = os.environ.get("OS_PIECES_DEST", "/Game/Characters/Fighters/Pieces")   # OS_PIECES_DEST: another import root
USE_PIECES = bool(os.environ.get("OS_PIECES"))
# The MetaHuman fighters' grooms (make_fighter_grooms.py) on the head bone, fitted per DefaultGame.ini
# [OpenStance.FighterGrooms]: with a MetaHuman import root (OS_PIECES_DEST .../PiecesMH) or OS_GROOMS=1. The hair only
# when the fighter wears no helmet; the eyebrows and eyelashes always.
GROOMS = os.environ.get("OS_GROOMS", "1" if "MH" in PIECES else "") == "1"
GROOM_FOLDER = "/Game/Characters/Fighters/MetaHumans/Grooms"


def groom_fits():
    fits, on = {}, False
    for line in open("D:/Open-Stance-Gyeorugi/Config/DefaultGame.ini", encoding="utf-8"):
        line = line.strip()
        if line.startswith("["):
            on = line == "[OpenStance.FighterGrooms]"
        elif on and "=" in line and not line.startswith(";"):
            k, v = line.split("=", 1)
            n = [float(x) for x in v.split()]
            fits[k] = unreal.Transform(unreal.Vector(*n[0:3]), unreal.Quat(*n[3:7]).rotator(), unreal.Vector(*(n[7:10] if len(n) == 10 else [n[7]] * 3)))
    return fits
TRANSITION = [(c, float(at or 0), float(blend or 0), float(hold or 0)) for c, at, blend, hold in
              ((x.partition("@")[0],) + tuple((x.partition("@")[2].split("/") + ["", "", ""])[:3])
               for x in os.environ.get("OS_TRANSITION", "REF@0/0/1.5;Charyeot@0/1.2/1.5;Joonbi@0/1.0/1.5").split(";") if x)]
# The arms are pushed off the protector by physics (UOpenStanceArmPush) unless OS_ARM_PUSH=0; OS_ARM_PUSH=<n> scales the
# drives that hold them to the clip (default 1).
ARM_PUSH = float(os.environ.get("OS_ARM_PUSH", "1"))
GUARD_BLEND_S = float(os.environ.get("OS_GUARD_BLEND", "1.2"))
REF_POSE = "/Game/Developers/CaptureScratch/AS_RefPose"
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
        self.shown, self.stages, self.stage_cache = set(), [], {}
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
        if EAL.does_asset_exist(REF_POSE):
            EAL.delete_asset(REF_POSE)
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
        if ARM_CONTACT or USE_PIECES:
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

    def attach_grooms(self, label, body, key, helmet):
        """The fighter's grooms (make_fighter_grooms.py) as actors on its head bone, each at its fit and in its colours."""
        fits = groom_fits()
        for slot in ("Hair", "Eyebrows", "Eyelashes"):
            binding = EAL.load_asset(f"{GROOM_FOLDER}/{key}/GB_Fighter_{key}_{slot}") \
                if EAL.does_asset_exist(f"{GROOM_FOLDER}/{key}/GB_Fighter_{key}_{slot}") else None
            if not binding or f"{key}_{slot}" not in fits or (slot == "Hair" and helmet):
                continue
            a = actors.spawn_actor_from_class(unreal.GroomActor, body.get_actor_location())
            a.set_actor_label(f"{label}__groom_{slot}")
            c = a.get_editor_property("groom_component")
            c.set_editor_property("groom_asset", binding.get_editor_property("groom"))
            for i in range(4):
                mi = f"{GROOM_FOLDER}/{key}/MI_Fighter_{key}_{slot}_{i}"
                if EAL.does_asset_exist(mi):
                    c.set_material(i, EAL.load_asset(mi))
            a.attach_to_component(body.skeletal_mesh_component, "head", unreal.AttachmentRule.KEEP_RELATIVE,
                                  unreal.AttachmentRule.KEEP_RELATIVE, unreal.AttachmentRule.KEEP_RELATIVE, False)
            a.set_actor_relative_transform(fits[f"{key}_{slot}"], False, True)
            self.log(f"{label}: groom {slot}")

    def build(self):
        world = unreal.EditorLevelLibrary.get_editor_world()
        n = 0
        for f in FIGHTERS:
            key, side = f.rsplit("_", 1)
            split = f"{MATCH}/{key}/SK_Match_{key}_Body"
            pieces_body = f"{PIECES}/{key}/SK_Fighter_{key}_Body"
            self.gear[f] = []
            if os.environ.get("OS_PIECES") and EAL.does_asset_exist(pieces_body):
                # The fighter in pieces (import_fighter_pieces.py): the bare body, then each garment and gear piece over it.
                mesh = EAL.load_asset(pieces_body)
                build = ROSTER.get(key, "")
                paths = [f"{PIECES}/Dobok/{build}/SK_Dobok_{build}_{p}" for p in ("Trousers", "Jacket", "Belt")]
                paths += [f"{PIECES}/Gear/{build}/Hong/SK_Gear_{build}_{p}_Hong" if side == "Hong" and p in ("Protector", "Helmet")
                          else f"{PIECES}/Gear/{build}/SK_Gear_{build}_{p}"
                          for p in ("Protector", "Helmet", "Gloves", "FootGuards")]
                self.gear[f] = [(EAL.load_asset(p), None) for p in paths
                                if EAL.does_asset_exist(p) and (not ONLY_GEAR or any(g in p for g in ONLY_GEAR))]
                self.log(f"{f}: pieces body and {len(self.gear[f])} pieces")
            elif EAL.does_asset_exist(split):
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
                if GROOMS:
                    self.attach_grooms(label, body, f.rsplit("_", 1)[0], any("Helmet" in m.get_path_name() for m, _ in self.gear[f]))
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
        # The arm push's assets, loaded here: the editor asset library refuses to run while the simulate session does.
        self.arm_push = {}
        for build in set(self.builds.values()) if USE_PIECES else ():
            shell = f"{PIECES}/Gear/{build}/SM_Gear_{build}_ProtectorShell"
            arms = f"{PIECES}/Gear/{build}/PA_Gear_{build}_ArmBodies"
            if EAL.does_asset_exist(shell) and EAL.does_asset_exist(arms):
                self.arm_push[build] = (EAL.load_asset(shell), EAL.load_asset(arms))
        if USE_PIECES:
            for stage in TRANSITION:   # made before the simulate session: assets cannot be duplicated while it runs
                self.stage_clip(stage[0])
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
        # the fighters' grooms (attach_grooms), hidden with their fighter: every fighter stands on the same spot
        self.grooms = {a.get_actor_label(): a for a in unreal.GameplayStatics.get_all_actors_of_class(self.world, unreal.GroomActor)}
        self.rt = self.cam.capture_component2d.get_editor_property("texture_target")
        self.log(f"simulate world: {len(self.by_label)} skeletal actors")

    def setup_job(self):
        name, loc, look, fov, label, t = self.jobs[0]
        for other, actor in self.by_label.items():
            owner = other.split("__")[0]
            actor.set_actor_hidden_in_game(owner != label)
            if owner in self.builds:
                actor.skeletal_mesh_component.set_component_tick_enabled(owner == label)
                # A fighter shot earlier stands hidden in the same place: its protector shell would push this one's arms.
                if owner != label and unreal.OpenStanceArmPush.is_arm_push_on(actor.skeletal_mesh_component):
                    unreal.OpenStanceArmPush.disable_arm_push(actor.skeletal_mesh_component)
        for other, actor in self.grooms.items():
            actor.set_actor_hidden_in_game(other.split("__")[0] != label)
        c = self.by_label[label].skeletal_mesh_component
        for other, actor in self.by_label.items():
            if other.startswith(label + "__"):
                actor.skeletal_mesh_component.set_leader_pose_component(c, True, False)
        if USE_PIECES and label not in self.shown:
            # The first shot of this fighter: walk it through the transition into the clip, then settle (step "transit").
            self.shown.add(label)
            shell, arms = self.arm_push.get(self.builds[label], (None, None))
            if ARM_PUSH > 0 and shell and arms:
                self.log(unreal.OpenStanceArmPush.enable_arm_push(c, shell, arms, ARM_PUSH))
            elif ARM_PUSH > 0:
                self.log(f"arm push: no shell or arm bodies for {self.builds[label]}")
            self.stages = [(self.stage_clip(n), at, blend, hold) for n, at, blend, hold in TRANSITION]
            self.stages.append((self.clips[label], t, GUARD_BLEND_S, 0.0))
        elif USE_PIECES:
            pass   # already in the pose: the cloth stays as it settled
        elif ARM_CONTACT:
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

    def stage_clip(self, name):
        """A transition stage's clip: AS_Mocap_<name>, or for REF a copy of a clip with no bone tracks (the reference pose;
        the fighter animation blends only from a clip, and a scratch asset that is never saved)."""
        if name not in self.stage_cache:
            if name == "REF":
                if EAL.does_asset_exist(REF_POSE):
                    EAL.delete_asset(REF_POSE)
                seq = EAL.duplicate_asset(f"{MOCAP}/AS_Mocap_Charyeot", REF_POSE)
                try:
                    controller = seq.get_editor_property("controller")
                except Exception:
                    controller = seq.controller
                controller.remove_all_bone_tracks(False)
                self.log(f"reference pose clip: {REF_POSE}")
                self.stage_cache[name] = seq
            else:
                self.stage_cache[name] = EAL.load_asset(f"{MOCAP}/AS_Mocap_{name}")
        return self.stage_cache[name]

    def next_stage(self, now):
        """Shows the next transition stage; returns False when the fighter is in its pose."""
        if not self.stages:
            return False
        clip, at, blend, hold = self.stages.pop(0)
        label = self.jobs[0][4]
        anim = self.by_label[label].skeletal_mesh_component.get_anim_instance()
        anim.show_clip(clip, at, blend)
        self.log(f"stage {label} {clip.get_name()}@{at} blend {blend}")
        self.until = now + blend + hold
        return True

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
            self.state, self.until = "transit", now
        elif self.state == "transit":
            if not self.next_stage(now):
                self.state, self.until = "shoot", now + SHOT_S
        elif self.state == "shoot":
            job = self.jobs.pop(0)
            name = job[0]
            unreal.RenderingLibrary.export_render_target(self.world, self.rt, OUT, f"{name}.png")
            self.log(f"shot {name}" + (f" arm push {unreal.OpenStanceArmPush.describe_arm_push(self.by_label[job[4]].skeletal_mesh_component)}"
                                       if USE_PIECES else ""))
            self.log_arm_in_shell(name, job[4], job[5])
            if not self.jobs:
                return self.finish()
            self.setup_job()
            self.state, self.until = "transit", now


_capture = Capture("quit" in sys.argv[1:])
