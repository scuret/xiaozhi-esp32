# Mini Taco: the code every Mini board shares

The Mini Taco runs on two Waveshare boards from one branch. Everything the Mini does lives in this folder and is compiled once for each board. A board's own folder holds only what the board is made of.

| Board | Folder | Screen | Name it gives the server |
|---|---|---|---|
| ESP32-S3-Touch-AMOLED-2.16 | `../esp32-s3-touch-amoled-2.16/` | 480 x 480 | `esp32-s3-touch-amoled-2.16` |
| ESP32-S3-Touch-AMOLED-1.8, first board and V2 | `../esp32-s3-touch-amoled-1.8-mini/` | 368 x 448 | `esp32-s3-touch-amoled-1.8` |

Build either one with `firmware/build_mini.sh` in the minitaco repo: plain for the 2.16, and `BOARD=1.8` for the 1.8. A build for one board does not run on the other, and the server tells them apart by the name.

## What is here

- `mini_board.h`: the class `MiniTacoBoard`. It holds the screen sleep, the PWR key read from the power chip, the volume bars, hold to talk, the cards, the tools, the motion chip, the alarm, and the Wi-Fi screen. A board's own class inherits from it.
- `taco_character.*`, `charm_cards.*`, `mini_wifi.*`, `mini_story.*`, `mini_alarm.*`, `mini_motion.*`, `mini_game.*`, `mini_portal.*`, `mini_timer.*`, `mini_mute.*`, `mini_walkie.*`, `mini_follow.*`, `mini_hop.*`, `mini_offline.*`, `mini_i2c.h`: the parts.
- `mini_logic.h`, `mini_game_logic.h`, `mini_portal_logic.h`, `mini_timer_logic.h`, `mini_walkie_logic.h`, `mini_follow_logic.h`, `mini_lift_logic.h`, `mini_radio_logic.h`, `mini_hmm_logic.h`, `mini_hop_logic.h`, `mini_offline_logic.h`: every decision that needs no hardware. `firmware/test/run_mini_logic.sh` in the minitaco repo checks them all on a computer (905 checks).
- `sounds/`: three alert sounds that take the place of the stock ones in a Mini build, and the two stored hums. `firmware/tools/gen_mini_sounds.py` in the minitaco repo makes them.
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

- **Salsa Snake** (`"snake"`). Tilt the Mini and the snake heads that way. A small tilt does nothing, the bigger of the two tilts wins, and it cannot turn straight back into itself. Each bite is one point and makes it a little faster (420 ms a step at the start, never under 170 ms). It starts at the left end of the middle row, heading right, and its first eleven steps are slower (750 ms, then 30 ms less each step), so a snake nobody steers lasts about 6 seconds on the 2.16 and 5 on the 1.8. It began in the middle at full pace and lasted 2.5 seconds, which was too short for a child to find the tilt. A wall or its own body ends the game. The field is 12 by 12 cells of 32 px on the 2.16 and 10 by 12 cells of 29 px on the 1.8.
- **Taco Stack** (`"blocks"`). Our own falling-piece puzzle: six pieces of two, three, and four tiles (Bean, Churro, Chip, Shell, Taco, Pepper) on a board 8 wide and 12 high. Tilt left or right to slide the piece, and hold the tilt to keep sliding. Tilt toward yourself to drop it fast. A tap anywhere on the field, or a click of BOOT, turns it. A full row clears. A landed piece is 10 points, and rows are 100, 250, and 450 for one, two, and three at once. Pieces fall faster every three rows. Tiles are 32 px on the 2.16 and 29 px on the 1.8.
- **Tilt is measured in degrees, from how the child holds it.** A 3, 2, 1 count comes first with "Hold me level", and the way the Mini is held when the count ends is "level" for that game: lying flat, halfway up, or upright. The motion chip gives two angles (`mini::MotionSense::Tilt`): the roll, which is how far the right edge is lowered, and the pitch, which is how far the Mini is stood up (0 on its back, 90 upright). The game steers by how far each has changed since the count ended (`mini::TiltFromLevel`). Right edge down is right. Top edge tipped away is up, and toward the child is down. The snake turns at 12 degrees and lets go at 7. A piece slides at 10 degrees (lets go at 6, and repeats faster past 22) and drops fast at 14 toward the child (lets go at 9). A wobble under those does nothing. The first version measured the pull along each edge in g. Near upright that pull hardly changes when the Mini is tipped toward or away, so on the real board, held upright, the games could not be steered. One limit is the chip's, not the game's: held upright, left and right must be turned like a steering wheel, and lying flat they must be rolled. Halfway up, either works, and 20 degrees of either reads as 14.
- **Both.** The score and the best score are at the top, and a small X at the top right leaves. A 2 second hold of PWR leaves too, and does not switch the Mini off. The end screen says "Game over" (or "Time is up!" or "Bye for now!"), the score, and "New best!" for about 3 seconds, with a chime. The taco is hidden while a game has the screen.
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
- **What still works.** Cards, Taco says, stories, the alarm, timers, games, the volume, and Find my Taco. A tap still stops him talking (and with the ears off it opens nothing).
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

## How loud it plays (2026-12-29)

Status: builds for both boards, and the scale and the filter pass their checks on a computer. Nobody has heard it on a board, and nobody has measured either speaker.

The owner said the Minis were not very loud. This is the whole path from the server's sound to the speaker, and what was changed.

### The path

1. The server sends Opus at 16 kHz. The firmware decodes it to 16-bit samples and Espressif's rate converter brings them to 24 kHz, the rate both codecs run at. No software gain or volume multiply touches the samples. (The converter should not change the level. That has not been measured.)
2. The taco's mouth reads the samples (`TacoCharacter::HearOutput`), unchanged.
3. `mini::SpeakerHighPass` (`mini_logic.h`) takes out the bass. This is new.
4. The codec library (`esp_codec_dev`) hands the samples to the ES8311 over I2S. The volume is not applied to the samples. It is the ES8311's DAC volume register (0x32): 0xBF is 0 dB, the DAC's full scale, each step is half a decibel, and above 0xBF the chip multiplies the samples and clips the loud ones.
5. The ES8311's output is already set to drive a load (register 0x13 is 0x10), its equalizer is bypassed, and its range compressor is off. Waveshare's own code sets the same.
6. An NS4150B class-D amplifier drives the speaker. On both boards it runs from the 3.3 V supply, is switched on by GPIO 46, and has a 150k resistor in each input, which Waveshare's board file for the 2.16 gives as 6 dB of gain (its file for the 1.8 gives no figure, and the parts are the same).

### The volume scale

