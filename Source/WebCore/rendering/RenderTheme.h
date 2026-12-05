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

#include <WebCore/ColorHash.h>
#include <WebCore/GraphicsContext.h>
#include <WebCore/PaintInfo.h>
#include <WebCore/PopupMenuStyle.h>
#include <WebCore/ScrollTypes.h>
#include <WebCore/StyleColor.h>
#include <WebCore/StyleMinimumSize.h>
#include <WebCore/StylePreferredSize.h>
#include <WebCore/SwitchTrigger.h>
#include <WebCore/ThemeTypes.h>
#include <wtf/HashMap.h>

namespace WebCore {

enum class DocumentMarkerLineStyleMode : uint8_t;

struct AttachmentLayout;
struct BorderData;
class Element;
class FileList;
class HTMLElement;
class HTMLInputElement;
class HTMLMediaElement;
class HTMLMeterElement;
class Icon;
class NativeImage;
class Page;
class RenderAttachment;
class RenderBox;
class RenderElement;
class RenderMeter;
class RenderProgress;
class Settings;

#if PLATFORM(MAC)
class RenderThemeMac;
#elif PLATFORM(IOS_FAMILY)
class RenderThemeIOS;
#elif USE(THEME_ADWAITA)
class RenderThemeAdwaita;
#elif PLATFORM(PLAYSTATION)
class RenderThemePlayStation;
#endif

template<typename> struct MinimallySerializingSpaceSeparatedRectEdges;

namespace Style {
class ComputedStyle;
struct LineWidth;
struct PaddingEdge;
using LineWidthBox = MinimallySerializingSpaceSeparatedRectEdges<LineWidth>;
using PaddingBox = MinimallySerializingSpaceSeparatedRectEdges<PaddingEdge>;
}

class RenderTheme {
protected:
    RenderTheme();
    virtual ~RenderTheme();

public:
    // This function is to be implemented in platform-specific theme implementations to hand back the
    // appropriate platform theme.
#if PLATFORM(MAC)
    WEBCORE_EXPORT static RenderThemeMac& singleton();
#elif PLATFORM(IOS_FAMILY)
    WEBCORE_EXPORT static RenderThemeIOS& singleton();
#elif USE(THEME_ADWAITA)
    WEBCORE_EXPORT static RenderThemeAdwaita& singleton();
#elif PLATFORM(PLAYSTATION)
    WEBCORE_EXPORT static RenderThemePlayStation& singleton();
#else
    WEBCORE_EXPORT static RenderTheme& singleton();
#endif

    virtual void purgeCaches();

    // This method is called whenever style has been computed for an element and the appearance
    // property has been set to a value other than "none".  The theme should map in all of the appropriate
    // metrics and defaults given the contents of the style.  This includes sophisticated operations like
    // selection of control size based off the font, the disabling of appearance when CSS properties that
    // disable native appearance are set, or if the appearance is not supported by the theme.
    void adjustStyle(Style::ComputedStyle&, const Style::ComputedStyle& parentStyle, const Element*);

    virtual bool canCreateControlPartForRenderer(const RenderElement&) const { return false; }
    virtual bool canCreateControlPartForBorderOnly(const RenderElement&) const { return false; }
    virtual bool canCreateControlPartForDecorations(const RenderElement&) const { return false; }
    RefPtr<ControlPart> createControlPart(const RenderElement&) const;

    void updateControlPartForRenderer(ControlPart&, const RenderElement&) const;

    // These methods are called to paint the widget as a background of the RenderElement. A widget's foreground, e.g., the
    // text of a button, is always rendered by the engine itself. The boolean return value indicates
    // whether the CSS border/background should also be painted.
    bool paint(const RenderBox&, ControlPart&, const PaintInfo&, const LayoutRect&);
    bool paint(const RenderBox&, const PaintInfo&, const LayoutRect&);
    
    bool paintBorderOnly(const RenderBox&, const PaintInfo&);
    void paintDecorations(const RenderBox&, const PaintInfo&, const LayoutRect&);

