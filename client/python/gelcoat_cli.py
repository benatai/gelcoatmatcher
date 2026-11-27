#!/usr/bin/env python3
"""
Gelcoat matcher - command-line client (alternative to the web app).

  pip install pyserial
  python gelcoat_cli.py ports                 list serial ports
  python gelcoat_cli.py white                 calibrate on the white card
  python gelcoat_cli.py ref "Port hull"       measure + save a boat reference
  python gelcoat_cli.py list                  show saved references
  python gelcoat_cli.py match ["Port hull"]   live ΔE00 vs a reference (Ctrl-C to stop)
  python gelcoat_cli.py log out.csv           stream raw channel data to CSV
  python gelcoat_cli.py raw "info"            send any firmware command

Add --port COM5 / --port /dev/ttyACM0 if auto-detect picks the wrong port.
Data is kept in ~/.gelcoat_matcher.json, same format as the web app's Export.
"""
import argparse, json, math, sys, time, pathlib, datetime

try:
    import serial, serial.tools.list_ports
except ImportError:
    sys.exit("pip install pyserial")

STORE = pathlib.Path.home() / ".gelcoat_matcher.json"
ESPRESSIF_VID = 0x303A

# ---------------------------------------------------------------- colour math
# (mirror of client/web/colormath.js - tests/test_colormath.py checks both)
CMF_X = [0.001368, 0.004243, 0.01431, 0.04351, 0.13438, 0.2839, 0.34828, 0.3362, 0.2908, 0.19536, 0.09564, 0.03201, 0.0049, 0.0093, 0.06327, 0.1655, 0.2904, 0.43345, 0.5945, 0.7621, 0.9163, 1.0263, 1.0622, 1.0026, 0.85445, 0.6424, 0.4479, 0.2835, 0.1649, 0.0874, 0.04677, 0.0227, 0.011359, 0.00579, 0.002899, 0.00144, 0.00069, 0.000332, 0.000166, 8.3e-05, 4.2e-05]
CMF_Y = [3.9e-05, 0.00012, 0.000396, 0.00121, 0.004, 0.0116, 0.023, 0.038, 0.06, 0.09098, 0.13902, 0.20802, 0.323, 0.503, 0.71, 0.862, 0.954, 0.99495, 0.995, 0.952, 0.87, 0.757, 0.631, 0.503, 0.381, 0.265, 0.175, 0.107, 0.061, 0.032, 0.017, 0.00821, 0.004102, 0.002091, 0.001047, 0.00052, 0.000249, 0.00012, 6e-05, 3e-05, 1.5e-05]
CMF_Z = [0.00645, 0.02005, 0.06785, 0.2074, 0.6456, 1.3856, 1.74706, 1.77211, 1.6692, 1.28764, 0.81295, 0.46518, 0.272, 0.1582, 0.07825, 0.04216, 0.0203, 0.00875, 0.0039, 0.0021, 0.00165, 0.0011, 0.0008, 0.00034, 0.00019, 5e-05, 2e-05, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0]
D65 = [49.9755, 54.6482, 82.7549, 91.486, 93.4318, 86.6823, 104.865, 117.008, 117.812, 114.861, 115.923, 108.811, 109.354, 107.802, 104.79, 107.689, 104.405, 104.046, 100.0, 96.3342, 95.788, 88.6856, 90.0062, 89.5991, 87.6987, 83.2886, 83.6992, 80.0268, 80.2146, 82.2778, 78.2842, 69.7213, 71.6091, 74.349, 61.604, 69.8856, 75.087, 63.5927, 46.4182, 66.8054, 63.3828]
CH_NAMES = ["F1", "F2", "FZ", "F3", "F4", "F5", "FY", "FXL", "F6", "F7", "F8", "NIR", "VIS"]
CH_NM = [405, 425, 450, 475, 515, 550, 555, 600, 640, 690, 745, 855, 0]
VIS_IDX = list(range(11))


def reflectance(ch, white, white_refl=0.90):
    return [max(0.0, ch[i] / white[i] * white_refl) if white[i] > 0 else 0.0 for i in VIS_IDX]


