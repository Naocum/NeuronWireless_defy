/* UnintMacros - uninterrupting macro keys for the Dygma Defy.
 *
 * Toggle loop, hold loop and play-once keys that play Bazecor macros
 * without freezing the keyboard. Key codes and playback live in
 * unint_player.h; this plugin connects them to Kaleidoscope.
 *
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, version 3.
 */

#pragma once

#include "kaleidoscope/Runtime.h"
#include "unint_player.h"

namespace kaleidoscope {
namespace plugin {

class UnintMacros : public kaleidoscope::Plugin {
 public:
  UnintMacros(void) {}

  EventHandlerResult onKeyswitchEvent(Key &mappedKey, KeyAddr key_addr, uint8_t keyState);
  EventHandlerResult beforeReportingState();
  EventHandlerResult onFocusEvent(const char *command);
};

}  // namespace plugin
}  // namespace kaleidoscope

extern kaleidoscope::plugin::UnintMacros UnintMacros;
