/*
 * Copyright (C) 2006-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2008, 2009 Torch Mobile Inc. All rights reserved. (http://www.torchmobile.com/)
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
#include "MIMETypeRegistry.h"

#include "DeprecatedGlobalSettings.h"
#include "HTTPParsers.h"
#include "MIMEType.h"
#include "MediaPlayer.h"
#include "ThreadGlobalData.h"
#include <ranges>
#include <wtf/FileSystem.h>
#include <wtf/FixedVector.h>
#include <wtf/HashMap.h>
#include <wtf/MainThread.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/SortedArrayMap.h>
#include <wtf/StdLibExtras.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/URL.h>
#include <wtf/Vector.h>
#include <wtf/text/MakeString.h>

#if USE(CG)
#include "ImageUtilities.h"
#include "UTIRegistry.h"
#include "UTIUtilities.h"
#include <ImageIO/ImageIO.h>
#include <wtf/RetainPtr.h>
#endif

#if ENABLE(WEB_ARCHIVE) || ENABLE(MHTML)
#include "ArchiveFactory.h"
#endif

#if HAVE(AVASSETREADER)
#include "ImageDecoderAVFObjC.h"
#endif

#if USE(QUICK_LOOK)
#include "PreviewConverter.h"
#endif

#if USE(GSTREAMER) && ENABLE(VIDEO)
#include "ImageDecoderGStreamer.h"
#endif

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(MIMETypeRegistryThreadGlobalData);

static RefPtr<StringImpl> normalizedImageMIMEType(StringImpl*);

// On iOS, we include malformed image MIME types for compatibility with Mail.
// These were removed for <rdar://problem/6564538> Re-enable UTI code in WebCore now that
// MobileCoreServices exists. But Mail relies on at least image/tif reported as being
// supported (should be image/tiff). This can be removed when Mail addresses:
// <rdar://problem/7879510> Mail should use standard image mimetypes
// and we fix sniffing so that it corrects items such as image/jpg -> image/jpeg.
constexpr SortedArraySet supportedImageMIMETypeSet { WTF::toArray<ComparableCaseFoldingASCIILiteral>({
#if PLATFORM(IOS_FAMILY)
    "application/bmp"_s,
    "application/jpg"_s,
    "application/png"_s,
    "application/tif"_s,
    "application/tiff"_s,
    "application/x-bmp"_s,
    "application/x-jpg"_s,
    "application/x-png"_s,
    "application/x-tif"_s,
    "application/x-tiff"_s,
    "application/x-win-bitmap"_s,
#endif
    "image/apng"_s,
#if HAVE(AVIF) || USE(AVIF)
    "image/avif"_s,
#endif
    "image/bmp"_s,
#if PLATFORM(IOS_FAMILY)
    "image/gi_"_s,
#endif
    "image/gif"_s,
#if HAVE(HEIC)
    "image/heic"_s,
    "image/heic-sequence"_s,
    "image/heif"_s,
    "image/heif-sequence"_s,
#endif
#if PLATFORM(IOS_FAMILY)
    "image/jp_"_s,
    "image/jpe_"_s,
#endif
    "image/jpeg"_s,
    "image/jpg"_s,
#if HAVE(JPEGXL) || USE(JPEGXL)
    "image/jxl"_s,
#endif
#if PLATFORM(IOS_FAMILY)
    "image/ms-bmp"_s,
    "image/pipeg"_s,
#endif
#if USE(CG)
    "image/pjpeg"_s,
#endif
    "image/png"_s,
#if PLATFORM(IOS_FAMILY)
    "image/tif"_s,
#endif
#if USE(CG)
    "image/tiff"_s,
#endif
    "image/vnd.microsoft.icon"_s,
#if PLATFORM(IOS_FAMILY)
    "image/vnd.switfview-jpeg"_s,
#endif
    "image/webp"_s,
#if ENABLE(MULTI_REPRESENTATION_HEIC)
    "image/x-apple-adaptive-glyph"_s,
#endif
#if PLATFORM(IOS_FAMILY)
    "image/x-bmp"_s,
#endif
    "image/x-icon"_s,
#if PLATFORM(IOS_FAMILY)
    "image/x-ms-bmp"_s,
    "image/x-tif"_s,
    "image/x-tiff"_s,
    "image/x-win-bitmap"_s,
    "image/x-windows-bmp"_s,
#endif
#if PLATFORM(IOS_FAMILY) || !USE(CG)
    "image/x-xbitmap"_s,
#endif
}) };

template<ASCIISubset subset, std::size_t size> static FixedVector<ASCIILiteral> makeFixedVector(const std::array<ComparableASCIISubsetLiteral<subset>, size>& array)
{
    FixedVector<ASCIILiteral> result(array.size());
    std::ranges::transform(array, result.begin(), [](auto literal) {
        return literal.literal;
    });
    return result;
}

static bool isValidMIMETypeWithSuffix(StringImpl* mimeType, const ASCIILiteral suffix)
{
    if (!endsWithIgnoringASCIICase(mimeType, suffix))
        return false;

    if (length(mimeType) < suffix.length() + 2)
        return false;

    auto slashPosition = find(mimeType, '/');
    if (slashPosition == notFound || slashPosition <= 0)
        return false;

    auto type = substring(mimeType, 0, slashPosition);
    if (!isValidHTTPToken(type))
        return false;

    // Assume the suffix is already a valid HTTP token and avoid checking it.
    auto subtypeExcludingSuffix = substring(mimeType, slashPosition + 1, length(mimeType) - slashPosition - suffix.length());
    return isValidHTTPToken(subtypeExcludingSuffix);
}

FixedVector<ASCIILiteral> MIMETypeRegistry::supportedImageMIMETypes()
{
    return makeFixedVector(supportedImageMIMETypeSet.array());
}

HashSet<RefPtr<StringImpl>, ASCIICaseInsensitiveHash>& MIMETypeRegistry::additionalSupportedImageMIMETypes()
{
    static NeverDestroyed<HashSet<RefPtr<StringImpl>, ASCIICaseInsensitiveHash>> additionalSupportedImageMIMETypes;
    return additionalSupportedImageMIMETypes;
}

// https://html.spec.whatwg.org/multipage/scripting.html#javascript-mime-type
constexpr SortedArraySet supportedJavaScriptMIMETypes { WTF::toArray<ComparableLettersLiteral>({
    "application/ecmascript"_s,
    "application/javascript"_s,
    "application/x-ecmascript"_s,
    "application/x-javascript"_s,
    "text/ecmascript"_s,
    "text/javascript"_s,
    "text/javascript1.0"_s,
    "text/javascript1.1"_s,
    "text/javascript1.2"_s,
    "text/javascript1.3"_s,
    "text/javascript1.4"_s,
    "text/javascript1.5"_s,
    "text/jscript"_s,
    "text/livescript"_s,
    "text/x-ecmascript"_s,
    "text/x-javascript"_s,
}) };

HashSet<RefPtr<StringImpl>, ASCIICaseInsensitiveHash>& MIMETypeRegistry::supportedNonImageMIMETypes()
{
    static NeverDestroyed types = [] {
        HashSet<RefPtr<StringImpl>, ASCIICaseInsensitiveHash> types = std::initializer_list<RefPtr<StringImpl>> {
            "text/html"_s,
            "text/xml"_s,
            "text/xsl"_s,
            "text/plain"_s,
            "text/"_s,
            "application/xml"_s,
            "application/xhtml+xml"_s,
#if !PLATFORM(IOS_FAMILY)
            "application/vnd.wap.xhtml+xml"_s,
            "application/rss+xml"_s,
            "application/atom+xml"_s,
#endif
            "application/json"_s,
            "image/svg+xml"_s,
            "multipart/x-mixed-replace"_s,
        // Note: Adding a new type here will probably render it as HTML.
        // This can result in cross-site scripting vulnerabilities.
        };
        for (auto& type : supportedJavaScriptMIMETypes.array())
            types.add(type.literal);
#if ENABLE(WEB_ARCHIVE) || ENABLE(MHTML)
        ArchiveFactory::registerKnownArchiveMIMETypes(types);
#endif
        return types;
    }();
    return types;
}

const HashSet<RefPtr<StringImpl>>& MIMETypeRegistry::supportedMediaMIMETypes()
{
    static NeverDestroyed types = [] {
        HashSet<RefPtr<StringImpl>> types;
#if ENABLE(VIDEO)
        MediaPlayer::getSupportedTypes(types);
#endif
        return types;
    }();
    return types;
}

static constexpr SortedArraySet pdfMIMETypeSet { WTF::toArray<ComparableLettersLiteral>({
    "application/pdf"_s,
    "text/pdf"_s,
}) };

FixedVector<ASCIILiteral> MIMETypeRegistry::pdfMIMETypes()
{
    return makeFixedVector(pdfMIMETypeSet.array());
}

static constexpr SortedArraySet unsupportedTextMIMETypesSet { WTF::toArray<ComparableLettersLiteral>({
    "text/calendar"_s,
    "text/directory"_s,
    "text/ldif"_s,
    "text/qif"_s,
#if !PLATFORM(IOS_FAMILY)
    "text/rtf"_s,
#endif
    "text/vcalendar"_s,
    "text/vcard"_s,
#if PLATFORM(IOS_FAMILY)
    "text/vnd.sun.j2me.app-descriptor"_s,
#endif
    "text/x-calendar"_s,
    "text/x-csv"_s,
    "text/x-qif"_s,
    "text/x-vcalendar"_s,
    "text/x-vcard"_s,
    "text/x-vcf"_s,
}) };

FixedVector<ASCIILiteral> MIMETypeRegistry::unsupportedTextMIMETypes()
{
    return makeFixedVector(unsupportedTextMIMETypesSet.array());
}

static const HashMap<RefPtr<StringImpl>, Vector<RefPtr<StringImpl>>, ASCIICaseInsensitiveHash>& commonMimeTypesMap()
{
    ASSERT(isMainThread());
    static NeverDestroyed<HashMap<RefPtr<StringImpl>, Vector<RefPtr<StringImpl>>, ASCIICaseInsensitiveHash>> mimeTypesMap = [] {
        HashMap<RefPtr<StringImpl>, Vector<RefPtr<StringImpl>>, ASCIICaseInsensitiveHash> map;
        // A table of common media MIME types and file extensions used when a platform's
        // specific MIME type lookup doesn't have a match for a media file extension.
        static constexpr auto commonMediaTypes = WTF::toArray<TypeExtensionPair>({
            // Ogg
            { "application/ogg"_s, "ogx"_s },
            { "audio/ogg"_s, "ogg"_s },
            { "audio/ogg"_s, "oga"_s },
            { "video/ogg"_s, "ogv"_s },

            // Annodex
            { "application/annodex"_s, "anx"_s },
            { "audio/annodex"_s, "axa"_s },
            { "video/annodex"_s, "axv"_s },
            { "audio/speex"_s, "spx"_s },

            // WebM
            { "video/webm"_s, "webm"_s },
            { "audio/webm"_s, "webm"_s },

            // MPEG
            { "audio/mpeg"_s, "m1a"_s },
            { "audio/mpeg"_s, "m2a"_s },
            { "audio/mpeg"_s, "m1s"_s },
            { "audio/mpeg"_s, "mpa"_s },
            { "video/mpeg"_s, "mpg"_s },
            { "video/mpeg"_s, "m15"_s },
            { "video/mpeg"_s, "m1s"_s },
            { "video/mpeg"_s, "m1v"_s },
            { "video/mpeg"_s, "m75"_s },
            { "video/mpeg"_s, "mpa"_s },
            { "video/mpeg"_s, "mpeg"_s },
            { "video/mpeg"_s, "mpm"_s },
            { "video/mpeg"_s, "mpv"_s },

            // MPEG playlist
            { "application/vnd.apple.mpegurl"_s, "m3u8"_s },
            { "application/mpegurl"_s, "m3u8"_s },
            { "application/x-mpegurl"_s, "m3u8"_s },
            { "audio/mpegurl"_s, "m3url"_s },
            { "audio/x-mpegurl"_s, "m3url"_s },
            { "audio/mpegurl"_s, "m3u"_s },
            { "audio/x-mpegurl"_s, "m3u"_s },

            // MPEG-4
            { "video/x-m4v"_s, "m4v"_s },
            { "audio/x-m4a"_s, "m4a"_s },
            { "audio/x-m4b"_s, "m4b"_s },
            { "audio/x-m4p"_s, "m4p"_s },
            { "audio/mp4"_s, "m4a"_s },

            // MP3
            { "audio/mp3"_s, "mp3"_s },
            { "audio/x-mp3"_s, "mp3"_s },
            { "audio/x-mpeg"_s, "mp3"_s },

            // MPEG-2
            { "video/x-mpeg2"_s, "mp2"_s },
            { "video/mpeg2"_s, "vob"_s },
            { "video/mpeg2"_s, "mod"_s },
            { "video/m2ts"_s, "m2ts"_s },
            { "video/x-m2ts"_s, "m2t"_s },
            { "video/x-m2ts"_s, "ts"_s },

            // 3GP/3GP2
            { "audio/3gpp"_s, "3gpp"_s },
            { "audio/3gpp2"_s, "3g2"_s },
            { "application/x-mpeg"_s, "amc"_s },

            // AAC
            { "audio/aac"_s, "aac"_s },
            { "audio/aac"_s, "adts"_s },
            { "audio/x-aac"_s, "m4r"_s },

            // CoreAudio File
            { "audio/x-caf"_s, "caf"_s },
            { "audio/x-gsm"_s, "gsm"_s },

            // ADPCM
            { "audio/x-wav"_s, "wav"_s },
            { "audio/vnd.wave"_s, "wav"_s },
        });
        for (auto& pair : commonMediaTypes) {
            ASCIILiteral type = pair.type;
            ASCIILiteral extension = pair.extension;
            map.ensure(extension, [type, extension] {
                // First type in the vector must always be the one from mimeTypeForExtension,
                // so we can use the map without also calling mimeTypeForExtension each time.
                Vector<RefPtr<StringImpl>> synonyms;
                RefPtr<StringImpl> systemType = MIMETypeRegistry::mimeTypeForExtension(StringView(extension));
                if (!isEmpty(systemType) && type != systemType)
                    synonyms.append(systemType);
                return synonyms;
            }).iterator->value.append(type);
        }
        return map;
    }();
    return mimeTypesMap;
}

static const Vector<RefPtr<StringImpl>>* typesForCommonExtension(StringView extension)
{
    auto mapEntry = commonMimeTypesMap().find<ASCIICaseInsensitiveStringViewHashTranslator>(extension);
    if (mapEntry == commonMimeTypesMap().end())
        return nullptr;
    return &mapEntry->value;
}

RefPtr<StringImpl> MIMETypeRegistry::mediaMIMETypeForExtension(StringView extension)
{
    auto* vector = typesForCommonExtension(extension);
    if (vector)
        return (*vector)[0];
    return mimeTypeForExtension(extension);
}

std::optional<MIMEType> MIMETypeRegistry::mediaMIMETypeForURL(const URL& url)
{
    RELEASE_ASSERT(isMainThread());

    auto lastPathComponent = url.lastPathComponent();
    size_t position = lastPathComponent.reverseFind('.');
    if (position == notFound)
        return std::nullopt;
    return MIMEType::parse(mediaMIMETypeForExtension(lastPathComponent.substring(position + 1)));
}

RefPtr<StringImpl> MIMETypeRegistry::mimeTypeForPath(StringView path)
{
    if (auto extension = FileSystem::pathExtension(path); !extension.isEmpty()) {
        auto result = mimeTypeForExtension(extension);
        if (length(result))
            return result;
    }
    return defaultMIMEType();
}

bool MIMETypeRegistry::isSupportedImageMIMEType(StringImpl* mimeType)
{
    if (isEmpty(mimeType))
        return false;
#if USE(CG) && ASSERT_ENABLED
    // Ensure supportedImageMIMETypeSet matches defaultSupportedImageTypes().
    static std::once_flag onceFlag;
    std::call_once(onceFlag, [] {
        for (auto& imageType : supportedImageTypes()) {
            auto mimeType = MIMETypeForImageType(imageType);
            ASSERT_IMPLIES(!isEmpty(mimeType), supportedImageMIMETypeSet.contains(mimeType));
        }
    });
#endif

    RefPtr<StringImpl> normalizedMIMEType = normalizedImageMIMEType(mimeType);
    if (supportedImageMIMETypeSet.contains(normalizedMIMEType))
        return true;
    return additionalSupportedImageMIMETypes().contains(normalizedMIMEType);
}

bool MIMETypeRegistry::isSupportedImageVideoOrSVGMIMEType(StringImpl* mimeType)
{
    if (isSupportedImageMIMEType(mimeType) || equalLettersIgnoringASCIICase(mimeType, "image/svg+xml"_s))
        return true;

#if HAVE(AVASSETREADER)
    if (ImageDecoderAVFObjC::supportsContainerType(mimeType))
        return true;
#endif

#if USE(GSTREAMER) && ENABLE(VIDEO)
    if (ImageDecoderGStreamer::supportsContainerType(mimeType))
        return true;
#endif

    return false;
}

std::unique_ptr<MIMETypeRegistryThreadGlobalData> MIMETypeRegistry::createMIMETypeRegistryThreadGlobalData()
{
#if PLATFORM(COCOA)
    RetainPtr<CFArrayRef> supportedTypes = adoptCF(CGImageDestinationCopyTypeIdentifiers());
    HashSet<RefPtr<StringImpl>, ASCIICaseInsensitiveHash> supportedImageMIMETypesForEncoding;
    CFIndex count = CFArrayGetCount(supportedTypes.get());
    for (CFIndex i = 0; i < count; i++) {
        RetainPtr supportedType = checked_cf_cast<CFStringRef>(CFArrayGetValueAtIndex(supportedTypes.get(), i));
        if (!isSupportedImageType(StringImpl::create(supportedType.get()).get()))
            continue;
        RefPtr<StringImpl> mimeType = MIMETypeForImageType(StringImpl::create(supportedType.get()).get());
        if (isEmpty(mimeType))
            continue;
        supportedImageMIMETypesForEncoding.add(WTF::move(mimeType));
    }
#else
    HashSet<RefPtr<StringImpl>, ASCIICaseInsensitiveHash> supportedImageMIMETypesForEncoding = std::initializer_list<RefPtr<StringImpl>> {
#if USE(CG)
        // FIXME: Add Windows support for all the supported UTI's when a way to convert from MIMEType to UTI reliably is found.
        // For now, only support PNG, JPEG and GIF. See <rdar://problem/6095286>.
        "image/png"_s,
        "image/jpeg"_s,
        "image/gif"_s,
#elif USE(CAIRO)
        "image/png"_s,
#elif USE(SKIA)
        "image/png"_s,
        "image/jpeg"_s,
        "image/webp"_s,
#endif
    };
#endif
    return makeUnique<MIMETypeRegistryThreadGlobalData>(WTF::move(supportedImageMIMETypesForEncoding));
}

bool MIMETypeRegistry::isSupportedImageMIMETypeForEncoding(StringImpl* mimeType)
{
    if (isEmpty(mimeType))
        return false;
    return threadGlobalDataSingleton().mimeTypeRegistryThreadGlobalData().supportedImageMIMETypesForEncoding().contains(mimeType);
}

bool MIMETypeRegistry::isSupportedJavaScriptMIMEType(StringView mimeType)
{
    return supportedJavaScriptMIMETypes.contains(mimeType);
}

bool MIMETypeRegistry::isSupportedWebAssemblyMIMEType(StringImpl* mimeType)
{
    return equalLettersIgnoringASCIICase(mimeType, "application/wasm"_s);
}

bool MIMETypeRegistry::isSupportedStyleSheetMIMEType(StringImpl* mimeType)
{
    return equalLettersIgnoringASCIICase(mimeType, "text/css"_s);
}

bool MIMETypeRegistry::isSupportedFontMIMEType(StringImpl* mimeType)
{
    static const unsigned fontLength = 5;
    if (!startsWithLettersIgnoringASCIICase(mimeType, "font/"_s))
        return false;
    auto subtype = StringView { mimeType }.substring(fontLength);
    return equalLettersIgnoringASCIICase(subtype, "woff"_s)
        || equalLettersIgnoringASCIICase(subtype, "woff2"_s)
        || equalLettersIgnoringASCIICase(subtype, "otf"_s)
        || equalLettersIgnoringASCIICase(subtype, "ttf"_s)
        || equalLettersIgnoringASCIICase(subtype, "sfnt"_s);
}

bool MIMETypeRegistry::isTextMediaPlaylistMIMEType(StringImpl* mimeType)
{
    if (startsWithLettersIgnoringASCIICase(mimeType, "application/"_s)) {
        static const unsigned applicationLength = 12;
        auto subtype = StringView { mimeType }.substring(applicationLength);
        return equalLettersIgnoringASCIICase(subtype, "vnd.apple.mpegurl"_s)
            || equalLettersIgnoringASCIICase(subtype, "mpegurl"_s)
            || equalLettersIgnoringASCIICase(subtype, "x-mpegurl"_s);
    }

    if (startsWithLettersIgnoringASCIICase(mimeType, "audio/"_s)) {
        static const unsigned audioLength = 6;
        auto subtype = StringView { mimeType }.substring(audioLength);
        return equalLettersIgnoringASCIICase(subtype, "mpegurl"_s)
            || equalLettersIgnoringASCIICase(subtype, "x-mpegurl"_s);
    }

    return false;
}

// https://mimesniff.spec.whatwg.org/#json-mime-type
bool MIMETypeRegistry::isSupportedJSONMIMEType(StringImpl* mimeType)
{
    if (equalLettersIgnoringASCIICase(mimeType, "text/json"_s) || equalLettersIgnoringASCIICase(mimeType, "application/json"_s))
        return true;

    return isValidMIMETypeWithSuffix(mimeType, "+json"_s);
}

bool MIMETypeRegistry::isSupportedNonImageMIMEType(StringImpl* mimeType)
{
    if (isEmpty(mimeType))
        return false;
    return supportedNonImageMIMETypes().contains(mimeType);
}

bool MIMETypeRegistry::isSupportedMediaMIMEType(StringImpl* mimeType)
{
    if (isEmpty(mimeType))
        return false;
    auto lowercaseType = convertToASCIILowercase(mimeType);
    if (!startsWith(lowercaseType, "video/"_s) && !startsWith(lowercaseType, "audio/"_s) && !startsWith(lowercaseType, "application/"_s))
        return false;
    return supportedMediaMIMETypes().contains(mimeType);
}

bool MIMETypeRegistry::isSupportedTextTrackMIMEType(StringImpl* mimeType)
{
    return equalLettersIgnoringASCIICase(mimeType, "text/vtt"_s);
}

bool MIMETypeRegistry::isUnsupportedTextMIMEType(StringImpl* mimeType)
{
    return unsupportedTextMIMETypesSet.contains(mimeType);
}

bool MIMETypeRegistry::isTextMIMEType(StringImpl* mimeType)
{
    return isSupportedJavaScriptMIMEType(mimeType)
        || isSupportedJSONMIMEType(mimeType) // Render JSON as text/plain.
        || (startsWithLettersIgnoringASCIICase(mimeType, "text/"_s)
            && !equalLettersIgnoringASCIICase(mimeType, "text/html"_s)
            && !equalLettersIgnoringASCIICase(mimeType, "text/xml"_s)
            && !equalLettersIgnoringASCIICase(mimeType, "text/xsl"_s));
}

// https://mimesniff.spec.whatwg.org/#xml-mime-type
bool MIMETypeRegistry::isXMLMIMEType(StringImpl* mimeType)
{
    if (equalLettersIgnoringASCIICase(mimeType, "text/xml"_s) || equalLettersIgnoringASCIICase(mimeType, "application/xml"_s))
        return true;

    return isValidMIMETypeWithSuffix(mimeType, "+xml"_s);
}

bool MIMETypeRegistry::isXMLEntityMIMEType(StringView mimeType)
{
    return equalLettersIgnoringASCIICase(mimeType, "text/xml-external-parsed-entity"_s)
        || equalLettersIgnoringASCIICase(mimeType, "application/xml-external-parsed-entity"_s);
}

bool MIMETypeRegistry::isPDFMIMEType(StringImpl* mimeType)
{
    return pdfMIMETypeSet.contains(mimeType);
}

bool MIMETypeRegistry::canShowMIMEType(StringImpl* mimeType)
{
    if (isSupportedImageMIMEType(mimeType) || isSupportedNonImageMIMEType(mimeType) || isSupportedMediaMIMEType(mimeType))
        return true;

    if (isSupportedJavaScriptMIMEType(mimeType) || isSupportedJSONMIMEType(mimeType))
        return true;

#if USE(QUICK_LOOK)
    if (PreviewConverter::supportsMIMEType(mimeType))
        return true;
#endif

#if ENABLE(MODEL_ELEMENT)
    if (isSupportedModelMIMEType(mimeType) && DeprecatedGlobalSettings::modelDocumentEnabled())
        return true;
#endif

    if (startsWithLettersIgnoringASCIICase(mimeType, "text/"_s))
        return !isUnsupportedTextMIMEType(mimeType);

    return false;
}

const RefPtr<StringImpl>& defaultMIMEType()
{
    static NeverDestroyed<const RefPtr<StringImpl>> defaultMIMEType(MAKE_STATIC_STRING_IMPL("application/octet-stream"));
    return defaultMIMEType;
}

constexpr SortedArraySet usdMIMETypeSet { WTF::toArray<ComparableLettersLiteral>({
    "model/usd"_s, // Unofficial, but supported because we documented this.
    "model/vnd.pixar.usd"_s, // Unofficial, but supported because we documented this.
    "model/vnd.reality"_s,
    "model/vnd.usdz+zip"_s, // The official type: https://www.iana.org/assignments/media-types/model/vnd.usdz+zip
}) };

static constexpr SortedArraySet gltfMIMETypeSet { WTF::toArray<ComparableLettersLiteral>({
    "model/gltf-binary"_s, // The official glTF binary (.glb) format: https://www.iana.org/assignments/media-types/model/gltf-binary
}) };

static constexpr SortedArraySet stlMIMETypeSet { WTF::toArray<ComparableLettersLiteral>({
    "model/stl"_s, // The official type: https://www.iana.org/assignments/media-types/model/stl
}) };

FixedVector<ASCIILiteral> MIMETypeRegistry::usdMIMETypes()
{
    return makeFixedVector(usdMIMETypeSet.array());
}

FixedVector<ASCIILiteral> MIMETypeRegistry::gltfMIMETypes()
{
    return makeFixedVector(gltfMIMETypeSet.array());
}

bool MIMETypeRegistry::isUSDMIMEType(StringImpl* mimeType)
{
    return usdMIMETypeSet.contains(mimeType);
}

bool MIMETypeRegistry::isGLTFMIMEType(StringImpl* mimeType)
{
    return gltfMIMETypeSet.contains(mimeType);
}

bool MIMETypeRegistry::isSTLMIMEType(StringImpl* mimeType)
{
    return stlMIMETypeSet.contains(mimeType);
}

bool MIMETypeRegistry::isSupportedModelMIMEType(StringImpl* mimeType)
{
    return MIMETypeRegistry::isUSDMIMEType(mimeType) || MIMETypeRegistry::isGLTFMIMEType(mimeType) || MIMETypeRegistry::isSTLMIMEType(mimeType);
}

// FIXME: Not great that CURL needs this concept; other platforms do not.
NODELETE static RefPtr<StringImpl> normalizedImageMIMEType(StringImpl* mimeType)
{
#if USE(CURL)
    // FIXME: Since this is only used in isSupportedImageMIMEType, we should consider removing the non-image types below.
    static constexpr SortedArrayMap associationMap { WTF::toArray<std::pair<ComparableLettersLiteral, ASCIILiteral>>({
        { "application/ico"_s, "image/vnd.microsoft.icon"_s },
        { "application/java"_s, "application/java-archive"_s },
        { "application/x-java-archive"_s, "application/java-archive"_s },
        { "application/x-zip-compressed"_s, "application/zip"_s },
        { "audio/flac"_s, "audio/x-flac"_s },
        { "audio/m4a"_s, "audio/mp4"_s },
        { "audio/mid"_s, "audio/midi"_s },
        { "audio/mp3"_s, "audio/mpeg"_s },
        { "audio/mpeg3"_s, "audio/mpeg"_s },
        { "audio/mpegurl"_s, "audio/x-mpegurl"_s },
        { "audio/mpg"_s, "audio/mpeg"_s },
        { "audio/mpg3"_s, "audio/mpeg"_s },
        { "audio/qcp"_s, "audio/qcelp"_s },
        { "audio/sp-midi"_s, "audio/midi"_s },
        { "audio/vnd.qcelp"_s, "audio/qcelp"_s },
        { "audio/vnd.qcp"_s, "audio/qcelp"_s },
        { "audio/vnd.wave"_s, "audio/x-wav"_s },
        { "audio/wav"_s, "audio/x-wav"_s },
        { "audio/x-aac"_s, "audio/aac"_s },
        { "audio/x-amr"_s, "audio/amr"_s },
        { "audio/x-m4a"_s, "audio/mp4"_s },
        { "audio/x-mid"_s, "audio/midi"_s },
        { "audio/x-midi"_s, "audio/midi"_s },
        { "audio/x-mp3"_s, "audio/mpeg"_s },
        { "audio/x-mp4"_s, "audio/mp4"_s },
        { "audio/x-mpeg"_s, "audio/mpeg"_s },
        { "audio/x-mpeg3"_s, "audio/mpeg"_s },
        { "audio/x-mpg"_s, "audio/mpeg"_s },
        { "image/ico"_s, "image/vnd.microsoft.icon"_s },
        { "image/icon"_s, "image/vnd.microsoft.icon"_s },
        { "image/jpg"_s, "image/jpeg"_s },
        { "image/pjpeg"_s, "image/jpeg"_s },
        { "image/vnd.rim.png"_s, "image/png"_s },
        { "image/x-bitmap"_s, "image/bmp"_s },
        { "image/x-bmp"_s, "image/bmp"_s },
        { "image/x-icon"_s, "image/vnd.microsoft.icon"_s },
        { "image/x-ms-bitmap"_s, "image/bmp"_s },
        { "image/x-ms-bmp"_s, "image/bmp"_s },
        { "image/x-png"_s, "image/png"_s },
        { "image/x-windows-bmp"_s, "image/bmp"_s },
        { "text/cache-manifest"_s, "text/plain"_s },
        { "text/ico"_s, "image/vnd.microsoft.icon"_s },
        { "video/3gp"_s, "video/3gpp"_s },
        { "video/avi"_s, "video/x-msvideo"_s },
        { "video/x-m4v"_s, "video/mp4"_s },
        { "video/x-quicktime"_s, "video/quicktime"_s },
    }) };
    auto normalizedType = associationMap.tryGet(mimeType);
    return normalizedType ? RefPtr<StringImpl> { *normalizedType } : RefPtr<StringImpl> { mimeType };
#else
    return mimeType;
#endif
}

static RefPtr<StringImpl> canonicalMIMEType(StringImpl* mimeType)
{
    static constexpr SortedArrayMap aliasMap { WTF::toArray<std::pair<ComparableLettersLiteral, ASCIILiteral>>({
        { "application/x-gzip"_s, "application/gzip"_s },
        { "application/x-zip-compressed"_s, "application/zip"_s },
    }) };
    if (auto canonical = aliasMap.tryGet(mimeType))
        return *canonical;
    return mimeType;
}

static bool isArchiveMIMEType(StringImpl* canonicalizedMIMEType)
{
    static constexpr SortedArraySet archiveMIMETypes { WTF::toArray<ComparableLettersLiteral>({
        "application/gzip"_s,
        "application/java-archive"_s,
        "application/vnd.rar"_s,
        "application/x-7z-compressed"_s,
        "application/x-bzip2"_s,
        "application/x-compressed-tar"_s,
        "application/x-tar"_s,
        "application/x-xz"_s,
        "application/zip"_s,
    }) };
    return archiveMIMETypes.contains(canonicalizedMIMEType);
}

RefPtr<StringImpl> MIMETypeRegistry::appendFileExtensionIfNecessary(StringImpl* filename, StringImpl* mimeType)
{
    if (isEmpty(filename) || contains(filename, '.') || equalIgnoringASCIICase(mimeType, defaultMIMEType()))
        return filename;

    auto preferredExtension = preferredExtensionForMIMEType(mimeType);
    if (isEmpty(preferredExtension))
        return filename;

    return makeString(filename, '.', preferredExtension);
}

RefPtr<StringImpl> MIMETypeRegistry::correctExtensionForMIMEType(StringImpl* suggestedFilename, StringImpl* mimeType)
{
    if (isEmpty(suggestedFilename) || isEmpty(mimeType)
        || equal(mimeType, defaultMIMEType()) || equal(mimeType, "text/plain"_s))
        return suggestedFilename;

    auto preferredExtension = preferredExtensionForMIMEType(mimeType);
    if (isEmpty(preferredExtension))
        return suggestedFilename;

    auto dotPosition = reverseFind(suggestedFilename, '.');
    if (dotPosition == notFound)
        return makeString(suggestedFilename, '.', preferredExtension);

    auto currentExtension = substring(suggestedFilename, dotPosition + 1);
    auto extensionMIMEType = canonicalMIMEType(mimeTypeForExtension(currentExtension));
    auto responseMIMEType = canonicalMIMEType(mimeType);
    if (!equalIgnoringASCIICase(extensionMIMEType, responseMIMEType)) {
        if (isArchiveMIMEType(extensionMIMEType) && isArchiveMIMEType(responseMIMEType))
            return suggestedFilename;
        return makeString(left(suggestedFilename, dotPosition), '.', preferredExtension);
    }

    // Only strip the middle extension if it belongs to a different major MIME type to preserve compound extensions (e.g. ".tar.gz").
    auto basePart = left(suggestedFilename, dotPosition);
    auto secondDotPosition = reverseFind(basePart, '.');
    if (secondDotPosition == notFound)
        return suggestedFilename;

    auto middleMIMEType = mimeTypeForExtension(substring(basePart, secondDotPosition + 1));
    if (!isEmpty(middleMIMEType)) {
        auto slashPosition = find(mimeType, '/');
        auto middleSlashPosition = find(middleMIMEType, '/');
        if (slashPosition != notFound && middleSlashPosition != notFound
            && !equal(left(mimeType, slashPosition), left(middleMIMEType, middleSlashPosition)))
            return makeString(left(basePart, secondDotPosition), '.', preferredExtension);
    }

    return suggestedFilename;
}

static inline RefPtr<StringImpl> trimmedExtension(StringImpl* extension)
{
    return startsWith(extension, '.') ? right(extension, length(extension) - 1) : RefPtr { extension };
}

RefPtr<StringImpl> MIMETypeRegistry::preferredImageMIMETypeForEncoding(const Vector<RefPtr<StringImpl>>& mimeTypes, const Vector<RefPtr<StringImpl>>& extensions)
{
    auto allowedMIMETypes = MIMETypeRegistry::allowedMIMETypes(mimeTypes, extensions);

    auto position = allowedMIMETypes.findIf([](const auto& mimeType) {
        return MIMETypeRegistry::isSupportedImageMIMETypeForEncoding(mimeType);
    });
    
    return position != notFound ? allowedMIMETypes[position] : nullString();
}

bool MIMETypeRegistry::containsImageMIMETypeForEncoding(const Vector<RefPtr<StringImpl>>& mimeTypes, const Vector<RefPtr<StringImpl>>& extensions)
{
    return !!MIMETypeRegistry::preferredImageMIMETypeForEncoding(mimeTypes, extensions);
}

static void appendIfNotContainsEqualString(Vector<RefPtr<StringImpl>>& vector, RefPtr<StringImpl>&& string)
{
    if (!vector.containsIf([&](auto& item) { return equal(item, string); }))
        vector.append(WTF::move(string));
}

Vector<RefPtr<StringImpl>> MIMETypeRegistry::allowedMIMETypes(const Vector<RefPtr<StringImpl>>& mimeTypes, const Vector<RefPtr<StringImpl>>& extensions)
{
    Vector<RefPtr<StringImpl>> allowedMIMETypes;

    for (auto& mimeType : mimeTypes)
        appendIfNotContainsEqualString(allowedMIMETypes, convertToASCIILowercase(mimeType));

    for (auto& extension : extensions) {
        auto mimeType = MIMETypeRegistry::mimeTypeForExtension(trimmedExtension(extension));
        if (isEmpty(mimeType))
            continue;
        appendIfNotContainsEqualString(allowedMIMETypes, convertToASCIILowercase(mimeType));
    }

    return allowedMIMETypes;
}

Vector<RefPtr<StringImpl>> MIMETypeRegistry::allowedFileExtensions(const Vector<RefPtr<StringImpl>>& mimeTypes, const Vector<RefPtr<StringImpl>>& extensions)
{
    Vector<RefPtr<StringImpl>> allowedFileExtensions;

    for (auto& mimeType : mimeTypes) {
        for (auto& extension : MIMETypeRegistry::extensionsForMIMEType(mimeType))
            appendIfNotContainsEqualString(allowedFileExtensions, RefPtr { extension });
    }

    for (auto& extension : extensions)
        appendIfNotContainsEqualString(allowedFileExtensions, trimmedExtension(extension));

    return allowedFileExtensions;
}

bool MIMETypeRegistry::isJPEGMIMEType(StringImpl* mimeType)
{
#if USE(CG)
    auto destinationUTI = utiFromImageBufferMIMEType(mimeType);
    if (!destinationUTI)
        return false;
    return CFEqual(destinationUTI.get(), jpegUTI());
#else
    return equal(mimeType, "image/jpeg"_s) || equal(mimeType, "image/jpg"_s);
#endif
}

bool MIMETypeRegistry::isWebArchiveMIMEType(StringImpl* mimeType)
{
    using MIMETypeHashSet = HashSet<RefPtr<StringImpl>, ASCIICaseInsensitiveHash>;
    static NeverDestroyed<MIMETypeHashSet> webArchiveMIMETypes {
        MIMETypeHashSet {
            "application/x-webarchive"_s,
            "application/x-mimearchive"_s,
            "multipart/related"_s,
#if PLATFORM(GTK)
            "message/rfc822"_s,
#endif
        }
    };

    return mimeType && webArchiveMIMETypes.get().contains(mimeType);
}
} // namespace WebCore
