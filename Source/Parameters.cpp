#include "Parameters.h"

using namespace juce;

namespace
{
using APF = AudioParameterFloat;
using APB = AudioParameterBool;
using APC = AudioParameterChoice;
using API = AudioParameterInt;

NormalisableRange<float> skewed (float lo, float hi, float centre, float step = 0.f)
{
    NormalisableRange<float> r (lo, hi, step);
    r.setSkewForCentre (centre);
    return r;
}

std::unique_ptr<APF> fl (const String& id, const String& name, NormalisableRange<float> r, float def, const String& unit = {})
{
    return std::make_unique<APF> (ParameterID { id, 1 }, name, r, def, AudioParameterFloatAttributes().withLabel (unit));
}
} // namespace

AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    AudioProcessorValueTreeState::ParameterLayout layout;
    const dre::DetectorSettings d = dre::instrumentDefaults (dre::InstrumentType::Snare);

    layout.add (std::make_unique<APC> (ParameterID { ids::instrument, 1 }, "Instrument",
                                       StringArray { "Kick", "Snare", "Rack Tom", "Floor Tom", "Percussion" }, 1,
                                       AudioParameterChoiceAttributes().withAutomatable (false)));
    layout.add (std::make_unique<APC> (ParameterID { ids::input, 1 }, "Detect Input", StringArray { "L+R", "Left", "Right" }, 0));
    layout.add (std::make_unique<APB> (ParameterID { ids::detect, 1 }, "Detection On", true));
    layout.add (std::make_unique<APB> (ParameterID { ids::sidechain, 1 }, "Sidechain Isolation", true));

    layout.add (fl (ids::threshold, "Threshold", { -72.f, 0.f, 0.1f }, (float) d.thresholdDb, "dB"));
    layout.add (fl (ids::sensitivity, "Sensitivity", { 0.f, 1.f, 0.001f }, (float) d.sensitivity));
    layout.add (fl (ids::adaptive, "Adaptive", { 0.f, 1.f, 0.001f }, (float) d.adaptive));
    layout.add (fl (ids::retrigger, "Retrigger", skewed (2.f, 250.f, 30.f, 0.1f), (float) d.retriggerMs, "ms"));
    layout.add (fl (ids::protect, "Retrigger Protect", { 0.f, 1.f, 0.001f }, (float) d.retriggerProtect));
    layout.add (fl (ids::detail, "Detection Time", { 0.25f, (float) dre::kMaxPeakWindowMs, 0.01f }, (float) d.peakWindowMs, "ms"));
    layout.add (fl (ids::focusHp, "Focus HP", skewed (20.f, 2000.f, 150.f, 1.f), (float) d.focusHpHz, "Hz"));
    layout.add (fl (ids::focusLp, "Focus LP", skewed (100.f, 20000.f, 3000.f, 1.f), (float) d.focusLpHz, "Hz"));
    layout.add (fl (ids::emphasis, "Transient Shape", { 0.f, 1.f, 0.001f }, (float) d.transientEmphasis));
    layout.add (fl (ids::cymbal, "Cymbal Reject", { 0.f, 1.f, 0.001f }, (float) d.cymbalReject));
    layout.add (fl (ids::isolation, "Isolation", { 0.f, 1.f, 0.001f }, (float) d.bleedReject));
    layout.add (fl (ids::velCeiling, "Velocity Ceiling", { -48.f, 6.f, 0.1f }, (float) d.velCeilingDb, "dB"));
    layout.add (fl (ids::velRange, "Velocity Range", { 6.f, 60.f, 0.1f }, (float) d.velRangeDb, "dB"));
    layout.add (fl (ids::velCurve, "Velocity Curve", { -1.f, 1.f, 0.001f }, 0.f));
    layout.add (fl (ids::timing, "Detection Timing", { -2.f, 2.f, 0.01f }, 0.f, "ms"));

    layout.add (fl (ids::original, "Original Level", { -60.f, 12.f, 0.1f }, 0.f, "dB"));
    layout.add (fl (ids::replacement, "Replacement Level", { -60.f, 12.f, 0.1f }, 0.f, "dB"));
    layout.add (fl (ids::mix, "Mix", { 0.f, 1.f, 0.001f }, 1.f));
    layout.add (fl (ids::output, "Output", { -48.f, 12.f, 0.1f }, 0.f, "dB"));
    layout.add (fl (ids::width, "Width", { 0.f, 2.f, 0.001f }, 1.f));
    layout.add (fl (ids::pan, "Pan", { -1.f, 1.f, 0.001f }, 0.f));
    layout.add (std::make_unique<APB> (ParameterID { ids::gate, 1 }, "Gate Original", false));
    layout.add (fl (ids::gateHold, "Gate Hold", skewed (5.f, 1000.f, 120.f, 0.1f), 120.f, "ms"));
    layout.add (fl (ids::gateRelease, "Gate Release", skewed (1.f, 1000.f, 60.f, 0.1f), 60.f, "ms"));
    layout.add (fl (ids::gateFloor, "Gate Floor", { -80.f, 0.f, 0.1f }, -40.f, "dB"));

    layout.add (std::make_unique<API> (ParameterID { ids::midiOutNote, 1 }, "MIDI Out Note", 0, 127, 38));
    layout.add (std::make_unique<APB> (ParameterID { ids::midiInEnable, 1 }, "MIDI In Triggers", true));
    layout.add (std::make_unique<API> (ParameterID { ids::midiInNote, 1 }, "MIDI In Note (0 = any)", 0, 127, 0));
    layout.add (std::make_unique<APB> (ParameterID { ids::killOnStop, 1 }, "Stop Voices On Transport Stop", true));

    for (int l = 0; l < dre::kNumLayers; ++l)
    {
        const String n = "L" + String (l + 1) + " ";
        layout.add (fl (ids::layer (l, "vol"), n + "Volume", { -60.f, 12.f, 0.1f }, l == 0 ? 0.f : -6.f, "dB"));
        layout.add (fl (ids::layer (l, "pan"), n + "Pan", { -1.f, 1.f, 0.001f }, 0.f));
        layout.add (fl (ids::layer (l, "pitch"), n + "Pitch", { -24.f, 24.f, 0.01f }, 0.f, "st"));
        layout.add (fl (ids::layer (l, "attack"), n + "Attack", skewed (0.f, 50.f, 5.f, 0.01f), 0.f, "ms"));
        layout.add (fl (ids::layer (l, "release"), n + "Release", skewed (0.f, 1000.f, 60.f, 0.1f), 30.f, "ms"));
        layout.add (fl (ids::layer (l, "start"), n + "Sample Start", { -10.f, 100.f, 0.01f }, 0.f, "ms"));
        layout.add (fl (ids::layer (l, "length"), n + "Sample End", skewed (0.f, 4000.f, 400.f, 1.f), 0.f, "ms"));
        layout.add (std::make_unique<APB> (ParameterID { ids::layer (l, "invert"), 1 }, n + "Polarity Invert", false));
        layout.add (fl (ids::layer (l, "offset"), n + "Timing Offset", { -5.f, 20.f, 0.001f }, 0.f, "ms"));
        layout.add (fl (ids::layer (l, "velresp"), n + "Velocity Response", { 0.f, 1.f, 0.001f }, 0.7f));
        layout.add (fl (ids::layer (l, "velcurve"), n + "Velocity Layer Curve", { -1.f, 1.f, 0.001f }, 0.f));
        layout.add (std::make_unique<APB> (ParameterID { ids::layer (l, "mute"), 1 }, n + "Mute", false));
        layout.add (std::make_unique<APB> (ParameterID { ids::layer (l, "solo"), 1 }, n + "Solo", false));
    }
    return layout;
}

