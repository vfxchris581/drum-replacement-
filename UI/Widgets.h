// Parameter-bound controls.
#pragma once

#include "LookAndFeel.h"

namespace ui
{

using APVTS = juce::AudioProcessorValueTreeState;

class Knob : public juce::Component
{
public:
    Knob (APVTS& s, const juce::String& paramId, const juce::String& title)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 60, 15);
        slider.setColour (juce::Slider::textBoxTextColourId, colours::text);
        label.setText (title, juce::dontSendNotification);
        label.setJustificationType (juce::Justification::centred);
        label.setFont (juce::FontOptions (11.5f));
        label.setColour (juce::Label::textColourId, colours::textDim);
        label.setMinimumHorizontalScale (0.55f);
        addAndMakeVisible (slider);
        addAndMakeVisible (label);
        attachment = std::make_unique<APVTS::SliderAttachment> (s, paramId, slider);
        if (auto* p = s.getParameter (paramId))
        {
            slider.setTooltip (p->getName (64));
            if (p->getLabel().isNotEmpty()) slider.setTextValueSuffix (" " + p->getLabel());
        }
    }
    void resized() override
    {
        auto r = getLocalBounds();
        // use the full column width; keep the knob roughly square (+ value box)
        const int h = juce::jmin (r.getHeight(), r.getWidth() + 30, 120);
        r = r.withSizeKeepingCentre (r.getWidth(), h);
        // value box never wider than the column, so neighbours cannot overlap
        slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, juce::jmax (30, r.getWidth() - 2), 15);
        label.setBounds (r.removeFromTop (14));
        slider.setBounds (r);
    }
    juce::Slider slider;
    juce::Label label;

private:
    std::unique_ptr<APVTS::SliderAttachment> attachment;
};

class Toggle : public juce::ToggleButton
{
public:
    Toggle (APVTS& s, const juce::String& paramId, const juce::String& title) : juce::ToggleButton (title)
    {
        attachment = std::make_unique<APVTS::ButtonAttachment> (s, paramId, *this);
    }

private:
    std::unique_ptr<APVTS::ButtonAttachment> attachment;
};

class Choice : public juce::ComboBox
{
public:
    Choice (APVTS& s, const juce::String& paramId)
    {
        if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (s.getParameter (paramId)))
            addItemList (p->choices, 1);
        attachment = std::make_unique<APVTS::ComboBoxAttachment> (s, paramId, *this);
    }

private:
    std::unique_ptr<APVTS::ComboBoxAttachment> attachment;
};

// Lays out a row of components with equal width.
inline void layoutRow (juce::Rectangle<int> r, std::initializer_list<juce::Component*> comps, int gap = 6)
{
    const int n = (int) comps.size();
    if (n == 0) return;
    const int w = (r.getWidth() - gap * (n - 1)) / n;
    for (auto* c : comps)
    {
        if (c != nullptr) c->setBounds (r.removeFromLeft (w));
        r.removeFromLeft (gap);
    }
}

} // namespace ui
