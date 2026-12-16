// Host unit tests for the uninterrupting macro player core.
// Build and run: make -C tests/host   (MSYS2 UCRT64 g++)
#include "unint_player.h"

#include <cstdio>
#include <string>
#include <vector>

using namespace unint;

static int g_failures = 0;
static const char *g_test = "";

#define CHECK(cond)                                                          \
  do {                                                                       \
    if (!(cond)) {                                                           \
      std::printf("FAIL %s:%d [%s] %s\n", __FILE__, __LINE__, g_test, #cond); \
      ++g_failures;                                                          \
    }                                                                        \
  } while (0)

struct FakeOutput : Output {
  std::vector<uint8_t> mem;
  std::vector<std::string> events;

  uint8_t readByte(uint16_t pos) override { return pos < mem.size() ? mem[pos] : 0; }
  void keyDown(uint16_t key) override { events.push_back(fmt("D", key)); }
  void keyUp(uint16_t key) override { events.push_back(fmt("U", key)); }
  void assertHeld(uint16_t key) override { events.push_back(fmt("H", key)); }
  void sendReport() override { events.push_back("R"); }

  static std::string fmt(const char *p, uint16_t key) {
    char b[16];
    std::snprintf(b, sizeof(b), "%s:%04X", p, key);
    return b;
  }
  std::string take() {
    std::string s;
    for (size_t i = 0; i < events.size(); ++i) s += (i ? " " : "") + events[i];
    events.clear();
    return s;
  }
  int count(const std::string &e) const {
    int n = 0;
    for (const auto &x : events) n += (x == e);
    return n;
  }
};

static uint16_t size16(const FakeOutput &o) { return (uint16_t)o.mem.size(); }

static void classify_ranges() {
  g_test = __func__;
  Mode m;
  uint8_t id;
  CHECK(classify(0xDC00, m, id) && m == MODE_TOGGLE && id == 0);
  CHECK(classify(0xDC7F, m, id) && m == MODE_TOGGLE && id == 127);
  CHECK(classify(0xDC80, m, id) && m == MODE_HOLD && id == 0);
  CHECK(classify(0xDD7F, m, id) && m == MODE_ONCE && id == 127);
  CHECK(!classify(0xDBFF, m, id));
  CHECK(!classify(0xDD80, m, id));
  CHECK(!classify(53852, m, id));
}

static void once_plays_tap_then_frees() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {5, 0, 0x04, 0};
  Player p(o);
  CHECK(p.start(MODE_ONCE, 0, 1, 0, size16(o), 0) >= 0);
  p.tick(0);
  CHECK(o.take() == "D:0004 R U:0004 R");
  CHECK(p.activeCount() == 0);
}

static void wait_delays_next_step() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {2, 0x01, 0xF4, 5, 0, 0x04, 0};  // wait 500 ms, tap 0x04
  Player p(o);
  p.start(MODE_ONCE, 0, 1, 0, size16(o), 0);
  p.tick(0);
  CHECK(o.take() == "");
  p.tick(499);
  CHECK(o.take() == "");
  p.tick(500);
  CHECK(o.take() == "D:0004 R U:0004 R");
}

static void loop_restarts_after_end() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {5, 0, 0x04, 0};
  Player p(o);
  p.start(MODE_TOGGLE, 0, 1, 0, size16(o), 0);
  for (uint32_t t = 0; t < 3; ++t) {
    p.tick(t);
    CHECK(o.take() == "D:0004 R U:0004 R");
  }
  CHECK(p.activeCount() == 1);
}

static void loop_without_waits_yields_each_tick() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {5, 0, 0x04, 0};
  Player p(o);
  p.start(MODE_TOGGLE, 0, 1, 0, size16(o), 0);
  p.tick(0);
  CHECK(o.count("D:0004") == 1);
}

static void end_releases_held_keys() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {3, 0, 0xE1, 0};  // hold LeftShift, never released by the macro
  Player p(o);
  p.start(MODE_ONCE, 0, 1, 0, size16(o), 0);
  p.tick(0);
  CHECK(o.count("U:00E1") == 1);
  o.take();
  p.tick(1);
  CHECK(o.count("H:00E1") == 0);
}

static void held_key_reasserted_each_tick() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {3, 0, 0xE1, 2, 0x03, 0xE8, 4, 0, 0xE1, 0};  // down shift, wait 1000, up shift
  Player p(o);
  p.start(MODE_ONCE, 0, 1, 0, size16(o), 0);
  p.tick(0);
  o.take();
  const uint32_t times[] = {1, 2, 999};
  for (uint32_t t : times) {
    p.tick(t);
    CHECK(o.count("H:00E1") == 1);
    CHECK(o.count("U:00E1") == 0);
    o.take();
  }
  p.tick(1000);
  CHECK(o.count("U:00E1") == 1);
}

static void stop_during_wait_releases_immediately() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {3, 0, 0xE1, 2, 0x03, 0xE8, 4, 0, 0xE1, 0};
  Player p(o);
  int8_t s = p.start(MODE_TOGGLE, 0, 1, 0, size16(o), 0);
  p.tick(0);
  o.take();
  p.stopSlot((uint8_t)s);
  CHECK(o.take() == "U:00E1 R");
  CHECK(p.activeCount() == 0);
}

static void toggle_find_and_stop() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {5, 0, 0x04, 0};
  Player p(o);
  int8_t s = p.start(MODE_TOGGLE, 3, 1, 0, size16(o), 0);
  CHECK(s >= 0);
  CHECK(p.findToggle(3) == s);
  CHECK(p.findToggle(4) == -1);
  p.stopSlot((uint8_t)s);
  CHECK(p.findToggle(3) == -1);
}

