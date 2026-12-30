# Mini Taco on the Waveshare ESP32-S3-Touch-AMOLED-1.8

Status: builds, and the logic passes its checks on a computer. **Nothing here has run on a 1.8 board.**

This folder is the Mini Taco for the 1.8 inch board (368 x 448). The stock xiaozhi boards for the same hardware are untouched, in `../esp32-s3-touch-amoled-1.8/` and `../esp32-s3-touch-amoled-1.8-v2/`. What the Mini does is in `../mini_common/`.

Build it from the minitaco repo:

```bash
BOARD=1.8 ./firmware/build_mini.sh     # leaves out/mini-1.8/xiaozhi.bin and merged-binary.bin
```

The build calls itself `esp32-s3-touch-amoled-1.8` to the server. `config.json` here carries the name `esp32-s3-touch-amoled-1.8-mini` only so `scripts/build.py --list-boards` has no two boards with one name. `build_mini.sh` writes the real name.

## One build for both boards

Waveshare made two boards under this name. They use the same pins and differ in two chips.

| | Screen chip | Touch chip | Touch address |
|---|---|---|---|
| First board | SH8601 | FT3168 | 0x38 |
| V2 (what Waveshare ships now) | CO5300, picture starts at column 16 | CST820 | 0x15 |

At the start the firmware resets both chips through the expander, waits 150 ms, and asks both addresses. 0x15 means V2 and 0x38 means the first board (`mini::PickAmoled18` in `mini_logic.h`). It logs `1.8 board found: V2 (CO5300 screen, CST820 touch)` or `1.8 board found: V1 (SH8601 screen, FT3168 touch)`. If neither answers, it logs an error, tries the V2 screen, and runs without touch. This is how Waveshare's own code tells them apart.

## Pins and where each comes from

"Waveshare code" means `waveshareteam/waveshare_boards` (v0.4.1) and the demos in `waveshareteam/ESP32-S3-Touch-AMOLED-1.8`. "Stock" means the two stock xiaozhi folders named above.

| What | Pin | Source |
|---|---|---|
| I2C SDA, SCL | 15, 14 | Waveshare code, and stock |
| Screen QSPI: CS, clock, D0 to D3 | 12, 11, 4, 5, 6, 7 | Waveshare code, and stock |
| Screen reset | expander EXIO0 | Waveshare code and schematic |
| Screen power enable | expander EXIO1 | Waveshare schematic |
| Touch reset | expander EXIO2 | Waveshare code and schematic |
| Touch signal | 21, on both boards | Waveshare code. Stock V2 says 13 with a reset on 39. Waveshare's files show 13 as the screen's TE line, so this build uses 21. |
| Audio: MCLK, BCLK, WS, data out, data in | 16, 9, 45, 8, 10 | Waveshare code, and stock |
| Amplifier enable | 46, high is on | Waveshare code, and stock |
| BOOT button | 0 | Waveshare code, and stock |
| PWR button | no pin. Read from the AXP2101 power chip at 0x34 | Same method as the 2.16. Expander EXIO4 also follows the key, and is not used. |
| Memory card chip select | expander EXIO7, held high | Waveshare schematic. The Mini does not use the card. |
| Expander (TCA9554) | I2C 0x20 | Waveshare code, and stock |
| Motion chip (QMI8658) | I2C 0x6B | Waveshare code |
| Clock chip (PCF85063) | I2C 0x51 | Waveshare code |
| Codec (ES8311) | I2C 0x18 | Waveshare code, and stock |

The two screen start-up lists are Waveshare's own. The expander reset timing (high 100 ms, low 300 ms, high) is the stock firmware's, and the 150 ms wait after it is Waveshare's.

## What differs from the 2.16

