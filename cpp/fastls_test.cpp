// fastls_test.cpp -- equivalence test of the O(1) screening (fast_ls) against the plain scan
//   fastls_test <seeds> inst1.dat [inst2.dat ...]
// Two walks per seed from a GRASP start: (a) first-improvement descent over all 11 first-improvement neighbourhoods, (b) best-improvement descent over
// the 15 route-level operators of the hgamp preset. In EVERY state of both walks (and at the local optima) each operator is run with fast_ls = false and
// true, as first_move (the 11 operators of first_move) and as best_move (the 15 of hgamp): found / not found, objective (bit for bit), the returned
// routes and the candidate counter must agree.
#include "clrp.hpp"
#include <cstdio>
using namespace clrp;
int main(int argc, char** argv) {
  if (argc < 3) { std::fprintf(stderr, "usage: fastls_test seeds inst...\n"); return 2; }
  int seeds = std::atoi(argv[1]); long long cmp_f = 0, cmp_b = 0, bad = 0, found_f = 0, found_b = 0;
  const vector<string> hg = {"intra_relocate1", "intra_relocate2", "inter_relocate1", "inter_relocate2", "inter_relocate2_rev", "intra_swap11", "inter_swap11", "inter_swap21",
                             "inter_swap22", "inter_swap22_rev", "intra_2opt", "two_opt_star", "two_opt_star_rev", "depot_reassign", "route_split"};
  for (int a = 2; a < argc; a++) {
    Instance I = read_instance(argv[a]); int K = I.n, p = I.m; vector<int> allowed(I.m); for (int d = 0; d < I.m; d++) allowed[d] = d;
    long long c0 = cmp_f + cmp_b;
    for (int s = 1; s <= seeds; s++) for (int walk = 0; walk < 2; walk++) {
      Rng rng(s); Solution S; if (!grasp_construct(I, K, allowed, rng, S)) continue; S = normalize(I, S);
      double z = objective(I, S);
      for (int step = 0; step < 4000; step++) {
        std::optional<std::pair<Solution, double>> adv;                       // the move the walk follows
        for (auto& nm : first_ops()) {
          fast_ls = false; G().cand = 0; auto r0 = first_move(nm, I, S, K, p, allowed, z); long long n0 = G().cand;
          fast_ls = true;  G().cand = 0; auto r1 = first_move(nm, I, S, K, p, allowed, z); long long n1 = G().cand;
          cmp_f++; bool ok = (bool)r0 == (bool)r1 && n0 == n1;
          if (ok && r0) { ok = same_solution(r0->first, r1->first) && r0->second == r1->second; found_f++; }
          if (!ok) { bad++; std::printf("MISMATCH first %s seed %d walk %d step %d op %s found %d/%d cand %lld/%lld\n", argv[a], s, walk, step, nm.c_str(), (int)(bool)r0, (int)(bool)r1, n0, n1); }
          if (walk == 0 && r0 && !adv) adv = r0;                              // first-improvement walk: first operator with a move (order of first_ops)
        }
        std::optional<std::pair<Solution, double>> advb;
        for (auto& nm : hg) {
          fast_ls = false; G().cand = 0; Best r0 = best_move(nm, I, S, K, p, allowed); long long n0 = G().cand;
          fast_ls = true;  G().cand = 0; Best r1 = best_move(nm, I, S, K, p, allowed); long long n1 = G().cand;
          cmp_b++; bool ok = (bool)r0 == (bool)r1 && n0 == n1;
          if (ok && r0) { ok = same_solution(r0->second, r1->second) && r0->first == r1->first; found_b++; }
          if (!ok) { bad++; std::printf("MISMATCH best %s seed %d walk %d step %d op %s found %d/%d cand %lld/%lld\n", argv[a], s, walk, step, nm.c_str(), (int)(bool)r0, (int)(bool)r1, n0, n1); }
          if (walk == 1 && r0 && !advb) advb = std::make_pair(r0->second, r0->first);   // best-improvement walk: first operator (hgamp order) with a move
        }
        if (walk == 0 && adv) { S = adv->first; z = adv->second; continue; }
        if (walk == 1 && advb) { S = advb->first; z = advb->second; continue; }
        break;
      }
    }
    std::printf("%s: %lld comparisons\n", argv[a], cmp_f + cmp_b - c0);
  }
  std::printf("TOTAL first %lld (%lld with a move), best %lld (%lld with a move), %lld mismatches\n", cmp_f, found_f, cmp_b, found_b, bad);
  return bad ? 1 : 0;
}
