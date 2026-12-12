/*
 * Copyright (c) 2024 The qns-3 authors
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "quantum-application.h"

#include "distribute-epr-protocol.h"
#include "quantum-node.h"
#include "quantum-phy-entity.h"

#include "ns3/abort.h"
#include "ns3/address.h"
#include "ns3/log.h"
#include "ns3/node.h"
#include "ns3/packet.h"
#include "ns3/simulator.h"
#include "ns3/socket.h"
#include "ns3/string.h"
#include "ns3/udp-socket-factory.h"
#include "ns3/uinteger.h"

#include <algorithm>
#include <utility>

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("QuantumApplication");

NS_OBJECT_ENSURE_REGISTERED(QuantumApplication);

/**
 * Identify the caller of local routines across networks for one step.
 * Only the application's own network uses the actor for qubit holds.
 */
class QuantumApplicationScope
{
  public:
    /**
     * Constructor.
     *
     * @param phy The quantum physical entity.
     * @param actor The application that acts, or null for Free and Finished sinks.
     */
    QuantumApplicationScope(Ptr<QuantumPhyEntity> phy, const QuantumApplication* actor)
        : m_phy(phy),
          m_previousActor(std::exchange(phy->m_actor, actor)),
          m_previousApplication(std::exchange(QuantumPhyEntity::g_activeApplication, actor))
    {
    }

    ~QuantumApplicationScope()
    {
        m_phy->m_actor = m_previousActor;
        QuantumPhyEntity::g_activeApplication = m_previousApplication;
    }

    QuantumApplicationScope(const QuantumApplicationScope&) = delete;
    QuantumApplicationScope& operator=(const QuantumApplicationScope&) = delete;

  private:
    Ptr<QuantumPhyEntity> m_phy;              //!< The quantum physical entity
    const Object* m_previousActor;            ///< Previous actor in this network
    const Application* m_previousApplication; ///< Previous caller on this thread
};

TypeId
QuantumApplication::GetTypeId()
{
    static TypeId tid =
        TypeId("ns3::QuantumApplication")
            .SetParent<Application>()
            .SetGroupName("Quantum")
            .AddAttribute(
                "Local",
                "The address on which the application receives messages, made of "
                "an IP address of its node and a nonzero UDP port. If not set, the "
                "application sends from a port that the node picks, and only "
                "receives replies to its own messages. Set before initialization.",
                AddressValue(),
                MakeAddressAccessor(&QuantumApplication::SetLocal, &QuantumApplication::GetLocal),
                MakeAddressChecker())
            .AddAttribute("Remote",
                          "The IP address and UDP port of the peer. For Bell pairs use the "
                          "same nonzero port as the receiver's Local address.",
                          AddressValue(),
                          MakeAddressAccessor(&QuantumApplication::m_remote),
                          MakeAddressChecker())
            .AddAttribute("PeerOwner",
                          "Owner name of the node that the application works with, "
                          "if the protocol has one.",
                          StringValue(),
                          MakeStringAccessor(&QuantumApplication::m_peerOwner),
                          MakeStringChecker())
            .AddAttribute("PacketSize",
                          "Minimum size of a message in bytes, header included; shorter "
                          "messages are padded with zeros.",
                          UintegerValue(0),
                          MakeUintegerAccessor(&QuantumApplication::m_packetSize),
                          MakeUintegerChecker<uint32_t>())
            .AddTraceSource("Tx",
                            "A message is sent.",
                            MakeTraceSourceAccessor(&QuantumApplication::m_txTrace),
                            "ns3::Packet::TracedCallback")
            .AddTraceSource("Rx",
                            "A message is received.",
                            MakeTraceSourceAccessor(&QuantumApplication::m_rxTrace),
                            "ns3::Packet::TracedCallback")
            .AddTraceSource("Finished",
                            "The protocol of the application has finished.",
                            MakeTraceSourceAccessor(&QuantumApplication::m_finishedTrace),
                            "ns3::QuantumApplication::FinishedTracedCallback");
    return tid;
}

QuantumApplication::QuantumApplication()
{
    NS_LOG_FUNCTION(this);
}

QuantumApplication::~QuantumApplication()
{
    NS_LOG_FUNCTION(this);
}

void
QuantumApplication::DoDispose()
{
    NS_LOG_FUNCTION(this);
    Close();
    Application::DoDispose();
}

void
QuantumApplication::SetLocal(const Address& local)
{
    NS_LOG_FUNCTION(this << local);
    NS_ABORT_MSG_IF(IsInitialized() && local != m_local,
                    "Set Local before initialization so UDP and the Bell pair service "
                    "use the same port");
    m_local = local;
}

