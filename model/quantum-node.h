/*
 * Copyright (c) 2024 The qns-3 authors
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#ifndef QUANTUM_NODE_H
#define QUANTUM_NODE_H

#include "quantum-basis.h"

#include "ns3/address.h"
#include "ns3/nstime.h"
#include "ns3/object.h"
#include "ns3/ptr.h"

#include <map>
#include <string>
#include <vector>

namespace ns3
{

class Node;
class QuantumErrorCorrectingCode;
class QuantumErrorModel;
class QuantumMemory;
class QuantumNetDevice;
class QuantumPhyEntity;

/// Gate noise used for the two gates of a local Bell rotation.
enum class BellRotation
{
    NODE_GATE_NOISE, //!< Apply the node's noise for each gate
    NO_GATE_NOISE    //!< Omit gate noise during the rotation
};

/// The two classical bits of a Bell measurement, in message order.
struct BellOutcome
{
    bool z{false}; //!< Outcome on the first qubit, selecting the Z correction
    bool x{false}; //!< Outcome on the second qubit, selecting the X correction
};

/**
 * @ingroup quantum
 * The quantum side of a node: its owner name and its quantum memory.
 *
 * A QuantumNode is aggregated to an ordinary ns3::Node by
 * QuantumPhyEntity::AddNode(), usually through QuantumNetStackHelper. Any node
 * can therefore take part in a quantum network, however it was created, and is
 * reached from its node with GetObject<QuantumNode>().
 */
class QuantumNode : public Object
{
  public:
    /**
     * Get the type ID.
     * @return The object TypeId.
     */
    static TypeId GetTypeId();

    /**
     * Constructor; QuantumPhyEntity::AddNode() calls it.
     *
     * @param qphyent The quantum physical entity the node belongs to.
     * @param owner Unique owner name of the node.
     */
    QuantumNode(Ptr<QuantumPhyEntity> qphyent, const std::string& owner);

    /**
     * Get the owner name.
     *
     * @return The owner name of the node.
     */
    std::string GetOwner() const;

    /**
     * Get the node this object is aggregated to.
     *
     * @return The node.
     */
    Ptr<Node> GetNode() const;

    /**
     * Get the quantum physical entity.
     *
     * @return The quantum physical entity the node belongs to.
     */
    Ptr<QuantumPhyEntity> GetQuantumPhyEntity() const;

    /**
     * Get the quantum memory, to read which qubits the node holds.
     * QuantumPhyEntity alone changes it.
     *
     * @return The memory holding the qubits the node owns.
     */
    Ptr<const QuantumMemory> GetQuantumMemory() const;

    /**
     * Set the address at which the applications of other nodes reach this node.
     *
     * By default the node uses its first IPv4 address, or else its first
     * global IPv6 address.
     *
     * @param address An IPv4 or IPv6 address of the node.
     */
    void SetAddress(const Address& address);

    /**
     * Check whether the node can exchange classical messages.
     *
     * @return True if an address was set or the node has an IP address.
     */
    bool HasAddress() const;

    /**
     * Get the address at which the applications of other nodes reach this node.
     *
     * @return An IPv4 or IPv6 address of the node.
     */
    Address GetAddress() const;

    /**
     * Get the UDP port on which the node offers a service.
     *
     * The first request for a service reserves a port; later requests return
     * the same port. The helper of a receiving application and the helpers of
     * the applications that send to it can therefore run in any order. This is
     * used while a simulation is set up, not while it runs.
     *
     * @param service Name of the service: any string that the two ends of a
     *                protocol agree on.
     * @return The UDP port of the service.
     */
    uint16_t GetServicePort(const std::string& service);

    /**
     * Get the socket address on which the node offers a service.
     *
     * @param service Name of the service; see GetServicePort().
     * @return The address of the node combined with the UDP port of the service.
     */
    Address GetServiceAddress(const std::string& service);

    /**
     * Check whether the node owns a qubit.
     *
     * @param qubit Name of the qubit.
     * @return True if the node owns the qubit.
     */
    bool HasQubit(const std::string& qubit) const;

    /**
     * Prepare a new local qubit without applying a gate. The running protocol holds it.
     * @param qubit Unique name of the new qubit.
     * @param state Pure state vector of the qubit.
     */
    void PrepareQubit(const std::string& qubit, const QuantumTensorData& state);

    /**
     * Trace out local qubits without applying gates or drawing measurement outcomes.
     * @param qubits Distinct qubits of this node, held by no other protocol.
     */
    void Discard(const std::vector<std::string>& qubits);

    /**
     * Rotate two local qubits from the Bell basis to coherent Z and X flags.
     * Apply CNOT from first to second, then H on first. Both stay in memory.
     * @param first The Z flag.
     * @param second The X flag.
     * @param rotation Gate noise for the rotation. Memory noise always applies.
     */
    void BellRotate(const std::string& first,
                    const std::string& second,
                    BellRotation rotation = BellRotation::NODE_GATE_NOISE);

