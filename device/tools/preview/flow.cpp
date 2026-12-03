// Plays the dummy trip (sim.h + app.h) on the PC, with a few scripted button presses, and saves every frame the
// device would redraw to out/flow/ (raw PPM, name = sim time in ms). flow_gif.py turns them into out/flow.gif.
//   g++ -std=gnu++17 -O1 -w -Istubs -I<libraries>/TFT_eSPI -DAPP_LOG=printf flow.cpp stubs/stubs.cpp tft.o -o flow.exe
//   mkdir -p out/flow && ./flow.exe && python -I flow_gif.py out/flow out/flow.gif
#include <TFT_eSPI.h>
TFT_eSPI tft;
TFT_eSprite fb(&tft);
#include "../../LCD_TFT_eSPI/app.h"
#include "../../LCD_TFT_eSPI/sim.h"

void save(uint32_t t) {
  char path[64];
  snprintf(path, sizeof path, "out/flow/%07u.ppm", t);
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
  App a;
  simStart(a, 0, true);
  bool tripDone = false;
  for (uint32_t now = 0;; now += 50) {
    // scripted presses: look around, then call for help (held to full)
    if (now == 50000 || now == 56000) appExplore(a, now);
    if (now == 100000) appHelpHold(a, true, now);
    if (now == 102500) appHelpHold(a, false, now);
    simStep(a, now);
    appTick(a, now);
    if (a.screen == S_SELESAI) tripDone = true;
    if (a.dirty || appAnimating(a, now)) { appDraw(a, now); save(now); }
    if (tripDone && a.screen == S_HOME && now - a.since >= 2000) { save(now); break; }
  }
  return 0;
}
