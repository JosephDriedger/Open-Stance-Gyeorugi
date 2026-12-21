# Tournament

Issue #25, GDD 3.1. A local Tournament is a single-elimination bracket of 8, 16 or 32 premade fighters. One or two local players enter with fighters they pick, and AI fighters fill the other slots. The code is in `Source/OpenStance/*/Menu/OpenStanceTournament.*` (the bracket), `Source/OpenStance/*/Combat/OpenStanceAIBout.*` (AI pairings) and `UOpenStanceMenuSubsystem` (the flow).

## Starting one

The Play hub's Tournament tile opens the Versus screen (`UOpenStanceMenuSubsystem::OpenVersus`):

- Player 1 takes a side and picks their fighter. A goes straight to Ready, because the bracket supplies the opponents. The other side shows the AI field ("The Field", unlit) with the AI level.
- Player 2 can take the other side and pick a fighter too. Both players then enter the same bracket.
- Match Settings has the bracket size, ruleset, AI difficulty and arena.
- Start Tournament (`StartTournament`) draws the bracket, saves it in the profile and opens the bracket screen.

If a tournament is already under way, the tile asks first: Resume, New Tournament (gives up the old one) or Cancel.

## The draw

`OpenStanceTournament::Create`:

- The players are placed as far apart as the bracket allows. Two players can only meet in the final.
- AI fighters fill the other slots from a seeded shuffle of the roster, without the players' fighters.
- Each premade fighter appears once while the roster lasts. The roster has 30 fighters, so a 32 bracket repeats two, each in the half the fighter is not already in, and never a player's fighter.
- The bracket keeps the setup it was drawn with (ruleset, AI level, arena, size), so every match uses the same setup. Equal Terms is always on (GDD 5.6).
- The seed is saved with the bracket, and each AI pairing has its own seed from it, so a saved bracket plays out the same after a reload.

## Playing it

- **Bracket screen** (`UOpenStanceBracketScreen`). One column per round, showing each pairing's round wins once decided. Players are tagged 1P and 2P, and the next pairing with a player in it is outlined. A 32 bracket shows one half at a time (LB and RB), with the final in both. A starts the next match, B goes to the main menu and keeps the tournament.
- **Next match** (`StartNextTournamentMatch`). The pairing's top fighter is Chung and the bottom is Hong.
  - Against the AI, the player plays their own side on their own controller. When player 2 plays alone, the first local player reads player 2's pad (`FOpenStanceMatchSetup::PlayerPad`) and goes back to controller 0 afterwards.
  - When the two players meet, it is a two-player match (`bTwoPlayers`).
- **Results.** When a match ends, the result goes on the bracket and the profile saves at once (`RecordTournamentBout`). Results offers View Bracket and Main Menu, but no Rematch or Change Fighters.
- **AI pairings.** Pairings without a player play out on the match simulation with nothing drawn (`OpenStanceAIBout::Play`):
  - They use the same rules, stamina, protectors, AI level and styles as a watched match, with the ceremony and breaks cut short.
  - They play when the bracket opens, round by round, up to the players' next pairings. Once no player is left, they play through to the champion.
  - A round's pairings run in parallel. One pairing takes about 0.2 s on average and 0.45 s at worst. A 16 bracket's first seven took 0.33 s.
- **Quitting a match.** Pause, then Quit Match, then Quit to Bracket. The pairing stays on the bracket, unplayed.
- **The end.** The bracket names the champion. Finish clears the tournament from the profile.

## Trophies (GDD 5.7)

`FOpenStanceMatchSetup` says how a match counts:

| Match | `bCountsForMatchTrophies` | `bCountsForNewChallenger` |
| --- | --- | --- |
| One local player against the AI (Sparring, Tournament, Career) | yes | no |
| Two local players (1P vs 2P Sparring, a Tournament pairing between the two players) | no | yes |
| Referee and Spectator Mode | no | no |

The flags are there for the trophy system, which does not read them yet.

## Saving

The bracket is `UOpenStanceProfileSave::Tournament` (`FOpenStanceTournamentState`): size, entrants, every pairing with its result, the setup and the seed. Saves from before it load with no tournament, so the schema did not change. On load, `OpenStanceTournament::Sanitize` drops a bracket that does not hold together: a bad size, fighters off the roster, more than two players, or pairings that do not follow the results.

## Tests and captures

| Test | Covers |
| --- | --- |
| `OpenStance.Tournament.Bracket` | Round maths and names; 8/16/32 draws with one and two players over several seeds (every slot, unique fighters, repeats in opposite halves, players apart, same seed same draw); advancement; elimination playing out to an AI champion; two players meeting in the final; refused draws; `Sanitize` |
| `OpenStance.Tournament.AIBout` | Same seed same match; finishes; winner not behind on rounds; varied outcomes; timing; casual ruleset |
| `OpenStance.Tournament.Flow` | Versus to Start Tournament; saved draw; next pairing with the bracket's setup; quit to the bracket; recorded and saved result; next round's AI pairings; relaunch and the resume offer; a loss playing out to a champion; leaving clears it |
| `OpenStance.Tournament.TwoPlayers` | Versus rules for one and two entrants; each player on their own pad; the two-player final; the trophy flags for Tournament, Sparring and officials |

Captures (`Tools/Unreal/capture_menu.py`):

- `04o`–`04q_versus_tournament_*`: the Versus screen.
- `07b_quit_tournament`: the quit dialog.
- `08c_results_tournament`: the Results screen.
- `13`–`13g_bracket*`: the bracket screen.
- `13h_tournament_resume`: the main menu's resume offer.

The `tournament=`, `players=`, `progress=`, `half=` and `match=` capture keys draw a seeded bracket in the capture's own saves.

## Not done

- The game waits while the AI pairings play, even though they run in parallel. Playing them in the background while Results is up would remove the wait.
- If player 2's pad is not connected when their pairing starts, nobody plays that fighter. The match does not check for the pad.
