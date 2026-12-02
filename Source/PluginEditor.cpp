#include "PluginEditor.h"

using namespace juce;

// ---- pages ---------------------------------------------------------------------------------

class DetectionPage : public Component
{
public:
    DetectionPage (DrumReplacerProcessor& p, std::function<void (const String&)> statusFn)
        : threshold (p.state, ids::threshold, "Threshold"), sensitivity (p.state, ids::sensitivity, "Sensitivity"),
          detail (p.state, ids::detail, "Detect Time"), retrigger (p.state, ids::retrigger, "Retrigger"),
          protect (p.state, ids::protect, "Ring Protect"), timing (p.state, ids::timing, "Timing"),
          focusHp (p.state, ids::focusHp, "Focus HP"), focusLp (p.state, ids::focusLp, "Focus LP"),
          emphasis (p.state, ids::emphasis, "Transient"), cymbal (p.state, ids::cymbal, "Cymbal Rej"),
          isolation (p.state, ids::isolation, "Isolation"), adaptive (p.state, ids::adaptive, "Adaptive"),
          velCeiling (p.state, ids::velCeiling, "Vel Ceiling"), velRange (p.state, ids::velRange, "Vel Range"),
          velCurve (p.state, ids::velCurve, "Vel Curve"), midiOut (p.state, ids::midiOutNote, "MIDI Out Note"),
          midiInNote (p.state, ids::midiInNote, "MIDI In Note"),
          midiIn (p.state, ids::midiInEnable, "MIDI In"), killOnStop (p.state, ids::killOnStop, "Stop on transport stop")
    {
        learnFocus.setTooltip ("Analyse recent hits and set the focus band to where this drum's energy is (adaptive filtering)");
        learnVel.setTooltip ("Calibrate velocity ceiling/range from the recent hits");
        learnFocus.onClick = [&p, statusFn] { statusFn (p.learnFocus()); };
        learnVel.onClick = [&p, statusFn] { statusFn (p.learnVelocity()); };
        for (Component* c : std::initializer_list<Component*> { &threshold, &sensitivity, &detail, &retrigger, &protect, &timing, &focusHp,
                                                               &focusLp, &emphasis, &cymbal, &isolation, &adaptive, &velCeiling, &velRange,
                                                               &velCurve, &midiOut, &midiInNote, &midiIn, &killOnStop, &learnFocus, &learnVel })
            addAndMakeVisible (c);
    }
    void paint (Graphics& g) override
    {
        ui::drawSection (g, sDetect, "Detection");
        ui::drawSection (g, sIso, "Bleed suppression / isolation");
        ui::drawSection (g, sVel, "Velocity");
        ui::drawSection (g, sMidi, "MIDI & transport");
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (4);
        auto top = r.removeFromTop (r.getHeight() / 2);
        sDetect = top.removeFromLeft (top.getWidth() / 2 - 3);
        top.removeFromLeft (6);
        sIso = top;
        r.removeFromTop (6);
        sVel = r.removeFromLeft (r.getWidth() / 2 - 3);
        r.removeFromLeft (6);
        sMidi = r;
        auto body = [] (Rectangle<int> s) { return s.reduced (8).withTrimmedTop (16); };
        ui::layoutRow (body (sDetect), { &threshold, &sensitivity, &detail, &retrigger, &protect, &timing });
        auto iso = body (sIso);
        learnFocus.setBounds (iso.removeFromBottom (24).removeFromRight (150));
        ui::layoutRow (iso, { &focusHp, &focusLp, &emphasis, &cymbal, &isolation, &adaptive });
        auto vel = body (sVel);
        learnVel.setBounds (vel.removeFromRight (130).withSizeKeepingCentre (130, 26));
        ui::layoutRow (vel, { &velCeiling, &velRange, &velCurve });
        auto midi = body (sMidi);
        auto toggles = midi.removeFromRight (190);
        midiIn.setBounds (toggles.removeFromTop (toggles.getHeight() / 2).withSizeKeepingCentre (180, 24));
        killOnStop.setBounds (toggles.withSizeKeepingCentre (180, 24));
        ui::layoutRow (midi, { &midiOut, &midiInNote });
    }

private:
    ui::Knob threshold, sensitivity, detail, retrigger, protect, timing, focusHp, focusLp, emphasis, cymbal, isolation, adaptive,
        velCeiling, velRange, velCurve, midiOut, midiInNote;
    ui::Toggle midiIn, killOnStop;
    TextButton learnFocus { "Learn Focus" }, learnVel { "Learn Velocity" };
    Rectangle<int> sDetect, sIso, sVel, sMidi;
};

