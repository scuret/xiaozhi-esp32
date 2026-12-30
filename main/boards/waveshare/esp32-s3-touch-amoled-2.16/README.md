# Waveshare ESP32-S3-Touch-AMOLED-2.16


[ESP32-S3-Touch-AMOLED-2.16](https://www.waveshare.com/esp32-s3-touch-amoled-2.16.htm) ESP32-S3-Touch-AMOLED-2.16 is a high performance, highly integrated microcontroller development board designed by Waveshare.\
In the smaller form, the 2.16-inch capacitive HD AMOLED screen, highly integrated power management chip, six-axis sensor (three-axis accelerometer and three-axis gyroscope), RTC, low-power audio codec chip and echo cancellation circuit are mounted on the board, which is convenient for development and embedding into the product.


## images

| [ESP32-S3-Touch-AMOLED-2.16](https://www.waveshare.com/esp32-s3-touch-amoled-2.16.htm)                                                                                                                                                                                           |
|-----------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| <img style="width: 150px; height: auto; display: block; margin: 0 auto;" src= "https://www.waveshare.com/media/catalog/product/cache/1/image/560x560/9df78eab33525d08d6e5fb8d27136e95/e/s/esp32-s3-touch-amoled-2.16-1.jpg"> |
| <img style="width: 150px; height: auto; display: block; margin: 0 auto;" src= "https://www.waveshare.com/media/catalog/product/cache/1/image/560x560/9df78eab33525d08d6e5fb8d27136e95/e/s/esp32-s3-touch-amoled-2.16-3.jpg"> |
| <img style="width: 150px; height: auto; display: block; margin: 0 auto;" src= "https://www.waveshare.com/media/catalog/product/cache/1/image/560x560/9df78eab33525d08d6e5fb8d27136e95/e/s/esp32-s3-touch-amoled-2.16-4.jpg"> |


## Mini Taco: where the code is

This folder is one of two Mini Taco boards. It holds only what this board is made of: `config.h` (pins), `mini_layout.h` (the numbers that depend on the screen), and one `.cc` file (the CO5300 screen, the CST9217 touch chip, the two-chip codec, and the PWR and volume buttons). Everything the Mini does is in `../mini_common/`, shared with the 1.8 board in `../esp32-s3-touch-amoled-1.8-mini/`. `../mini_common/README.md` explains the split. Build with `./firmware/build_mini.sh` in the minitaco repo.

The split on 2026-12-29 moved code and changed no behavior on this board. It has not yet been retested on the real board.

## Mini Taco: updates over the air

Status: builds, and the logic passes its checks on a computer. Never run on the board.

- The program updates as the base firmware does: the board asks the server's `/ota/` address at start-up and installs what `firmware` names.
- The pictures (the `assets` partition: font, stock faces, and the character's pack) update the same way. Every request to `/ota/` carries `Assets-Version: <stored length>-<crc32 as 8 hex digits>`, or `none` when the partition holds no valid image. When the answer carries `"assets": {"version", "url"}` and the version differs, the board saves the offer, restarts, downloads the image before anything uses the old one, compares the fingerprint of what it wrote with `version`, and restarts.
- Both downloads end when nothing arrives for 20 seconds, when they pass 10 minutes, or when after a minute the pace cannot finish in time.
- A picture download that fails part way leaves no valid image. The board still runs, with the built-in font and faces, reports `none`, and is offered the image again at the next start. It tries once for each start.
- The decision, the fingerprint, and the time limits are in `../mini_common/mini_logic.h`. The rest is in `main/assets.cc`, `main/ota.cc`, and `main/application.cc`.

## Mini Taco: screen, version, storage, and the motion chip

Status: builds, and the logic passes its checks on a computer. Never run on the board.

- The screen dims after one quiet minute and goes dark after thirty minutes without use (`mini::ScreenSleep` in `mini_logic.h`). A touch on a dim screen only brightens it. A side button on a dim screen brightens it and does its job. A dark screen is lit only by a side button, and that press does nothing else.
- The screen shows the build's own name, such as `2.6.0+facaa21` (`mini::BuildName`): the version, a plus, and the first seven hex digits of the program's ELF SHA-256. At an update the name comes from `firmware.name` in the server's answer, when it is there. The plain `firmware.version` is still what is compared.
- `self.get_device_status` also carries `build` and `storage`: flash size, partition sizes, the program's length in its slot, the picture image's length, the settings store's entries, and free memory.
- `MOTION_SCREEN_SIGN` (1) and `MOTION_UP_AXIS` (1) in `mini_layout.h` say how the motion chip sits on this board. It is no longer learned from touches. The Mini is held with the buttons on the left, USB-C on the right, the speaker and microphone at the top, and the card slot at the bottom, and the chip's +X points to the top of the screen. `MOTION_UP_AXIS` was 3 until 2026-12-30, from Waveshare's demo, whose axes are for the board turned a quarter turn (buttons along the top). On the real board that made the taco lean left when the top edge was raised toward the owner and right when it was tipped away, and not at all when it was tipped left or right.
- The screen sign is not yet confirmed on the board. Two things to try: tip the right edge down, and the taco should lean right. Lay the Mini on its screen for two seconds, and the screen should go nearly dark. If he leans left and it goes dark on its back instead, change `MOTION_SCREEN_SIGN` to -1.

## Mini Taco: games, battery, health, Find my Taco, and Wi-Fi sign-in pages

Status: builds, and the logic passes its checks on a computer. Never run on the board. `../mini_common/README.md` has the full description.

- Games on this board: Salsa Snake's field is 12 by 12 cells of 32 px, and Taco Stack's tiles are 32 px. Tilt steers, measured in degrees from how the Mini is held when the 3, 2, 1 count ends, so it plays the same lying flat, halfway up, and upright (changed 2026-12-30: the first version went dead held upright). In Taco Stack a tap on the field or a BOOT click turns the piece. The volume button still changes the volume during a game. The X or a 2 second PWR hold leaves.
- The battery mark sits under the right end of the status bar.

## Mini Taco: the visual timer, ears off, and no phone setup page

Status: builds, and the rules pass their checks on a computer. Never run on the board. `../mini_common/README.md` has the full description.

- The visual timer on this board: the ring is 380 px across with an 18 px band, and the taco inside it is 85 percent of his usual size (`kTimerTacoScale` 218). The time starts 384 px down with the label under it. The X is in the bottom right corner. While he talks the small ring sits at 34, 64.
- Ears off: the ear is 64 px, in the bottom left corner, 58 px in from both edges. Hold it for one second. With the ears off, BOOT shows the crossed ear and opens nothing. The volume button works as before.
- This build has no phone setup page. With no saved network the Mini opens its own Wi-Fi screen, and a BOOT click while it starts opens the same screen.

## Mini Taco: how loud it plays

Status: builds, and the scale and the filter pass their checks on a computer. Never heard on the board. `../mini_common/README.md` has the full description and the table of levels.

- The amplifier is an NS4150B (U8) on the 3.3 V supply, switched by GPIO 46, with 150k in each input (Waveshare's schematic, "PA&SPEAKER&MIC"). `AUDIO_CODEC_PA_VOLTAGE` is 3.3, so the Mini's 100 is the ES8311's full scale (volume register 0xBF) and nothing is above it.
- The loudest of the five volume levels, with the grown-up's limit at 80, now plays 2 dB below full scale. It was 6 dB below.
- Everything played goes through a 350 Hz high-pass first (`mini::SpeakerHighPass`), so the amplifier and the speaker are not asked for bass the speaker cannot make. The echo reference is taken after the codec, so it hears the filtered sound, as it should.

## Mini Taco: the walkie-talkie

Status: builds, and the rules pass their checks on a computer. Never run on the board. `../mini_common/README.md` has the full description.

- Incoming and calling: a band of words 140 px tall on top, a band of buttons 140 px tall at the bottom, and the taco between them at 55 percent of his usual size (`kWalkieTacoScale` 140, about 190 by 188 px).
- Answer (green, right) and No thanks (red, left) are 160 by 112 px each, 48 px in from the sides, with 64 px between them. Cancel is 240 by 112 px in the middle.
- The call screen: the friend's name 26 px down, the round hold-to-talk button 240 px across from 84 to 324, the line of words at 332, and End, 210 by 76 px, from 384 to 460. End needs a hold of 0.4 seconds.
- Holding BOOT does what the big button does.

## The follow-up window, pick up to wake, and three new sounds (2026-12-29)

Status: builds, and the rules pass their checks on a computer. Never run on the board. `../mini_common/README.md` has the full description and the list of things to check.

- After a spoken answer the Mini can listen by itself for 3 to 8 seconds (`self.followup.set`, off until the server sets it). A soft green ring breathes round the ear while it does. `kFollowRing` is 96 and `kFollowRingWidth` is 6 here: the ring is 48 px from its middle, and the ear's middle is 58 px from each edge.
- Lifting the Mini lights a dim or dark screen (`self.lift.set`, on unless switched off). It uses the motion chip the way shake and tilt play does, by reading it 20 times a second. The chip's interrupt is not used: `config.h` names no pin for it.
- The error, alert, and low battery sounds are new ones this speaker can play, in `../mini_common/sounds/`.
