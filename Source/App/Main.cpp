#include "MainComponent.h"

#include <juce_gui_extra/juce_gui_extra.h>

namespace gedit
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

    /** Load the first existing audio file named on a command line (or passed by the OS). */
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
            juce::Timer::callAfterDelay(2500, [this, path]
            {
                if (auto* content = mainWindow->getContentComponent())
                {
                    const auto image = content->createComponentSnapshot(content->getLocalBounds(), true, 2.0f);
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
    void systemRequestedQuit() override { quit(); }

private:
    std::unique_ptr<MainWindow> mainWindow;
};

} // namespace gedit

START_JUCE_APPLICATION(gedit::GEditStudioApplication)
