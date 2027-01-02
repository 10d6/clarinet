"""
Generates the clarinets' tables and reference numbers from the research model.

  src/model/Tables.h           what the tables hold; the reeds, breath thresholds and player's settings
  src/model/Tables.cpp         every fingering's air column and radiation, as filters at 88.2 kHz
  tests/reference/notes.csv    what the research model plays: every note at pp, mf, ff
  tests/reference/traces.csv   mouthpiece pressure, sample for sample, for six notes
  tests/reference/targets.csv  real clarinets, as measured in the research

The model lives in 10d6/instrument-research (tools/analysis/clarinet_*.py; private). Its commit is recorded in what
this writes. The research names notes as written for the player; everything written here is the MIDI note that sounds.
The reference notes have no breath noise, so nothing in them is random.

Usage (needs numpy, scipy, soundfile, numba; about 6 minutes on two cores):
  python3 tools/tables.py ../instrument-research            write the files
  python3 tools/tables.py ../instrument-research --check    make them again and compare with the ones here
"""
import csv, json, os, re, subprocess, sys
for v in ("OMP_NUM_THREADS", "OPENBLAS_NUM_THREADS", "MKL_NUM_THREADS"): os.environ[v] = "1"
from multiprocessing import Pool
import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FILES = ("src/model/Tables.h", "src/model/Tables.cpp", "tests/reference/notes.csv", "tests/reference/traces.csv", "tests/reference/targets.csv")
KINDS = ("bb", "a", "bass")                  # the order of the synth's instrument parameter: add to the end only
TITLE = dict(bb="B flat", a="A", bass="Bass")
LOUD = dict(pp=0., mf=.5, ff=1.)
HARMONICS = 12
SHORTER = .75                                # of the research's air columns, 16 ms and 32 for the bass, how much is kept (docs/PLAN.md, PR 2)
# The bass's reed and air column differ from the research's (docs/PLAN.md, PR 8). There, whenever the reed shuts, as it must for a bright tone, it
# also rings by itself. Here the lip damps it three times as much, it shuts over a smaller share of the lips' opening, and the column sends back less above 1 kHz.
REED = dict(bass=dict(damping=1., gradual_closing=.2))
ABSORBS = dict(bass=.18)                     # ms: -1.1 dB at 0.8 kHz, -5 at 1.3, -17 at 2
NEAR = 100.                                  # cents: how far from its nominal pitch a note may be and still be that note
SECONDS, RISE, STEADY = 3., .03, .35         # a reference note's length (soft ones take 2 s to build up without noise), its breath's rise, and how much of its end is measured
TRACE_STEP = 97                              # every 97th sample (prime, so it doesn't lock to a pitch)


def research(path):
    sys.path.insert(0, os.path.join(path, "tools", "analysis"))
    import clarinet_bore as B, clarinet_reed as R, clarinet_play as C, clarinet_synth as S
    for k, q in REED.items(): R.REEDS[k]["q"], R.EXTRA[k]["soft"] = q["damping"], q["gradual_closing"]
    if not hasattr(R, "as_researched"):
        R.as_researched, done = R.column, {}
        def column(kind, note, *a):
            c = R.as_researched(kind, note, *a)
            if kind in ABSORBS and (kind, note, *a) not in done: done[kind, note, *a] = (absorb(c[0], kind, R.FS), *c[1:])
            return done.get((kind, note, *a), c)
        R.column = column
    return B, R, C, S


class Exports:
    """What the research exported for a synth: air columns, thresholds, player's settings, six traces."""
    def __init__(self, path):
        self.data = D = os.path.join(path, "data/woodwind_model"); load = lambda n: json.load(open(os.path.join(D, n)))
        self.index, self.player, self.traces = load("clarinet_tables.json"), load("clarinet_player.json"), load("clarinet_reference.json")
        self.research = {k: dict(q) for k, q in self.index["reeds"].items()}
        for k, q in REED.items(): self.index["reeds"][k].update(q)
        x, self.trace = (np.fromfile(os.path.join(D, f"clarinet_{n}.bin"), "<f4") for n in ("tables", "reference"))
        cut = lambda v: x[v[0]:v[0] + v[1]]
        self.air = {(e["instrument"], e["written"]): (cut(e["reflection"]), cut(e["radiation"])) for e in self.index["notes"]}
        self.threshold = {}
        with open(os.path.join(D, "clarinet_thresholds.csv")) as f:
            for r in csv.DictReader(f): self.threshold[r["instrument"], r["written"], float(r["opening_mm"])] = float(r["lowest_breath_pa"] or 0)


