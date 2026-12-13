// stageA_test.cpp -- smoke test of the library core (instance, GRASP construction, first-improvement descent, objective, feasibility)
//   stageA_test inst.dat [seeds=3]
#include "clrp.hpp"
#include <cstdio>
using namespace clrp;
int main(int argc, char** argv) {
  if (argc < 2) { std::fprintf(stderr, "usage: stageA_test inst.dat [seeds]\n"); return 2; }
  Instance I = read_instance(argv[1]); int seeds = argc > 2 ? std::atoi(argv[2]) : 3, bad = 0; int K = I.n, p = I.m;
  vector<int> allowed(I.m); for (int d = 0; d < I.m; d++) allowed[d] = d;
  std::printf("%s: n=%d m=%d Q=%g\n", argv[1], I.n, I.m, I.Q);
  for (int s = 1; s <= seeds; s++) {
    Rng rng(s); Solution S; if (!grasp_construct(I, K, allowed, rng, S)) { std::printf("seed %d: construction failed\n", s); bad++; continue; }
    S = normalize(I, S); double z0 = objective(I, S); bool f0 = feasible(I, S, K, p);
    LS l = first_descent(I, S, K, p, allowed, "loffler9", -1); double z1 = objective(I, l.sol); bool f1 = feasible(I, l.sol, K, p);
    bool ok = f0 && f1 && std::fabs(z1 - l.z) <= 1e-7 * std::max(1.0, std::fabs(z1)) && z1 <= z0 + 1e-9; if (!ok) bad++;
    std::printf("seed %d: construct %.4f -> descent %.4f (%lld moves) feasible %d/%d  %s\n", s, z0, z1, (long long)l.moves, (int)f0, (int)f1, ok ? "ok" : "FAIL");
  }
  std::printf(bad ? "STAGEA TEST FAILED\n" : "STAGEA TEST OK\n"); return bad ? 1 : 0;
}
