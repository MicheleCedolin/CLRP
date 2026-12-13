// clrp_wasm.cpp -- entry point of the web engine (wasm32-wasi command module, run by js/clrp-wasi.js).
// Same options and result files as clrp_run (src/clrp_run.cpp).
#include "../src/clrp_runner.hpp"
int main(int argc, char** argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    return clrp::runner::run_all(clrp::runner::parse_args(args), std::cout);
}
