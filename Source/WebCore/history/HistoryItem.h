/*
 * Copyright (C) 2006-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2012 Research In Motion Limited. All rights reserved.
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

#pragma once

#include <WebCore/BackForwardFrameItemIdentifier.h>
#include <WebCore/BackForwardItemIdentifier.h>
#include <WebCore/FloatRect.h>
#include <WebCore/FrameIdentifier.h>
#include <WebCore/FrameLoaderTypes.h>
#include <WebCore/IntPoint.h>
#include <WebCore/IntRect.h>
#include <WebCore/PolicyContainer.h>
#include <WebCore/SecurityOriginData.h>
#include <memory>
#include <wtf/CompletionHandler.h>
#include <wtf/Platform.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/Scope.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/UUID.h>
#include <wtf/WeakPtr.h>
#include <wtf/text/WTFString.h>

#if PLATFORM(IOS_FAMILY)
#include <WebCore/ViewportArguments.h>
#endif

#if PLATFORM(COCOA)
#import <wtf/RetainPtr.h>
#endif

namespace WebCore {

class CachedPage;
class Document;
class FormData;
class HistoryItem;
class Image;
class LocalFrame;
class ResourceRequest;
class SerializedScriptValue;

class HistoryItemClient : public RefCounted<HistoryItemClient> {
    WTF_MAKE_TZONE_ALLOCATED_EXPORT(HistoryItemClient, WEBCORE_EXPORT);
public:
    virtual ~HistoryItemClient() = default;
    virtual void historyItemChanged(const HistoryItem&) = 0;
    virtual void clearChildren(const HistoryItem&) const = 0;

    virtual ScopeExit<CompletionHandler<void()>> ignoreChangesForScopeDuringRedirect(const LocalFrame&)
    {
        return makeScopeExit(CompletionHandler<void()> { [] { } });
    }

protected:
    HistoryItemClient() = default;
};

class HistoryItem : public RefCountedAndCanMakeWeakPtr<HistoryItem> {
public:
    using Client = HistoryItemClient;
    static Ref<HistoryItem> create(Client& client, const String& urlString = { }, const String& title = { }, const String& alternateTitle = { }, std::optional<BackForwardItemIdentifier> itemID = { }, std::optional<BackForwardFrameItemIdentifier> frameItemID = { })
    {
        return adoptRef(*new HistoryItem(client, urlString, title, alternateTitle, itemID, frameItemID));
    }
    
    WEBCORE_EXPORT ~HistoryItem();

    WEBCORE_EXPORT Ref<HistoryItem> copy() const;

    BackForwardItemIdentifier itemID() const { return m_itemID; }
    // For a web process to adopt the identifier the UI process gave the item when it added it to the back/forward list.
    void setItemID(BackForwardItemIdentifier itemID) { m_itemID = itemID; }
    BackForwardFrameItemIdentifier frameItemID() const { return m_frameItemID; }

    // Resets the HistoryItem to its initial state, as returned by create().
    void reset();

    bool operator==(const HistoryItem& other) const { return itemID() == other.itemID(); }

    NODELETE WEBCORE_EXPORT const String& originalURLString() const LIFETIME_BOUND;
    NODELETE WEBCORE_EXPORT const String& urlString() const LIFETIME_BOUND;
    NODELETE WEBCORE_EXPORT const String& title() const LIFETIME_BOUND;
    
    WEBCORE_EXPORT bool isInBackForwardCache() const;
    WEBCORE_EXPORT bool hasCachedPageExpired() const;

    WEBCORE_EXPORT void setAlternateTitle(const String&);
    NODELETE WEBCORE_EXPORT const String& alternateTitle() const LIFETIME_BOUND;
    
    WEBCORE_EXPORT URL url() const;
    WEBCORE_EXPORT URL originalURL() const;
    NODELETE WEBCORE_EXPORT const String& referrer() const LIFETIME_BOUND;
    NODELETE WEBCORE_EXPORT const AtomString& target() const LIFETIME_BOUND;
    std::optional<FrameIdentifier> frameID() const { return m_frameID; }
    bool isTargetItem() const { return m_isTargetItem; }
    
    NODELETE WEBCORE_EXPORT FormData* formData();
    NODELETE WEBCORE_EXPORT String formContentType() const;
    
    bool lastVisitWasFailure() const { return m_lastVisitWasFailure; }

    NODELETE WEBCORE_EXPORT const IntPoint& scrollPosition() const LIFETIME_BOUND;
    NODELETE WEBCORE_EXPORT void setScrollPosition(const IntPoint&);
    NODELETE void clearScrollPosition();

    NODELETE WEBCORE_EXPORT bool shouldRestoreScrollPosition() const;
    WEBCORE_EXPORT void setShouldRestoreScrollPosition(bool);
    
    NODELETE WEBCORE_EXPORT float pageScaleFactor() const;
    NODELETE WEBCORE_EXPORT void setPageScaleFactor(float);
    
    NODELETE WEBCORE_EXPORT const Vector<AtomString>& documentState() const LIFETIME_BOUND;
    WEBCORE_EXPORT void setDocumentState(const Vector<AtomString>&);
    void clearDocumentState();

    NODELETE WEBCORE_EXPORT void setShouldOpenExternalURLsPolicy(ShouldOpenExternalURLsPolicy);
    NODELETE WEBCORE_EXPORT ShouldOpenExternalURLsPolicy shouldOpenExternalURLsPolicy() const;

    void setURL(const URL&);
    WEBCORE_EXPORT void setURLString(const String&);
    WEBCORE_EXPORT void setOriginalURLString(const String&);
    WEBCORE_EXPORT void setReferrer(String&&);
    WEBCORE_EXPORT void setTarget(const AtomString&);
    WEBCORE_EXPORT void setFrameID(std::optional<FrameIdentifier>);
    WEBCORE_EXPORT void setTitle(String&&);
    WEBCORE_EXPORT void setTitle(const String&);
    void setIsTargetItem(bool isTargetItem) { m_isTargetItem = isTargetItem; }
    
    WEBCORE_EXPORT void setStateObject(RefPtr<SerializedScriptValue>&&);
    SerializedScriptValue* stateObject() const LIFETIME_BOUND { return m_stateObject.get(); }

    void setNavigationAPIStateObject(RefPtr<SerializedScriptValue>&&);
    SerializedScriptValue* navigationAPIStateObject() const LIFETIME_BOUND { return m_navigationAPIStateObject.get(); }

    const WTF::UUID& navigationAPIKey() const LIFETIME_BOUND { return m_navigationAPIKey; }
    void setNavigationAPIKey(const WTF::UUID& navigationAPIKey) { m_navigationAPIKey = navigationAPIKey; }

    void setItemSequenceNumber(long long number) { m_itemSequenceNumber = number; }
    long long itemSequenceNumber() const { return m_itemSequenceNumber; }

    void setDocumentSequenceNumber(long long number) { m_documentSequenceNumber = number; }
    long long documentSequenceNumber() const { return m_documentSequenceNumber; }

    void setFormInfoFromRequest(const ResourceRequest&);
    WEBCORE_EXPORT void setFormData(RefPtr<FormData>&&);
    WEBCORE_EXPORT void setFormContentType(const String&);

    void setLastVisitWasFailure(bool wasFailure) { m_lastVisitWasFailure = wasFailure; }

    WEBCORE_EXPORT void addChildItem(Ref<HistoryItem>&&);
    void setChildItem(Ref<HistoryItem>&&);
    NODELETE WEBCORE_EXPORT HistoryItem* childItemWithTarget(const AtomString&);
    NODELETE WEBCORE_EXPORT HistoryItem* childItemWithFrameID(FrameIdentifier);
    NODELETE WEBCORE_EXPORT const Vector<Ref<HistoryItem>>& children() const LIFETIME_BOUND;
    void clearChildren();

    NODELETE bool shouldDoSameDocumentNavigationTo(HistoryItem& otherItem) const;

    bool isCurrentDocument(Document&) const;
    
#if PLATFORM(COCOA)
    WEBCORE_EXPORT id viewState() const;
    WEBCORE_EXPORT void setViewState(id);
#endif

#ifndef NDEBUG
    int showTree() const;
    int showTreeWithIndent(unsigned indentLevel) const;
#endif

#if PLATFORM(IOS_FAMILY)
    FloatRect exposedContentRect() const { return m_exposedContentRect; }
    void setExposedContentRect(FloatRect exposedContentRect) { m_exposedContentRect = exposedContentRect; }

    IntRect unobscuredContentRect() const { return m_unobscuredContentRect; }
    void setUnobscuredContentRect(IntRect unobscuredContentRect) { m_unobscuredContentRect = unobscuredContentRect; }

    const FloatBoxExtent& obscuredInsets() const LIFETIME_BOUND { return m_obscuredInsets; }
    void setObscuredInsets(const FloatBoxExtent& insets) { m_obscuredInsets = insets; }

    FloatSize minimumLayoutSizeInScrollViewCoordinates() const { return m_minimumLayoutSizeInScrollViewCoordinates; }
    void setMinimumLayoutSizeInScrollViewCoordinates(FloatSize minimumLayoutSizeInScrollViewCoordinates) { m_minimumLayoutSizeInScrollViewCoordinates = minimumLayoutSizeInScrollViewCoordinates; }

    IntSize contentSize() const { return m_contentSize; }
    void setContentSize(IntSize contentSize) { m_contentSize = contentSize; }

    float scale() const { return m_scale; }
    bool scaleIsInitial() const { return m_scaleIsInitial; }
    void setScaleIsInitial(bool scaleIsInitial) { m_scaleIsInitial = scaleIsInitial; }
    void setScale(float newScale, bool isInitial)
    {
        m_scale = newScale;
        m_scaleIsInitial = isInitial;
    }

    const ViewportArguments& viewportArguments() const LIFETIME_BOUND { return m_viewportArguments; }
    void setViewportArguments(const ViewportArguments& viewportArguments) { m_viewportArguments = viewportArguments; }
#endif

    void notifyChanged();

    void setWasRestoredFromSession(bool wasRestoredFromSession) { m_wasRestoredFromSession = wasRestoredFromSession; }
    bool wasRestoredFromSession() const { return m_wasRestoredFromSession; }

    WEBCORE_EXPORT void setWasCreatedByJSWithoutUserInteraction(bool);
    bool wasCreatedByJSWithoutUserInteraction() const { return m_wasCreatedByJSWithoutUserInteraction; }

    void setIsInitialAboutBlank(IsInitialAboutBlank isInitialAboutBlank) { m_isInitialAboutBlank = isInitialAboutBlank; }
    IsInitialAboutBlank isInitialAboutBlank() const { return m_isInitialAboutBlank; }

#if !LOG_DISABLED
    String logString() const;
#endif

    const std::optional<PolicyContainer>& policyContainer() const LIFETIME_BOUND { return m_policyContainer; }
    void setPolicyContainer(const PolicyContainer& policyContainer) { m_policyContainer = policyContainer; }

    const std::optional<SecurityOriginData>& initiatorOrigin() const LIFETIME_BOUND { return m_initiatorOrigin; }
    WEBCORE_EXPORT void setInitiatorOrigin(const std::optional<SecurityOriginData>&);
    bool wasEverPopulatedViaCrossOriginRedirects() const { return m_wasEverPopulatedViaCrossOriginRedirects; }
    WEBCORE_EXPORT void setWasEverPopulatedViaCrossOriginRedirects(bool);

private:
    WEBCORE_EXPORT HistoryItem(Client&, const String& urlString, const String& title, const String& alternateTitle, std::optional<BackForwardItemIdentifier>, std::optional<BackForwardFrameItemIdentifier>);

    HistoryItem(const HistoryItem&);

    static int64_t generateSequenceNumber();

    String m_urlString;
    String m_originalURLString;
    String m_referrer;
    AtomString m_target;
    std::optional<FrameIdentifier> m_frameID;
    String m_title;
    String m_displayTitle;

    IntPoint m_scrollPosition;
    float m_pageScaleFactor { 0 }; // 0 indicates "unset".
    Vector<AtomString> m_documentState;

    ShouldOpenExternalURLsPolicy m_shouldOpenExternalURLsPolicy { ShouldOpenExternalURLsPolicy::ShouldNotAllow };
    
    Vector<Ref<HistoryItem>> m_children;
    
    bool m_lastVisitWasFailure { false };
    bool m_wasRestoredFromSession { false };
    bool m_wasCreatedByJSWithoutUserInteraction { false };
    IsInitialAboutBlank m_isInitialAboutBlank { IsInitialAboutBlank::No };
    bool m_shouldRestoreScrollPosition { true };
    bool m_isTargetItem { false };

    // If two HistoryItems have the same item sequence number, then they are
    // clones of one another.  Traversing history from one such HistoryItem to
    // another is a no-op.  HistoryItem clones are created for parent and
    // sibling frames when only a subframe navigates.
    int64_t m_itemSequenceNumber { generateSequenceNumber() };

    // If two HistoryItems have the same document sequence number, then they
    // refer to the same instance of a document.  Traversing history from one
    // such HistoryItem to another preserves the document.
    int64_t m_documentSequenceNumber { generateSequenceNumber() };

    // Support for HTML5 History
    RefPtr<SerializedScriptValue> m_stateObject;

    // Navigation API
    RefPtr<SerializedScriptValue> m_navigationAPIStateObject;
    WTF::UUID m_navigationAPIKey { WTF::UUID::createVersion4() };

    // info used to repost form data
    RefPtr<FormData> m_formData;
    String m_formContentType;

#if PLATFORM(IOS_FAMILY)
    FloatRect m_exposedContentRect;
    IntRect m_unobscuredContentRect;
    FloatSize m_minimumLayoutSizeInScrollViewCoordinates;
    IntSize m_contentSize;
    FloatBoxExtent m_obscuredInsets;
    float m_scale { 0 }; // Note that UIWebView looks for a non-zero value, so this has to start as 0.
    bool m_scaleIsInitial { false };
    ViewportArguments m_viewportArguments;
#endif

#if PLATFORM(COCOA)
    RetainPtr<id> m_viewState;
#endif

    BackForwardItemIdentifier m_itemID;
    BackForwardFrameItemIdentifier m_frameItemID;
    std::optional<PolicyContainer> m_policyContainer;
    std::optional<SecurityOriginData> m_initiatorOrigin;
    bool m_wasEverPopulatedViaCrossOriginRedirects { false };
    const Ref<Client> m_client;
};

} // namespace WebCore

#if ENABLE(TREE_DEBUGGING)
// Outside the WebCore namespace for ease of invocation from the debugger.
extern "C" int showTree(const WebCore::HistoryItem*);
#endif
