# Playing: settings, friends, saves and problems

[Back to the main page](../README.md)

## Settings

Three ways in:

- on the first screen, press **Square (PS5 Settings)**
- in the Special Ops menu, choose **PS5 Settings**
- in a match, pause and press **Triangle**

The first page leads to **Survival options**, **Graphics**, **Online** and **General**, and during a match to **Weapon stats**. The game remembers your choices.

Everything that changes how the game plays is off until you turn it on. **Restore defaults** brings a page back to that.

Rows in amber need a restart. When you leave the page, the game asks whether to restart now. Say yes and it closes and opens again by itself.

| Setting | What it does |
|---|---|
| Resolution | 720p (original), 1440p, 4K, or above 4K |
| Edge smoothing | Jagged edges of walls, wires and people: Original, 4x or 8x |
| Extra smoothing | Smooths what is left, a little softer |
| Sharpening | Crisper detail. High values add grain |
| Shadow detail | How finely shadows are drawn |
| Smooth shadow edges | Removes the dots along shadow edges |
| Texture filtering | Ground and walls seen at a slant |
| Textures | Original, or HD once [HD textures](#hd-textures) are made |
| HD textures | Makes them on your PS5, from your own disc |
| Aiming blur | Blurs what is out of focus |
| Play with friends | Off: nothing is sent over the internet |
| Button pictures | PlayStation or Xbox |
| FPS display | Shows the speed on the screen |
| Back up saves | Keeps a second copy of your save outside the app. On unless you turn it off |

**Survival options** count from the next match you start in the menus. With a friend, the host's choices count for both; health bars, teammate's money and gun stats are each player's own.

| Setting | What it does |
|---|---|
| Time between waves | 10 seconds to 3 minutes. 30 seconds as in the original. Both players can still press ready |
| Starting money | $0 to $50,000 |
| Money earned | 1x to 5x, for kills and finished waves |
| Time to revive | How long a downed player can be saved. Original: 2 minutes, and less each wave down to 30 seconds |
| Friendly fire | On as in the original, explosives only, or off |
| If one bleeds out | Original: the match ends. Or the other plays on, and who bled out is back with the next wave, with their guns or with the first ones. When both are down, the match ends |
| Health bars | Your health under your armor, and your teammate's health and armor at the left |
| Teammate's money | How much your teammate has |
| Black Ops 2 add-on | Shows **Not added** until you add your own Black Ops 2 disc. Then this row becomes **Ray Gun**. [How to add it](#black-ops-2-add-on) |
| Ray Gun | Only with the add-on. Puts the Ray Gun in the Survival shop, under Handguns |
| Armor tiers | Body armor of 550 ($5,500) and 1000 points ($12,000) beside the 250 |
| More perks | [Black Ops 2's perks](#more-perks-and-armor) in the airdrop shop |
| Perks held | How many perks each player can have: 1 as in the original, or more. Raise it to get the most from More perks. Once full, no more can be bought |
| Gun stats in the shop | How each gun compares, beside the list |
| Everything unlocked | Every Survival map and shop item from the start. Off: your own rank opens them, as in the original. Your real rank is kept either way |

**Weapon stats** shows the damage, fire rate, range and reload of the guns you carry.

With a friend, both of you need the same version and the same add-on. If something differs, the game says what it is.
If both players pause, the match stands still until one of you goes on.

## HD textures

Optional: skip this if you just want to play. Your PS5 can make sharper copies of the game's own textures, from your own disc. Nothing to download, and nothing is made unless you ask for it. They keep the look and the wear of the originals, only finer.

1. In **PS5 Settings**, **Graphics**, set **HD textures** to **Make them now**, leave the page and say yes.
2. The game closes and the PS5 makes them. It takes about 55 minutes for every Survival map, and about 8 GB of space.
3. Want to play? Hold Circle to stop. What is finished is kept and used, and **HD textures** in the same menu goes on from there. If the PS5 loses power or the app is closed, it goes on by itself the next time you open it.
4. Set **Textures** to **HD**. It stays off until you do, and you can switch back at any time.

They are kept in `/data/mw3/hd-textures`, outside the app, so an update or a new install finds them and does not make them again. Only you see them: your friend does not need them to play with you. Do not share them, they are made from your disc.

## More perks and armor

More perks adds Black Ops 2's perks to the airdrop shop, as the game's own are: buy one, and a package with it is dropped. Turn on **More perks** in **Survival options**, and raise **Perks held** to have more than one at a time.

| Perk | Price | What it does |
|---|---|---|
| Deadshot Daiquiri | $1,500 | Aiming goes to the head, and guns kick less |
| Double Tap | $2,000 | Fire a third faster, and each bullet does double damage |
| PhD Flopper | $2,000 | Your own blasts and falls do not hurt. Other blasts do half |
| Electric Cherry | $2,000 | Reloading shocks those near you |
| Tombstone Soda | $2,000 | Two players: bleed out, and you get up once with all you had |
| Who's Who | $2,000 | Go down, and get up as a double to revive your own body. Once |
| Stamin-Up | $2,000 | The game's Extreme Conditioning |
| Juggernog | $2,500 | Two and a half times the health, once your armor is gone |
| Speed Cola | $3,000 | The game's Sleight of Hand |
| Vulture Aid | $3,000 | Enemies you kill may drop ammo or money |
| Mule Kick | $4,000 | Carry a third gun |

These are made with the game's own parts. Nothing from Black Ops 2 is needed or included.

**If it feels slow**, set Resolution one step lower.

## Black Ops 2 add-on

For people who also own Black Ops 2 on Xbox 360. It adds that game's **Ray Gun** to Survival. You can do this at any time. Without it, nothing else changes.

1. Close the game. Copy your Black Ops 2 `.iso` to `/data/mw3/` on the PS5, or to a USB drive. It can lie next to the Modern Warfare 3 one.
2. Open MW3 Recomp. It finds the disc and makes the Ray Gun from it, before the game starts. A message says when it was added.
3. Open **PS5 Settings**, **Survival options**, and turn on **Ray Gun**. Say yes when the game asks to restart.
4. In Survival, buy it in the weapon shop under **Handguns** for $22,000.

**Good to know**

- The download has nothing from Black Ops 2. Your PS5 makes the Ray Gun from your disc, only for you. Do not share the file it makes, `raygun.pack`.
- After it was added you can delete the Black Ops 2 `.iso`. Keep the Modern Warfare 3 one.
- If you delete the app and install it again, add the disc once more.
- With a friend, both of you need the add-on and both need Ray Gun on.
- Any Xbox 360 edition should work: the app looks for the gun's parts wherever they are on your disc. Tried so far with the France and Canada disc. If yours does not work, a message says how many parts were not found and the game starts as usual. Please [report it](../../issues) with that message and the edition on your box.

## Play with a friend

Survival for two, directly between two consoles. No PSN, no account and no server of ours.

**Once:**

1. Both of you open the game, go to Special Ops and choose **Play with a friend**. You see your friend code there.
2. One of you chooses **Enter a friend's code** and types the other's. Leave both games open. It can take up to a minute until the name appears with **Online** beside it.

**Every time you want to play:**

1. Choose **Play with a friend**, pick the name and press **Cross**. The game opens a Survival lobby and invites them.
2. Your friend gets a **Game Invite** box and presses **Cross** to accept.
3. When both names are in the lobby, whoever sent the invite chooses **Start Op**. **Change Op** picks another map.

If your friend already has a game open, Cross joins it. **Square** removes a friend.

**What the words beside a name mean:**

| It says | What to do |
|---|---|
| Looking for them... | Ask them to open the game and leave it on. Give it a minute. |
| No answer yet | Check that their game is open and the code is right. Then type each other's codes. |
| Connecting... | Found. Wait a few seconds. |
| Can't connect yet | Keep both games open and type each other's codes. If it stays, turn on UPnP in the router, then open the game again. A few internet providers do not allow direct connections at all. |
| Not playing | They closed the game. They connect by themselves next time. |
| Has an older / newer version | Both of you need the same version. |

A code has 16 letters and digits. Before 0.7.2 some had 20: those still work, and updating gives you a short one.

**What is sent where.** You and your friend connect to each other directly, so you can see each other's internet address. Only give your code to people you know. The game asks your router to open one port while it runs. To find each other through strict routers, the game also uses BitTorrent's public address book (its DHT): it writes your internet address there under a number made from your code. Nobody can tell from it what it is for without having the code. No files are shared and nothing is downloaded. **Friend finder** in PS5 Settings turns this off, and **Play with friends** turns off everything online.

## Updating and saves

Close the game, then copy the new `PPSA99134` folder over the old one. **Do not delete the old folder first.** These stay on the PS5 and are yours:

| In `/data/homebrew/PPSA99134` | What it is |
|---|---|
| `user` | **Your saves and friends.** Copy it somewhere safe now and then |
| `graphics.txt` | Your settings |
| `disc` | A small copy from your disc, and where your `.iso` is |
| `shaders` | Effects your PS5 has already made ready |
| `game_code.so` | The game's program, built by your PS5 |

**Save backup.** A few seconds after each save, the app copies it to `/data/mw3/save-backup-PPSA99134`. If you delete the app and install it again, your save comes back at the next start. This starts with version 0.7: a save deleted before that is not in the backup.

After an update the setup may run once more by itself.

## Problems

| What you see | What to do |
|---|---|
| "That is not the version of the game this app needs" | Your disc is another release. Only the Xbox 360 one from the USA or Europe works |
| "Your disc is needed" does not go away | Check that the file ends in `.iso`, is fully copied, and is in `/data/mw3/` |
| It asks for your disc again | The `.iso` was moved or deleted. Put it back in `/data/mw3/`. The game is not built again |
| The setup stops with another message | Open it again. If it stops at the same place, send `setup.txt` (see below) |
| Short stutters at first | Effects are made ready the first time they are seen. It gets smoother as you play |

**Reporting a problem:** say which PS5 (base, Slim or Pro), your firmware, where you were in the game, and what happened. Logs are in `/data/homebrew/PPSA99134`:
`setup.txt`, `log.txt`, `errors.txt` and `output.txt`. **Never attach game files, `game_code.so`, or anything else made from your disc.** The logs can hold internet addresses
if you played with a friend: take them out first.