class LayersPage : public Component
{
public:
    LayersPage (DrumReplacerProcessor& p, BrowserPanel& browser, std::function<void (const String&)> statusFn)
    {
        for (int l = 0; l < dre::kNumLayers; ++l)
        {
            auto* panel = panels.add (new LayerPanel (p, l));
            panel->onStatus = statusFn;
            panel->getBrowserSelection = [&browser] { return browser.getSelectedFiles(); };
            addAndMakeVisible (panel);
        }
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (4);
        const int w = (r.getWidth() - 6 * (panels.size() - 1)) / panels.size();
        for (auto* p : panels) { p->setBounds (r.removeFromLeft (w)); r.removeFromLeft (6); }
    }
    void refresh() { for (auto* p : panels) p->refresh(); }
    LayerPanel* panel (int l) { return panels[l]; }

private:
    OwnedArray<LayerPanel> panels;
};

class MixerPage : public Component
{
public:
    explicit MixerPage (DrumReplacerProcessor& p)
        : original (p.state, ids::original, "Original"), replacement (p.state, ids::replacement, "Replacement"),
          mix (p.state, ids::mix, "Blend"), output (p.state, ids::output, "Output"), width (p.state, ids::width, "Width"),
          pan (p.state, ids::pan, "Pan"), gateHold (p.state, ids::gateHold, "Hold"), gateRelease (p.state, ids::gateRelease, "Release"),
          gateFloor (p.state, ids::gateFloor, "Floor"), gate (p.state, ids::gate, "Gate original between hits")
    {
        mix.slider.setTooltip ("0 = original only, centre = both at full level, 1 = replacement only");
        gate.setTooltip ("Opens the original signal only around detected hits (removes bleed from the blend)");
        for (Component* c : std::initializer_list<Component*> { &original, &replacement, &mix, &output, &width, &pan, &gateHold, &gateRelease, &gateFloor, &gate })
            addAndMakeVisible (c);
    }
    void paint (Graphics& g) override
    {
        ui::drawSection (g, sMix, "Original / replacement mix");
        ui::drawSection (g, sGate, "Original gate");
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (4);
        sMix = r.removeFromLeft (r.getWidth() * 3 / 5);
        r.removeFromLeft (6);
        sGate = r;
        ui::layoutRow (sMix.reduced (10).withTrimmedTop (20).withSizeKeepingCentre (sMix.getWidth() - 20, 120),
                       { &original, &replacement, &mix, &output, &width, &pan });
        auto g = sGate.reduced (10).withTrimmedTop (20);
        gate.setBounds (g.removeFromTop (26));
        ui::layoutRow (g.withSizeKeepingCentre (g.getWidth(), 110), { &gateHold, &gateRelease, &gateFloor });
    }

private:
    ui::Knob original, replacement, mix, output, width, pan, gateHold, gateRelease, gateFloor;
    ui::Toggle gate;
    Rectangle<int> sMix, sGate;
};

// ---- editor ------------------------------------------------------------------------------------

