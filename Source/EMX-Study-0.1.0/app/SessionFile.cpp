// SPDX-License-Identifier: AGPL-3.0-only
#include "SessionFile.h"
#include <limits>
#include <cstring>

namespace studio {
namespace {
constexpr int magic = 0x31584945; // EIX1, little endian
constexpr int schema = 1;

// A stable field order, independent of padding, pointer width or compiler.
template<class IO>
void fields(emx::Session& s, IO& io) {
    io(s.tempo); io(s.tube); io(s.trim); io(s.slot);
    for (auto& m : s.mute) io(m);
    for (auto& p : s.patterns) {
        for (auto& row : p.steps) for (auto& b : row) io(b);
        for (auto& v : p.note) io(v);
        for (auto& v : p.gate) io(v);
        for (auto& v : p.level) io(v);
        for (auto& v : p.roll) io(v);
        for (auto& v : p.accent) io(v);
        io(p.rollType); io(p.strength);
        io(p.cutoff); io(p.resonance); io(p.drive); io(p.motion);
        io(p.lane.valid); io(p.lane.phase);
        for (auto& v : p.lane.points) io(v);
    }
}
struct Writer {
    juce::MemoryOutputStream& out;
    void operator()(int& i){out.writeInt(i);}
    void operator()(double& d){out.writeDouble(d);}
};
struct Reader {
    juce::MemoryInputStream& in;
    void operator()(int& i){i=in.readInt();}
    void operator()(double& d){d=in.readDouble();}
};
// Only for accidental file corruption. Validate every field separately.
std::uint32_t checksum(const void* ptr, size_t n) {
    std::uint32_t hash=2166136261u;
    auto b=static_cast<const std::uint8_t*>(ptr);
    while(n--) hash=(hash^*b++)*16777619u;
    return hash;
}
}
juce::MemoryBlock encode(const emx::Session& session) {
    juce::MemoryOutputStream stream;
    stream.writeInt(magic);
    stream.writeInt(schema);
    stream.writeInt(emx::soundRevision);
    auto copy=session;
    Writer write{stream};
    fields(copy,write);
    stream.writeInt(static_cast<int>(checksum(stream.getData(),stream.getDataSize())));
    return stream.getMemoryBlock();
}
bool decode(const juce::MemoryBlock& block, emx::Session& into) {
    static const auto expected=encode(emx::Session{}).getSize();
    if(block.getSize()!=expected) return false;
    juce::MemoryInputStream in(block,false);
    if(in.readInt()!=magic||in.readInt()!=schema||in.readInt()!=emx::soundRevision) return false;
    Reader read{in};
    emx::Session pending{};
    fields(pending,read);
    if(checksum(block.getData(),expected-4)!=std::uint32_t(in.readInt()) ||
       !in.isExhausted() || !emx::valid(pending)) return false;
    into=pending;
    return true;
}
bool readSession(const juce::File& path, emx::Session& into) {
    juce::MemoryBlock block;
    return path.getSize()>0&&path.getSize()<=4096&&path.loadFileAsData(block)&&decode(block,into);
}
bool writeSession(const juce::File& path, const emx::Session& s, bool simulateFailure) {
    if(!emx::valid(s) || !path.getParentDirectory().isDirectory()) return false;
    juce::TemporaryFile temp(path);
    auto data=encode(s);
    {
        juce::FileOutputStream stream(temp.getFile());
        if(!stream.openedOk()||!stream.write(data.getData(),data.getSize())) return false;
        stream.flush();
        if(stream.getStatus().failed()) return false;
    }
    emx::Session check;
    if(!readSession(temp.getFile(),check) || encode(check)!=data || simulateFailure) return false;
    return temp.overwriteTargetFileWithTemporary();
}
}
