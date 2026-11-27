"""Cross-checks client/web/colormath.js against the colour-science library.
Run:  pip install colour-science numpy && python tests/test_colormath.py   (needs node)"""
import json, subprocess, pathlib, random
import numpy as np, colour

JS = pathlib.Path(__file__).resolve().parent.parent / "client" / "web" / "colormath.js"

def js(expr):
    code = f"const c=require({json.dumps(str(JS))});console.log(JSON.stringify({expr}))"
    return json.loads(subprocess.check_output(["node", "-e", code]))

random.seed(1)
# 1) CIEDE2000 on random Lab pairs
pairs = [([random.uniform(5, 95), random.uniform(-60, 60), random.uniform(-60, 60)],
          [random.uniform(5, 95), random.uniform(-60, 60), random.uniform(-60, 60)]) for _ in range(300)]
ours = js(f"{json.dumps(pairs)}.map(p=>c.deltaE2000(p[0],p[1]))")
ref = [float(colour.delta_E(np.array(a), np.array(b), method="CIE 2000")) for a, b in pairs]
err = max(abs(x - y) for x, y in zip(ours, ref))
print(f"dE2000 max abs error over 300 pairs: {err:.2e}")
assert err < 1e-6

# 2) spectrum -> Lab against colour.sd_to_XYZ with the same interpolated spectrum
cmfs = colour.MSDS_CMFS["CIE 1931 2 Degree Standard Observer"]
ill = colour.SDS_ILLUMINANTS["D65"]
worst = 0
for _ in range(50):
    refl = [random.uniform(0.02, 0.9) for _ in range(11)]
    sp = js(f"c.spectrum({json.dumps(refl)})")
    lab_js = js(f"c.xyzToLab(c.spectrumToXYZ({json.dumps(sp)}))")
    sd = colour.SpectralDistribution(dict(zip(range(380, 781, 10), sp)))
    xyz = colour.sd_to_XYZ(sd, cmfs, ill, method="Integration", shape=colour.SpectralShape(380, 780, 10))
    wxyz = colour.sd_to_XYZ(colour.SpectralDistribution(dict(zip(range(380, 781, 10), [1.0] * 41))),
                            cmfs, ill, method="Integration", shape=colour.SpectralShape(380, 780, 10))
    lab_ref = colour.XYZ_to_Lab(xyz / 100, colour.XYZ_to_xy(wxyz / 100))
    worst = max(worst, float(colour.delta_E(np.array(lab_js), lab_ref, method="CIE 2000")))
print(f"spectrum->Lab max dE00 vs colour-science: {worst:.2e}")
assert worst < 1e-3

# 3) a perfect white reads L*=100, a*=b*=0; grey 18% reads L*~49.5
print("white:", js("c.xyzToLab(c.spectrumToXYZ(c.spectrum(new Array(11).fill(1))))"))
print("18% grey:", js("c.xyzToLab(c.spectrumToXYZ(c.spectrum(new Array(11).fill(0.18))))"))
print("JS math: OK")

# 4) Python CLI math == JS math
import importlib.util, sys
spec = importlib.util.spec_from_file_location("cli", JS.parent.parent / "python" / "gelcoat_cli.py")
cli = importlib.util.module_from_spec(spec); sys.modules["cli"] = cli; spec.loader.exec_module(cli)
for a, b in pairs[:50]:
    assert abs(cli.delta_e2000(a, b) - colour.delta_E(np.array(a), np.array(b), method="CIE 2000")) < 1e-9
white = [random.uniform(5, 50) for _ in range(13)]
for _ in range(20):
    ch = [w * random.uniform(0.05, 0.95) for w in white]
    lj = js(f"c.analyse({json.dumps(ch)},{json.dumps(white)},0.9).lab")
    lp = cli.lab_of(ch, white, 0.9)
    assert max(abs(x - y) for x, y in zip(lj, lp)) < 1e-9, (lj, lp)
print("Python CLI math matches JS: OK")
