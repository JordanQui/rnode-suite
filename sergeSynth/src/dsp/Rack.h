// The rack: which modules exist, their jacks and knobs (single source for the
// engine, the host parameters, the presets and the editor), and the cables.
#pragma once

#include "Modules.h"

#include <string>

namespace serge
{

enum class Type : uint8_t
{
  Key, Ext, Nto, Dsg, Dtg, Ssg, Rnd, VcmTop, VcmMid, VcmBot, Vcfq, ResEq, Ring, Vca, Uap, Comp, Schmitt, Proc, PkTr, Mixer, Out
};

// Jack colours of the Serge panels: black = AC coupled audio, blue = DC
// coupled (audio or control), red = pulses. All of them can be connected together.
enum class Jack : uint8_t { Audio, Dc, Pulse };
struct PortDef { const char* name; Jack kind; float r; };    // r: input (or output) resistance, ohm
struct KnobDef
{
  const char* id; const char* name; float lo, hi, def;
  const char* choices = nullptr;                             // "A|B|C": a switch
};
struct TypeDef
{
  Type type;
  std::vector<PortDef> in, out;
  std::vector<KnobDef> knobs;
};
struct ModuleDef
{
  const char* id;       // prefix of the parameter and jack ids
  const char* title;
  Type type;
};

inline const TypeDef& typeDef(Type t)
{
  constexpr Jack A = Jack::Audio, D = Jack::Dc, P = Jack::Pulse;
  static const std::vector<TypeDef> defs = {
      {Type::Key, {}, {{"PITCH", D, 330}, {"GATE", P, 330}, {"TRIG", P, 330}, {"VEL", D, 330}, {"TOUCH", D, 330}, {"WHEEL", D, 330}, {"BREATH", D, 330}, {"FOOT", D, 330}, {"BEND", D, 330}}, {}},
      {Type::Ext, {}, {{"IN L", A, 330}, {"IN R", A, 330}}, {}},
      {Type::Nto, {{"1V/OCT", D, 196e3f}, {"PORT", D, 100e3f}, {"VC F", D, 50e3f}, {"FM", A, 33e3f}, {"VC FM", D, 22e3f}, {"VC WAVE", D, 50e3f}, {"SYNC", P, 22e3f}, {"VC PORT", D, 22e3f}},
       {{"SINE", A, 330}, {"TRI", D, 330}, {"SAW", D, 330}, {"VAR", A, 330}},
       {{"Freq", "FREQ", -7, 7, 0}, {"Fine", "FINE", -1, 1, 0}, {"VcF", "VC F", -1, 1, 0}, {"Fm", "FM", 0, 10, 0}, {"Wave", "WAVE", 0, 10, 4}, {"VcW", "VC WAVE", -1, 1, 0}, {"Port", "PORT", 0, 10, 0}}},
      {Type::Dsg, {{"IN", D, 50e3f}, {"TRIG", P, 50e3f}, {"VC", D, 50e3f}, {"1V/OCT", D, 82e3f}}, {{"OUT", D, 100}, {"+/-", A, 330}, {"END", P, 1000}},
       {{"Rise", "RISE", 0, 10, 2}, {"Fall", "FALL", 0, 10, 5}, {"Vc", "VC", -1, 1, 0}, {"Dest", "VC TO", 0, 2, 1, "RISE|BOTH|FALL"}}},
      {Type::Dtg, {{"TRIG", P, 50e3f}, {"VC", D, 50e3f}}, {{"OUT", D, 100}, {"END", P, 1000}},
       {{"Rise", "RISE", 0, 10, 1}, {"Fall", "FALL", 0, 10, 5}, {"Vc", "VC", -1, 1, 0}}},
      {Type::Ssg, {{"SM IN", D, 33e3f}, {"SM VC", D, 50e3f}, {"HOLD", P, 48e3f}, {"ST IN", D, 33e3f}, {"ST VC", D, 50e3f}, {"SAMPLE", P, 100e3f}},
       {{"SMOOTH", D, 330}, {"CYCLE", P, 3300}, {"STEPPED", D, 330}, {"CYCLE", P, 3300}, {"COUPLER", P, 1650}, {"HOT", D, 3300}},
       {{"SmR", "SMOOTH", 0, 10, 6}, {"SmV", "SM VC", 0, 1, 0}, {"StR", "STEPPED", 0, 10, 10}, {"StV", "ST VC", 0, 1, 0}}},
      {Type::Rnd, {{"VC RATE", D, 50e3f}, {"SAMPLE", P, 47e3f}}, {{"WHITE", A, 330}, {"PINK", A, 1000}, {"S/H SRC", D, 330}, {"HELD", D, 820}, {"SMOOTH", D, 330}, {"STEPPED", D, 330}, {"PULSE", P, 1650}},
       {{"Rate", "RATE", 0, 10, 5}, {"Vc", "VC", 0, 1, 0}}},
      {Type::VcmTop, {{"IN", A, 100e3f}, {"VC", D, 50e3f}}, {{"OUT", A, 330}}, {{"Gain", "GAIN", 0, 10, 4}, {"Mode", "RANGE", 0, 1, 1, "LO|HI"}}},
      {Type::VcmMid, {{"IN 1", A, 100e3f}, {"IN 2", D, 100e3f}, {"VC", D, 15e3f}}, {{"OUT", A, 330}}, {{"Fold", "FOLD", 0, 10, 3}}},
      {Type::VcmBot, {{"IN 1", A, 33e3f}, {"IN 2", A, 33e3f}, {"VC", D, 100e3f}}, {{"OUT", A, 500}, {"SQUARE", D, 3300}}, {{"Amt", "EVEN", 0, 10, 5}}},
      {Type::Vcfq, {{"IN", A, 50e3f}, {"AGC IN", A, 32e3f}, {"TRIG", P, 47e3f}, {"1V/OCT", D, 100e3f}, {"VC F", D, 47e3f}, {"VC Q", D, 47e3f}},
       {{"LOW", D, 330}, {"BAND", D, 330}, {"HIGH", D, 330}, {"NOTCH", D, 330}},
       {{"Freq", "FREQ", 0, 10, 5}, {"Gain", "GAIN", 0, 10, 5}, {"VcF", "VC F", -1, 1, 0}, {"Q", "Q", 0, 10, 1}, {"Rng", "RANGE", 0, 1, 0, "AUDIO|SUB"}}},
      {Type::ResEq, {{"IN", A, 50e3f}}, {{"OUT", A, 330}, {"COMB UP", A, 330}, {"COMB DN", A, 330}},
       {{"B0", "29", -10, 10, 0}, {"B1", "61", -10, 10, 0}, {"B2", "115", -10, 10, 0}, {"B3", "218", -10, 10, 0}, {"B4", "411", -10, 10, 0}, {"B5", "777", -10, 10, 0},
        {"B6", "1.5K", -10, 10, 0}, {"B7", "2.8K", -10, 10, 0}, {"B8", "5.2K", -10, 10, 0}, {"B9", "11K", -10, 10, 0}, {"Lvl", "LEVEL", 0, 10, 7}}},
      {Type::Ring, {{"X", A, 16e3f}, {"Y", A, 33e3f}, {"VC X", D, 48e3f}, {"VC Y", D, 19e3f}}, {{"OUT", A, 330}}, {{"Bal", "X - XY", 0, 10, 10}}},
      {Type::Vca, {{"IN", A, 100e3f}, {"VC", D, 82e3f}}, {{"OUT", A, 330}}, {{"Gain", "GAIN", -10, 10, 0}}},
      {Type::Uap, {{"IN 1", A, 100e3f}, {"IN 2", A, 100e3f}, {"VC 1", D, 82e3f}, {"VC 2", D, 82e3f}, {"PAN", D, 150e3f}}, {{"OUT 1", A, 330}, {"OUT 2", A, 330}, {"MIX", A, 330}},
       {{"G1", "GAIN 1", -10, 10, 0}, {"G2", "GAIN 2", -10, 10, 0}, {"Pan", "PAN", -10, 10, 0}}},
      {Type::Comp, {{"+ IN", D, 32e3f}, {"- IN", D, 32e3f}}, {{"OUT", P, 330}}, {{"Th", "LEVEL", 0, 10, 2}}},
      {Type::Schmitt, {{"IN", D, 820e3f}}, {{"OUT", P, 330}}, {}},
      {Type::Proc, {{"A", D, 50e3f}, {"B", D, 50e3f}}, {{"OUT", D, 330}}, {{"A", "A", -1, 1, 1}, {"B", "B", -1, 1, 1}, {"Off", "OFFSET", -5, 5, 0}}},
      {Type::PkTr, {{"A", D, 100e3f}, {"B", D, 100e3f}, {"C", D, 100e3f}}, {{"PEAK", D, 330}, {"TROUGH", D, 330}}, {}},
      {Type::Mixer, {{"1", A, 50e3f}, {"2", A, 50e3f}, {"3", A, 50e3f}, {"4", A, 50e3f}}, {{"OUT", D, 330}}, {{"A", "1", 0, 10, 7}, {"B", "2", 0, 10, 7}, {"C", "3", 0, 10, 7}, {"D", "4", 0, 10, 7}}},
      {Type::Out, {{"LEFT", A, 50e3f}, {"RIGHT", A, 50e3f}, {"BOTH", A, 50e3f}}, {}, {}},
  };
  return defs[size_t(t)];
}

// Panel order (the editor lays the modules out from the same table)
inline const std::vector<ModuleDef>& rack()
{
  static const std::vector<ModuleDef> m = {
      {"key", "KEYBOARD / MIDI", Type::Key}, {"ext", "EXT", Type::Ext},
      {"ntoA", "NTO A", Type::Nto}, {"ntoB", "NTO B", Type::Nto},
      {"dsg1", "SLOPE 1", Type::Dsg}, {"dsg2", "SLOPE 2", Type::Dsg},
      {"dtg1", "TRANSIENT 1", Type::Dtg}, {"dtg2", "TRANSIENT 2", Type::Dtg},
      {"ssg", "SMOOTH / STEPPED", Type::Ssg}, {"rnd", "RANDOM SOURCE", Type::Rnd},
      {"vcmT", "VCM SQUEEZE", Type::VcmTop}, {"vcmM", "VCM ODD", Type::VcmMid}, {"vcmB", "VCM EVEN", Type::VcmBot},
      {"vcfA", "VCFQ A", Type::Vcfq}, {"vcfB", "VCFQ B", Type::Vcfq},
      {"req", "RESONANT EQ", Type::ResEq}, {"ring", "RING", Type::Ring},
      {"vca1", "VCA 1", Type::Vca}, {"vca2", "VCA 2", Type::Vca}, {"uap", "UNIVERSAL AUDIO PROCESSOR", Type::Uap},
      {"com1", "COMP 1", Type::Comp}, {"com2", "COMP 2", Type::Comp}, {"smt", "SCHMITT", Type::Schmitt},
      {"prc1", "PROCESSOR 1", Type::Proc}, {"prc2", "PROCESSOR 2", Type::Proc}, {"prc3", "PROCESSOR 3", Type::Proc},
      {"pkt", "PEAK / TROUGH", Type::PkTr}, {"mix1", "MIXER 1", Type::Mixer}, {"mix2", "MIXER 2", Type::Mixer},
      {"out", "OUTPUT", Type::Out}};
  return m;
}
constexpr int kModules = 30;
constexpr int kMaxIn = 8, kMaxOut = 9, kMaxKnobs = 11;
constexpr int kMaxCables = 96;

// flat jack numbers: port = first[module] + index
struct Ports
{
  struct Ref { int module, index; };
  std::vector<Ref> in, out;
  int firstIn[kModules + 1], firstOut[kModules + 1], firstKnob[kModules + 1];
  std::vector<KnobDef> knobs;
};
inline const Ports& ports()
{
  static const Ports p = [] {
    Ports q;
    int k = 0;
    for (int m = 0; m < kModules; ++m)
    {
      const auto& t = typeDef(rack()[size_t(m)].type);
      q.firstIn[m] = int(q.in.size());
      q.firstOut[m] = int(q.out.size());
      q.firstKnob[m] = k;
      for (int i = 0; i < int(t.in.size()); ++i) q.in.push_back({m, i});
      for (int i = 0; i < int(t.out.size()); ++i) q.out.push_back({m, i});
      for (const auto& d : t.knobs) { q.knobs.push_back(d); ++k; }
    }
    q.firstIn[kModules] = int(q.in.size());
    q.firstOut[kModules] = int(q.out.size());
    q.firstKnob[kModules] = k;
    return q;
  }();
  return p;
}
inline int numIn() { return ports().firstIn[kModules]; }
inline int numOut() { return ports().firstOut[kModules]; }
inline int numKnobs() { return ports().firstKnob[kModules]; }

// "ntoA.SINE" / "vcfA.VC F": stable names used by presets and the state.
// The two CYCLE jacks of the SSG get an index so that names stay unique.
inline std::string jackId(bool output, int port)
{
  const auto& r = output ? ports().out[size_t(port)] : ports().in[size_t(port)];
  const auto& m = rack()[size_t(r.module)];
  const auto& list = output ? typeDef(m.type).out : typeDef(m.type).in;
  std::string s = std::string(m.id) + "." + list[size_t(r.index)].name;
  if (m.type == Type::Ssg && output && r.index == 3) s += "2";
  return s;
}
inline int findJack(bool output, const std::string& id)
{
  const int n = output ? numOut() : numIn();
  for (int i = 0; i < n; ++i)
    if (jackId(output, i) == id) return i;
  return -1;
}

// A cable: an output, an input and an in-line attenuverter (-1 .. +1).
struct Cable
{
  int16_t src = -1, dst = -1;
  float amount = 1.f;
  bool operator==(const Cable& o) const { return src == o.src && dst == o.dst && std::abs(amount - o.amount) < 1e-4f; }
};
struct Patch
{
  int n = 0;
  std::array<Cable, kMaxCables> c{};
  int find(int src, int dst) const
  {
    for (int i = 0; i < n; ++i)
      if (c[size_t(i)].src == src && c[size_t(i)].dst == dst) return i;
    return -1;
  }
  bool add(int src, int dst, float amount = 1.f)
  {
    if (src < 0 || dst < 0 || src >= numOut() || dst >= numIn()) return false;
    if (const int i = find(src, dst); i >= 0) { c[size_t(i)].amount = amount; return true; }
    if (n >= kMaxCables) return false;
    c[size_t(n++)] = {int16_t(src), int16_t(dst), amount};
    return true;
  }
  void remove(int i)
  {
    if (i < 0 || i >= n) return;
    for (int k = i; k + 1 < n; ++k) c[size_t(k)] = c[size_t(k + 1)];
    --n;
  }
  bool operator==(const Patch& o) const
  {
    if (n != o.n) return false;
    for (int i = 0; i < n; ++i)
      if (!(c[size_t(i)] == o.c[size_t(i)])) return false;
    return true;
  }
};

// ------------------------------------------------------------------ the plan
// Execution order of a patch. The modules that reach the output are grouped in
// strongly connected components, in topological order: a module outside any
// loop runs block by block with no delay at all; the modules of a feedback loop
// run together sample by sample, and only the cables that close the loop are
// one internal sample late (2.8 .. 11 us, in the range of the op-amps' own delays).
struct Plan
{
  struct In { int16_t src; bool late; float gain; int16_t cable; };
  struct Mod { uint8_t module; uint32_t patched, used, keyed; };
  struct Group { uint8_t first, count; bool loop; };
  int nMods = 0, nGroups = 0, nIn = 0;
  std::array<Mod, kModules> mods{};
  std::array<Group, kModules> groups{};
  std::array<In, kMaxCables> ins{};
  std::array<std::array<int16_t, kMaxIn + 1>, kModules> inStart{};    // per position, per input: range in ins
  Patch patch;
};

inline void compilePlan(const Patch& patch, Plan& p)
{
  p = Plan();
  p.patch = patch;
  const auto& pt = ports();
  const int outMod = kModules - 1;
  std::vector<std::vector<int>> pred(kModules);
  for (int i = 0; i < patch.n; ++i)
  {
    const auto& c = patch.c[size_t(i)];
    pred[size_t(pt.in[size_t(c.dst)].module)].push_back(pt.out[size_t(c.src)].module);
  }
  // Tarjan from the output along the predecessors: components come out sources first
  std::vector<int> idx(kModules, -1), low(kModules, 0), stack;
  std::vector<char> on(kModules, 0);
  int counter = 0;
  std::vector<std::vector<int>> comps;
  struct Rec
  {
    static void visit(int v, const std::vector<std::vector<int>>& pr, std::vector<int>& ix, std::vector<int>& lw, std::vector<int>& st,
                      std::vector<char>& os, int& cnt, std::vector<std::vector<int>>& out, std::vector<int>& post)
    {
      ix[size_t(v)] = lw[size_t(v)] = cnt++;
      st.push_back(v);
      os[size_t(v)] = 1;
      for (int w : pr[size_t(v)])
      {
        if (ix[size_t(w)] < 0)
        {
          visit(w, pr, ix, lw, st, os, cnt, out, post);
          lw[size_t(v)] = std::min(lw[size_t(v)], lw[size_t(w)]);
        }
        else if (os[size_t(w)]) lw[size_t(v)] = std::min(lw[size_t(v)], ix[size_t(w)]);
      }
      post.push_back(v);      // all the predecessors reached so far are before v
      if (lw[size_t(v)] == ix[size_t(v)])
      {
        std::vector<int> comp;
        int w;
        do
        {
          w = st.back();
          st.pop_back();
          os[size_t(w)] = 0;
          comp.push_back(w);
        } while (w != v);
        std::sort(comp.begin(), comp.end(), [&](int a, int b) { return std::find(post.begin(), post.end(), a) < std::find(post.begin(), post.end(), b); });
        out.push_back(comp);
      }
    }
  };
  std::vector<int> post;
  Rec::visit(outMod, pred, idx, low, stack, on, counter, comps, post);

  std::vector<int> position(kModules, -1), group(kModules, -1);
  for (const auto& comp : comps)
  {
    auto& g = p.groups[size_t(p.nGroups)];
    g.first = uint8_t(p.nMods);
    g.count = uint8_t(comp.size());
    g.loop = comp.size() > 1;
    for (int m : comp)
    {
      position[size_t(m)] = p.nMods;
      group[size_t(m)] = p.nGroups;
      p.mods[size_t(p.nMods++)] = {uint8_t(m), 0, 0, 0};
      for (int w : pred[size_t(m)]) g.loop |= w == m;
    }
    ++p.nGroups;
  }
  // loading of each output by the inputs it feeds (330 ohm .. 3.3k sources):
  // a few tenths of a dB with many cables, 10 % on the CYCLE and SQUARE jacks
  std::vector<double> load(size_t(numOut()), 0.0);
  for (int i = 0; i < patch.n; ++i)
  {
    const auto& r = pt.in[size_t(patch.c[size_t(i)].dst)];
    load[size_t(patch.c[size_t(i)].src)] += 1.0 / double(typeDef(rack()[size_t(r.module)].type).in[size_t(r.index)].r);
  }
  for (int pos = 0; pos < p.nMods; ++pos)
  {
    const int m = p.mods[size_t(pos)].module;
    const int nIn = int(typeDef(rack()[size_t(m)].type).in.size());
    for (int j = 0; j <= kMaxIn; ++j)
    {
      p.inStart[size_t(pos)][size_t(j)] = int16_t(p.nIn);
      if (j >= nIn) continue;
      for (int i = 0; i < patch.n; ++i)
      {
        const auto& c = patch.c[size_t(i)];
        if (c.dst != pt.firstIn[m] + j) continue;
        const auto& s = pt.out[size_t(c.src)];
        const double ro = typeDef(rack()[size_t(s.module)].type).out[size_t(s.index)].r;
        const bool late = group[size_t(s.module)] == group[size_t(m)] && position[size_t(s.module)] >= pos;
        p.ins[size_t(p.nIn++)] = {c.src, late, float(c.amount / (1.0 + ro * load[size_t(c.src)])), int16_t(i)};
        p.mods[size_t(pos)].patched |= 1u << j;
        if (rack()[size_t(s.module)].type == Type::Key && (s.index == 1 || s.index == 2)) p.mods[size_t(pos)].keyed |= 1u << j;   // GATE, TRIG
        p.mods[size_t(position[size_t(s.module)])].used |= 1u << s.index;
      }
    }
  }
}

} // namespace serge
