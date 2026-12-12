/*
 * Copyright (C) 2014-2018 Apple Inc. All rights reserved.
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

#include "ProcessCrossOriginIsolation.h"
#include "ViewSnapshotStore.h"
#include <WebCore/BackForwardFrameItemIdentifier.h>
#include <WebCore/BackForwardItemIdentifier.h>
#include <WebCore/FloatRect.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/FrameLoaderTypes.h>
#include <WebCore/IntRect.h>
#include <WebCore/PolicyContainer.h>
#include <WebCore/SecurityOriginData.h>
#include <WebCore/Site.h>
#include <wtf/ArgumentCoder.h>
#include <wtf/RefCounted.h>
#include <wtf/RunLoop.h>
#include <wtf/SwiftBridging.h>
#include <wtf/URL.h>
#include <wtf/UUID.h>
#include <wtf/Vector.h>
#include <wtf/text/WTFString.h>

namespace IPC {
class Decoder;
class Encoder;
}

namespace WebCore {
class SerializedScriptValue;
}

namespace WebKit {

struct HTTPBody {
    struct Element {
        struct FileData {
            String filePath;
            int64_t fileStart;
            std::optional<int64_t> fileLength;
            std::optional<WallTime> expectedFileModificationTime;
        };
        using BlobURLString = String;
        using Data = Variant<Vector<uint8_t>, FileData, BlobURLString>;
        Data data;
    };

    String contentType;
    Vector<Element> elements;
};

struct InheritedSite {
    WebCore::Site site;
    ProcessCrossOriginIsolation crossOriginIsolation { ProcessCrossOriginIsolation::None };
};

class FrameState : public RefCounted<FrameState> {
public:
    template<typename... Args>
    static Ref<FrameState> create(Args&&... args)
    {
        return adoptRef(*new FrameState(std::forward<Args>(args)...));
    }

    // This is used to help debug <rdar://problem/48634553>.
    ~FrameState();

    Ref<FrameState> copy();

    // Only for frames the receiving process doesn't host, so copy a new member here only if WebContent needs it to match entries and frames.
    Ref<FrameState> copyIdentifiersOnly() const;

    void replacePayloadFrom(Ref<FrameState>&& other);

    const Vector<AtomString>& documentState() const LIFETIME_BOUND { return m_documentState; }
    enum class ShouldValidate : bool { No, Yes };
    void setDocumentState(const Vector<AtomString>&, ShouldValidate = ShouldValidate::No);
    NODELETE static bool validateDocumentState(const Vector<AtomString>&);
    void replaceChildFrameState(Ref<FrameState>&&);

    String urlString;
    String originalURLString;
    String referrer;
    AtomString target;
    std::optional<WebCore::FrameIdentifier> frameID;

    std::optional<Vector<uint8_t>> stateObjectData;

    int64_t documentSequenceNumber { 0 };
    int64_t itemSequenceNumber { 0 };

    std::optional<WTF::UUID> navigationAPIKey;

    WebCore::IntPoint scrollPosition;
    bool shouldRestoreScrollPosition { true };
    float pageScaleFactor { 0 };

    std::optional<HTTPBody> httpBody;

    Markable<WebCore::BackForwardItemIdentifier> itemID;
    Markable<WebCore::BackForwardFrameItemIdentifier> frameItemID;
    String title;
    WebCore::ShouldOpenExternalURLsPolicy shouldOpenExternalURLsPolicy { WebCore::ShouldOpenExternalURLsPolicy::ShouldNotAllow };
    RefPtr<WebCore::SerializedScriptValue> sessionStateObject;
    bool wasCreatedByJSWithoutUserInteraction { false };
    bool wasRestoredFromSession { false };
    WebCore::IsInitialAboutBlank isInitialAboutBlank { WebCore::IsInitialAboutBlank::No };
    std::optional<WebCore::PolicyContainer> policyContainer;
    std::optional<InheritedSite> inheritedSite;
    // The site of the process that hosted this frame when it saved this state. The UI process sets it, see WebBackForwardListFrameItem::setHostingSite().
    std::optional<WebCore::Site> hostingSite;
    std::optional<WebCore::SecurityOriginData> initiatorOrigin;
    bool wasEverPopulatedViaCrossOriginRedirects { false };

    // FIXME: These should not be per frame.
#if PLATFORM(IOS_FAMILY)
    WebCore::FloatRect exposedContentRect;
    WebCore::IntRect unobscuredContentRect;
    WebCore::FloatSize minimumLayoutSizeInScrollViewCoordinates;
    WebCore::IntSize contentSize;
    bool scaleIsInitial { false };
    WebCore::FloatBoxExtent obscuredInsets;
#endif

    Vector<Ref<FrameState>> children;

    NODELETE bool isEqualForTesting(const FrameState&) const;

private:
    // This is used to help debug <rdar://problem/48634553>.
    FrameState();

    FrameState(String&& urlString, String&& originalURLString, String&& referrer, AtomString&& target, std::optional<WebCore::FrameIdentifier>, std::optional<Vector<uint8_t>>&& stateObjectData, int64_t documentSequenceNumber, int64_t itemSequenceNumber, std::optional<WTF::UUID> navigationAPIKey, WebCore::IntPoint scrollPosition, bool shouldRestoreScrollPosition, float pageScaleFactor, std::optional<HTTPBody>&&, std::optional<WebCore::BackForwardItemIdentifier>, std::optional<WebCore::BackForwardFrameItemIdentifier>, String&& title, WebCore::ShouldOpenExternalURLsPolicy, RefPtr<WebCore::SerializedScriptValue>&& sessionStateObject, bool wasCreatedByJSWithoutUserInteraction, bool wasRestoredFromSession, WebCore::IsInitialAboutBlank, std::optional<WebCore::PolicyContainer>&&, std::optional<WebCore::SecurityOriginData>&&, bool wasEverPopulatedViaCrossOriginRedirects,
#if PLATFORM(IOS_FAMILY)
        WebCore::FloatRect exposedContentRect, WebCore::IntRect unobscuredContentRect, WebCore::FloatSize minimumLayoutSizeInScrollViewCoordinates, WebCore::IntSize contentSize, bool scaleIsInitial, WebCore::FloatBoxExtent obscuredInsets,
#endif
        Vector<Ref<FrameState>>&& children, Vector<AtomString>&& documentState
    );

    FrameState(const String& urlString, const String& originalURLString, const String& referrer, const AtomString& target, std::optional<WebCore::FrameIdentifier>, const std::optional<Vector<uint8_t>>& stateObjectData, int64_t documentSequenceNumber, int64_t itemSequenceNumber, std::optional<WTF::UUID> navigationAPIKey, WebCore::IntPoint scrollPosition, bool shouldRestoreScrollPosition, float pageScaleFactor, const std::optional<HTTPBody>&, std::optional<WebCore::BackForwardItemIdentifier>, std::optional<WebCore::BackForwardFrameItemIdentifier>, const String& title, WebCore::ShouldOpenExternalURLsPolicy, RefPtr<WebCore::SerializedScriptValue>&& sessionStateObject, bool wasCreatedByJSWithoutUserInteraction, bool wasRestoredFromSession, WebCore::IsInitialAboutBlank, const std::optional<WebCore::PolicyContainer>&, const std::optional<InheritedSite>&, const std::optional<WebCore::Site>& hostingSite, const std::optional<WebCore::SecurityOriginData>&, bool wasEverPopulatedViaCrossOriginRedirects,
#if PLATFORM(IOS_FAMILY)
        WebCore::FloatRect exposedContentRect, WebCore::IntRect unobscuredContentRect, WebCore::FloatSize minimumLayoutSizeInScrollViewCoordinates, WebCore::IntSize contentSize, bool scaleIsInitial, WebCore::FloatBoxExtent obscuredInsets,
#endif
        const Vector<Ref<FrameState>>& children, const Vector<AtomString>& documentState
    );

    Vector<AtomString> m_documentState;
} DERIVED_CLASS_SWIFT_SHARED_REFERENCE(refFrameState, derefFrameState);

// FIXME(rdar://171785683): see if this SWIFT_SELF_CONTAINED can be avoided
struct BackForwardListItemState {
    Ref<FrameState> frameState;
    std::optional<WebCore::FrameIdentifier> navigatedFrameID;

    bool isEqualForTesting(const BackForwardListItemState&) const;
} SWIFT_SELF_CONTAINED;

using VectorBackForwardListItemState = Vector<BackForwardListItemState>;

struct BackForwardItemIdentifiers {
    WebCore::BackForwardItemIdentifier itemID;
    WebCore::BackForwardFrameItemIdentifier mainFrameItemID;
};

enum class DidCacheOutgoingDocument : bool { No, Yes };

struct BackForwardListState {
    Vector<BackForwardListItemState> items;
    std::optional<uint32_t> currentIndex;

    bool isEqualForTesting(const BackForwardListState&) const;
};

struct SessionState {
    BackForwardListState backForwardListState;
    uint64_t renderTreeSize;
    URL provisionalURL;
    bool isAppInitiated { true };

    bool isEqualForTesting(const SessionState&) const;
};


} // namespace WebKit

#if !ENABLE(SWIFT_BASE_CLASS_ANNOTATIONS)
inline void refFrameState(WebKit::FrameState* obj)
{
    obj->ref();
}

inline void derefFrameState(WebKit::FrameState* obj)
{
    obj->deref();
}
#endif
