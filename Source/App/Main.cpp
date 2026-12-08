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

#include "MainComponent.h"

#if JUCE_DEBUG
#include "Core/Jobs/Job.h"
#include "IO/AtomicFileWriter.h"
#include "UI/Settings/ModelsSettingsPage.h"
#include "UI/Settings/SettingsWindow.h"
#include "UI/Stems/StemsSetupWizard.h"
#include "UI/Theme.h"
#endif

#include <juce_gui_extra/juce_gui_extra.h>

namespace gedit::app
{

#if JUCE_DEBUG
namespace snapshot
{
namespace
{
// Dev aids for GEDIT_SNAPSHOT: made-up models, so the stems setup and Settings > Models can be
// screenshotted without a model catalogue or a download.
ai::ModelInfo fakeModel(const char* id, const char* name, juce::int64 megabytes)
{
    return {id,
            name,
            juce::String(id) + ".onnx",
            "https://example.invalid/" + juce::String(id) + ".onnx",
            {},
            megabytes * 1'000'000};
}

std::vector<ai::ModelInfo> fakeModels(ai::StemQuality quality)
{
    if (quality == ai::StemQuality::fast)
        return {fakeModel("htdemucs", "HT Demucs (4 stems)", 85)};
    if (quality == ai::StemQuality::balanced)
        return {fakeModel("scnet-xl-wide-v5", "SCNet XL (4 stems)", 115)};
    return {fakeModel("bs-roformer-sw", "BS-RoFormer SW (6 stems)", 351),
            fakeModel("bs-roformer-anvuew", "BS-RoFormer anvuew (vocals)", 104),
            fakeModel("melband-roformer-kim", "Mel-Band RoFormer Kim (vocals)", 474)};
}

/** GEDIT_SNAPSHOT_WIZARD=welcome|quality|download|paused|failed|done: the stems setup wizard over the
    window's content, below the control bar, on that step. */
std::unique_ptr<ui::StemsSetupWizard> showWizard(juce::Component& content, const juce::String& stepName)
{
    auto wizard = std::make_unique<ui::StemsSetupWizard>();
    for (const auto quality : ai::getStemQualities())
        wizard->setModels(quality, fakeModels(quality));
    content.addAndMakeVisible(*wizard);
    wizard->setBounds(content.getLocalBounds().withTrimmedTop(ui::theme::controlBarHeight));

    using Step = ui::StemsSetupWizard::Step;
    if (stepName == "quality")
        wizard->showStep(Step::quality);
    else if (stepName == "download" || stepName == "paused" || stepName == "failed")
    {
        wizard->showStep(Step::download);
        wizard->setDownloadProgress(1, 1.0f);
        wizard->setDownloadProgress(2, 0.43f);
        if (stepName == "paused")
            wizard->setInstallResult(core::Job::cancelledResult());
        else if (stepName == "failed")
            wizard->setInstallResult(juce::Result::fail(
                "Couldn't connect to download htdemucs-ft.onnx. Check your internet connection and try again."));
    }
    else if (stepName == "done")
        wizard->setInstallResult(juce::Result::ok());
    return wizard;
}

/** A model file that reports `bytes` without using them (sparse). */
void writeFakeFile(const juce::File& file, juce::int64 bytes)
{
    [[maybe_unused]] const auto result = io::AtomicFileWriter::write(file,
                                                                     [bytes](juce::OutputStream& out)
                                                                     {
                                                                         out.setPosition(bytes - 1);
                                                                         out.writeByte(0);
                                                                         return juce::Result::ok();
                                                                     });
}

/** GEDIT_SNAPSHOT_SETTINGS=models[:confirm]: Settings > Models over a made-up models folder, with
    the first Delete pressed for ":confirm". */
void showModelsSettings(MainComponent& content, const juce::String& what)
{
    content.showSettings("models");
    ui::SettingsWindow* window = nullptr;
    for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
        if (auto* w = dynamic_cast<ui::SettingsWindow*>(juce::TopLevelWindow::getTopLevelWindow(i)))
            window = w;
    if (window == nullptr)
        return;

    auto* page = dynamic_cast<ui::ModelsSettingsPage*>(window->findPage(ui::ModelsSettingsPage::pageId));
    if (page == nullptr)
        return;

    const auto folder = juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("GEditSnapshotModels");
    folder.deleteRecursively();
    constexpr juce::int64 mb = 1'000'000;
    writeFakeFile(folder.getChildFile("bs-roformer-sw.onnx"), 351 * mb);
    writeFakeFile(folder.getChildFile("melband-roformer-kim.onnx"), 474 * mb);
    writeFakeFile(folder.getChildFile("htdemucs.onnx.part"), 41 * mb);
    writeFakeFile(folder.getChildFile("my-own-separator.onnx"), 47 * mb);
    page->setFolder(folder);
    for (const auto quality : ai::getStemQualities())
        page->setCatalogue(quality, fakeModels(quality));

    if (what.endsWith(":confirm"))
        for (auto* row : page->getChildren())
            for (auto* child : row->getChildren())
                if (auto* button = dynamic_cast<juce::Button*>(child);
                    button != nullptr && button->isVisible() && button->getButtonText() == "Delete")
                {
                    button->triggerClick();
                    return;
                }
}

void savePng(juce::Component& component, const juce::File& file)
{
    const auto image = component.createComponentSnapshot(component.getLocalBounds(), true, 2.0f);
    file.deleteFile();
    if (auto stream = file.createOutputStream())
        juce::PNGImageFormat().writeImageToStream(image, *stream);
}
} // namespace
} // namespace snapshot
#endif

class MainWindow : public juce::DocumentWindow
{
public:
    explicit MainWindow(const juce::String& name)
        : DocumentWindow(name, juce::Colour(0xff16181c), DocumentWindow::allButtons)
    {
        setUsingNativeTitleBar(true);
        content = new MainComponent();
        content->onTitleChanged = [this](const juce::String& title) { setName(title); };
        setContentOwned(content, true);
        setResizable(true, true);
        setResizeLimits(960, 560, 10000, 10000);
        centreWithSize(getWidth(), getHeight());
        setVisible(true);
    }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

