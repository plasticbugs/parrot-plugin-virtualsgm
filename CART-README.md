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
