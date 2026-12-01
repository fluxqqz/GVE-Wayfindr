#pragma once
class Print {
 public:
  virtual ~Print() {}
  virtual size_t write(uint8_t) = 0;
  virtual size_t write(const uint8_t *b, size_t n) { size_t r = 0; while (n--) r += write(*b++); return r; }
  size_t print(const char *s) { return write((const uint8_t *)s, strlen(s)); }
  size_t print(const String &s) { return print(s.c_str()); }
  size_t print(long v, int = 10) { char b[24]; snprintf(b, sizeof b, "%ld", v); return print(b); }
  size_t print(double v, int d = 2) { char b[32]; snprintf(b, sizeof b, "%.*f", d, v); return print(b); }
  size_t println(const char *s = "") { return print(s) + print("\n"); }
  size_t println(long v, int = 10) { return print(v) + print("\n"); }
  size_t printf(const char *, ...) { return 0; }
};
