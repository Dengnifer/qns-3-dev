/*
 * Copyright (c) 2026 The qns-3 authors
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#ifndef QUANTUM_ERROR_CORRECTING_CODE_H
#define QUANTUM_ERROR_CORRECTING_CODE_H

#include "ns3/object.h"

#include <string>
#include <vector>

namespace ns3
{

class QuantumNode;

/**
 * @ingroup quantum
 * A node's unitary encoder and its inverse. Each code defines its block size
 * and wire order. The caller prepares the data and zero ancillas and keeps
 * the whole block. Both sampled and exact protocols can use the same gates.
 */
class QuantumErrorCorrectingCode : public Object
{
  public:
    /**
     * Get the type ID.
     * @return The object TypeId.
     */
    static TypeId GetTypeId();

  private:
    /// Only the node dispatches to a code, after checking the caller.
    friend class QuantumNode;

    /**
     * Encode one logical qubit using physical gates of the node.
     * @param node Node that owns all qubits in the block.
     * @param block Ordered names of the data qubit and its zero ancillas.
     */
    virtual void Encode(const QuantumNode& node, const std::vector<std::string>& block) const = 0;

    /**
     * Apply the inverse encoder to the same ordered block using the node's gates.
     * All wires remain in memory. This routine performs no syndrome recovery.
     * @param node Node that owns all qubits in the block.
     * @param block Ordered names used for Encode().
     */
    virtual void Decode(const QuantumNode& node, const std::vector<std::string>& block) const = 0;
};

} // namespace ns3

#endif /* QUANTUM_ERROR_CORRECTING_CODE_H */
