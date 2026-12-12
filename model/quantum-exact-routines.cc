/*
 * Copyright (c) 2026 The qns-3 authors
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "quantum-exact-routines.h"

#include "quantum-node.h"
#include "quantum-phy-entity.h"

namespace ns3
{

namespace
{

/**
 * XOR a flag into an accumulator with a noiseless CNOT and discard the input flag.
 * @param phy Joint physical state.
 * @param input Control to consume.
 * @param accumulated Target to keep.
 */
void
XorFlag(Ptr<QuantumPhyEntity> phy, const std::string& input, const std::string& accumulated)
{
    phy->ApplyGate(QuantumPhyEntity::SIMULATOR_OWNER, QuantumGate::CNOT, {}, {accumulated, input});
    phy->PartialTrace({input});
}

} // namespace

void
QuantumExactRoutines::BellRotate(Ptr<QuantumPhyEntity> phy,
                                 const std::string& first,
                                 const std::string& second)
{
    phy->ApplyGate(QuantumPhyEntity::SIMULATOR_OWNER, QuantumGate::CNOT, {}, {second, first});
    phy->ApplyGate(QuantumPhyEntity::SIMULATOR_OWNER, QuantumGate::HADAMARD, {}, {first});
}

void
QuantumExactRoutines::FoldBellFlags(Ptr<QuantumPhyEntity> phy,
                                    const std::pair<std::string, std::string>& input,
                                    const std::pair<std::string, std::string>& accumulated)
{
    XorFlag(phy, input.second, accumulated.second);
    XorFlag(phy, input.first, accumulated.first);
}

void
QuantumExactRoutines::PauliCorrect(Ptr<QuantumNode> destination,
                                   const std::pair<std::string, std::string>& flags,
                                   const std::string& target)
{
    Ptr<QuantumPhyEntity> phy = destination->GetQuantumPhyEntity();
    const std::string owner = destination->GetOwner();
    phy->ApplyControlledOperation(owner,
                                  QuantumGate::PAULI_X,
                                  QuantumGate::CNOT,
                                  {},
                                  {flags.second},
                                  {target});
    phy->PartialTrace({flags.second});
    phy->ApplyControlledOperation(owner,
                                  QuantumGate::PAULI_Z,
                                  QuantumGate::CZ,
                                  {},
                                  {flags.first},
                                  {target});
    phy->PartialTrace({flags.first});
}

void
QuantumExactRoutines::AccumulateSuccess(Ptr<QuantumPhyEntity> phy,
                                        const std::string& alice,
                                        const std::string& bob,
                                        const std::string& success)
{
    const std::string& simulator = QuantumPhyEntity::SIMULATOR_OWNER;
    XorFlag(phy, alice, bob);
    phy->ApplyGate(simulator, QuantumGate::PAULI_X, {}, {bob});
    const std::string ancilla = phy->AllocAncillaQubit();
    phy->GenerateQubitsPure(simulator, QuantumState::KET_0, {ancilla});
    phy->ApplyGate(simulator, QuantumGate::TOFFOLI, {}, {ancilla, bob, success});
    phy->PartialTrace({bob});
    phy->ApplyGate(simulator, QuantumGate::SWAP, {}, {ancilla, success});
    phy->PartialTrace({ancilla});
}

} // namespace ns3
