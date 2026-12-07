#include "ClipDetailView.h"
#include "Audio/AudioEngine.h"
#include "UI/SourceThumbnail.h"
#include "UI/Theme.h"

namespace gedit
{

ClipDetailView::ClipDetailView(Edit& e, EditorState& s, AudioEngine& en, SourceThumbnail& t)
    : edit(e), editorState(s), engine(en), thumbnail(t), clipBox(e), sampleBox(e), sampleEditor(e, s, en, t)
{
    addChildComponent(clipBox);
    addChildComponent(sampleBox);
    addChildComponent(sampleEditor);

    edit.addListener(this);
    editorState.addChangeListener(this);
    thumbnail.addChangeListener(this);

    refresh();
}

ClipDetailView::~ClipDetailView()
{
    thumbnail.removeChangeListener(this);
    editorState.removeChangeListener(this);
    edit.removeListener(this);
}

void ClipDetailView::editChanged() { refresh(); }

void ClipDetailView::changeListenerCallback(juce::ChangeBroadcaster* source)
{
    if (source == &thumbnail)
        sampleEditor.repaint(); // waveform loading progress
    else
    {
        refresh();               // selection changed
        sampleEditor.repaint();  // waveform zoom / grid division
    }
}

void ClipDetailView::updateSourceInfo()
{
    const auto& file = edit.getSourceFile();
    if (file == infoFile)
        return;

    infoFile = file;
    sourceInfo = {};

    // Only the header is read here, so this is quick even for long files.
    if (file.existsAsFile())
        if (std::unique_ptr<juce::AudioFormatReader> reader{engine.getFormatManager().createReaderFor(file)})
        {
            sourceInfo.sampleRate = reader->sampleRate;
            sourceInfo.numChannels = static_cast<int>(reader->numChannels);
        }
}

void ClipDetailView::refresh()
{
    const auto focused = editorState.getFocusedClip();
    const auto* clip = focused ? edit.findClip(*focused) : nullptr;

    const bool nowHasClip = clip != nullptr;
    if (nowHasClip != hasClip)
    {
        hasClip = nowHasClip;
        clipBox.setVisible(hasClip);
        sampleBox.setVisible(hasClip);
        sampleEditor.setVisible(hasClip);
        repaint();
    }

    if (clip == nullptr)
    {
        sampleEditor.setClip(std::nullopt);
        return;
    }

    updateSourceInfo();
    clipBox.update(*clip);
    sampleBox.update(*clip, sourceInfo);
    sampleEditor.setClip(clip->id);
}

void ClipDetailView::paint(juce::Graphics& g)
{
    g.fillAll(theme::background);

    if (!hasClip)
    {
        g.setColour(theme::panel);
        g.fillRect(getLocalBounds());
        g.setColour(theme::textDim);
        g.setFont(theme::font(13.0f));
        g.drawText("Select a clip to view its properties", getLocalBounds(), juce::Justification::centred, true);
    }
}

void ClipDetailView::resized()
{
    auto r = getLocalBounds();
    clipBox.setBounds(r.removeFromLeft(ClipBox::preferredWidth));
    r.removeFromLeft(theme::panelGap);
    sampleBox.setBounds(r.removeFromLeft(SampleBox::preferredWidth));
    r.removeFromLeft(theme::panelGap);
    sampleEditor.setBounds(r);
}

} // namespace gedit
