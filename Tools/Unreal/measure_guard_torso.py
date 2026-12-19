"""Measure where each match build's torso (and so its chest protector) sits in each captured guard, in engine.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/measure_guard_torso.py quit"

Hit registration places each build's measured protector (Tools/Blender/measure_protector_profile.py,
OpenStanceProtectorProfiles) on the fighter in the match sim, which knows only the fighter's floor point, facing and
guard. This measures the torso frame the protector hangs on, as the game shows it: one premade fighter per build plays
AS_Mocap_Guard_<Low|High|Mixed|Cross> (captured right lead) in a Simulate-in-Editor session, and at several times
through each clip the bones give
  - origin: spine_04
  - Up: from spine_03 to spine_05
  - Lateral: from clavicle_l to clavicle_r, square to Up
  - Forward: square to both, the fighter's front
in the fighter's own frame (forward, right, up; cm from the floor point under the root), averaged over the clip. The
build's standing height is its mesh's bounds at rest.

Writes Saved/Logs/guard_torso.json; measure_protector_profile.py puts it in the game's table. Nothing is saved.
Log: Saved/Logs/measure_guard_torso.txt.
"""
import json
import sys
import time
import traceback

import unreal

LOG = "D:/Open-Stance-Gyeorugi/Saved/Logs/measure_guard_torso.txt"
OUT = "D:/Open-Stance-Gyeorugi/Saved/Logs/guard_torso.json"
LEVEL = "/Game/Maps/L_TrainingDojang"
MATCH = "/Game/Characters/Fighters/Match"
# A bare pieces body's bounds read this much lower than the split body's (dobok and hair) on every build that has both
# (2.1-2.2 cm, 2026-12-14), so a build with only pieces is put on the same scale: every scoring zone scales from it.
PIECES_EXTRA_CM = 2.15
MOCAP = "/Game/Animation/Mocap"
GUARDS = ("Low", "High", "Mixed", "Cross")
SAMPLES = 8
BONES = ("root", "spine_03", "spine_04", "spine_05", "clavicle_l", "clavicle_r")
LOAD_SETTLE_S, SIM_START_S, POSE_S = 60.0, 20.0, 0.6

roster = json.load(open("D:/Open-Stance-Gyeorugi/Tools/Blender/portrait_roster.json"))["fighters"]
BUILDS = {}
for f in roster:
    BUILDS.setdefault(f"{f['kind']}_{f['sex']}", f"{f['key']}_Chung")

actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
EAL = unreal.EditorAssetLibrary


def v3(v):
    return [v.x, v.y, v.z]


def sub(a, b):
    return [a[i] - b[i] for i in range(3)]


def dot(a, b):
    return sum(a[i] * b[i] for i in range(3))


def cross(a, b):
    return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]


def norm(a):
    n = dot(a, a) ** .5 or 1.0
    return [x / n for x in a]


