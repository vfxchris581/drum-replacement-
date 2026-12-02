#include "OfflineEditor.h"
#include "../Source/PluginProcessor.h"

using namespace juce;

// ---- hit view ---------------------------------------------------------------------------------

class OfflineEditor::HitView : public Component, public FileDragAndDropTarget
{
public:
    explicit HitView (OfflineEditor& o) : ed (o) { setWantsKeyboardFocus (true); }

    double xToSample (float x) const { return ed.viewStart + (double) x / getWidth() * ed.viewLen; }
    float sampleToX (double s) const { return (float) ((s - ed.viewStart) / ed.viewLen * getWidth()); }

    int hitAt (float x) const
    {
        int best = -1;
        float bestD = 6.f;
        for (int i = 0; i < (int) ed.hits.size(); ++i)
        {
            const float d = std::abs (sampleToX ((double) ed.hits[(size_t) i].time) - x);
            if (d < bestD) { bestD = d; best = i; }
        }
        return best;
    }

    // refine a manually placed hit to the nearest transient start (same 10 % rule)
    int64_t refine (int64_t pos) const
    {
        const auto& a = ed.audio;
        if (a.numFrames() == 0) return pos;
        const int64_t w = (int64_t) (a.sampleRate * 0.004);
        const int64_t lo = jmax<int64_t> (0, pos - w), hi = jmin<int64_t> ((int64_t) a.numFrames() - 1, pos + w);
        int64_t pk = pos; float pv = 0;
        for (int64_t i = lo; i <= hi; ++i)
        {
            const float v = std::abs (a.channels[0][(size_t) i]);
            if (v > pv) { pv = v; pk = i; }
        }
        int64_t i = pk;
        while (i > lo && std::abs (a.channels[0][(size_t) (i - 1)]) > pv * 0.1f) --i;
        return i;
    }

    float velocityAt (int64_t pos) const
    {
        const auto& a = ed.audio;
        float pv = 0;
        for (int64_t i = pos; i < jmin<int64_t> ((int64_t) a.numFrames(), pos + (int64_t) (a.sampleRate * 0.005)); ++i)
            pv = jmax (pv, std::abs (a.channels[0][(size_t) i]));
        return dre::HitDetector::mapVelocity (dre::gainToDb (pv), ed.proc.currentEngineParams().detector);
    }

    void mouseDown (const MouseEvent& e) override
    {
        grabKeyboardFocus();
        selected = hitAt (e.position.x);
        dragStartVel = selected >= 0 ? ed.hits[(size_t) selected].velocity : 0.f;
        if (e.mods.isPopupMenu() && selected >= 0)
        {
            PopupMenu m;
            const bool rej = ed.hits[(size_t) selected].rejected;
            m.addItem (1, rej ? "Accept hit" : "Reject hit (keep marker)");
            m.addItem (2, "Delete hit");
            const int idx = selected;
            m.showMenuAsync (PopupMenu::Options(), [this, idx] (int r)
            {
                if (idx >= (int) ed.hits.size()) return;
                if (r == 1) ed.hits[(size_t) idx].rejected = ! ed.hits[(size_t) idx].rejected;
                if (r == 2) { ed.hits.erase (ed.hits.begin() + idx); selected = -1; }
                repaint();
            });
        }
        repaint();
    }

    void mouseDrag (const MouseEvent& e) override
    {
        if (selected < 0 || e.mods.isPopupMenu()) return;
        auto& h = ed.hits[(size_t) selected];
        if (e.mods.isShiftDown())
            h.velocity = jlimit (0.01f, 1.f, dragStartVel - (float) e.getDistanceFromDragStartY() / (float) getHeight());
        else
            h.time = jlimit<int64_t> (0, (int64_t) ed.audio.numFrames() - 1, (int64_t) std::llround (xToSample (e.position.x)));
        repaint();
    }

    void mouseUp (const MouseEvent&) override
    {
        std::sort (ed.hits.begin(), ed.hits.end(), [] (auto& a, auto& b) { return a.time < b.time; });
    }

    void mouseDoubleClick (const MouseEvent& e) override
    {
        if (ed.audio.numFrames() == 0 || hitAt (e.position.x) >= 0) return;
        dre::EditableHit h;
        h.time = refine ((int64_t) std::llround (xToSample (e.position.x)));
        h.velocity = velocityAt (h.time);
        ed.hits.push_back (h);
        std::sort (ed.hits.begin(), ed.hits.end(), [] (auto& a, auto& b) { return a.time < b.time; });
        selected = hitAt (sampleToX ((double) h.time));
        repaint();
    }

