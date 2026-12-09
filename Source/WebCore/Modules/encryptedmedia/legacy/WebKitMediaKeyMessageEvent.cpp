/*
 * Copyright (C) 2012 Google Inc. All rights reserved.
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

#include "config.h"
#include "WebKitMediaKeyMessageEvent.h"

#if ENABLE(LEGACY_ENCRYPTED_MEDIA)

#include "JSWebKitMediaKeyMessageEvent.h"
#include "WebCoreOpaqueRootInlines.h"
#include <JavaScriptCore/Uint8Array.h>
#include <wtf/TZoneMallocInlines.h>

namespace WebCore {

WEBCORE_MAKE_GC_ALLOCATED_IMPL(WebKitMediaKeyMessageEvent);

WebKitMediaKeyMessageEvent::WebKitMediaKeyMessageEvent(const AtomString& type, Uint8Array* message, const String& destinationURL)
    : Event(EventInterfaceType::WebKitMediaKeyMessageEvent, type, CanBubble::No, IsCancelable::No)
    , m_message(message)
    , m_destinationURL(destinationURL)
{
}

WebKitMediaKeyMessageEvent::WebKitMediaKeyMessageEvent(const AtomString& type, Init&& initializer, IsTrusted isTrusted)
    : Event(EventInterfaceType::WebKitMediaKeyMessageEvent, type, WTF::move(initializer), isTrusted)
    , m_message(WTF::move(initializer.message))
    , m_destinationURL(WTF::move(initializer.destinationURL))
{
}

WebKitMediaKeyMessageEvent::~WebKitMediaKeyMessageEvent() = default;

template<typename Visitor>
void WebKitMediaKeyMessageEvent::visitGCMembers(Visitor& visitor) const
{
    Event::visitGCMembers(visitor);
    if (m_message)
        addWebCoreOpaqueRoot(visitor, opaqueRoot());
}

template void WebKitMediaKeyMessageEvent::visitGCMembers(JSC::AbstractSlotVisitor&) const;
template void WebKitMediaKeyMessageEvent::visitGCMembers(JSC::SlotVisitor&) const;

} // namespace WebCore

#endif