def absorb(r, kind, fs):
    """The air column with its echo of high frequencies weakened: smoothed by a kernel that leaves the notes' own pitches nearly alone."""
    if kind not in ABSORBS: return r
    w = ABSORBS[kind] * 1e-3 * fs; t = np.arange(-int(np.ceil(4.2 * w)), int(np.ceil(4.2 * w)) + 1); g = 2 * np.exp(-t**2 / (2 * w * w)) - np.exp(-t**2 / (4 * w * w)) / 2**.5
    x = np.convolve(r, g / g.sum(), "same").astype(float); x[0] = 0; return x / -x.sum()


def shorten(r):
    """The air column's first part, its last quarter faded out, still adding up to -1."""
    n = round(len(r) * SHORTER); m = n * 3 // 4; x = r[:n].astype(float); x[m:] *= .5 + .5 * np.cos(np.pi * np.arange(n - m) / (n - m)); return x / -x.sum()


def openings(C, kind): return [round(h * 1e3, 2) for h in C.OPEN[C.OF[kind]]]


def right(a): return np.isfinite(a["f"]) and abs(a["cents"]) < NEAR


def thresholds(job):
    """The lowest breath that sounds one note, per lip opening; 0 where none does. The research's own search (clarinet_play.threshold),
    but a note may be up to a semitone out: the research allows 60 cents, and the B flat's written A#4 is up to 67 flat, so with wide
    lips it was taken to begin at nearly twice the breath it needs. It also left out the bass's lowest note."""
    path, kind, n = job; B, R, C, S = research(path); found = []
    for h in C.OPEN[C.OF[kind]]:
        k = R.REEDS[kind]["k"]; lo, hi = .28 * k * h, .75 * k * h; top = hi
        for _ in range(8):
            m = (lo + hi) / 2; a = R.analyse(kind, n, R.held(kind, n, m, h, .8))
            if right(a) and a["pr"] > 150: hi = m
            else: lo = m
        found.append(0. if hi == top else float(round(hi)))
    return found


def play(job):
    """One note at pp, mf and ff: set as the research's player does, blown with its plain loop, heard through the exported
    radiation filter. Also checks that the exported air column is what the model gives today."""
    path, kind, n, limits = job; B, R, C, S = research(path); X = Exports(path); r, filt = X.air[kind, n]
    now = R.as_researched(kind, n)[0]; stale = float(np.abs(now - r).max() / np.abs(r).max())
    for h, t in zip(openings(C, kind), limits):                     # so that at() uses the thresholds written here
        q = R.REEDS[kind]; C._TH[kind, n, round(h * 1e3), q["fr"], q["q"]] = t or .75 * q["k"] * h * 1e-3
    q = X.index["reeds"][kind]; fs = R.FS; r = absorb(r, kind, fs); rows = []; midi = B.midi(n) + B.SOUND[kind]
    for d, loud in LOUD.items():
        breath, H = map(float, C.at(X.player, n, loud, kind)); N = int(SECONDS * fs)
        p, out = S.plain(r.astype(float), q["zc_pa_s_m3"], q["compliance_m3_pa"], q["slit_width_m"], q["stiffness_pa_per_m"], q["resonance_hz"], q["damping"], q["gradual_closing"],
                         breath * R.rise(N, RISE), np.full(N, H), float(fs))
        a = R.analyse(kind, n, p, sec=STEADY); row = [kind, midi, d, int(right(a)), "%.1f" % breath, "%.3f" % (H * 1e3)]
        if not right(a): rows.append(row + [""] * (2 + HARMONICS)); continue
        x = np.convolve(out, filt)[:N][-int(STEADY * fs):]; x = x - x.mean(); M = 4 * len(x); s = np.abs(np.fft.rfft(x * np.blackman(len(x)), M)) / (len(x) * .21); df = fs / M
        h = np.array([s[int(j * a["f"] / df) - 6:int(j * a["f"] / df) + 8].max() for j in range(1, 1 + max(HARMONICS, int(12000 / a["f"])))])
        rows.append(row + ["%.3f" % a["f"], "%.2f" % (10 * np.log10((h**2).sum() / 2 / 4e-10))] + ["%.1f" % max(v, -80) for v in 20 * np.log10(h[:HARMONICS] / h.max() + 1e-9)])
    return rows, stale


