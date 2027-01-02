# The plan

Playable clarinets (B♭, A and bass) from the offline model in
10d6/instrument-research (`docs/woodwinds/clarinet_model.md` there, commit
`2d7734d`), built the way 10d6/horn and 10d6/flute were. Each PR has a preview
to play. PRs 3 to 9 each end in a round of listening.

| PR | What | Done when |
|---|---|---|
| **1. Identity, tables, references** (done) | Scaffold, `synth.json`. `tools/tables.py` writes the 100 air columns, their radiation, the reeds, the breath thresholds and the player's settings as C++ tables, and what the research model plays as numbers | The tables regenerate identically; CI passes |
| **2. The clarinet in C++** (done) | Reed, air column and radiation in `src/model/`, without synthkit. All three instruments | Six traces match the research; every note that speaks there speaks here on many random starts; rate, filter length and SIMD are chosen; speed is measured natively and in the browser |
| **3. First playable clarinet: B♭ and A** (done; the bass came along) | Separate tongued notes with releases. Loudness from breath (CC 2), expression (CC 11), mod wheel or a knob; velocity sets the tonguing. Every note in tune, with scales, A4 and bend. The top notes' starts fixed | It plays in the preview; every note speaks and every note stops. *Listening* |
| **4. Even across the break** (done) | One smooth set of settings from low register to clarion, replacing two sets that meet at B♭4–B4. A loudness control that does something over its whole travel | No audible step in a chromatic scale at any loudness, beyond a real clarinet's. *Listening* |
| **5. Tone** (done; was PR 8, moved up after the owner's A/B listening) | The ring at 3 to 4 kHz, hollower low notes, the bass's upper range | From 1 to 6.5 kHz, no lasting lean against two real clarinets at mf and ff; PR 2–4 checks still pass. *Listening* |
| **6. Slurs and legato** (done) | Crossfade air columns while the reed plays on; the breath dip going down over the break; glide. Legato becomes the default mode | Every slur up to a twelfth lands, at every loudness. *Listening* |
| **7. Attacks** (done) | Breath from the moment the player blows, and no tick before slow notes. A Breath knob | Starts match recorded ones in every band, before the tone as well as in it. *Listening* |
| **7b. A living note** (done) | Wander, and an optional vibrato (off by default) | Held notes don't sound frozen; ±2 semitones of bend stay in tune on every note. *Listening* |
| **8. The bass** (this one) | Its own reed, settings, loudness and starts, and its top two notes | All 34 notes speak at every loudness, or the range stops where they do. *Listening* |
| **9. The high register** | Written C♯6 to G6. Research first, then port. The least certain PR | The new notes speak and slur to their neighbours, or the PR is dropped and the range stays. *Listening* |
| **10. Room, page, presets** | synthkit's reverb and EQ, final layout, solo and section presets. In Poly each voice is another player, slightly different | Presets pass `--check` |
| **11. Performance and v0.1.0** | Worst case in the browser, the voice limit, Ableton Live 11 | Tagged release |

Gaps found in synthkit become small PRs there. None is known yet. What is
learned here goes back to instrument-research.

## Each PR in more detail

Notes are **written** pitch, as in the research. Keys, tables and tests in this
repo use **sounding** MIDI notes, so convert once, in `tools/tables.py`. The
key you play is the pitch you hear: B♭ D3–B♭5, A C♯3–A5, bass D♭2–B♭4.

### 1. Identity, tables, references
- Commit the untouched scaffold to `main` first, so that PRs have a base. Turn on Pages.
- Tables at 88.2 kHz only. Reading them at another speed gives 96 kHz (below).
- References: the research's six traces; pitch, level and harmonics of every note at
  pp, mf and ff; the TinySOL and Iowa numbers as targets.
- `clarinet_player.json` is fitted to TinySOL (CC BY 4.0): credit "TinySOL (Cella et
  al., 2020)" in the README, and in the plugin zips by PR 11.
- This repo is public and instrument-research is private, so CI only checks the
  committed tables. No recordings here.

### 2. The clarinet in C++
- Port `plain()` from `clarinet_synth.py`, not `blow()`: its reed stop is unstable
  below about 81 kHz. Match in double precision first, then go to single.
- Take the sound from the outgoing wave, through each note's 512-tap filter.
- Write the convolution with parallel partial sums, the same in both builds, so
  that native and browser still match. It is nearly all the cost.
- Judge "speaks" on at least 12 random starts with breath noise on. One start hid
  failures on the flute, and it hid some here too.
- Compare held notes by pitch and harmonics. Some loud notes are too sensitive
  to compare sample by sample.

### 3. First playable clarinet: B♭ and A
- `instrument` is a choice parameter from the start (B♭, A, Bass). A change takes effect at
  the next tongued note. The bass can be listed late, but never reordered.
- **Breath is a margin over each note's threshold,** never a fixed pressure. At pp
  the margin is 1 %.
- **Top notes need a gentler tongue** (below). Try the flute's nudge at the note's
  own pitch if a slower start isn't enough.
- **Measure the Iowa clarinet's note ends first,** as both sister synths had to.
- A pitch correction per note and loudness, as on the flute, with a control for how much. It should also take
  out the bends' error (Learned in PR 2).
- Keys outside the range are silent, as on the flute.

### 4. Even across the break
- The horn's two sets of settings met at C4, and that was the first thing the owner heard.
  The clarinet has the same seam.
- A real clarinet does change here, and recordings disagree on how much: the clarion is
  about 3 dB louder in TinySOL, 8 to 10 in Iowa. Choose by ear.
