#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "DetectionEngine/Analysis.h"

using namespace juce;

DrumReplacerProcessor::DrumReplacerProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", AudioChannelSet::stereo(), true)
                          .withOutput ("Output", AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", AudioChannelSet::stereo(), false)),
      state (*this, nullptr, "PARAMS", createParameterLayout()),
      layers (engine),
      presets (*this)
{
    params.init (state);
    state.addParameterListener (ids::instrument, this);
    displayHistory.assign (1 << 16, {});
    engine.prepare (44100.0, 512);
    presets.loadFactory (2); // Rock Snare
    startTimerHz (30);
}

DrumReplacerProcessor::~DrumReplacerProcessor()
{
    aliveToken->store (false);
    stopTimer();
    state.removeParameterListener (ids::instrument, this);
}

bool DrumReplacerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    if (in != out) return false;
    if (out != AudioChannelSet::mono() && out != AudioChannelSet::stereo()) return false;
    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != AudioChannelSet::mono() && sc != AudioChannelSet::stereo()) return false;
    }
    return true;
}

void DrumReplacerProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, jmax (32, samplesPerBlock));
    setLatencySamples (engine.getLatencySamples());
    keyBuffer.assign ((size_t) jmax (8192, samplesPerBlock), 0.f);
    numPendingNotes = 0;
    outputPosition = 0;
    resetPending.store (true);
    layers.setSampleRate (sampleRate); // re-renders / re-converts samples if the rate changed
}

void DrumReplacerProcessor::processBlock (AudioBuffer<float>& b, MidiBuffer& m) { process (b, m); }
void DrumReplacerProcessor::processBlock (AudioBuffer<double>& b, MidiBuffer& m) { process (b, m); }

template <typename Sample>
void DrumReplacerProcessor::process (AudioBuffer<Sample>& buffer, MidiBuffer& midi)
{
    ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    auto mainIn = getBusBuffer (buffer, true, 0);
    const int numCh = jmin (2, mainIn.getNumChannels());
    for (int c = getTotalNumInputChannels(); c < getTotalNumOutputChannels(); ++c)
        buffer.clear (c, 0, n);

    // sidechain key (mono sum)
    const float* key = nullptr;
    if (getBusCount (true) > 1 && getBus (true, 1)->isEnabled() && n <= (int) keyBuffer.size())
    {
        auto sc = getBusBuffer (buffer, true, 1);
        if (sc.getNumChannels() > 0)
        {
            const float g = 1.0f / (float) sc.getNumChannels();
            for (int i = 0; i < n; ++i)
            {
                float s = 0;
                for (int c = 0; c < sc.getNumChannels(); ++c) s += (float) sc.getSample (c, i);
                keyBuffer[(size_t) i] = s * g;
            }
            key = keyBuffer.data();
        }
    }
    sidechainActive.store (key != nullptr);

    params.fill (engineParams, key != nullptr);
    engine.setParams (engineParams);

    // transport: stop ringing voices when playback stops
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            const bool playing = pos->getIsPlaying();
            if (wasPlaying && ! playing) engine.transportStopped();
            wasPlaying = playing;
        }

    // MIDI in -> triggers
    int numTriggers = 0;
    if (params.midiInEnabled())
    {
        const int want = params.midiInNote();
        for (const auto meta : midi)
        {
            const auto msg = meta.getMessage();
            if (msg.isNoteOn() && (want == 0 || msg.getNoteNumber() == want) && numTriggers < (int) triggers.size())
                triggers[(size_t) numTriggers++] = { meta.samplePosition, msg.getFloatVelocity() };
        }
    }

    const int64_t blockStart = engine.getInputPosition();
    engine.process (buffer.getArrayOfWritePointers(), numCh, n, key, triggers.data(), numTriggers);

    // MIDI out: one note per detected hit, at the (latency compensated) output time
    midi.clear();
    const int lat = engine.getLatencySamples();
    const int64_t noteLen = (int64_t) (0.05 * getSampleRate());
    for (const auto& h : engine.getLastBlockHits())
        if (numPendingNotes + 2 <= (int) pendingNotes.size())
        {
            const auto vel = (uint8_t) jlimit (1, 127, (int) std::lround (h.velocity * 127.0f));
            pendingNotes[(size_t) numPendingNotes++] = { h.time + lat, vel, true };
            pendingNotes[(size_t) numPendingNotes++] = { h.time + lat + noteLen, 0, false };
        }
    const int note = params.midiOutNote();
    for (int i = 0; i < numPendingNotes;)
    {
        const auto pn = pendingNotes[(size_t) i];
        const int64_t off = pn.time - blockStart;
        if (off < n)
        {
            const int pos = (int) jlimit<int64_t> (0, n - 1, off);
            midi.addEvent (pn.on ? MidiMessage::noteOn (10, note, pn.velocity) : MidiMessage::noteOff (10, note), pos);
            pendingNotes[(size_t) i] = pendingNotes[(size_t) --numPendingNotes];
        }
        else ++i;
    }
}

