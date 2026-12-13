#!/usr/bin/env python3
"""Pipeline smoke test WITHOUT R/irace:  KIT=... python3 dryrun.py <heuristic> --family P|B|T [--scale 0.02] [--evals 4]
 1. reads spaces/<h>/parameters.txt, draws random configurations (forbidden.txt respected) + the default one;
 2. calls target-runner exactly like irace does (config-id instance-id seed instance --name value ...) on training instances of the family;
 3. writes a fake best.csv, runs apply_tuned.py and validates the HP file with clrp_run (--hp-file);
 4. one clrp_run call with the tuned file on a TEST instance (hp_used must show the values).
Everything runs with a tiny budget (TUNE_SCALE 0.02); it checks plumbing, not tuning quality."""
import argparse, csv, os, random, re, subprocess, sys, tempfile
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.join(HERE, "..")

def parse(path):
    ps = []
    for l in open(path):
        m = re.match(r'^(\S+)\s+"--(\S+) "\s+([icr])\s+\((.*)\)\s*$', l)
        if m: ps.append((m.group(1), m.group(3), [x.strip() for x in m.group(4).split(",")]))
    return ps

def draw(ps, rng):
    c = {}
    for n, t, d in ps:
        c[n] = str(rng.randint(int(d[0]), int(d[1]))) if t == "i" else "%.4g" % rng.uniform(float(d[0]), float(d[1])) if t == "r" else rng.choice(d)
    return c

def forbidden(c, lines):
    env = {k: (v if v in ("0", "1") and k.startswith("op_") else float(v) if re.match(r"^-?[\d.eE+-]+$", v) else v) for k, v in c.items()}
    for l in lines:
        e = l.strip()
        if e and eval(e.replace("&", " and ").replace("|", " or "), {}, env): return True
    return False

def main():
    ap = argparse.ArgumentParser(); ap.add_argument("heuristic"); ap.add_argument("--family", required=True); ap.add_argument("--kit", default=os.environ.get("KIT", ""))
    ap.add_argument("--scale", type=float, default=0.02); ap.add_argument("--evals", type=int, default=4); ap.add_argument("--spaces", default=os.path.join(HERE, "spaces")); a = ap.parse_args()
    if not a.kit: sys.exit("set KIT or --kit")
    h, F = a.heuristic, a.family; sd = os.path.join(a.spaces, h)
    if os.path.exists(os.path.join(sd, "NO_TUNING")): print("%s: NO_TUNING (%s)" % (h, open(os.path.join(sd, "NO_TUNING")).read().strip())); return
    ps = parse(os.path.join(sd, "parameters.txt")); fb = open(os.path.join(sd, "forbidden.txt")).read().splitlines() if os.path.exists(os.path.join(sd, "forbidden.txt")) else []
    names = open(os.path.join(sd, "configurations.txt")).readline().split(); dflt = dict(zip(names, open(os.path.join(sd, "configurations.txt")).readlines()[1].split()))
    assert [p[0] for p in ps] == names, "parameters.txt and configurations.txt disagree"; assert not forbidden(dflt, fb), "default configuration is forbidden"
    train = [l.strip() for l in open(os.path.join(HERE, "families", F, "instances_train.txt")) if l.strip()]; test = [l.strip() for l in open(os.path.join(HERE, "families", F, "instances_test.txt")) if l.strip()]
    rng = random.Random(7); confs = [dflt]
    while len(confs) < a.evals:
        c = draw(ps, rng)
        if not forbidden(c, fb): confs.append(c)
    small = sorted(train, key=lambda i: int(float(open(os.path.join(a.kit, "data", F, i + ".dat")).readline().split()[0])))[:2]
    tmp = tempfile.mkdtemp(prefix="clrp_dry_"); env = dict(os.environ, CLRP_BIN=os.path.join(ROOT, "clrp_run"), CLRP_KIT=a.kit, CLRP_HEUR=h, CLRP_TUNE_SCALE=str(a.scale), TRLOG=os.path.join(tmp, "trlog.txt"), CLRP_TMP=tmp)
    res = []
    for ci, c in enumerate(confs, 1):
        for ii, inst in enumerate(small, 1):
            cmd = [os.path.join(HERE, "target-runner"), str(ci), str(ii), str(1000 + ci * 17 + ii), inst] + sum([["--" + k, v] for k, v in c.items()], [])
            r = subprocess.run(cmd, capture_output=True, text=True, env=env)
            if r.returncode != 0: sys.exit("target-runner failed: " + r.stderr[:300])
            cost = float(r.stdout.strip().split()[0]); assert cost == cost and cost < 1e3, "bad cost %r" % r.stdout; res.append((ci, inst, cost))
    mean = {ci: sum(x[2] for x in res if x[0] == ci) / len(small) for ci in range(1, len(confs) + 1)}; best = min(mean, key=mean.get)
    print("%s / family %s: %d configurations x %d instances %s, mean gap %% %s; best draw = config %d" % (h, F, len(confs), len(small), small, {k: round(v, 3) for k, v in mean.items()}, best))
    print("TRLOG lines: %d" % len(open(env["TRLOG"]).read().splitlines()))
    run = os.path.join(tmp, "runs", F, h); os.makedirs(run); b = confs[best - 1]
    with open(os.path.join(run, "best.csv"), "w") as f: f.write(".ID.," + ",".join(b) + "\n" + str(best) + "," + ",".join(b.values()) + "\n")
    hpf = os.path.join(tmp, "hp_tuned_%s.txt" % F)
    r = subprocess.run([sys.executable, os.path.join(HERE, "apply_tuned.py"), "--family", F, "--runs", os.path.join(tmp, "runs"), "--spaces", a.spaces, "--out", hpf, "--bin", os.path.join(ROOT, "clrp_run")], capture_output=True, text=True)
    print(r.stdout.strip()); 
    if r.returncode != 0: sys.exit("apply_tuned failed: " + r.stderr[:300] + r.stdout[:300])
    t = test[0]; out = os.path.join(tmp, "s.csv")
    r = subprocess.run([os.path.join(ROOT, "clrp_run"), "--kit-root", a.kit, "--instances", t, "--heuristic", h, "--seeds", "1", "--time-limit", "0.5", "--hp-file", hpf, "--out", out], capture_output=True, text=True)
    row = next(csv.DictReader(open(out))); assert row["status"] == "ok" and row["hp_used"], row
    print("tuned run on test instance %s: gap %s %%, hp_used = %s" % (t, row["gap_pct"], row["hp_used"][:140])); print("DRYRUN OK (%s, family %s)" % (h, F))

if __name__ == "__main__": main()
