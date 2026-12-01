#include "Presets.h"

#include "Params.h"

namespace ppg
{

const std::vector<FactoryPreset>& factoryPresets()
{
  static const std::vector<FactoryPreset> list = [] {
    std::vector<FactoryPreset> l;
    auto m = [](int s, int d) { return modParam(s, d); };
    l.push_back({"Init", {}});
    l.push_back({"Wave Sweep Pad",
                 {{wavetable, 0}, {waveA, 5}, {waveB, 12}, {levelB, 60}, {detuneB, 7}, {env1Wave, 60}, {env1A, 70},
                  {env1D, 80}, {env1S, 30}, {env1R, 70}, {env2A, 55}, {env2R, 70}, {cutoff, 70}, {env1Vcf, 15},
                  {lfoWave, 15}, {lfoRate, 30}, {chorusMode, 1}, {revMix, 30}}});
    l.push_back({"Glass Keys",
                 {{wavetable, 11}, {waveA, 30}, {env1Wave, -50}, {env1D, 45}, {env1S, 10}, {env2D, 70}, {env2S, 0},
                  {env2R, 55}, {cutoff, 85}, {emphasis, 10}, {revMix, 25}, {dlyMix, 15}}});
    l.push_back({"Digital Bell",
                 {{wavetable, 10}, {waveA, 40}, {env1Wave, -60}, {env1D, 50}, {env1S, 0}, {env2D, 85}, {env2S, 0},
                  {env2R, 75}, {cutoff, 90}, {waveB, 20}, {levelB, 50}, {semiB, 12}, {revMix, 30}}});
    l.push_back({"Vox Choir",
                 {{wavetable, 9}, {lfoWave, 25}, {lfoRate, 25}, {env1Wave, 50}, {env1A, 75}, {env1D, 85}, {env1S, 60},
                  {env2A, 60}, {env2R, 72}, {cutoff, 75}, {chorusMode, 2}, {revMix, 40}}});
    l.push_back({"Talking Bass",
                 {{level, 100}, {levelA, 100}, {wavetable, 8}, {playMode, kPlayMono}, {octave, -1}, {glide, 25}, {env1Wave, 70}, {env1D, 50},
                  {env1S, 20}, {cutoff, 55}, {emphasis, 35}, {env1Vcf, 40}, {env2S, 90}, {vcfDrive, 40}, {revMix, 0}}});
    l.push_back({"Sync Lead",
                 {{level, 100}, {levelA, 100}, {wavetable, 4}, {playMode, kPlayMono}, {env1Wave, 80}, {env1D, 60}, {env1S, 40}, {lfoShape, kLfoSine},
                  {lfoPitch, 20}, {lfoDelay, 40}, {lfoRate, 55}, {glide, 15}, {cutoff, 80}, {emphasis, 25},
                  {dlyMix, 25}, {revMix, 10}}});
    l.push_back({"PWM Strings",
                 {{wavetable, 2}, {levelB, 70}, {detuneB, 9}, {lfoWave, 70}, {lfoRate, 35}, {env2A, 55}, {env2R, 65},
                  {cutoff, 68}, {env1Vcf, 20}, {chorusMode, 1}, {revMix, 30}}});
    l.push_back({"Harmonic Arp",
                 {{level, 100}, {levelA, 100}, {wavetable, 5}, {arpMode, kArpUp}, {arpOct, 2}, {arpDiv, 12}, {arpGate, 50}, {env1Wave, 50},
                  {env1D, 40}, {env1S, 0}, {env2D, 50}, {env2S, 20}, {env2R, 40}, {cutoff, 80}, {dlyMix, 30},
                  {dlyTime, 55}, {revMix, 15}}});
    l.push_back({"Pluck Echo",
                 {{wavetable, 27}, {env1Wave, 100}, {env1D, 45}, {env1S, 0}, {env2D, 60}, {env2S, 0}, {env2R, 50},
                  {cutoff, 90}, {env1Vcf, 10}, {dlyMix, 35}, {revMix, 20}}});
    l.push_back({"Metal Sweep",
                 {{wavetable, 22}, {lfoWave, 60}, {lfoRate, 20}, {lfoShape, kLfoSawUp}, {emphasis, 30}, {cutoff, 70},
                  {env2A, 30}, {env2R, 60}, {chorusMode, 1}, {revMix, 25}}});
    l.push_back({"Bit Grit Bass",
                 {{level, 100}, {levelA, 100}, {wavetable, 14}, {playMode, kPlayMono}, {octave, -1}, {waveA, 20}, {env1Wave, 40}, {env1D, 35},
                  {env1S, 10}, {cutoff, 45}, {emphasis, 45}, {env1Vcf, 55}, {vcfDrive, 60}, {revMix, 0}}});
    l.push_back({"Drawbar Organ",
                 {{wavetable, 7}, {waveA, 30}, {env2A, 2}, {env2D, 50}, {env2S, 100}, {env2R, 20}, {cutoff, 95},
                  {emphasis, 0}, {env1Vcf, 0}, {lfoShape, kLfoSine}, {lfoPitch, 8}, {lfoRate, 60}, {chorusMode, 3},
                  {chorusMix, 70}, {revMix, 20}}});
    l.push_back({"Brass Scoop",
                 {{wavetable, 19}, {waveA, 10}, {env3Amt, -8}, {env3D, 22}, {env3Dest, kE3PitchAB}, {env1Wave, 50},
                  {env1A, 25}, {env1D, 60}, {env1S, 50}, {levelB, 50}, {detuneB, -8}, {waveB, 15}, {cutoff, 66},
                  {env1Vcf, 30}, {env2A, 12}, {chorusMode, 1}, {revMix, 20}}});
    l.push_back({"MPE Wavescape",
                 {{playMode, kPlayMpe}, {wavetable, 26}, {waveB, 10}, {levelB, 60}, {detuneB, 5}, {env2A, 30},
                  {env2R, 70}, {revMix, 35}, {m(kSrcTimbre, kDstWaveA), 60}, {m(kSrcTimbre, kDstWaveB), 60},
                  {m(kSrcPressure, kDstCutoff), 40}, {m(kSrcPressure, kDstEmph), 15}}});
    l.push_back({"Noise Wind",
                 {{wavetable, 15}, {waveA, 59}, {cutoff, 50}, {emphasis, 60}, {lfoVcf, 50}, {lfoRate, 15},
                  {lfoShape, kLfoSine}, {env1Vcf, 0}, {env2A, 70}, {env2R, 80}, {revMix, 45}}});
    l.push_back({"Fifth Stack",
                 {{wavetable, 28}, {waveScan, kScanSmooth}, {lfoWave, 40}, {lfoRate, 25}, {env2A, 30}, {env2R, 60},
                  {levelB, 40}, {semiB, -12}, {chorusMode, 1}, {revMix, 30}}});
    l.push_back({"Clean Morph",
                 {{wavetable, 29}, {oscDac, kDacClean}, {waveScan, kScanSmooth}, {envClock, kEnvSmooth}, {env1Wave, 100},
                  {env1A, 80}, {env1D, 85}, {env1S, 50}, {env2A, 40}, {env2R, 65}, {cutoff, 80}, {revMix, 25}}});
    l.push_back({"Tempo Wobble",
                 {{level, 100}, {levelA, 100}, {wavetable, 1}, {playMode, kPlayMono}, {octave, -1}, {lfoSync, kLfoTempo}, {lfoDiv, 9}, {lfoWave, 60},
                  {lfoVcf, 40}, {cutoff, 50}, {emphasis, 40}, {vcfDrive, 35}, {env2S, 100}, {revMix, 0}}});
    return l;
  }();
  return list;
}

} // namespace ppg
