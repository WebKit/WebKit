/*
 * Copyright (C) 2024-2026 Igalia S.L. All rights reserved.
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
#include "WebExtensionUtilitiesWebProcess.h"

#if ENABLE(WK_WEB_EXTENSIONS)

#include "WebFrame.h"
#include <WebCore/Document.h>
#include <WebCore/LocalFrameInlines.h>
#include <WebCore/RemoteFrame.h>

namespace WebKit {

Markable<WTF::UUID> toDocumentIdentifier(WebFrame& frame)
{
    // A frame in another process has no Document here, so the UI process syncs its identifier.
    if (auto* remoteFrame = frame.coreRemoteFrame())
        return remoteFrame->frameTreeSyncData().frameDocumentIdentifier;

    auto* coreFrame = frame.coreLocalFrame();
    auto* document = coreFrame ? coreFrame->document() : nullptr;
    if (!document)
        return { };
    return document->identifier().object();
}

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
