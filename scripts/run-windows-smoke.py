#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Run each native test in its own process and retain its real exit status."""
import argparse
import os
from pathlib import Path
import re
import subprocess

START = b"REBUILD_SMOKE_ENTERED_MAIN"
# A separate code is reserved for an executable which failed before main.
BEFORE_MAIN = 125


def run_suite(executable, log_path, timeout=180):
    log_path = Path(log_path)
    log_path.parent.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, QT_QPA_PLATFORM="offscreen", QT_FORCE_STDERR_LOGGING="1")
    with log_path.open("wb") as combined, \
            Path(str(log_path) + ".stdout").open("wb") as stdout_log, \
            Path(str(log_path) + ".stderr").open("wb") as stderr_log:
        def invoke(group):
            try:
                result = subprocess.run(
                    [str(executable), group], env=env, capture_output=True, timeout=timeout
                )
                code, out, err = result.returncode, result.stdout, result.stderr
                status = f"{code} (0x{code & 0xffffffff:08X})"
                infrastructure_error = False
            except subprocess.TimeoutExpired as error:
                code, out, err = 124, error.stdout or b"", error.stderr or b""
                status, infrastructure_error = "timeout", True
            except OSError as error:
                code, out, err = 126, b"", str(error).encode("utf-8", errors="replace")
                status, infrastructure_error = "process launch error", True
            header = f"\n=== {group}: {status} ===\n".encode()
            combined.write(header + out + b"\n" + err + b"\n")
            combined.flush()
            stdout_log.write(header + out + b"\n")
            stderr_log.write(header + err + b"\n")
            stdout_log.flush()
            stderr_log.flush()
            print((header + out + b"\n" + err).decode("utf-8", errors="replace"), flush=True)
            return code, out, err, infrastructure_error

        code, out, err, infrastructure_error = invoke("--list")
        if infrastructure_error:
            return 1
        if code:
            return BEFORE_MAIN if START not in err else 1
        groups = out.decode("ascii").split()
        if START not in err or not groups or len(groups) != len(set(groups)) or not all(
            re.fullmatch(r"[a-z][a-z0-9_]*", group) for group in groups
        ):
            print("Invalid test group discovery output", flush=True)
            return 1

        failed = []
        for group in groups:
            code, _, err, _ = invoke(group)
            if code or START not in err or f"PASS {group}".encode() not in err.splitlines():
                failed.append(group)
        summary = f"Passed {len(groups) - len(failed)}/{len(groups)} groups"
        if failed:
            summary += "; failed: " + ", ".join(failed)
        print(summary, flush=True)
        combined.write((summary + "\n").encode())
        return int(bool(failed))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("executable", type=Path)
    parser.add_argument("log", type=Path)
    args = parser.parse_args()
    raise SystemExit(run_suite(args.executable.resolve(), args.log))
