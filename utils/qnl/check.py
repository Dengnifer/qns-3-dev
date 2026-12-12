# SPDX-License-Identifier: GPL-2.0-only
"""Resolve the two modules and lower the Qns3 profile to checked steps."""

import re
import sys
from decimal import Decimal, InvalidOperation, localcontext
from pathlib import Path

from . import ir
from .parser import Parser, Protocol, Scenario, Token


## Reject shadowing within a declaration scope.
#  @param names Declaration tokens.
#  @param reserved Names already bound in this scope.
def unique(names, reserved=()):
    seen = set(reserved)
    for name in names:
        if name.text in seen:
            name.location.fail(f"Duplicate or reserved name '{name.text}'.")
        seen.add(name.text)


## Resolve the role and consume each linear input exactly once.
#  @param p Parsed QNL module.
#  @return Resolved Bell step and its deployment parameters.
def check_protocol(p: Protocol) -> ir.BellStep:
    unique([p.interface, p.message, p.role],
           {"NodeId", "Timestamp", "Qubit", "BellOutcome", "LocalQPU", "SwapFailed",
            "Ok", "Err", "send"})
    for value in p.returns:
        value.require("Qubit")
    if p.payload_type.text != "BellOutcome":
        p.payload_type.location.fail("Send a classical BellOutcome, not a qubit or another type.")

    h = p.handler
    unique([name for _, name, _ in p.members] + [*h.bindings, h.result],
           {p.message.text, "send", "SwapFailed"})
    required = {("config", "NodeId"), ("config", "Timestamp"),
                ("uses", "LocalQPU"), ("uses", p.interface.text)}
    ports = {}
    for keyword, name, kind in p.members:
        key = (keyword.text, kind.text)
        if key not in required:
            kind.location.fail(f"Unexpected or repeated {keyword.text} of type '{kind.text}'.")
        required.remove(key)
        ports[kind.text] = name.text
    if required:
        keyword, kind = sorted(required)[0]
        p.role.location.fail(f"Declare a {keyword} of type '{kind}'.")

    h.start.require(ports["Timestamp"])
    h.provider.require(ports[p.interface.text])
    h.task.require(p.task.text)
    h.qpu.require(ports["LocalQPU"])
    h.measure.require("bell_measure")
    available = dict(zip((b.text for b in h.bindings), ir.Half))

    def consume(qubit: Token) -> ir.Half:
        if qubit.text not in available:
            qubit.location.fail(f"'{qubit.text}' is not a local qubit or was already consumed.")
        return available.pop(qubit.text)

    first, second = map(consume, h.operands)
    h.destination.require(ports["NodeId"])
    h.message.require(p.message.text)
    if h.payload.text != h.result.text:
        h.payload.location.fail(f"Send the BellOutcome '{h.result.text}' bound by Ok.")
    return ir.BellStep(p.role.text, h.start.text, h.destination.text, (first, second),
                       p.message.text, h.provider.location, h.measure.location, h.message.location)


## Keep decimal precision until after unit and range checks.
#  @param token Original literal for diagnostics.
#  @param text Numeric part without the unit.
#  @return Exact decimal value.
def number(token: Token, text: str) -> Decimal:
    if len(text) > 64:
        token.location.fail("Use at most 64 characters in a number.")
    try:
        return Decimal(text)
    except InvalidOperation:
        token.location.fail("The numeric exponent is out of range.")


## Convert an explicit time to whole simulation ticks without rounding.
#  @param token Timestamp or duration.
#  @return Time in nanoseconds.
def time_ns(token: Token) -> int:
    # Convert exactly, with headroom for flight, transmission and later events.
    scales = {"ns": 1, "us": 1000, "ms": 10**6, "s": 10**9}
    if token.unit not in scales:
        token.location.fail("Give a nonnegative time with unit ns, us, ms or s.")
    value = number(token, token.text.removesuffix(token.unit))
    if value.is_zero():
        return 0
    if not -9 <= value.adjusted() <= 18:
        token.location.fail("Time is outside the supported nanosecond range.")
    with localcontext() as context:
        context.prec = 80
        ns = value * scales[token.unit]
    if ns != int(ns) or ns > 10**18:
        token.location.fail("Use a whole number of nanoseconds up to 1e9 seconds.")
    return int(ns)


