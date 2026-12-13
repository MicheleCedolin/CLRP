// clrp_verify -- C++ counterpart of verify_run.py: audits a results folder (stored solutions and campaign completeness).
//   clrp_verify <run folder> [--manifest jobs.txt | --no-manifest] [--allow-extra] [--kit-root .]
#include "clrp_verify.hpp"
int main(int argc, char** argv) { return clrp_vfy::verify_main(argc, argv); }
