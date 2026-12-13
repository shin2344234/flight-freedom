# Flight Freedom

Removes the flying ceiling and the no-fly zones in Crimson Desert 2.07.01, lets
a mount be summoned inside the Abyss, stops towns throwing you off in the air,
keeps Blackstar where you leave him, and takes away his hour-long summon
cooldown.

Blackstar and the Wyvern stop climbing at 1350, and a little over 1500 the game
takes the mount away from you. Mounts cannot be called on the floor of the
Abyss. Flying low across a town off the road dismounts you. Blackstar flies off
on his own about 30 seconds after he lands, and there is an hour's cooldown
before he can be called again. Each of those is a value, a branch
or a single call that the plugin changes in memory at startup, with no game
file touched and nothing written to a save.

[Plugin manual](mod/README.md)

Built for game 2.07.01, exe 1.0.0.4014, and it still runs on 2.07.00, 2.06.01
and 2.06.00, exes 1.0.0.3999, 1.0.0.3850 and 1.0.0.3840. Those are the Steam
exes. The Epic Games version has its own, and 1.1.26 runs on it too. On 2.05.01, exe 1.0.0.3732, use 1.1.21, the
last build made for it.

New in 1.1.26. The Epic Games exe has the patched code at other addresses than
Steam's, so 1.1.25 refused its patches there. When a patch is at none of its
known addresses, 1.1.26 searches the game for the code around it and writes only
if that code is there exactly once. keykey13 reported it, played the test build
on Epic and confirmed it works. The log also names the exe version now.

New in 1.1.25. Game 2.07.01 moved the code behind all six byte patches, and
1.1.24 refuses every one of them on it. 1.1.25 has the 4014 addresses and keeps
the older ones as fallbacks. It is checked against the 4014 exe and not tested
in play. If you play it on 4014, please say how it went, working or not.

New in 1.1.24. Game 2.07.00 moved every byte patch, and one jump's
displacement changed from +0x20F to +0x20B, so the pattern leaves it to the
game. 1.1.24 has the 3999 addresses and keeps the 3850 and 3840 ones as
fallbacks. Played on 3999 by the author.

New in 1.1.23. The 30 November hotfix moved two of the patch sites,
`NoFlyZones` and `TownFlight`, by 0x110 bytes, and 1.1.22 refused both on the
new exe. 1.1.23 has the new addresses and keeps the 3840 ones as a fallback.
It is not tested in play. Please report anything that looks wrong.

## What it changes

- **The ceiling.** `vehicleinfo` holds a maximum height per mount: 1350 on
  Blackstar and the Wyvern, none on the other 32. The plugin resolves the table
  by name at startup, finds the field through the game's own table loader,
  writes your setting over every row that has a ceiling and logs what it read
  back. A data mod that changes the Wyvern's or Blackstar's row in
  `vehicleinfo` still gets its ceiling raised.
- **No-fly zones.** Every region carries a list of mount categories it turns
  away. One routine answers whether the region you stand in, or any region
  containing it, lists your mount. That answer is what dismounts a flyer high up
  and what refuses a ride into a listed region. Three bytes make it answer
  "not blocked".
- **Summoning in the Abyss.** The summon validator asks that same routine and
  refuses with "Cannot summon in this area." One byte makes it skip that
  refusal, so summoning works underground even with the zones kept.
- **Summoning under a roof.** The summon validator also looks straight up from
  you and asks whether you are standing on a roof, and for the Wyvern a refusal
  there reads "Cannot summon in this location." One jump makes it skip that
  refusal. The plugin hooks the test as well, only to log it: each summon
  writes a `[roof]` line to `FlightFreedom.log` saying the spot passed, or
  naming the refusal and saying `RoofSummon` let the summon through. If you
  still get that message, those lines show whether this test was the reason.
- **Flying over towns.** A separate rule, "in town and not above a road within
  20", dismounts you for flying low across a town off the road. Three bytes
  make the road half always answer yes. It reaches one condition row in the
  game; the in-town test is left alone, since 23 other rows use it for bounty
  escalation and trade pricing.
