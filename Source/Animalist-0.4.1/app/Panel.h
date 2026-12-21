// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Runtime.h"
#include "Identity.h"
#include "Fill.h"
#include "Demo.h"
#include <future>
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <vector>
namespace studio {
using emx::after16;
class Panel final : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer {
public:
    explicit Panel(Runtime&, bool automatic=true);
    ~Panel() override;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&,const juce::MouseWheelDetails&) override;
    bool keyPressed(const juce::KeyPress&) override;
    bool isInterestedInFileDrag(const juce::StringArray&) override;
    void filesDropped(const juce::StringArray&,int x,int y) override;
    void requestClose();
    bool dirty() const;
    static constexpr int designWidth=1120,designHeight=738;
    static constexpr int canopyId=7;
    int headerHeight() const noexcept {return theme==canopyId?104:0;}
    int layoutHeight() const noexcept {return designHeight+headerHeight();}
    void tickForTest(){timerCallback();}
private:
    friend struct Diagnostics;
    bool saveTo(const juce::File&,const emx::Session&,std::uint64_t revision);
    bool openFrom(const juce::File&);
    using Rect=juce::Rectangle<float>;
    enum class Action{Control,Part,Step,Select,Mode,Menu,Mark,Tool,Setting};
    struct Hit{
        Rect rect;
        Action action;
        emx::Command command;
        juce::String tip;
        int low=0,high=0,delta=0;
        bool variable=false;
    };
    void timerCallback() override;
    float scale() const;
    float controlsTop(float k) const {return (getHeight()-layoutHeight()*k)*.5f+headerHeight()*k;}
    int hit(juce::Point<float>) const;
    void submit(emx::Command);
    void message(const juce::String&);
    void audioMenu(int setting);
    void mark();
    void offerReport(bool quitting);
    void saveReport(bool quitting);
    bool writeReport(const juce::File&);
    // The drawer has a distinct hit map. No gesture passes through to the sequencer.
    enum MenuPage {SessionPage, ExportPage, AudioPage, ThemePage, HelpPage, StartPage, PresetPage, GuidePage, KeysPage, ClosedPage};
    enum MenuItem {Dismiss,Go,NewBlank,NewAfter,NewResponse,NewRelay,OpenItem,SaveItem,SaveCopy,Recent,ClearLog,
                   PickTheme,AudioConfig,AudioRetry,AudioOff,ChooseExport,BarCount,FxTail,RunExport,ShowExport,Lesson,ReportItem,NewForest,OpenPanel};
    MenuPage menuPage=ClosedPage;
    int menuFocus=-1, theme=canopyId, lessonId=0, exportMode=0, exportBars=4;
    bool exportTail=false;
    juce::File preferenceFile,document,lastExport;
    juce::MemoryBlock documentImage;
    juce::StringArray recents;
    std::future<juce::String> renderJob;
    juce::File renderTarget;
    void showMenu(MenuPage);
    void dispatchMenu(int item,int index=0);
    void paintMenu(juce::Graphics&);
    bool drawerKey(const juce::KeyPress&);
    void restorePreferences();
    void persistPreferences();
    void rememberFile(const juce::File&,juce::MemoryBlock);
    bool quickSaveReady() const;
    void chooseExport();
    void checkExport();
    void beginExport(juce::File,int,int,bool,emx::Session,Bank);
    void confirm(std::function<void()>);
    void save(std::function<void()> after={},bool asCopy=false);
    void load();
    void install(const emx::Session&,juce::String,Bank bank={});
    void untilStopped(std::function<void()>);
    void finishDrag();
    enum Tool {Tab=1,Page,SetEnd,PinMode,Algorithm,From,To,First,Last,Spacing,Count,Low,High,Landing,
               Replace,Try,Apply,Clear,Teach,ReplyLive,FreezeLive,SourcePart,Pick,Import,Listen,Assign,ThrowOnce,Variant,MeetStep,MeetLimit,MeetArm,
               Workspace,VoiceSelect,VoiceSource,VoiceImport,UseKick};
    void tool(emx::Command);
    void moveControl(const Hit&,emx::Command);
    void studioTick();
    static juce::String liveCue(const emx::Snapshot&);
    void suggest(bool reroll);
    void resetRange();
    void selectPart(int);
    void clearIdea(bool notify=true);
    void import(const juce::File&,int);
    void choose(int target=-1);
    void soundMenu();
    void voiceMenu();
    void switchPage(int);
    void sourceMenu();
    void readFile();
    int selectedSource() const;
    juce::String sourceName(int) const;
    struct Loaded {std::shared_ptr<const Asset> asset;juce::String error;};
    std::future<Loaded> importing;
    static constexpr int voiceTarget=emx::firstStream; // UI-only WAV destinations. Never drum indices.
    static constexpr bool devicesOpen=animal;
    int panelPage=0,lastFeedback=42;
    int deviceVoice=0;
    int importPart=-1, importSlot=0, importId=-1, importSource=-1;
    std::uint64_t sessionSerial=0, importSerial=0;
    int page=0, tab=0, lastSlot=0, picked=-1, throwPart=-1;
    int algo=0, variant=0, drawSeed=157;
    int meetStep=0, meetBars=8;
    bool endMode=false,pinMode=false;
    emx::FillRequest request{};
    std::optional<emx::Command> idea;
    std::optional<emx::Row> lessons[6];
    int sentBar=-1;
    std::uint64_t sentRun=0;
    Runtime& runtime;
    std::vector<Hit> hits;
    int part=emx::Bass,focusStep=0,hover=-1;
    bool edit=true;
    std::optional<Hit> drag;
    int initialValue=0;
    float originY=0;
    bool dragged=false;
    juce::String info, title="After 16";
    double messageUntil=0;
    std::uint64_t saved=0, seenRejects=0;
    std::unique_ptr<juce::FileChooser> chooser;
    std::function<void()> whenStopped;
    bool confirming=false;
};
int runChecks(const juce::File&);
int runSaveChecks(const juce::File&);
int runThemeChecks(const juce::File&);
}