def spectrum(refl):
    nm = [CH_NM[i] for i in VIS_IDX]
    out = []
    for k in range(len(CMF_X)):
        w = 380 + 10 * k
        if w <= nm[0]:
            v = refl[0]
        elif w >= nm[-1]:
            v = refl[-1]
        else:
            j = 0
            while nm[j + 1] < w:
                j += 1
            t = (w - nm[j]) / (nm[j + 1] - nm[j])
            v = refl[j] + t * (refl[j + 1] - refl[j])
        out.append(v)
    return out


def spectrum_to_xyz(sp):
    X = sum(s * d * c for s, d, c in zip(sp, D65, CMF_X))
    Y = sum(s * d * c for s, d, c in zip(sp, D65, CMF_Y))
    Z = sum(s * d * c for s, d, c in zip(sp, D65, CMF_Z))
    N = sum(d * c for d, c in zip(D65, CMF_Y))
    return [100 * X / N, 100 * Y / N, 100 * Z / N]


WHITE_XYZ = spectrum_to_xyz([1.0] * len(CMF_X))


def xyz_to_lab(xyz):
    def f(t):
        return t ** (1 / 3) if t > 216 / 24389 else (24389 / 27 * t + 16) / 116
    fx, fy, fz = (f(xyz[i] / WHITE_XYZ[i]) for i in range(3))
    return [116 * fy - 16, 500 * (fx - fy), 200 * (fy - fz)]


def lab_of(ch, white, white_refl=0.90, offset=(0, 0, 0)):
    lab = xyz_to_lab(spectrum_to_xyz(spectrum(reflectance(ch, white, white_refl))))
    return [lab[i] + offset[i] for i in range(3)]


def delta_e2000(l1, l2):
    L1, a1, b1 = l1
    L2, a2, b2 = l2
    rad, deg = math.pi / 180, 180 / math.pi
    C1, C2 = math.hypot(a1, b1), math.hypot(a2, b2)
    Cb = (C1 + C2) / 2
    G = 0.5 * (1 - math.sqrt(Cb ** 7 / (Cb ** 7 + 25 ** 7)))
    a1p, a2p = (1 + G) * a1, (1 + G) * a2
    C1p, C2p = math.hypot(a1p, b1), math.hypot(a2p, b2)

    def hp(a, b):
        if a == 0 and b == 0:
            return 0.0
        h = math.atan2(b, a) * deg
        return h + 360 if h < 0 else h
    h1p, h2p = hp(a1p, b1), hp(a2p, b2)
    dLp, dCp = L2 - L1, C2p - C1p
    dhp = 0.0
    if C1p * C2p != 0:
        dhp = h2p - h1p
        if dhp > 180:
            dhp -= 360
        elif dhp < -180:
            dhp += 360
    dHp = 2 * math.sqrt(C1p * C2p) * math.sin(dhp * rad / 2)
    Lbp, Cbp = (L1 + L2) / 2, (C1p + C2p) / 2
    hbp = h1p + h2p
    if C1p * C2p != 0:
        if abs(h1p - h2p) > 180:
            hbp += 360 if hbp < 360 else -360
        hbp /= 2
    T = (1 - 0.17 * math.cos((hbp - 30) * rad) + 0.24 * math.cos(2 * hbp * rad)
         + 0.32 * math.cos((3 * hbp + 6) * rad) - 0.20 * math.cos((4 * hbp - 63) * rad))
    dTheta = 30 * math.exp(-(((hbp - 275) / 25) ** 2))
    RC = 2 * math.sqrt(Cbp ** 7 / (Cbp ** 7 + 25 ** 7))
    SL = 1 + 0.015 * (Lbp - 50) ** 2 / math.sqrt(20 + (Lbp - 50) ** 2)
    SC, SH = 1 + 0.045 * Cbp, 1 + 0.015 * Cbp * T
    RT = -math.sin(2 * dTheta * rad) * RC
    return math.sqrt((dLp / SL) ** 2 + (dCp / SC) ** 2 + (dHp / SH) ** 2 + RT * (dCp / SC) * (dHp / SH))


def hints(mix, ref, thr=0.4):
    dL, da, db = (mix[i] - ref[i] for i in range(3))
    out = []
    if dL > thr: out.append((abs(dL), "too LIGHT  -> add a touch of black / darkest tint"))
    if dL < -thr: out.append((abs(dL), "too DARK   -> add uncoloured / white gelcoat"))
    if da > thr: out.append((abs(da), "too RED    -> add a little green (or less red)"))
    if da < -thr: out.append((abs(da), "too GREEN  -> add a little red (or less green)"))
    if db > thr: out.append((abs(db), "too YELLOW -> add a little blue (or less yellow)"))
    if db < -thr: out.append((abs(db), "too BLUE   -> add a little yellow (or less blue)"))
    return (dL, da, db), [t for _, t in sorted(out, reverse=True)]


