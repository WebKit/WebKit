/*
 * Copyright (C) 2022 Apple Inc. All rights reserved.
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

#include "ArgumentCoders.h"
#include "WebKitSharedExportMacros.h"
#include <WebCore/MediaPlayerClientIdentifier.h>
#include <limits>
#include <wtf/HashTraits.h>
#include <wtf/text/WTFString.h>

namespace WTF {
class TextStream;
}

namespace WebKit {

struct WebFoundTextRange {
    struct DOMData {
        uint64_t location { 0 };
        uint64_t length { 0 };

        bool operator==(const DOMData& other) const = default;
    };

    struct PDFData {
        uint64_t startPage { 0 };
        uint64_t startOffset { 0 };
        uint64_t endPage { 0 };
        uint64_t endOffset { 0 };

        bool operator==(const PDFData& other) const = default;
        NODELETE WEBKIT_SHARED_EXPORT unsigned hash() const;
        static constexpr bool safeToCompareToHashTableEmptyOrDeletedValue = true;
    };

    struct CueData {
        WebCore::MediaPlayerClientIdentifier mediaElementIdentifier;
        uint64_t documentOffset { 0 };
        uint64_t seekTimeMilliseconds { 0 };

        bool operator==(const CueData& other) const = default;
        NODELETE unsigned hash() const;
    };

    Variant<DOMData, PDFData, CueData> data { DOMData { } };
    Vector<uint64_t> pathToFrame;
    uint64_t order { 0 };

    WEBKIT_SHARED_EXPORT unsigned hash() const;

    WEBKIT_SHARED_EXPORT bool operator==(const WebFoundTextRange& other) const;
};

WEBKIT_SHARED_EXPORT TextStream& operator<<(TextStream&, const WebFoundTextRange&);
TextStream& operator<<(TextStream&, const WebFoundTextRange::DOMData&);
TextStream& operator<<(TextStream&, const WebFoundTextRange::PDFData&);
TextStream& operator<<(TextStream&, const WebFoundTextRange::CueData&);

} // namespace WebKit

namespace WTF {

template<> struct HashTraits<WebKit::WebFoundTextRange::PDFData> : GenericHashTraits<WebKit::WebFoundTextRange::PDFData> {
    static constexpr bool emptyValueIsZero = false;
    static constexpr bool needsDeletedValue = true;

private:
    static constexpr auto sentinelUnit { std::numeric_limits<uint64_t>::max() };
    static constexpr WebKit::WebFoundTextRange::PDFData sentinel { sentinelUnit, sentinelUnit, sentinelUnit, sentinelUnit };

    static constexpr auto deletedSentinelUnit { sentinelUnit - 1 };
    static constexpr WebKit::WebFoundTextRange::PDFData deletedSentinel { deletedSentinelUnit, deletedSentinelUnit, deletedSentinelUnit, deletedSentinelUnit };

public:
    static WebKit::WebFoundTextRange::PDFData emptyValue()
    {
        return sentinel;
    }
    static bool isEmptyValue(const WebKit::WebFoundTextRange::PDFData& data)
    {
        return data == sentinel;
    }
    static void constructDeletedValue(WebKit::WebFoundTextRange::PDFData& slot)
    {
        slot = deletedSentinel;
    }
    static bool isDeletedValue(const WebKit::WebFoundTextRange::PDFData& data)
    {
        return data == deletedSentinel;
    }
    static constexpr bool safeToCompareToHashTableEmptyOrDeletedValue = true;
};

template<> struct HashTraits<WebKit::WebFoundTextRange> : GenericHashTraits<WebKit::WebFoundTextRange> {
    static WebKit::WebFoundTextRange emptyValue()
    {
        return {
            WebKit::WebFoundTextRange::DOMData { std::numeric_limits<uint64_t>::max(), std::numeric_limits<uint64_t>::max() },
            Vector<uint64_t> { },
            0
        };
    }

    static void constructDeletedValue(WebKit::WebFoundTextRange& slot) { slot.pathToFrame = Vector<uint64_t> { HashTableDeletedValue }; }
    static bool isDeletedValue(const WebKit::WebFoundTextRange& range) { return range.pathToFrame.isHashTableDeletedValue(); }
};
}
