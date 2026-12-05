"""Close the editor: the last command when several scripts run in one headless editor.

    UnrealEditor-Cmd.exe D:/Open-Stance-Gyeorugi/OpenStance.uproject -RenderOffscreen -unattended -SCCProvider=None
        -ExecCmds="py <first>.py, py <second>.py, py D:/Open-Stance-Gyeorugi/Tools/Unreal/quit_editor.py"

A bare `quit` console command does not close the editor (it is received, then the editor idles until killed); the
editor closes through unreal.SystemLibrary.quit_editor(), which is what each script's own `quit` argument calls.
"""
import unreal

unreal.SystemLibrary.quit_editor()
