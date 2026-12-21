#!/usr/bin/env python3
"""Print DirectSound stream lines and the crash line from a MechAssault 2 log."""

import sys


def main() -> int:
    if len(sys.argv) != 2:
        print("usage: stream_log.py <log>", file=sys.stderr)
        return 2
    keys = (
        "dsound: stream",
        "dsound: voice mixbins",
        "render thread: wait",
        "d3d12: compile",
        "d3d12: pipeline",
        "d3d12: gpu frame wait",
        "d3d11: compile",
        "vulkan: compile",
        "Music.DVDxwb",
        "Voice_English.DVDxwb",
        "MA2_DIAG_CRASH: exception",
        "exception C0000005",
    )
    hits = 0
    with open(sys.argv[1], encoding="utf-8", errors="replace") as log:
        for line in log:
            if any(key in line for key in keys):
                print(line, end="")
                hits += 1
    print(f"stream_log: {hits} lines", file=sys.stderr)
    return 0 if hits else 1


if __name__ == "__main__":
    raise SystemExit(main())
