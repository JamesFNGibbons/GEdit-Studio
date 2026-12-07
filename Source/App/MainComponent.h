#pragma once

#include "Audio/AudioEngine.h"
#include "Model/Edit.h"
#include "Model/EditorState.h"
#include "UI/Arrangement/ArrangementView.h"
#include "UI/Browser/BrowserPanel.h"
#include "UI/ControlBar.h"
#include "UI/Detail/ClipDetailView.h"
#include "UI/LookAndFeel.h"
#include "UI/SourceThumbnail.h"
#include "UI/StatusBar.h"

namespace gedit
{

/** The main window's content: control bar on top, browser on the left, arrangement in the
    middle, clip detail view below it and the status bar at the bottom. Owns the model and
    the engine, and routes every keyboard shortcut / menu command. */
class MainComponent : public juce::Component,
                      public juce::ApplicationCommandTarget,
                      public juce::MenuBarModel,
                      public juce::DragAndDropContainer,
                      private Edit::Listener,
                      private juce::ChangeListener
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint(juce::Graphics&) override;
    void resized() override;

    /** Load an audio file as the edit's source. */
    void loadFile(const juce::File& file);

    // ApplicationCommandTarget
    juce::ApplicationCommandTarget* getNextCommandTarget() override { return nullptr; }
    void getAllCommands(juce::Array<juce::CommandID>&) override;
    void getCommandInfo(juce::CommandID, juce::ApplicationCommandInfo&) override;
    bool perform(const InvocationInfo&) override;

    // MenuBarModel
    juce::StringArray getMenuBarNames() override;
    juce::PopupMenu getMenuForIndex(int index, const juce::String& name) override;
    void menuItemSelected(int, int) override {}

    std::function<void(const juce::String&)> onTitleChanged;

private:
    enum CommandIDs
    {
        cmdOpen = 0x2000,
        cmdPlayStop,
        cmdContinue,
        cmdSplit,
        cmdDelete,
        cmdDeleteTime,
        cmdDuplicate,
        cmdInsertSilence,
        cmdLoopSelection,
        cmdToggleLoop,
        cmdSelectAll,
        cmdDeselect,
        cmdUndo,
        cmdRedo,
        cmdZoomIn,
        cmdZoomOut,
        cmdZoomFit,
        cmdToggleBrowser,
        cmdToggleDetail,
        cmdToggleFollow,
        cmdToggleMetronome,
        cmdSearch,
        cmdWaveZoomIn,
        cmdWaveZoomOut,
        cmdWaveZoomReset,
        cmdTrackFill,
        cmdToggleQuantise,
    };

    void editChanged() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override;

    void openFileChooser();
    void play(bool fromInsertMarker);
    void stop();
    void togglePlayback(bool fromInsertMarker);

    /** The time selection if there is one, otherwise the span of the selected clips. */
    std::optional<BeatRange> getActionRange() const;

    void split();
    void deleteSelection();
    void deleteTime();
    void duplicate();
    void insertSilence();
    void loopSelection();
    void selectAll();

    void updateTitle();

    Edit edit;
    EditorState editorState;
    AudioEngine engine{edit};
    SourceThumbnail thumbnail{engine.getFormatManager()};

    GEditLookAndFeel lookAndFeel;
    juce::ApplicationCommandManager commandManager;
    juce::TooltipWindow tooltipWindow{nullptr, 600};

    ControlBar controlBar{edit, editorState, engine};
    BrowserPanel browser{engine};
    ArrangementView arrangement{edit, editorState, engine, thumbnail};
    ClipDetailView detail{edit, editorState, engine, thumbnail};
    StatusBar statusBar;

    /** Drag handles between panels. */
    class Divider;
    std::unique_ptr<Divider> browserDivider, detailDivider;

    bool browserVisible = true, detailVisible = true;
    int browserWidth = 260, detailHeight = 165, panelSizeAtDragStart = 0;

    std::unique_ptr<juce::FileChooser> fileChooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainComponent)
};

} // namespace gedit
