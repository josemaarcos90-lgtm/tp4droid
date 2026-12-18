# TP4Droid

English · **[Português (Brasil)](README.pt-BR.md)**

Four 16-bit racing games on Android, running natively: **Top Gear**, **Top Gear 2** and
**Top Gear 3000** for the Super NES, and **Top Gear 2** for the Genesis. The original Top
Gear, always split in two, [now fills the whole screen](#top-gear-on-a-single-screen). And all
four get true widescreen, races for two over Wi-Fi, touch controls and menus in English and
Portuguese, and they run at up to 120 fps.

![TP4Droid](branding/banner.png)

> **The games are not included.** You need your own ROMs: see [The ROMs](#the-roms).
> This is a fan project, not affiliated with or endorsed by Kemco, Gremlin Graphics,
> Vic Tokai, Nintendo or Sega. Top Gear is a trademark of its owners.

## Screenshots

| | |
|---|---|
| ![The launcher](docs/screenshots/launcher.png) | ![Top Gear](docs/screenshots/top-gear.png) |
| The launcher | Top Gear |
| ![Top Gear 2](docs/screenshots/top-gear-2.png) | ![Top Gear 3000](docs/screenshots/top-gear-3000.png) |
| Top Gear 2 | Top Gear 3000 |
| ![Top Gear 2 for the Genesis](docs/screenshots/top-gear-2-mega-drive.png) | ![A race for two on the Genesis](docs/screenshots/two-players.png) |
| Top Gear 2 (Genesis) | Two players, Genesis |

## Top Gear on a single screen

The original Top Gear **always splits the screen in two, even when you play alone**: you race
in the top half, and the bottom half belongs to your rival, driven by the computer. On the
Super NES there was no way to turn that off.

Here, the race is all yours. Your view takes the whole screen, and in widescreen:

| | |
|---|---|
| ![The original: the rival takes the bottom half](docs/screenshots/top-gear-original-split.png) | ![TP4Droid: the same moment, on a single screen](docs/screenshots/top-gear-single-screen.png) |
| The original, 1 player: half the screen is the rival's | The same moment in TP4Droid |

It isn't the top half enlarged: the road, the scenery and the cars are drawn again for the
full height. This view comes from [Top Gear PC](https://github.com/thebradshaw/topgear-pc), and
it's one of the best things about that project. Here it's on by default, and the options bring
the split screen back if you miss it.

With the second screen gone, the rival is no longer in sight all the time. That's why we made
[new ways to keep track of them](#keeping-an-eye-on-the-rival).

The other three games already used the full screen for one player.

## Download

Get the APK from the [latest release](../../releases/latest). It needs Android 7.0 or later
on a 64-bit ARM device. Later versions can be installed from inside the app.

## How it works

The Super NES games are based on [Top Gear PC](https://github.com/thebradshaw/topgear-pc), by
Chris Bradshaw: their races are rewritten in C and read the graphics, the sound and the music
from your ROM. The menus and a few routines still run the original code on an embedded
emulator. The Genesis game was [built from scratch](#the-genesis-game-built-from-scratch).

That's what makes widescreen and high frame rates possible: the road, the cars and the scenery
are really drawn, past the original edges and between the original frames. The picture isn't
stretched.

## The Genesis game: built from scratch

Top Gear PC only covers the Super NES games. Everything that runs the Genesis one was made for
this project, starting from nothing:

- **Our own Genesis.** The two processors (68000 and Z80), the video chip and the two sound
  chips (YM2612 and PSG) were written from the hardware's public documentation. There is no
  code from any other emulator in it.
- **The race rewritten in C.** The road, the cars, the collisions, the scenery and the weather
  were translated from the original 68000 code, and checked against it as both ran side by
  side. It's what gives the race widescreen and up to 120 fps.
- **What isn't rewritten runs on our Genesis.** The menus, and races for two, still use the
  original code from your ROM.

### Music and sound effects, at the same time

On the original console you had to choose. The SOUND menu offers music or sound effects in the
races, never both.

Since the whole machine is ours, we could give it something the console never had: **a second
set of sound hardware**. One plays the engine, the tyres and the crashes, just as the game asks.
The other plays the race's own song from your ROM, with the same sound driver. The two are mixed
together, and you finally race with everything on.

It's on by default, and can be turned off in the options. The same music player is what brings
the Genesis soundtrack to the Super NES Top Gear 2.

## What's in it

| | Top Gear | Top Gear 2 | Top Gear 3000 | Top Gear 2 (Genesis) |
|---|:-:|:-:|:-:|:-:|
| Widescreen races | ✔ | ✔ | ✔ | ✔ |
| [Single screen for 1 player](#top-gear-on-a-single-screen) | **new** | as original | as original | as original |
| High frame rate, up to 120 fps | ✔ | ✔ | ✔ | ✔ |
| 2 players over Wi-Fi | ✔ | ✔ | ✔ | ✔ |
| Auto-save and Continue championship | ✔ | ✔ | ✔ | ✔ |
| Modern controls (analog steering and triggers) | ✔ | ✔ | ✔ | ✔ |
| Arrow for cars closing in from behind | ✔ | ✔ | ✔ | ✔ |
| Game texts in Portuguese | ✔ | ✔ | ✔ | ✔ |
| Ghost car | ✔ | ✔ | ✔ | |
| RetroAchievements (casual mode) | ✔ | ✔ | ✔ | ✔ |
| Lap counter and rival highlight | ✔ | | | |

And also:

- **The Genesis soundtrack in the Super NES Top Gear 2**, with the SNES engine and sound
  effects. Import the Genesis ROM and turn it on.
- **[Music and sound effects together](#music-and-sound-effects-at-the-same-time)** in the
  Genesis game, which originally plays one or the other.
- **Touch controls** you can move, resize, hide or duplicate, in a layout editor.
- **Every button can be changed**, and the controller rumbles on crashes and nitro.
- **Filters**: sharp pixels, smooth edges or scanlines, plus TV colours and 4:3 or 8:7.
- **A launcher made for controllers**, which works just as well by touch.

## Keeping an eye on the rival

In the original Top Gear, the bottom half of the screen showed your rival all the time: where
they were, how they were doing, when they stopped to refuel. Moving to
[a single screen](#top-gear-on-a-single-screen) took that away, so we made something to put in
its place:

- **A star over the rival's car**, from the grid to the chase, so you can tell it from the
  others.
- **RIVAL IN PIT** blinks on the screen while they refuel.

The two share a switch in the options. We also added two extras:

- **An arrow for cars about to overtake you**, on the side they're coming from, stronger the
  nearer they get. It's in all four games, with its own switch.
- **A yellow P on Top Gear's map**, showing where the pits are on the tracks that have them.

| | |
|---|---|
| ![Orange arrow: a car closing in on the left](docs/screenshots/overtaking-arrow.png) | ![RIVAL IN PIT, and the P on the map](docs/screenshots/rival-in-pit.png) |
| Orange arrow: a car closing in on the left | RIVAL IN PIT, and the P on the map |
| ![The star over the rival, on the grid](docs/screenshots/rival-star-grid.png) | ![The same star, during the chase](docs/screenshots/rival-star-race.png) |
| The star over the rival, on the grid | The same star, during the chase |

## Touch controls, and their editor

On a phone, each console gets its own pad: the SNES one with its four coloured buttons, and the
Genesis one with its round D-pad and A, B, C. With a controller connected, they hide by
themselves.

In the editor you drag the buttons where you want them, pinch to resize, hide the ones you don't
use and duplicate the ones you use most. Each pad keeps its own layout.

| | |
|---|---|
| ![SNES pad](docs/screenshots/touch-snes.png) | ![Genesis pad](docs/screenshots/touch-mega-drive.png) |
| SNES pad | Genesis pad |
| ![The editor, SNES](docs/screenshots/touch-editor-snes.png) | ![The editor, Genesis](docs/screenshots/touch-editor-mega-drive.png) |
| The editor, SNES | The editor, Genesis |

## The games in Portuguese

Not just the app: the four games themselves are translated into Brazilian Portuguese, with
accents, in the original lettering. You choose the language in the options, and your ROM
isn't changed.

| | |
|---|---|
| ![Main menu, Top Gear 2](docs/screenshots/portuguese-menu.png) | ![The track](docs/screenshots/portuguese-track.png) |
| Main menu, Top Gear 2 | The track |
| ![The shop](docs/screenshots/portuguese-shop.png) | ![The race](docs/screenshots/portuguese-race.png) |
| The shop | The race |

## The ROMs

Only these versions work. You need at least one; the app recognises each by its contents, so
the file's name doesn't matter.

| Game | Size | SHA-256 |
|---|---|---|
| Top Gear (USA), SNES | 524,288 bytes | `ca9889f17f184b3d99a2eaaa82af73e366f03ed00313fdd369e5e023b208e788` |
| Top Gear 2 (USA), SNES | 1,048,576 bytes | `76b2702c4be8b668c1017f2817c280283c275eaa41535bf6ffa2b8d2220b68c6` |
| Top Gear 3000 (USA), SNES | 1,048,576 bytes | `6be49983976564f1fd9eff2f14f5bb41d3a0ff48573e39318088ecce286aca62` |
| Top Gear 2 (USA), Genesis | 1,048,576 bytes | `b41909d53090e28c1d1e50941dad01676dd3d19caf26c75f66aac6a3ad689ba6` |

In the app, choose **Import ROM** and pick the files, or a .zip with them. A 512-byte copier
header is removed by itself. Top Gear 3000's DSP-4 chip is built in, so it needs no extra file.

Please don't ask for ROMs here.

## Two players over Wi-Fi

1. Put both devices on the same Wi-Fi, each with TP4Droid and the same ROM.
2. On one, open **2 players** and create the race. It is player 1.
3. On the other, open **2 players** and choose the race in the list. It is player 2.
4. Choose 2 players in the game's own menu.

It works on a local network only, not over the internet. Each device keeps its own video
settings; the gameplay settings are those of the device that created the race.

Each player gets their own view, the full screen as in a race for one, with the other player's
view in a small window at the top. In the pause menu you can also pick only your own view, or
the two halves as in the original, even during the race.

| Player 1, widescreen (Retroid Pocket 6) | Player 2, 4:3 (Retroid Pocket Nova) |
|---|---|
| ![Player 1's own view, with player 2's in the window](docs/screenshots/wifi-own-view-widescreen.png) | ![Player 2's own view, with player 1's in the window](docs/screenshots/wifi-own-view-4-3.png) |

## Controls

The D-pad or left stick steers. With the modern controls on, the right trigger accelerates and
the left one brakes, as far as you press them. The other buttons follow the original pad and can
be changed in **Controls**.

In a game, **Select + Start**, **L3 + R3** or Android's Back opens the options. With touch
controls, use MENU.

## Privacy

There are no ads and no tracking. The app uses the internet for two things: to look for new
versions on GitHub, and for RetroAchievements, only if you log in. Your password goes only to
retroachievements.org and isn't kept.

## Known limits

- Top Gear 3000's races move 30 times a second, up from about 20 in the original, and its code
  can't go faster. High frame rate draws the frames in between.
- Top Gear 3000 over Wi-Fi: some visual glitches the 1-player race no longer has can still show up
  (trees popping in and out, small marks on the grass and, in widescreen, the road breaking up on
  bends). We are looking into it.
- Only the USA versions of the games are supported.
- Tested on a Retroid Pocket 6 and a Retroid Pocket Nova. If something is wrong on your
  device, please [open an issue](../../issues) with its model and Android version.

## Building

You need JDK 17 and the Android SDK, with NDK 27.2.12479018 and CMake 3.31.6. See
[android/README.md](android/README.md).

```bash
cd android && ./gradlew assembleRelease
```

## Credits

- **Android port**, and the **Genesis game's** port: cricastrocoli.
- **[Top Gear PC](https://github.com/thebradshaw/topgear-pc)**, which the Super NES games are
  based on: Chris Bradshaw (thebradshaw). Thank you for agreeing to this port and for choosing a
  free licence.
- **[LakeSnes](https://github.com/angelo-wf/LakeSnes)**, the Super NES emulator core: angelo_wf.
- **[SDL](https://libsdl.org)** and **[rcheevos](https://github.com/RetroAchievements/rcheevos)**.

Generative AI helped make this: Claude Code (Anthropic) throughout, and DeepSeek in the
Genesis game.

## License

TP4Droid's code is free software under the [GNU General Public License, version 3](LICENSE)
(GPL-3.0-only). The games, their graphics, music and names are not covered by it and are not
here. The libraries keep their own licences: see
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
