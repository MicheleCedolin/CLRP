// fastrepair_test.cpp -- equivalence test of the early skip in the insertion table (fast_repair) against the full scan
//   fastrepair_test <seeds> inst1.dat [inst2.dat ...]
// For every seed a GRASP solution is destroyed (random / related / worst, q = 5, 15, 30, 50 % of n) and repaired (greedy / regret-2) with fast_repair = false and true,
// from the same RNG state: found / not found, objective (bit for bit) and routes must agree.
#include "clrp_heur.hpp"
#include <cstdio>
using namespace clrp;
int main(int argc, char** argv) {
  if (argc < 3) { std::fprintf(stderr, "usage: fastrepair_test seeds inst...\n"); return 2; }
  int seeds = std::atoi(argv[1]); long long cmp = 0, bad = 0, found = 0;
  DestroyFn D[3] = {destroy_random, destroy_related, destroy_worst}; RepairFn R[2] = {repair_greedy, repair_regret2};
  for (int a = 2; a < argc; a++) {
    Instance I = read_instance(argv[a]); int K = I.n; vector<int> allowed(I.m); for (int d = 0; d < I.m; d++) allowed[d] = d; long long c0 = cmp;
    for (int s = 1; s <= seeds; s++) {
      Rng g(s); Solution base; if (!grasp_construct(I, K, allowed, g, base)) continue; base = normalize(I, base);
      for (int di = 0; di < 3; di++) for (double frac : {0.05, 0.15, 0.30, 0.50}) for (int ri = 0; ri < 2; ri++) {
        int q = std::max(1, std::min(I.n - 1, (int)std::nearbyint(frac * I.n)));
        Rng r0(1000 * s + 10 * di + ri); vector<int> removed = D[di](I, base, q, r0); Solution partial = partial_remove(I, base, removed);
        Rng ra(7 * s + ri), rb(7 * s + ri); Solution o0, o1;
        fast_repair = false; bool f0 = R[ri](I, partial, removed, K, allowed, ra, o0);
        fast_repair = true;  bool f1 = R[ri](I, partial, removed, K, allowed, rb, o1);
        cmp++; bool ok = f0 == f1; if (ok && f0) { ok = same_solution(o0, o1) && objective(I, o0) == objective(I, o1); found++; }
        if (!ok) { bad++; std::printf("MISMATCH %s seed %d destroy %d q %d repair %d\n", argv[a], s, di, q, ri); }
      }
    }
    std::printf("%s: %lld comparisons\n", argv[a], cmp - c0);
  }
  std::printf("TOTAL %lld repairs (%lld with a solution), %lld mismatches\n", cmp, found, bad);
  return bad ? 1 : 0;
}
