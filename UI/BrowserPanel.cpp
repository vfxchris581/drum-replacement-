#include "BrowserPanel.h"
#include "../Source/PluginProcessor.h"

using namespace juce;

BrowserPanel::BrowserPanel (DrumReplacerProcessor& p) : proc (p)
{
    PropertiesFile::Options o;
    o.applicationName = "Drum Replacer";
    o.filenameSuffix = ".settings";
    o.osxLibrarySubFolder = "Application Support";
    o.folderName = "Drum Replacer";
    props = std::make_unique<PropertiesFile> (o);

    scanThread.startThread (Thread::Priority::low);
    tree.addListener (this);
    tree.setDragAndDropDescription ("browserFiles");
    tree.setMultiSelectEnabled (true);
    tree.setColour (FileTreeComponent::backgroundColourId, ui::colours::background);
    tree.setColour (FileTreeComponent::linesColourId, ui::colours::outline);

    library.setTextWhenNoChoicesAvailable ("Add a sample folder with +");
    library.onChange = [this]
    {
        const int i = library.getSelectedItemIndex();
        if (i >= 0 && i < libraries.size()) setRoot (File (libraries[i]));
    };
    addLib.setTooltip ("Add a folder as a sample library");
    removeLib.setTooltip ("Remove the selected library from the list (files are not touched)");
    addLib.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> ("Add sample library folder", File::getSpecialLocation (File::userMusicDirectory));
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories, [this] (const FileChooser& fc)
        {
            const auto d = fc.getResult();
            if (! d.isDirectory()) return;
            libraries.addIfNotAlreadyThere (d.getFullPathName());
            saveLibraries();
            loadLibraries();
            library.setSelectedItemIndex (libraries.indexOf (d.getFullPathName()));
        });
    };
    removeLib.onClick = [this]
    {
        const int i = library.getSelectedItemIndex();
        if (i < 0) return;
        libraries.remove (i);
        saveLibraries();
        loadLibraries();
    };

    autoPreview.setToggleState (props->getBoolValue ("autoPreview", true), dontSendNotification);
    autoPreview.onClick = [this] { props->setValue ("autoPreview", autoPreview.getToggleState()); };
    preview.onClick = [this]
    {
        const auto f = tree.getSelectedFile();
        if (f.existsAsFile()) proc.previewFile (f);
    };

    for (int l = 0; l < dre::kNumLayers; ++l) targetLayer.addItem ("Layer " + String (l + 1), l + 1);
    targetLayer.setSelectedId (1, dontSendNotification);
    loadTo.setTooltip ("Load the selected files (multi-select with Shift/Cmd) into the chosen layer. You can also drag them onto a layer.");
    loadTo.onClick = [this]
    {
        const auto files = getSelectedFiles();
        if (! files.isEmpty() && onLoadToLayer) onLoadToLayer (targetLayer.getSelectedId() - 1, files);
    };

    for (Component* c : std::initializer_list<Component*> { &library, &addLib, &removeLib, &tree, &preview, &autoPreview, &loadTo, &targetLayer })
        addAndMakeVisible (c);
    loadLibraries();
}

BrowserPanel::~BrowserPanel()
{
    tree.removeListener (this);
    scanThread.stopThread (2000);
}

void BrowserPanel::loadLibraries()
{
    libraries.clear();
    libraries.addTokens (props->getValue ("libraries"), "\n", {});
    libraries.removeEmptyStrings();
    if (libraries.isEmpty())
    {
        // sensible first-run default
        libraries.add (File::getSpecialLocation (File::userMusicDirectory).getFullPathName());
        libraries.add (File::getSpecialLocation (File::userDocumentsDirectory).getFullPathName());
    }
    const auto previous = props->getValue ("lastLibrary");
    library.clear (dontSendNotification);
    for (int i = 0; i < libraries.size(); ++i) library.addItem (File (libraries[i]).getFileName() + "   (" + libraries[i] + ")", i + 1);
    const int idx = jmax (0, libraries.indexOf (previous));
    if (! libraries.isEmpty()) { library.setSelectedItemIndex (idx, dontSendNotification); setRoot (File (libraries[idx])); }
}

void BrowserPanel::saveLibraries()
{
    props->setValue ("libraries", libraries.joinIntoString ("\n"));
    props->saveIfNeeded();
}

void BrowserPanel::setRoot (const File& dir)
{
    contents.setDirectory (dir, true, true);
    props->setValue ("lastLibrary", dir.getFullPathName());
    props->saveIfNeeded();
}

StringArray BrowserPanel::getSelectedFiles() const
{
    StringArray s;
    for (int i = 0; i < tree.getNumSelectedFiles(); ++i)
    {
        const auto f = tree.getSelectedFile (i);
        if (f.existsAsFile() || f.isDirectory()) s.add (f.getFullPathName());
    }
    return s;
}

void BrowserPanel::fileClicked (const File& f, const MouseEvent&)
{
    if (autoPreview.getToggleState() && f.existsAsFile()) proc.previewFile (f);
}

void BrowserPanel::fileDoubleClicked (const File& f)
{
    if (f.existsAsFile() && onLoadToLayer) onLoadToLayer (targetLayer.getSelectedId() - 1, StringArray (f.getFullPathName()));
}

void BrowserPanel::paint (Graphics& g) { ui::drawSection (g, getLocalBounds(), "Sample browser"); }

void BrowserPanel::resized()
{
    auto r = getLocalBounds().reduced (8);
    r.removeFromTop (18);
    auto row = r.removeFromTop (24);
    removeLib.setBounds (row.removeFromRight (24));
    row.removeFromRight (3);
    addLib.setBounds (row.removeFromRight (24));
    row.removeFromRight (4);
    library.setBounds (row);
    r.removeFromTop (6);
    auto bottom = r.removeFromBottom (24);
    loadTo.setBounds (bottom.removeFromLeft (64));
    bottom.removeFromLeft (4);
    targetLayer.setBounds (bottom);
    r.removeFromBottom (4);
    auto prev = r.removeFromBottom (24);
    preview.setBounds (prev.removeFromLeft (70));
    prev.removeFromLeft (4);
    autoPreview.setBounds (prev);
    r.removeFromBottom (4);
    tree.setBounds (r);
}
