/*
 * Copyright (C) 2012 Google Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "ElementRareData.h"

namespace WebCore {

struct SameSizeAsElementRareData : NodeRareData {
    unsigned short m_childIndex;
    int m_tabIndex;
    uint8_t contentRelevancy;
    uint8_t visibilityAdjustment;
#if ENABLE(CONNECTED_VOLUMETRIC_SCENE)
    bool isVolumetricSceneEstablished;
#endif
    IntPoint savedLayerScrollPosition;
    HashMap<std::optional<Style::PseudoElementIdentifier>, std::unique_ptr<ElementAnimationRareData>> animationRareData;
    HashMap<std::optional<Style::PseudoElementIdentifier>, AtomString> viewTransitionCapture;
    void* pointers[19];
    GCMemberVector<Attr> attrNodeList;
    unsigned attributeCountInElementRealm;
    JSValueInWrappedObject cachedAttributeStyleMap;
    void* intersectionObserverData;
    void* resizeObserverData;
    void* largestContentfulPaintData;
    void* typedOMData[2];
    Markable<LayoutUnit> lastRemembedSize[2];
    ExplicitlySetAttrElementsMap explicitlySetAttrElementsMap;
#if ENABLE(SPATIAL_PORTAL)
    void* spatialPortalController;
#endif
    HashMap<std::optional<Style::PseudoElementIdentifier>, Ref<CSSCalc::RandomCachingKeyMap>> randomCachingKeyMaps;
    WeakPtr<Element, WeakPtrImplWithEventTargetData> invokedPopoverWeakPtr;
    Vector<QualifiedName> dirtyPresentationalHintAttributes;
    Markable<TransformationMatrix> canvasTransform;
};

static_assert(sizeof(ElementRareData) == sizeof(SameSizeAsElementRareData), "ElementRareData should stay small");

} // namespace WebCore
