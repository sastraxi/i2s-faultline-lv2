# I²S Faultline

An LV2 distortion that recreates a real fault in a pi-Stomp's audio codec. Each sample arrived with the sign of the sample before it, so every zero crossing became a spike. Made for [pi-Stomp](https://github.com/TreeFallSound/pi-stomp), as a companion to [Parametric Amp](https://github.com/sastraxi/parametric-amp-lv2).

![The I²S Faultline pedal](resources/modgui/screenshot.png)

**Draft: it has not been released, or tried on a pedal.**

The spikes follow the pitch you play, and stay the same size however softly you play. Quiet notes break up more than loud ones, the opposite of most distortions. Mono in, mono out.

## Controls

- **Spike**: how tall the spikes are. 1 is full scale, as in the real fault; 0 is clean apart from Tone.
- **Lag**: how long each spike lasts, from 1 to 64 samples. Longer turns clicks into pulses.
- **Gate**: signals quieter than this don't cause spikes, so hiss stays hiss. Fully down is off.
- **Tone**: a low-pass over the whole sound, from 500 Hz to 20 kHz. Fully up is open.

It has three presets: Broken Fuzz (the default sound), Wide Pulse and The Real Fault. The Real Fault is loud and harsh, so turn down first.

## Building

You need CMake and a C++17 compiler. The tests need Linux or macOS.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

Copy `build/i2s_faultline.lv2` to `~/.lv2`.

## License

[GPL-3.0](LICENCE.md). See [CREDITS.md](CREDITS.md).
