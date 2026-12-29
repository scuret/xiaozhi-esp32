// Mini Taco: buttons that forgive a finger that lands a little outside them. How far is the board's choice
// (mini_layout::kTouchSlop, in pixels). At 0 these do nothing at all, so a board that sets 0 is unchanged.
// Nothing here moves or resizes anything on the screen: only where a touch counts.
#ifndef MINI_TOUCH_H
#define MINI_TOUCH_H

#include <lvgl.h>

#include "mini_layout.h"

namespace mini {

// A button takes touches this far outside its edges. LVGL only looks at a button when the touch is inside the
// button's parent, so a button in a row that is no taller than the button also needs ForgiveRow on that row.
inline void Forgive(lv_obj_t* button) {
    if (mini_layout::kTouchSlop > 0) {
        lv_obj_set_ext_click_area(button, mini_layout::kTouchSlop);
    }
}

// A row of buttons: touches just outside the row still reach its buttons. LVGL looks at a row's children outside
// the row only when the row says it draws out there, so the row claims that much room. It draws nothing in it.
inline void ForgiveRow(lv_obj_t* row) {
    if (mini_layout::kTouchSlop > 0) {
        lv_obj_add_event_cb(row, [](lv_event_t* e) {
            lv_event_set_ext_draw_size(e, mini_layout::kTouchSlop);
        }, LV_EVENT_REFR_EXT_DRAW_SIZE, nullptr);
        lv_obj_add_flag(row, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
        lv_obj_refresh_ext_draw_size(row);
    }
}

}  // namespace mini

#endif