    // The remaining methods should be implemented by the platform-specific portion of the theme, e.g.,
    // RenderThemeMac.cpp for macOS.

    virtual String extraDefaultStyleSheet() { return String(); }
#if ENABLE(VIDEO)
    virtual Vector<String, 4> mediaControlsStyleSheets(const HTMLMediaElement&) { return { }; }
    virtual Vector<String, 2> mediaControlsScripts() { return { }; }
    virtual RefPtr<FragmentedSharedBuffer> mediaControlsImageDataForIconNameAndType(const String&, const String&) { return nullptr; }
    virtual String mediaControlsBase64StringForIconNameAndType(const String&, const String&) { return String(); }
    virtual String mediaControlsFormattedStringForDuration(double) { return String(); }
    virtual String youTubeQuirkScript() { return { }; }
    virtual String cnnQuirkScript() { return { }; }
#endif // ENABLE(VIDEO)
#if ENABLE(ATTACHMENT_ELEMENT)
    virtual String attachmentStyleSheet() const;
#endif

    virtual LayoutRect adjustedPaintRect(const RenderBox&, const LayoutRect& paintRect) const { return paintRect; }

    // A method to obtain the baseline position for a "leaf" control.  This will only be used if a baseline
    // position cannot be determined by examining child content. Checkboxes and radio buttons are examples of
    // controls that need to do this. From the border box block size of the box, which its formatting context may give it before the box has it.
    virtual int baselinePosition(const RenderBox&, LayoutUnit borderBoxLogicalHeight) const;

    // A method for asking if a control is a container or not.  Leaf controls have to have some special behavior (like
    // the baseline position API above).
    NODELETE bool isControlContainer(StyleAppearance) const;

    // A method asking if the control changes its tint when the window has focus or not.
    virtual bool controlSupportsTints(const RenderElement&) const { return false; }

    // Whether or not the control has been styled enough by the author to disable the native appearance.
    virtual bool isControlStyled(const Style::ComputedStyle&) const;

    // A general method asking if any control tinting is supported at all.
    virtual bool supportsControlTints() const { return false; }

    // Some controls may spill out of their containers (e.g., the check on a macOS checkbox). When these controls repaint,
    // the theme needs to communicate this inflated rect to the engine so that it can invalidate the whole control.
    virtual void inflateRectForControlRenderer(const RenderElement&, FloatRect&) { }
    virtual void adjustRepaintRect(const RenderBox&, FloatRect&) { }

    // A method asking if the theme is able to draw the focus ring.
    NODELETE virtual bool supportsFocusRing(const RenderElement&, const Style::ComputedStyle&) const;

    // A method asking if the theme's controls actually care about redrawing when hovered.
    virtual bool supportsHover() const { return false; }

    virtual bool supportsBoxShadow(const Style::ComputedStyle&) const { return false; }

    bool useFormSemanticContext() const { return m_useFormSemanticContext; }
    void setUseFormSemanticContext(bool value) { m_useFormSemanticContext = value; }
    virtual bool supportsLargeFormControls() const { return false; }

    virtual bool searchFieldShouldAppearAsTextField(const Style::ComputedStyle&, const Settings&) const { return false; }

    // Text selection colors.
    WEBCORE_EXPORT Color activeSelectionBackgroundColor(OptionSet<StyleColorOptions>) const;
    WEBCORE_EXPORT Color inactiveSelectionBackgroundColor(OptionSet<StyleColorOptions>) const;
    virtual Color transformSelectionBackgroundColor(const Color&, OptionSet<StyleColorOptions>) const;
    Color activeSelectionForegroundColor(OptionSet<StyleColorOptions>) const;
    Color inactiveSelectionForegroundColor(OptionSet<StyleColorOptions>) const;

    // List box selection colors
    WEBCORE_EXPORT Color activeListBoxSelectionBackgroundColor(OptionSet<StyleColorOptions>) const;
    WEBCORE_EXPORT Color activeListBoxSelectionForegroundColor(OptionSet<StyleColorOptions>) const;
    Color inactiveListBoxSelectionBackgroundColor(OptionSet<StyleColorOptions>) const;
    Color inactiveListBoxSelectionForegroundColor(OptionSet<StyleColorOptions>) const;

