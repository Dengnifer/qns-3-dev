# SPDX-License-Identifier: GPL-2.0-only
"""Compare the built QNSL experiment with handwritten swapping in a logging build."""

import argparse
import os
import re
import subprocess


## Collect the protocol trace and the printed fidelity.
#  @param command Example with arguments.
#  @param seed Random run number.
#  @param backend Backend selection, empty for ExaTN.
#  @return Printed value and ordered events.
def run(command, seed, backend):
    log = ("QuantumApplication=info|prefix_time:"
           "QuantumPhyEntity=function|prefix_time:"
           "DistributeEprProtocol=function|prefix_time")
    result = subprocess.run(
        ["./ns3", "run", "--no-build", f"{command} --RngRun={seed} {backend}"],
        env=dict(os.environ, NS_LOG=log), text=True, stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT
    )
    if result.returncode:
        raise SystemExit(result.stdout)
    # Only the destination holds a single qubit. Ignore addresses and
    # pointers, which need not match between processes.
    events = []
    for line in result.stdout.splitlines():
        time, _, detail = line.partition(" ")
        if match := re.search(r"(sent|received) \(bits=([01]+)", detail):
            events.append((time, *match.groups()))
        elif match := re.search(r":(DistributeEprTo|DistributeEpr|Measure|CalculateFidelity)\(",
                                detail):
            events.append((time, match[1]))
        elif ":HoldQubits(" in detail and ", 1, " in detail:
            events.append((time, "hold"))
        elif ":FreeAllQubits(" in detail:
            events.append((time, "release"))
    fidelity = re.search(r"Fidelity of the pair .*: ([0-9.e+-]+)", result.stdout)
    if not fidelity or not any(event[1] == "received" for event in events):
        raise SystemExit("Expected fidelity and message traces. Use a build with logging.")
    return fidelity[1], events


## Compare the selected pair of experiments across runs and backends.
def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--slow", action="store_true", help="compare after compiling slow.qnsl")
    args = parser.parse_args()
    reference = "entanglement-swap-example"
    if args.slow:
        reference += " --nNodes=3 --fidelity=0.88 --swapInterval=200ms --linkDelay=600ms"
    for backend in ("", "--ns3::QuantumPhyEntity::BackendType=ns3::StabilizerBackend"):
        for seed in (1, 7, 31):
            expected = run(reference, seed, backend)
            actual = run("qnsl-swap-example", seed, backend)
            if actual != expected:
                raise SystemExit(f"RngRun={seed} {backend}: expected {expected}, got {actual}")
            print(f"RngRun={seed} {backend or 'default'}: fidelity {actual[0]}, "
                  f"finished {actual[1][-1][0]}")


if __name__ == "__main__":
    main()
