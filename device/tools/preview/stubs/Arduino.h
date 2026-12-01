// Minimal Arduino stand-ins so TFT_eSPI's sprite code builds on a PC (preview only, nothing reaches hardware).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <algorithm>
#include <string>
using std::min; using std::max;
typedef bool boolean;
typedef uint8_t byte;
#define PROGMEM
#define pgm_read_byte(a) (*(const uint8_t *)(a))
#define pgm_read_word(a) (*(const uint16_t *)(a))
#define pgm_read_dword(a) (*(const uint32_t *)(a))
#define pgm_read_pointer(a) (*(void * const *)(a))
#define F(s) (s)
#define PI 3.1415926535897932384626433832795
#define TWO_PI 6.283185307179586476925286766559
#define DEG_TO_RAD 0.017453292519943295769236907684886
#define HIGH 1
#define LOW 0
#define OUTPUT 1
#define INPUT 0
#define INPUT_PULLUP 2
#define constrain(x, lo, hi) ((x) < (lo) ? (lo) : (x) > (hi) ? (hi) : (x))
class __FlashStringHelper;
inline void delay(uint32_t) {}
inline void delayMicroseconds(uint32_t) {}
inline uint32_t millis() { return 0; }
inline uint32_t micros() { return 0; }
inline void yield() {}
inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}
inline int digitalRead(int) { return 0; }
class String {
  std::string s;
 public:
  String(const char *c = "") : s(c ? c : "") {}
  String(const std::string &x) : s(x) {}
  String(int v) : s(std::to_string(v)) {}
  const char *c_str() const { return s.c_str(); }
  unsigned int length() const { return s.size(); }
  void toCharArray(char *buf, unsigned int n) const { strncpy(buf, s.c_str(), n); if (n) buf[n - 1] = 0; }
  void getBytes(unsigned char *buf, unsigned int n) const { toCharArray((char *)buf, n); }
  char charAt(unsigned int i) const { return s[i]; }
  char operator[](unsigned int i) const { return s[i]; }
  bool operator==(const char *c) const { return s == c; }
  bool operator==(const String &o) const { return s == o.s; }
  friend String operator+(const String &a, const String &b) { return String(a.s + b.s); }
};
#include "Print.h"
struct SerialStub : public Print { size_t write(uint8_t c) override { return 1; } void begin(int) {} int available() { return 0; } int read() { return -1; } };
extern SerialStub Serial;
inline uint32_t digitalPinToBitMask(int) { return 0; }
inline volatile uint32_t *portOutputRegister(int) { static volatile uint32_t r; return &r; }
inline int digitalPinToPort(int) { return 0; }
inline long random(long a, long b = 0) { return b ? a + rand() % (b - a) : rand() % a; }
