# SPDX-License-Identifier: GPL-3.0-only
"""Summarize --engine-trace over an inclusive XFB interval."""
import argparse
import csv
from collections import Counter, defaultdict
from pathlib import Path


def summarize(rows, first, last):
    stats = defaultdict(Counter)
    for row in rows:
        if not first <= int(row["xfb"]) <= last:
            continue
        draws, vertices = int(row["draws"]), int(row["vertices"])
        target = row["target"]
        for key in ("total", target):
            s = stats[key]
            s["draws"] += draws
            s["vertices"] += vertices
            if int(row["object"], 16):
                s["owned"] += draws
                s["owned_vertices"] += vertices
                s["keys"] += 1
                s["seen"] += int(row["seen"])
            if int(row["same_layout"]):
                s["matched"] += draws
                s["matched_vertices"] += vertices
                s["screen"] += int(row["screen_vertices"])
                s["moved"] += int(row["moved"])
                s["jumps"] += int(row["jumps"])
    return stats


def share(value, total):
    return f"{value}/{total} ({value/total:.2%})" if total else "-"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("csv", nargs="?", type=Path, default=Path("captures/engine-trace.csv"))
    parser.add_argument("--first", type=int, default=1)
    parser.add_argument("--last", type=int, default=2**32 - 1)
    args = parser.parse_args()
    if not 1 <= args.first <= args.last:
        parser.error("Expected 1 <= first <= last")
    with args.csv.open(newline="", encoding="utf-8") as source:
        stats = summarize(csv.DictReader(source), args.first, args.last)
    if not stats:
        parser.error("No draws in selected interval")
    for key, s in stats.items():
        print(key if key != "00000000" else "unattributed")
        print("  owned draws", share(s["owned"], s["draws"]),
              "vertices", share(s["owned_vertices"], s["vertices"]))
        print("  recurring keys", share(s["seen"], s["keys"]))
        print("  matched draws", share(s["matched"], s["draws"]),
              "vertices", share(s["matched_vertices"], s["vertices"]))
        print("  matched screen vertices moving >0.5px", share(s["moved"], s["screen"]),
              "outliers", share(s["jumps"], s["screen"]))


if __name__ == "__main__":
    main()
