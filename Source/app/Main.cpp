#include "MainComponent.h"

class Cr4pl4bsApp : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return CRL_PRODUCT_NAME; }
    const juce::String getApplicationVersion() override { return JUCE_APPLICATION_VERSION_STRING; }
    bool moreThanOneInstanceAllowed() override          { return false; }

    void initialise (const juce::String& commandLine) override
    {
        window = std::make_unique<Window> (getApplicationName());
        if (auto f = juce::File (commandLine.unquoted()); f.existsAsFile() && f.hasFileExtension ("cr4pl4bs"))
            if (auto* mc = dynamic_cast<ui::MainComponent*> (window->getContentComponent())) mc->loadProjectFile (f);
    }
    void shutdown() override { window.reset(); }
    void systemRequestedQuit() override { quit(); }

    class Window : public juce::DocumentWindow
    {
    public:
        explicit Window (const juce::String& name)
            : DocumentWindow (name, juce::Colour (0xff0f1012), DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar (true);
            setContentOwned (new ui::MainComponent(), true);
            setResizable (true, true);
            setResizeLimits (1200, 760, 4000, 3000);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }
        void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
    };
private:
    std::unique_ptr<Window> window;
};

START_JUCE_APPLICATION (Cr4pl4bsApp)
