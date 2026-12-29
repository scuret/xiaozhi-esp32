# Mini Taco: the code every Mini board shares

The Mini Taco runs on two Waveshare boards from one branch. Everything the Mini does lives in this folder and is compiled once for each board. A board's own folder holds only what the board is made of.

| Board | Folder | Screen | Name it gives the server |
|---|---|---|---|
| ESP32-S3-Touch-AMOLED-2.16 | `../esp32-s3-touch-amoled-2.16/` | 480 x 480 | `esp32-s3-touch-amoled-2.16` |
| ESP32-S3-Touch-AMOLED-1.8, first board and V2 | `../esp32-s3-touch-amoled-1.8-mini/` | 368 x 448 | `esp32-s3-touch-amoled-1.8` |

Build either one with `firmware/build_mini.sh` in the minitaco repo: plain for the 2.16, and `BOARD=1.8` for the 1.8. A build for one board does not run on the other, and the server tells them apart by the name.

## What is here

- `mini_board.h`: the class `MiniTacoBoard`. It holds the screen sleep, the PWR key read from the power chip, the volume bars, hold to talk, the cards, the tools, the motion chip, the alarm, and the Wi-Fi screen. A board's own class inherits from it.
- `taco_character.*`, `charm_cards.*`, `mini_wifi.*`, `mini_story.*`, `mini_alarm.*`, `mini_motion.*`, `mini_i2c.h`: the parts.
- `mini_logic.h`: every decision that needs no hardware. `firmware/test/run_mini_logic.sh` in the minitaco repo checks it on a computer.
- `charm_assets/`: the character's picture pack. Git ignores it, and it must never be added: this repository is public. `firmware/sync_to_fork.sh` puts it there.

## What a board's folder holds

- `config.h`: the pins and the screen size.
- `mini_layout.h`: the numbers that depend on the screen's size and shape (the Wi-Fi screen's widths, the corner inset, how the motion chip sits, and whether there is a volume button).
- One `.cc` file: the screen chip, the touch chip, the audio codec, and the buttons that have pins.
- `config.json`: for `scripts/build.py`.

## How the shared firmware knows

`CONFIG_MINI_TACO` in `main/Kconfig.projbuild` is on for both boards. `main/ota.cc`, `main/application.cc`, `main/assets.cc`, `main/display/lvgl_display/lvgl_display.cc`, and `main/CMakeLists.txt` ask that flag and never name a board.

## Adding a third board

1. Make a folder with the four files above. Copy the 1.8's as a start.
2. Add its `BOARD_TYPE_...` to `main/Kconfig.projbuild`, to the `MINI_TACO` line there, and a branch in `main/CMakeLists.txt`.
3. Add a line for it to `firmware/build_mini.sh`, and teach the server its name.
