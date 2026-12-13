# Flight Freedom

Lifts the mount restrictions in Crimson Desert 2.07.01 (exe 1.0.0.4014):
the 1350 flying ceiling, the region rule that dismounts you at altitude and
keeps mounts out of listed regions, the "Cannot summon in this area." refusal
inside the Abyss, the rule that throws you off when you fly low over a
town, Blackstar flying away on his own about 30 seconds after he lands, and
his hour-long summon cooldown.

New in 1.1.26. It runs on the Epic Games version, whose exe has the patched code
at other addresses than Steam's. A patch that is at none of its known addresses
is now found by searching the game for the code around it. keykey13 played it on
Epic and confirmed it works. The log also names the exe version.

New in 1.1.25. Game 2.07.01 moved all six byte patches, and 1.1.24 refuses
every one of them on it. 1.1.25 has the 4014 addresses and keeps the older ones
as fallbacks. It is not tested in play. If you play it on 4014, please say how it went, working or not.

New in 1.1.24. Game 2.07.00 moved every byte patch. 1.1.24 has the 3999
addresses, keeps the 3850 and 3840 ones as fallbacks, and was played on 3999.

New in 1.1.23. The 30 November hotfix moved the `NoFlyZones` and
`TownFlight` patch sites, and 1.1.22 refused both on exe 1.0.0.3850. 1.1.23
has the new addresses and still runs on 2.06.00, exe 1.0.0.3840. It is not
tested in play. On 2.05.01, exe 1.0.0.3732, use 1.1.21.

## Install

1. Install an ASI loader in `bin64` next to `CrimsonDesert.exe`. Ultimate ASI
   Loader as `winmm.dll` is what this was built against.
2. Copy `FlightFreedom.asi` into `bin64`.
3. Play. The plugin writes `FlightFreedom.log` next to itself with a line for
   each thing it changed and what it read back.

The archive carries no ini. The first time the game starts with no
`FlightFreedom.ini` beside the plugin, the plugin writes the documented one
there. An ini that already exists is never touched.

If another mod already owns `winmm.dll`, give the loader a name nothing else
has claimed. `xinput1_4.dll`, `wininet.dll`, `winhttp.dll` and `d3d12.dll` are
imported by the exe directly. `version.dll` works too: the exe does not import
it, but `sentry.dll` does, and the exe loads `sentry.dll` on every launch.
`FlightFreedom.log` appearing is the test. No log means nothing loaded the
plugin.

The game's crash handler loads the plugin as well. That copy writes
`FlightFreedom.other.log` saying it is not the game, and changes nothing.

To uninstall, delete the FlightFreedom files from `bin64`. Nothing is written
to the game's own files or saves.

## Settings

All in `FlightFreedom.ini`, section `[settings]`.

| Setting | Default | What it does |
|---|---|---|
| `Ceiling` | `-1` | The flying ceiling. `0` leaves the game's 1350, `-1` removes it, a number sets it. |
| `NoFlyZones` | `1` | The region block list answers "not blocked" everywhere. No altitude dismount, no refused ride into a listed region. |
| `AbyssSummon` | `1` | The summon validator never refuses for the region. Redundant with `NoFlyZones=1`, kept so Abyss summons work with `NoFlyZones=0`. |
| `PlatformSummon` | `0` | Does nothing on 2.04.00, see below. Kept so an older ini still reads. |
| `BlockedSummon` | `1` | The summon validator never refuses for something solid close around you. That check is what says "You cannot do that here." on the Abyss Nexus, to every mount. |
| `RoofSummon` | `1` | The summon validator never refuses for a ceiling over you or a roof under you. For the Wyvern that refusal says "Cannot summon in this location." |
| `TownFlight` | `1` | Flying low over a town off the road never dismounts you. |
| `HideMapNoFly` | `0` | `1` stops the world map painting towns red while you ride Blackstar or a war machine. It changes only what the map draws. The map uses one overlay for Blackstar and the war machines, so they lose the red together. |
| `BlackstarStays` | `1` | Blackstar stays where you get off it instead of flying away about 30 seconds later. `0` keeps the game's behaviour. |
| `BlackstarCooldown` | `0` | Blackstar's summon cooldown in seconds, an hour in the game's table. `0` removes it, a cooldown already running included. `-1` leaves the table alone. Any other number is that many seconds; only `0` has been played. |
| `SkystreakerCooldown` | `-1` | Skystreaker's summon cooldown in seconds, 9000 in the game's table. `-1` leaves the table alone. `0` removes it, a cooldown already running included. Any other number is that many seconds. Cloudcart and Cloudcruiser keep theirs. |
| `Probe` | `0` | Research mode. Hooks every mount condition, reads `[sites]`, `[patch]` and `[watch]`, and makes the log large. |

`AboveCeiling` and `SummonAnywhere` are research overrides and only apply
with `Probe=1`. Do not use `SummonAnywhere` as a fix: with a mount already
out it forces that mount's ground check to yes and you get "Cannot summon
mount while it's on the ground".

## How it works

The ceiling is a float in the loaded `vehicleinfo` table, 1350 on Blackstar
and the Wyvern and none on every other mount. The plugin resolves the table
by name at startup, finds the field through the game's own table loader,
writes the new value over both rows that hold the game's 1350, higher or
lower, and over any other row with a ceiling below it, then reads it back.
A data mod that edits the Wyvern's or Blackstar's `vehicleinfo` row changes
the value but cannot move the field, so those mounts are still raised. A row a data mod already set above your `Ceiling` is left alone.