    // Highlighting color for search matches.
    Color textSearchHighlightColor(OptionSet<StyleColorOptions>) const;

    // Default highlighting color for app highlights.
    Color annotationHighlightBackgroundColor(OptionSet<StyleColorOptions>) const;
    Color annotationHighlightForegroundColor(OptionSet<StyleColorOptions>) const;

    Color defaultButtonTextColor(OptionSet<StyleColorOptions>) const;

    Color datePlaceholderTextColor(const Color& textColor, const Color& backgroundColor) const;

    WEBCORE_EXPORT Color documentMarkerLineColor(const RenderText&, DocumentMarkerLineStyleMode) const;

    WEBCORE_EXPORT Color focusRingColor(OptionSet<StyleColorOptions>) const;
    virtual Color platformFocusRingColor(OptionSet<StyleColorOptions>) const { return Color::black; }

    // On iOS, this matches [UIFocusRingStyle borderThickness] and on macOS this matches AppKit.
    virtual float platformFocusRingWidth() const { return 3; }

#if ENABLE(CSS_TAP_HIGHLIGHT_COLOR)
    static Color tapHighlightColor();
    WEBCORE_EXPORT virtual Color platformTapHighlightColor() const;
#endif
    virtual void platformColorsDidChange();

    virtual std::optional<Seconds> caretBlinkInterval() const { return { 500_ms }; }

    // System fonts and colors for CSS.
    virtual Color systemColor(CSSValueID, OptionSet<StyleColorOptions>) const;

    virtual int minimumMenuListSize(const Style::ComputedStyle&) const { return 0; }

    virtual void adjustSliderThumbSize(Style::ComputedStyle&, const Element*) const { }

    Style::PaddingBox popupInternalPaddingBox(const Style::ComputedStyle&, float deviceScaleFactor) const;
    virtual PopupMenuStyle::Size popupMenuSize(const Style::ComputedStyle&, IntRect&) const { return PopupMenuStyle::Size::Normal; }

    virtual ScrollbarWidth scrollbarWidthStyleForPart(StyleAppearance) { return ScrollbarWidth::Auto; }

    virtual Seconds animationRepeatIntervalForProgressBar(const RenderProgress&) const { return 0_s; }
    virtual Seconds animationDurationForProgressBar() const { return 0_s; }
    virtual IntRect progressBarRectForBounds(const RenderProgress&, const IntRect& bounds) const { return bounds; }

    virtual FloatSize meterSizeForBounds(const RenderMeter&, const FloatRect&) const;
    virtual bool supportsMeter(StyleAppearance) const { return false; }

    // Returns the threshold distance for snapping to a slider tick mark.
    virtual LayoutUnit sliderTickSnappingThreshold() const { return 0; }
    // Returns size of one slider tick mark for a horizontal track.
    // For vertical tracks we rotate it and use it. i.e. Width is always length along the track.
    virtual IntSize sliderTickSize() const { return IntSize(); };
    // Returns the distance of slider tick origin from the slider track center.
    virtual int sliderTickOffsetFromTrackCenter() const { return 0; };
    virtual void paintSliderTicks(const RenderElement&, const PaintInfo&, const FloatRect&);

    virtual bool shouldHaveSpinButton(const HTMLInputElement&) const;
    virtual bool shouldHaveCapsLockIndicator(const HTMLInputElement&) const { return false; }

    virtual void createColorWellSwatchSubtree(HTMLElement&) { }
    virtual void setColorWellSwatchBackground(HTMLElement&, Color);

    // Functions for <select> elements.
    virtual bool popsMenuByArrowKeys() const { return false; }
    virtual bool popsMenuBySpaceOrReturn() const { return false; }

    virtual String fileListDefaultLabel(bool multipleFilesAllowed) const;
    virtual String fileListNameForWidth(const FileList*, const FontCascade&, int width, bool multipleFilesAllowed) const;

