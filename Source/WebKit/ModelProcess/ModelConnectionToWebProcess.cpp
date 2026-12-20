/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "ModelConnectionToWebProcess.h"

#if ENABLE(MODEL_PROCESS)

#include "LayerHostingContext.h"
#include "Logging.h"
#include "MessageSenderInlines.h"
#include "ModelConnectionToWebProcessMessages.h"
#include "ModelProcess.h"
#include "ModelProcessConnectionInfo.h"
#include "ModelProcessConnectionMessages.h"
#include "ModelProcessConnectionParameters.h"
#include "ModelProcessMessages.h"
#include "ModelProcessModelPlayerManagerProxy.h"
#include "ModelProcessModelPlayerManagerProxyMessages.h"
#include "ModelProcessModelPlayerProxy.h"
#include "ModelProcessModelPlayerProxyMessages.h"
#include "ModelProcessProxyMessages.h"
#include "WebErrors.h"
#include "WebProcessMessages.h"
#include <WebCore/LogInitialization.h>

#if ENABLE(IPC_TESTING_API)
#include "IPCTesterMessages.h"
#endif

#define MESSAGE_CHECK(assertion) MESSAGE_CHECK_BASE(assertion, connection())

namespace WebKit {
using namespace WebCore;

#if ENABLE(GPU_PROCESS)
class ModelConnectionToWebProcess::GPUProcessConnectionClient final : public ThreadSafeRefCounted<GPUProcessConnectionClient, WTF::DestructionThread::Main>, public IPC::Connection::Client {
    WTF_MAKE_NONCOPYABLE(GPUProcessConnectionClient);
    WTF_MAKE_TZONE_ALLOCATED_INLINE(GPUProcessConnectionClient);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(GPUProcessConnectionClient);
public:
    static Ref<GPUProcessConnectionClient> create(ModelConnectionToWebProcess& webProcessConnection, IPC::Connection::Identifier&& connectionIdentifier)
    {
        return adoptRef(*new GPUProcessConnectionClient(webProcessConnection, WTF::move(connectionIdentifier)));
    }

    ~GPUProcessConnectionClient()
    {
        m_connection->invalidate();
    }

    void ref() const final { ThreadSafeRefCounted::ref(); }
    void deref() const final { ThreadSafeRefCounted::deref(); }

    IPC::Connection& connection() { return m_connection.get(); }

private:
    GPUProcessConnectionClient(ModelConnectionToWebProcess& webProcessConnection, IPC::Connection::Identifier&& connectionIdentifier)
        : m_connection(IPC::Connection::createServerConnection(WTF::move(connectionIdentifier)))
        , m_webProcessConnection(webProcessConnection)
    {
        m_connection->open(*this);
    }

    void didClose(IPC::Connection&) final
    {
        Ref protectedThis { *this };
        if (RefPtr webProcessConnection = m_webProcessConnection)
            webProcessConnection->gpuProcessConnectionClosed(*this);
    }

    void didReceiveInvalidMessage(IPC::Connection&, IPC::MessageName, const Vector<uint32_t>&) final { }
    void didReceiveMessage(IPC::Connection&, IPC::Decoder&) final { ASSERT_NOT_REACHED(); }

