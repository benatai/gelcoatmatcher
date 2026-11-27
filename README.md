# Gelcoat Matcher: blueprint

A pocket spectral colour-matcher for gelcoat. You measure the cured gelcoat on the boat once and save it. Then you dip the same probe into the liquid gelcoat while you tint it. The screen shows live how far the mix is from the boat (ΔE00) and which way to correct it ("too yellow → add a little blue").

```
 ┌──────────── probe ─────────────┐   USB-C (or BLE)    ┌──────────── client ─────────────┐
 │ AS7343 14-ch spectral sensor   │  text cmds  ─────▶  │ Web app (Chrome/Edge, no install)│
 │ + on-board white LED           │  ◀───── JSON lines  │   or Python CLI                  │
 │ ESP32-S3-Zero, Zephyr firmware │                     │ colour math, references, UI      │
 └────────────────────────────────┘                     └──────────────────────────────────┘
```

![Live match screen](docs/screenshot-live-match.png)

| Folder | What |
|---|---|
| `firmware/` | Zephyr application (C) for the ESP32-S3-Zero |
| `firmware/prebuilt/` | Ready-to-flash USB build (`gelcoat-probe-usb.bin`) |
| `client/web/` | Web client: `index.html` and `colormath.js` |
| `client/python/` | Command-line client `gelcoat_cli.py` |
| `tests/` | Colour-math cross-checks, UI smoke test, fake probe for testing without hardware |

---

## 1. Design choices (made for ease of use)

| Decision | Why |
|---|---|
| **The firmware sends raw spectra and the client does all the colour maths** | The firmware stays small and stable. Colour science changes (white reference, offsets, tolerances) happen in the client without re-flashing. |
| **One USB-C cable for flashing, power and data** | The ESP32-S3's built-in USB-Serial-JTAG shows up as a normal serial port on Windows, macOS and Linux with no driver. |
| **Plain-text commands in, one JSON object per line out** | You can drive it from any terminal (`measure`, `stream 250`) and it is trivial to parse. The same protocol runs over BLE. |
| **Web client using Web Serial / Web Bluetooth** | Nothing to install. Open a page in Chrome or Edge and click Connect. It works on a workshop laptop, and over Bluetooth on an Android phone. |
| **The firmware handles auto-gain and dark subtraction** | You never touch gain or integration settings. Ambient light leaking into the probe is cancelled with an LED-off frame. |
| **Output in "basic counts" = counts ÷ (gain × integration time)** | Readings stay comparable when auto-gain changes the gain mid-session. |
| **White calibration, then reflectance, then CIELAB, then ΔE2000** | This gives a perceptual "how different does it look" number with standard tolerance bands. It also gives ΔL/Δa/Δb, which become tinting hints. |
| **A spectral mismatch % is shown alongside** | Two mixes can look identical under one light and differ under another (metamerism). A low spectral mismatch means the match holds under all light. |
| **The BOOT button takes a measurement** | You can hold the probe on the hull with one hand and press the button with the other. |
| **Everything is saved in the browser** (references, calibration, settings), with JSON export/import | References survive between jobs. The CLI uses the same file format. |

---

## 2. Wiring

