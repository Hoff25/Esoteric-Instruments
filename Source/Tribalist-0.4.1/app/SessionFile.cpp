// SPDX-License-Identifier: AGPL-3.0-only
#include "SessionFile.h"
#include "Devices.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace studio {
namespace {
constexpr int magic = 0x31584945; // EIX1, little endian
constexpr int schema = 6;
constexpr size_t legacyBytes = 1224;
constexpr size_t sixBytes=1824, baseBytes=9812; // includes asset count and checksum in v3
static_assert(emx::KCount==8 && emx::VCount==19 && emx::FCount==4,
              "Changing the device field layout requires a new session schema");
constexpr size_t deviceBytes=baseBytes+2*4*(8+2*19+2+4);
static_assert(emx::streamCount==4,"A changed stream count requires a new schema");
constexpr size_t streamBytes=deviceBytes+4*(5+2*(2*19+2+4));
constexpr int maxAssets=16; // (four drums + four streams) x two patterns
constexpr int nameLimit=1024, maxRate=192000, seconds=8;
constexpr size_t masterBytes=streamBytes+4*(1+emx::MasterCount);
constexpr size_t ceiling=masterBytes+maxAssets*(16+nameLimit+maxRate*seconds*4);

// Keep unedited device defaults byte-compatible with 0.3.1. Compare individual
// controls, including inactive ones, so silent patch edits also survive a save.
bool defaultDevices(const emx::Devices& d){
    constexpr emx::Devices init{};
    return std::equal(std::begin(d.kick),std::end(d.kick),init.kick) &&
           std::equal(std::begin(d.voice[0]),std::end(d.voice[0]),init.voice[0]) &&
           std::equal(std::begin(d.voice[1]),std::end(d.voice[1]),init.voice[1]) &&
           std::equal(std::begin(d.hits),std::end(d.hits),init.hits) &&
           std::equal(std::begin(d.field),std::end(d.field),init.field);
}
int writeVersion(const emx::Session& s){
    if(s.instrument!=emx::Platform)return schema;
    for(auto m:s.streamMute) if(m)return 5;
    int version=3;
    constexpr emx::Devices defaults{};
    for(const auto& p:s.patterns){
        const auto& d=p.devices;
        for(const auto& v:d.voice)if(v[emx::VSource]>=3&&v[emx::VSource]<emx::userBase)return 5;
        for(auto n:d.cycle)if(n!=16)return 5;
        for(int i=2;i<emx::streamCount;++i)
            if(d.hits[i]||!std::equal(std::begin(d.voice[i]),std::end(d.voice[i]),defaults.voice[i]))return 5;
        if(!defaultDevices(d))version=4;
    }
    return version;
}
int documentVersion(const juce::MemoryBlock& validated){
    const auto* bytes=static_cast<const unsigned char*>(validated.getData());
    return int(juce::ByteOrder::littleEndianInt(bytes+4));
}

// A stable field order, independent of padding, pointer width or compiler.
template<class IO>
void fields(emx::Session& s, IO& io, int version) {
    const bool legacy=version==1;
    const int steps=version<3?16:64;
    if(version>=6){io(s.instrument);for(auto& v:s.master.value)io(v);}
    io(s.tempo); io(s.tube); io(s.trim); io(s.slot);
    for (int i=0;i<(legacy?4:6);++i) io(s.mute[i]);
    if(version>=5)for(auto& mute:s.streamMute)io(mute);
    for (auto& p : s.patterns) {
        // V1 placed its accent row directly after S1. Keep D2 and S2 silent.
        for(int i=0;i<(legacy?5:7);++i)
            for(int j=0;j<steps;++j) io(p.steps[legacy&&i==4?int(emx::Accent):i][j]);
        for(int j=0;j<steps;++j) io(p.note[j]);
        for(int j=0;j<steps;++j) io(p.gate[j]);
        for (int i=0;i<(legacy?4:6);++i) io(p.level[i]);
        for (int i=0;i<(legacy?3:5);++i) io(p.roll[i]);
        for (int i=0;i<(legacy?3:5);++i) io(p.accent[i]);
        io(p.rollType); io(p.strength);
        io(p.cutoff); io(p.resonance); io(p.drive); io(p.motion);
        io(p.lane.valid); io(p.lane.phase);
        for (auto& v : p.lane.points) io(v);
        if(!legacy){
            for(int j=0;j<steps;++j) io(p.note2[j]);
            for(int j=0;j<steps;++j) io(p.gate2[j]);
            io(p.cutoff2);io(p.resonance2);io(p.drive2);io(p.kickBody);
        }
        if(version>=3){
            for(int i=0;i<6;++i){
                io(p.length[i]); io(p.division[i]); io(p.seed[i]); io(p.method[i]);
                for(auto& pin:p.pin[i]) io(pin);
                auto& a=p.sound[i];
                io(a.source); io(a.pitch); io(a.first); io(a.last); io(a.fade); io(a.gain);
                io(a.insert); io(a.amount); io(a.delay); io(a.room);
            }
            io(p.delaySteps); io(p.size);
        }
        if(version>=4){
            auto& d=p.devices;
            for(auto& k:d.kick) io(k);
            const int count=version==4?2:emx::streamCount;
            for(int j=0;j<count;++j) for(auto& v:d.voice[j])io(v);
            for(int j=0;j<count;++j)io(d.hits[j]);
            if(version>=5)for(auto& length:d.cycle)io(length);
            for(auto& v:d.field) io(v);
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

bool used(const emx::Session& s,int slot){
    for(const auto& p:s.patterns){
        for(const auto& a:p.sound)
            if(a.source==slot+emx::userBase) return true;
        for(const auto& voice:p.devices.voice)
            if(voice[emx::VSource]==slot+emx::userBase) return true;
    }
    return false;
}
bool bounds(int rate,size_t frames){
    return rate>=8000 && rate<=maxRate && frames>0 && frames<=size_t(seconds*rate);
}
bool validName(const juce::String& name){
    return name.isNotEmpty() && name.getNumBytesAsUTF8()<=nameLimit &&
           !name.containsAnyOf("\\/:\r\n\t");
}
bool validSample(float x){return std::isfinite(x) && std::abs(x)<=1.0f;}

juce::MemoryBlock pack(const emx::Session& session,const Bank* bank,int minimumVersion=3){
    for(const auto& p:session.patterns) if(!emx::validDevices(p.devices)) return {};
    for(int mute:session.streamMute)if(mute<0||mute>1)return {};
    const int version=std::max(minimumVersion,writeVersion(session));
    juce::MemoryOutputStream stream;
    stream.writeInt(magic);
    stream.writeInt(version);
    stream.writeInt(emx::soundRevision);
    auto copy=session;
    Writer write{stream};
    fields(copy,write,version);
    int count=0;
    if(bank) for(int i=0;i<emx::userCount;++i) count+=used(session,i);
    stream.writeInt(count);
    if(bank) for(int i=0;i<emx::userCount;++i){
        if(!used(session,i)) continue;
        const auto& a=(*bank)[i];
        if(!a || !validName(a->name) || !bounds(a->rate,a->pcm.size())) return {};
        stream.writeInt(i);
        stream.writeInt(a->rate);
        stream.writeInt(int(a->pcm.size()));
        const auto n=a->name.getNumBytesAsUTF8();
        stream.writeInt(int(n));
        stream.write(a->name.toRawUTF8(),n);
        for(float x:a->pcm){
            if(!validSample(x)) return {};
            stream.writeFloat(x);
        }
    }
    stream.writeInt(static_cast<int>(checksum(stream.getData(),stream.getDataSize())));
    return stream.getMemoryBlock();
}

bool unpack(const juce::MemoryBlock& block,emx::Session& into,Bank* bank,bool currentOnly=false){
    const auto n=block.getSize();
    if(n<legacyBytes || n>ceiling) return false;
    juce::MemoryInputStream in(block,false);
    if(in.readInt()!=magic) return false;
    const int version=in.readInt();
    if(version<1 || version>schema || (currentOnly && version<3) ||
       (version==1 && n!=legacyBytes) || (version==2 && n!=sixBytes) ||
       (version==3 && n<baseBytes) || (version==4 && n<deviceBytes) || (version==5 && n<streamBytes) || (version==6 && n<masterBytes) ||
       in.readInt()!=emx::soundRevision) return false;
    const auto* raw=static_cast<const char*>(block.getData());
    if(checksum(raw,n-4)!=juce::ByteOrder::littleEndianInt(raw+n-4)) return false;
    Reader read{in};
    emx::Session pending{};
    fields(pending,read,version);
    if(!emx::valid(pending) || writeVersion(pending)>std::max(version,3)) return false;
    for(const auto& p:pending.patterns) if(!emx::validDevices(p.devices)) return false;
    Bank assets{};
    const int count=version>=3?in.readInt():0;
    if(count<0 || count>(version>=5?maxAssets:version==4?12:8) || (!bank && count)) return false;
    for(int k=0;k<count;++k){
        if(in.getNumBytesRemaining()<20) return false;
        const int slot=in.readInt(),rate=in.readInt(),frames=in.readInt(),len=in.readInt();
        if(slot<0 || slot>=emx::userCount || assets[slot] || !used(pending,slot) ||
           !bounds(rate,frames) || len<1 || len>nameLimit ||
           in.getNumBytesRemaining()<len+frames*4+4) return false;
        const auto* text=raw+in.getPosition();
        if(std::memchr(text,0,len) || !juce::CharPointer_UTF8::isValidString(text,len)) return false;
        auto a=std::make_shared<Asset>();
        a->name=juce::String::fromUTF8(text,len);
        if(!validName(a->name) || a->name.getNumBytesAsUTF8()!=size_t(len) ||
           std::memcmp(a->name.toRawUTF8(),text,len)) return false;
        in.skipNextBytes(len);
        a->rate=rate;
        a->pcm.resize(frames);
        for(auto& x:a->pcm){
            x=in.readFloat();
            if(!validSample(x)) return false;
        }
        assets[slot]=std::move(a);
    }
    if(in.getNumBytesRemaining()!=4) return false;
    // Never inherit a stale binding from the previous session for an unresolved ID.
    if(bank) *bank=std::move(assets);
    into=pending;
    return true;
}

bool boundedRead(const juce::File& path,size_t limit,juce::MemoryBlock& data){
    juce::FileInputStream in(path);
    const auto n=in.getTotalLength();
    if(!in.openedOk() || n<=0 || size_t(n)>limit) return false;
    data.setSize(size_t(n));
    return in.read(data.getData(),int(n))==n && in.isExhausted() && in.getStatus().wasOk();
}
} // namespace

juce::MemoryBlock encode(const emx::Session& s){return pack(s,nullptr);}
bool decode(const juce::MemoryBlock& data,emx::Session& into){return unpack(data,into,nullptr);}
bool readSession(const juce::File& path,emx::Session& into){
    juce::MemoryBlock data;
    return boundedRead(path,ceiling,data) && decode(data,into);
}
bool readSession(const juce::File& path,emx::Session& into,Bank& bank,juce::MemoryBlock* opened){
    juce::MemoryBlock data;
    if(!boundedRead(path,ceiling,data)||!unpack(data,into,&bank))return false;
    if(opened){
        if(documentVersion(data)>=3)*opened=std::move(data);
        else opened->reset(); // Older documents always require a separate destination.
    }
    return true;
}
bool documentMatches(const juce::File& f,const juce::MemoryBlock& expected){
    juce::MemoryBlock now;
    return expected.getSize()>=baseBytes && boundedRead(f,ceiling,now) && now==expected;
}
bool writeSession(const juce::File& path,const emx::Session& s,bool simulateFailure){
    return writeSession(path,s,Bank{},simulateFailure);
}
bool writeSession(const juce::File& path,const emx::Session& s,const Bank& bank,bool simulateFailure,
                  void (*beforePublish)(const juce::File&),const juce::MemoryBlock* expected,
                  juce::MemoryBlock* written,juce::String* trouble){
    if(!emx::valid(s) || !path.getParentDirectory().isDirectory()) return false;
    // Only overwrite intact current documents. Never migrate legacy files in place.
    const auto conflict=[&]{
        if(trouble)*trouble="Session changed on disk. Save as a new file to keep both versions.";
        return false;
    };
    juce::MemoryBlock previous;
    const bool replacing=path.exists();
    int minimumVersion=3;
    if(replacing){
        emx::Session old;
        Bank assets;
        if(!boundedRead(path,ceiling,previous) || (expected && previous!=*expected))return conflict();
        if(!unpack(previous,old,&assets,true))return false;
        // Keep the adopted schema, even during a temporary reset of all devices.
        minimumVersion=documentVersion(previous);
        if(minimumVersion<writeVersion(s) || old.instrument!=s.instrument){
            if(trouble)*trouble="This edit needs a newer session format. Use Save As to preserve the original.";
            return false;
        }
    }else if(expected)return conflict();
    auto data=pack(s,&bank,minimumVersion);
    if(data.getSize()<baseBytes || data.getSize()>ceiling) return false;
    juce::TemporaryFile temp(path);
    {
        juce::FileOutputStream stream(temp.getFile());
        if(!stream.openedOk() || !stream.write(data.getData(),data.getSize())) return false;
        stream.flush();
        if(stream.getStatus().failed()) return false;
    }
    emx::Session check;
    Bank assets;
    if(!readSession(temp.getFile(),check,assets) || pack(check,&assets,minimumVersion)!=data || simulateFailure)
        return false;
    if(beforePublish)beforePublish(path);
    const auto target=path.getFullPathName(), source=temp.getFile().getFullPathName();
    if(!replacing){
        // A new name may already be occupied by the time the temporary file is ready.
        if(!MoveFileW(source.toWideCharPointer(),target.toWideCharPointer()))
            return path.exists()?conflict():false;
    }else{
        // Deny in-place writers while comparing and publishing. Allow the atomic rename.
        // Keep the displaced bytes until their identity has been confirmed, even if a
        // competing rename won the final gap between checking and replacing the path.
        const auto backup=path.getSiblingFile("Recovered-"+juce::Uuid().toString()+".emxstudy");
        const auto bname=backup.getFullPathName();
        struct Lock {
            HANDLE h;
            ~Lock(){if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);}
        } guard{CreateFileW(target.toWideCharPointer(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,
                          nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr)};
        if(guard.h==INVALID_HANDLE_VALUE || !documentMatches(path,previous))return conflict();
        if(!ReplaceFileW(target.toWideCharPointer(),source.toWideCharPointer(),bname.toWideCharPointer(),
                         0,nullptr,nullptr)){
            if(backup.exists()){
                if(!path.exists())MoveFileW(bname.toWideCharPointer(),target.toWideCharPointer());
                if(backup.exists()&&trouble)*trouble="Save interrupted. Original retained as "+backup.getFileName();
            }
            return false;
        }
        if(!documentMatches(backup,previous)){
            if(trouble)*trouble="Another save raced this one. Check "+backup.getFileName()+" before continuing.";
            return false;
        }
        // Only the verified, unchanged predecessor can be removed.
        DeleteFileW(bname.toWideCharPointer());
    }
    if(written)*written=std::move(data);
    return true;
}

std::shared_ptr<const Asset> loadWave(const juce::File& path,juce::String& error){
    juce::MemoryBlock data;
    error="Unreadable WAV or over 16 MiB";
    if(!boundedRead(path,16*1024*1024,data)) return {};
    error="Malformed or truncated WAV";
    const auto* raw=static_cast<const unsigned char*>(data.getData());
    const auto n=data.getSize();
    auto u32=[](const void* p){return juce::ByteOrder::littleEndianInt(p);};
    auto u16=[](const void* p){return juce::ByteOrder::littleEndianShort(p);};
    if(n<12 || std::memcmp(raw,"RIFF",4) || std::memcmp(raw+8,"WAVE",4)) return {};
    // Some dialogue WAVs account for an alignment byte after the final
    // odd-sized VDAT chunk but omit the physical pad. Never relax audio size.
    const bool advertisedPad=u32(raw+4)==n-7;
    if(!advertisedPad && u32(raw+4)!=n-8)return {};
    bool missingPad=false;
    const unsigned char *fmt=nullptr,*samples=nullptr;
    size_t fmtSize=0,bytes=0;
    for(size_t pos=12;pos<n;){
        if(n-pos<8) return {};
        const auto* id=raw+pos;
        const size_t len=u32(id+4);
        pos+=8;
        if(len>n-pos)return {};
        if((len&1) && len==n-pos) {
            if(std::memcmp(id,"VDAT",4) || !fmt || !samples)return {};
            missingPad=true;
        }
        if(!std::memcmp(id,"fmt ",4)){
            if(fmt || len<16) return {};
            fmt=raw+pos;
            fmtSize=len;
        }else if(!std::memcmp(id,"data",4)){
            if(samples || !len) return {};
            samples=raw+pos;
            bytes=len;
        }
        pos+=len+(missingPad?0:(len&1));
    }
    if(advertisedPad&&!missingPad)return {};
    if(!fmt || !samples) return {};
    if(fmtSize!=16 && (fmtSize<18 || size_t(u16(fmt+16))+18!=fmtSize)) return {};
    error="Use mono or stereo WAV, PCM 16/24/32 or float 32";
    int tag=u16(fmt);
    const int channels=u16(fmt+2),bits=u16(fmt+14);
    if(tag==0xfffe){ // WAVE_FORMAT_EXTENSIBLE, full-width PCM or IEEE float
        constexpr unsigned char tail[]={0,0,0,0,16,0,128,0,0,170,0,56,155,113};
        if(fmtSize<40 || u16(fmt+18)!=bits || std::memcmp(fmt+26,tail,sizeof tail)) return {};
        tag=u16(fmt+24);
    }
    if((channels!=1 && channels!=2) ||
       !( (tag==1 && (bits==16 || bits==24 || bits==32)) || (tag==3 && bits==32) )) return {};
    const int stride=channels*bits/8;
    const auto rate=u32(fmt+4);
    error="Use 8-192 kHz WAV, up to 8 seconds";
    if(rate>maxRate || !bounds(int(rate),bytes/stride)) return {};
    error="Invalid WAV alignment or byte rate";
    if(u16(fmt+12)!=stride || u32(fmt+8)!=rate*stride || bytes%stride) return {};
    auto a=std::make_shared<Asset>();
    a->name=path.getFileName();
    error="Invalid sample name";
    if(!validName(a->name)) return {};
    a->rate=int(rate);
    a->pcm.resize(bytes/stride);
    error="WAV contains nonfinite or out-of-range samples";
    for(auto& mono:a->pcm){
        double sum=0;
        for(int ch=0;ch<channels;++ch){
            if(tag==3){
                const auto word=u32(samples);
                float x;
                std::memcpy(&x,&word,sizeof x);
                if(!validSample(x)) return {};
                sum+=x;
            }else{
                // Read signed little-endian PCM without unaligned loads or signed shifts.
                std::int64_t value=0;
                for(int j=bits/8-1;j>=0;--j) value=value*256+samples[j];
                const auto scale=std::int64_t(1)<<(bits-1);
                if(value>=scale) value-=2*scale;
                sum+=double(value)/double(scale);
            }
            samples+=bits/8;
        }
        mono=float(sum/channels);
    }
    error.clear();
    return a;
}
} // namespace studio