def trace(R, S, X, t):
    """One of the research's six reference signals, played through the shorter air column. First as it was, to check that it repeats."""
    k = t["instrument"]; r = X.air[k, t["written"]][0].astype(float); n = t["samples"]; fs = float(R.FS)
    run = lambda r, q: S.plain(r, q["zc_pa_s_m3"], q["compliance_m3_pa"], q["slit_width_m"], q["stiffness_pa_per_m"], q["resonance_hz"], q["damping"], q["gradual_closing"],
                            t["breath_pa"] * R.rise(n, t["rise_s"]), np.full(n, t["opening_m"]), fs)[0]
    was = X.trace[t["offset"]:t["offset"] + n]; apart = np.abs(run(r, X.research[k]) - was).max() / np.abs(was).max()
    if apart > 1e-3: sys.exit(f"the research's reference {k} {t['written']} doesn't repeat ({apart:.1e} apart)")
    return run(shorten(absorb(r, k, R.FS)), X.index["reeds"][k])


def header(B, C, X, notes, limits, commit):
    g = lambda v: "%.9g" % v; row = lambda v: "{" + ", ".join(g(x) for x in v) + "}"
    P, J = X.player, X.index; first = B.nname(min(B.midi(n) for n in notes["bb"])); long = {k: max(len(shorten(X.air[k, n][0])) for n in notes[k]) for k in KINDS}
    o = ["// Generated by tools/tables.py from the research model: don't edit by hand.", f"// instrument-research {commit}",
         "// kSettings is fitted to TinySOL (Cella et al., 2020; CC BY 4.0) for the B flat and to the University of Iowa",
         "// Musical Instrument Samples for the bass.", "#pragma once", "", "namespace clarinet {", "",
         "enum Instrument { kBFlat, kA, kBass };   // the order of the instrument parameter: add to the end only",
         f"inline constexpr int kInstruments = {len(KINDS)};", "",
         f"inline constexpr double kTableRate = {g(J['sample_rate_hz'])};   // Hz, of both filters", f"inline constexpr double kAirDensity = {g(J['air_density'])};    // kg/m3", "",
         "// One fingering. The wave leaving the reed, through `reflection`, is what comes back from the tube; its first tap is 0",
         "// and its taps add up to -1. The same wave through `radiation` is the sound at 1 m. Pa to Pa.",
         "struct AirColumn {", "  int midi;                 // the note that sounds", "  bool clarion;             // overblown a twelfth: the upper register", "  const float* reflection;  // Reed::reflectionTaps", "  const float* radiation;   // kRadiationTaps", "};",
         f"inline constexpr int kRadiationTaps = {len(X.air['bb', first][1])};", "",
         "struct Reed {", "  double width;           // of the slit, m", "  double stiffness;       // Pa per m of opening", "  double hz, damping;     // its resonance",
         "  double gradual;         // it closes over this share of the lips' opening", "  double zc;              // the tube's characteristic impedance, Pa s/m3", "  double compliance;      // of the reed, m3/Pa", "  int reflectionTaps;", "};",
         f"inline constexpr Reed kReeds[kInstruments] = {{"]
    for k in KINDS:
        q = J["reeds"][k]; o.append("  {" + ", ".join([g(q[n]) for n in ("slit_width_m", "stiffness_pa_per_m", "resonance_hz", "damping", "gradual_closing", "zc_pa_s_m3", "compliance_m3_pa")] + [str(long[k])]) + f"}},  // {TITLE[k]}")
    o += ["};", "", "// The lowest breath (Pa) that sounds a note, for each opening of the lips (mm). 0: it never sounds there.", f"inline constexpr int kMaxOpenings = {max(len(openings(C, k)) for k in KINDS)};",
          "struct Lips { int openings; double opening[kMaxOpenings]; };", "inline constexpr Lips kLips[kInstruments] = {"]
    o += [f"  {{{len(openings(C, k))}, {row(openings(C, k))}}},  // {TITLE[k]}" for k in KINDS] + ["};", ""]
    for k in KINDS: o += [f"inline constexpr int kThreshold{TITLE[k].title().replace(' ', '')}[{len(notes[k])}][kMaxOpenings] = {{"] + [f"  {row(limits[k, n])},  // {B.midi(n) + B.SOUND[k]}, written {n}" for n in notes[k]] + ["};"]
    o += ["", "// How the player blows: breath as a fraction above the threshold, and the lips' opening in mm. The A is played as the B flat.", "struct Setting { double margin, opening; };",
          "inline constexpr Setting kSettings[kInstruments][2][3] = {   // low register, clarion; pp, mf, ff"]
    for k in KINDS: o.append("  {" + ", ".join("{" + ", ".join(row((P[C.OF[k]][f"{r}_{d}"]["breath_margin"], P[C.OF[k]][f"{r}_{d}"]["opening_mm"])) for d in LOUD) + "}" for r in ("low", "clarion")) + f"}},  // {TITLE[k]}")
    t = C.TONGUE
    o += ["};", "", "// A tongued start: extra breath (a fraction, at pp; none at ff) that fades, and how fast the breath rises.", f"inline constexpr double kTongueExtra = {g(t[0])}, kTongueFade = {g(t[1])}, kTongueRise = {g(t[2])};   // s", "",
          "// Breath noise: random movement of the slit's area, rms, as a fraction (white noise averaged over 8 samples, times sqrt 8).", f"inline constexpr double kBreathNoise = {g(C.R.NOISE)};", ""]
    for k in KINDS: o.append(f"extern const AirColumn kAir{TITLE[k].title().replace(' ', '')}[{len(notes[k])}];")
    o += ["", "struct Range {", "  const AirColumn* columns;     // lowest note first, every semitone", "  const int (*threshold)[kMaxOpenings];", "  int lowest, highest;          // MIDI", "};", "inline constexpr Range kRanges[kInstruments] = {"]
    for k in KINDS: m = [B.midi(n) + B.SOUND[k] for n in notes[k]]; name = TITLE[k].title().replace(" ", ""); o.append(f"  {{kAir{name}, kThreshold{name}, {m[0]}, {m[-1]}}},")
    return "\n".join(o + ["};", "", "}  // namespace clarinet", ""])


