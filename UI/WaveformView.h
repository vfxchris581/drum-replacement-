// Live hit display: incoming waveform, detection threshold, detected
// transients / trigger points (accepted, rejected with reason, MIDI),
// replacement sample positions and velocity. Zoom with the slider or mouse
// wheel; Freeze stops scrolling so the history can be inspected and scrolled.
#pragma once

#include "LookAndFeel.h"

class DrumReplacerProcessor;

class WaveformView : public juce::Component, private juce::Timer, private juce::ScrollBar::Listener
{
public:
    explicit WaveformView (DrumReplacerProcessor& p);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override;
    int64_t rightFrame() const;

    DrumReplacerProcessor& proc;
    juce::Slider zoom;
    juce::ToggleButton freeze { "Freeze" };
    juce::ScrollBar scroll { false };
    juce::Label legend;
    int64_t frozenRight = 0;
    juce::Rectangle<int> plot;
};
