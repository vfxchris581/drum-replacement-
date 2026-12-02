// Sample browser: user libraries (folders), WAV/TCI file tree, preview,
// multi-select and drag into layer slots.
#pragma once

#include "LookAndFeel.h"

class DrumReplacerProcessor;

class BrowserPanel : public juce::Component, private juce::FileBrowserListener
{
public:
    explicit BrowserPanel (DrumReplacerProcessor& p);
    ~BrowserPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    juce::StringArray getSelectedFiles() const;
    std::function<void (int layer, const juce::StringArray& files)> onLoadToLayer;

private:
    void selectionChanged() override {}
    void fileClicked (const juce::File&, const juce::MouseEvent&) override;
    void fileDoubleClicked (const juce::File&) override;
    void browserRootChanged (const juce::File&) override {}

    void loadLibraries();
    void saveLibraries();
    void setRoot (const juce::File& dir);

    DrumReplacerProcessor& proc;
    std::unique_ptr<juce::PropertiesFile> props;
    juce::StringArray libraries;

    juce::ComboBox library;
    juce::TextButton addLib { "+" }, removeLib { "-" }, preview { "Preview" }, loadTo { "Load to" };
    juce::ToggleButton autoPreview { "Auto preview" };
    juce::ComboBox targetLayer;
    juce::WildcardFileFilter filter { "*.wav;*.wave;*.tci", "*", "Drum samples" };
    juce::TimeSliceThread scanThread { "sample browser scan" };
    juce::DirectoryContentsList contents { &filter, scanThread };
    juce::FileTreeComponent tree { contents };
    std::unique_ptr<juce::FileChooser> chooser;
};
