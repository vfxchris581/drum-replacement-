#include "LayerPanel.h"
#include "../Source/PluginProcessor.h"
#include "SampleEngine/DrumSynth.h"

using namespace juce;

LayerPanel::LayerPanel (DrumReplacerProcessor& p, int l)
    : proc (p), layer (l),
      vol (p.state, ids::layer (l, "vol"), "Volume"), pan (p.state, ids::layer (l, "pan"), "Pan"),
      pitch (p.state, ids::layer (l, "pitch"), "Pitch"), attack (p.state, ids::layer (l, "attack"), "Attack"),
      release (p.state, ids::layer (l, "release"), "Release"), start (p.state, ids::layer (l, "start"), "Start"),
      length (p.state, ids::layer (l, "length"), "End"), offset (p.state, ids::layer (l, "offset"), "Offset"),
      velResp (p.state, ids::layer (l, "velresp"), "Vel Resp"), velCurve (p.state, ids::layer (l, "velcurve"), "Vel Layer"),
      invert (p.state, ids::layer (l, "invert"), String (CharPointer_UTF8 ("\xc3\x98"))),
      mute (p.state, ids::layer (l, "mute"), "M"), solo (p.state, ids::layer (l, "solo"), "S")
{
    title.setText ("LAYER " + String (l + 1), dontSendNotification);
    title.setFont (FontOptions (13.f, Font::bold));
    summary.setFont (FontOptions (11.f));
    summary.setColour (Label::textColourId, ui::colours::textDim);
    sampleList.setMultiLine (true);
    sampleList.setReadOnly (true);
    sampleList.setScrollbarsShown (true);
    sampleList.setFont (FontOptions (11.f));
    sampleList.setColour (TextEditor::backgroundColourId, ui::colours::background);
    sampleList.setTextToShowWhenEmpty ("Drop WAV / TCI files here\n(from the browser or your desktop)", ui::colours::textDim);
    sampleList.setInterceptsMouseClicks (false, false);

    zoneMode.addItemList ({ "Velocity by level", "Even velocity split", "All round robin" }, 1);
    zoneMode.setTooltip ("How the loaded samples are mapped to velocity layers / round robins");
    zoneMode.onChange = [this]
    {
        auto s = proc.layers.getSource (layer);
        if (s.zoneMode == zoneMode.getSelectedItemIndex()) return;
        s.zoneMode = zoneMode.getSelectedItemIndex();
        proc.layers.setSource (layer, s);
    };

    invert.setTooltip ("Polarity invert");
    mute.setTooltip ("Mute layer");
    solo.setTooltip ("Solo layer");
    loadBtn.setTooltip ("Load one or more WAV / TCI files into this layer");
    kitBtn.setTooltip ("Use a built-in (synthesised) kit piece");
    alignBtn.setTooltip ("Automatic phase alignment: measures recent hits against this layer and sets offset/polarity");

    loadBtn.onClick = [this]
    {
        chooser = std::make_unique<FileChooser> ("Load samples into layer " + String (layer + 1), File(), "*.wav;*.tci");
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles | FileBrowserComponent::canSelectMultipleItems,
                              [this] (const FileChooser& fc)
                              {
                                  StringArray paths;
                                  for (auto& f : fc.getResults()) paths.add (f.getFullPathName());
                                  if (! paths.isEmpty()) loadFiles (paths);
                              });
    };
    kitBtn.onClick = [this] { showKitMenu(); };
    clearBtn.onClick = [this] { proc.layers.setSource (layer, {}); };
    moreBtn.onClick = [this] { showMoreMenu(); };
    alignBtn.onClick = [this] { if (onStatus) onStatus (proc.alignLayerPhase (layer)); };

    for (Component* c : std::initializer_list<Component*> { &title, &summary, &sampleList, &loadBtn, &kitBtn, &clearBtn, &moreBtn,
                                                           &alignBtn, &zoneMode, &vol, &pan, &pitch, &attack, &release, &start,
                                                           &length, &offset, &velResp, &velCurve, &invert, &mute, &solo })
        addAndMakeVisible (c);
    refresh();
}

LayerPanel::~LayerPanel() = default;

void LayerPanel::refresh()
{
    const auto info = proc.layers.getInfo (layer);
    const auto& src = proc.layers.getSource (layer);
    String name = src.name;
    if (name.isEmpty() && ! src.files.isEmpty())
        name = src.files.size() == 1 ? File (src.files[0]).getFileName() : String (src.files.size()) + " files";
    title.setText ("LAYER " + String (layer + 1) + (name.isNotEmpty() ? "  -  " + name : String()), dontSendNotification);
    summary.setText (info.loading ? "loading..." : (info.summary.isNotEmpty() ? info.summary : String ("empty")), dontSendNotification);
    String text = info.sampleNames.joinIntoString ("\n");
    if (! info.warnings.isEmpty()) text = "! " + info.warnings.joinIntoString ("\n! ") + (text.isNotEmpty() ? "\n" + text : String());
    sampleList.setText (text, false);
    zoneMode.setSelectedItemIndex (src.zoneMode, dontSendNotification);
    zoneMode.setEnabled (! src.files.isEmpty());
    repaint();
}

