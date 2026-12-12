/*
 * Copyright (c) 2024 The qns-3 authors
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "teleportation-source-application.h"

#include "quantum-node.h"
#include "qubit.h"

#include "ns3/abort.h"
#include "ns3/log.h"
#include "ns3/pair.h"
#include "ns3/pointer.h"
#include "ns3/simulator.h"
#include "ns3/string.h"

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("TeleportationSourceApplication");

NS_OBJECT_ENSURE_REGISTERED(TeleportationSourceApplication);

TypeId
TeleportationSourceApplication::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::TeleportationSourceApplication")
            .SetParent<QuantumApplication>()
            .SetGroupName("Quantum")
            .AddConstructor<TeleportationSourceApplication>()
            .AddAttribute("Qubits",
                          "Alice's qubit to teleport and her half of the Bell pair.",
                          PairValue<StringValue, StringValue>(),
                          MakePairAccessor<StringValue, StringValue>(
                              &TeleportationSourceApplication::m_qubits),
                          MakePairChecker<StringValue, StringValue>())
            .AddAttribute("Qubit",
                          "Bob's half of the Bell pair.",
                          StringValue(),
                          MakeStringAccessor(&TeleportationSourceApplication::m_qubit),
                          MakeStringChecker())
            .AddAttribute("Input",
                          "State to prepare Alice's qubit in. Leave unset if the qubit "
                          "exists. Alice then measures when her node has the qubit and no "
                          "other protocol of the node holds it, for example the previous "
                          "hop of a chain of teleportations, which holds it until it is "
                          "corrected. The Bell pair is created when the application starts "
                          "all the same.",
                          PointerValue(),
                          MakePointerAccessor(&TeleportationSourceApplication::m_input),
                          MakePointerChecker<Qubit>())
            .AddAttribute("LocalOperationDelay",
                          "Time that Alice waits between the creation of the Bell pair and "
                          "her Bell measurement. Her two qubits stay on her node, so the wait "
                          "need not cover the distribution of the pair.",
                          TimeValue(MilliSeconds(100)),
                          MakeTimeAccessor(&TeleportationSourceApplication::m_delay),
                          MakeTimeChecker(Time(0)));
    return tid;
}

void
TeleportationSourceApplication::DoDispose()
{
    NS_LOG_FUNCTION(this);
    m_input = nullptr;
    QuantumApplication::DoDispose();
}

void
TeleportationSourceApplication::DoStartApplication()
{
    NS_LOG_FUNCTION(this);
    const auto qubits = m_qubits;
    const auto target = m_qubit;
    if (m_input)
    {
        GetQuantumNode()->PrepareQubit(qubits.first, m_input->GetStateVector());
    }
    DistributeEpr({qubits.second, target});
    // Alice's two qubits are on her node: her measurement depends on nothing
    // that Bob does, and does not wait for his half of the pair to arrive.
    Schedule(m_delay, &TeleportationSourceApplication::WaitForQubits, this, qubits);
}

void
TeleportationSourceApplication::WaitForQubits(const std::pair<std::string, std::string>& qubits)
{
    NS_LOG_FUNCTION(this << qubits.first << qubits.second);
    // The qubit to teleport may be the result of another protocol of this
    // node, which holds it until it has finished with it; it may also still
    // be on its way to that protocol.
    ScheduleWhenOwned({qubits.first, qubits.second},
                      &TeleportationSourceApplication::MeasureAndSend,
                      this,
                      qubits);
}

void
TeleportationSourceApplication::MeasureAndSend(const std::pair<std::string, std::string>& qubits)
{
    NS_LOG_FUNCTION(this << qubits.first << qubits.second);
    const BellOutcome outcome = GetQuantumNode()->BellMeasure(qubits.first, qubits.second);
    SendMessage(QuantumProtocolHeader({outcome.z, outcome.x}));
    // Alice's part is over.
    NotifyFinished();
}

} // namespace ns3
