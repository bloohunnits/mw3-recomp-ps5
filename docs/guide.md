# Playing: settings, friends, saves and problems

[Back to the main page](../README.md)

## Settings

Three ways in:

- on the first screen, press **Square (PS5 Settings)**
- in the Special Ops menu, choose **PS5 Settings**
- in a match, pause and press **Triangle**

Rows in amber take effect the next time you open the game. The game remembers your choices.

| Setting | What it does |
|---|---|
| Resolution | 720p (original), 1440p, 4K, or above 4K |
| Edge smoothing | Jagged edges of walls, wires and people: Original, 4x or 8x |
| Extra smoothing | Smooths what is left, a little softer |
| Sharpening | Crisper detail. High values add grain |
| Shadow detail | How finely shadows are drawn |
| Smooth shadow edges | Removes the dots along shadow edges |
| Texture filtering | Ground and walls seen at a slant |
| Aiming blur | Blurs what is out of focus |
| Play with friends | Off: nothing is sent over the internet |
| Everything unlocked | On: every Survival map and shop item from the start. Off: your own rank opens them, as in the original. Your real rank is kept either way |
| Button pictures | PlayStation or Xbox |
| FPS display | Shows the speed on the screen |
| Back up saves | Keeps a second copy of your save outside the app. On unless you turn it off |
| Black Ops 2 add-on | Shows **Not added** until you add your own Black Ops 2 disc. Then this row becomes **Ray Gun**. [How to add it](#black-ops-2-add-on) |
| Ray Gun | Only with the add-on. Off unless you turn it on. Puts the Ray Gun in the Survival shop, under Handguns |

**If it feels slow**, set Resolution one step lower.

## Black Ops 2 add-on

For people who also own Black Ops 2 on Xbox 360. It adds that game's **Ray Gun** to Survival. You can do this at any time. Without it, nothing else changes.

1. Close the game. Copy your Black Ops 2 `.iso` to `/data/mw3/` on the PS5, or to a USB drive. It can lie next to the Modern Warfare 3 one.
2. Open MW3 Recomp. It finds the disc and makes the Ray Gun from it, before the game starts. A message says when it was added.
3. Open **PS5 Settings** and turn on **Ray Gun**. Close the game and open it again.
4. In Survival, buy it in the weapon shop under **Handguns**.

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
