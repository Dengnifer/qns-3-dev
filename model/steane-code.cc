/*
 * Copyright (c) 2026 The qns-3 authors
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "steane-code.h"

#include "quantum-node.h"
#include "quantum-phy-entity.h"

#include "ns3/abort.h"
#include "ns3/log.h"

#include <algorithm>
#include <array>
#include <set>

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("SteaneCode");

NS_OBJECT_ENSURE_REGISTERED(SteaneCode);

TypeId
SteaneCode::GetTypeId()
{
    static TypeId tid = TypeId("ns3::SteaneCode")
                            .SetParent<QuantumErrorCorrectingCode>()
                            .SetGroupName("Quantum")
                            .AddConstructor<SteaneCode>();
    return tid;
}

namespace
{

/// Control and target wires of a CNOT in the encoder.
struct Cnot
{
    unsigned control; ///< Control wire
    unsigned target;  ///< Target wire
};

/// Three independent bits generate the eight words of the simplex code.
constexpr std::array<unsigned, 3> HADAMARDS{1, 2, 3};
/// The data bit selects the coset. The other CNOTs add the simplex word.
constexpr std::array<Cnot, 11> CNOTS{
    {{0, 5}, {0, 6}, {1, 0}, {1, 4}, {1, 5}, {2, 0}, {2, 4}, {2, 6}, {3, 4}, {3, 5}, {3, 6}}};

/**
 * Apply the Steane encoder or its inverse in the current event.
 * @param node Node supplying the physical gates.
 * @param block Ordered names, data first.
 * @param inverse Whether to run the gates in reverse order.
 */
void
ApplyCircuit(const QuantumNode& node, const std::vector<std::string>& block, bool inverse)
{
    NS_ABORT_MSG_UNLESS(block.size() == 7 &&
                            std::set<std::string>(block.begin(), block.end()).size() == 7,
                        "SteaneCode needs seven distinct local qubits: give the data qubit first, "
                        "then the six ancillas in wire order");
    Ptr<QuantumPhyEntity> phy = node.GetQuantumPhyEntity();
    const std::string owner = node.GetOwner();
    auto h = [&](unsigned wire) {
        phy->ApplyGate(owner, QuantumGate::HADAMARD, {}, {block[wire]});
    };
    auto cnot = [&](Cnot gate) {
        phy->ApplyGate(owner, QuantumGate::CNOT, {}, {block[gate.target], block[gate.control]});
    };
    if (inverse)
    {
        std::for_each(CNOTS.rbegin(), CNOTS.rend(), cnot);
        std::for_each(HADAMARDS.rbegin(), HADAMARDS.rend(), h);
    }
    else
    {
        std::for_each(HADAMARDS.begin(), HADAMARDS.end(), h);
        std::for_each(CNOTS.begin(), CNOTS.end(), cnot);
    }
}

} // namespace

void
SteaneCode::Encode(const QuantumNode& node, const std::vector<std::string>& block) const
{
    NS_LOG_FUNCTION(this << node.GetOwner() << block);
    ApplyCircuit(node, block, false);
}

void
SteaneCode::Decode(const QuantumNode& node, const std::vector<std::string>& block) const
{
    NS_LOG_FUNCTION(this << node.GetOwner() << block);
    ApplyCircuit(node, block, true);
}

} // namespace ns3
