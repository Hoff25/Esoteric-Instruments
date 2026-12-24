#pragma once
#include "sample.h"
inline int snap(const Clip& c,int pos,int radius){
    double best=1e20;int id=pos;
    int a=std::max(1,pos-radius),b=std::min(c.size()-2,pos+radius);
    for(int k=a;k<=b;k++){
        auto v=c.pcm[k],u=c.pcm[k-1];
        double w=std::abs(v.l)+std::abs(v.r)+.12*(std::abs(u.l)+std::abs(u.r))+.08*std::abs(k-pos)/radius;
        if(w<best){best=w;id=k;}
    }
    return id;
}
inline Slices autoSlice(const Clip& c){
    // Compare 4 ms blocks with a trailing envelope of both energy and
    // high-frequency flux. Rank onsets, suppress close weaker neighbours.
    constexpr int hop=192;
    Slices out;int n=c.size();out.grid(1,n);
    if(n<SR/12)return out;
    std::vector<std::pair<double,int>> scores;
    double avg=0,avgHF=0;float last=0;
    for(int i=0;i+hop<=n;i+=hop){
        double power=0,hi=0;
        for(int j=i;j<i+hop;j++){
            auto v=c.pcm[j];float mid=v.l*.54f+v.r*.46f;
            power+=v.l*v.l+v.r*v.r;hi+=(mid-last)*(mid-last);last=mid;
        }
        double en=std::sqrt(power/(2*hop)),hf=std::sqrt(hi/hop);
        double score=(en-avg)/(.045+avg)+.78*(hf-avgHF)/(.017+avgHF);
        if(i>SR/25 && score>1.17 && en>.023 && i<n-SR/24){
            int k=i;double threshold=std::max(.011,.22*en);
            while(k>i-2*hop && k>0 && std::abs(c.pcm[k-1].l)+std::abs(c.pcm[k-1].r)>threshold)k--;
            while(k<i+hop && std::abs(c.pcm[k].l)+std::abs(c.pcm[k].r)<threshold)k++;
            scores.emplace_back(-score,snap(c,k-36,34));
        }
        avg+=.215*(en-avg);avgHF+=.205*(hf-avgHF);
    }
    std::sort(scores.begin(),scores.end());
    int gap=std::max(SR*55/1000,n/79);
    for(auto& q:scores){
        if(out.count>=MAXCUT)break;
        int pos=q.second,j=out.find(pos);
        if(pos-out.at[j]>=gap && out.at[j+1]-pos>=gap)out.add(pos);
    }
    if(out.count==1 && n>=SR/4){
        // A single kick has an attack, body and tail. Tonal recordings use
        // four even sections until the player places markers.
        if(n<SR*2){
            out.add(snap(c,std::min(SR*45/1000,n/6),96));
            out.add(snap(c,n*48/100,160));
        }else out.grid(4,n);
    }
    return out;
}
#ifndef __wasm__
inline void saveCut(const std::filesystem::path& path,const Frame* frames,int n){
    std::ofstream out(path,std::ios::binary);
    uint32_t size=36+4*n,sr=SR,bps=4*SR,bytes=n*4;
    auto word=[&](uint32_t x){out.write(reinterpret_cast<const char*>(&x),4);};
    out.write("RIFF",4);word(size);out.write("WAVEfmt ",8);word(16);word(0x00020001);word(sr);word(bps);word(0x00100004);
    out.write("data",4);word(bytes);
    for(int j=0;j<n;j++){
        Frame a=frames[j];
        int16_t v[]={int16_t(std::lround(32767*std::clamp(a.l,-1.f,1.f))),int16_t(std::lround(32767*std::clamp(a.r,-1.f,1.f)))};
        out.write(reinterpret_cast<char*>(v),4);
    }
    out.close();
    if(!out)throw std::runtime_error("Could not save this cut.");
}
#endif