void ParamCache::init (AudioProcessorValueTreeState& s)
{
    state = &s;
    input = g (ids::input); detect = g (ids::detect); sidechain = g (ids::sidechain);
    threshold = g (ids::threshold); sensitivity = g (ids::sensitivity); adaptive = g (ids::adaptive);
    retrigger = g (ids::retrigger); protect = g (ids::protect); detail = g (ids::detail);
    focusHp = g (ids::focusHp); focusLp = g (ids::focusLp); emphasis = g (ids::emphasis);
    cymbal = g (ids::cymbal); isolation = g (ids::isolation); velCeiling = g (ids::velCeiling);
    velRange = g (ids::velRange); velCurve = g (ids::velCurve); timing = g (ids::timing);
    original = g (ids::original); replacement = g (ids::replacement); mix = g (ids::mix); output = g (ids::output);
    width = g (ids::width); pan = g (ids::pan); gate = g (ids::gate); gateHold = g (ids::gateHold);
    gateRelease = g (ids::gateRelease); gateFloor = g (ids::gateFloor);
    midiOut = g (ids::midiOutNote); midiIn = g (ids::midiInEnable); midiInNoteP = g (ids::midiInNote); killOnStop = g (ids::killOnStop);
    for (int l = 0; l < dre::kNumLayers; ++l)
        for (int k = 0; k < 13; ++k)
            layers[(size_t) l].p[k] = g (ids::layer (l, ids::kLayerParams[k]));
}

float ParamCache::get (const String& id) const { return g (id)->load(); }