`mini::ChipVolume` turns the Mini's volume (0 to 100) into the codec library's number, and `mini::SpeakerDb` says how far below full scale that plays. 100 is the DAC's full scale on both boards, and nothing is above it.

The server's volume button has five levels, evenly spread from 25 to the grown-up's limit. The limit is 80 unless the grown-up moves it.

| Limit | Level 1 | Level 2 | Level 3 | Level 4 | Level 5 |
|---|---|---|---|---|---|
| 80 (sends 25, 39, 53, 66, 80) | 18 dB down | 14 | 10 | 6 | 2 |
| 100 (sends 25, 44, 63, 81, 100) | 18 dB down | 12.5 | 7 | 2 | 0 |

Before this change the 2.16 played those levels 22.5, 18.5, 14, 10, and 6 dB down with the limit at 80. The 1.8 played them 19, 15, 10.5, 6.5, and 2.5 dB down, and with the limit at 100 its loudest level was 3.5 dB above the DAC's full scale. That was because its codec class told the library the amplifier ran from 5 V, and the library lifts the DAC to match. The 1.8 now says 3.3 V (`AUDIO_CODEC_PA_VOLTAGE` in its `config.h`), as the 2.16 always did.

So with the limit at 80 the 2.16's loudest level is 4 dB louder than before and the 1.8's is half a decibel louder. Setting the limit to 100 on the admin page adds 2 dB more on both.

### The high-pass

A second-order Butterworth high-pass at 350 Hz (`kSpeakerCornerHz`), applied to everything played: speech, the chimes, and the alarm. It is 3 dB down at 350 Hz, 1 dB down at 490 Hz, a quarter of a decibel down at 700 Hz, 12 dB down at 175 Hz, and 22 dB down at 100 Hz.

Why: the speakers are tiny. The 1.8's schematic gives 12 by 10 mm, 8 ohms, 1 W, and the 2.16's does not say. A speaker that size makes almost no sound below several hundred hertz, but the amplifier still pushes the cone and draws the current. Bass is where a small speaker buzzes, where it can be damaged at full volume, and where a 3.3 V supply sags. The filter makes nothing louder by itself. It makes full scale safer to use.

Cost: in the build it is about 35 instructions a sample, all in the chip's own float unit, with no library call. At 24,000 samples a second that is roughly 1 percent of one core, or half a millisecond for each 60 ms of sound. That is counted from the build's machine code. It has not been timed on a board.

Two things to know:

- Three of the stock sounds are almost all bass: the error sound (`exclamation`, around 63 Hz), the server's alert sound (`vibration`, around 175 Hz), and the low battery sound (around 100 to 160 Hz). They lose 10 to 15 dB. This speaker could barely play them before. They need replacing with sounds pitched above 500 Hz. The chimes the Mini uses for the alarm, the timer, Find my Taco, and the volume button (`success` and `popup`) sit at 520 to 830 Hz and lose about half a decibel.
- `SpeakerHighPass(rate, 0)` switches the filter off, to compare by ear.

### Not done, and why

- **No gain above full scale**, in the chip or in software. It is the only loudness left in the firmware, and it clips whatever is already loud. The clean way to use it is on the server, which can make quiet speech louder without clipping the loud parts.
- **The ES8311's range compressor** (registers 0x34 and 0x35) could do the same inside the chip. Waveshare's code does not use it, and its behavior on speech is not known here.
- **The ES8311's own equalizer** could hold the high-pass. The data sheet does not give the number format of its coefficients, so the filter is in software, where it is tested.

### Listen for these on a real board

At the loudest level, with the limit at 80 and then at 100: speech that crackles or sounds torn on loud words (the amplifier or the speaker is past its limit), a buzz or rattle from the case, the screen flickering or dimming in time with the sound, and a restart (the 3.3 V supply is sagging). If any of them happens, say at which level. If speech sounds thin, the corner can come down.

## The walkie-talkie (2026-12-29)

Status: builds for both boards, and the rules pass 98 checks on a computer. It has never run on a board, and the server's side is not written yet.

Two Tacos talk through the server, one side at a time: hold to talk, let go to listen. The server decides who may call whom, relays the sound, and ends the call. The Mini is the screen, the button, and the microphone. The rules are in `mini_walkie_logic.h`, `mini_walkie.cc` draws them, and each board's sizes are in its `mini_layout.h` (`kWalkie...`).

### What the server sends

| Tool | What the Mini does |
|---|---|
| `self.walkie.ring {id, name}` | Shows "<name> is calling", lights the screen, and chimes every 2.5 seconds for 30 seconds. An error when the ears are off, the Mini is off, starting, or updating, the alarm shows, a game runs, the Wi-Fi screen is open, or another call is on. |
| `self.walkie.calling {id, name}` | Shows "Calling <name>..." with a red Cancel. No chime. |
| `self.walkie.open {id, name}` | Shows the call screen. Only for a call that is ringing or being made here. |
| `self.walkie.floor {id, who}` | `who` is `me`, `them`, or `none`. On `them` the microphone shuts at once. |
| `self.walkie.close {id, why}` | Ends the call with one kind line for 2 seconds. `why` is `ended`, `declined`, `no_answer`, `busy`, `unavailable`, `time_up`, or `limit`. Always true. |

- An id is `w` and 12 hex characters. A name is cut to plain ASCII, 24 bytes, and an empty one becomes "A friend".
- Every tool is safe to send twice. The same `ring`, `calling`, or `open` again changes nothing and is true.
- `open` and `floor` for a call the Mini does not have answer with an error ("No such call." or "That call has ended.") and change nothing. `close` for one is true and changes nothing. A call that has ended here can never be opened or rung again.
- The status report has `walkie: {id, state}` with `calling`, `ringing`, or `open`, and `walkie: null` otherwise.

### What the Mini sends

`notifications/walkie {id, event}`, where the event is `answer`, `decline`, `cancel`, `hangup`, `talk_start`, or `talk_stop`.

- Answer sends `answer` and waits for `open`. If `open` does not come in 8 seconds the Mini sends `hangup` and shows the "ended" line.
- No thanks sends `decline`, and Cancel sends `cancel`. Both go straight back to the taco with no line.
- End sends `hangup` and shows "Bye for now!".
- The Mini also stops by itself, as a backstop for a server that went quiet: a ring ends 33 seconds after it began (nothing is sent), and a call being made ends after 45 seconds (`cancel` is sent).

### Talking

Holding the big button, or BOOT, during an open call:

1. The Mini sends `talk_start`.
2. It opens the microphone the way a held question does: the usual `listen start` in manual mode, then sound. It does not wait for `floor: me`.
3. On letting go it sends `listen stop`, then `talk_stop`.

