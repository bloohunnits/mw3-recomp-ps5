# What was tested

[Back to the main page](../README.md)

**On a PS5:** one base PS5, firmware 14.42, disc from the USA/Europe.

- **Survival, map Dome, before 0.3 (2026-12-30):** 60 FPS in 52-second scripted runs, with 2 to 6 repeated frames each. The world was drawn at 3072x1800.
- **Version 0.3 (2026-12-31):** updated over the version before it, main menu at 60 FPS. Its online menus and its speed and delay work were not measured in a match.
- **Version 0.4 (2026-12-31):** first setup from the disc in 108 seconds, then scripted Survival matches on Resistance, drawn at 4096x2400. 60 FPS. The first match had one pause of 0.7 seconds while a new effect was made; it did not come back in the next match. Updated over 0.3 with the saves unchanged.

**On a computer (2026-12-31):**

- New in 0.4: the setup screens with the film and pictures of a real disc, the PlayStation buttons in menus, pause and friends pages, and the settings page.
- New in 0.5: PS5 Settings in both menus, also after a match, and the shorter friend code typed on one copy to reach the other. Friends from before stayed connected.
- New in 0.6: two copies met with one code typed and a useless address in it, through a stand-in for the public address book. One press opened the lobby and invited; codes typed both ways show one friend.
- Two copies on one Mac: friend codes, invites, Find Match, a match together, down and revive, results, Play Again, and one player leaving.
- The setup's own converter: every file the same as the version the port was made with. The setup's own compiler: every piece of the game compiled.
- A whole build with `build.sh`. The public sources and the finished PS5 toolchain came from copies on the same computer, so downloading and building those was not part of the test.

**Not tested:** the 0.5 and 0.6 changes on a PS5, two consoles in two homes, PS5 Pro, other firmware versions, long sessions, the campaign and Missions mode. Regular multiplayer is not part of this.
