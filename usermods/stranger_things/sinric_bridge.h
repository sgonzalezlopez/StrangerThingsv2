#pragma once
/*
 * Puente entre el usermod de WLED y la librería SinricPro.
 *
 * WLED trae su propia copia de ArduinoJson 6 y SinricPro necesita ArduinoJson 7.
 * Para que no choquen, todo lo de SinricPro vive en sinric_bridge.cpp, que NO
 * incluye wled.h. El usermod solo ve este interfaz con tipos simples.
 */
#include <Arduino.h>

namespace stbridge {

struct Callbacks {
  void (*onMode)(const String& mode) = nullptr;          // "modo": número de efecto, nombre, AUTO, frase...
  void (*onColor)(uint8_t r, uint8_t g, uint8_t b) = nullptr;
  void (*onSpeed)(int percent) = nullptr;                 // "velocidad" 0..100 (absoluto)
  int  (*getSpeed)() = nullptr;                           // 0..100, para ajustes relativos
  void (*onBrightness)(int percent) = nullptr;            // 0..100
  int  (*getBrightness)() = nullptr;                      // 0..100
  void (*onMedia)(const String& control) = nullptr;       // "Next" / "Previous"...
};

void begin(const String& appKey, const String& appSecret, const String& deviceId, const Callbacks& cb);
void handle();
bool started();
bool connected();

}  // namespace stbridge
