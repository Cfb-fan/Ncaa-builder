# NCAA Builder

Builds a native Windows version of **NCAA Football 14** from your own Xbox 360 disc image.

You provide the game. This repository holds only the builder and its own source: no game program, art, sound, rosters or anything
else from the disc. The builder reads the game's program out of your image, translates it to C++ on your computer, and compiles
it there. Not affiliated with or endorsed by EA, Microsoft or the NCAA.

**Please don't share what it builds.** The finished `ncaa14.exe` contains the game's code, so it is for you alone. Everyone builds
their own from their own disc.

## What you need

- An unchanged image (`.iso`) of your NCAA Football 14 disc for Xbox 360, USA version. The builder checks it and says so if it is another one.
- Windows 10 or 11, 64-bit, and a processor with AVX2 (nearly every one since about 2015).
- About 3 GB of free space besides the image, 8 GB of memory or more, and an internet connection for the first build.

## Building

1. Get `NCAA Builder.exe` from [Releases](https://github.com/Cfb-fan/Ncaa-builder/releases/latest). It isn't signed, so Windows may ask
   whether you want to run it.
2. Choose your disc image and a folder for the game. A short path like `C:\NCAA 14` is best.
3. Press **Build**. The first build downloads about 265 MB of free tools and then keeps the processor busy: about ten minutes
   on a fast PC, up to an hour or so on an old one. You can stop it at any time; it goes on where it was.
4. Press **Play**.

Keep the disc image where it is: the game reads it while you play. If you move it, choose it again and press Build; that takes seconds.

## Updating

Press **Check for updates**. If there is a newer version, the builder gets its source from here and compiles only what changed.
Saves, settings and mods stay as they are.

## What is where

| In the folder you chose | |
|---|---|
| `NCAA Builder.exe` | the builder, for updates |
| `game\` | the launcher, the game, `ncaa14_data` with your saves and settings |
| `game\ncaa14_data\mods\NAME\` | mods: replacement `qkl_*.ast` files go in a folder of their own and appear in the launcher |
| `online\` | the league server, started by "Host a league" in the launcher |
| `build\` | tools and compiled parts. Deleting it is safe, but the next build starts from nothing |

If something goes wrong, `build\log.txt` says what.

## What it downloads

Every file is checked against a fingerprint in the source before it is used.

- [Python 3.13](https://www.python.org/) (embeddable package)
- [llvm-mingw](https://github.com/mstorsjo/llvm-mingw), [CMake](https://cmake.org/) and [Ninja](https://ninja-build.org/), to compile
- [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) and its libraries, which translate the game's program; `recomp/xenonrecomp-ncaa14.patch` has our changes

## Without the window

With Python 3.12 or newer, from a copy of this repository:

```
python builder\build.py --root "C:\NCAA 14" --iso "D:\my disc.iso"
```

The parts: `builder/` this program, `recomp/` settings and corrections for the translation, `runtime_latest/` what the game runs on (graphics,
sound, controllers, files, network), `launcher/`, `online/` the league server, `tools/` the disc reader.

## License

This repository's own source is under the [MIT License](LICENSE). Parts that come from other projects keep their own licenses, listed in
[THIRD_PARTY.md](THIRD_PARTY.md); one section of `recomp/xenonrecomp-ncaa14.patch` is under the GNU GPL. The license doesn't cover
NCAA Football 14 or the `ncaa14.exe` made from your disc: those contain the game itself and are not ours to license.
