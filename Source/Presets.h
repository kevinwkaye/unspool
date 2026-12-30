#pragma once

// Factory presets. Each lists only what differs from the defaults, in the units the controls show.
// Wear, bypass, the looper, the synth and the footswitch states are yours, so a preset never touches them.
#include <vector>

namespace presets
{
struct Set { const char* id; float v; };
struct Preset { const char* name; std::vector<Set> sets; };

// tricks: 0 Halo, 1 Stop, 2 Fault, 3 Stutter, 4 Crush, 5 Erode, 6 Smear
inline const std::vector<Preset>& all()
{
    static const std::vector<Preset> list = {
        { "Well Loved", { { "trick", 5 } } },
        { "Fresh Reel", { { "lp", 20000 }, { "hp", 20 }, { "squeeze", 0.3f }, { "wow", 0.1f }, { "wowspeed", 0.2f }, { "flutter", 0.08f }, { "dropout", 0 }, { "chance", 0 }, { "crinkle", 0 }, { "noise", 0.04f }, { "place", 0.6f }, { "decay", 0.35f }, { "trick", 1 } } },
        { "Left in the Car", { { "lp", 5200 }, { "hp", 60 }, { "squeeze", 0.6f }, { "saturate", 0 }, { "wow", 0.72f }, { "wowspeed", 0.42f }, { "flutter", 0.45f }, { "flutterspeed", 0.6f }, { "dropout", 0.6f }, { "chance", 0.5f }, { "crinkle", 0.45f }, { "noise", 0.5f }, { "place", 0.62f }, { "decay", 0.4f }, { "trick", 2 } } },
        { "Buried", { { "lp", 2200 }, { "hp", 90 }, { "squeeze", 0.8f }, { "wow", 0.6f }, { "wowspeed", 0.2f }, { "flutter", 0.6f }, { "flutterspeed", 0.8f }, { "dropout", 0.8f }, { "chance", 0.75f }, { "crinkle", 0.7f }, { "noise", 0.55f }, { "place", 0.18f }, { "decay", 0.72f }, { "trick", 0 }, { "gain", 2 } } },
        { "Chorus Cassette", { { "mix", 0.5f }, { "lp", 12000 }, { "squeeze", 0.25f }, { "wow", 0.5f }, { "wowspeed", 0.35f }, { "flutter", 0.15f }, { "dropout", 0.1f }, { "chance", 0.1f }, { "crinkle", 0 }, { "noise", 0.05f }, { "place", 0.7f }, { "decay", 0.5f }, { "trick", 2 }, { "faulta", 0.25f } } },
        { "Crackle and Pop", { { "lp", 7000 }, { "hp", 120 }, { "squeeze", 0.5f }, { "saturate", 0 }, { "wow", 0.45f }, { "wowspeed", 0.15f }, { "flutter", 0.1f }, { "dropout", 0.1f }, { "chance", 0.1f }, { "crinkle", 0.05f }, { "noise", 0.9f }, { "place", 0.6f }, { "decay", 0.3f }, { "trick", 1 }, { "stopa", 0.35f }, { "stopb", 0.25f } } },
        { "Wrong Number", { { "lp", 3000 }, { "hp", 420 }, { "resonance", 0.4f }, { "squeeze", 0.85f }, { "wow", 0.05f }, { "flutter", 0.1f }, { "dropout", 0.3f }, { "chance", 0.4f }, { "crinkle", 0.4f }, { "noise", 0.3f }, { "place", 0.5f }, { "trick", 4 }, { "crusha", 0.36f }, { "crushb", 0.88f }, { "gain", 3 } } },
        { "Bad Bandwidth", { { "lp", 14000 }, { "squeeze", 0.4f }, { "saturate", 0 }, { "wow", 0.05f }, { "flutter", 0 }, { "dropout", 0 }, { "chance", 0 }, { "crinkle", 0 }, { "noise", 0 }, { "place", 0.6f }, { "trick", 6 }, { "smeara", 0.7f }, { "smearb", 0.25f } } },
        { "Slow Fade", { { "lp", 6500 }, { "wow", 0.5f }, { "wowspeed", 0.15f }, { "dropout", 0.55f }, { "chance", 0.45f }, { "crinkle", 0.25f }, { "noise", 0.2f }, { "place", 0.8f }, { "decay", 0.7f }, { "trick", 5 }, { "erodea", 0.08f } } },
        { "Haunted Hall", { { "lp", 4200 }, { "hp", 70 }, { "wow", 0.55f }, { "wowspeed", 0.1f }, { "flutter", 0.35f }, { "place", 0.08f }, { "decay", 0.85f }, { "dropout", 0.4f }, { "chance", 0.35f }, { "noise", 0.15f }, { "trick", 6 }, { "smeara", 0.15f }, { "smearb", 1 } } },
        { "Witching Hour", { { "lp", 2800 }, { "squeeze", 0.9f }, { "wow", 0.65f }, { "wowspeed", 0.08f }, { "flutter", 0.3f }, { "noise", 0.45f }, { "place", 0.3f }, { "decay", 0.65f }, { "trick", 1 }, { "stopa", 0.62f }, { "stopb", 0.5f } } },
        { "Endless Spool", { { "lp", 11000 }, { "squeeze", 0.3f }, { "wow", 0.3f }, { "wowspeed", 0.12f }, { "flutter", 0.1f }, { "dropout", 0.2f }, { "chance", 0.15f }, { "crinkle", 0 }, { "noise", 0.08f }, { "place", 0.9f }, { "decay", 1 }, { "trick", 0 }, { "haloa", 0.4f }, { "halob", 0.58f } } },
    };
    return list;
}
} // namespace presets
