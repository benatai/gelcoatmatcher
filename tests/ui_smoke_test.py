"""Headless smoke test of the web client against a simulated probe (mock Web Serial).
Walks through: connect -> white cal -> boat reference -> live match converging to target.
Run: pip install playwright && python tests/ui_smoke_test.py [chromium-path]"""
import sys, pathlib
from playwright.sync_api import sync_playwright

ROOT = pathlib.Path(__file__).resolve().parent.parent
MOCK = r"""
(() => {
  const enc = new TextEncoder();
  let ctrl, phase = 'white', liveTimer = null, seq = 0, mixT = 0;
  // 13 channels in firmware order. White card ~ flat; boat = cream/off-white "Matterhorn" type
  const white = [3.1,4.2,6.0,7.1,8.0,8.6,8.9,9.3,8.7,7.9,5.5,9.0,60];
  const boatR = [0.55,0.60,0.66,0.72,0.79,0.82,0.83,0.84,0.84,0.84,0.84,0.8,0.8];
  const startR= [0.80,0.82,0.85,0.86,0.86,0.86,0.86,0.86,0.86,0.86,0.86,0.8,0.8];
  const emit = o => ctrl.enqueue(enc.encode(JSON.stringify(o) + "\n"));
  const noise = () => 1 + (Math.random() - 0.5) * 0.004;
  const meas = (src, refl) => ({type:"meas",src,seq:++seq,t:Date.now(),gain:64,tint:50.04,led:12,avg:2,sat:0,peak:0.5,
                                 ch: white.map((w,i)=> w*refl[i]/0.9*noise())});
  window.__sim = { setPhase: p => phase = p };
  const port = {
    async open() {}, async setSignals() {}, async close() {},
    readable: new ReadableStream({ start(c) { ctrl = c; c.enqueue(enc.encode("ESP-ROM:esp32s3-20210327\n")); } }),
    writable: new WritableStream({ write(chunk) {
      const line = new TextDecoder().decode(chunk).trim();
      const [cmd] = line.split(" ");
      setTimeout(() => {
        if (cmd === "info") emit({type:"info",fw:"1.0.0",sensor:"AS7343",sensor_ok:1,ble:0});
        else if (cmd === "set" || cmd === "get") emit({type:"cfg",gain:7,led:12,avg:2,dark:1,auto:1,streaming:0,period:250});
        else if (cmd === "measure") emit(meas("cmd", phase === 'white' ? new Array(13).fill(0.9) : boatR));
        else if (cmd === "stream") { emit({type:"ok"}); mixT = 0;
          liveTimer = setInterval(() => { mixT = Math.min(1, mixT + 0.05);
            emit(meas("stream", startR.map((s,i)=> s + (boatR[i]-s)*mixT))); }, 60); }
        else if (cmd === "stop") { clearInterval(liveTimer); emit({type:"ok"}); }
      }, 20);
    }})
  };
  Object.defineProperty(navigator, "serial", { value: { requestPort: async () => port } });
})();
"""

with sync_playwright() as p:
    exe = sys.argv[1] if len(sys.argv) > 1 else None
    b = p.chromium.launch(executable_path=exe) if exe else p.chromium.launch()
    pg = b.new_page(viewport={"width": 1400, "height": 1100})
    errors = []
    pg.on("pageerror", lambda e: errors.append(str(e)))
    pg.on("dialog", lambda d: d.accept())
    pg.add_init_script(MOCK)
    pg.goto((ROOT / "client/web/index.html").as_uri())
    pg.click("#btnUsb")
    pg.wait_for_selector("#sensorState.on")
    pg.click("#btnWhite"); pg.wait_for_function("document.querySelector('#step1').classList.contains('done')")
    pg.evaluate("__sim.setPhase('boat')")
    pg.fill("#refName", "Port hull, aft")
    pg.click("#btnRef"); pg.wait_for_selector(".refs li.active")
    pg.click("#btnLive")
    pg.wait_for_timeout(700)
    early = pg.inner_text("#dE")
    pg.screenshot(path=str(ROOT / "tests/ui_mixing.png"))
    pg.wait_for_timeout(1800)
    late = pg.inner_text("#dE"); verdict = pg.inner_text("#verdict"); hint = pg.inner_text("#hint")
    pg.screenshot(path=str(ROOT / "tests/ui_matched.png"))
    print("dE early:", early, "| dE late:", late, verdict, "|", hint.splitlines()[0])
    assert not errors, errors
    assert float(early) > 3 and float(late) < 1.0
    print("UI smoke test OK")
    b.close()
