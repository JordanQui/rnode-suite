#include "dsp/ChannelStrip.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <limits>
#include <cstring>
#include <vector>

using namespace airnode;
namespace {
void require(bool ok, const char* message) {
    if (!ok) { std::fprintf(stderr,"%s\n",message); std::exit(1); }
}
void contract() {
    ChannelStrip a,b;
    require(!a.prepare(0), "invalid rate");
    for(double rate : {44100.,48000.,88200.,96000.,176400.,192000.}) {
        StripParameters p;
        p.noise=p.variations=true;
        require(a.prepare(rate,123,p) && b.prepare(rate,123,p),"prepare");
        std::array<float,2048> l{},r{},duplicate{};
        a.process(l.data(),r.data(),l.size());
        b.process(duplicate.data(),nullptr,17);
        b.process(duplicate.data()+17,nullptr,duplicate.size()-17);
        require(l==duplicate && l!=r,"seed, block partition or stereo isolation");
        p.bypass=true;
        a.setParameters(p);
        l.fill(.25f);
        a.process(l.data(),nullptr,l.size());
        require(l.back()==.25f,"settled bypass");
        p={};
        a.prepare(rate,0,p);
        l.fill(1);
        r.fill(0);
        a.process(l.data(),r.data(),l.size());
        require(std::all_of(r.begin(),r.end(),[](float v){return v==0;}),"crosstalk");
        // A settled bypass reproduces arbitrary signed samples at the
        // reported latency, including across irregular callback boundaries.
        p.bypass=true;
        a.prepare(rate,123,p);
        for(size_t i=0;i<l.size();++i) l[i]=float(std::sin(i*.233));
        auto dry=l;
        a.process(l.data(),nullptr,19);
        a.process(l.data()+19,nullptr,l.size()-19);
        for(size_t i=a.latencySamples();i<l.size();++i)
            require(l[i]==dry[i-a.latencySamples()],"bypass alignment");
        p={};
        a.prepare(rate,7,p); b.prepare(rate,7,p);
        for(int block=0;block<90;++block) {
            p.bassDb=(block%9-4)*3; p.midDb=-p.bassDb; p.trebleDb=12;
            p.presence=static_cast<Presence>(block%6);
            p.eqOut=block%7==0; p.variations=true; p.inputDb=(block%5)*8;
            p.noise=block%2;
            a.setParameters(p); b.setParameters(p);
            for(size_t i=0;i<127;++i) l[i]=float(std::sin((i+127*block)*.29));
            duplicate=l;
            a.process(l.data(),nullptr,127);
            b.process(duplicate.data(),nullptr,53);
            b.setParameters(p);
            b.process(duplicate.data()+53,nullptr,74);
            for(size_t i=0;i<127;++i)
                require(std::isfinite(l[i]) && std::abs(l[i])<10 && l[i]==duplicate[i],
                        "switched circuit unstable or block dependent");
        }
        p={};
        a.prepare(rate,1,p);
        l.fill(0.1f);
        p.faderDb=-INFINITY;
        a.setParameters(p);
        for(int i=0;i<50;i++) {
            a.process(l.data(),nullptr,l.size());
            require(std::isfinite(l.back()),"unstable");
            l.fill(.1f);
        }
    }
}
void benchmark() {
    constexpr int block=128;
    std::puts("rate_hz,stereo_strips,noise_and_cuts,median_cpu_percent,median_wall_percent,p99_callback_us,deadline_us");
    volatile double checksum=0;
    for(double sr : {96000.,192000.}) for(int count : {1,16,24,32}) for(bool enabled : {false,true}) {
        std::vector<ChannelStrip> strips(count);
        StripParameters p;
        if(enabled) {
            p.highCut=HighCut::khz12; p.lowCut=LowCut::hz40;
            p.bassDb=3; p.midDb=-3; p.trebleDb=3;
            p.noise=p.variations=true;
        }
        for(int i=0;i<count;++i) strips[i].prepare(sr,i+1,p);
        std::array<float,block> source{},l,r;
        for(int i=0;i<block;++i) source[i]=.25f*std::sin(.13*i);
        std::array<double,5> elapsed{},cpu{};
        std::vector<double> callbackUs;
        const int blocks=int(sr/block/4);
        callbackUs.reserve(blocks*elapsed.size());
        for(size_t trial=0;trial<elapsed.size();++trial) {
            const std::clock_t cpuStart=std::clock();
            const auto start=std::chrono::steady_clock::now();
            for(int n=0;n<blocks;++n) {
              const auto begin=std::chrono::steady_clock::now();
              for(auto& strip:strips) {
                l=r=source;
                strip.process(l.data(),r.data(),block);
                checksum+=l[n%block]+r[n%block];
            }
              callbackUs.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-begin).count());
            }
            cpu[trial]=100.*(std::clock()-cpuStart)/CLOCKS_PER_SEC*sr/(blocks*block);
            elapsed[trial]=100*std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count()
                *sr/(blocks*block);
        }
        std::sort(elapsed.begin(),elapsed.end());
        std::sort(cpu.begin(),cpu.end());
        std::sort(callbackUs.begin(),callbackUs.end());
        std::printf("%.0f,%d,%d,%.3f,%.3f,%.3f,%.3f\n",sr,count,int(enabled),cpu[2],elapsed[2],
                    callbackUs[size_t(.99*(callbackUs.size()-1))],1e6*block/sr);
    }
    require(std::isfinite(checksum),"benchmark nonfinite");
}
}
int main(int argc,char** argv) {
    if(argc==1) { contract(); return 0; }
    if(!std::strcmp(argv[1],"bench")) { benchmark(); return 0; }
    // Binary float32 mono pipe used by the independent measurement harness.
    if((argc!=8 && argc!=15) || std::strcmp(argv[1],"render")) return 2;
    StripParameters p;
    p.inputDb=std::atof(argv[3]); p.faderDb=std::atof(argv[4]);
    p.lowCut=static_cast<LowCut>(std::atoi(argv[5]));
    p.highCut=static_cast<HighCut>(std::atoi(argv[6]));
    p.noise=std::atoi(argv[7])!=0;
    if(argc==15) {
        p.bassDb=std::atoi(argv[8]); p.midDb=std::atoi(argv[9]); p.trebleDb=std::atoi(argv[10]);
        p.bass100Hz=std::atoi(argv[11])!=0; p.presence=static_cast<Presence>(std::atoi(argv[12]));
        p.treble12kHz=std::atoi(argv[13])!=0; p.eqOut=std::atoi(argv[14])!=0;
    }
    ChannelStrip strip;
    if(!strip.prepare(std::atof(argv[2]),1,p)) return 2;
    std::array<float,256> data{};
    while(auto n=std::fread(data.data(),sizeof(float),data.size(),stdin)) {
        strip.process(data.data(),nullptr,n);
        if(std::fwrite(data.data(),sizeof(float),n,stdout)!=n) return 1;
    }
    return std::ferror(stdin) ? 1 : 0;
}