- **Sound.** One ES8311 codec and one microphone. There is no second microphone and no echo reference. The Mini build does not use echo cancelling on the device, and the pause detector is on the server, so nothing else changes. The taco's mouth follows the sound being played, as before.
- **Volume.** The board has no volume button. A short click of BOOT steps the volume through the same five levels and shows the same bars. Holding BOOT still talks. Talking starts 300 ms after the press, once it is clear that it is a hold (`mini::BootKey`, `kBootHoldMs`). A BOOT click while the Mini is starting opens the Mini's own Wi-Fi screen.
- **Loudness.** The same volume scale and the same 350 Hz high-pass as the 2.16 (`mini::ChipVolume` and `mini::SpeakerHighPass`). The amplifier (NS4150B, U10) and its 3.3 V supply are the same too, and the schematic gives the speaker as 12 by 10 mm, 8 ohms, 1 W. The schematic read is the first board's. Waveshare's own sound demo plays louder on the V2 board (90 against 70), so the V2 may differ: not known.
- **PWR.** Read from the power chip only. A short press lights the screen, and a 2 second hold switches off. The server log says `button: pwr seen by the chip`.
- **Waking the screen.** Either button lights a dark screen, and that press does nothing else.
- **Power chip settings.** On the first board the firmware sets the rails and the charger as the stock firmware does (4.1 V, 400 mA). On V2 it leaves the rails and the charger as the chip powers on, which is what Waveshare's own code does. Stock xiaozhi V2 writes the same settings as the first board. On both boards the shared code makes sure three gauge switches are on (the battery voltage reading, the gauge, and battery detection) and changes each only if it is off.
- **Battery at 0% on V2.** Waveshare's V2 code reads the level only when the chip says a battery is attached (register 0x00, bit 3), and switches the voltage readings on first. This build read the level without asking, so a board with no battery plugged in showed 0%. Now it asks, reports "no battery" as it is (`present` false), and shows no low-battery mark for it. This is the likely cause, not a confirmed one. Whether the real V2 board has a battery attached and what the gauge says then is still to be seen: the log line `power chip at start: ...` shows it.
- **Games.** Salsa Snake's field is 10 by 12 cells of 29 px, and Taco Stack's tiles are 29 px. In Taco Stack a tap on the field or a BOOT click turns the piece. During a game a BOOT click does not step the volume, so set the volume first. The X or a 2 second PWR hold leaves.
- **Layout.** The taco's pictures are all 348 x 344 and sit in the middle, at 10 to 358 across and 52 to 396 down, so no angle or lean is clipped. The Wi-Fi screen's widths and keyboard are narrower (`mini_layout.h`). Story pictures are scaled by 368/480 and centered, with the ground and sky stretched to the screen's edges (`mini::FitStoryShape`). Cards, the alarm, and captions use the screen's own width and an inset of 36.
- **The visual timer.** The ring is 344 px across with a 16 px band, and the taco inside it is three quarters of his usual size (`kTimerTacoScale` 192). The time starts 350 px down with the label under it. The X is in the bottom right corner and takes touches 12 px outside its edge. While he talks the small ring sits at 22, 58. `../mini_common/README.md` has the rest.
- **Ears off.** The ear is 64 px, in the bottom left corner, 46 px in from both edges. Hold it for one second. Holding BOOT with the ears off shows the crossed ear and opens nothing, and a short BOOT click still steps the volume.
- **No phone setup page.** This build has none. See `../mini_common/README.md`.
- **The walkie-talkie.** Incoming and calling: a band of words 126 px tall on top, a band of buttons 136 px tall at the bottom, and the taco between them at half his usual size (`kWalkieTacoScale` 130, about 177 by 175 px). Answer (green, right) and No thanks (red, left) are 136 by 104 px each, 20 px in from the sides, with 56 px between them, and each takes touches 6 px outside its edge. Cancel is 220 by 104 px. The call screen has the name 20 px down, the round hold-to-talk button 216 px across from 70 to 286, the line of words at 292, and End, 196 by 72 px, from 354 to 426, held for 0.4 seconds. Holding BOOT for 0.3 seconds does what the big button does, and a short click still steps the volume. `../mini_common/README.md` has the rest.
- **Touch.** Waveshare's code passes the touch chip's numbers straight to the screen (368 x 448, no swap, mirror, scale, or offset, on both boards), and so does this build. V2's 16 column start is added inside the panel driver and never reaches touch. On the real V2 board touch felt "a little off" on buttons, with no direction known. Nothing in the documents shows a wrong calibration, so no correction is made. What changed instead, on this board only (`mini_layout.h`): the keyboard runs the full 368 px (ten keys of 35 px, under 3 mm), a key counts when the finger lifts and shows its character above the finger while held, and buttons take touches 6 px outside their edges (`../mini_common/mini_touch.h`). None of that has been seen on a board.
- **The touch dot.** `MINI_TOUCH_DOT 1` in `mini_layout.h` draws a small cyan dot where each touch lands, for about 400 ms after the finger lands and again after it lifts, over every screen, and logs a line such as `touch: chip 181,300  screen 181,300  on a 107x64 thing at 12,370 (+16,-2 from its middle)`. The dot takes no touches and is not drawn on a dark screen. It is on for now. Set it to 0 when touch is settled.

## Unverified, in the order to check on a real board