- **Blackstar staying put.** About 30 seconds after Blackstar lands, his AI
  starts a takeoff action and he flies away. Every action an AI starts goes
  through one function in the game. The plugin hooks it and refuses that one
  action by its id, and lets everything else through. He stays where you left
  him, you can still ride him, and summoning him from more than 30 m away
  works as before.
- **Blackstar's summon cooldown.** `characterinfo` gives Blackstar a summon
  cooldown of 3600 seconds, an hour. The plugin finds that field through the
  game's own table loader and writes 0 over his row alone. A cooldown that is
  already running keeps the end time the game stored when it began, so the
  plugin also hooks the one check that refuses a summon for a cooldown and
  lets Blackstar through it. Every other mount, and every other reason for a
  refusal, gets the game's answer.
- **Skystreaker's summon cooldown.** The third balloon carries 9000 seconds in
  the same field. `SkystreakerCooldown`, off by default, writes its row the
  same way and lets it through the same check. Cloudcart and Cloudcruiser keep
  theirs.
- **The red areas on the world map.** While you ride Blackstar or a war
  machine, the map paints towns red, as places you cannot fly over. The map
  control fills those areas from the town region masks only while you ride
  one of those mounts and writes zeros otherwise. `HideMapNoFly`, off by
  default, turns the one branch that picks between them into a jump, so the
  zeros always go in. Only the picture changes. Requested by Sollaen.

Every patch checks the bytes it is about to change and the code around them.
On a game build it has no address for, it searches the game for that code and
writes only if the code is there exactly once. If it isn't, the patch refuses
and says so in the log. All are restored when the plugin unloads.

## Installing

Ultimate ASI Loader (`winmm.dll`) must be in the game's `bin64` folder. With the
game closed, copy `FlightFreedom.asi` in beside it. The first launch writes
`FlightFreedom.ini` next to it with every setting documented. Uninstall by
deleting the FlightFreedom files.

If another mod already owns `winmm.dll`, rename Ultimate ASI Loader to another
name the game loads. `xinput1_4.dll`, `wininet.dll`, `winhttp.dll` and
`d3d12.dll` are imported by `CrimsonDesert.exe` itself. `version.dll` works too,
one step further out: the exe does not import it, but `sentry.dll` does, and the
exe imports `sentry.dll` statically on every launch. Until 15 September 2026
this file said version.dll could never load, which was wrong. The exe's own
import table was read and its dependencies' were not.

`FlightFreedom.log` appearing in `bin64` is the test, and no log means nothing
loaded the plugin at all.

Definitive Mod Manager users can import the DMM archive instead. It holds the
plugin with its licence and third-party notices, and DMM registers only the
plugin. Every default is compiled in, so it is complete without the ini. When the plugin starts and finds no
`FlightFreedom.ini` beside it, it writes the documented one out, so a DMM
install still ends up with a file to edit. An ini that is already there is left
alone.

## Settings

`FlightFreedom.ini`, section `[settings]`. The file is optional: each default
below is also the plugin's own.

