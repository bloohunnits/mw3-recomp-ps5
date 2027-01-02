# What was tested

[Back to the main page](../README.md)

**On a PS5:** one base PS5, firmware 14.42, disc from the USA/Europe.

- **Survival, map Dome, before 0.3 (2026-12-30):** 60 FPS in 52-second scripted runs, with 2 to 6 repeated frames each. The world was drawn at 3072x1800.
- **Version 0.3 (2026-12-31):** updated over the version before it, main menu at 60 FPS. Its online menus and its speed and delay work were not measured in a match.
- **Version 0.4 (2026-12-31):** first setup from the disc in 108 seconds, then scripted Survival matches on Resistance, drawn at 4096x2400. 60 FPS. The first match had one pause of 0.7 seconds while a new effect was made; it did not come back in the next match. Updated over 0.3 with the saves unchanged.

- **The 0.7 program, in a separate test app (2026-12-31):** scripted Survival runs on Dome at 4096x2400, steady 60 FPS. Deleting the test app's save and starting again brought it back from the backup. The pause menu shows PS5 Settings.
- **The finished 0.7 download, in a separate test app (2026-12-31):** setup in 110 seconds, then the Black Ops 2 add-on made from an image with the needed files of a France and Canada disc, and a short run on Dome with the Ray Gun on, drawn at 1440p: steady 60 FPS after the map had loaded. PS5 Settings opened.

- **The 0.7.3 program, in a separate test app (2027-01-01):** a one-minute scripted Survival match with the Ray Gun and four perks: 60 FPS in play. Not tried there: the restart from the settings page, and two players. The released 0.7.3 has three later fixes (the Ray Gun's smoke, the body in Who's Who, a lost connection at the start of a match) that were tried on a Mac only.
- **The 0.7.4 program, in a separate test app (2027-01-01):** HD textures made from the disc for every Survival map (8.2 GB), also after closing the app in the middle: it went on by itself. The whole set takes about 55 minutes; the PS5 slows the graphics chip after about 16 of them. A one-minute scripted match on Dome at 4096x2400 with all of them made: 60 FPS. Not tried there: holding Circle to stop, and starting it from the menu.
- **The 0.7.5 program, in a separate test app (2027-01-02):** one-minute scripted Survival matches alone on Dome: steady 60 FPS, the Ray Gun's picture and the bars in the shop, the health bar, a wave finished. Not tried there: two players, and the save waiting for the end of a wave.

**On a computer (2026-12-31):**

- New in 0.4: the setup screens with the film and pictures of a real disc, the PlayStation buttons in menus, pause and friends pages, and the settings page.
- New in 0.5: PS5 Settings in both menus, also after a match, and the shorter friend code typed on one copy to reach the other. Friends from before stayed connected.
- New in 0.6: two copies met with one code typed and a useless address in it, through a stand-in for the public address book. One press opened the lobby and invited; codes typed both ways show one friend.
- Two copies on one Mac: friend codes, invites, Find Match, a match together, down and revive, results, Play Again, and one player leaving.
- The setup's own converter: every file the same as the version the port was made with. The setup's own compiler: every piece of the game compiled.
- A whole build with `build.sh`. The public sources and the finished PS5 toolchain came from copies on the same computer, so downloading and building those was not part of the test.

- New in 0.7: the Black Ops 2 add-on, made from a France and Canada disc, with the settings page before and after.
- New in 0.7.5, on a Mac with two copies playing together: one player bleeding out, watching, and back with the next wave; both down ending the match; health bars and the teammate's money on both screens; the save waiting for the end of a wave; and a match with every setting at its default, which plays as the original.
- New in 0.7.4, on a Mac: 603 textures spread over every map, made by the same code: each one the right size, and as close to the network's own result as 0.2 of 255 on average. The settings page before, during and after. The perk icons, shops and effects.
- New in 0.7.3, on a Mac: each perk, the armor tiers, the perk limit, the Survival options, the warning when two players' settings differ, and both pausing. Two copies played together on one Mac for this.
- New in 0.7.2: every friend code has 16 letters. Tried with two copies on a Mac: old long codes are replaced at the start, and a code typed for a game on another port connects. The Special Ops menu scrolls to Play with a friend from both sides. Not yet run on a PS5.
- New in 0.7.1: the add-on finds the gun's parts wherever they are on a disc. Tried with the France and Canada disc and with 12 copies of its level files whose contents had been moved and renumbered, as in another edition: the same gun every time.

**Not tested:** a real disc of another Black Ops 2 edition, updating from 0.6 to 0.7 on a PS5, playing with a friend on PS5 since 0.5, two consoles in two homes, PS5 Pro, other firmware versions, long sessions, the campaign and Missions mode. Regular multiplayer is not part of this.
