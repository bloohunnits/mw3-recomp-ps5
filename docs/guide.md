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

**If it feels slow**, set Resolution one step lower.

## Play with a friend

Survival for two, directly between two consoles. No PSN and no server. It is all in the game's own menus.

1. In the Special Ops menu press **Triangle (Friends)**, then **Triangle** again **(Add Friend)** to see your friend code. It has 16 letters and digits. Some players have a longer one with 20: a code from an older version, or a home where another console already uses the usual port. Both kinds work. If yours is an old long one, **Get a new code** gives you a short one, but friends who typed the old one must type the new one.
2. One of you types the other's code, once. If the page says your router is strict, both of you do.
3. Press **Find Match**, both of you, and the match starts. Or make a Private Match, pick the name in Friends and choose Invite to Game. Your friend gets a box
   with Accept and Decline.

The game asks your router to open one port while it runs. Your code holds your internet address, so only give it to people you trust. Both of you should use the same version.

## Updating and saves

Close the game, then copy the new `PPSA99134` folder over the old one. **Do not delete the old folder first.** These stay on the PS5 and are yours:

| In `/data/homebrew/PPSA99134` | What it is |
|---|---|
| `user` | **Your saves and friends.** Copy it somewhere safe now and then |
| `graphics.txt` | Your settings |
| `disc` | A small copy from your disc, and where your `.iso` is |
| `shaders` | Effects your PS5 has already made ready |
| `game_code.so` | The game's program, built by your PS5 |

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
