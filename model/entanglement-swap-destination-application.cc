/*
 * Copyright (c) 2024 The qns-3 authors
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "entanglement-swap-destination-application.h"

#include "quantum-node.h"

#include "ns3/abort.h"
#include "ns3/log.h"
#include "ns3/string.h"
#include "ns3/uinteger.h"

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("EntanglementSwapDestinationApplication");

NS_OBJECT_ENSURE_REGISTERED(EntanglementSwapDestinationApplication);

TypeId
EntanglementSwapDestinationApplication::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::EntanglementSwapDestinationApplication")
            .SetParent<QuantumApplication>()
            .SetGroupName("Quantum")
            .AddConstructor<EntanglementSwapDestinationApplication>()
            .AddAttribute("Qubit",
                          "The qubit of this node, entangled with the previous node.",
                          StringValue(),
                          MakeStringAccessor(&EntanglementSwapDestinationApplication::m_qubit),
                          MakeStringChecker())
            .AddAttribute("Count",
                          "Number of repeater nodes that report their outcomes.",
                          UintegerValue(0),
                          MakeUintegerAccessor(&EntanglementSwapDestinationApplication::m_count),
                          MakeUintegerChecker<uint32_t>());
    return tid;
}

void
EntanglementSwapDestinationApplication::HandleMessage(const QuantumProtocolHeader& message,
                                                      const Address& from)
{
    NS_LOG_FUNCTION(this << message << from);
    NS_ABORT_MSG_IF(message.GetBits().size() != 2,
                    "Malformed swapping outcomes (" << message << ")");
    NS_ABORT_MSG_IF(m_count == 0, "More repeater nodes reported than the Count attribute allows");
    m_flagZ ^= message.GetBits()[0];
    m_flagX ^= message.GetBits()[1];
    if (--m_count == 0)
    {
        // The outcomes may overtake the qubit; the corrections wait for it.
        ScheduleWhenOwned({m_qubit},
                          &EntanglementSwapDestinationApplication::Correct,
                          this,
                          m_qubit);
    }
}

void
EntanglementSwapDestinationApplication::Correct(const std::string& qubit)
{
    NS_LOG_FUNCTION(this << qubit);
    GetQuantumNode()->PauliCorrect(qubit, {m_flagZ, m_flagX});
    NotifyFinished();
}

} // namespace ns3