    enum class FileUploadDecorations : bool { SingleFile, MultipleFiles };
    virtual void paintFileUploadIconDecorations(const RenderElement& /*inputRenderer*/, const RenderElement& /*buttonRenderer*/, const PaintInfo&, const FloatRect&, Icon*, FileUploadDecorations) { }
    
#if ENABLE(SERVICE_CONTROLS)
    virtual IntSize imageControlsButtonSize() const { return IntSize(); }
#endif

#if ENABLE(ATTACHMENT_ELEMENT)
    virtual LayoutSize attachmentIntrinsicSize(const RenderAttachment&) const { return LayoutSize(); }
    virtual int attachmentBaseline(const RenderAttachment&) const { return -1; }
    virtual bool attachmentShouldAllowWidthToShrink(const RenderAttachment&) const { return false; }
#endif

    enum class InnerSpinButtonLayout { Vertical, HorizontalUpLeft, HorizontalUpRight };
    virtual InnerSpinButtonLayout innerSpinButtonLayout(const RenderElement&) const { return InnerSpinButtonLayout::Vertical; }

#if USE(SYSTEM_PREVIEW)
    virtual void paintSystemPreviewBadge(RefPtr<NativeImage>&&, const PaintInfo&, const FloatRect&);
    virtual void paintSystemPreviewBadge(const PaintInfo&, const FloatRect&);
#endif
    virtual Seconds switchAnimationVisuallyOnDuration() const { return 0_s; }
    virtual Seconds switchAnimationHeldDuration() const { return 0_s; }
    float switchPointerTrackingMagnitudeProportion() const { return 0.4f; }
    virtual bool hasSwitchHapticFeedback(SwitchTrigger) const { return false; }
    OptionSet<ControlStyle::State> extractControlStyleStatesForRenderer(const RenderObject&) const;

    virtual void paintPlatformResizer(const RenderLayerModelObject&, GraphicsContext&, const LayoutRect&);
    virtual void paintPlatformResizerFrame(const RenderLayerModelObject&, GraphicsContext&, const LayoutRect&);

    static bool hasAppearanceForElementTypeFromUAStyle(const Element&);

    virtual void adjustTextControlInnerContainerStyle(Style::ComputedStyle&, const Style::ComputedStyle&, const Element*) const { }
    virtual void adjustTextControlInnerPlaceholderStyle(Style::ComputedStyle&, const Style::ComputedStyle&, const Element*) const { }
    virtual void adjustTextControlInnerTextStyle(Style::ComputedStyle&, const Style::ComputedStyle&, const Element*) const { }

    virtual Color submitButtonTextColor(const RenderText&) const { return Color::black; }

    virtual bool mayNeedBleedAvoidance(const Style::ComputedStyle&) const { return true; }

    virtual float adjustedMaximumLogicalWidthForControl(const Style::ComputedStyle&, const Element&, float maximumLogicalWidth) const { return maximumLogicalWidth; }

    // The size here is in zoomed coordinates already. If a new size is returned, it also needs to be in zoomed coordinates.
    virtual Style::PreferredSizePair controlSize(StyleAppearance, const FontCascade&, const Style::PreferredSizePair&, float zoomFactor) const;

protected:
    ControlStyle extractControlStyleForRenderer(const RenderElement&) const;

    virtual bool canPaint(const PaintInfo&, const Settings&, StyleAppearance) const { return true; }

    // The platform selection color.
    virtual Color platformActiveSelectionBackgroundColor(OptionSet<StyleColorOptions>) const;
    virtual Color platformInactiveSelectionBackgroundColor(OptionSet<StyleColorOptions>) const;
    virtual Color platformActiveSelectionForegroundColor(OptionSet<StyleColorOptions>) const;
    virtual Color platformInactiveSelectionForegroundColor(OptionSet<StyleColorOptions>) const;

    virtual Color platformActiveListBoxSelectionBackgroundColor(OptionSet<StyleColorOptions>) const;
    virtual Color platformInactiveListBoxSelectionBackgroundColor(OptionSet<StyleColorOptions>) const;
    virtual Color platformActiveListBoxSelectionForegroundColor(OptionSet<StyleColorOptions>) const;
    virtual Color platformInactiveListBoxSelectionForegroundColor(OptionSet<StyleColorOptions>) const;