- The server must treat sound from a Mini in an open call as sound for the friend, and must not start a turn for Taco on `listen stop`.
- No "the button is held" notes (`notifications/hold`) are sent during a call, and no `abort` is ever sent.
- If the server answers `floor: them`, the microphone shuts at once and the Mini sends `listen stop` and `talk_stop`.
- The friend's voice arrives as an ordinary `tts start`, sound, and `tts stop`. The Mini drops sound that comes before `tts start`, and it needs `tts stop` to open its microphone again.
- While a voice plays, or the floor is `them`, holding shows a gold ring and "Wait for <name>" and opens nothing. So a child cannot cut a friend off.
- The call screen covers the taco, so his lips do not move for a friend's voice.

### What ends or blocks a call here

- Ears off: `ring` is an error. A call the child asked Taco to make still shows, but its microphone never opens: holding shows the crossed ear. Switching the ears off during a call sends `hangup` (or `decline` or `cancel`, by the state) and returns to the taco.
- The wake-up alarm, a held PWR, and "off" do the same.
- The line to the server closing shows the "ended" line. The Mini looks about once a second.
- A call takes every touch on the screen: a tap cannot reach the taco, a card, or the ear, and no question for Taco can begin. A tilt game cannot start during a call.
- A timer goes on counting behind a call. A card or a story picture that arrives waits under it.
- The screen stays lit for the whole call, and the Mini does not rest on battery during one.
- Nothing about a call is saved. After a restart there is none.

### Check these on two real boards

1. Ask Taco on one Mini to call the other. The caller shows "Calling ..." with Cancel, and the other rings with the taco small and happy between the words and the buttons.
2. Let it ring from a dark screen and from a dim one: the screen lights, and the chime repeats at the volume in use.
3. Press Answer. Both show the call screen within a second or two.
4. Hold the big button and talk: it turns green with a beating ring, and the friend's Mini turns dark with a gold speaker and waves. Listen for the first word: the microphone opens a moment after the press.
5. Let go. Listen for the last word arriving whole, and check the friend's button turns blue again when the sound ends.
6. Do the same with BOOT held, on both boards.
7. Hold while the friend talks: the gold ring and "Wait for ..." show, and the friend is not cut off.
8. Tap End quickly: "Hold to end" shows and the call goes on. Hold it for half a second: both show a kind line and return to the taco.
9. No thanks, Cancel, and an unanswered ring: each side shows the right screen and line.
10. Switch the ears off with the ear on the taco screen, then ring that Mini: the caller is told it is unavailable. During a call the call covers the ear, so switch the ears off from the admin page: the call ends on both sides.
11. Pull Wi-Fi from one side during a call: both end, and neither is left on the call screen.
12. Start a timer, then a call: the timer is still right after the call.
13. On the 1.8, check the two incoming buttons can be hit by a small finger. Its touch has been reported as a little off.

## The follow-up window, pick up to wake, and three new sounds (2026-12-29)

Status: builds for both boards, and the rules pass 90 new checks on a computer. None of it has run on a board.

### The follow-up window

After Taco finishes a spoken answer that ends with a question, the Mini opens its microphone by itself for a few seconds, so the child can reply without tapping again. After any other answer no window opens, and the child taps or holds the button to speak (changed 2026-12-30: before that, a window opened after every answer). The rules are in `mini_follow_logic.h`, the ring is `mini_follow.cc`, and the part that needs the line and the microphone is in `main/application.cc` (`StartFollowUp`, `PromoteFollowUp`, and the `tts` messages).

