/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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

#include <WebCore/BoxSides.h>
#include <WebCore/RectEdges.h>
#include <WebCore/StyleScope.h>
#include <wtf/EnumSet.h>

namespace WebCore {

class StyleRuleKeyframes;

namespace Style {

class EnvironmentVariables;
struct AnchorFunctionResolution;

// Style scope for the document tree. Owns the document-level state that is shared
// by all the tree scopes (the document scope and its descendant shadow tree scopes).
class DocumentScope final : public Scope {
    WTF_MAKE_TZONE_ALLOCATED(DocumentScope);
    WTF_OVERRIDE_DELETE_FOR_CHECKED_PTR(DocumentScope);
    friend class Scope;
public:
    explicit DocumentScope(Document&);
    ~DocumentScope();

    void setPreferredStylesheetSetName(const WTF::String&);

    void releaseMemory();

    void evaluateMediaQueriesForViewportChange();
    void evaluateMediaQueriesForAccessibilitySettingsChange();
    void evaluateMediaQueriesForAppearanceChange();

    // This is called when the environment where we intrepret the stylesheets changes (for example switching to printing).
    // The change is assumed to potentially affect all author and user stylesheets including shadow roots.
    WEBCORE_EXPORT void didChangeStyleSheetEnvironment();

    // This is called when extension stylesheets change.
    void didChangeExtensionStyleSheets();

    void clearViewTransitionStyles();
    void addViewTransitionKeyframes(Ref<StyleRuleKeyframes>&&);

    MatchResultCache& matchResultCache() LIFETIME_BOUND;

    EnvironmentVariables& environmentVariables() const LIFETIME_BOUND;

    struct LayoutDependencyUpdateContext {
        WeakHashSet<const Element, WeakPtrImplWithEventTargetData> invalidatedContainers;
        WeakHashSet<const Element, WeakPtrImplWithEventTargetData> invalidatedAnchorPositioned;
#if ENABLE(SMART_IMAGE_RESIZER)
        bool didUpdateForSmartImageResizer { false };
#endif
    };
    bool invalidateForLayoutDependencies(LayoutDependencyUpdateContext&);
    bool invalidateForAnchorDependencies(LayoutDependencyUpdateContext&);
#if ENABLE(SMART_IMAGE_RESIZER)
    void invalidateForSmartImageResizer(LayoutDependencyUpdateContext&, bool& didInvalidate);
#endif

    // The scroll state of a scroll-state query container, snapshotted after layout and used as the
    // input to container query evaluation until the next snapshot.
    // https://drafts.csswg.org/css-conditional-5/#updating-scroll-state
    struct ScrollState {
        // Edges the container can currently be scrolled further toward.
        RectEdges<bool> scrollableEdges { false, false, false, false };
        // Edges the container has been scrolled toward by its most recent delta scroll.
        RectEdges<bool> scrolledDirections { false, false, false, false };

        bool operator==(const ScrollState&) const = default;
    };
    // Runs as part of the snapshot post-layout state steps, invalidating the containers whose state changed.
    void updateScrollStateSnapshots();
    NODELETE ScrollState scrollStateSnapshotFor(const Element&) const;

    AnchorPositionedToAnchorMap& anchorPositionedToAnchorMap() LIFETIME_BOUND { return m_anchorPositionedToAnchorMap; }
    const AnchorPositionedToAnchorMap& anchorPositionedToAnchorMap() const LIFETIME_BOUND { return m_anchorPositionedToAnchorMap; }
    void updateAnchorPositioningStateAfterStyleResolution();

    // Query containers whose descendants the current style resolution pass left unresolved.
    // Style-interleaved layout sizes them without laying out their content.
    void setQueryContainersWithUnresolvedDescendants(WeakHashSet<const Element, WeakPtrImplWithEventTargetData>&& containers) { m_queryContainersWithUnresolvedDescendants = WTF::move(containers); }
    bool isQueryContainerWithUnresolvedDescendants(const Element* element) const { return element && m_queryContainersWithUnresolvedDescendants.contains(*element); }

