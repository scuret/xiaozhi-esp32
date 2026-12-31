// Mini Taco on the Waveshare ESP32-S3-Touch-AMOLED-2.16: the sizes the shared code (../mini_common) lays its
// screens out with, and what this board has. The pins are in config.h.
#ifndef MINI_LAYOUT_H
#define MINI_LAYOUT_H

#include "config.h"

// The tag on this board's lines in the serial log.
#define MINI_BOARD_TAG "WaveshareEsp32s3TouchAMOLED2inch16"

// How far text and buttons stay from the left and right edges, because the screen's corners are round.
#define DISPLAY_CORNER_INSET 48

// How the motion chip (QMI8658) sits on this board, with the taco upright: the buttons on the left, USB-C on the
// right, the speaker and microphone at the top, and the card slot at the bottom.
// +X points to the top of the screen. Seen on the real board on 2026-12-30: with MOTION_UP_AXIS at 3 the taco
// leaned left when the top edge was raised toward the owner and right when it was tipped away, and did not lean
// when the Mini was tipped left or right. That is what a chip with +X to the top does when the firmware believes
// +Y is the top. Shaking made him dizzy, so the chip itself works.
// Waveshare's demo, which the 3 came from, gives +X as the screen's right and +Y as its top. Those axes are for
// the board turned a quarter turn, with the buttons along the top. The Mini holds it the other way.
// +Z is taken to point out of the screen (MOTION_SCREEN_SIGN 1), from the same demo. Confirmed on the real board on 2026-12-30 (right edge down, he leans right), on the
// board. With +X to the top that puts +Y to the screen's left. To tell if the sign is wrong:
//   - Tip the right edge down. The taco should lean right. If he leans left, the sign is wrong.
//   - Lay the Mini on its screen for two seconds. The screen should go nearly dark. If it goes dark lying on its
//     back instead, the sign is wrong.
// If both say so, change MOTION_SCREEN_SIGN to -1 and leave MOTION_UP_AXIS alone.
// MOTION_SCREEN_SIGN: +1 or -1, the sign of the chip's Z that points out of the screen.
// MOTION_UP_AXIS: which chip axis points to the top of the screen. 1 is +X, 2 is -X, 3 is +Y, 4 is -Y.
#define MOTION_SCREEN_SIGN 1
#define MOTION_UP_AXIS 1

// A bring-up aid: 1 draws a dot where each touch lands and logs it (MiniDisplay::WatchTouch). Off on this board.
#define MINI_TOUCH_DOT 0

namespace mini_layout {

// Echo cancelling. This board's second codec chip records what the speaker is sent, so a call between two such
// Minis is live both ways. It is used for nothing else: since 2026-12-31 a voice never stops Taco on any board.
constexpr bool kHasEchoCancel = true;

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
// The follow-up window's listening mark (mini_follow.cc): a soft ring round the ear in the bottom left corner. Its
// middle is the ear's, 58 px from each edge, so half its width must stay under that.
constexpr int kFollowRing = 96;       // the ring's outer width; the ear inside it is 64
constexpr int kFollowRingWidth = 6;  // the band

// The walkie-talkie (mini_walkie.cc), on a screen 480 by 480. Incoming and calling: a black band of words on top,
// a black band of buttons at the bottom, and the taco between them at a little over half his size (190 by 188 in
// the 200 px left to him). The top band also covers the status line and the timer's small ring. Answer and
// No thanks are 160 by 112 (about 13 by 9 mm) with 64 px (5 mm) between them.
constexpr int kWalkieTop = 140;          // the band of words
constexpr int kWalkieBottom = 140;       // the band of buttons
constexpr int kWalkieTacoScale = 140;    // the taco between them, in 256ths of his usual size
constexpr int kWalkieButtonW = 160;      // Answer, and No thanks
constexpr int kWalkieButtonH = 112;
constexpr int kWalkieButtonSide = 48;    // from the screen's side to each of the two
constexpr int kWalkieButtonBottom = 20;  // under the buttons
constexpr int kWalkieCancelW = 240;      // the one Cancel, in the middle
// The call itself: the name, the round hold-to-talk button (240 across, about 19 mm), a line of words, and End.
constexpr int kWalkieNameTop = 26;
constexpr int kWalkieTalk = 240;
constexpr int kWalkieTalkTop = 84;       // the button runs from 84 to 324
constexpr int kWalkieLineTop = 332;      // the words under it
constexpr int kWalkieEndW = 210;         // End runs from 384 to 460, 60 px under the big button
constexpr int kWalkieEndH = 76;
constexpr int kWalkieEndBottom = 20;

// The hop counter (mini_hop.cc), on a screen 480 by 480. The ring is the visual timer's size and sits where it
// does. The count is one or two digits drawn from bars, 150 px tall (about 12 mm): two of them are 194 px wide,
// and their corners are 134 px from the ring's middle, inside the 172 px the band leaves. The goal ("of 10") is
// one line under the number.
constexpr int kHopRing = 380;         // the ring's outer width
constexpr int kHopRingWidth = 18;     // the band
constexpr int kHopRingDown = 0;       // the ring's middle, below the screen's
constexpr int kHopDigitH = 150;       // one digit
constexpr int kHopDigitW = 84;
constexpr int kHopDigitBar = 22;      // how thick its bars are
constexpr int kHopDigitGap = 26;      // between two digits
constexpr int kHopNumberUp = 18;      // the number's middle, above the ring's
constexpr int kHopGoalGap = 34;       // from the number's foot to the middle of the goal's line

// Offline (mini_offline.cc). The mark sits where the timer's small ring goes (kTimerSmallX, kTimerSmallY). The
// menu's four tiles are 176 by 150 (about 14 by 12 mm) with 20 px between them: 372 by 320 in all, from 110 to
// 430 px down. The mark is drawn again above them, half as big again.
constexpr int kOfflineMarkW = 44;
constexpr int kOfflineMarkH = 36;
constexpr int kOfflineTop = 40;       // the top of the menu's own mark
constexpr int kOfflineTileW = 176;
constexpr int kOfflineTileH = 150;
constexpr int kOfflineTileGap = 20;
constexpr int kOfflineGridDown = 30;  // the tiles' middle, below the screen's

}  // namespace mini_layout

#endif
