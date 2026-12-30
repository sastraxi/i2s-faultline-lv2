# I²S Faultline

An LV2 distortion that puts a spike wherever your signal crosses zero, borrowed from a real fault in a pi-Stomp's audio codec. Made for [pi-Stomp](https://github.com/TreeFallSound/pi-stomp), as a companion to [Parametric Amp](https://github.com/sastraxi/parametric-amp-lv2).

![The I²S Faultline pedal](resources/modgui/screenshot.png)

**Draft: not released yet.** It's been played through on a Pi 5, and nothing else so far.

The spikes follow the pitch you play. Turn up Gain and they grow out of your loudest playing first, then spread to everything else. After that, quiet notes break up more than loud ones, the opposite of most distortions. Mono in, mono out.

Curious how it works? See [ALGORITHM.md](ALGORITHM.md).

## Controls

- **Gain**: 0 to 24 dB. At 0 it's clean, apart from Tone. Up to 6 it brings in more spikes; past that it makes them taller.
- **Lag**: how long each spike lasts, 1 to 64 samples. Turn it up and clicks become pulses, at about the same volume.
- **Gate**: anything quieter than this won't spike, so hiss stays hiss. Fully down is off.
- **Tone**: takes the top off the whole sound, from 500 Hz to 20 kHz. Fully up is open.

There's one more, **Ramp**, tucked away in the pedal's settings in mod-ui. It picks how spikes come in over the first 6 dB of Gain, and does nothing above that.

- **Gate Opens**: the Gate starts high and comes down.
- **Big Swings First**: a crossing needs a loud enough swing before it to spike. The default.
- **Tips Inward**: spikes start near the peaks of the wave and move in to the zero crossings.
- **Pick Attack**: the pick spikes first, the ring after it later.
- **Steepest First**: the fastest crossings go first, so bright notes beat dark ones.
- **Top of the Phrase**: the start of each phrase spikes before its tail, loud or quiet.
- **Loaded Dice**: any crossing might spike, but loud ones have better odds.
- **Countdown**: one swing in 48 spikes, then one in 20, then every one. Bigger swings get first pick.
- **Bursts**: a loud swing sets off a short run of spikes. The runs grow until they meet.

The last six are new, and nobody has played them through a pedal yet. Tell us which ones you like.

Three presets come with it: Broken Fuzz, Wide Pulse and The Real Fault. That last one is loud and harsh, so turn down first.

## Building

You'll need CMake and a C++20 compiler. The tests run on Linux and macOS.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

Then copy `build/i2s_faultline.lv2` to `~/.lv2`.

## License

[GPL-3.0](LICENCE.md). See [CREDITS.md](CREDITS.md).
