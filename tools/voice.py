#!/usr/bin/env python3
"""Writes src/model/Voicing.h: how much stronger or weaker each harmonic of each note must be to match a recorded clarinet.

It measures what the model plays now, as built, against the recordings, and corrects the table it finds. So: build, run this,
build, run it again; three rounds settle it. After a change to the tube, lips or breath: clarinet_even first, then this, then
clarinet_even once more (for the gains; the efforts it finds don't depend on this), then clarinet_tune.

    python3 tools/voice.py ../instrument-research [--dry]      (about a minute; --dry only says how far apart they are)

Needs that private repo's recordings (University of Iowa Musical Instrument Samples, one player on each clarinet), numpy, scipy
and soundfile. Only levels in dB come from them. There is no recording of an A: it is made to match the B flat, fingering for fingering.
"""
import os, re, subprocess, sys, tempfile
import numpy as np, scipy.io.wavfile as wavfile, scipy.signal as ss

HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); OUT = os.path.join(ROOT, "src/model/Voicing.h")
SR, DYNAMICS, HARMONICS, BANDS, TOP, MOST = 48000, ("pp", "mf", "ff"), 8, 40, 17000.0, 24.0
LEAST = 40.0    # the bass's reed always shuts, so its soft notes have much to lose
LOWEST = {"bb": 50, "a": 49, "bass": 37}; HIGHEST = {"bb": 82, "a": 81, "bass": 70}; NAMES = {"bb": "BFlat", "a": "A", "bass": "Bass"}
hz = lambda m: 440 * 2 ** ((m - 69) / 12)
db = lambda p: 10 * np.log10(np.maximum(p, 1e-20))


def places(f):   # as in Tone.h
    fs, k = [f * k for k in range(1, HARMONICS + 1)], (HARMONICS + .5) * f * 2 ** (1 / 12)
    while k < TOP and len(fs) < BANDS: fs.append(k); k *= 2 ** (1 / 6)
    return np.array(fs)


def bells(f, at):   # each band's response at `at`, dB for 1 dB of gain (near enough in proportion), as in Tone.h
    fs = places(f); q = [1.2 * (i + 1) if i < HARMONICS else 6.5 for i in range(len(fs))]
    def one(f0, q, g):
        a, w = 10 ** (g / 40), 2 * np.pi * f0 / SR; s, c = np.sin(w) / (2 * q), np.cos(w); z = np.exp(-2j * np.pi * at / SR)
        return 20 * np.log10(abs((1 + s * a - 2 * c * z + (1 - s * a) * z * z) / (1 + s / a - 2 * c * z + (1 - s / a) * z * z)))
    return lambda g: np.array([one(a, b, v) for a, b, v in zip(fs, q, g)])


def solve(f, want):   # gains whose bells add up to `want` at their own places
    at = places(f); each = bells(f, at); g = np.zeros(len(at))
    for _ in range(12):
        miss = want - each(g).sum(0); jac = each(np.full(len(at), 6.0)).T / 6
        g = np.clip(g + .8 * np.linalg.solve(jac.T @ jac + .02 * np.eye(len(at)), jac.T @ miss), -LEAST, MOST)
    return g