Watch the serial log from the first start.

1. `1.8 board found: ...` names the right board. If it says no touch chip answered, the expander reset or the 150 ms wait is wrong.
2. The screen shows the taco, centered, with nothing cut off or shifted sideways. A picture shifted 16 columns means the wrong board was picked or the offset is wrong.
3. Touch lands where the finger is, in all four corners. If the log shows touch only once or never, look at pin 21.
4. `Init AXP2101` passes and the battery level is sensible. On V2, check that it charges: the firmware leaves the charger at its power-on settings there.
5. Sound plays, at a sensible loudness at each of the five levels, and the loudest level is clean: no crackle on loud words, no buzz, no flicker of the screen, and no restart. The amplifier is an NS4150B on the 3.3 V supply (Waveshare's schematic), and since 2026-12-29 the codec is told so, which stops the DAC being lifted 3.5 dB above its full scale. `../mini_common/README.md`, "How loud it plays", has the levels in decibels.
6. The microphone hears: hold BOOT, speak, and let go. Check the 300 ms wait does not cut the first word.
7. A short BOOT click steps the volume and shows the bars. It must not start listening.
8. PWR: a short press lights a dark screen, and a 2 second hold says goodbye. The log line `button: pwr seen by the chip` should follow.
9. Tilt the Mini left and right and watch the taco lean the same way. Then lay it face down. `MOTION_SCREEN_SIGN` (-1) and `MOTION_UP_AXIS` (1) in `mini_layout.h` come from Waveshare's rolling-ball demo and are the least certain numbers here.
10. The corners: `DISPLAY_CORNER_INSET` (36) is a guess, because Waveshare does not publish the corner radius. Look at a card and the alarm for text cut by a corner.
11. The Wi-Fi screen: every key is big enough to hit, and the password field shows the end of a long password.
12. The alarm's clock chip keeps time over a restart, and an update over the air installs and restarts.
13. The log line `power chip at start: ...`: with a battery plugged in it should say attached, with a level and a voltage near 3700 to 4200 mV. Unplug USB and check the level falls slowly and the low mark does not show.
14. Ask for each game. Check the 3, 2, 1 count, that tilting right moves right and tilting toward you moves down (snake) or drops fast (Taco Stack), holding it flat and again holding it nearly upright (tilt is in degrees from how it is held when the count ends), that a tap and a BOOT click turn the piece, that the X is easy to hit, and that the touch dot still shows over the game.
15. Find my Taco from the admin page, on a lit, a dim, and a dark screen.
16. A network with an "I agree" page, such as a cafe's. Nothing about sign-in pages has run on a real network.
17. Ears off: hold the ear in the bottom left corner for one second and watch the ring fill. Then tap the taco and hold BOOT: the crossed ear shows and he does not listen. Check a quick tap on the ear does nothing, that the ear is clear of the round corner, and that it is still off after a restart.
18. A timer from the admin page: the ring clears the status line and the taco, he is still smooth at three quarters of his size, the time and label can be read, and the color turns. Talk to him while it runs and check the small ring. Tap the X once, wait, then twice.
19. Let a timer reach zero: the banner, the chime at the volume in use, and a tap or a button to send it away. Try it with Wi-Fi off, and check the server hears `done` when Wi-Fi is back.
20. Forget every saved network and restart: the Mini's own Wi-Fi screen opens, and no network named `Xiaozhi-...` appears on a phone.
21. The walkie-talkie, with a second Mini: `../mini_common/README.md` has the list. On this board look hardest at the two incoming buttons under a small finger, the big button's edge against the name and the words, and BOOT held to talk.

## The follow-up window, pick up to wake, and three new sounds (2026-12-29)

Status: builds, and the rules pass their checks on a computer. Never run on the board. `../mini_common/README.md` has the full description and the list of things to check.

- After a spoken answer the Mini can listen by itself for 3 to 8 seconds (`self.followup.set`, off until the server sets it). A soft green ring breathes round the ear while it does. `kFollowRing` is 84 and `kFollowRingWidth` is 5 here: the ring is 42 px from its middle, and the ear's middle is 46 px from each edge, so it clears the edge by 4 px. Nobody has measured this screen's round corners.
- Lifting the Mini lights a dim or dark screen (`self.lift.set`, on unless switched off). It uses the motion chip the way shake and tilt play does, by reading it 20 times a second. The chip's interrupt is not used: `config.h` names no pin for it.
- The error, alert, and low battery sounds are new ones this speaker can play, in `../mini_common/sounds/`.
