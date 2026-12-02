#pragma once

#include "PluginProcessor.h"
#include "../UI/BrowserPanel.h"
#include "../UI/LayerPanel.h"
#include "../UI/OfflineEditor.h"
#include "../UI/WaveformView.h"
#include "../UI/Widgets.h"

class DetectionPage;
class MixerPage;
class LayersPage;

class DrumReplacerEditor : public juce::AudioProcessorEditor,
                           public juce::DragAndDropContainer,
                           private juce::Timer
{
public:
    explicit DrumReplacerEditor (DrumReplacerProcessor&);
    ~DrumReplacerEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void setStatus (const juce::String& s);

private:
    void timerCallback() override;
    void showPresetMenu();
    void refreshLayers();

    DrumReplacerProcessor& proc;
    ui::LookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 600 };

    juce::Label titleLabel, presetLabel, status;
    juce::TextButton presetBtn { "Presets" }, savePreset { "Save" };
    ui::Choice instrument, input;
    ui::Toggle detectOn, sidechainOn;
    juce::Label scLabel;

    BrowserPanel browser;
    WaveformView waveform;
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
    std::unique_ptr<DetectionPage> detection;
    std::unique_ptr<LayersPage> layersPage;
    std::unique_ptr<MixerPage> mixer;
    std::unique_ptr<OfflineEditor> offline;
    std::unique_ptr<juce::FileChooser> chooser;
    float meterIn = 0, meterOut = 0;
    juce::Rectangle<int> meterArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DrumReplacerEditor)
};
