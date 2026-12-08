/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
 * Modified: 2026-12-08
 *
 * This program is free software: you can redistribute it and/or modify it under the terms of the
 * GNU General Public License as published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without
 * even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program.
 * If not, see <https://www.gnu.org/licenses/>.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "ExportDialog.h"

#include "Core/TimeFormat.h"
#include "Engine/ArrangementRenderer.h"
#include "Engine/OfflineRenderer.h"
#include "IO/AppSettings.h"
#include "IO/AudioFormats.h"
#include "Model/EditorState.h"
#include "UI/Theme.h"

#include <array>
#include <cmath>

namespace gedit::ui
{

namespace
{
using Format = io::AudioExportSettings::Format;

constexpr int margin = 12;
constexpr int rowHeight = 22;
constexpr int rowGap = 8;
constexpr int labelWidth = 90;
constexpr int buttonWidth = 90;

// Settings keys (see the class notes).
const juce::String keyFormat = "export.format";
const juce::String keyBitDepth = "export.bitDepth";
const juce::String keySampleRate = "export.sampleRate";
const juce::String keyMp3Bitrate = "export.mp3Bitrate";
const juce::String keyMp3Mode = "export.mp3Mode";
const juce::String keyArtist = "export.artist";
const juce::String keyRange = "export.range";
const juce::String keyNormalise = "export.normalise";
const juce::String keyLoudness = "export.loudnessNormalise";
const juce::String keyLoudnessTarget = "export.loudnessTargetLufs";
const juce::String keyTruePeakCeiling = "export.truePeakCeilingDb";
const juce::String keyFolder = "export.folder";

constexpr std::array<Format, 4> formatChoices{Format::wav, Format::aiff, Format::flac, Format::mp3};

// Bitrate-mode ComboBox item ids.
constexpr int cbrId = 1;
constexpr int vbrId = 2;
constexpr int defaultMp3Kbps = 320;

// Sample-rate ComboBox: id 1 = the track's own rate, then these (ids 2...).
constexpr int projectRateId = 1;
constexpr std::array<double, 4> fixedRates{44100.0, 48000.0, 88200.0, 96000.0};

juce::String formatKey(Format f) { return io::AudioExportSettings::getFileExtension(f).substring(1); }

juce::String rateText(double rate)
{
    const auto kHz = rate / 1000.0;
    return juce::String(kHz, juce::approximatelyEqual(kHz, std::round(kHz)) ? 0 : 1) + " kHz";
}

juce::String rangeKey(int id) { return id == 2 ? "loop" : id == 3 ? "selection" : "arrangement"; }

int rangeIdForKey(const juce::String& key) { return key == "loop" ? 2 : key == "selection" ? 3 : 1; }

void styleLabel(juce::Label& label, const juce::String& text)
{
    label.setText(text, juce::dontSendNotification);
    label.setFont(theme::font(12.0f));
    label.setColour(juce::Label::textColourId, theme::textDim);
    label.setJustificationType(juce::Justification::centredLeft);
}
} // namespace

// =============================================================================================
ExportDialog::ExportDialog(const model::Edit& e, const model::EditorState& es, io::AppSettings& s, io::AudioFormats& f,
                           core::JobQueue& j)
    : edit(e),
      editorState(es),
      appSettings(s),
      formats(f),
      jobs(j)
{
    // The first source sets the export's default sample rate.
    if (const auto* primary = edit.getPrimarySource())
        if (auto reader = formats.createReaderFor(primary->file))
            sourceSampleRate = reader->sampleRate;

    styleLabel(rangeLabel, "Render");
    styleLabel(formatLabel, "Format");
    styleLabel(bitDepthLabel, "Bit depth");
    styleLabel(sampleRateLabel, "Sample rate");
    styleLabel(titleLabel, "Title");
    styleLabel(artistLabel, "Artist");
    styleLabel(fileLabel, "File");

    rangeBox.setTooltip("What to export: the whole arrangement (from bar 1 to the end of the last clip), the "
                        "loop brace, or the current time selection.");
    for (size_t i = 0; i < formatChoices.size(); ++i)
        formatBox.addItem(io::AudioExportSettings::getFormatName(formatChoices[i]), static_cast<int>(i) + 1);
    formatBox.setTooltip("File format. WAV and AIFF are uncompressed; FLAC is lossless and about half the size; "
                         "MP3 is lossy and small, for quick sharing.");
    formatBox.onChange = [this] { formatChanged(); };

    bitDepthBox.setTooltip("Bit depth. 24-bit suits most uses; 16-bit for CD; 32-bit float (WAV only) can't clip.");
    sampleRateBox.setTooltip("Sample rate of the file. Project uses the track's own rate, so nothing is resampled. "
                             "MP3 is written at 32, 44.1 or 48 kHz; other rates are converted.");

    for (auto kbps : io::AudioExportSettings::getSupportedBitrates())
        bitrateBox.addItem(juce::String(kbps) + " kbps", kbps); // item id = kbps
    bitrateBox.setTooltip("MP3 bitrate. Higher sounds better and makes bigger files: 320 kbps for the best "
                          "quality, 192 kbps or less for previews. In VBR mode it's the target average.");
    bitrateModeBox.addItem("CBR", cbrId);
    bitrateModeBox.addItem("VBR", vbrId);
    bitrateModeBox.setTooltip("CBR keeps the same bitrate throughout and plays everywhere. VBR spends more bits "
                              "where the music needs them, so it sounds as good in a smaller file.");

    for (auto* editor : {&titleEditor, &artistEditor})
    {
        editor->setFont(theme::font(12.0f));
        editor->setIndents(6, 3);
        editor->setSelectAllWhenFocused(true);
    }
    titleEditor.setTooltip("Track title, stored in the MP3's ID3 tag. Follows the file name until you edit it.");
    titleEditor.onTextChange = [this] { titleEdited = true; };
    artistEditor.setTooltip("Artist, stored in the MP3's ID3 tag. Remembered for the next export.");

    normaliseButton.setButtonText("Normalise peak to " + juce::String(engine::OfflineRenderer::defaultCeilingDb, 1) +
                                  " dBFS");
    normaliseButton.setTooltip("Turn the whole export up or down so its loudest sample sits just below full scale. "
                               "Doesn't change the dynamics.");
    normaliseButton.onClick = [this]
    {
        if (normaliseButton.getToggleState())
            loudnessButton.setToggleState(false, juce::dontSendNotification);
    };

    loudnessButton.setButtonText("Normalise loudness to");
    loudnessButton.setTooltip("Measure the export's integrated loudness (EBU R128), turn it to the target and keep "
                              "true peaks under the ceiling with the limiter. Streaming services play at about "
                              "-14 LUFS; club masters sit nearer -8.");
    loudnessButton.onClick = [this]
    {
        if (loudnessButton.getToggleState())
            normaliseButton.setToggleState(false, juce::dontSendNotification);
        refreshState();
    };
    loudnessTarget.setRange(-30.0, -4.0, 0.1);
    loudnessTarget.setNumDecimalPlaces(1);
    loudnessTarget.setDragSensitivity(0.05);
    loudnessTarget.setDefaultValue(-14.0);
    loudnessTarget.setDoubleClickResets(true);
    loudnessTarget.setSuffix(" LUFS");
    loudnessTarget.setTooltip("Target integrated loudness of the export. Double-click for -14 LUFS.");
    truePeakCeiling.setRange(-6.0, 0.0, 0.1);
    truePeakCeiling.setNumDecimalPlaces(1);
    truePeakCeiling.setDragSensitivity(0.02);
    truePeakCeiling.setDefaultValue(-1.0);
    truePeakCeiling.setDoubleClickResets(true);
    truePeakCeiling.setSuffix(" dBTP");
    truePeakCeiling.setTooltip("True-peak ceiling: no inter-sample peak goes above this. Double-click for -1 dBTP.");

    targetLabel.setFont(theme::font(12.0f));
    targetLabel.setColour(juce::Label::textColourId, theme::text);
    targetLabel.setColour(juce::Label::backgroundColourId, theme::background);
    targetLabel.setColour(juce::Label::outlineColourId, theme::outline);
    targetLabel.setMinimumHorizontalScale(1.0f);
    chooseButton.setTooltip("Choose the folder and name of the exported file.");
    chooseButton.onClick = [this] { chooseFile(); };

    progressBar.setColour(juce::ProgressBar::backgroundColourId, theme::control);
    progressBar.setColour(juce::ProgressBar::foregroundColourId, theme::accent);
    progressBar.setTooltip("Export progress.");
    statusLabel.setFont(theme::font(12.0f));
    statusLabel.setColour(juce::Label::textColourId, theme::textDim);

    messageLabel.setFont(theme::font(12.0f));
    messageLabel.setJustificationType(juce::Justification::topLeft);
    messageLabel.setMinimumHorizontalScale(1.0f);

    cancelButton.onClick = [this] { cancelOrClose(); };
    exportButton.onClick = [this] { exportPressed(); };
    exportButton.addShortcut(juce::KeyPress(juce::KeyPress::returnKey));
    exportButton.setColour(juce::TextButton::buttonColourId, theme::accent);
    exportButton.setColour(juce::TextButton::textColourOffId, theme::textOnAccent);

    for (auto* c : std::initializer_list<juce::Component*>{
             &rangeLabel,     &formatLabel,    &bitDepthLabel, &sampleRateLabel, &titleLabel,   &artistLabel,
             &fileLabel,      &rangeBox,       &formatBox,     &bitDepthBox,     &bitrateBox,   &bitrateModeBox,
             &sampleRateBox,  &titleEditor,    &artistEditor,  &normaliseButton, &targetLabel,  &chooseButton,
             &progressBar,    &statusLabel,    &messageLabel,  &cancelButton,    &exportButton, &loudnessButton,
             &loudnessTarget, &truePeakCeiling})
        addAndMakeVisible(c);

    refreshRanges();
    refreshSampleRates();
    loadSettings();
    refreshState();

    if (!edit.hasSource())
        showMessage("Load a track before exporting.", theme::textDim);

    setSize(preferredWidth, preferredHeight);
}

ExportDialog::~ExportDialog()
{
    if (isExporting())
        jobs.cancel(jobId);
}

juce::DialogWindow* ExportDialog::showDialog(juce::Component* centreAround, const model::Edit& edit,
                                             const model::EditorState& editorState, io::AppSettings& settings,
                                             io::AudioFormats& formats, core::JobQueue& jobs)
{
    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned(new ExportDialog(edit, editorState, settings, formats, jobs)); // the window owns it
    options.dialogTitle = "Export Audio";
    options.dialogBackgroundColour = theme::panel;
    options.componentToCentreAround = centreAround;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    return options.launchAsync();
}

// --- settings ----------------------------------------------------------------------------------
void ExportDialog::loadSettings()
{
    const auto formatName = appSettings.getString(keyFormat, formatKey(Format::wav));
    int formatId = 1;
    for (size_t i = 0; i < formatChoices.size(); ++i)
        if (formatKey(formatChoices[i]) == formatName)
            formatId = static_cast<int>(i) + 1;
    formatBox.setSelectedId(formatId, juce::dontSendNotification);

    refreshBitDepths();
    const auto depth = appSettings.getInt(keyBitDepth, 24);
    if (bitDepthBox.indexOfItemId(depth) >= 0)
        bitDepthBox.setSelectedId(depth, juce::dontSendNotification);

    const auto rate = appSettings.getDouble(keySampleRate, 0.0);
    sampleRateBox.setSelectedId(projectRateId, juce::dontSendNotification);
    for (size_t i = 0; i < fixedRates.size(); ++i)
        if (juce::approximatelyEqual(rate, fixedRates[i]))
            sampleRateBox.setSelectedId(static_cast<int>(i) + 2, juce::dontSendNotification);

    const auto kbps = appSettings.getInt(keyMp3Bitrate, defaultMp3Kbps);
    bitrateBox.setSelectedId(bitrateBox.indexOfItemId(kbps) >= 0 ? kbps : defaultMp3Kbps, juce::dontSendNotification);
    bitrateModeBox.setSelectedId(appSettings.getString(keyMp3Mode, "cbr") == "vbr" ? vbrId : cbrId,
                                 juce::dontSendNotification);
    artistEditor.setText(appSettings.getString(keyArtist), false);
    refreshFormatControls();

    const auto rangeId = rangeIdForKey(appSettings.getString(keyRange, "arrangement"));
    if (rangeBox.isItemEnabled(rangeId))
        rangeBox.setSelectedId(rangeId, juce::dontSendNotification);

    normaliseButton.setToggleState(appSettings.getBool(keyNormalise, false), juce::dontSendNotification);
    loudnessButton.setToggleState(appSettings.getBool(keyLoudness, false) && !normaliseButton.getToggleState(),
                                  juce::dontSendNotification);
    loudnessTarget.setValue(appSettings.getDouble(keyLoudnessTarget, -14.0), juce::dontSendNotification);
    truePeakCeiling.setValue(appSettings.getDouble(keyTruePeakCeiling, -1.0), juce::dontSendNotification);

    auto folder = juce::File(appSettings.getString(keyFolder));
    if (!folder.isDirectory())
        folder = juce::File::getSpecialLocation(juce::File::userMusicDirectory);
    const auto name = edit.hasSource() ? edit.getPrimarySource()->file.getFileNameWithoutExtension() + " (edit)"
                                       : juce::String("Untitled");
    targetFile = folder.getChildFile(juce::File::createLegalFileName(name))
                     .withFileExtension(getExportSettings().getFileExtension());
    refreshTargetLabel();
}

void ExportDialog::saveSettings()
{
    appSettings.setString(keyFormat, formatKey(getFormat()));
    if (bitDepthBox.getSelectedId() > 0) // MP3 has none: keep the last PCM choice
        appSettings.setInt(keyBitDepth, bitDepthBox.getSelectedId());
    appSettings.setInt(keyMp3Bitrate, bitrateBox.getSelectedId());
    appSettings.setString(keyMp3Mode, bitrateModeBox.getSelectedId() == vbrId ? "vbr" : "cbr");
    appSettings.setString(keyArtist, artistEditor.getText().trim());
    const auto rateIndex = sampleRateBox.getSelectedId() - 2;
    appSettings.setDouble(keySampleRate, juce::isPositiveAndBelow(rateIndex, static_cast<int>(fixedRates.size()))
                                             ? fixedRates[static_cast<size_t>(rateIndex)]
                                             : 0.0);
    appSettings.setString(keyRange, rangeKey(rangeBox.getSelectedId()));
    appSettings.setBool(keyNormalise, normaliseButton.getToggleState());
    appSettings.setBool(keyLoudness, loudnessButton.getToggleState());
    appSettings.setDouble(keyLoudnessTarget, loudnessTarget.getValue());
    appSettings.setDouble(keyTruePeakCeiling, truePeakCeiling.getValue());
    appSettings.setString(keyFolder, targetFile.getParentDirectory().getFullPathName());
}

// --- refreshing ---------------------------------------------------------------------------------
void ExportDialog::refreshRanges()
{
    const auto bpb = juce::jmax(1, edit.getBeatGrid().getBeatsPerBar());
    const auto describe = [bpb](const juce::String& name, model::BeatRange r)
    {
        using namespace core::timeformat;
        return name + "   " + formatBarsBeatsSixteenths(r.start, bpb, MusicalKind::position, 1).trim() + " to " +
               formatBarsBeatsSixteenths(r.end, bpb, MusicalKind::position, 1).trim();
    };

    const auto previous = rangeBox.getSelectedId();
    rangeBox.clear(juce::dontSendNotification);

    const auto arrangement = getRange(RangeKind::arrangement);
    const auto loop = getRange(RangeKind::loop);
    const auto selection = getRange(RangeKind::selection);

    rangeBox.addItem(arrangement ? describe("Whole arrangement", *arrangement) : juce::String("Whole arrangement"),
                     static_cast<int>(RangeKind::arrangement));
    rangeBox.addItem(loop ? describe("Loop", *loop) : juce::String("Loop"), static_cast<int>(RangeKind::loop));
    rangeBox.addItem(selection ? describe("Selection", *selection) : juce::String("Selection (none)"),
                     static_cast<int>(RangeKind::selection));

    rangeBox.setItemEnabled(static_cast<int>(RangeKind::arrangement), arrangement.has_value());
    rangeBox.setItemEnabled(static_cast<int>(RangeKind::loop), loop.has_value());
    rangeBox.setItemEnabled(static_cast<int>(RangeKind::selection), selection.has_value());

    const auto id = previous > 0 && rangeBox.isItemEnabled(previous) ? previous : 1;
    rangeBox.setSelectedId(id, juce::dontSendNotification);
}

void ExportDialog::refreshBitDepths()
{
    const auto previous = bitDepthBox.getSelectedId();
    bitDepthBox.clear(juce::dontSendNotification);

    // Item id = bit depth.
    const auto depths = io::AudioExportSettings::getSupportedBitDepths(getFormat());
    for (auto d : depths)
        bitDepthBox.addItem(d == 32 ? juce::String("32-bit float") : juce::String(d) + "-bit", d);

    if (depths.contains(previous))
        bitDepthBox.setSelectedId(previous, juce::dontSendNotification);
    else if (depths.contains(24))
        bitDepthBox.setSelectedId(24, juce::dontSendNotification);
    else if (!depths.isEmpty())
        bitDepthBox.setSelectedId(depths.getLast(), juce::dontSendNotification);
}

void ExportDialog::refreshSampleRates()
{
    sampleRateBox.clear(juce::dontSendNotification);
    sampleRateBox.addItem(sourceSampleRate > 0.0 ? "Project (" + rateText(sourceSampleRate) + ")"
                                                 : juce::String("Project"),
                          projectRateId);
    for (size_t i = 0; i < fixedRates.size(); ++i)
        sampleRateBox.addItem(rateText(fixedRates[i]), static_cast<int>(i) + 2);
    sampleRateBox.setSelectedId(projectRateId, juce::dontSendNotification);
}

void ExportDialog::refreshFormatControls()
{
    // MP3 has a bitrate and mode where the PCM formats have a bit depth.
    const auto isMp3 = !io::AudioExportSettings::usesBitDepth(getFormat());
    bitDepthLabel.setText(isMp3 ? "Bitrate" : "Bit depth", juce::dontSendNotification);
    bitDepthBox.setVisible(!isMp3);
    bitrateBox.setVisible(isMp3);
    bitrateModeBox.setVisible(isMp3);

    // MP3 can't store 88.2 or 96 kHz.
    for (size_t i = 0; i < fixedRates.size(); ++i)
        sampleRateBox.setItemEnabled(static_cast<int>(i) + 2,
                                     !isMp3 || io::AudioExportSettings::isMp3SampleRate(fixedRates[i]));
    if (!sampleRateBox.isItemEnabled(sampleRateBox.getSelectedId()))
        sampleRateBox.setSelectedId(projectRateId, juce::dontSendNotification);
}

void ExportDialog::refreshTargetLabel()
{
    if (!titleEdited)
        titleEditor.setText(targetFile.getFileNameWithoutExtension(), false);

    // The name matters most, so it comes first; the full path is in the tooltip.
    targetLabel.setText(targetFile.getFileName() + "   in " + targetFile.getParentDirectory().getFileName(),
                        juce::dontSendNotification);
    targetLabel.setTooltip("The file to write: " + targetFile.getFullPathName());
}

void ExportDialog::refreshState()
{
    const bool exporting = isExporting();
    const bool canExport = !exporting && edit.hasSource() && getRange(static_cast<RangeKind>(rangeBox.getSelectedId()));

    for (auto* c :
         std::initializer_list<juce::Component*>{&rangeBox, &formatBox, &bitDepthBox, &bitrateBox, &bitrateModeBox,
                                                 &sampleRateBox, &normaliseButton, &chooseButton, &loudnessButton})
        c->setEnabled(!exporting);
    loudnessTarget.setEnabled(!exporting && loudnessButton.getToggleState());
    truePeakCeiling.setEnabled(!exporting && loudnessButton.getToggleState());

    // Only MP3 stores tags so far.
    const auto tagsUsed = !exporting && getFormat() == Format::mp3;
    for (auto* c : std::initializer_list<juce::Component*>{&titleLabel, &artistLabel, &titleEditor, &artistEditor})
        c->setEnabled(tagsUsed);

    exportButton.setEnabled(canExport);
    exportButton.setTooltip(edit.hasSource() ? "Render the chosen range and write the file (Enter)."
                                             : "Load a track before exporting.");
    cancelButton.setButtonText(exporting ? "Cancel" : "Close");
    cancelButton.setTooltip(exporting ? "Stop the export. Nothing is written." : "Close this window (Esc).");

    progressBar.setVisible(exporting);
    statusLabel.setVisible(exporting);
}

// --- choices ------------------------------------------------------------------------------------
std::optional<model::BeatRange> ExportDialog::getRange(RangeKind kind) const
{
    switch (kind)
    {
        case RangeKind::arrangement:
        {
            const auto r = engine::OfflineRenderer::getArrangementRange(*engine::ArrangementSnapshot::fromEdit(edit));
            return r.isEmpty() ? std::nullopt : std::optional<model::BeatRange>(r);
        }
        case RangeKind::loop:
            return edit.getLoop().range.isEmpty() ? std::nullopt
                                                  : std::optional<model::BeatRange>(edit.getLoop().range);
        case RangeKind::selection: return editorState.getTimeSelection();
    }
    return std::nullopt;
}

io::AudioExportSettings::Format ExportDialog::getFormat() const
{
    const auto index = formatBox.getSelectedId() - 1;
    return juce::isPositiveAndBelow(index, static_cast<int>(formatChoices.size()))
               ? formatChoices[static_cast<size_t>(index)]
               : Format::wav;
}

io::AudioExportSettings ExportDialog::getExportSettings() const
{
    io::AudioExportSettings s;
    s.format = getFormat();
    s.bitDepth = bitDepthBox.getSelectedId() > 0 ? bitDepthBox.getSelectedId() : 24;
    const auto rateIndex = sampleRateBox.getSelectedId() - 2;
    s.sampleRate = juce::isPositiveAndBelow(rateIndex, static_cast<int>(fixedRates.size()))
                       ? fixedRates[static_cast<size_t>(rateIndex)]
                       : 0.0;
    s.bitrateKbps = bitrateBox.getSelectedId() > 0 ? bitrateBox.getSelectedId() : defaultMp3Kbps;
    s.bitrateMode = bitrateModeBox.getSelectedId() == vbrId ? io::AudioExportSettings::BitrateMode::vbr
                                                            : io::AudioExportSettings::BitrateMode::cbr;
    s.title = titleEditor.getText().trim();
    s.artist = artistEditor.getText().trim();
    return s;
}

void ExportDialog::formatChanged()
{
    refreshBitDepths();
    refreshFormatControls();
    refreshState();
    const auto renamed = targetFile.withFileExtension(getExportSettings().getFileExtension());
    if (renamed != targetFile)
    {
        targetFile = renamed;
        targetConfirmed = false; // a different file now: confirm any overwrite again
        refreshTargetLabel();
    }
}

// --- actions ------------------------------------------------------------------------------------
void ExportDialog::chooseFile(std::function<void()> afterChosen)
{
    const auto extension = getExportSettings().getFileExtension();
    chooser = std::make_unique<juce::FileChooser>("Export Audio As", targetFile, "*" + extension);
    const auto chooserFlags = juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles |
                              juce::FileBrowserComponent::warnAboutOverwriting;

    chooser->launchAsync(chooserFlags,
                         [safeThis = juce::Component::SafePointer<ExportDialog>(this), then = std::move(afterChosen),
                          extension](const juce::FileChooser& fc)
                         {
                             if (safeThis == nullptr)
                                 return;
                             const auto file = fc.getResult();
                             if (file == juce::File())
                                 return; // cancelled

                             auto& self = *safeThis;
                             self.targetFile = file.hasFileExtension(extension.substring(1))
                                                   ? file
                                                   : file.withFileExtension(extension);
                             // The chooser only warned about the name it returned.
                             self.targetConfirmed = self.targetFile == file || !self.targetFile.exists();
                             self.refreshTargetLabel();
                             if (then)
                                 then();
                         });
}

void ExportDialog::exportPressed()
{
    if (isExporting())
        return;

    // Never overwrite a file the user hasn't confirmed in the file chooser.
    if (!targetConfirmed && targetFile.exists())
    {
        chooseFile(
            [safeThis = juce::Component::SafePointer<ExportDialog>(this)]
            {
                if (safeThis != nullptr && safeThis->targetConfirmed)
                    safeThis->startExport();
            });
        return;
    }

    startExport();
}

void ExportDialog::startExport()
{
    const auto range = getRange(static_cast<RangeKind>(rangeBox.getSelectedId()));
    if (!edit.hasSource() || !range)
        return;

    saveSettings();

    engine::ExportRequest request;
    request.snapshot = engine::ArrangementSnapshot::fromEdit(edit);
    request.sourceFile = edit.hasSource() ? edit.getPrimarySource()->file : juce::File();
    request.range = *range;
    request.settings = getExportSettings();
    request.normalise = normaliseButton.getToggleState() && !loudnessButton.getToggleState();
    request.loudnessNormalise = loudnessButton.getToggleState();
    request.targetLufs = static_cast<float>(loudnessTarget.getValue());
    request.truePeakCeilingDb = static_cast<float>(truePeakCeiling.getValue());
    request.target = targetFile;

    auto job = std::make_unique<engine::ExportJob>(formats, std::move(request));
    report = job->getReport();

    const juce::Component::SafePointer<ExportDialog> safeThis(this);
    jobId = jobs.add(
        std::move(job),
        [safeThis](const juce::Result& result)
        {
            if (safeThis != nullptr)
                safeThis->exportFinished(result);
        },
        [safeThis](double p, const juce::String& status)
        {
            if (safeThis == nullptr)
                return;
            safeThis->progress = p;
            safeThis->statusLabel.setText(status, juce::dontSendNotification);
        });

    progress = 0.0;
    statusLabel.setText("Starting...", juce::dontSendNotification);
    showMessage({}, theme::text);
    refreshState();
}

void ExportDialog::exportFinished(const juce::Result& result)
{
    jobId = 0;
    refreshState();

    if (core::Job::isCancelledResult(result))
        showMessage("Export cancelled. Nothing was written.", theme::textDim);
    else if (result.failed())
        showMessage("Export failed: " + result.getErrorMessage(), theme::record);
    else if (report != nullptr)
        showMessage(report->getSummary(), report->wasClipped() ? theme::meterMid : theme::text);

    // Back on a fresh, unconfirmed name for the next export from this dialog.
    targetConfirmed = false;
}

void ExportDialog::cancelOrClose()
{
    if (isExporting())
    {
        jobs.cancel(jobId);
        statusLabel.setText("Cancelling...", juce::dontSendNotification);
        return;
    }
    close();
}

void ExportDialog::close()
{
    if (auto* window = findParentComponentOfClass<juce::DialogWindow>())
        window->exitModalState(0);
    else if (onClose)
        onClose();
}

void ExportDialog::showMessage(const juce::String& text, juce::Colour colour)
{
    messageLabel.setColour(juce::Label::textColourId, colour);
    messageLabel.setText(text, juce::dontSendNotification);
}

// --- layout -------------------------------------------------------------------------------------
void ExportDialog::paint(juce::Graphics& g)
{
    g.fillAll(theme::panel);

    // A separator above the progress / report area.
    g.setColour(theme::outline);
    g.fillRect(margin, messageLabel.getY() - rowGap / 2 - 1, getWidth() - 2 * margin, 1);
}

void ExportDialog::resized()
{
    auto area = getLocalBounds().reduced(margin);

    const auto row = [&area]
    {
        auto r = area.removeFromTop(rowHeight);
        area.removeFromTop(rowGap);
        return r;
    };
    const auto labelled = [&row](juce::Label& label, juce::Component& control)
    {
        auto r = row();
        label.setBounds(r.removeFromLeft(labelWidth));
        control.setBounds(r);
        return r;
    };

    labelled(rangeLabel, rangeBox);
    labelled(formatLabel, formatBox);
    {
        // The same row holds the bit depth, or for MP3 the bitrate and its mode.
        auto r = labelled(bitDepthLabel, bitDepthBox);
        bitrateModeBox.setBounds(r.removeFromRight(buttonWidth));
        r.removeFromRight(rowGap / 2);
        bitrateBox.setBounds(r);
    }
    labelled(sampleRateLabel, sampleRateBox);
    labelled(titleLabel, titleEditor);
    labelled(artistLabel, artistEditor);
    {
        auto r = row();
        r.removeFromLeft(labelWidth);
        normaliseButton.setBounds(r);
    }
    {
        auto r = row();
        r.removeFromLeft(labelWidth);
        truePeakCeiling.setBounds(r.removeFromRight(buttonWidth));
        r.removeFromRight(rowGap / 2);
        loudnessTarget.setBounds(r.removeFromRight(buttonWidth));
        loudnessButton.setBounds(r);
    }
    {
        auto r = row();
        fileLabel.setBounds(r.removeFromLeft(labelWidth));
        chooseButton.setBounds(r.removeFromRight(buttonWidth));
        r.removeFromRight(rowGap / 2);
        targetLabel.setBounds(r);
    }

    auto buttons = area.removeFromBottom(rowHeight + 2);
    exportButton.setBounds(buttons.removeFromRight(buttonWidth));
    buttons.removeFromRight(rowGap);
    cancelButton.setBounds(buttons.removeFromRight(buttonWidth));
    buttons.removeFromRight(rowGap * 2);
    progressBar.setBounds(buttons.withSizeKeepingCentre(buttons.getWidth(), 14));
    area.removeFromBottom(rowGap);

    area.removeFromTop(rowGap / 2);
    statusLabel.setBounds(area.removeFromBottom(rowHeight - 4));
    messageLabel.setBounds(area);
}

} // namespace gedit::ui