def filters(B, C, X, notes, commit):
    """Numbers below the last bit of the largest are written as 0: they add nothing, and tiny ones are slow to multiply."""
    def array(name, x):
        least = np.abs(x).max() * 1e-9; v = ["0" if abs(t) < least else ("%.7g" % t).replace("e-0", "e-") for t in x]; v = [t + "f" if "." in t or "e" in t else t for t in v]
        return [f"static const float {name}[{len(v)}] = {{"] + [",".join(v[i:i + 16]) + "," for i in range(0, len(v), 16)] + ["};"]
    o = ["// Generated by tools/tables.py from the research model: don't edit by hand.", f"// instrument-research {commit}", '#include "Tables.h"', "", "namespace clarinet {", ""]
    for k in KINDS:
        rows = []
        for n in notes[k]:
            m = B.midi(n) + B.SOUND[k]; r, q = X.air[k, n]; o += array(f"{k}{m}r", shorten(absorb(r, k, 88200))) + array(f"{k}{m}s", q); rows.append(f"  {{{m}, {'false' if C.low(n) else 'true'}, {k}{m}r, {k}{m}s}},  // written {n}")
        o += [f"const AirColumn kAir{TITLE[k].title().replace(' ', '')}[{len(rows)}] = {{"] + rows + ["};", ""]
    return "\n".join(o + ["}  // namespace clarinet", ""])


def targets(B, path):
    """Real clarinets, as the research measured them. Levels are each recording's own: only differences within one mean anything."""
    out = []; num = lambda r, c: r[c] if r[c] != "" else ""
    for source in ("tinysol", "iowa"):
        with open(os.path.join(path, f"data/woodwind_measurements/clarinet_{source}_notes.csv")) as f:
            for r in csv.DictReader(f):
                kind = "bb" if source == "tinysol" else r["instrument"]
                if kind not in KINDS: continue
                midi = int(r["midi"]) if source == "iowa" else B.midi(r["note"])
                out.append([source, kind, midi, r["dynamic"]] + [num(r, c) for c in ["cents_re_et440", "level_dbfs", "noise_1_8khz_db", "t10_90_ms"] + [f"h{i}_db" for i in range(1, HARMONICS + 1)] + ["band_1_2k_db", "band_2_5k_db", "band_5_15k_db"]])
    order = {d: i for i, d in enumerate(LOUD)}
    return sorted(out, key=lambda r: (r[0], KINDS.index(r[1]), r[2], order[r[3]]))


