# I²S Faultline

An LV2 distortion for guitar pedals, based on a codec fault: every sample carried the sign of the one before it. A little C++ that runs inside mod-host on a Raspberry Pi 3, 4 or 5, plus the pedal the player sees in mod-ui.

**Status: draft. Not released yet, or tried on a pedal.** Please update this and `README.md` when that changes.

## Commands

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build                              # writes build/i2s_faultline.lv2
ctest --test-dir build --output-on-failure
./build/bench                                    # time per sample, on this machine only
python3 art/make_artwork.py <mod-ui>/html/fonts/comforta
python3 art/render_preview.py <mod-ui>           # writes art/preview/shot.png; needs Google Chrome on macOS
```

Changed how the pedal looks? Add `--screenshots` to the last one to update its screenshot and thumbnail.

## Where things live

| Path | What |
| --- | --- |
| `ALGORITHM.md` | How the effect works, with the formulas. Keep it in step with the code |
| `src/i2s_faultline.h` | The whole effect: DC filter, spikes, tone, limiter |
| `src/i2s_faultline_lv2.cpp` | LV2 entry points |
| `tests/` | The test CTest runs, and a benchmark |
| `resources/*.ttl.in` | What hosts read: ports, presets, plugin ID. CMake fills them in |
| `resources/modgui/` | The pedal in mod-ui. It needs no script |
| `art/` | Generates the pedal images from `art/original/` |

## Rules

- **The audio thread never allocates, locks, throws or does I/O.** That covers `run()` and everything it calls.
- **Keep the aliasing.** It is part of the sound, so no oversampling.
- **Add no latency.** Only past signs are stored, never audio.
- **Gain 24, Lag 1, Gate off and Tone open is the real fault, full scale.** From 6 dB up, all ramps are exactly the fault at the height for that gain. A test holds them to the formula.
- **Don't smooth out the ramp tables.** They were matched to a guitar take, and neater curves changed which crossings spike.
- **Adding a ramp?** If it only chooses between crossings, it is one more case in `Picker::pick()` and one row in a table. Add it at the end of `Ramp` and the TTL list: boards save the number.
- **The last six ramps still need an audition on a pedal.** Update `README.md` once they have had one.
- **Ramp stays off the pedal, but in the settings.** Leave it out of `modgui.ttl.in`. Don't mark it `pprop:notOnGUI`: mod-ui hides those from its settings window too.
- **The plugin ID and port symbols are permanent once released.** Saved boards refer to them. The ID is set once, in `CMakeLists.txt`.
- **Port order in the TTL is the order of `Port` in `i2s_faultline_lv2.cpp`.** New ports go at the end of both.
- **Bypass belongs to the host.** mod-host copies input to output and feeds the plugin silence, so there is no bypass port.
- **The plugin's name is plain `I2S FAULTLINE`.** Only the plate and prose use ², because some hosts and LCD fonts lack it.
- **It is one of a set with Parametric Amp.** Keep its plate shape and height, knobs, switch and typefaces the same. Only the colder brushed plate and the red accent are its own.
- **Styles in mod-ui are global.** Scope every rule under `.mod-pedal-i2s-faultline-lv2`, or it will restyle other plugins.
- **Don't edit generated images.** Change `art/make_artwork.py` and run it.
- **CPU claims need a Pi.** Say which one you measured on.

### Writing here

**Keep it terse but friendly.** That goes for docs, comments, port descriptions and commit messages. Plain and warm: no jokes, no marketing, no filler.

**Comments must be earned, terse, and evergreen.** Write one only to state a constraint the code cannot show. In Markdown, never wrap lines by hand: one paragraph or bullet per line.

## Licence

GPL-3.0. If you bring in someone's code or art, thank them in `CREDITS.md`.
