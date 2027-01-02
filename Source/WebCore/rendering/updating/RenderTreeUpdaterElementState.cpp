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

#include "config.h"
#include "RenderTreeUpdaterElementState.h"

#include "Document.h"
#include "ElementChildIteratorInlines.h"
#include "ElementInlines.h"
#include "FrameSelection.h"
#include "HTMLAreaElement.h"
#include "HTMLBodyElement.h"
#include "HTMLDataListElement.h"
#include "HTMLFormControlElement.h"
#include "HTMLHRElement.h"
#include "HTMLImageElement.h"
#include "HTMLInputElement.h"
#include "HTMLMapElement.h"
#include "HTMLMeterElement.h"
#include "HTMLNames.h"
#include "HTMLOptGroupElement.h"
#include "HTMLOptionElement.h"
#include "HTMLParserIdioms.h"
#include "HTMLProgressElement.h"
#include "HTMLSelectElement.h"
#include "HTMLSelectedContentElement.h"
#include "HTMLTableCellElement.h"
#include "HTMLTableColElement.h"
#include "HTMLTextAreaElement.h"
#include "HTMLTextFormControlElement.h"
#include "ImageMap.h"
#include "LegacyRenderSVGResourceFilter.h"
#include "LocalFrame.h"
#include "LocalizedStrings.h"
#include "NodeTraversal.h"
#include "PlatformRenderTheme.h"
#include "RenderFrame.h"
#include "RenderImage.h"
#include "RenderListBox.h"
#include "RenderMenuList.h"
#include "RenderMeter.h"
#include "RenderObjectDocument.h"
#include "RenderObjectInlines.h"
#include "RenderObjectTypeSwitch.h"
#include "RenderProgress.h"
#include "RenderSVGResourceFilter.h"
#include "RenderSearchField.h"
#include "RenderSlider.h"
#include "RenderTableCell.h"
#include "RenderTableCol.h"
#include "RenderTextControl.h"
#include "RenderTextControlMultiLine.h"
#include "RenderTextControlSingleLine.h"
#include "RenderTheme.h"
#include "RenderView.h"
#include "RenderWidget.h"
#include "SVGElementTypeHelpers.h"
#include "SVGFilterElement.h"
#include "SVGFilterPrimitiveStandardAttributes.h"
#include "SVGResourceElementClient.h"
#include "SliderThumbElement.h"
#include "SpinButtonElement.h"
#include "StepRange.h"
#include "StyleComputedStyle+GettersInlines.h"
#include "TextControlInnerElements.h"
#include "TypedElementDescendantIteratorInlines.h"

#if ENABLE(MATHML)
#include "MathMLElement.h"
#include "MathMLFractionElement.h"
#include "MathMLMencloseElement.h"
#include "MathMLPaddedElement.h"
#include "MathMLScriptsElement.h"
#include "MathMLSpaceElement.h"
#include "MathMLUnderOverElement.h"
#include "RenderMathMLFraction.h"
#include "RenderMathMLMenclose.h"
#include "RenderMathMLOperator.h"
#include "RenderMathMLPadded.h"
#include "RenderMathMLScripts.h"
#include "RenderMathMLSpace.h"
#include "RenderMathMLUnderOver.h"
#endif

