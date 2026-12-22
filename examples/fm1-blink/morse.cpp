// SPDX-FileCopyrightText: 2026 Julius Vitkauskas
// SPDX-License-Identifier: MIT-0
// An FM-1 application in C++ with the toolchain's standard library: the PLAY LED sends a text in Morse code, over and
// over; holding PLAY for two seconds puts the unit in USB download mode. The code table and the text are global
// objects, which crt0.S constructs before main, on the heap fm1.ld gives the C library. With -DAUTOTEST it leaves
// the text's signal at 0x01C7C000 (its length in units, then 32 units a word) and goes to download mode by itself.
//
// The hardware is blink.c's, with the same facts behind it; TIMER4 counts the 24 MHz crystal and is the clock.

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace {

volatile std::uint32_t &reg(std::uintptr_t address) { return *reinterpret_cast<volatile std::uint32_t *>(address); }

// an output or input of port A
template <unsigned N> struct Pin {
  static constexpr std::uint32_t bit = 1u << N;
  static void output() { reg(0x5000C) |= bit, reg(0x50000) &= ~bit, reg(0x50008) &= ~bit; }
  static void input() { reg(0x5000C) |= bit, reg(0x50008) |= bit, reg(0x50014) &= ~bit, reg(0x50010) |= bit; }
  static void set(bool on) { on ? reg(0x50000) |= bit : reg(0x50000) &= ~bit; }
  static bool get() { return reg(0x50004) & bit; }
};

using Latch = Pin<1>;
using Backlight = Pin<2>;
using Clock = Pin<3>;
using Data = Pin<4>;
using KeyRow = Pin<6>;
using Led = Pin<10>;

constexpr std::uint32_t millisecond = 24'000;
std::uint32_t now() { return reg(0x10804); }
void wait(std::uint32_t ticks) {
  for (auto start = now(); now() - start < ticks;)
    ;
}

void board_init() {
  Latch::output(), Backlight::output(), Clock::output(), Data::output(), Led::output(), KeyRow::input();
  reg(0x50018) |= Led::bit, reg(0x5001C) |= Led::bit; // drive strength
  for (int b = 15; b >= 0; b--) {                     // the PLAY LED's and key's column, selected by its bit low
    Data::set(0xFBFFu >> b & 1);
    Clock::set(true), Clock::set(false);
  }
  Latch::set(true), Latch::set(false);
  reg(0x10800) = 0; // TIMER4: free-running
  reg(0x10808) = 0xFFFFFFFF;
  reg(0x10804) = 0;
  reg(0x10800) = 0x4009;
}

[[noreturn]] void download_mode() {
  constexpr std::uint32_t marker[] = {0x5f627375, 0x61647075, 0x6d5f6574, 0x0065646f}; // "usb_update_mode"
  for (unsigned i = 0; i < 4; i++)
    reg(0x01C7FD80 + 4 * i) = marker[i];
  __asm__ volatile("csync");
  reg(0x10000) |= 0x10; // software reset
  for (;;)
    ;
}

const std::map<char, std::string_view> code = {
    {'A', ".-"},   {'B', "-..."}, {'C', "-.-."}, {'D', "-.."},   {'E', "."},     {'F', "..-."},  {'G', "--."},
    {'H', "...."}, {'I', ".."},   {'J', ".---"}, {'K', "-.-"},   {'L', ".-.."},  {'M', "--"},    {'N', "-."},
    {'O', "---"},  {'P', ".--."}, {'Q', "--.-"}, {'R', ".-."},   {'S', "..."},   {'T', "-"},     {'U', "..-"},
    {'V', "...-"}, {'W', ".--"},  {'X', "-..-"}, {'Y', "-.--"},  {'Z', "--.."},  {'0', "-----"}, {'1', ".----"},
    {'2', "..---"}, {'3', "...--"}, {'4', "....-"}, {'5', "....."}, {'6', "-...."}, {'7', "--..."}, {'8', "---.."},
    {'9', "----."}, {'-', "-....-"}};

// on and off, a unit each: a dot is 1 on, a dash 3; 1 off between them, 3 between letters, 7 between words
std::vector<bool> signal(std::string_view text) {
  std::vector<bool> s;
  for (char c : text) {
    if (auto it = code.find(c); it != code.end())
      for (char mark : it->second) {
        s.insert(s.end(), mark == '-' ? 3 : 1, true);
        s.push_back(false);
      }
    s.insert(s.end(), c == ' ' ? 4 : 2, false);
  }
  return s;
}

const std::string text = "HELLO FROM CPP ON THE FM-1 ";

} // namespace

int main() {
  board_init();
  const auto units = signal(text);
#ifdef AUTOTEST
  reg(0x01C7C000) = units.size();
  for (std::size_t i = 0, word = 0; i < units.size(); i++) {
    word |= std::size_t(units[i]) << i % 32;
    if (i % 32 == 31 || i + 1 == units.size())
      reg(0x01C7C004 + i / 32 * 4) = word, word = 0;
  }
  download_mode();
#endif
  for (unsigned held = 0;;)
    for (bool on : units)
      for (int part = 0; part < 10; part++) { // 100 ms a unit, the key read every 10 ms
        Led::set(false);
        wait(millisecond / 100);
        held = KeyRow::get() ? 0 : held + 1; // low when pressed
        if (held >= 200)
          download_mode();
        Led::set(on);
        wait(10 * millisecond);
      }
}

// what the C library asks of the firmware: abort() ends here
extern "C" [[noreturn]] void _exit(int) { download_mode(); }
