# Character Customization

How fighters in Open Stance are customized, and the rules every tool, material and menu must follow.
The Game Design Document (`Docs/GDD_Open_Stance.docx`, sections 5.4 and 10) is the source of truth;
this page adds the implementation detail.

## Structure

A fighter is assembled from:

| Layer | Source | Customizable |
| --- | --- | --- |
| Body, head, face, hair, eyes | MetaHuman (MetaHuman Creator, UE 5.8) | Body type, face, hairstyle, skin tone, hair colour, eye colour |
| Dobok (jacket, pants) and belt | Fighter model, refit to MetaHuman bodies (`Tools/Blender/fit_to_body.py`) | Belt rank colour, collar colour |
| Sparring gear: helmet, chest protector (hogu), gloves, foot guards | Fighter model, refit to MetaHuman bodies | Side colour only (see below) |

Gear is a removable layer. Match views show the full gear; menu and career-mode views (e.g. a
fighter profile) show the fighter in dobok without gear.

## The Fighter Creator (Career)

The Career fighter is built on the premade MetaHuman fighters rather than blended in game
(MetaHuman faces are made in MetaHuman Creator and cannot be morphed at runtime):

| Choice | What it picks | Source |
| --- | --- | --- |
| Name, nation | The name printed on the dobok (letters, `-`, `'`, `.`, single spaces, 20 at most: `OpenStanceCreatedFighter::CleanName`) and a three-letter nation with its flag | `OpenStanceMenuContent::GetNations` |
| Sex, body type | The build (`OpenStanceMatchGear::BuildKey`, e.g. `Compact_Female`): body proportions, dobok and gear fit | 10 builds |
| Face | One of the build's three premade heads (`Pieces/<Face>/SK_Fighter_<Face>_Body`) | Roster |
| Skin | Any premade fighter's baked skin, swapped onto the face (all MetaHuman heads share UVs) | `[OpenStance.CreatorSkin]` in `DefaultGame.ini`, from `Tools/Unreal/creator_skin_swatches.py` |
| Hairstyle | One of 14 stock MetaHuman hairstyles, fitted to every face | `[OpenStance.CreatorHair]` and `[OpenStance.CreatorHairFits]`, from `Tools/Unreal/make_creator_options.py` |
| Hair colour | Natural pigment presets (melanin, redness, greying) | `OpenStanceCreatedFighter::GetHairColours` |
| Eye colour | The natural iris presets below, each eye its own (the right matches the left until picked) | `OpenStanceCreatedFighter::GetEyeColours`, `GetEyeIndex` |
| Fighting style | All-Rounder, Counter Fighter, Pressure Fighter, Head-Kick Specialist or Cut-Kick Blocker (GDD 5.4.3) | Career ratings and the AI style |
| Lead leg, starting guard | The stance and guard the fighter starts a match in (GDD 10.1 Defaults) | `FOpenStanceFighterSim::StartStance` / `StartGuard` |

