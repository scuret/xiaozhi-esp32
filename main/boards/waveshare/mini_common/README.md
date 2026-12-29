# Mini Taco: the code every Mini board shares

The Mini Taco runs on two Waveshare boards from one branch. Everything the Mini does lives in this folder and is compiled once for each board. A board's own folder holds only what the board is made of.

| Board | Folder | Screen | Name it gives the server |
|---|---|---|---|
| ESP32-S3-Touch-AMOLED-2.16 | `../esp32-s3-touch-amoled-2.16/` | 480 x 480 | `esp32-s3-touch-amoled-2.16` |
| ESP32-S3-Touch-AMOLED-1.8, first board and V2 | `../esp32-s3-touch-amoled-1.8-mini/` | 368 x 448 | `esp32-s3-touch-amoled-1.8` |

Build either one with `firmware/build_mini.sh` in the minitaco repo: plain for the 2.16, and `BOARD=1.8` for the 1.8. A build for one board does not run on the other, and the server tells them apart by the name.

## What is here

- `mini_board.h`: the class `MiniTacoBoard`. It holds the screen sleep, the PWR key read from the power chip, the volume bars, hold to talk, the cards, the tools, the motion chip, the alarm, and the Wi-Fi screen. A board's own class inherits from it.
- `taco_character.*`, `charm_cards.*`, `mini_wifi.*`, `mini_story.*`, `mini_alarm.*`, `mini_motion.*`, `mini_game.*`, `mini_portal.*`, `mini_timer.*`, `mini_mute.*`, `mini_i2c.h`: the parts.
- `mini_logic.h`, `mini_game_logic.h`, `mini_portal_logic.h`, `mini_timer_logic.h`: every decision that needs no hardware. `firmware/test/run_mini_logic.sh` in the minitaco repo checks all four on a computer (415 checks).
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

## The visual timer, ears off, and no phone setup page (2026-12-29)

Status: builds for both boards, and the rules pass their checks on a computer. None of it has run on a board.

### The visual timer

`self.timer.show {id, seconds, label}` starts one countdown of 5 seconds to an hour, in place of any that is running. `self.timer.clear {}` ends it quietly. The Mini draws the timer itself and counts by its own clock (the time since it started, never the time of day), so the timer goes on with Wi-Fi down. The rules are in `mini_timer_logic.h`, and `mini_timer.cc` draws them.

- **How it looks.** A thick ring round a smaller taco, open at the bottom like a horseshoe. The lit part of the ring is the time left. It empties clockwise and turns from lettuce green (the first half) to the shell's gold (one fifth left) to tomato red (zero), so a child who cannot read numbers can still tell. The minutes and seconds sit in the ring's opening, with the label under them. A long label scrolls.
- **While Taco listens, talks, or shows a story picture** he is his usual size, and the timer is a small ring with the time inside it, under the left end of the status line.
- **At zero** a gold "Time's up!" banner with the label shows over everything, the ring beats between gold and tomato, he makes his happy face, and a chime plays every 2.5 seconds for 20 seconds at the volume in use. The chime waits while he is talking. The banner stays until a tap anywhere or any side button, and that tap or press does nothing else.
- **Stopping it by hand** takes two taps on the small X in the bottom right corner. The first turns the X tomato red and shows "Tap X again to stop" for 3 seconds. One stray tap never stops a timer.
- **What the server hears.** `notifications/timer {id, state, why}`, once for each timer: `done` at zero, or `cancelled` with `tap` (the X), `replaced` (a new timer), `cleared` (the tool), or `interrupted`. One result is kept, in the settings store too (`timer_res`), and sent when the line next opens. The id of a timer that is counting is also kept (`timer_run`), so one cut off by a restart or by losing power is reported as `interrupted` at the next start.
- **With everything else.** Talking works while it runs. The screen does not dim or sleep and the Mini does not switch itself off while a timer counts or chimes. A card shows over it and it goes on counting. The wake-up alarm, a game starting, holding PWR, and "off" end it with `interrupted`. It will not start while the alarm shows, a game runs, the Wi-Fi screen is open, or the Mini is "off": the tool returns the reason as an error. Opening the Wi-Fi screen during a timer covers it, and "Time's up!" still shows over the Wi-Fi screen.
- **Status.** `self.get_device_status` carries `timer`: `{id, left_s}` while one counts, and `null` otherwise.
- **What is not known.** The smaller taco is scaled by LVGL at every frame, and nobody has seen how fast that is on the board. `kTimerTacoScale` in a board's `mini_layout.h` sets his size: 256 draws him at his usual size with no scaling, and the ring then needs to be wider than he is. A notice from the device itself, such as the pairing code, shows at the bottom of the screen and would sit under the timer's time and label.

