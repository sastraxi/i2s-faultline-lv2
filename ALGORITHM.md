# How I²S Faultline works

Inspired by a real fault in a pi-Stomp's audio codec: a sign bit that arrived one sample late.

In digital audio the sign bit is worth a full-scale step. Give a sample the wrong one and it lands 1.0 too high or too low. If each sample wears the sign of the one before it, that only happens where the wave crosses zero, so every crossing becomes a spike. This plugin makes those spikes on purpose, and gives you a say in how many, how tall and how long.

## Signal path

```text
in ── DC blocker ── x ──┬───────────────────────────────── + ── Tone ── limiter ── out
                        └── sign detector ── lag ── × H ───┘
                                  │           │     │
                             Gate, Ramp      Lag   Gain
```

Your guitar goes straight through. The lower branch only ever looks at its sign, and adds spikes. Nothing is delayed.

- **DC blocker**: a one-pole high-pass at 25 Hz. An offset would hide quiet crossings. One pole is enough, and it doesn't ring through zero after a note stops.
- **Sign detector**: decides whether the wave is negative, ignoring anything quieter than Gate.
- **Lag**: compares the sign now with the sign `L` samples ago. While they differ, there is a spike.
- **Tone**: a second-order Butterworth low-pass over everything. Fully up, it is skipped.
- **Limiter**: leaves levels up to 0.9 alone, then bends towards 1.0 and never passes it.

## The spikes

With gate level `G`, lag `L` and spike height `H`:

```text
neg[n] = x[n] < (neg[n-1] ? +G : -G)       1 or 0; with Gate off, just x[n] < 0
y[n]   = x[n] + H * (neg[n] - neg[n-L])
```

The sign only flips once the wave gets past `G` on the other side, so hiss can't trigger it. Crossing downwards kicks the output up, and crossing upwards kicks it down. With `H = 1`, `L = 1` and Gate off, this is exactly the fault.

`H` doesn't depend on how hard you play. Soft notes still cross zero, so they get spikes just as tall as loud notes do, and break up more.

## Gain and Lag

With `g` as Gain in dB:

```text
H = 0.0653 * sqrt((10^(max(g, 6) / 10) - 1) / L)
```

- **Why the -1**: the spikes add just enough power to make the whole sound about `g` dB louder. 0.0653 sets that for the guitar we tuned it on, before Tone; yours will differ a bit.
- **Why divide by `L`**: a spike's energy grows with its length. Dividing it out lets Lag change the character, from click to pulse, more than the volume.
- **At the top**: Gain 24 with Lag 1 gives an `H` of about 1, the full-scale fault.

## The first 6 dB

Small spikes on every crossing sound like fuzz laid over the guitar. So below 6 dB the height stays put at its 6 dB value, and Gain changes how many crossings spike. The spikes seem to grow out of your playing. Ramp picks which crossings go first.

### By level

Three ramps use a threshold `T`. It starts at -22.4 dBFS and falls to Gate as Gain rises:

- **Gate Opens**: `T` stands in for Gate in the sign detector.
- **Big Swings First**: crossings are found at Gate as usual, but one only spikes if `|x|` went above `T` since the last crossing.
- **Tips Inward**: two plain detectors, `x < T` and `x < -T`, each make spikes of half height. They start near the tips of the wave and close in on zero.

### By score

Four more find crossings at Gate, give each one a score, and spike if it beats a bar. `P` is the peak of the swing just before the crossing.

- **Pick Attack**: `fast / slow * sqrt(P)`. `fast` follows peaks and dies away in 15 ms; `slow` is their average over 120 ms, never below 0.0001. A pick makes `fast` jump ahead.
- **Steepest First**: `|x[n] - x[n-1]|`, scaled as if at 48 kHz.
- **Top of the Phrase**: `P / sqrt(env)`, where `env` follows peaks and dies away in 250 ms.
- **Loaded Dice**: `P * (0.25 + u)`, with `u` a random number from 0 to 1. The run of numbers starts over with the plugin, so a take renders the same way twice.

### By counting

- **Countdown**: lets through a share of crossings, `max((g / 6)^3, 1/48)`. Each crossing adds that share to a tally, and each spike takes 1 off. A spike is due once the tally reaches 0.5 and this swing is the biggest of the last `1 / share`, or at 1.5 regardless.
- **Bursts**: a swing louder than its own `T` opens a burst, and every crossing spikes until `4 ms * 60^(g / 6)` has passed since the last loud one.

### Where the numbers come from

From 6 dB up, every ramp is the same effect. Tips Inward gets there at 5.89 dB, when its two detectors have all but met. On the way, all of them add about the same volume at the same Gain, though Countdown runs louder below 2 dB: one spike in 48 is as sparse as it goes.

The curves were tuned on one guitar, with Gate at -54 dB: the level ones by ear, the rest to grow at the same rate. They live in `rampThresholdDb` and `rampScore` in [`src/i2s_faultline.h`](src/i2s_faultline.h), with straight lines between the points. For any other Gate, `T` is stretched to end there:

```text
T = Gate + (table + 54) / 31.6 * (-22.4 - Gate)       all in dB
```

Gate off counts as -90 dB. `G` and `T` then have that same -90 dB level subtracted, so they land on exactly zero. The bars for scores stretch by the same ratio from their starting point, then fall in a straight line from 5.5 dB to zero at 6, where everything gets through.

## Small print

- **Aliasing stays.** Spikes with hard edges fold back into the audible range, and that grit is part of the sound. The real fault had it too.
- **Smooth knobs.** Height, thresholds, Tone and changes of Ramp glide over about 10 ms. The spike length jumps straight to its new value.
- **Zero means zero.** Below 0.25 dB of Gain the height fades to nothing, so 0 is properly clean.
- **Bad input is ignored.** NaN, infinity or anything past +60 dBFS counts as silence.
- **Only the past counts.** Every choice is made at the crossing, from what came before it.
- **Lag is in samples**, so the same setting is a shorter pulse at a higher sample rate.
