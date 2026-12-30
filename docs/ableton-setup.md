# Setting up Unspool in Ableton

1. Unzip `Unspool-Windows.zip` and copy `Unspool.vst3` to `C:\Program Files\Common Files\VST3`.
2. In Ableton, Settings, Plug-Ins: turn on VST3 and press Rescan.
3. Put Unspool on a guitar, bass, synth or drum track.
4. Set the track's monitoring to In and play.

## Playing the synth

1. Make a MIDI track and pick your keyboard as its input.
2. Set the MIDI track's MIDI To to the track Unspool is on, then pick Unspool in the box underneath.
3. Set the MIDI track's monitoring to In and play. Pitch bend moves it 5 semitones and a sustain pedal holds notes.

Attack, Release and Level are on the DEEP page.

## Footswitches and expression

Unspool reads your footswitch straight from its USB cable, so there's no MIDI track to set up.

1. Plug the footswitch in by USB.
2. In Ableton, Settings, Tempo and MIDI: find the footswitch under Input Ports and turn Track, Sync and Remote off. Windows only lets one program read a MIDI device at a time.
3. Open Unspool. The strip says FOOTSWITCHES READY, and the PEDAL page shows a green dot next to FOOTSWITCHES.
4. On the PEDAL page, click EXPRESSION and choose Calibrate heel and toe, then rock the pedal heel to toe within six seconds. This also fixes a pedal that reads backwards. Calibration is shared with your other Flip Fella plugins.

The defaults are CC 20 to 23 for A to D and CC 11 for expression, the same as the rest of the family. If your footswitch sends something else, press LEARN on each card on the PEDAL page and tap the switch.

### If another plugin needs the footswitch through Ableton

If you keep Track on for the footswitch in Ableton (for example to drive another plugin from a MIDI track), Unspool can't read it directly. On the PEDAL page, click FOOTSWITCHES and choose Only from a MIDI track in Ableton, then send a MIDI track with the footswitch as input to Unspool's track.

## The original pedal's MIDI map

If you have an editor or a sequence made for the Kinotone Ribbons, click FOOTSWITCHES on the PEDAL page and pick a channel under Original pedal MIDI map. It covers the knobs, trick choice, looper tracks and synth. It's off by default, because its controller numbers overlap the footswitches.

## Kevin's setup

Chocolate Plus in CubeSuite Custom mode, A to D on CC 20 to 23, the expression jack on CC 11, switch on U for USB MIDI. It always sends on channel 1, which doesn't matter when it's read directly. The EX-P needs a 3.5 mm to 6.35 mm TRS adapter and reads backwards until you calibrate.
