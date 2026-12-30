# Unspool foot control plan

Unspool copies `PedalControl` (with `DirectMidiInput`) and `Keeper` from Whiteout, unchanged.

| Event | What happens | When |
| --- | --- | --- |
| A tap | Bypass on or off. The reverb's tail rings on, the loops carry on clean | On release |
| A held | Next preset | 0.45 s |
| B, most tricks | In on the press. Held: out when you let go. Tapped: out on the next press | On the press |
| B, Halo and Erode | Starts recording its loop. Let go after a hold, or press again, to play it. The next press ends it | On the press |
| C tap | Next trick, and lets go of the current one | On release |
| C held | Next loop track | 0.45 s |
| D | Record, close the loop, then overdub in and out | On the press |
| D held | Clear the track | 0.7 s |
| C+D held 1 s | Keeper (a recording D just started is dropped) | 1 s |

A+B and B+C are switched off. A recording under 0.25 s is thrown away.

Expression (CC 11) is Wear, on the audio thread, gliding between MIDI steps. The last 2% at each end snaps to heel or toe.
