// Mini Taco on the Waveshare ESP32-S3-Touch-AMOLED-2.16: the sizes the shared code (../mini_common) lays its
// screens out with, and what this board has. The pins are in config.h.
#ifndef MINI_LAYOUT_H
#define MINI_LAYOUT_H

#include "config.h"

// The tag on this board's lines in the serial log.
#define MINI_BOARD_TAG "WaveshareEsp32s3TouchAMOLED2inch16"

// How far text and buttons stay from the left and right edges, because the screen's corners are round.
#define DISPLAY_CORNER_INSET 48

// How the motion chip (QMI8658) sits on this board, from Waveshare's own demos for it: +X is the screen's right,
// +Y is the screen's top, and +Z points out of the screen. A board that mounts the chip another way changes these.
// MOTION_SCREEN_SIGN: +1 or -1, the sign of the chip's Z that points out of the screen.
// MOTION_UP_AXIS: which chip axis points to the top of the screen. 1 is +X, 2 is -X, 3 is +Y, 4 is -Y.
#define MOTION_SCREEN_SIGN 1
#define MOTION_UP_AXIS 3

// A bring-up aid: 1 draws a dot where each touch lands and logs it (MiniDisplay::WatchTouch). Off on this board.
#define MINI_TOUCH_DOT 0

namespace mini_layout {

// The third button, marked IO18, is the volume. BOOT is only for talking.
constexpr bool kHasVolumeButton = true;

// How far outside a button a touch still counts, in pixels (../mini_common/mini_touch.h). 0: only the button.
constexpr int kTouchSlop = 0;

// The Wi-Fi screen (mini_wifi.cc).
// false: a key counts when the finger lands, as it always has here. true is for much smaller keys.
constexpr bool kWifiKeysOnLift = false;
constexpr int kWifiListPad = 30;      // left and right of the network list
constexpr int kWifiKeysPad = 14;      // left and right of the keyboard view
constexpr int kWifiKeysTop = 30;      // above the keyboard view's first line
constexpr int kWifiAskPad = 44;       // left and right of a question
constexpr int kWifiRowPad = 30;       // left and right of a row of buttons
constexpr int kWifiStatusW = 380;     // the line under "Wi-Fi"
constexpr int kWifiHintW = 370;       // the line over the password box
constexpr int kWifiFieldW = 424;      // the password box
constexpr int kWifiFieldChars = 22;   // how much of a long password shows
constexpr int kWifiKeysW = 452;       // the keyboard, ten keys across
constexpr int kWifiKeyGapX = 5;
constexpr int kWifiKeyGapY = 6;
constexpr int kWifiNameW = 280;       // a network's name in its row

// The wake-up alarm's Stop button.
constexpr int kAlarmStopW = 300;

// The visual timer (mini_timer.cc), on a screen 480 by 480. The taco's picture is 348 by 344, so he is drawn a
// little smaller and the ring goes round him: 380 across with an 18 px band leaves 172 px from the middle to the
// band, and he reaches 148. The ring's top is 50 px down, just under the status line. Its open ends are 374 px
// down, and the time and the label sit below them.
constexpr int kTimerRing = 380;       // the ring's outer width
constexpr int kTimerRingWidth = 18;   // the band
constexpr int kTimerTacoScale = 218;  // the taco inside the ring, in 256ths of his usual size
constexpr int kTimerTextTop = 384;    // the top of the minutes and seconds; the label is one line below
constexpr int kTimerLabelW = 260;     // the label, between the ear and the X
constexpr int kTimerSmallX = 34;      // the small ring while he talks: under the left end of the status line
constexpr int kTimerSmallY = 64;
// The middle of a round corner button (the timer's X, and the ear that is the "ears off" switch), from the two
// edges it sits beside. Far enough in to clear the screen's round corners.
constexpr int kCornerButton = 58;

}  // namespace mini_layout

#endif
