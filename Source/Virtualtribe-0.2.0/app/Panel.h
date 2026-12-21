// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include "Runtime.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <vector>
namespace studio {
class Panel final : public juce::Component, private juce::Timer {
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
    void requestClose();
    bool dirty() const;
    static constexpr int designWidth=1120,designHeight=738;
    void tickForTest(){timerCallback();}
private:
    friend struct Diagnostics;
    bool saveTo(const juce::File&,const emx::Session&,std::uint64_t revision);
    bool openFrom(const juce::File&);
    using Rect=juce::Rectangle<float>;
    enum class Action{Control,Part,Step,Select,Mode,Audio,Session,Mark};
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
    int hit(juce::Point<float>) const;
    void submit(emx::Command);
    void message(const juce::String&);
    void audioMenu();
    void mark();
    void offerReport(bool quitting);
    void saveReport(bool quitting);
    bool writeReport(const juce::File&);
    void sessionMenu();
    void confirm(std::function<void()>);
    void save(std::function<void()> after={});
    void load();
    void install(const emx::Session&,juce::String);
    void untilStopped(std::function<void()>);
    void finishDrag();
    Runtime& runtime;
    std::vector<Hit> hits;
    int part=emx::Bass,focusStep=0,hover=-1;
    bool edit=true;
    std::optional<Hit> drag;
    int initialValue=0;
    float originY=0;
    bool dragged=false;
    juce::String info, title="Response";
    double messageUntil=0;
    std::uint64_t saved=0, seenRejects=0;
    std::unique_ptr<juce::FileChooser> chooser;
    std::function<void()> whenStopped;
    bool confirming=false;
};
int runChecks(const juce::File&);
}