## Read an unsigned setting within its profile limit.
#  @param token Integer literal.
#  @param limit Inclusive upper bound.
#  @return Checked integer value.
def integer(token: Token, limit: int) -> int:
    if token.kind == "number" and len(token.text) <= 64 and token.text.replace("_", "").isdigit():
        value = int(token.text)
        if value <= limit:
            return value
    token.location.fail(f"Use an integer between 0 and {limit}.")


## Check the exact probability before converting it to a C++ double.
#  @param token Depolarizing fidelity.
#  @return Probability that the channel leaves a qubit unchanged.
def fidelity(token: Token) -> float:
    if token.kind != "number":
        token.location.fail("Give a dimensionless fidelity.")
    value = number(token, token.text)
    if not 0 <= value <= 1 or 0 < value < Decimal.from_float(sys.float_info.min):
        token.location.fail("Fidelity must be zero or a normal double in (0, 1].")
    return float(value)


## Convert the CSMA rate to an integer number of bits per second.
#  @param token Rate string in the network settings.
#  @return Bits per second.
def bit_rate(token: Token) -> int:
    match = re.fullmatch(r'"([0-9]{1,12})([kMG]?)bps"', token.text)
    if match:
        rate = int(match[1]) * {"": 1, "k": 1000, "M": 10**6, "G": 10**9}[match[2]]
        if 1 <= rate <= 10**11:
            return rate
    token.location.fail('Use a bit rate such as "1000kbps" between 1 bps and 100 Gbps.')


