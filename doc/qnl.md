# Sampled swapping with the QNL compiler

The QNL program describes one node. The QNSL program describes the
experiment. The `Qns3` profile below is a proposed binding of a small part
of Huiping Lin's QNL and QNSL prototype. It is not a v1.1 implementation.

## Run the example

Start in ns-3.49, with ExaTN installed as in the [README](../README.md).
The compiler needs only Python 3.10 or later and its standard library.

```bash
export OMP_NUM_THREADS=1
q=contrib/quantum
python3 -B "$q/utils/qnlc.py" check "$q/examples/qnl/swap.qnl"
python3 -B "$q/utils/qnlc.py" check "$q/examples/qnl/four.qnsl"
python3 -B "$q/utils/qnlc.py" compile "$q/examples/qnl/four.qnsl"
./ns3 configure --enable-examples --enable-tests --enable-modules 'csma;quantum'
./ns3 build qnsl-swap-example
./ns3 run --no-build qnsl-swap-example
```

The last command prints the fidelity of the pair at A and D, 0.458106.
Compare with `./ns3 run entanglement-swap-example`. That example is
handwritten. The two executables share qns-3, including the receiving
application, but each has its own repeater and simulation program.

`check` writes nothing. An error such as measuring the same half twice
names the file, line and column. `compile` takes the experiment as the
entry point: its physical model selects the rotation used by the role.
The path in `load qnl` is relative to the QNSL file, without string escapes.

The checked-in output is ready for a normal build:

* `model/qnl-repeater-application.h` and `.cc` define `QnlRepeaterApplication`.
* `examples/qnsl-swap-example.cc` defines the executable.

There is one generated experiment per module. Compiling another replaces
those three files in the same places. It refuses unmarked files. To inspect
the generated files elsewhere, use `compile FILE.qnsl -o DIRECTORY`.
CMake registers fixed names and links the executable to quantum and csma.
It never runs the generator. **Compile again after changing a source**,
then build. If checking fails, the last generated program is still there.

For example, try the [three-node path](../test/qnl/slow.qnsl). The
repeater starts waiting at 200 ms and sends at 700 ms, when the half
sent at 100 ms arrives. In a logging build, from the ns-3 directory:

```bash
python3 -B "$q/utils/qnlc.py" compile "$q/test/qnl/slow.qnsl"
./ns3 build qnsl-swap-example entanglement-swap-example
NS_LOG='QuantumApplication=info|prefix_time' ./ns3 run --no-build qnsl-swap-example
python3 -B "$q/test/compare-qnl.py" --slow
python3 -B "$q/utils/qnlc.py" compile "$q/examples/qnl/four.qnsl"
./ns3 build qnsl-swap-example
python3 -B "$q/test/compare-qnl.py"
python3 -B "$q/test/test_qnl.py"
```

## The role

[swap.qnl](../examples/qnl/swap.qnl) is the complete supported form.
Names of declarations, fields, parameters, bindings and the input task
can change. References must follow them. Declaration order, the order of
role members and the order of match arms do not matter.

* Declare one interface with one parameterless task returning
  `(Qubit, Qubit)`, one classical message with one `BellOutcome` field,
  and one role. Its two `config` parameters are a `Timestamp` and a
  `NodeId`; its two `uses` bindings are that interface and `LocalQPU`.
* `at start` starts the wait. `await pairs.take()` waits for one free local
  half from the previous link and one from the next, in that order. A
  timer does not make them ready.
* `bell_measure` consumes both halves, each once, in **argument order**.
  In one event the node runs `BellMeasure`, discards the measured halves,
  sends the outcome and finishes. The first result selects Z, the second X.
  The message carries those two bits in that order. No qubit travels in it.
  The generated step uses the names selected by the local
  `ScheduleWhenOwned` wait. Both `BellMeasure` and `Discard` run on
  that node; the repeater never accesses the joint physical state.
* Match both `Ok(b) => send(dst, Swap(b))` and
  `Err(_) => { emit SwapFailed(); }`. The latter is the only supported
  failure arm. A valid local measurement cannot fail in this simulator,
  so the compiler checks that arm and emits only the success path.

## The experiment

[four.qnsl](../examples/qnl/four.qnsl) shows all six required sections.
There is one load with an alias, one experiment and one matching `run`.
The sections, settings, links, installations and named arguments can be
reordered. The node list and the workload have meaningful order.

* `profile: Qns3` uses ns-3 event order, random streams and the default
  ExaTN backend. Pass `--ns3::QuantumPhyEntity::BackendType=ns3::StabilizerBackend`
  to select the stabilizer backend. `CsmaIpv6(rate, delay)` puts all nodes
  on one IPv6 CSMA segment. The quoted rate is an integer (up to 12 digits)
  with suffix `bps`, `kbps`, `Mbps` or `Gbps`, from 1 bps through 100 Gbps.
  `packet_size` is the minimum UDP payload in bytes, including the quantum
  protocol header. Use 0 through 1452 to fit one standard IPv6 frame.
  This is an explicit source setting. It takes precedence over
  `--ns3::QuantumApplication::PacketSize`. The handwritten swapping
  example sets 1024 as a default, which that option can override.
* `bell_rotation: NoGateNoise` exempts just the repeater's CNOT and H
  from gate noise. `NodeGateNoise` uses the node's usual noise. Gates take
  no simulated time. Memory and gate dephasing retain their qns-3 defaults.
* List 3 through 65535 nodes in path order and one forward
  `quantum_link` between each consecutive pair. Each has a delay and
  depolarizing fidelity in [0, 1]. Positive fidelities must fit a normal
  double. A channel has no loss.
* Install the qualified role once on each interior node with both named
  arguments. All report to the last node. Install the built-in
  `SwapDestination(count: ...)` there, starting at zero. Its count is the
  number of interior nodes. No role runs on the first node.
* Schedule one pair per link in workload order. `Pair(next)` leaves the
  arriving half free. Use `PairTo(last, SwapDestination)` on the last
  link so the destination holds its half from arrival. Every pair gets
  fresh names. The sender retains the first half.
* The destination waits for all messages and its qubit, combines the
  results by parity, and applies X or identity followed by Z or identity.
  `BellFidelity(first, last, BellState::PhiPlus)` reads only the two ends
  at the destination's `Finished` notification. The simulation then stops.
  A run that exhausts its events first reports that it did not finish.

Identifiers use ASCII letters, digits and underscores, with no leading digit.
QNL keywords, `_` and `truth` are reserved. Do not shadow bindings or use
`Simulator` as an owner. C++ names such as `class` are safe. Numbers can
use digit separators (`1_024`), decimals and exponents where applicable,
up to 64 characters. Times require an adjacent `ns`, `us`, `ms` or `s`
and must represent whole nanoseconds from zero through 1e9 seconds,
leaving room for relative delays. Line comments and nested block comments
are supported.

Other constructs, including general imports, single gates, slot allocation,
loss, hardware timing, exact conversion, a phase scheduler and sweeps, are
outside this profile.

## Inside the compiler

`utils/qnl/parser.py` retains the declarations, bindings, arguments and
locations needed for checking. The lexical rules and location handling
are adapted from Huiping Lin's `develop_1211/tools/check_syntax.py`.
That directory is not a dependency. `check.py` resolves the names, types
and deliveries into the immutable records in `ir.py`. Follow a
`BellFidelity` back to the destination, its reports and their input
distributions to see the dependencies. Only this form reaches
`generator.py` and its C++ templates.
