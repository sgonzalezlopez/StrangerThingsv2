# StrangerThings v2

WLED 16 en el ESP8266 de la guirnalda, con un usermod propio (`usermods/stranger_things`) que añade:

- **Efecto "Stranger Things"**: escribe textos encendiendo una bombilla por letra (con Ñ y tildes).
- **SinricPro** (Alexa / Google) con el mismo dispositivo "SmartThings" de la v1.
- **4 botones** con pulsación corta, larga y combinaciones, igual que la v1.
- **Página `/stranger`** para enviar mensajes y frases desde el móvil.

## 1. Preparar el proyecto (una sola vez)

Necesitas VS Code con la extensión PlatformIO, **Git** y **Node.js LTS**.

```powershell
cd "C:\Users\sgonz\OneDrive\Documentos\Arduino\StrangerThings v2"
powershell -ExecutionPolicy Bypass -File .\instalar.ps1
```

El script descarga WLED v16.0.0 en esta misma carpeta y ejecuta `npm ci`.

> La carpeta está dentro de OneDrive. La compilación ya va a `%USERPROFILE%\.pio-build`, pero `node_modules` y el código de WLED sí se sincronizan. Si molesta, mueve la carpeta fuera de OneDrive (por ejemplo `C:\dev\StrangerThings-v2`).

## 2. Compilar y flashear

1. Abre la carpeta en VS Code.
2. En PlatformIO elige el entorno **strangerthings** → *Build*.
3. Conecta el ESP por USB → *Upload*. **El primer flasheo, por USB**: el sketch antiguo no deja sitio para una actualización OTA de este tamaño.
4. Si quieres empezar limpio: *Erase Flash* antes de *Upload*.

Más adelante puedes actualizar por WiFi (ver el final de `platformio_override.ini`) o subiendo el `.bin` en WLED → Config → Security & Updates.

## 3. Primera configuración en WLED

1. Conéctate a la WiFi **WLED-AP** (contraseña `wled1234`) y configura tu red.
2. **Config → LED Preferences** (ya vienen por defecto, comprueba):
   - GPIO 2, 50 LEDs, orden de color **RGB**.
   - Botones (el orden importa):

     | Botón WLED | Pin | GPIO | Tipo |
     |---|---|---|---|
     | 0 | D2 | 4 | Push inverted (activo en alto) |
     | 1 | D3 | 0 | Pushbutton |
     | 2 | D6 | 12 | Push inverted (activo en alto) |
     | 3 | D5 | 14 | Push inverted (activo en alto) |

     Esto replica la v1: D2, D6 y D5 se leían activos en ALTO (módulos táctiles tipo TTP223) y D3 activo en BAJO.
3. **Config → Usermods → StrangerThings**:

   | Campo | Qué es |
   |---|---|
   | enabled | Activa el usermod |
   | botones | Si está activo, el usermod controla los 4 botones (si no, WLED usa sus presets) |
   | sinric | Activa SinricPro |
   | app_key / app_secret / device_id | Los mismos que en `StrangerThings.ino` de la v1 |
   | ms_letra / ms_pausa | Duración de cada letra y pausa entre letras en los mensajes |
   | intro | Parpadeo rojo de 3 s antes de cada mensaje |
   | auto_seg | Segundos entre efectos en modo automático |
   | mapa | 27 números separados por comas: LED de a…n, ñ, o…z |
   | frase1…frase5 | Frases para los botones, la página y SinricPro |

   Tras cambiar las claves de SinricPro, **reinicia** el ESP.

## 4. Uso

### Botones
| Botón | Corta | Larga (>1 s) |
|---|---|---|
| B1 (D2) | Más lento | −20 % brillo |
| B2 (D3) | Más rápido | +20 % brillo |
| B3 (D6) | Siguiente efecto | Automático on/off |
| B4 (D5) | Color aleatorio | Color aleatorio |
| **B1+B2** (largo) | | Encender / apagar |
| **B3+B4** (largo) | | Frase aleatoria |

### Mensajes
- Página: `http://<ip>/stranger`
- Directo: `http://<ip>/stranger?t=hola` · `?f=3` (frase 3) · `?f=0` (aleatoria)
- JSON API: `POST /json/state` con `{"stranger":{"text":"hola"}}`, `{"stranger":{"frase":0}}` o `{"stranger":{"auto":true}}`
- Como efecto: elige **Stranger Things** en WLED y pon el texto en el **nombre del segmento**. Lo escribe en bucle. Guárdalo como preset para tener frases fijas.

### SinricPro (Alexa / Google)
| Control | Efecto |
|---|---|
| Modo `AUTO` | Cambia de efecto cada `auto_seg` segundos |
| Modo con número | Pone ese efecto de WLED (los números **no** son los de la v1) |
| Modo con nombre | Busca el efecto de WLED por nombre, p. ej. `Rainbow` |
| Modo `frase` / `frase1`…`frase5` | Escribe una frase aleatoria o concreta |
| Color, Brillo | Color principal y brillo |
| Velocidad 0–100 | 100 = lo más rápido (en la v1 era al revés) |
| Siguiente / Anterior | Efecto siguiente / anterior |

**Revisa los valores del modo en el portal de SinricPro**: en la v1 eran números de WS2812FX y ahora mandan los de WLED. El dispositivo y su ID siguen siendo los mismos, así que las rutinas de Alexa/Google no se pierden.

## Notas
- El usermod se ha escrito para WLED v16.0.0 y no se ha podido compilar aquí. Si la primera compilación da errores, son probablemente detalles de la API de WLED: pásame el error.
- SinricPro va sin SSL (`SINRICPRO_NOSSL`) para que quepa en el ESP8266. Los mensajes siguen firmados con tu `app_secret`, pero no van cifrados.
- Se ha desactivado la emulación de Alexa propia de WLED para no tener el dispositivo duplicado en Alexa.
- Los botones del usermod sustituyen las acciones por defecto de WLED en esos botones (incluido el reset largo del botón 0).
