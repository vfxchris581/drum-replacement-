#include "WaveformView.h"
#include "../Source/PluginProcessor.h"

using namespace juce;

WaveformView::WaveformView (DrumReplacerProcessor& p) : proc (p)
{
    zoom.setSliderStyle (Slider::LinearHorizontal);
    zoom.setRange (0.25, 30.0, 0.01);
    zoom.setSkewFactorFromMidPoint (3.0);
    zoom.setValue (4.0, dontSendNotification);
    zoom.setTextValueSuffix (" s");
    zoom.setTextBoxStyle (Slider::TextBoxRight, false, 56, 18);
    zoom.setTooltip ("Visible time span (mouse wheel over the display also zooms)");
    addAndMakeVisible (zoom);

    freeze.setTooltip ("Stop scrolling to inspect and scroll through recent hits");
    freeze.onClick = [this]
    {
        frozenRight = proc.getDisplayWritePos();
        repaint();
    };
    addAndMakeVisible (freeze);

    scroll.setAutoHide (false);
    scroll.addListener (this);
    addAndMakeVisible (scroll);

    legend.setFont (FontOptions (11.f));
    legend.setColour (Label::textColourId, ui::colours::textDim);
    legend.setText ("orange = trigger (height = velocity)   red = rejected (C cymbal, B bleed, I isolation, A adaptive)   green = MIDI   dashed = threshold",
                    dontSendNotification);
    addAndMakeVisible (legend);
    startTimerHz (30);
}

void WaveformView::resized()
{
    auto r = getLocalBounds().reduced (6);
    auto bar = r.removeFromBottom (22);
    freeze.setBounds (bar.removeFromLeft (70));
    bar.removeFromLeft (6);
    zoom.setBounds (bar.removeFromRight (220));
    legend.setBounds (bar);
    scroll.setBounds (r.removeFromBottom (10));
    r.removeFromBottom (2);
    plot = r;
}

void WaveformView::mouseWheelMove (const MouseEvent&, const MouseWheelDetails& w)
{
    zoom.setValue (zoom.getValue() * (w.deltaY > 0 ? 0.85 : 1.0 / 0.85));
}

void WaveformView::scrollBarMoved (ScrollBar*, double newRangeStart)
{
    if (! freeze.getToggleState())
    {
        freeze.setToggleState (true, dontSendNotification); // scrolling freezes the view
    }
    frozenRight = (int64_t) (newRangeStart + scroll.getCurrentRangeSize());
    repaint (plot);
}

int64_t WaveformView::rightFrame() const
{
    return freeze.getToggleState() ? frozenRight : proc.getDisplayWritePos();
}

void WaveformView::timerCallback()
{
    const int64_t written = proc.getDisplayWritePos();
    const int64_t capacity = (int64_t) proc.getDisplayHistory().size();
    const double fs = jmax (1.0, proc.getEngineSampleRate());
    const double visible = zoom.getValue() * fs / dre::kDisplayDecimation;
    const int64_t oldest = jmax<int64_t> (0, written - capacity);

    scroll.setRangeLimits (Range<double> ((double) oldest, (double) jmax<int64_t> (written, oldest + 1)), dontSendNotification);
    if (freeze.getToggleState())
    {
        // the scrollbar drives the frozen view
        frozenRight = jlimit<int64_t> (oldest + 1, written, frozenRight);
        scroll.setCurrentRange ((double) frozenRight - visible, visible, dontSendNotification);
    }
    else
        scroll.setCurrentRange ((double) written - visible, visible, dontSendNotification);
    repaint (plot);
}