DrumReplacerEditor::DrumReplacerEditor (DrumReplacerProcessor& p)
    : AudioProcessorEditor (&p), proc (p),
      instrument (p.state, ids::instrument), input (p.state, ids::input),
      detectOn (p.state, ids::detect, "Detect"), sidechainOn (p.state, ids::sidechain, "Sidechain"),
      browser (p), waveform (p)
{
    setLookAndFeel (&lnf);
    auto statusFn = [this] (const String& s) { setStatus (s); };

    titleLabel.setText ("DRUM REPLACER", dontSendNotification);
    titleLabel.setFont (FontOptions (19.f, Font::bold));
    titleLabel.setColour (Label::textColourId, ui::colours::accent);
    presetLabel.setFont (FontOptions (14.f));
    presetLabel.setJustificationType (Justification::centred);
    presetLabel.setColour (Label::backgroundColourId, ui::colours::panelLight);
    status.setFont (FontOptions (12.f));
    status.setColour (Label::textColourId, ui::colours::textDim);
    scLabel.setFont (FontOptions (11.f));
    instrument.setTooltip ("Drum type - sets tuned detection defaults");
    input.setTooltip ("Which input channel(s) drive detection");
    sidechainOn.setTooltip ("Use the sidechain input (e.g. the snare mic on a kick instance) to reject bleed");

    presetBtn.onClick = [this] { showPresetMenu(); };
    savePreset.onClick = [this]
    {
        auto* w = new AlertWindow ("Save preset", "Preset name:", MessageBoxIconType::NoIcon);
        w->addTextEditor ("name", proc.presets.getCurrentName());
        w->addButton ("Save", 1, KeyPress (KeyPress::returnKey));
        w->addButton ("Cancel", 0, KeyPress (KeyPress::escapeKey));
        w->enterModalState (true, ModalCallbackFunction::create ([this, w] (int r)
        {
            if (r == 1)
            {
                String err;
                setStatus (proc.presets.saveUser (w->getTextEditorContents ("name"), err) ? "Saved preset " + proc.presets.getCurrentName() : err);
            }
        }), true);
    };

    detection = std::make_unique<DetectionPage> (p, statusFn);
    layersPage = std::make_unique<LayersPage> (p, browser, statusFn);
    mixer = std::make_unique<MixerPage> (p);
    offline = std::make_unique<OfflineEditor> (p);
    offline->onStatus = statusFn;
    const auto tabCol = ui::colours::panel;
    tabs.addTab ("Layers", tabCol, layersPage.get(), false);
    tabs.addTab ("Detection", tabCol, detection.get(), false);
    tabs.addTab ("Mixer", tabCol, mixer.get(), false);
    tabs.addTab ("Offline / Edit", tabCol, offline.get(), false);
    tabs.setTabBarDepth (28);
    tabs.setOutline (0);

    browser.onLoadToLayer = [this] (int l, const StringArray& files)
    {
        if (auto* lp = layersPage->panel (l)) lp->loadFiles (files);
        tabs.setCurrentTabIndex (0);
    };
    proc.layers.onChange = [this] { refreshLayers(); };

    for (Component* c : std::initializer_list<Component*> { &titleLabel, &presetLabel, &presetBtn, &savePreset, &instrument, &input, &detectOn,
                                                           &sidechainOn, &scLabel, &browser, &waveform, &tabs, &status })
        addAndMakeVisible (c);

    presetLabel.setText (proc.presets.getCurrentName(), dontSendNotification);
    setResizable (true, true);
    setResizeLimits (1100, 720, 2200, 1500);
    setSize (1280, 820);
    setStatus ("Ready. Latency " + String (proc.getLatency()) + " samples (" + String (dre::kLookaheadMs, 0) + " ms look-ahead, compensated by the host).");
    startTimerHz (20);
}

DrumReplacerEditor::~DrumReplacerEditor()
{
    proc.layers.onChange = nullptr;
    setLookAndFeel (nullptr);
}

void DrumReplacerEditor::refreshLayers() { layersPage->refresh(); }

void DrumReplacerEditor::setStatus (const String& s) { status.setText (s, dontSendNotification); }

