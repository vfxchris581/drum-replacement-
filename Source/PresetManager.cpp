#include "PresetManager.h"
#include "PluginProcessor.h"
#include "Presets/FactoryPresets.h"

using namespace juce;

PresetManager::PresetManager (DrumReplacerProcessor& p) : proc (p) {}

File PresetManager::getUserPresetFolder()
{
    auto dir = File::getSpecialLocation (File::userDocumentsDirectory).getChildFile ("Drum Replacer").getChildFile ("Presets");
    dir.createDirectory();
    return dir;
}

StringArray PresetManager::getFactoryNames() const
{
    StringArray s;
    for (auto& p : dre::factoryPresets()) s.add (p.name);
    return s;
}

Array<File> PresetManager::getUserPresets() const
{
    auto files = getUserPresetFolder().findChildFiles (File::findFiles, false, String ("*") + extension);
    files.sort();
    return files;
}

void PresetManager::loadFactory (int index)
{
    const auto& all = dre::factoryPresets();
    if (index < 0 || index >= (int) all.size()) return;
    const auto& fp = all[(size_t) index];

    auto& s = proc.state;
    proc.setInstrumentWithoutDefaults ((int) fp.type);
    applyDetectorSettings (s, fp.detector);
    applyMixParams (s, fp.mix);
    setParam (s, ids::midiOutNote, (float) dre::defaultMidiNote (fp.type));
    for (int l = 0; l < dre::kNumLayers; ++l)
    {
        LayerSource src;
        dre::LayerParams lp;
        if (l < (int) fp.layers.size())
        {
            src.synthRecipe = fp.layers[(size_t) l].recipe;
            src.synthVelocities = fp.layers[(size_t) l].velocities;
            src.synthRoundRobins = fp.layers[(size_t) l].roundRobins;
            src.name = "Factory: " + src.synthRecipe;
            lp = fp.layers[(size_t) l].params;
        }
        else if (l > 0) lp.volumeDb = -6.0;
        applyLayerParams (s, l, lp);
        proc.layers.setSource (l, src);
    }
    currentName = fp.name;
}

bool PresetManager::loadFile (const File& f, String& error)
{
    auto xml = XmlDocument::parse (f);
    if (xml == nullptr || ! xml->hasTagName ("DrumReplacerState"))
    {
        error = f.getFileName() + " is not a Drum Replacer preset";
        return false;
    }
    proc.restoreStateTree (ValueTree::fromXml (*xml));
    currentName = f.getFileNameWithoutExtension();
    return true;
}

bool PresetManager::exportTo (const File& f, String& error)
{
    auto tree = proc.createStateTree();
    tree.setProperty ("presetName", f.getFileNameWithoutExtension(), nullptr);
    auto xml = tree.createXml();
    if (xml == nullptr || ! xml->writeTo (f))
    {
        error = "could not write " + f.getFullPathName();
        return false;
    }
    return true;
}

bool PresetManager::saveUser (const String& name, String& error)
{
    const auto clean = File::createLegalFileName (name.trim());
    if (clean.isEmpty()) { error = "please enter a preset name"; return false; }
    const auto f = getUserPresetFolder().getChildFile (clean + extension);
    if (! exportTo (f, error)) return false;
    currentName = clean;
    return true;
}

bool PresetManager::remove (const File& f)
{
    return f.isAChildOf (getUserPresetFolder()) && f.deleteFile();
}
