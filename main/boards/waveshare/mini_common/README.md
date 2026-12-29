# Mini Taco: the code every Mini board shares

The Mini Taco runs on two Waveshare boards from one branch. Everything the Mini does lives in this folder and is compiled once for each board. A board's own folder holds only what the board is made of.

| Board | Folder | Screen | Name it gives the server |
|---|---|---|---|
| ESP32-S3-Touch-AMOLED-2.16 | `../esp32-s3-touch-amoled-2.16/` | 480 x 480 | `esp32-s3-touch-amoled-2.16` |
| ESP32-S3-Touch-AMOLED-1.8, first board and V2 | `../esp32-s3-touch-amoled-1.8-mini/` | 368 x 448 | `esp32-s3-touch-amoled-1.8` |

Build either one with `firmware/build_mini.sh` in the minitaco repo: plain for the 2.16, and `BOARD=1.8` for the 1.8. A build for one board does not run on the other, and the server tells them apart by the name.

## What is here

- `mini_board.h`: the class `MiniTacoBoard`. It holds the screen sleep, the PWR key read from the power chip, the volume bars, hold to talk, the cards, the tools, the motion chip, the alarm, and the Wi-Fi screen. A board's own class inherits from it.
- `taco_character.*`, `charm_cards.*`, `mini_wifi.*`, `mini_story.*`, `mini_alarm.*`, `mini_motion.*`, `mini_game.*`, `mini_portal.*`, `mini_i2c.h`: the parts.
- `mini_logic.h`, `mini_game_logic.h`, `mini_portal_logic.h`: every decision that needs no hardware. `firmware/test/run_mini_logic.sh` in the minitaco repo checks all three on a computer (352 checks).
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

## Games, battery, health, and Find my Taco (2026-12-29)

Status: builds for both boards, and the logic passes its checks on a computer. None of it has run on a board.

### The two tilt games

The server starts and stops them (`self.game.start`, `self.game.stop`) and hears `notifications/game` when one starts and ends. The rules are in `mini_game_logic.h`. `mini_game.cc` draws them from plain LVGL shapes on a 40 ms timer, and steps the rules by the time that has passed, so a slow frame does not slow the game.

- **Salsa Snake** (`"snake"`). Tilt the Mini and the snake heads that way. A small tilt does nothing, the bigger of the two tilts wins, and it cannot turn straight back into itself. Each bite is one point and makes it a little faster (420 ms a step at the start, never under 170 ms). A wall or its own body ends the game. The field is 12 by 12 cells of 32 px on the 2.16 and 10 by 12 cells of 29 px on the 1.8.
- **Taco Stack** (`"blocks"`). Our own falling-piece puzzle: six pieces of two, three, and four tiles (Bean, Churro, Chip, Shell, Taco, Pepper) on a board 8 wide and 12 high. Tilt left or right to slide the piece, and hold the tilt to keep sliding. Tilt toward yourself to drop it fast. A tap anywhere on the field, or a click of BOOT, turns it. A full row clears. A landed piece is 10 points, and rows are 100, 250, and 450 for one, two, and three at once. Pieces fall faster every three rows. Tiles are 32 px on the 2.16 and 29 px on the 1.8.
- **Both.** A 3, 2, 1 count comes first with "Hold me level", and the way the Mini is held when the count ends is "level" for that game. The score and the best score are at the top, and a small X at the top right leaves. A 2 second hold of PWR leaves too, and does not switch the Mini off. The end screen says "Game over" (or "Time is up!" or "Bye for now!"), the score, and "New best!" for about 3 seconds, with a chime. The taco is hidden while a game has the screen.
- **While a game runs.** A tap or BOOT does not start listening. On the 1.8, a BOOT click does not step the volume. The screen does not dim. With no tilt change and no touch for 60 seconds the game pauses ("Tilt to play"), and after 3 more minutes it ends as "interrupted". The alarm, a card that needs an answer, bedtime, laying the Mini face down, and "off" end it as "interrupted" too.
- **The result.** "ended" is sent once. If the line to the server is closed, the result is kept in memory and in the settings store (`game_res`), the Mini asks for the line, and the result goes out when it opens, even after a restart. One result is kept at most.
- **A game does not start** while the Mini is "off", the alarm is showing, the Wi-Fi screen is open, or a card waits for an answer. It also does not start if the motion chip did not answer. The tool returns the reason as text.
- **Memory.** No picture buffers. A game is about a dozen LVGL objects and under 1 kB of its own state. Only the cells that changed are redrawn. Frame time on a board is not measured.

