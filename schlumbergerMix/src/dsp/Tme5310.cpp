#include "Tme5310.h"
#include <algorithm>
#include <cassert>
#include <cmath>

namespace airnode {
bool ToneSettings::operator==(const ToneSettings& s) const noexcept {
    return lowCut==s.lowCut && highCut==s.highCut && bassDb==s.bassDb &&
        midDb==s.midDb && trebleDb==s.trebleDb && bass100Hz==s.bass100Hz &&
        treble12kHz==s.treble12kHz && presence==s.presence && eqOut==s.eqOut;
}

namespace circuit {
double uniform(std::uint32_t& s) noexcept {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return (s + 0.5) / 4294967296.;
}

namespace {
// Ground = 0, driven input = 1. KCL rows for ideal voltage outputs
// are replaced by their voltage constraints. Eliminate all node voltages
// offline from the sample loop to obtain one explicit state-space update.
constexpr int maxNodes=28;
constexpr int columns=maxNodes+maxCaps+1+2;
class Network {
public:
    explicit Network(double fs) : rate(fs) {}
    int node() { assert(nodes<maxNodes); return nodes++; }
    void resistor(int i,int j,double r) { conductance(i,j,1/r); }
    void capacitor(int i,int j,double c) {
        assert(count<maxCaps);
        double g=2*rate*c;
        conductance(i,j,g);
        cap[count]={i,j};
        a[i][maxNodes+1+count]+=g;
        a[j][maxNodes+1+count]-=g;
        ++count;
    }
    void opamp(int output,int plus,int minus) {
        assert(count<maxCaps);
        pole[numAmps]=count;
        cap[count++]={output,0};
        amps[numAmps++]={output,plus,minus};
    }
    Transfer compile(int output) {
        a[0]={}; a[0][0]=1;
        a[1]={}; a[1][1]=1; a[1][maxNodes]=1;
        for(int i=0;i<numAmps;++i) {
            auto [o,p,m]=amps[i];
            a[o]={};
            const double dominant=rate/(3.141592653589793*5e6);
            a[o][maxNodes+1+pole[i]]=dominant;
            a[o][o]=1./200000.+dominant; // finite low-frequency open-loop gain approximation
            a[o][p]-=1;
            a[o][m]+=1;
            a[o][columns-2+i]=1;
        }
        for(int k=0;k<nodes;++k) {
            int pivot=k;
            for(int i=k+1;i<nodes;++i)
                if(std::abs(a[i][k])>std::abs(a[pivot][k])) pivot=i;
            assert(std::abs(a[pivot][k])>1e-18);
            std::swap(a[k],a[pivot]);
            double divisor=a[k][k];
            for(int j=k;j<columns;++j) a[k][j]/=divisor;
            for(int i=0;i<nodes;++i) if(i!=k) {
                double factor=a[i][k];
                for(int j=k+1;j<columns;++j) a[i][j]-=factor*a[k][j];
            }
        }
        Transfer model;
        model.count=count;
        for(int j=0;j<=count;++j) {
            model.coefficient[j][0]=a[output][maxNodes+j];
            for(int k=0;k<count;++k) {
                auto [i,l]=cap[k];
                model.coefficient[j][k+1]=i==l ? 0 : 2*(a[i][maxNodes+j]-a[l][maxNodes+j])-(j==k+1);
            }
        }
        model.ampCount=numAmps;
        for(int amp=0;amp<numAmps;++amp) {
            auto& data=model.amps[amp];
            int column=columns-2+amp;
            int o=amps[amp][0];
            data.atOutput=o==output;
            for(int j=0;j<=count;++j) data.sense[j]=a[o][maxNodes+j];
            data.correction[0]=a[output][column];
            for(int j=0;j<count;++j) {
                auto [i,l]=cap[j];
                data.correction[j+1]=2*(a[i][column]-a[l][column]);
            }
            for(int j=0;j<numAmps;++j) data.response[j]=a[amps[j][0]][column];
        }
        return model;
    }
private:
    void conductance(int i,int j,double g) {
        a[i][i]+=g; a[j][j]+=g; a[i][j]-=g; a[j][i]-=g;
    }
    double rate;
    int nodes=2,count{},numAmps{};
    std::array<std::array<int,2>,maxCaps> cap{};
    std::array<std::array<int,3>,2> amps{};
    std::array<int,2> pole{};
    std::array<std::array<double,columns>,maxNodes> a{};
};

// Plan 30 104, S4/1 and S4/2 at 0 dB. The primary is referred to the
// secondary outside the MNA network. S4 disconnects Q1-Q3 in this position.
Transfer lineInput(double fs) {
    Network n(fs);
    int sec=n.node(), load=n.node(), pad=n.node(), coupling=n.node(), inv=n.node(), out=n.node();
    n.resistor(1,sec,50*std::pow(10.,1.3)); // 50-ohm source referred through T1
    n.capacitor(sec,load,470e-12); n.resistor(load,0,56200);
    n.resistor(sec,pad,41200); n.resistor(pad,0,15400); n.capacitor(pad,0,150e-12);
    n.resistor(pad,coupling,475000); n.capacitor(coupling,inv,15e-6);
    n.capacitor(coupling,out,10e-12);
    n.resistor(inv,out,36500+100000/1.1); // R77 at A, full track || R102
    n.opamp(out,0,inv);
    return n.compile(out);
}

Transfer cutNetwork(double fs,const ToneSettings& s) {
    Network n(fs);
    int x=n.node(),y=n.node(),z=n.node(),plus=n.node(),out=n.node();
    n.capacitor(1,x,100e-9); n.capacitor(x,y,100e-9);
    n.resistor(x,out,75000); n.resistor(y,0,182000);
    if(s.lowCut!=LowCut::off) {
        n.resistor(x,out,44200); n.resistor(y,0,80600);
        if(s.lowCut==LowCut::hz80) { n.resistor(x,out,28000); n.resistor(y,0,56500); }
        if(s.lowCut==LowCut::hz120) { n.resistor(x,out,14000); n.resistor(y,0,28000); }
    }
    n.resistor(y,z,11000); n.resistor(z,plus,24900);
    if(s.highCut==HighCut::khz12) { n.resistor(y,z,11000); n.resistor(z,plus,24900); }
    if(s.highCut==HighCut::off) { n.resistor(y,z,2550); n.resistor(z,plus,2550); }
    n.capacitor(z,out,2.49e-9); n.capacitor(plus,0,1e-9);
    n.opamp(out,plus,out);
    return n.compile(out);
}
int tap(int db) { return 4-std::clamp(int(std::lround(db/3.)), -4,4); }
constexpr std::array<double,10> ladder{2150,1960,2100,2210,2320,2320,2210,2100,1960,2150};
double resistance(int begin,int end) {
    double r=0;
    for(int i=begin;i<end;++i) r+=ladder[i];
    return r;
}

Transfer shelfNetwork(double fs,const ToneSettings& s) {
    Network n(fs);
    int in=n.node(),out=n.node(),inv=n.node(),hl=n.node(),hr=n.node();
    // In pass, C32 and C11 are consecutive coupling capacitors. Bleeder
    // loading between them is omitted from this two-terminal reduction.
    n.capacitor(1,in,1./(1./100e-6+1./47e-6));
    n.capacitor(in,hl,10e-9); n.capacitor(hr,out,10e-9);
    int h=tap(s.trebleDb)+1;
    n.resistor(hl,inv,resistance(0,h)); n.resistor(inv,hr,resistance(h,10));
    n.resistor(hl,hr,36500);
    if(s.treble12kHz) n.resistor(hl,hr,11800);
    // Keep only the electrically distinct bass ladder taps.
    std::array<int,11> point{};
    int b=tap(s.bassDb)+1;
    point[0]=in; point[10]=out;
    int previous=0;
    for(int i=1;i<=10;++i) {
        if(i!=1 && i!=5 && i!=9 && i!=b && i!=10) continue;
        if(i!=10) point[i]=n.node();
        n.resistor(point[previous],point[i],resistance(previous,i));
        previous=i;
    }
    int w=point[b];
    // Preserve capacitor history order even when a switch shorts a capacitor.
    n.capacitor(point[1],w,6.8e-9); n.capacitor(point[9],w,6.8e-9);
    n.resistor(hl,w,130000); n.resistor(w,hr,130000);
    if(s.bass100Hz) { n.resistor(hl,w,121000); n.resistor(w,hr,121000); }
    else n.resistor(hl,hr,242000);
    n.resistor(point[5],inv,1e6); n.capacitor(inv,out,22e-12);
    n.opamp(out,0,inv);
    return n.compile(out);
}

Transfer presenceNetwork(double fs,const ToneSettings& s) {
    Network n(fs);
    int u=n.node(),left=n.node(),right=n.node(),minus4=n.node(),out4=n.node();
    int minus6=n.node(),out6=n.node(),out=n.node();
    // C39 feeds the output side of the level ladder in the feedback loop.
    n.capacitor(1,u,47e-6); n.capacitor(u,left,47e-6);
    n.capacitor(out6,out,100e-6);
    n.resistor(u,minus6,5110); n.resistor(minus6,out6,5110);
    n.capacitor(minus6,out6,47e-12); n.opamp(out6,out4,minus6);
    constexpr double r[]{1240,357,249,178,121,121,178,249,357,1240};
    int pos=tap(s.midDb)+1;
    int node=left;
    int selected=0;
    for(int i=0;i<10;++i) {
        int next=i==4 ? 0 : (i==9 ? out : n.node());
        n.resistor(node,next,r[i]);
        if(i+1==pos) selected=next;
        node=next;
    }
    constexpr double branch[]{0,115,267,412,1e6,412,267,115,0};
    constexpr double freqInput[]{1e16,4020,1270,619,226,0};
    constexpr double freqFeedback[]{332000,130000,68100,46400,31600,22100};
    const int f=std::clamp(int(s.presence),0,5);
    const double series = freqInput[f]/(1+freqInput[f]/3650);
    const double feedR=series+branch[pos-1];
    if(feedR>0) n.resistor(selected,right,feedR);
    else { n.resistor(selected,right,.001); } // eliminate ideal closed contact
    n.capacitor(right,minus4,2.74e-9); n.capacitor(right,out4,27.4e-9);
    n.resistor(minus4,out4,332000); n.resistor(minus4,out4,freqFeedback[f]);
    n.opamp(out4,0,minus4);
    // External output loading is dominated by the next 5 kOhm fader track.
    // C39 is already inside this network. DC load aids the operating point.
    n.resistor(out,0,5050);
    return n.compile(out);
}
}
template<int N>
static inline double update(const Transfer& model,double input,History& history,double noise,std::uint32_t& rng) noexcept {
    // Columns contain the output and all next-state weights for one input.
    // The fixed dimensions allow paired double FMA on ARM without a BLAS call.
    std::array<double,N+1> next;
    for(int k=0;k<=N;++k) next[k]=model.coefficient[0][k]*input;
    for(int j=0;j<N;++j)
        for(int k=0;k<=N;++k)
            next[k]+=model.coefficient[j+1][k]*history.v[j];
    if constexpr(N!=8) {
        // IC1, IC2 and IC3 each drive their network boundary directly.
        // Project a single input-noise / rail correction onto its states.
        const auto& amp=model.amps[0];
        double e=0;
        if(noise>0) e=noise*3.4641016151377544*(uniform(rng)-0.5);
        const double output=next[0]+amp.response[0]*e;
        if(std::abs(output)>model.swing)
            e+=(std::clamp(output,-model.swing,model.swing)-output)/amp.response[0];
        if(e!=0) for(int j=0;j<=N;++j) next[j]+=e*amp.correction[j];
        for(int j=0;j<N;++j) history.v[j]=next[j+1];
        return next[0];
    }
    // Two internal amplifier outputs for the coupled IC4/IC6 section.
    // Evaluate both senses together so the compiler can pair the accumulators.
    std::array<double,2> linear{model.amps[0].sense[0]*input,model.amps[1].sense[0]*input};
    for(int j=0;j<N;++j) {
        linear[0]+=model.amps[0].sense[j+1]*history.v[j];
        linear[1]+=model.amps[1].sense[j+1]*history.v[j];
    }
    if(noise>0) {
        const double e0=noise*3.4641016151377544*(uniform(rng)-0.5);
        const double e1=noise*3.4641016151377544*(uniform(rng)-0.5);
        for(int j=0;j<=N;++j)
            next[j]+=e0*model.amps[0].correction[j]+e1*model.amps[1].correction[j];
        for(int j=0;j<2;++j)
            linear[j]+=e0*model.amps[0].response[j]+e1*model.amps[1].response[j];
    }
    const bool overload=std::abs(linear[0])>model.swing || std::abs(linear[1])>model.swing;
    if(overload) {
        // Re-solve with a saturated output as a fixed voltage source.
        // Each stored column is the MNA response to one amplifier error.
        // Try one active rail first, then solve the two coupled constraints.
        double e[2]{};
        bool single=false;
        for(int a=0;a<model.ampCount;++a) {
            const auto& amp=model.amps[a];
            const double error=std::clamp(linear[a],-model.swing,model.swing)-linear[a];
            if(error==0) continue;
            const double correction=error/amp.response[a];
            const int other=1-a;
            if(model.ampCount==1 || std::abs(linear[other]+amp.response[other]*correction)<=model.swing) {
                e[a]=correction;
                single=true;
                break;
            }
        }
        if(!single) {
            const auto& a=model.amps[0].response;
            const auto& b=model.amps[1].response;
            const double det=a[0]*b[1]-a[1]*b[0];
            // Enumerate rail polarities. A saturated source must oppose
            // the error which would drive its output farther past that rail.
            bool found=false;
            for(double s0 : {-1.,1.}) for(double s1 : {-1.,1.}) {
                const double r0=s0*model.swing-linear[0];
                const double r1=s1*model.swing-linear[1];
                const double e0=(r0*b[1]-r1*b[0])/det;
                const double e1=(a[0]*r1-a[1]*r0)/det;
                if(!found && s0*e0<=0 && s1*e1<=0) {
                    e[0]=e0; e[1]=e1; found=true;
                }
            }
        }
        for(int a=0;a<model.ampCount;++a)
            for(int j=0;j<=N;++j) next[j]+=e[a]*model.amps[a].correction[j];
    }
    for(int j=0;j<N;++j) history.v[j]=next[j+1];
    return next[0];
}
void Tme5310::configure(double fs,const ToneSettings& s) noexcept {
    input=lineInput(fs); input.swing=12.3;
    cuts=cutNetwork(fs,s);
    shelves=shelfNetwork(fs,s); presence=presenceNetwork(fs,s);
    bypassAlpha=1/(1+2*fs*5050*100e-6);
    eqOut=s.eqOut;
}
double Tme5310::step(double primary,TmeState& z,double noise,std::uint32_t& rng) const noexcept {
    // Primary polarity chosen for a positive channel transfer at 1 kHz.
    double v=update<5>(input,-4.46683592*primary,z.input,noise,rng);
    v=update<5>(cuts,v,z.cuts,noise,rng);
    const double change=bypassAlpha*(v-z.bypassCharge);
    const double direct=v-z.bypassCharge-change;
    z.bypassCharge+=2*change;
    if(eqOut) return direct;
    v=update<7>(shelves,v,z.shelves,noise,rng);
    return update<8>(presence,v,z.presence,noise,rng);
}
}
}
