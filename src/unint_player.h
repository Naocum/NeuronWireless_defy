/* Uninterrupting macro player core.
 *
 * Plays Bazecor macros (Dygma's stored macro format) without blocking: each
 * call to tick() runs only the steps that are due and returns, so the
 * keyboard keeps scanning keys while a macro plays. Hardware-free: all key
 * output and macro storage access goes through the Output interface, so this
 * file is unit-tested on the PC (tests/host).
 *
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU General Public License as published by the Free Software
 * Foundation, version 3.
 */

#pragma once

#include <stdint.h>

namespace unint {

// Pinned key codes, the same on wired and wireless Defy. Each range holds
// 128 codes: FIRST + n plays macro n.
constexpr uint16_t UNINT_TOGGLE_FIRST = 0xDC00;  // 56320
constexpr uint16_t UNINT_HOLD_FIRST = 0xDC80;    // 56448
constexpr uint16_t UNINT_ONCE_FIRST = 0xDD00;    // 56576
constexpr uint16_t kRangeSize = 128;

constexpr uint8_t kSlots = 4;     // macros that can play at the same time
constexpr uint8_t kMaxHeld = 8;   // keys one macro can hold down at once
constexpr uint16_t kNoOffset = 0xFFFF;

enum Mode : uint8_t { MODE_ONCE, MODE_TOGGLE, MODE_HOLD };

// True if raw is an uninterrupting key code; sets mode and macro_id.
bool classify(uint16_t raw, Mode &mode, uint8_t &macro_id);

// Everything the player needs from the firmware. Keys are (flags << 8) | keycode.
struct Output {
  // Byte at pos, relative to the start of macro storage.
  virtual uint8_t readByte(uint16_t pos) = 0;
  virtual void keyDown(uint16_t key) = 0;
  virtual void keyUp(uint16_t key) = 0;
  // Keep key in the report built during the current firmware pass.
  virtual void assertHeld(uint16_t key) = 0;
  virtual void sendReport() = 0;
  // False while earlier reports are still waiting to go out to the host.
  // Steps that emit reports wait until it is true again.
  virtual bool canEmit() = 0;

 protected:
  ~Output() {}
};

class Player {
 public:
  explicit Player(Output &out);

  // Starts macro_id (stored at offset, in storage of mem_size bytes).
  // Returns the slot index, or -1 if all slots are busy or offset is invalid.
  int8_t start(Mode mode, uint8_t macro_id, uint8_t key_addr, uint16_t offset,
               uint16_t mem_size, uint32_t now);
  // Slot of a running toggle loop of macro_id, or -1.
  int8_t findToggle(uint8_t macro_id) const;
  // Releases every key the slot holds and frees it.
  void stopSlot(uint8_t slot);
  // Stops hold loops started by the key at key_addr.
  void stopHoldFromKey(uint8_t key_addr);
  // The key at key_addr was reported pressed or held in this firmware pass.
  void keyAlive(uint8_t key_addr);
  // Once per firmware pass: stops hold loops whose key went quiet, runs due
  // steps, then re-asserts held keys.
  void tick(uint32_t now);
  void stopAll();
  uint8_t activeCount() const;

 private:
  struct Slot {
    bool active;
    bool alive;
    bool explicit_report;
    Mode mode;
    uint8_t macro_id;
    uint8_t key_addr;
    uint8_t seq;         // 0, or the sequence step being played
    uint8_t held_count;
    uint16_t start;
    uint16_t pos;
    uint16_t mem_size;
    uint16_t interval;
    uint32_t due;
    uint16_t held[kMaxHeld];
  };

  void run(Slot &s, uint32_t now);
  void assertAllHeld();
  bool read(Slot &s, uint8_t &b);
  void press(Slot &s, uint16_t key, uint32_t now);
  void release(Slot &s, uint16_t key, uint32_t now);
  void tap(Slot &s, uint16_t key, uint32_t now);
  void releaseHeld(Slot &s);
  void stop(Slot &s);

  Output &out_;
  Slot slots_[kSlots];
};

}  // namespace unint
