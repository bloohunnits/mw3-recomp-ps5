<p align="center"><img src="docs/banner.png" width="920" alt="MW3 Recomp"></p>

# Modern Warfare 3 Survival on PS5, in 4K at 60 FPS

**MW3 Recomp** runs the Xbox 360 version of Call of Duty: Modern Warfare 3 (2011) on a jailbroken PS5 as a native game, starting with Special Ops Survival. Alone, or with a friend
online.

**[Download](../../releases/latest)** | **[Install](docs/install.md)** | **[Guide](docs/guide.md)**

You bring your own disc: Xbox 360, USA or Europe. No game files are included.

**New in 0.7: the [Black Ops 2 add-on](#black-ops-2-add-on).** Own that game too? Add your disc and get its Ray Gun in Survival.

So far this was tested on one PS5. [What was tested](docs/testing.md)

## Why play it here

- **See it in 4K.** The Xbox 360 drew this game at about 600 lines. Here it is sharp, with finer shadows and clearer ground.
- **Made for 60 FPS.** Built for the PS5, not run through an emulator.
- **Survival with a friend.** Choose **Play with a friend**, swap a code once, then one press opens a game and invites them. No PSN, no account, no server to shut down.
- **Your choice of picture.** Resolution, edge smoothing, sharpening, shadows and aiming blur each have their own setting. Open **PS5 Settings** in the menus, or pause and press Triangle.
- **More for Survival.** Black Ops 2's perks in the airdrop shop, stronger armor, health bars, a match that goes on when one of you bleeds out, time between waves, money, revive time and friendly fire. All of it is off until you turn it on: out of the box it plays like the original. [All options](docs/guide.md#settings)
- **The Ray Gun in Survival**, if you also own Black Ops 2. [How it works](#black-ops-2-add-on)
- **PlayStation buttons** in the menus and hints, or the Xbox ones if you prefer.
- **Plays from your `.iso`.** Nothing to unpack.

![Survival on Dome, from a PS5](docs/dome.jpg)

## Play in four steps

1. **Download** the zip and unzip it.
2. **Copy** the `PPSA99134` folder to `/data/homebrew/` on your PS5.
3. **Add your disc** as an `.iso` in `/data/mw3/`. Leave it there, the game plays from it.
4. **Open it.** Close every other game first. Your PS5 builds the game once, in a few minutes. After that it just opens.

Stuck? **[The full install guide](docs/install.md)** goes step by step.

## Black Ops 2 add-on

Optional. If you also own **Black Ops 2 for Xbox 360**, you can add it at any time, now or months later. It brings the **Ray Gun** to Survival: the real model, reload, sounds and green shots, made from your own disc.

1. Put your Black Ops 2 `.iso` in `/data/mw3/` (or on a USB drive), next to the Modern Warfare 3 one.
2. Open MW3 Recomp. A message says the add-on was added. This happens once, and after that the Black Ops 2 `.iso` can go.
3. Open **PS5 Settings**, **Survival options**, turn on **Ray Gun**, and say yes to the restart. It is in the Survival shop, under Handguns, for $22,000.

Nothing from Black Ops 2 is in the download, and without your own disc there is no Ray Gun. Everything else works the same without it. [More about the add-on](docs/guide.md#black-ops-2-add-on)

## Questions

**Do I need the disc?** Yes, an `.iso` of your own Xbox 360 copy, USA or Europe. Other versions do not work.

**Do I need Black Ops 2?** No. It is only for the [Ray Gun add-on](#black-ops-2-add-on).

**Does it work on a normal PS5?** No, the PS5 has to be jailbroken.

**Will an update delete my saves?** No. Copy the new folder over the old one and your saves stay. From 0.7 the app also keeps a backup outside its folder, so they come back even after deleting the app.

**Does regular multiplayer work?** No. This is Special Ops Survival. The campaign and Missions mode are not tested yet.

**How do I play with a friend?** [It takes one code](docs/guide.md#play-with-a-friend). Both of you should use the same version.

## For the curious

[What was tested](docs/testing.md) | [How it works](docs/how-it-works.md) | [Build it yourself](docs/build.md) | [Credits and licenses](NOTICE.md)

Built on [mw3-recomp](https://github.com/yassinsolim/mw3-recomp) by yassinsolim. Free and open source under the [GPL, version 3](LICENSE).
A fan project, not affiliated with Activision, Sony or Microsoft.
