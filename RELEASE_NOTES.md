Changes since 0.1.5:

- MegaCart games up to 4 MB load into the cart's PSRAM. Up to 1 MB, a game picks its banks by reading FFC0 to FFFF, as before. A bigger one picks them from FF80 (2 MB) or FF00 (4 MB).

It's made with MAME 0.288's Z80 (BSD 3-Clause), and it works as MAME 0.288's ColecoVision, Super Game Module and MegaCart do. USB pads use TinyUSB (MIT) and OGX-Mini's Xbox pad drivers (MIT). The plugin is under the MIT license. The README and THIRD-PARTY.md have the full credits.

Source: https://github.com/plasticbugs/parrot-plugin-virtualsgm/tree/v0.1.6
