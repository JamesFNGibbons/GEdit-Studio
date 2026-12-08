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

#include "AI/Stems.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <memory>
#include <vector>

namespace gedit::ui
{

/** The first-run flow of the Stems section: explains stem separation, lets the user pick a quality
    and downloads that quality's models, then hands over to separating a track.

        Welcome -> Quality (Fast, Balanced, or Ultra, recommended) -> Download -> Done

    It fills whatever area it's given (normally the whole Stems section) and keeps its content in a
    centred column. It runs nothing itself: the app gives it each quality's models with setModels(),
    starts an engine::ModelInstallJob when onInstallRequested fires, and feeds the job's progress and
    result back with setDownloadProgress() and setInstallResult(). A cancelled or failed download can
    be retried from the Download step, and the job resumes the partial files.

    Message thread only. */
class StemsSetupWizard : public juce::Component
{
public:
    enum class Step
    {
        welcome,
        quality,
        download,
        done
    };

    StemsSetupWizard();
    ~StemsSetupWizard() override;

    /** The user wants `quality`'s models installed (Download, Resume or Try again). Start an install
        of the models given to setModels() for it. */
    std::function<void(ai::StemQuality quality)> onInstallRequested;
    /** The user pressed Cancel while downloading: cancel the install, then call setInstallResult()
        with core::Job::cancelledResult() (or whatever the job returned). */
    std::function<void()> onCancel;
    /** The user chose "Not now" on the first step: hide the wizard. */
    std::function<void()> onDismissed;
    /** The user pressed "Separate your first track" on the last step: the models are in place. */
    std::function<void()> onFinished;

    /** The models `quality` needs (for the download sizes and the download list). */
    void setModels(ai::StemQuality quality, std::vector<ai::ModelInfo> models);

    /** Progress 0..1 of model `modelIndex` of the quality being installed (1 = installed). */
    void setDownloadProgress(int modelIndex, float progress);

    /** The install finished: ok moves on to Done; core::Job::cancelledResult() pauses the download;
        any other failure shows its message with Try again. */
    void setInstallResult(const juce::Result& result);

    /** Shows `step` (e.g. Done straight away when the models are already installed). */
    void showStep(Step step);
    Step getStep() const noexcept { return step; }

    /** The quality picked on the Quality step (Ultra until the user changes it). */
    ai::StemQuality getSelectedQuality() const noexcept { return selectedQuality; }
    void setSelectedQuality(ai::StemQuality quality);

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    enum class DownloadState
    {
        running,
        cancelling,
        paused,
        failed
    };

    class QualityCard;

    const std::vector<ai::ModelInfo>& getModels(ai::StemQuality quality) const;
    /** The three cards, fast, balanced, ultra (indexed by ai::getStemQualityIndex()). */
    std::array<QualityCard*, 3> getCards() const;
    float getOverallProgress() const;
    void startInstall();
    void updateControls();

    void paintStepper(juce::Graphics&) const;
    void paintWelcome(juce::Graphics&) const;
    void paintQuality(juce::Graphics&) const;
    void paintDownload(juce::Graphics&) const;
    void paintDone(juce::Graphics&) const;
    void paintTitle(juce::Graphics&, const juce::String& title, const juce::String& subtitle,
                    juce::Colour subtitleColour) const;
    void buildIllustration();

    Step step = Step::welcome;
    ai::StemQuality selectedQuality = ai::StemQuality::ultra;
    std::array<std::vector<ai::ModelInfo>, 3> models; // indexed by ai::getStemQualityIndex()
    std::vector<float> progress;                      // the models being installed
    DownloadState downloadState = DownloadState::running;
    juce::String errorMessage;

    juce::TextButton primaryButton, secondaryButton;
    std::unique_ptr<QualityCard> ultraCard, balancedCard, fastCard;

    // Layout, worked out in resized().
    juce::Rectangle<int> column, stepperArea, titleArea, subtitleArea, illustrationArea, chipsArea, noteArea,
        overviewArea, listArea, heroArea;
    struct Bar
    {
        juce::Rectangle<float> area;
        juce::Colour colour;
    };
    std::vector<Bar> illustration; // the mix splitting into stems, rebuilt when the size changes

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(StemsSetupWizard)
};

} // namespace gedit::ui
