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

#pragma once

#include "Core/Jobs/JobQueue.h"
#include "Engine/ExportJob.h"
#include "IO/AudioExportSettings.h"
#include "Model/Edit.h"
#include "UI/Widgets/NumberBox.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <optional>

namespace gedit::io
{
class AppSettings;
class AudioFormats;
} // namespace gedit::io

namespace gedit::model
{
class EditorState;
}

namespace gedit::ui
{

/** The Export Audio dialog: choose what to render (whole arrangement, loop or time selection),
    the file format, bit depth (or, for MP3, bitrate and CBR/VBR mode), sample rate, the title and
    artist (MP3 ID3 tags), optional peak normalisation and the file, then
    export in the background with a progress bar and a Cancel button. Afterwards it shows what was
    written, the peak level and any clipping, or the error.

    The export runs as an engine::ExportJob on the app's core::JobQueue, from a snapshot of the
    Edit taken when Export is pressed. Closing the dialog cancels an export still running.

    The last settings are remembered in AppSettings under "export.format", "export.bitDepth",
    "export.sampleRate" (0 = the track's own rate), "export.mp3Bitrate" (kbps), "export.mp3Mode"
    ("cbr" or "vbr"), "export.artist", "export.range", "export.normalise" and "export.folder". The
    title defaults to the exported file's name.

    Content for a juce::DialogWindow: use showDialog(), or put it in a window of your own (it
    closes itself by calling exitModalState on its parent DialogWindow, or onClose if set).
    Every reference passed in must outlive the dialog. Message thread only. */
class ExportDialog : public juce::Component
{
public:
    /** Message thread. */
    ExportDialog(const model::Edit& edit, const model::EditorState& editorState, io::AppSettings& settings,
                 io::AudioFormats& formats, core::JobQueue& jobs);

    /** Cancels a running export. Message thread. */
    ~ExportDialog() override;

    /** Opens the dialog in a modal DialogWindow, centred on `centreAround` (may be null), and
        returns straight away. The window deletes itself (and the dialog) when closed.
        Message thread. */
    static juce::DialogWindow* showDialog(juce::Component* centreAround, const model::Edit& edit,
                                          const model::EditorState& editorState, io::AppSettings& settings,
                                          io::AudioFormats& formats, core::JobQueue& jobs);

    /** Called when the dialog wants to close and isn't inside a DialogWindow. Message thread. */
    std::function<void()> onClose;

    /** True while an export is running. Message thread. */
    bool isExporting() const noexcept { return jobId != 0; }

    /** Size the dialog asks for. */
    static constexpr int preferredWidth = 460;
    static constexpr int preferredHeight = 420;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    enum class RangeKind
    {
        arrangement = 1, // ComboBox item ids
        loop,
        selection
    };

    void loadSettings();
    void saveSettings();

    void refreshRanges();
    void refreshBitDepths();
    void refreshSampleRates();
    void refreshFormatControls();
    void refreshTargetLabel();
    void refreshState();

    std::optional<model::BeatRange> getRange(RangeKind kind) const;
    io::AudioExportSettings::Format getFormat() const;
    io::AudioExportSettings getExportSettings() const;
    void formatChanged();

    void chooseFile(std::function<void()> afterChosen = {});
    void exportPressed();
    void startExport();
    void exportFinished(const juce::Result& result);
    void cancelOrClose();
    void close();
    void showMessage(const juce::String& text, juce::Colour colour);

    const model::Edit& edit;
    const model::EditorState& editorState;
    io::AppSettings& appSettings;
    io::AudioFormats& formats;
    core::JobQueue& jobs;

    double sourceSampleRate = 0.0; // 0 if the track can't be read
    juce::File targetFile;
    bool targetConfirmed = false; // chosen (and any overwrite confirmed) in the file chooser

    juce::Label rangeLabel, formatLabel, bitDepthLabel, sampleRateLabel, titleLabel, artistLabel, fileLabel;
    juce::ComboBox rangeBox, formatBox, bitDepthBox, sampleRateBox;
    juce::ComboBox bitrateBox, bitrateModeBox;  // MP3 only, in place of bitDepthBox
    juce::TextEditor titleEditor, artistEditor; // MP3 ID3 tags
    bool titleEdited = false;                   // else the title follows the file name
    juce::ToggleButton normaliseButton;
    /** Loudness normalisation: measure the export, turn it to the target LUFS and limit it to the
        true-peak ceiling (excludes the peak normalisation above). */
    juce::ToggleButton loudnessButton;
    NumberBox loudnessTarget, truePeakCeiling;
    juce::Label targetLabel;
    juce::TextButton chooseButton{"Choose..."};

    double progress = 0.0;
    juce::ProgressBar progressBar{progress};
    juce::Label statusLabel, messageLabel;
    juce::TextButton cancelButton{"Close"}, exportButton{"Export"};

    std::unique_ptr<juce::FileChooser> chooser;
    core::JobQueue::JobId jobId = 0;
    std::shared_ptr<const engine::ExportReport> report; // of the running / last export

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(ExportDialog)
};

} // namespace gedit::ui