def make(path):
    if subprocess.run(["git", "-C", path, "status", "--porcelain", "tools/analysis", "data/woodwind_model", "data/woodwind_measurements"], capture_output=True, text=True, check=True).stdout:
        sys.exit("instrument-research has uncommitted changes: commit them first, so the recorded commit is true")
    commit = subprocess.run(["git", "-C", path, "rev-parse", "--short=10", "HEAD"], capture_output=True, text=True, check=True).stdout.strip()
    B, R, C, S = research(path); X = Exports(path); notes = {k: sorted(B.FINGS[k], key=B.midi) for k in KINDS}; jobs = [(k, n) for k in KINDS for n in notes[k]]
    with Pool(os.cpu_count()) as pool:
        limits = dict(zip(jobs, pool.map(thresholds, [(path, *j) for j in jobs], 1)))
        played = pool.map(play, [(path, *j, limits[j]) for j in jobs], 1)
    moved = [(k, n, h, int(X.threshold[k, n, h]), int(t)) for k, n in jobs for h, t in zip(openings(C, k), limits[k, n]) if (k, n, h) in X.threshold and abs(X.threshold[k, n, h] - t) > 1]
    print("thresholds that differ from the research's (Pa):", *moved, sep="\n  ")
    stale = max(s for _, s in played)
    if stale > 1e-5: sys.exit(f"the exported air columns are not what the model gives now ({stale:.1e} apart): run clarinet_synth.py export in the research repo")
    rows = [r for q, _ in played for r in q]; print("don't sound:", [tuple(r[:3]) for r in rows if not r[3]])
    head = f"# generated by tools/tables.py from instrument-research {commit}\n"; text = lambda names, R: ",".join(names) + "\n" + "".join(",".join(map(str, r)) + "\n" for r in R); hs = [f"h{i}_db" for i in range(1, HARMONICS + 1)]
    out_notes = head + f"# held notes, the breath rising over {RISE:g} s, no noise, the research's full-length air columns; the last {STEADY:g} s of {SECONDS:g}, through the radiation filter\n" + text("instrument midi loudness sounds breath_pa opening_mm pitch_hz level_db_1m".split() + hs, rows)
    T = X.traces["notes"]; P = [trace(R, S, X, t) for t in T]; name = lambda t: f"{t['instrument']}_{B.midi(t['written']) + B.SOUND[t['instrument']]}_{t['breath_pa']:g}pa_{t['opening_m'] * 1e3:g}mm"; count = T[0]["samples"]
    traces = head + f"# mouthpiece pressure (Pa) at {X.traces['sample_rate_hz']} Hz, no noise; the breath rises as a raised cosine over {T[0]['rise_s']:g} s, the lips' opening is fixed; the shorter air columns of Tables.cpp\n" + text(["sample"] + [name(t) for t in T], [[i] + ["%.7g" % p[i] for p in P] for i in range(0, count, TRACE_STEP)])
    aims = head + "# measured from TinySOL (Cella et al., 2020; CC BY 4.0) and the University of Iowa Musical Instrument Samples. Levels are each recording's own.\n" + text("source instrument midi loudness cents_re_et level_dbfs noise_1_8khz_db rise_10_90_ms".split() + hs + "band_1_2k_db band_2_5k_db band_5_15k_db".split(), targets(B, path))
    return header(B, C, X, notes, limits, commit), filters(B, C, X, notes, commit), out_notes, traces, aims


NUMBER = re.compile(r"(?<![A-Za-z_0-9.#])-?\d+(?:\.\d+)?(?:e[-+]?\d+)?")


def compare(name, new):
    """Another machine can differ in the last digits, so numbers may differ by 1 part in 100 000, or a little in what was played."""
    with open(os.path.join(ROOT, name)) as f: old = f.read()
    skip = lambda s: "\n".join(l for l in s.split("\n") if "instrument-research " not in l); old, new = skip(old), skip(new)
    if NUMBER.sub("#", old) != NUMBER.sub("#", new): return f"{name}: the text or layout differs"
    tol = .11 if name.endswith("notes.csv") else 1e-9
    bad = sum(abs(float(a) - float(b)) > max(tol, 1e-5 * abs(float(a))) for a, b in zip(NUMBER.findall(old), NUMBER.findall(new)))
    return f"{name}: {bad} numbers differ" if bad else None


if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if a != "--check"]
    if len(args) != 1: sys.exit(__doc__)
    out = make(os.path.abspath(args[0]))
    if "--check" in sys.argv:
        bad = [b for b in map(compare, FILES, out) if b]
        print("\n".join(bad) or "OK: the tables are what the research model gives"); sys.exit(bool(bad))
    for name, text in zip(FILES, out):
        with open(os.path.join(ROOT, name), "w") as f: f.write(text)
        print(name, len(text) // 1024, "KB")
