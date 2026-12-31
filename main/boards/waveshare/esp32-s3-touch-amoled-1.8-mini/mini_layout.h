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

// A bring-up aid (MiniDisplay::WatchTouch in ../mini_common/mini_board.h): 1 draws a small bright dot where each
// touch lands and logs it, so anyone can see whether touches land where the finger is. On for now, while this
// board's touch is being checked. Set it to 0 once that is settled.
// What the documents say: Waveshare's own code for this board passes the touch chip's numbers straight to the
// screen, 368 by 448, with no swap, mirror, scale, or offset, on both the first board and V2
// (waveshare_boards 0.4.1, boards/esp32_s3_touch_amoled_1_8/board_devices.yaml, and the Arduino V2 examples).
// The 16 columns V2's picture starts at are added inside the panel driver and never reach touch. This build does
// the same, so no correction is made here. If the dot shows a steady error, correct it in this board's file.
#define MINI_TOUCH_DOT 1

namespace mini_layout {

// Echo cancelling. This board has one codec chip and nothing records what the speaker is sent, so it has
// none: its calls are one side at a time. (On every board Taco is stopped by a tap or the talk button only.)
constexpr bool kHasEchoCancel = false;

// This board has BOOT and PWR only. A short click of BOOT is one step of the volume, and holding it is talking.
constexpr bool kHasVolumeButton = false;

// How far outside a button a touch still counts, in pixels (../mini_common/mini_touch.h). This screen is small:
// a 64 px button is about 5 mm tall. Kept to half the smallest gap between two buttons (12 px), so no two overlap.
constexpr int kTouchSlop = 6;

// The Wi-Fi screen (mini_wifi.cc), on a screen 368 wide and 448 tall. The keyboard runs edge to edge with small
// gaps, which gives ten keys of 35 px, under 3 mm: the widest ten keys can be here. A touch in a gap goes to the
// nearest key (LVGL does that). The keyboard takes whatever height is left, about 55 px a row.
// Keys this small count when the finger lifts, and a held key shows its character above the finger.
constexpr bool kWifiKeysOnLift = true;
constexpr int kWifiListPad = 16;      // left and right of the network list
constexpr int kWifiKeysPad = 0;       // left and right of the keyboard view
constexpr int kWifiKeysTop = 22;      // above the keyboard view's first line
constexpr int kWifiAskPad = 30;       // left and right of a question
constexpr int kWifiRowPad = 12;       // left and right of a row of buttons
constexpr int kWifiStatusW = 300;     // the line under "Wi-Fi"
constexpr int kWifiHintW = 296;       // the line over the password box
constexpr int kWifiFieldW = 336;      // the password box
constexpr int kWifiFieldChars = 16;   // how much of a long password shows
constexpr int kWifiKeysW = 368;       // the keyboard, ten keys across
constexpr int kWifiKeyGapX = 2;
constexpr int kWifiKeyGapY = 6;
constexpr int kWifiNameW = 196;       // a network's name in its row

// The wake-up alarm's Stop button.
constexpr int kAlarmStopW = 280;

// The visual timer (mini_timer.cc), on a screen 368 wide and 448 tall. The taco's picture is 348 by 344 and he
// fills its width, so he is drawn at three quarters of his size and the ring goes round him: 344 across with a
// 16 px band leaves 156 px from the middle to the band, and he reaches 131. The ring's top is 52 px down, just
// under the status line. Its open ends are 346 px down, and the time and the label sit below them.
constexpr int kTimerRing = 344;       // the ring's outer width
constexpr int kTimerRingWidth = 16;   // the band
constexpr int kTimerTacoScale = 192;  // the taco inside the ring, in 256ths of his usual size
constexpr int kTimerTextTop = 350;    // the top of the minutes and seconds; the label is one line below
constexpr int kTimerLabelW = 200;     // the label, between the ear and the X
constexpr int kTimerSmallX = 22;      // the small ring while he talks: under the left end of the status line
constexpr int kTimerSmallY = 58;
// The middle of a round corner button (the timer's X, and the ear that is the "ears off" switch), from the two
// edges it sits beside. Far enough in to clear the screen's round corners, which nobody has measured here.
constexpr int kCornerButton = 46;
// The follow-up window's listening mark (mini_follow.cc): a soft ring round the ear in the bottom left corner. Its
// middle is the ear's, 46 px from each edge, so half its width must stay under that.
constexpr int kFollowRing = 84;       // the ring's outer width; the ear inside it is 64
constexpr int kFollowRingWidth = 5;  // the band

// The walkie-talkie (mini_walkie.cc), on a screen 368 wide and 448 tall. Incoming and calling: a black band of
// words on top, a black band of buttons at the bottom, and the taco between them at half his size (177 by 175 in
// the 186 px left to him). The top band also covers the status line and the timer's small ring. Answer and
// No thanks are 136 by 104 (about 11 by 8 mm) with 56 px (4 mm) between them, and kTouchSlop more round each.
// Nobody has pressed them on a real 1.8: its touch has been reported as hard to hit.
constexpr int kWalkieTop = 126;          // the band of words
constexpr int kWalkieBottom = 136;       // the band of buttons
constexpr int kWalkieTacoScale = 130;    // the taco between them, in 256ths of his usual size
constexpr int kWalkieButtonW = 136;      // Answer, and No thanks
constexpr int kWalkieButtonH = 104;
constexpr int kWalkieButtonSide = 20;    // from the screen's side to each of the two
constexpr int kWalkieButtonBottom = 20;  // under the buttons
constexpr int kWalkieCancelW = 220;      // the one Cancel, in the middle
// The call itself: the name, the round hold-to-talk button (216 across, about 17 mm), a line of words, and End.
constexpr int kWalkieNameTop = 20;
constexpr int kWalkieTalk = 216;
constexpr int kWalkieTalkTop = 70;       // the button runs from 70 to 286
constexpr int kWalkieLineTop = 292;      // the words under it
constexpr int kWalkieEndW = 196;         // End runs from 354 to 426, 68 px under the big button
constexpr int kWalkieEndH = 72;
constexpr int kWalkieEndBottom = 22;

// The hop counter (mini_hop.cc), on a screen 368 wide and 448 tall. The ring is 336 across with a 16 px band, its
// middle 8 px below the screen's, so its top is 64 px down. The count is one or two digits drawn from bars,
// 132 px tall: two of them are 170 px wide, and their corners are 118 px from the ring's middle, inside the
// 152 px the band leaves. The goal ("of 10") is one line under the number. Never seen on a real 1.8.
constexpr int kHopRing = 336;         // the ring's outer width
constexpr int kHopRingWidth = 16;     // the band
constexpr int kHopRingDown = 8;       // the ring's middle, below the screen's
constexpr int kHopDigitH = 132;       // one digit
constexpr int kHopDigitW = 74;
constexpr int kHopDigitBar = 20;      // how thick its bars are
constexpr int kHopDigitGap = 22;      // between two digits
constexpr int kHopNumberUp = 16;      // the number's middle, above the ring's
constexpr int kHopGoalGap = 32;       // from the number's foot to the middle of the goal's line

// Offline (mini_offline.cc). The mark sits where the timer's small ring goes (kTimerSmallX, kTimerSmallY). The
// menu's four tiles are 150 by 140 (about 12 by 11 mm) with 16 px between them, and kTouchSlop more round each:
// 316 by 296 in all, from 110 to 406 px down. The mark is drawn again above them, half as big again.
constexpr int kOfflineMarkW = 40;
constexpr int kOfflineMarkH = 34;
constexpr int kOfflineTop = 44;       // the top of the menu's own mark
constexpr int kOfflineTileW = 150;
constexpr int kOfflineTileH = 140;
constexpr int kOfflineTileGap = 16;
constexpr int kOfflineGridDown = 34;  // the tiles' middle, below the screen's

}  // namespace mini_layout

#endif