void DrumReplacerEditor::showPresetMenu()
{
    PopupMenu m, factory, user;
    const auto names = proc.presets.getFactoryNames();
    for (int i = 0; i < names.size(); ++i) factory.addItem (100 + i, names[i]);
    const auto files = proc.presets.getUserPresets();
    for (int i = 0; i < files.size(); ++i) user.addItem (1000 + i, files[i].getFileNameWithoutExtension());
    m.addSubMenu ("Factory", factory);
    m.addSubMenu ("User", user, ! files.isEmpty());
    m.addSeparator();
    m.addItem (1, "Import preset...");
    m.addItem (2, "Export preset...");
    m.addItem (3, "Open user preset folder");
    PopupMenu del;
    for (int i = 0; i < files.size(); ++i) del.addItem (5000 + i, files[i].getFileNameWithoutExtension());
    m.addSubMenu ("Delete user preset", del, ! files.isEmpty());

    m.showMenuAsync (PopupMenu::Options().withTargetComponent (presetBtn), [this, files] (int r)
    {
        String err;
        if (r >= 100 && r < 1000) proc.presets.loadFactory (r - 100);
        else if (r >= 1000 && r < 5000) { if (! proc.presets.loadFile (files[r - 1000], err)) setStatus (err); }
        else if (r >= 5000) proc.presets.remove (files[r - 5000]);
        else if (r == 1)
        {
            chooser = std::make_unique<FileChooser> ("Import preset", File::getSpecialLocation (File::userDocumentsDirectory), "*.drpreset");
            chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (f == File()) return;
                String e;
                if (proc.presets.loadFile (f, e))
                {
                    f.copyFileTo (PresetManager::getUserPresetFolder().getChildFile (f.getFileName()));
                    setStatus ("Imported " + f.getFileName());
                }
                else setStatus (e);
            });
        }
        else if (r == 2)
        {
            chooser = std::make_unique<FileChooser> ("Export preset", File::getSpecialLocation (File::userDocumentsDirectory)
                                                                        .getChildFile (proc.presets.getCurrentName() + ".drpreset"), "*.drpreset");
            chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting, [this] (const FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (f == File()) return;
                String e;
                setStatus (proc.presets.exportTo (f.withFileExtension ("drpreset"), e) ? "Exported " + f.getFileName() : e);
            });
        }
        else if (r == 3) PresetManager::getUserPresetFolder().startAsProcess();
    });
}

void DrumReplacerEditor::timerCallback()
{
    presetLabel.setText (proc.presets.getCurrentName(), dontSendNotification);
    scLabel.setText (proc.isSidechainActive() ? "key: connected" : "key: not routed", dontSendNotification);
    scLabel.setColour (Label::textColourId, proc.isSidechainActive() ? ui::colours::good : ui::colours::textDim);
    meterIn = jmax (proc.getMeterIn(), meterIn * 0.85f);
    meterOut = jmax (proc.getMeterOut(), meterOut * 0.85f);
    repaint (meterArea);
}

void DrumReplacerEditor::paint (Graphics& g)
{
    g.fillAll (ui::colours::background);
    // meters
    auto r = meterArea;
    auto drawMeter = [&g] (Rectangle<int> m, float v, const String& label)
    {
        g.setColour (ui::colours::panelLight);
        g.fillRect (m);
        const float db = Decibels::gainToDecibels (v, -60.f);
        const float frac = jlimit (0.f, 1.f, (db + 60.f) / 60.f);
        g.setColour (db > -0.5f ? Colours::red : ui::colours::good);
        g.fillRect (m.withWidth ((int) (m.getWidth() * frac)));
        g.setColour (ui::colours::text);
        g.setFont (FontOptions (10.f));
        g.drawText (label, m.reduced (3, 0), Justification::centredLeft);
    };
    if (! r.isEmpty())
    {
        drawMeter (r.removeFromTop (r.getHeight() / 2 - 1), meterIn, "IN");
        r.removeFromTop (2);
        drawMeter (r, meterOut, "OUT");
    }
}

void DrumReplacerEditor::resized()
{
    auto r = getLocalBounds().reduced (8);
    auto top = r.removeFromTop (30);
    titleLabel.setBounds (top.removeFromLeft (170));
    presetBtn.setBounds (top.removeFromLeft (76));
    top.removeFromLeft (4);
    presetLabel.setBounds (top.removeFromLeft (210));
    top.removeFromLeft (4);
    savePreset.setBounds (top.removeFromLeft (56));
    top.removeFromLeft (16);
    instrument.setBounds (top.removeFromLeft (130));
    top.removeFromLeft (6);
    input.setBounds (top.removeFromLeft (80));
    top.removeFromLeft (6);
    detectOn.setBounds (top.removeFromLeft (70));
    top.removeFromLeft (6);
    sidechainOn.setBounds (top.removeFromLeft (90));
    top.removeFromLeft (4);
    scLabel.setBounds (top.removeFromLeft (100));
    meterArea = top.removeFromRight (180).reduced (0, 2);

    r.removeFromTop (6);
    status.setBounds (r.removeFromBottom (20));
    r.removeFromBottom (4);
    browser.setBounds (r.removeFromLeft (270));
    r.removeFromLeft (8);
    waveform.setBounds (r.removeFromTop (jmax (200, r.getHeight() * 32 / 100)));
    r.removeFromTop (6);
    tabs.setBounds (r);
}
