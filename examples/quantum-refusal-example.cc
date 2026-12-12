/*
 * Copyright (c) 2024 The qns-3 authors
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "ns3/core-module.h"
#include "ns3/internet-module.h"
#include "ns3/quantum-module.h"

#include <iostream>
#include <string>
#include <utility>
#include <vector>

/**
 * @file
 * @ingroup quantum
 * Make a mistake that the quantum module refuses, and see what it says.
 *
 * The program makes the mistake named by --mistake, and the module stops the
 * simulation with a message:
 *
 * - discard: a qubit is discarded while it is crossing a quantum channel;
 * - flight: a node discards a qubit still in flight;
 * - foreign-discard: a node discards a qubit at its neighbor;
 * - held-discard: another application tries to discard a held qubit;
 * - send: a protocol sends a classical message to a node that the sender
 *   cannot reach;
 * - noise: a default noise model of the physical layer is set to null;
 * - busy: a script uses a qubit while a protocol of its node still holds it;
 * - impatient: another protocol of the node does;
 * - absent: a qubit is sent to an application that its node does not have;
 * - twice: two applications of a node receive for the same service;
 * - peer: a helper targets two different peers;
 * - local: a script changes the receiving address after binding;
 * - local4, local6: a receiver registers port zero over IPv4 or IPv6;
 * - remote4, remote6: a sender addresses a pair to port zero over IPv4 or IPv6;
 * - nopeer: an application asks for a pair with a peer application that the
 *   script has not named;
 * - simulator-node: a script creates a node with the simulator's reserved name;
 * - duplicate-node: a second QuantumNode uses the registered node's qubits;
 * - foreign-actor: a protocol at Bob calls a local routine on Alice's node;
 * - foreign-network: Bob tries to use another network's Bob after a Finished sink;
 * - foreign-rotation: Bob rotates qubits that belong to Alice;
 * - code-type: a node selects a type that cannot encode qubits;
 * - code-block: two wires of a Steane block name the same qubit.
 *
 * The test suite runs the program once for each mistake and compares the
 * message with the expected one, as ns-3 does for its own fatal errors.
 */

using namespace ns3;

NS_LOG_COMPONENT_DEFINE("QuantumRefusalExample");

/**
 * A protocol that acts on the qubit B0 of its node without waiting for it.
 */
class ImpatientApplication : public QuantumApplication
{
  public:
    /** @param discard Whether to discard B0 instead of correcting it. */
    explicit ImpatientApplication(bool discard)
        : m_discard(discard)
    {
    }

  private:
    void DoStartApplication() override
    {
        Schedule(MilliSeconds(50), &ImpatientApplication::Act, this);
    }

    /**
     * Use B0, whoever holds it.
     */
    void Act()
    {
        Ptr<QuantumNode> node = GetQuantumNode();
        if (m_discard)
        {
            node->PrepareQubit("spare", QuantumState::KET_0);
            node->Discard({"spare", "B0"});
        }
        else
        {
            node->PauliCorrect("B0", {false, true});
        }
    }

    bool m_discard; ///< Try to discard the busy qubit
};

/**
 * A protocol that asks for a Bell pair with its peer application.
 */
class PairingApplication : public QuantumApplication
{
  private:
    void DoStartApplication() override
    {
        DistributeEpr({"A0", "B0"});
    }
};

/// Bob tries to correct Alice's half of a shared pair when his half arrives.
class RemoteCorrectionApplication : public QuantumApplication
{
  private:
    void DoStartApplication() override
    {
        ScheduleWhenOwned({"B0"}, [this]() {
            GetQuantumPhyEntity()->GetQuantumNode("Alice")->PauliCorrect("A0", {false, true});
            NotifyFinished();
        });
    }
};

/// Bob tries the same correction as the Finished sink on a different network.
class CrossNetworkApplication : public QuantumApplication
{
  public:
    /**
     * @param otherBob The node named Bob in the other network.
     */
    explicit CrossNetworkApplication(Ptr<QuantumNode> otherBob)
        : m_otherBob(otherBob)
    {
    }

  private:
    void DoStartApplication() override
    {
        ScheduleWhenOwned({"B0"}, [this]() {
            NotifyFinished();
            m_otherBob->PauliCorrect("B0", {false, true});
        });
    }

    Ptr<QuantumNode> m_otherBob; ///< Bob in the other network
};

