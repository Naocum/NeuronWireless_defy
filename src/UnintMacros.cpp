/* UnintMacros - uninterrupting macro keys for the Dygma Defy. See UnintMacros.h.
 *
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, version 3.
 */

#include "UnintMacros.h"

#include "Kaleidoscope-DynamicMacros.h"
#include "Kaleidoscope-FocusSerial.h"
#include "Kaleidoscope-Ranges.h"
#include "kaleidoscope/key_events.h"
#include "kaleidoscope/keyswitch_state.h"
#include "hidDefy.h"

// Report queue of the HID layer (KeyboardioHID/src/hidDefy.cpp). It is drained one
// report per main-loop pass and overwrites itself when full.
extern tu_fifo_t tx_ff_hid;

static_assert(unint::UNINT_TOGGLE_FIRST + unint::kRangeSize <= unint::UNINT_HOLD_FIRST &&
                  unint::UNINT_HOLD_FIRST + unint::kRangeSize <= unint::UNINT_ONCE_FIRST,
              "uninterrupting ranges overlap");
static_assert(unint::UNINT_TOGGLE_FIRST > kaleidoscope::ranges::SAFE_START,
              "uninterrupting ranges collide with Kaleidoscope ranges");
static_assert(unint::UNINT_ONCE_FIRST + unint::kRangeSize - 1 < 0xE000,
              "uninterrupting ranges must stay below 0xE000");

namespace kaleidoscope {
namespace plugin {

namespace {

class FirmwareOutput : public unint::Output {
 public:
  uint8_t readByte(uint16_t pos) override {
    return Runtime.storage().read(DynamicMacros::storageBase() + pos);
  }
  void keyDown(uint16_t key) override {
    handleKeyswitchEvent(Key(key), UnknownKeyswitchLocation, IS_PRESSED | INJECTED);
  }
  void keyUp(uint16_t key) override {
    handleKeyswitchEvent(Key(key), UnknownKeyswitchLocation, WAS_PRESSED | INJECTED);
  }
  void assertHeld(uint16_t key) override {
    handleKeyswitchEvent(Key(key), UnknownKeyswitchLocation, IS_PRESSED | WAS_PRESSED | INJECTED);
  }
  void sendReport() override {
    Runtime.hid().keyboard().sendReport();
    Runtime.hid().mouse().sendReport();
  }
  bool canEmit() override {
    return tu_fifo_count(&tx_ff_hid) == 0;
  }
};

FirmwareOutput output;
unint::Player player(output);

}  // namespace

EventHandlerResult UnintMacros::onKeyswitchEvent(Key &mappedKey, KeyAddr key_addr, uint8_t keyState) {
  unint::Mode mode;
  uint8_t id;
  if (!unint::classify(mappedKey.getRaw(), mode, id))
    return EventHandlerResult::OK;
  if (keyState & INJECTED)
    return EventHandlerResult::EVENT_CONSUMED;

  const uint8_t addr = (uint8_t)key_addr.toInt();

  if (keyToggledOn(keyState)) {
    int8_t running = (mode == unint::MODE_TOGGLE) ? player.findToggle(id) : -1;
    if (running >= 0) {
      player.stopSlot((uint8_t)running);
    } else {
      player.start(mode, id, addr, DynamicMacros::macroOffset(id),
                   DynamicMacros::storageSize(), Runtime.millisAtCycleStart());
    }
  }
  if (keyIsPressed(keyState))
    player.keyAlive(addr);
  if (keyToggledOff(keyState) && mode == unint::MODE_HOLD)
    player.stopHoldFromKey(addr);

  return EventHandlerResult::EVENT_CONSUMED;
}

EventHandlerResult UnintMacros::beforeReportingState() {
  player.tick(Runtime.millisAtCycleStart());
  return EventHandlerResult::OK;
}

EventHandlerResult UnintMacros::onFocusEvent(const char *command) {
  if (::Focus.handleHelp(command, PSTR("macros.unint.stop")))
    return EventHandlerResult::OK;

  if (strcmp_P(command, PSTR("macros.unint.stop")) == 0) {
    player.stopAll();
    return EventHandlerResult::EVENT_CONSUMED;
  }

  // Bazecor rewriting macro storage moves every macro: stop playback first so
  // nothing reads shifted bytes. A keymap rewrite can remove the key that
  // would stop a toggle loop, so it stops playback too. The owning plugins
  // still handle these commands.
  if (!::Focus.isEOL() &&
      (strcmp_P(command, PSTR("macros.map")) == 0 ||
       strcmp_P(command, PSTR("keymap.custom")) == 0 ||
       strcmp_P(command, PSTR("keymap.default")) == 0))
    player.stopAll();

  return EventHandlerResult::OK;
}

}  // namespace plugin
}  // namespace kaleidoscope

kaleidoscope::plugin::UnintMacros UnintMacros;
