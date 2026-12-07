/*
 * GEdit Studio - an open-source editor for making DJ edits.
 * Copyright (C) 2026 James Gibbons
 *
 * Author:   James Gibbons
 * Created:  2026-12-07
 * Modified: 2026-12-07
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

#include <juce_gui_extra/juce_gui_extra.h>

namespace gedit::app
{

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
                content->loadFile(f);
                return;
            }
        }
    }

private:
    MainComponent* content = nullptr; // owned by the window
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
            juce::Timer::callAfterDelay(2500,
                                        [this, path]
                                        {
                                            if (auto* content = mainWindow->getContentComponent())
                                            {
                                                const auto image = content->createComponentSnapshot(
                                                    content->getLocalBounds(), true, 2.0f);
                                                juce::File out(path);
                                                out.deleteFile();
                                                if (auto stream = out.createOutputStream())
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
    void shutdown() override { mainWindow = nullptr; }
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
};

} // namespace gedit::app

START_JUCE_APPLICATION(gedit::app::GEditStudioApplication)