- Remap loudness so that equal steps of the control sound about equal.

### 5. Tone
- Done outside the tube, in `src/model/Tone.h`, so that starts, tuning and loudness stay as they were. See "Learned in PR 5".
- Left over: G5's 2nd harmonic is as strong as its 1st, where the recordings' is 15 to 21 dB weaker. The clarion is about 8 dB
  short above 2 kHz at mf and 14 dB over at pp.
- If it is ever worth doing in the tube itself: a mouthpiece with a chamber, in instrument-research's `clarinet_bore.py`, and the open
  holes checked against UNSW's measured B♭ curves.

### 6. Slurs and legato
- Done: two air columns for 12 to 16 ms while the reed plays on, and each fingering's own sound, loudness and matching with it. See "Learned in PR 6".
- Legato was already the default mode, with every note tongued; now it slurs. Mono tongues every note.

### 7. Attacks
- Done; see "Learned in PR 7". Not done: how the harmonics come in one by one, and a tongue's own noise, which nobody has missed yet.

### 7b. A living note
- Done; see "Learned in PR 7b". Lip bend stays the air column's table read faster or slower, which holds ±2 semitones on every note.
- Not done: tongue styles. Players' releases are about 44 ms for portato, 82 to 152 for staccato; Attack and Release already reach those.

### 8. The bass
- Done; see "Learned in PR 8". The reed's damping and closing, and the air column's weaker echo, should go back to instrument-research.
- Left over: the topmost note (key A♯4) bent up by 2 semitones is rough, 23 dB under the note.
- Twice the filter length: about 1.5 times the cost of the B♭.

### 9. The high register
- The model stops at written C6. Real players go on to G6 and beyond, and Iowa's B♭
  recordings reach D7, so there are targets, but no fingerings or bore results.
- It needs new fingerings, probably a leaky first hole, and new thresholds, in the research repo.

## Why this order

- **Playable first, tone later,** as on the flute. The owner judged the sound ready
  for a synth, and a fast C++ model makes refits quicker.
- **The break before slurs:** slurs cross it, so its settings should be final first.
- **B♭ and A before the bass:** they share everything but the air column.
- **Tone before slurs after all:** the owner's A/B listening pointed at it, and it doesn't touch the reed.
- PRs 8 and 9 don't depend on each other and can swap. Either can come after v0.1.0.

## Known before starting

Measured on 30 December 2026 with a throwaway C++ version of `plain()` and the
research's exported tables, by numbers only, not by ear. "Half length" is 8 ms of air
column (bass 16), the research's own suggestion.

- **The port is straightforward.** In double precision the six references match to 3 parts in
  100,000 or better. In single, five match to 3 in 10,000; the A's C4 drifts by 9 %, which is
  the sensitivity the research warns of.
- **Bend and tuning work by reading the air column's table faster or slower.** At ±1 and ±2
  semitones, 391 of 396 B♭ settings held, as did 197 of 198 bends of 2 semitones made while the note
  sounded. Pitch lands within 3 cents at 1 semitone and 6 at 2 (medians; 15 at most). The errors are
  regular, so a small correction should remove them. All but one of the failures are on C6.
- **One set of tables serves every host.** The 88.2 kHz tables read for 96 kHz, with the same
  thresholds, lost no note. B♭ pitch moved by 2 cents at most, harmonics by 0.9 dB (median); one bass note moved by 25 cents.
  So: 2 × the host's rate at 44.1 and 48 kHz, 1 × at 88.2 and 96.
- **The hard tongue breaks the B♭'s top notes.** With the research's 4 ms start, C6 failed on all
  30 starts, B5 on all 6 at loudness 0.75, and A♯5 on 3 of 6 there. Everything below was right,
  900 of 900. With a plain 30 ms start only C6 failed, 7 of 30. **The research's own code does the
  same** (C6 at pp, mf and 0.75; B5 at 0.75): its test of starts took every third note and stopped at A♯5.
  At full length C6 does speak at ff, so half length costs something up there.
- **Top notes have no headroom at ff.** 10 % more breath silences or breaks A♯5, B5 and C6.
  So accents and velocity mustn't add breath there.
- **Loudness can move while a note sounds.** Swells from pp to ff and back kept 32 of 33 B♭
  notes (not C6) and 31 of 33 on the bass (not B5, C6), and ended at the level of a fresh note.
