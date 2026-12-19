/*
 * StrangerThings v2 — usermod para WLED 16
 *
 *  - Efecto "Stranger Things": escribe un texto encendiendo una bombilla por letra.
 *      · Como efecto normal: escribe en bucle el NOMBRE DEL SEGMENTO (útil para presets).
 *      · Como mensaje puntual (web /stranger, JSON API, botones, SinricPro): parpadeo
 *        rojo, mensaje, y vuelve al efecto que hubiera antes.
 *  - SinricPro (Alexa / Google) con el mismo dispositivo "SmartThings" de la v1.
 *  - 4 botones con pulsación corta, larga (>1 s) y combinaciones, como en la v1.
 *  - Página propia en http://<ip>/stranger para enviar mensajes y frases.
 *
 * Configuración: WLED → Config → Usermods → StrangerThings.
 */
#include "wled.h"
#include "sinric_bridge.h"

// ───────────────────────── Mapa letra → LED ─────────────────────────
// Orden de símbolos: a..n (0-13), ñ (14), o..z (15-26)
#define ST_NUM_LETTERS 27
static const uint8_t kDefaultMap[ST_NUM_LETTERS] = {
  49, 48, 47, 46, 45, 44, 43, 42, 41, 40, 39, 38, 37, 36,  // a..n
  32,                                                      // ñ
  30, 29, 28, 27, 26, 24, 23, 22, 21, 20, 19, 18           // o..z
};
static const char kDefaultMapStr[] =
  "49,48,47,46,45,44,43,42,41,40,39,38,37,36,32,30,29,28,27,26,24,23,22,21,20,19,18";
static uint8_t stMap[ST_NUM_LETTERS] = {
  49, 48, 47, 46, 45, 44, 43, 42, 41, 40, 39, 38, 37, 36,
  32,
  30, 29, 28, 27, 26, 24, 23, 22, 21, 20, 19, 18
};

// Colores clásicos de bombilla navideña (0xRRGGBB)
static const uint32_t kBulbColors[] = { 0xFF0000, 0x0033FF, 0x00CC22, 0xFFAA00, 0xFF0088, 0xFF4400 };
#define ST_NUM_BULB_COLORS (sizeof(kBulbColors) / sizeof(kBulbColors[0]))

// ─────────────── Estado compartido entre el efecto y el usermod ───────────────
#define ST_MSG_MAX 96
static char stMsgText[ST_MSG_MAX + 1] = "";
static volatile bool stMsgActive = false;   // hay un mensaje puntual en curso
static volatile bool stMsgDone = false;     // el efecto ha terminado de escribirlo
static uint32_t stMsgSerial = 0;            // cambia con cada mensaje nuevo
static uint16_t stCfgLetterMs = 2000;       // duración de cada letra (mensajes)
static uint16_t stCfgGapMs = 250;           // pausa entre letras (mensajes)
static bool stCfgIntro = true;              // parpadeo rojo antes del mensaje

// ───────────────────────── Utilidades ─────────────────────────
#define ST_SYM_END   -2
#define ST_SYM_BLANK -1

// Devuelve el siguiente símbolo del texto (0..26), ST_SYM_BLANK o ST_SYM_END.
// Entiende UTF-8: ñ/Ñ, vocales con tilde o diéresis y ç.
static int8_t stNextSymbol(const char* s, uint16_t& pos) {
  if (!s) return ST_SYM_END;
  uint8_t c = (uint8_t)s[pos];
  if (c == 0) return ST_SYM_END;
  pos++;
  if (c >= 'A' && c <= 'Z') c += 32;
  if (c >= 'a' && c <= 'n') return c - 'a';
  if (c >= 'o' && c <= 'z') return c - 'o' + 15;
  if (c == 0xC3) {
    uint8_t d = (uint8_t)s[pos];
    if (d == 0) return ST_SYM_END;
    pos++;
    switch (d) {
      case 0xB1: case 0x91: return 14;                          // ñ Ñ
      case 0xA1: case 0x81: case 0xA0: case 0x80: return 0;     // á Á à À
      case 0xA9: case 0x89: case 0xA8: case 0x88: return 4;     // é É è È
      case 0xAD: case 0x8D: return 8;                           // í Í
      case 0xB3: case 0x93: case 0xB2: case 0x92: return 15;    // ó Ó ò Ò
      case 0xBA: case 0x9A: case 0xBC: case 0x9C: return 21;    // ú Ú ü Ü
      case 0xA7: case 0x87: return 2;                           // ç Ç
      default: return ST_SYM_BLANK;
    }
  }
  if (c >= 0x80) {  // otro carácter multibyte: saltar los bytes de continuación
    while (((uint8_t)s[pos] & 0xC0) == 0x80) pos++;
  }
  return ST_SYM_BLANK;  // espacio, número, signo... = pausa en blanco
}