Blackstar leaves because his AI starts a takeoff action about 30 seconds
after he lands. Every action an AI starts goes through one function in the
game, and `BlackstarStays` hooks it and refuses that action by its id. His AI
asks again every 30 seconds and is refused each time. Every other action, on
Blackstar or on anyone else, goes through untouched. The function is found by
its own bytes, and if the one place that calls it points somewhere else,
nothing is hooked and the log says so.

1.1.5 tried this by changing Blackstar's spawn duration in `characterinfo`,
and it did nothing. With the value at 0 and again at 9,999,999 he left all the
same. Before that came `LandedTimeout`, which wrote the `vehicleinfo` float
the game's own loader names `_checkDistanceToGround`. Both are retired, and an
old number in `BlackstarStays` is read as on.

Blackstar's summon cooldown is `_callMercenaryCoolTime` in `characterinfo`,
3600 seconds on his row and 300 on the Wyvern's. `BlackstarCooldown` finds the
field through the game's own table loader, which a data mod editing
`characterinfo.pabgb` can change the values under but cannot move, and writes
Blackstar's row only. The radial menu shows a cooldown from that value, so it
shows him ready at once. The check that actually refuses the summon works from
an end time the game stores when a cooldown starts, so a cooldown already
running stays in force after the table changes. With `BlackstarCooldown=0` the
plugin also hooks that check, and when it refuses Blackstar for a cooldown the
summon goes through. Any other mount, and any other refusal, gets the game's
own answer. The check is found by its own bytes, and the record it looks up
carries the mount's `characterinfo` row, which is how Blackstar is told apart.
`SkystreakerCooldown` does the same for `Riding_Balloon_Summoner_3`, the
third balloon, whose row holds 9000 in that field.

Everything else is one routine. Each region in `regioninfo` carries a list
of mount categories it blocks, and a routine asks whether the region you are
in, or any parent of it, lists your mount's category. It has two callers:
the condition that dismounts a flyer entering such a region, which is what
happens at roughly 1550 up, and the summon validator, which is what refuses
inside the Abyss. `NoFlyZones` makes that routine answer "not blocked" with
a three-byte patch. `AbyssSummon` is a one-byte patch on the validator's
own branch.

Up to 2.03.02 the validator also looked at whatever you were standing on and
refused with "Cannot summon here." when its `gimmickinfo` row carried one
flag. That is what stopped a summon on a Nexus teleport circle, and
`PlatformSummon` jumped past it. On 2.04.00 the check is gone, and with it
anything for the setting to patch.

After the region rule the validator checks the space around you. It asks the
physics scene what overlaps a small box at your feet, and when something
solid is there it refuses with "You cannot do that here." The Abyss Nexus
trips it for every mount, the Wyvern included. `BlockedSummon` turns the
branch after that check into a jump past the refusal.

Some mounts get one more test. The validator looks straight up from
where you stand and refuses when something is overhead, then asks whether
you are on a roof, and it tries eight spots around you before it gives up.
For the Wyvern the screen says "Cannot summon in this location." whatever
the reason was. `RoofSummon` jumps past that test.

The plugin also hooks that test to write to the log, and never changes its
answer. Each summon adds a `[roof]` line to `FlightFreedom.log`. It says the
spot passed, or names the refusal, something overhead or you standing on a
roof, and says that `RoofSummon` let the summon through. With `RoofSummon=0`
the eight retries are logged too, at most one line per kind every 500 ms. If
you still get "Cannot summon in this location.", the `[roof]` lines show
whether this test was the reason.

Towns are a separate rule, and a narrower one. The condition reads "in town
and not above a road within 20", so riding through on the road is fine and
flying low across the rooftops is not. `TownFlight` makes the road half
always answer yes. That road check is used by exactly one condition row in
the game, so nothing else changes. The in-town test is left alone, because 23
other rows use it for bounty escalation and trade pricing.

Every patch checks the original bytes before writing. On a game build it has no
address for, it searches the game for the code around its site and writes only
if that code is there exactly once. If it isn't, the patch refuses and says so
in the log.
The hooks and patches are restored when the plugin unloads.

## Known limits

- Built for 2.07.01 (exe 1.0.0.4014), and runs on 2.07.00 (exe 1.0.0.3999),
  2.06.01 (exe 1.0.0.3850) and 2.06.00 (exe 1.0.0.3840) too. Those are Steam
  exes. The Epic Games version works from 1.1.26. On 2.05.01
  (exe 1.0.0.3732) use 1.1.21. A patch can
  refuse on a different build, and the log names each one that did.
  The ceiling is found by name and not by address, so it usually keeps
  working after an update that stops the patches. 2.05.00 was the exception.
  The game changed how it stores its data tables, so 1.1.17 found neither
  `vehicleinfo` nor `characterinfo` there and left the ceiling and
  Blackstar's cooldown as the game had them. 1.1.18 reads the new layout.
- A `BlackstarCooldown` other than `0` or `-1` has not been played. It is
  meant to set the length of a cooldown that starts afterwards, and whether
  the game reads the table at that moment has not been measured.
- `NoFlyZones=1` removes every region's mount block, not only the Abyss and
  the altitude zones. Towns were never on the list on this build, so nothing
  changes there.
- A mount you leave inside the Abyss stays there. Call it from the air or
  ride it out; a grounded mount that cannot path to you is not recalled by
  the game.

## Building

MSVC Build Tools 2022 with its bundled CMake and Ninja. Run `build.bat` from
the `mod` folder by full path; it stages `dist\FlightFreedom.asi` and the
ini. `build\SitesTest.exe` exercises the hook facility used in research
mode; run it after changing anything under `src\game`.
