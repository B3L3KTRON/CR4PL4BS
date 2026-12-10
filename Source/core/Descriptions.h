// =============================================================================
//  Descriptions.h  —  tooltip texts for every module parameter (type, id, text)
// =============================================================================
#pragma once
#include "Module.h"

namespace gx
{
inline void applyDescriptions (Module& m)
{
    struct D { const char* type; const char* id; const char* text; };
    static const D table[] = {
        // Grainy
        { "grainy", "source", "Where the grains come from: live input or one of the six loopers" },
        { "grainy", "mode", "Manual = grains at POSITION. Auto = the read head scans the zone at SPEED" },
        { "grainy", "pos", "Read position in the source (Manual mode)" },
        { "grainy", "loopStart", "Start of the zone the scan head moves through" }, { "grainy", "loopEnd", "End of the scan zone" },
        { "grainy", "speed", "Speed of the scan head (Auto). Negative = backwards, 0 = freeze" },
        { "grainy", "size", "Length of each grain" }, { "grainy", "transpose", "Pitch of the grains" },
        { "grainy", "rp", "Random position spread of each grain" }, { "grainy", "rpitch", "Random pitch spread per grain" },
        { "grainy", "grains", "How many grains overlap (density)" }, { "grainy", "spread", "Stereo spread of the grains" },
        { "grainy", "shape", "Grain envelope: left = percussive, middle = soft, right = reversed swell" },
        { "grainy", "reverb", "Built-in reverb amount" }, { "grainy", "rndMode", "Let the scan zone jump around on the clock" },
        // Harmony
        { "harmony", "quality", "Pitch-shifter window: short = grainy and fast, long = smooth" },
        // Echogeek
        { "echogeek", "time", "Distance between the 4 playback heads (head 4 = 4x this time)" },
        { "echogeek", "heads", "Which playback heads are active" }, { "echogeek", "feedback", "Swell: echo repeats. Above 1 = runaway (saturates)" },
        { "echogeek", "tone", "Darkens the repeats" }, { "echogeek", "wow", "Tape-drum wobble" }, { "echogeek", "drive", "Saturation in the echo loop" },
        { "echogeek", "spread", "Stereo spread of the heads" },
        // Superlooper
        { "superlooper", "rec", "Rec / Overdub: 1st press records, 2nd press closes the loop and plays, then toggles overdub" },
        { "superlooper", "undo", "Undo the last overdub (press again = redo)" }, { "superlooper", "thru", "How much of the input passes through" },
        { "superlooper", "decay", "How much of the old loop survives each overdub pass" },
        // Dysphemia
        { "dysphemia", "source", "What triggers a stutter" }, { "dysphemia", "prob", "Chance that a trigger stutters" },
        { "dysphemia", "sizeMin", "Shortest stutter slice" }, { "dysphemia", "sizeMax", "Longest stutter slice" },
        { "dysphemia", "hold", "How long a stutter lasts, in clock divisions" }, { "dysphemia", "decay", "Repeats get quieter" },
        { "dysphemia", "pitchDrop", "Each repeat plays a bit slower (tape stop feel)" },
        // Disgregator
        { "disgregator", "sizeMin", "Shortest fragment" }, { "disgregator", "sizeMax", "Longest fragment" },
        { "disgregator", "scatter", "How far back in time fragments are taken from" }, { "disgregator", "reverse", "Chance of a reversed fragment" },
        { "disgregator", "pitchJit", "Random pitch per fragment" }, { "disgregator", "density", "How many fragments overlap" },
        { "disgregator", "pan", "Stereo scatter of the fragments" },
        // Skipper
        { "skipper", "prob", "Chance that a clock tick makes the 'CD' skip" }, { "skipper", "segMin", "Shortest skip segment" },
        { "skipper", "segMax", "Longest skip segment" }, { "skipper", "repeats", "Maximum repeats of a skip" },
        { "skipper", "jump", "How far back the 'laser' jumps" }, { "skipper", "errors", "Digital read-error spikes" },
        // Flicker
        { "flicker", "prob", "Density: chance that the gate is open on a tick" }, { "flicker", "depth", "How far the gate closes" },
        { "flicker", "smooth", "Softness of the gate edges" }, { "flicker", "panFlick", "Random left/right flicker" },
        // Clouds
        { "clouds", "rec", "Record the input into the cloud buffer (press again to play)" }, { "clouds", "voices", "Number of playback voices" },
        { "clouds", "deviation", "Detune between the voices" }, { "clouds", "drift", "Voices slowly drift in pitch" },
        // Lazy DJ
        { "lazydj", "run", "Start the automatic mix" }, { "lazydj", "source", "Looper whose sample is mixed" },
        { "lazydj", "layers", "How many parts play at once" }, { "lazydj", "fade", "Fade in/out time of each part" },
        { "lazydj", "hold", "How long each part stays" }, { "lazydj", "length", "Length of the looped segment of each part" },
        // Muug
        { "muug", "cutoff", "Filter frequency (24 dB ladder low-pass)" }, { "muug", "emphasis", "Resonance. Above 1 = self-oscillation" },
        { "muug", "rndMode", "Random cutoff moves on the clock" }, { "muug", "rndDepth", "How far the random moves go (octaves)" },
        { "muug", "rndSmooth", "Glide time of each random move" },
        // Dirty Friend
        { "dirty", "drive", "Tube drive" }, { "dirty", "blend", "Character of the tube stage" }, { "dirty", "bias", "Asymmetry (even harmonics)" },
        { "dirty", "noise", "Noise flavour" }, { "dirty", "noiseLevel", "Noise amount" }, { "dirty", "noiseFollow", "Noise follows the input level" },
        // Resonator
        { "resonator", "note", "Pitch of the resonator (also set by MIDI notes)" }, { "resonator", "model", "Material = overtone pattern" },
        { "resonator", "decay", "Ring time" }, { "resonator", "bright", "Strength of the upper modes" }, { "resonator", "inharm", "Detunes the overtones" },
        { "resonator", "click", "Excite with clicks from a clock (else only by the input)" },
        // Generators
        { "generators", "run", "Turn the oscillators on" }, { "generators", "spread", "Interval between the 4 oscillators" },
        { "generators", "drift", "Slow random pitch drift" }, { "generators", "gate", "Drone = always on, else an envelope fires on a clock" },
        { "generators", "rndPitch", "Random pitch jump per trigger" },
        // Tropical
        { "tropical", "op", "min = tropical algebra (out = smallest of A+input), max = the opposite" },
        // Orbit
        { "orbit", "layout", "4 or 8 speakers in a circle (Spk outs -> Direct Outs)" },
    };
    for (auto& d : table)
        if (m.type == d.type)
            if (auto* p = m.findParam (d.id)) if (p->desc.empty()) p->desc = d.text;
    for (auto& p : m.params)
        if (p->desc.empty())
        {
            if (p->id == "mix") p->desc = "Dry / wet";
            else if (p->id == "div" || p->id == "rndDiv") p->desc = "Clock rate (note value at the current BPM)";
            else if (p->id == "source" || p->id == "rndSource") p->desc = "Clock source: Internal (BPM), External input, stochastic clock A/B, or input level (Threshold)";
            else if (p->id == "thresh" || p->id == "rndThresh") p->desc = "Input level that fires a trigger (Clock = Threshold)";
        }
}
} // namespace gx
