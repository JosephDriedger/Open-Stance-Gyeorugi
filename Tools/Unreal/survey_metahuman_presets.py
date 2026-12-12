"""Render every MetaHuman Creator preset's face, to choose a face for each premade fighter.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/survey_metahuman_presets.py [Preset ...] quit"

Each preset (/MetaHumanCharacter/Optional/Presets/<P>) is copied to a scratch folder (plugin content cannot be opened
for editing), opened, and its Creator preview actor (locally synthesized face textures, its own grooms) is spawned in
L_ClubDojang and shot from the front and three-quarter: Saved/Screenshots/MetaHumanPresets/<P>_<view>.png. The scratch
copies are deleted afterwards and the level is never saved. No cloud requests. Log: Saved/Logs/survey_metahuman_presets.txt.
"""
import os
import sys
import time
import traceback

import unreal

REPO = "D:/Open-Stance-Gyeorugi"
OUT = f"{REPO}/Saved/Screenshots/MetaHumanPresets"
SCRATCH = "/Game/Developers/Scratch/PresetSurvey"
PRESETS = ["Ada", "Aera", "Aoi", "Asha", "Bo", "Bruce", "Cameron", "Celeste", "Dominic", "Etta", "Grace", "Isaiah",
           "Jelena", "Jorge", "Kelvin", "Lani", "Lorenzo", "Mateo", "Mikel", "Omari", "Orlando", "Sook-ja", "Sunita",
           "Trey", "Tuya", "Victor", "Vivian", "Walter", "Zuri"]
EAL = unreal.EditorAssetLibrary
W, H = 720, 900
SPOT = unreal.Vector(0, 0, 0)
# view -> (camera offset from the face in cm, yaw of the camera)
VIEWS = {"front": (unreal.Vector(0, 110, 0), -90.0), "34": (unreal.Vector(-78, 78, 0), -45.0)}
FIRST_SETTLE_S, SETTLE_S, VIEW_S = 90.0, 14.0, 3.0

levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
sub = unreal.get_editor_subsystem(unreal.MetaHumanCharacterEditorSubsystem)


class Survey:
    def __init__(self, names, quit_after):
        os.makedirs(OUT, exist_ok=True)
        self.log_file = open(f"{REPO}/Saved/Logs/survey_metahuman_presets.txt", "w", encoding="utf-8")
        self.names, self.quit_after = list(names), quit_after
        self.state, self.until, self.first = "level", 0.0, True
        self.cam = self.rt = self.actor = self.character = None
        self.views, self.face = [], None
        self.busy = False
        self.handle = unreal.register_slate_post_tick_callback(self.tick)

    def log(self, msg):
        self.log_file.write(msg + "\n")
        self.log_file.flush()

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
        self.release()
        if EAL.does_directory_exist(SCRATCH):
            EAL.delete_directory(SCRATCH)
        self.log("DONE")
        self.log_file.close()
        if self.quit_after:
            unreal.SystemLibrary.quit_editor()

    def release(self):
        if self.actor and unreal.SystemLibrary.is_valid(self.actor):
            self.actor.destroy_actor()
        self.actor = None
        if self.character and sub.is_object_added_for_editing(self.character):
            sub.remove_object_to_edit(self.character)
        self.character = None

    def step(self):
        now = time.time()
        if self.cam and self.state in ("settle", "expose"):
            self.cam.capture_component2d.capture_scene()
        if now < self.until:
            return
        if self.state == "level":
            levels.load_level("/Game/Maps/L_ClubDojang")
            self.spawn_camera()
            self.state = "next"
        elif self.state == "next":
            self.release()
            if not self.names:
                return self.finish()
            name = self.names.pop(0)
            path = f"{SCRATCH}/{name.replace('-', '_')}"
            if not EAL.does_asset_exist(path) and not EAL.duplicate_asset(f"/MetaHumanCharacter/Optional/Presets/{name}", path):
                self.log(f"{name}: could not copy")
                return
            self.character = EAL.load_asset(path)
            if not sub.try_add_object_to_edit(self.character):
                self.log(f"{name}: could not open for editing")
                return
            self.actor = sub.spawn_meta_human_actor(self.character, True)
            self.actor.set_actor_location_and_rotation(SPOT, unreal.Rotator(0, 0, 0), False, True)
            face = self.actor.get_editor_property("face_component")
            self.face = face.get_socket_location("FACIAL_C_FacialRoot") if face.does_socket_exist("FACIAL_C_FacialRoot") \
                else face.get_socket_location("head")
            self.log(f"{name}: face at {self.face}")
            self.views = [(name, v) for v in VIEWS]
            self.place(self.views[0][1])
            self.until = now + (FIRST_SETTLE_S if self.first else SETTLE_S)
            self.first = False
            self.state = "settle"
        elif self.state in ("settle", "expose"):
            name, view = self.views.pop(0)
            world = unreal.EditorLevelLibrary.get_editor_world()
            unreal.RenderingLibrary.export_render_target(world, self.rt, OUT, f"{name}_{view}.png")
            self.log(f"shot {name}_{view}")
            if self.views:
                self.place(self.views[0][1])
                self.until = now + VIEW_S
                self.state = "expose"
            else:
                self.state = "next"

    def spawn_camera(self):
        world = unreal.EditorLevelLibrary.get_editor_world()
        self.rt = unreal.RenderingLibrary.create_render_target2d(world, W, H, unreal.TextureRenderTargetFormat.RTF_RGBA8_SRGB)
        self.cam = actors.spawn_actor_from_class(unreal.SceneCapture2D, unreal.Vector(0, 0, 200), unreal.Rotator(0, 0, 0))
        c = self.cam.capture_component2d
        c.set_editor_property("texture_target", self.rt)
        c.set_editor_property("capture_source", unreal.SceneCaptureSource.SCS_FINAL_COLOR_LDR)
        c.set_editor_property("fov_angle", 24.0)
        c.set_editor_property("capture_every_frame", False)
        c.set_editor_property("always_persist_rendering_state", True)
        for ppv in unreal.GameplayStatics.get_all_actors_of_class(world, unreal.PostProcessVolume):
            c.set_editor_property("post_process_settings", ppv.get_editor_property("settings"))
            c.set_editor_property("post_process_blend_weight", 1.0)

    def place(self, view):
        offset, yaw = VIEWS[view]
        target = self.face + unreal.Vector(0, 0, -4)
        self.cam.set_actor_location_and_rotation(target + offset, unreal.Rotator(0, -2, yaw), False, True)


args = sys.argv[1:]
_survey = Survey([a for a in args if a in PRESETS] or PRESETS, "quit" in args)
