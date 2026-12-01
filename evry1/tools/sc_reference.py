#!/usr/bin/env python3
"""Reference renders of the MPE synths, played by SuperCollider itself.

Loads studio/modules/synths/mpe_synths.scd in sclang (the SynthDefs are only
described, no server), then renders every synth of the catalogue in NRT
(96 kHz, block 128 like EVRY-1; EVRY_SR / EVRY_BLOCK to change) with a fixed expression: one note,
amp / mod / wheel constant, pan 0 (centre), gate closed at `hold`.
The C++ port renders the same case with
    evry_render <index> out.wav <seconds> <note> amp=.. mod=.. wheel=.. hold=..
and tools/compare.py compares the two.

usage: sc_reference.py <synths dir> <out dir> [seconds] [note] [amp] [mod] [hold] [wheel] [first] [last] [sclang]
(synths dir: studio/modules/synths, the three mpe_*.scd files are loaded)
"""
import os
import subprocess
import sys

DEFS = [
    "roli_kaivoY001",
    "roli_kaivo_sub",
    "roli_kaivo_fm",
    "roli_kaivo_wvlt",
    "roli_kaivo_dualfm",
    "roli_fbsine",
    "roli_fbsine_moog",
    "roli_fbsine_select",
    "roli_fbsine_wvlt",
    "roli_oregon",
    "roli_oregon_moog",
    "roli_oregon_ring",
    "roli_oregon_friction",
    "roli_plaits_classic",
    "roli_plaits_fm",
    "roli_plaits_formant",
    "roli_plaits_harm",
    "roli_plaits_wave",
    "roli_plaits_chord",
    "roli_plaits_speech",
    "roli_plaits_grain",
    "roli_plaits_friction",
    "roli_rings_bow",
    "roli_rings_sym",
    "roli_rings_string",
    "roli_rings_fm",
    "roli_rings_kaivo",
    "roli_rings_oregon",
    "roli_pulse_moog",
    "roli_dual_saw",
    "roli_klank_bow",
    "roli_phase_moog",
    "roli_comb_friction",
    "roli_henon",
    "roli_bessel_pad",
    "roli_bessel_shimmer",
    "roli_bessel_klank",
    "roli_bessel_feedback",
    "roli_bessel_fb_plate",
    "roli_bessel_square",
    "roli_bessel_saw",
    "roli_bessel_fm",
    "roli_bessel_ring",
    "roli_juno_pad",
    "roli_juno_pwm",
    "roli_juno_brass",
    "roli_juno_bass",
    "roli_juno_pluck",
    "roli_juno_strings",
    "roli_sh4d_supersaw",
    "roli_sh4d_crossfm",
    "roli_sh4d_ring",
    "roli_sh4d_noise",
    "roli_sh4d_wave",
    "roli_sh4d_pulse",
    "roli_sh4d_resonator",
    "roli_mini_poly",
    "roli_mini_sync",
    "roli_mini_tri",
    "roli_mini_chord",
    "roli_mini_drift",
    "roli_mi_plaits_va",
    "roli_mi_plaits_ws",
    "roli_mi_plaits_fm",
    "roli_mi_plaits_wt",
    "roli_mi_plaits_speech",
    "roli_mi_plaits_particle",
    "roli_mi_plaits_string",
    "roli_mi_plaits_modal",
    "roli_mi_braids_sub",
    "roli_mi_braids_sync",
    "roli_mi_braids_swarm",
    "roli_mi_braids_harmo",
    "roli_mi_braids_fbfm",
    "roli_mi_braids_bowed",
    "roli_mi_braids_bell",
    "roli_mi_braids_wtbl",
    "roli_mi_rings_modal",
    "roli_mi_rings_sympa",
    "roli_mi_rings_string",
    "roli_mi_rings_fm",
    "roli_mi_rings_chord",
    "roli_mi_rings_space",
    "roli_mi_rings_intern",
    "roli_mi_rings_peace",
    "roli_mi_elem_bow",
    "roli_mi_elem_blow",
    "roli_mi_elem_strike",
    "roli_mi_elem_mallet",
    "roli_mi_elem_hybrid",
    "roli_mi_elem_string",
    "roli_mi_elem_strings",
    "roli_mi_elem_bell",
    "roli_mi_tides_freq",
    "roli_mi_tides_amps",
    "roli_mi_tides_phase",
    "roli_mi_tides_fold",
    "roli_mi_tides_harm",
    "roli_mi_tides_ar",
    "roli_mi_tides_ring",
    "roli_mi_tides_drone",
    "roli_mi_omi_keys",
    "roli_mi_omi_bell",
    "roli_mi_omi_bass",
    "roli_mi_omi_brass",
    "roli_mi_omi_growl",
    "roli_mi_omi_pad",
    "roli_mi_omi_pluck",
    "roli_mi_omi_metal",
    "roli_pi_square",
    "roli_pi_string",
    "roli_pi_bass",
    "roli_pi_brass",
    "roli_pi_fm",
    "roli_pi_grain",
    "roli_pi_grand",
    "roli_pi_kaivo",
    "roli_pi_fbsine",
    "roli_pi_oregon",
    "roli_pi_bessel",
    "roli_pi_henon",
    "roli_pi_juno",
    "roli_pi_sh4d",
    "roli_pi_mini",
    "roli_pi_klank",
    "roli_pi_mi_plaits",
    "roli_pi_mi_braids",
    "roli_pi_mi_rings",
    "roli_pi_mi_elem",
    "roli_pi_mi_omi",
    "roli_pi_mi_tides",
]


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        sys.exit(1)
    sdir = os.path.abspath(sys.argv[1])
    out = os.path.abspath(sys.argv[2])
    seconds = float(sys.argv[3]) if len(sys.argv) > 3 else 4.0
    note = int(sys.argv[4]) if len(sys.argv) > 4 else 60
    amp = float(sys.argv[5]) if len(sys.argv) > 5 else 0.7
    mod = float(sys.argv[6]) if len(sys.argv) > 6 else 0.4
    hold = float(sys.argv[7]) if len(sys.argv) > 7 else 2.0
    wheel = float(sys.argv[8]) if len(sys.argv) > 8 else 0.0
    first = int(sys.argv[9]) if len(sys.argv) > 9 else 0
    last = int(sys.argv[10]) if len(sys.argv) > 10 else len(DEFS) - 1
    sclang = sys.argv[11] if len(sys.argv) > 11 else "/Applications/SuperCollider.app/Contents/MacOS/sclang"
    rate = int(os.environ.get("EVRY_SR", "96000"))
    block = int(os.environ.get("EVRY_BLOCK", str(64 * rate // 48000)))
    os.makedirs(out, exist_ok=True)
    names = ", ".join("\\" + d for d in DEFS)
    files = ", ".join('"%s/%s"' % (sdir, f) for f in ["mpe_synths.scd", "mpe_mi_synths.scd", "mpe_piano_synths.scd"])
    script = f"""
(
var defs = [{names}];
var cond = Condition.new;
[{files}].do {{ |f| thisProcess.interpreter.executeFile(f) }};
Routine {{
    defs.do {{ |name, i| if((i >= {first}) and: (i <= {last})) {{
        var desc = SynthDescLib.global.at(name);
        var score, opts, path = "{out}/sc" ++ i ++ ".wav";
        if(desc.isNil) {{ ("missing " ++ name).postln }} {{
            score = Score([
                [0.0, [\\d_recv, desc.def.asBytes]],
                [0.0, [\\s_new, name, 1000, 0, 0, \\freq, {note}.midicps, \\amp, {amp}, \\vel, {amp},
                       \\mod, {mod}, \\bend, 0, \\wheel, {wheel}, \\pan, 0]],
                [{hold}, [\\n_set, 1000, \\gate, 0]],
                [{seconds}, [\\c_set, 0, 0]]
            ]);
            opts = ServerOptions.new.numOutputBusChannels_(2).numInputBusChannels_(2).blockSize_({block})
                .sampleRate_({rate}).memSize_(65536);
            cond.test = false;
            score.recordNRT(nil, path, nil, {rate}, "WAV", "float", opts, "", {seconds}, {{ cond.test = true; cond.signal }});
            cond.wait;
            (name ++ " -> " ++ path).postln;
        }};
    }} }};
    0.exit;
}}.play(AppClock);
)
"""
    path = os.path.join(out, "render.scd")
    with open(path, "w") as f:
        f.write(script)
    subprocess.run([sclang, path], check=False)


if __name__ == "__main__":
    main()