class Measure:
    def __init__(self, quit_after):
        self.f = open(LOG, "w", encoding="utf-8")
        self.quit_after = quit_after
        self.state, self.until = "load", 0.0
        self.jobs, self.samples, self.heights = [], {}, {}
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
        try:
            unreal.EditorLevelLibrary.editor_end_play()
        except Exception:
            pass
        self.write()
        self.log("DONE")
        self.f.close()
        if self.quit_after:
            unreal.SystemLibrary.quit_editor()

    def build(self):
        x = 0.0
        for build, fighter in BUILDS.items():
            mesh = EAL.load_asset(f"{MATCH}/{fighter}/SK_Match_{fighter}")
            if not mesh:
                # Builds made after the split bodies (Medium) have only the separate pieces, on the same skeleton.
                key = fighter.rsplit("_", 1)[0]
                mesh = EAL.load_asset(f"/Game/Characters/Fighters/Pieces/{key}/SK_Fighter_{key}_Body")
                extra = PIECES_EXTRA_CM
            else:
                extra = 0.0
            if not mesh:
                self.log(f"missing {fighter}")
                continue
            b = mesh.get_bounds()
            self.heights[build] = b.origin.z + b.box_extent.z + extra
            for g in GUARDS:
                anim = EAL.load_asset(f"{MOCAP}/AS_Mocap_Guard_{g}")
                label = f"{build}_{g}"
                a = actors.spawn_actor_from_class(unreal.SkeletalMeshActor, unreal.Vector(x, 2000.0, 0.0))
                a.set_actor_label(label)
                c = a.skeletal_mesh_component
                c.set_skinned_asset_and_update(mesh)
                ad = unreal.SingleAnimationPlayData()
                ad.set_editor_property("anim_to_play", anim)
                ad.set_editor_property("saved_looping", True)
                ad.set_editor_property("saved_playing", False)
                c.set_animation_mode(unreal.AnimationMode.ANIMATION_SINGLE_NODE)
                c.set_editor_property("animation_data", ad)
                c.set_editor_property("visibility_based_anim_tick_option",
                                      unreal.VisibilityBasedAnimTickOption.ALWAYS_TICK_POSE_AND_REFRESH_BONES)
                length = anim.get_play_length()
                for k in range(SAMPLES):
                    self.jobs.append((label, length * (k + .5) / SAMPLES))
                x += 300.0

    def collect(self):
        world = unreal.EditorLevelLibrary.get_game_world()
        self.by_label = {a.get_actor_label(): a for a in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.SkeletalMeshActor)}

    def pose(self):
        label, t = self.jobs[0]
        c = self.by_label[label].skeletal_mesh_component
        c.set_play_rate(0.0)
        c.set_position(t, False)

    def read(self):
        label, t = self.jobs.pop(0)
        c = self.by_label[label].skeletal_mesh_component
        xf = c.get_world_transform()
        local = {b: v3(xf.inverse_transform_location(c.get_socket_location(b))) for b in BONES}
        # The fighter faces the mesh's +Y, its right is the mesh's -X (UOpenStanceCombatDebugSubsystem turns the mesh -90
        # so +Y lines up with the pivot's forward +X, whose right is +Y).
        to_fighter = lambda p: [p[1], -p[0], p[2]]
        rootp = local["root"]
        floor = [rootp[0], rootp[1], 0.0]
        P = {b: to_fighter(sub(p, floor)) for b, p in local.items()}
        up = norm(sub(P["spine_05"], P["spine_03"]))
        lat = sub(P["clavicle_r"], P["clavicle_l"])
        lat = norm(sub(lat, [up[i] * dot(lat, up) for i in range(3)]))
        fwd = norm(cross(lat, up))      # left-handed: forward = right x up gives +X for right +Y, up +Z
        if fwd[0] < 0:
            fwd = [-x for x in fwd]
        self.samples.setdefault(label, []).append({"origin": P["spine_04"], "up": up, "lateral": lat, "forward": fwd})

    def write(self):
        out = {}
        for build in BUILDS:
            if build not in self.heights:
                continue
            guards = {}
            for g in GUARDS:
                s = self.samples.get(f"{build}_{g}", [])
                if not s:
                    continue
                mean = lambda k: [sum(x[k][i] for x in s) / len(s) for i in range(3)]
                up = norm(mean("up"))
                lat = mean("lateral")
                lat = norm(sub(lat, [up[i] * dot(lat, up) for i in range(3)]))
                fwd = norm(cross(lat, up))
                if dot(fwd, mean("forward")) < 0:
                    fwd = [-x for x in fwd]
                guards[g] = {"origin": [round(x, 2) for x in mean("origin")], "up": [round(x, 4) for x in up],
                             "lateral": [round(x, 4) for x in lat], "forward": [round(x, 4) for x in fwd],
                             "samples": len(s)}
            out[build] = {"height_cm": round(self.heights[build], 1), "guards": guards}
        with open(OUT, "w", encoding="utf-8") as f:
            json.dump(out, f, indent=1)
        self.log("WROTE " + json.dumps({b: {g: v["origin"] for g, v in o["guards"].items()} for b, o in out.items()}))

    def step(self):
        now = time.time()
        if now < self.until:
            return
        if self.state == "load":
            levels.load_level(LEVEL)
            self.build()
            self.log(f"{len(self.jobs)} samples")
            self.state, self.until = "sim", now + LOAD_SETTLE_S
        elif self.state == "sim":
            unreal.EditorLevelLibrary.editor_play_simulate()
            self.state, self.until = "collect", now + SIM_START_S
        elif self.state == "collect":
            self.collect()
            self.pose()
            self.state, self.until = "read", now + POSE_S
        elif self.state == "read":
            self.read()
            if not self.jobs:
                return self.finish()
            self.pose()
            self.until = now + POSE_S


_measure = Measure("quit" in sys.argv[1:])
