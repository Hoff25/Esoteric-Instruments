#pragma once
#include "Core.h"
#include <juce_audio_formats/juce_audio_formats.h>
namespace slicer {
using juce::File;
using juce::String;
Source read(const File&);
void write(const File&,const Audio&);
void exportResult(const File&,const Mix&,bool loop=false);
void storeTrace(const File&,const Trace&);
std::shared_ptr<const Trace> loadTrace(const File&);
std::shared_ptr<const Trace> sweep();
}
