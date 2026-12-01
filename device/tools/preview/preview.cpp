// Draws every Wayfindr screen with the real TFT_eSPI sprite code on a PC and saves them as PPM images,
// then compare.py puts each beside its design frame in out/compare.png. Run in this folder (needs g++):
//   g++ -std=gnu++17 -c -w -Istubs -I<libraries>/TFT_eSPI <libraries>/TFT_eSPI/TFT_eSPI.cpp -o tft.o   (once)
//   g++ -std=gnu++17 -O1 -w -Istubs -I<libraries>/TFT_eSPI preview.cpp stubs/stubs.cpp tft.o -o preview.exe
//   mkdir -p out && ./preview.exe && python compare.py ../../../design/wayfindr-screens-320x240.png
#include <TFT_eSPI.h>
TFT_eSPI tft;
TFT_eSprite fb(&tft);
#include "../../LCD_TFT_eSPI/screens.h"

void save(const char *name) {
  char path[64];
  snprintf(path, sizeof path, "out/%s.ppm", name);
  FILE *f = fopen(path, "wb");
  fprintf(f, "P6 320 240 255\n");
  for (int y = 0; y < 240; y++)
    for (int x = 0; x < 320; x++) {
      uint16_t c = fb.readPixel(x, y);
      uint8_t px[3] = {(uint8_t)((c >> 11) * 255 / 31), (uint8_t)(((c >> 5) & 63) * 255 / 63), (uint8_t)((c & 31) * 255 / 31)};
      fwrite(px, 1, 3, f);
    }
  fclose(f);
}

int main() {
  fb.setColorDepth(16);
  fb.createSprite(320, 240);
  static const Place places[] = {{"Toilet", 2, 25, icon_toilet}, {"Area Duduk", 11, 25, nullptr},
                                 {"Titik Kumpul", 4, 40, nullptr}, {"Kursi Tunggu", 8, 54, nullptr}};
  Trip trip = {"Check-in", 5, 0, 0.3f};
  // same data as the design file
  fb.fillSprite(0); screenHome(); save("01_home");
  fb.fillSprite(0); screenNavigasi(trip, 70, "Lurus 45 m,", "lalu belok kiri", 0); save("02_navigasi");
  fb.fillSprite(0); screenPause(trip); save("03_pause");
  fb.fillSprite(0); screenEksplorasi(trip, places, 4, 9, 45); save("04_eksplorasi");
  fb.fillSprite(0); screenSampai({"Drop Bagasi", 5, 1, 0}, "Check-in"); save("05_sampai");
  fb.fillSprite(0); screenTolongHold(trip, 0.6f, "0.8"); save("06_tolong1");
  fb.fillSprite(0); screenTolong(trip, GLYPH_WARNING, "Bantuan terkirim", "Petugas menuju Anda", "Batalkan lewat ponsel"); save("07_tolong2");
  fb.fillSprite(0); screenTolong(trip, GLYPH_WARNING, "± 1 menit lagi", "Rina, Layanan Khusus", "Batalkan lewat ponsel"); save("08_tolong3");
  fb.fillSprite(0); screenTolong(trip, GLYPH_CHECK, "Bantuan tiba", "Rina di samping Anda", "Rute lanjut otomatis"); save("09_tolong4");
  fb.fillSprite(0); screenSelesai(5, 35); save("10_selesai");
  return 0;
}