### Ears off

A switch that shuts the microphone. It is a small ear in the bottom left corner of the taco's own screen.

- **The gesture.** Hold a finger on the ear for one second. A white ring fills round the ear while the finger is down, and at one second the switch flips, a sound plays, and a large ear shows in the middle of the screen with "Ears off" or "Ears on". Letting go early, a tap, a brush, or a finger that slides off does nothing. The same hold switches the ears on again.
- **Why this gesture.** A tap would be too easy to hit by accident beside a taco that is tapped all day. A tap with a "sure?" question needs reading. A side button is not free on the 1.8. A one second hold on a fixed spot works on both boards, a small child can do it, and the story, the cards, the Wi-Fi screen, and the games all cover the ear, so it can only be reached from the taco's own screen.
- **Ears off.** The ear is a tomato red disc with a white ear and a line through it, and it stays that way beside the taco. Every try to talk (a tap on the taco, a BOOT hold) shows the large crossed ear again, so the child sees why nothing happened. All of it is drawn from arcs and lines. There are no new pictures.
- **What still works.** Cards, Taco says, stories, the alarm, timers, games, the volume, and Find my Taco. A tap still stops him talking.
- **Kept.** In the settings store (`muted`), and applied at the start before anything can listen.
- **The server.** `self.mute.set {muted}` is the same switch. `self.get_device_status` carries `muted`. `notifications/mute {muted}` is sent when the switch on the screen changes it, and waits for the line to open if it is closed. A change made by the tool is not sent back.

Every way the microphone could open, and what closes it:

1. A tap on the taco, and a tap on a story picture (`OnTacoTap`): asks `EarsOn()` first.
2. Holding BOOT (`StartHoldTalk`, at once on the 2.16 and after 300 ms on the 1.8): asks `EarsOn()` first, and sends no "held" notes.
3. "Say it" for a Wi-Fi password (`mini_wifi.cc`, `OnMic`, and the board's `listen_start`): both ask first, and a password being spoken when the ears go off is stopped.
4. `Application::StartListening` and `ToggleChatState` (`HandleStartListeningEvent`, `HandleToggleChatEvent`): return early.
5. Listening again after Taco finishes talking (the `tts` `stop` message in `application.cc`): `Application::SetDeviceState` turns every request for the listening state into idle.
6. The wake word (`HandleWakeWordDetectedEvent`, `WakeWordInvoke`): return early. The Mini build has no wake word in any case.
7. The microphone test in the old Wi-Fi setup state: that state can no longer be reached, and it returns early as well.
8. Underneath all of them, `AudioService::BlockInput`: the one line in the firmware that opens the microphone (`ReadAudioData`) refuses, the three switches that ask for sound (`EnableVoiceProcessing`, `EnableWakeWordDetection`, `EnableAudioTesting`) refuse, and the input task shuts a microphone that is open. Sound already heard is not sent.

`Application::SetMicMuted` sets 4 to 8. A question being heard when the ears go off is ended.

### No phone setup page

The base firmware's Wi-Fi setup by phone (an open network named `Xiaozhi-...` with a web page) is not in a Mini build. `CONFIG_MINI_TACO` leaves it out, and every other board keeps it.

- Left out of the program: `wifi_configuration_ap.cc`, `dns_server.cc`, `wifi_config_group.cc`, and the three web pages in `components/78__esp-wifi-connect`, `WifiManager::StartConfigAp` and the three functions beside it, `WifiBoard::StartWifiConfigMode` and `EnterWifiConfigMode`, and `boards/common/portal_settings.cc`. With them gone the linker also drops the web server (`esp_http_server`).
- `USE_HOTSPOT_WIFI_PROVISIONING` and `USE_ESP_BLUFI_WIFI_PROVISIONING` cannot be switched on in a Mini build.
- With no saved network, and when no saved network answers, the Mini opens its own Wi-Fi screen and keeps looking. A BOOT click while it starts opens the same screen. The "Use a phone" button is gone.
- Checked in the linked program with `nm`: no `WifiConfigurationAp`, `DnsServer`, `httpd_`, `StartConfigAp`, `EnterWifiConfigMode`, or `esp_netif_create_default_wifi_ap`.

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
