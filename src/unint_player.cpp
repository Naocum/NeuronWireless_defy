/* Uninterrupting macro player core. See unint_player.h.
 *
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, version 3.
 */

#include "unint_player.h"

namespace unint {

namespace {

// Dygma's stored macro step ids (kaleidoscope/plugin/Macros/MacroSteps.h).
enum : uint8_t {
  STEP_END = 0,
  STEP_INTERVAL = 1,
  STEP_WAIT = 2,
  STEP_KEYDOWN = 3,
  STEP_KEYUP = 4,
  STEP_TAP = 5,
  STEP_KEYCODEDOWN = 6,
  STEP_KEYCODEUP = 7,
  STEP_TAPCODE = 8,
  STEP_EXPLICIT_REPORT = 9,
  STEP_IMPLICIT_REPORT = 10,
  STEP_SEND_REPORT = 11,
  STEP_TAP_SEQUENCE = 12,
  STEP_TAP_CODE_SEQUENCE = 13,
};

// Wrap-safe "now has reached due".
bool reached(uint32_t now, uint32_t due) {
  return (int32_t)(now - due) >= 0;
}

uint16_t makeKey(uint8_t flags, uint8_t code) {
  return (uint16_t)((flags << 8) | code);
}

}  // namespace

bool classify(uint16_t raw, Mode &mode, uint8_t &macro_id) {
  if (raw >= UNINT_TOGGLE_FIRST && raw < UNINT_TOGGLE_FIRST + kRangeSize) {
    mode = MODE_TOGGLE;
    macro_id = (uint8_t)(raw - UNINT_TOGGLE_FIRST);
    return true;
  }
  if (raw >= UNINT_HOLD_FIRST && raw < UNINT_HOLD_FIRST + kRangeSize) {
    mode = MODE_HOLD;
    macro_id = (uint8_t)(raw - UNINT_HOLD_FIRST);
    return true;
  }
  if (raw >= UNINT_ONCE_FIRST && raw < UNINT_ONCE_FIRST + kRangeSize) {
    mode = MODE_ONCE;
    macro_id = (uint8_t)(raw - UNINT_ONCE_FIRST);
    return true;
  }
  return false;
}

Player::Player(Output &out) : out_(out) {
  for (uint8_t i = 0; i < kSlots; ++i) {
    slots_[i].active = false;
    slots_[i].held_count = 0;
  }
}

int8_t Player::start(Mode mode, uint8_t macro_id, uint8_t key_addr, uint16_t offset,
                     uint16_t mem_size, uint32_t now) {
  if (offset == kNoOffset || offset >= mem_size)
    return -1;
  for (uint8_t i = 0; i < kSlots; ++i) {
    Slot &s = slots_[i];
    if (s.active)
      continue;
    s.active = true;
    s.alive = true;
    s.explicit_report = false;
    s.mode = mode;
    s.macro_id = macro_id;
    s.key_addr = key_addr;
    s.seq = 0;
    s.held_count = 0;
    s.start = offset;
    s.pos = offset;
    s.mem_size = mem_size;
    s.interval = 0;
    s.due = now;
    return (int8_t)i;
  }
  return -1;
}

int8_t Player::findToggle(uint8_t macro_id) const {
  for (uint8_t i = 0; i < kSlots; ++i) {
    const Slot &s = slots_[i];
    if (s.active && s.mode == MODE_TOGGLE && s.macro_id == macro_id)
      return (int8_t)i;
  }
  return -1;
}

void Player::stopSlot(uint8_t slot) {
  if (slot < kSlots && slots_[slot].active)
    stop(slots_[slot]);
}

void Player::stopHoldFromKey(uint8_t key_addr) {
  for (uint8_t i = 0; i < kSlots; ++i) {
    Slot &s = slots_[i];
    if (s.active && s.mode == MODE_HOLD && s.key_addr == key_addr)
      stop(s);
  }
}

void Player::keyAlive(uint8_t key_addr) {
  for (uint8_t i = 0; i < kSlots; ++i) {
    Slot &s = slots_[i];
    if (s.active && s.key_addr == key_addr)
      s.alive = true;
  }
}

void Player::tick(uint32_t now) {
  for (uint8_t i = 0; i < kSlots; ++i) {
    Slot &s = slots_[i];
    if (s.active && s.mode == MODE_HOLD && !s.alive)
      stop(s);
    s.alive = false;
  }
  // The firmware clears its report after every pass: put held keys back
  // before any step sends a report, and again after the steps so keys one
  // slot released are restored for the others.
  assertAllHeld();
  for (uint8_t i = 0; i < kSlots; ++i) {
    if (slots_[i].active)
      run(slots_[i], now);
  }
  assertAllHeld();
}

void Player::assertAllHeld() {
  for (uint8_t i = 0; i < kSlots; ++i) {
    const Slot &s = slots_[i];
    if (!s.active)
      continue;
    for (uint8_t k = 0; k < s.held_count; ++k)
      out_.assertHeld(s.held[k]);
  }
}

void Player::stopAll() {
  for (uint8_t i = 0; i < kSlots; ++i) {
    if (slots_[i].active)
      stop(slots_[i]);
  }
}

uint8_t Player::activeCount() const {
  uint8_t n = 0;
  for (uint8_t i = 0; i < kSlots; ++i)
    n += slots_[i].active ? 1 : 0;
  return n;
}

bool Player::read(Slot &s, uint8_t &b) {
  if (s.pos >= s.mem_size) {
    stop(s);
    return false;
  }
  b = out_.readByte(s.pos++);
  return true;
}

void Player::press(Slot &s, uint16_t key, uint32_t now) {
  out_.keyDown(key);
  if (!s.explicit_report)
    out_.sendReport();
  bool known = false;
  for (uint8_t k = 0; k < s.held_count; ++k)
    known = known || s.held[k] == key;
  if (!known && s.held_count < kMaxHeld)
    s.held[s.held_count++] = key;
  s.due = now + s.interval;
}

void Player::release(Slot &s, uint16_t key, uint32_t now) {
  out_.keyUp(key);
  if (!s.explicit_report)
    out_.sendReport();
  for (uint8_t k = 0; k < s.held_count; ++k) {
    if (s.held[k] == key) {
      s.held[k] = s.held[--s.held_count];
      break;
    }
  }
  s.due = now + s.interval;
}

// Taps always report, as in Dygma's blocking player.
void Player::tap(Slot &s, uint16_t key, uint32_t now) {
  out_.keyDown(key);
  out_.sendReport();
  out_.keyUp(key);
  out_.sendReport();
  s.due = now + s.interval;
}

void Player::releaseHeld(Slot &s) {
  if (s.held_count == 0)
    return;
  for (uint8_t k = 0; k < s.held_count; ++k)
    out_.keyUp(s.held[k]);
  s.held_count = 0;
  out_.sendReport();
}

void Player::stop(Slot &s) {
  releaseHeld(s);
  s.active = false;
  s.seq = 0;
}

void Player::run(Slot &s, uint32_t now) {
  // Each tick plays at most one full run of the macro, so a loop with no
  // waits still hands control back to the keyboard every pass.
  bool reached_end = false;
  while (s.active && !reached_end && reached(now, s.due)) {
    // Backpressure: the host link drains one report per pass, and its queue
    // overwrites itself when full. Wait until earlier reports have gone out.
    if (!out_.canEmit())
      return;
    uint8_t a, b;

    if (s.seq == STEP_TAP_SEQUENCE) {
      if (!read(s, a) || !read(s, b))
        return;
      if (a == 0 && b == 0)
        s.seq = 0;
      else
        tap(s, makeKey(a, b), now);
      continue;
    }
    if (s.seq == STEP_TAP_CODE_SEQUENCE) {
      if (!read(s, a))
        return;
      if (a == 0)
        s.seq = 0;
      else
        tap(s, makeKey(0, a), now);
      continue;
    }

    uint8_t step;
    if (!read(s, step))
      return;

    switch (step) {
    case STEP_END:
      releaseHeld(s);
      if (s.mode == MODE_ONCE) {
        stop(s);
      } else {
        s.pos = s.start;
        s.explicit_report = false;
        s.interval = 0;
      }
      reached_end = true;
      break;
    case STEP_INTERVAL:
      if (!read(s, a) || !read(s, b))
        return;
      s.interval = (uint16_t)((a << 8) | b);
      break;
    case STEP_WAIT:
      if (!read(s, a) || !read(s, b))
        return;
      s.due = now + (uint16_t)((a << 8) | b);
      break;
    case STEP_KEYDOWN:
      if (!read(s, a) || !read(s, b))
        return;
      press(s, makeKey(a, b), now);
      break;
    case STEP_KEYUP:
      if (!read(s, a) || !read(s, b))
        return;
      release(s, makeKey(a, b), now);
      break;
    case STEP_TAP:
      if (!read(s, a) || !read(s, b))
        return;
      tap(s, makeKey(a, b), now);
      break;
    case STEP_KEYCODEDOWN:
      if (!read(s, a))
        return;
      press(s, makeKey(0, a), now);
      break;
    case STEP_KEYCODEUP:
      if (!read(s, a))
        return;
      release(s, makeKey(0, a), now);
      break;
    case STEP_TAPCODE:
      if (!read(s, a))
        return;
      tap(s, makeKey(0, a), now);
      break;
    case STEP_EXPLICIT_REPORT:
      s.explicit_report = true;
      break;
    case STEP_IMPLICIT_REPORT:
      s.explicit_report = false;
      break;
    case STEP_SEND_REPORT:
      out_.sendReport();
      break;
    case STEP_TAP_SEQUENCE:
    case STEP_TAP_CODE_SEQUENCE:
      s.seq = step;
      break;
    default:
      // Unknown step: Dygma's player stops the macro here too.
      stop(s);
      return;
    }
  }
}

}  // namespace unint