def verdict(dE):
    for lim, txt in ((1, "MATCH"), (2, "very close"), (3.5, "close"), (6, "off")):
        if dE < lim:
            return txt
    return "far off"


def mean_ch(lst):
    return [sum(c[i] for c in lst) / len(lst) for i in range(len(lst[0]))]

# ---------------------------------------------------------------- device link


class Probe:
    def __init__(self, port=None):
        if port is None:
            cands = [p for p in serial.tools.list_ports.comports() if p.vid == ESPRESSIF_VID]
            if not cands:
                sys.exit("No ESP32-S3 found. Plug in the probe or pass --port.")
            port = cands[0].device
        s = serial.Serial()
        s.port, s.baudrate, s.timeout = port, 115200, 0.2
        s.dtr = False   # keep reset / boot-mode lines released on open
        s.rts = False
        s.open()
        self.s, self.buf = s, b""
        time.sleep(0.3)
        self.cmd("stop")

    def cmd(self, line):
        self.s.write((line + "\n").encode())

    def lines(self, timeout=None):
        end = None if timeout is None else time.time() + timeout
        while end is None or time.time() < end:
            self.buf += self.s.read(512)
            while b"\n" in self.buf:
                raw, self.buf = self.buf.split(b"\n", 1)
                raw = raw.strip()
                if raw.startswith(b"{"):
                    try:
                        yield json.loads(raw)
                    except ValueError:
                        pass

    def wait(self, typ, timeout=6.0, src=None):
        for m in self.lines(timeout):
            if m.get("type") == "err":
                sys.exit("probe error: " + m.get("msg", "?"))
            if m.get("type") == typ and (src is None or m.get("src") == src):
                return m
        sys.exit(f"timeout waiting for '{typ}' from probe")

    def measure(self):
        self.cmd("measure")
        return self.wait("meas", src="cmd")

    def measure_avg(self, n=5):
        return [self.measure() for _ in range(n)]

    def apply(self, st):
        s = st["settings"]
        self.cmd(f"set led={s['led']} avg={s['avg']} auto={s['auto']} dark=1")
        self.wait("cfg")

# ---------------------------------------------------------------- storage


def load():
    st = {"white": None, "refs": [], "activeRef": None,
          "settings": {"led": 12, "avg": 2, "auto": 1, "whiteRefl": 0.9, "smooth": 3, "offset": [0, 0, 0]}}
    if STORE.exists():
        st.update(json.loads(STORE.read_text()))
    return st


def store(st):
    STORE.write_text(json.dumps(st, indent=1))

# ---------------------------------------------------------------- commands


def need_white(st):
    if not st.get("white"):
        sys.exit("Calibrate first:  python gelcoat_cli.py white")


def find_ref(st, name):
    if not st["refs"]:
        sys.exit("No references saved yet:  python gelcoat_cli.py ref \"name\"")
    if name is None:
        return next((r for r in st["refs"] if r["id"] == st.get("activeRef")), st["refs"][0])
    for r in st["refs"]:
        if r["name"].lower() == name.lower():
            return r
    sys.exit(f"No reference called '{name}'. Try: python gelcoat_cli.py list")


def c_white(a, st):
    p = Probe(a.port); p.apply(st)
    input("Put the sleeved probe flat on the WHITE card and press Enter...")
    ms = p.measure_avg(5)
    st["white"] = {"ch": mean_ch([m["ch"] for m in ms]), "led": ms[0]["led"],
                   "date": datetime.datetime.now().isoformat()}
    store(st); print("White calibration saved.")


