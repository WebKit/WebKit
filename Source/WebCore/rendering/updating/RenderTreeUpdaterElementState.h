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

#include "RenderTreeUpdater.h"

namespace WebCore {

class Element;
class HTMLImageElement;
class RenderElement;
class HTMLSelectElement;
class RenderImage;
class RenderListBox;
class RenderMenuList;
class RenderMathMLFraction;
class RenderMathMLMenclose;
class RenderMathMLPadded;
class RenderMathMLScripts;
class RenderMathMLOperator;
class RenderMathMLSpace;
class RenderMathMLUnderOver;
class RenderMeter;
class RenderProgress;
class RenderTableCell;
class RenderTableCol;
class RenderSlider;
class RenderTextControl;
class RenderTextControlMultiLine;
class RenderTextControlInnerBlock;
class RenderTextControlSingleLine;
class RenderWidget;
class SVGFilterElement;
class ImageMap;
struct ImageMapFocusRing;

// Transfers element state that renderers depend on from the DOM to the render tree. Renderers don't read the DOM.
class RenderTreeUpdater::ElementState {
public:
    static void update(const Element&, RenderElement&);
    // Returns whether the change needs a repaint.
    static bool updateControl(const Element&, RenderElement&);
    static void linkRenderer(const Element&, RenderElement&);
    static std::optional<ImageMapFocusRing> imageMapFocusRing(const HTMLImageElement&, const ImageMap*);
    // An element, usually earlier in the tree, whose renderer state is built from the style of the given element.
    static RefPtr<Element> elementWithRendererStateDependingOnStyle(const Element&);
    // A filter whose effects are built with the style of the given element.
    static RefPtr<SVGFilterElement> filterUsingStyle(Element&);
    static void filterStyleChanged(SVGFilterElement&);
#if ASSERT_ENABLED
    // Whether the list box state matches the <select>, unless an update is pending.
    static bool listBoxSelectStateIsCurrent(const RenderListBox&);
    static bool menuListSelectStateIsCurrent(const RenderMenuList&);
    static bool hasCurrentShadowPartRenderers(const RenderTextControl&);
    static bool hasCurrentShadowPartRenderers(const RenderSlider&);
#endif

private:
    static void linkRootRenderer(const Element&, RenderElement&);
    static void linkShadowPartRenderer(const Element&, RenderElement&);
    static bool updateControlStates(const Element&, RenderElement&);
    static bool updateFormControlValues(const Element&, RenderElement&);
    static void repaintControl(RenderElement&);
    static void updateTextField(const Element&, RenderTextControlSingleLine&);
    static void updateTextControlInnerText(const Element&, RenderTextControlInnerBlock&);
    static void updateSlider(const Element&, RenderSlider&);
    static void updateTextArea(const Element&, RenderTextControlMultiLine&);
    static void updateListBox(const Element&, RenderListBox&);
    static void updateMenuList(const Element&, RenderMenuList&);
    static void updateWidget(RenderWidget&);
#if ENABLE(MATHML)
    static void updateMathMLOperator(RenderMathMLOperator&);
    static void updateMathMLSpace(const Element&, RenderMathMLSpace&);
    static void updateMathMLPadded(const Element&, RenderMathMLPadded&);
    static void updateMathMLFraction(const Element&, RenderMathMLFraction&);
    static void updateMathMLScripts(const Element&, RenderMathMLScripts&);
    static void updateMathMLUnderOver(const Element&, RenderMathMLUnderOver&);
    static void updateMathMLMenclose(const Element&, RenderMathMLMenclose&);
#endif
    static void updateImage(const Element&, RenderImage&);
    static void updateMeter(const Element&, RenderMeter&);
    static void updateProgress(const Element&, RenderProgress&);
    static void updateTableCell(const Element&, RenderTableCell&);
    static void updateTableCol(const Element&, RenderTableCol&);
};

} // namespace WebCore
