// Mini Taco on the Waveshare ESP32-S3-Touch-AMOLED-1.8 (both the first board and V2): the sizes the shared code
// (../mini_common) lays its screens out with, and what this board has. The pins are in config.h.
// Status: builds. Nothing here has been seen on a real 1.8 board.
#ifndef MINI_LAYOUT_H
#define MINI_LAYOUT_H

#include "config.h"

// The tag on this board's lines in the serial log.
#define MINI_BOARD_TAG "MiniTaco1inch8"

// How far text and buttons stay from the left and right edges, because the screen's corners are round.
// A guess: Waveshare publishes no corner radius for this panel. The stock firmware for this board keeps its status
// bar 10 percent of the width (37 px) from each side, and this follows it. Check the four corners on the real board.
#define DISPLAY_CORNER_INSET 36

// How the motion chip (QMI8658) sits on this board. UNVERIFIED. Waveshare gives no drawing. This is worked out from
// its factory demo for this board (examples/factory/components/Gravitysphere/Gravitysphere.cpp), where a ball that
// rolls downhill moves with "x -= accel_y" and "y += accel_x" (y grows down the screen). A ball falls down the
// screen when the board stands upright, so +X reads positive there and points to the top of the screen. It rolls
// right when the right edge is low, so +Y reads negative there and points to the right. X to the top and Y to the
// right puts +Z into the board, away from the viewer. If the taco leans the wrong way, change MOTION_UP_AXIS to 2.
// If he goes sleepy face up and not face down, change MOTION_SCREEN_SIGN to 1.
// MOTION_SCREEN_SIGN: +1 or -1, the sign of the chip's Z that points out of the screen.
// MOTION_UP_AXIS: which chip axis points to the top of the screen. 1 is +X, 2 is -X, 3 is +Y, 4 is -Y.
#define MOTION_SCREEN_SIGN -1
#define MOTION_UP_AXIS 1

namespace mini_layout {

// This board has BOOT and PWR only. A short click of BOOT is one step of the volume, and holding it is talking.
constexpr bool kHasVolumeButton = false;

// The Wi-Fi screen (mini_wifi.cc), on a screen 368 wide and 448 tall. The keyboard runs almost edge to edge with
// small gaps, which gives ten keys of about 33 px. The keyboard takes whatever height is left, about 50 px a row.
constexpr int kWifiListPad = 16;      // left and right of the network list
constexpr int kWifiKeysPad = 4;       // left and right of the keyboard view
constexpr int kWifiKeysTop = 22;      // above the keyboard view's first line
constexpr int kWifiAskPad = 30;       // left and right of a question
constexpr int kWifiRowPad = 12;       // left and right of a row of buttons
constexpr int kWifiStatusW = 300;     // the line under "Wi-Fi"
constexpr int kWifiHintW = 296;       // the line over the password box
constexpr int kWifiFieldW = 336;      // the password box
constexpr int kWifiFieldChars = 16;   // how much of a long password shows
constexpr int kWifiKeysW = 360;       // the keyboard, ten keys across
constexpr int kWifiKeyGapX = 3;
constexpr int kWifiKeyGapY = 6;
constexpr int kWifiNameW = 196;       // a network's name in its row
constexpr int kWifiPhoneGrow = 2;     // "Use a phone" is twice as wide as "Close", so its words fit

// The wake-up alarm's Stop button.
constexpr int kAlarmStopW = 280;

}  // namespace mini_layout

#endif
