// Prints the operating point of a netlist with the C++ engine (compare with ngspice).
//   circuit_op file.cir node1 node2 ... [-p name=value ...]
#include "dsp/circuit/Circuit.h"
#include <cstdio>
#include <cstring>
int main(int argc, char** argv)
{
    if (argc < 2) { std::fprintf(stderr, "usage: circuit_op file.cir nodes... [-p k=v]\n"); return 2; }
    std::map<std::string, double> ov;
    std::vector<std::string> nodes;
    for (int i = 2; i < argc; ++i) {
        if (!std::strcmp(argv[i], "-p") && i + 1 < argc) {
            std::string kv = argv[++i];
            auto eq = kv.find('=');
            ov[kv.substr(0, eq)] = std::stod(kv.substr(eq + 1));
        } else nodes.push_back(argv[i]);
    }
    ems::spice::Circuit c;
    c.loadFile(argv[1], ov);
    bool ok = c.dcOp();
    std::printf("converged=%d unknowns=%d iterations=%d\n", ok, c.unknowns(), c.lastIterations);
    for (auto& n : nodes) std::printf("v(%s) = %.6e\n", n.c_str(), c.v(n));
    return ok ? 0 : 1;
}
