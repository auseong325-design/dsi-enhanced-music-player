#!/usr/bin/env python3
"""Format tests on the host. usage: run.py [NAME...]
Each test_NAME.py has cases() -> [(label, function)]. A function returns a
line to print, or raises. Cases run in parallel."""
import importlib
import os
import sys
import traceback
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import common  # noqa: E402


def one(job):
    name, i = job
    label, call = importlib.import_module(f"test_{name}").cases()[i]
    try:
        return True, f"{name}: {label}: {call() or 'ok'}"
    except common.Failure as e:
        return False, f"FAIL {name}: {label}: {e}"
    except Exception:
        return False, f"FAIL {name}: {label}: {traceback.format_exc()[-1500:]}"


def main():
    names = sys.argv[1:] or sorted(p.stem[5:] for p in HERE.glob("test_*.py"))
    common.WORK.mkdir(parents=True, exist_ok=True)
    for tool in (common.DECODE, common.SAN):
        assert os.path.exists(tool), f"{tool} is missing: make -C {HERE}"
    jobs = [(n, i) for n in names for i in range(len(importlib.import_module(f"test_{n}").cases()))]
    bad = 0
    with ProcessPoolExecutor(max_workers=os.cpu_count()) as pool:
        for ok, text in pool.map(one, jobs):
            bad += not ok
            print(text, flush=True)
    print(f"{len(jobs) - bad} passed, {bad} failed")
    sys.exit(bad > 0)


if __name__ == "__main__":
    main()