    virtual Color platformTextSearchHighlightColor(OptionSet<StyleColorOptions>) const;
    virtual Color platformAnnotationHighlightBackgroundColor(OptionSet<StyleColorOptions>) const;

    virtual Color platformDefaultButtonTextColor(OptionSet<StyleColorOptions>) const;

    virtual Color platformSpellingMarkerColor(OptionSet<StyleColorOptions>) const;
    virtual Color platformDictationAlternativesMarkerColor(OptionSet<StyleColorOptions>) const;
    virtual Color platformAutocorrectionReplacementMarkerColor(OptionSet<StyleColorOptions>) const;
    virtual Color platformGrammarMarkerColor(OptionSet<StyleColorOptions>) const;

    virtual bool supportsSelectionForegroundColors(OptionSet<StyleColorOptions>) const { return true; }
    virtual bool supportsListBoxSelectionForegroundColors(OptionSet<StyleColorOptions>) const { return true; }

    virtual void adjustControlBorderRadius(Style::ComputedStyle&, const Element&) const;

    // Methods for each appearance value.
    virtual void adjustCheckboxStyle(Style::ComputedStyle&, const Element*) const;
    virtual bool paintCheckbox(const RenderElement&, const PaintInfo&, const FloatRect&) { return true; }

    virtual void adjustRadioStyle(Style::ComputedStyle&, const Element*) const;
    virtual bool paintRadio(const RenderElement&, const PaintInfo&, const FloatRect&) { return true; }

    virtual void adjustButtonStyle(Style::ComputedStyle&, const Element*) const;
    virtual bool paintButton(const RenderElement&, const PaintInfo&, const FloatRect&) { return true; }

    virtual void adjustColorWellStyle(Style::ComputedStyle&, const Element*) const;
    virtual bool paintColorWell(const RenderElement&, const PaintInfo&, const FloatRect&) { return true; }
    virtual void paintColorWellDecorations(const RenderElement&, const PaintInfo&, const FloatRect&) { }

    virtual void adjustColorWellSwatchStyle(Style::ComputedStyle&, const Element*) const { }
    virtual void adjustColorWellSwatchOverlayStyle(Style::ComputedStyle&, const Element*) const { }
    virtual void adjustColorWellSwatchWrapperStyle(Style::ComputedStyle&, const Element*) const { }
    virtual bool paintColorWellSwatch(const RenderElement&, const PaintInfo&, const FloatRect&) { return true; }

    virtual void adjustInnerSpinButtonStyle(Style::ComputedStyle&, const Element*) const;
    virtual bool paintInnerSpinButton(const RenderElement&, const PaintInfo&, const FloatRect&) { return true; }

    virtual void adjustTextFieldStyle(Style::ComputedStyle&, const Element*) const { }
    virtual bool paintTextField(const RenderElement&, const PaintInfo&, const FloatRect&) { return true; }
    virtual void paintTextFieldDecorations(const RenderBox&, const PaintInfo&, const FloatRect&) { }

    virtual void adjustTextAreaStyle(Style::ComputedStyle&, const Element*) const { }
    virtual bool paintTextArea(const RenderElement&, const PaintInfo&, const FloatRect&) { return true; }
    virtual void paintTextAreaDecorations(const RenderBox&, const PaintInfo&, const FloatRect&) { }

    virtual void adjustMenuListStyle(Style::ComputedStyle&, const Element*) const;
    virtual bool paintMenuList(const RenderElement&, const PaintInfo&, const FloatRect&) { return true; }
    virtual void paintMenuListDecorations(const RenderElement&, const PaintInfo&, const FloatRect&) { }

    virtual void adjustMenuListButtonStyle(Style::ComputedStyle&, const Element*) const { }
    virtual void paintMenuListButtonDecorations(const RenderBox&, const PaintInfo&, const FloatRect&) { }
    virtual bool paintMenuListButton(const RenderElement&, const PaintInfo&, const FloatRect&) { return true; }