The Adafruit board already has a 3.3 V regulator, level shifting and I²C pull-ups, so it needs **4 wires and no other parts**. The easiest option is a STEMMA QT / Qwiic cable with female sockets (Adafruit #4397) or bare ends.

| ESP32-S3-Zero pin | AS7343 breakout | STEMMA QT wire colour |
|---|---|---|
| **3V3** | VIN | red |
| **GND** | GND | black |
| **GPIO1** | SDA | blue |
| **GPIO2** | SCL | yellow |

```
   Waveshare ESP32-S3-Zero                      Adafruit AS7343
  ┌───────────────────────┐                   ┌──────────────────────┐
  │        [USB-C]        │                   │   (LED)  [AS7343]    │
  │                       │                   │                      │
  │  3V3  ●───────────────┼────── red ───────▶│● VIN                 │
  │  GND  ●───────────────┼───── black ──────▶│● GND                 │
  │  GPIO1●───────────────┼───── blue ───────▶│● SDA                 │
  │  GPIO2●───────────────┼──── yellow ──────▶│● SCL                 │
  │                       │                   │  INT / GPIO: unused  │
  │  GPIO21 = RGB status  │                   └──────────────────────┘
  │  GPIO0  = BOOT button │
  └───────────────────────┘
```

Why these pins: GPIO1 and GPIO2 have no boot-strapping role on the ESP32-S3. GPIO21 drives the Zero's on-board WS2812, which the firmware uses as a status light. GPIO0 is the BOOT button, which triggers a measurement.

**The illumination LED is already on the Adafruit board.** It is the white LED driven by the AS7343's own LED driver. The firmware switches it on and off and sets its current (default 12 mA) over I²C, so it needs no extra wiring.

**Status LED:** white means booting, dim blue means idle, green means measuring, cyan means streaming, and red means sensor not found (check the wiring).

---

## 3. The probe head (this matters more than the electronics)

The match is only as good as the **repeatability of the geometry**. The boat, the white card and the liquid must all be seen through exactly the same optical path.

```
        cable
          │
   ┌──────┴──────┐  ← Adafruit board glued/screwed to the cap, sensor + LED facing down
   │▓▓▓▓▓▓▓▓▓▓▓▓▓│
   │▓  LED  SENS▓│  ← small black foam divider between LED and sensor (blocks direct glare)
   │▓     ║     ▓│
   │▓     ║     ▓│  ← matte-black tube, ~25 mm ID, 8–10 mm tall (fixed stand-off)
   │▓     ║     ▓│
   └═════════════┘  ← thin PE film / freezer-bag sleeve stretched over the end (O-ring holds it)
      sample side
```

* **Sleeve the probe in thin polyethylene film** (cling film or a zip-bag) for every measurement, including the white card and the boat. Only the film touches the liquid. PE/PP tolerate styrene for the minutes you need. Styrene attacks PLA, ABS, polystyrene and acrylic, so **never let a 3D-printed part or the board touch the gelcoat**. Use a fresh film for each batch.
* Make the body **matte black**, and **light-tight** so the dark-frame subtraction has little to do.
* **White reference:** use a piece of plain matte white card (or a white ceramic tile) that you keep only for this. Keep it clean. The "white card reflectance" setting (0.90 by default) only shifts absolute L\*. It barely affects the difference you are matching on.
* **Boat:** clean and polish a small spot first (oxidised, chalky gelcoat reads lighter than it looks once polished). Hold the probe perpendicular, press lightly and keep it still.
* **Liquid:** stir well. Dip the probe at least about 1 cm deep so the layer is optically opaque. Tilt it in, so no bubble sits on the film. Keep the probe in the same spot and orientation while you stir in pigment slowly.

### Wet vs cured offset

Liquid gelcoat does not read exactly like the cured surface (gloss, resin clarity, slight shift during cure). For the best result, do this once per colour family:
1. Tint until the live ΔE is below 1.
2. Brush a small test patch on waxed glass or a scrap and let it cure. Measure it with **Measure boat colour** (name it "test chip").
3. Compare the test-chip Lab with the boat reference. Enter the difference (boat − chip) as ΔL\*, Δa\*, Δb\* under **Advanced → Wet → cured correction**.
4. Re-tint against the boat with the correction active.

---

## 4. Firmware (Zephyr)

### Board target

Zephyr has no `esp32s3_zero` board yet. The in-tree **`esp32s3_matrix`** board is Waveshare's sibling board on the *same module* (ESP32-S3FH4R2, 4 MB flash / 2 MB PSRAM, USB-Serial-JTAG on USB-C, BOOT on GPIO0). `firmware/boards/esp32s3_matrix_esp32s3_procpu.overlay` turns it into a Zero: it removes the 8×8 matrix, puts the single WS2812 on GPIO21, and routes I2C0 to GPIO1/2. Zephyr applies the overlay automatically.

### Structure

```
src/
  as7343.[ch]        register-level driver: ID check, reset, 18-channel auto-SMUX,
                     gain / ATIME / ASTEP, LED driver, blocking read + saturation flag
  measure.[ch]       auto-gain → N lit frames (averaged) → LED-off dark frame →
                     basic counts = (lit − dark) / (gain × t_int)
  protocol.[ch]      line assembly per transport, command queue, JSON output
  transport_usb.c    USB-Serial-JTAG (chosen node gelcoat,uart)
  transport_ble.c    BLE Nordic UART Service (CONFIG_GELCOAT_BLE)
  status_led.[ch]    WS2812 status colours
  main.c             command parser, streaming loop, BOOT-button trigger
```

### Build and flash

```bash
# one-time Zephyr setup (see Zephyr "Getting Started"), then:
west init ~/zephyrproject && cd ~/zephyrproject && west update
west packages pip --install
west sdk install -t xtensa-espressif_esp32s3_zephyr-elf

# USB build
west build -p -b esp32s3_matrix/esp32s3/procpu /path/to/gelcoat-matcher/firmware
west flash            # uses esptool over the same USB-C cable

# Wireless (BLE) build: also needs the Espressif radio blobs once
west blobs fetch hal_espressif
west build -p -b esp32s3_matrix/esp32s3/procpu /path/to/gelcoat-matcher/firmware -- -DEXTRA_CONF_FILE=overlay-ble.conf
west flash
```

To skip the toolchain, flash the prebuilt USB image directly:
`esptool --chip esp32s3 -p <PORT> write-flash 0x0 firmware/prebuilt/gelcoat-probe-usb.bin`.
If flashing doesn't start, hold **BOOT** while you plug in USB-C.

*Build status:* the USB build compiles with no warnings against Zephyr main (4.5.99) and SDK 1.0.1, using 137 kB of flash. The BLE variant's application code compiles. I couldn't link it here because the Espressif radio blobs weren't downloadable in my build environment; `west blobs fetch` on your machine fixes that.

### Wireless option

With the BLE build, the probe advertises as **GelcoatProbe** and the web app's **Connect Bluetooth** button connects over Web Bluetooth. That works in Chrome/Edge on desktop and Chrome on Android. Power the probe from a small USB power bank, because the Zero has no battery charger. USB still works at the same time.

---

## 5. Protocol

Commands are text, one per line. Replies are one JSON object per line, so a client can skip any line that doesn't start with `{` (such as bootloader messages at reset).

| Command | Reply |
|---|---|
| `info` | `{"type":"info","fw":"1.0.0","sensor_ok":1,"names":[…],"nm":[…]}` |
| `get` | `{"type":"cfg","gain":7,"gain_x":64.0,"atime":29,"astep":599,"tint":50.04,"led":12,"avg":2,"dark":1,"auto":1,…}` |
| `set led=12 avg=2 auto=1 dark=1` (also `gain= atime= astep=`) | `cfg` object |
| `measure` (or `m`) | `meas` object, `"src":"cmd"` |
| `stream 250` / `stop` | `ok`, then `meas` objects with `"src":"stream"` |
| *(BOOT button)* | `meas` with `"src":"button"` |
| `ping` / `help` | `pong` / list |

A measurement:
```json
{"type":"meas","src":"stream","seq":42,"t":81234,"gain":64.0,"tint":50.04,"led":12,"avg":2,
 "sat":0,"peak":0.512,"ch":[0.081,0.112,0.163,0.201,0.226,0.244,0.251,0.262,0.247,0.224,0.158,0.257,1.73]}
```
`ch` is in basic counts, ordered by wavelength: F1 405, F2 425, FZ 450, F3 475, F4 515, F5 550, FY 555, FXL 600, F6 640, F7 690, F8 745 nm, NIR 855 nm, VIS (clear).

Timing: each reading is 3 integrations of 50 ms (the 18-channel auto-SMUX), plus auto-gain and a dark frame. That gives roughly 1–1.5 readings per second when streaming, which suits slow mixing.

---

## 6. Clients

### Web (recommended)

```bash
cd client/web
python -m http.server 8000      # Web Serial/Bluetooth need http://localhost or https
# open http://localhost:8000 in Chrome or Edge
```

1. **Connect USB**, then pick the ESP32-S3 port. Only Espressif devices are listed.
2. **Calibrate white**: probe on the white card.
3. **Measure boat colour**: give it a name. It takes 5 readings and warns you if they disagree (the probe moved).
4. Pick the reference, dip the probe in the mix, then **Start live match**.
   * The big number is **ΔE00**. Below 1 the difference isn't visible, 1–2 is very close, 2–3.5 is noticeable side by side, and above 3.5 it is off.
   * Three sliders show where the mix sits relative to the target (centre line) on light/dark, green/red and blue/yellow. The hint names the biggest correction first.
   * The status line shows "Still mixing / settling" until readings stop moving.
   * The trend chart shows convergence. The spectrum chart shows the target (dashed) against the mix.

### Python CLI

```bash
pip install pyserial
python client/python/gelcoat_cli.py white
python client/python/gelcoat_cli.py ref "Port hull aft"
python client/python/gelcoat_cli.py match "Port hull aft"   # live line, Ctrl-C to stop
python client/python/gelcoat_cli.py log run1.csv            # raw spectra for your own analysis
```

---

## 7. Colour math, accuracy and limits

* Reflectance per channel is (sample ÷ white) × white-card reflectance. It is interpolated across 380–780 nm and integrated against CIE 1931 2° and D65 to get XYZ, then CIELAB, then CIEDE2000. `tests/test_colormath.py` checks this against the `colour-science` library (ΔE2000 error below 1e-13, spectrum→Lab below 2e-5 ΔE).
* The AS7343 filters are 20–50 nm wide, so **absolute** Lab values are approximate. **Differences** measured with the same probe, film and LED setting are what the tool relies on, and those are much more trustworthy. Don't compare numbers across different probes.
* Keep the **LED current the same** for white, boat and mix. The app warns you if it changed.
* The tinting hints come from Lab directions, not from your pigment set. Treat them as "which way", not "how much". Add pigment in small steps.
* Fluorescent whitening in some white cards can skew the violet channels slightly. A ceramic tile avoids this.
* The WS2812 colour order on some Zero batches is GRB rather than RGB. If the status colours look swapped, change `color-mapping` in the overlay.

## 8. Testing without hardware

```bash
pip install colour-science numpy playwright pyserial
python tests/test_colormath.py           # JS and Python maths vs colour-science
python tests/ui_smoke_test.py            # web UI end-to-end against a simulated probe
python tests/fake_probe.py               # prints a /dev/pts/N path, then:
python client/python/gelcoat_cli.py --port /dev/pts/N match
```
