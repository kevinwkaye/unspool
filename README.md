# Unspool

A tape machine you can wear out while you play. A VST3 for Ableton Live in the Flip Fella family, for guitar, bass, synth, drums and loops.

- **Wear**: one control, on the expression pedal, ages the sound from new tape to ruined. Your knobs set how bad it gets. Leave Wear at the toe and the knobs do exactly what they say.
- **The tape**: filters, squeeze or saturation, wow, flutter, dropouts, crinkle, and noise that runs from hiss to clicks. Left and right fail separately.
- **Seven tricks**: Halo, Stop, Fault, Stutter, Crush, Erode and Smear, on one footswitch.
- **The looper**: four stereo tracks of up to 40 seconds, each with its own length, speed, direction and level. They play through the tape.
- **The synth**: four sine voices over MIDI, through all of it.
- **The reverb**: before the tape, so it gets ruined too, or after it. Up to endless.

## Download

- Windows VST3: [Unspool-Windows.zip](https://github.com/kevinwkaye/unspool/raw/builds/Unspool-Windows.zip). Unzip and copy `Unspool.vst3` to `C:\Program Files\Common Files\VST3`, then rescan plugins in Ableton.
- Linux ARM64 (VST3 and LV2, for the Pi rig): [Unspool-Linux-ARM64.zip](https://github.com/kevinwkaye/unspool/raw/builds-arm64/Unspool-Linux-ARM64.zip).

Each Windows zip has `test-checklist.md` and `ableton-setup.md`. The measured results from each build are in `test-results-windows.md` and `test-results-arm64.md`.

## Footswitches

Defaults: momentary CC 20, 21, 22, 23 on channel 16 for A to D, expression on CC 11. Read straight from the footswitch's USB cable on any channel. Learn remaps anything on the PEDAL page.

| Footswitch | Tap | Hold |
| --- | --- | --- |
| A | On or off (when you let go) | Next preset |
| B | The trick in, or out again | The trick only while it's down |
| C | Next trick | Next loop track |
| D | Record, then loop, then overdub | Clear the track |
| C+D | | 1 s: Keeper |
| Expression | Wear | |

Halo and Erode need a loop first. Hold B while you play it and let go, or tap to start and tap to finish. The next press ends it. The START button on the panel works the same way as a tap.

## Good to know

- Loops aren't saved with your Ableton set yet. Everything else is.
- Off (A) takes the tape, the trick and the reverb away. Your loops and the synth carry on, clean.
- Smear arrives a little late because it has to hear a slice of sound first: about 45 ms in lo-fi and 85 ms in hi-fi.
- A preset never touches Wear, the looper or the synth, and never swaps a trick you're in the middle of.

## Building

Everything builds through GitHub Actions on each push to `main`. Locally:

```
cmake -S . -B build
cmake --build build --config Release
build/Release/unspool_render_test      # levels, wobble, clicks, every trick, loops, synth, CPU
```

`-DUNSPOOL_BUILD_SNAPSHOT=ON` also builds a tool that draws the panel to PNG files and checks every footswitch job. The DSP engine (`Source/engine`) is plain C++17 with no JUCE, so it builds for Windows x64 and Linux ARM64.

## Credits

Original code, name, panel and presets. The features follow the Kinotone Ribbons as its manual describes them. The manual doesn't give a signal order or the ranges for wow, flutter and dropouts, so those are our own. Wear isn't on the original. No brand names appear on the panel. Font: Roboto Condensed (SIL Open Font Licence, `Resources/OFL.txt`).
