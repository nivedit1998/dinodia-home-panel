#!/usr/bin/env python3
"""Random taps, holds, drags, lost links, updates and removals. Usage: stress.py path/to/panel_sim (ideally built with -fsanitize=address)."""
import concurrent.futures, random, subprocess, sys

def run(seed):
    random.seed(seed)
    r = random.Random(seed)
    a = [sys.argv[1], "--script"] + (["--setup"] if seed % 2 else []) + (["--all-types"] if seed % 4 < 2 else []) + ["--wait", "1500"]
    spot = lambda: f"{r.randrange(1024)},{r.randrange(600)}"
    for _ in range(250):
        k = r.random()
        if k < .60: a += ["--tap", spot()]
        elif k < .70: a += ["--hold", spot()]
        elif k < .82: a += ["--drag", spot() + "," + spot()]
        elif k < .87: a += ["--hub", str(r.randrange(2))]
        elif k < .90: a += ["--auto", str(r.randrange(2))]
        elif k < .92: a += [["--rename"], ["--refuse", str(r.randrange(2))], ["--room", r.choice(["area:living", "area:kitchen", "area:bed4"]) + "," + str(r.randrange(2))]][r.randrange(3)]
        elif k < .925: a += ["--wait", "61000"]
        elif k < .95: a += r.choice([["--wifi", "0"], ["--wifi", "1"], ["--rooms", "0"], ["--rooms", "1"], ["--update"], ["--remove"],
                                     ["--boot", str(r.randrange(50, 4000))], ["--slow", str(r.choice([0, 0, 3000]))]])
        else: a += ["--wait", str(r.randrange(10, 500))]
    p = subprocess.run(a, capture_output=True, text=True, timeout=120)
    return seed, p.returncode, "\n".join(l for l in p.stderr.splitlines() if "ERROR" in l or l.strip().startswith("#"))[:1800]

with concurrent.futures.ThreadPoolExecutor(3) as pool:
    results = list(pool.map(run, range(1, 17)))
bad = [x for x in results if x[1]]
for seed, code, err in bad: print(f"seed {seed} failed ({code})\n{err}")
print(f"{len(results) - len(bad)} of {len(results)} runs passed")
sys.exit(bool(bad))
