/*
 * Copyright (c) 2024 The qns-3 authors
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "teleportation-adapted-application.h"

#include "distribute-epr-protocol.h"
#include "quantum-exact-routines.h"
#include "quantum-node.h"
#include "quantum-phy-entity.h"
#include "qubit.h"

#include "ns3/abort.h"
#include "ns3/log.h"
#include "ns3/pair.h"
#include "ns3/pointer.h"
#include "ns3/simulator.h"
#include "ns3/string.h"

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("TeleportationAdaptedApplication");

NS_OBJECT_ENSURE_REGISTERED(TeleportationAdaptedApplication);

TypeId
TeleportationAdaptedApplication::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::TeleportationAdaptedApplication")
            .SetParent<QuantumApplication>()
            .SetGroupName("Quantum")
            .AddConstructor<TeleportationAdaptedApplication>()
            .AddAttribute("LastOwner",
                          "Owner at the end of the teleportation chain; the application "
                          "contracts the tensor network if this is Bob.",
                          StringValue(),
                          MakeStringAccessor(&TeleportationAdaptedApplication::m_lastOwner),
                          MakeStringChecker())
            .AddAttribute("Qubits",
                          "Alice's qubit to teleport and her half of the Bell pair.",
                          PairValue<StringValue, StringValue>(),
                          MakePairAccessor<StringValue, StringValue>(
                              &TeleportationAdaptedApplication::m_qubits),
                          MakePairChecker<StringValue, StringValue>())
            .AddAttribute("Qubit",
                          "Bob's half of the Bell pair.",
                          StringValue(),
                          MakeStringAccessor(&TeleportationAdaptedApplication::m_qubit),
                          MakeStringChecker())
            .AddAttribute("Input",
                          "State to prepare Alice's qubit in. Leave unset if the qubit "
                          "exists. Alice then rotates when her node has the qubit and no "
                          "other protocol holds it there, for example the previous hop of "
                          "a chain of teleportations, which holds it until it is corrected.",
                          PointerValue(),
                          MakePointerAccessor(&TeleportationAdaptedApplication::m_input),
                          MakePointerChecker<Qubit>())
            .AddAttribute("LocalOperationDelay",
                          "Time between the creation of the Bell pair and the local "
                          "operations. The qubits involved are on the node, so the wait need "
                          "not cover the distribution of the pair.",
                          TimeValue(MilliSeconds(100)),
                          MakeTimeAccessor(&TeleportationAdaptedApplication::m_delay),
                          MakeTimeChecker(Time(0)));
    return tid;
}

void
TeleportationAdaptedApplication::DoDispose()
{
    NS_LOG_FUNCTION(this);
    m_input = nullptr;
    QuantumApplication::DoDispose();
}

void
TeleportationAdaptedApplication::DoStartApplication()
{
    NS_LOG_FUNCTION(this);
    const Hop hop{m_qubits, m_qubit, GetPeerOwner()};
    if (m_input)
    {
        GetQuantumNode()->PrepareQubit(hop.flags.first, m_input->GetStateVector());
    }
    GetEprProtocol()->DistributeEpr(hop.peer, {hop.flags.second, hop.target});
    // This application acts for Bob too, so Bob's node has no application
    // that the qubit could be sent to. It holds the qubit there itself: until
    // it has corrected it, the qubit is not ready for another protocol of
    // Bob's node.
    Hold({hop.target});
    Schedule(m_delay, &TeleportationAdaptedApplication::WaitForQubits, this, hop);
}

void
TeleportationAdaptedApplication::WaitForQubits(const Hop& hop)
{
    NS_LOG_FUNCTION(this << hop.flags.first << hop.flags.second);
    // The qubit to teleport may be the result of another protocol, which
    // holds it until it has finished with it.
    ScheduleWhenOwned({hop.flags.first, hop.flags.second},
                      &TeleportationAdaptedApplication::Rotate,
                      this,
                      hop);
}

void
TeleportationAdaptedApplication::Rotate(const Hop& hop)
{
    NS_LOG_FUNCTION(this << hop.flags.first << hop.flags.second);
    GetQuantumNode()->BellRotate(hop.flags.first, hop.flags.second);
    // The corrections need Bob's half of the pair, which may still be on its way.
    ScheduleWhenOwned(hop.peer, {hop.target}, &TeleportationAdaptedApplication::Correct, this, hop);
}

void
TeleportationAdaptedApplication::Correct(const Hop& hop)
{
    NS_LOG_FUNCTION(this << hop.peer << hop.target);
    Ptr<QuantumPhyEntity> phy = GetQuantumPhyEntity();
    QuantumExactRoutines::PauliCorrect(phy->GetQuantumNode(hop.peer), hop.flags, hop.target);

    if (m_lastOwner == hop.peer)
    {
        // Simplify the state so that reading the result is cheap.
        phy->Compact();
    }
    NotifyFinished();
}

} // namespace ns3