static void hold_stops_when_key_not_alive() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {2, 0x03, 0xE8, 0};
  Player p(o);
  p.start(MODE_HOLD, 0, 7, 0, size16(o), 0);
  p.keyAlive(7);
  p.tick(0);
  CHECK(p.activeCount() == 1);
  p.tick(1);
  CHECK(p.activeCount() == 0);
}

static void hold_stops_on_release() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {2, 0x03, 0xE8, 0};
  Player p(o);
  p.start(MODE_HOLD, 0, 7, 0, size16(o), 0);
  p.start(MODE_HOLD, 1, 8, 0, size16(o), 0);
  p.stopHoldFromKey(7);
  CHECK(p.activeCount() == 1);
}

static void slots_full_ignored() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {2, 0x03, 0xE8, 0};
  Player p(o);
  for (uint8_t i = 0; i < kSlots; ++i) CHECK(p.start(MODE_TOGGLE, i, i, 0, size16(o), 0) >= 0);
  CHECK(p.start(MODE_TOGGLE, 9, 9, 0, size16(o), 0) == -1);
}

static void invalid_offset_ignored() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {5, 0, 0x04, 0};
  Player p(o);
  CHECK(p.start(MODE_ONCE, 0, 1, 0xFFFF, size16(o), 0) == -1);
  CHECK(p.activeCount() == 0);
}

static void tap_sequence_one_per_due() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {1, 0, 10, 12, 0, 0x04, 0, 0x05, 0, 0, 0};  // interval 10, tap seq 04 05
  Player p(o);
  p.start(MODE_ONCE, 0, 1, 0, size16(o), 0);
  p.tick(0);
  CHECK(o.take() == "D:0004 R U:0004 R");
  p.tick(9);
  CHECK(o.take() == "");
  p.tick(10);
  CHECK(o.take() == "D:0005 R U:0005 R");
  p.tick(20);
  CHECK(o.count("D:0000") == 0);
  CHECK(p.activeCount() == 0);
}

static void tap_code_sequence_one_per_due() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {1, 0, 10, 13, 0x04, 0x05, 0, 0};
  Player p(o);
  p.start(MODE_ONCE, 0, 1, 0, size16(o), 0);
  p.tick(0);
  CHECK(o.take() == "D:0004 R U:0004 R");
  p.tick(10);
  CHECK(o.take() == "D:0005 R U:0005 R");
  p.tick(20);
  CHECK(o.count("D:0000") == 0);
  CHECK(p.activeCount() == 0);
}

static void explicit_report_suppresses_auto() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {9, 3, 0, 0x04, 11, 4, 0, 0x04, 11, 0};
  Player p(o);
  p.start(MODE_ONCE, 0, 1, 0, size16(o), 0);
  p.tick(0);
  CHECK(o.take() == "D:0004 R U:0004 R");
}

static void flags_form_high_byte() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {5, 0x08, 0x04, 0};  // SHIFT_HELD flag
  Player p(o);
  p.start(MODE_ONCE, 0, 1, 0, size16(o), 0);
  p.tick(0);
  CHECK(o.count("D:0804") == 1);
}

static void read_past_end_stops() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {5, 0};
  Player p(o);
  p.start(MODE_TOGGLE, 0, 1, 0, size16(o), 0);
  p.tick(0);
  CHECK(p.activeCount() == 0);
}

static void offset_selects_macro() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {5, 0, 0x04, 0, 5, 0, 0x05, 0};
  Player p(o);
  p.start(MODE_ONCE, 1, 1, 4, size16(o), 0);
  p.tick(0);
  CHECK(o.take() == "D:0005 R U:0005 R");
}

static void stop_all_releases_everything() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {3, 0, 0xE1, 2, 0x03, 0xE8, 0};
  Player p(o);
  p.start(MODE_TOGGLE, 0, 1, 0, size16(o), 0);
  p.start(MODE_HOLD, 1, 2, 0, size16(o), 0);
  p.keyAlive(2);
  p.tick(0);
  o.take();
  p.stopAll();
  CHECK(o.count("U:00E1") == 2);
  CHECK(p.activeCount() == 0);
}

static void clock_wraparound() {
  g_test = __func__;
  FakeOutput o;
  o.mem = {2, 0x00, 0x64, 5, 0, 0x04, 0};  // wait 100
  Player p(o);
  const uint32_t t0 = 0xFFFFFFF0u;
  p.start(MODE_ONCE, 0, 1, 0, size16(o), t0);
  p.tick(t0);
  CHECK(o.take() == "");
  p.tick(t0 + 50);
  CHECK(o.take() == "");
  p.tick(t0 + 100);
  CHECK(o.take() == "D:0004 R U:0004 R");
}

int main() {
  classify_ranges();
  once_plays_tap_then_frees();
  wait_delays_next_step();
  loop_restarts_after_end();
  loop_without_waits_yields_each_tick();
  end_releases_held_keys();
  held_key_reasserted_each_tick();
  stop_during_wait_releases_immediately();
  toggle_find_and_stop();
  hold_stops_when_key_not_alive();
  hold_stops_on_release();
  slots_full_ignored();
  invalid_offset_ignored();
  tap_sequence_one_per_due();
  tap_code_sequence_one_per_due();
  explicit_report_suppresses_auto();
  flags_form_high_byte();
  read_past_end_stops();
  offset_selects_macro();
  stop_all_releases_everything();
  clock_wraparound();
  if (g_failures) {
    std::printf("%d check(s) failed\n", g_failures);
    return 1;
  }
  std::printf("all tests passed\n");
  return 0;
}
