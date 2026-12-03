#pragma once

#include "../Source/JuceIncludes.h"

namespace ui
{
namespace colours
{
const juce::Colour background { 0xff15171b };
const juce::Colour panel { 0xff1e2127 };
const juce::Colour panelLight { 0xff272b33 };
const juce::Colour outline { 0xff343944 };
const juce::Colour text { 0xffdfe3ea };
const juce::Colour textDim { 0xff8b93a1 };
const juce::Colour accent { 0xffff8a2a };   // trigger orange
const juce::Colour accent2 { 0xff38c6f4 };  // waveform cyan
const juce::Colour reject { 0xff8a4b4b };
const juce::Colour good { 0xff5bd37a };
} // namespace colours

class LookAndFeel : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    juce::Font getTextButtonFont (juce::TextButton&, int h) override;
    juce::Font getLabelFont (juce::Label&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
};

// Titled panel background.
void drawSection (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& title);

} // namespace ui
