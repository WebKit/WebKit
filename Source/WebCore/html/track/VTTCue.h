/*
 * Copyright (C) 2011, 2013 Google Inc. All rights reserved.
 * Copyright (C) 2012-2026 Apple Inc. All rights reserved.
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

#pragma once

#if ENABLE(VIDEO)

#include <WebCore/CSSValueKeywords.h>
#include <WebCore/DocumentFragment.h>
#include <WebCore/GCMember.h>
#include <WebCore/HTMLDivElement.h>
#include <WebCore/HTMLElement.h>
#include <WebCore/SpeechSynthesisUtterance.h>
#include <WebCore/TextTrackCue.h>
#include <WebCore/VTTRegion.h>
#include <wtf/LoggerHelper.h>
#include <wtf/TypeCasts.h>

namespace WebCore {

class HTMLSpanElement;
class VTTCue;
class VTTScanner;
class WebVTTCueData;

enum class VTTDirectionSetting : uint8_t {
    Horizontal,
    VerticalGrowingLeft,
    VerticalGrowingRight,

    // IDL equivalents:
    EmptyString = Horizontal,
    Rl = VerticalGrowingLeft,
    Lr = VerticalGrowingRight,

    // For static-assert convenience.
    MaxValue = VerticalGrowingRight,
};

enum class VTTLineAlignSetting : uint8_t {
    Start,
    Center,
    End,
};

enum class VTTPositionAlignSetting : uint8_t {
    LineLeft,
    Center,
    LineRight,
    Auto,
};

enum class VTTAlignSetting : uint8_t {
    Start,
    Center,
    End,
    Left,
    Right,

    // For static-assert convenience.
    MaxValue = Right,
};

// ----------------------------

class VTTCueBox : public TextTrackCueBox {
    WEBCORE_MAKE_NODE_ALLOCATED(VTTCueBox);
public:
    static VTTCueBox& create(Document&, VTTCue&);

    void applyCSSProperties() override;
    void applyCSSPropertiesWithRegion();

protected:
    VTTCueBox(Document&, VTTCue&);

    RenderPtr<RenderElement> createElementRenderer(UniqueRef<Style::ComputedStyle>&&, const RenderTreePosition&) final;
};

// ----------------------------

class VTTCue
    : public TextTrackCue
#if !RELEASE_LOG_DISABLED
    , private LoggerHelper
#endif
{
    WEBCORE_MAKE_GC_ALLOCATED(VTTCue);
public:
    static ExceptionOr<Ref<VTTCue>> create(Document&, double start, double end, String&& content);
    static Ref<VTTCue> create(Document&, Ref<WebVTTCueData>&&);

    virtual ~VTTCue();

    // GC thread (bound into s_gcTypeInfo). Reads only zero-valid fields.
    template<typename Visitor> void visitGCMembers(Visitor& visitor) const
    {
        TextTrackCue::visitGCMembers(visitor);
        m_region.visit(visitor, *this);
        // The cue's private DOM (see TextTrackCue::visitGCMembers()).
        m_webVTTNodeTree.visit(visitor, *this);
        m_cueHighlightBox.visit(visitor, *this);
        m_cueBackdropBox.visit(visitor, *this);
        m_displayTree.visit(visitor, *this);
    }

    enum AutoKeyword { Auto };
    using LineAndPositionSetting = Variant<double, AutoKeyword>;

    using DirectionSetting = VTTDirectionSetting;
    static constexpr size_t DirectionSettingCount = static_cast<size_t>(DirectionSetting::VerticalGrowingRight) + 1;

    using LineAlignSetting = VTTLineAlignSetting;
    static constexpr size_t LineAlignSettingCount = static_cast<size_t>(LineAlignSetting::End) + 1;

    using PositionAlignSetting = VTTPositionAlignSetting;
    using AlignSetting = VTTAlignSetting;

    void setTrack(TextTrack*);

    DirectionSetting vertical() const { return m_writingDirection; }
    void setVertical(DirectionSetting);

    bool snapToLines() const { return m_snapToLines; }
    void setSnapToLines(bool);

    NODELETE LineAndPositionSetting line() const;
    void setLine(const LineAndPositionSetting&);

    LineAlignSetting lineAlign() const { return m_lineAlignment; }
    void setLineAlign(LineAlignSetting);

    NODELETE LineAndPositionSetting position() const;
    virtual ExceptionOr<void> setPosition(const LineAndPositionSetting&);

    PositionAlignSetting positionAlign() const { return m_positionAlignment; }
    void setPositionAlign(PositionAlignSetting);

    double size() const { return m_cueSize; }
    ExceptionOr<void> setSize(double);

    AlignSetting align() const { return m_cueAlignment; }
    void setAlign(AlignSetting);

    const String& text() const LIFETIME_BOUND final { return m_content; }
    void setText(const String&);

    const String& cueSettings() const LIFETIME_BOUND { return m_settings; }
    void setCueSettings(const String&);

    RefPtr<DocumentFragment> getCueAsHTML() final;
    RefPtr<DocumentFragment> createCueRenderingTree();
    String textWithoutMarkup();

    NODELETE void notifyRegionWhenRemovingDisplayTree(bool);

    NODELETE VTTRegion* region();
    void setRegion(VTTRegion*);

    NODELETE const String& regionId() LIFETIME_BOUND;

    void setIsActive(bool) override;

    bool hasDisplayTree() const { return !!m_displayTree; }
    RefPtr<TextTrackCueBox> getDisplayTree() final;
    HTMLSpanElement& element() const LIFETIME_BOUND;
    HTMLDivElement& backdrop() const LIFETIME_BOUND { return *m_cueBackdropBox; }

    void updateDisplayTree(const MediaTime&) final;
    void removeDisplayTree() final;
    void markFutureAndPastNodes(ContainerNode*, const MediaTime&, const MediaTime&);

    int calculateComputedLinePosition() const;
    std::pair<double, double> getPositionCoordinates() const;

    using DisplayPosition = std::pair<std::optional<double>, std::optional<double>>;
    const DisplayPosition& getCSSPosition() const LIFETIME_BOUND { return m_displayPosition; };

    NODELETE CSSValueID getCSSAlignment() const;
    NODELETE int getCSSSize() const;
    NODELETE CSSValueID getCSSWritingDirection() const;
    NODELETE CSSValueID getCSSWritingMode() const;

    void recalculateStyles() final { m_displayTreeShouldChange = true; }
    void setFontSize(int, bool important) override;
    int fontSize() const { return m_fontSize; }
    bool fontSizeIsImportant() const { return m_fontSizeIsImportant; }

    CueType cueType() const override { return WebVTT; }
    bool isRenderable() const final { return !m_content.isEmpty(); }

    void didChange(bool = false) final;

    NODELETE double calculateComputedTextPosition() const;
    NODELETE PositionAlignSetting calculateComputedPositionAlignment() const;
    NODELETE double calculateMaximumSize() const;

#if ENABLE(SPEECH_SYNTHESIS)
    SpeechSynthesisUtterance* speechUtterance() const LIFETIME_BOUND { return m_speechUtterance.get(); }
#endif

    const LineAndPositionSetting& left() const LIFETIME_BOUND { return m_left; }
    const LineAndPositionSetting& top() const LIFETIME_BOUND { return m_top; }
    const LineAndPositionSetting& width() const LIFETIME_BOUND { return m_width; }
    const LineAndPositionSetting& height() const LIFETIME_BOUND { return m_height; }

    virtual bool preventLineWrapping() const { return false; }

protected:
    VTTCue(Document&, const MediaTime& start, const MediaTime& end, String&& content);

    bool cueContentsMatch(const TextTrackCue&) const override;

    virtual RefPtr<VTTCueBox> createDisplayTree();
    VTTCueBox* displayTreeInternal();

    void toJSON(JSON::Object&) const override;

private:
    VTTCue(Document&, Ref<WebVTTCueData>&&);

    RefPtr<DocumentFragment> getOrCreateWebVTTNodeTree();

    void determineTextDirection();
    void calculateDisplayParameters();
    NODELETE void calculateDisplayParametersWithRegion();
    void obtainCSSBoxes();

    enum CueSetting {
        None,
        Vertical,
        Line,
        Position,
        Size,
        Align,
        Region
    };
    NODELETE CueSetting settingName(VTTScanner&);

    void prepareToSpeak(SpeechSynthesis&, double, double, SpeakCueCompletionHandler&&) final;
    void beginSpeaking() final;
    void pauseSpeaking() final;
    void cancelSpeaking() final;

#if !RELEASE_LOG_DISABLED
    const Logger& logger() const LIFETIME_BOUND final { return *m_logger; }
    uint64_t logIdentifier() const final;
    WTFLogChannel& logChannel() const final;
    ASCIILiteral logClassName() const final { return "VTTCue"_s; }
#endif

    String m_content;
    String m_settings;
    std::optional<double> m_linePosition;
    std::optional<double> m_computedLinePosition;
    std::optional<double> m_textPosition;
    double m_cueSize { 100 };

    DirectionSetting m_writingDirection { DirectionSetting::Horizontal };
    AlignSetting m_cueAlignment { AlignSetting::Center };
    CSSValueID m_displayDirection { CSSValueID::Ltr };

    // Traced: VTTRegion is GC allocated (GC to GC, no pin), so a region set on a cue keeps its identity and
    // expandos while the cue lives.
    GCMember<VTTRegion> m_region;
    String m_parsedRegionId;

    // The cue's private DOM, traced (see TextTrackCue::visitGCMembers()). m_cueHighlightBox and
    // m_cueBackdropBox are set in the constructor.
    GCMember<DocumentFragment> m_webVTTNodeTree;
    GCMember<HTMLElement> m_cueHighlightBox; // An HTMLSpanElement (HTMLSpanElement.h is not a framework header).
    GCMember<HTMLDivElement> m_cueBackdropBox;
    GCMember<VTTCueBox> m_displayTree;
#if ENABLE(SPEECH_SYNTHESIS)
    RefPtr<SpeechSynthesis> m_speechSynthesis;
    RefPtr<SpeechSynthesisUtterance> m_speechUtterance;
#endif

    double m_displaySize { 0 };
    DisplayPosition m_displayPosition;

    MediaTime m_originalStartTime;

    int m_fontSize { 0 };
    bool m_fontSizeIsImportant { false };

    bool m_snapToLines : 1;
    bool m_displayTreeShouldChange : 1;
    bool m_notifyRegion : 1;

    PositionAlignSetting m_positionAlignment { PositionAlignSetting::Auto };
    LineAlignSetting m_lineAlignment { LineAlignSetting::Start };

    LineAndPositionSetting m_left { Auto };
    LineAndPositionSetting m_top { Auto };
    LineAndPositionSetting m_width { Auto };
    LineAndPositionSetting m_height { Auto };

#if !RELEASE_LOG_DISABLED
    const RefPtr<Logger> m_logger;
    mutable uint64_t m_logIdentifier { 0 };
#endif
};

} // namespace WebCore

namespace WTF {

template<> struct LogArgument<WebCore::VTTCue> : LogArgument<WebCore::TextTrackCue> { };

}

SPECIALIZE_TYPE_TRAITS_BEGIN(WebCore::VTTCue)
static bool isType(const WebCore::TextTrackCue& cue) { return cue.cueType() == WebCore::TextTrackCue::WebVTT || cue.cueType() == WebCore::TextTrackCue::ConvertedToWebVTT; }
SPECIALIZE_TYPE_TRAITS_END()

#endif