def c_ref(a, st):
    need_white(st)
    p = Probe(a.port); p.apply(st)
    input(f"Hold the probe still on the boat ('{a.name}') and press Enter...")
    ms = p.measure_avg(5)
    w, wr = st["white"]["ch"], st["settings"]["whiteRefl"]
    labs = [lab_of(m["ch"], w, wr) for m in ms]
    ch = mean_ch([m["ch"] for m in ms])
    lab = lab_of(ch, w, wr)
    spread = max(delta_e2000(l, lab) for l in labs)
    ref = {"id": format(int(time.time() * 1000), "x"), "name": a.name, "ch": ch, "led": ms[0]["led"],
           "date": datetime.datetime.now().isoformat(), "spread": spread}
    st["refs"].insert(0, ref); st["activeRef"] = ref["id"]; store(st)
    print(f"Saved '{a.name}'  L*={lab[0]:.1f} a*={lab[1]:.1f} b*={lab[2]:.1f}  (spread ΔE {spread:.2f})")
    if spread > 0.8:
        print("  ! readings varied - the probe may have moved; consider measuring again")


def c_list(a, st):
    w = st.get("white")
    for r in st["refs"]:
        lab = lab_of(r["ch"], w["ch"], st["settings"]["whiteRefl"]) if w else [float("nan")] * 3
        mark = "*" if r["id"] == st.get("activeRef") else " "
        print(f"{mark} {r['name']:<28} L*={lab[0]:5.1f} a*={lab[1]:6.1f} b*={lab[2]:6.1f}  {r['date'][:10]}")


def c_match(a, st):
    need_white(st)
    ref = find_ref(st, a.name)
    s = st["settings"]
    w, wr, off = st["white"]["ch"], s["whiteRefl"], s.get("offset", [0, 0, 0])
    tgt = lab_of(ref["ch"], w, wr)
    p = Probe(a.port); p.apply(st)
    p.cmd("stream 200")
    hist, best = [], 1e9
    print(f"Matching against '{ref['name']}'  (Ctrl-C to stop)\n")
    try:
        for m in p.lines():
            if m.get("type") != "meas":
                continue
            hist = (hist + [m["ch"]])[-max(1, s["smooth"]):]
            mix = lab_of(mean_ch(hist), w, wr, off)
            dE = delta_e2000(tgt, mix)
            best = min(best, dE)
            (dL, da, db), h = hints(mix, tgt)
            bar = "#" * min(40, int(dE * 4))
            sat = "  SATURATED" if m.get("sat") else ""
            print(f"\rΔE00 {dE:5.2f} {verdict(dE):<10} best {best:5.2f} | dL {dL:+5.1f} da {da:+5.1f} db {db:+5.1f} "
                  f"| {h[0] if h and dE >= 1 else 'hold - matched' if dE < 1 else '':<48} {bar:<40}{sat}",
                  end="", flush=True)
    except KeyboardInterrupt:
        pass
    finally:
        p.cmd("stop")
        print()


def c_log(a, st):
    p = Probe(a.port); p.apply(st)
    p.cmd("stream 0")
    with open(a.file, "w") as f:
        f.write("t_ms,gain,tint_ms,led_ma,sat," + ",".join(CH_NAMES) + "\n")
        try:
            for m in p.lines():
                if m.get("type") == "meas":
                    f.write(f"{m['t']},{m['gain']},{m['tint']},{m['led']},{m['sat']}," +
                            ",".join(f"{v:.6g}" for v in m["ch"]) + "\n")
                    f.flush(); print(".", end="", flush=True)
        except KeyboardInterrupt:
            pass
        finally:
            p.cmd("stop")


def c_raw(a, st):
    p = Probe(a.port)
    p.cmd(a.command)
    for m in p.lines(timeout=a.wait):
        print(json.dumps(m))


def c_ports(a, st):
    for pinfo in serial.tools.list_ports.comports():
        tag = "  <- ESP32-S3" if pinfo.vid == ESPRESSIF_VID else ""
        print(f"{pinfo.device:<20} {pinfo.description}{tag}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("ports").set_defaults(fn=c_ports)
    sub.add_parser("white").set_defaults(fn=c_white)
    r = sub.add_parser("ref"); r.add_argument("name"); r.set_defaults(fn=c_ref)
    sub.add_parser("list").set_defaults(fn=c_list)
    m = sub.add_parser("match"); m.add_argument("name", nargs="?"); m.set_defaults(fn=c_match)
    lg = sub.add_parser("log"); lg.add_argument("file"); lg.set_defaults(fn=c_log)
    rw = sub.add_parser("raw"); rw.add_argument("command"); rw.add_argument("--wait", type=float, default=2.0)
    rw.set_defaults(fn=c_raw)
    a = ap.parse_args()
    a.fn(a, load())


if __name__ == "__main__":
    main()
