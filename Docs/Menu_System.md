# Menu system

The whole menu is written in C++ in `Source/OpenStance/Public/Menu` and `Private/Menu`. It is a port of the HTML prototype (`Docs/Prototype/menu_prototype.html`, which follows GDD 7.5 to 7.8). There are no Widget Blueprints, no CommonUI and no data assets: the project opens straight into it.

Press Play on `L_MainMenu` (the project's default map), or run `OpenStance.Menu.Show <Screen>` in the console (for example `OpenStance.Menu.Show Controls`) to jump to a screen.

## How it is built

| Layer | Classes | Job |
| --- | --- | --- |
| Game framework | `AOpenStanceMenuGameMode`, `AOpenStanceMenuPlayerController` | The menu level's game mode (no pawn); the controller opens the title screen. |
| Flow | `UOpenStanceMenuSubsystem` (a local-player subsystem) | The current screen, the back stack, dialogs, the pause menu and what the player has chosen (`FOpenStanceMenuSession`). Screens ask it to navigate and never open each other. |
| Screens | `UOpenStanceScreen` and one subclass per page | A UMG widget whose layout is written in C++ (`BuildContent`). The base adds the backdrop, the 1920 x 1080 canvas scaled to the viewport, the hint bar, the slide-in and the shared keys. |
| Widgets | `SOpenStanceFrame`, `SOpenStanceInteractive` and the items built on it, `SOpenStanceArt` (backdrop, fighter figure, controller diagram, stick icons), `OpenStanceMenuWidgets` (builders for tags, cards, glyphs, hint bar) | Slate. Every box, button and tag is one `SOpenStanceFrame` with different arguments; drawing goes through `OpenStanceMenuPaint` (polygons with per-vertex colour, so cut corners and angled gradients work). |
| Data | `OpenStanceMenuContent` (words and tables), `UOpenStanceMatchModel` (what the HUD shows), `UOpenStanceUserSettings` (options) | Kept apart from the screens so the real roster, rules and gameplay replace the placeholders in one place each. |

Sizes use the prototype's units: `OpenStanceMenu::U(1.0f)` is 1% of the stage width (19.2 px on the 1920 canvas), so numbers from the prototype's CSS can be used as they are. Colours and fonts are in `OpenStanceMenuTheme`.

## Input

B, Escape or Backspace goes back. LB and RB (Q and E, Page Up and Down, `[` and `]`) change tabs. A, Enter or Space presses. Left and right (D-pad, left stick or arrows) change a value row. The mouse hovers to focus and clicks to press. In a match the menu button or Escape pauses; while the match model is in demo mode A scores a random technique.

Between rounds the match goes to the pause menu by itself, once per break: when the stop has played (the referee's
KEU-MAN gesture, under the wide break shot), or after 3 s where no referee gesture plays (Referee Mode). The break waits
while the menu is up; Resume lets it run on, and A still skips it. The recorded showcase, the proof and demo mode play
on without it (`UOpenStanceCombatDebugSubsystem::Tick`, `BreakPausedRound`).

## Connecting gameplay

- Bind `UOpenStanceMenuSubsystem::OnMatchRequested`. It carries the chosen mode, both fighters and the setup rows (ruleset, difficulty, arena, bracket size) when a match starts.
- Fill `UOpenStanceMatchModel` (`AddPoints`, `SetStamina`, `AddGamJeom`, `SetCall`, `SetClock`) and set `bDemoMode = false`. The HUD only reads it. The model raises `OnFinished` and the HUD then opens Results.
- `UOpenStanceUserSettings` is registered through `GameUserSettingsClassName` in `DefaultEngine.ini`. Video options use the engine's own settings; audio levels, the controls options and the accessibility toggles are stored but nothing consumes them yet.

## Adding a screen

1. Add a value to `EOpenStanceMenuScreen` and a subclass of `UOpenStanceScreen` that implements `BuildContent` and `GetHints`.
2. Register the class in `UOpenStanceMenuSubsystem::GetScreenClass`.
3. Open it with `Menu->ShowScreen(...)`. Call `SetDefaultFocus` with the first item from `BuildContent`.
4. Add a line to `Tools/Unreal/capture_menu.py` so it gets a screenshot.

## Checking it

`Tools/Unreal/capture_menu.py` renders every screen offscreen to `Saved/Screenshots/Menu/` at the prototype's 1600 x 900, with the same file names as `Docs/Prototype/shots`. It needs no window:

```
C:\UE_5.8.0\Engine\Binaries\Win64\UnrealEditor-Cmd.exe D:\Open-Stance-Gyeorugi\OpenStance.uproject -RenderOffscreen -unattended -ExecCmds="py D:/Open-Stance-Gyeorugi/Tools/Unreal/capture_menu.py quit"
```

## Where it differs from the prototype, and why

- **Fonts.** The prototype uses Barlow Condensed and Barlow. The engine's Roboto Condensed and Roboto stand in (no licence or packaging work), drawn at 90% for the display faces because they are wider. To use Barlow, add the TTF files and change `GetCompositeFont` in `OpenStanceMenuTheme.cpp`; nothing else depends on the face.
- **Focused hub tile.** In the prototype the `.tile` focus rule replaces the tile's colour gradient with a flat panel, so a focused tile is dark with a white frame. The port reproduces that.
- **Versus screen.** Every Play hub match (Sparring, Tournament, Referee Mode, Spectator Mode) opens one versus screen instead of a setup list, Side Select and Fighter Select (`UOpenStanceVersusScreen`, styled like a sports game's team select). Chung's blue panel is on the left and Hong's red panel on the right, with VS between them.
  - **Sides.** Each controller's marker starts in the middle and moves left or right to take a side. Other pads show up as P2 and P3 when they are connected or pressed, and leave when unplugged. There is no players setting:
    - Sparring: a second pad on a side makes it 1P vs 2P; otherwise the AI plays the side player 1 leaves.
    - Referee and Spectator Mode: up to three pads. The one left in the middle is the referee or spectator (any pad, not only the first), pads on the sides play those fighters, and a side with no pad stands (no AI yet). Select Sides needs exactly one pad in the middle.
    - Tournament: player 1, and player 2 if they take the other side. Both enter the bracket, and the AI fills the rest (Docs/Tournament.md). Alone, the other side is the AI field: it stays unlit, and A after your pick goes to Ready.
  - **Fighters.** Up and down pick a fighter, LB and RB switch the men's and women's rosters, X randomizes. Alone you pick yours then the opponent's; the official picks Chung then Hong; in 1P vs 2P both pick at once and each locks in with A.
  - **Ready.** Start Match, Match Settings (the old setup rows, minus Players and Match, with a Done button that comes back here) and Change Fighters, over a one-line summary of the settings and who has which pad. B steps back through each stage.
  - **Input.** Every pad's keys are read by an input preprocessor before Slate routes them, because the menu has only one local player until the match adds the others; this also keeps player 1's pad working whatever has focus. The keyboard is player 1 through the screen's key events. Slate user, pad number and controller id line up (player 1 is controller 0).
  - **The match.** Sparring reads the "Players" choice the screen keeps in step with the pads. Referee and Spectator Mode read `OpenStanceVersus::GetPadAssignment`: the official stays local player 0 but is moved to their controller (`SetControllerId`) before the fighters' local players are created on theirs, and is put back on controller 0 afterwards.
  - **State and checks.** The stage and pads live in `FOpenStanceMenuSession`, so they survive a trip to Match Settings. The rules are in the `OpenStanceVersus` namespace (tests `OpenStance.Menu.VersusFlow` and `OpenStance.Menu.VersusOfficials`). `OpenStance.Menu.PadKey <user> <key>` presses a key as a given pad through Slate and `OpenStance.Menu.VersusState` logs the pads, for headless checks; `OpenStance.Menu.Show Versus Referee` opens the screen in a mode. Captures: `04b`–`04l_versus_*`, and `04o`–`04q_versus_tournament_*` for Tournament. Fighter Select is no longer reached from the Play hub.
- **Tournament flow.** Start Tournament draws a real bracket, kept in the profile (Docs/Tournament.md). After a tournament match, Results offers View Bracket instead of Rematch and Change Fighters. The bracket screen shows the pairings and results and starts the next pairing.
- **Placeholders.** Fighter names, ratings, the career calendar and the referee screens use the prototype's example content. Everything the design tags Future opens as an information page with the amber Future tag.
- **Python.** The screen enum is `EOpenStanceMenuScreen`, not `EOpenStanceScreen`, because Python drops the prefix and the name would collide with the `UOpenStanceScreen` widget class.
- **Level.** `Content/Maps/L_MainMenu.umap` is new content (Perforce); `Tools/Unreal/build_menu_level.py` rebuilds it.
