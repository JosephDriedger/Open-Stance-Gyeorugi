# Save data

Issue #28. The game keeps one profile and up to three Career slots, each in its own Unreal SaveGame file under `Saved/SaveGames`. The code is in `Source/OpenStance/*/Save` and `Source/OpenStance/*/Career`.

## Files

| File | Class | Holds |
| --- | --- | --- |
| `OpenStance_Profile.sav` | `UOpenStanceProfileSave` | First-launch onboarding, Training lessons finished and best drill grades, achievement unlocks and counters, the last Career slot played, the Tournament under way (Docs/Tournament.md) |
| `OpenStance_Career1.sav` to `OpenStance_Career3.sav` | `UOpenStanceCareerSave` | One Career each: the created fighter, its progression and the Career state |
| `<file>_Backup.sav` | as its main file | The save before the latest one (see Damaged files) |

A Career save holds:

- **Fighter.** Name, nation, appearance (sex, face, skin, hair, each eye, body type, fighting style), lead leg and starting guard. The sex and body type are fixed once the Career starts, and the style changes once a season, in its first week (`CanChangeStyle`, `StartCareerSeason`).
- **Progression.** Total XP, level, rank, attribute points earned and unspent, and techniques learned. Ratings are not saved. They are worked out from the body type, the style and the points earned (`OpenStanceProgression::Ratings`, GDD 5.4), so a style change moves the modifiers and keeps the points.
- **Career.** Season and week, ranking points, readiness, the calendar, event history, rival records, the coach's drill, and whether the style has changed this season.

Progression follows the GDD:

- 5.2: XP from level L to L+1 is 250 + 75L. Levels cap at 40, which takes 68,250 XP in all.
- 5.3: rank gates.
- 5.4: Career start 64, floor 40, cap 99 plus the build and style modifiers.

## When the game saves

| Moment | Call |
| --- | --- |
| Leaving the Fighter Creator, or pressing Start Career or Done there | `UOpenStanceSaveSubsystem::SaveCreatedFighter`. It saves into the open Career. A new fighter starts a Career in the slot chosen on the Career Slots screen, or else in the first empty slot. |
| A Career bout ends (Club Sparring now, event bouts later) | `AddCareerXP` with the bout's GDD 5.1 XP; each level gained adds 2 points |
| A Career event ends | `RecordCareerEvent` |
| A new season starts | `StartCareerSeason` (week 1; the style may change again) |
| A Career week ends | `EndCareerWeek` (Y on the Career hub for now) |
| A Training lesson finishes, or a drill beats its best grade | `RecordLessonFinished`, `RecordDrillGrade` |
| An achievement unlocks or its counter moves | `ReportAchievement`, `AddAchievementProgress` |
| First launch | `MarkFirstLaunchDone` (lesson 1 played or skipped) |

The profile also records which Career slot was played last. The game opens that slot on the next launch, so `os.Fighters chung=created` and the menus use that Career's fighter.

## Envelope

Every file is a 24-byte header followed by the object as `UGameplayStatics::SaveGameToMemory` writes it. The header is six little-endian `uint32` values:

| Field | Value |
| --- | --- |
| Magic | `OSSV` (0x5653534F) |
| Envelope version | 1 |
| Kind | 1 profile, 2 Career |
| Schema version | The class's `CurrentSchema` when written |
| Payload size | Bytes after the header |
| CRC32 | Of the payload |

Reading a file follows these steps (`FOpenStanceSaveStore::Decode`):

1. Check the header.
2. Check that the kind matches the class asked for.
3. Check the size and the CRC.
4. Refuse a newer schema.
5. Load the object.
6. Migrate it one schema step at a time (`UOpenStanceVersionedSave::Migrate`).
7. Sanitize it: clamp every value into range, rebuild the level from the XP, and return earned points over an attribute's room to the unspent pool. A Tournament bracket that does not hold together is dropped (`OpenStanceTournament::Sanitize`).

## Damaged files

- Each save first copies the current main file, if it reads, to its backup, and then writes the new one.
- A main file that fails any check falls back to the backup, which is one save behind, and the status is `Recovered`. Opening a recovered Career writes the backup back as the slot.
- **Career with neither file readable.** The status is `Corrupt`. The Career Slots screen lists the slot as damaged and offers only Delete. The file stays untouched until the player deletes it.
- **Profile with neither file readable.** The damaged file is copied to `OpenStance_Profile_Damaged.sav` and a fresh profile takes its place.

## Newer saves

A file whose schema is newer than the build has the status `NewerVersion`. It is never read or overwritten, and it never falls back to its backup:

- **Career.** The slot is listed as a newer save and cannot be opened.
- **Profile.** The profile is loaded read-only, so nothing in it is lost.

## Migration

When a save class changes:

1. Raise its `CurrentSchema`.
2. Add a step in its `Migrate(From)` that brings schema `From` to `From + 1`.
3. Add a test that writes the old schema with `FOpenStanceSaveStore::Encode(Save, Bytes, OldSchema)` and checks the result.

Fields added with defaults need no step. Unreal's tagged property serialization fills them in. A step is needed when a field changes meaning or moves.

Builds before the slots kept one created fighter in `CareerFighter.sav`. On the first launch with slots, that fighter becomes a new Career in the first empty slot. The profile records the import so it happens only once, and the old file stays for older builds.

## Achievements and test cheats

GDD 5.7 and 16.8 forbid a development build with test cheats from reporting an unlock. A cheat command (`UOpenStanceCombatDebugSubsystem::AreCheatsActive`) turns cheats on in a match. From then until the game restarts, `UOpenStanceSaveSubsystem` records and reports no unlock or counter. Shipping builds have no cheats, so this check is compiled out there.

## Settings: deviation from the GDD

GDD 16.6 lists settings as an Unreal SaveGame object. The game keeps them in `UOpenStanceUserSettings`, the engine's `GameUserSettings.ini`, instead. The reasons:

- The engine reads that file before any world exists, so display mode, resolution, frame cap and VSync apply at startup.
- Settings stay out of the three Career slots, so deleting a Career never resets them.

Settings still save as soon as they change, as GDD 7.8 asks. The accessibility options are in the same file.

## Tests

`OpenStance.Save.*` and `OpenStance.Tournament.Flow`/`TwoPlayers` write behind a test prefix (`FOpenStanceSaveStore::SetSlotPrefix`) and delete their files afterwards, so a player's saves are never touched.

| Test | Covers |
| --- | --- |
| Progression | Level curve, rank gates, build and style modifiers, starting OVR 64, caps |
| CloseReopen | Everything saved in one session is there after a restart, including the open slot |
| Slots | Three independent slots, overwrite, delete, the creator's slot choice |
| DamagedFiles | Truncated, flipped, garbage, empty, wrong-kind and envelope-less files; backup recovery; damaged slot and profile |
| Migration | Legacy `CareerFighter` import, schema 0 to current, newer saves refused and left as they were |
| AchievementsAndTraining | Lessons, best grades, unlocks once, counters, the cheat block |
