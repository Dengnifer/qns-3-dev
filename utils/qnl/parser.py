# SPDX-License-Identifier: GPL-2.0-only
"""Parser for the Qns3 subset. Lexical rules, nested comments and token
locations adapted from Huiping Lin's develop_1211/tools/check_syntax.py.
"""

import re
from dataclasses import dataclass
from pathlib import Path

from .ir import Location


## Reserved words in both languages. QNSL section names are contextual.
KEYWORDS = set("""
    abstract all all_for as async at await break call cancel_on collect config continue
    else emit enum event every extends false finally fn for if implements import in
    interface key let map match message move mut on on_timeout override query race
    record recv recv_any return role self service state task true try try_all type
    until uses while with within
""".split())
## Decimal digits with optional single separators between them.
DIGITS = r"[0-9](?:_?[0-9])*"
## Token alternatives, including the suffix adjacent to a number.
TOKEN = re.compile(
    rf'(?P<number>{DIGITS}(?:\.{DIGITS})?(?:[eE][+-]?[0-9]+)?)(?P<unit>[a-zA-Z_]\w*)?'
    r'|(?P<name>[a-zA-Z_]\w*)|(?P<string>"(?:[^"\\\n\r]|\\[ntr"\\0])*")'
    r'|(?P<skip>[ \t\n\r]+|//[^\n]*)|(?P<symbol>::|->|=>|[(){}\[\],;:.=])',
    re.ASCII,
)
## Delimiters that change the depth of a nested block comment.
COMMENT = re.compile(r"/\*|\*/")


@dataclass(frozen=True)
class Token:
    """A source lexeme with its original spelling and position."""
    text: str
    location: Location
    kind: str
    ## Unit suffix, if present on a number.
    unit: str | None = None

    ## Require the given keyword, symbol or resolved name at this position.
    #  @param expected Literal spelling.
    def require(self, expected: str):
        if self.text != expected:
            self.location.fail(f"Expected '{expected}', found {self.text or 'end of file'}.")


## Scan one module and end with a positioned end-of-file token.
#  @param source Text of one file.
#  @param path File name for diagnostics.
#  @return Iterator of positioned tokens.
def tokenize(source: str, path: Path):
    i = 0
    line = column = 1
    while i < len(source):
        here = Location(path, line, column)
        if source.startswith("/*", i):
            depth = 1
            for delimiter in COMMENT.finditer(source, i + 2):
                depth += 1 if delimiter[0] == "/*" else -1
                if not depth:
                    end = delimiter.end()
                    break
            else:
                here.fail("Close this block comment with '*/'.")
        else:
            match = TOKEN.match(source, i)
            if not match:
                if source[i] == '"':
                    here.fail("Check the closing quote and escapes in this string.")
                here.fail(f"Unexpected character {source[i]!r}.")
            if match.lastgroup != "skip":
                yield Token(match[0], here, match.lastgroup, match["unit"])
            end = match.end()
        lines = source.count("\n", i, end)
        line += lines
        column = end - source.rindex("\n", i, end) if lines else column + end - i
        i = end
    yield Token("", Location(path, line, column), "end")


@dataclass
class Handler:
    """One start handler with a tuple binding and a checked failure arm."""
    start: Token
    ## Local names introduced by the input task.
    bindings: tuple[Token, Token]
    provider: Token
    task: Token
    qpu: Token
    measure: Token
    ## Names passed to the measurement, in call order.
    operands: tuple[Token, Token]
    result: Token
    destination: Token
    message: Token
    payload: Token


@dataclass
class Protocol:
    """The input contract, classical message and role before name resolution."""
    interface: Token
    task: Token
    ## Declared types returned by the input task.
    returns: tuple[Token, Token]
    message: Token
    field: Token
    payload_type: Token
    role: Token
    ## Member declarations, each with a keyword, name and type.
    members: list[tuple[Token, Token, Token]]
    handler: Handler


@dataclass
class Install:
    """An application installation at one named node."""
    node: Token
    ## The load alias, absent for the built-in destination.
    module: Token | None
    role: Token
    ## Argument labels and values, with their individual source positions.
    arguments: list[tuple[Token, Token]]


@dataclass
class Event:
    """One timed pair request in the workload."""
    time: Token
    source: Token
    action: Token
    target: Token
    ## Optional receiving service named by the request.
    service: Token | None


@dataclass
class Scenario:
    """An experiment and its single QNL dependency before checking."""
    path: Token
    alias: Token
    name: Token
    rate: Token
    delay: Token
    packet_size: Token
    rotation: Token
    network: Token
    ## Owners listed in path order.
    nodes: list[Token]
    ## Endpoint, delay and fidelity tokens for each channel.
    links: list[tuple[Token, Token, Token, Token]]
    deploy_on: Token
    ## Installations in declaration order.
    installs: list[Install]
    ## Workload in source order, including equal-time events.
    events: list[Event]
    observer: Token
    ## Nodes named by the fidelity observation.
    endpoints: tuple[Token, Token]


