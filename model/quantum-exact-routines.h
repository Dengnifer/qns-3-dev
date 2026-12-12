/*
 * Copyright (c) 2026 The qns-3 authors
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#ifndef QUANTUM_EXACT_ROUTINES_H
#define QUANTUM_EXACT_ROUTINES_H

#include "ns3/ptr.h"

#include <string>
#include <utility>

namespace ns3
{

class QuantumNode;
class QuantumPhyEntity;

/**
 * @ingroup quantum
 * Simulator calculations that replace classical outcomes by coherent flags.
 * Flags can be at different nodes. Only the exact applications use this header.
 */
class QuantumExactRoutines
{
    friend class DistillationNestedAdaptedApplication;
    friend class EntanglementSwapAdaptedApplication;
    friend class EntanglementSwapAdaptedLocalApplication;
    friend class TeleportationAdaptedApplication;
    friend class TeleportationChainAdaptedApplication;

    /**
     * Rotate a simulated repeater's pair into its Z and X flags.
     * Apply CNOT from first to second and H on first without gate noise. Keep both.
     * @param phy Joint physical state.
     * @param first Qubit that becomes the Z flag.
     * @param second Qubit that becomes the X flag.
     */
    static void BellRotate(Ptr<QuantumPhyEntity> phy,
                           const std::string& first,
                           const std::string& second);

    /**
     * Fold a pair of Bell flags into the accumulated flags without gate noise.
     * CNOT from the input X to the accumulated X, discard the input, then repeat for Z.
     * @param phy Joint physical state.
     * @param input Z and X flags to consume, in that order.
     * @param accumulated Z and X flags to keep, in that order.
     */
    static void FoldBellFlags(Ptr<QuantumPhyEntity> phy,
                              const std::pair<std::string, std::string>& input,
                              const std::pair<std::string, std::string>& accumulated);

    /**
     * Apply the destination's correction controlled by coherent X and Z flags.
     * CNOT from X to target, discard X, CZ from Z to target, discard Z.
     * The target receives the destination's X then Z gate noise.
     * @param destination Node whose corrections are simulated.
     * @param bellFlags Z and X flags to consume, in that order.
     * @param target Qubit to correct and keep.
     */
    static void PauliCorrect(Ptr<QuantumNode> destination,
                             const std::pair<std::string, std::string>& bellFlags,
                             const std::string& target);

    /**
     * Keep prior success only in branches where the two parity flags agree.
     * CNOT from Alice to Bob, discard Alice, then X on Bob gives agreement.
     * Toffoli from agreement and prior success to a fresh zero, discard agreement,
     * SWAP the new and prior success, then discard the extra qubit. No gate noise.
     * @param phy Joint physical state.
     * @param alice Alice's parity flag to consume.
     * @param bob Bob's parity flag to consume.
     * @param success Running success flag to update.
     */
    static void AccumulateSuccess(Ptr<QuantumPhyEntity> phy,
                                  const std::string& alice,
                                  const std::string& bob,
                                  const std::string& success);
};

} // namespace ns3

#endif /* QUANTUM_EXACT_ROUTINES_H */
