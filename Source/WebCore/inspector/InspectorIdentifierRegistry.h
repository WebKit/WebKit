/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#pragma once

#include <JavaScriptCore/InspectorProtocolObjects.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/NavigationIdentifier.h>
#include <WebCore/ProcessIdentifier.h>
#include <WebCore/ResourceLoaderIdentifier.h>
#include <wtf/Forward.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/RobinHoodHashMap.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/WeakHashMap.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringToIntegerConversion.h>
#include <wtf/text/WTFString.h>

namespace WebCore {
class DocumentLoader;
class Frame;
class LocalFrame;
}

namespace Inspector {

// Abstract interface for mapping WebCore objects to inspector protocol identifier strings.
// InspectorPageAgent, NetworkAgent, and other agents use these to produce consistent
// frameId/loaderId values. Under Site Isolation, the subclass can produce deterministic
// IDs from FrameIdentifier so that UIProcess and WebProcess agree without syncing state.
class IdentifierRegistry : public RefCountedAndCanMakeWeakPtr<IdentifierRegistry> {
    WTF_MAKE_TZONE_ALLOCATED(IdentifierRegistry);
public:
    virtual ~IdentifierRegistry() = default;

    virtual WebCore::Frame* frameForId(const Protocol::Network::FrameId&) = 0;
    WEBCORE_EXPORT virtual Protocol::Network::FrameId frameId(const WebCore::Frame*) = 0;
    WEBCORE_EXPORT Protocol::Network::LoaderId loaderId(WebCore::DocumentLoader*);
    virtual RefPtr<WebCore::LocalFrame> assertFrame(Protocol::ErrorString&, const Protocol::Network::FrameId&) = 0;

    // Assigning an ID is what makes frameForId() / assertFrame() able to resolve a frame, so a
    // caller that reports the frame to the frontend over a channel that computes the ID elsewhere
    // must still register it here for commands served in this process to work.
    void registerFrame(const WebCore::Frame& frame) { frameId(&frame); }

    // Called when a frame is detached; returns the protocol ID that was assigned.
    // Callers must ensure takeFrame is called via InspectorInstrumentation::frameDetached
    // to clean up the identifier maps. The WeakHashMap handles frame destruction gracefully,
    // but the reverse map (identifier-to-frame) would retain stale entries without this call.
    virtual Protocol::Network::FrameId takeFrame(const WebCore::Frame&) = 0;
    // Called when a document loader is detached; returns the protocol ID that was assigned.
    Protocol::Network::LoaderId takeLoader(WebCore::DocumentLoader&);

    // Protocol ID helpers for Site Isolation. These produce type-prefixed strings that
    // encode the ProcessIdentifier, so both UIProcess and WebContent process can
    // independently compute the same ID from the same typed identifier.
    // Format: "type-processID.objectID" (e.g., "frame-12345.3", "request-12345.17")
    //
    // For frames the objectID is the full FrameIdentifier value (globally unique), and the
    // processID is the frame's *hosting* process. Encoding the full FrameIdentifier (rather
    // than only its lower 32 bits) keeps IDs collision-free: two frames minted in different
    // processes can share the same lower-32-bit counter, and once both are hosted in the same
    // process (e.g. main(A) -> child(B) -> grandchild(A)) a counter-only object part would
    // collide. See webkit.org/b/310164.
    //
    // Prefer the 2-arg protocolFrameId(FrameIdentifier, ProcessIdentifier) which uses
    // an explicit hosting process. The 1-arg version extracts the process from the
    // FrameIdentifier's upper bits (its creating process), which is incorrect for
    // provisional frames where the identifier is preserved across process swaps.
    static inline String protocolFrameId(WebCore::FrameIdentifier frameID, WebCore::ProcessIdentifier processID)
    {
        return makeString("frame-"_s, processID.toUInt64(), '.', frameID.toUInt64());
    }

    static inline String protocolLoaderId(WebCore::NavigationIdentifier navigationID)
    {
        return makeString("loader-"_s, navigationID.processIdentifier().toUInt64(), '.', navigationID.object().toUInt64());
    }

