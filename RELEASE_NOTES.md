Changes since 0.1.7:

- Games that play samples by changing the sound chips' volumes very fast now have their sound. One is the 4 MB Bad Apple video, which was silent before.
- In a game that plays samples all the time, the screen still comes on at the start and after each change of screen mode.
- While samples play, the cart also sends a little of the picture again in every frame. A byte the console read wrong is put right within a few seconds.
- Other games look and sound the same as in 0.1.7.

It's made with MAME 0.288's Z80 (BSD 3-Clause), and it works as MAME 0.288's ColecoVision, Super Game Module and MegaCart do. USB pads use TinyUSB (MIT) and OGX-Mini's Xbox pad drivers (MIT). The plugin is under the MIT license. The README and THIRD-PARTY.md have the full credits.

Source: https://github.com/plasticbugs/parrot-plugin-virtualsgm/tree/v0.1.8