class Parser:
    """Recursive descent over one module with a single token of lookahead."""
    ## Start scanning a source file at its first significant token.
    #  @param path File name for diagnostics.
    #  @param source Text to parse.
    def __init__(self, path: Path, source: str):
        ## Lazy stream of lexemes with source locations.
        self.tokens = tokenize(source, path)
        ## The next unconsumed token.
        self.current = next(self.tokens)

    ## Consume a token, diagnosing a truncated construct at end of file.
    #  @return The consumed token.
    def take(self) -> Token:
        token = self.current
        if not token.text:
            token.location.fail("Unexpected end of file.")
        self.current = next(self.tokens)
        return token

    ## Consume an optional literal if it occurs here.
    #  @param text Optional spelling.
    #  @return Whether the token matched.
    def accept(self, text: str) -> bool:
        if self.current.text != text:
            return False
        self.take()
        return True

    ## Consume a required sequence of keywords and punctuation.
    #  @param words Required spellings in source order.
    def expect(self, *words: str):
        for word in words:
            self.current.require(word)
            self.take()

    ## Read an identifier that can be bound or referenced.
    #  @return Identifier token.
    def name(self) -> Token:
        name = self.take()
        if name.kind != "name":
            name.location.fail(f"Expected an identifier, found '{name.text}'.")
        if name.text in KEYWORDS or name.text in ("_", "truth"):
            name.location.fail(f"'{name.text}' is reserved. Choose another identifier.")
        return name

    ## Read two comma-separated names, preserving their order.
    #  @return The two identifiers.
    def pair(self) -> tuple[Token, Token]:
        first = self.name()
        self.expect(",")
        return first, self.name()

    ## Accept a supported declaration or section exactly once.
    #  @param seen Declarations already present, updated on success.
    #  @param allowed Supported declarations.
    #  @return The new declaration token.
    def once(self, seen: set, allowed: set) -> Token:
        token = self.take()
        if token.text not in allowed:
            token.location.fail(f"Unsupported '{token.text}'. Expected one of {sorted(allowed)}.")
        if token.text in seen:
            token.location.fail(f"Duplicate '{token.text}'.")
        seen.add(token.text)
        return token

    ## Check for missing declarations before leaving the enclosing scope.
    #  @param seen Declarations already present.
    #  @param required All mandatory declarations.
    def complete(self, seen: set, required: set):
        if missing := required - seen:
            self.current.location.fail(f"Missing '{sorted(missing)[0]}'.")

    ## Parse QNL declarations independently of their source order.
    #  @return The parsed module.
    def protocol(self) -> Protocol:
        declarations = {"interface", "message", "role"}
        seen = set()
        while self.current.text:
            kind = self.once(seen, declarations)
            if kind.text == "interface":
                interface = self.name()
                self.expect("{", "task")
                task = self.name()
                self.expect("(", ")", "->", "(")
                returns = self.pair()
                self.expect(")", ";", "}")
            elif kind.text == "message":
                message = self.name()
                self.expect("(")
                field = self.name()
                self.expect(":")
                payload_type = self.name()
                self.expect(")", ";")
            else:
                role = self.name()
                self.expect("{")
                members = []
                handler = None
                while not self.accept("}"):
                    if self.accept("at"):
                        if handler:
                            self.current.location.fail("A repeater has only one start handler.")
                        handler = self.handler()
                    else:
                        if self.current.text not in ("config", "uses"):
                            self.current.location.fail("Expected 'config', 'uses' or 'at'.")
                        keyword, name = self.take(), self.name()
                        self.expect(":")
                        members.append((keyword, name, self.name()))
                        self.expect(";")
                if not handler:
                    role.location.fail("Add an 'at' handler to this role.")
        self.complete(seen, declarations)
        return Protocol(interface, task, returns, message, field, payload_type,
                        role, members, handler)

    ## Parse a two-input measurement and both arms of its result.
    #  @return The single supported handler.
    def handler(self) -> Handler:
        start = self.name()
        self.expect("{", "let", "(")
        bindings = self.pair()
        self.expect(")", "=", "await")
        provider = self.name()
        self.expect(".")
        task = self.name()
        self.expect("(", ")", ";", "match", "await")
        qpu = self.name()
        self.expect(".")
        measure = self.name()
        self.expect("(")
        operands = self.pair()
        self.expect(")", "{")
        arms = {"Ok", "Err"}
        seen = set()
        while self.current.text != "}":
            arm = self.once(seen, arms)
            self.expect("(")
            if arm.text == "Ok":
                result = self.name()
                self.expect(")", "=>", "send", "(")
                destination = self.name()
                self.expect(",")
                message = self.name()
                self.expect("(")
                payload = self.name()
                self.expect(")", ")")
                if self.current.text != "}":
                    self.expect(",")
            else:
                self.expect("_", ")", "=>", "{", "emit", "SwapFailed", "(", ")", ";", "}")
                self.accept(",")
        self.complete(seen, arms)
        self.expect("}", "}")
        return Handler(start, bindings, provider, task, qpu, measure, operands,
                       result, destination, message, payload)

    ## Parse a closed set of profile settings in any order.
    #  @param keys Required labels.
    #  @return Value tokens indexed by setting.
    def settings(self, *keys: str) -> dict[str, Token]:
        self.expect("{")
        result = {}
        required = set(keys)
        seen = set()
        while self.current.text != "}":
            key = self.once(seen, required)
            self.expect(":")
            if key.text == "classical":
                self.expect("CsmaIpv6", "(")
                result["rate"] = self.take()
                self.expect(",")
                result["delay"] = self.take()
                self.expect(")")
            else:
                result[key.text] = self.take()
            self.expect(";")
        self.complete(seen, required)
        self.expect("}")
        return result

    ## Collect a node list and the two endpoints of every link.
    #  @return Network name, nodes and links.
    def network(self):
        network = self.name()
        self.expect("{")
        nodes, links = [], []
        while not self.accept("}"):
            if self.accept("nodes"):
                if nodes:
                    self.current.location.fail("List the nodes of the path once.")
                self.expect("[")
                nodes.append(self.name())
                while self.accept(","):
                    nodes.append(self.name())
                self.expect("]", "{", "}")
            else:
                self.expect("quantum_link", "(")
                source, target = self.pair()
                self.expect(")")
                link = self.settings("delay", "fidelity")
                links.append((source, target, link["delay"], link["fidelity"]))
        return network, nodes, links

    ## Retain each installation target, qualified role and named arguments.
    #  @return Network name and installations.
    def deploy(self):
        self.expect("on")
        network = self.name()
        self.expect("{")
        installs = []
        while not self.accept("}"):
            self.expect("on", "node")
            node = self.name()
            self.expect("{", "install")
            module, role = None, self.name()
            if self.accept("::"):
                module, role = role, self.name()
            self.expect("(")
            arguments = []
            while self.current.text != ")":
                label = self.name()
                self.expect(":")
                arguments.append((label, self.take()))
                if not self.accept(","):
                    break
            self.expect(")", ";", "}")
            installs.append(Install(node, module, role, arguments))
        return network, installs

    ## Collect timed requests without sorting by source, target or time.
    #  @return Events in declaration order.
    def workload(self):
        self.expect("{")
        events = []
        while not self.accept("}"):
            self.expect("at")
            time = self.take()
            self.expect("on")
            source = self.name()
            self.expect("emit")
            action = self.name()
            self.expect("(")
            target = self.name()
            service = self.name() if self.accept(",") else None
            self.expect(")", ";")
            events.append(Event(time, source, action, target, service))
        return events

    ## Parse the load, experiment sections and matching run directive.
    #  @return The parsed experiment.
    def scenario(self) -> Scenario:
        self.expect("load", "qnl")
        path = self.take()
        if path.kind != "string":
            path.location.fail("Give a quoted path to a QNL file.")
        self.expect("as")
        alias = self.name()
        self.expect(";", "experiment")
        name = self.name()
        self.expect("{")
        sections = {"simulator", "physical_model", "network", "deploy", "workload", "observe"}
        seen = set()
        while self.current.text != "}":
            section = self.once(seen, sections)
            match section.text:
                case "simulator":
                    sim = self.settings("profile", "classical", "packet_size")
                    sim["profile"].require("Qns3")
                case "physical_model":
                    rotation = self.settings("bell_rotation")["bell_rotation"]
                case "network":
                    network, nodes, links = self.network()
                case "deploy":
                    deploy_on, installs = self.deploy()
                case "workload":
                    events = self.workload()
                case "observe":
                    self.expect("{", "fidelity", ":")
                    observer = self.current
                    self.expect("BellFidelity", "(")
                    endpoints = self.pair()
                    self.expect(",", "BellState", "::", "PhiPlus", ")", ";", "}")
        self.complete(seen, sections)
        self.expect("}", "run", name.text, ";")
        if self.current.text:
            self.current.location.fail("Only one experiment and run are supported.")
        return Scenario(path, alias, name, sim["rate"], sim["delay"], sim["packet_size"],
                        rotation, network, nodes, links, deploy_on, installs, events,
                        observer, endpoints)
