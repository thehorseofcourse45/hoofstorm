# Main-loop FPS summary from a viewer log's "frame avg ms over 300 frames" lines, for before/after comparison.
# usage: python frame-summary.py [Firestorm.log]
# Main:End under 0.5 ms = no background sleep (viewer focused). Larger values usually mean the unfocused yield (2 ms loading, 40 ms idle).
import os, re, statistics as st, sys

log = sys.argv[1] if len(sys.argv) > 1 else os.path.expandvars(r"%APPDATA%\Firestorm_x64\logs\Firestorm.log")
groups = {"focused": [], "unfocused, 2 ms sleep": []}
for line in open(log, errors="replace"):
    if "frame avg ms over 300 frames:" not in line:
        continue
    d = {k.strip(): float(v) for k, v in re.findall(r"([A-Za-z][\w: ]*?)=([\d.e-]+)", line.split("300 frames:")[1])}
    end = d.get("Main:End", 0)
    if "Display:UpdateImages" not in d:
        continue
    if end < 0.5:
        groups["focused"].append(d)
    elif 2.3 <= end < 3:
        groups["unfocused, 2 ms sleep"].append(d)
for name, blocks in groups.items():
    if not blocks:
        print(name, "no blocks")
        continue
    ms = sorted(sum(d.values()) for d in blocks)
    q = lambda p: ms[int((len(ms) - 1) * p)]
    print(f"{name}: {len(blocks)} blocks, median {st.median(ms):.2f} ms = {1000 / st.median(ms):.1f} FPS (p10 {1000 / q(.9):.1f}, p90 {1000 / q(.1):.1f})")
    keys = {k for d in blocks for k in d}
    means = sorted(((st.mean(d.get(k, 0) for d in blocks), k) for k in keys), reverse=True)
    print("   ", ", ".join(f"{k}={v:.2f}" for v, k in means[:10]))