## Bind each deployed role to its two local inputs and the final receiver.
#  @param s Parsed experiment.
#  @param role Role from the loaded module.
#  @return Experiment with resolved dependencies.
def check_scenario(s: Scenario, role: ir.BellStep) -> ir.Experiment:
    s.deploy_on.require(s.network.text)
    unique([s.alias, s.name, s.network, *s.nodes], {"Simulator", "SwapDestination"})
    if not 3 <= len(s.nodes) <= 65535:
        s.network.location.fail("List a path of 3 to 65535 nodes.")
    nodes = {node.text: i for i, node in enumerate(s.nodes)}
    last = len(nodes) - 1

    def index(node: Token) -> int:
        if node.text not in nodes:
            node.location.fail(f"Unknown node '{node.text}'.")
        return nodes[node.text]

    def edge(source: Token, target: Token) -> int:
        i = index(source)
        if index(target) != i + 1:
            target.location.fail("Connect each node to the next one in the path.")
        return i

    links = {}
    for source, target, delay, quality in s.links:
        i = edge(source, target)
        if i in links:
            source.location.fail(f"Duplicate link from '{source.text}'.")
        links[i] = ir.Link(i, i + 1, time_ns(delay), fidelity(quality), source.location)

    deliveries = {}
    for event in s.events:
        i = edge(event.source, event.target)
        if i not in links:
            event.source.location.fail(f"Missing quantum link from '{event.source.text}'.")
        if i in deliveries:
            event.source.location.fail(f"Duplicate pair from '{event.source.text}'.")
        reserved = i + 1 == last
        if reserved:
            event.action.require("PairTo")
            if not event.service:
                event.action.location.fail("Use PairTo(node, SwapDestination) on the last link.")
            event.service.require("SwapDestination")
        else:
            event.action.require("Pair")
            if event.service:
                event.service.location.fail("Pair takes just the next node.")
        deliveries[i] = ir.Distribution(
            links[i], time_ns(event.time), reserved, event.time.location
        )
    for i in range(last):
        if i not in deliveries:
            s.nodes[i].location.fail(f"Distribute a pair from '{s.nodes[i].text}' to its neighbor.")

    installed = {}
    for app in s.installs:
        i = index(app.node)
        if not i or i in installed:
            app.node.location.fail("Install exactly once on each node except the first.")
        if i == last:
            if app.module:
                app.module.location.fail("Use the built-in SwapDestination on the last node.")
            app.role.require("SwapDestination")
            labels = {"count"}
        else:
            if not app.module:
                app.role.location.fail(f"Install {s.alias.text}::{role.role} on this repeater.")
            app.module.require(s.alias.text)
            app.role.require(role.role)
            labels = {role.start_parameter, role.destination_parameter}
        arguments = {}
        for label, value in app.arguments:
            if label.text not in labels:
                expected = ", ".join(sorted(labels))
                label.location.fail(f"Unknown argument '{label.text}'. Expected {expected}.")
            if label.text in arguments:
                label.location.fail(f"Duplicate argument '{label.text}'.")
            arguments[label.text] = value
        if missing := labels - arguments.keys():
            app.role.location.fail(f"Missing argument '{sorted(missing)[0]}'.")
        installed[i] = (app.node.location, arguments)

    repeaters = []
    for i in range(1, last + 1):
        if i not in installed:
            s.nodes[i].location.fail(f"Missing installation on '{s.nodes[i].text}'.")
        location, arguments = installed[i]
        if i != last:
            dst = arguments[role.destination_parameter]
            if index(dst) != last:
                dst.location.fail("Send outcomes to the last node of the path.")
            start = time_ns(arguments[role.start_parameter])
            repeaters.append(ir.Repeater(i, start, deliveries[i - 1], deliveries[i], location))
    receiver, arguments = installed[last]
    count = arguments["count"]
    if integer(count, 2**32 - 1) != len(repeaters):
        count.location.fail(f"Expect one message per repeater; set count to {len(repeaters)}.")
    destination = ir.Destination(last, deliveries[last - 1], tuple(repeaters), receiver)
    for endpoint, expected in zip(s.endpoints, (0, last)):
        if index(endpoint) != expected:
            endpoint.location.fail("Observe the first and last node, in that order.")
    observation = ir.BellFidelity(deliveries[0], destination, s.observer.location)
    if s.rotation.text not in ("NoGateNoise", "NodeGateNoise"):
        s.rotation.location.fail("Select NoGateNoise or NodeGateNoise for the Bell rotation.")
    return ir.Experiment(s.name.text, s.name.location, role, s.rotation.text == "NodeGateNoise",
                         bit_rate(s.rate), time_ns(s.delay), integer(s.packet_size, 1452),
                         tuple(nodes), tuple(links[i] for i in range(last)),
                         tuple(deliveries.values()), observation)


## Report a missing dependency at the load site and syntax errors in the file.
#  @param path Source file.
#  @param imported_at Location of the load for an imported file.
#  @return Parser for this file.
def read(path: Path, imported_at: ir.Location | None = None) -> Parser:
    try:
        source = path.read_bytes().decode("utf-8")
    except OSError as error:
        here = imported_at or ir.Location(path, 1, 1)
        here.fail(f"Cannot read {path}: {error.strerror}.")
    except UnicodeDecodeError as error:
        line = error.object.count(b"\n", 0, error.start) + 1
        ir.Location(path, line, 1).fail("Save this file in UTF-8.")
    return Parser(path, source)


## Check one role in isolation or link an experiment with its role.
#  @param path Entry point.
#  @return Checked experiment or standalone role.
def check(path: Path) -> ir.Experiment | ir.BellStep:
    if path.suffix == ".qnl":
        return check_protocol(read(path).protocol())
    if path.suffix != ".qnsl":
        ir.Location(path, 1, 1).fail("Give a .qnl or .qnsl file.")
    scenario = read(path).scenario()
    relative = scenario.path.text[1:-1]
    module = Path(relative)
    if module.is_absolute() or module.suffix != ".qnl" or "\\" in relative or "\0" in relative:
        scenario.path.location.fail("Use a relative .qnl path without escapes.")
    protocol = read(path.parent / module, scenario.path.location).protocol()
    return check_scenario(scenario, check_protocol(protocol))
