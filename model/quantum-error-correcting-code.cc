/*
 * Copyright (c) 2026 The qns-3 authors
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "quantum-error-correcting-code.h"

namespace ns3
{

NS_OBJECT_ENSURE_REGISTERED(QuantumErrorCorrectingCode);

TypeId
QuantumErrorCorrectingCode::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::QuantumErrorCorrectingCode").SetParent<Object>().SetGroupName("Quantum");
    return tid;
}

} // namespace ns3