void LayerPanel::loadFiles (const StringArray& paths)
{
    LayerSource s;
    s.zoneMode = proc.layers.getSource (layer).zoneMode;
    for (auto& p : paths)
    {
        const File f (p);
        if (f.isDirectory())
            for (auto& c : f.findChildFiles (File::findFiles, false, "*.wav;*.tci")) s.files.add (c.getFullPathName());
        else if (LayerModel::isSupportedFile (f)) s.files.add (f.getFullPathName());
    }
    s.files.sort (true);
    if (s.files.isEmpty()) { if (onStatus) onStatus ("No WAV or TCI files in the selection."); return; }
    s.name = s.files.size() == 1 ? File (s.files[0]).getFileNameWithoutExtension() : File (s.files[0]).getParentDirectory().getFileName();
    proc.layers.setSource (layer, s);
}

bool LayerPanel::isInterestedInDragSource (const SourceDetails& d) { return d.description.toString() == "browserFiles"; }

void LayerPanel::itemDropped (const SourceDetails&)
{
    dragOver = false;
    if (getBrowserSelection) loadFiles (getBrowserSelection());
    repaint();
}

bool LayerPanel::isInterestedInFileDrag (const StringArray& files)
{
    for (auto& f : files) if (LayerModel::isSupportedFile (File (f)) || File (f).isDirectory()) return true;
    return false;
}

void LayerPanel::filesDropped (const StringArray& files, int, int)
{
    dragOver = false;
    loadFiles (files);
}

void LayerPanel::showKitMenu()
{
    PopupMenu m;
    const auto idsList = dre::recipeIds();
    for (int i = 0; i < (int) idsList.size(); ++i) m.addItem (i + 1, idsList[(size_t) i]);
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (kitBtn), [this, idsList] (int r)
    {
        if (r <= 0) return;
        LayerSource s;
        s.synthRecipe = idsList[(size_t) r - 1];
        s.name = "Factory: " + s.synthRecipe;
        proc.layers.setSource (layer, s);
    });
}

void LayerPanel::showMoreMenu()
{
    PopupMenu m;
    m.addItem (1, "Save layer as instrument (.drinst)...", ! proc.layers.getSource (layer).empty());
    m.addItem (2, "Load instrument (.drinst)...");
    m.addItem (3, "Reload samples from disk");
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (moreBtn), [this] (int r)
    {
        if (r == 1)
        {
            chooser = std::make_unique<FileChooser> ("Save instrument", File::getSpecialLocation (File::userDocumentsDirectory), "*.drinst");
            chooser->launchAsync (FileBrowserComponent::saveMode | FileBrowserComponent::warnAboutOverwriting, [this] (const FileChooser& fc)
            {
                auto f = fc.getResult();
                if (f == File()) return;
                f = f.withFileExtension ("drinst");
                if (auto xml = proc.layers.getSource (layer).toValueTree (layer).createXml())
                    if (onStatus) onStatus (xml->writeTo (f) ? "Saved " + f.getFileName() : "Could not write " + f.getFullPathName());
            });
        }
        else if (r == 2)
        {
            chooser = std::make_unique<FileChooser> ("Load instrument", File::getSpecialLocation (File::userDocumentsDirectory), "*.drinst");
            chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (auto xml = XmlDocument::parse (f))
                    proc.layers.setSource (layer, LayerSource::fromValueTree (ValueTree::fromXml (*xml)));
                else if (f != File() && onStatus) onStatus (f.getFileName() + " is not an instrument file");
            });
        }
        else if (r == 3)
            proc.layers.setSource (layer, proc.layers.getSource (layer));
    });
}

void LayerPanel::paint (Graphics& g)
{
    ui::drawSection (g, getLocalBounds(), {});
    if (dragOver)
    {
        g.setColour (ui::colours::accent);
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.5f), 6.f, 2.5f);
    }
}

void LayerPanel::resized()
{
    auto r = getLocalBounds().reduced (8);
    auto top = r.removeFromTop (20);
    ui::layoutRow (top.removeFromRight (84), { &invert, &mute, &solo }, 3);
    title.setBounds (top);
    summary.setBounds (r.removeFromTop (16));
    r.removeFromTop (2);
    sampleList.setBounds (r.removeFromTop (jmax (50, r.getHeight() / 4)));
    r.removeFromTop (4);
    ui::layoutRow (r.removeFromTop (24), { &loadBtn, &kitBtn, &clearBtn, &moreBtn }, 4);
    r.removeFromTop (4);
    auto row = r.removeFromTop (24);
    alignBtn.setBounds (row.removeFromRight (row.getWidth() / 2 - 2));
    row.removeFromRight (4);
    zoneMode.setBounds (row);
    r.removeFromTop (4);
    const int h = r.getHeight() / 2;
    ui::layoutRow (r.removeFromTop (h), { &vol, &pan, &pitch, &attack, &release }, 2);
    ui::layoutRow (r, { &start, &length, &offset, &velResp, &velCurve }, 2);
}
