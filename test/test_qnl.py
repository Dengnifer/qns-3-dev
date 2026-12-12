# SPDX-License-Identifier: GPL-2.0-only
"""Compiler checks that need only Python, including reference regeneration."""

import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

## Module under test, independent of the calling directory.
MODULE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(MODULE / "utils"))

from qnl.check import check
from qnl.generator import generate
from qnl.ir import Diagnostic, Half
from qnl.parser import Parser
from qnlc import write


## Reference role used for both positive and negative inputs.
QNL = (MODULE / "examples/qnl/swap.qnl").read_text(encoding="utf-8")
## Reference experiment that loads the role.
QNSL = (MODULE / "examples/qnl/four.qnsl").read_text(encoding="utf-8")


class CompilerTest(unittest.TestCase):
    """Exercise the source language and its generated C++ in isolation."""
    def setUp(self):
        """Create a fresh import directory for each case."""
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        ## Temporary source directory.
        self.root = Path(tmp.name)
        ## QNL dependency of the experiment.
        self.role = self.root / "swap.qnl"
        ## QNSL entry point.
        self.run_file = self.root / "four.qnsl"
        ## Isolated target module directory.
        self.output = self.root / "output"
        self.sources()

    ## Place the two source programs side by side.
    #  @param role QNL text.
    #  @param scenario QNSL text.
    def sources(self, role=QNL, scenario=QNSL):
        self.role.write_text(role, encoding="utf-8")
        self.run_file.write_text(scenario, encoding="utf-8")

    def compile(self):
        """Invoke the public command from outside the input directory."""
        return subprocess.run(
            [sys.executable, "-B", MODULE / "utils/qnlc.py", "compile", self.run_file,
             "-o", self.output],
            cwd=self.root.parent, text=True, capture_output=True
        )

    def test_relative_load_and_reproduction(self):
        """Check that regeneration produces the exact files in the build."""
        result = self.compile()
        self.assertEqual(result.returncode, 0, result.stderr)
        for path in ("model/qnl-repeater-application.h", "model/qnl-repeater-application.cc",
                     "examples/qnsl-swap-example.cc"):
            self.assertEqual((self.output / path).read_bytes(), (MODULE / path).read_bytes())
        self.assertEqual(check(self.role), check(self.run_file).protocol)

    def test_parser_and_dependencies(self):
        """Trace the dependencies of the result back to the initial pairs."""
        raw = Parser(self.role, "/* a\n /* b */ */\n" + QNL).protocol()
        self.assertEqual(raw.interface.location.line, 3)
        self.assertEqual(raw.handler.bindings[1].text, "right")
        self.assertEqual(raw.handler.result.text, "b")
        experiment = check(self.run_file)
        end = experiment.observation.finished
        self.assertEqual(experiment.nodes[end.node], "D")
        first, second = end.reports
        self.assertEqual((first.start_ns, second.start_ns), (500_000_000, 10**9))
        self.assertIs(first.previous, experiment.observation.first)
        self.assertIs(first.following, second.previous)
        self.assertIs(second.following, end.delivery)
        self.assertEqual([pair.reserved for pair in experiment.workload], [False, False, True])

    def test_replace_experiment(self):
        """Verify that a shorter path leaves no stale source or target."""
        write(check(self.run_file), self.output)
        slow = check(MODULE / "test/qnl/slow.qnsl")
        self.assertEqual(slow.nodes, ("main", "main_", "MAIN"))
        self.assertEqual(len(slow.observation.finished.reports), 1)
        write(slow, self.output)
        driver = (self.output / "examples/qnsl-swap-example.cc").read_text()
        self.assertIn("MilliSeconds(600)", driver)
        self.assertNotIn("pair2", driver)
        self.assertEqual(len(list(self.output.rglob("*.cc"))), 2)

    def test_renames_order_and_changes(self):
        """Change operand order, workload order and numerical settings."""
        role = QNL.replace("Repeater", "class").replace("start", "when").replace("dst", "peer")
        role = role.replace("left, right) {", "right, left) {").replace("Swap(", "Report(")
        role = role.replace("qpu", "board").replace("Inputs", "Halves").replace("take", "get")
        interface, rest = role.split("\n", 1)
        role = rest + interface
        scenario = QNSL.replace("s::Repeater", "s::class").replace("dst", "peer")
        scenario = scenario.replace("peer: D, start: 500ms", "when: 1_000.5us, peer: D")
        scenario = scenario.replace("start: 1s", "when: 2e3ms").replace("0.95", "8.5e-1")
        scenario = scenario.replace("NoGateNoise", "NodeGateNoise").replace("1024", "0008")
        scenario = scenario.replace("1000kbps", "2Mbps").replace("100ms on A", "30ns on A")
        scenario = scenario.replace("100ms on B emit Pair(C);\n        at ", "")
        scenario = scenario.replace("at 30ns", "at 100ms on B emit Pair(C);\n        at 30ns")
        self.sources(role, scenario)
        program = check(self.run_file)
        self.assertEqual(program.protocol.operands, (Half.NEXT, Half.PREVIOUS))
        self.assertEqual([p.link.source for p in program.workload], [1, 0, 2])
        files = generate(program)
        app = files["model/qnl-repeater-application.cc"]
        self.assertIn(
            "BellMeasure(qubits.second, qubits.first, BellRotation::NODE_GATE_NOISE)", app
        )
        self.assertIn("node->Discard({qubits.second, qubits.first})", app)
        self.assertNotIn("GetQuantumPhyEntity", app)
        driver = files["examples/qnsl-swap-example.cc"]
        self.assertLess(driver.index("pair1a"), driver.index("pair0a"))
        for fragment in ("NanoSeconds(1000500)", "Seconds(2)", "0.85", "UintegerValue(8)",
                         "DataRate(2000000)", "NanoSeconds(30)"):
            self.assertIn(fragment, driver)

    ## Check the diagnostic and the location of one erroneous substitution.
    #  @param path File to change.
    #  @param text Original source.
    #  @param old Fragment to replace.
    #  @param new Invalid replacement.
    #  @param reason Expected diagnostic pattern.
    def reject(self, path, text, old, new, reason):
        with self.subTest(change=(old, new)):
            line = text[:text.index(old)].count("\n") + 1
            path.write_text(text.replace(old, new, 1), encoding="utf-8")
            with self.assertRaisesRegex(Diagnostic, rf"{path.name}:{line}:\d+: .*{reason}"):
                check(self.run_file)

    def test_protocol_errors(self):
        """Reject nonlocal inputs, type errors and unsupported handlers."""
        for old, new, reason in [
            ("bell: BellOutcome", "bell: Qubit", "classical"),
            ("bell_measure(left, right)", "bell_measure(left, left)", "already consumed"),
            ("bell_measure(left, right)", "bell_measure(left, remote)", "local qubit"),
            ("bell_measure", "cnot", "bell_measure"),
            ("let (left, right", "let (left, left", "Duplicate"),
            ("Swap(b)", "Swap(left)", "BellOutcome"),
            ("send(dst", "send(start", "dst"),
            ("Swap(b)", "Missing(b)", "Swap"),
            ("qpu.bell", "pairs.bell", "qpu"),
            ("pairs.take", "pairs.get", "take"),
            ("NodeId", "Qubit", "type"),
            ("Ok(b)", "Ok(dst)", "Duplicate"),
            ("Err(_)", "Ok(other)", "Duplicate"),
            ("SwapFailed", "Ignore", "SwapFailed"),
            ("qpu.bell", "truth.bell", "reserved"),
            ("role Repeater", "role Swap", "Duplicate"),
            ("role Repeater", "role task", "reserved"),
            ("interface", "/*", "comment"),
            ("message Swap(", "message Swap ", "Expected"),
            ("at start", "every start", "Expected"),
        ]:
            self.reject(self.role, QNL, old, new, reason)

    def test_experiment_errors(self):
        """Reject bad deployments, physical quantities and observations."""
        for old, new, reason in [
            ("swap.qnl", "missing.qnl", "Cannot read"),
            ("profile: Qns3", "profile: Hardware", "Qns3"),
            ("1000kbps", "0Mbps", "bit rate"),
            ("1000kbps", "1000", "bit rate"),
            ("1024", "1453", "integer"),
            ("1024", "1" * 5000, "integer"),
            ("100us", "100km", "unit"),
            ("100us", "100", "unit"),
            ("500ms", "3e-4us", "nanosecond"),
            ("500ms", "1_ms", "unit"),
            ("500ms", "0.5ns", "nanosecond"),
            ("500ms", "1e100000000s", "range"),
            ("0.95", "1e999999999999999999999", "range"),
            ("0.95", "1.00000000000000001", "Fidelity"),
            ("0.95", "1e-999", "Fidelity"),
            ("0.95", "NaN", "fidelity"),
            ("A, B, C, D", "A, B, B, D", "Duplicate"),
            ("A, B, C, D", "Simulator, B, C, D", "reserved"),
            ("quantum_link(B, C)", "quantum_link(A, B)", "Duplicate"),
            ("on node B", "on node Missing", "Unknown node"),
            ("start: 500ms", "dst: D", "Duplicate"),
            ("start: 500ms", "begin: 500ms", "Unknown argument"),
            (", start: 500ms", "", "Missing argument"),
            ("s::Repeater", "s::Other", "Repeater"),
            ("s::Repeater", "other::Repeater", "Expected 's'"),
            ("deploy on line", "deploy on other", "line"),
            ("dst: D", "dst: C", "last node"),
            ("count: 2", "count: 3", "one message"),
            ("on B emit Pair(C)", "on A emit Pair(B)", "Duplicate"),
            ("PairTo(D, SwapDestination)", "Pair(D)", "PairTo"),
            ("Pair(B)", "PairTo(B, SwapDestination)", "Pair"),
            ("BellFidelity(A, D", "BellFidelity(A, C", "first and last"),
            ("PhiPlus", "PsiMinus", "PhiPlus"),
            ("run Four", "run Other", "Four"),
            ("run Four", "sweep Four", "run"),
        ]:
            self.reject(self.run_file, QNSL, old, new, reason)

    def test_no_partial_output(self):
        """Check that failed compilation preserves all existing files."""
        self.sources(QNL, QNSL.replace("start: 500ms", "\nmisspelled: 500ms"))
        result = self.compile()
        self.assertIn("four.qnsl:13:1: Unknown argument 'misspelled'", result.stderr)
        self.sources(QNL.replace("bell: BellOutcome", "bell: Qubit"))
        result = self.compile()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("swap.qnl:2:", result.stderr)
        self.assertNotIn("Traceback", result.stderr)
        self.assertFalse(self.output.exists())

        self.sources()
        driver = self.output / "examples/qnsl-swap-example.cc"
        driver.parent.mkdir(parents=True)
        driver.write_text("handwritten", encoding="utf-8")
        with self.assertRaisesRegex(Diagnostic, "Refusing"):
            write(check(self.run_file), self.output)
        self.assertEqual(driver.read_text(), "handwritten")
        self.assertFalse((self.output / "model").exists())


if __name__ == "__main__":
    unittest.main()
