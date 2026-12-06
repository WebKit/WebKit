/*
 *  Copyright (C) 2007 Holger Hans Peter Freyther
 *  Copyright (C) 2007 Alp Toker <alp@atoker.com>
 *  Copyright (C) 2014-2015, 2025 Igalia S.L.
 *  Copyright (C) 2025 Microsoft Corporation. All rights reserved.
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Lesser General Public
 *  License as published by the Free Software Foundation; either
 *  version 2 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Lesser General Public License for more details.
 *
 *  You should have received a copy of the GNU Lesser General Public
 *  License along with this library; if not, write to the Free Software
 *  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 */

#include "config.h"
#include "Pasteboard.h"

#include "Color.h"
#include "CommonAtomStrings.h"
#include "DragData.h"
#include "MIMETypeRegistry.h"
#include "NotImplemented.h"
#include "PasteboardStrategy.h"
#include "PlatformStrategies.h"
#include "SelectionData.h"
#include "SharedBuffer.h"
#include <wtf/URL.h>

namespace WebCore {

enum ClipboardDataType {
    ClipboardDataTypeText,
    ClipboardDataTypeMarkup,
    ClipboardDataTypeURIList,
    ClipboardDataTypeURL,
    ClipboardDataTypeImage,
    ClipboardDataTypeUnknown
};

static ASCIILiteral pasteboardCustomDataType()
{
#if PLATFORM(GTK)
    return PasteboardCustomData::gtkType();
#elif PLATFORM(WPE)
    return PasteboardCustomData::wpeType();
#endif
}

std::unique_ptr<Pasteboard> Pasteboard::createForCopyAndPaste(std::unique_ptr<PasteboardContext>&& context)
{
    return makeUnique<Pasteboard>(WTF::move(context), "CLIPBOARD"_si);
}

#if ENABLE(DRAG_SUPPORT)
std::unique_ptr<Pasteboard> Pasteboard::createForDragAndDrop(std::unique_ptr<PasteboardContext>&& context)
{
    return makeUnique<Pasteboard>(WTF::move(context), SelectionData());
}

std::unique_ptr<Pasteboard> Pasteboard::create(const DragData& dragData)
{
    ASSERT(dragData.platformData());
    return makeUnique<Pasteboard>(dragData.createPasteboardContext(), *dragData.platformData());
}

Pasteboard::Pasteboard(std::unique_ptr<PasteboardContext>&& context, SelectionData&& selectionData)
    : m_context(WTF::move(context))
    , m_selectionData(WTF::move(selectionData))
{
}

Pasteboard::Pasteboard(std::unique_ptr<PasteboardContext>&& context, SelectionData& selectionData)
    : m_context(WTF::move(context))
    , m_selectionData(selectionData)
{
}
#endif

Pasteboard::Pasteboard(std::unique_ptr<PasteboardContext>&& context, StringImpl* name)
    : m_context(WTF::move(context))
    , m_name(name)
    , m_changeCount(platformStrategies()->pasteboardStrategy()->changeCount(m_name))
{
}

Pasteboard::Pasteboard(std::unique_ptr<PasteboardContext>&& context)
    : m_context(WTF::move(context))
{
}

Pasteboard::~Pasteboard() = default;

#if ENABLE(DRAG_SUPPORT)
const SelectionData& Pasteboard::selectionData() const
{
    ASSERT(m_selectionData);
    return *m_selectionData;
}
#endif

static ClipboardDataType selectionDataTypeFromHTMLClipboardType(StringImpl* type)
{
    // From the Mac port: Ignore any trailing charset - JS strings are
    // Unicode, which encapsulates the charset issue.
    if (equal(type, textPlainContentTypeAtom()))
        return ClipboardDataTypeText;
    if (equal(type, textHTMLContentTypeAtom()))
        return ClipboardDataTypeMarkup;
    if (equal(type, "Files"_s) || equal(type, "text/uri-list"_s))
        return ClipboardDataTypeURIList;

    // Not a known type, so just default to using the text portion.
    return ClipboardDataTypeUnknown;
}

void Pasteboard::writeString(StringImpl* type, StringImpl* data)
{
    ASSERT(m_selectionData);
    switch (selectionDataTypeFromHTMLClipboardType(type)) {
    case ClipboardDataTypeURIList:
    case ClipboardDataTypeURL:
        if (URL { data }.protocolIsFile())
            break;
        m_selectionData->setURIList(data);
        break;
    case ClipboardDataTypeMarkup:
        m_selectionData->setMarkup(data);
        break;
    case ClipboardDataTypeText:
        m_selectionData->setText(data);
        break;
    case ClipboardDataTypeUnknown:
    case ClipboardDataTypeImage:
        break;
    }
}

void Pasteboard::writePlainText(StringImpl* text, SmartReplaceOption smartReplaceOption)
{
    if (m_selectionData) {
        m_selectionData->clearAll();
        m_selectionData->setText(text);
        m_selectionData->setCanSmartReplace(smartReplaceOption == CanSmartReplace);
    } else {
        SelectionData data;
        data.setText(text);
        data.setCanSmartReplace(smartReplaceOption == CanSmartReplace);
        platformStrategies()->pasteboardStrategy()->writeToClipboard(m_name, WTF::move(data));
    }
}

void Pasteboard::write(const PasteboardURL& pasteboardURL)
{
    ASSERT(!pasteboardURL.url.isEmpty());
    if (m_selectionData) {
        m_selectionData->clearAll();
        m_selectionData->setURL(pasteboardURL.url, pasteboardURL.title);
    } else {
        SelectionData data;
        data.setURL(pasteboardURL.url, pasteboardURL.title);
        platformStrategies()->pasteboardStrategy()->writeToClipboard(m_name, WTF::move(data));
    }
}

void Pasteboard::writeTrustworthyWebURLsPboardType(const PasteboardURL&)
{
    notImplemented();
}

void Pasteboard::write(PasteboardImage&& pasteboardImage)
{
    if (m_selectionData) {
        m_selectionData->clearAll();
        if (!pasteboardImage.url.url.isEmpty()) {
            m_selectionData->setURL(pasteboardImage.url.url, pasteboardImage.url.title);
            m_selectionData->setMarkup(pasteboardImage.url.markup);
        }
        m_selectionData->setImage(WTF::move(pasteboardImage.bitmap));
    } else {
        SelectionData data;
        if (!isEmpty(pasteboardImage.url.markup))
            data.setMarkup(pasteboardImage.url.markup);
        data.setImage(WTF::move(pasteboardImage.bitmap));
        platformStrategies()->pasteboardStrategy()->writeToClipboard(m_name, WTF::move(data));
    }
}

void Pasteboard::write(const PasteboardBuffer&)
{
}

void Pasteboard::write(const PasteboardWebContent& pasteboardContent)
{
    if (m_selectionData) {
        m_selectionData->clearAll();
        m_selectionData->setText(pasteboardContent.text);
        m_selectionData->setMarkup(pasteboardContent.markup);
        m_selectionData->setCanSmartReplace(pasteboardContent.canSmartCopyOrDelete);
        PasteboardCustomData customData;
        customData.setOrigin(pasteboardContent.contentOrigin);
        m_selectionData->setCustomData(customData.createSharedBuffer());
    } else {
        SelectionData data;
        data.setText(pasteboardContent.text);
        data.setMarkup(pasteboardContent.markup);
        data.setCanSmartReplace(pasteboardContent.canSmartCopyOrDelete);
        PasteboardCustomData customData;
        customData.setOrigin(pasteboardContent.contentOrigin);
        data.setCustomData(customData.createSharedBuffer());
        platformStrategies()->pasteboardStrategy()->writeToClipboard(m_name, WTF::move(data));
    }
}

void Pasteboard::clear()
{
    if (!m_selectionData) {
        platformStrategies()->pasteboardStrategy()->clearClipboard(m_name);
        return;
    }

    // We do not clear filenames. According to the spec: "The clearData() method
    // does not affect whether any files were included in the drag, so the types
    // attribute's list might still not be empty after calling clearData() (it would
    // still contain the "Files" string if any files were included in the drag)."
    m_selectionData->clearAllExceptFilenames();
}

void Pasteboard::clear(StringImpl* type)
{
    ASSERT(m_selectionData);
    switch (selectionDataTypeFromHTMLClipboardType(type)) {
    case ClipboardDataTypeURIList:
    case ClipboardDataTypeURL:
        m_selectionData->clearURIList();
        break;
    case ClipboardDataTypeMarkup:
        m_selectionData->clearMarkup();
        break;
    case ClipboardDataTypeText:
        m_selectionData->clearText();
        break;
    case ClipboardDataTypeImage:
        m_selectionData->clearImage();
        break;
    case ClipboardDataTypeUnknown:
        m_selectionData->clearAll();
        break;
    }
}

#if ENABLE(DRAG_SUPPORT)
void Pasteboard::setDragImage(DragImage&&, const IntPoint&)
{
}
#endif

static constexpr std::array<ASCIILiteral, 6> imageTypes = { "image/png"_s, "image/jpeg"_s, "image/gif"_s, "image/bmp"_s, "image/vnd.microsoft.icon"_s, "image/x-icon"_s };

static ASCIILiteral imageTypeToFakeFilename(const ASCIILiteral& type)
{
    if (type == "image/png"_s)
        return "image.png"_s;
    if (type == "image/jpeg"_s)
        return "image.jpeg"_s;
    if (type == "image/gif"_s)
        return "image.gif"_s;
    if (type == "image/bmp"_s)
        return "image.bmp"_s;
    if (type == "image/vnd.microsoft.icon"_s || type == "image/x-icon"_s)
        return "image.ico"_s;

    ASSERT_NOT_REACHED();
    return { };
}

void Pasteboard::read(PasteboardWebContentReader& reader, WebContentReadingPolicy policy, std::optional<size_t>)
{
    reader.setContentOrigin(readOrigin());

    if (m_selectionData) {
        if (m_selectionData->hasMarkup() && reader.readHTML(m_selectionData->markup()))
            return;

        if (policy == WebContentReadingPolicy::OnlyRichTextTypes)
            return;

        if (m_selectionData->hasFilenames() && reader.readFilePaths(m_selectionData->filenames()))
            return;

        if (m_selectionData->hasText() && reader.readPlainText(m_selectionData->text()))
            return;

        return;
    }

    auto types = platformStrategies()->pasteboardStrategy()->types(m_name);
    if (types.contains("text/html"_s)) {
        auto text = platformStrategies()->pasteboardStrategy()->readTextFromClipboard(m_name, "text/html"_si);
        if (text && reader.readHTML(text))
            return;
    }

    if (policy == WebContentReadingPolicy::OnlyRichTextTypes)
        return;

    for (const auto& imageType : imageTypes) {
        if (types.contains(imageType)) {
            auto buffer = platformStrategies()->pasteboardStrategy()->readBufferFromClipboard(m_name, StringImpl::create(imageType).ptr());
            if (!buffer->isEmpty() && reader.readImage(buffer.releaseNonNull(), StringImpl::create(imageType).ptr()))
                return;
        }
    }

    if (types.contains("text/uri-list"_s)) {
        auto filePaths = platformStrategies()->pasteboardStrategy()->readFilePathsFromClipboard(m_name);
        if (reader.readFilePaths(filePaths))
            return;
    }

    if (types.contains("text/plain"_s)) {
        auto text = platformStrategies()->pasteboardStrategy()->readTextFromClipboard(m_name, "text/plain"_si);
        if (text && reader.readPlainText(text))
            return;
    }

    if (types.contains("text/plain;charset=utf-8"_s)) {
        auto text = platformStrategies()->pasteboardStrategy()->readTextFromClipboard(m_name, "text/plain;charset=utf-8"_si);
        if (text && reader.readPlainText(text))
            return;
    }
}

void Pasteboard::read(PasteboardFileReader& reader, std::optional<size_t>)
{
    if (m_selectionData) {
        for (const auto& filePath : m_selectionData->filenames())
            reader.readFilename(filePath);
        return;
    }

    auto filePaths = platformStrategies()->pasteboardStrategy()->readFilePathsFromClipboard(m_name);
    if (!filePaths.isEmpty()) {
        for (const auto& filePath : filePaths)
            reader.readFilename(filePath);
        return;
    }

    for (const auto& imageType : imageTypes) {
        RefPtr<StringImpl> type = imageType;
        if (!reader.shouldReadBuffer(type.get()))
            continue;
        if (auto buffer = readBuffer(0, type.get())) {
            reader.readBuffer(RefPtr<StringImpl> { imageTypeToFakeFilename(imageType) }.get(), type.get(), buffer.releaseNonNull());
            return;
        }
    }

    static constexpr auto svgImageType = "image/svg+xml"_s;
    RefPtr<StringImpl> svgType = svgImageType;
    if (reader.shouldReadBuffer(svgType.get())) {
        if (auto buffer = readBuffer(0, svgType.get()))
            reader.readBuffer("image.svg"_si, svgType.get(), buffer.releaseNonNull());
    }
}

bool Pasteboard::hasData()
{
    if (m_selectionData)
        return m_selectionData->hasText() || m_selectionData->hasMarkup() || m_selectionData->hasURIList() || m_selectionData->hasImage() || m_selectionData->hasCustomData();
    return !platformStrategies()->pasteboardStrategy()->types(m_name).isEmpty();
}

Vector<RefPtr<StringImpl>> Pasteboard::typesSafeForBindings(StringImpl* origin)
{
    if (m_selectionData) {
        OrderedHashSet<RefPtr<StringImpl>> types;
        if (auto& buffer = m_selectionData->customData()) {
            auto customData = PasteboardCustomData::fromSharedBuffer(*buffer);
            if (equal(customData.origin(), origin)) {
                for (auto& type : customData.orderedTypes())
                    types.add(type);
            }
        }

        if (m_selectionData->hasText())
            types.add(textPlainContentTypeAtom());
        if (m_selectionData->hasMarkup())
            types.add(textHTMLContentTypeAtom());
        if (m_selectionData->hasURIList())
            types.add("text/uri-list"_s);

        return copyToVector(types);
    }

    return platformStrategies()->pasteboardStrategy()->typesSafeForDOMToReadAndWrite(m_name, origin, context());
}

Vector<RefPtr<StringImpl>> Pasteboard::typesForLegacyUnsafeBindings()
{
    if (!m_selectionData)
        return platformStrategies()->pasteboardStrategy()->types(m_name);

    Vector<RefPtr<StringImpl>> types;
    if (m_selectionData->hasText()) {
        types.append(textPlainContentTypeAtom());
        types.append("Text"_s);
        types.append("text"_s);
    }

    if (m_selectionData->hasMarkup())
        types.append(textHTMLContentTypeAtom());

    if (m_selectionData->hasURIList()) {
        types.append("text/uri-list"_s);
        types.append("URL"_s);
    }

    return types;
}

RefPtr<StringImpl> Pasteboard::readOrigin()
{
    if (m_selectionData) {
        if (auto& buffer = m_selectionData->customData())
            return PasteboardCustomData::fromSharedBuffer(*buffer).origin();

        return { };
    }

    // FIXME: cache custom data?
    if (auto buffer = platformStrategies()->pasteboardStrategy()->readBufferFromClipboard(m_name, StringImpl::create(pasteboardCustomDataType()).ptr()))
        return PasteboardCustomData::fromSharedBuffer(*buffer).origin();

    return { };
}

RefPtr<StringImpl> Pasteboard::readString(StringImpl* type)
{
    if (!m_selectionData)
        return platformStrategies()->pasteboardStrategy()->readTextFromClipboard(m_name, type);

    switch (selectionDataTypeFromHTMLClipboardType(type)) {
    case ClipboardDataTypeURIList:
        return m_selectionData->uriList();
    case ClipboardDataTypeURL:
        return m_selectionData->url().string();
    case ClipboardDataTypeMarkup:
        return m_selectionData->markup();
    case ClipboardDataTypeText:
        return m_selectionData->text();
    case ClipboardDataTypeUnknown:
    case ClipboardDataTypeImage:
        break;
    }

    return { };
}

RefPtr<StringImpl> Pasteboard::readStringInCustomData(StringImpl* type)
{
    if (m_selectionData) {
        if (auto& buffer = m_selectionData->customData())
            return PasteboardCustomData::fromSharedBuffer(*buffer).readStringInCustomData(type);

        return { };
    }

    // FIXME: cache custom data?
    if (auto buffer = platformStrategies()->pasteboardStrategy()->readBufferFromClipboard(m_name, StringImpl::create(pasteboardCustomDataType()).ptr()))
        return PasteboardCustomData::fromSharedBuffer(*buffer).readStringInCustomData(type);

    return { };
}

Pasteboard::FileContentState Pasteboard::fileContentState()
{
    if (m_selectionData) {
        if (!m_selectionData->filenames().isEmpty())
            return FileContentState::MayContainFilePaths;
        if (m_selectionData->hasImage())
            return FileContentState::InMemoryImage;
        return FileContentState::NoFileOrImageData;
    }

    auto types = platformStrategies()->pasteboardStrategy()->types(m_name);
    if (types.contains("text/uri-list"_s)) {
        auto filePaths = platformStrategies()->pasteboardStrategy()->readFilePathsFromClipboard(m_name);
        if (!filePaths.isEmpty())
            return FileContentState::MayContainFilePaths;
    }

    auto result = types.findIf([](StringImpl* type) {
        return MIMETypeRegistry::isSupportedImageMIMEType(type);
    });
    return result == notFound ? FileContentState::NoFileOrImageData : FileContentState::InMemoryImage;
}

void Pasteboard::writeMarkup(StringImpl*)
{
}

void Pasteboard::writeCustomData(const Vector<PasteboardCustomData>& data, PasteboardWriteType)
{
    if (m_selectionData) {
        if (!data.isEmpty()) {
            const auto& customData = data[0];
            customData.forEachPlatformString([this] (auto* type, auto* string) {
                writeString(type, string);
            });
            if (customData.hasSameOriginCustomData() || !isEmpty(customData.origin()))
                m_selectionData->setCustomData(customData.createSharedBuffer());
        }
        return;
    }

    auto sanitizedData = data;
    for (auto& customData : sanitizedData) {
        if (URL { customData.readString("text/uri-list"_s) }.protocolIsFile())
            customData.clear("text/uri-list"_s);
    }

    m_changeCount = platformStrategies()->pasteboardStrategy()->writeCustomData(sanitizedData, m_name, context());
}

void Pasteboard::write(const Color&)
{
}

int64_t Pasteboard::changeCount() const
{
    if (m_selectionData)
        return 0;
    return platformStrategies()->pasteboardStrategy()->changeCount(m_name);
}

} // namespace WebCore
