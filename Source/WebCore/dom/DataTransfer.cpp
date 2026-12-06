/*
 * Copyright (C) 2006-2025 Apple Inc. All rights reserved.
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
#include "DataTransfer.h"

#include "CachedImage.h"
#include "CachedImageClient.h"
#include "CommonAtomStrings.h"
#include "DataTransferItem.h"
#include "DataTransferItemList.h"
#include "DefaultSizing.h"
#include "DeprecatedGlobalSettings.h"
#include "DocumentFragment.h"
#include "DocumentPage.h"
#include "DocumentQuirks.h"
#include "DocumentView.h"
#include "DragController.h"
#include "DragData.h"
#include "Editor.h"
#include "FileList.h"
#include "FrameDestructionObserverInlines.h"
#include "FrameLoader.h"
#include "HTMLImageElement.h"
#include "HostWindow.h"
#include "Image.h"
#include "LocalFrame.h"
#include "LocalFrameView.h"
#include "NativeImage.h"
#include "NodeDocument.h"
#include "Page.h"
#include "PagePasteboardContext.h"
#include "Pasteboard.h"
#include "Settings.h"
#include "StaticPasteboard.h"
#include "WebContentReader.h"
#include "WebCorePasteboardFileReader.h"
#include "markup.h"
#include <wtf/TZoneMallocInlines.h>
#include <wtf/URLParser.h>
#include <wtf/unicode/CharacterNames.h>

namespace WebCore {

#if ENABLE(DRAG_SUPPORT)

class DragImageLoader final : public CachedImageClient, public RefCounted<DragImageLoader> {
    WTF_MAKE_TZONE_ALLOCATED(DragImageLoader);
    WTF_MAKE_NONCOPYABLE(DragImageLoader);
public:
    NODELETE static Ref<DragImageLoader> create(DataTransfer&, const Document&);
    void startLoading(CachedResourceHandle<CachedImage>&);
    void stopLoading(CachedResourceHandle<CachedImage>&);
    NODELETE void moveToDataTransfer(DataTransfer&);

    // CachedResourceClient.
    void ref() const final { RefCounted::ref(); }
    void deref() const final { RefCounted::deref(); }

private:
    DragImageLoader(DataTransfer&, const Document&);

    void imageChanged(CachedImage*, const IntRect*) override;

    WeakPtr<DataTransfer> m_dataTransfer;
    WeakPtr<Document, WeakPtrImplWithEventTargetData> m_document;
};

WTF_MAKE_TZONE_ALLOCATED_IMPL(DragImageLoader);

#endif

DataTransfer::DataTransfer(StoreMode mode, std::unique_ptr<Pasteboard> pasteboard, Type type, RefPtr<StringImpl>&& effectAllowed)
    : m_storeMode(mode)
    , m_pasteboard(WTF::move(pasteboard))
#if ENABLE(DRAG_SUPPORT)
    , m_dropEffect("uninitialized"_si)
    , m_effectAllowed(WTF::move(effectAllowed))
    , m_type(type)
    , m_shouldUpdateDragImage(false)
#endif
{
#if !ENABLE(DRAG_SUPPORT)
    UNUSED_PARAM(effectAllowed);
    ASSERT_UNUSED(type, type != Type::DragAndDropData && type != Type::DragAndDropFiles);
#endif
}

Ref<DataTransfer> DataTransfer::createForCopyAndPaste(const Document& document, StoreMode storeMode, std::unique_ptr<Pasteboard>&& pasteboard)
{
    auto dataTransfer = adoptRef(*new DataTransfer(storeMode, WTF::move(pasteboard)));
    dataTransfer->m_originIdentifier = document.originIdentifierForPasteboard();
    return dataTransfer;
}

Ref<DataTransfer> DataTransfer::create()
{
    return adoptRef(*new DataTransfer(StoreMode::ReadWrite, makeUnique<StaticPasteboard>(), Type::CopyAndPaste, "none"_si));
}

DataTransfer::~DataTransfer()
{
#if ENABLE(DRAG_SUPPORT)
    if (RefPtr dragImageLoader = m_dragImageLoader; dragImageLoader && m_dragImage)
        dragImageLoader->stopLoading(m_dragImage);
#endif
}

bool DataTransfer::canReadTypes() const
{
    return m_storeMode == StoreMode::Readonly || m_storeMode == StoreMode::Protected || m_storeMode == StoreMode::ReadWrite;
}

bool DataTransfer::canReadData() const
{
    return m_storeMode == StoreMode::Readonly || m_storeMode == StoreMode::ReadWrite;
}

bool DataTransfer::canWriteData() const
{
    return m_storeMode == StoreMode::ReadWrite;
}

static RefPtr<StringImpl> normalizeType(StringImpl* type)
{
    if (!type)
        return type;

    auto lowercaseType = convertToASCIILowercase(trim(type, isASCIIWhitespace));
    if (equal(lowercaseType, "text"_s) || equal(lowercaseType, textPlainContentTypeAtom()) || startsWith(lowercaseType, "text/plain;"_s))
        return textPlainContentTypeAtom();
    if (equal(lowercaseType, "url"_s) || startsWith(lowercaseType, "text/uri-list;"_s))
        return "text/uri-list"_si;
    if (startsWith(lowercaseType, "text/html;"_s))
        return textHTMLContentTypeAtom();

    return lowercaseType;
}

// Parses text/uri-list data as described by RFC 2483 and returns the first URL it contains,
// skipping the comment lines that specification defines as well as lines that cannot be URLs.
static RefPtr<StringImpl> firstURLFromURIList(StringView uriList)
{
    // split() elides empty entries, and trimming removes the CR of a CRLF line ending.
    for (auto line : uriList.split('\n')) {
        auto url = line.trim(isASCIIWhitespace);
        if (url.isEmpty() || url.startsWith('#'))
            continue;
        return url.toString();
    }
    return emptyString();
}

void DataTransfer::clearData(StringImpl* type)
{
    if (!canWriteData())
        return;

    RefPtr<StringImpl> normalizedType = normalizeType(type);
    if (!normalizedType)
        m_pasteboard->clear();
    else
        m_pasteboard->clear(normalizedType);
    if (m_itemList)
        m_itemList->didClearStringData(normalizedType);
}

static RefPtr<StringImpl> readURLsFromPasteboardAsString(Page* page, Pasteboard& pasteboard, NOESCAPE const Function<bool(StringImpl*)>& shouldIncludeURL)
{
    StringBuilder urlList;
    auto urlStrings = pasteboard.readAllStrings("text/uri-list"_si);
    if (page) {
        urlStrings = urlStrings.map([&](auto& string) {
            return page->applyLinkDecorationFiltering(string, LinkDecorationFilteringTrigger::Paste);
        });
    }

    urlStrings.removeAllMatching([&](auto& string) {
        return !shouldIncludeURL(string);
    });

    return makeStringByJoining(urlStrings, "\n"_si);
}

RefPtr<StringImpl> DataTransfer::getDataForItem(Document& document, StringImpl* type) const
{
    if (!canReadData())
        return { };

    auto lowercaseType = convertToASCIILowercase(trim(type, isASCIIWhitespace));
    if (shouldSuppressGetAndSetDataToAvoidExposingFilePaths()) {
        if (equal(lowercaseType, "text/uri-list"_s)) {
            return readURLsFromPasteboardAsString(protect(document.page()), *m_pasteboard, [] (auto* urlString) {
                return Pasteboard::canExposeURLToDOMWhenPasteboardContainsFiles(urlString);
            });
        }

        if (equal(lowercaseType, textHTMLContentTypeAtom()) && DeprecatedGlobalSettings::customPasteboardDataEnabled()) {
            // If the pasteboard contains files and the page requests 'text/html', we only read from rich text types to prevent file
            // paths from leaking (e.g. from plain text data on the pasteboard) since we sanitize cross-origin markup. However, if
            // custom pasteboard data is disabled, then we can't ensure that the markup we deliver is sanitized, so we fall back to
            // current behavior and return an empty string.
            return readStringFromPasteboard(document, lowercaseType, WebContentReadingPolicy::OnlyRichTextTypes);
        }

        return { };
    }

    return readStringFromPasteboard(document, lowercaseType, WebContentReadingPolicy::AnyType);
}

RefPtr<StringImpl> DataTransfer::readStringFromPasteboard(Document& document, StringImpl* lowercaseType, WebContentReadingPolicy policy) const
{
    if (!DeprecatedGlobalSettings::customPasteboardDataEnabled())
        return m_pasteboard->readString(lowercaseType);

    // StaticPasteboard is only used to stage data written by websites before being committed to the system pasteboard.
    bool isSameOrigin = is<StaticPasteboard>(*m_pasteboard) || (!!m_originIdentifier && equal(m_originIdentifier, m_pasteboard->readOrigin()));
    if (isSameOrigin) {
        RefPtr<StringImpl> value = m_pasteboard->readStringInCustomData(lowercaseType);
        if (value)
            return value;
    }
    if (!Pasteboard::isSafeTypeForDOMToReadAndWrite(lowercaseType))
        return { };

    if (!is<StaticPasteboard>(*m_pasteboard) && equal(lowercaseType, textHTMLContentTypeAtom())) {
        if (!document.frame())
            return { };
        WebContentMarkupReader reader { protect(document.frame()).releaseNonNull() };
        m_pasteboard->read(reader, policy);
        return reader.takeMarkup();
    }

    if (!is<StaticPasteboard>(*m_pasteboard) && equal(lowercaseType, "text/uri-list"_s)) {
        return readURLsFromPasteboardAsString(protect(document.page()).get(), *m_pasteboard, [] (auto*) {
            return true;
        });
    }

    auto string = m_pasteboard->readString(lowercaseType);
    if (RefPtr page = document.page())
        return page->applyLinkDecorationFiltering(string, LinkDecorationFilteringTrigger::Paste);

    return string;
}

RefPtr<StringImpl> DataTransfer::getData(Document& document, StringImpl* type) const
{
    // https://html.spec.whatwg.org/multipage/dnd.html#dom-datatransfer-getdata
    // Step 6 sets the convert-to-URL flag when the requested format is "url", and step 9
    // then replaces the text/uri-list data with the first URL it contains.
    bool convertToURL = equalLettersIgnoringASCIICase(StringView { type }.trim(isASCIIWhitespace), "url"_s);

    auto data = getDataForItem(document, normalizeType(type));
    if (!convertToURL)
        return data;

    return firstURLFromURIList(data);
}

bool DataTransfer::shouldSuppressGetAndSetDataToAvoidExposingFilePaths() const
{
    if (!forFileDrag() && !DeprecatedGlobalSettings::customPasteboardDataEnabled())
        return false;
    return m_pasteboard->fileContentState() == Pasteboard::FileContentState::MayContainFilePaths;
}

bool DataTransfer::allowsFileAccess() const
{
#if PLATFORM(COCOA)
    return !forDrag() || forFileDrag();
#elif PLATFORM(GTK) || PLATFORM(WPE)
    // File drag access is disabled until https://webkit.org/b/271957 is resolved for GTK/WPE ports.
    // In-memory image paste does not access files on disk, so it is safe to allow.
    return !forDrag() && m_pasteboard && m_pasteboard->fileContentState() == Pasteboard::FileContentState::InMemoryImage;
#else
    // Check https://webkit.org/b/271957 before allowing file access for your port.
    return false;
#endif
}

void DataTransfer::setData(Document& document, StringImpl* type, StringImpl* data)
{
    if (!canWriteData())
        return;

    if (shouldSuppressGetAndSetDataToAvoidExposingFilePaths())
        return;

    auto normalizedType = normalizeType(type);
    setDataFromItemList(document, normalizedType, data);
    if (m_itemList)
        m_itemList->didSetStringData(normalizedType);
}

void DataTransfer::setDataFromItemList(Document& document, StringImpl* type, StringImpl* data)
{
    ASSERT(canWriteData());

    auto& pasteboard = downcast<StaticPasteboard>(*m_pasteboard);
    if (!DeprecatedGlobalSettings::customPasteboardDataEnabled()) {
        pasteboard.writeString(type, data);
        return;
    }

    RefPtr<StringImpl> sanitizedData;
    if (equal(type, "text/html"_s))
        sanitizedData = sanitizeMarkup(data, &document);
    else if (equal(type, "text/uri-list"_s)) {
        auto url = URL({ }, data);
        if (url.isValid())
            sanitizedData = url.string();
    } else if (equal(type, textPlainContentTypeAtom()))
        sanitizedData = data; // Nothing to sanitize.

    if (equal(type, "text/uri-list"_s) || equal(type, textPlainContentTypeAtom())) {
        if (RefPtr page = document.page())
            sanitizedData = page->applyLinkDecorationFiltering(sanitizedData, LinkDecorationFilteringTrigger::Copy);
    }

    if (!equal(sanitizedData, data))
        pasteboard.writeStringInCustomData(type, data);

    if (Pasteboard::isSafeTypeForDOMToReadAndWrite(type) && sanitizedData)
        pasteboard.writeString(type, sanitizedData);
}

void DataTransfer::updateFileList(ScriptExecutionContext* context)
{
    ASSERT(canWriteData());
    if (!m_fileList)
        return;

    m_fileList->m_files = filesFromPasteboardAndItemList(context);
}

void DataTransfer::didAddFileToItemList()
{
    ASSERT(canWriteData());
    if (!m_fileList)
        return;

    auto& newItem = m_itemList->items().last();
    ASSERT(newItem->isFile());
    protect(m_fileList)->append(*newItem->file());
}

DataTransferItemList& DataTransfer::items(Document& document)
{
    if (!m_itemList)
        lazyInitialize(m_itemList, makeUniqueWithoutRefCountedCheck<DataTransferItemList>(document, *this));
    return *m_itemList;
}

Vector<RefPtr<StringImpl>> DataTransfer::types(Document& document) const
{
    return types(document, AddFilesType::Yes);
}

Vector<RefPtr<StringImpl>> DataTransfer::typesForItemList(Document& document) const
{
    return types(document, AddFilesType::No);
}

Vector<RefPtr<StringImpl>> DataTransfer::types(Document& document, AddFilesType addFilesType) const
{
    if (!canReadTypes())
        return { };
    
    bool hideFilesType = !canWriteData() && !allowsFileAccess();
    if (!DeprecatedGlobalSettings::customPasteboardDataEnabled()) {
        auto types = m_pasteboard->typesForLegacyUnsafeBindings();
        ASSERT(!types.containsIf([&](auto& item) {
            return equal(item, "Files"_s);
        }));
        if (!hideFilesType && m_pasteboard->fileContentState() != Pasteboard::FileContentState::NoFileOrImageData && addFilesType == AddFilesType::Yes)
            types.append("Files"_s);
        return types;
    }

    auto safeTypes = m_pasteboard->typesSafeForBindings(m_originIdentifier);
    bool hasFileBackedItem = m_itemList && m_itemList->hasItems() && notFound != m_itemList->items().findIf([] (const auto& item) {
        return item->isFile();
    });

    auto fileContentState = m_pasteboard->fileContentState();
    if (hasFileBackedItem || fileContentState != Pasteboard::FileContentState::NoFileOrImageData) {
        Vector<RefPtr<StringImpl>> types;
        if (!hideFilesType && addFilesType == AddFilesType::Yes) {
            types.append("Files"_s);
            if (document.quirks().needsMozillaFileTypeForDataTransfer())
                types.append("application/x-moz-file"_s);
        }

        if (fileContentState != Pasteboard::FileContentState::MayContainFilePaths) {
            types.appendVector(WTF::move(safeTypes));
            return types;
        }

        if (safeTypes.containsIf([&](auto& item) { return equal(item, "text/uri-list"_s); }))
            types.append("text/uri-list"_s);
        if (safeTypes.containsIf([&](auto& item) { return equal(item, textHTMLContentTypeAtom()); }) && DeprecatedGlobalSettings::customPasteboardDataEnabled())
            types.append(textHTMLContentTypeAtom());
        return types;
    }

    ASSERT(!safeTypes.containsIf([&](auto& item) {
        return equal(item, "Files"_s);
    }));
    return safeTypes;
}

Vector<Ref<File>> DataTransfer::filesFromPasteboardAndItemList(ScriptExecutionContext* context) const
{
    bool addedFilesFromPasteboard = false;
    Vector<Ref<File>> files;
    if (allowsFileAccess() && m_pasteboard->fileContentState() != Pasteboard::FileContentState::NoFileOrImageData) {
        WebCorePasteboardFileReader reader(context);
        m_pasteboard->read(reader);
        files = WTF::move(reader.files);
        addedFilesFromPasteboard = !files.isEmpty();
    }

    bool itemListContainsItems = false;
    if (m_itemList && m_itemList->hasItems()) {
        for (auto& item : m_itemList->items()) {
            if (RefPtr file = item->file())
                files.append(file.releaseNonNull());
        }
        itemListContainsItems = true;
    }

    bool containsItemsAndFiles = itemListContainsItems && addedFilesFromPasteboard;
    ASSERT_UNUSED(containsItemsAndFiles, !containsItemsAndFiles);
    return files;
}

FileList& DataTransfer::files(Document* document) const
{
    if (!canReadData()) {
        if (m_fileList)
            protect(m_fileList)->clear();
        else
            m_fileList = FileList::create();
        return *m_fileList;
    }

    if (!m_fileList)
        m_fileList = FileList::create(filesFromPasteboardAndItemList(document));

    return *m_fileList;
}

FileList& DataTransfer::files(Document& document) const
{
    return files(&document);
}

struct PasteboardFileTypeReader final : PasteboardFileReader {
    void readFilename(StringImpl* filename)
    {
        types.add(File::contentTypeForFile(filename));
    }

    void readBuffer(StringImpl*, StringImpl* type, Ref<SharedBuffer>&&)
    {
        types.add(type);
    }

    HashSet<RefPtr<StringImpl>, ASCIICaseInsensitiveHash> types;
};

bool DataTransfer::hasFileOfType(StringImpl* type)
{
    RELEASE_ASSERT(canReadTypes());
    PasteboardFileTypeReader reader;
    m_pasteboard->read(reader);
    return reader.types.contains(type);
}

bool DataTransfer::hasStringOfType(Document& document, StringImpl* type)
{
    RELEASE_ASSERT(canReadTypes());

    return !!type && types(document).containsIf([&](auto& item) {
        return equal(item, type);
    });
}

Ref<DataTransfer> DataTransfer::createForInputEvent(StringImpl* plainText, StringImpl* htmlText)
{
    auto pasteboard = makeUnique<StaticPasteboard>();
    pasteboard->writeString(textPlainContentTypeAtom(), plainText);
    pasteboard->writeString(textHTMLContentTypeAtom(), htmlText);
    return adoptRef(*new DataTransfer(StoreMode::Readonly, WTF::move(pasteboard), Type::InputEvent));
}

void DataTransfer::commitToPasteboard(Pasteboard& nativePasteboard)
{
    ASSERT(!is<StaticPasteboard>(nativePasteboard));
    auto& staticPasteboard = downcast<StaticPasteboard>(*m_pasteboard);
    if (!staticPasteboard.hasNonDefaultData()) {
        // We clear the platform pasteboard here to ensure that the pasteboard doesn't contain any data
        // that may have been written before starting the drag or copying, and after ending the last
        // drag session or paste. After pushing the static pasteboard's contents to the platform, the
        // pasteboard should only contain data that was in the static pasteboard.
        nativePasteboard.clear();
        return;
    }

    auto customData = staticPasteboard.takeCustomData();
    if (DeprecatedGlobalSettings::customPasteboardDataEnabled()) {
        customData.setOrigin(m_originIdentifier);
        nativePasteboard.writeCustomData({ customData });
        return;
    }

    nativePasteboard.clear();
    customData.forEachPlatformString([&] (auto* type, auto* string) {
        nativePasteboard.writeString(type, string);
    });

    customData.forEachCustomString([&] (auto* type, auto* string) {
        nativePasteboard.writeString(type, string);
    });
}

#if !ENABLE(DRAG_SUPPORT)

RefPtr<StringImpl> DataTransfer::dropEffect() const
{
    return noneAtom();
}

void DataTransfer::setDropEffect(StringImpl*)
{
}

RefPtr<StringImpl> DataTransfer::effectAllowed() const
{
    return "uninitialized"_si;
}

void DataTransfer::setEffectAllowed(StringImpl*)
{
}

void DataTransfer::setDragImage(Ref<Element>&&, int, int)
{
}

#else

Ref<DataTransfer> DataTransfer::createForDrag(const Document& document)
{
    return adoptRef(*new DataTransfer(StoreMode::ReadWrite, Pasteboard::createForDragAndDrop(PagePasteboardContext::create(document.pageID())), Type::DragAndDropData));
}

Ref<DataTransfer> DataTransfer::createForDragStartEvent(const Document& document)
{
    auto dataTransfer = adoptRef(*new DataTransfer(StoreMode::ReadWrite, makeUnique<StaticPasteboard>(), Type::DragAndDropData));
    dataTransfer->m_originIdentifier = document.originIdentifierForPasteboard();
    return dataTransfer;
}

Ref<DataTransfer> DataTransfer::createForDrop(const Document& document, std::unique_ptr<Pasteboard>&& pasteboard, OptionSet<DragOperation> sourceOperationMask, bool draggingFiles)
{
    auto dataTransfer = adoptRef(*new DataTransfer(DataTransfer::StoreMode::Readonly, WTF::move(pasteboard), draggingFiles ? Type::DragAndDropFiles : Type::DragAndDropData));
    dataTransfer->setSourceOperationMask(sourceOperationMask);
    dataTransfer->m_originIdentifier = document.originIdentifierForPasteboard();
    return dataTransfer;
}

Ref<DataTransfer> DataTransfer::createForUpdatingDropTarget(const Document& document, std::unique_ptr<Pasteboard>&& pasteboard, OptionSet<DragOperation> sourceOperationMask, bool draggingFiles)
{
    auto dataTransfer = adoptRef(*new DataTransfer(DataTransfer::StoreMode::Protected, WTF::move(pasteboard), draggingFiles ? Type::DragAndDropFiles : Type::DragAndDropData));
    dataTransfer->setSourceOperationMask(sourceOperationMask);
    dataTransfer->m_originIdentifier = document.originIdentifierForPasteboard();
    return dataTransfer;
}

void DataTransfer::setDragImage(Ref<Element>&& element, int x, int y)
{
    if (!forDrag() || !canWriteData())
        return;

    CachedResourceHandle<CachedImage> image;
    float density = 1;
    ImageRenditionOptions rendition;
    if (RefPtr imageElement = dynamicDowncast<HTMLImageElement>(element); imageElement && !imageElement->isConnected()) {
        image = imageElement->cachedImage();
        density = imageElement->currentPixelDensity();
        rendition = imageElement->renditionOptionsForSourceImage();
    }

    m_dragLocation = IntPoint(x, y);

    Ref document = element->document();
    if (RefPtr dragImageLoader = m_dragImageLoader; dragImageLoader && m_dragImage)
        dragImageLoader->stopLoading(m_dragImage);
    m_dragImage = image;
    m_dragImageDensity = density;
    m_dragImageRendition = WTF::move(rendition);
    if (m_dragImage) {
        if (!m_dragImageLoader)
            m_dragImageLoader = DragImageLoader::create(*this, document);
        Ref { *m_dragImageLoader }->startLoading(m_dragImage);
    }

    if (image)
        m_dragImageElement = nullptr;
    else
        m_dragImageElement = WTF::move(element);

    updateDragImage(document.ptr());
}

void DataTransfer::updateDragImage(const Document* document)
{
    // Don't allow setting the image if we haven't started dragging yet; we'll rely on the dragging code
    // to install this drag image as part of getting the drag kicked off.
    if (!m_shouldUpdateDragImage)
        return;

    auto [computedImage, computedHotSpot] = createDragImage(document);
    if (!computedImage)
        return;

    m_pasteboard->setDragImage(WTF::move(computedImage), computedHotSpot);
}

RefPtr<Element> DataTransfer::dragImageElement() const
{
    return m_dragImageElement;
}

std::pair<DragImage, IntPoint> DataTransfer::createDragImage(const Document* document) const
{
    if (m_dragImage) {
        // FIXME; Sizing images for DataTransfer is not fully specified. See https://github.com/whatwg/html/issues/13099.

        Ref image = *protect(m_dragImage)->image();
        RefPtr nativeImage = image->currentNativeImage(ImageDrawDescriptor { DefaultSizing { std::nullopt, m_dragImageDensity }.resolve(image->naturalDimensions()), m_dragImageRendition });
        if (!nativeImage)
            return { };

        auto result = DragImage::create(*nativeImage, document && document->view() ? protect(document->view())->hostWindow() : nullptr, document ? document->deviceScaleFactor() : 1.0f);
        auto hotSpot = DragImage::platformAdjustDragImageHotSpot(m_dragLocation, result.size());
        return { WTF::move(result), hotSpot };
    }

    if (m_dragImageElement) {
        RefPtr frame = m_dragImageElement->document().frame();
        if (!frame)
            return { };

        IntRect imageRect;
        IntRect elementRect;
        auto result = DragController::dragImageForImage(*frame, dragImageElement().releaseNonNull(), imageRect, elementRect);
        auto hotSpot = DragImage::platformAdjustDragImageHotSpot(m_dragLocation + (elementRect.location() - imageRect.location()), imageRect.size());
        return { WTF::move(result), hotSpot };
    }

    // We do not have enough information to create a drag image, use the default icon.
    return { DragImage { }, m_dragLocation };
}

Ref<DragImageLoader> DragImageLoader::create(DataTransfer& dataTransfer, const Document& document)
{
    return adoptRef(*new DragImageLoader(dataTransfer, document));
}

DragImageLoader::DragImageLoader(DataTransfer& dataTransfer, const Document& document)
    : m_dataTransfer(dataTransfer)
    , m_document { document }
{
}

void DragImageLoader::moveToDataTransfer(DataTransfer& newDataTransfer)
{
    m_dataTransfer = newDataTransfer;
}

void DragImageLoader::startLoading(CachedResourceHandle<WebCore::CachedImage>& image)
{
    // FIXME: Does this really trigger a load? Does it need to?
    protect(image)->addClient(*this);
}

void DragImageLoader::stopLoading(CachedResourceHandle<WebCore::CachedImage>& image)
{
    protect(image)->removeClient(*this);
}

void DragImageLoader::imageChanged(CachedImage*, const IntRect*)
{
    RefPtr document = m_document.get();
    if (RefPtr dataTransfer = m_dataTransfer.get())
        dataTransfer->updateDragImage(document.get());
}

static OptionSet<DragOperation> dragOpFromIEOp(StringImpl* operation)
{
    if (equal(operation, "uninitialized"_s))
        return anyDragOperation();
    if (equal(operation, "none"_s))
        return { };
    if (equal(operation, "copy"_s))
        return { DragOperation::Copy };
    if (equal(operation, "link"_s))
        return { DragOperation::Link };
    if (equal(operation, "move"_s))
        return { DragOperation::Generic, DragOperation::Move };
    if (equal(operation, "copyLink"_s))
        return { DragOperation::Copy, DragOperation::Link };
    if (equal(operation, "copyMove"_s))
        return { DragOperation::Copy, DragOperation::Generic, DragOperation::Move };
    if (equal(operation, "linkMove"_s))
        return { DragOperation::Link, DragOperation::Generic, DragOperation::Move };
    if (equal(operation, "all"_s))
        return anyDragOperation();
    return { DragOperation::Private }; // Really a marker for "no conversion".
}

static ASCIILiteral IEOpFromDragOp(OptionSet<DragOperation> operationMask)
{
    bool isGenericMove = operationMask.containsAny({ DragOperation::Generic, DragOperation::Move });

    if ((isGenericMove && operationMask.containsAll({ DragOperation::Copy, DragOperation::Link })) || operationMask.containsAll({ DragOperation::Copy, DragOperation::Link, DragOperation::Generic, DragOperation::Private, DragOperation::Move, DragOperation::Delete }))
        return "all"_s;
    if (isGenericMove && operationMask.contains(DragOperation::Copy))
        return "copyMove"_s;
    if (isGenericMove && operationMask.contains(DragOperation::Link))
        return "linkMove"_s;
    if (operationMask.containsAll({ DragOperation::Copy, DragOperation::Link }))
        return "copyLink"_s;
    if (isGenericMove)
        return "move"_s;
    if (operationMask.contains(DragOperation::Copy))
        return "copy"_s;
    if (operationMask.contains(DragOperation::Link))
        return "link"_s;
    return "none"_s;
}

OptionSet<DragOperation> DataTransfer::sourceOperationMask() const
{
    auto operationMask = dragOpFromIEOp(m_effectAllowed);
    ASSERT(operationMask != DragOperation::Private);
    return operationMask;
}

OptionSet<DragOperation> DataTransfer::destinationOperationMask() const
{
    auto operationMask = dragOpFromIEOp(m_dropEffect);
    ASSERT(operationMask == DragOperation::Copy || operationMask.isEmpty() || operationMask == DragOperation::Link || operationMask == OptionSet<DragOperation>({ DragOperation::Generic, DragOperation::Move }) || operationMask.containsAll({ DragOperation::Copy, DragOperation::Link, DragOperation::Generic, DragOperation::Private, DragOperation::Move, DragOperation::Delete }));
    return operationMask;
}

void DataTransfer::setSourceOperationMask(OptionSet<DragOperation> operationMask)
{
    ASSERT_ARG(operationMask, operationMask != DragOperation::Private);
    m_effectAllowed = IEOpFromDragOp(operationMask);
}

void DataTransfer::setDestinationOperationMask(OptionSet<DragOperation> operationMask)
{
    ASSERT_ARG(operationMask, operationMask == DragOperation::Copy || operationMask.isEmpty() || operationMask == DragOperation::Link || operationMask == DragOperation::Generic || operationMask == DragOperation::Move || operationMask == OptionSet<DragOperation>({ DragOperation::Generic, DragOperation::Move }));
    m_dropEffect = IEOpFromDragOp(operationMask);
}

RefPtr<StringImpl> DataTransfer::dropEffect() const
{
    return equal(m_dropEffect, "uninitialized"_s) ? "none"_si : m_dropEffect;
}

void DataTransfer::setDropEffect(StringImpl* effect)
{
    if (!forDrag())
        return;

    if (!equal(effect, "none"_s) && !equal(effect, "copy"_s) && !equal(effect, "link"_s) && !equal(effect, "move"_s))
        return;

    // FIXME: The spec allows this in all circumstances. There is probably no value
    // in ignoring attempts to change it.
    if (!canReadTypes())
        return;

    m_dropEffect = effect;
}

RefPtr<StringImpl> DataTransfer::effectAllowed() const
{
    return m_effectAllowed;
}

void DataTransfer::setEffectAllowed(StringImpl* effect)
{
    if (!forDrag())
        return;

    // Ignore any attempts to set it to an unknown value.
    if (dragOpFromIEOp(effect) == DragOperation::Private)
        return;

    if (!canWriteData())
        return;

    m_effectAllowed = effect;
}

void DataTransfer::moveDragState(Ref<DataTransfer>&& other)
{
    RELEASE_ASSERT(is<StaticPasteboard>(other->pasteboard()));
    other->commitToPasteboard(*m_pasteboard);

    m_dropEffect = other->m_dropEffect;
    m_effectAllowed = other->m_effectAllowed;
    m_dragLocation = other->m_dragLocation;
    m_dragImage = other->m_dragImage;
    m_dragImageRendition = WTF::move(other->m_dragImageRendition);
    m_dragImageElement = WTF::move(other->m_dragImageElement);
    m_dragImageLoader = WTF::move(other->m_dragImageLoader);
    if (auto* dragImageLoader = m_dragImageLoader.get())
        dragImageLoader->moveToDataTransfer(*this);
    m_fileList = WTF::move(other->m_fileList);
}

bool DataTransfer::hasDragImage() const
{
    return m_dragImage || m_dragImageElement;
}

#endif // ENABLE(DRAG_SUPPORT)

} // namespace WebCore
