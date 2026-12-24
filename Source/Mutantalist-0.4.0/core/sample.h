#pragma once
#include <algorithm>
#include <array>
#include <cstring>
#include <cmath>
#include <cstdint>
#include <vector>
#include <string>
#ifndef __wasm__
#include <fstream>
#include <filesystem>
#endif
#include <memory>
#include <stdexcept>
constexpr int SR=48000, MAXCUT=32;
constexpr double TAU=6.283185307179586;
struct Frame {float l=0,r=0;};
struct Slices {
    int count=1;
    int at[MAXCUT+1]{};
    void grid(int n,int frames){
        count=std::clamp(n,1,std::min(MAXCUT,frames/10));
        for(int i=0;i<=count;i++)at[i]=int((int64_t(i)*frames)/count);
    }
    int find(int k)const {
        return std::clamp(int(std::upper_bound(at,at+count,k)-at)-1,0,count-1);
    }
    int add(int k){
        if(count>=MAXCUT)return -1;
        int i=find(k);
        if(k-at[i]<10 || at[i+1]-k<10)return -1;
        for(int j=count;j>i;j--)at[j+1]=at[j];
        at[i+1]=k;count++;return i+1;
    }
    void move(int i,int k){
        if(i>0 && i<count)at[i]=std::clamp(k,at[i-1]+10,at[i+1]-10);
    }
    void erase(int i){
        if(i>0 && i<count){for(int j=i;j<count;j++)at[j]=at[j+1];count--;}
    }
};
struct Clip {
    std::vector<Frame> pcm;
    Slices cues;
    int size() const {return int(pcm.size());}
};
inline int beginCell(int n,int h){return int((int64_t(n-10)*h)/1000);}
inline int endCell(int n,int head,int tail){return head+10+int((int64_t(n-head-10)*tail)/1000);}
inline uint32_t u32(const uint8_t* b){uint32_t x;std::memcpy(&x,b,4);return x;}
inline uint16_t u16(const uint8_t* b){return uint16_t(b[0]|(b[1]<<8));}
#ifdef __wasm__
#define WAV_ERROR(msg) return Clip{}
#else
#define WAV_ERROR(msg) throw std::runtime_error(msg)
#endif
inline Clip loadWave(const uint8_t* b,size_t bytes){
    if(bytes<44 || std::memcmp(b,"RIFF",4) || std::memcmp(b+8,"WAVE",4))WAV_ERROR("Select a RIFF WAV file.");
    if(u32(b+4)>bytes-8)WAV_ERROR("This WAV is incomplete.");
    const size_t total=size_t(u32(b+4))+8;
    if(total>bytes)WAV_ERROR("This WAV is incomplete.");
    int format=0,channels=0,bits=0,align=0,rate=0;
    const uint8_t* data=nullptr;size_t len=0;
    uint32_t marks[MAXCUT]{};int found=0;
    for(size_t p=12;p+8<=total;){
        size_t n=u32(b+p+4);
        const uint8_t* q=b+p+8;
        if(n>total-p-8)WAV_ERROR("Incomplete WAV chunk.");
        if(!std::memcmp(b+p,"fmt ",4) && n>=16){
            format=u16(q);channels=u16(q+2);rate=int(u32(q+4));align=u16(q+12);bits=u16(q+14);
            if(format==65534 && n>=40)format=u16(q+24);
        }else if(!std::memcmp(b+p,"data",4)){data=q;len=n;}
        else if(!std::memcmp(b+p,"cue ",4) && n>=4){
            for(size_t i=0;i<std::min<size_t>(u32(q),(n-4)/24) && found<MAXCUT;i++){
                auto point=u32(q+4+i*24+20);
                if(point)marks[found++]=point;
            }
        }
        p+=8+n+(n&1);
    }
    if(!data || !(channels==1 || channels==2) || rate<8000 || rate>192000 ||
        !((format==1 && (bits==8 || bits==16 || bits==24 || bits==32)) || (format==3 && bits==32)) ||
        align!=channels*(bits/8) || len%align)WAV_ERROR("Use mono or stereo WAV. Choose 8-32 bit PCM or 32-bit float at 8-192 kHz.");
    int frames=int(len/align);
    if(frames<10 || frames>rate*180)WAV_ERROR("Choose a WAV of up to three minutes with at least 10 frames.");
    int count=int(std::round(double(frames)*SR/rate));
    if(count<10)WAV_ERROR("Too few samples for a slice.");
    auto read=[&](const uint8_t* s)->float{
        if(format==3){float v;std::memcpy(&v,s,4);return std::isfinite(v)?std::clamp(v,-1.f,1.f):0.f;}
        if(bits==8)return (s[0]-128)/128.f;
        if(bits==16)return int16_t(u16(s))/32768.f;
        if(bits==24)return (int(u16(s))+int(int8_t(s[2]))*65536)/8388608.f;
        return float(int32_t(u32(s))/2147483648.);
    };
    auto get=[&](int i){auto q=data+size_t(std::clamp(i,0,frames-1))*align;
        float l=read(q);return Frame{l,channels==1?l:read(q+bits/8)};};
    Clip out;out.pcm.resize(count);
    for(int i=0;i<count;i++){
        if(rate==SR){out.pcm[i]=get(i);continue;}
        double t=double(i)*rate/SR;int k=int(t);
        if(rate<SR){
            auto a=get(k),c=get(k+1);float f=float(t-k);
            out.pcm[i]={a.l+(c.l-a.l)*f,a.r+(c.r-a.r)*f};
        }else{
            // Windowed sinc anti-aliasing for high-rate imports. Off the audio thread.
            double l=0,r=0,w=0;
            for(int j=-12;j<=12;j++){
                double d=k+j-t,phase=d*(TAU*.47*SR/rate);
                double h=(std::abs(phase)<1e-8 ? 1:std::sin(phase)/phase)*(.5+.5*std::cos(TAU*d/26));
                auto a=get(k+j);l+=a.l*h;r+=a.r*h;w+=h;
            }
            out.pcm[i]={float(l/w),float(r/w)};
        }
    }
    out.cues.grid(1,count);
    for(int j=0;j<found;j++)if(marks[j]<unsigned(frames))out.cues.add(int(std::round(double(marks[j])*SR/rate)));
    return out;
}
#ifndef __wasm__
inline Clip openWave(const std::filesystem::path& path){
    std::ifstream in(path,std::ios::binary|std::ios::ate);auto bytes=in.tellg();
    if(bytes<44 || bytes>300*1024*1024)WAV_ERROR("WAV unavailable, incomplete or larger than 300 MB.");
    std::vector<uint8_t> v(static_cast<size_t>(bytes));
    in.seekg(0);if(!in.read(reinterpret_cast<char*>(v.data()),bytes))WAV_ERROR("Cannot read this WAV.");
    return loadWave(v.data(),v.size());
}
#endif
#undef WAV_ERROR