    const Ref<IPC::Connection> m_connection;
    WeakPtr<ModelConnectionToWebProcess> m_webProcessConnection;
};
#endif

Ref<ModelConnectionToWebProcess> ModelConnectionToWebProcess::create(
    ModelProcess& modelProcess,
    WebCore::ProcessIdentifier webProcessIdentifier,
    PAL::SessionID sessionID,
    IPC::Connection::Handle&& connectionHandle,
    ModelProcessConnectionParameters&& parameters,
    const std::optional<String>& attributionTaskID)
{
    return adoptRef(*new ModelConnectionToWebProcess(modelProcess, webProcessIdentifier, sessionID, WTF::move(connectionHandle), WTF::move(parameters), attributionTaskID));
}

ModelConnectionToWebProcess::ModelConnectionToWebProcess(
    ModelProcess& modelProcess,
    WebCore::ProcessIdentifier webProcessIdentifier,
    PAL::SessionID sessionID,
    IPC::Connection::Handle&& connectionHandle,
    ModelProcessConnectionParameters&& parameters,
    const std::optional<String>& attributionTaskID)
    : m_modelProcessModelPlayerManagerProxy(ModelProcessModelPlayerManagerProxy::create(*this))
    , m_connection(IPC::Connection::createClientConnection(IPC::Connection::Identifier { WTF::move(connectionHandle) }))
    , m_modelProcess(modelProcess)
    , m_webProcessIdentifier(webProcessIdentifier)
    , m_webProcessIdentity(WTF::move(parameters.webProcessIdentity))
    , m_sessionID(sessionID)
#if HAVE(AUDIT_TOKEN)
    , m_presentingApplicationAuditToken(parameters.presentingApplicationAuditToken ? std::optional(parameters.presentingApplicationAuditToken->auditToken()) : std::nullopt)
#endif
#if ENABLE(IPC_TESTING_API)
    , m_ipcTester(IPCTester::create())
#endif
    , m_attributionTaskID(attributionTaskID)
    , m_sharedPreferencesForWebProcess(WTF::move(parameters.sharedPreferencesForWebProcess))
{
    RELEASE_ASSERT(RunLoop::isMain());

    // Use this flag to force synchronous messages to be treated as asynchronous messages in the WebProcess.
    // Otherwise, the WebProcess would process incoming synchronous IPC while waiting for a synchronous IPC
    // reply from the model process, which would be unsafe.
    m_connection->setOnlySendMessagesAsDispatchWhenWaitingForSyncReplyWhenProcessingSuchAMessage(true);
    m_connection->open(*this);

    WebKit::ModelProcessConnectionInfo info {
#if HAVE(AUDIT_TOKEN)
        modelProcess.parentProcessConnection()->getAuditToken(),
#endif
    };
    m_connection->send(Messages::ModelProcessConnection::DidInitialize(info), 0);
    ++gObjectCountForTesting;
}

ModelConnectionToWebProcess::~ModelConnectionToWebProcess()
{
    RELEASE_ASSERT(RunLoop::isMain());

    m_connection->invalidate();

    --gObjectCountForTesting;
}

uint64_t ModelConnectionToWebProcess::gObjectCountForTesting = 0;

void ModelConnectionToWebProcess::didClose(IPC::Connection& connection)
{
    modelProcess().connectionToWebProcessClosed(connection);
    modelProcess().removeModelConnectionToWebProcess(*this); // May destroy |this|.
}

#if ENABLE(GPU_PROCESS)
IPC::Connection* ModelConnectionToWebProcess::ensureGPUProcessConnection()
{
    RELEASE_ASSERT(RunLoop::isMain());
    if (!m_gpuProcessConnection) {
        auto connectionIdentifiers = IPC::Connection::createConnectionIdentifierPair();
        if (!connectionIdentifiers)
            return nullptr;

        RefPtr parentConnection = m_modelProcess->parentProcessConnection();
        if (!parentConnection)
            return nullptr;

        parentConnection->send(Messages::ModelProcessProxy::CreateGPUProcessConnectionForWebProcess(m_webProcessIdentifier, WTF::move(connectionIdentifiers->client)), 0, IPC::SendOption::DispatchMessageEvenWhenWaitingForSyncReply);

        Ref connection = GPUProcessConnectionClient::create(*this, WTF::move(connectionIdentifiers->server));
#if ENABLE(IPC_TESTING_API)
        if (m_connection->ignoreInvalidMessageForTesting())
            connection->connection().setIgnoreInvalidMessageForTesting();
#endif
        m_gpuProcessConnection = WTF::move(connection);
    }
    return &m_gpuProcessConnection->connection();
}

void ModelConnectionToWebProcess::gpuProcessConnectionClosed(GPUProcessConnectionClient& connection)
{
    RELEASE_ASSERT(RunLoop::isMain());
    if (m_gpuProcessConnection.get() == &connection)
        m_gpuProcessConnection = nullptr;
}
#endif

#if HAVE(VISIBILITY_PROPAGATION_VIEW)
void ModelConnectionToWebProcess::createVisibilityPropagationContextForPage(WebPageProxyIdentifier pageProxyID, WebCore::PageIdentifier pageID, bool canShowWhileLocked)
{
    auto contextForVisibilityPropagation = LayerHostingContext::create({ canShowWhileLocked });
    RELEASE_LOG(Process, "ModelConnectionToWebProcess::createVisibilityPropagationContextForPage: pageProxyID=%" PRIu64 ", webPageID=%" PRIu64 ", contextID=%u", pageProxyID.toUInt64(), pageID.toUInt64(), contextForVisibilityPropagation->contextID());
    modelProcess().send(Messages::ModelProcessProxy::DidCreateContextForVisibilityPropagation(pageProxyID, pageID, contextForVisibilityPropagation->contextID()));
    m_visibilityPropagationContexts.add(std::make_pair(pageProxyID, pageID), WTF::move(contextForVisibilityPropagation));
}

void ModelConnectionToWebProcess::destroyVisibilityPropagationContextForPage(WebPageProxyIdentifier pageProxyID, WebCore::PageIdentifier pageID)
{
    RELEASE_LOG(Process, "ModelConnectionToWebProcess::destroyVisibilityPropagationContextForPage: pageProxyID=%" PRIu64 ", webPageID=%" PRIu64, pageProxyID.toUInt64(), pageID.toUInt64());

    auto key = std::make_pair(pageProxyID, pageID);
    ASSERT(m_visibilityPropagationContexts.contains(key));
    m_visibilityPropagationContexts.remove(key);
}
#endif

void ModelConnectionToWebProcess::configureLoggingChannel(const String& channelName, WTFLogChannelState state, WTFLogLevel level)
{
#if !RELEASE_LOG_DISABLED
    if  (auto* channel = WebCore::getLogChannel(channelName)) {
        channel->state = state;
        channel->level = level;
    }

    auto* channel = getLogChannel(channelName);
    if  (!channel)
        return;

    channel->state = state;
    channel->level = level;
#else
    UNUSED_PARAM(channelName);
    UNUSED_PARAM(state);
    UNUSED_PARAM(level);
#endif
}

void ModelConnectionToWebProcess::didUnloadModelPlayer(WebCore::ModelPlayerIdentifier modelPlayerIdentifier)
{
    m_connection->send(Messages::ModelProcessConnection::DidUnloadModelPlayer(modelPlayerIdentifier), 0);
}

bool ModelConnectionToWebProcess::allowsExitUnderMemoryPressure() const
{
    return !m_modelProcessModelPlayerManagerProxy->hasModelPlayers();
}

Logger& ModelConnectionToWebProcess::logger()
{
    if (!m_logger) {
        lazyInitialize(m_logger, Logger::create(this));
        m_logger->setEnabled(this, isAlwaysOnLoggingAllowed());
    }

    return *m_logger;
}

void ModelConnectionToWebProcess::didReceiveInvalidMessage(IPC::Connection&, IPC::MessageName messageName, const Vector<uint32_t>&)
{
    RELEASE_LOG_FAULT_WITH_PAYLOAD(IPC, "Received an invalid message %s (%u) from WebContent process %" PRIu64 ", requesting for it to be terminated.", description(messageName), static_cast<unsigned>(messageName), m_webProcessIdentifier.toUInt64());
    m_modelProcess->parentProcessConnection()->send(Messages::ModelProcessProxy::TerminateWebProcess(m_webProcessIdentifier, messageName), 0);
}

void ModelConnectionToWebProcess::lowMemoryHandler(Critical critical, Synchronous synchronous)
{
}

bool ModelConnectionToWebProcess::dispatchMessage(IPC::Connection& connection, IPC::Decoder& decoder)
{
    if (decoder.messageReceiverName() == Messages::ModelProcessModelPlayerManagerProxy::messageReceiverName()) {
        modelProcessModelPlayerManagerProxy().didReceiveMessageFromWebProcess(connection, decoder);
        return true;
    }
    if (decoder.messageReceiverName() == Messages::ModelProcessModelPlayerProxy::messageReceiverName()) {
        modelProcessModelPlayerManagerProxy().didReceivePlayerMessage(connection, decoder);
        return true;
    }

#if ENABLE(IPC_TESTING_API)
    if (decoder.messageReceiverName() == Messages::IPCTester::messageReceiverName()) {
        m_ipcTester->didReceiveMessage(connection, decoder);
        return true;
    }
#endif

    return messageReceiverMap().dispatchMessage(connection, decoder);
}

bool ModelConnectionToWebProcess::dispatchSyncMessage(IPC::Connection& connection, IPC::Decoder& decoder, UniqueRef<IPC::Encoder>& replyEncoder)
{
#if ENABLE(IPC_TESTING_API)
    if (decoder.messageReceiverName() == Messages::IPCTester::messageReceiverName()) {
        m_ipcTester->didReceiveSyncMessage(connection, decoder, replyEncoder);
        return true;
    }
#endif
    return messageReceiverMap().dispatchSyncMessage(connection, decoder, replyEncoder);
}

bool ModelConnectionToWebProcess::isAlwaysOnLoggingAllowed() const
{
    return m_sessionID.isAlwaysOnLoggingAllowed() || m_sharedPreferencesForWebProcess.allowPrivacySensitiveOperationsInNonPersistentDataStores;
}

std::optional<int> ModelConnectionToWebProcess::debugEntityMemoryLimit() const
{
    return m_modelProcess->debugEntityMemoryLimit();
}

std::optional<int> ModelConnectionToWebProcess::debugImmersiveEntityMemoryLimit() const
{
    return m_modelProcess->debugImmersiveEntityMemoryLimit();
}

} // namespace WebKit

#undef MESSAGE_CHECK

#endif // ENABLE(MODEL_PROCESS)