Address
QuantumApplication::GetLocal() const
{
    return m_local;
}

void
QuantumApplication::DoInitialize()
{
    NS_LOG_FUNCTION(this);
    NS_ABORT_MSG_UNLESS(GetQuantumNode(),
                        "A quantum application must be installed on a quantum node; "
                        "see QuantumNetStackHelper");
    if (!m_local.IsInvalid())
    {
        // From now on, which is before the application starts, the node
        // gives it the qubits that are sent to its address.
        GetEprProtocol()->Bind(m_local, this);
    }
    Application::DoInitialize();
}

void
QuantumApplication::StartApplication()
{
    NS_LOG_FUNCTION(this);
    m_phy = GetQuantumNode()->GetQuantumPhyEntity();
    // A waiting step may become ready when a qubit enters a memory and when
    // another protocol frees a qubit.
    m_phy->TraceConnectWithoutContext("Store",
                                      MakeCallback(&QuantumApplication::NotifyQubit, this));
    m_phy->TraceConnectWithoutContext("Free", MakeCallback(&QuantumApplication::NotifyQubit, this));

    if (!m_local.IsInvalid())
    {
        OpenSocket();
        NS_ABORT_MSG_IF(m_socket->Bind(m_local) == -1, "Failed to bind to " << m_local);
    }
    const QuantumApplicationScope acting(m_phy, this);
    DoStartApplication();
}

void
QuantumApplication::OpenSocket()
{
    m_socket = Socket::CreateSocket(GetNode(), UdpSocketFactory::GetTypeId());
    m_socket->SetRecvCallback(MakeCallback(&QuantumApplication::HandleRead, this));
}

void
QuantumApplication::StopApplication()
{
    NS_LOG_FUNCTION(this);
    Close();
}

void
QuantumApplication::Close()
{
    for (auto& event : m_events)
    {
        Simulator::Cancel(event);
    }
    m_events.clear();
    m_waiting.clear();
    if (m_socket)
    {
        m_socket->SetRecvCallback(MakeNullCallback<void, Ptr<Socket>>());
        m_socket->Close();
        m_socket = nullptr;
    }
    if (m_phy)
    {
        m_phy->TraceDisconnectWithoutContext("Store",
                                             MakeCallback(&QuantumApplication::NotifyQubit, this));
        m_phy->TraceDisconnectWithoutContext("Free",
                                             MakeCallback(&QuantumApplication::NotifyQubit, this));
        // What this protocol still holds, it has not finished with, and now
        // never will: nothing frees those qubits any more.
        m_phy = nullptr;
    }
}

void
QuantumApplication::Track(const EventId& event)
{
    // Forget the steps that have run: the list holds the pending ones.
    std::erase_if(m_events, [](const EventId& e) { return e.IsExpired(); });
    m_events.push_back(event);
}

void
QuantumApplication::RunStep(Ptr<EventImpl> step)
{
    const QuantumApplicationScope acting(m_phy, this);
    step->Invoke();
}

void
QuantumApplication::Hold(const std::vector<std::string>& qubits)
{
    NS_LOG_FUNCTION(this << qubits.size());
    m_phy->HoldQubits(qubits, this);
}

void
QuantumApplication::WaitFor(const std::string& owner,
                            const std::vector<std::string>& qubits,
                            const Ptr<EventImpl>& step)
{
    m_waiting.push_back({owner, qubits, step});
    ScheduleRunWaiting();
}

void
QuantumApplication::NotifyQubit(const std::string& owner, const std::string& qubit)
{
    NS_LOG_FUNCTION(this << owner << qubit);
    if (!m_waiting.empty())
    {
        ScheduleRunWaiting();
    }
}

void
QuantumApplication::ScheduleRunWaiting()
{
    // The steps run in an event of this node, after the event that stored or
    // freed the qubit has finished. A node that creates a pair and sends one
    // half in the same event holds both qubits only in between, and that
    // must not start a step.
    if (!m_runWaitingScheduled)
    {
        m_runWaitingScheduled = true;
        Simulator::ScheduleWithContext(GetNode()->GetId(),
                                       Time(0),
                                       &QuantumApplication::RunWaiting,
                                       Ptr<QuantumApplication>(this));
    }
}

