# Build it yourself

[Back to the main page](../README.md)

You only need this to change the app. To just play, use the [download](install.md).

## What you need

- **Your own disc as an `.iso`** (Xbox 360, USA/Europe).
- **A computer with [Docker](https://docs.docker.com/get-docker/)**, at least 8 GB of memory for Docker, and about 25 GB free. On Windows, run the commands inside WSL.

## Build

1. Download this project (green **Code** button, then **Download ZIP**, or `git clone`).
2. Put your `.iso` in the `disc` folder.
3. Put `ps5-clang.zip` in the `clang` folder. This is the compiler your PS5 will use. [clang/README.txt](../clang/README.txt) says where to get it.
4. Run:

```bash
./build.sh
```

The first run downloads the public sources and compiles everything, which takes a while. If it stops, run it again: finished steps are kept.

The result is `out/PPSA99134`. [Install it](install.md) like the download. Your disc is needed to know which names the game's code asks for. Nothing in the
result comes from it.

**Your own look (optional).** Put `icon0.png`, `pic0.dds` (home screen), `pic1.dds` (while opening) or `snd0.at9` in `sce_sys` before building. `tools/art.py` draws a plain set without the box art, and `tools/pic.py` packs the home screen one. `tools/letters.py` makes the letters of the setup screen.

**Does an update build the game again on every PS5?** Only if `kit/version.txt` changes. The last lines of the build show it. Pictures, letters, `setup.bin` and most of the app do not count for it.

`tools/release.py <version>` packs the result into a zip like the one on the Releases page. `tools/check_share.sh` looks for anything that must not be published.

Never commit anything from the disc, or built from it.