void ParamCache::fill (dre::EngineParams& p, bool sidechainAvailable) const noexcept
{
    auto& d = p.detector;
    d.thresholdDb = threshold->load(); d.sensitivity = sensitivity->load(); d.adaptive = adaptive->load();
    d.retriggerMs = retrigger->load(); d.retriggerProtect = protect->load(); d.peakWindowMs = detail->load();
    d.focusHpHz = focusHp->load(); d.focusLpHz = std::max (focusLp->load(), focusHp->load() * 1.5f);
    d.transientEmphasis = emphasis->load(); d.cymbalReject = cymbal->load(); d.bleedReject = isolation->load();
    d.velCeilingDb = velCeiling->load(); d.velRangeDb = velRange->load(); d.velCurve = velCurve->load();
    d.timingOffsetMs = timing->load();
    d.keyConnected = sidechainAvailable && sidechain->load() > 0.5f;

    p.input = (dre::InputSource) (int) input->load();
    p.detectionEnabled = detect->load() > 0.5f;
    p.killOnStop = killOnStop->load() > 0.5f;

    auto& m = p.mix;
    m.originalDb = original->load(); m.replacementDb = replacement->load(); m.mix = mix->load(); m.outputDb = output->load();
    m.width = width->load(); m.pan = pan->load(); m.gateOriginal = gate->load() > 0.5f;
    m.gateHoldMs = gateHold->load(); m.gateReleaseMs = gateRelease->load(); m.gateFloorDb = gateFloor->load();

    for (int l = 0; l < dre::kNumLayers; ++l)
    {
        auto* const* v = layers[(size_t) l].p;
        auto& lp = p.layers[(size_t) l];
        lp.volumeDb = v[0]->load(); lp.pan = v[1]->load(); lp.pitchSemis = v[2]->load(); lp.attackMs = v[3]->load();
        lp.releaseMs = v[4]->load(); lp.startMs = v[5]->load(); lp.lengthMs = v[6]->load(); lp.invert = v[7]->load() > 0.5f;
        lp.offsetMs = v[8]->load(); lp.velResponse = v[9]->load(); lp.velSelectCurve = v[10]->load();
        lp.mute = v[11]->load() > 0.5f; lp.solo = v[12]->load() > 0.5f;
    }
}

void setParam (AudioProcessorValueTreeState& s, const String& id, float plain)
{
    if (auto* p = s.getParameter (id))
        p->setValueNotifyingHost (p->convertTo0to1 (plain));
}

void applyDetectorSettings (AudioProcessorValueTreeState& s, const dre::DetectorSettings& d)
{
    setParam (s, ids::threshold, (float) d.thresholdDb); setParam (s, ids::sensitivity, (float) d.sensitivity);
    setParam (s, ids::adaptive, (float) d.adaptive); setParam (s, ids::retrigger, (float) d.retriggerMs);
    setParam (s, ids::protect, (float) d.retriggerProtect); setParam (s, ids::detail, (float) d.peakWindowMs);
    setParam (s, ids::focusHp, (float) d.focusHpHz); setParam (s, ids::focusLp, (float) d.focusLpHz);
    setParam (s, ids::emphasis, (float) d.transientEmphasis); setParam (s, ids::cymbal, (float) d.cymbalReject);
    setParam (s, ids::isolation, (float) d.bleedReject); setParam (s, ids::velCeiling, (float) d.velCeilingDb);
    setParam (s, ids::velRange, (float) d.velRangeDb); setParam (s, ids::velCurve, (float) d.velCurve);
    setParam (s, ids::timing, (float) d.timingOffsetMs);
}

void applyLayerParams (AudioProcessorValueTreeState& s, int l, const dre::LayerParams& p)
{
    setParam (s, ids::layer (l, "vol"), (float) p.volumeDb); setParam (s, ids::layer (l, "pan"), (float) p.pan);
    setParam (s, ids::layer (l, "pitch"), (float) p.pitchSemis); setParam (s, ids::layer (l, "attack"), (float) p.attackMs);
    setParam (s, ids::layer (l, "release"), (float) p.releaseMs); setParam (s, ids::layer (l, "start"), (float) p.startMs);
    setParam (s, ids::layer (l, "length"), (float) p.lengthMs); setParam (s, ids::layer (l, "invert"), p.invert ? 1.f : 0.f);
    setParam (s, ids::layer (l, "offset"), (float) p.offsetMs); setParam (s, ids::layer (l, "velresp"), (float) p.velResponse);
    setParam (s, ids::layer (l, "velcurve"), (float) p.velSelectCurve); setParam (s, ids::layer (l, "mute"), p.mute ? 1.f : 0.f);
    setParam (s, ids::layer (l, "solo"), p.solo ? 1.f : 0.f);
}

void applyMixParams (AudioProcessorValueTreeState& s, const dre::MixParams& m)
{
    setParam (s, ids::original, (float) m.originalDb); setParam (s, ids::replacement, (float) m.replacementDb);
    setParam (s, ids::mix, (float) m.mix); setParam (s, ids::output, (float) m.outputDb);
    setParam (s, ids::width, (float) m.width); setParam (s, ids::pan, (float) m.pan);
    setParam (s, ids::gate, m.gateOriginal ? 1.f : 0.f); setParam (s, ids::gateHold, (float) m.gateHoldMs);
    setParam (s, ids::gateRelease, (float) m.gateReleaseMs); setParam (s, ids::gateFloor, (float) m.gateFloorDb);
}
