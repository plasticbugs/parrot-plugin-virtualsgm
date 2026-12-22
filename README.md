# virtualSGM

virtualSGM plays ColecoVision games with a Super Game Module built into the cart, so games made for the module run on a console that doesn't have one. Ordinary games and MegaCart games play too.

## Controls

- Controllers 1 and 2: as on the console
- Both fire buttons and # held for a second: sprite turns off or on (below)
- RESET, or both fire buttons and * held for 2 seconds: back to the cart's menu
- While you hold both fire buttons, the game doesn't see the keypad, so these don't press # or * in the game

## USB pads

A USB pad plays as a ColecoVision controller. It needs a powered hub on the cart's USB port, because the cart can't power it. Switch Pro, Switch 2 Pro, Xbox and PS4 pads work, and so do most plain USB pads. The buttons are named as on a Nintendo pad. On an Xbox pad, the bottom button is B here and the right one is A.

- The D-pad or the left stick is the joystick.
- B (the bottom button) is left fire, and A (the right one) is right fire.
- X is keypad \*, and Y is keypad #.
- Plus (Start) is keypad 1. L, R, ZL and ZR are keypad 2, 3, 4 and 5.
- Hold Select and Start for 2 seconds to go back to the cart's menu.
- Pad 1 is controller 1, and pad 2 is controller 2. Hold Select and press R to make a pad controller 2, or Select and L to make it controller 1 again.
- The console's controllers still work alongside the pads.

## The card

- The ColecoVision BIOS (8K) goes in `/BIOS/COLECO.ROM`. Firmware 1.9 and later copy it there from your console. With older firmware, put your own copy there. It can also go anywhere else on the card. If it isn't in `/BIOS/COLECO.ROM`, the cart asks you to pick it the first time and remembers where it is. Cart firmware older than 1.11 looks only in `/BIOS/COLECO.ROM`.
- Put games in `/SGM` as `.col`, `.rom` or `.sgm` files. virtualSGM plays all three. Start it from Apps and pick a game with the stick and a fire button.
- From the card's folders, A on a `.sgm` file starts virtualSGM too. A `.col` or `.rom` file picked there plays in the cart's ColecoVision plugin instead, without the module. Module games need a real Super Game Module that way, so pick them from virtualSGM's list.
- MegaCart games (over 32K, up to 4 MB) load into the cart's PSRAM. A 1 MB game picks its banks by reading FFC0 to FFFF. A bigger one picks them from FF80 (2 MB) or FF00 (4 MB).

## More than 4 sprites on a line

The console shows 4 sprites on a line, and a fifth one there disappears, as on a real ColecoVision. With sprite turns on, the ones left out take turns with the others, so you see them all, flickering. They only step in when a game keeps the same sprite hidden for more than a frame, and they leave alone a game that flickers its own sprites.

They're on at first. Some games hide sprites this way on purpose. If a game looks worse, hold both fire buttons and # for a second to turn them off. The cart keeps your choice in `/SGM/SGM.SAV` for the next game, and the menu's bottom line ends with `4spr` while they're off.

## How it differs from a real module

- The module's sound chip and the console's both play on the console's sound chip, which has 3 tones and a noise. When a game plays more than that at once, the quietest notes drop out.
- Sound changes once a frame. A game that plays samples by changing the volumes thousands of times a second, such as the 4 MB Bad Apple video, gets them played as samples instead.
- The picture and sound are a frame later than on a real console.

## After a game

The menu's bottom line shows the game, the frames the cart was late with (`L`, 0 when it kept up) and the slowest frame of the last second, like `Donkey Kong 0L 6.1ms`.

## Credits

- The Z80 is MAME 0.288's, by Juergen Buchmueller and Andrei I. Holub, BSD 3-Clause: <https://github.com/mamedev/mame>
- The ColecoVision, the Super Game Module and the MegaCart work as MAME 0.288's do (the MAME team, BSD 3-Clause): <https://github.com/mamedev/mame>
- The video chip and the sound on the console come from the Parrot Cart MSX plugin, MIT: <https://github.com/plasticbugs/parrot-plugin-msx>
- TinyUSB by Ha Thach, MIT: <https://github.com/hathach/tinyusb>
- OGX-Mini's Xbox pad drivers by wiredOpposite, OpenStickCommunity, Jason Skuby and Ryan Wendland, MIT: <https://github.com/wiredopposite/OGX-Mini>
- Parrot Cart plugin template and SDK, by the Parrot Cart contributors, MIT: <https://github.com/plasticbugs/parrot-plugin-template>
- Raspberry Pi Pico SDK, BSD 3-Clause: <https://github.com/raspberrypi/pico-sdk>

ColecoVision and Super Game Module are trademarks of their owners. This plugin isn't made or approved by them.

## License

MIT. See LICENSE. Source: <https://github.com/plasticbugs/parrot-plugin-virtualsgm>

## Building

```sh
cmake -B build -G Ninja -DPICO_SDK_PATH=$HOME/pico-sdk
ninja -C build
```

That makes `build/SGM.CVP`. Copy it to `/PLUGINS` on the card. The kit's docs are in `docs/`, starting with docs/getting-started.md.

## How it works

`src/cv.c` is the machine: MAME 0.288's ColecoVision with the Super Game Module and the MegaCart, on the kit's Z80 (`lib/z80`). The console's video chip is the machine's, so nothing is drawn on the cart. The kit's `lib/tms9918` mirror copies the machine's video RAM and registers to the console, a frame kernel list each TV frame, and `lib/ay2sn` puts the machine's two sound chips on the console's one. `src/main.c` reads the BIOS and the game from the card, lists `/SGM`, and runs a frame of the machine for each frame the console starts.

