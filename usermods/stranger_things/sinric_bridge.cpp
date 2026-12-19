/*
 * Parte SinricPro del usermod StrangerThings.
 * IMPORTANTE: este fichero no debe incluir wled.h (ver sinric_bridge.h).
 *
 * Reutiliza el mismo dispositivo "SmartThings" del portal SinricPro que usaba
 * la versión 1, así que las rutinas de Alexa / Google siguen funcionando.
 */
#include "sinric_bridge.h"

#include <SinricPro.h>
#include <SinricProDevice.h>
#include <Capabilities/ModeController.h>
#include <Capabilities/ColorController.h>
#include <Capabilities/RangeController.h>
#include <Capabilities/BrightnessController.h>
#include <Capabilities/MediaController.h>

// Mismo tipo de dispositivo que en StrangerThings v1 (SmartThings.h)
class SmartThings
: public SinricProDevice
, public ModeController<SmartThings>
, public ColorController<SmartThings>
, public RangeController<SmartThings>
, public BrightnessController<SmartThings>
, public MediaController<SmartThings> {
  friend class ModeController<SmartThings>;
  friend class ColorController<SmartThings>;
  friend class RangeController<SmartThings>;
  friend class BrightnessController<SmartThings>;
  friend class MediaController<SmartThings>;
public:
  SmartThings(const String &deviceId) : SinricProDevice(deviceId, "SmartThings") {};
};

namespace {

stbridge::Callbacks cb;
bool isStarted = false;
bool isConnected = false;
String gAppKey, gAppSecret, gDeviceId;

int clampPercent(int v) { return v < 0 ? 0 : (v > 100 ? 100 : v); }

bool onSetMode(const String&, const String& instance, String& mode) {
  Serial.printf("[SinricPro] modo '%s' = %s\r\n", instance.c_str(), mode.c_str());
  if (cb.onMode) cb.onMode(mode);
  return true;
}

bool onColor(const String&, byte& r, byte& g, byte& b) {
  if (cb.onColor) cb.onColor(r, g, b);
  return true;
}

bool onRangeValue(const String&, const String& instance, int& value) {
  if (instance == "velocidad" && cb.onSpeed) {
    value = clampPercent(value);
    cb.onSpeed(value);
  }
  return true;
}

bool onAdjustRangeValue(const String&, const String& instance, int& delta) {
  if (instance == "velocidad" && cb.onSpeed) {
    int current = cb.getSpeed ? cb.getSpeed() : 50;
    int v = clampPercent(current + delta);
    cb.onSpeed(v);
    delta = v;  // SinricPro espera el valor absoluto resultante
  }
  return true;
}

bool onBrightness(const String&, int& brightness) {
  brightness = clampPercent(brightness);
  if (cb.onBrightness) cb.onBrightness(brightness);
  return true;
}

bool onAdjustBrightness(const String&, int& delta) {
  int current = cb.getBrightness ? cb.getBrightness() : 50;
  int v = clampPercent(current + delta);
  if (cb.onBrightness) cb.onBrightness(v);
  delta = v;  // valor absoluto resultante
  return true;
}

bool onMediaControl(const String&, String& control) {
  if (cb.onMedia) cb.onMedia(control);
  return true;
}

}  // namespace

namespace stbridge {

void begin(const String& appKey, const String& appSecret, const String& deviceId, const Callbacks& callbacks) {
  if (isStarted) return;
  cb = callbacks;
  gAppKey = appKey;
  gAppSecret = appSecret;
  gDeviceId = deviceId;

  SmartThings& dev = SinricPro[gDeviceId];
  dev.onSetMode("modo", onSetMode);
  dev.onColor(onColor);
  dev.onRangeValue("velocidad", onRangeValue);
  dev.onAdjustRangeValue("velocidad", onAdjustRangeValue);
  dev.onBrightness(onBrightness);
  dev.onAdjustBrightness(onAdjustBrightness);
  dev.onMediaControl(onMediaControl);

  SinricPro.onConnected([] { isConnected = true;  Serial.println(F("[SinricPro] conectado")); });
  SinricPro.onDisconnected([] { isConnected = false; Serial.println(F("[SinricPro] desconectado")); });
  SinricPro.begin(gAppKey, gAppSecret);
  isStarted = true;
}

void handle() {
  if (isStarted) SinricPro.handle();
}

bool started() { return isStarted; }
bool connected() { return isConnected; }

}  // namespace stbridge
