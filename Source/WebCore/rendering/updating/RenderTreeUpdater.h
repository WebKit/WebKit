/*
 * Copyright (C) 2016-2026 Apple Inc. All rights reserved.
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

#include "GCPersistent.h"
#include "RenderTreeBuilder.h"
#include "RenderTreeDocumentState.h"
#include "RenderTreePageSettings.h"
#include "RenderTreePosition.h"
#include "StyleChange.h"
#include "StyleTreeResolver.h"
#include "StyleUpdate.h"
#include <wtf/Vector.h>

namespace WebCore {

class ContainerNode;
class Document;
class Element;
class Node;
class Text;

namespace Style {
class ComputedStyle;
}

class RenderTreeUpdater {
public:
    class ElementState;
    class GeneratedContent;

    RenderTreeUpdater(Document&, Style::PostResolutionCallbackDisabler&);
    ~RenderTreeUpdater();

    void commit(std::unique_ptr<Style::Update>);

    static RenderTreeDocumentState documentState(const Document&);
    static RenderTreePageSettings pageSettings(const Document&);

    static void tearDownRenderers(Element&);
    static void tearDownRenderersForDisplayNoneFrame(Element&);
    static void tearDownRenderersForShadowRootInsertion(Element&);
    static void tearDownRenderersAfterSlotChange(Element& host);
    static void tearDownRenderersAfterSlotReassignment(Element&);
    static void tearDownRenderer(Text&);

private:
    class Observers;
    class ViewTransition;

    void updateRenderTree(ContainerNode& root);
    void updateTextRenderer(Text&, const Style::TextUpdate*, const ContainerNode* root = nullptr);
    void createTextRenderer(Text&, const Style::TextUpdate*);
    void updateElementRenderer(Element&, const Style::ElementUpdate&);
    void updateRendererState(Element&);
    void updateRendererStyle(RenderElement&, UniqueRef<Style::ComputedStyle>&&, Style::DifferenceResult);
    UniqueRef<Style::ComputedStyle> cloneIncludingPseudoElements(const Style::ComputedStyle&);
    void updateRenderViewStyle();
    void createRenderer(Element&, UniqueRef<Style::ComputedStyle>&&);
    void updateBeforeDescendants(Element&, const Style::ElementUpdate*);
    void updateAfterDescendants(Element&, const Style::ElementUpdate*);
    bool textRendererIsNeeded(const Text& textNode);
    NODELETE void storePreviousRenderer(Node&);

    void destroyAndCancelAnimationsForSubtree(RenderElement&);

    struct Parent {
        GCPersistent<Element> element;
        const Style::ElementUpdate* update { nullptr };
        std::optional<RenderTreePosition> renderTreePosition;

        SingleThreadWeakPtr<RenderObject> previousChildRenderer;
        bool didCreateOrDestroyChildRenderer { false };
        bool hasPrecedingInFlowChild { false };

        Parent(ContainerNode& root);
        Parent(Element&, const Style::ElementUpdate*);
    };
    Parent& parent() LIFETIME_BOUND { return m_parentStack.last(); }
    NODELETE Parent& renderingParent();
    NODELETE RenderTreePosition& renderTreePosition();

    GeneratedContent& generatedContent() LIFETIME_BOUND { return m_generatedContent; }
    ViewTransition& viewTransition() LIFETIME_BOUND { return m_viewTransition; }

    void pushParent(Element&, const Style::ElementUpdate*);
    void popParent();
    void popParentsToDepth(unsigned depth);

    // FIXME: Use OptionSet.
    enum class TeardownType { Full, FullAfterShadowRootInsertion, RendererUpdate, RendererUpdateCancelingAnimations };
    static void tearDownRenderers(Element&, TeardownType);
    static void tearDownRenderers(Element&, TeardownType, RenderTreeBuilder&);
    static void tearDownDescendantRenderers(Element&, TeardownType, RenderTreeBuilder&);
    enum class TeardownScope { IncludingRoot, DescendantsOnly };
    template<TeardownScope> static void tearDownRenderersInternal(Element&, TeardownType, RenderTreeBuilder&);
    enum class NeedsRepaintAndLayout : bool { No, Yes };
    static void tearDownTextRenderer(Text&, const ContainerNode* root, RenderTreeBuilder&, NeedsRepaintAndLayout = NeedsRepaintAndLayout::Yes);
    static void tearDownLeftoverChildrenOfComposedTree(Element&, RenderTreeBuilder&);
    static void tearDownLeftoverPaginationRenderersIfNeeded(Element&, RenderTreeBuilder&);

    void updateRebuildRoots();
    void updateNonRenderedElementsRequiringStyle();
    void updateAnimationsForNewlyRegisteredAnchors();

    NODELETE RenderView& renderView();

    const GCPersistent<Document> m_document;
    std::unique_ptr<Style::Update> m_styleUpdate;

    Vector<Parent> m_parentStack;

    const UniqueRef<GeneratedContent> m_generatedContent;
    const UniqueRef<ViewTransition> m_viewTransition;

    RenderTreeBuilder m_builder;

    // Recycled old renderer style, to avoid a heap allocation per style update.
    std::unique_ptr<Style::ComputedStyle> m_spareStyle;
};

} // namespace WebCore
