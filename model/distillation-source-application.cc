/*
 * Copyright (c) 2024 The qns-3 authors
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "distillation-source-application.h"

#include "quantum-node.h"

#include "ns3/abort.h"
#include "ns3/log.h"
#include "ns3/pair.h"
#include "ns3/pointer.h"
#include "ns3/simulator.h"
#include "ns3/string.h"

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("DistillationSourceApplication");

NS_OBJECT_ENSURE_REGISTERED(DistillationSourceApplication);

TypeId
DistillationSourceApplication::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::DistillationSourceApplication")
            .SetParent<QuantumApplication>()
            .SetGroupName("Quantum")
            .AddConstructor<DistillationSourceApplication>()
            .AddAttribute("EprGoal",
                          "The pair to keep: Alice's qubit and Bob's qubit.",
                          PairValue<StringValue, StringValue>(),
                          MakePairAccessor<StringValue, StringValue>(
                              &DistillationSourceApplication::m_eprGoal),
                          MakePairChecker<StringValue, StringValue>())
            .AddAttribute("EprMeasured",
                          "The pair to measure: Alice's qubit and Bob's qubit.",
                          PairValue<StringValue, StringValue>(),
                          MakePairAccessor<StringValue, StringValue>(
                              &DistillationSourceApplication::m_eprMeas),
                          MakePairChecker<StringValue, StringValue>())
            .AddAttribute("StepInterval",
                          "Time between the distribution of the first pair, the distribution "
                          "of the second pair, and Alice's measurement.",
                          TimeValue(MilliSeconds(100)),
                          MakeTimeAccessor(&DistillationSourceApplication::m_interval),
                          MakeTimeChecker(Time(0)));
    return tid;
}

bool
DistillationSourceApplication::IsSuccessful() const
{
    return IsFinished() && m_win;
}

void
DistillationSourceApplication::DoStartApplication()
{
    NS_LOG_FUNCTION(this);
    const auto goal = m_eprGoal;
    const auto measured = m_eprMeas;
    DistributeEpr(goal);
    Schedule(m_interval, &DistillationSourceApplication::DistributeEpr, this, measured);
    Schedule(2 * m_interval,
             &DistillationSourceApplication::MeasureAndSend,
             this,
             goal.first,
             measured.first);
}

void
DistillationSourceApplication::MeasureAndSend(const std::string& goal, const std::string& measured)
{
    NS_LOG_FUNCTION(this << goal << measured);
    const bool outcome = GetQuantumNode()->DistillStep(goal, measured);
    SendMessage(QuantumProtocolHeader({outcome}));
}

void
DistillationSourceApplication::HandleMessage(const QuantumProtocolHeader& message,
                                             const Address& from)
{
    NS_LOG_FUNCTION(this << message << from);
    NS_ABORT_MSG_IF(message.GetBits().size() != 1,
                    "Malformed distillation verdict (" << message << ")");
    m_win = message.GetBits()[0];
    NotifyFinished();
}

} // namespace ns3