static uint32_t stScale(uint32_t c, uint8_t s) {
  uint32_t r = ((c >> 16) & 0xFF) * s / 255;
  uint32_t g = ((c >> 8) & 0xFF) * s / 255;
  uint32_t b = (c & 0xFF) * s / 255;
  return (r << 16) | (g << 8) | b;
}

static uint32_t stHash(uint32_t x) {
  x ^= x >> 16; x *= 0x7feb352dUL;
  x ^= x >> 15; x *= 0x846ca68bUL;
  x ^= x >> 16;
  return x;
}

static uint32_t stWheel(uint8_t pos) {
  pos = 255 - pos;
  if (pos < 85) return RGBW32(255 - pos * 3, 0, pos * 3, 0);
  if (pos < 170) { pos -= 85; return RGBW32(0, pos * 3, 255 - pos * 3, 0); }
  pos -= 170;
  return RGBW32(pos * 3, 255 - pos * 3, 0, 0);
}

// ───────────────────────── Efecto "Stranger Things" ─────────────────────────
enum : uint16_t { PH_START = 0, PH_INTRO, PH_ON, PH_GAP, PH_END };

struct StFxData {
  uint32_t serial;
  uint32_t color;
  int16_t  led;   // LED absoluto de la tira, -1 = ninguno
};

static void stDrawLetterLed(int16_t absLed, uint32_t color) {
  if (absLed < 0) return;
  int rel = (int)absLed - (int)SEGMENT.start;
  if (rel >= 0 && rel < (int)SEGLEN) SEGMENT.setPixelColor(rel, color);
}

static void stAdvance(StFxData* d, const char* text, uint32_t now, bool randomColors) {
  uint16_t pos = SEGENV.aux0;
  int8_t sym = stNextSymbol(text, pos);
  SEGENV.aux0 = pos;
  SEGENV.step = now;
  if (sym == ST_SYM_END) {
    d->led = -1;
    SEGENV.aux1 = PH_END;
    return;
  }
  d->led = (sym >= 0) ? stMap[sym] : -1;
  d->color = randomColors ? kBulbColors[hw_random8() % ST_NUM_BULB_COLORS] : SEGCOLOR(0);
  SEGENV.aux1 = PH_ON;
}

static void mode_stranger_things(void) {
  if (!SEGENV.allocateData(sizeof(StFxData))) { SEGMENT.fill(SEGCOLOR(0)); return; }  // sin memoria: color fijo
  StFxData* d = reinterpret_cast<StFxData*>(SEGENV.data);
  const uint32_t now = strip.now;

  // Mensaje terminado, esperando a que el usermod restaure el efecto anterior
  if (stMsgActive && stMsgDone) { SEGMENT.fill(BLACK); return; }

  const bool oneShot = stMsgActive;
  const char* text = oneShot ? stMsgText : SEGMENT.name;

  if (SEGENV.call == 0 || d->serial != stMsgSerial) {
    d->serial = stMsgSerial;
    d->led = -1;
    SEGENV.aux0 = 0;
    SEGENV.aux1 = PH_START;
    SEGENV.step = now;
  }

  // Sin texto: todas las bombillas encendidas suaves, como decoración
  if (!text || !text[0]) {
    SEGMENT.fill(BLACK);
    for (uint8_t k = 0; k < ST_NUM_LETTERS; k++) {
      stDrawLetterLed(stMap[k], stScale(kBulbColors[k % ST_NUM_BULB_COLORS], 70));
    }
    return;
  }

  const uint32_t letterMs = oneShot ? stCfgLetterMs : 3000UL - (SEGMENT.speed * 2700UL) / 255UL;
  const uint32_t gapMs = oneShot ? stCfgGapMs : SEGMENT.intensity * 4UL;
  const bool intro = oneShot ? stCfgIntro : (bool)SEGMENT.check2;
  const bool randomColors = oneShot ? true : (bool)SEGMENT.check1;
  const uint32_t elapsed = now - SEGENV.step;

  switch (SEGENV.aux1) {
    case PH_START:
      if (intro) { SEGENV.aux1 = PH_INTRO; SEGENV.step = now; }
      else stAdvance(d, text, now, randomColors);
      break;
    case PH_INTRO:
      if (elapsed >= 3000) stAdvance(d, text, now, randomColors);
      break;
    case PH_ON:
      if (elapsed >= letterMs) { SEGENV.aux1 = PH_GAP; SEGENV.step = now; }
      break;
    case PH_GAP:
      if (elapsed >= gapMs) stAdvance(d, text, now, randomColors);
      break;
    case PH_END:
    default:
      if (oneShot) stMsgDone = true;
      else if (elapsed >= 3000) { SEGENV.aux0 = 0; SEGENV.aux1 = PH_START; SEGENV.step = now; }
      break;
  }

  SEGMENT.fill(BLACK);
  if (SEGENV.aux1 == PH_INTRO) {
    // Luces "fallando": estrobos rojos y bombillas sueltas que se encienden
    const uint32_t slot = now / 70;
    const bool flash = (stHash(slot) & 0xFF) < 60;
    for (unsigned i = 0; i < SEGLEN; i++) {
      uint32_t c = BLACK;
      if (flash) c = RGBW32(255, 0, 0, 0);
      else {
        uint32_t r = stHash(slot * 131 + i);
        if ((r & 0xFF) < 20) c = stScale(kBulbColors[(r >> 8) % ST_NUM_BULB_COLORS], 40 + ((r >> 16) % 120));
      }
      SEGMENT.setPixelColor(i, c);
    }
  } else if (SEGENV.aux1 == PH_ON) {
    stDrawLetterLed(d->led, d->color);
  }
}

