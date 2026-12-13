"""Small ngspice driver for the extraction scripts (spice/extract_*.py).

run(bench, params, control) writes a temporary bench in spice/tb (so that the
relative includes of the circuits resolve), runs ngspice in batch mode with the
C locale and returns the text output; wrdata files are read back as numpy
arrays (one time column per vector, as ngspice writes them).
"""
import os, re, subprocess, tempfile
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
TB = os.path.join(HERE, "tb")
ENV = dict(os.environ, LC_ALL="C")


def run(circuit, extra="", params=None, control="", tag="x"):
    """circuit: name in spice/circuits; extra: bench lines (sources, loads);
    params: dict for alterparam; control: .control body (after the alterparams)."""
    params = params or {}
    alters = "".join(f"alterparam {k}={v}\n" for k, v in params.items())
    body = (f"* {tag}\n.include ../circuits/{circuit}.cir\n{extra}\n.control\n{alters}"
            + ("reset\n" if params else "") + control + "\n.endc\n.end\n")
    fd, path = tempfile.mkstemp(prefix="_ex_", suffix=".cir", dir=TB)
    with os.fdopen(fd, "w") as f:
        f.write(body)
    try:
        out = subprocess.run(["ngspice", "-b", os.path.basename(path)], cwd=TB, env=ENV,
                             capture_output=True, text=True).stdout
    finally:
        os.remove(path)
    return out


def values(out):
    """'name = value' lines of a print / meas output"""
    return {m.group(1): float(m.group(2)) for m in re.finditer(r"^(\S+)\s+=\s+(\S+)", out, re.M)
            if re.fullmatch(r"[-+0-9.eE]+", m.group(2))}


def wrfile(tag):
    return os.path.join(tempfile.gettempdir(), f"ems_{tag}_{os.getpid()}.txt")


def load(path, nvec):
    """wrdata file with nvec vectors (x y pairs) -> t, [y...]"""
    d = np.loadtxt(path)
    os.remove(path)
    return d[:, 0], [d[:, 2 * k + 1] for k in range(nvec)]


def edges(t, v, level=None, rising=True):
    """interpolated crossing times of v through level (default: mid range)"""
    if level is None:
        level = 0.5 * (v.max() + v.min())
    a, b = v[:-1] - level, v[1:] - level
    idx = np.where((a < 0) & (b >= 0))[0] if rising else np.where((a > 0) & (b <= 0))[0]
    return t[idx] + (-a[idx]) / (b[idx] - a[idx]) * (t[idx + 1] - t[idx])