    bool keyPressed (const KeyPress& k) override
    {
        if ((k == KeyPress::deleteKey || k == KeyPress::backspaceKey) && selected >= 0 && selected < (int) ed.hits.size())
        {
            ed.hits.erase (ed.hits.begin() + selected);
            selected = -1;
            repaint();
            return true;
        }
        return false;
    }

    void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
    {
        if (ed.audio.numFrames() == 0) return;
        const double anchor = xToSample (e.position.x);
        const double factor = w.deltaY > 0 ? 0.8 : 1.25;
        const double total = (double) ed.audio.numFrames();
        ed.viewLen = jlimit (ed.audio.sampleRate * 0.01, total, ed.viewLen * factor);
        ed.viewStart = jlimit (0.0, jmax (0.0, total - ed.viewLen), anchor - (anchor - ed.viewStart) * factor);
        ed.updateScroll();
        repaint();
    }

    bool isInterestedInFileDrag (const StringArray& f) override { return f.size() == 1 && File (f[0]).hasFileExtension ("wav;aif;aiff;flac"); }
    void filesDropped (const StringArray& f, int, int) override { ed.loadAudioFile (File (f[0])); }

    void paint (Graphics& g) override
    {
        g.fillAll (Colour (0xff101215));
        const auto& a = ed.audio;
        const float mid = getHeight() * 0.5f, half = getHeight() * 0.5f - 6.f;
        if (a.numFrames() == 0)
        {
            g.setColour (ui::colours::textDim);
            g.drawText ("Open or drop a drum recording (WAV/AIFF/FLAC) to detect, edit and export hits", getLocalBounds(), Justification::centred);
            return;
        }
        // waveform
        g.setColour (ui::colours::accent2.withAlpha (0.85f));
        const double spp = ed.viewLen / getWidth();
        for (int x = 0; x < getWidth(); ++x)
        {
            const double s0 = ed.viewStart + x * spp, s1 = s0 + spp;
            float mn = 0, mx = 0;
            if (spp > 512)
            {
                for (size_t k = (size_t) (s0 / 256); k < jmin (ed.overviewMin.size(), (size_t) (s1 / 256) + 1); ++k)
                { mn = jmin (mn, ed.overviewMin[k]); mx = jmax (mx, ed.overviewMax[k]); }
            }
            else
                for (int64_t k = (int64_t) s0; k <= (int64_t) s1 && k < (int64_t) a.numFrames(); ++k)
                { const float v = a.channels[0][(size_t) k]; mn = jmin (mn, v); mx = jmax (mx, v); }
            g.fillRect ((float) x, mid - mx * half, 1.f, jmax (1.f, (mx - mn) * half));
        }
        // hits
        g.setFont (FontOptions (10.5f));
        for (int i = 0; i < (int) ed.hits.size(); ++i)
        {
            const auto& h = ed.hits[(size_t) i];
            const float x = sampleToX ((double) h.time);
            if (x < -10 || x > getWidth() + 10) continue;
            const Colour c = h.rejected ? ui::colours::reject : ui::colours::accent;
            g.setColour (c.withAlpha (i == selected ? 0.9f : 0.45f));
            g.drawVerticalLine ((int) x, 0.f, (float) getHeight());
            const float top = getHeight() - h.velocity * (getHeight() - 14.f);
            g.setColour (i == selected ? Colours::white : c);
            g.fillRect (x - 2.f, top, 4.f, (float) getHeight() - top);
            if (spp < a.sampleRate * 0.002)
                g.drawText (String (roundToInt (h.velocity * 127)), Rectangle<float> (x + 4, top - 2, 34, 12), Justification::centredLeft);
        }
        g.setColour (ui::colours::outline);
        g.drawRect (getLocalBounds());
    }

    OfflineEditor& ed;
    int selected = -1;
    float dragStartVel = 0;
};

// ---- editor ------------------------------------------------------------------------------------

