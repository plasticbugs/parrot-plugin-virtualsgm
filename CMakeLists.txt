# virtualSGM: plays ColecoVision games made for the Super Game Module, without the module.
#
#   cmake -B build -G Ninja -DPICO_SDK_PATH=$HOME/pico-sdk
#   ninja -C build                     -> build/SGM.CVP
#
# and copy the .CVP into the card's /PLUGINS folder (docs/getting-started.md).
# Made by tools/new-plugin.py.
cmake_minimum_required(VERSION 3.13)
include(cmake/parrotcart.cmake)
project(virtualsgm C CXX ASM)
parrotcart_init()

# The same source makes the same file, whenever and wherever it's built (your
# Mac today, GitHub's release build tomorrow): __DATE__ and __TIME__ come from
# SOURCE_DATE_EPOCH, fixed here (2026-12-01).
set(BUILD_EPOCH 1796083200)
set(CMAKE_C_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})
set(CMAKE_CXX_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})

add_executable(virtualsgm src/main.c src/cv.c src/screen.c src/lists.c src/pcm.c
               ${PARROTCART_DIR}/lib/tms9918/tms.c ${PARROTCART_DIR}/lib/tms9918/mirror.c
               ${PARROTCART_DIR}/lib/ay2sn/ay2sn.c
               ${PARROTCART_DIR}/lib/arcade/arclist.c ${PARROTCART_DIR}/lib/arcade/arcdac.c)
parrotcart_frames(virtualsgm CONTROLLER2 BACK_TO_BACK)  # a whole picture every TV frame: the frame
                                  # kernel, reading the console's controller 2 too (cvf_input2); the
                                  # lists run back to back while a game plays samples through the
                                  # volumes (src/lists.c)
target_include_directories(virtualsgm PRIVATE src ${PARROTCART_DIR}/lib)
cvfont_use(virtualsgm)     # the game list's 6x8 font (screen.c)

# The machine runs every frame: its files at -O3 without -fdata-sections, so
# GCC reaches each file's variables from one base (references/porting.md).
# lib/z80's trace hook stays out of the cart's build.
set_source_files_properties(src/cv.c ${PARROTCART_DIR}/lib/tms9918/tms.c ${PARROTCART_DIR}/lib/tms9918/mirror.c
                            ${PARROTCART_DIR}/lib/ay2sn/ay2sn.c
                            PROPERTIES COMPILE_OPTIONS "-O3;-fno-data-sections")
set_source_files_properties(src/cv.c PROPERTIES COMPILE_DEFINITIONS "Z80_NO_TRACE")

# The features (docs/features.md). Each one links its code, sets up the
# USB port with only what it needs, and puts its flag in the .CVP's USES:
#   PADS KEYBOARD MOUSE MIDI_IN   the USB port as a host, through a powered hub
#   MIDI_OUT                      the USB port as a MIDI device, on a computer
#   PSRAM                         the 8 MB PSRAM
#   CARD                          the card: files and saves (a plugin with
#                                 OPENS needs it to read its file)
# To add one later, add its word here and its code to src/main.c.
cvcart_features(virtualsgm PADS PSRAM CARD)

# The plugin (docs/plugin-rules.md): the ID is yours for good; the version
# is the release's tag without its v.
cvcart_plugin(virtualsgm ID parrotcart.virtualsgm NAME "virtualSGM" VERSION 0.1.9 BY "Parrot Cart"
              ICON src/icon.txt README CART-README.md FILE SGM.CVP
              HOME /SGM OPENS .sgm FILE_ICON src/file_icon.txt USES standalone
              NEEDS /BIOS/COLECO.ROM)
