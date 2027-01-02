# NCAA Builder

Builds a native Windows version of **NCAA Football 14** from your own Xbox 360 disc image.

You provide the game. This repository holds only the builder and its own source: no game program, art, sound or anything
else from the disc, and no mods. (The intro video before the title screen is a fan-made edit; it comes with the releases.) The builder reads the game's program out of your image, translates it to C++ on your computer, and compiles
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
3. Press **Build**. The first build downloads about 265 MB of free tools and the 36 MB intro, and then keeps the processor busy: about ten minutes
   on a fast PC, up to an hour or so on an old one. You can stop it at any time; it goes on where it was.
4. Press **Play**.

Keep the disc image where it is: the game reads it while you play. If you move it, choose it again and press Build; that takes seconds.

## Mods: College Football Revamped with the 2026 season, and TV scorebugs

The game works without mods. If you have downloaded some, press **Add mods...** and choose the files; they then appear in the
launcher's list. These mods are other people's work, so they are not in this repository: get them from their makers.
You can choose several files at once.

| Mod | What to choose |
|---|---|
| [College Football Revamped](https://www.collegefootballrevamped.com/) V21, the **Xbox 360** version | `qkl_boot.ast` in its folder. The other five `qkl_*.ast` files and the add-ons (`DLC.rar`, or the `CFBR DLC - ...` files) have to be in that folder too |
| Uniform packs for **Sam Houston**, **Kennesaw State** and **Houston** (see below) | any one of their files; the others are found if they are in the same folder |
| A scorebug for the PS3 or Xbox 360 version (ESPN, FOX, CBS and others) | its `.zip` or `.rar`, or the `qkl_patch.ast` in it. Only its score bar, menus and fonts are used |

On top of Revamped the builder puts **the 2026 season**, which is part of this repository:

- real 2026 rosters for every FBS and FCS team, the 2026 conferences and schedule, and rankings by the playoff committee
- the new FBS teams, and all 128 FCS schools, playable in Play Now, Dynasty and Road to Glory
- the 12-team playoff and the 24-team FCS playoff with their brackets, and an FCS Top 25
- FCS schools can move up to the FBS

For this it needs uniforms and pictures that neither Revamped nor your disc has. It gets them itself, straight from their makers' pages:

- the real uniforms and logos of 70 FCS schools from the [FCS mod](https://github.com/ericfox5/fcs-mod-companion/releases) (200 MB)
- the look of the playoff bracket from the [NCAA 14 Dynasty Tool](https://github.com/Bowersrd/NCAA14DynastyToolRelease/releases) (230 MB)

The rest it paints: simple designs in the schools' colours, not their real uniforms. If one of those pages is gone, its part is painted too.
All this takes about fifteen minutes, also downloads ffmpeg (37 MB), which does the painting, and needs about 5 GB of space, or 11 GB if
Revamped is on another drive. Keep your downloads or delete them afterwards, as you like.

### To get everything

1. **Revamped V21 for Xbox 360, the set with the new ESPN scorebug.** If you have the set with the old one, also choose the new set's
   `qkl_fe2ig.ast`, from a folder of its own.
2. **The three uniform packs.** The builder knows them by what is in them, so their names don't matter:
   - Sam Houston: two downloads, one with a folder `FE2IG Files`, one with pictures (`grey.dds`, `alt numbers.dds` and more)
   - Kennesaw State: `KENSAW_..._BIG.AST` files (helmets, jerseys, pants, gloves of 2024 and 2025) and a zip with pictures
   - Houston: a zip with three "Luv Ya Blue" sets and two jerseys of 2022

   Without them Sam Houston and Kennesaw State get painted uniforms, and Houston keeps Revamped's.
3. Choose all of it in **Add mods...**, at once or one after another.

### The intro

The intro is `game\ncaa14_data\intro.vp6`. Delete it to have the game's own back; the builder won't put it there again.

## Controls

Xbox controllers and the PS5 DualSense work by cable and Bluetooth, with rumble. The DualSense needs no other program; if DS4Windows or Steam already turns it into
an Xbox controller, the game uses that one.

**Controls...** in the launcher shows every button of the game with yours beside it: click a box and press the button of your controller, or the
key, you want to use. Your controller buttons count on the field; the menus, the play call and the pause menu keep the usual ones, because their
pictures of buttons mean those (a box at the bottom changes that). Keys count everywhere. It also works while the game runs.

## First person

Tick **First person** in the launcher, or press **F7** in the game, and plays are seen through the eyes of the player you control: the passer looks
downfield, a runner where he runs, and when you switch players the view glides over to the new one. Up on the left stick is then where you look.
Play calls, close-ups and replays look as usual. It is for one player at the controls: with two on one PC, and in online matches, the usual camera stays.

## Volumetric lighting

With **Volumetric lighting** ticked in the launcher (it is from the start), the air in the stadium catches the light: beams under the stadium's lamps at
night and in domes, and a soft glow on the side of the sun by day. **F10** in the game turns it on or off. Untick it if the game is slow on an older graphics card.

## Ray traced reflections

With **Ray traced reflections** ticked in the launcher (it is from the start), helmets mirror the field and the players around them, and in the rain the
grass gets wet: it mirrors players, stands and the stadium's lamps. **Shift+F9** in the game turns it on or off. This works on any DirectX 11 graphics card,
no RTX needed. The rays search the picture itself, so things outside the picture can't be mirrored; helmets show the game's usual reflection there.

## Playing online

One person hosts; everybody plays with their own game, made from their own disc, in the same version and
with the same mod selected in the launcher.

- **Host:** in the launcher, **Host a league...**: start the server and make a join code for each player. A code is a password: send it privately.
- **Everybody:** paste the code into the launcher, turn on **Play online** and press **Play**.
- **In the game:** a league with friends is under **Dynasty**. Single matches are under **XBOX LIVE** in the main menu: **Create Match**
  opens one, **Join Match** finds it, and **Lobby** has rooms with a chat. While you wait for an opponent in an unranked match, RT invites
  everybody who is online; they hold BACK to join. Ranked matches count for the **Leaderboards**, and leaving one early is a loss.

## Team editor

**Team editor...** in the launcher opens a window where you can change players and ratings, move and rename schools, make a school or an FCS conference of your
own, and design helmets, jerseys, pants, gloves and cleats on a 3D player. It doesn't change your game: **Export file** saves your changes as one `.ncaaedit` file, which
you send to whoever builds the game. Your work is kept in `Documents\NCAA 14 Team Editor`.

The **Fields** page paints football fields: end zones, turf, lines and numbers, text, logos and your own pictures, on the field a school already has or on a new one.

## Transfer portal in Road to Glory

When a season is over, up to seven schools, FCS schools among them, make your player an offer: a deal for the season, a signing bonus, and whether you would start. The portal opens by
itself before the next season; it is also in **My Career > Transfer Portal**. You play at the new school right away, and your statistics and awards go with you.
**My Career > Career & Earnings** shows every season with its school, statistics and money. The dollars are only in the game.

## Ultimate Team

EA's servers for Ultimate Team are gone; the league server takes their place. Start it with **Host a league...** (or join somebody's league), turn on
**Play online**, press **Play**, and choose **Ultimate Team** in the main menu. Alone on your own PC works too. The host needs Revamped with the 2026 season:
the cards are made from its rosters, which takes half a minute the first time the server starts.

- **Your team:** pick a school and open the starter pack, a whole team. Set the line-up yourself or press Y for the best one.
- **Coins** come from games. In the **Store** they buy packs, and six players of the day.
- **Solo challenges:** 40 games in four roads, from the weakest teams of 2026 to the Top Ten.
- **Head-to-head seasons:** ten games against other people in the league, then playoffs. A championship takes you up a level (there are eight) and pays a
  pack; a bad season takes you down one. Leaving a game early is a loss.
- **Auctions:** the server always has about a hundred cards up: players, coaches, playbooks, stadiums and uniforms. You can put up your own for the others.
- **Collections:** hand in a school's best players for coins and a pack.

Nothing costs real money. Contracts don't run out, and injuries last one game. Trading isn't there: the game itself has no menu for it.

## Updating

Press **Check for updates**. If there is a newer version, the builder gets its source from here and compiles only what changed.
Saves, settings and mods stay as they are; the 2026 season is made again if it has changed.

## What is where

| In the folder you chose | |
|---|---|
| `NCAA Builder.exe` | the builder, for updates |
| `game\` | the launcher, the game, `ncaa14_data` with your saves and settings |
| `game\ncaa14_data\mods\NAME\` | the mods you added. To remove one, delete its folder |
| `online\` | the league server, started by "Host a league" in the launcher. If "Open the port on my router" is ticked, it asks your router (UPnP) to let port 33200 through while the server runs |
| `build\` | tools, compiled parts and the uniform packs you added. Deleting it is safe, but the next build starts from nothing, and the packs have to be added again |

If something goes wrong, `build\log.txt` says what.

## What it downloads

Every file is checked against a fingerprint in the source before it is used.

- [Python 3.13](https://www.python.org/) (embeddable package)
- [llvm-mingw](https://github.com/mstorsjo/llvm-mingw), [CMake](https://cmake.org/) and [Ninja](https://ninja-build.org/), to compile
- [ffmpeg](https://ffmpeg.org/), as packed by [imageio-ffmpeg](https://pypi.org/project/imageio-ffmpeg/), and what is named under Mods, only when you add Revamped
- the intro, and pictures of nine stadiums for the menus, from [this repository's releases](https://github.com/Cfb-fan/Ncaa-builder/releases/tag/extras-1)
- [XenonRecomp](https://github.com/hedge-dev/XenonRecomp) and its libraries, which translate the game's program; `recomp/xenonrecomp-ncaa14.patch` has our changes

## Without the window

With Python 3.12 or newer, from a copy of this repository:

```
python builder\build.py --root "C:\NCAA 14" --iso "D:\my disc.iso"
python "C:\NCAA 14\build\source\builder\build.py" --root "C:\NCAA 14" --add "D:\Revamped\qkl_boot.ast"
```

The parts: `builder/` this program, `recomp/` settings and corrections for the translation, `runtime_latest/` what the game runs on (graphics,
sound, controllers, files, network), `launcher/`, `online/` the league server, `tools/` the disc reader, `mods/` what turns
downloaded mods into the game's format and makes the 2026 season. The rosters, results and rankings in `mods/season_2026` are public facts
from the 2026 season; the players' ratings are our own estimates.

## License

This repository's own source is under the [MIT License](LICENSE). Parts that come from other projects keep their own licenses, listed in
[THIRD_PARTY.md](THIRD_PARTY.md); one section of `recomp/xenonrecomp-ncaa14.patch` is under the GNU GPL. The license doesn't cover
NCAA Football 14, the mods you add, or the `ncaa14.exe` made from your disc: those contain the game itself and are not ours to license.
