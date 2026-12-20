# Practitioner input recordings

Skill Stick takes recorded with `os.InputDrill` (issue #18: "verify circles, partial arcs, modifier precedence, jump
expiry and both stances at 0.20/0.25/0.40 s windows with practitioner input recordings"). Each session is a folder,
`<date>_<name>_w<window ms>/`, with one `.take` file per attempt and a `summary.txt`.

## Recording a session

1. Start a match with a controller connected: Play Now, or `os.Greybox 1` in the training dojang.
2. Open the console and run, for example:

   ```
   os.InputDrill core window=0.25 name=<your name>
   ```

   - `core` asks for each of the 34 mapped kicks once, one fake per technique and the generic fake (42 prompts per
     stance). `mapped` asks for all 69 inputs (every kick also faked). A technique name (`SideKick`, `Roundhouse`,
     `Hook`, `Axe`, `SpinSide`, `SpinHook`, `Tornado`) asks for all of that technique's versions.
   - `window=` is the Skill Stick input window, 0.20 to 0.40 s (GDD 7.8); without it the Options value is used.
     Record one session at each of 0.20, 0.25 and 0.40.
   - `stance=right` or `stance=left` drills one stance only; the default is both, Right Lead first.
   - `reps=3` asks for each move three times.
3. The screen shows the move to throw and how. Let go of the stick and buttons; when it says Go, throw it once as you
   would in a match. The next prompt follows. If it asks you to switch sides, press A.
4. `os.InputDrill stop` ends early; what was recorded is kept.

During the drill the opponent stands idle, stamina does not drain and the round clock is held. Afterwards stamina goes
back to how it was and the Skill Stick returns to your Options settings; the opponent stays idle until you change it with
`os.AIMode`.

## What the takes are for

- `summary.txt` says how many takes the recognizer read as asked, which were missed and what it read instead. Misses
  are tuning evidence: a gesture practitioners throw one way and the recognizer reads another.
- The test `OpenStance.SkillStick.PractitionerTakes` replays every take here. A take that was read as asked when it was
  recorded must still be, so a change to the recognizer can never lose a move a practitioner could throw. Takes that
  were missed and now read as asked are reported as improvements.

A take is plain text: a header (practitioner, date, window, dead zone, the recognizer's clock, the move asked and what
was read) and one line per 60 Hz frame (time step, right stick x and y, the RT RB LB LT Y buttons, stance). The
practitioner's name goes into the files and the folder name; use initials if you prefer.

Takes are kept in git, not Perforce (game files only).