    std::optional<size_t> lastSuccessfulPositionOptionIndexFor(const Styleable&);
    void setLastSuccessfulPositionOptionIndexMap(HashMap<WeakStyleable, size_t>&&);
    void forgetLastSuccessfulPositionOptionIndex(const Styleable&);

    // Index into position-try-fallbacks of the styleable's current option; nullopt for its original style.
    std::optional<size_t> usedPositionOptionIndexFor(const Styleable&) const;
    void setUsedPositionOptionIndex(const Styleable&, std::optional<size_t>);

    AnchorFunctionResolution anchorFunctionResolutionFor(const Styleable&) const;
    bool hasAnchorFunctionResolutions() const { return !m_styleablesUsingAnchorFunctions.isEmpty() || !m_anchorFunctionScrollCompensatedAxes.isEmpty(); }
    void setAnchorFunctionResolution(const Styleable&, const AnchorFunctionResolution&);

private:
    void createDocumentResolver();

    using ResolverScopes = HashMap<Ref<Resolver>, Vector<WeakPtr<Scope>>>;
    ResolverScopes collectResolverScopes();
    template <typename TestFunction> void evaluateMediaQueries(NOESCAPE const TestFunction&);

    using MediaQueryViewportState = std::tuple<IntSize, float, bool>;
    static MediaQueryViewportState mediaQueryViewportStateForDocument(const Document&);

    bool invalidateForContainerDependencies(LayoutDependencyUpdateContext&);
    bool invalidateForPositionTryFallbacks(LayoutDependencyUpdateContext&);

    WTF::String m_preferredStylesheetSetName;

    RefPtr<RuleSet> m_dynamicViewTransitionsStyle;
    Vector<Ref<StyleRuleKeyframes>> m_viewTransitionKeyframes;

    std::optional<MediaQueryViewportState> m_viewportStateOnPreviousMediaQueryEvaluation;
    WeakHashMap<Element, LayoutSize, WeakPtrImplWithEventTargetData> m_queryContainerDimensionsOnLastUpdate;
    WeakHashMap<Element, ScrollState, WeakPtrImplWithEventTargetData> m_queryContainerScrollStatesOnLastUpdate;

    struct AnchorPosition {
        LayoutRect absoluteRect;
        Vector<LayoutSize, 2> containingBlockSizes;

        bool operator==(const AnchorPosition&) const = default;
    };
    SingleThreadWeakHashMap<const RenderBoxModelObject, AnchorPosition> m_anchorPositionsOnLastUpdate;
    // Stores the last successful position option for each anchor-positioned element.
    // This is recorded when ResizeObserver events are delivered, at Document::updateResizeObservations
    HashMap<WeakStyleable, size_t> m_lastSuccessfulPositionOptionIndexes;
    HashMap<WeakStyleable, size_t> m_usedPositionOptionIndexes;
    HashSet<WeakStyleable> m_styleablesUsingAnchorFunctions;
    HashMap<WeakStyleable, EnumSet<BoxAxis>> m_anchorFunctionScrollCompensatedAxes;

    std::unique_ptr<MatchResultCache> m_matchResultCache;

    const std::unique_ptr<EnvironmentVariables> m_environmentVariables;

    HashMap<ResolverSharingKey, Ref<Resolver>> m_sharedShadowTreeResolvers;

    AnchorPositionedToAnchorMap m_anchorPositionedToAnchorMap;

    WeakHashSet<const Element, WeakPtrImplWithEventTargetData> m_queryContainersWithUnresolvedDescendants;
};

}
}

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::Style::DocumentScope)
    static bool isType(const WebCore::Style::Scope& scope) { return !scope.shadowRoot(); }
SPECIALIZE_TYPE_TRAITS_END()
