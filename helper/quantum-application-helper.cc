/*
 * Copyright (c) 2024 The qns-3 authors
 *
 * SPDX-License-Identifier: GPL-2.0-only
 */

#include "quantum-application-helper.h"

#include "ns3/abort.h"
#include "ns3/address.h"
#include "ns3/log.h"
#include "ns3/node.h"
#include "ns3/quantum-node.h"
#include "ns3/quantum-phy-entity.h"
#include "ns3/string.h"

namespace ns3
{

NS_LOG_COMPONENT_DEFINE("QuantumApplicationHelper");

QuantumApplicationHelper::QuantumApplicationHelper(TypeId typeId, Ptr<QuantumPhyEntity> qphyent)
    : ApplicationHelper(typeId),
      m_phy(qphyent)
{
}

ApplicationContainer
QuantumApplicationHelper::Install(Ptr<QuantumNode> node)
{
    return Install(node->GetNode());
}

ApplicationContainer
QuantumApplicationHelper::Install()
{
    NS_ABORT_MSG_IF(m_home.empty(), "This helper is not bound to a node; pass one to Install()");
    return Install(m_phy->GetQuantumNode(m_home));
}

void
QuantumApplicationHelper::SetHome(const std::string& owner)
{
    m_home = owner;
}

void
QuantumApplicationHelper::SetPeer(const std::string& owner)
{
    m_peerOwner = owner;
    m_peerService.clear();
}

void
QuantumApplicationHelper::SetPeer(const std::string& owner, const std::string& service)
{
    m_peerOwner = owner;
    m_peerService = service;
}

std::string
QuantumApplicationHelper::MakeServiceName(const std::string& protocol,
                                          const std::string& srcOwner,
                                          const std::string& dstOwner)
{
    return protocol + ":" + srcOwner + "->" + dstOwner;
}

void
QuantumApplicationHelper::SetService(const std::string& service)
{
    m_service = service;
}

Ptr<Application>
QuantumApplicationHelper::DoInstall(Ptr<Node> node)
{
    NS_LOG_FUNCTION(this << node);
    NS_ABORT_MSG_IF(!node, "Node does not exist");
    // Resolve names on this instance. The factory may be reused on another node.
    auto app = m_factory.Create<Application>();
    if (!m_peerOwner.empty())
    {
        StringValue peer;
        app->GetAttribute("PeerOwner", peer);
        NS_ABORT_MSG_IF(!peer.Get().empty() && peer.Get() != m_peerOwner,
                        "PeerOwner " << peer.Get() << " conflicts with the helper's peer "
                                     << m_peerOwner
                                     << "; construct the helper for the intended peer");
        if (peer.Get().empty())
        {
            app->SetAttribute("PeerOwner", StringValue(m_peerOwner));
        }
    }
    if (!m_service.empty())
    {
        AddressValue local;
        app->GetAttribute("Local", local);
        if (local.Get().IsInvalid())
        {
            Ptr<QuantumNode> home = node->GetObject<QuantumNode>();
            NS_ABORT_MSG_UNLESS(home,
                                "A quantum application must be installed on a quantum node; "
                                "see QuantumNetStackHelper");
            app->SetAttribute("Local", AddressValue(home->GetServiceAddress(m_service)));
        }
    }
    if (!m_peerService.empty())
    {
        AddressValue remote;
        app->GetAttribute("Remote", remote);
        if (remote.Get().IsInvalid())
        {
            Ptr<QuantumNode> peer = m_phy->GetQuantumNode(m_peerOwner);
            app->SetAttribute("Remote", AddressValue(peer->GetServiceAddress(m_peerService)));
        }
    }
    node->AddApplication(app);
    return app;
}

} // namespace ns3
