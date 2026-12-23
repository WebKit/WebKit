/*
 * Copyright (C) 2006-2023 Apple Inc. All rights reserved.
 * Copyright (C) 2013-2016 Google Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 *
 */

#pragma once

#include <WebCore/Document.h>
#include <WebCore/Frame.h>
#include <WebCore/GCWeak.h>
#include <WebCore/HTMLElement.h>
#include <WebCore/ReferrerPolicy.h>
#include <WebCore/SecurityContext.h>
#include <wtf/HashCountedSet.h>
#include <wtf/NeverDestroyed.h>

namespace WebCore {

class RenderWidget;

class HTMLFrameOwnerElement : public HTMLElement {
    WEBCORE_MAKE_NODE_ALLOCATED(HTMLFrameOwnerElement);
public:
    virtual ~HTMLFrameOwnerElement();

    Frame* contentFrame() const { return m_contentFrame.get(); }
    NODELETE WEBCORE_EXPORT WindowProxy* contentWindow() const;
    NODELETE WEBCORE_EXPORT Document* contentDocument() const;

    NODELETE WEBCORE_EXPORT void setContentFrame(Frame&);
    NODELETE void clearContentFrame();

    void disconnectContentFrame();

    // Most subclasses use RenderWidget (either RenderEmbeddedObject or RenderIFrame)
    // except for HTMLObjectElement and HTMLEmbedElement which may return any
    // RenderElement when using fallback content.
    NODELETE RenderWidget* renderWidget() const;

    NODELETE Document* getSVGDocument() const;

    virtual ScrollbarMode scrollingMode() const { return ScrollbarMode::Auto; }

    SandboxFlags sandboxFlags() const { return m_sandboxFlags; }

    // The content frame changed in a way that affects the layer and compositing of the renderer.
    WEBCORE_EXPORT void contentFrameCompositingChanged();

    virtual bool canLoadScriptURL(const URL&) const = 0;

    virtual ReferrerPolicy referrerPolicy() const { return ReferrerPolicy::EmptyString; }

    virtual bool shouldLoadFrameLazily() { return false; }
    virtual bool shouldDelayOwnerDocumentLoadEvent() const { return true; }

protected:
    HTMLFrameOwnerElement(const QualifiedName& tagName, Document&, OptionSet<TypeFlag> = { });
    void setSandboxFlags(SandboxFlags);
    bool isProhibitedSelfReference(const URL&) const;
    bool isKeyboardFocusable(const FocusEventData&) const override;

private:
    bool isHTMLFrameOwnerElement() const final { return true; }

    WeakPtr<Frame> m_contentFrame;
    SandboxFlags m_sandboxFlags;
};

class SubframeLoadingDisabler {
public:
    explicit SubframeLoadingDisabler(ContainerNode* root)
        : m_root(root)
    {
        if (auto* rootNode = m_root.get())
            ++disabledSubtreeRoots().ensure(*rootNode, [] { return 0; }).iterator->value;
    }

    ~SubframeLoadingDisabler()
    {
        if (auto* rootNode = m_root.get()) {
            auto& roots = disabledSubtreeRoots();
            auto it = roots.find(*rootNode);
            ASSERT(it != roots.end());
            if (it != roots.end() && !--it->value)
                roots.remove(it);
        }
    }

    static bool canLoadFrame(HTMLFrameOwnerElement&);

private:
    static GCWeakHashMap<ContainerNode, unsigned, WeakPtrImplWithEventTargetData>& disabledSubtreeRoots()
    {
        static NeverDestroyed<GCWeakHashMap<ContainerNode, unsigned, WeakPtrImplWithEventTargetData>> nodes;
        return nodes;
    }

    GCWeak<ContainerNode, WeakPtrImplWithEventTargetData> m_root;
};

} // namespace WebCore

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::HTMLFrameOwnerElement)
    static bool isType(const WebCore::Node& node) { return node.isHTMLFrameOwnerElement(); }
SPECIALIZE_TYPE_TRAITS_END()