OfflineEditor::OfflineEditor (DrumReplacerProcessor& p) : proc (p)
{
    view = std::make_unique<HitView> (*this);
    info.setFont (FontOptions (11.5f));
    info.setColour (Label::textColourId, ui::colours::textDim);
    info.setText ("Click a hit to select, drag to move, Shift+drag to change velocity, double-click to add, "
                  "Delete/right-click to remove or reject. Mouse wheel zooms.", dontSendNotification);
    zoom.setSliderStyle (Slider::LinearHorizontal);
    zoom.setTextBoxStyle (Slider::NoTextBox, false, 0, 0);
    zoom.setRange (0.0, 1.0);
    zoom.setValue (1.0, dontSendNotification);
    zoom.onValueChange = [this]
    {
        if (audio.numFrames() == 0) return;
        const double total = (double) audio.numFrames();
        const double centre = viewStart + viewLen * 0.5;
        viewLen = jlimit (audio.sampleRate * 0.01, total, total * std::pow (zoom.getValue(), 3.0));
        viewStart = jlimit (0.0, jmax (0.0, total - viewLen), centre - viewLen * 0.5);
        updateScroll();
        view->repaint();
    };
    scroll.setAutoHide (false);
    scroll.addListener (this);

    openBtn.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> ("Open drum recording", audioFile, "*.wav;*.aif;*.aiff;*.flac");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                              [this] (const FileChooser& fc) { if (fc.getResult() != File()) loadAudioFile (fc.getResult()); });
    };
    detectBtn.onClick = [this] { detect(); };
    playBtn.onClick = [this] { render (true); };
    exportBtn.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> ("Export replaced audio", audioFile.getSiblingFile (audioFile.getFileNameWithoutExtension() + "_replaced.wav"), "*.wav");
        chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting,
                              [this] (const FileChooser& fc) { if (fc.getResult() != File()) render (false, fc.getResult().withFileExtension ("wav")); });
    };
    midiBtn.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> ("Export hits as MIDI", audioFile.getSiblingFile (audioFile.getFileNameWithoutExtension() + "_hits.mid"), "*.mid");
        chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting,
                              [this] (const FileChooser& fc) { if (fc.getResult() != File()) exportMidi (fc.getResult().withFileExtension ("mid")); });
    };
    clearBtn.onClick = [this] { hits.clear(); view->repaint(); };

    for (Component* c : std::initializer_list<Component*> { &openBtn, &detectBtn, &playBtn, &exportBtn, &midiBtn, &clearBtn, &info, &zoom, &scroll, view.get() })
        addAndMakeVisible (c);
    startTimerHz (10);
}

OfflineEditor::~OfflineEditor()
{
    alive->store (false);
    // background jobs hold `alive` and never touch this object once it is false
    while (busy.load()) Thread::sleep (5);
}

void OfflineEditor::status (const String& s) { if (onStatus) onStatus (s); }

bool OfflineEditor::loadAudioFile (const File& f)
{
    AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> reader (fm.createReaderFor (f));
    if (reader == nullptr) { status ("Cannot open " + f.getFileName()); return false; }
    const int ch = (int) jmin<unsigned int> (2, reader->numChannels);
    const auto len = (int) jmin<int64> (reader->lengthInSamples, (int64) std::numeric_limits<int>::max() / 4);
    AudioBuffer<float> buf (ch, len);
    reader->read (&buf, 0, len, 0, true, ch > 1);

    audio = {};
    audio.sampleRate = reader->sampleRate;
    for (int c = 0; c < ch; ++c) audio.channels.emplace_back (buf.getReadPointer (c), buf.getReadPointer (c) + len);

    const size_t blocks = (size_t) len / 256 + 1;
    overviewMin.assign (blocks, 0.f);
    overviewMax.assign (blocks, 0.f);
    for (int i = 0; i < len; ++i)
    {
        const float v = audio.channels[0][(size_t) i];
        auto& mn = overviewMin[(size_t) i / 256]; auto& mx = overviewMax[(size_t) i / 256];
        mn = jmin (mn, v); mx = jmax (mx, v);
    }
    audioFile = f;
    hits.clear();
    viewStart = 0;
    viewLen = (double) len;
    zoom.setValue (1.0, dontSendNotification);
    updateScroll();
    view->repaint();
    status ("Loaded " + f.getFileName() + " (" + String (len / audio.sampleRate, 2) + " s, " + String (audio.sampleRate, 0) + " Hz). Press Detect Hits.");
    return true;
}

void OfflineEditor::detect()
{
    if (audio.numFrames() == 0 || busy.exchange (true)) return;
    auto params = proc.currentEngineParams();
    auto a = alive;
    auto data = std::make_shared<dre::AudioData> (audio);
    Thread::launch ([this, params, a, data]
    {
        auto result = dre::detectOffline (*data, params);
        MessageManager::callAsync ([this, a, result]
        {
            if (! a->load()) return;
            hits = result;
            int acc = 0;
            for (auto& h : hits) acc += ! h.rejected;
            status ("Detected " + String (acc) + " hits (" + String ((int) hits.size() - acc) + " rejected shown in red - right-click to accept).");
            view->repaint();
        });
        busy.store (false);
    });
}