    virtual void adjustMeterStyle(Style::ComputedStyle&, const Element*) const;
    virtual bool paintMeter(const RenderElement&, const PaintInfo&, const FloatRect&) { return true; }

#if ENABLE(APPLE_PAY)
    virtual void adjustApplePayButtonStyle(Style::ComputedStyle&, const Element*) const { }
#endif

#if ENABLE(ATTACHMENT_ELEMENT)
    virtual bool paintAttachment(const RenderElement&, const PaintInfo&, const IntRect&) { return false; }
    virtual void paintAttachmentText(GraphicsContext&, AttachmentLayout*) { }
#endif

    virtual void adjustListButtonStyle(Style::ComputedStyle&, const Element*) const { }
    virtual bool paintListButton(const RenderElement&, const PaintInfo&, const FloatRect&) { return true; }
    
#if ENABLE(SERVICE_CONTROLS)
    virtual void adjustImageControlsButtonStyle(Style::ComputedStyle&, const Element*) const { }
    virtual bool paintImageControlsButton(const RenderElement&, const PaintInfo&, const IntRect&) { return true; }
    virtual bool isImageControlsButton(const Element&) const { return false; }
#endif

    virtual void adjustProgressBarStyle(Style::ComputedStyle&, const Element*) const { }
    virtual bool paintProgressBar(const RenderElement&, const PaintInfo&, const FloatRect&) { return true; }

    virtual void adjustSliderTrackStyle(Style::ComputedStyle&, const Element*) const { }
    virtual bool paintSliderTrack(const RenderElement&, const PaintInfo&, const FloatRect&) { return true; }

    virtual void adjustSliderThumbStyle(Style::ComputedStyle&, const Element*) const;
    virtual bool paintSliderThumb(const RenderElement&, const PaintInfo&, const FloatRect&) { return true; }

    virtual void adjustSearchFieldStyle(Style::ComputedStyle&, const Element*) const { }
    virtual bool paintSearchField(const RenderElement&, const PaintInfo&, const FloatRect&) { return true; }
    virtual void paintSearchFieldDecorations(const RenderBox&, const PaintInfo&, const FloatRect&) { }

    virtual void adjustSearchFieldCancelButtonStyle(Style::ComputedStyle&, const Element*) const { }
    virtual bool paintSearchFieldCancelButton(const RenderBox&, const PaintInfo&, const FloatRect&) { return true; }

    virtual void adjustSearchFieldDecorationPartStyle(Style::ComputedStyle&, const Element*) const { }
    virtual bool paintSearchFieldDecorationPart(const RenderElement&, const PaintInfo&, const FloatRect&) { return true; }

    virtual void adjustSearchFieldResultsDecorationPartStyle(Style::ComputedStyle&, const Element*) const { }
    virtual bool paintSearchFieldResultsDecorationPart(const RenderBox&, const PaintInfo&, const FloatRect&) { return true; }

    virtual void adjustSearchFieldResultsButtonStyle(Style::ComputedStyle&, const Element*) const { }
    virtual bool paintSearchFieldResultsButton(const RenderBox&, const PaintInfo&, const FloatRect&) { return true; }

    virtual void adjustSwitchStyle(Style::ComputedStyle&, const Element*) const;
    virtual bool paintSwitch(const RenderElement&, const PaintInfo&, const FloatRect&) { return true; }

    // The font description result should have a zoomed font size.
    virtual std::optional<FontCascadeDescription> controlFont(StyleAppearance, const FontCascade&, float) const;

    virtual Style::PaddingBox platformPopupInternalPaddingBox(const Style::ComputedStyle&, float deviceScaleFactor) const;

    virtual Style::PaddingBox controlPadding(StyleAppearance, const Style::PaddingBox&, float zoomFactor) const;

    // Returns the minimum size for a control in zoomed coordinates.
    Style::MinimumSizePair minimumControlSize(StyleAppearance, const FontCascade&, const Style::MinimumSizePair&, const Style::PreferredSizePair&, float zoomFactor) const;

