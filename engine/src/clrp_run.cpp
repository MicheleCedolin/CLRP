// clrp_run -- C++ counterpart of run_clrp.py (same options, same result files).
#include "clrp_runner.hpp"
int main(int argc, char** argv) {
    try {
        std::vector<std::string> args(argv + 1, argv + argc);
        for (auto& s : args) if (s == "-h" || s == "--help") { std::cout << "clrp_run: C++ CLRP heuristic laboratory (options as in run_clrp.py; see README_stageC.md)\n"; return 0; }
        return clrp::runner::run_all(clrp::runner::parse_args(args), std::cout);
    } catch (std::exception& e) { std::cerr << "ERROR: " << e.what() << "\n"; return 2; }
}