void OfflineEditor::render (bool thenPlay, const File& exportTo)
{
    if (audio.numFrames() == 0) { status ("Open a recording first."); return; }
    if (busy.exchange (true)) return;
    std::array<std::shared_ptr<const dre::LayerContent>, dre::kNumLayers> layers;
    for (int l = 0; l < dre::kNumLayers; ++l) layers[(size_t) l] = proc.layers.getContent (l);
    auto params = proc.currentEngineParams();
    auto a = alive;
    auto data = std::make_shared<dre::AudioData> (audio);
    auto h = hits;
    status ("Rendering...");
    Thread::launch ([this, params, a, data, h, layers, thenPlay, exportTo]
    {
        auto out = dre::renderOffline (*data, h, params, layers, [this, a] (double p) { progress.store ((float) p); return a->load(); });
        MessageManager::callAsync ([this, a, out, thenPlay, exportTo]
        {
            if (! a->load()) return;
            if (thenPlay)
            {
                auto s = std::make_shared<dre::SampleBuffer>();
                s->left = out.channels[0];
                if (out.numChannels() > 1) s->right = out.channels[1];
                s->sampleRate = out.sampleRate;
                proc.previewSample (s);
                status ("Playing rendered result (" + String (out.numFrames() / out.sampleRate, 1) + " s).");
            }
            if (exportTo != File())
            {
                const auto bytes = dre::writeWav (out, 24);
                exportTo.deleteFile();
                FileOutputStream os (exportTo);
                const bool ok = os.openedOk() && os.write (bytes.data(), bytes.size());
                status (ok ? "Exported " + exportTo.getFullPathName() : "Could not write " + exportTo.getFullPathName());
            }
        });
        busy.store (false);
    });
}

void OfflineEditor::exportMidi (const File& f)
{
    MidiMessageSequence seq;
    const int note = (int) proc.state.getRawParameterValue (ids::midiOutNote)->load();
    const double ticksPerSecond = 960.0 * 2.0; // 960 PPQ at 120 BPM
    for (auto& h : hits)
    {
        if (h.rejected) continue;
        const double t = (double) h.time / audio.sampleRate * ticksPerSecond;
        seq.addEvent (MidiMessage::noteOn (10, note, (uint8) jlimit (1, 127, roundToInt (h.velocity * 127))), t);
        seq.addEvent (MidiMessage::noteOff (10, note), t + 0.05 * ticksPerSecond);
    }
    seq.updateMatchedPairs();
    MidiFile mf;
    mf.setTicksPerQuarterNote (960);
    MidiMessageSequence tempo;
    tempo.addEvent (MidiMessage::tempoMetaEvent (500000), 0);
    mf.addTrack (tempo);
    mf.addTrack (seq);
    f.deleteFile();
    FileOutputStream os (f);
    status (os.openedOk() && mf.writeTo (os) ? "Exported MIDI (120 BPM grid, note " + String (note) + ") to " + f.getFileName()
                                             : "Could not write " + f.getFullPathName());
}

void OfflineEditor::updateScroll()
{
    scroll.setRangeLimits (0.0, jmax (1.0, (double) audio.numFrames()), dontSendNotification);
    scroll.setCurrentRange (viewStart, viewLen, dontSendNotification);
}

void OfflineEditor::scrollBarMoved (ScrollBar*, double start)
{
    viewStart = start;
    view->repaint();
}

void OfflineEditor::timerCallback()
{
    const bool b = busy.load();
    for (auto* btn : { &detectBtn, &playBtn, &exportBtn }) btn->setEnabled (! b && audio.numFrames() > 0);
    midiBtn.setEnabled (! hits.empty());
    clearBtn.setEnabled (! hits.empty());
}

void OfflineEditor::paint (Graphics& g) { ui::drawSection (g, getLocalBounds(), {}); }

void OfflineEditor::resized()
{
    auto r = getLocalBounds().reduced (8);
    auto top = r.removeFromTop (26);
    for (auto* b : { &openBtn, &detectBtn, &playBtn, &exportBtn, &midiBtn, &clearBtn })
    {
        b->setBounds (top.removeFromLeft (112));
        top.removeFromLeft (6);
    }
    zoom.setBounds (top.removeFromRight (160));
    r.removeFromTop (4);
    info.setBounds (r.removeFromBottom (18));
    scroll.setBounds (r.removeFromBottom (12));
    r.removeFromBottom (2);
    view->setBounds (r);
}
