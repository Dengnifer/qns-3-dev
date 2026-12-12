/*
 * Copyright (c) 2024 The qns-3 authors
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "entanglement-swap-source-application.h"

#include "quantum-node.h"

#include "ns3/log.h"
#include "ns3/pair.h"
#include "ns3/pointer.h"
#include "ns3/simulator.h"
#include "ns3/string.h"

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("EntanglementSwapSourceApplication");

NS_OBJECT_ENSURE_REGISTERED(EntanglementSwapSourceApplication);

TypeId
EntanglementSwapSourceApplication::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::EntanglementSwapSourceApplication")
            .SetParent<QuantumApplication>()
            .SetGroupName("Quantum")
            .AddConstructor<EntanglementSwapSourceApplication>()
            .AddAttribute("Qubits",
                          "The qubit entangled with the previous node and the qubit "
                          "entangled with the next node.",
                          PairValue<StringValue, StringValue>(),
                          MakePairAccessor<StringValue, StringValue>(
                              &EntanglementSwapSourceApplication::m_qubits),
                          MakePairChecker<StringValue, StringValue>());
    return tid;
}

void
EntanglementSwapSourceApplication::DoStartApplication()
{
    NS_LOG_FUNCTION(this);
    // The repeater measures once it holds both qubits; one of them comes from
    // the previous node.
    ScheduleWhenOwned({m_qubits.first, m_qubits.second},
                      &EntanglementSwapSourceApplication::MeasureAndSend,
                      this,
                      m_qubits);
}

void
EntanglementSwapSourceApplication::MeasureAndSend(const std::pair<std::string, std::string>& qubits)
{
    NS_LOG_FUNCTION(this << qubits.first << qubits.second);
    Ptr<QuantumNode> node = GetQuantumNode();
    const BellOutcome outcome =
        node->BellMeasure(qubits.first, qubits.second, BellRotation::NO_GATE_NOISE);
    node->Discard({qubits.first, qubits.second});
    SendMessage(QuantumProtocolHeader({outcome.z, outcome.x}));
    // The part of this repeater is over.
    NotifyFinished();
}

} // namespace ns3
