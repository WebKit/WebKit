/*
 * Copyright (C) 2005, 2006, 2008, 2011, 2014 Apple Inc. All rights reserved.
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
#include "HistoryItem.h"

#include "BackForwardCache.h"
#include "CachedPage.h"
#include "Document.h"
#include "KeyedCoding.h"
#include "Page.h"
#include "ResourceRequest.h"
#include "SerializedScriptValue.h"
#include "SharedBuffer.h"
#include <array>
#include <pal/crypto/CryptoDigest.h>
#include <stdio.h>
#include <wtf/Borrow.h>
#include <wtf/DateMath.h>
#include <wtf/DebugUtilities.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/WallTime.h>
#include <wtf/text/CString.h>
#include <wtf/text/MakeString.h>
#include <wtf/unicode/UTF8Conversion.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(HistoryItemClient);

int64_t HistoryItem::generateSequenceNumber()
{
    // Initialize to the current time to reduce the likelihood of generating
    // identifiers that overlap with those from past/future browser sessions.
    static long long next = static_cast<long long>(WallTime::now().secondsSinceEpoch().microseconds());
    return ++next;
}

HistoryItem::HistoryItem(Client& client, const String& urlString, const String& title, const String& alternateTitle, std::optional<BackForwardItemIdentifier> itemID, std::optional<BackForwardFrameItemIdentifier> frameItemID)
    : m_urlString(urlString)
    , m_originalURLString(urlString)
    , m_title(title)
    , m_displayTitle(alternateTitle)
    , m_itemID(itemID ? *itemID : BackForwardItemIdentifier::generate())
    , m_frameItemID(frameItemID ? *frameItemID : BackForwardFrameItemIdentifier::generate())
    , m_client(client)
{
}

HistoryItem::~HistoryItem() = default;

HistoryItem::HistoryItem(const HistoryItem& item)
    : m_urlString(item.m_urlString)
    , m_originalURLString(item.m_originalURLString)
    , m_referrer(item.m_referrer)
    , m_target(item.m_target)
    , m_frameID(item.m_frameID)
    , m_title(item.m_title)
    , m_displayTitle(item.m_displayTitle)
    , m_scrollPosition(item.m_scrollPosition)
    , m_pageScaleFactor(item.m_pageScaleFactor)
    , m_children(item.m_children.map([](auto& child) { return child->copy(); }))
    , m_lastVisitWasFailure(item.m_lastVisitWasFailure)
    , m_isTargetItem(item.m_isTargetItem)
    , m_itemSequenceNumber(item.m_itemSequenceNumber)
    , m_documentSequenceNumber(item.m_documentSequenceNumber)
    , m_navigationAPIKey(item.m_navigationAPIKey)
    , m_formData(item.m_formData ? RefPtr { protect(item.m_formData)->copy() } : nullptr)
    , m_formContentType(item.m_formContentType)
#if PLATFORM(IOS_FAMILY)
    , m_obscuredInsets(item.m_obscuredInsets)
    , m_scale(item.m_scale)
    , m_scaleIsInitial(item.m_scaleIsInitial)
#endif
    , m_itemID(item.m_itemID)
    , m_frameItemID(item.m_frameItemID)
    , m_client(item.m_client)
{
}

Ref<HistoryItem> HistoryItem::copy() const
{
    return adoptRef(*new HistoryItem(*this));
}

void HistoryItem::reset()
{
    m_urlString = String();
    m_originalURLString = String();
    m_referrer = String();
    m_target = nullAtom();
    m_frameID = std::nullopt;
    m_title = String();
    m_displayTitle = String();

    m_lastVisitWasFailure = false;
    m_isTargetItem = false;

    m_itemSequenceNumber = generateSequenceNumber();
    m_documentSequenceNumber = generateSequenceNumber();

    m_stateObject = nullptr;

    m_navigationAPIStateObject = nullptr;
    m_navigationAPIKey = WTF::UUID::createVersion4();

    m_formData = nullptr;
    m_formContentType = String();

    clearChildren();
}

const String& HistoryItem::urlString() const
{
    return m_urlString;
}

// The first URL we loaded to get to where this history item points.  Includes both client
// and server redirects.
const String& HistoryItem::originalURLString() const
{
    return m_originalURLString;
}

const String& HistoryItem::title() const
{
    return m_title;
}

const String& HistoryItem::alternateTitle() const
{
    return m_displayTitle;
}

bool HistoryItem::isInBackForwardCache() const
{
    return BackForwardCache::singleton().isInBackForwardCache(m_frameItemID);
}

bool HistoryItem::hasCachedPageExpired() const
{
    return BackForwardCache::singleton().hasCachedPageExpired(m_frameItemID);
}

URL HistoryItem::url() const
{
    return URL({ }, m_urlString.impl());
}

URL HistoryItem::originalURL() const
{
    return URL({ }, m_originalURLString.impl());
}

const String& HistoryItem::referrer() const
{
    return m_referrer;
}

const AtomString& HistoryItem::target() const
{
    return m_target;
}

void HistoryItem::setAlternateTitle(const String& alternateTitle)
{
    m_displayTitle = alternateTitle;
    notifyChanged();
}

void HistoryItem::setURLString(const String& urlString)
{
    m_urlString = urlString;
    notifyChanged();
}

void HistoryItem::setURL(const URL& url)
{
    BackForwardCache::singleton().remove(*this);
    setURLString(url.string());
    clearDocumentState();
}

void HistoryItem::setOriginalURLString(const String& urlString)
{
    m_originalURLString = urlString;
    notifyChanged();
}

void HistoryItem::setReferrer(String&& referrer)
{
    m_referrer = WTF::move(referrer);
    notifyChanged();
}

void HistoryItem::setTitle(String&& title)
{
    m_title = WTF::move(title);
    notifyChanged();
}

static String hashOversizedTarget(StringView target)
{
    auto crypto = PAL::Crypto::CryptoDigest::create(PAL::Crypto::CryptoDigest::Algorithm::SHA_256);
    std::array<char8_t, 4096> buffer;

    if (target.is8Bit()) {
        auto remaining = target.span8();
        while (!remaining.empty()) {
            auto result = WTF::Unicode::convert(remaining, std::span { buffer });
            crypto->addBytes(std::as_bytes(result.buffer));
            remaining = remaining.subspan(result.sourceLength);
        }
    } else {
        auto remaining = target.span16();
        while (!remaining.empty()) {
            auto result = WTF::Unicode::convertReplacingUnpairedSurrogates(remaining, std::span { buffer });
            crypto->addBytes(std::as_bytes(result.buffer));
            remaining = remaining.subspan(result.sourceLength);
        }
    }

    return makeString("<!--frame-hash:"_s, crypto->toHexString(), "-->"_s);
}

String HistoryItem::normalizedTarget(StringView target)
{
    if (target.length() <= maximumTargetLength)
        return target.toString();

    return hashOversizedTarget(target);
}

AtomString HistoryItem::normalizedTarget(const AtomString& target)
{
    if (target.length() <= maximumTargetLength)
        return target;

    return AtomString { hashOversizedTarget(target) };
}

void HistoryItem::setTarget(const AtomString& target)
{
    m_target = normalizedTarget(target);
    notifyChanged();
}

void HistoryItem::setFrameID(std::optional<FrameIdentifier> frameID)
{
    m_frameID = frameID;
    notifyChanged();
}

const IntPoint& HistoryItem::scrollPosition() const
{
    return m_scrollPosition;
}

void HistoryItem::setScrollPosition(const IntPoint& position)
{
    m_scrollPosition = position;
}

void HistoryItem::clearScrollPosition()
{
    m_scrollPosition = IntPoint();
}

bool HistoryItem::shouldRestoreScrollPosition() const
{
    return m_shouldRestoreScrollPosition;
}

void HistoryItem::setShouldRestoreScrollPosition(bool shouldRestore)
{
    m_shouldRestoreScrollPosition = shouldRestore;
    notifyChanged();
}

float HistoryItem::pageScaleFactor() const
{
    return m_pageScaleFactor;
}

void HistoryItem::setPageScaleFactor(float scaleFactor)
{
    m_pageScaleFactor = scaleFactor;
}

void HistoryItem::setDocumentState(const Vector<AtomString>& state)
{
    m_documentState = state;
    notifyChanged();
}

const Vector<AtomString>& HistoryItem::documentState() const
{
    return m_documentState;
}

void HistoryItem::clearDocumentState()
{
    m_documentState.clear();
}

void HistoryItem::setShouldOpenExternalURLsPolicy(ShouldOpenExternalURLsPolicy policy)
{
    m_shouldOpenExternalURLsPolicy = policy;
}

ShouldOpenExternalURLsPolicy HistoryItem::shouldOpenExternalURLsPolicy() const
{
    return m_shouldOpenExternalURLsPolicy;
}

void HistoryItem::setStateObject(RefPtr<SerializedScriptValue>&& object)
{
    m_stateObject = WTF::move(object);
    notifyChanged();
}

void HistoryItem::setPolicyContainer(const PolicyContainer& policyContainer)
{
    m_policyContainer = policyContainer;
    notifyChanged();
}

// https://html.spec.whatwg.org/multipage/browsing-the-web.html#she-navigation-api-state
void HistoryItem::setNavigationAPIStateObject(RefPtr<SerializedScriptValue>&& object)
{
    m_navigationAPIStateObject = WTF::move(object);
}

void HistoryItem::addChildItem(Ref<HistoryItem>&& child)
{
    ASSERT(!child->frameID() || !childItemWithFrameID(*child->frameID()));
    m_children.append(WTF::move(child));
}

void HistoryItem::setChildItem(Ref<HistoryItem>&& child)
{
    ASSERT(!child->isTargetItem());
    unsigned size = m_children.size();
    for (unsigned i = 0; i < size; ++i)  {
        if (m_children[i]->target() == child->target()) {
            child->setIsTargetItem(m_children[i]->isTargetItem());
            borrow(m_children)[i] = WTF::move(child);
            return;
        }
    }
    m_children.append(WTF::move(child));
}

HistoryItem* HistoryItem::childItemWithTarget(const AtomString& target)
{
    auto normalized = target.length() > maximumTargetLength ? normalizedTarget(StringView { target }) : String();
    StringView targetToMatch = normalized.isNull() ? StringView { target } : StringView { normalized };
    unsigned size = m_children.size();
    for (unsigned i = 0; i < size; ++i) {
        if (m_children[i]->target() == targetToMatch)
            return m_children[i].ptr();
    }
    return nullptr;
}

HistoryItem* HistoryItem::childItemWithFrameID(FrameIdentifier frameID)
{
    for (unsigned i = 0; i < m_children.size(); ++i) {
        if (m_children[i]->frameID() == frameID)
            return m_children[i].ptr();
    }
    return nullptr;
}

const Vector<Ref<HistoryItem>>& HistoryItem::children() const
{
    return m_children;
}

void HistoryItem::clearChildren()
{
    m_children.clear();
    m_client->clearChildren(*this);
}

// We do same-document navigation if going to a different item and the following is true:
// - The other item corresponds to the same document (for history entries created via pushState or fragment changes).
bool HistoryItem::shouldDoSameDocumentNavigationTo(HistoryItem& otherItem) const
{
    if (m_itemID == otherItem.itemID())
        return false;

    return documentSequenceNumber() == otherItem.documentSequenceNumber();
}

String HistoryItem::formContentType() const
{
    return m_formContentType;
}

void HistoryItem::setFormInfoFromRequest(const ResourceRequest& request)
{
    m_referrer = request.httpReferrer();
    
    if (equalLettersIgnoringASCIICase(request.httpMethod(), "post"_s)) {
        // FIXME: Eventually we have to make this smart enough to handle the case where
        // we have a stream for the body to handle the "data interspersed with files" feature.
        m_formData = request.httpBody();
        m_formContentType = request.httpContentType();
    } else {
        m_formData = nullptr;
        m_formContentType = String();
    }
}

void HistoryItem::setFormData(RefPtr<FormData>&& formData)
{
    m_formData = WTF::move(formData);
}

void HistoryItem::setFormContentType(const String& formContentType)
{
    m_formContentType = formContentType;
}

FormData* HistoryItem::formData()
{
    return m_formData.get();
}

bool HistoryItem::isCurrentDocument(Document& document) const
{
    // FIXME: We should find a better way to check if this is the current document.
    return equalIgnoringFragmentIdentifier(url(), document.url());
}

void HistoryItem::notifyChanged()
{
    m_client->historyItemChanged(*this);
}

void HistoryItem::setWasCreatedByJSWithoutUserInteraction(bool wasCreatedByJSWithoutUserInteraction)
{
    if (m_wasCreatedByJSWithoutUserInteraction == wasCreatedByJSWithoutUserInteraction)
        return;

    m_wasCreatedByJSWithoutUserInteraction = wasCreatedByJSWithoutUserInteraction;
    notifyChanged();
}

#ifndef NDEBUG

int HistoryItem::showTree() const
{
    return showTreeWithIndent(0);
}

int HistoryItem::showTreeWithIndent(unsigned indentLevel) const
{
    StringBuilder prefix;
    for (unsigned i = 0; i < indentLevel; ++i)
        prefix.append("  "_s);

    SAFE_FPRINTF(stderr, "%s+-%s (%p)\n", prefix.toString(), m_urlString, this);
    
    int totalSubItems = 0;
    for (unsigned i = 0; i < m_children.size(); ++i)
        totalSubItems += m_children[i]->showTreeWithIndent(indentLevel + 1);
    return totalSubItems + 1;
}

#endif

#if !LOG_DISABLED
String HistoryItem::logString() const
{
    return makeString("HistoryItem current URL "_s, urlString(), ", identifier "_s, m_itemID.toString());
}
#endif

} // namespace WebCore

#ifndef NDEBUG

int showTree(const WebCore::HistoryItem* item)
{
    return item->showTree();
}

#endif