def steady(x, f):   # where the note is up, without its start and end
    n = int(max(1 / f, .004) * 2 * SR); e = np.convolve(np.sqrt(np.convolve(x * x, np.ones(n) / n, "same")), np.ones(1441) / 1441, "same")
    d = np.diff(np.r_[0, (e > .6 * np.percentile(e, 85)).astype(int), 0]); a, b = np.flatnonzero(d == 1), np.flatnonzero(d == -1); i = np.argmax(b - a)
    return x[a[i] + min(int(.25 * SR), (b[i] - a[i]) // 5):b[i] - int(.05 * SR)]


def loudness(y):
    y = ss.lfilter([1.53512485958697, -2.69169618940638, 1.19839281085285], [1, -1.69065929318241, .73248077421585], y)
    return 20 * np.log10(ss.lfilter([1, -2, 1], [1, -1.99004745483398, .99007225036621], y)[4000:].std())


def measure(x, f):
    """At each place: the tones' level, the breath's, and the breath's close to the tones, dB against the note's loudness."""
    y = steady(x, f); n, w = 1 << 18, np.blackman(len(y)); s = np.abs(np.fft.rfft((y - y.mean()) * w, n)) ** 2 * 2 / (SR * (w ** 2).sum()) * SR / n
    fr = np.arange(len(s)) * SR / n; near = (fr > f * .94) & (fr < f * 1.06); F = fr[near][np.argmax(s[near])]; ph = (fr / F) % 1; tones, noise, close = [], [], []
    for i, p in enumerate(places(f)):
        p *= F / f if i < HARMONICS else 1
        a, b = (p - F / 2, p + F / 2) if i < HARMONICS else (p * 2 ** (-1 / 12), p * 2 ** (1 / 12))
        band = (fr >= a) & (fr < b); off = band & (ph > .25) & (ph < .75); d = s[off].mean() if off.sum() > 8 else 0
        on = band & ((ph < .12) | (ph > .88)); tones.append(max(s[on].sum() - d * on.sum(), 1e-20)); noise.append(max(d * on.sum(), 1e-20))
        by = band & (((ph > .05) & (ph < .25)) | ((ph > .75) & (ph < .95))); close.append(max(s[by].sum(), 1e-20))
    return [db(np.array(v)) - loudness(y) for v in (tones, noise, close)]


def played(who, notes):
    text = open(os.path.join(ROOT, "tools/play.cpp")).read(); assert "full scale = 2 Pa" in text
    with tempfile.TemporaryDirectory() as t:
        for m in notes:
            for d in DYNAMICS:
                p = os.path.join(t, "x.wav"); subprocess.run([os.path.join(ROOT, "build/clarinet_play"), p, who, f"{m}:{d}:1.8"], check=True, capture_output=True)
                yield d, m, wavfile.read(p)[1] / 32768


def main():
    research = sys.argv[1]; sys.path.insert(0, os.path.join(research, "tools/analysis")); import clarinet_iowa
    rows = [[float(v) for v in r.split(",")] for r in re.findall(r"^\s+\{([-0-9., ]+)\},", open(OUT).read(), re.M)] if os.path.exists(OUT) else []
    tables, k = {}, 0; only = next((a[7:] for a in sys.argv if a.startswith("--only=")), None)   # --only=bass leaves the others alone
    for who in LOWEST:
        notes = range(LOWEST[who], HIGHEST[who] + 1); real = {}
        if only and who != only:   # as it is
            for m in notes: tables[who, m] = [rows[k + i][:BANDS] for i in range(3)]; k += 3
            continue
        for d, m, x, fs in clarinet_iowa.load(os.path.join(research, "audio/iowa_mis"), "bb" if who == "a" else who):
            x = x if x.ndim == 1 else x.mean(1); g = np.gcd(SR, fs); real[d, m] = x if fs == SR else ss.resample_poly(x, SR // g, fs // g)
        off = {d: [] for d in DYNAMICS}; miss = {}
        for d, m, x in played(who, notes):
            f, r = hz(m), m + (who == "a"); rt, rn, rc, mt, mn, mc = (np.r_[v, [-200] * BANDS][:len(places(f))] for v in measure(real[d, r], hz(r)) + measure(x, f)); diff = rt - mt
            hidden = rt < rn + 3   # the real tone is lost in its breath or the room: only make sure the model's is too
            faint = mt < mn + 3    # the model has no such tone: raising it would only raise breath
            diff[faint] = np.minimum(diff, rn - mn)[faint]
            diff[hidden] = np.minimum(rn - mt - 3, 0)[hidden]; miss[d, m] = diff, hidden, rc, mc, mt < mc + 12; off[d] += list(diff[~hidden & ~faint & (places(f) < 8000)])
        print(who, "typically off by, dB:", ", ".join(f"{d} {np.median(np.abs(v)):.1f} (90 %: {np.percentile(np.abs(v), 90):.1f})" for d, v in off.items()))
        for m in notes:
            f = hz(m); n = len(places(f)); want = {}
            for i, d in enumerate(DYNAMICS):
                old = np.array(rows[k + i][:n]) if rows else np.zeros(n); now = bells(f, places(f))(old).sum(0); diff, _, rc, mc, hissy = miss[d, m]; want[d] = now + diff
                # In the clarion some upper harmonics are mostly hiss: raised only until the model is as noisy there as the real one.
                # Soft recordings are mostly room: go by mf.
                hissy &= who != "bass" and m >= LOWEST[who] + 18
                want[d] = np.where(hissy & (want[d] > 0), np.maximum(np.minimum(want[d], now + np.minimum(rc, miss["mf", m][2]) - mc + 1), 0), want[d])
            k += 3
            soft = miss["pp", m][1]; want["pp"][soft] = np.minimum(want["pp"], want["mf"])[soft]   # unheard when soft: no more than at mf
            tables[who, m] = [solve(f, np.clip(want[d], -LEAST, MOST)) for d in DYNAMICS]
    if "--dry" in sys.argv: return
    o = ["// Generated by tools/voice.py: don't edit by hand. Measured against the University of Iowa's clarinets, one player on each.", "#pragma once", "", "namespace clarinet {", "",
         "// How much each harmonic is raised, dB, at pp, mf and ff. The first 8 bands are the first 8 harmonics; the rest lie a sixth of an octave apart.",
         f"inline constexpr int kVoiceHarmonics = {HARMONICS}, kVoiceBands = {BANDS};", f"inline constexpr double kVoiceTop = {TOP:.0f};   // Hz", "struct Voicing { float gain[3][kVoiceBands]; };"]
    for who in LOWEST:
        o.append(f"inline constexpr Voicing kVoicing{NAMES[who]}[{HIGHEST[who] - LOWEST[who] + 1}] = {{   // from {LOWEST[who]}")
        for m in range(LOWEST[who], HIGHEST[who] + 1):
            o += ["  {{"] + ["    {" + ", ".join(f"{v:.1f}" for v in g) + "}," for g in tables[who, m]] + [f"  }}}},  // {m}"]
        o.append("};")
    open(OUT, "w").write("\n".join(o + ["inline constexpr const Voicing* kVoicing[3] = {kVoicingBFlat, kVoicingA, kVoicingBass};", "", "}  // namespace clarinet", ""]))


main()