void
QuantumApplication::RunWaiting()
{
    NS_LOG_FUNCTION(this);
    m_runWaitingScheduled = false;
    // A step can change who owns or holds what and can wait for more qubits,
    // so each condition is tested right before its step runs. A step that
    // gives an older step its qubit stores or frees that qubit, which
    // schedules this function again.
    for (std::size_t i = 0; i < m_waiting.size();)
    {
        const Waiting& waiting = m_waiting[i];
        if (m_phy->IsOwner(waiting.owner, waiting.qubits) && m_phy->IsFree(waiting.qubits, this))
        {
            // The step takes the qubits: from now on this protocol uses them.
            m_phy->HoldQubits(waiting.qubits, this);
            Ptr<EventImpl> step = waiting.step;
            m_waiting.erase(m_waiting.begin() + i);
            RunStep(step);
        }
        else
        {
            ++i;
        }
    }
}

void
QuantumApplication::DoStartApplication()
{
    NS_LOG_FUNCTION(this);
}

void
QuantumApplication::HandleMessage(const QuantumProtocolHeader& message, const Address& from)
{
    NS_LOG_FUNCTION(this << message << from);
}

void
QuantumApplication::HandleRead(Ptr<Socket> socket)
{
    NS_LOG_FUNCTION(this << socket);
    Address from;
    while (Ptr<Packet> packet = socket->RecvFrom(from))
    {
        m_rxTrace(packet);
        QuantumProtocolHeader message;
        packet->RemoveHeader(message);
        NS_LOG_INFO("At " << Simulator::Now().As(Time::S) << " " << GetOwner() << " received ("
                          << message << ")");
        const QuantumApplicationScope acting(m_phy, this);
        HandleMessage(message, from);
    }
}

void
QuantumApplication::DistributeEpr(const std::pair<std::string, std::string>& epr)
{
    NS_LOG_FUNCTION(this << epr.first << epr.second);
    GetEprProtocol()->DistributeEprTo(m_peerOwner, epr, m_remote);
}

void
QuantumApplication::SendMessage(const QuantumProtocolHeader& message)
{
    NS_LOG_FUNCTION(this << message);
    NS_ABORT_MSG_IF(m_remote.IsInvalid(),
                    "The Remote attribute of a quantum application of " << GetOwner()
                                                                        << " is not set");
    SendMessageTo(message, m_remote);
}

void
QuantumApplication::SendMessageTo(const QuantumProtocolHeader& message, const Address& to)
{
    NS_LOG_FUNCTION(this << message << to);
    NS_ABORT_MSG_UNLESS(m_phy,
                        "A quantum application of " << GetOwner() << " sends while not running");
    if (!m_socket)
    {
        // An application that does not receive on an address of its own gets
        // its socket when it first sends, so that a protocol without
        // messages runs on a node without a classical network.
        OpenSocket();
    }
    // The header, padded with zeros up to the minimum size.
    const uint32_t size = message.GetSerializedSize();
    Ptr<Packet> packet = Create<Packet>(m_packetSize > size ? m_packetSize - size : 0);
    packet->AddHeader(message);
    m_txTrace(packet);
    NS_ABORT_MSG_IF(m_socket->SendTo(packet, 0, to) < 0,
                    "A quantum application of "
                        << GetOwner() << " cannot send its message (socket error "
                        << m_socket->GetErrno()
                        << "). Check that the two nodes have addresses of the same kind and a "
                           "route between them");
    NS_LOG_INFO("At " << Simulator::Now().As(Time::S) << " " << GetOwner() << " sent (" << message
                      << ")");
}

void
QuantumApplication::NotifyFinished()
{
    NS_LOG_FUNCTION(this);
    m_finished = true;
    // Both Free and Finished sinks run as the simulation script.
    const QuantumApplicationScope simulation(m_phy, nullptr);
    m_phy->FreeAllQubits(this);
    m_finishedTrace(this);
}

bool
QuantumApplication::IsFinished() const
{
    return m_finished;
}

Ptr<QuantumPhyEntity>
QuantumApplication::GetQuantumPhyEntity() const
{
    return m_phy;
}

Ptr<DistributeEprProtocol>
QuantumApplication::GetEprProtocol() const
{
    Ptr<DistributeEprProtocol> protocol = GetNode()->GetObject<DistributeEprProtocol>();
    NS_ABORT_MSG_UNLESS(protocol,
                        "The node of " << GetOwner() << " has no Bell pair service; "
                                       << "install the quantum stack with QuantumNetStackHelper");
    return protocol;
}

std::string
QuantumApplication::GetPeerOwner() const
{
    return m_peerOwner;
}

Ptr<QuantumNode>
QuantumApplication::GetQuantumNode() const
{
    return GetNode()->GetObject<QuantumNode>();
}

std::string
QuantumApplication::GetOwner() const
{
    return GetQuantumNode()->GetOwner();
}

} // namespace ns3
