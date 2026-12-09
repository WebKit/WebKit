/*
 * Copyright (C) 2012-2020 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "InbandGenericTextTrack.h"

#if ENABLE(VIDEO)

#include "Document.h"
#include "ExceptionOr.h"
#include "InbandTextTrackPrivate.h"
#include "Logging.h"
#include "ScriptExecutionContext.h"
#include "StyleSheetContents.h"
#include "TextTrackCueList.h"
#include "TextTrackList.h"
#include "VTTRegionList.h"
#include <math.h>
#include "JSTextTrack.h"
#include <wtf/text/CString.h>

namespace WebCore {

WEBCORE_MAKE_GC_ALLOCATED_IMPL_WITH_WRAPPER(InbandGenericTextTrack, TextTrack);

void GenericTextTrackCueMap::add(GCOwner owner, InbandGenericCueIdentifier inbandCueIdentifier, TextTrackCueGeneric& publicCue)
{
    if (!m_dataToCueMap.add(inbandCueIdentifier, &publicCue).isNewEntry)
        return;
    m_cueToDataMap.add(&publicCue, inbandCueIdentifier);
    m_cues.append(owner, publicCue);
}

void GenericTextTrackCueMap::remove(GCOwner owner, InbandGenericCueIdentifier inbandCueIdentifier)
{
    if (auto* publicCue = m_dataToCueMap.take(inbandCueIdentifier)) {
        m_cueToDataMap.remove(publicCue);
        m_cues.removeFirst(owner, *publicCue);
    }
}

void GenericTextTrackCueMap::remove(GCOwner owner, TextTrackCue& publicCue)
{
    if (auto cueIdentifier = m_cueToDataMap.takeOptional(&publicCue)) {
        if (auto* cue = m_dataToCueMap.take(*cueIdentifier))
            m_cues.removeFirst(owner, *cue);
    }
}

TextTrackCueGeneric* GenericTextTrackCueMap::find(InbandGenericCueIdentifier inbandCueIdentifier)
{
    return m_dataToCueMap.get(inbandCueIdentifier);
}

inline InbandGenericTextTrack::InbandGenericTextTrack(ScriptExecutionContext& context, InbandTextTrackPrivate& trackPrivate)
    : InbandTextTrack(context, trackPrivate)
{
}

Ref<InbandGenericTextTrack> InbandGenericTextTrack::create(ScriptExecutionContext& context, InbandTextTrackPrivate& trackPrivate)
{
    auto textTrack = adoptRef(*new InbandGenericTextTrack(context, trackPrivate));
    textTrack->suspendIfNeeded();
    return textTrack;
}

InbandGenericTextTrack::~InbandGenericTextTrack() = default;

template<typename Visitor>
void InbandGenericTextTrack::visitGCMembers(Visitor& visitor) const
{
    TextTrack::visitGCMembers(visitor);
    m_cueMap.visit(visitor, *this);
}

template void InbandGenericTextTrack::visitGCMembers(JSC::AbstractSlotVisitor&) const;
template void InbandGenericTextTrack::visitGCMembers(JSC::SlotVisitor&) const;

void InbandGenericTextTrack::updateCueFromCueData(TextTrackCueGeneric& cue, InbandGenericCue& inbandCue)
{
    cue.willChange();

    cue.setStartTime(inbandCue.startTime());
    MediaTime endTime = inbandCue.endTime();
    if (endTime.isPositiveInfinite() && textTrackList() && textTrackList()->duration().isValid())
        endTime = textTrackList()->duration();
    cue.setEndTime(endTime);
    cue.setText(inbandCue.content());
    cue.setId(inbandCue.id());
    cue.setBaseFontSizeRelativeToVideoHeight(inbandCue.baseFontSize());
    cue.setFontSizeMultiplier(inbandCue.relativeFontSize());
    cue.setFontName(inbandCue.fontName());

    if (inbandCue.position() > 0)
        cue.setPosition(std::round(inbandCue.position()));
    if (inbandCue.line() > 0)
        cue.setLine(std::round(inbandCue.line()));
    if (inbandCue.size() > 0)
        cue.setSize(std::round(inbandCue.size()));
    if (inbandCue.backgroundColor().isValid())
        cue.setBackgroundColor(inbandCue.backgroundColor());
    if (inbandCue.foregroundColor().isValid())
        cue.setForegroundColor(inbandCue.foregroundColor());
    if (inbandCue.highlightColor().isValid())
        cue.setHighlightColor(inbandCue.highlightColor());

    switch (inbandCue.positionAlign()) {
    case GenericCueData::Alignment::Start:
        cue.setPositionAlign(VTTCue::PositionAlignSetting::LineLeft);
        break;
    case GenericCueData::Alignment::Middle:
        cue.setPositionAlign(VTTCue::PositionAlignSetting::Center);
        break;
    case GenericCueData::Alignment::End:
        cue.setPositionAlign(VTTCue::PositionAlignSetting::LineRight);
        break;
    case GenericCueData::Alignment::None:
        break;
    }

    if (inbandCue.align() == GenericCueData::Alignment::Start)
        cue.setAlign(VTTCue::AlignSetting::Start);
    else if (inbandCue.align() == GenericCueData::Alignment::Middle)
        cue.setAlign(VTTCue::AlignSetting::Center);
    else if (inbandCue.align() == GenericCueData::Alignment::End)
        cue.setAlign(VTTCue::AlignSetting::End);
    cue.setSnapToLines(false);

    cue.setPreventLineWrapping(inbandCue.preventLineWrapping());

    cue.didChange();
}

void InbandGenericTextTrack::addGenericCue(InbandGenericCue& inbandCue)
{
    if (m_cueMap.find(inbandCue.uniqueId()))
        return;

    auto cue = TextTrackCueGeneric::create(*RefPtr { scriptExecutionContext() }, inbandCue.startTime(), inbandCue.endTime(), inbandCue.content());
    updateCueFromCueData(cue.get(), inbandCue);
    if (hasCue(cue, TextTrackCue::IgnoreDuration)) {
        INFO_LOG(LOGIDENTIFIER, "ignoring already added cue: ", cue.get());
        return;
    }

    INFO_LOG(LOGIDENTIFIER, "added cue: ", cue.get());

    if (inbandCue.status() != GenericCueData::Status::Complete)
        m_cueMap.add(*this, inbandCue.uniqueId(), cue);

    addCue(WTF::move(cue));
}

void InbandGenericTextTrack::updateGenericCue(InbandGenericCue& inbandCue)
{
    RefPtr cue = m_cueMap.find(inbandCue.uniqueId());
    if (!cue)
        return;

    updateCueFromCueData(*cue, inbandCue);

    if (inbandCue.status() == GenericCueData::Status::Complete)
        m_cueMap.remove(*this, inbandCue.uniqueId());
}

void InbandGenericTextTrack::removeGenericCue(InbandGenericCue& inbandCue)
{
    RefPtr cue = m_cueMap.find(inbandCue.uniqueId());
    if (cue) {
        INFO_LOG(LOGIDENTIFIER, *cue);
        removeCue(*cue);
    } else
        INFO_LOG(LOGIDENTIFIER, "UNABLE to find cue: ", inbandCue);

}

ExceptionOr<void> InbandGenericTextTrack::removeCue(TextTrackCue& cue)
{
    auto result = TextTrack::removeCue(cue);
    if (!result.hasException())
        m_cueMap.remove(*this, cue);
    return result;
}

WebVTTParser& InbandGenericTextTrack::parser()
{
    ASSERT(is<Document>(scriptExecutionContext()));
    if (!m_webVTTParser)
        lazyInitialize(m_webVTTParser, makeUnique<WebVTTParser>(static_cast<WebVTTParserClient&>(*this), Ref { downcast<Document>(*scriptExecutionContext()) }));
    return *m_webVTTParser;
}

void InbandGenericTextTrack::parseWebVTTCueData(ISOWebVTTCue&& cueData)
{
    parser().parseCueData(WTF::move(cueData));
}

void InbandGenericTextTrack::parseWebVTTFileHeader(String&& header)
{
    parser().parseFileHeader(WTF::move(header));
}

RefPtr<TextTrackCue> InbandGenericTextTrack::cueToExtend(TextTrackCue& newCue)
{
    if (newCue.startMediaTime() < MediaTime::zeroTime() || newCue.endMediaTime() < MediaTime::zeroTime())
        return nullptr;

    if (!m_cues || m_cues->length() < 2)
        return nullptr;

    return [this, &newCue]() -> RefPtr<TextTrackCue> {
        for (size_t i = 0; i < m_cues->length(); ++i) {
            RefPtr existingCue = m_cues->item(i);
            ASSERT(existingCue->track() == this);

            if (abs(newCue.startMediaTime() - existingCue->startMediaTime()) > startTimeVariance())
                continue;

            if (abs(newCue.startMediaTime() - existingCue->endMediaTime()) > startTimeVariance())
                return nullptr;

            if (existingCue->cueContentsMatch(newCue))
                return existingCue;
        }

        return nullptr;
    }();
}

void InbandGenericTextTrack::newCuesParsed()
{
    auto* document = dynamicDowncast<Document>(scriptExecutionContext());
    if (!document)
        return;

    for (auto&& cueData : parser().takeCues()) {
        auto cue = VTTCue::create(*document, WTF::move(cueData));

        auto existingCue = cueToExtend(cue);
        if (!existingCue)
            existingCue = matchCue(cue, TextTrackCue::IgnoreDuration);

        if (!existingCue) {
            INFO_LOG(LOGIDENTIFIER, cue.get());
            addCue(WTF::move(cue));
            continue;
        }

        if (existingCue->endTime() >= cue->endTime()) {
            INFO_LOG(LOGIDENTIFIER, "ignoring already added cue: ", cue.get());
            continue;
        }

        ALWAYS_LOG(LOGIDENTIFIER, "extending endTime of existing cue: ", *existingCue, " to ", cue->endTime());
        existingCue->setEndTime(cue->endTime());
    }
}

void InbandGenericTextTrack::newRegionsParsed()
{
    RefPtr regions = this->regions();
    for (auto& region : parser().takeRegions())
        regions->add(WTF::move(region));
}

void InbandGenericTextTrack::newStyleSheetsParsed()
{
    addStyleSheets(parser().takeStyleSheets());
}

void InbandGenericTextTrack::fileFailedToParse()
{
    ERROR_LOG(LOGIDENTIFIER);
}

} // namespace WebCore

#endif
