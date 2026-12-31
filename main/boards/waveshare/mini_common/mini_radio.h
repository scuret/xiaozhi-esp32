// A weak sender, healed. See mini_radio_logic.h for the rule.
#pragma once
namespace mini {
/** Starts watching Wi-Fi joins. Safe to call before Wi-Fi exists: it waits for it. */
void RadioStart();
}  // namespace mini
