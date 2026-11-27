/*
 * Gelcoat matcher - colour math (shared by the web client and the tests).
 *
 * Pipeline:  AS7343 basic counts  -> reflectance (÷ white calibration)
 *            -> piecewise-linear spectrum 380..780 nm
 *            -> CIE XYZ (D65, 2° observer) -> CIELAB -> ΔE2000
 *
 * The AS7343 filters are 20-50 nm wide, so absolute Lab values are an
 * approximation. Differences between two readings taken with the same probe
 * (what we actually use for matching) are far more reliable than the
 * absolute numbers.
 */
(function (root) {
"use strict";

/* CIE 1931 2° CMFs and D65 SPD, 380..780 nm in 10 nm steps (from colour-science) */
const CMF_X=[0.001368,0.004243,0.01431,0.04351,0.13438,0.2839,0.34828,0.3362,0.2908,0.19536,0.09564,0.03201,0.0049,0.0093,0.06327,0.1655,0.2904,0.43345,0.5945,0.7621,0.9163,1.0263,1.0622,1.0026,0.85445,0.6424,0.4479,0.2835,0.1649,0.0874,0.04677,0.0227,0.011359,0.00579,0.002899,0.00144,0.00069,0.000332,0.000166,8.3e-05,4.2e-05];
const CMF_Y=[3.9e-05,0.00012,0.000396,0.00121,0.004,0.0116,0.023,0.038,0.06,0.09098,0.13902,0.20802,0.323,0.503,0.71,0.862,0.954,0.99495,0.995,0.952,0.87,0.757,0.631,0.503,0.381,0.265,0.175,0.107,0.061,0.032,0.017,0.00821,0.004102,0.002091,0.001047,0.00052,0.000249,0.00012,6e-05,3e-05,1.5e-05];
const CMF_Z=[0.00645,0.02005,0.06785,0.2074,0.6456,1.3856,1.74706,1.77211,1.6692,1.28764,0.81295,0.46518,0.272,0.1582,0.07825,0.04216,0.0203,0.00875,0.0039,0.0021,0.00165,0.0011,0.0008,0.00034,0.00019,5e-05,2e-05,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0,0.0];
const D65=[49.9755,54.6482,82.7549,91.486,93.4318,86.6823,104.865,117.008,117.812,114.861,115.923,108.811,109.354,107.802,104.79,107.689,104.405,104.046,100.0,96.3342,95.788,88.6856,90.0062,89.5991,87.6987,83.2886,83.6992,80.0268,80.2146,82.2778,78.2842,69.7213,71.6091,74.349,61.604,69.8856,75.087,63.5927,46.4182,66.8054,63.3828];

/* Firmware channel order (sorted by wavelength): */
const CH_NAMES = ["F1","F2","FZ","F3","F4","F5","FY","FXL","F6","F7","F8","NIR","VIS"];
const CH_NM    = [405, 425, 450, 475, 515, 550, 555, 600, 640, 690, 745, 855, 0];
/* The 11 visible filter channels used for colour (indices into ch[]) */
const VIS_IDX  = [0,1,2,3,4,5,6,7,8,9,10];

function wlAt(i) { return 380 + 10 * i; }

/** Reflectance per visible channel, relative to the white calibration. */
function reflectance(ch, white, whiteRefl) {
  const wr = whiteRefl || 0.90;
  return VIS_IDX.map(i => {
    const w = white[i];
    if (!(w > 0)) return 0;
    return Math.max(0, (ch[i] / w) * wr);
  });
}

/** Linear interpolation of the 11 channel reflectances, held flat at the ends. */
function spectrum(refl) {
  const nm = VIS_IDX.map(i => CH_NM[i]);
  const out = [];
  for (let k = 0; k < CMF_X.length; k++) {
    const w = wlAt(k);
    let v;
    if (w <= nm[0]) v = refl[0];
    else if (w >= nm[nm.length - 1]) v = refl[refl.length - 1];
    else {
      let j = 0;
      while (nm[j + 1] < w) j++;
      const t = (w - nm[j]) / (nm[j + 1] - nm[j]);
      v = refl[j] + t * (refl[j + 1] - refl[j]);
    }
    out.push(v);
  }
  return out;
}

function spectrumToXYZ(sp) {
  let X = 0, Y = 0, Z = 0, N = 0;
  for (let k = 0; k < sp.length; k++) {
    X += sp[k] * D65[k] * CMF_X[k];
    Y += sp[k] * D65[k] * CMF_Y[k];
    Z += sp[k] * D65[k] * CMF_Z[k];
    N += D65[k] * CMF_Y[k];
  }
  return [100 * X / N, 100 * Y / N, 100 * Z / N];
}

const WHITE_XYZ = spectrumToXYZ(new Array(CMF_X.length).fill(1));

function xyzToLab(xyz) {
  const f = t => t > 216 / 24389 ? Math.cbrt(t) : (24389 / 27 * t + 16) / 116;
  const fx = f(xyz[0] / WHITE_XYZ[0]), fy = f(xyz[1] / WHITE_XYZ[1]), fz = f(xyz[2] / WHITE_XYZ[2]);
  return [116 * fy - 16, 500 * (fx - fy), 200 * (fy - fz)];
}

/** Lab (D65) -> sRGB 0..255 for on-screen swatches (approximate, clipped). */
function labToRgb(lab) {
  const fy = (lab[0] + 16) / 116, fx = fy + lab[1] / 500, fz = fy - lab[2] / 200;
  const inv = t => t ** 3 > 216 / 24389 ? t ** 3 : (116 * t - 16) / (24389 / 27);
  const X = inv(fx) * WHITE_XYZ[0] / 100, Y = inv(fy) * WHITE_XYZ[1] / 100, Z = inv(fz) * WHITE_XYZ[2] / 100;
  let r =  3.2404542 * X - 1.5371385 * Y - 0.4985314 * Z;
  let g = -0.9692660 * X + 1.8760108 * Y + 0.0415560 * Z;
  let b =  0.0556434 * X - 0.2040259 * Y + 1.0572252 * Z;
  const gam = c => 255 * Math.min(1, Math.max(0, c <= 0.0031308 ? 12.92 * c : 1.055 * c ** (1 / 2.4) - 0.055));
  return [gam(r), gam(g), gam(b)].map(Math.round);
}

/** CIEDE2000 (Sharma, Wu, Dalal 2005), kL = kC = kH = 1. */
function deltaE2000(l1, l2) {
  const [L1, a1, b1] = l1, [L2, a2, b2] = l2;
  const rad = Math.PI / 180, deg = 180 / Math.PI;
  const C1 = Math.hypot(a1, b1), C2 = Math.hypot(a2, b2);
  const Cb = (C1 + C2) / 2;
  const G = 0.5 * (1 - Math.sqrt(Cb ** 7 / (Cb ** 7 + 25 ** 7)));
  const a1p = (1 + G) * a1, a2p = (1 + G) * a2;
  const C1p = Math.hypot(a1p, b1), C2p = Math.hypot(a2p, b2);
  const hp = (a, b) => { if (a === 0 && b === 0) return 0; let h = Math.atan2(b, a) * deg; return h < 0 ? h + 360 : h; };
  const h1p = hp(a1p, b1), h2p = hp(a2p, b2);
  const dLp = L2 - L1, dCp = C2p - C1p;
  let dhp = 0;
  if (C1p * C2p !== 0) {
    dhp = h2p - h1p;
    if (dhp > 180) dhp -= 360; else if (dhp < -180) dhp += 360;
  }
  const dHp = 2 * Math.sqrt(C1p * C2p) * Math.sin(dhp * rad / 2);
  const Lbp = (L1 + L2) / 2, Cbp = (C1p + C2p) / 2;
  let hbp = h1p + h2p;
  if (C1p * C2p !== 0) {
    if (Math.abs(h1p - h2p) > 180) hbp += (hbp < 360 ? 360 : -360);
    hbp /= 2;
  }
  const T = 1 - 0.17 * Math.cos((hbp - 30) * rad) + 0.24 * Math.cos(2 * hbp * rad)
          + 0.32 * Math.cos((3 * hbp + 6) * rad) - 0.20 * Math.cos((4 * hbp - 63) * rad);
  const dTheta = 30 * Math.exp(-(((hbp - 275) / 25) ** 2));
  const RC = 2 * Math.sqrt(Cbp ** 7 / (Cbp ** 7 + 25 ** 7));
  const SL = 1 + 0.015 * (Lbp - 50) ** 2 / Math.sqrt(20 + (Lbp - 50) ** 2);
  const SC = 1 + 0.045 * Cbp, SH = 1 + 0.015 * Cbp * T;
  const RT = -Math.sin(2 * dTheta * rad) * RC;
  return Math.sqrt((dLp / SL) ** 2 + (dCp / SC) ** 2 + (dHp / SH) ** 2 + RT * (dCp / SC) * (dHp / SH));
}

/** Everything the UI needs from one set of channel readings. */
function analyse(ch, white, whiteRefl, offset) {
  const refl = reflectance(ch, white, whiteRefl);
  const lab = xyzToLab(spectrumToXYZ(spectrum(refl)));
  if (offset) { lab[0] += offset[0]; lab[1] += offset[1]; lab[2] += offset[2]; }
  return { refl, lab, rgb: labToRgb(lab) };
}

/** RMS of per-channel reflectance ratio (mix / target - 1), in %. Needs no white cal. */
function spectralMismatch(chMix, chRef) {
  let s = 0, n = 0;
  for (const i of VIS_IDX) {
    if (chRef[i] > 0) { s += (chMix[i] / chRef[i] - 1) ** 2; n++; }
  }
  return n ? 100 * Math.sqrt(s / n) : NaN;
}

/** Verdict bands commonly used for colour tolerances. */
function verdict(dE) {
  if (dE < 1.0) return { label: "Match", cls: "v-great", note: "Not visible to the eye" };
  if (dE < 2.0) return { label: "Very close", cls: "v-good", note: "Visible only side by side, to a trained eye" };
  if (dE < 3.5) return { label: "Close", cls: "v-ok", note: "Noticeable side by side" };
  if (dE < 6.0) return { label: "Off", cls: "v-off", note: "Clearly different" };
  return { label: "Far off", cls: "v-bad", note: "Different colour" };
}

/** Plain-language tinting hints from mix - target differences. */
function hints(labMix, labRef) {
  const dL = labMix[0] - labRef[0], da = labMix[1] - labRef[1], db = labMix[2] - labRef[2];
  const out = [];
  const T = 0.4; /* ignore differences smaller than this */
  if (dL > T) out.push({ mag: Math.abs(dL), text: "Too light — add a touch of black / the darkest tint" });
  if (dL < -T) out.push({ mag: Math.abs(dL), text: "Too dark — add uncoloured / white gelcoat" });
  if (da > T) out.push({ mag: Math.abs(da), text: "Too red — add a little green (or less red/oxide)" });
  if (da < -T) out.push({ mag: Math.abs(da), text: "Too green — add a little red (or less green)" });
  if (db > T) out.push({ mag: Math.abs(db), text: "Too yellow — add a little blue (or less yellow)" });
  if (db < -T) out.push({ mag: Math.abs(db), text: "Too blue — add a little yellow (or less blue)" });
  out.sort((a, b) => b.mag - a.mag);
  return { dL, da, db, list: out };
}

/** Element-wise mean of several channel arrays. */
function meanCh(list) {
  const n = list.length, out = new Array(list[0].length).fill(0);
  for (const c of list) for (let i = 0; i < c.length; i++) out[i] += c[i] / n;
  return out;
}

const api = { CH_NAMES, CH_NM, VIS_IDX, reflectance, spectrum, spectrumToXYZ, xyzToLab,
  labToRgb, deltaE2000, analyse, spectralMismatch, verdict, hints, meanCh, WHITE_XYZ };
if (typeof module !== "undefined" && module.exports) module.exports = api;
else root.ColorMath = api;
})(typeof globalThis !== "undefined" ? globalThis : this);