// Velocidad = duración de cada letra; Intensidad = pausa entre letras
static const char _data_FX_MODE_STRANGER[] PROGMEM =
  "Stranger Things@Velocidad letras,Pausa entre letras,,,,Colores aleatorios,Intro parpadeo;!;;1;sx=94,ix=60,o1=1,o2=1";

// ───────────────────────── Página web /stranger ─────────────────────────
static const char ST_PAGE_HEAD[] PROGMEM = R"=====(<!DOCTYPE html><html lang="es"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Stranger Things</title>
<style>body{background:#111;color:#eee;font-family:sans-serif;max-width:480px;margin:auto;padding:16px}
h1{color:#c00;font-family:serif;letter-spacing:3px;text-align:center}
input{width:100%;padding:12px;font-size:18px;box-sizing:border-box;margin:8px 0;border-radius:6px;border:1px solid #444;background:#222;color:#eee}
button{width:100%;padding:12px;margin:4px 0;font-size:16px;border-radius:6px;border:1px solid #c00;background:#222;color:#eee;cursor:pointer}
#ok{color:#6c6;height:1.2em;text-align:center}a{color:#888}</style></head><body>
<h1>STRANGER THINGS</h1>
<input id="t" maxlength="96" placeholder="Escribe un mensaje...">
<button onclick="go('t='+encodeURIComponent(document.getElementById('t').value))">Enviar</button>
<div id="ok"></div><h3>Frases</h3>
)=====";

static const char ST_PAGE_TAIL[] PROGMEM = R"=====(
<p><a href="/">Abrir WLED</a></p>
<script>function go(q){fetch('/stranger?'+q).then(r=>{document.getElementById('ok').textContent=r.ok?'Enviado':'Error'})}
document.getElementById('t').addEventListener('keydown',e=>{if(e.key==='Enter')go('t='+encodeURIComponent(e.target.value))});</script>
</body></html>)=====";

static String stHtmlEscape(const String& s) {
  String o;
  o.reserve(s.length() + 8);
  for (unsigned i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '<') o += F("&lt;");
    else if (c == '>') o += F("&gt;");
    else if (c == '&') o += F("&amp;");
    else if (c == '"') o += F("&quot;");
    else o += c;
  }
  return o;
}

// ───────────────────────── Usermod ─────────────────────────
class StrangerThingsUsermod : public Usermod {
 private:
  static const char _name[];
  static StrangerThingsUsermod* instance;

  bool enabled = true;
  bool initDone = false;
  bool ownButtons = true;
  uint8_t fxId = 255;  // 255 = efecto no encontrado

  // SinricPro
  bool sinricEnabled = false;
  String appKey, appSecret, deviceId;

  // Mensajes
  String frases[5] = { "hola ines", "corre sin parar", "ines la mas guapa", "ines es la campeona", "mensaje importante" };
  String mapStr = kDefaultMapStr;

  // Modo automático
  bool autoCycle = false;
  uint16_t autoSec = 10;
  uint32_t lastCycle = 0;

  // Mensaje pendiente desde la web / JSON (contexto asíncrono)
  char pendingBuf[ST_MSG_MAX + 1] = "";
  volatile bool pending = false;

  // Estado guardado mientras dura un mensaje
  bool saved = false;
  uint8_t prevMode = 0, prevSpeed = 128, prevIntensity = 128, prevPalette = 0, prevBri = 128;
  uint32_t prevColor = 0;
  bool prevC1 = false, prevC2 = false, prevC3 = false;

  // Botones
  struct Btn { bool down = false; bool longFired = false; bool consumed = false; uint32_t t0 = 0; };
  Btn btn[4];
  bool raw[4] = { false, false, false, false };
  static const uint16_t LONG_MS = 1000;

  // ── Efectos ──
  static void effectName(uint8_t id, char* buf, size_t len) {
    const char* md = strip.getModeData(id);
    size_t i = 0;
    if (md) {
      char c;
      while (i < len - 1 && (c = (char)pgm_read_byte(md + i)) && c != '@' && c != ';') buf[i++] = c;
    }
    buf[i] = 0;
  }

  static uint8_t findEffect(const char* name) {
    char buf[40];
    for (unsigned id = 0; id < strip.getModeCount(); id++) {
      effectName(id, buf, sizeof(buf));
      if (buf[0] && strcasecmp(buf, name) == 0) return id;
    }
    return 255;
  }

  bool usableEffect(uint8_t id) {
    if (id == fxId) return false;
    const char* md = strip.getModeData(id);
    if (!md || !pgm_read_byte(md)) return false;
    char name[8];
    effectName(id, name, sizeof(name));
    if (!name[0] || name[0] == '-' || strncmp(name, "RSVD", 4) == 0) return false;
    // 4º campo de los metadatos = flags. Saltar efectos solo 2D o de audio.
    uint8_t field = 0;
    bool has1 = false, has2 = false, audio = false;
    for (size_t i = 0;; i++) {
      char c = (char)pgm_read_byte(md + i);
      if (!c) break;
      if (c == ';') { if (++field > 3) break; continue; }
      if (field == 3) {
        if (c == '1') has1 = true;
        else if (c == '2') has2 = true;
        else if (c == 'v' || c == 'f') audio = true;
      }
    }
    if (audio) return false;
    if (has2 && !has1) return false;
    return true;
  }

  void setEffect(uint8_t id, uint8_t callMode) {
    if (id >= strip.getModeCount()) return;
    if (stMsgActive) finishMessage(false);
    strip.getMainSegment().setMode(id);
    colorUpdated(callMode);
  }

  void stepEffect(int dir, uint8_t callMode) {
    const int count = strip.getModeCount();
    int id = strip.getMainSegment().mode;
    for (int n = 0; n < count; n++) {
      id = (id + dir + count) % count;
      if (usableEffect(id)) { setEffect(id, callMode); return; }
    }
  }

  // ── Mensajes ──
  void queueMessage(const char* txt) {  // seguro desde el servidor web
    if (!txt) return;
    strlcpy(pendingBuf, txt, sizeof(pendingBuf));
    pending = true;
  }

  void queuePhrase(int n) {  // 0 = aleatoria, 1..5 = frase concreta
    if (n >= 1 && n <= 5) {
      if (frases[n - 1].length()) queueMessage(frases[n - 1].c_str());
      return;
    }
    uint8_t idx[5], count = 0;
    for (uint8_t i = 0; i < 5; i++) if (frases[i].length()) idx[count++] = i;
    if (count) queueMessage(frases[idx[hw_random8() % count]].c_str());
  }

  void startMessage(const char* txt) {
    if (fxId == 255 || !txt || !txt[0]) return;
    Segment& seg = strip.getMainSegment();
    if (!stMsgActive) {
      prevMode = seg.mode;
      prevSpeed = seg.speed;
      prevIntensity = seg.intensity;
      prevPalette = seg.palette;
      prevColor = seg.colors[0];
      prevC1 = seg.check1; prevC2 = seg.check2; prevC3 = seg.check3;
      prevBri = bri;
      saved = true;
    }
    strlcpy(stMsgText, txt, sizeof(stMsgText));
    stMsgSerial++;
    stMsgDone = false;
    stMsgActive = true;
    if (bri == 0) bri = briLast ? briLast : 128;  // si estaba apagada, se enciende para el mensaje
    seg.setMode(fxId);
    colorUpdated(CALL_MODE_DIRECT_CHANGE);
  }

  void finishMessage(bool restore) {
    stMsgActive = false;
    stMsgDone = false;
    if (restore && saved) {
      Segment& seg = strip.getMainSegment();
      seg.setMode(prevMode);
      seg.speed = prevSpeed;
      seg.intensity = prevIntensity;
      seg.setPalette(prevPalette);
      seg.setColor(0, prevColor);
      seg.check1 = prevC1; seg.check2 = prevC2; seg.check3 = prevC3;
      bri = prevBri;
      colorUpdated(CALL_MODE_DIRECT_CHANGE);
    }
    saved = false;
  }

  // ── Botones (mismo comportamiento que la v1) ──
  //  Botón 0 = D2 (GPIO4) · Botón 1 = D3 (GPIO0) · Botón 2 = D6 (GPIO12) · Botón 3 = D5 (GPIO14)
  void shortPress(uint8_t b) {
    Segment& seg = strip.getMainSegment();
    switch (b) {
      case 0: seg.speed = seg.speed * 4 / 5; colorUpdated(CALL_MODE_BUTTON); break;                 // más lento
      case 1: seg.speed = min(255, seg.speed * 5 / 4 + 1); colorUpdated(CALL_MODE_BUTTON); break;   // más rápido
      case 2: stepEffect(+1, CALL_MODE_BUTTON); break;                                             // siguiente efecto
      case 3: seg.setColor(0, stWheel(hw_random8())); colorUpdated(CALL_MODE_BUTTON); break;       // color aleatorio
    }
  }

  void longPress(uint8_t b) {
    switch (b) {
      case 0: if (bri) { bri = max(1, bri * 4 / 5); colorUpdated(CALL_MODE_BUTTON); } break;        // -20 % brillo
      case 1: bri = min(255, bri * 6 / 5 + 5); colorUpdated(CALL_MODE_BUTTON); break;               // +20 % brillo
      case 2: autoCycle = !autoCycle; lastCycle = 0; break;                                         // automático on/off
      case 3: shortPress(3); break;                                                                 // color aleatorio
    }
  }

  void comboPress(uint8_t pair) {
    if (pair == 0) { toggleOnOff(); colorUpdated(CALL_MODE_BUTTON); }  // B1+B2: encender/apagar
    else queuePhrase(0);                                               // B3+B4: frase aleatoria
  }

  void processButtons(uint32_t now) {
    for (uint8_t b = 0; b < 4; b++) {
      Btn& s = btn[b];
      const bool p = raw[b];
      if (p && !s.down) {
        s.down = true; s.t0 = now; s.longFired = false; s.consumed = false;
      } else if (!p && s.down) {
        s.down = false;
        if (!s.longFired && !s.consumed && now - s.t0 >= 50) shortPress(b);
      } else if (p && s.down && !s.longFired && !s.consumed && now - s.t0 >= LONG_MS) {
        s.longFired = true;
        Btn& partner = btn[b ^ 1];  // parejas: (0,1) y (2,3)
        if (partner.down && !partner.consumed) {
          partner.consumed = true;
          s.consumed = true;
          comboPress(b / 2);
        } else {
          longPress(b);
        }
      }
    }
  }

  // ── SinricPro ──
  void sinricMode(const String& m) {
    String lower = m;
    lower.trim();
    lower.toLowerCase();
    if (lower == "auto") { autoCycle = true; lastCycle = 0; return; }
    if (lower.startsWith("frase")) { queuePhrase(lower.substring(5).toInt()); return; }  // "frase" = aleatoria, "frase3"...
    autoCycle = false;
    uint8_t id = (lower.length() && isdigit(lower[0])) ? (uint8_t)constrain(lower.toInt(), 0, 255)
                                                       : findEffect(m.c_str());
    setEffect(id, CALL_MODE_DIRECT_CHANGE);
  }

  void startSinric() {
    if (!enabled || !sinricEnabled || stbridge::started()) return;
    if (appKey.length() < 10 || appSecret.length() < 10 || deviceId.length() < 10) return;
    stbridge::Callbacks cb;
    cb.onMode = [](const String& m) { if (instance) instance->sinricMode(m); };
    cb.onColor = [](uint8_t r, uint8_t g, uint8_t b) {
      strip.getMainSegment().setColor(0, RGBW32(r, g, b, 0));
      colorUpdated(CALL_MODE_DIRECT_CHANGE);
    };
    cb.onSpeed = [](int p) {  // 0..100 → 0..255 (100 = lo más rápido)
      strip.getMainSegment().speed = (uint8_t)(p * 255 / 100);
      colorUpdated(CALL_MODE_DIRECT_CHANGE);
    };
    cb.getSpeed = []() -> int { return strip.getMainSegment().speed * 100 / 255; };
    cb.onBrightness = [](int p) {
      uint8_t v = (uint8_t)(p * 255 / 100);
      if (p > 0 && v == 0) v = 1;
      if (v == 0 && bri) briLast = bri;
      bri = v;
      colorUpdated(CALL_MODE_DIRECT_CHANGE);
    };
    cb.getBrightness = []() -> int { return bri * 100 / 255; };
    cb.onMedia = [](const String& c) {
      if (!instance) return;
      if (c.equalsIgnoreCase("Next")) instance->stepEffect(+1, CALL_MODE_DIRECT_CHANGE);
      else if (c.equalsIgnoreCase("Previous")) instance->stepEffect(-1, CALL_MODE_DIRECT_CHANGE);
    };
    stbridge::begin(appKey, appSecret, deviceId, cb);
  }

  // ── Web ──
  void handleWeb(AsyncWebServerRequest* req) {
    if (req->hasParam("t")) {
      queueMessage(req->getParam("t")->value().c_str());
      req->send(200, "text/plain", "OK");
      return;
    }
    if (req->hasParam("f")) {
      queuePhrase(req->getParam("f")->value().toInt());
      req->send(200, "text/plain", "OK");
      return;
    }
    String page(FPSTR(ST_PAGE_HEAD));
    for (uint8_t i = 0; i < 5; i++) {
      if (!frases[i].length()) continue;
      page += F("<button onclick=\"go('f=");
      page += (i + 1);
      page += F("')\">");
      page += stHtmlEscape(frases[i]);
      page += F("</button>");
    }
    page += F("<button onclick=\"go('f=0')\">Frase aleatoria</button>");
    page += FPSTR(ST_PAGE_TAIL);
    req->send(200, "text/html", page);
  }

  void parseMap() {
    uint8_t tmp[ST_NUM_LETTERS];
    unsigned n = 0;
    int val = -1;
    for (unsigned i = 0; i <= mapStr.length(); i++) {
      char c = i < mapStr.length() ? mapStr[i] : ',';
      if (c >= '0' && c <= '9') val = (val < 0 ? 0 : val) * 10 + (c - '0');
      else if (val >= 0) {
        if (n < ST_NUM_LETTERS) tmp[n] = (uint8_t)min(val, 255);
        n++;
        val = -1;
      }
    }
    if (n == ST_NUM_LETTERS) memcpy(stMap, tmp, sizeof(stMap));
    else memcpy(stMap, kDefaultMap, sizeof(stMap));
  }

 public:
  void setup() override {
    instance = this;
    parseMap();
    strip.addEffect(255, &mode_stranger_things, _data_FX_MODE_STRANGER);
    fxId = findEffect("Stranger Things");
    server.on("/stranger", HTTP_GET, [this](AsyncWebServerRequest* req) { handleWeb(req); });
    initDone = true;
  }

  void connected() override { startSinric(); }

  void loop() override {
    if (!enabled || !initDone) return;
    const uint32_t now = millis();

    if (pending) {
      pending = false;
      char buf[ST_MSG_MAX + 1];
      strlcpy(buf, pendingBuf, sizeof(buf));
      startMessage(buf);
    }

    if (ownButtons) processButtons(now);

    if (stMsgActive) {
      if (strip.getMainSegment().mode != fxId) finishMessage(false);  // alguien cambió de efecto
      else if (stMsgDone) finishMessage(true);                         // mensaje terminado
    }

    if (autoCycle && !stMsgActive && bri > 0 && now - lastCycle >= autoSec * 1000UL) {
      lastCycle = now;
      stepEffect(+1, CALL_MODE_DIRECT_CHANGE);
    }

    if (sinricEnabled && WLED_CONNECTED) {
      if (!stbridge::started()) startSinric();
      else stbridge::handle();
    }
  }

  bool handleButton(uint8_t b) override {
    if (!enabled || !ownButtons || b > 3) return false;
    raw[b] = isButtonPressed(b);
    return true;  // WLED no hace su acción por defecto con estos botones
  }

  void addToJsonInfo(JsonObject& root) override {
    JsonObject user = root["u"];
    if (user.isNull()) user = root.createNestedObject("u");
    JsonArray a = user.createNestedArray(F("SinricPro"));
    if (!sinricEnabled) a.add(F("desactivado"));
    else a.add(stbridge::connected() ? F("conectado") : F("desconectado"));
    JsonArray m = user.createNestedArray(F("Mensajes"));
    m.add(F("<a href=\"/stranger\" target=\"_blank\">abrir página</a>"));
  }

  void addToJsonState(JsonObject& root) override {
    JsonObject st = root.createNestedObject(F("stranger"));
    st[F("auto")] = autoCycle;
    st[F("msg")] = (bool)stMsgActive;
  }

  // POST /json/state  {"stranger":{"text":"hola"}}  ·  {"stranger":{"frase":0}}  ·  {"stranger":{"auto":true}}
  void readFromJsonState(JsonObject& root) override {
    if (!initDone) return;
    JsonObject st = root[F("stranger")];
    if (st.isNull()) return;
    if (st[F("text")].is<const char*>()) queueMessage(st[F("text")].as<const char*>());
    if (st[F("frase")].is<int>()) queuePhrase(st[F("frase")].as<int>());
    if (st[F("auto")].is<bool>()) { autoCycle = st[F("auto")].as<bool>(); lastCycle = 0; }
  }

  void addToConfig(JsonObject& root) override {
    JsonObject top = root.createNestedObject(FPSTR(_name));
    top[F("enabled")] = enabled;
    top[F("botones")] = ownButtons;
    top[F("sinric")] = sinricEnabled;
    top[F("app_key")] = appKey;
    top[F("app_secret")] = appSecret;
    top[F("device_id")] = deviceId;
    top[F("ms_letra")] = stCfgLetterMs;
    top[F("ms_pausa")] = stCfgGapMs;
    top[F("intro")] = stCfgIntro;
    top[F("auto_seg")] = autoSec;
    top[F("mapa")] = mapStr;
    for (uint8_t i = 0; i < 5; i++) top[String(F("frase")) + (i + 1)] = frases[i];
  }

  bool readFromConfig(JsonObject& root) override {
    JsonObject top = root[FPSTR(_name)];
    bool complete = !top.isNull();
    complete &= getJsonValue(top[F("enabled")], enabled, true);
    complete &= getJsonValue(top[F("botones")], ownButtons, true);
    complete &= getJsonValue(top[F("sinric")], sinricEnabled, false);
    complete &= getJsonValue(top[F("app_key")], appKey, String());
    complete &= getJsonValue(top[F("app_secret")], appSecret, String());
    complete &= getJsonValue(top[F("device_id")], deviceId, String());
    complete &= getJsonValue(top[F("ms_letra")], stCfgLetterMs, (uint16_t)2000);
    complete &= getJsonValue(top[F("ms_pausa")], stCfgGapMs, (uint16_t)250);
    complete &= getJsonValue(top[F("intro")], stCfgIntro, true);
    complete &= getJsonValue(top[F("auto_seg")], autoSec, (uint16_t)10);
    complete &= getJsonValue(top[F("mapa")], mapStr, String(kDefaultMapStr));
    for (uint8_t i = 0; i < 5; i++) {
      String key = String(F("frase")) + (i + 1);
      getJsonValue(top[key], frases[i]);  // si no existe se queda la frase por defecto
    }
    appKey.trim(); appSecret.trim(); deviceId.trim();
    stCfgLetterMs = constrain(stCfgLetterMs, 100, 10000);
    stCfgGapMs = constrain(stCfgGapMs, 0, 5000);
    autoSec = constrain(autoSec, 2, 3600);
    parseMap();
    return complete;
  }

  uint16_t getId() override { return USERMOD_ID_UNSPECIFIED; }
};

const char StrangerThingsUsermod::_name[] PROGMEM = "StrangerThings";
StrangerThingsUsermod* StrangerThingsUsermod::instance = nullptr;

static StrangerThingsUsermod stranger_things;
REGISTER_USERMOD(stranger_things);
