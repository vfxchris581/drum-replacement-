// Offline / edit page: load a drum recording, detect hits with the current
// settings, correct them by hand (add, delete, move, change velocity,
// accept/reject), audition and export the replaced audio or the hits as MIDI.
#pragma once

#include "LookAndFeel.h"
#include "SampleEngine/Offline.h"

class DrumReplacerProcessor;

class OfflineEditor : public juce::Component, private juce::ScrollBar::Listener, private juce::Timer
{
public:
    explicit OfflineEditor (DrumReplacerProcessor& p);
    ~OfflineEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

    bool loadAudioFile (const juce::File& f); // also used by tests / drag & drop
    std::function<void (const juce::String&)> onStatus;

private:
    class HitView;
    void detect();
    void render (bool thenPlay, const juce::File& exportTo = {});
    void exportMidi (const juce::File& f);
    void scrollBarMoved (juce::ScrollBar*, double) override;
    void timerCallback() override;
    void status (const juce::String& s);
    void updateScroll();

    DrumReplacerProcessor& proc;
    dre::AudioData audio;
    std::vector<float> overviewMin, overviewMax; // per 256 samples
    std::vector<dre::EditableHit> hits;
    juce::File audioFile;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    std::atomic<bool> busy { false };
    std::atomic<float> progress { 0.f };

    juce::TextButton openBtn { "Open Audio..." }, detectBtn { "Detect Hits" }, playBtn { "Play Result" },
        exportBtn { "Export Audio..." }, midiBtn { "Export MIDI..." }, clearBtn { "Clear Hits" };
    juce::Label info;
    juce::Slider zoom;
    juce::ScrollBar scroll { false };
    std::unique_ptr<HitView> view;
    std::unique_ptr<juce::FileChooser> chooser;
    double viewStart = 0, viewLen = 1; // samples

    friend class HitView;
};