namespace WebCore {

void RenderTreeUpdater::ElementState::update(const Element& element, RenderElement& renderer)
{
    if (updateControl(element, renderer))
        repaintControl(renderer);

    switchOnType(renderer,
        [&](RenderTableCell& tableCell) { updateTableCell(element, tableCell); },
        [&](RenderTableCol& tableCol) { updateTableCol(element, tableCol); },
        [&](RenderProgress& progress) { updateProgress(element, progress); },
        [&](RenderMeter& meter) { updateMeter(element, meter); },
        [&](RenderSlider& slider) { updateSlider(element, slider); },
        [&](RenderImage& image) { updateImage(element, image); },
        [&](RenderSearchField& searchField) {
            updateTextField(element, searchField);
            searchField.setHasResultsDropdown(downcast<HTMLInputElement>(element).maxResults() > 0);
        },
        [&](RenderTextControlSingleLine& textField) { updateTextField(element, textField); },
        [&](RenderTextControlInnerBlock& innerText) { updateTextControlInnerText(element, innerText); },
        [&](RenderTextControlMultiLine& textArea) { updateTextArea(element, textArea); },
        [&](RenderListBox& listBox) { updateListBox(element, listBox); },
        [&](RenderMenuList& menuList) { updateMenuList(element, menuList); },
#if ENABLE(MATHML)
        [](RenderMathMLOperator& mathOperator) { updateMathMLOperator(mathOperator); },
        [&](RenderMathMLSpace& space) { updateMathMLSpace(element, space); },
        [&](RenderMathMLPadded& padded) { updateMathMLPadded(element, padded); },
        [&](RenderMathMLFraction& fraction) { updateMathMLFraction(element, fraction); },
        [&](RenderMathMLUnderOver& underOver) { updateMathMLUnderOver(element, underOver); },
        [&](RenderMathMLScripts& scripts) { updateMathMLScripts(element, scripts); },
        [&](RenderMathMLMenclose& menclose) { updateMathMLMenclose(element, menclose); },
#endif
        [](RenderFrame& frame) {
            frame.edgeInfoChanged();
            updateWidget(frame);
        },
        [](RenderWidget& widget) { updateWidget(widget); },
        [](RenderElement&) { }
    );
}

static bool isFocusedControl(const Element& element)
{
    RefPtr<const Element> focusElement = &element;
    if (RefPtr sliderThumb = dynamicDowncast<SliderThumbElement>(element))
        focusElement = sliderThumb->hostInput();
    if (!focusElement)
        return false;

    Ref document = focusElement->document();
    RefPtr frame = document->frame();
    return focusElement == document->focusedElement() && frame && frame->selection().isFocusedAndActive();
}

static EnumSet<RenderElement::ControlState> controlStates(const Element& element)
{
    using State = RenderElement::ControlState;
    EnumSet<State> states;

    RefPtr spinButton = dynamicDowncast<SpinButtonElement>(element);
    if (element.hovered() && (!spinButton || spinButton->upDownState() != SpinButtonElement::Indeterminate))
        states.add(State::Hovered);
    if (element.active())
        states.add(State::Pressed);
    if (spinButton && spinButton->upDownState() == SpinButtonElement::Up)
        states.add(State::SpinUp);
    if (isFocusedControl(element))
        states.add(State::Focused);
    if (!element.isDisabledFormControl())
        states.add(State::Enabled);
    if (is<HTMLFormControlElement>(element) && !element.matchesReadWritePseudoClass())
        states.add(State::ReadOnly);

    if (RefPtr input = dynamicDowncast<HTMLInputElement>(element)) {
        if (input->matchesCheckedPseudoClass())
            states.add(State::Checked);
        // Radio buttons match :indeterminate when no button in the group is checked. Only checkboxes draw it.
        if (input->isCheckbox() && input->matchesIndeterminatePseudoClass())
            states.add(State::Indeterminate);
        if (input->isPresentingAttachedView())
            states.add(State::Presenting);
        if (input->autofilled() || input->autofilledAndViewable() || input->autofilledAndObscured())
            states.add(State::Autofilled);
        if (input->hasDataList()) {
            states.add(State::ListButton);
            if (RefPtr dataListButton = input->dataListButtonElement(); dataListButton && dataListButton->active())
                states.add(State::ListButtonPressed);
        }
    }
    return states;
}

bool RenderTreeUpdater::ElementState::updateControl(const Element& element, RenderElement& renderer)
{
    bool needsRepaint = updateControlStates(element, renderer);
    needsRepaint |= updateFormControlValues(element, renderer);
    return needsRepaint;
}

void RenderTreeUpdater::ElementState::repaintControl(RenderElement& renderer)
{
    if (renderer.parent() && renderer.style().hasUsedAppearance())
        renderer.repaint();
}

bool RenderTreeUpdater::ElementState::updateFormControlValues(const Element& element, RenderElement& renderer)
{
    RefPtr input = dynamicDowncast<HTMLInputElement>(element);
    if (!input)
        return false;
    if (input->isSwitch()) {
        auto& theme = RenderTheme::singleton();
        return renderer.setSwitchValues({
            .isVisuallyOn = input->isSwitchVisuallyOn(),
            .isHeld = input->isSwitchHeld(),
            .visuallyOnProgress = theme.switchAnimationVisuallyOnDuration() > 0_s ? input->switchAnimationVisuallyOnProgress() : 1,
            .heldProgress = theme.switchAnimationHeldDuration() > 0_s ? input->switchAnimationHeldProgress() : 1,
        });
    }
    if (input->isColorControl()) {
        return renderer.setColorWellValues({ .color = input->valueAsColor() });
    }
    return false;
}

bool RenderTreeUpdater::ElementState::updateControlStates(const Element& element, RenderElement& renderer)
{
    bool needsRepaint = renderer.setControlStates(controlStates(element));

    // Some control states come from another element. Only the element whose state changed is
    // invalidated, so update the dependent renderer here instead of at every change site.
    if (RefPtr input = dynamicDowncast<HTMLInputElement>(element)) {
        // The slider thumb shows the focus of the input.
        if (RefPtr sliderThumb = input->sliderThumbElement()) {
            if (CheckedPtr sliderThumbRenderer = sliderThumb->renderer(); sliderThumbRenderer && sliderThumbRenderer->setControlStates(controlStates(*sliderThumb)))
                repaintControl(*sliderThumbRenderer);
        }
        return needsRepaint;
    }
    // The input shows whether its datalist button is pressed.
    if (RefPtr input = dynamicDowncast<HTMLInputElement>(element.shadowHost()); input && input->dataListButtonElement() == &element) {
        if (CheckedPtr inputRenderer = input->renderer(); inputRenderer && inputRenderer->setControlStates(controlStates(*input)))
            repaintControl(*inputRenderer);
    }
    return needsRepaint;
}

void RenderTreeUpdater::ElementState::linkRenderer(const Element& element, RenderElement& renderer)
{
    linkRootRenderer(element, renderer);
    linkShadowPartRenderer(element, renderer);
}

void RenderTreeUpdater::ElementState::linkRootRenderer(const Element& element, RenderElement& renderer)
{
    Ref document = element.document();
    if (&element == document->documentElement())
        protect(document->renderView())->m_documentElementRenderer = renderer;
    else if (&element == document->body())
        protect(document->renderView())->m_bodyRenderer = renderer;
}

void RenderTreeUpdater::ElementState::linkShadowPartRenderer(const Element& element, RenderElement& renderer)
{
    if (!element.isInUserAgentShadowTree())
        return;
    CheckedPtr box = dynamicDowncast<RenderBox>(renderer);
    if (!box)
        return;

    if (RefPtr input = dynamicDowncast<HTMLInputElement>(element.shadowHost())) {
        if (CheckedPtr slider = dynamicDowncast<RenderSlider>(input->renderer())) {
            if (&element == input->sliderThumbElement())
                slider->setThumbRenderer(*box);
            else if (&element == input->sliderTrackElement())
                slider->setTrackRenderer(*box);
            return;
        }
    }

    RefPtr textControlElement = dynamicDowncast<HTMLTextFormControlElement>(element.shadowHost());
    if (!textControlElement)
        return;
    CheckedPtr textControl = dynamicDowncast<RenderTextControl>(textControlElement->renderer());
    if (!textControl)
        return;

    if (&element == textControlElement->innerTextElement()) {
        textControl->setInnerTextRenderer(downcast<RenderTextControlInnerBlock>(*box));
        return;
    }
    if (&element == textControlElement->placeholderElement()) {
        textControl->setPlaceholderRenderer(*box);
        return;
    }

    RefPtr inputElement = dynamicDowncast<HTMLInputElement>(*textControlElement);
    CheckedPtr textField = dynamicDowncast<RenderTextControlSingleLine>(*textControl);
    if (!inputElement || !textField)
        return;
    if (&element == inputElement->containerElement()) {
        textField->setContainerRenderer(*box);
        return;
    }
    if (&element == inputElement->innerBlockElement()) {
        textField->setInnerBlockRenderer(*box);
        return;
    }
    if (&element == inputElement->autoFillButtonElement()) {
        textField->setAutoFillButtonRenderer(*box);
        return;
    }
    if (&element == inputElement->innerSpinButtonElement()) {
        textField->setSpinButtonRenderer(*box);
        return;
    }

    CheckedPtr searchField = dynamicDowncast<RenderSearchField>(*textField);
    if (!searchField)
        return;
    if (&element == inputElement->resultsButtonElement()) {
        searchField->setResultsButtonRenderer(*box);
        return;
    }
    if (&element == inputElement->cancelButtonElement()) {
        searchField->setCancelButtonRenderer(*box);
        return;
    }
}

void RenderTreeUpdater::ElementState::updateImage(const Element& element, RenderImage& image)
{
    if (RefPtr imageElement = dynamicDowncast<HTMLImageElement>(element)) {
        image.setAltText(imageElement->altText(), imageElement->hasAttributeWithoutSynchronization(HTMLNames::altAttr));
        RefPtr mapElement = imageElement->associatedMapElement();
        RefPtr imageMap = mapElement ? &mapElement->imageMap() : nullptr;
        auto focusRing = imageMapFocusRing(*imageElement, imageMap.get());
        image.setImageMap(WTF::move(imageMap), focusRing);
        return;
    }
    if (RefPtr inputElement = dynamicDowncast<HTMLInputElement>(element)) {
        image.setAltText(inputElement->altText(), false);
        return;
    }
    image.setAltText({ }, false);
}

RefPtr<Element> RenderTreeUpdater::ElementState::elementWithRendererStateDependingOnStyle(const Element& element)
{
    // The image keeps the outline of its focused area for the focus ring.
    if (RefPtr area = dynamicDowncast<HTMLAreaElement>(element); area && area->focused())
        return area->imageElement();
    // A list box paints its options, groups and separators.
    if (isAnyOf<HTMLOptionElement, HTMLOptGroupElement, HTMLHRElement>(element)) {
        if (RefPtr select = HTMLSelectElement::listBoxSelectForContent(element); select && is<RenderListBox>(select->renderer()))
            return select;
    }
    return nullptr;
}

RefPtr<SVGFilterElement> RenderTreeUpdater::ElementState::filterUsingStyle(Element& element)
{
    if (RefPtr filter = dynamicDowncast<SVGFilterElement>(element))
        return filter;
    if (!is<SVGFilterPrimitiveStandardAttributes>(element))
        return nullptr;
    return dynamicDowncast<SVGFilterElement>(element.parentElement());
}

void RenderTreeUpdater::ElementState::filterStyleChanged(SVGFilterElement& filter)
{
    for (Ref primitive : childrenOfType<SVGFilterPrimitiveStandardAttributes>(filter))
        primitive->markFilterEffectForRebuild();
    if (CheckedPtr filterRenderer = dynamicDowncast<LegacyRenderSVGResourceFilter>(filter.renderer())) {
        filterRenderer->markFilterForRebuild();
        filterRenderer->markAllClientLayersForInvalidation();
    } else if (CheckedPtr filterRenderer = dynamicDowncast<RenderSVGResourceFilter>(filter.renderer()))
        filterRenderer->invalidateFilter();
    for (CheckedPtr client : filter.referencingCSSClients()) {
        if (client)
            client->resourceChanged(filter);
    }
}

static RenderListBox::SelectState listBoxSelectState(const HTMLSelectElement& select)
{
    RenderListBox::SelectState state;
    // The open groups, which can be nested when built with the DOM, and the items of their labels.
    Vector<std::pair<Ref<HTMLOptGroupElement>, size_t>> groups;
    for (auto& listItem : select.listItems()) {
        RenderListBox::Item item;
        RefPtr element = listItem;
        item.element = element.get();
        if (RefPtr option = dynamicDowncast<HTMLOptionElement>(element)) {
            item.kind = RenderListBox::Item::Kind::Option;
            item.label = option->textIndentedToRespectGroupLabel();
            item.isSelected = option->selected();
            item.isDisabled = option->isDisabledFormControl();
        } else if (RefPtr optGroup = dynamicDowncast<HTMLOptGroupElement>(element)) {
            item.kind = RenderListBox::Item::Kind::GroupLabel;
            item.label = optGroup->groupLabelText();
            item.isDisabled = optGroup->isDisabledFormControl();
        }
        while (!groups.isEmpty() && (!element || !element->isDescendantOf(groups.last().first)))
            groups.removeLast();
        if (!groups.isEmpty())
            item.groupLabelIndex = groups.last().second;
        if (item.kind == RenderListBox::Item::Kind::GroupLabel)
            groups.append({ downcast<HTMLOptGroupElement>(*element), state.items.size() });

        // A style resolved on demand can change without a render tree update.
        if (CheckedPtr style = element ? element->renderOrDisplayContentsOrNoneStyle() : nullptr) {
            item.hasStyle = true;
            item.isHidden = style->visibility() == Visibility::Hidden || style->isForceHidden();
            item.color = style->visitedDependentColorApplyingColorFilter();
            item.backgroundColor = style->visitedDependentUsedBackgroundColorApplyingColorFilter();
            item.writingMode = style->writingMode();
            item.hasBidiOverride = isOverride(style->unicodeBidi());
            item.textAlign = style->textAlign();
        }
        state.items.append(WTF::move(item));
    }
    state.size = select.size();
    state.allowsNonContiguousSelection = select.allowsNonContiguousSelection();
    state.isDisabled = select.isDisabledFormControl();
    state.isFocused = select.focused();
    state.activeSelectionStartIndex = select.activeSelectionStartListIndex();
    state.activeSelectionEndIndex = select.activeSelectionEndListIndex();
    return state;
}

void RenderTreeUpdater::ElementState::updateListBox(const Element& element, RenderListBox& listBox)
{
    listBox.setSelectState(listBoxSelectState(downcast<HTMLSelectElement>(element)));
}

static bool hasSelectedContent(const ContainerNode& button)
{
    for (RefPtr node = button.firstChild(); node; node = NodeTraversal::next(*node, &button)) {
        if (is<HTMLSelectedContentElement>(*node))
            return true;
    }
    return false;
}

static RenderMenuList::SelectState menuListSelectState(const HTMLSelectElement& select)
{
    RenderMenuList::SelectState state;
    state.isMultiple = select.multiple();

    // A button shows the label of the selected option in place of its selectedcontent elements.
    RefPtr button = select.buttonElement();
    bool appendsOptionLabels = !button || hasSelectedContent(*button);
    if (button)
        state.labels.append(select.buttonLabelText(""_s));
    if (appendsOptionLabels) {
        for (auto& item : select.listItems()) {
            RefPtr option = dynamicDowncast<HTMLOptionElement>(item);
            if (!option)
                continue;
            auto label = option->textIndentedToRespectGroupLabel();
            state.labels.append(button ? select.buttonLabelText(label) : WTF::move(label));
        }
    }

    // https://html.spec.whatwg.org/#width-of-the-select's-labels
    if (state.isMultiple) {
        // A button shows the count in place of its selectedcontent elements, see HTMLSelectElement::buttonText().
        bool countReplacesSelectedContent = select.buttonElement() && select.updatesSelectedContent();
        auto countLabel = [&](unsigned count) {
            auto label = htmlSelectMultipleItems(count);
            if (countReplacesSelectedContent)
                return select.buttonLabelText(label);
            return label;
        };
        state.labelWithoutOptions = countLabel(0);
        // One selected option shows its own label, and with proportional digits any other count can be the widest.
        unsigned optionCount = select.length();
        for (unsigned count = 2; count <= optionCount; ++count)
            state.labels.append(countLabel(count));
    }
    return state;
}

void RenderTreeUpdater::ElementState::updateMenuList(const Element& element, RenderMenuList& menuList)
{
    menuList.setSelectState(menuListSelectState(downcast<HTMLSelectElement>(element)));
}

void RenderTreeUpdater::ElementState::updateWidget(RenderWidget& widget)
{
    if (!widget.parent())
        return;
    // Setting the style again re-evaluates the layer and compositing, which depend on the content frame.
    widget.setStyle(Style::ComputedStyle::cloneIncludingPseudoElements(protect(widget.style())), Style::DifferenceResult::RecompositeLayer);
}

#if ASSERT_ENABLED
bool RenderTreeUpdater::ElementState::listBoxSelectStateIsCurrent(const RenderListBox& listBox)
{
    if (listBox.document().needsStyleRecalc())
        return true;
    return listBox.selectState() == listBoxSelectState(listBox.selectElement());
}

bool RenderTreeUpdater::ElementState::menuListSelectStateIsCurrent(const RenderMenuList& menuList)
{
    if (menuList.document().needsStyleRecalc())
        return true;
    return menuList.m_selectState == menuListSelectState(menuList.selectElement());
}

bool RenderTreeUpdater::ElementState::hasCurrentShadowPartRenderers(const RenderSlider& slider)
{
    Ref input = slider.element();
    auto rendererOf = [](Element* part) {
        return part ? part->renderBox() : nullptr;
    };
    return slider.thumbRenderer() == rendererOf(input->sliderThumbElement()) && slider.trackRenderer() == rendererOf(input->sliderTrackElement());
}

bool RenderTreeUpdater::ElementState::hasCurrentShadowPartRenderers(const RenderTextControl& textControl)
{
    Ref element = textControl.textFormControlElement();
    auto rendererOf = [](Element* part) {
        return part ? part->renderBox() : nullptr;
    };
    if (textControl.innerTextRenderer() != rendererOf(element->innerTextElement().get()) || textControl.placeholderRenderer() != rendererOf(element->placeholderElement()))
        return false;

    CheckedPtr textField = dynamicDowncast<RenderTextControlSingleLine>(textControl);
    if (!textField)
        return true;
    Ref inputElement = downcast<HTMLInputElement>(element);
    if (textField->containerRenderer() != rendererOf(inputElement->containerElement())
        || textField->innerBlockRenderer() != rendererOf(inputElement->innerBlockElement())
        || textField->autoFillButtonRenderer() != rendererOf(inputElement->autoFillButtonElement())
        || textField->spinButtonRenderer() != rendererOf(inputElement->innerSpinButtonElement()))
        return false;

    CheckedPtr searchField = dynamicDowncast<RenderSearchField>(*textField);
    if (!searchField)
        return true;
    return searchField->resultsButtonRenderer() == rendererOf(inputElement->resultsButtonElement())
        && searchField->cancelButtonRenderer() == rendererOf(inputElement->cancelButtonElement());
}
#endif

std::optional<ImageMapFocusRing> RenderTreeUpdater::ElementState::imageMapFocusRing(const HTMLImageElement& imageElement, const ImageMap* imageMap)
{
    if (!imageMap)
        return std::nullopt;
    RefPtr focusedArea = dynamicDowncast<HTMLAreaElement>(imageElement.document().focusedElement());
    if (!focusedArea || focusedArea->imageElement().get() != &imageElement)
        return std::nullopt;
    auto areaIndex = imageMap->areas().findIf([&](auto& area) {
        return area.element == focusedArea.get();
    });
    if (areaIndex == notFound)
        return std::nullopt;
    // A style resolved on demand, by getComputedStyle() for example, can change without a render tree update.
    CheckedPtr style = focusedArea->renderOrDisplayContentsOrNoneStyle();
    if (!style)
        return std::nullopt;
    return ImageMapFocusRing { areaIndex, Style::effectiveOutlineWidth(*style), style->usedZoomForLength() };
}

static MeterPart::GaugeRegion gaugeRegion(HTMLMeterElement::GaugeRegion gaugeRegion)
{
    switch (gaugeRegion) {
    case HTMLMeterElement::GaugeRegion::Optimum:
        return MeterPart::GaugeRegion::Optimum;
    case HTMLMeterElement::GaugeRegion::Suboptimal:
        return MeterPart::GaugeRegion::Suboptimal;
    case HTMLMeterElement::GaugeRegion::EvenLessGood:
        return MeterPart::GaugeRegion::EvenLessGood;
    }
    ASSERT_NOT_REACHED();
    return MeterPart::GaugeRegion::Optimum;
}

void RenderTreeUpdater::ElementState::updateMeter(const Element& element, RenderMeter& meter)
{
    RefPtr meterElement = dynamicDowncast<HTMLMeterElement>(element);
    if (!meterElement)
        return;
    meter.setValues({
        .value = meterElement->value(),
        .minimum = meterElement->min(),
        .maximum = meterElement->max(),
        .valueRatio = meterElement->valueRatio(),
        .gaugeRegion = gaugeRegion(meterElement->gaugeRegion()),
    });
}

void RenderTreeUpdater::ElementState::updateProgress(const Element& element, RenderProgress& progress)
{
    if (RefPtr progressElement = dynamicDowncast<HTMLProgressElement>(element))
        progress.setPosition(progressElement->position());
}

void RenderTreeUpdater::ElementState::updateTableCell(const Element& element, RenderTableCell& tableCell)
{
    if (RefPtr cellElement = dynamicDowncast<HTMLTableCellElement>(element)) {
        tableCell.setSpans(cellElement->colSpan(), cellElement->rowSpan());
        tableCell.setHasNowrapAttribute(cellElement->hasAttributeWithoutSynchronization(HTMLNames::nowrapAttr));
        return;
    }
#if ENABLE(MATHML)
    if (RefPtr mathMLElement = dynamicDowncast<MathMLElement>(element)) {
        tableCell.setSpans(mathMLElement->colSpan(), mathMLElement->rowSpan());
        return;
    }
#endif
}

void RenderTreeUpdater::ElementState::updateTableCol(const Element& element, RenderTableCol& tableCol)
{
    RefPtr colElement = dynamicDowncast<HTMLTableColElement>(element);
    tableCol.setSpan(colElement ? colElement->span() : 1);
}

void RenderTreeUpdater::ElementState::updateTextField(const Element& element, RenderTextControlSingleLine& textField)
{
    Ref inputElement = downcast<HTMLInputElement>(element);
    int sizeInCharacters = 0;
    bool sizeIncludesDecoration = inputElement->sizeShouldIncludeDecoration(sizeInCharacters);
    textField.setSizeInCharacters(std::max(sizeInCharacters, 0), sizeIncludesDecoration);
    textField.setIsNumberField(inputElement->isNumberField());
    textField.setHasAutofillStrongPasswordButton(inputElement->hasAutofillStrongPasswordButton());
}

void RenderTreeUpdater::ElementState::updateTextControlInnerText(const Element& element, RenderTextControlInnerBlock& innerText)
{
    RefPtr inputElement = dynamicDowncast<HTMLInputElement>(element.shadowHost());
    if (!inputElement)
        return;
    innerText.setScreenCaptureProtection(inputElement->requiresLayerForScreenCaptureProtection(), inputElement->shouldHideFromScreenCapture());
    innerText.setIsInStrongPasswordField(inputElement->hasAutofillStrongPasswordButton());
}

void RenderTreeUpdater::ElementState::updateSlider(const Element& element, RenderSlider& slider)
{
    Ref input = downcast<HTMLInputElement>(element);
    // After a type change the renderer is replaced in the same update.
    if (!input->isRangeControl())
        return;
    StepRange stepRange(input->createStepRange(AnyStepHandling::Reject));
    auto value = parseToDecimalForNumberType(input->value(), stepRange.defaultValue());

    RefPtr dataList = input->dataList();
    Vector<double> dataListValues;
    if (dataList) {
        for (Ref option : dataList->suggestions()) {
            if (auto optionValue = input->listOptionValueAsDouble(option))
                dataListValues.append(*optionValue);
        }
    }

    slider.setValues({
        .minimum = input->minimum(),
        .maximum = input->maximum(),
        .value = input->valueAsNumber(),
        .thumbPosition = stepRange.proportionFromValue(stepRange.clampValue(value)).toDouble(),
        .hasDataList = !!dataList,
        .dataListValues = WTF::move(dataListValues),
    });
}

void RenderTreeUpdater::ElementState::updateTextArea(const Element& element, RenderTextControlMultiLine& textArea)
{
    Ref textAreaElement = downcast<HTMLTextAreaElement>(element);
    textArea.setColsAndRows(textAreaElement->cols(), textAreaElement->rows());
}

#if ENABLE(MATHML)
void RenderTreeUpdater::ElementState::updateMathMLOperator(RenderMathMLOperator& mathOperator)
{
    // The constructor builds the operator.
    if (!mathOperator.parent())
        return;
    mathOperator.updateTokenContent();
    mathOperator.resetStretchSize();
    mathOperator.setNeedsLayoutAndInvalidateContentLogicalWidths();
}

void RenderTreeUpdater::ElementState::updateMathMLSpace(const Element& element, RenderMathMLSpace& space)
{
    Ref spaceElement = downcast<MathMLSpaceElement>(element);
    space.setLengths({
        .width = spaceElement->width(),
        .height = spaceElement->height(),
        .depth = spaceElement->depth(),
    });
}

void RenderTreeUpdater::ElementState::updateMathMLPadded(const Element& element, RenderMathMLPadded& padded)
{
    Ref paddedElement = downcast<MathMLPaddedElement>(element);
    padded.setLengths({
        .width = paddedElement->width(),
        .height = paddedElement->height(),
        .depth = paddedElement->depth(),
        .lspace = paddedElement->lspace(),
        .voffset = paddedElement->voffset(),
    });
}

void RenderTreeUpdater::ElementState::updateMathMLFraction(const Element& element, RenderMathMLFraction& fraction)
{
    Ref fractionElement = downcast<MathMLFractionElement>(element);
    fraction.setAttributes({
        .lineThickness = fractionElement->lineThickness(),
        .numeratorAlignment = fractionElement->numeratorAlignment(),
        .denominatorAlignment = fractionElement->denominatorAlignment(),
    });
}

void RenderTreeUpdater::ElementState::updateMathMLScripts(const Element& element, RenderMathMLScripts& scripts)
{
    Ref scriptsElement = downcast<MathMLScriptsElement>(element);
    scripts.setScriptShifts({
        .subscriptShift = scriptsElement->subscriptShift(),
        .superscriptShift = scriptsElement->superscriptShift(),
    });
}

void RenderTreeUpdater::ElementState::updateMathMLUnderOver(const Element& element, RenderMathMLUnderOver& underOver)
{
    Ref underOverElement = downcast<MathMLUnderOverElement>(element);
    underOver.setAccents({
        .accent = underOverElement->accent(),
        .accentUnder = underOverElement->accentUnder(),
    });
}

void RenderTreeUpdater::ElementState::updateMathMLMenclose(const Element& element, RenderMathMLMenclose& menclose)
{
    menclose.setNotationFlags(downcast<MathMLMencloseElement>(element).notationFlags());
}
#endif

} // namespace WebCore
