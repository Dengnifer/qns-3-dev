.. include:: replace.txt
.. highlight:: cpp

.. heading hierarchy:
   ============= Module Name
   ------------- Section (#.#)
   ~~~~~~~~~~~~~ Subsection (#.#.#)

Quantum Module
==============

The quantum module simulates quantum network protocols on top of the classical
networks of |ns3|. Qubits live in the quantum memories of ordinary nodes and
travel between them over quantum channels, the classical messages of a
protocol travel through the |ns3| protocol stack with its delays and losses,
and the noise that qubits suffer follows the simulated time.

The joint state of all qubits is kept as a tensor network and is only
contracted when a number is asked for. Combined with *control flow adaptation*
(CFA) [1]_, this yields exact results: an adapted protocol replaces "measure,
send the outcome, act on it" by a controlled gate, so that one run covers all
measurement branches. Where a sampling simulator needs thousands of runs to
estimate a success probability or a fidelity, the module computes it once.

The source code lives in ``contrib/quantum``.

Scope and Limitations
---------------------

* The module depends on the ExaTN tensor-network library, which is not part of
  |ns3|. Without ExaTN the module is skipped at configuration time, although
  the stabilizer backend does not use ExaTN.
* The stabilizer backend takes Clifford gates, stabilizer states and Pauli
  noise only. It stops with a message when it is given anything else.
* The backend that contracts with cuTensorNet needs NVIDIA cuQuantum, which is
  not part of |ns3|, and an NVIDIA GPU. It is compiled into every build but
  stops with a message when it is chosen in a build without cuQuantum.
* All noise is Pauli noise on single qubits: dephasing in memories and gates,
  depolarization or bit flips on quantum channels.
* The noise of a memory must add up over time: waiting for a time s and then
  for a time t must be the same as waiting for s + t. The module has one such
  model, ``TimeDephasingErrorModel``. A model that ignores the waiting time is
  refused as the noise of a memory.
* A quantum channel links exactly two nodes and has a fixed delay. There is no
  photon loss model: a qubit that is sent always arrives.
* The source of Bell pairs is not modeled: a node creates a pair in no time,
  and the pair is perfect until one of its qubits crosses a channel.
* The module provides entanglement distribution, teleportation, entanglement
  swapping and entanglement distillation. It has no routing or transport
  protocols.
* An adapted protocol must have control flow whose timing does not depend on
  measurement outcomes. Protocols that repeat until success have to be sampled.
* An adapted protocol keeps a measurement outcome in a qubit until the gate
  that the outcome controls. It agrees with the sampled protocol when the
  memory noise of that qubit is dephasing, which leaves a classical bit alone,
  and when the gates of a node have the same noise, as with the default
  models. ``EntanglementSwapAdaptedApplication`` rotates all repeaters when the
  whole chain is ready, the sampled repeaters each when their two qubits are
  there; with memory noise and links that are ready at different times the
  two differ.
* The results of a simulation are read before ``Simulator::Destroy()``.
* An application acts on a qubit when its node holds it, and waits for a qubit
  that is still crossing a channel. The steps that a node does on its own run
  at fixed times after the start, given by the attributes
  ``LocalOperationDelay`` and ``StepInterval``.
* The distillation rounds neither twirl nor alternate bases. A round detects
  bit flips and doubles phase flips, so a second level of nested distillation
  can lower the fidelity; the tests check the simulation against this
  recurrence.
* The sampled nested distillation does not stop after a failed round.
* On the tensor network backend the cost of a simulation is the cost of
  contracting its tensor network. It grows quickly when many qubits are
  entangled and none are traced out.
* ExaTN starts one thread per core for every contraction, which is slow for
  small tensor networks. Set the environment variable ``OMP_NUM_THREADS`` to 1.
* There are no Python bindings.

Model Description
-----------------

Nodes, owners and the physical entity
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Entangled qubits have no state of their own, so the state of all qubits is
held by one ``QuantumPhyEntity`` per network rather than by the nodes.
``QuantumNetStackHelper`` creates it and aggregates a ``QuantumNode`` to each
node. A ``QuantumNode`` has an owner name, such as "Alice", and a
``QuantumMemory`` listing the qubits the node owns. Qubits and gates are also
identified by name.

``QuantumPhyEntity`` offers the operations on qubits: ``GenerateQubitsPure``,
``GenerateQubitsMixed``, ``ApplyGate``, ``ApplyOperation``, ``Measure``,
``PostSelect``, ``PartialTrace``, ``PeekDensityMatrix`` and
``CalculateFidelity``. A node may only operate on qubits it owns. The owner
``QuantumPhyEntity::SIMULATOR_OWNER`` stands for the simulator itself: it is
exempt from this rule and from gate noise. Scripts use it to read results, and
adapted protocols use it for the operations that stand in for classical
communication.

Local routines
~~~~~~~~~~~~~~

An application gets the quantum part of its own node with
``GetQuantumNode()``. Each local routine acts on that node's qubits in the
current event. The application waits for the qubits and sends any messages.
For example, once the sender of a teleportation has both qubits::

    const BellOutcome outcome = GetQuantumNode()->BellMeasure(input, localHalf);
    SendMessage(QuantumProtocolHeader({outcome.z, outcome.x}));

Use the registered object. Constructing a second ``QuantumNode`` with the
same name does not give it access to the first one's qubits. An application
can call local routines only on its own node, even if the qubits are free
and a node in another network has the same name. A simulation program can
use any registered node via ``node->GetObject<QuantumNode>()``. This includes
a ``Free`` or ``Finished`` callback. When it returns, the application is again
limited to its own node. This applies to startup, message handling and
steps scheduled by the application. Direct low-level calls and arbitrary
callbacks scheduled on ``Simulator`` are trusted simulation code.

* ``PrepareQubit(name, state)`` creates a local qubit in a pure state.
  A protocol holds the qubits it prepares. A script leaves them free.
* ``Discard({first, second})`` removes the named qubits without a measurement.
  All must be local and held by no other protocol. The simulator's
  ``PartialTrace`` can discard across nodes and ignores holds. Neither
  call accepts a qubit in flight.

* ``BellRotate(first, second)`` applies CNOT from first to second, then H on
  first. The two qubits now hold the Z and X flags. ``BellMeasure`` also
  measures them in that order. Teleportation uses the node's gate noise and
  keeps both measured qubits. A swapping repeater passes
  ``BellRotation::NO_GATE_NOISE`` for the two gates and discards both qubits
  after measurement. Ownership checks and memory noise apply in either case.
* ``PauliCorrect(target, outcome)`` applies X if ``outcome.x`` is set and Z if
  ``outcome.z`` is set, in that order. Each unset bit gives an identity gate
  with its own noise. The corrected qubit stays in memory.
* ``DistillToFlag(goal, second)`` applies CNOT from goal to second with the
  node's gate noise. ``DistillStep`` also measures second and returns the bit.
  Both qubits stay in memory.

Exact protocols keep the flags in qubits. The simulator can combine flags
from different nodes and use them as controls without sampling. Only the
exact applications have access to these routines. The controlled corrections
give the target the destination's X and Z gate noise, in that order.

Steane encoding
~~~~~~~~~~~~~~~

The ``CodeType`` attribute of ``QuantumNode`` names the code to use. The node
creates the code on its first ``Encode`` or ``Decode`` call. Changing
``CodeType`` selects a new code for that node's next call. The default is
``SteaneCode``. For example, given a data qubit at Bob and six other qubits
prepared in the zero state at Bob::

    Ptr<QuantumNode> bob = qphyent->GetQuantumNode("Bob");
    bob->SetAttribute("CodeType", TypeIdValue(SteaneCode::GetTypeId()));
    const std::vector<std::string> block{"data", "a1", "a2", "a3", "a4", "a5", "a6"};
    bob->Encode(block);
    bob->Decode(block);

The seven names must be distinct. Wire 0 is the data qubit, which can be
entangled with a remote qubit. Wires 1 through 6 are the ancillas in order.
The caller supplies all seven and keeps them after both calls. Each H and
CNOT has the usual noise of Bob's node. The same routines work in sampled
and exact protocols. Decoding reverses the gates of the encoder. In the
absence of noise it restores the data and returns the ancillas to zero.
It does not measure a syndrome or correct errors.

Quantum channels and devices
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Qubits travel as packets do in |ns3|: a ``QuantumNetDevice`` on each of two
nodes, and a ``QuantumChannel`` between the two devices.
``QuantumChannelHelper`` creates all three. The word *channel* has two
meanings, and ``QuantumChannel`` is both:

* It is a ``Channel`` of |ns3|, the medium between two devices. A qubit that a
  device sends with ``SendQubit`` arrives at the other device after the
  attribute ``Delay``. Qubits can travel both ways.
* It is a channel of quantum information, a completely positive
  trace-preserving map. On arrival the qubit has undergone the map that the
  attribute ``ErrorModel`` gives for the time of flight.

A qubit that is crossing a channel is in no memory. Nobody can act on it or
read it, not even ``SIMULATOR_OWNER``. A packet can travel with a qubit, so a
protocol can say what the qubit is; the Bell pair service sends the names of
the two qubits of the pair.

``QuantumNetDevice`` is a ``NetDevice`` so that a node, a helper and a trace
see it as any other device, but it carries no packets of the classical
network: like ``NonCommunicatingNetDevice`` of the spectrum module, its
``Send`` does nothing. A qubit cannot be copied, so a quantum channel has two
ends and never broadcasts.

A classical channel is the special case of a quantum one. For qubits in the
computational basis, a quantum channel whose error model is
``BitFlipErrorModel`` is a binary symmetric channel: it does to these qubits
what ``RateErrorModel`` does to bits. The tests check this limit on both
backends.

Noise
~~~~~

There are three kinds of noise, each described by a ``QuantumErrorModel``. The
object that causes the noise holds the model:

* memory noise, held by the ``QuantumNode`` (attribute ``MemoryErrorModel``,
  by default a ``TimeDephasingErrorModel``): a qubit dephases while it waits
  in a memory;
* gate noise, held by the ``QuantumNode`` (attribute ``GateErrorModel``, or
  ``SetGateErrorModel`` for one gate; by default a
  ``GateDephasingErrorModel``): a gate applied by a node is followed by
  dephasing of its qubits;
* channel noise, held by the ``QuantumChannel`` (attribute ``ErrorModel``, by
  default a ``DepolarizingErrorModel``): a qubit that crosses the channel is
  depolarized. ``TimeDephasingErrorModel`` and ``BitFlipErrorModel`` can be
  used as well.

A node or a channel without a model of its own uses the default of
``QuantumPhyEntity``.

Memory noise is applied lazily. A qubit gets the noise for the time it has
waited when it is next used: by a gate, by a measurement, when it is sent, or
when a script reads its state. This gives the same state as applying the noise
to every qubit at every step, because the noise on one qubit commutes with
operations on the others, and it costs nothing for the qubits that are not
involved. A number that a script reads is therefore the state at the time of
reading: a pair that has waited for a second has dephased for a second.

Reading a qubit must not change what a later reading finds. This holds when
the noise of the memory adds up over time, which a model declares with
``QuantumErrorModel::IsTimeAdditive``; ``QuantumPhyEntity`` refuses any other
model as the noise of a memory. A simulation that adds a noise model of its
own derives from ``QuantumErrorModel`` and answers that question; the test
suite has an example, a memory that flips its qubits. One qubit can be given
a model of its own with ``QuantumPhyEntity::SetErrorModel``; it holds until
the qubit crosses a channel.

Bell pair service
~~~~~~~~~~~~~~~~~

Entanglement between two nodes starts with a Bell pair. Distributing one is a
service below the applications, like IP below TCP: every quantum node has one
``DistributeEprProtocol`` aggregated to it, and an application that needs a
pair with its peer asks the instance of its own node::

    DistributeEpr({"A0", "B0"});

The node creates the pair, keeps the first qubit and sends the second one
through its ``QuantumNetDevice`` to the destination, with a packet that names
the two qubits and the application that the second qubit is for. The two
nodes must be linked by a quantum channel. When the qubit arrives, after the
delay and under the noise of the channel, the instance of the destination
gives it to that application and fires its trace source ``EprReceived``. The
application is named by the port on which it receives its messages, as the
link layer protocol of Dahlberg et al. (SIGCOMM 2019) names it by a Purpose
ID. It must be installed on the node before the qubit arrives; it need not
have started. A script can also ask for a pair that is for no application, with
``DistributeEprProtocol::DistributeEpr``, or send one to an application with
``DistributeEprProtocol::DistributeEprTo``. No classical network is involved.

The service listens to the trace source ``Rx`` of the quantum devices and
marks its packets with a packet tag. A simulation can therefore send qubits of
its own through the same devices with ``QuantumNetDevice::SendQubit``, and
receive them with ``QuantumNetDevice::SetQubitReceiveCallback``.

Applications
~~~~~~~~~~~~

The protocols are applications derived from ``QuantumApplication``, which
exchanges classical messages over UDP, on IPv4 or IPv6. A message is a packet
with a ``QuantumProtocolHeader``, which carries a list of bits, for example
measurement outcomes, and a list of names of qubits or owners. A step of a
protocol is one event: a function of the application that does everything the
node does at that moment. A step that follows after a time of the node's own
is scheduled with ``QuantumApplication::Schedule``, and stopping the
application cancels the steps that have not run. A step that needs a qubit
from another node is scheduled with
``QuantumApplication::ScheduleWhenOwned``: it runs when the node holds the
qubit, so a classical message may overtake the qubit it is about. The step
runs in an event of the application's node, at the same time as and after the
event that stored the qubit, and the condition is tested right before the
step runs, so a qubit that a node creates and sends in one event is never
counted as held. Use the local form, for example::

    ScheduleWhenOwned({qubit}, &MyApplication::Correct, this, qubit);

Pass the selected names to the step. ns-3 copies event arguments
(``src/core/model/make-event.h:133-157``). Select the names before the
first preparation or distribution: a ``Store`` or ``EprSent`` callback
can change an attribute before that call returns
(``src/core/model/traced-callback.h:185-190``).

At startup a teleportation sender selects the input and both halves of its
pair. Each exact chain hop keeps its role and outgoing pair while it waits.
A distillation sender selects both pairs before sending the first one.
Nested distillation uses the initial lists to plan the rounds and decide
when both sides finish. The exact version keeps the flag it prepared.
Local exact swapping selects both lists before creating the first pair.
A receiver that waits for a qubit after a message uses the name chosen
when it began that wait.

The explicit-owner overload remains for custom applications and exact
waits on another node or the whole network. The event still runs on the
application's node.

A qubit that is in a memory is not always ready: Bob's qubit of a
teleportation arrives before the outcomes that correct it. So a qubit of a
node is in use by one protocol at a time, which holds it. An application
holds the qubits that it creates, the qubits that are sent to it and the
qubits that one of its waiting steps has taken, from the moment they enter
the memory until it finishes, and it writes no code for this.
``ScheduleWhenOwned`` waits for a qubit that is there and that no other
protocol holds. This is how the next hop of a chain of teleportations waits
for the hop before it, with nothing to set in the script. An application
holds a qubit that is sent to it whether or not it has started; a classical
message that arrives before it has started is lost, as for every ns-3
application. A protocol must report its end with
``QuantumApplication::NotifyFinished``, on every node. An operation of an
owner on a qubit that another protocol holds stops the simulation, and a
protocol that is stopped before it has finished leaves its qubits held.
Nobody holds a qubit that a script creates or distributes without a recipient.

As in the applications of ns-3, the attribute ``Remote`` holds the address and port of
the peer and the attribute ``Local`` the address and port on which the
application receives. The attribute ``PeerOwner`` holds the owner name of the
peer. Helpers fill in missing values at installation. Give the nodes IP
addresses by then for automatic resolution. To use a custom service, set
matching socket addresses on the two ends. A peer named in a helper must
agree with ``PeerOwner``. Set ``Local`` before initialization: the Bell pair
service registers the receiving port then, before the UDP socket opens.

For a Bell pair addressed to an application, use the same nonzero port
in the sender's ``Remote`` and the receiver's ``Local``, for IPv4 or IPv6.
UDP chooses a port when given zero, but the Bell pair service uses zero
internally for a qubit sent without a recipient. Leave ``Local`` unset for
a sender that needs only an automatic UDP port. To distribute a pair
without naming an application, a script calls ``DistributeEprProtocol::DistributeEpr``.

.. list-table::
   :header-rows: 1

   * - Protocol
     - Sampled
     - Exact (adapted)
   * - Teleportation
     - ``TeleportationSourceApplication``, ``TeleportationDestinationApplication``
     - ``TeleportationAdaptedApplication``, ``TeleportationChainAdaptedApplication`` (chain)
   * - Entanglement swapping
     - ``EntanglementSwapSourceApplication``, ``EntanglementSwapDestinationApplication``
     - ``EntanglementSwapAdaptedApplication``, ``EntanglementSwapAdaptedLocalApplication``
   * - Distillation
     - ``DistillationSourceApplication``, ``DistillationDestinationApplication``, ``DistillationNestedSourceApplication``,
       ``DistillationNestedDestinationApplication``
     - ``DistillationNestedAdaptedApplication``

Backends
--------

A ``QuantumBackend`` stores the quantum state and carries out the operations.
``QuantumPhyEntity`` creates the backend named by its attribute
``BackendType`` and is its only user. The backends give the same results
wherever more than one applies; the tests run the same network protocols with
noise on them and compare the density matrices.

Tensor network backend
~~~~~~~~~~~~~~~~~~~~~~

``TensorNetworkBackend`` stores the density matrix of all qubits as a tensor
network and appends tensors for state preparations, gates, noise and partial
traces. It takes any state, gate and noise, and it hides ExaTN from the rest
of the module. ``Compact`` collapses the network into one tensor.

The cost of a contraction depends strongly on the order in which the tensors
are multiplied. The default optimizer, "auto", builds three orders, the order
of creation and two greedy orders, counts the multiplications that each one
needs, and gives the cheapest to ExaTN. Finding the order takes milliseconds.
The optimizers of ExaTN ("greed", "metis" and others) remain available by
name, but their search takes minutes on a network of a thousand tensors.

cuTensorNet backend
~~~~~~~~~~~~~~~~~~~

``CuTensorNetBackend`` is a second tensor network backend. It takes the same
states, gates and noise as ``TensorNetworkBackend`` and contracts with
cuTensorNet, a library of NVIDIA cuQuantum, on a GPU. A simulation chooses
between the two with ``BackendType``. Apart from the library, it differs in
three ways:

* **Blocks.** The network is kept in blocks, one per group of qubits that may
  be entangled, as in the stabilizer backend. A query contracts the block of
  the qubits it asks about, not the network of all qubits.
* **Dense blocks.** After a query, a block of at most ``MaxDenseQubits``
  qubits (8 by default) is replaced by the one tensor that the contraction
  gave. The operations of the past are then not contracted again, and a
  later query on the block is a sum over that tensor. A larger block stays a
  network, and every query on it is a contraction on the GPU.
* **Contraction order.** The module finds the order with a greedy search and
  hands it to cuTensorNet. The search of cuTensorNet itself is made for large
  networks; for a network of forty small tensors it takes 20 ms, against 3 ms
  for the whole contraction with a given order.

The backend uses the first GPU that the process sees; the environment variable
``CUDA_VISIBLE_DEVICES`` chooses it. The states must be normalized, because a
query assumes that a block it does not touch has trace one.

Stabilizer backend
~~~~~~~~~~~~~~~~~~

``StabilizerBackend`` stores stabilizer states: a state of n qubits is given
by n Pauli operators that leave it unchanged, not by 2^n amplitudes. Clifford
gates and measurements keep a state in this family. Three choices make the
backend fit a network simulation:

* **Blocks.** The state is a list of independent blocks, one per group of
  qubits that may be entangled. A gate between two blocks merges them, and a
  measured qubit leaves its block. An operation costs what its block costs,
  so a chain of a million Bell pairs is as cheap per pair as a chain of ten.
* **Mixed blocks.** A block of k qubits has at most k stabilizer generators,
  not exactly k. Discarding a qubit removes the generators that act on it,
  which is exact and needs no random number.
* **Exact Pauli noise.** A Pauli error only flips the signs of the generators
  it anticommutes with. A block with r generators therefore keeps the
  probability of each of its 2^r sign patterns, and Pauli noise mixes these
  probabilities. The result is the same density matrix that the tensor
  network backend computes. When r exceeds the attribute
  ``MaxExactGenerators`` (12 by default), the block draws one pattern and
  continues as a single sample; with 0 all noise is sampled, as stabilizer
  simulators usually do.

Gates are recognized from their matrices: any matrix that maps Pauli operators
to Pauli operators is accepted, built in or not. States are recognized in the
same way: a density matrix is accepted if it is a combination of commuting
Pauli operators, which covers stabilizer states and one of them under Pauli
errors, such as a Werner pair.

Usage
-----

Create the classical network first, then install the quantum stack, the
quantum channels and the applications::

    NodeContainer nodes;
    nodes.Create(2);
    // ... devices, InternetStackHelper, addresses ...

    QuantumNetStackHelper stack;
    Ptr<QuantumPhyEntity> qphyent = stack.Install(nodes, {"Alice", "Bob"});

    QuantumChannelHelper link;
    link.SetChannelAttribute("Delay", TimeValue(MicroSeconds(100)));
    link.SetChannelAttribute("ErrorModel",
                             PointerValue(CreateObjectWithAttributes<DepolarizingErrorModel>(
                                 "Fidelity", DoubleValue(0.95))));
    link.Install(nodes);

    DistillationNestedAdaptedHelper helper(qphyent, "Alice", "Bob");
    helper.SetAttribute("SrcQubits", AttributeContainerValue<StringValue>(aliceQubits));
    helper.SetAttribute("DstQubits", AttributeContainerValue<StringValue>(bobQubits));
    ApplicationContainer apps = helper.Install();
    DistillationNestedAdaptedHelper(qphyent, "Bob").Install();
    apps.Get(0)->TraceConnectWithoutContext("Finished", MakeBoundCallback(&Report, qphyent));

    Simulator::Run();

where ``Report`` states what the script wants to know::

    void
    Report(Ptr<QuantumPhyEntity> qphyent, Ptr<const QuantumApplication> app)
    {
        const double probability = qphyent->PostSelect("Alice", "Flag", 1);
        std::cout << probability << " " << qphyent->CalculateFidelity({"A0", "B0"}) << std::endl;
    }

Sampled swapping from QNL and QNSL
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The QNL compiler translates a small sampled swapping protocol and one
experiment. In the |ns3| directory, with examples enabled:

.. code-block:: bash

   export OMP_NUM_THREADS=1
   python3 -B contrib/quantum/utils/qnlc.py check contrib/quantum/examples/qnl/four.qnsl
   python3 -B contrib/quantum/utils/qnlc.py compile contrib/quantum/examples/qnl/four.qnsl
   ./ns3 run qnsl-swap-example

The experiment loads the role in ``swap.qnl``. Its start time begins a
wait for the halves from the previous and next links. The generated
``QnlRepeaterApplication`` measures both without rotation gate noise,
discards them and reports Z then X by UDP. The experiment reserves the
last half for ``EntanglementSwapDestinationApplication`` and reads the
fidelity at its ``Finished`` trace source. Only the simulation reads the
joint state. See ``doc/qnl.md`` for the Qns3 profile, limits and commands
to regenerate the checked-in C++ after changing an input.

Helpers
~~~~~~~

``QuantumNetStackHelper`` installs the quantum stack on every node: its
``QuantumNode`` and its ``DistributeEprProtocol``. ``QuantumChannelHelper``
links two nodes: like ``PointToPointHelper``, its ``Install`` creates a
channel and a device on each node, and ``SetChannelAttribute`` sets the delay
and the error model of the channels it creates. Each application has a helper
derived from ``QuantumApplicationHelper``; a helper constructed with the owner
names of two nodes installs its application on the right one with
``Install()``.
``QuantumNetStackHelper::AssignStreams`` fixes the random variable streams of
the quantum stack, as ``InternetStackHelper::AssignStreams`` does for the
Internet stack.

Attributes
~~~~~~~~~~

* ``QuantumPhyEntity``: ``BackendType``, ``DefaultMemoryErrorModel``,
  ``DefaultGateErrorModel``, ``DefaultChannelErrorModel``.
* ``TensorNetworkBackend``: ``Optimizer``. ``CuTensorNetBackend``:
  ``MaxDenseQubits``. ``StabilizerBackend``: ``MaxExactGenerators``.
* ``QuantumChannel``: ``Delay``, ``ErrorModel``.
* ``QuantumNode``: ``MemoryErrorModel``, ``GateErrorModel``, ``CodeType`` and ``Owner``,
  which is set by the constructor and can only be read, as is ``Name`` of
  ``Qubit``.
* ``TimeDephasingErrorModel``: ``CoherenceTime``. ``GateDephasingErrorModel``:
  ``CoherenceTime``, ``GateDuration``. ``DepolarizingErrorModel``:
  ``Fidelity``. ``BitFlipErrorModel``: ``ErrorRate``.
* ``QuantumApplication``: ``Local``, ``Remote``, ``PeerOwner``, ``PacketSize``.
  The last sets a minimum UDP payload in bytes, including the protocol
  header. Zero (the default) adds no padding. To retain the old timing
  of the teleportation and swapping source helpers, call
  ``source.SetAttribute("PacketSize", UintegerValue(1024));`` before installation.
  The handwritten sampled examples set that default before parsing arguments
  as in ns-3.49 ``examples/routing/simple-global-routing.cc:51-62``.
  Try ``--ns3::QuantumApplication::PacketSize=100``. A QNSL experiment
  sets its own source size explicitly, which takes precedence over a default
  (see ``src/core/model/object-base.cc:106-155``).
* The applications add the names of their qubits and their timing, for example
  ``LocalOperationDelay`` and ``StepInterval``.

Traces
~~~~~~

* ``QuantumApplication``: ``Finished``, the protocol of the application has
  ended; ``Tx`` and ``Rx``, a classical message is sent or received.
* ``QuantumNetDevice``: ``Tx`` and ``Rx``, a qubit leaves the device or has
  arrived at it.
* ``DistributeEprProtocol``: ``EprSent`` and ``EprReceived``, a qubit of a Bell
  pair leaves the node or arrives at it.
* ``QuantumPhyEntity``: ``Measure``, a qubit is measured; ``Store``, a qubit
  enters memory; ``Free``, a protocol releases a qubit.

At completion all holds end before the first ``Free``, then ``Finished`` fires.
Callbacks run synchronously (ns-3.49 ``src/core/model/traced-callback.h:185-190``).
The owner and name describe the release, even if an earlier callback has
already discarded that qubit.

The applications run protocols and do not decide what to measure. A script
connects to ``Finished`` and reads what it wants from ``QuantumPhyEntity`` at
that moment: ``PeekDensityMatrix``, ``CalculateFidelity``, ``PostSelect`` or
``Measure``. The log components ``QuantumPhyEntity`` and ``QuantumBackend``
report every operation at level ``info``.

Examples and Tests
------------------

All examples take command-line arguments; try ``--help``.

* ``teleportation-chain-example.cc``: teleportation along a chain of nodes, sampled.
* ``teleportation-chain-adapted-example.cc``: the same, exact.
* ``entanglement-swap-example.cc``: entanglement swapping along a chain, sampled.
* ``qnsl-swap-example.cc``: sampled swapping compiled from QNL and QNSL.
* ``entanglement-swap-adapted-example.cc``: the same, exact.
* ``entanglement-swap-adapted-local-example.cc``: exact swapping along a long chain, with
  the flags handed from node to node.
* ``distillation-nested-example.cc``: nested entanglement distillation, sampled.
* ``distillation-nested-adapted-example.cc``: the same, exact.
* ``examples/netsquid-examples``: the NetSquid scripts used for comparison in
  [1]_; they are not built, and they need two files of a NetSquid installation
  that are not redistributed here.

The test suite ``quantum`` (``test/quantum-test-suite.cc``) checks the state
operations, the noise models, the quantum channel, and every protocol; the
table under Validation says what is checked against what. It runs network
scenarios with all noise on both backends and compares the density matrices:
teleportation, a repeater chain, a repeater that purifies before it swaps, and
a star network that shares a GHZ state. In a build with cuTensorNet, on a
machine with a GPU, the same scenarios and the exact nested distillation are
also run on the cuTensorNet backend and compared with the tensor network
backend.

The tests hold for every random seed. A protocol whose outcome is random, the
sampled distillation, is run many times: every run is checked for the outcome
it had, and the number of successes is compared with the exact probability.

Validation
----------

Each line is something the model promises, and the test case that checks it.
The expected values are computed in the tests from the formulas named here,
not taken from an earlier run.

.. list-table::
   :header-rows: 1
   :widths: 60 40

   * - Property
     - Test case
   * - Gates, measurement, post-selection and partial trace give the states of
       the textbook; a contraction, in any order, changes no state
     - State preparation, gates, measurement and partial trace
   * - A qubit in a memory dephases as exp(-t / T); a gate adds its own
       noise; reading a qubit, an operation of the simulator and a change of
       model leave the noise of the time before as it is
     - Memory noise and gate noise
   * - A qubit arrives after the delay of the channel and has the noise of the
       channel for the time of flight; on the way it is in no memory and
       nobody can act on it; an event that
       waits for qubits runs when the last one has arrived
     - Quantum channel and quantum net device
   * - For qubits in the computational basis, a channel with
       ``BitFlipErrorModel`` is a binary symmetric channel
     - Quantum channel and quantum net device
   * - A protocol holds a newly prepared qubit. Two sinks see the same
       releases before completion, even if one discards both qubits.
     - Release a pair before Free and Finished callbacks
   * - A delivered Bell pair gives the Z and X bits in order. A bit flip
       after H affects only the noisy rotation. Each identity adds its noise.
     - Local Bell flags and identity correction noise
   * - Encoding one half of a shared pair gives the Steane codewords.
       Decoding restores the shared state and the ancillas up to the specified
       channel, H and CNOT noise. Changing the code on one node leaves
       the other node's code unchanged.
     - Steane codewords and a remote Bell partner
   * - Teleportation is perfect without noise; the two exact variants give
       the state of the sampled protocol (``TeleportationAdaptedApplication``
       under channel noise, ``TeleportationChainAdaptedApplication`` under all
       noise)
     - Teleportation, sampled and exact
   * - Swapping along a chain of Werner pairs of fidelity F gives
       1/4 + 3/4 ((4F - 1)/3)^n, for the sampled protocol and both exact
       variants; ``EntanglementSwapAdaptedApplication`` also when the pairs are
       distributed one after the other
     - Entanglement swapping, sampled and exact (once per backend)
   * - The compiled repeater sends its measured bits when both halves are
       ready. The final fidelity agrees with the same formula for two links.
     - QNL repeater waits for both halves and sends Z then X
   * - One round of distillation succeeds with the probability, and leaves the
       fidelity, of the recurrence of [2]_ without twirling; a sampled round
       succeeds that often; two levels follow the same recurrence
     - Distillation, sampled and exact
   * - The backends give the same density matrices on network scenarios with
       all noise
     - Network scenarios on both backends; Stabilizer backend on long
       repeater chains; cuTensorNet backend against the tensor network backend

The performance of the module is evaluated in [1]_.

References
----------

.. [1] Huiping Lin, Ruixuan Deng, Chris Z. Yao, Zhengfeng Ji and
   Mingsheng Ying, "Control Flow Adaptation: An Efficient Simulation Method
   For Noisy Quantum Networks", arXiv:2412.08956.

.. [2] Charles H. Bennett, Gilles Brassard, Sandu Popescu, Benjamin
   Schumacher, John A. Smolin and William K. Wootters, "Purification of Noisy
   Entanglement and Faithful Teleportation via Noisy Channels", Physical
   Review Letters 76, 722 (1996).
