/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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
#include "WebURLSchemeHandler.h"

#include "URLSchemeTaskParameters.h"
#include "WebPageProxy.h"
#include "WebProcessProxy.h"
#include "WebURLSchemeTask.h"
#include <wtf/Borrow.h>

namespace WebKit {
using namespace WebCore;

WebURLSchemeHandler::WebURLSchemeHandler() = default;

WebURLSchemeHandler::~WebURLSchemeHandler()
{
    ASSERT(m_tasks.isEmpty());
}

void WebURLSchemeHandler::startTask(WebPageProxy& page, WebProcessProxy& process, PageIdentifier webPageID, URLSchemeTaskParameters&& parameters, SyncLoadCompletionHandler&& completionHandler)
{
    ScopedResourceLoaderIdentifier taskIdentifier { parameters.taskIdentifier, process.coreProcessIdentifier() };
    Ref task = WebURLSchemeTask::create(*this, page, process, webPageID, WTF::move(parameters), WTF::move(completionHandler));
    bool isNewTask = m_tasks.add({ taskIdentifier, page.identifier() }, task.copyRef()).isNewEntry;
    ASSERT_UNUSED(isNewTask, isNewTask);

    auto pageEntry = m_tasksByPageIdentifier.add(page.identifier(), HashSet<WebCore::ScopedResourceLoaderIdentifier>());
    ASSERT(!pageEntry.iterator->value.contains(taskIdentifier));
    pageEntry.iterator->value.add(taskIdentifier);

    platformStartTask(page, task);
}

void WebURLSchemeHandler::stopAllTasksForPage(WebPageProxy& page, WebProcessProxy* process, std::optional<PageIdentifier> webPageID)
{
    Vector<WebCore::ScopedResourceLoaderIdentifier> taskIdentifiersToStop;
    {
        auto pageIdentifier = page.identifier();
        Borrow tasksByPageIdentifier { m_tasksByPageIdentifier };
        auto iterator = tasksByPageIdentifier->find(pageIdentifier);
        if (iterator == tasksByPageIdentifier->end())
            return;

        auto& tasksByPage = iterator->value;
        taskIdentifiersToStop = WTF::compactMap(tasksByPage, [&](auto& taskIdentifier) -> std::optional<WebCore::ScopedResourceLoaderIdentifier> {
            if (process && taskIdentifier.processIdentifier() != process->coreProcessIdentifier())
                return std::nullopt;
            if (webPageID) {
                RefPtr task = m_tasks.get({ taskIdentifier, pageIdentifier });
                if (!task || task->webPageID() != webPageID)
                    return std::nullopt;
            }
            return taskIdentifier;
        });
    }

    for (auto& taskIdentifier : borrow(taskIdentifiersToStop))
        stopTask(page, taskIdentifier);
}

void WebURLSchemeHandler::stopTask(WebPageProxy& page, WebCore::ScopedResourceLoaderIdentifier taskIdentifier)
{
    auto key = std::make_pair(taskIdentifier, page.identifier());
    RefPtr task = m_tasks.take(key);
    if (!task)
        return;

    task->stop();
    platformStopTask(page, *task);

    removeTaskFromPageMap(page.identifier(), taskIdentifier);
}

void WebURLSchemeHandler::taskCompleted(WebPageProxyIdentifier pageID, WebURLSchemeTask& task)
{
    ScopedResourceLoaderIdentifier taskIdentifier { task.resourceLoaderID(), task.process().coreProcessIdentifier() };
    auto takenTask = m_tasks.take({ taskIdentifier, pageID });
    ASSERT_UNUSED(takenTask, takenTask == &task);
    removeTaskFromPageMap(*task.pageProxyID(), taskIdentifier);

    platformTaskCompleted(task);
}

void WebURLSchemeHandler::removeTaskFromPageMap(WebPageProxyIdentifier pageID, WebCore::ScopedResourceLoaderIdentifier taskID)
{
    auto iterator = m_tasksByPageIdentifier.find(pageID);
    RELEASE_ASSERT(iterator != m_tasksByPageIdentifier.end());
    ASSERT(iterator->value.contains(taskID));
    iterator->value.remove(taskID);
    if (iterator->value.isEmpty())
        m_tasksByPageIdentifier.remove(iterator);
}

} // namespace WebKit
