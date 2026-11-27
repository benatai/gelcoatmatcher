"""Simulated probe on a pseudo-terminal, for testing the Python CLI without hardware.
   python tests/fake_probe.py   -> prints the pty path; then run gelcoat_cli.py --port <path> ..."""
import os, pty, json, time, random, select, threading
master, slave = pty.openpty()
print(os.ttyname(slave), flush=True)
white = [3.1, 4.2, 6.0, 7.1, 8.0, 8.6, 8.9, 9.3, 8.7, 7.9, 5.5, 9.0, 60]
boat = [0.55, 0.60, 0.66, 0.72, 0.79, 0.82, 0.83, 0.84, 0.84, 0.84, 0.84, 0.8, 0.8]
state = {"stream": False, "refl": [0.9] * 13, "t": 0.0}
def emit(o): os.write(master, (json.dumps(o) + "\n").encode())
def meas(src, refl):
    return {"type": "meas", "src": src, "seq": 1, "t": int(time.time()*1000), "gain": 64, "tint": 50.0, "led": 12,
            "avg": 2, "sat": 0, "peak": .5, "ch": [w * r / .9 * (1 + random.uniform(-.002, .002)) for w, r in zip(white, refl)]}
def streamer():
    while True:
        time.sleep(0.05)
        if state["stream"]:
            state["t"] = min(1, state["t"] + 0.1)
            emit(meas("stream", [0.86 + (b - 0.86) * state["t"] for b in boat]))
threading.Thread(target=streamer, daemon=True).start()
buf = b""
while True:
    select.select([master], [], [])
    buf += os.read(master, 256)
    while b"\n" in buf:
        line, buf = buf.split(b"\n", 1); cmd = line.decode().strip().split(" ")[0]
        if cmd == "info": emit({"type": "info", "fw": "1.0.0", "sensor_ok": 1})
        elif cmd in ("set", "get"): emit({"type": "cfg", "led": 12})
        elif cmd == "measure":
            emit(meas("cmd", state["refl"])); 
        elif cmd == "stream": state["stream"] = True; state["t"] = 0; emit({"type": "ok"})
        elif cmd == "stop": state["stream"] = False; emit({"type": "ok"})
        elif cmd == "boat": state["refl"] = boat   # test hook
