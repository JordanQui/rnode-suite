#include "dsp/Voice.h"
#include <chrono>
#include <iostream>
#include <vector>

int main()
{
  constexpr int fs=48000, seconds=3, chunk=128;
  for(auto q:{boucla::Quality::Eco,boucla::Quality::Studio,boucla::Quality::Ultra})
  {
    boucla::Voice voice;
    voice.setup(fs,q,12345);
    voice.defaultPatch();
    voice.noteOn(60,.8);
    boucla::MidiControllers cc;
    std::vector<double> out(chunk);
    const auto t0=std::chrono::steady_clock::now();
    for(int i=0;i<fs*seconds;i+=chunk)voice.render(cc,out.data(),chunk);
    const double elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-t0).count();
    std::cout<<boucla::qualityName(q)<<": "<<elapsed<<" s / "<<seconds<<" s audio = "
             <<elapsed/seconds*100<<"% of one core\n";
  }
}
