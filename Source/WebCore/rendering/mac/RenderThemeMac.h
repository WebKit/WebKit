/*
 * Copyright (C) 2005-2025 Apple Inc. All rights reserved.
 * Copyright (C) 2025 Samuel Weinig <sam@webkit.org>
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

#import <wtf/Platform.h>

#if PLATFORM(MAC)

#import <WebCore/RenderThemeCocoa.h>

OBJC_CLASS NSPopUpButtonCell;
OBJC_CLASS WebCoreRenderThemeNotificationObserver;

namespace WebCore {

struct AttachmentLayout;

namespace Style {
class ComputedStyle;
}

class RenderThemeMac final : public RenderThemeCocoa {
public:
    friend NeverDestroyed<RenderThemeMac>;

    // A method asking if the control changes its tint when the window has focus or not.
    bool controlSupportsTints(const RenderElement&) const final;

    // A general method asking if any control tinting is supported at all.
    bool supportsControlTints() const final { return true; }

    void inflateRectForControlRenderer(const RenderElement&, FloatRect&) final;

    bool isControlStyled(const Style::ComputedStyle&) const final;

    bool supportsSelectionForegroundColors(OptionSet<StyleColorOptions>) const final;

    Color platformActiveSelectionBackgroundColor(OptionSet<StyleColorOptions>) const final;
    Color platformActiveSelectionForegroundColor(OptionSet<StyleColorOptions>) const final;
    Color transformSelectionBackgroundColor(const Color&, OptionSet<StyleColorOptions>) const final;
    Color platformInactiveSelectionBackgroundColor(OptionSet<StyleColorOptions>) const final;
    Color platformInactiveSelectionForegroundColor(OptionSet<StyleColorOptions>) const final;
    Color platformActiveListBoxSelectionBackgroundColor(OptionSet<StyleColorOptions>) const final;
    Color platformActiveListBoxSelectionForegroundColor(OptionSet<StyleColorOptions>) const final;
    Color platformInactiveListBoxSelectionBackgroundColor(OptionSet<StyleColorOptions>) const final;
    Color platformInactiveListBoxSelectionForegroundColor(OptionSet<StyleColorOptions>) const final;
    Color platformFocusRingColor(OptionSet<StyleColorOptions>) const final;
    Color platformTextSearchHighlightColor(OptionSet<StyleColorOptions>) const final;
    Color platformAnnotationHighlightBackgroundColor(OptionSet<StyleColorOptions>) const final;
    Color platformDefaultButtonTextColor(OptionSet<StyleColorOptions>) const final;
    Color platformAutocorrectionReplacementMarkerColor(OptionSet<StyleColorOptions>) const final;

    ScrollbarWidth scrollbarWidthStyleForPart(StyleAppearance) final { return ScrollbarWidth::Thin; }

    int minimumMenuListSize(const Style::ComputedStyle&) const final;

    void adjustSliderThumbSize(Style::ComputedStyle&, const Element*) const final;

    NODELETE IntSize sliderTickSize() const final;
    NODELETE int sliderTickOffsetFromTrackCenter() const final;

    Style::PaddingBox platformPopupInternalPaddingBox(const Style::ComputedStyle&, float deviceScaleFactor) const final;
    PopupMenuStyle::Size popupMenuSize(const Style::ComputedStyle&, IntRect&) const final;

    std::optional<FontCascadeDescription> controlFont(StyleAppearance, const FontCascade&, float zoomFactor) const final;
    Style::PaddingBox controlPadding(StyleAppearance, const Style::PaddingBox&, float zoomFactor) const final;
    Style::PreferredSizePair controlSize(StyleAppearance, const FontCascade&, const Style::PreferredSizePair&, float zoomFactor) const final;
    Style::MinimumSizePair minimumControlSize(StyleAppearance, const FontCascade&, const Style::MinimumSizePair&, float zoomFactor) const final;
    Style::LineWidthBox controlBorder(StyleAppearance, const FontCascade&, const Style::LineWidthBox&, float zoomFactor, const Element*) const final;
    NODELETE bool controlRequiresPreWhiteSpace(StyleAppearance) const final;

    bool popsMenuByArrowKeys() const final { return true; }

    FloatSize meterSizeForBounds(const RenderMeter&, const FloatRect&) const final;
    NODELETE bool supportsMeter(StyleAppearance) const final;

    void createColorWellSwatchSubtree(HTMLElement&) final;
    void setColorWellSwatchBackground(HTMLElement&, Color) final;

    IntRect progressBarRectForBounds(const RenderProgress&, const IntRect&) const final;

    // Controls color values returned from platformFocusRingColor(). systemColor() will be used when false.
    NODELETE bool usesTestModeFocusRingColor() const;

    WEBCORE_EXPORT static IconAndSize iconForAttachment(const String& fileExtension, const String& attachmentType, const String& title);
    WEBCORE_EXPORT Color systemColor(CSSValueID, OptionSet<StyleColorOptions>) const final;
    Seconds switchAnimationVisuallyOnDuration() const final { return 300_ms; }
    bool hasSwitchHapticFeedback(SwitchTrigger trigger) const final { return trigger == SwitchTrigger::PointerTracking; }

    bool canPaint(const PaintInfo&, const Settings&, StyleAppearance) const final;
    NODELETE bool canCreateControlPartForRenderer(const RenderElement&) const final;
    NODELETE bool canCreateControlPartForBorderOnly(const RenderElement&) const final;
    NODELETE bool canCreateControlPartForDecorations(const RenderElement&) const final;

    int baselinePosition(const RenderBox&, LayoutUnit borderBoxLogicalHeight) const final;

    bool supportsLargeFormControls() const final;

    void adjustMenuListStyle(Style::ComputedStyle&, const Element*) const final;

    void adjustMenuListButtonStyle(Style::ComputedStyle&, const Element*) const final;

    void adjustSliderTrackStyle(Style::ComputedStyle&, const Element*) const final;

    void adjustSliderThumbStyle(Style::ComputedStyle&, const Element*) const final;

    void adjustSearchFieldStyle(Style::ComputedStyle&, const Element*) const final;

    void adjustSearchFieldCancelButtonStyle(Style::ComputedStyle&, const Element*) const final;

    void adjustSearchFieldDecorationPartStyle(Style::ComputedStyle&, const Element*) const final;

    void adjustSearchFieldResultsDecorationPartStyle(Style::ComputedStyle&, const Element*) const final;

    void adjustSearchFieldResultsButtonStyle(Style::ComputedStyle&, const Element*) const final;

    void adjustListButtonStyle(Style::ComputedStyle&, const Element*) const final;

#if ENABLE(SERVICE_CONTROLS)
    void adjustImageControlsButtonStyle(Style::ComputedStyle&, const Element*) const final;
#endif

#if ENABLE(ATTACHMENT_ELEMENT)
    LayoutSize attachmentIntrinsicSize(const RenderAttachment&) const final;
    bool paintAttachment(const RenderElement&, const PaintInfo&, const IntRect&) final;
#endif

    String fileListNameForWidth(const FileList*, const FontCascade&, int width, bool multipleFilesAllowed) const final;

    NODELETE bool searchFieldShouldAppearAsTextField(const Style::ComputedStyle&, const Settings&) const final;

#if ENABLE(SERVICE_CONTROLS)
    IntSize imageControlsButtonSize() const final;
    bool isImageControlsButton(const Element&) const final;
#endif

private:
    RenderThemeMac();

    NODELETE std::span<const IntSize, 4> menuListSizes() const;
    NODELETE std::span<const IntSize, 4> searchFieldSizes() const;
    NODELETE std::span<const IntSize, 4> cancelButtonSizes() const;
    NODELETE std::span<const IntSize, 4> resultsButtonSizes() const;
    void setSearchFieldSize(Style::ComputedStyle&) const;


    const RetainPtr<WebCoreRenderThemeNotificationObserver> m_notificationObserver;
};

} // namespace WebCore

#endif // PLATFORM(MAC)