    /**
     * Read the two local Bell flags, leaving both measured qubits in memory.
     * BellRotate() applies CNOT from first to second and H on first, then the
     * node measures first for Z and second for X.
     * @param first The first qubit.
     * @param second The second qubit.
     * @param rotation Gate noise for the rotation. Memory noise always applies.
     * @return The Z and X outcomes.
     */
    BellOutcome BellMeasure(const std::string& first,
                            const std::string& second,
                            BellRotation rotation = BellRotation::NODE_GATE_NOISE);

    /**
     * Correct a local qubit according to a Bell measurement.
     * Apply X or I, then Z or I, each with its own gate noise. Keep the target.
     * @param target Qubit to correct.
     * @param outcome The two bits selecting the corrections.
     */
    void PauliCorrect(const std::string& target, BellOutcome outcome);

    /**
     * Record this node's distillation parity coherently in the second qubit.
     * Apply CNOT from goal to second with node gate noise. Keep both qubits.
     * @param goal Qubit of the pair to keep.
     * @param second Qubit that becomes the flag.
     */
    void DistillToFlag(const std::string& goal, const std::string& second);

    /**
     * Read this node's parity for a sampled distillation round.
     * Apply CNOT from goal to second with node gate noise, then measure second.
     * Both qubits stay in memory.
     * @param goal Qubit of the pair to keep.
     * @param second Qubit to measure.
     * @return The measured parity.
     */
    bool DistillStep(const std::string& goal, const std::string& second);

    /**
     * Encode a local data qubit with the code selected by CodeType.
     * All qubits stay on this node. See SteaneCode for the gates and their noise.
     * @param block Data first, then its zero ancillas in the order of the code.
     */
    void Encode(const std::vector<std::string>& block);

    /**
     * Apply the inverse encoder to a local block, keeping all its qubits.
     * See SteaneCode for the reverse gate order and noise. No errors are corrected.
     * @param block The same ordered wires passed to Encode().
     */
    void Decode(const std::vector<std::string>& block);

    /**
     * Get the memory noise of the node.
     *
     * @return The error model of the qubits in the memory of this node, or
     *         null if the node uses the default of QuantumPhyEntity.
     */
    Ptr<QuantumErrorModel> GetMemoryErrorModel() const;

    /**
     * Get the noise of a gate applied by the node.
     *
     * @param gate Name of the gate.
     * @return The error model set for this gate, else the one set for all
     *         gates of the node, else null: the default of QuantumPhyEntity.
     */
    Ptr<QuantumErrorModel> GetGateErrorModel(const std::string& gate) const;

    /**
     * Set the noise of one gate applied by the node.
     *
     * @param gate Name of the gate.
     * @param model The error model.
     */
    void SetGateErrorModel(const std::string& gate, Ptr<QuantumErrorModel> model);

    /**
     * Give the memory of the node a TimeDephasingErrorModel. It applies to
     * the qubits that enter the memory from now on.
     *
     * @param coherenceTime Coherence time of the memory.
     */
    void SetMemoryDephasing(Time coherenceTime);

    /**
     * Give one gate of the node a GateDephasingErrorModel.
     *
     * @param gate Name of the gate.
     * @param coherenceTime Coherence time of the gate.
     */
    void SetGateDephasing(const std::string& gate, Time coherenceTime);

    /**
     * Find the quantum device that leads to another node.
     *
     * @param owner Owner name of the other node.
     * @return The device of this node whose channel ends at that node, or
     *         null if no quantum channel links the two.
     */
    Ptr<QuantumNetDevice> GetDeviceTo(const std::string& owner) const;

  protected:
    void DoDispose() override;

  private:
    /// The entity moves the qubits in and out of the memory of the node.
    friend class QuantumPhyEntity;

    /**
     * Look for the address of the node.
     *
     * @return The address set by the user, else the first IPv4 address, else
     *         the first global IPv6 address, else an invalid address.
     */
    Address FindAddress() const;

    /**
     * Get the selected code, creating it on its first use.
     * @return The implementation of CodeType for this node.
     */
    Ptr<QuantumErrorCorrectingCode> GetCode();

    TypeId m_codeType;                      ///< Configured code for Encode() and Decode()
    Ptr<QuantumErrorCorrectingCode> m_code; ///< Most recently used code

    /// First UDP port handed out by GetServicePort(), the start of the dynamic range.
    static constexpr uint16_t FIRST_PORT{49152};

    Ptr<QuantumPhyEntity> m_phy;                                //!< The quantum physical entity
    std::string m_owner;                                        //!< Owner name
    Ptr<QuantumMemory> m_memory;                                //!< Qubits the node owns
    Address m_address;                                          //!< Address set by the user, if any
    uint16_t m_nextPort{FIRST_PORT};                            //!< Next UDP port to hand out
    std::map<std::string, uint16_t> m_servicePorts;             //!< UDP port of each service
    Ptr<QuantumErrorModel> m_memoryModel;                       //!< Memory noise, if set
    Ptr<QuantumErrorModel> m_gateModel;                         //!< Noise of every gate, if set
    std::map<std::string, Ptr<QuantumErrorModel>> m_gateModels; //!< Noise of single gates
};

} // namespace ns3

#endif /* QUANTUM_NODE_H */
