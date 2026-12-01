#!/usr/bin/env python3
"""Reference renders of the MDM1 tom engines, played by SuperCollider itself.

Extracts the helpers (~drumOut, ~drumGateEnv, ~drumClickEnv) and the tom
SynthDefs from studio/modules/drums.scd, writes an sclang script that renders
every engine in NRT (48 kHz, block 64, like the studio server) and runs it.
The C++ port (tom_render --engine) is then compared to these files
(tools/compare.py).

usage: sc_reference.py <drums.scd> <out dir> [sclang]
"""
import os
import re
import subprocess
import sys

DEFS = ["drumTomAnalog", "drumTom606", "drumTom707", "drumTom808", "drumTom909", "drumTomPhys",
        "drumSh4dTom", "drumMdEfmSd", "drumTomMembrane", "drumTomBessel",
        "drumTomElements", "drumTomRings", "drumTomMiPlaits", "drumBraidsTom", "drumModoTom"]


def block(text, start):
    """text from `start` to the end of its SynthDef (`}).add;`) / function (`};`)."""
    i = text.index(start)
    if start.startswith("SynthDef"):
        j = text.index("}).add;", i)
        return text[i:j + len("}).add;")]
    depth = 0
    k = text.index("{", i)
    for n in range(k, len(text)):
        if text[n] == "{":
            depth += 1
        elif text[n] == "}":
            depth -= 1
            if depth == 0:
                return text[i:n + 2]
    raise ValueError(start)


def main():
    drums, out = sys.argv[1], os.path.abspath(sys.argv[2])
    sclang = sys.argv[3] if len(sys.argv) > 3 else "/Applications/SuperCollider.app/Contents/MacOS/sclang"
    os.makedirs(out, exist_ok=True)
    text = open(drums, encoding="utf-8").read()
    helpers = [block(text, "~drumOut = {"), block(text, "~drumGateEnv = {"), block(text, "~drumClickEnv = {")]
    defs = [block(text, "SynthDef(\\%s," % d) for d in DEFS]
    # SynthDef(...).add -> collected in a list (NRT: sent with /d_recv)
    defs = [re.sub(r"\}\)\.add;$", "}),", d) for d in defs]

    # cases: name, def, note args, gate off time, length, extra args
    cases = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "sc_cases.txt")).read().strip().splitlines()

    scd = []
    scd.append("(\nvar defs, cases, dir = \"%s\";\n" % out)
    scd.extend(h + "\n" for h in helpers)
    scd.append("defs = [\n" + "\n".join(defs) + "\n];\n")
    scd.append("cases = [\n")
    for line in cases:
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        name, sdef, off, length, args = [s.strip() for s in line.split("|")]
        scd.append("  [\"%s\", \\%s, %s, %s, [%s]],\n" % (name, sdef, off, length, args))
    scd.append("];\n")
    scd.append(r"""
fork {
  cases.do { |c|
    var name = c[0], sdef = c[1], off = c[2], len = c[3], args = c[4];
    var def = defs.detect { |d| d.name.asSymbol == sdef };
    var score = Score([
      [0.0, ['/d_recv', def.asBytes]],
      [0.0, (['/s_new', sdef, 1000, 0, 0, \out, 0, \amp, 0.8, \gate, 1] ++ args)],
      [off, ['/n_set', 1000, \gate, 0]],
      [len, ['/c_set', 0, 0]]
    ]);
    var cond = Condition.new;
    var opts = ServerOptions.new.numOutputBusChannels_(2).sampleRate_(48000).blockSize_(64)
      .memSize_(65536).verbosity_(-1);
    score.recordNRT(dir +/+ (name ++ ".osc"), dir +/+ (name ++ ".wav"), sampleRate: 48000,
      headerFormat: "WAV", sampleFormat: "float", options: opts, duration: len,
      action: { cond.test = true; cond.signal });
    cond.wait;
    ("rendered " ++ name).postln;
  };
  0.exit;
};
)
""")
    path = os.path.join(out, "ref.scd")
    open(path, "w", encoding="utf-8").write("".join(scd))
    subprocess.run([sclang, path], check=False, timeout=900)


if __name__ == "__main__":
    main()
