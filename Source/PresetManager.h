// Factory + user presets. A preset is the complete plugin state (parameters,
// layer sample sources) stored as XML in a .drpreset file.
#pragma once

#include "JuceIncludes.h"

class DrumReplacerProcessor;

class PresetManager
{
public:
    explicit PresetManager (DrumReplacerProcessor& p);

    static juce::File getUserPresetFolder();
    static constexpr const char* extension = ".drpreset";

    juce::StringArray getFactoryNames() const;
    juce::Array<juce::File> getUserPresets() const;

    void loadFactory (int index);
    bool loadFile (const juce::File& f, juce::String& error);
    bool saveUser (const juce::String& name, juce::String& error);
    bool exportTo (const juce::File& f, juce::String& error);
    bool remove (const juce::File& f);

    juce::String getCurrentName() const { return currentName; }
    void setCurrentName (const juce::String& n) { currentName = n; }

private:
    DrumReplacerProcessor& proc;
    juce::String currentName { "Init" };
};
