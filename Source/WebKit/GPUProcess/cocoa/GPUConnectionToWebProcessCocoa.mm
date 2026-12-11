/*
 * Copyright (C) 2021 Apple Inc. All rights reserved.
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

#import "config.h"
#import "GPUConnectionToWebProcess.h"

#if ENABLE(GPU_PROCESS)

#import <WebCore/SecurityOrigin.h>

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
#import "Logging.h"
#import "MediaCapability.h"
#import <BrowserEngineKit/BECapability.h>
#import <wtf/OSObjectPtr.h>
#import <wtf/darwin/XPCExtras.h>
#endif

namespace WebKit {

#if ENABLE(MEDIA_STREAM)
bool GPUConnectionToWebProcess::setCaptureAttributionString()
{
    return gpuProcess().setCaptureAttributionString(m_captureOrigin->data());
}
#endif

#if ENABLE(EXTENSION_MEDIA_CAPABILITIES)
RetainPtr<BEMediaEnvironment> GPUConnectionToWebProcess::mediaPlaybackEnvironment(WebCore::PageIdentifier pageIdentifier)
{
    return m_mediaPlaybackEnvironments.get(pageIdentifier);
}

void GPUConnectionToWebProcess::setMediaPlaybackEnvironment(WebCore::PageIdentifier pageIdentifier, const String& environment, const String& environmentURL)
{
    m_mediaPlaybackEnvironments.remove(pageIdentifier);
    if (environment.isEmpty())
        return;

    OSObjectPtr xpcRepresentation = adoptOSObject(xpc_dictionary_create(nullptr, nullptr, 0));
    xpcDictionarySetString(xpcRepresentation.get(), mediaEnvironmentIdentifierKey, makeUTF8CString(environment));
    xpcDictionarySetString(xpcRepresentation.get(), mediaEnvironmentURLKey, makeUTF8CString(environmentURL));

    NSError *error = nil;
    if (RetainPtr mediaEnvironment = adoptNS([[BEMediaEnvironment alloc] initWithXPCRepresentation:xpcRepresentation.get() error:&error])) {
        m_mediaPlaybackEnvironments.set(pageIdentifier, WTF::move(mediaEnvironment));
        return;
    }

    RELEASE_LOG_ERROR(ProcessCapabilities, "Could not create media environment, error = %@", error);
}

String GPUConnectionToWebProcess::displayCaptureEnvironment(WebCore::PageIdentifier pageIdentifier)
{
    return m_displayCaptureEnvironments.get(pageIdentifier);
}

void GPUConnectionToWebProcess::setDisplayCaptureEnvironment(WebCore::PageIdentifier pageIdentifier, const String& displayCaptureEnvironment)
{
    if (displayCaptureEnvironment.isEmpty())
        m_displayCaptureEnvironments.remove(pageIdentifier);
    else
        m_displayCaptureEnvironments.set(pageIdentifier, displayCaptureEnvironment);
}
#endif

} // namespace WebKit

#endif // ENABLE(GPU_PROCESS)