    // Allows the theme to modify the existing border.
    virtual Style::LineWidthBox controlBorder(StyleAppearance, const FontCascade&, const Style::LineWidthBox& zoomedBox, float zoomFactor, const Element*) const;

    // Whether or not whitespace: pre should be forced on always.
    virtual bool controlRequiresPreWhiteSpace(StyleAppearance) const { return false; }

    // Used when we want to set computed style on a form control. Before Evaluation Time Zoom, we were
    // setting the zoomed size on the computed style. In order to make sure this behavior remains if
    // the flag is off, we return the used zoom value, which was being used before, when the flag
    // is disabled and 1.0f when it is enabled so that we do not modify the value.
    NODELETE float usedZoomForComputedStyle(const Style::ComputedStyle&) const;

private:
    OptionSet<ControlStyle::State> extractControlStyleStatesForRendererInternal(const RenderElement&) const;

    void adjustButtonOrCheckboxOrColorWellOrInnerSpinButtonOrRadioStyle(Style::ComputedStyle&, const Element*) const;

public:
    NODELETE bool isWindowActive(const RenderElement&) const;
    NODELETE bool isChecked(const RenderElement&) const;
    bool isIndeterminate(const RenderElement&) const;
    bool isEnabled(const RenderElement&) const;
    bool isFocused(const RenderElement&) const;
    bool isPressed(const RenderElement&) const;
    bool isSpinUpButtonPartPressed(const RenderElement&) const;
    bool isHovered(const RenderElement&) const;
    NODELETE bool isSpinUpButtonPartHovered(const RenderElement&) const;
    NODELETE bool isPresenting(const RenderElement&) const;
    bool isReadOnlyControl(const RenderElement&) const;
    NODELETE bool isDefault(const RenderElement&) const;
    bool hasListButton(const RenderElement&) const;
    bool hasListButtonPressed(const RenderElement&) const;

protected:
    struct ColorCache {
        HashMap<CSSValueID, Color> systemStyleColors;

        Color systemLinkColor;
        Color systemActiveLinkColor;
        Color systemVisitedLinkColor;
        Color systemFocusRingColor;
        Color systemControlAccentColor;

        Color activeSelectionBackgroundColor;
        Color inactiveSelectionBackgroundColor;
        Color activeSelectionForegroundColor;
        Color inactiveSelectionForegroundColor;

        Color activeListBoxSelectionBackgroundColor;
        Color inactiveListBoxSelectionBackgroundColor;
        Color activeListBoxSelectionForegroundColor;
        Color inactiveListBoxSelectionForegroundColor;

        Color textSearchHighlightColor;
        Color annotationHighlightBackgroundColor;
        Color annotationHighlightForegroundColor;

        Color defaultButtonTextColor;
        Color defaultSubmitButtonTextColor;

        Color spellingMarkerColor;
        Color dictationAlternativesMarkerColor;
        Color autocorrectionReplacementMarkerColor;
        Color grammarMarkerColor;
    };

    virtual ColorCache& colorCache(OptionSet<StyleColorOptions>) const;

    virtual Color autocorrectionReplacementMarkerColor(const RenderText&) const;

    virtual Style::MinimumSizePair minimumControlSize(StyleAppearance, const FontCascade&, const Style::MinimumSizePair&, float zoomFactor) const;

private:
    StyleAppearance autoAppearanceForElement(Style::ComputedStyle&, const Element*) const;
    StyleAppearance adjustAppearanceForElement(Style::ComputedStyle&, const Style::ComputedStyle& parentStyle, const Element*, StyleAppearance) const;
    void adjustStyleForAppearance(Style::ComputedStyle&, StyleAppearance, const Element*) const;

    Color spellingMarkerColor(OptionSet<StyleColorOptions>) const;
    Color dictationAlternativesMarkerColor(OptionSet<StyleColorOptions>) const;
    Color grammarMarkerColor(OptionSet<StyleColorOptions>) const;

    mutable HashMap<uint8_t, ColorCache> m_colorCacheMap;

    bool m_useFormSemanticContext { false };
};

} // namespace WebCore