### Battery

`self.get_device_status` carries `power`: `percent`, `charging`, `usb`, `millivolts`, and one more than the server asked for, `present`. The numbers come from the AXP2101 power chip every 5 seconds (`mini::DecodePower`).

- Under 15% and not charging: a sleepy resting face, and a small battery outline with a red sliver under the right end of the status bar. Charging: the same outline, filled green with a white bolt. Both are drawn from shapes.
- **No battery.** The chip says whether a battery is attached (register 0x00, bit 3). Without one the report is `percent` 0, `charging` false, `millivolts` 0, and `present` false, and the Mini shows no mark and no sleepy face. The same holds for 0% on USB.
- At start the firmware makes sure three switches in the chip are on, and changes each only if it is off: the battery voltage reading (0x30 bit 0), the gauge (0x18 bit 3), and battery detection (0x68 bit 0). It logs `power chip at start: ...` with what it found.

### Health

`health` in the same report: `rssi`, `ssid_known` (on Wi-Fi, and the network is a saved one), `uptime_s`, `boots` (counted in the settings store, key `boots`), `reset_reason`, `min_heap`, and `temp_c` (the power chip's own temperature, or null).

### Find my Taco

`self.find.chirp {seconds}` lights the screen fully, shows a happy face, and plays a chime every 1.5 seconds until the time is up, a touch, or a button. It works on a dim or dark screen. On an "off" Mini it returns an error. The chime plays at the volume the server last set.

## Wi-Fi networks with a sign-in page (2026-12-29)

Status: builds for both boards, and the page reading passes its checks on a computer against pretend pages. It has never run on a real network.

After the Mini joins a network, and before it talks to the server, `mini_portal.cc` asks `http://connectivitycheck.gstatic.com/generate_204` whether the network is open (4 second limit, one more try, then `http://cp.cloudflare.com/generate_204`). "204" means open. A redirect or a page means the network wants something first. If neither address answers, nothing is known and the Mini goes on as before. The same check runs when the Mini is on Wi-Fi but cannot reach the server.

What works:

- A page with only hidden fields, a tick box, and a button, or with one link. The screen says the network asks for an agreement, with the network's name and the page's site, and two buttons: "Agree and connect" and "Not now". The Mini answers only after the tap, the way a browser would: `get` or `post` as the form says, relative addresses, cookies for that visit, http and https, up to five redirects.
- A page that sends the browser on by itself (a "refresh" line) is followed without a tap, within the same five hops.
- A sign-in page with up to four boxes to type in. The screen asks for each with its label on the Wi-Fi keyboard, then answers.
- A network agreed to once by a tap is agreed to again by itself when its page comes back from the same site. This is kept with the settings (`portal_ok`), one line for each saved network, and goes when the network is forgotten on the Mini or on the admin page.

What the Mini does not try:

- A CAPTCHA, ever.
- A payment page, a social sign-in, a page that only works with scripts, a page with more than four boxes, a choice nobody has made (unticked radio buttons), a file upload, and a page over 64 kB.
- For these the screen says "This Wi-Fi needs a sign-in that Taco cannot do", shows the Mini's Wi-Fi address in the screen's largest type, and offers "Try again" and "Other Wi-Fi". If nobody answers, or the answer was "Not now", the Mini looks for another saved network in range and joins the strongest, at most three times after each start.

What to know:

- These requests carry nothing of the Mini's: no token and no saved Wi-Fi password. They hold only what the page asked for and what was typed for it. No script from a page is run.
- What is typed into a sign-in page is used once and is not saved, so a network whose sign-in times out asks again. This was the choice between the two the owner allowed.
- An agree page ticks a box only if the page insists on it, it is the only box, or it is about the rules. A box for a newsletter stays as it came.
- An https sign-in page must have a valid certificate.
- While a page stands in the way, the rest of the firmware is not told "connected" on a build for a plain http server. On the usual https build it is told, so that a wrong reading of the network cannot keep the Mini offline; a sign-in page cannot read what goes to an https server.
- `self.get_device_status` carries `wifi_portal`: `"none"`, `"accepted"`, `"signed_in"`, or `"blocked"`. Each outcome writes one log line that starts with `portal:`.
