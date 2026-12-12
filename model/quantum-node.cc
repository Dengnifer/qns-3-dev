/*
 * Copyright (c) 2024 The qns-3 authors
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "quantum-node.h"

#include "quantum-error-correcting-code.h"
#include "quantum-error-model.h"
#include "quantum-memory.h"
#include "quantum-net-device.h"
#include "quantum-phy-entity.h"
#include "steane-code.h"

#include "ns3/abort.h"
#include "ns3/address-utils.h"
#include "ns3/ipv4.h"
#include "ns3/ipv6.h"
#include "ns3/log.h"
#include "ns3/node.h"
#include "ns3/object-factory.h"
#include "ns3/pointer.h"
#include "ns3/string.h"
#include "ns3/type-id.h"

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("QuantumNode");

NS_OBJECT_ENSURE_REGISTERED(QuantumNode);

TypeId
QuantumNode::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::QuantumNode")
            .SetParent<Object>()
            .SetGroupName("Quantum")
            .AddAttribute("Owner",
                          "The owner name of this node. It is set by the constructor "
                          "and can only be read.",
                          TypeId::ATTR_GET,
                          StringValue(""),
                          MakeStringAccessor(&QuantumNode::m_owner),
                          MakeStringChecker())
            .AddAttribute(
                "CodeType",
                "Type of the local error correcting code, created when Encode or Decode is called.",
                TypeIdValue(SteaneCode::GetTypeId()),
                MakeTypeIdAccessor(&QuantumNode::m_codeType),
                MakeTypeIdChecker())
            .AddAttribute("MemoryErrorModel",
                          "Memory noise of the qubits in the memory of this node. The "
                          "DefaultMemoryErrorModel of QuantumPhyEntity if left unset.",
                          PointerValue(),
                          MakePointerAccessor(&QuantumNode::m_memoryModel),
                          MakePointerChecker<QuantumErrorModel>())
            .AddAttribute("GateErrorModel",
                          "Noise of the gates that this node applies, unless a gate has a "
                          "model of its own. The DefaultGateErrorModel of QuantumPhyEntity "
                          "if left unset.",
                          PointerValue(),
                          MakePointerAccessor(&QuantumNode::m_gateModel),
                          MakePointerChecker<QuantumErrorModel>());
    return tid;
}

QuantumNode::QuantumNode(Ptr<QuantumPhyEntity> qphyent, const std::string& owner)
    : m_phy(qphyent),
      m_owner(owner),
      m_memory(CreateObject<QuantumMemory>())
{
    NS_LOG_FUNCTION(this << owner);
    NS_ABORT_MSG_IF(owner == QuantumPhyEntity::SIMULATOR_OWNER,
                    "The owner name " << owner << " is reserved; choose a node name such as Alice");
}

void
QuantumNode::DoDispose()
{
    NS_LOG_FUNCTION(this);
    m_phy = nullptr;
    m_memory = nullptr;
    m_code = nullptr;
    m_memoryModel = nullptr;
    m_gateModel = nullptr;
    m_gateModels.clear();
    Object::DoDispose();
}

std::string
QuantumNode::GetOwner() const
{
    return m_owner;
}

Ptr<Node>
QuantumNode::GetNode() const
{
    return GetObject<Node>();
}

Ptr<QuantumPhyEntity>
QuantumNode::GetQuantumPhyEntity() const
{
    return m_phy;
}

Ptr<const QuantumMemory>
QuantumNode::GetQuantumMemory() const
{
    return m_memory;
}

void
QuantumNode::SetAddress(const Address& address)
{
    NS_LOG_FUNCTION(this << address);
    m_address = address;
}

Address
QuantumNode::FindAddress() const
{
    if (!m_address.IsInvalid())
    {
        return m_address;
    }

    Ptr<Node> node = GetNode();
    NS_ABORT_MSG_UNLESS(node, "The quantum node " << m_owner << " is not aggregated to a node");
    // Interface 0 is the loopback interface.
    if (Ptr<Ipv4> ipv4 = node->GetObject<Ipv4>())
    {
        for (uint32_t i = 1; i < ipv4->GetNInterfaces(); ++i)
        {
            if (ipv4->GetNAddresses(i) > 0)
            {
                return ipv4->GetAddress(i, 0).GetLocal();
            }
        }
    }
    if (Ptr<Ipv6> ipv6 = node->GetObject<Ipv6>())
    {
        for (uint32_t i = 1; i < ipv6->GetNInterfaces(); ++i)
        {
            for (uint32_t j = 0; j < ipv6->GetNAddresses(i); ++j)
            {
                const Ipv6InterfaceAddress address = ipv6->GetAddress(i, j);
                if (address.GetScope() == Ipv6InterfaceAddress::GLOBAL)
                {
                    return address.GetAddress();
                }
            }
        }
    }
    return Address();
}

bool
QuantumNode::HasAddress() const
{
    return !FindAddress().IsInvalid();
}

Address
QuantumNode::GetAddress() const
{
    const Address address = FindAddress();
    NS_ABORT_MSG_IF(address.IsInvalid(),
                    "The node of " << m_owner << " has neither an IPv4 nor a global IPv6 address; "
                                   << "it needs one to exchange classical messages");
    return address;
}

uint16_t
QuantumNode::GetServicePort(const std::string& service)
{
    NS_LOG_FUNCTION(this << service);
    auto it = m_servicePorts.find(service);
    if (it != m_servicePorts.end())
    {
        return it->second;
    }
    NS_ABORT_MSG_IF(m_nextPort == 0, "The node " << m_owner << " ran out of UDP ports");
    const uint16_t port = m_nextPort++;
    m_servicePorts[service] = port;
    return port;
}

Address
QuantumNode::GetServiceAddress(const std::string& service)
{
    return addressUtils::ConvertToSocketAddress(GetAddress(), GetServicePort(service));
}

bool
QuantumNode::HasQubit(const std::string& qubit) const
{
    return m_memory->HasQubit(qubit);
}

void
QuantumNode::PrepareQubit(const std::string& qubit, const QuantumTensorData& state)
{
    NS_LOG_FUNCTION(this << qubit);
    m_phy->RequireLocalNode(this);
    m_phy->GenerateQubitsPure(m_owner, state, {qubit});
}

void
QuantumNode::Discard(const std::vector<std::string>& qubits)
{
    NS_LOG_FUNCTION(this << qubits);
    m_phy->RequireLocalNode(this);
    NS_ABORT_MSG_UNLESS(m_phy->IsOwner(m_owner, qubits),
                        m_owner << " cannot discard a qubit it does not own; "
                                   "wait for local qubits with ScheduleWhenOwned()");
    m_phy->RequireFree(m_owner, qubits);
    m_phy->DoPartialTrace(qubits);
}

void
QuantumNode::BellRotate(const std::string& first, const std::string& second, BellRotation rotation)
{
    NS_LOG_FUNCTION(this << first << second << static_cast<int>(rotation));
    m_phy->RequireLocalNode(this);
    const bool gateNoise = rotation == BellRotation::NODE_GATE_NOISE;
    m_phy->DoApplyGate(m_owner, QuantumGate::CNOT, {}, {second, first}, gateNoise);
    m_phy->DoApplyGate(m_owner, QuantumGate::HADAMARD, {}, {first}, gateNoise);
}

BellOutcome
QuantumNode::BellMeasure(const std::string& first, const std::string& second, BellRotation rotation)
{
    NS_LOG_FUNCTION(this << first << second << static_cast<int>(rotation));
    BellRotate(first, second, rotation);
    return {m_phy->Measure(m_owner, first).outcome == 1,
            m_phy->Measure(m_owner, second).outcome == 1};
}

void
QuantumNode::PauliCorrect(const std::string& target, BellOutcome outcome)
{
    NS_LOG_FUNCTION(this << target << outcome.z << outcome.x);
    m_phy->RequireLocalNode(this);
    m_phy->ApplyGate(m_owner,
                     outcome.x ? QuantumGate::PAULI_X : QuantumGate::IDENTITY,
                     {},
                     {target});
    m_phy->ApplyGate(m_owner,
                     outcome.z ? QuantumGate::PAULI_Z : QuantumGate::IDENTITY,
                     {},
                     {target});
}

void
QuantumNode::DistillToFlag(const std::string& goal, const std::string& second)
{
    NS_LOG_FUNCTION(this << goal << second);
    m_phy->RequireLocalNode(this);
    m_phy->ApplyGate(m_owner, QuantumGate::CNOT, {}, {second, goal});
}

bool
QuantumNode::DistillStep(const std::string& goal, const std::string& second)
{
    NS_LOG_FUNCTION(this << goal << second);
    DistillToFlag(goal, second);
    return m_phy->Measure(m_owner, second).outcome == 1;
}

Ptr<QuantumErrorCorrectingCode>
QuantumNode::GetCode()
{
    m_phy->RequireLocalNode(this);
    if (!m_code || m_code->GetInstanceTypeId() != m_codeType)
    {
        NS_ABORT_MSG_UNLESS(m_codeType != TypeId() &&
                                m_codeType.IsChildOf(QuantumErrorCorrectingCode::GetTypeId()) &&
                                m_codeType.HasConstructor(),
                            "Set CodeType to a concrete QuantumErrorCorrectingCode "
                            "such as ns3::SteaneCode");
        ObjectFactory factory;
        factory.SetTypeId(m_codeType);
        m_code = factory.Create<QuantumErrorCorrectingCode>();
    }
    return m_code;
}

void
QuantumNode::Encode(const std::vector<std::string>& block)
{
    NS_LOG_FUNCTION(this << block);
    GetCode()->Encode(*this, block);
}

void
QuantumNode::Decode(const std::vector<std::string>& block)
{
    NS_LOG_FUNCTION(this << block);
    GetCode()->Decode(*this, block);
}

void
QuantumNode::SetMemoryDephasing(Time coherenceTime)
{
    NS_LOG_FUNCTION(this << coherenceTime);
    m_memoryModel = CreateObjectWithAttributes<TimeDephasingErrorModel>("CoherenceTime",
                                                                        TimeValue(coherenceTime));
}

void
QuantumNode::SetGateDephasing(const std::string& gate, Time coherenceTime)
{
    NS_LOG_FUNCTION(this << gate << coherenceTime);
    SetGateErrorModel(
        gate,
        CreateObjectWithAttributes<GateDephasingErrorModel>("CoherenceTime",
                                                            TimeValue(coherenceTime)));
}

Ptr<QuantumErrorModel>
QuantumNode::GetMemoryErrorModel() const
{
    return m_memoryModel;
}

Ptr<QuantumErrorModel>
QuantumNode::GetGateErrorModel(const std::string& gate) const
{
    const auto it = m_gateModels.find(gate);
    return it == m_gateModels.end() ? m_gateModel : it->second;
}

void
QuantumNode::SetGateErrorModel(const std::string& gate, Ptr<QuantumErrorModel> model)
{
    NS_LOG_FUNCTION(this << gate << model);
    m_gateModels[gate] = model;
}

Ptr<QuantumNetDevice>
QuantumNode::GetDeviceTo(const std::string& owner) const
{
    Ptr<Node> node = GetNode();
    for (uint32_t i = 0; node && i < node->GetNDevices(); ++i)
    {
        Ptr<QuantumNetDevice> device = DynamicCast<QuantumNetDevice>(node->GetDevice(i));
        Ptr<QuantumNetDevice> peer = device ? device->GetPeer() : nullptr;
        Ptr<QuantumNode> peerNode = peer ? peer->GetNode()->GetObject<QuantumNode>() : nullptr;
        if (peerNode && peerNode->GetOwner() == owner)
        {
            return device;
        }
    }
    return nullptr;
}

} // namespace ns3
