# I²S Faultline

An LV2 distortion that recreates a real fault in a pi-Stomp's audio codec. Each sample arrived with the sign of the sample before it, so every zero crossing became a spike. Made for [pi-Stomp](https://github.com/TreeFallSound/pi-stomp), as a companion to [Parametric Amp](https://github.com/sastraxi/parametric-amp-lv2).

![The I²S Faultline pedal](resources/modgui/screenshot.png)

**Draft: it has not been released, or tried on a pedal.**

The spikes follow the pitch you play. Turn up Gain and they grow out of your loudest playing first, then spread down to everything else. From there they stay the same size however softly you play, so quiet notes break up more than loud ones, the opposite of most distortions. Mono in, mono out.

## Controls

- **Gain**: from 0 to 24 dB. At 0 the sound is clean apart from Tone. Up to 6 it brings in more and more spikes; past 6 they are all there, and it makes them taller.
- **Lag**: how long each spike lasts, from 1 to 64 samples. Longer turns clicks into pulses, at about the same volume.
- **Gate**: signals quieter than this don't cause spikes, so hiss stays hiss. Fully down is off.
- **Tone**: a low-pass over the whole sound, from 500 Hz to 20 kHz. Fully up is open.

One more setting, **Ramp**, is not on the pedal. It picks how spikes come in between 0 and 6 dB of Gain, and makes no difference above that. In mod-ui, find it in the pedal's settings.

- **Gate Opens**: the Gate starts high and comes down. The default.
- **Big Swings First**: a spike needs a loud enough swing before it.
- **Tips Inward**: spikes start near the peaks of the wave and move in to the zero crossings.

It has three presets: Broken Fuzz, Wide Pulse and The Real Fault. The Real Fault is loud and harsh, so turn down first.

## Building

You need CMake and a C++20 compiler. The tests need Linux or macOS.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

Copy `build/i2s_faultline.lv2` to `~/.lv2`.

## License

[GPL-3.0](LICENCE.md). See [CREDITS.md](CREDITS.md).
