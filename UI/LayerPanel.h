// One replacement layer: sample slot (drop WAV/TCI files from the browser or the
// OS, or pick a built-in kit), velocity-zone mode, and all per-layer controls.
#pragma once

#include "Widgets.h"

class DrumReplacerProcessor;

class LayerPanel : public juce::Component,
                   public juce::DragAndDropTarget,
                   public juce::FileDragAndDropTarget
{
public:
    LayerPanel (DrumReplacerProcessor& p, int layerIndex);
    ~LayerPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh();                                   // re-read layer info
    void loadFiles (const juce::StringArray& paths);  // replace layer content

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override { dragOver = true; repaint(); }
    void itemDragExit (const SourceDetails&) override { dragOver = false; repaint(); }
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int, int) override;
    void fileDragEnter (const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit (const juce::StringArray&) override { dragOver = false; repaint(); }

    std::function<void (const juce::String&)> onStatus;
    std::function<juce::StringArray()> getBrowserSelection; // files selected in the browser

private:
    void showKitMenu();
    void showMoreMenu();

    DrumReplacerProcessor& proc;
    const int layer;
    bool dragOver = false;

    juce::Label title, summary;
    juce::TextEditor sampleList;
    juce::TextButton loadBtn { "Load..." }, kitBtn { "Kit" }, clearBtn { "Clear" }, moreBtn { "..." }, alignBtn { "Align Phase" };
    juce::ComboBox zoneMode;
    ui::Knob vol, pan, pitch, attack, release, start, length, offset, velResp, velCurve;
    ui::Toggle invert, mute, solo;
    std::unique_ptr<juce::FileChooser> chooser;
};
