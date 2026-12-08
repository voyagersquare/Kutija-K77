#include <juce_gui_extra/juce_gui_extra.h>
#include "KutijaAssets.h"
#include "UI/MainComponent.h"

class KutijaK77Application : public juce::JUCEApplication {
public:
    const juce::String getApplicationName() override    { return "Kutija K-77"; }
    const juce::String getApplicationVersion() override { return "1.9.0"; }
    bool moreThanOneInstanceAllowed() override          { return true; }

    void initialise(const juce::String&) override {
        mainWindow_ = std::make_unique<MainWindow>(getApplicationName());
    }

    void shutdown() override {
        mainWindow_.reset();
    }

    void systemRequestedQuit() override {
        quit();
    }

private:
    class MainWindow : public juce::DocumentWindow {
    public:
        explicit MainWindow(juce::String name)
            : DocumentWindow(name, juce::Colour::fromRGB(16, 17, 19), DocumentWindow::allButtons) {
            setUsingNativeTitleBar(true);
            auto appIcon = juce::ImageCache::getFromMemory(
                KutijaAssets::app_icon_png, KutijaAssets::app_icon_pngSize);
            if (appIcon.isValid()) {
                setIcon(appIcon);
            }
            setContentOwned(new k77::MainComponent(), true);
            setResizable(true, true);
            setResizeLimits(760, 556, 2400, 1680);
            centreWithSize(getWidth(), getHeight());
            setVisible(true);
        }

        void closeButtonPressed() override {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }
    };

    std::unique_ptr<MainWindow> mainWindow_;
};

START_JUCE_APPLICATION(KutijaK77Application)
