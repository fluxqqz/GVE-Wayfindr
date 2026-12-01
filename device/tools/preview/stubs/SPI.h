#pragma once
#include <Arduino.h>
#define SPI_MODE0 0
#define SPI_MODE3 3
#define MSBFIRST 1
struct SPISettings { SPISettings(uint32_t = 0, int = 0, int = 0) {} };
struct SPIClass {
  void begin(int = 0, int = 0, int = 0, int = 0) {}
  void beginTransaction(SPISettings) {}
  void endTransaction() {}
  uint8_t transfer(uint8_t) { return 0; }
  uint16_t transfer16(uint16_t) { return 0; }
  void setFrequency(uint32_t) {}
};
extern SPIClass SPI;