- **The setting.** `self.followup.set {seconds}`: 0 is off, and 3 to 8 is on (1 and 2 become 3, more than 8 becomes 8). It is kept in the settings store (`followup`) and starts at 0, so nothing changes until the server sets it. `self.get_device_status` carries `followup_s`.
- **When a window opens.** After a `tts start` that did not say `"followup": false`, with at least three packets of sound in it, ended by a `tts stop` that did not say `"followup": false` either, and not by the child's tap. The server reads the answer's last sentence and says on the `tts stop` whether it asked a question: only the server knows that, and only once the answer is whole. A refusal for this reason logs `follow-up: not opened (he did not ask a question)`. The window opens when the Mini is back at rest with nothing else on the screen.
- **What blocks it.** A card, a timer (counting, chiming, or "Time's up!"), a game, a call, a story picture with two choices, the Wi-Fi screen, the alarm, ears off, a dim or dark screen, "off", lying face down, Find my Taco, and a closed line. A story picture with no choices does not block it. Nor does the bedtime look: the Mini leaves bedtime to the server, which is expected to set the length to 0 for wind-down. Each refusal writes one log line that starts with `follow-up:`.
- **One answer, one window.** Each spoken answer opens one window at most. A silent window is followed by nothing, so two windows never open in a row with nothing said between them.
- **Six in a row.** After six windows in a row with no tap and no button between them, no more open until the child taps or presses. This is our own addition: a voice on a television could otherwise keep Taco answering all night.
- **How the microphone opens.** The Mini waits for the speaker to finish (the firmware's own "playback drained" event, at most 3 seconds), then sends the usual `listen start` with one more field, `"followup": true`, and starts sending sound. The mode on the wire is `manual`, the same as after a tap: on this firmware the server ends a tapped question at a pause, and "manual" only means that the Mini goes back to rest after the answer. The decision is made on the main task and the window is timed on the screen's task, so the window is only believed to have ended elsewhere once the main task has said the listening started (`FollowUp::Started`). Without that, a tick in between could forget the window and leave the microphone open with nothing to close it.
- **The mark.** A soft green ring breathes round the ear in the bottom left corner for as long as the microphone is recording. It follows the microphone, not the intent: it lights only once two 60 ms frames of sound have really been captured after the speaker finished (`kFollowRingAfterFrames`, `FollowCapturing`), and it goes out the moment the listening ends, whoever ended it. Those first frames are sent like the rest, so a word begun as the ring appears is whole. When the server ends a window, it sends an empty `tts start`, `tts stop` pair, and that puts the ring out. The status line says "Listening" as it does after a tap. The ring's size is in each board's `mini_layout.h` (`kFollowRing`, `kFollowRingWidth`).
- **How it closes.** The firmware has a voice detector (Espressif's AFE with the WebRTC detector, which every Mini build includes), and the window uses it. With no voice for the set seconds, the Mini sends `listen stop` and rests. The detector is not believed for the first 400 ms, when it may hear the speaker's tail. Once it hears a voice, the question is the server's to end at a pause, as after a tap, and the Mini itself closes the window only after 8 seconds of quiet, or 30 seconds in all.
- **A tap or BOOT during the window.** In a window where nothing has been heard, either one makes it an ordinary question: the Mini sends `listen stop`, then a plain `listen start`, and goes on listening with the microphone open. BOOT then sends its "held" notes as always. A tap after the child has begun to speak sends the question now, as a tap does while he listens.
- **The screen's minute.** A window in which nothing is heard is not use. It does not restart the minute before the screen dims, and it does not hold off the stock power timer. A Mini left alone dims one minute after Taco stopped talking, and switches off on battery when it would have.
- **Battery.** For each spoken answer the microphone, the voice processing, the Opus encoder, and the Wi-Fi sending run for the set seconds more. At 5 seconds and twenty answers a day that is under two minutes of extra listening a day. Nobody has measured the current.

What the server must send or put up with:

- `"followup": false` on every `tts start` that must not be followed by a window, and `"followup": false` on the `tts stop` of an answer that did not end with a question. Without the field on both, a window is allowed.
- A `listen start` with `"followup": true` and `"mode": "manual"`. If the turn holds no words the server stays silent. It may still send the empty `tts start`, `tts stop` pair: that pair holds no sound and never opens a window.
- A `listen stop` arriving after the server has already ended the question at a pause, when its answer is slow. It should be ignored, as it is today.
- A `listen stop` and a plain `listen start` back to back, when the child taps or holds BOOT in a window.
- A `listen stop` with no `listen start` before it, when BOOT is pressed and let go in the moment the window still waits for the speaker to finish.
- No `listen start` at all, when something blocked the window.

### Pick up to wake

When the screen is dim or dark, lifting the Mini lights it. The rules are in `mini_lift_logic.h`, `mini_motion.cc` feeds them from the motion chip 20 times a second, and `OnLift` in `mini_board.h` decides whether the screen may light.

- **What a lift is.** The Mini was still for 1.5 seconds. Then one of two. A push (the pull on the chip leaves 1 g by 0.06 g or more) and a tilt of 25 degrees or more from how it rested. Or a clear tilt alone, 40 degrees or more, with no push: a gentle hand. Either tilt is held for a quarter of a second with the pull back within 0.08 g of 1 g, all within 3 seconds of leaving rest. Leaving rest is a reading that is not still, or a turn of 10 degrees from how it rested. After a lift, or after 3 seconds of movement with no lift, nothing counts until it has been still again.
- **What is not.** A bump on the table has no tilt. A car's shaking is never still, and a turn or a brake pushes sideways, which makes the pull larger than 1 g and so is not a tilt. A pocket on a walk is never still. Lifted and kept flat has no tilt. Turning it over slower than about 10 degrees a second takes too long.
- **Changed on 2026-12-30.** The first numbers needed a push of 0.12 g every time. A simulation saw a brisk lift 20 times in 20 and a gentle one 0 times in 20. What is weaker now: almost any handling counts as the push, a turn of 40 degrees inside 3 seconds counts with no push at all, and a pocket whose owner sits down or stands up can count. The table bump, the car, and "kept flat" are as strong as before. A wrong lift costs a lit screen for a minute, and the two unused lifts rule below still stops a run of them.
- **What you see.** A lift only lights a screen that is dim or dark. The screen dims after a quiet minute, so in the first minute after use a lift shows nothing at all. To try it, leave the Mini alone until the screen dims, then pick it up.
- **Two unused lifts.** A lift can still count once each time someone carrying it stops and starts. So after two lifts in a row that lit the screen and were followed by no touch and no button, lifts stop lighting it until someone touches it or presses a button.
- **Not use.** A lift lights the screen and starts its minute, but it is not counted as use (`mini::ScreenSleep::Lift`). It does not keep the line open, and it does not hold off the stock power timer. A screen that had gone dark goes dark again a minute after an unused lift. A shake on a screen that a lift lit does not count as use either.
- **Never.** While the Mini is "off", while the bedtime look is on, and when the setting is off. Ears off makes no difference.
- **The setting.** `self.lift.set {on}`, kept in the settings store (`lift`), on unless switched off. `self.get_device_status` carries `wake_on_lift`. It works with shake and tilt play switched off.
- **On battery.** The Mini switches itself off a few minutes after its last use, as before. A Mini that is off cannot feel a lift: PWR starts it. So on battery this wakes a dim screen, and on the charger a dim or dark one.
- **The chip's own interrupt is not used.** Neither board's `config.h` names a pin for it, and Waveshare's page for the 1.8 does not say where it goes. The firmware already reads the chip 20 times a second with the screen dark, and the processor never sleeps in this build, so an interrupt would save nothing today. It would matter only with light sleep, which this firmware does not use.
- Every number is a starting value. Nobody has lifted a board with this on it.

### Three new sounds

The stock error sound (`exclamation`), server alert sound (`vibration`), and low battery sound are nearly all bass, and the speaker's 350 Hz high-pass leaves almost nothing of them. A Mini build now carries its own three, in `sounds/`.

| File | Used for | Notes | Sounds for | Peak |
|---|---|---|---|---|
| `exclamation.ogg` | an error | A5 then E5 (880, 659 Hz), a gentle falling pair | 0.57 s | -3.1 dBFS |
| `vibration.ogg` | the server's alert | two short pips on C6 (1047 Hz) | 0.29 s | -3.0 dBFS |
| `low_battery.ogg` | low battery | B5, G5, E5 (988, 784, 659 Hz), slow and going down | 0.93 s | -2.9 dBFS |

- Each note is a sine with one quiet overtone an octave up, a 12 ms soft start, and a fade. At least 99.8% of each sound's energy is between 600 Hz and 3 kHz, and 0.01% or less is below 350 Hz.
- They are our own, written out by `firmware/tools/gen_mini_sounds.py` in the minitaco repo. Nothing is copied from any product. The script also checks them, and `--check` checks the files without writing.
- The format is the stock sounds' own: Ogg Opus, mono, 16 kHz, 60 ms packets, 16 kbit/s. The peak matches the stock success chime.
- `main/CMakeLists.txt` embeds a file in `sounds/` in place of the stock file with the same name when `CONFIG_MINI_TACO` is on. The code still says `Lang::Sounds::OGG_EXCLAMATION` and so on. Every other board keeps the stock sounds.

### Check these on a real board

1. Start the Mini and look at the log for `Motion chip found`. Ask Taco something: the answer plays and nothing new happens, because the window is off until the server sets it.
2. Set the window to 5 seconds on the server. Ask something he answers with a question of his own ("Ask me a riddle"). When he stops talking, the green ring breathes round the ear, with no cut-off last word and no ring before he has finished.
3. Say nothing. The ring goes after about 5 seconds, Taco says nothing, and no second ring comes.
4. Ask again, and answer him inside the window without tapping, starting the moment the ring lights. He answers with your first word whole, and the ring comes back only if he asked another question. Then ask something he answers with a plain statement: no ring, and `follow-up: not opened (he did not ask a question)` in the log.
5. Play his own voice loudly near the microphone at the moment the window opens. The log should not say a voice was heard in the first moment. If the window often runs 8 seconds with nobody talking, the detector is hearing the room: say so.
6. Tap him during an empty window, then talk: an ordinary question. Do the same with BOOT held, on both boards.
7. With a card showing, a timer running, a game, the ears off, and the Mini face down: no ring after an answer, and a `follow-up: not opened (...)` line in the log.
8. Leave him alone after an answer: the screen dims a minute after he stopped talking, not later.
9. Let the screen dim on a table (a quiet minute: a lift does nothing visible before that). Bump the table: it stays dim. Lift it straight up and keep it flat: it stays dim. Pick the Mini up gently and look at it: it lights within about half a second. Put it down, let it dim, and pick it up from standing on its edge.
10. Let it dim, lift it twice a minute apart without touching the screen: the third lift does nothing. Touch the screen, let it dim, and a lift works again.
11. Carry it dim in a pocket for a walk, and ride with it in a car. Count the `screen awake (picked up` lines in the log: there should be two at most.
12. Switch the bedtime look on, let the screen dim, and lift it: it stays dim. Hold PWR on the charger for "off", and lift it: it stays dark.
13. Switch `wake_on_lift` off on the server and lift a dim Mini: nothing. Switch it on again.
14. Hear the three sounds at the usual volume: pull the Wi-Fi so an error shows (the falling pair), send an alert from the server (the two pips), and let the battery run under the stock warning (three notes going down). Each should be clear and none harsh.

## Voice interrupt, live calls, and the motion reading (2026-12-30)

**Voice interrupt was removed on 2026-12-31.** A voice never stops Taco now, on any board. Everything in this section about voice interrupt, `mini_barge_logic.h`, `self.interrupt.set`, `notifications/interrupt`, and the `interrupt` field describes code that is gone. It is kept as history. Live calls and the motion reading are unchanged. See "A voice never stops Taco" at the end of this file.

The first build with these features installed and started on a real 2.16 on 2026-12-30. Talking over Taco did nothing there, and the server saw no attempt. The voice interrupt below is the rule and the numbers as changed that evening, and the changed version has not run on a board. Live calls and the motion reading have not been tried on a board. Every number is a starting value.

Both features needed echo cancelling (live calls still do), and only the 2.16 has it: its second codec chip (ES7210) records what the speaker is sent, and Espressif's canceller takes that out of the microphone. Each board's `mini_layout.h` says so with `kHasEchoCancel` (2.16 true, 1.8 false). A board without it registers neither tool below, and that is how the server knows. (Since 2026-12-31 no board registers `self.interrupt.set`. A 2.16 still registers `self.walkie.live`.) Nothing about the 1.8 changes.

### Voice interrupt (removed 2026-12-31)

While Taco speaks an ordinary answer, the microphone stays open with the canceller on. The cleaned sound is looked at on the Mini and sent nowhere. When `mini_barge_logic.h` says a child is talking, the Mini:

1. sends `abort`, and drops the rest of the answer it holds,
2. sends `listen start` with `"mode": "manual"` and `"interrupt": true`,
3. sends the sound from the last 600 ms (`kBargeKeepPackets`, 10 packets) and goes on listening, as after a tap. The server ends the question at a pause.

The numbers are `BargeTuning` in `mini_barge_logic.h`. The server sets them through `self.interrupt.set`, so tuning needs no new firmware. `on` is kept in settings. The numbers are kept in memory only: after a restart they are the starting values until the server sends its own, and one left out of a call goes back to its starting value. `BargeTuned` keeps each inside its range, so a wrong number cannot make the Mini deaf for good or stop him at every breath.

| What | Argument of `self.interrupt.set` | Starting value | Range |
|---|---|---|---|
| The cleaned microphone must be at least this loud | `min_db` | -38 dB below full scale | -60 to -10 |
| ... and this far above what is left of Taco's voice | `over_db` | 8 dB | 3 to 30 |
| How long speech must last | `sustain_ms` | 300 ms | 120 to 1500 |
| The longest gap in it (always shorter than the speech) | `gap_ms` | 150 ms | 60 to 500 |
| Nothing counts this long after an answer starts | `settle_ms` | 500 ms | 200 to 3000 |
| The voice detector must agree | `vad` | true | |
| What is left of his voice before anything is learned (cleaned minus played) | `leak_start_db` | -20 dB | -60 to 0 |
| How fast that estimate may climb after the settle | `leak_rise` | 6 dB a second | 0 to 60 |
| How fast it may fall | `leak_fall` | 3 dB a second | 0 to 30 |
| Its floor | `leak_floor_db` | -50 dB | -80 to -10 |

Four numbers stay fixed in the header: a played level still counts as playing for 300 ms (`kBargePlayHoldMs`), two interrupts in a row with no words lock it (`kBargeMisses`), the settle may lower the estimate carried from the last answer by 6 dB at most (`kBargeSettleDropDb`), and the sound sent begins 10 packets back (`kBargeKeepPackets`).

What was wrong in the first version: the estimate of his leftover voice jumped up at once to any frame that did not count, the child's own first syllable included, so each frame of a rising voice set the bar above itself and an ordinary voice could never clear it. The fixed floor of -32 dB was also above about half of real tapped questions. The estimate is now learned in the first `settle_ms` of each answer and climbs slowly after that.

- The canceller's own voice detector must say "speech" on each frame that counts, unless the server sent `vad: false`.
- It is off for a line the server marks (`tts start` with `"followup": false` or `"interrupt": false`): pause and limit lines, announcements, a timer's "Time's up", anything that is not an answer. It is also off with the ears off, in "off" on the charger, while the alarm shows, a timer chimes, a game, a call, a card, or the Wi-Fi screen is up, in the bedtime look, during a Find chirp, and face down. `WhyNoBarge` in the logic header is the whole list, and the log line `voice interrupt: not for this answer (...)` names the reason.
- Two interrupts in a row that ended with no answer (fewer than 3 packets of speech came back) lock it until someone touches the screen or a button. A television must not keep cutting him off.
- `self.interrupt.set {on}` is the grown-up's switch, kept in settings as `interrupt`, on by default. The status report has `interrupt` on a board that can.
- After an interrupt the child's words are the next turn. The follow-up window does not open on top of it: the Mini is already listening, and the answer that follows gets its window as usual.
- **The note to the server.** After each answer, and when a stop is decided, the Mini sends `notifications/interrupt` (`BargeNoteJson`): whether it was armed and the one fixed word for why not, whether a voice stopped him, whether the echo canceller was running, how long it looked, frames heard, called speech by the detector, and counted, the longest run, the levels (loudest, mean, played, left over), how close a frame came to the bar, and the numbers in force. Numbers and one fixed word only: never sound, never words. Before this the same facts went only to the serial port, so a failed try left nothing to read without a cable.
- **No stale sound.** When an answer ends without a stop, the microphone sound kept back while he talked is dropped. Left in the queue, up to 600 ms of it was sent as the start of the next question or follow-up window.
- The serial log has counts and levels only: `voice interrupt: a voice stopped him (N frames heard, N counted, loudest -19 dB, his own voice left over -41 dB under what is played)`, and `voice interrupt: not needed (...)` with the same numbers after an answer nobody stopped. Never sound or words.

Cost: the audio front end (about 46 kB of internal memory and 0.9 MB of PSRAM by Espressif's table) was already allocated with the canceller in it, so memory does not change. What changes is that it now runs while Taco speaks: Espressif gives about 48% of one core on an ESP32-S3 for this front end, where before the microphone path rested during speech. The taco's lips and face draw on the other tasks at the same time, so watch for stutter in the animation or the voice. Speaking time costs more battery for the same reason. Nobody has measured either.

### Live calls

A call between two Minis that both have echo cancelling is live: both talk and hear at once. The server asks each with `self.walkie.live {id, on}` right after `self.walkie.open`, and only when both say yes does it go live. If either cannot, the call is one side at a time, exactly as before.

- An error when there is no such call, the call has ended, or the ears are off. A talk that was being held ends first (`talk_stop` is sent).
- Live: the server holds one `tts start` open for the whole call. The Mini stays "speaking", plays the friend, and sends its microphone the whole time as plain sound, with no `listen start` and no `talk_start`. `self.walkie.floor` is ignored.
- The screen says "Live call. Hold to mute", with the same red End. Holding the big button (or BOOT) mutes this side and the line reads "Muted. Let go to talk". The mute is local: packets are dropped on the Mini, and nothing is sent to say so.
- `self.walkie.live {on: false}` goes back to one side at a time. `self.walkie.close` ends a live call like any other.
- The voice interrupt is off during a call. (Removed 2026-12-31: there is none at any time.)

### The motion reading in the health report

`health.motion` in the status report: `ok`, `errors` (failed reads in a row, 0 to 20), `x`, `y`, `z` in g, `roll` and `pitch` in degrees, `lean` in whole degrees, `face_down`, and the board's `up_axis` and `sign` (`MOTION_UP_AXIS`, `MOTION_SCREEN_SIGN`). `MotionHealthJson` in `mini_logic.h` writes it, and the computer checks cover its exact shape. With shake play and pick up to wake both off, the chip is still read about once a second so the reading is never stale.

### Check these on real 2.16s

Items 1 to 6 were for the voice interrupt, removed 2026-12-31. Skip them. Items 7 to 10 stand.

1. Ask for a long answer and say "Taco, stop" or a new question over it at arm's length, at volume 3 and at volume 5. He should stop within half a second and answer the new question. Read the `voice interrupt:` lines for the levels.
2. Let him talk through a long answer in a quiet room and say nothing. He must never stop by himself. If he does, the canceller leaves more of his voice than the numbers assume: have the server raise `over_db` or `min_db`.
3. Cough once, clap, and shut a door while he talks: no stop. Play a television near him: at most two false stops, then `two in a row held no words. Off until the Mini is touched.` in the log.
4. If he never stops for a voice, read the note the server logged for that answer. Not armed with the word `off` means the server switched it off. The echo canceller not running is a firmware fault. A `loudest` under `min_db` while you talked means `min_db` is too high for this microphone. A frame that came within a few dB of the bar means `over_db` or `min_db` is that much too high. The 2.16's microphone gain is 30 dB, and his own voice may clip the microphone: if `left over` stays near -20 dB, the canceller is not converging. `counted` at 0 with a loud `loudest` means the voice detector never said "speech".
5. Watch the lips and listen for clicks in his voice while he talks with the interrupt on. Compare with it off (`self.interrupt.set {on: false}`).
6. With the alarm ringing, a timer's "Time's up", a game, the ears off, the bedtime look, and face down: talking does nothing.
7. Call one 2.16 from the other. Both screens say "Live call". Talk at the same time in two rooms. Listen for your own voice coming back (echo) and for howling with the two in one room.
8. Hold the big button in a live call: the friend stops hearing you, and you still hear them.
9. Hang up from each side in turn. Call a 1.8 from a 2.16: one side at a time, as before.
10. Open the Health page: the motion reading shows flat on a table (z near 1 or -1), then tilted.


## A weak sender, healed (2026-12-30)

One real Mini 2.16 could see its Wi-Fi at a strong signal and never join it, or a phone's hotspot. Every request to
join went unanswered: the driver logged `auth -> init` again and again and `WiFi disconnected, reason: 2` (auth
expired). That happens before the password is checked. The board hears well and is not heard back at full sending
power. Two other boards of the same model join the same network at full power, so it is this unit, not the model.

`mini_radio.cc` watches the Wi-Fi events, and `mini_radio_logic.h` holds the rule, which is checked on a computer:

- While nothing has joined since the start, every 2 unanswered joins in a row (`kRadioUnanswered`) move the sending
  power to the next in a ring: full power, 13 dBm, 8.5 dBm, and round to full again (`kRadioRing`).
- A join at a power this start moved to is kept for the next start, in the Wi-Fi library's own setting
  (`wifi` / `max_tx_power`), which it reads before its first try. Full power is kept by removing the setting.
- Any other failure (a wrong password, no such network) is not counted and breaks the run.
- Once anything has joined, nothing moves until the next start.

The ring is the way back. A Mini whose kept power stops working goes round to full power by itself.

Proven on that board: two joins unanswered at full power, power moved to 13 dBm, joined on the next try, and the
setting was kept. Not tried: the lowest step, the way back to full power, and a Mini 1.8.

A Mini at the very edge of its Wi-Fi's range can also see unanswered joins. It may settle on a lower power than it
needs. It stays online if it does, and the ring takes it back up if that power stops working.

The log line to look for over USB: `MiniRadio: 2 joins unanswered, sending power moved from 0 to 52`.

## The stored "hmm", the hop counter, and offline (2026-12-30)

Three things, all built and checked on a computer. None has run on a board, and every number below is a starting
value.

### The stored "hmm"

The server used to send a short "hmm" as speech while Claude thinks. The Mini can now play its own, the moment a
question ends. It is a soft synthetic hum that glides between two notes, about 0.4 seconds long. It is not Taco's
voice: nothing here can make his voice, so say so plainly to anyone who asks. Two are stored (`sounds/hmm_1.ogg`
rises, `sounds/hmm_2.ogg` falls) and they take turns. `firmware/tools/gen_mini_sounds.py` in the minitaco repo makes
and checks them (under 0.6 s, at -12 dBFS, between 400 Hz and 3 kHz, no click at either end).

- `self.hmm.set {on}` switches it. It is off at every start and is not kept.
- The Mini learns a question ended in two ways. It ended it itself (a tap, the button let go, its own pause
  detector). Or the server ended it at a pause: the server's thinking face arrives while the Mini still listens,
  and `Application` takes that as the sign. Both call `SetListenEndHook`.
- `mini_hmm_logic.h` decides. `HmmWanted`: only when switched on and the Mini's voice detector heard a voice in that
  listening, so a follow-up window that heard nothing never hums. Then the Mini waits `kHmmDelayMs` (150 ms) and
  asks `HmmBlocked`: no hum if his answer has started, or in a call, a game, a hop count, the alarm, the Wi-Fi
  screen, "Time's up!", Find my Taco, the bedtime look, with the ears off, on a dark screen, or when "off".
- The hum is allowed to end. For `kHmmKeepMs` (460 ms) after it starts, `AudioService::ResetDecoder` does nothing, so
  an answer that starts in that time is queued behind the hum. The two never sound together and the hum is never
  cut in the middle. The cost: his first word can be up to 0.4 seconds later than it would have been.
- The Mini cannot know what the server knows about one turn (a sensitive word, the setup talk, a line the server
  speaks itself while a slow model thinks). The server switches the hum off for those with `self.hmm.set`.

### The hop counter

`self.hop.start {target 1..50, seconds 5..120}` shows a big number, and the Mini counts hops from the motion chip
while the child holds it. `self.hop.stop {}` ends it. One note follows every count:
`notifications/hop {count, target, ms, reason}` with reason `target`, `time`, `stopped` (the X or a side button), or
`interrupted` (a call, the alarm, a card, a dark screen, "off", a game, another count, or the server's stop). A
note that cannot be sent within `kHopNoteKeepMs` (30 s) is dropped, and nothing is owed after a restart.
`self.hop.start` answers at once: true, or one of these: "The Mini is switched off.", "A call is on.", "The
wake-up alarm is showing.", "The Wi-Fi screen is open.", "A game is running.", "A card is waiting for an answer.",
"The Mini is not ready yet.", "The motion chip is not answering, so hops cannot be counted."

The rule is `HopCounter` in `mini_hop_logic.h`. It reads the size of the pull in g, every `kHopReadMs` (20 ms) while
a count runs. One hop is a push (`kHopPushG` 1.25 g or more), then air within `kHopPushWindowMs` (450 ms) of it (under
`kHopAirG` 0.55 g for `kHopAirMinMs` 90 ms to `kHopAirMaxMs` 700 ms), then a landing (`kHopLandG` 1.60 g or more
within `kHopLandWindowMs` 250 ms). A landing is also the push of the next hop. Two hops are never counted within
`kHopRefractoryMs` (250 ms), and readings more than `kHopGapMs` (200 ms) apart start the rule over.

What that keeps out: walking (no air), shaking (the dips are too short), tilting (the pull stays near 1 g), setting
it down (no air), a drop (no push), and a long fall or a throw (air too long). What it gets wrong, honestly: tossing
the Mini up and catching it hard counts, slow hard pumping of the arm about twice a second can count, running may
count, and a very soft landing is missed.

The screen is `mini_hop.cc`: the count in bars 150 px tall (132 on the 1.8), a ring for the time left in the
timer's colors, "of 10" under the number, and an X in the top right corner. The taco is not on it. Only the X and
the side buttons end a count early. A touch anywhere else does nothing, because a hand that holds a hopping Mini is
on the glass all the time. Each hop plays the short pop sound. The last number stays `kHopEndShowMs` (2.5 s), or
until Taco speaks. The sizes are `kHop...` in each board's `mini_layout.h`.

### Offline

What the Mini did before, read from the code:

- With no known network at the start it stayed "starting" for good. The Wi-Fi screen opened, and with that closed a
  tap on the taco did nothing. No clock showed. The alarm lit the screen with no sound, and the timer's chime, a
  game's chime, and the volume beep were silent too, because all of them played only "at rest". The volume button
  did nothing. The screen never dimmed, and on battery the Mini never switched itself off.
- On Wi-Fi with the server away at the start, it showed an error in English with the error sound, again at every
  retry, with the wait doubling from 10 seconds up to 85 minutes.
- With Wi-Fi lost after a good start, a tap tried to connect and showed an error. A running timer and the games
  went on.

Now `mini_offline_logic.h` decides whether the Mini is online, without Wi-Fi, or on Wi-Fi without the server
(`LinkFor`). A start that has not joined after `kOfflineStartGraceMs` (12 s) is offline, and so is one that found no
known network, at once. Offline:

- A small mark shows under the left end of the status line: a grey Wi-Fi fan with a red slash, or a white fan with
  a red "!" when Wi-Fi is there and the server is not. Tapping that corner still opens the Wi-Fi screen.
- A tap on the taco, or the talk button, opens the offline menu (`mini_offline.cc`): four tiles with a picture and
  one word each. Timer (then 1, 2, 5, or 10 minutes, on the visual timer's own screen), Snake, Blocks, and Wi-Fi.
  Nothing tries to listen. The game tiles are greyed when the motion chip does not answer.
- The menu closes by itself when the Mini is online again, when the alarm, a card, or a call needs the screen, and
  after `kOfflineMenuIdleMs` (45 s) untouched. A game or a timer is its own screen: getting back online does not
  touch it, and a firmware or picture update offered at that moment waits until it ends
  (`Application::SetHoldUpdates`).
- The clock shows, the wake-up alarm sounds, and the timer and game chimes play (`ChimeMay`). The time comes from
  the clock chip, so it is right only if the Mini has been online once since the chip lost power.
- The volume button steps the volume by itself, in five steps (`kOfflineVolumeSteps`). It never goes above the
  volume the Mini had the first time the button was pressed offline, since the server alone knows what a grown-up
  allows. That limit is kept in the settings as `vol_cap` and is forgotten when the server next sets the volume.
- The screen dims and sleeps as it does online, and on battery the Mini switches itself off (`OfflineRest`).
- With the server away the error shows as before, but the error sound plays once, and the Mini tries again at
  least once a minute.
- A timer from the menu has the id `kOfflineTimerId` and is never reported. A game from the menu runs up to
  `kOfflineGameSeconds` (300 s) and its result is owed to the server like any other, so the server can receive the
  end of a game it never started. The best score shown is the best since the start.

On the 1.8, whose BOOT button is also its volume, BOOT opens the Wi-Fi screen only in the first 12 seconds of a
start. After that a click is one volume step and a hold opens the menu, which has the Wi-Fi tile.

### What the checks prove

`firmware/test/run_mini_logic.sh` in the minitaco repo: 966 checks (905 since voice interrupt went on 2026-12-31), 116 of them for these three headers. They cover
every reason a hum must not play; made-up hop traces (clean hops at four paces, read every 20 and every 50 ms, small
hops, high jumps, walking, two kinds of shaking, tilting, a set-down, a pick-up, a drop, a long fall, a soft catch, a
gap in the readings, and a mix); the count's start, target, time, and note; and the offline link, menu, chimes,
rest, and volume steps for every cap from 1 to 100. Real hops by a real child have never been measured, so the
traces are a guess at what the chip reports.

### Things to try on a real board

1. Hum: switch it on from the server, ask a question, and listen for the hum before the answer. Check that it never
   overlaps his first word and that there is no click. Ask at bedtime and during a game: no hum.
2. Hop: ten hops holding the Mini at the chest, and again with the arm swinging. Then walk for 20 seconds, shake
   it, tilt it, and set it down: the number should not move. Note what miscounts and tune `kHopPushG`, `kHopAirG`,
   and `kHopLandG`. The log line is `MiniHop: hop count ended: 7 of 10 in 15250 ms (time)`.
3. Hop: check the big number and the ring on both boards, and that the X and each side button end it.
4. Offline: start with the router off. The mark should show within 12 seconds, a tap on the taco should open the
   menu, and each tile should work. Check the clock, set an alarm for a minute ahead, and press the volume button.
5. Offline: start a game from the menu, switch the router on, and finish the game. Nothing should cut it off, and
   the mark should go when the Mini is online.
6. Offline: block the server only (a guest network with no internet). The mark should have the red "!", and the
   error sound should play once.
7. Offline on battery: leave it alone. The screen should dim and sleep, and the Mini should switch itself off
   about eight minutes after the last use (three minutes, then the power timer's five).

The log line for the link is `link: no Wi-Fi`, `link: no server`, or `link: online`.

## A voice never stops Taco (2026-12-31)

The owner's rule: the only ways to stop Taco while he talks are the talk button and a tap on the screen. Voice
interrupt, added the day before for the 2.16, is removed.

Built and checked on a computer. It has not run on a board.

### What was removed

- `mini_barge_logic.h` and its 79 checks: the level meter, the leftover-voice estimate, the tuning numbers, the
  lock after two empty interrupts, and the note.
- In `mini_board.h`: the tool `self.interrupt.set`, the note `notifications/interrupt`, the `interrupt` field of
  the status report, the `interrupt` setting, and the speaker level meter that fed the decision.
- In `application.*`: the hooks, the open microphone while he answers, the sound kept back for the first word, and
  `listen start` with `"interrupt": true`. In `audio_service.*`: the tap on the cleaned microphone.
- `"interrupt": false` on a `tts start` is no longer read. `"followup": false` is, as before.

So while Taco's own voice plays, the microphone path is shut, the echo canceller is off, nothing is listened to,
and nothing is sent. That is how the 1.8 has always worked, and how the 2.16 worked before 2026-12-30.

### What was kept

- **Live calls**, exactly as they were. In a live call the microphone stays open under the echo canceller while
  the friend's voice plays. `mini::MicOpenWhileSpeaking` in `mini_logic.h` is the one place that says so: true in a
  live call, false for anything else.
- **The follow-up window** ("listen only after Taco asks a question"), the stored hum, the hop counter, and
  offline. None of them used the removed code.
- `kHasEchoCancel` in each board's `mini_layout.h`. It now decides one thing: whether `self.walkie.live` is listed.
- `AudioService::TrimSendQueue` (a live call and every new question start with fresh sound) and
  `IsDeviceAecRunning` (unused now, and harmless).

### What stops him

`mini::WhileTalking` in `mini_logic.h` is the table:

| While he talks | Ears on | Ears off |
|---|---|---|
| A voice | nothing | nothing |
| A tap on the taco | stops him (a second tap starts a question) | stops him |
| The talk button, held | stops him and listens while it is held | nothing (the "ears off" nudge) |

- **The button** has always worked this way: `StartHoldTalk` asks the application to listen, and from "speaking"
  the application sends `abort` and then `listen start`.
- **The tap is as it was.** A tap while he talks only stops him, and a second tap starts a question (the owner's
  choice). `WhileTalking` returns `kStop` for a tap; `OnTacoTap` asks it.
- A game, a call, and a dark or dim screen still take the tap first, as before.
- Holding PWR to switch off, an alarm, a card, and the server's own `tts stop` still end his speech. None of them is
  a voice.

### What the server sees

- No Mini lists `self.interrupt.set`. A server from before this day takes a Mini without it for one that cannot be
  interrupted by voice (it is what the 1.8 has always looked like), never calls the tool, and does not tell the
  child "you can stop me by talking". That is why the tool was removed and not kept as a switch that does nothing:
  the old server reads the tool's name as the ability.
- The status report has no `interrupt` field, `notifications/interrupt` is never sent, and no `listen start`
  carries `"interrupt": true`.
- A 2.16 still lists `self.walkie.live`. A server that recognised the 2026-12-30 firmware by both tools together
  must now recognise it by `self.walkie.live` alone.
- Firmware built on 2026-12-30 still has the voice interrupt and switches it on by itself. Until such a Mini is
  updated, only the server can switch it off there: `self.interrupt.set {on: false}`.
- A setting named `interrupt` may be left in the settings store of a board that ran the older firmware. Nothing
  reads it.

### Check these on a real board

1. Ask for a long answer and talk over him, loudly, for its whole length. He finishes. The server log shows no
   sound from the Mini and no `listen start` until he is done.
2. Ask for a long answer and tap the taco. He stops at once and nothing listens. Tap again and ask a question: he
   answers it.
3. Ask for a long answer and hold the talk button. He stops, and the question is sent when the button is let go.
4. Ears off, then have the server speak (a reminder or Taco says): a tap stops him and nothing listens. The button
   shows the nudge.
5. On the 2.16, watch his lips and listen to his voice in a long answer. With the canceller no longer running
   while he talks there should be no stutter that was not there before 2026-12-30.
6. A live call between two 2.16s: both sides talk and hear at once, as before. Hang up, then ask Taco a question.
