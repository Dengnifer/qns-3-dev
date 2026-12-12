# SPDX-License-Identifier: GPL-2.0-only
"""Checked sampled swapping. Node indices follow the path, times are in ns."""

from dataclasses import dataclass
from enum import Enum
from pathlib import Path
from typing import NoReturn


class Diagnostic(Exception):
    """An error in a user's source program."""


@dataclass(frozen=True)
class Location:
    """One-based position in an input file."""
    path: Path
    line: int
    column: int

    ## Stop checking at this source position.
    #  @param message Explanation of the source error.
    #  @return Never returns; raises Diagnostic.
    def fail(self, message: str) -> NoReturn:
        raise Diagnostic(f"{self.path}:{self.line}:{self.column}: {message}")


class Half(Enum):
    """The two inputs available at an interior node."""
    ## Arrived from the preceding node.
    PREVIOUS = 0
    ## Retained when sending to the next node.
    NEXT = 1


@dataclass(frozen=True)
class BellStep:
    """Wait for both halves, consume them in operand order, send the result."""

    role: str
    start_parameter: str
    destination_parameter: str
    ## Consumption order, which also determines the two measurement bits.
    operands: tuple[Half, Half]
    message: str
    wait: Location
    measure: Location
    send: Location


@dataclass(frozen=True)
class Link:
    source: int
    target: int
    delay_ns: int
    fidelity: float
    location: Location


@dataclass(frozen=True)
class Distribution:
    """Create source.NEXT and send target.PREVIOUS, optionally to the receiver."""

    link: Link
    time_ns: int
    reserved: bool
    location: Location


@dataclass(frozen=True)
class Repeater:
    node: int
    start_ns: int
    previous: Distribution
    following: Distribution
    location: Location


@dataclass(frozen=True)
class Destination:
    """Wait for the reserved qubit and all classical reports before correction."""
    node: int
    delivery: Distribution
    ## One outcome from each deployed repeater.
    reports: tuple[Repeater, ...]
    location: Location


@dataclass(frozen=True)
class BellFidelity:
    """Read the first retained half and the corrected half at completion."""

    first: Distribution
    finished: Destination
    location: Location


@dataclass(frozen=True)
class Experiment:
    """A complete, resolved sampled swapping experiment."""
    name: str
    location: Location
    protocol: BellStep
    rotation_noise: bool
    rate_bps: int
    delay_ns: int
    packet_size: int
    ## Names indexed by position along the path.
    nodes: tuple[str, ...]
    ## Channels in path order.
    links: tuple[Link, ...]
    ## Pair creation events in scheduling order.
    workload: tuple[Distribution, ...]
    observation: BellFidelity