int
main(int argc, char* argv[])
{
    std::string mistake = "discard";

    CommandLine cmd(__FILE__);
    cmd.AddValue(
        "mistake",
        "The mistake to make: discard, send, noise, busy, impatient, absent, twice, "
        "peer, local, local4, local6, remote4, remote6, nopeer, simulator-node, duplicate-node, "
        "foreign-actor, foreign-network, "
        "flight, foreign-discard, held-discard, foreign-rotation, code-type or code-block",
        mistake);
    cmd.Parse(argc, argv);

    // Two nodes with a network stack, but with no classical link between them.
    NodeContainer nodes;
    nodes.Create(2);
    InternetStackHelper internet;
    internet.Install(nodes);

    QuantumNetStackHelper stack;
    stack.SetBackend("ns3::StabilizerBackend");
    if (mistake == "noise")
    {
        stack.SetPhyAttribute("DefaultMemoryErrorModel", PointerValue());
    }
    Ptr<QuantumPhyEntity> qphyent = stack.Install(nodes, {"Alice", "Bob"});

    // A qubit takes 10 ms to cross the quantum channel.
    QuantumChannelHelper link;
    link.SetChannelAttribute("Delay", TimeValue(MilliSeconds(10)));
    link.Install(nodes.Get(0), nodes.Get(1));

    if (mistake == "code-type" || mistake == "code-block" || mistake == "duplicate-node")
    {
        Ptr<QuantumNode> encoder = qphyent->GetQuantumNode("Alice");
        if (mistake == "duplicate-node")
        {
            // Construct the duplicate before anyone has registered this name.
            encoder = CreateObject<QuantumNode>(qphyent, "Carol");
            qphyent->AddNode(CreateObject<Node>(), "Carol");
        }
        std::vector<std::string> block{"data", "a1", "a2", "a3", "a4", "a5", "a6"};
        for (const auto& qubit : block)
        {
            qphyent->GenerateQubitsPure(encoder->GetOwner(), QuantumState::KET_0, {qubit});
        }
        if (mistake == "code-type")
        {
            encoder->SetAttribute("CodeType", TypeIdValue(Qubit::GetTypeId()));
        }
        else if (mistake == "code-block")
        {
            block.back() = block[5];
        }
        encoder->Encode(block);
    }
    else if (mistake == "simulator-node")
    {
        CreateObject<QuantumNode>(qphyent, QuantumPhyEntity::SIMULATOR_OWNER);
    }
    else if (mistake == "foreign-rotation")
    {
        qphyent->GenerateQubitsPure("Alice", QuantumState::BELL, {"A0", "A1"});
        qphyent->GetQuantumNode("Bob")->BellRotate("A0", "A1", BellRotation::NO_GATE_NOISE);
    }
    else if (mistake == "discard" || mistake == "foreign-actor" || mistake == "foreign-network" ||
             mistake == "flight" || mistake == "foreign-discard")
    {
        // Bob's half of the pair is on the channel from 0 to 10 ms.
        Simulator::Schedule(Seconds(0),
                            &DistributeEprProtocol::DistributeEpr,
                            nodes.Get(0)->GetObject<DistributeEprProtocol>(),
                            "Bob",
                            std::pair<std::string, std::string>{"A0", "B0"});
        if (mistake == "discard")
        {
            Simulator::Schedule(MilliSeconds(5),
                                &QuantumPhyEntity::PartialTrace,
                                qphyent,
                                std::vector<std::string>{"B0"});
        }
        else if (mistake == "flight" || mistake == "foreign-discard")
        {
            Simulator::Schedule(MilliSeconds(mistake == "flight" ? 5 : 15),
                                &QuantumNode::Discard,
                                qphyent->GetQuantumNode("Alice"),
                                std::vector<std::string>{"A0", "B0"});
        }
        else if (mistake == "foreign-network")
        {
            NodeContainer other;
            other.Create(2);
            auto phy = stack.Install(other, {"Alice", "Bob"});
            phy->GenerateQubitsPure("Bob", QuantumState::KET_0, {"B0"});
            auto otherBob = phy->GetQuantumNode("Bob");
            auto app = CreateObject<CrossNetworkApplication>(otherBob);
            nodes.Get(1)->AddApplication(app);
            using FinishedSink = Callback<void, Ptr<const QuantumApplication>>;
            app->TraceConnectWithoutContext(
                "Finished",
                FinishedSink([qphyent, otherBob](Ptr<const QuantumApplication>) {
                    qphyent->GetQuantumNode("Alice")->PauliCorrect("A0", {false, true});
                    otherBob->PauliCorrect("B0", {false, true});
                    std::cout << "Finished used both networks" << std::endl;
                }));
        }
        else
        {
            // The script distributed the pair, so no protocol holds A0.
            nodes.Get(1)->AddApplication(CreateObject<RemoteCorrectionApplication>());
        }
    }
    else if (mistake == "send" || mistake == "busy" || mistake == "impatient" ||
             mistake == "held-discard" || mistake == "absent" || mistake == "twice" ||
             mistake == "peer" || mistake == "local")
    {
        // A teleportation from Alice to Bob. Bob gets an address by hand that
        // no route of Alice leads to.
        qphyent->GetQuantumNode("Bob")->SetAddress(Ipv4Address("10.9.9.9"));
        TeleportationSourceHelper srcHelper(qphyent, "Alice", "Bob");
        if (mistake == "peer")
        {
            srcHelper.SetAttribute("PeerOwner", StringValue("Alice"));
        }
        srcHelper.SetAttribute("Qubits", PairValue<StringValue, StringValue>({"A0", "A1"}));
        srcHelper.SetAttribute("Qubit", StringValue("B0"));
        srcHelper.SetAttribute("Input",
                               PointerValue(CreateObject<Qubit>(QuantumState::KET_0, "A0")));
        srcHelper.Install();
        TeleportationDestinationHelper dstHelper(qphyent, "Alice", "Bob");
        dstHelper.SetAttribute("Qubit", StringValue("B0"));
        if (mistake != "absent")
        {
            // With "send" nothing else is wrong: Alice measures after 100 ms
            // and cannot send her outcomes.
            auto app = dstHelper.Install().Get(0);
            if (mistake == "local")
            {
                app->SetStartTime(MilliSeconds(20));
                Simulator::Schedule(MilliSeconds(5), [app]() {
                    app->SetAttribute("Local",
                                      AddressValue(InetSocketAddress(Ipv4Address::GetAny(), 8000)));
                });
            }
        }
        // With "absent" the qubit B0 arrives after 10 ms for an application
        // that Bob does not have.
        if (mistake == "twice")
        {
            // A second application of Bob receives for the same service.
            dstHelper.Install();
        }
        if (mistake == "impatient" || mistake == "held-discard")
        {
            // B0 arrives after 10 ms. From then on Bob's application holds it,
            // until it has corrected it. Another protocol of Bob acts on it
            // before, instead of waiting for it.
            nodes.Get(1)->AddApplication(
                CreateObject<ImpatientApplication>(mistake == "held-discard"));
        }
        if (mistake == "busy")
        {
            // The same mistake, made by the script.
            Simulator::Schedule(MilliSeconds(50),
                                &QuantumPhyEntity::ApplyGate,
                                qphyent,
                                "Bob",
                                QuantumGate::PAULI_X,
                                QuantumTensorData{},
                                std::vector<std::string>{"B0"});
        }
    }
    else if (mistake == "local4" || mistake == "local6")
    {
        const Address local = mistake == "local4"
                                  ? Address(InetSocketAddress(Ipv4Address::GetAny()))
                                  : Address(Inet6SocketAddress(Ipv6Address::GetAny()));
        TeleportationDestinationHelper receiver(qphyent, "Alice", "Bob");
        receiver.SetAttribute("Local", AddressValue(local));
        receiver.Install();
    }
    else if (mistake == "nopeer" || mistake == "remote4" || mistake == "remote6")
    {
        // Remote is missing or names a node without a service port.
        Ptr<PairingApplication> app = CreateObject<PairingApplication>();
        app->SetAttribute("PeerOwner", StringValue("Bob"));
        if (mistake == "remote4")
        {
            app->SetAttribute("Remote", AddressValue(InetSocketAddress(Ipv4Address("10.9.9.9"))));
        }
        else if (mistake == "remote6")
        {
            app->SetAttribute("Remote",
                              AddressValue(Inet6SocketAddress(Ipv6Address("2001:db8::2"))));
        }
        nodes.Get(0)->AddApplication(app);
    }
    else if (mistake == "noise")
    {
        Simulator::Schedule(Seconds(0),
                            &QuantumPhyEntity::GenerateQubitsPure,
                            qphyent,
                            "Alice",
                            QuantumState::KET_0,
                            std::vector<std::string>{"A0"});
    }
    else
    {
        NS_ABORT_MSG("Unknown mistake "
                     << mistake
                     << "; use discard, send, noise, busy, impatient, absent, "
                        "twice, peer, local, local4, local6, remote4, remote6, nopeer, "
                        "simulator-node, duplicate-node, "
                        "foreign-actor, foreign-network, flight, foreign-discard, held-discard, "
                        "foreign-rotation, code-type or code-block");
    }

    Simulator::Run();
    Simulator::Destroy();
    return 0;
}
