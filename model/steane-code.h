/*
 * Copyright (c) 2026 The qns-3 authors
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#ifndef STEANE_CODE_H
#define STEANE_CODE_H

#include "quantum-error-correcting-code.h"

namespace ns3
{

/**
 * @ingroup quantum
 * Encode a logical qubit in the seven-qubit Steane code and invert its encoder.
 * Wire 0 holds the input. Wires 1 through 6 start in |0>. The caller supplies
 * seven distinct qubits at the same node and keeps them after both routines.
 *
 * Encode applies H on 1, 2, 3, then CNOTs in this control-to-target order:
 * 0 to 5,6; 1 to 0,4,5; 2 to 0,4,6; 3 to 4,5,6.
 * Decode applies these self-inverse gates in reverse order. Each gate has
 * the node's normal gate and memory noise. In the ideal case decoding restores
 * the input on wire 0 and returns the other six wires to |0>.
 */
class SteaneCode : public QuantumErrorCorrectingCode
{
  public:
    /**
     * Get the type ID.
     * @return The object TypeId.
     */
    static TypeId GetTypeId();

  private:
    void Encode(const QuantumNode& node, const std::vector<std::string>& block) const override;
    void Decode(const QuantumNode& node, const std::vector<std::string>& block) const override;
};

} // namespace ns3

#endif /* STEANE_CODE_H */
