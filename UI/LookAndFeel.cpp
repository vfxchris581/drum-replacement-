#include "LookAndFeel.h"

using namespace juce;

namespace ui
{

LookAndFeel::LookAndFeel()
{
    using namespace colours;
    setColour (ResizableWindow::backgroundColourId, background);
    setColour (Label::textColourId, text);
    setColour (Slider::textBoxTextColourId, text);
    setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
    setColour (Slider::rotarySliderFillColourId, accent);
    setColour (Slider::rotarySliderOutlineColourId, outline);
    setColour (Slider::thumbColourId, accent);
    setColour (Slider::trackColourId, accent.withAlpha (0.7f));
    setColour (Slider::backgroundColourId, outline);
    setColour (TextButton::buttonColourId, panelLight);
    setColour (TextButton::buttonOnColourId, accent);
    setColour (TextButton::textColourOffId, text);
    setColour (TextButton::textColourOnId, Colours::black);
    setColour (ComboBox::backgroundColourId, panelLight);
    setColour (ComboBox::outlineColourId, outline);
    setColour (ComboBox::textColourId, text);
    setColour (ComboBox::arrowColourId, textDim);
    setColour (PopupMenu::backgroundColourId, panel);
    setColour (PopupMenu::highlightedBackgroundColourId, accent);
    setColour (PopupMenu::highlightedTextColourId, Colours::black);
    setColour (ToggleButton::textColourId, text);
    setColour (ToggleButton::tickColourId, accent);
    setColour (TabbedButtonBar::tabOutlineColourId, outline);
    setColour (TabbedComponent::backgroundColourId, background);
    setColour (TabbedComponent::outlineColourId, outline);
    setColour (ListBox::backgroundColourId, panel);
    setColour (ListBox::textColourId, text);
    setColour (DirectoryContentsDisplayComponent::highlightColourId, accent.withAlpha (0.6f));
    setColour (DirectoryContentsDisplayComponent::textColourId, text);
    setColour (TreeView::backgroundColourId, panel);
    setColour (TextEditor::backgroundColourId, panelLight);
    setColour (TextEditor::textColourId, text);
    setColour (TextEditor::outlineColourId, outline);
    setColour (ScrollBar::thumbColourId, outline.brighter (0.3f));
    setColour (AlertWindow::backgroundColourId, panel);
    setColour (AlertWindow::textColourId, text);
}

void LookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float start, float end, Slider& s)
{
    const auto bounds = Rectangle<int> (x, y, w, h).toFloat().reduced (4.f);
    const float radius = jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float angle = start + pos * (end - start);
    const float lineW = jmax (2.5f, radius * 0.16f);

    Path track;
    track.addCentredArc (centre.x, centre.y, radius - lineW, radius - lineW, 0.f, start, end, true);
    g.setColour (colours::outline);
    g.strokePath (track, PathStrokeType (lineW, PathStrokeType::curved, PathStrokeType::rounded));

    // bipolar parameters fill from the centre
    const bool bipolar = s.getMinimum() < 0 && s.getMaximum() > 0 && std::abs (s.getMinimum() + s.getMaximum()) < 1e-6;
    const float from = bipolar ? (start + end) * 0.5f : start;
    Path fill;
    fill.addCentredArc (centre.x, centre.y, radius - lineW, radius - lineW, 0.f, jmin (from, angle), jmax (from, angle), true);
    g.setColour (s.isEnabled() ? colours::accent : colours::textDim);
    g.strokePath (fill, PathStrokeType (lineW, PathStrokeType::curved, PathStrokeType::rounded));

    const float knobR = radius - lineW * 2.2f;
    g.setColour (colours::panelLight);
    g.fillEllipse (Rectangle<float> (knobR * 2, knobR * 2).withCentre (centre));
    Path p;
    p.addRoundedRectangle (-1.5f, -knobR, 3.f, knobR * 0.55f, 1.5f);
    g.setColour (colours::text);
    g.fillPath (p, AffineTransform::rotation (angle).translated (centre));
}

void LookAndFeel::drawToggleButton (Graphics& g, ToggleButton& b, bool highlighted, bool)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.f);
    const bool on = b.getToggleState();
    g.setColour (on ? colours::accent : (highlighted ? colours::panelLight.brighter (0.1f) : colours::panelLight));
    g.fillRoundedRectangle (r, 4.f);
    g.setColour (colours::outline);
    g.drawRoundedRectangle (r, 4.f, 1.f);
    g.setColour (on ? Colours::black : colours::text);
    g.setFont (FontOptions (12.5f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (4, 0), Justification::centred, 1);
}

void LookAndFeel::drawButtonBackground (Graphics& g, Button& b, const Colour& c, bool highlighted, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    auto col = b.getToggleState() ? colours::accent : c;
    if (down) col = col.brighter (0.2f);
    else if (highlighted) col = col.brighter (0.08f);
    g.setColour (col);
    g.fillRoundedRectangle (r, 4.f);
    g.setColour (colours::outline);
    g.drawRoundedRectangle (r, 4.f, 1.f);
}

Font LookAndFeel::getTextButtonFont (TextButton&, int h) { return Font (FontOptions (jmin (13.5f, h * 0.55f))); }
Font LookAndFeel::getLabelFont (Label& l) { return Font (FontOptions (l.getFont().getHeight() > 0 ? jmin (14.f, l.getFont().getHeight()) : 12.f)); }

Label* LookAndFeel::createSliderTextBox (Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (FontOptions (11.f));
    l->setMinimumHorizontalScale (0.6f); // squeeze long values instead of spilling
    return l;
}

void drawSection (Graphics& g, Rectangle<int> r, const String& title)
{
    g.setColour (colours::panel);
    g.fillRoundedRectangle (r.toFloat(), 6.f);
    g.setColour (colours::outline);
    g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 6.f, 1.f);
    if (title.isNotEmpty())
    {
        g.setColour (colours::textDim);
        g.setFont (FontOptions (11.5f, Font::bold));
        g.drawText (title.toUpperCase(), r.reduced (10, 4).removeFromTop (16), Justification::centredLeft);
    }
}

} // namespace ui
