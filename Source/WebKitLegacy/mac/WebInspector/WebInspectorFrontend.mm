/*
 * Copyright (C) 2010, 2015 Apple Inc. All rights reserved.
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
 */

#import "WebInspectorFrontend.h"

#import "WebInspectorClient.h"
#import <WebCore/InspectorFrontendClient.h>


@implementation WebInspectorFrontend

- (id)initWithFrontendClient:(NakedPtr<WebInspectorFrontendClient>)frontendClient
{
    if (!(self = [super init]))
        return nil;

    m_frontendClient = frontendClient.get();
    return self;
}

- (void)attach
{
    if (RefPtr frontendClient = m_frontendClient)
        frontendClient->attachWindow(WebCore::InspectorFrontendClient::DockSide::Bottom);
}

- (void)detach
{
    if (RefPtr frontendClient = m_frontendClient)
        frontendClient->detachWindow();
}

- (void)close
{
    if (RefPtr frontendClient = m_frontendClient)
        frontendClient->closeWindow();
}

- (BOOL)isDebuggingEnabled
{
    RefPtr frontendClient = m_frontendClient;
    return frontendClient && frontendClient->isDebuggingEnabled();
}

- (void)setDebuggingEnabled:(BOOL)enabled
{
    if (RefPtr frontendClient = m_frontendClient)
        frontendClient->setDebuggingEnabled(enabled);
}

- (BOOL)isProfilingJavaScript
{
    RefPtr frontendClient = m_frontendClient;
    return frontendClient && frontendClient->isProfilingJavaScript();
}

- (void)startProfilingJavaScript
{
    if (RefPtr frontendClient = m_frontendClient)
        frontendClient->startProfilingJavaScript();
}

- (void)stopProfilingJavaScript
{
    if (RefPtr frontendClient = m_frontendClient)
        frontendClient->stopProfilingJavaScript();
}

- (BOOL)isTimelineProfilingEnabled
{
    RefPtr frontendClient = m_frontendClient;
    return frontendClient && frontendClient->isTimelineProfilingEnabled();
}

- (void)setTimelineProfilingEnabled:(BOOL)enabled
{
    if (RefPtr frontendClient = m_frontendClient)
        frontendClient->setTimelineProfilingEnabled(enabled);
}

- (void)showConsole
{
    if (RefPtr frontendClient = m_frontendClient)
        frontendClient->showConsole();
}

@end
