// SPDX-License-Identifier: AGPL-3.0-only
#include "SessionFile.h"
#include <limits>
#include <cstring>

namespace studio {
namespace {
constexpr int magic = 0x31584945; // EIX1, little endian
constexpr int schema = 2;
constexpr size_t legacyBytes = 1224;
constexpr size_t ceiling = 4096;

// A stable field order, independent of padding, pointer width or compiler.
template<class IO>
void fields(emx::Session& s, IO& io, bool legacy=false) {
    io(s.tempo); io(s.tube); io(s.trim); io(s.slot);
    for (int i=0;i<(legacy?4:6);++i) io(s.mute[i]);
    for (auto& p : s.patterns) {
        // V1 placed its accent row directly after S1. Keep D2 and S2 silent.
        for(int i=0;i<(legacy?5:7);++i)
            for(auto& b : p.steps[legacy&&i==4?int(emx::Accent):i]) io(b);
        for (auto& v : p.note) io(v);
        for (auto& v : p.gate) io(v);
        for (int i=0;i<(legacy?4:6);++i) io(p.level[i]);
        for (int i=0;i<(legacy?3:5);++i) io(p.roll[i]);
        for (int i=0;i<(legacy?3:5);++i) io(p.accent[i]);
        io(p.rollType); io(p.strength);
        io(p.cutoff); io(p.resonance); io(p.drive); io(p.motion);
        io(p.lane.valid); io(p.lane.phase);
        for (auto& v : p.lane.points) io(v);
        if(!legacy){
            for(auto& v : p.note2) io(v);
            for(auto& v : p.gate2) io(v);
            io(p.cutoff2);io(p.resonance2);io(p.drive2);io(p.kickBody);
        }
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
    static const auto currentBytes=encode(emx::Session{}).getSize();
    const bool legacy=block.getSize()==legacyBytes;
    const auto expected=legacy?legacyBytes:currentBytes;
    if(block.getSize()!=expected) return false;
    juce::MemoryInputStream in(block,false);
    if(in.readInt()!=magic||in.readInt()!=(legacy?1:schema)||in.readInt()!=emx::soundRevision) return false;
    Reader read{in};
    emx::Session pending{};
    fields(pending,read,legacy);
    if(checksum(block.getData(),expected-4)!=std::uint32_t(in.readInt()) ||
       !in.isExhausted() || !emx::valid(pending)) return false;
    into=pending;
    return true;
}
bool readSession(const juce::File& path, emx::Session& into) {
    juce::MemoryBlock block;
    juce::FileInputStream in(path);
    if(!in.openedOk()||in.getTotalLength()<=0||in.getTotalLength()>ceiling)return false;
    in.readIntoMemoryBlock(block,int(ceiling)+1);
    return in.getStatus().wasOk()&&in.isExhausted()&&decode(block,into);
}
bool writeSession(const juce::File& path, const emx::Session& s, bool simulateFailure) {
    if(!emx::valid(s) || !path.getParentDirectory().isDirectory()) return false;
    // Never migrate in place, including when a legacy document is damaged.
    if(path.exists()){
        juce::FileInputStream previous(path);
        if(!previous.openedOk() || previous.readInt()!=magic || previous.readInt()!=schema)
            return false;
    }
    juce::TemporaryFile temp(path);
    auto data=encode(s);
    if(data.getSize()>ceiling)return false;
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
