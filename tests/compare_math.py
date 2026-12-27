#!/usr/bin/env python3
"""Compare stub-OGRE and real-OGRE maths dumps, tolerating float rounding."""
import collections, sys
bad, seen, worst = collections.Counter(), collections.Counter(), collections.defaultdict(float)
for a, b in zip(open(sys.argv[1]), open(sys.argv[2]), strict=True):
    a, b = a.split(), b.split()
    assert a[0] == b[0] and len(a) == len(b), (a, b)
    seen[a[0]] += 1
    err = max(abs(float(x) - float(y)) / max(1.0, abs(float(y))) for x, y in zip(a[1:], b[1:]))
    worst[a[0]] = max(worst[a[0]], err)
    bad[a[0]] += not err < 1e-3
for op in seen:
    print(f"{op:10s} {seen[op] - bad[op]:5d}/{seen[op]} match   worst relative error {worst[op]:.1e}")
sys.exit(1 if sum(bad.values()) else 0)