When a game writes the sound chips' volumes thousands of times a second, as the 4 MB Bad Apple video does, `src/pcm.c` makes them into samples, as the ADAM plugin does. `src/lists.c` then plays them on the console's sound chip in lists that run back to back, with the picture's changes between them.

The machine follows MAME closely enough that its Z80 registers, all its memory, the video chip's RAM, registers and status, the sound chips' registers and the pictures match MAME's frame for frame. That includes the video chip's status bits, which MAME works out a line at a time as it draws. `lib/tms9918` does the same when told where the beam is, and `src/cv.c` tells it from the Z80's cycle.

## Testing

Nothing here needs a game or a BIOS of yours unless you give it one. Never put either in the repository.

- `test/run.sh sgm-nobios sgm-mega sgm-mega512 sgm-mega4m sgm-list` runs the plugin on the kit's models of the console, the card and the PSRAM, with a test MegaCart and a stand-in BIOS made by `test/carts/mkmega.py` (it needs sjasmplus). With MAME and the ColecoVision BIOS (`MAME_ROMPATH`, the folder with `coleco.zip`), the lists are also played to the real kernel on MAME's console.
- `SGM_GAMES=folder test/run.sh sgm-games` runs your own games the same way, each for 30 seconds.
- `test/run.sh sgm-wrong sgm-need` gives the plugin the BIOS as the menu does from firmware 1.11, from a folder of its own: 8K that isn't the BIOS, then the BIOS itself (`CV_BIOS`, or `coleco.zip` in `MAME_ROMPATH`) with the test MegaCart.
- `test/cv/compare.sh NAME GAME [-sgm] -frames 3600 -script test/cv/start.txt` runs the machine on the computer against MAME's ColecoVision (with `-sgm`, its Super Game Module) frame by frame. `-wav` compares the sound too, and `-turns` counts what the sprite turns do.
- `test/bench.sh GAME --lists 3600 --from 2` counts the cart's time for each frame with the kit's armcount, at 150 MHz.
- `sim/test.sh sgm-nobios sgm-mega` runs it in the simulator, headless.

## Against MAME, and the time on the cart

Seven games ran for 60 seconds each (3,600 frames) with `test/cv/start.txt`'s inputs, which start a game after the BIOS's title and then play it. Four are homebrew games for the module and three are ordinary cartridges. `compare.sh` ran each against MAME 0.288 (`coleco`, with `-exp sgm` for the module's games), and `bench.sh` counted the cart's time at 150 MHz.

| Game | Against MAME, 3,600 frames | Sound level, MAME / cart | Frames within 3 dB | Time a frame on the cart, average / worst |
|---|---|---|---|---|
| shmup (module) | identical | -17.4 / -21.1 dBFS | 18% | 4.06 / 5.71 ms |
| Shouganai (module) | identical | -22.8 / -29.0 | 20% | 5.56 / 5.88 ms |
| Stray Cat (module) | identical | -14.3 / -20.3 | 5% | 4.22 / 6.61 ms |
| Super Pac-Man (module) | identical | -21.6 / -21.5 | 96% | 3.92 / 5.58 ms |
| Burgertime | identical | -24.7 / -24.6 | 97% | 3.92 / 5.91 ms |
| Donkey Kong | identical | -22.2 / -22.3 | 99% | 3.95 / 5.75 ms |
| Pitfall II | identical | -29.2 / -29.1 | 97% | 4.58 / 5.58 ms |
| Test MegaCart, 512K | identical (1,800 frames) | | | 4.43 / 5.59 ms |

"Identical" covers the Z80's registers, all 64K it sees, the video chip's RAM, registers and status, and the sound chips' registers on every frame, plus a picture every 30 frames. For sound, MAME's machine is set against the plugin's lists played by the SDK's real kernel on MAME's console, measured a sixtieth of a second at a time. All seven pass the kit's check for an emulator (`wavlevel.py --check --emulator`: no louder than the game in MAME). A frame has 16.77 ms, and no frame was late in any game. The test MegaCart reads about 1,046,000 cache lines from the PSRAM in its minute.

What differs from MAME, and why:

- Three of the module's games are 4 to 6 dB quieter than in MAME. In MAME an AY tone at full volume swings twice as far as an SN one, and on the cart the AY's notes play on the console's SN, whose loudest is the console's loudest. Super Pac-Man only plays the console's chip, so it matches. None of the four played more than 3 tones at once in these runs, so no notes were dropped.
- The sound changes once a frame (`lib/ay2sn`). A game that plays samples through the volume registers gets them made into samples by `src/pcm.c` instead. None of these seven does.
- MAME's frame is 59,736.0056 Z80 cycles, from the way it rounds its screen's times. The cart's is 59,736, one cycle less every 180 frames or so. `test/cv/model.c` runs MAME's times, so the compare is exact.
- MAME runs a 1 MB or 2 MB file as a multicart menu. The plugin runs every file over 32K, up to 4 MB, as a MegaCart.
- MAME's MegaCart stops at 64 banks (1 MB). With more, the plugin takes a read of the top 128 addresses (2 MB, FF80 up) or 256 (4 MB, FF00 up) as picking a bank, as 4 MB MegaCart games do. Against MAME with that added in Lua, the test MegaCarts of 2 MB and 4 MB were identical for 2,400 frames, and a 4 MB game with the module for 4,200.
- The console shows each frame a frame late. With more than 4 sprites on a line the plugin can make them take turns (see above). The mirror's rule turned none of the seven games. Donkey Kong, Burgertime and Stray Cat flicker their own sprites by reordering their tables. shmup never leaves the same sprite out two frames running. Pitfall II, Shouganai and Super Pac-Man only crowd a line with sprites of colour 0. The test MegaCart's six still sprites on one line do take turns.