    /** Ask to save unsaved changes, then call `proceed` unless the user cancels. */
    void confirmClose(std::function<void()> proceed) { content->confirmDiscardChanges(std::move(proceed)); }

    /** Open the first existing project or audio file named on a command line (or passed by the OS). */
    void openFromCommandLine(const juce::String& commandLine)
    {
        for (const auto& arg : juce::StringArray::fromTokens(commandLine, true))
        {
            const juce::File f(arg.unquoted());
            if (f.existsAsFile())
            {
                // macOS reports a file given at launch twice (argv and an open-document event).
                // Opening an audio file into a non-empty edit adds a track, so ignore the repeat.
                const auto now = juce::Time::getMillisecondCounter();
                if (f == lastOpened && now - lastOpenedAt < 3000)
                    return;
                lastOpened = f;
                lastOpenedAt = now;
                content->loadFile(f);
                return;
            }
        }
    }

private:
    MainComponent* content = nullptr; // owned by the window
    juce::File lastOpened;
    juce::uint32 lastOpenedAt = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainWindow)
};

class GEditStudioApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override { return JUCE_APPLICATION_NAME_STRING; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override { return true; }

    void initialise(const juce::String& commandLine) override
    {
        mainWindow = std::make_unique<MainWindow>(getApplicationName());
        mainWindow->openFromCommandLine(commandLine);

#if JUCE_DEBUG
        // Dev aid: GEDIT_SNAPSHOT=/path/out.png renders the window to a PNG after a moment, then quits.
        if (const auto path = juce::SystemStats::getEnvironmentVariable("GEDIT_SNAPSHOT", {}); path.isNotEmpty())
        {
            // GEDIT_SNAPSHOT_COMMANDS="Mixer,Insert Audio Track" runs menu commands first.
            // GEDIT_SNAPSHOT_COMMANDS_DELAY_MS runs them later (e.g. after tempo analysis).
            const auto commands = juce::SystemStats::getEnvironmentVariable("GEDIT_SNAPSHOT_COMMANDS", {});
            const auto commandsDelayMs = juce::jmax(
                0, juce::SystemStats::getEnvironmentVariable("GEDIT_SNAPSHOT_COMMANDS_DELAY_MS", "1500").getIntValue());
            if (commands.isNotEmpty())
                juce::Timer::callAfterDelay(
                    commandsDelayMs,
                    [this, commands]
                    {
                        if (auto* content = dynamic_cast<MainComponent*>(mainWindow->getContentComponent()))
                            content->invokeCommandsNamed(juce::StringArray::fromTokens(commands, ",", {}));
                    });
            // GEDIT_SNAPSHOT_WIZARD=<step> shows the stems setup wizard on that step.
            if (const auto step = juce::SystemStats::getEnvironmentVariable("GEDIT_SNAPSHOT_WIZARD", {});
                step.isNotEmpty())
                if (auto* content = mainWindow->getContentComponent())
                    snapshotWizard = snapshot::showWizard(*content, step);
            // GEDIT_SNAPSHOT_SETTINGS=models[:confirm] also saves Settings > Models as <name>-settings.png.
            if (const auto settingsPage = juce::SystemStats::getEnvironmentVariable("GEDIT_SNAPSHOT_SETTINGS", {});
                settingsPage.isNotEmpty())
                juce::Timer::callAfterDelay(500,
                                            [this, settingsPage]
                                            {
                                                if (auto* content =
                                                        dynamic_cast<MainComponent*>(mainWindow->getContentComponent()))
                                                    snapshot::showModelsSettings(*content, settingsPage);
                                            });
            // GEDIT_SNAPSHOT_DELAY_MS waits longer before the snapshot, for slow background work.
            const auto delayMs = juce::jmax(
                2500, juce::SystemStats::getEnvironmentVariable("GEDIT_SNAPSHOT_DELAY_MS", "2500").getIntValue());
            juce::Timer::callAfterDelay(
                delayMs,
                [this, path]
                {
                    if (auto* content = mainWindow->getContentComponent())
                    {
                        const auto image = content->createComponentSnapshot(content->getLocalBounds(), true, 2.0f);
                        juce::File out(path);
                        out.deleteFile();
                        if (auto stream = out.createOutputStream())
                            juce::PNGImageFormat().writeImageToStream(image, *stream);
                    }
                    for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
                        if (auto* settings =
                                dynamic_cast<ui::SettingsWindow*>(juce::TopLevelWindow::getTopLevelWindow(i));
                            settings != nullptr && settings->isVisible() && settings->getContentComponent() != nullptr)
                        {
                            const juce::File out(path);
                            snapshot::savePng(*settings->getContentComponent(),
                                              out.getSiblingFile(out.getFileNameWithoutExtension() + "-settings.png"));
                        }
                    // A dialog open at the time (e.g. opened by GEDIT_SNAPSHOT_COMMANDS)
                    // is saved next to it as <name>-dialog.png.
                    if (auto* modal = juce::Component::getCurrentlyModalComponent())
                    {
                        const auto image = modal->createComponentSnapshot(modal->getLocalBounds(), true, 2.0f);
                        const juce::File out(path);
                        const auto dialogFile = out.getSiblingFile(out.getFileNameWithoutExtension() + "-dialog.png");
                        dialogFile.deleteFile();
                        if (auto stream = dialogFile.createOutputStream())
                            juce::PNGImageFormat().writeImageToStream(image, *stream);
                    }
                    quit();
                });
        }
#endif
    }

    void anotherInstanceStarted(const juce::String& commandLine) override
    {
        if (mainWindow != nullptr)
            mainWindow->openFromCommandLine(commandLine);
    }
    void shutdown() override
    {
#if JUCE_DEBUG
        snapshotWizard = nullptr;
#endif
        mainWindow = nullptr;
    }
    void systemRequestedQuit() override
    {
        if (mainWindow == nullptr)
        {
            quit();
            return;
        }
        mainWindow->confirmClose([] { juce::JUCEApplication::getInstance()->quit(); });
    }

private:
    std::unique_ptr<MainWindow> mainWindow;
#if JUCE_DEBUG
    std::unique_ptr<ui::StemsSetupWizard> snapshotWizard; // GEDIT_SNAPSHOT_WIZARD only
#endif
};

} // namespace gedit::app

START_JUCE_APPLICATION(gedit::app::GEditStudioApplication)
