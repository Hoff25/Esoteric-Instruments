#include "PanelView.h"


namespace desktop {
class Window final : public DocumentWindow {
public:
    Window() : DocumentWindow("FEEDBACK MATRIX   /   0.1.1",dark,closeButton | minimiseButton,false) {
        setUsingNativeTitleBar(true);
        setContentOwned(new PanelView(),true);
        setResizable(true,false);
        setResizeLimits(720,443,2400,1476);
        if (auto* limits = getConstrainer()) limits->setFixedAspectRatio(double(PanelView::width)/PanelView::height);
    }
    void present() {
        float zoom = 1;
        if (auto* display = Desktop::getInstance().getDisplays().getPrimaryDisplay())
            zoom = std::clamp(std::min((display->userArea.getWidth()-60.f)/PanelView::width,
                                      (display->userArea.getHeight()-100.f)/PanelView::height),.6f,1.f);
        centreWithSize(roundToInt(PanelView::width*zoom),roundToInt(PanelView::height*zoom));
        addToDesktop();
        setVisible(true);
        getContentComponent()->grabKeyboardFocus();
    }
    void closeButtonPressed() override { JUCEApplication::getInstance()->systemRequestedQuit(); }
};

inline std::unique_ptr<Window> startupWindow(const StringArray& args) {
    if (!args.isEmpty() && args[0] == "--offline-check") return {};
    return std::make_unique<Window>();
}
} // namespace desktop

#include "../tests/Offline.h"

namespace desktop {
class Application final : public JUCEApplication {
public:
    const String getApplicationName() override { return "FEEDBACK MATRIX"; }
    const String getApplicationVersion() override { return "0.1.1"; }
    void initialise(const String&) override {
        const auto args = getCommandLineParameterArray();
        window = startupWindow(args);
        if (!window) {
            setApplicationReturnValue(args.size()==2 && File::isAbsolutePath(args[1])
                                      ? offlineCheck(File(args[1])) : 2);
            quit();
            return;
        }
        window->present();
    }
    void shutdown() override { window.reset(); }
private:
    std::unique_ptr<Window> window;
};
} // namespace desktop

START_JUCE_APPLICATION(desktop::Application)
