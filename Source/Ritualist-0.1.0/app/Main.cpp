#include "Actions.h"
#include "View.h"
#include "Check.h"

namespace stamp {
struct Scaled:Component {
    Station station;
    Scaled(){addAndMakeVisible(station);setSize(W,H);}
    void resized()override{
        const float scale=std::min(getWidth()/float(W),getHeight()/float(H));
        if(scale>0)station.setTransform(AffineTransform::scale(scale));
    }
};
class Window final:public DocumentWindow {
public:
    Window():DocumentWindow("RITUALIST   /   Esoteric Instruments     0.1.0",ui::base,closeButton|minimiseButton){
        setUsingNativeTitleBar(true);
        auto* body=new Scaled;
        setContentOwned(body,true);setResizable(true,false);
        setResizeLimits(roundToInt(W*.65),roundToInt(H*.65),W*2,H*2);
        getConstrainer()->setFixedAspectRatio(double(W)/H);
        auto area=Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
        double scale=std::min({1.,double(area.getWidth()-28)/W,double(area.getHeight()-66)/H});
        centreWithSize(roundToInt(W*scale),roundToInt(H*scale));
        setVisible(true);body->station.grabKeyboardFocus();
    }
    void closeButtonPressed()override{JUCEApplication::getInstance()->systemRequestedQuit();}
};
class App final:public JUCEApplication {
    std::unique_ptr<Window> window;
    std::unique_ptr<Check> test;
    ScopedMessageBox confirmation;
public:
    const String getApplicationName()override{return "Ritualist";}
    const String getApplicationVersion()override{return "0.1.0";}
    bool moreThanOneInstanceAllowed()override{return true;}
    void initialise(const String&)override{
        auto args=getCommandLineParameterArray();
        if(args.size()==2&&args[0]=="--check"&&args[1].startsWith("docs/logs/")&&!args[1].contains("..")){
            test=std::make_unique<Check>(File::getCurrentWorkingDirectory().getChildFile(args[1]));
            test->start();
        }else window=std::make_unique<Window>();
    }
    void systemRequestedQuit()override{
        if(!window){quit();return;}
        auto& desk=static_cast<Scaled*>(window->getContentComponent())->station;
        desk.finishNumber(true);desk.stop();
        if(!desk.dirty){quit();return;}
        confirmation=AlertWindow::showScopedAsync(MessageBoxOptions{}
            .withTitle("Save this pattern?").withMessage("Keep the steps, edits and links to your WAVs before closing RITUALIST.")
            .withButton("Save...",1).withButton("Discard",2).withButton("Cancel",0).withAssociatedComponent(window.get()),
            [s=Component::SafePointer<Station>(&desk)](int id){
                if(s&&id==1)s->choose(2,true);
                else if(id==2)JUCEApplication::quit();
            });
    }
    void shutdown()override{window.reset();test.reset();}
};
}
START_JUCE_APPLICATION(stamp::App)
