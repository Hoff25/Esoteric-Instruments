#include "Files.h"
#include <cstdio>
using namespace stamp;
int errors=0;
void check(bool v,const char* s){std::printf("%s  %s\n",v?"PASS":"FAIL",s);if(!v)++errors;}
int main(int argc,char** argv){
    if(argc!=3)return 2;
    File dir(String::fromUTF8(argv[1])),out(String::fromUTF8(argv[2]));
    auto bank=scan(dir);
    if(bank.size()<2){std::puts("Provide at least two WAVs in TEST_BANK.");return 2;}
    bool valid=true;
    for(auto& f:bank)try{auto s=readShot(f);valid&=s->size()>0;}catch(...){valid=false;}
    check(valid,"decode percussion sources");
    Kit k=initial(bank);
    auto& t=k.lane[0];t.replace(readShot(bank[0]));t.hit[15]=2;t.solo=true;k.bpm=137;k.bars=2;
    juce::TemporaryFile temp(out.getChildFile("adapter.wav"));
    juce::TemporaryFile doc(out.getChildFile("adapter.stamp"));
    auto data=mix(k);
    writeLoop(k,data,temp.getFile());
    auto back=slicer::read(temp.getFile());
    bool exact=back->originalRate==rate&&back->size()==k.frames();
    for(int i=0;exact&&i<back->size();i++)exact=back->data[i].l==(*data.audio)[i].l&&back->data[i].r==(*data.audio)[i].r;
    check(exact,"Slicer reads identical stereo samples and duration");
    slicer::Project p;p.bpm=k.bpm;p.lane[0].src=back;p.lane[1].src=readShot(bank[1]);
    p.lane[1].grid=9;
    for(auto& l:p.lane)l.reset(k.bpm);
    auto m=slicer::render(p);bool ok=p.lane[0].count()==32;
    for(int i=0;ok&&i<32;i++)ok=p.lane[0].cuts[i]==k.boundary(i)&&m->matches[i]==(i==15?0:-1);
    check(ok,"real Slicer cuts and B assignment preserve intended rests");
    p.hybrid.enabled=true;
    auto h=slicer::render(p);
    check(!h->emptyB&&h->pattern()==k.frames()&&h->matches==m->matches,"Hybrid accepts A and B on the same grid");
    t.pitch=-7;t.start=1;t.length=60;t.reverse=true;t.db=-13;t.hit.back()=1;k.tight=false;
    saveSession(k,doc.getFile(),dir);
    auto recalled=openSession(doc.getFile(),dir);auto& u=recalled.lane[0];
    check(u.pitch==-7&&u.db==-13&&u.start==1&&u.length==60&&u.reverse&&u.hit==t.hit&&u.solo&&
          recalled.bpm==137&&recalled.bars==2&&!recalled.tight&&pathOf(u.sample)==bank[0],"session retains edits and hidden bars");
    auto xml=juce::XmlDocument::parse(doc.getFile());
    xml->getChildElement(0)->setAttribute("bank","missing.wav");xml->writeTo(doc.getFile());
    bool rejected=false;try{openSession(doc.getFile(),dir);}catch(...){rejected=true;}
    check(rejected,"missing source rejected before changing the project");
    xml->getChildElement(0)->setAttribute("bank",bank[0].getFileName());
    xml->getChildElement(0)->setAttribute("grid","3");xml->writeTo(doc.getFile());
    rejected=false;try{openSession(doc.getFile(),dir);}catch(...){rejected=true;}
    check(rejected,"invalid cells rejected");
    juce::TemporaryFile guard(out.getChildFile("source.wav"));
    bank[0].copyFileTo(guard.getFile());
    t.replace(readShot(guard.getFile()));
    rejected=false;try{writeLoop(k,data,guard.getFile());}catch(...){rejected=true;}
    check(rejected&&guard.getFile().hasIdenticalContentTo(bank[0]),"source overwrite rejected");
    rejected=false;try{writeLoop(Kit{},mix(Kit{}),temp.getFile());}catch(...){rejected=true;}
    check(rejected,"silent export rejected");
    return errors?1:0;
}