- **The break is a step:** B4 is 5 dB louder than A♯4 at pp on the B♭, 6.5 at mf and 2 at ff (from PR 1's references).
- **The bottom of the loudness control does little:** in the low register the first quarter
  gives 1 to 2 dB of the 20.
- **Tuning:** notes lie from 48 cents flat to 21 sharp on the B♭ (A♯4 at ff, further: PR 1); the bass is mostly about 20 sharp.
- **Releases are clean on the B♭, less so on the bass.** With a 0.1 s release the level falls from −3 to
  −20 dB in about 25 ms (bass 40). Above 4 kHz it rises by about 3 dB on the way (bass 7, and 18 or more on a few notes).
- **SIMD is worth it here,** unlike in most synths. One player, pitch always moving, one cloud core, no
  synthkit, single precision, half length at 96 kHz:

  | | Native | WebAssembly | With SIMD |
  |---|---|---|---|
  | B♭ | 47× real time | 15× | 34× |
  | Bass | 29× | 8× | 19× |

  A slur runs two air columns for a moment. SIMD needs Safari 16.4 or later.
- **Denormals:** a filter whose tail held tiny numbers ran three times slower. Flush them in the tables and in the wave history.
- **Size:** at half length all three instruments' tables are about 0.6 MB, more like 0.8 in the page.
  At full length, 1.0 and 1.3.

**Not tried:** slurs at half length or with bend, the sound of any of this, and anything inside synthkit.

## Decided, unless the owner says otherwise

- **One synth for all three clarinets,** chosen in the patch.
- **Name** Clarinet, id `clarinet`, plugin code `Clar`, vendor code `Tend`. Permanent once released.
- **Legato by default** (from PR 6), then Mono (every note tongued) and Poly (a section).
- **No sustain pedal and no kit envelope:** the player's breath holds and shapes the note.
- **Transpose, scale and interval on; counter and echo off,** as in the sister synths.
- **SIMD on.** PR 2 confirms it in Chromium.
- **An E♭ clarinet later, if wanted.** Its recordings are measured, but it needs a bore. It would go at the end of the instrument list.
- **The tables are public; recordings are not included.** No licence chosen yet. Iowa's
  samples, behind the bass's settings, have no formal licence: get written confirmation
  before a commercial release.

## Learned in PR 1

- **The exported air columns are still what the model gives.** The script checks that each time it runs.
- **The research had A♯4's threshold wrong on the B♭,** fixed in `tools/tables.py`. The note plays up to 67 cents flat, and the
  research counts a note as right only within 60, so with the lips 0.75 mm apart or more it seemed to begin at
  nearly twice the breath it needs. At ff it was blown at 9 kPa, more than any player, and was 6 dB louder than A4.
  Now it takes 5.2 kPa and is 0.7 dB louder. No other threshold changed when a note may be a semitone out.
- **A♯4 is still 50 to 67 cents flat when loud,** the most of any note. It is the throat note fingered with the register key.
  PR 3's tuning has to move it that far.
- **Seven of the 300 reference notes don't sound,** played plainly and without noise: C6 at mf on the B♭, and B5 and C6
  on the bass.
- **Soft notes build up slowly without noise:** a quarter of the notes, nearly all at pp, were still growing after 1.2 s, by up to
  8 dB. The references last 3 s. Tests of soft notes in PR 2 must wait as long, or use the noise.
- **The bass's lowest note had no thresholds** in the research. `tools/tables.py` finds them the same way; they match its neighbour's.

## Learned in PR 2

- **The C++ clarinet is the research's.** Set going the same way, the pressure in the mouthpiece follows the research
  sample for sample: within 0.001 % for 40 ms, on all six traces.
- **Some loud notes are chaotic,** so later than that a sample-for-sample test can mislead. The A's C4 at 5 kPa drifts 2 % from *itself* if
  the breath changes by one part in ten million. The other five traces don't.
- **8 ms of air column is too short,** though the research suggests it and this plan assumed it. Over all 293 notes (the research
  tried a third of them), held at pp, mf and ff at a 96 kHz tube, against full length:

  | B♭ (bass) | Harmonics, dB rms: median, 90 % | Level, dB: 90 % | B♭ notes that failed |
  |---|---|---|---|
  | 6 (12) ms | 3.4, 8.0 | 4.2 | C6 at pp and ff |
  | 8 (16) | 2.0, 5.0 | 2.1 | C6 at ff |
  | 10 (20) | 1.2, 2.8 | 1.1 | |
  | **12 (24), used** | 0.8, 1.4 | 0.6 | |
  | 16 (32), full | 0.2, 0.5 | 0.1 | |

  The dB figures are the B♭'s. `SHORTER` in `tools/tables.py` sets it. Notes near the break differ most.
- **All 293 notes that sound in the research sound here,** at 44.1, 48, 88.2 and 96 kHz: pitch within 0.6 cents (median; 3.6 at most), level
  0.3 dB (1.7), harmonics 0.9 dB rms (5.7, on one soft bass note).
- **Below the top notes, every start works:** 92 notes, five loudnesses, tongued and breathed, 12 random starts each,
  11,040 in all at 48 kHz. The fragile ones are the B♭'s top three (80 to 82), the A's top two (80, 81) and the bass's top three (68 to 70). They
  fail alike at every filter length, so more length won't help.
- **What fails at the top:** the B♭'s C6 almost whenever it is tongued below ff, and B5 at 0.75. The A's B5 and C6 at 0.75. Breathed, nearly
  all of those speak. The bass's A♯5 is the other way round: breathed it fails when soft, tongued it always speaks.
- **Bends of 2 semitones** keep every note, set beforehand or made while it sounds, and are 5 cents out (median), 12 at most.
- **Notes end cleanly** in a spectrogram: no burst. A trickle of steady air goes on in the tube for a second or more,
  unheard, so whether a note is over is judged from the sound.
- **Cost, one player at 48 kHz** (one cloud core, without synthkit; `tools/speed.cpp`):

  | | Native | WebAssembly | With SIMD, used |
  |---|---|---|---|
  | B♭, pitch always moving | 46×, 33× real time | 9×, 8× | 37×, 26× |
  | Bass, pitch always moving | 34×, 22× | 6×, 5× | 25×, 16× |

  The filter adds up 32 sums side by side: with 16 the browser was a third slower. The horn managed 25 natively and 28 with SIMD.
- **Radiation costs a fifth to a quarter** of the filtering. It is joined with the low-pass that halves the rate, and runs at the output's rate only.

## Learned in PR 3

- **A small ripple in the breath makes every note speak.** For its first 20 periods (0.05 s at most) the breath swings by a quarter
  at the note's own pitch, so the right resonance is going before another can take over. It cured every top note at once,
  at every loudness and from breathed to hard-tongued, where the B♭'s C6 had failed nearly always. It is the flute's cure, and a
  device, not something measured on a player. On the bass it is a half, and up to 0.15 s, and rescues the two notes that never spoke.
- **How real notes end** (Iowa, from −3 to −20 dB, medians): B♭ 63 to 68 ms in the low register and 51 in the clarion
  at mf and ff, sagging 13 to 20 cents; the bass 85 to 90 and 74 to 78. At pp players taper over 130 to 140 ms. The highs never rise.
- **Breath alone ends a note well here:** no burst of noise, and no need to move the lips, unlike the horn and the flute. The model's
  clarion doesn't sag as a real one does.
- **The breath falls in a straight line.** A smooth curve kept the note going for 60 ms after the key came up; this halves that.
  The default, 0.22 s, fades about as fast as the recordings.
- **Attacks,** from 10 to 90 %, at the default: 40 to 45 ms in the B♭'s low register, 20 to 28 in the clarion.
  Players take 29 to 52. Soft low notes overshoot by 1 dB (median; 7 on a few).
- **Every start works:** 18,000 at 48 kHz (every note, five loudnesses, breathed to hard-tongued, 12 random starts each) and 6,000 at 44.1.
- **Every note is in tune:** 0.7 cents out (median), 4.4 at most, at any loudness, with bends of 2 semitones, and bends made while the note
  sounds. `tools/tune.cpp` measures the model and writes `Tuning.h`: run it after any change to the tube, lips or breath.
- **"Tuning" below 100 % follows the recordings, not the model.** The model's clarion goes sharp when loud, the wrong way.
  Real ones are 10 to 15 cents sharp at pp and hardly change from mf to ff.
- **Every note stops:** 700 passages of random playing.
- **Browser speed** (Chromium, one cloud core, with synthkit): a B♭ phrase 18× real time, the bass 14×, eight players at ff
  5×. The horn managed 11 and 2.2, the flute 19 and 5. Eight at ff push the limiter by 9 dB: for PRs 10 and 11.
- **Loudness is still very uneven** (PR 4): at ff the B♭'s notes span 17 dB, the top ones loudest.

## Learned in PR 4

- **The research blows the loud clarion the wrong way:** at twice its threshold, with the lips half open. That gives 5 to 15 kHz at
  −12 dB, where TinySOL has −34 and Iowa −42. Lips wide open (1.05 mm) and 18 % over the threshold give −49, nearly the same level, and
  1 to 5 kHz between the two recordings. Above about 25 % over, the highs jump by 20 dB or more. So loud is wide lips, not hard blowing, on every note.
  A player finds the same: loosening the lip changes the level more than blowing harder (Almeida et al. 2013, the research's CL1).
- **One set of settings then serves the whole range** (`kEffort` in `Player.h`), blended over 8 semitones at the break.
- **Every note is as loud as its neighbours:** within 0.5 dB, at nine loudnesses, on all three instruments, by ITU-R BS.1770's weighting. It was up to 8.
  `tools/even.cpp` measures the model and writes `Loudness.h`: for each note, how hard to play for each loudness, and a gain.
- **Equal steps of Dynamics sound equal:** an eighth of its travel is 2.1 to 3 dB everywhere. From pp to ff is 21 dB on the B♭ and A, 18 on the bass.
  TinySOL has about 25, Iowa 14 to 16.
- **What is reed and what is gain.** The B♭'s low register plays all 21 dB itself. Its clarion can't play as softly and is turned down by up to 7 dB at
  pp; the bass's by 8 to 15. A fixed gain per note, up to about 10 dB, does the rest.
- **How much louder high notes should be is a choice:** 5 dB from the lowest to the highest, about TinySOL's balance. Iowa's
  clarion stands out 8 to 10. `kAims` in `tools/even.cpp`.
- **A burst of noise began soft notes, now gone.** The research's tongue (30 % more breath, risen in 4 ms) on top of PR 3's ripple threw the reed into
  slapping shut for the first 40 ms: up to 25 dB more above 2 to 5 kHz than in the held note on key G♯4, 31 on the top notes. The owner heard it.
  Real players (Iowa) start with no overshoot and at most 2 dB (median). With no extra breath and a rise of 8 ms the B♭ and A overshoot by 1 dB at most, and every note
  still speaks. Attacks from 10 to 90 % at the default take about 100, 70 and 30 ms at pp, mf and ff; Iowa's take 102, 69 and 86.
  Only a tongue harder than the default adds breath, and less than before.
- **The top note's harshness was a mistake here.** The B♭'s C6 (key A♯5) never sounded in the research with the lips at 0.38 or 1.05 mm, and the code took
  the search's upper limit for its threshold, so at ff it was blown far too hard: 9 dB louder than its neighbours before the gain, its 5th to 8th
  harmonics 18 to 29 dB above the recording's. `threshold` now bridges such gaps, and that note's lips stay within 0.75 mm.
- **The top four notes are blown at most 11 % over their threshold:** above that G5 and A5 turn harsh all at once.
- **G5 has as much 2nd harmonic as 1st;** Iowa's has 15 to 21 dB less. Still so after PR 5.
- **Tuning got better too:** 2.5 cents out at most.

## Learned in PR 5

- **The real B♭ rings at 3 to 4 kHz, at the same place on every note.** Fitted separately in four parts of the range, the
  difference from the model came out the same each time: nothing below 2 kHz, a hump of 13 to 23 dB at 3.5 kHz, then 10 to 20 dB more on top.
  TinySOL's clarinet and Iowa's, two players in two rooms, give the same curve, and one fitted to either suits the other as well. So it is the
  clarinet. Probably the mouthpiece: the model's is a plain cylinder, without a chamber.
- **The bass has its own,** 8 dB at 1.4 to 2.6 kHz, with less above 3.5 kHz, the same in both registers. From one bass only. It cures the excess above 5 kHz.
- **Low notes are hollower than the model's:** their 2nd harmonic is weaker by 6 dB on the lowest and 14 to 18 from G♯3 up, in both recordings, and their
  4th by about 7. The clarion needs none of that.
- **Even harmonics are thinned with a delay of half a period,** at which the odd ones cancel. It follows bends exactly, as a filter per note would not.
- **Before and after,** B♭ from 1 to 6.5 kHz against both recordings, the middle of the differences: low register at mf from about +6 dB to 0. At ff all registers are
  within 1 to 6 dB. Single harmonics still differ by 6 to 9 dB (typically), which is also about how far the two real clarinets are from each other's fit.
- **Breath noise is down to a fifth of the research's.** The ring lifts it by 14 dB, and now it matches Iowa's at mf and ff.
- **Second round: the top above 6 kHz.** The model had almost nothing there. Real breath noise is flat from 5 to 17 kHz, at -55 to -62 dB
  against the note; the model's had a hole from 7 to 12 kHz, up to 40 dB deep on low notes. It is real breath, not room hiss: the room is 5 to 10 dB lower at mf and more at ff.
  Noise added outside the tube fills it to within about 6 dB, following the note's level.
- **Faint tones above the ring** come from the ring's own harmonics (squared and cubed), so they follow the note.
- **The bass sizzled:** tones at 10 to 17 kHz, 20 dB over the real one at mf, since PR 3 and unnoticed. Cut above 8 kHz, and its breath noise raised by up to 9 dB.
- **Third round: every harmonic of every note.** On a page with a live spectrum and an EQ, the owner couldn't tell the real clarinet from the model once each harmonic was
  as strong as the real one's. So that is now built in: `tools/voice.py` measures both and writes `Voicing.h`, up to 40 bells per note at pp, mf and ff. The first 8 follow
  bends; the rest stay put. Harmonics were typically 5 dB off (a tenth of them 14 to 22), now 0.3 (a tenth, 1.4 at most on the B♭).
  Many of the corrections are the same for TinySOL's clarinet: the 10th and 12th harmonics of low notes were 10 to 25 dB short of both. Others are this player's and this instrument's.
  A better mouthpiece and tone holes in the tube would need less of this.
- **The breath that was missing is low, not high.** Real breath noise is even from 200 Hz to 3 kHz; the tube's is 20 to 40 dB short there. The second round added it above 7 kHz only.
- **Raised harmonics fade in over 50 ms.** Raised from the first sample they made a burst of highs on soft notes, up to 12 dB. Now starts are cleaner than before.
- **Effort is found without the voicing,** or the two tables chase each other and neighbouring notes end up 14 dB apart (the tests caught it).
- **The A has a table of its own,** made to match the B♭ fingering for fingering. Copying the B♭'s doesn't work: the two models differ.
- **One pitch at a time.** With too much breath for the lips' opening, the reed of the notes from the break up vibrates at a second pitch beside the note's: stray
  tones and noise, 25 to 35 dB under it, though the note speaks and is in tune, so no test noticed. Key A4 did it from 65 to 85 % loudness, A♯4 at 75, G5 at 70 to 80, and A5 when bent; two
  notes on the A. It was there since PR 4. The line is simple: 3 % over the threshold with the lips at 0.3 mm, a quarter more per mm, 18 at most (`kCleanMargin` in `Player.h`), less on the top four.
  The player now stays under it, and with the breath noise off nothing between the harmonics is above -70 dB. `onePitch` tests it.
- **Raising a harmonic raises its hiss.** On A4 to B4 the model's 6th and 7th are mostly breath noise, and matching them, by up to 20 dB, made a narrow hiss at 3 kHz.
  Now the tube has half the breath noise there, and such harmonics are raised only until they are as noisy as the real ones. So a tenth of the B♭'s harmonics at mf are 3 dB off or more.
- **Check what the listener hears.** The first two A/B pages used 64 kbit/s MP3, which took 3 to 12 dB off above 12 kHz and often all of it above 14. At 160 it is within 0.5 dB to 20 kHz.
- **Costs** about a seventh of the B♭'s speed: 38 times real time, from 44.

## Learned in PR 6

- **Every slur lands:** all 4370 on the B♭ and as many on the A, up to 19 semitones at five loudnesses, and all 4560 on the bass but about 60, onto its top two notes. The full test
  in `tests/model_test.cpp` plays them all and excuses those. The new note is there after about 35 ms (median; 70 for nine in ten), on the bass 55 (120).
- **The research's recipe alone is too slow.** Its 90 % breath dip over the break left a gap of 50 dB, and soft notes, blown 1 % over what they need, took up to 0.4 s to grow back.
  The start's ripple at the new pitch cures that, as on the flute, and then a dip of 30 % for 30 ms is enough (50 at ff; the bass 70 to 80).
- **The dip is needed on leaps down in the low register too,** not only over the break: loud ones onto the lowest note stuck a twelfth too high. So from 5 semitones down.
- **The ripple must come in gently,** over 10 ms, and be small for steps (7 %, not 20). On the top four notes it swings below the breath, not around it: any higher and they squeak. That also cured two slurs
  in 4370 that missed the top note, which only the full test found.
- **Fingers in 8 ms, not 12** (eased, over 12 to 16, since PR 7b)**:** half the dip in level (5 to 10 dB, typically, for a few periods), and sooner there.
- **Three clicks found on the way,** each from something starting again in mid-swing: the ripple's phase, the delay that thins the even harmonics, and both the ripple and the dip
  when slurs follow quickly. Single slurs couldn't show the last; trills and glides did. `slurs` in the tests now plays trills and quick runs, too.
- **Slurs quicker than the fingers** wait for the one under way, 8 ms (16 since PR 7b) at most, and only the latest counts. Runs at 2 to 14 ms a note end right.
- **Glide** runs the fingers through the notes between, bending each up to 0.6 of a semitone.
- **The hiss on key A4 and A♯4 was still there** after PR 5: a hump of noise 10 to 12 dB over the breath around it, a sixth of an octave wide at 2.8 to 3.2 kHz; C5 and A5 had it too. It was the breath noise in
  the tube, raised by the ring and the matching. PR 5's check summed the whole band, where the total was no more than the real clarinet's, and passed it. From the break up the tube
  now has a fiftieth of the players' noise (`kUpperNoise`) and Tone.h's even breath does the rest: the hump is under 2 dB on those notes at any velocity, 4 at most anywhere. `hiss` tests it.
  The lowest notes have such a hump too, but so has the real clarinet there, as strong.
- **Not compared with real slurs:** neither recording has any. By ear only.
- **Costs** nothing while a note is held. A glide plays at 26 times real time on the B♭.

## Learned in PR 7

- **A real note's breath comes before its tone.** On Iowa's B♭ it is there at nearly full strength 50 to 80 ms before the tone is within 20 dB of its own, at 2 to 18 kHz, on every note.
  The model's followed the sound's level, so a note began in silence and the air crept in with it. Now it follows the blowing (`Hold::sound`, from `Loudness.h`, which `tools/even.cpp` measures).
- **With more below 5 kHz at the start:** 4 to 6 dB more than in the held note, and about 10 on key A4 to B4 (`kPuff` in `Tone.h`), gone in 0.1 s.
- **The click on A4 and A♯4** was the breath arriving in 8 ms, which rings the tube at 2 to 6 kHz, 27 to 36 dB under the note. Every note has it. Those two build slowest and had nothing around it.
  A rise of 16 ms makes it 10 dB weaker, and the breath covers the rest: 24 dB over what followed it, now 6.
- **A longer ripple pays for the gentler rise:** 35 periods, not 20. A4 is at half strength after about 43 ms at p, 54 before, and A5 after 26, not 35.
- **A tick at 190 ms on every note,** 8 dB over the breath, since PR 5: the last 2 % of the raised harmonics' fade-in came at once. Found in a picture of the starts, not by a test.
- **Breath stops with the blowing,** a little before the tone, as on the recordings.
- **Breath** (0 to 200 %) is a parameter. 100 is Iowa's player. It changes what is heard, not what drives the reed, so notes speak the same at 0.
- **How real breath changes with loudness** (Iowa, room hiss subtracted): from mf to ff it gains 3 to 6 dB on the note, most above 5 kHz. From pp to mf it grows about as the note does, so
  against the note it stays put; the lowest notes' is even stronger at pp. But that much was too much to the owner's ear when soft, so the model departs from the recordings there:
  12 dB less against the note at pp, 0 at mf, 4 more at ff (`kBreathSoft`, `kBreathLoud`). The breath in the tube goes the same way (`kTubeNoiseSoft`);
  on soft low notes it had been up to 12 dB stronger against the note than at mf.
- **What it is like:** broad, strongest below 3 kHz, 5 to 10 dB less above; stronger against low notes than high ones; pulsing slightly with the note; and never even. It wanders by 1 to 2 dB,
  each rise or fall about a tenth of a second, low and high air each in its own way. The model's was as even as tape hiss, and now wanders too (`kFlutter`). Recorded breath also follows
  the tone's own small swells a little (correlation 0.3 to 0.4): for 7b.
- **Soft notes start up to 60 % more slowly** (`kSoftRise`): with less breath to cover it, the tick was back.

## Learned in PR 7b

- **How a real held note moves** (Iowa, B♭, slow movement only, typical size): level 0.2 dB, 0.4 at pp; pitch 0.3 to 1.2 cents; each rise or fall takes 0.1 to 0.2 s. None has vibrato.
  The model's moved 0.01 dB and 0.1 cents.
- **The tone moves more than the level.** The odd harmonics follow the blowing, the higher the more: 0.3 dB for the 3rd, 1 for the 7th. The even ones drift by about 1 dB on their own,
  and the clarion's upper harmonics by 2 to 5.
- **So two things wander:** the player (`Life` in `Player.h`: blowing and pitch, which move the reed) and single harmonics (`harmonicWander` in `Tone.h`, outside the tube).
  **Wander** (0 to 200 %) scales both; 100 is Iowa's player, and the default. The tables are measured at 0, so none had to be made again.
- **Vibrato** is a design, not a match: 0 to 20 cents each way, with about 1 dB at the top, 5 times a second, growing in after 0.3 s. The mean pitch stays within 0.5 cents. Off by default.
  The knob is finer at the bottom: halfway is 5 cents. At first it went to 40, evenly, and the owner found the realistic part squeezed into a corner.
- **Only half of the vibrato is the player's.** Its swell goes through the breath and the lips, and so through the reed. Its pitch is the air column read faster or slower, as for bends.
  The lips alone can't do it here: 10 % tighter or looser at the same breath moves low notes by 3 to 8 cents, most clarion notes by less than 1, and the level by 1 to 13 dB (`Hold::opening`).
  A real lip also stiffens, loads and damps the reed, and the model's reed has fixed values for those. Letting the lips set them is the way to a played vibrato and bend: research first.
- **Pitch must move in small steps.** Looked at every 4 steps of the tube, each step of a vibrato rattled key G5: jumps of 9 to 12 dB above 5 kHz. Every 2 steps cured it.
  Key F♯5 at mf is the next most sensitive.
- **Still a little too much:** low notes at p swing more at 3 to 5 kHz than the recordings (typically 2.2 dB, not 1.7).
- **Checked with wander on:** 600 bends of ±2 semitones are 0.5 cents out (median), 2.7 at most, with and without vibrato. `living` in the tests holds notes at Wander 200 %, with and
  without vibrato. Its limits (a dip of 6.5 dB for 40 ms, a click of 8.5 dB) are set just above what soft notes do at 200 %, so they catch faults, not taste.
- **Costs** next to nothing: 28 times real time for the B♭ held, 29 without.

- **Clicks in slurs,** there since PR 6 and heard once the held notes had come alive. Most were a tick in the first 5 ms, about 30 dB under the note but above 5 kHz, where nothing else is: the fingers
  moved in a straight line, and its corners are ticks. They now ease in and out, over 12 ms (16 going down), not 8. Raised harmonics start from nothing, as at a tongued start.
  The ripple comes in over 20 ms, and is smaller for leaps of up to a fourth: on the A, F4 to G♯4 (keys 65 to 68) had rattled at 12 dB under the note.
- **A loud slur up to the first clarion notes rattled for 0.1 s,** most on the A. The player now lands 6 % softer and comes back within 0.2 s (`kLandEase`). Only when loud: at mf it makes big leaps worse.
- **Slurs take 7 to 10 ms longer to land** (45 ms, median). Ticks over 8 dB: 9 % of slurs on the B♭ and 13 on the A before, 1 % now; the rest are mostly down to the lowest two notes. `tick` in the tests.
  The bass's are another matter, 5 % still: its second way to vibrate (PR 8).

## Learned in PR 8

- **The bass's reed rang by itself whenever it shut,** on nearly every note but the softest: tones at 1.5 to 2.8 kHz, near its own resonance, that don't belong to the note, 30 to 45 dB under it in the clarion.
- **Two ways to play were the same thing.** In the clarion the reed either didn't shut, and was quiet and nearly a sine, or shut, and was 10 to 15 dB louder and rough. The soft notes that could jump between two
  levels lay on the border.
- **Staying under the line is not enough.** With less breath every note was clean at once, but so dull that one harmonic in ten was 16 dB short at mf, after the matching had raised what it could. A bass's reed has to shut.
- **The cure is in the reed and the column** (`REED` and `ABSORBS` in `tools/tables.py`): damping of 1, not 0.35, as from a lip; closing over 0.2 of the lips' opening, not 0.3; and an echo
  weaker above 1 kHz (-2 dB there, -5 at 1.3 kHz, -16 at 2), which real tone holes, bends and pads would also swallow. Then the reed shuts and stays regular at any breath, bright, and the level rises without a jump.
  The research chose its damping by scan, for harmonics 1 to 6 only, and didn't look between them.
- **How clean is clean enough:** a real bass has 28 to 40 dB less between its harmonics than in them, nearly all breath. The model's strays are now 40 to 50 dB under, so its own breath covers them.
- **The top two notes speak,** softly and loudly, tongued any way, slurred to, and bent. They have a narrow range of breath of their own (`kBassTopOpening`, `kBassTopMargin`), and the reed hardly changes their level, so most of their dynamics are gain.
  No second register hole was needed.
- **Slurs take the B♭'s small dip of breath,** 25 to 40 %, not 70 to 80, and take 58 ms to land (median), as before. None is missed, onto the top two notes either.
  Leaps down of an octave or more need 85 % still, unless soft: 1 in 300 stuck too high without. The full test plays each slur at one moment only and caught one of them; twelve moments each showed the rest.
- **Breath** is strongest at 0.7 to 3 kHz on a real bass. The low register has about as much as recorded at mf and ff. From key A3 up it has less: that much was too much to the owner's ear, and much of what is recorded is noise.
- **Match between the dynamics too, not only at pp, mf and ff.** At first the softer notes were under the breath at which the reed shuts, and had nearly nothing above 1.5 kHz. As a note got louder all of it came within a tenth of
  the range (by 20 to 40 dB): at 0.35 on low notes, and only at mf from key A3 up. Below that, breath was all one heard there. Now the reed shuts at any loudness (`bassShuts`), and `Voicing.h` darkens the soft notes, by up to 40 dB.
  At mf the tone is 23 to 31 dB over the breath at 1.5 to 6 kHz from key A3 up; recorded, 14 to 28. `between` in the tests. Slurs gained as well: no ticks over 8 dB in the quick test, and trills within 0.5 dB.
- **The B♭ and A have a milder gap of this kind** on their low notes, below a loudness of about 0.25. Left as it is.
- **Don't run the matching on the B♭ and A again for nothing.** It chases its own small errors: twice as many of their slurs ticked. Their tables are the ones from PR 7.
- **Starts were measured for the first time.** Low notes at mf take 139 ms from 10 to 90 %, the model's 135. At ff real ones swell for longer (150 to 400 ms) than the model (80 to 110): how that player played, probably.
- **A faint crackle on soft low notes,** there since PR 7b on all three: the harmonics' drift moved their filters in small steps, and under a strong fundamental each step is a click, 43 dB under the note. They now glide from one to the next,
  and the air column follows the pitch's drift in steps a third as big (`kLifeRetunes`).
  The test found it on key G2 at pp: jumps of 11 dB above 5 kHz at Wander 200 %, now 1.
- **Tests:** the bass has lost its exemptions for its top notes, and is held to the tests of stray tones, trills and ticks. Its limits are its own: strays 32 dB under, trills 7 dB (the B♭'s is 6), ringing 1.2 s.
  Reference notes under 70 dB are skipped: they lie on their threshold, and don't repeat.

## Listening log

| Round | The owner heard | What was measured | Change |
|---|---|---|---|
| Research 1, first sound | "Sounds like a good start!" | | |
| Research 2, slurs and a tune | Ready to move on to the synth | | This synth |
| PR 3 | "The loudness is an issue on the high notes for sure. I'm not sure about the tone." | At ff the B♭'s notes spanned 17 dB, the top loudest, and its loud clarion had 22 dB more above 5 kHz than the brighter recording | PR 4: every note as loud as its neighbours, and high notes blown differently |
| PR 4, first try | "Some kind of distortion on the attack for G#4." "A# sounds pretty squeaky." Asked for A/B comparisons in different ranges | A burst of noise as soft notes start; the top note overblown at ff | Both mended in PR 4. A page of real and model notes, side by side, for the next round |
| PR 4, A/B page | "Very close: without a recent real reference, I might not be able to tell." D3 lacks "upper frequency buzziness". G♯4 and A♯4: the real one is "whistly hollow", "like a ring at a particular frequency band". A♯5 very close | A hump at 3 to 4 kHz on every real note, and weaker even harmonics on low ones | PR 5 |
| PR 5, A/B page | "I can hear the ring", and the model is now between the old one and the real one. Low notes lack "more breathy upper frequencies". Around G♯4 "an even higher quality to the whistle, but it doesn't get into the breathy range". A♯5 no worse | Next to no breath noise at 7 to 12 kHz; the throat notes' ring too low and too strong | PR 5, second round |
| PR 5, second A/B page | "I don't think we made any progress there." Asked for a spectrum analyzer and an EQ | The page's own compression hid the top; the breath was added in the wrong place | `clarinet-eq.html`: live spectra, EQ, and an automatic match |
| PR 5, EQ page | "The auto match fixes are pretty much indistinguishable" from the real thing. G♯4: +8.9 dB at 1233 Hz and +21 at 2469. Low notes: "probably noise across a spectrum", and a big difference at 2 to 4 kHz on D3 | Those two are G♯4's 3rd and 6th harmonics. D3's harmonics at 2 to 4 kHz were 4 to 9 dB too strong, and its breath from 0.7 to 3 kHz about 20 dB short | PR 5, third round: the match and the breath built in |
| PR 5, third round | "Sounds great except for some noise introduced around A4-B4." The attack could use work, maybe nearer the end | A hiss at 3 kHz from the matching, and a second vibration of the reed on A4 and A♯4, older than that | Both mended in PR 5. Attacks: PR 7 |
| PR 6 | "The slurs sound fine." The noise on A4 and A♯4 is "still there". Not sure what Glide is for | A narrow hump of hiss at 3 kHz, missed by summing too wide a band | Mended in PR 6, with a test. Next: attacks (PR 7) |
| PR 6, hiss mended | "The noise is mostly gone, but I hear a click on the attack for those notes." Attacks in general: "just a little bit of breathiness that's missing" | A tick of the tube ringing, alone in silence; real breath starts 50 to 80 ms before the tone, the model's crept in with it | PR 7 |
| PR 7, first round | A4 and A♯4 clean. Breath good at medium and loud, "too much at lower velocities". The sustain is flat | Breath kept its place against the note at every loudness, and was perfectly even | Scales with loudness and flutters (PR 7). Sustain: 7b |
| PR 7, second round | Merged. Left from the round before: "the flatness of the sustain" | Real held notes move by 0.2 to 0.4 dB and about a cent, their upper harmonics by 1 to 5 dB; the model's hardly at all | PR 7b: Wander, and a vibrato to turn on |
| PR 7b | "Sounding pretty live now." The vibrato is too extreme at the far end, its realistic values "squeezed into a small range on the knob". Is it driven by the model and player technique? | The knob ran evenly to ±40 cents. Only the swell goes through the reed, not the pitch | Now to ±20 cents, finer at the bottom |
| PR 7b, second round | Lip changes can wait. "The only issue I'm noticing is some clicks in legato mode" | Ticks above 5 kHz in about one slur in ten as the fingers move, and rattles on loud landings above the break | Fingers ease in and out; the player lands softer |
| PR 7c | Merged without comment: "On to the bass" | The bass's reed rang beside nearly every note, and its top two notes were a makeshift | PR 8 |
| PR 8 | Above A3 "too much breath noise and not enough tone in the mediums and louds. Playing between those dynamics is pretty dicey and sometimes noise dominates" | Between pp and mf the reed didn't shut, and the tone's top was missing until it came all at once. Tone had been matched at pp, mf and ff only | The reed shuts at any loudness; less breath from A3 up |