// ---- message thread ----------------------------------------------------------------------

void DrumReplacerProcessor::timerCallback() { updateUiState(); }

void DrumReplacerProcessor::updateUiState()
{
    engine.collectGarbage();

    if (resetPending.exchange (false))
    {
        // the engine timeline restarted at 0: old hits no longer line up
        hitHistory.clear();
        captureStore.clear();
    }

    dre::DisplayFrame f;
    const int64_t size = (int64_t) displayHistory.size();
    while (engine.displayQueue().pop (f))
    {
        displayHistory[(size_t) (displayWritten++ % size)] = f;
        frameBase = displayWritten - 1 - f.start / dre::kDisplayDecimation;
    }

    dre::HitEvent e;
    while (engine.hitQueue().pop (e))
    {
        hitHistory.push_back ({ e.time, e.velocity, e.peakDb, (int) e.reject, e.fromMidi });
        if (hitHistory.size() > 4000) hitHistory.pop_front();
    }

    for (auto& c : engine.takeCaptures())
    {
        captureStore.push_back (std::move (c));
        if (captureStore.size() > 16) captureStore.pop_front();
    }
}

void DrumReplacerProcessor::parameterChanged (const String& id, float newValue)
{
    if (id == ids::instrument && ! loadingState)
    {
        const int idx = (int) newValue;
        auto token = aliveToken;
        MessageManager::callAsync ([this, idx, token] { if (token->load()) applyInstrumentDefaults (idx); });
    }
}

void DrumReplacerProcessor::applyInstrumentDefaults (int idx)
{
    const auto t = (dre::InstrumentType) jlimit (0, 4, idx);
    applyDetectorSettings (state, dre::instrumentDefaults (t));
    setParam (state, ids::midiOutNote, (float) dre::defaultMidiNote (t));
}

void DrumReplacerProcessor::setInstrumentWithoutDefaults (int idx)
{
    loadingState = true;
    setParam (state, ids::instrument, (float) idx);
    loadingState = false;
}

ValueTree DrumReplacerProcessor::createStateTree() const
{
    ValueTree v ("DrumReplacerState");
    v.setProperty ("version", 1, nullptr);
    v.setProperty ("presetName", presets.getCurrentName(), nullptr);
    v.appendChild (const_cast<AudioProcessorValueTreeState&> (state).copyState(), nullptr);
    v.appendChild (layers.toValueTree(), nullptr);
    return v;
}

void DrumReplacerProcessor::restoreStateTree (const ValueTree& v)
{
    if (! v.hasType ("DrumReplacerState")) return;
    loadingState = true;
    const auto p = v.getChildWithName (state.state.getType());
    if (p.isValid()) state.replaceState (p);
    const auto l = v.getChildWithName ("Layers");
    if (l.isValid()) layers.fromValueTree (l);
    presets.setCurrentName (v.getProperty ("presetName", "Init").toString());
    loadingState = false;
}

void DrumReplacerProcessor::getStateInformation (MemoryBlock& destData)
{
    if (auto xml = createStateTree().createXml())
        copyXmlToBinary (*xml, destData);
}

void DrumReplacerProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        restoreStateTree (ValueTree::fromXml (*xml));
}

void DrumReplacerProcessor::previewFile (const File& f)
{
    const double sr = engine.getSampleRate();
    auto token = aliveToken;
    std::thread ([f, sr, this, token]
    {
        StringArray w;
        auto samples = LayerModel::loadFile (f, sr, w);
        if (samples.empty()) return;
        auto loudest = *std::max_element (samples.begin(), samples.end(), [] (auto& a, auto& b) { return a->peak < b->peak; });
        MessageManager::callAsync ([this, loudest, token] { if (token->load()) engine.preview (loudest); });
    }).detach();
}

dre::EngineParams DrumReplacerProcessor::currentEngineParams() const
{
    dre::EngineParams p;
    params.fill (p, false);
    return p;
}

String DrumReplacerProcessor::alignLayerPhase (int layer)
{
    auto content = layers.getContent (layer);
    if (content == nullptr || content->representative() == nullptr) return "Layer " + String (layer + 1) + " has no samples.";
    if (captureStore.size() < 2) return "Play at least a few hits through the plugin first.";

    std::vector<std::vector<float>> caps (captureStore.begin(), captureStore.end());
    const double startMs = params.get (ids::layer (layer, "start"));
    const double offsetMs = params.get (ids::layer (layer, "offset"));
    const bool inv = params.get (ids::layer (layer, "invert")) > 0.5f;
    const auto r = dre::alignPhase (caps, engine.getCapturePreSamples(), *content->representative(),
                                    engine.getSampleRate(), startMs, offsetMs, inv);
    if (! r.valid) return "Phase analysis failed (no signal).";
    if (r.correlation < 0.15) return "Correlation too low (" + String (r.correlation, 2) + ") - the samples differ too much to align automatically.";

    setParam (state, ids::layer (layer, "offset"), (float) jlimit (-5.0, 20.0, offsetMs + r.offsetMs));
    if (r.flipPolarity) setParam (state, ids::layer (layer, "invert"), inv ? 0.f : 1.f);
    return "Layer " + String (layer + 1) + ": offset " + String (r.offsetMs >= 0 ? "+" : "") + String (r.offsetMs, 3) + " ms"
           + (r.flipPolarity ? ", polarity flipped" : "") + " (match " + String (r.correlation * 100.0, 0) + " %, "
           + String ((int) caps.size()) + " hits)";
}

String DrumReplacerProcessor::learnFocus()
{
    if (captureStore.size() < 2) return "Play at least a few hits first.";
    std::vector<std::vector<float>> caps (captureStore.begin(), captureStore.end());
    const auto r = dre::learnFocus (caps, engine.getSampleRate());
    if (! r.valid) return "Not enough signal to learn from.";
    setParam (state, ids::focusHp, (float) r.hpHz);
    setParam (state, ids::focusLp, (float) r.lpHz);
    return "Focus set to " + String (r.hpHz, 0) + " - " + String (r.lpHz, 0) + " Hz (peak energy at " + String (r.centreHz, 0) + " Hz)";
}

String DrumReplacerProcessor::learnVelocity()
{
    std::vector<float> peaks;
    for (auto it = hitHistory.rbegin(); it != hitHistory.rend() && peaks.size() < 64; ++it)
        if (it->reject == 0 && ! it->midi) peaks.push_back (it->peakDb);
    const auto r = dre::learnVelocity (peaks);
    if (! r.valid) return "Play at least three hits first.";
    setParam (state, ids::velCeiling, (float) r.ceilingDb);
    setParam (state, ids::velRange, (float) r.rangeDb);
    return "Velocity: ceiling " + String (r.ceilingDb, 1) + " dB, range " + String (r.rangeDb, 1) + " dB";
}

AudioProcessorEditor* DrumReplacerProcessor::createEditor() { return new DrumReplacerEditor (*this); }

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DrumReplacerProcessor(); }
