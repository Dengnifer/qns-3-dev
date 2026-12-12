/*
 * Copyright (c) 2024 The qns-3 authors
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "distillation-destination-application.h"

#include "quantum-node.h"

#include "ns3/abort.h"
#include "ns3/log.h"
#include "ns3/pair.h"
#include "ns3/string.h"

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("DistillationDestinationApplication");

NS_OBJECT_ENSURE_REGISTERED(DistillationDestinationApplication);

TypeId
DistillationDestinationApplication::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::DistillationDestinationApplication")
            .SetParent<QuantumApplication>()
            .SetGroupName("Quantum")
            .AddConstructor<DistillationDestinationApplication>()
            .AddAttribute("Qubits",
                          "Bob's qubit of the pair to keep and his qubit of the pair to measure.",
                          PairValue<StringValue, StringValue>(),
                          MakePairAccessor<StringValue, StringValue>(
                              &DistillationDestinationApplication::m_qubits),
                          MakePairChecker<StringValue, StringValue>());
    return tid;
}

bool
DistillationDestinationApplication::IsSuccessful() const
{
    return IsFinished() && m_win;
}

void
DistillationDestinationApplication::HandleMessage(const QuantumProtocolHeader& message,
                                                  const Address& from)
{
    NS_LOG_FUNCTION(this << message << from);
    NS_ABORT_MSG_IF(message.GetBits().size() != 1,
                    "Malformed distillation outcome (" << message << ")");
    const bool outcomeAlice = message.GetBits()[0];
    // The outcome may overtake the qubits; Bob's part waits for both of them.
    ScheduleWhenOwned({m_qubits.first, m_qubits.second},
                      &DistillationDestinationApplication::MeasureAndReply,
                      this,
                      m_qubits,
                      outcomeAlice,
                      from);
}

void
DistillationDestinationApplication::MeasureAndReply(
    const std::pair<std::string, std::string>& qubits,
    bool outcomeAlice,
    const Address& from)
{
    NS_LOG_FUNCTION(this << qubits.first << qubits.second << outcomeAlice << from);
    const bool outcomeBob = GetQuantumNode()->DistillStep(qubits.first, qubits.second);

    m_win = outcomeAlice == outcomeBob;
    SendMessageTo(QuantumProtocolHeader({m_win}), from);
    NotifyFinished();
}

} // namespace ns3