    static String protocolFrameId(const WebCore::Frame&);

    // FIXME: <https://webkit.org/b/310164> Callers that receive FrameIdentifier via IPC
    // without a separate ProcessIdentifier should be updated to pass one explicitly.
    // This qualifies by the process encoded in the FrameIdentifier's upper bits (its
    // creating process), which equals the hosting process for frames that have not moved
    // across processes, so both forms agree in the common case.
    static inline String protocolFrameId(WebCore::FrameIdentifier frameID)
    {
        return protocolFrameId(frameID, ObjectIdentifier<WebCore::ProcessIdentifierType>(frameID.toUInt64() >> 32));
    }

    static inline String protocolRequestId(WebCore::ProcessIdentifier pid, WebCore::ResourceLoaderIdentifier resourceID)
    {
        return makeString("request-"_s, pid.toUInt64(), '.', resourceID.toUInt64());
    }

    // Reverse-parse a protocol requestId string back into its components.
    // Returns nullopt if the string doesn't match the expected "request-processID.resourceID" format.
    static inline std::optional<std::pair<WebCore::ProcessIdentifier, WebCore::ResourceLoaderIdentifier>> parseProtocolRequestId(const String& requestId)
    {
        // Format: "request-processID.resourceID"
        if (!requestId.startsWith("request-"_s))
            return std::nullopt;

        auto rest = StringView(requestId).substring(8); // skip "request-"
        auto dotIndex = rest.find('.');
        if (dotIndex == notFound)
            return std::nullopt;

        auto pidPart = rest.left(dotIndex);
        auto resourcePart = rest.substring(dotIndex + 1);

        auto pidValue = parseInteger<uint64_t>(pidPart);
        if (!pidValue)
            return std::nullopt;

        auto resourceValue = parseInteger<uint64_t>(resourcePart);
        if (!resourceValue)
            return std::nullopt;

        return std::pair {
            ObjectIdentifier<WebCore::ProcessIdentifierType>(*pidValue),
            WebCore::ResourceLoaderIdentifier(*resourceValue)
        };
    }

    // A WebSocket's requestId. WebSocket channel identifiers are minted from a counter separate from
    // ResourceLoaderIdentifier, so they take their own prefix to stay distinct from load requestIds
    // reported by the same process.
    static inline String protocolWebSocketRequestId(WebCore::ProcessIdentifier pid, uint64_t channelID)
    {
        return makeString("websocket-"_s, pid.toUInt64(), '.', channelID);
    }

    // Reverse-parse a WebSocket requestId ("websocket-processID.channelID") into its components.
    static inline std::optional<std::pair<WebCore::ProcessIdentifier, uint64_t>> parseProtocolWebSocketRequestId(const String& requestId)
    {
        if (!requestId.startsWith("websocket-"_s))
            return std::nullopt;

        auto rest = StringView(requestId).substring(10); // skip "websocket-"
        auto dotIndex = rest.find('.');
        if (dotIndex == notFound)
            return std::nullopt;

        auto pidValue = parseInteger<uint64_t>(rest.left(dotIndex));
        if (!pidValue || !WebCore::ProcessIdentifier::isValidIdentifier(*pidValue))
            return std::nullopt;

        auto channelValue = parseInteger<uint64_t>(rest.substring(dotIndex + 1));
        if (!channelValue || !*channelValue)
            return std::nullopt;

        return std::pair { ObjectIdentifier<WebCore::ProcessIdentifierType>(*pidValue), *channelValue };
    }