| Setting | Default | Effect |
|---|---|---|
| `Ceiling` | `-1` | `-1` no ceiling, `0` the game's 1350, or a height of your own. |
| `NoFlyZones` | `1` | `1` means no region blocks any mount. |
| `AbyssSummon` | `1` | `1` means the summon check never refuses for the region. |
| `PlatformSummon` | `0` | Does nothing on 2.04.00. The game no longer refuses a summon for what you are standing on, so there is nothing left to patch. The setting stays so an older ini still reads. |
| `BlockedSummon` | `1` | `1` means the summon check never refuses for something solid close around you, which is what says "You cannot do that here." on the Abyss Nexus, to the Wyvern as well. |
| `RoofSummon` | `1` | `1` means the summon check never refuses because there is a ceiling over you or you're on a roof. For the Wyvern that refusal says "Cannot summon in this location." |
| `TownFlight` | `1` | `1` means flying low over a town off the road never dismounts you. |
| `HideMapNoFly` | `0` | `1` stops the world map painting towns red while you ride Blackstar or a war machine. It changes only what the map draws. The map uses one overlay for Blackstar and the war machines, so they lose the red together. |
| `BlackstarStays` | `1` | Blackstar stays where you get off it instead of flying away about 30 seconds later. `0` keeps the game's behaviour. In 1.1.5 this changed his spawn duration, which did nothing, and an old number left here is read as `1`. `LandedTimeout` is retired and ignored. |
| `BlackstarCooldown` | `0` | Blackstar's summon cooldown in seconds. `0` removes it, a cooldown already running included. `-1` leaves the table alone, so the game's 3600 or another mod's value stands. Any other number is that many seconds; only `0` has been played. |
| `SkystreakerCooldown` | `-1` | Skystreaker's summon cooldown in seconds, 9000 in the game's table. `-1` leaves the table alone. `0` removes it, a cooldown already running included. Any other number is that many seconds. Only Skystreaker's row is written, so the other two balloons keep theirs. Requested by Andjelo. |
| `Probe` | `0` | Research mode. Hooks every mount-related check and reads the `[sites]`, `[patch]` and `[watch]` sections. The log becomes large. |

`AboveCeiling` and `SummonAnywhere` are research overrides that apply only with
`Probe=1`. `SummonAnywhere` is not a fix: with a mount already out it forces
that mount's ground check to yes, which produces "Cannot summon mount while
it's on the ground".

## Research mode

`Probe=1` turns the plugin back into the instrument that found the three patches.
A `[sites]` entry hooks any address in the game named by RVA and logs, per call,
the caller, six arguments with class names or text where a pointer resolves to
one, four xmm registers, the return value, a read-back through an out-pointer, a
dump of the returned object, and a stack walk taken from the caller's context
through the game's own unwind tables. `ret=`, `skip=` and `a1=` to `a4=` change
a return value, skip the function or replace an argument, each gated by
`after=N` so the first call is recorded untouched and the next one tests the
change. `[patch]` writes bytes and `[watch]` reports a value whenever it moves.

`mod/tests/sites_test.cpp` exercises all of it against functions inside the test
binary, including one built at runtime with a `call rel32` in its prologue so
the trampoline's relocation is covered.

## Antivirus