The creator has two tabs, Fighter (name, nation, sex, body type, style, lead leg, guard) and Look
(face, hairstyle, skin, hair, each eye); LB and RB switch them. The name row opens a text entry
(a keyboard, or the platform's on-screen keyboard).

- The protector and helmet are not part of the fighter. The creator has a Chung/Hong preview
  toggle and a Gear On/Off toggle; neither is saved. In a match the side decides the colour.
- The fighter belongs to its Career (`UOpenStanceCareerSave::Fighter`, Docs/Save_Data.md) and is
  Career-only: premade fighters are the Sparring and Tournament roster (GDD 7.5). A new fighter's
  "Start Career" starts the Career in the slot the player chose; Back without it starts none.
- In an open Career the sex and body type are fixed (GDD 5.4.2), and the style changes once a
  season, in its first week (GDD 5.4.3; `UOpenStanceSaveSubsystem::CanChangeStyle`): the earned
  points stay, only the modifiers move. Leaving the creator saves the fighter (GDD 7.8).
- The fighter plays Career bouts (`UOpenStanceMenuSubsystem::StartCareerBout`): Club Sparring on
  the Career hub is a friendly with a premade club mate of the same sex who does not wear the
  fighter's face (another each week), at the Club Dojang, World Taekwondo rules, Novice AI. The
  fighter is player 1 on Chung, with its own lead leg and guard and, outside Equal Terms, its Power,
  Flexibility, Composure, Stamina and Recovery ratings. The win or loss earns GDD 5.1's XP once
  (shown on Results, saved at once); Continue and a quit return to the Career hub. Events (issue
  #32) will start their bouts the same way, with their tier's venue and AI level.
- `os.Fighters chung=created` (or `os.PlayShowcase ... chung=created`) still puts the created
  fighter into a match from the console, for testing.
- With gear on, the helmet covers the hair, so matches show eyebrows and eyelashes only.
- The creator's 3D preview draws the hair with its cards LOD: a scene capture composites strand
  hair without coverage (dark hair disappears and the scalp shows through).
- The premade skins leave a gap between the darkest two and the rest (CIE L* 18 and 15, then 35)
  and have no very light tone (lightest L* 62). More premade fighters would fill these.
- The dobok's back print (name and nation) is not drawn yet: the name and nation are saved and
  shown in the creator and on the Career pages.
- Facial hair is not offered: the MetaHuman beard grooms need a fit per face, as the hairstyles
  have, before they can sit on the faces without clipping.
- Acceptance tests: `OpenStance.Creator.SaveLoadMatch` (every build saved, reloaded and resolved
  into a match; each eye's slot checked against the body's left and right), `OpenStance.Creator.Rules`,
  `OpenStance.Creator.CareerBout`, `OpenStance.Creator.BeltRank` and `OpenStance.Save.CareerFighterRules`.

## Colour rules

### Chest protector and helmet: side colours only

The chest protector and helmet colour is **not a player choice**. It shows which side the fighter
is on, as in World Taekwondo competition:

| Side | Colour | Value |
| --- | --- | --- |
| Chung (청) | Blue | The protector blue baked into `T_Fighter_BaseColor.png` |
| Hong (홍) | Red | sRGB `#C8102E` |

- There are exactly two states. Do not add colour pickers, extra team colours or tints for these parts.
- Implementation: a single `TeamSide` parameter (0 = Chung, 1 = Hong) driving mask channel R
  of `T_Fighter_Masks.png`. The Hong red is a fixed value, not an exposed colour parameter.
- The side is assigned by the match (who is Chung/Hong), not by the fighter's saved appearance.
- Menu and career screens show the fighter without gear, so no side colour applies there; the
  Fighter Creator's Chung/Hong toggle only previews the gear.

### Skin: real skin tones only

- In game, skin is one of the premade fighters' scanned skins (see The Fighter Creator above); no
  free RGB tint on skin.
- Freckles and accent regions (redness/saturation/lightness sliders) stay within their default
  clamped ranges.
- Blender previews of the original fighter model use the Monk Skin Tone scale
  (Google, CC BY 4.0), `MST01`–`MST10`, via `set_look(skin_tone="MST06")` in
  `Tools/Blender/preview_material.py`. It does not accept arbitrary colours.

### Hair: natural hair colours only

MetaHuman hair colour has two systems: a natural pigment model and dye colours. Only the
pigment model may be used.

| Allowed | MetaHuman groom parameter (material name) |
| --- | --- |
| Hair pigment | `Melanin` (`hairMelanin`), `Redness` (`hairRedness`), chosen on the Hair Color chart |
| Greying | `Whiteness` (`WhiteAmount`) |
| Lightness | `Lightness` (`LightAmount`) |
| Ombre, regions, highlights | Only their melanin/redness values (`OmbreMelanin`/`OmbreRedness`, `RegionMelanin`/`RegionRedness`, `HighlightsMelanin`/`HighlightsRedness`) |

| Not allowed | Parameter |
| --- | --- |
| Dye colours | `DyeColor` (`HairDye`), `OmbreColor` (`OmbreHairDye`), `RegionsColor` (`RegionhairDye`), `HighlightsColor` (`HighlightsHairDye`): leave at their neutral/white defaults |

Eyebrows, eyelashes and facial hair follow the same rule as hair. For eyelashes this means
`Melanin`, `Redness` and `Lightness` only, with `DyeColor` left white.

### Eyes: changeable, natural eye colours

Eye colour is a player choice, limited to natural human eye colours (the same principle as skin
and hair).

| Allowed | MetaHuman iris parameter (eye material name) |
| --- | --- |
| Iris colour | `PrimaryColorU` / `PrimaryColorV` (`Iris Primary Color Hue` / value), set from the natural presets below |
| Two-tone irises (e.g. hazel, central heterochromia) | `SecondaryColorU` / `SecondaryColorV` from the same presets, `ColorBlend`, `ColorBlendSoftness`, `BlendMethod` |
| Iris structure | `IrisPattern`, `IrisRotation`, `ShadowDetails`, `LimbalRingSize`, `LimbalRingSoftness` |
| Left and right eye | Set independently (`EyeLeft` / `EyeRight`), but default to matching. On the fighter bodies the left eye is the `M_GrayTexture_Eyes` slot and the right `M_GrayTexture_Eyes_4` |

| Not allowed | Parameter |
| --- | --- |
| Free tints | `GlobalTint` (stays white), `LimbalRingColor` (stays black), sclera `bUseCustomTint` (stays off), cornea `LimbusColor` (stays white) |
| Oversaturation | `GlobalSaturation` above its default (2.0) |

Natural presets. Values are coordinates on MetaHuman's iris colour chart
(`/MetaHumanCharacter/Lookdev_UHM/Eye/Textures/T_iris_color_picker`, exported to
`Resources/Models/MetaHuman/T_iris_color_picker.png`). The chart itself only spans natural iris
colours: U runs blue-grey → green → hazel → brown, V runs dark → light. Chart swatches look muted
because the eye material applies `GlobalSaturation` (default 2.0) on top.

| Preset | Primary U, V | Chart swatch (sRGB) | Secondary U, V | Notes |
| --- | --- | --- | --- | --- |
| Dark brown | 0.82, 0.15 | `#392819` | — | Most common worldwide |
| Brown | 0.75, 0.45 | `#5B432B` | — | |
| Amber | 0.65, 0.75 | `#6C5639` | — | Golden brown |
| Hazel | 0.42, 0.60 | `#4F5344` | 0.72, 0.45 | Green outer, brown inner; `ColorBlend` 0.5 |
| Green | 0.40, 0.60 | `#4C5446` | — | |
| Blue | 0.15, 0.55 | `#454D5B` | — | |
| Grey | 0.08, 0.85 | `#606570` | — | |

Check each preset once in MetaHuman Creator's Eyes tool (the chart's V axis could be flipped in the
picker); adjust the table if a preset renders lighter or darker than its name.

### Belt and collar

- Belt: rank colours from GDD 5.3: white, yellow, green, blue and red for the gup ranks, black for
  dan ranks, and red-black for poom. The belt colour order for release is still open (GDD 18.1).
  The Career fighter wears its earned belt in the creator's preview and in its matches
  (`OpenStanceCreatedFighter::ApplyRank`): a gup rank's belt is `M_Belt_Rank`
  (`Tools/Unreal/make_belt_rank_material.py`, the cotton weave in the `BeltColour` parameter), a
  dan keeps the dobok's black `Belt_Black_Woven`. Premade fighters wear black belts.
- Collar: white for a gup (the jacket's cotton), black for a dan (the dobok's `Dobok_Collar`); the
  red-black poom collar is not made yet.

## Body types

Body shape comes from five MetaHuman body types (GDD 5.4.2), each with a set height and weight:

| Body type | Height, weight |
| --- | --- |
| Compact | 165 cm, 60 kg |
| Medium (the base fighter) | 175 cm, 68 kg |
| Stocky | 172 cm, 80 kg |
| Lean tall | 185 cm, 72 kg |
| Tall | 192 cm, 84 kg |

Body type is the one appearance choice that affects play: height sets reach, and the body type
shifts Career base ratings between attributes (GDD 5.4.2). Everything else on this page is
cosmetic and never changes attributes (GDD 5.6).

The dobok and gear are refit to each body so they follow the body instead of using separate
morph targets. The `BodyHeavy` / `BodyMuscular` / `BodySlim` shape keys on the original fighter
model are only for that model's previews.

## Where these rules are enforced

| Place | Enforcement |
| --- | --- |
| `Tools/Blender/preview_material.py` | `set_look(side="chung"\|"hong", ..., skin_tone="MST01".."MST10")`; no free team or skin colour |
| Unreal fighter gear material | `TeamSide` scalar only; Hong red is a constant |
| Fighter Creator (`OpenStanceCustomizeScreen`, `OpenStanceCreatedFighter`) | Skin: premade scanned skins only. Hair: pigment presets and greying only; no dye controls. Eyes: natural iris presets (each eye), no tint controls. Protector: preview toggle only. Belt: the earned rank only |
| Match setup | Assigns Chung/Hong per fighter |
