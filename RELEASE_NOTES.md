Changes since 0.1.3:

- When the cart's light is turned off in the menu (firmware 1.18), it stays off while you play.
- Games stored on the card in more than 1,024 pieces open now.

The first release of virtualSGM. It plays ColecoVision games with a Super Game Module built into the cart: games made for the module on a console without one, ordinary games, and MegaCart games up to 1 MB.

- Put games in `/SGM` on the card and pick one from the list, or open a `.sgm` file from the card's folders.
- It needs the ColecoVision BIOS in `/BIOS/COLECO.ROM`. Firmware 1.9 copies it there from your console. The BIOS can also go anywhere else on the card. The cart asks for it the first time if it isn't in `/BIOS/COLECO.ROM`, and remembers where it is (cart firmware 1.11).
- When a game keeps a sprite hidden because more than 4 share its line, the sprites take turns so you still see it. Both fire buttons and # held for a second turn that off and on, and the cart remembers.

It's made with MAME 0.288's Z80 (BSD 3-Clause), and it works as MAME 0.288's ColecoVision, Super Game Module and MegaCart do. The plugin is under the MIT license. The README and THIRD-PARTY.md have the full credits.

Source: https://github.com/plasticbugs/parrot-plugin-virtualsgm/tree/v0.1.4