The plugin has never been flagged, and until 1.1.19 neither had an archive.
For 1.1.0 the plugin scored 0 of 66 on
VirusTotal, the DMM archive 0 of 66 and the full archive 0 of 68. All three
1.1.1 files scored 0 of 68. For 1.1.2 the plugin scored 0 of 70, the DMM
archive 0 of 67 and the full archive 0 of 68. For 1.1.3 the plugin scored 0 of
70 and both archives 0 of 68. For 1.1.4 and again for 1.1.5 the plugin scored 0
of 70, the DMM archive 0 of 68 and the full archive 0 of 67. For 1.1.6 the
plugin scored 0 of 71, the DMM archive 0 of 67 and the full archive 0 of 68.
For 1.1.7 the plugin scored 0 of 71, the DMM archive 0 of 68 and the full
archive 0 of 66. For 1.1.8 the plugin scored 0 of 71, the DMM archive 0 of 54
and the full archive 0 of 68. For 1.1.9 the plugin scored 0 of 71 again and
both archives 0 of 68, and 1.1.10 matched that on all three. For 1.1.11 the
plugin scored 0 of 71, the DMM archive 0 of 64 and the full archive 0 of 65.
For 1.1.12 the plugin scored 0 of 70 and both archives 0 of 68. 1.1.13 got
0 of 71 on the plugin, 0 of 67 on the DMM archive and 0 of 68 on the full one,
and 1.1.14 matched it on all three. 1.1.15 scored 0 of 70 on the plugin
and 0 of 68 on both archives, and 1.1.16 got 0 of 70 on the plugin and 0 of
67 on both. 1.1.17, built for the 6 November patch, scored 0 of 71 on the
plugin, 0 of 67 on the DMM archive and 0 of 68 on the full one. 1.1.18, for
the 13 November update, got 0 of 70 on the plugin and 0 of 68 on both
archives. 1.1.19 got 0 of 71 on the plugin, 0 of 68 on the full archive and
1 of 67 on the DMM archive, where Microsoft answered
Trojan:Script/Wacatac.C!ml. The !ml is Microsoft's mark for a verdict a model
reached from the shape of the file, and Microsoft passed the same plugin on
its own and inside the full archive. 1.1.20 is clean on all three files again, 0 of 71 on the
plugin, 0 of 67 on the DMM archive and 0 of 67 on the full one. 1.1.21 is
clean as well, 0 of 62 on the plugin, 0 of 67 on the DMM archive and 0 of 66
on the full one. 1.1.22 got 0 of 68 on the plugin and 0 of 66 on both
archives. 1.1.23, for the 30 November hotfix, got 0 of 66 on the plugin and
0 of 67 on both archives. 1.1.24, for 2.07.00, got 0 of 69 on the plugin, 0 of 66
on the DMM archive and 0 of 67 on the full one. 1.1.25, for 2.07.01, got 0 of
69 on the plugin and 0 of 67 on both archives, and 1.1.26 matched it on all
three. Twenty-seven releases is still a short history, so the figures stay here one release at a time instead of
collapsing into a single score. 1.1.26 reports:
[the plugin](https://www.virustotal.com/gui/file/d41c61a79ae89666bebb0b90e83f4227288feed1b51958541fc6bc75663a982a),
[the DMM archive](https://www.virustotal.com/gui/file/75ad54792d39be053dc7c6b1736a7d33589d773bd8fde5685297a675cd43780b) and
[the full archive](https://www.virustotal.com/gui/file/d32f4164bf66a0118aca4a5fe6117b049bc628e5d399d6ae275ced43e5135ec7).

A scanner may object anyway, and the reason is the shape of the file. It is a
DLL that a loader puts inside the game, and once there it rewrites instructions
in memory and searches the game's code for byte patterns. A trainer does the
same things, so a model trained on trainers answers trainer, and a release a
day old has no install history to argue back with.

What it does not do is reach the network. Its entire import list is `kernel32`,
it reads and writes no registry key, and beside itself it touches only
`FlightFreedom.ini`, `FlightFreedom.log` and the rotated copies. Every line is
in this repository and `build.bat` will produce the file for you.

The plugin is code signed: right-click `FlightFreedom.asi`, Properties, Digital
Signatures shows Seth Walker, issued through Microsoft's identity-verified
signing service and timestamped. A signature carries reputation from one
release to the next, where a false-positive report clears one file only.

If Defender or your browser quarantines the download, restore it and exclude
the game's `bin64` folder, or build from source and use your own binary.
SHA-256 for 1.1.26:

    75ad54792d39be053dc7c6b1736a7d33589d773bd8fde5685297a675cd43780b  FlightFreedom-1.1.26-DMM.zip
    d32f4164bf66a0118aca4a5fe6117b049bc628e5d399d6ae275ced43e5135ec7  FlightFreedom-1.1.26.zip
    d41c61a79ae89666bebb0b90e83f4227288feed1b51958541fc6bc75663a982a  FlightFreedom.asi

## Building

MSVC Build Tools 2022 with the CMake and Ninja they bundle. Run `mod\build.bat`
by full path; it stages `mod\dist`. Then `mod\scripts\sign.ps1` to sign and
`mod\scripts\package.ps1` to build both archives and print their checksums, in
that order, since the checksums are of the signed file.

`mod\build\SitesTest.exe` should pass after any change under `mod\src\game`,
and `package.ps1` refuses to build the archives until it does.

## Licence

MIT, see [LICENSE](LICENSE). Third party notices are in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Discord and Patreon

Discord: [Shin234's Mods 'n Stuff](https://discord.gg/AZ2ztQYy74), for questions and for watching what is in progress. Bugs are still best filed as issues on this repo so they get tracked.

Patreon: [patreon.com/cw/Shin234](https://www.patreon.com/cw/Shin234), with the posts at [patreon.com/cw/Shin234/posts](https://www.patreon.com/cw/Shin234/posts) since the new page layout buries them. Everything published stays free, and nothing is held back for it.

