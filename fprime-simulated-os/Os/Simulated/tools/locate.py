#!/usr/bin/env python3
"""Find the scheduling choice that provokes a failure of a simulated deployment.

usage: SIM_SEED=<seed> [SIM_...=...] locate.py <deployment> [arguments ...]

Repeats the run with SIM_UNTIL, which makes no more random choices after a given call,
and bisects the calls for one whose choice decides how the run ends. Prints that call
and the one that comes instead when this choice is left out. A failure may depend on
several choices. The one found is the last of them on the path of the bisection.
"""

import os
import re
import subprocess
import sys
import tempfile

SHOWN = 6  # events printed before the call


def run(command, until=None):
    """Run in an empty directory. Return how it ended, the number of calls, the trace"""
    with tempfile.TemporaryDirectory() as directory:
        # The deployment may list its directory, so the trace must not be in it
        path = os.path.join(directory, "trace")
        empty = os.path.join(directory, "run")
        os.mkdir(empty)
        settings = dict(os.environ, SIM_TRACE=path)
        if until is not None:
            settings["SIM_UNTIL"] = str(until)
        done = subprocess.run(
            command, cwd=empty, env=settings, capture_output=True, check=False
        )
        messages = done.stderr.decode(errors="replace")
        final = re.findall(r"^SIM seed=.*$", messages, re.MULTILINE)
        if not final:
            sys.exit(f"not a simulated deployment, or it refused to run:\n{messages}")
        fields = dict(re.findall(r'(\w+)=("[^"]*"|\S+)', final[-1]))
        with open(path, encoding="ascii") as file:
            trace = file.read().splitlines()
    ending = (done.returncode, fields["end"], fields.get("link"))
    return ending, int(fields["points"]), trace


def show(title, trace, call):
    """Print a call and the events before it"""
    names = {}
    calls = []
    for index, fields in enumerate(map(str.split, trace)):
        if fields[3] == "new":
            names[fields[2]] = fields[5]
        elif fields[3] == "op" and fields[4] != "R":  # R ends the step after a call
            calls.append(index)
    print(title)
    if call > len(calls):
        print("  the run ended before")
        return
    last = calls[call - 1]
    for line in trace[max(1, last - SHOWN) : last + 1]:
        print(f"  {line}  ({names[line.split()[2]]})")


def main():
    """Entry point"""
    if len(sys.argv) < 2 or not os.path.isfile(sys.argv[1]):
        sys.exit(__doc__)
    with open(sys.argv[1], "rb") as file:
        if b"SIM_SEED" not in file.read():
            sys.exit(
                f"{sys.argv[1]} is not from a build with -DFPRIME_USE_SIMULATED_OS=ON"
            )
    command = [os.path.abspath(sys.argv[1])] + sys.argv[2:]
    for name in ("SIM_SCRIPT", "SIM_DOWN"):
        if name in os.environ:
            os.environ[name] = os.path.abspath(os.environ[name])
    failure, last, _ = run(command)
    code, end, link = failure
    print(f"exit code {code}, end {end}, link {link}, {last} calls")
    if run(command, 0)[0] == failure:
        sys.exit(
            "The run ends in the same way with the tasks in a fixed order. If that is a"
            " failure, read the trace of a run with SIM_POLICY=fixed SIM_TRACE=<file>"
        )
    # The run ends in the same way if all choices up to its last call are kept
    passes, fails = 0, last
    while fails - passes > 1:
        middle = (passes + fails) // 2
        if run(command, middle)[0] == failure:
            fails = middle
        else:
            passes = middle
    print(f"The choice at call {fails} decides how the run ends")
    show("With this choice:", run(command, fails)[2], fails)
    show("Without it:", run(command, passes)[2], fails)


if __name__ == "__main__":
    main()
