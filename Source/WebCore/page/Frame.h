/*
 * Copyright (C) 2018 Apple Inc. All rights reserved.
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

#include <WebCore/FrameIdentifier.h>
#include <WebCore/FrameTree.h>
#include <WebCore/FrameTreeSyncData.h>
#include <WebCore/PageIdentifier.h>
#include <wtf/CheckedRef.h>
#include <wtf/Function.h>
#include <wtf/RefCountedAndCanMakeWeakPtr.h>
#include <wtf/TypeCasts.h>
#include <wtf/UniqueRef.h>
#include <wtf/WeakHashSet.h>
#include <wtf/WeakPtr.h>

namespace WTF {
class TextStream;
}

namespace WebCore {

class DOMWindow;
class Document;
class Event;
class FloatSize;
class FrameLoaderClient;
class FrameLoadRequest;
class FrameView;
class HTMLFrameOwnerElement;
class LocalFrame;
class NavigationScheduler;
class Page;
class RenderWidget;
class Settings;
class WeakPtrImplWithEventTargetData;
class WindowProxy;

enum class AdjustViewSize : bool;

struct OwnerPermissionsPolicyData;

enum class AdvancedPrivacyProtections : uint16_t;
enum class AutoplayPolicy : uint8_t;
enum class ColorSchemePreference : uint8_t;
enum class ReferrerPolicy : uint8_t;
enum class SandboxFlag : uint16_t;
enum class ScrollbarMode : uint8_t;

using SandboxFlags = OptionSet<SandboxFlag>;

class Frame : public RefCountedAndCanMakeWeakPtr<Frame> {
public:
    virtual ~Frame();

    enum class AddToFrameTree : bool { No, Yes };
    enum class NotifyUIProcess : bool { No, Yes };
    enum class FrameType : bool { Local, Remote };
    FrameType frameType() const { return m_frameType; }

    WindowProxy& windowProxy() LIFETIME_BOUND { return m_windowProxy; }
    const WindowProxy& windowProxy() const LIFETIME_BOUND { return m_windowProxy; }

    DOMWindow* window() const { return virtualWindow(); }
    FrameTree& tree() const LIFETIME_BOUND { return m_treeNode; }
    NODELETE WEBCORE_EXPORT std::optional<uint64_t> indexInFrameTreeSiblings() const;
    WEBCORE_EXPORT Vector<uint64_t> pathToFrame() const;
    FrameIdentifier frameID() const { return m_frameID; }
    WEBCORE_EXPORT SecurityOrigin& topOrigin() const;
    inline Page* page() const; // Defined in DocumentPage.h.
    inline std::optional<PageIdentifier> pageID() const; // Defined in DocumentPage.h.
    Settings& settings() const LIFETIME_BOUND { return m_settings.get(); }
    Frame& mainFrame() { return *m_mainFrame; }
    const Frame& mainFrame() const { return *m_mainFrame; }
    Frame* mainFrameIfExists() { return m_mainFrame.get(); }
    const Frame* mainFrameIfExists() const { return m_mainFrame.get(); }
    bool isMainFrame() const { return this == m_mainFrame.get(); }
    WEBCORE_EXPORT void disownOpener(NotifyUIProcess = NotifyUIProcess::No);
    WEBCORE_EXPORT void updateOpener(Frame&, NotifyUIProcess = NotifyUIProcess::Yes);
    WEBCORE_EXPORT void setOpenerForWebKitLegacy(Frame*);
    const Frame* opener() const { return m_opener.get(); }
    Frame* opener() { return m_opener.get(); }
    NODELETE bool hasOpenedFrames() const;
    WEBCORE_EXPORT void detachFromAllOpenedFrames();
    virtual bool isRootFrame() const = 0;
#if ASSERT_ENABLED
    WEBCORE_EXPORT static bool isRootFrameIdentifier(FrameIdentifier);
    static void frameExistsOnlyForCachedPages(LocalFrame&);
#endif

    WEBCORE_EXPORT void detachFromPage();

    WEBCORE_EXPORT void setOwnerElement(HTMLFrameOwnerElement*);
    inline HTMLFrameOwnerElement* ownerElement() const; // Defined in FrameInlines.h.

    WEBCORE_EXPORT void disconnectOwnerElement();
    NavigationScheduler& navigationScheduler() const LIFETIME_BOUND { return m_navigationScheduler.get(); }
    WEBCORE_EXPORT void takeWindowProxyAndOpenerFrom(Frame&);

    virtual void frameDetached() = 0;
    virtual bool preventsParentFromBeingComplete() const = 0;
    virtual void changeLocation(FrameLoadRequest&&) = 0;
    virtual void loadFrameRequest(FrameLoadRequest&&, Event*) = 0;
    virtual void didFinishLoadInAnotherProcess() = 0;

    virtual FrameView* virtualView() const = 0;
    virtual void disconnectView() = 0;
    virtual FrameLoaderClient& loaderClient() = 0;
    virtual URL urlForConsoleLog() const = 0;

    virtual String customUserAgent() const = 0;
    virtual String customUserAgentAsSiteSpecificQuirks() const = 0;
    virtual String customNavigatorPlatform() const = 0;
    virtual OptionSet<AdvancedPrivacyProtections> advancedPrivacyProtections() const = 0;
    virtual bool allowPrivacyProxy() const = 0;
    virtual AutoplayPolicy autoplayPolicy() const = 0;
    virtual ColorSchemePreference colorSchemePreference() const = 0;

    virtual void updateSandboxFlags(SandboxFlags, NotifyUIProcess);
    virtual void updateReferrerPolicy(ReferrerPolicy) { }

    NODELETE WEBCORE_EXPORT RenderWidget* ownerRenderer() const; // Renderer for the element that contains this frame.

    WEBCORE_EXPORT void setOwnerPermissionsPolicy(OwnerPermissionsPolicyData&&);
    WEBCORE_EXPORT std::optional<OwnerPermissionsPolicyData> ownerPermissionsPolicy() const;

    virtual void updateScrollingMode() = 0;

    virtual void reportMixedContentViolation(bool blocked, const URL& target) const = 0;

    virtual String debugDescription() const = 0;

    void stopForBackForwardCache();

    WEBCORE_EXPORT void updateFrameTreeSyncData(Ref<FrameTreeSyncData>&&);
    WEBCORE_EXPORT void updateFrameTreeSyncData(const FrameTreeSyncSerializationData&);

    virtual bool frameCanCreatePaymentSession() const;
    FrameTreeSyncData& frameTreeSyncData() const LIFETIME_BOUND { return m_frameTreeSyncData.get(); }
    WEBCORE_EXPORT virtual SecurityOrigin* frameDocumentSecurityOrigin() const = 0;
    WEBCORE_EXPORT SecurityOriginData frameDocumentSecurityOriginData() const;
    WEBCORE_EXPORT virtual std::optional<DocumentSecurityPolicy> frameDocumentSecurityPolicy() const = 0;
    virtual std::optional<AgentClusterIdentifier> frameAgentClusterIdentifier() const = 0;
    WEBCORE_EXPORT virtual String frameURLProtocol() const = 0;

    // The scale factor of this frame with respect to its container. This is the page
    // scale factor for a main frame whose page does not delegate scaling, and 1 otherwise.
    WEBCORE_EXPORT float frameScaleFactor() const;

    // The frame owner zoom factor of a child frame.
    virtual float frameOwnerZoomFactorForChild(const Frame&) const = 0;

    WEBCORE_EXPORT virtual void setPrinting(bool printing, FloatSize pageSize, FloatSize originalPageSize, float maximumShrinkRatio, AdjustViewSize, NotifyUIProcess = NotifyUIProcess::Yes);

    void forEachDocument(NOESCAPE const Function<void(Document&)>&) const;
    NODELETE bool isPrinting() const { return m_isPrinting; }

    WEBCORE_EXPORT void dispatchBeforePrintEvent();
    WEBCORE_EXPORT void dispatchAfterPrintEvent();

    NODELETE WEBCORE_EXPORT RefPtr<Frame> parent() const;

protected:
    Frame(Page&, FrameIdentifier, FrameType, HTMLFrameOwnerElement*, Frame* parent, Frame* opener, Ref<FrameTreeSyncData>&&, AddToFrameTree = AddToFrameTree::Yes);
    void resetWindowProxy();

    virtual void frameWasDisconnectedFromOwner() const { }

private:
    virtual DOMWindow* virtualWindow() const = 0;
    virtual void reinitializeDocumentSecurityContext() = 0;

    WeakPtr<Page> m_page;
    const FrameIdentifier m_frameID;
    mutable FrameTree m_treeNode;
    Ref<WindowProxy> m_windowProxy;
    WeakPtr<HTMLFrameOwnerElement, WeakPtrImplWithEventTargetData> m_ownerElement;
    const WeakPtr<Frame> m_mainFrame;
    const Ref<Settings> m_settings;
    FrameType m_frameType;
    mutable UniqueRef<NavigationScheduler> m_navigationScheduler;
    WeakPtr<Frame> m_opener;
    WeakHashSet<Frame> m_openedFrames;
    std::unique_ptr<OwnerPermissionsPolicyData> m_ownerPermissionsPolicyOverride;
    bool m_isPrinting { false };

    Ref<FrameTreeSyncData> m_frameTreeSyncData;
};

WTF::TextStream& operator<<(WTF::TextStream&, const Frame&);

template<typename FrameType>
class FrameAncestorIterator {
public:
    using difference_type = std::ptrdiff_t;
    using value_type = FrameType;

    explicit FrameAncestorIterator(Frame* first)
        : m_current(firstOfType(first))
    {
    }

    FrameType& operator*() const { return *m_current; }
    FrameType* operator->() const { return m_current.get(); }
    bool operator==(std::nullptr_t) const { return !m_current; }

    FrameAncestorIterator& operator++()
    {
        RefPtr<Frame> parent = m_current->tree().parent();
        m_current = firstOfType(parent);
        return *this;
    }

    void operator++(int) { ++*this; }

private:
    static FrameType* firstOfType(Frame* frame)
    {
        if constexpr (std::is_same_v<FrameType, Frame>)
            return frame;
        else {
            for (RefPtr current = frame; current; current = current->tree().parent()) {
                if (auto* typedFrame = dynamicDowncast<FrameType>(*current))
                    return typedFrame;
            }
            return nullptr;
        }
    }

    RefPtr<FrameType> m_current;
};

template<typename FrameType>
class FrameAncestorRange {
public:
    explicit FrameAncestorRange(Frame* first)
        : m_first(first)
    {
    }

    FrameAncestorIterator<FrameType> begin() const { return FrameAncestorIterator<FrameType>(protect(m_first).get()); }
    static constexpr std::nullptr_t end() { return nullptr; }

private:
    RefPtr<Frame> m_first;
};

template<typename FrameType>
class FrameDescendantIterator {
public:
    using difference_type = std::ptrdiff_t;
    using value_type = FrameType;

    FrameDescendantIterator(Frame* first, Frame* root)
        : m_root(root)
        , m_current(firstOfType(first, root))
    {
    }

    FrameType& operator*() const { return *m_current; }
    FrameType* operator->() const { return m_current.get(); }
    bool operator==(std::nullptr_t) const { return !m_current; }

    FrameDescendantIterator& operator++()
    {
        RefPtr<Frame> next = m_current->tree().traverseNext(m_root.get());
        m_current = firstOfType(next, protect(m_root).get());
        return *this;
    }

    void operator++(int) { ++*this; }

private:
    static FrameType* firstOfType(Frame* frame, Frame* root)
    {
        if constexpr (std::is_same_v<FrameType, Frame>)
            return frame;
        else {
            for (RefPtr current = frame; current; current = current->tree().traverseNext(root)) {
                if (auto* typedFrame = dynamicDowncast<FrameType>(*current))
                    return typedFrame;
            }
            return nullptr;
        }
    }

    RefPtr<Frame> m_root;
    RefPtr<FrameType> m_current;
};

template<typename FrameType>
class FrameDescendantRange {
public:
    FrameDescendantRange(Frame* first, Frame* root)
        : m_root(root)
        , m_first(first)
    {
    }

    FrameDescendantIterator<FrameType> begin() const { return FrameDescendantIterator<FrameType>(protect(m_first).get(), protect(m_root).get()); }
    static constexpr std::nullptr_t end() { return nullptr; }

private:
    RefPtr<Frame> m_root;
    RefPtr<Frame> m_first;
};

template<typename FrameType = Frame>
FrameAncestorRange<FrameType> ancestorFrames(const Frame* frame)
{
    return FrameAncestorRange<FrameType>(frame ? frame->tree().parent() : nullptr);
}

template<typename FrameType = Frame>
FrameAncestorRange<FrameType> ancestorFrames(const Frame& frame) { return ancestorFrames<FrameType>(&frame); }

template<typename FrameType = Frame>
FrameAncestorRange<FrameType> inclusiveAncestorFrames(Frame* frame) { return FrameAncestorRange<FrameType>(frame); }

template<typename FrameType = Frame>
FrameAncestorRange<FrameType> inclusiveAncestorFrames(Frame& frame) { return inclusiveAncestorFrames<FrameType>(&frame); }

template<typename FrameType = Frame>
FrameDescendantRange<FrameType> descendantFrames(Frame* root)
{
    return FrameDescendantRange<FrameType>(root ? root->tree().traverseNext(root) : nullptr, root);
}

template<typename FrameType = Frame>
FrameDescendantRange<FrameType> descendantFrames(Frame& root) { return descendantFrames<FrameType>(&root); }

template<typename FrameType = Frame>
FrameDescendantRange<FrameType> inclusiveDescendantFrames(Frame* root) { return FrameDescendantRange<FrameType>(root, root); }

template<typename FrameType = Frame>
FrameDescendantRange<FrameType> inclusiveDescendantFrames(Frame& root) { return inclusiveDescendantFrames<FrameType>(&root); }

} // namespace WebCore