    // Reverse-parse a protocol frameId string back into its components (hosting process, frame).
    // Returns nullopt if the string doesn't match the expected "frame-processID.frameID" format,
    // if either segment isn't a valid uint64, or -- crucially -- if the frame segment isn't a
    // valid FrameIdentifier raw value. The FrameIdentifier(uint64_t) constructor RELEASE_ASSERTs
    // on an invalid raw value (see ObjectIdentifier.h), so a malformed or hostile id arriving from
    // the frontend would crash the UIProcess; validating with isValidIdentifier() first keeps this
    // a clean parse failure. The 2-arg protocolFrameId(frameID, processID) is the inverse.
    static inline std::optional<std::pair<WebCore::ProcessIdentifier, WebCore::FrameIdentifier>> parseProtocolFrameId(const String& frameId)
    {
        // Format: "frame-processID.frameID"
        if (!frameId.startsWith("frame-"_s))
            return std::nullopt;

        auto rest = StringView(frameId).substring(6); // skip "frame-"
        auto dotIndex = rest.find('.');
        if (dotIndex == notFound)
            return std::nullopt;

        auto pidPart = rest.left(dotIndex);
        auto framePart = rest.substring(dotIndex + 1);

        auto pidValue = parseInteger<uint64_t>(pidPart);
        if (!pidValue || !WebCore::ProcessIdentifier::isValidIdentifier(*pidValue))
            return std::nullopt;

        auto frameValue = parseInteger<uint64_t>(framePart);
        if (!frameValue || !WebCore::FrameIdentifier::isValidIdentifier(*frameValue))
            return std::nullopt;

        return std::pair {
            ObjectIdentifier<WebCore::ProcessIdentifierType>(*pidValue),
            WebCore::FrameIdentifier(*frameValue)
        };
    }

private:
    // FIXME: DocumentLoader should use a smart pointer key (CheckedPtr or RefPtr).
    // It currently holds raw DocumentLoader* which prevents making loaderId/takeLoader
    // parameters const. See webkit.org/b/310162 for follow-up.
    HashMap<WebCore::DocumentLoader*, String> m_loaderToIdentifier;
};

// Default implementation. IDs are opaque process-qualified strings
// with no relationship to FrameIdentifier values.
class LegacyIdentifierRegistry final : public IdentifierRegistry {
    WTF_MAKE_TZONE_ALLOCATED(LegacyIdentifierRegistry);
public:
    static Ref<LegacyIdentifierRegistry> create() { return adoptRef(*new LegacyIdentifierRegistry()); }
    ~LegacyIdentifierRegistry();

    // IdentifierRegistry
    WebCore::Frame* frameForId(const Protocol::Network::FrameId&) final;
    WEBCORE_EXPORT Protocol::Network::FrameId frameId(const WebCore::Frame*) final;
    RefPtr<WebCore::LocalFrame> assertFrame(Protocol::ErrorString&, const Protocol::Network::FrameId&) final;
    Protocol::Network::FrameId takeFrame(const WebCore::Frame&) final;

private:
    LegacyIdentifierRegistry();
    WeakHashMap<WebCore::Frame, String> m_frameToIdentifier;
    MemoryCompactRobinHoodHashMap<String, WeakPtr<WebCore::Frame>> m_identifierToFrame;
};

// Deterministic implementation for Site Isolation. Produces type-prefixed IDs
// derived from FrameIdentifier and ScriptExecutionContextIdentifier so that
// UIProcess and WebContent processes independently compute matching protocol IDs.
class BackendIdentifierRegistry final : public IdentifierRegistry {
    WTF_MAKE_TZONE_ALLOCATED(BackendIdentifierRegistry);
public:
    static Ref<BackendIdentifierRegistry> create() { return adoptRef(*new BackendIdentifierRegistry()); }
    ~BackendIdentifierRegistry();

    // IdentifierRegistry
    WebCore::Frame* frameForId(const Protocol::Network::FrameId&) final;
    WEBCORE_EXPORT Protocol::Network::FrameId frameId(const WebCore::Frame*) final;
    RefPtr<WebCore::LocalFrame> assertFrame(Protocol::ErrorString&, const Protocol::Network::FrameId&) final;
    Protocol::Network::FrameId takeFrame(const WebCore::Frame&) final;

private:
    BackendIdentifierRegistry();

    // Reverse map for frameForId() lookups. Populated by frameId().
    MemoryCompactRobinHoodHashMap<String, WeakPtr<WebCore::Frame>> m_identifierToFrame;
};

} // namespace Inspector
