#include "FactoryPresets.h"

namespace dre
{

const char* instrumentName (InstrumentType t)
{
    switch (t)
    {
        case InstrumentType::Kick: return "Kick";
        case InstrumentType::Snare: return "Snare";
        case InstrumentType::RackTom: return "Rack Tom";
        case InstrumentType::FloorTom: return "Floor Tom";
        case InstrumentType::Percussion: return "Percussion";
    }
    return "Kick";
}

int defaultMidiNote (InstrumentType t)
{
    switch (t)
    {
        case InstrumentType::Kick: return 36;
        case InstrumentType::Snare: return 38;
        case InstrumentType::RackTom: return 48;
        case InstrumentType::FloorTom: return 43;
        case InstrumentType::Percussion: return 37;
    }
    return 36;
}

DetectorSettings instrumentDefaults (InstrumentType t)
{
    DetectorSettings d;
    switch (t)
    {
        // Values tuned on the synthetic recordings in Tests/ (see Documentation/DETECTION.md).
        case InstrumentType::Kick:
            d.focusHpHz = 30; d.focusLpHz = 180; d.peakWindowMs = 5.0; d.retriggerMs = 35;
            d.sensitivity = 0.75; d.thresholdDb = -36; d.transientEmphasis = 0.6; d.retriggerProtect = 0.35;
            d.cymbalReject = 0.6; d.bleedReject = 0.7; d.adaptive = 0.3; d.velCeilingDb = -3; d.velRangeDb = 30;
            break;
        case InstrumentType::Snare:
            d.focusHpHz = 150; d.focusLpHz = 5000; d.peakWindowMs = 2.5; d.retriggerMs = 25;
            d.sensitivity = 0.55; d.thresholdDb = -42; d.transientEmphasis = 0.6; d.retriggerProtect = 0.5;
            d.cymbalReject = 0.42; d.bleedReject = 0.5; d.adaptive = 0.3; d.velCeilingDb = -3; d.velRangeDb = 40;
            break;
        case InstrumentType::RackTom:
            d.focusHpHz = 80; d.focusLpHz = 1500; d.peakWindowMs = 3.5; d.retriggerMs = 40;
            d.sensitivity = 0.6; d.thresholdDb = -36; d.transientEmphasis = 1.0; d.retriggerProtect = 0.6;
            d.cymbalReject = 0.6; d.bleedReject = 0.8; d.adaptive = 0.45; d.velCeilingDb = -3; d.velRangeDb = 34;
            break;
        case InstrumentType::FloorTom:
            d.focusHpHz = 50; d.focusLpHz = 900; d.peakWindowMs = 4.5; d.retriggerMs = 45;
            d.sensitivity = 0.6; d.thresholdDb = -36; d.transientEmphasis = 1.0; d.retriggerProtect = 0.6;
            d.cymbalReject = 0.6; d.bleedReject = 0.8; d.adaptive = 0.45; d.velCeilingDb = -3; d.velRangeDb = 34;
            break;
        case InstrumentType::Percussion:
            d.focusHpHz = 200; d.focusLpHz = 12000; d.peakWindowMs = 1.5; d.retriggerMs = 20;
            d.sensitivity = 0.6; d.thresholdDb = -40; d.transientEmphasis = 1.0; d.retriggerProtect = 0.3;
            d.cymbalReject = 0.0; d.bleedReject = 0.5; d.adaptive = 0.3; d.velCeilingDb = -3; d.velRangeDb = 36;
            break;
    }
    return d;
}

static FactoryLayer layer (const char* recipe, double volDb = 0, double pan = 0, int vels = 5, int rr = 3)
{
    FactoryLayer l;
    l.recipe = recipe;
    l.velocities = vels;
    l.roundRobins = rr;
    l.params.volumeDb = volDb;
    l.params.pan = pan;
    return l;
}

const std::vector<FactoryPreset>& factoryPresets()
{
    static const std::vector<FactoryPreset> presets = []
    {
        std::vector<FactoryPreset> v;
        auto make = [&] (const char* name, InstrumentType t, std::vector<FactoryLayer> layers, double mix = 1.0)
        {
            FactoryPreset p;
            p.name = name;
            p.type = t;
            p.detector = instrumentDefaults (t);
            p.mix.mix = mix;
            p.layers = std::move (layers);
            v.push_back (p);
            return &v.back();
        };

        make ("Studio Kick", InstrumentType::Kick, { layer ("kick.studio"), layer ("kick.studio.room", -9, 0, 3, 2) });
        auto* tk = make ("Tight Metal Kick", InstrumentType::Kick, { layer ("kick.metal"), layer ("kick.sub", -8, 0, 3, 1) });
        tk->detector.retriggerMs = 18; tk->detector.peakWindowMs = 3.0; tk->detector.velRangeDb = 18; tk->detector.velCurve = 0.3;
        tk->layers[0].params.releaseMs = 40; tk->layers[0].params.lengthMs = 450;
        make ("Rock Snare", InstrumentType::Snare, { layer ("snare.rock"), layer ("snare.bottom", -10), layer ("snare.rock.room", -8, 0, 3, 2) });
        auto* ms = make ("Metal Snare", InstrumentType::Snare, { layer ("snare.metal"), layer ("snare.bottom", -14) });
        ms->detector.velRangeDb = 24; ms->detector.velCurve = 0.4;
        auto* vs = make ("Vintage Snare", InstrumentType::Snare, { layer ("snare.vintage"), layer ("snare.rock.room", -12, 0, 3, 2) }, 0.6);
        vs->detector.velRangeDb = 46; vs->detector.velCurve = -0.2;
        make ("Modern Rock Toms", InstrumentType::RackTom, { layer ("tom.rack.modern") });
        make ("Modern Rock Floor Tom", InstrumentType::FloorTom, { layer ("tom.floor.modern") });
        make ("Heavy Metal Toms", InstrumentType::RackTom, { layer ("tom.rack.metal") });
        make ("Heavy Metal Floor Tom", InstrumentType::FloorTom, { layer ("tom.floor.metal") });
        make ("Percussion Block", InstrumentType::Percussion, { layer ("perc.block") });
        return v;
    }();
    return presets;
}

} // namespace dre
