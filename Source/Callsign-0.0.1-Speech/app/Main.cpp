// SPDX-License-Identifier: AGPL-3.0-only
#include "Panel.h"
#include <memory>
namespace callsign {
using namespace juce;
struct Window final : DocumentWindow {
    Window():DocumentWindow("Callsign  /  Esoteric Instruments",Colour(0xff171c1b),allButtons){
        setUsingNativeTitleBar(true);
        setResizable(true,true);
        setResizeLimits(773,492,2580,1640);
        setContentOwned(new Panel(false),true);
        auto area=Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
        double k=std::min({1.,double(area.getWidth()-28)/Panel::W,double(area.getHeight()-66)/Panel::H});
        centreWithSize(int(Panel::W*k),int(Panel::H*k));
        setVisible(true);getContentComponent()->grabKeyboardFocus();
    }
    void closeButtonPressed() override {JUCEApplication::getInstance()->systemRequestedQuit();}
};
struct App final:JUCEApplication{
    std::unique_ptr<Window> win;
    const String getApplicationName() override{return "Callsign";}
    const String getApplicationVersion() override{return "0.0.1";}
    bool moreThanOneInstanceAllowed() override{return true;}
    void initialise(const String&) override{
        auto a=getCommandLineParameterArray();
        if(a.size()==2&&a[0]=="--check"){
            auto dir=File::getCurrentWorkingDirectory().getChildFile(a[1]);
            MessageManager::callAsync([this,dir]{setApplicationReturnValue(Panel::checks(dir));quit();});return;
        }
        win=std::make_unique<Window>();
    }
    void shutdown() override{win.reset();}
    void systemRequestedQuit() override{quit();}
    void anotherInstanceStarted(const String&) override{}
};
}
START_JUCE_APPLICATION(callsign::App)
