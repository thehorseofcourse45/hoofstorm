# Prints the stacks that mainprof.py saved with MAINPROF_OUT as a tree of inclusive times.
# usage: python proftree.py <stacks.json> <frame_ms> [min_percent] [only below this function] [max_depth]
import json, sys

stacks = json.load(open(sys.argv[1]))
frame_ms = float(sys.argv[2])
min_percent = float(sys.argv[3]) if len(sys.argv) > 3 else 1.0
root = sys.argv[4] if len(sys.argv) > 4 else ""
max_depth = int(sys.argv[5]) if len(sys.argv) > 5 else 9

def node(): return [0, {}]          # samples, children by function name

tree = node()
for stack in stacks:                # outermost function first
    start = next((i for i, f in enumerate(stack) if root in f), None)
    if start is None: continue
    tree[0] += 1
    at, last = tree, None
    for f in stack[start:]:
        if f == last: continue      # recursion counts once
        last = f
        at = at[1].setdefault(f, node())
        at[0] += 1

def show(at, depth):
    if depth > max_depth: return
    for f, child in sorted(at[1].items(), key=lambda e: -e[1][0]):
        percent = 100.0 * child[0] / len(stacks)
        if percent < min_percent: break
        print("%s%5.1f%% %6.2f ms  %s" % ("  " * depth, percent, percent * frame_ms / 100, f[:120]))
        show(child, depth + 1)

print("%d of %d samples" % (tree[0], len(stacks)))
show(tree, 0)
