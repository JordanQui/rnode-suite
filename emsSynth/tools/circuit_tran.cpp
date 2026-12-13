// Fixed-step transient of a netlist with the C++ engine.
//   circuit_tran file.cir tstop step node [-p k=v ...] [-from t] [-be] [-dump file]
// Prints min, max, mean and the frequency (rising mean crossings) of the node
// over [from, tstop], and the wall time. -dump writes "t v" lines (for comparison
// with an ngspice wrdata file).
#include "dsp/circuit/Circuit.h"
#include <chrono>
#include <cstdio>
#include <cstring>
// Advance by h, halving the step where Newton fails. Records the smallest sub-step used.
static bool stepHalving(ems::spice::Circuit& c, double h, int depth, double& minSub)
{
    if (c.step(h)) { minSub = std::min(minSub, h); return true; }
    if (depth == 0) return false;
    return stepHalving(c, h / 2, depth - 1, minSub) && stepHalving(c, h / 2, depth - 1, minSub);
}

int main(int argc, char** argv)
{
    if (argc < 5) { std::fprintf(stderr, "usage: circuit_tran file.cir tstop step node [-p k=v] [-from t] [-be]\n"); return 2; }
    std::map<std::string, double> ov;
    double from = 0.0;
    bool be = false;
    const char* dump = nullptr;
    for (int i = 5; i < argc; ++i) {
        if (!std::strcmp(argv[i], "-p") && i + 1 < argc) {
            std::string kv = argv[++i];
            auto eq = kv.find('=');
            ov[kv.substr(0, eq)] = std::stod(kv.substr(eq + 1));
        } else if (!std::strcmp(argv[i], "-from") && i + 1 < argc) from = std::stod(argv[++i]);
        else if (!std::strcmp(argv[i], "-be")) be = true;
        else if (!std::strcmp(argv[i], "-dump") && i + 1 < argc) dump = argv[++i];
    }
    ems::spice::Circuit c;
    c.loadFile(argv[1], ov);
    if (be) c.method = ems::spice::Integration::BackwardEuler;
    double tstop = std::stod(argv[2]), h = std::stod(argv[3]);
    int nd = c.node(argv[4]);
    if (!c.dcOp()) { std::printf("dc failed\n"); return 1; }
    auto t0 = std::chrono::steady_clock::now();
    std::vector<double> v, t;
    long fails = 0, iters = 0, steps = 0;
    double minSub = h;
    while (c.time() < tstop - 0.5 * h) {
        if (!c.step(h)) { // retry by recursive halving (down to h / 2^12)
            ++fails;
            if (!stepHalving(c, h, 12, minSub)) { std::printf("step failed at %g\n", c.time()); return 1; }
        }
        iters += c.lastIterations; ++steps;
        if (c.time() >= from) { v.push_back(c.v(nd)); t.push_back(c.time()); }
    }
    double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    if (dump) {
        if (FILE* f = std::fopen(dump, "w")) {
            for (size_t k = 0; k < v.size(); ++k) std::fprintf(f, "%.9e %.9e\n", t[k], v[k]);
            std::fclose(f);
        }
    }
    double mn = 1e9, mx = -1e9, mean = 0;
    for (double x : v) { mn = std::min(mn, x); mx = std::max(mx, x); mean += x; }
    mean /= v.size();
    std::vector<double> cr;
    for (size_t k = 1; k < v.size(); ++k)
        if (v[k - 1] < mean && v[k] >= mean) cr.push_back(t[k - 1] + (mean - v[k - 1]) / (v[k] - v[k - 1]) * (t[k] - t[k - 1]));
    double f = cr.size() > 1 ? (cr.size() - 1) / (cr.back() - cr.front()) : 0.0;
    std::printf("min=%.5f max=%.5f pp=%.5f mean=%.5f freq=%.3f Hz | steps=%ld iters/step=%.2f retries=%ld minstep=%.3g wall=%.2fs\n",
                mn, mx, mx - mn, mean, f, steps, (double)iters / steps, fails, minSub, wall);
    return 0;
}
