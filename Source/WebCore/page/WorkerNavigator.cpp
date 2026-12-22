/*
 * Copyright (C) 2008-2025 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 */

#include "config.h"
#include "WorkerNavigator.h"

#include "Chrome.h"
#include "ContextDestructionObserverInlines.h"
#include "GPU.h"
#include "JSDOMPromiseDeferred.h"
#include "NavigatorUAData.h"
#include "Page.h"
#include "PushEvent.h"
#include "ServiceWorkerGlobalScope.h"
#include "UserAgentStringData.h"
#include "UserAgentStringParser.h"
#include "WorkerBadgeProxy.h"
#include "WorkerGlobalScope.h"
#include "WorkerThread.h"
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(WorkerNavigator);

WorkerNavigator::WorkerNavigator(ScriptExecutionContext& context, const String& userAgent, const String& platform, bool isOnline)
    : NavigatorBase(&context)
    , m_userAgent(userAgent)
    , m_platform(platform)
    , m_isOnline(isOnline)
{
}

WorkerNavigator::~WorkerNavigator() = default;

const String& WorkerNavigator::userAgent() const
{
    return m_userAgent;
}

String WorkerNavigator::platform() const
{
    if (!m_platform.isEmpty())
        return m_platform;
    return NavigatorBase::platform();
}

bool WorkerNavigator::onLine() const
{
    return m_isOnline;
}

#if ENABLE(WEBGPU)

#if HAVE(WEBGPU_IMPLEMENTATION)
// Used both for the first backing of navigator.gpu and for each one that replaces a lost backing.
static RefPtr<WebGPUIntegration> createGPUForWebGPU(WorkerGlobalScope& context)
{
    auto* graphicsClient = context.graphicsClient();
    if (!graphicsClient)
        return nullptr;
    return graphicsClient->createGPUForWebGPU(context.clientOrigin());
}
#endif

GPU* WorkerNavigator::gpu()
{
#if HAVE(WEBGPU_IMPLEMENTATION)
    if (!m_gpuForWebGPU) {
        Ref context = downcast<WorkerGlobalScope>(*this->scriptExecutionContext());
        RefPtr gpu = createGPUForWebGPU(context);
        if (!gpu)
            return nullptr;

        lazyInitialize(m_gpuForWebGPU, GPU::create(*gpu, [weakContext = WeakPtr<ScriptExecutionContext> { context.get() }] -> RefPtr<WebGPUIntegration> {
            RefPtr context = downcast<WorkerGlobalScope>(weakContext);
            if (!context)
                return nullptr;
            return createGPUForWebGPU(*context);
        }));
    }

    return m_gpuForWebGPU.get();
#else
    return nullptr;
#endif
}

#endif // ENABLE(WEBGPU)

void WorkerNavigator::setAppBadge(ScriptExecutionContext&, std::optional<unsigned long long> badge, Ref<DeferredPromise>&& promiseMoveIn)
{
    const Ref promise = WTF::move(promiseMoveIn);
#if ENABLE(DECLARATIVE_WEB_PUSH)
    if (auto* context = dynamicDowncast<ServiceWorkerGlobalScope>(scriptExecutionContext())) {
        if (auto* declarativePushEvent = context->declarativePushEvent()) {
            declarativePushEvent->setUpdatedAppBadge(WTF::move(badge));
            return;
        }
    }
#endif // ENABLE(DECLARATIVE_WEB_PUSH)

    RefPtr scope = downcast<WorkerGlobalScope>(scriptExecutionContext());
    if (!scope) {
        promise->reject(ExceptionCode::InvalidStateError);
        return;
    }

    if (CheckedPtr workerBadgeProxy = scope->thread()->workerBadgeProxy())
        workerBadgeProxy->setAppBadge(badge);
    promise->resolve();
}

void WorkerNavigator::clearAppBadge(ScriptExecutionContext& context, Ref<DeferredPromise>&& promise)
{
    setAppBadge(context, 0, WTF::move(promise));
}

NavigatorUAData& WorkerNavigator::userAgentData() const
{
    Ref parser = UserAgentStringParser::create(m_userAgent);
    std::optional userAgentStringData = parser->parse();
    if (userAgentStringData) {
        m_navigatorUAData = NavigatorUAData::create(WTF::move(*userAgentStringData));
        return *m_navigatorUAData;
    }

    m_navigatorUAData = NavigatorUAData::create();
    return *m_navigatorUAData;
};

} // namespace WebCore