void WaveformView::paint (Graphics& g)
{
    g.setColour (ui::colours::panel);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.f);
    g.setColour (Colour (0xff101215));
    g.fillRect (plot);

    const auto& hist = proc.getDisplayHistory();
    const int64_t cap = (int64_t) hist.size();
    const int64_t written = proc.getDisplayWritePos();
    const double fs = jmax (1.0, proc.getEngineSampleRate());
    const double framesVisible = zoom.getValue() * fs / dre::kDisplayDecimation;
    const int64_t right = rightFrame();
    const double left = (double) right - framesVisible;
    const float midY = (float) plot.getCentreY();
    const float halfH = plot.getHeight() * 0.5f - 4.f;
    const int w = plot.getWidth();

    auto frameToX = [&] (double frame) { return (float) plot.getX() + (float) ((frame - left) / framesVisible * w); };

    // grid: 1 s / 100 ms ticks
    g.setColour (ui::colours::outline.withAlpha (0.5f));
    const double framesPerSec = fs / dre::kDisplayDecimation;
    const double tick = framesVisible > framesPerSec * 6 ? framesPerSec : framesPerSec * 0.1 * (framesVisible > framesPerSec * 1.5 ? 5 : 1);
    for (double f = std::ceil (left / tick) * tick; f < right; f += tick)
        g.drawVerticalLine ((int) frameToX (f), (float) plot.getY(), (float) plot.getBottom());
    g.drawHorizontalLine ((int) midY, (float) plot.getX(), (float) plot.getRight());

    // waveform (min/max per pixel)
    Path wave, thr;
    bool thrStarted = false;
    g.setColour (ui::colours::accent2.withAlpha (0.85f));
    for (int x = 0; x < w; ++x)
    {
        const int64_t f0 = (int64_t) std::floor (left + framesVisible * x / w);
        const int64_t f1 = jmax (f0 + 1, (int64_t) std::floor (left + framesVisible * (x + 1) / w));
        float mn = 0, mx = 0, thrDb = -160;
        bool any = false;
        for (int64_t f = f0; f < f1; ++f)
        {
            if (f < 0 || f >= written || f < written - cap) continue;
            const auto& fr = hist[(size_t) (f % cap)];
            if (! any) { mn = fr.minV; mx = fr.maxV; any = true; }
            mn = jmin (mn, fr.minV); mx = jmax (mx, fr.maxV);
            thrDb = jmax (thrDb, fr.thrDb);
        }
        if (! any) continue;
        const float y0 = midY - jlimit (-1.f, 1.f, mx) * halfH, y1 = midY - jlimit (-1.f, 1.f, mn) * halfH;
        g.fillRect ((float) (plot.getX() + x), y0, 1.f, jmax (1.f, y1 - y0));
        const float t = jlimit (0.f, 1.f, Decibels::decibelsToGain (thrDb));
        const float ty = midY - t * halfH;
        if (! thrStarted) { thr.startNewSubPath ((float) (plot.getX() + x), ty); thrStarted = true; }
        else thr.lineTo ((float) (plot.getX() + x), ty);
    }
    if (thrStarted)
    {
        Path dashed;
        const float dashes[] = { 4.f, 4.f };
        PathStrokeType (1.f).createDashedStroke (dashed, thr, dashes, 2);
        g.setColour (ui::colours::accent.withAlpha (0.6f));
        g.fillPath (dashed);
    }

    // hits
    const int64_t base = proc.getFrameBase();
    const float offsetMs = proc.state.getRawParameterValue (ids::layer (0, "offset"))->load();
    g.setFont (FontOptions (10.5f));
    for (const auto& h : proc.getHitHistory())
    {
        const double frame = (double) base + (double) h.time / dre::kDisplayDecimation;
        if (frame < left - 2 || frame > right + 2) continue;
        const float x = frameToX (frame);
        if (h.reject != 0)
        {
            g.setColour (ui::colours::reject);
            g.drawVerticalLine ((int) x, (float) plot.getY() + 4, (float) plot.getBottom() - 4);
            const char* why = h.reject == 1 ? "C" : h.reject == 2 ? "B" : h.reject == 3 ? "I" : "A";
            g.drawText (why, Rectangle<float> (x - 6, (float) plot.getY() + 2, 12, 12), Justification::centred);
            continue;
        }
        const Colour c = h.midi ? ui::colours::good : ui::colours::accent;
        const float top = (float) plot.getBottom() - h.velocity * (plot.getHeight() - 16.f);
        g.setColour (c.withAlpha (0.25f));
        g.drawVerticalLine ((int) x, (float) plot.getY(), (float) plot.getBottom());
        g.setColour (c);
        g.fillRect (x - 1.f, top, 3.f, (float) plot.getBottom() - top);
        // replacement position (layer 1 timing offset)
        const float rx = frameToX (frame + offsetMs * 0.001 * fs / dre::kDisplayDecimation);
        Path tri;
        tri.addTriangle (rx - 4, (float) plot.getBottom(), rx + 4, (float) plot.getBottom(), rx, (float) plot.getBottom() - 7);
        g.fillPath (tri);
        if (framesVisible < framesPerSec * 8)
            g.drawText (String (roundToInt (h.velocity * 127)), Rectangle<float> (x + 3, top - 1, 30, 12), Justification::centredLeft);
    }

    if (written == 0)
    {
        g.setColour (ui::colours::textDim);
        g.drawText ("Waiting for audio... play your drum track (or use the Offline tab)", plot, Justification::centred);
    }
    g.setColour (ui::colours::outline);
    g.drawRect (plot);
}
