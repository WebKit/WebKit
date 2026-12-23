/*
 * Copyright (C) 2024 Apple Inc. All rights reserved.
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

#include "IdentifierTypes.h"
#include "WebPage.h"
#include <WebCore/IntPointHash.h>
#include <WebCore/IntSizeHash.h>
#include <WebCore/ScrollTypes.h>
#include <WebCore/TextManipulationControllerExclusionRule.h>
#include <WebCore/UserActivity.h>
#include <WebCore/VisibleSelection.h>
#include <wtf/text/StringHash.h>

#if PLATFORM(IOS_FAMILY) && ENABLE(UNIFIED_PDF)
#include "PDFDisplayMode.h"
#endif

#if ENABLE(APP_HIGHLIGHTS)
#include <WebCore/AppHighlight.h>
#endif

namespace WebKit {

struct WebPage::Internals {
    WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(WebPage);
#if PLATFORM(IOS_FAMILY)
    WebCore::VisibleSelection storedSelectionForAccessibility { WebCore::VisibleSelection() };
    FocusedElementInformationIdentifier lastFocusedElementInformationIdentifier;
#endif
#if ENABLE(UI_SIDE_COMPOSITING)
    std::optional<TransactionID> lastTransactionIDWithScaleChange;
    std::optional<std::pair<TransactionID, double>> lastLayerTreeTransactionIdAndPageScaleBeforeScalingPage;
#endif
#if PLATFORM(IOS_FAMILY) && ENABLE(UNIFIED_PDF)
    PDFPluginDisplayMode initialPDFDisplayMode { PDFPluginDisplayMode::SinglePageContinuous };
#endif
#if ENABLE(APP_HIGHLIGHTS)
    WebCore::CreateNewGroupForHighlight highlightIsNewGroup { WebCore::CreateNewGroupForHighlight::No };
    WebCore::HighlightRequestOriginatedInApp highlightRequestOriginatedInApp { WebCore::HighlightRequestOriginatedInApp::No };
#endif
    std::optional<WebsitePoliciesData> pendingWebsitePolicies;
    bool pendingContentExtensionsDisabledByReload { false };
    WebCore::ScrollPinningBehavior scrollPinningBehavior { WebCore::ScrollPinningBehavior::DoNotPin };
    mutable EditorStateIdentifier lastEditorStateIdentifier;
    HashMap<WebCore::RegistrableDomain, HashSet<WebCore::RegistrableDomain>> domainsWithPageLevelStorageAccess;
    HashSet<WebCore::RegistrableDomain> loadedSubresourceDomains;
    UserActivity userActivity { "App nap disabled for page due to user activity"_s };
    std::optional<Vector<WebCore::TextManipulationControllerExclusionRule>> textManipulationExclusionRules;
    HashMap<std::pair<WebCore::IntSize, double>, WebCore::IntPoint> dynamicSizeUpdateHistory;
#if ENABLE(ADVANCED_PRIVACY_PROTECTIONS)
    struct LinkDecorationFilteringConditionals {
        HashSet<WebCore::RegistrableDomain> domains;
        Vector<String> paths;
    };
    // Query parameter names are matched case-insensitively (ASCII only)
    HashMap<String, LinkDecorationFilteringConditionals, ASCIICaseInsensitiveHash> linkDecorationFilteringData;
    HashMap<WebCore::RegistrableDomain, HashSet<String>> allowedQueryParametersForAdvancedPrivacyProtections;
    Vector<WebCore::DocumentURLMutationData> documentURLMutationData;
#endif
};

} // namespace WebKit
