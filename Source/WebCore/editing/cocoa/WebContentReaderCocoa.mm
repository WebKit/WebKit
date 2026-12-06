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

#import "config.h"
#import "WebContentReader.h"

#import "ArchiveResource.h"
#import "Blob.h"
#import "BlobURL.h"
#import "DOMURL.h"
#import "DeprecatedGlobalSettings.h"
#import "DocumentFragment.h"
#import "DocumentLoader.h"
#import "DocumentPage.h"
#import "DocumentQuirks.h"
#import "DocumentResourceLoader.h"
#import "DocumentView.h"
#import "Editor.h"
#import "EditorClient.h"
#import "ElementInlines.h"
#import "File.h"
#import "FrameLoader.h"
#import "HTMLAnchorElement.h"
#import "HTMLAttachmentElement.h"
#import "HTMLBRElement.h"
#import "HTMLBodyElement.h"
#import "HTMLDivElement.h"
#import "HTMLIFrameElement.h"
#import "HTMLImageElement.h"
#import "HTMLObjectElement.h"
#import "HTMLPictureElement.h"
#import "HTMLSourceElement.h"
#import "LegacyWebArchive.h"
#import "LocalFrameInlines.h"
#import "LocalFrameLoaderClient.h"
#import "MIMETypeRegistry.h"
#import "PublicURLManager.h"
#import "Quirks.h"
#import "Range.h"
#import "RenderView.h"
#import "SerializedAttachmentData.h"
#import "Settings.h"
#import "SocketProvider.h"
#import "TypedElementDescendantIteratorInlines.h"
#import "UTIUtilities.h"
#import "WebArchiveResourceFromNSAttributedString.h"
#import "WebArchiveResourceWebResourceHandler.h"
#import "WebNSAttributedStringExtras.h"
#import "markup.h"
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <pal/spi/cocoa/NSAttributedStringSPI.h>
#import <wtf/Borrow.h>
#import <wtf/FileSystem.h>
#import <wtf/SoftLinking.h>
#import <wtf/URLParser.h>
#import <wtf/cocoa/RuntimeApplicationChecksCocoa.h>
#import <wtf/text/Base64.h>
#import <wtf/unicode/CharacterNames.h>

#if PLATFORM(MAC)
#import "LocalDefaultSystemAppearance.h"
#endif

// FIXME: Do we really need to keep the legacy code path around for watchOS and tvOS?
#if !PLATFORM(WATCHOS) && !PLATFORM(APPLETV)
@interface NSAttributedString ()
- (NSString *)_htmlDocumentFragmentString:(NSRange)range documentAttributes:(NSDictionary *)attributes subresources:(NSArray **)subresources;
@end
#else
SOFT_LINK_PRIVATE_FRAMEWORK(WebKitLegacy)
SOFT_LINK(WebKitLegacy, _WebCreateFragment, void, (WebCore::Document& document, NSAttributedString *string, WebCore::FragmentAndResources& result), (document, string, result))
#endif

namespace WebCore {

static RefPtr<StringImpl> dataURLForImageData(std::span<const uint8_t> data, StringImpl* type)
{
    RefPtr mimeType = isDeclaredUTI(type) ? MIMETypeFromUTI(type) : RefPtr { type };
    return makeString("data:"_s, mimeType, ";base64,"_s, base64Encoded(data));
}

#if PLATFORM(MACCATALYST)

static FragmentAndResources createFragmentInternal(LocalFrame&, NSAttributedString *, OptionSet<FragmentCreationOptions>)
{
    return { };
}

#elif !PLATFORM(WATCHOS) && !PLATFORM(APPLETV)

static NSDictionary *attributesForAttributedStringConversion(bool useInterchangeNewlines)
{
    // This function needs to be kept in sync with identically named one in WebKitLegacy, which is used on older OS versions.
    RetainPtr<NSMutableArray> excludedElements = adoptNS([[NSMutableArray alloc] initWithObjects:
        // Omit style since we want style to be inline so the fragment can be easily inserted.
        @"style",
        // Omit xml so the result is not XHTML.
        @"xml",
        // Omit tags that will get stripped when converted to a fragment anyway.
        @"doctype", @"html", @"head", @"body",
        // Omit deprecated tags.
        @"applet", @"basefont", @"center", @"dir", @"font", @"menu", @"s", @"strike", @"u",
#if !ENABLE(ATTACHMENT_ELEMENT)
        // Omit object so no file attachments are part of the fragment.
        @"object",
#endif
        nil]);

#if ENABLE(ATTACHMENT_ELEMENT)
    if (!DeprecatedGlobalSettings::attachmentElementEnabled())
        [excludedElements addObject:@"object"];
#endif

    RetainPtr baseURL = URL::fakeURLWithRelativePart(emptyString()).createNSURL();

    // The output base URL needs +1 refcount to work around the fact that NSHTMLReader over-releases it.
    CFRetain((__bridge CFTypeRef)baseURL.get());

    return @{
        NSExcludedElementsDocumentAttribute: excludedElements.get(),
        @"InterchangeNewline": @(useInterchangeNewlines),
        @"CoalesceTabSpans": @YES,
        @"OutputBaseURL": baseURL.get(),
        @"WebResourceHandler": adoptNS([WebArchiveResourceWebResourceHandler new]).get(),
    };
}

static FragmentAndResources createFragmentInternal(LocalFrame& frame, NSAttributedString *string, OptionSet<FragmentCreationOptions> fragmentCreationOptions)
{
    FragmentAndResources result;
    Ref document = *frame.document();

#if PLATFORM(MAC)
    RefPtr view = frame.view();
    LocalDefaultSystemAppearance localAppearance(view && view->useDarkAppearance());
#endif

    NSArray *subresources = nil;
    RetainPtr<NSString> fragmentString = [string _htmlDocumentFragmentString:NSMakeRange(0, [string length]) documentAttributes:protect(attributesForAttributedStringConversion(!fragmentCreationOptions.contains(FragmentCreationOptions::NoInterchangeNewlines))) subresources:&subresources];

    Ref fragment = DocumentFragment::create(document.get());
    Ref dummyBodyToForceInBodyInsertionMode = HTMLBodyElement::create(document.get());
    auto markup = fragmentCreationOptions.contains(FragmentCreationOptions::SanitizeMarkup) ? sanitizeMarkup(StringImpl::create(fragmentString.get()).get(), document.ptr()) : StringImpl::create(fragmentString.get());
    fragment->parseHTML(markup, dummyBodyToForceInBodyInsertionMode, { });

    result.fragment = WTF::move(fragment);
    for (WebArchiveResourceFromNSAttributedString *resource in subresources)
        result.resources.append(protect(*resource->resource));

    return result;
}

#else

// FIXME: Do we really need to keep this legacy code path around for watchOS and tvOS?
static FragmentAndResources createFragmentInternal(LocalFrame& frame, NSAttributedString *string, OptionSet<FragmentCreationOptions>)
{
    FragmentAndResources result;
    _WebCreateFragment(*frame.document(), string, result);
    return result;
}

#endif

class DeferredLoadingScope {
public:
    DeferredLoadingScope(LocalFrame& frame)
        : m_frame(frame)
        , m_cachedResourceLoader(protect(frame.document())->cachedResourceLoader())
    {
        if (!frame.page()->defersLoading()) {
            protect(frame.page())->setDefersLoading(true);
            m_didEnabledDeferredLoading = true;
        }

        if (m_cachedResourceLoader->imagesEnabled()) {
            m_cachedResourceLoader->setImagesEnabled(false);
            m_didDisableImage = true;
        }
    }

    ~DeferredLoadingScope()
    {
        if (m_didDisableImage)
            m_cachedResourceLoader->setImagesEnabled(true);
        if (m_didEnabledDeferredLoading) {
            if (RefPtr frame = m_frame.get())
                protect(frame->page())->setDefersLoading(false);
        }
    }

private:
    WeakPtr<LocalFrame> m_frame;
    const Ref<CachedResourceLoader> m_cachedResourceLoader;
    bool m_didEnabledDeferredLoading { false };
    bool m_didDisableImage { false };
};

static bool shouldReplaceSubresourceURLWithBlobDuringSanitization(const URL& url)
{
    return !url.protocolIsData() && !url.protocolIsInHTTPFamily();
}

NODELETE static bool shouldReplaceRichContentWithAttachments()
{
#if ENABLE(ATTACHMENT_ELEMENT)
    return DeprecatedGlobalSettings::attachmentElementEnabled();
#else
    return false;
#endif
}

#if ENABLE(ATTACHMENT_ELEMENT)

static RefPtr<StringImpl> mimeTypeFromContentType(StringImpl* contentType)
{
    if (equal(contentType, StringImpl::create(UTTypeVCard.identifier).get())) {
        // CoreServices erroneously reports that "public.vcard" maps to "text/directory", rather
        // than either "text/vcard" or "text/x-vcard". Work around this by special casing the
        // "public.vcard" UTI type. See <rdar://problem/49478229> for more detail.
        return "text/vcard"_si;
    }

    return isDeclaredUTI(contentType) ? MIMETypeFromUTI(contentType) : RefPtr { contentType };
}

static bool contentTypeIsSuitableForInlineImageRepresentation(StringImpl* contentType)
{
    return MIMETypeRegistry::isSupportedImageMIMEType(mimeTypeFromContentType(contentType));
}

static bool supportsClientSideAttachmentData(const LocalFrame& frame)
{
    if (CheckedPtr client = frame.editor().client())
        return client->supportsClientSideAttachmentData();

    return false;
}

#endif

static Ref<DocumentFragment> createFragmentForImageAttachment(LocalFrame& frame, Document& document, Ref<FragmentedSharedBuffer>&& buffer, StringImpl* contentType, PresentationSize preferredSize)
{
#if ENABLE(ATTACHMENT_ELEMENT)
    auto attachment = HTMLAttachmentElement::create(HTMLNames::attachmentTag, document);
    // FIXME: This fallback image name needs to be a localized string.
    constexpr ASCIILiteral defaultImageAttachmentName { "image"_s };

    auto fragment = document.createDocumentFragment();
    if (supportsClientSideAttachmentData(frame)) {
        protect(frame.editor())->registerAttachmentIdentifier(attachment->ensureUniqueIdentifier(), contentType, StringImpl::create(defaultImageAttachmentName).ptr(), buffer.copyRef());
        if (contentTypeIsSuitableForInlineImageRepresentation(contentType)) {
            auto image = HTMLImageElement::create(document);
            image->setAttributeWithoutSynchronization(HTMLNames::srcAttr, AtomStringImpl::add(DOMURL::createObjectURL(document, Blob::create(&document, buffer->extractData(), contentType))).get());
            image->setAttachmentElement(WTF::move(attachment));
            if (preferredSize.width)
                image->setAttributeWithoutSynchronization(HTMLNames::widthAttr, AtomStringImpl::number(*preferredSize.width));
            if (preferredSize.height)
                image->setAttributeWithoutSynchronization(HTMLNames::heightAttr, AtomStringImpl::number(*preferredSize.height));
            fragment->appendChild(WTF::move(image));
        } else {
            attachment->updateAttributes(buffer->size(), AtomStringImpl::add(contentType).get(), AtomStringImpl::add(defaultImageAttachmentName).ptr());
            fragment->appendChild(WTF::move(attachment));
        }
    } else {
        attachment->setFile(File::create(&document, Blob::create(&document, buffer->extractData(), contentType), StringImpl::create(defaultImageAttachmentName).ptr()), HTMLAttachmentElement::UpdateDisplayAttributes::Yes);
        fragment->appendChild(WTF::move(attachment));
    }
    return fragment;
#else
    UNUSED_PARAM(blob);
    return document.createDocumentFragment();
#endif
}

static void replaceRichContentWithAttachments(LocalFrame& frame, DocumentFragment& fragment, const Vector<Ref<ArchiveResource>>& subresources)
{
#if ENABLE(ATTACHMENT_ELEMENT)
    struct AttachmentInsertionInfo {
        RefPtr<StringImpl> fileName;
        RefPtr<StringImpl> contentType;
        Ref<SharedBuffer> data;
        Ref<Element> originalElement;
    };

    Ref editor = protect(frame)->editor();

    ASSERT(DeprecatedGlobalSettings::attachmentElementEnabled());
    if (subresources.isEmpty())
        return;

    // FIXME: Handle resources in subframe archives.
    HashMap<RefPtr<AtomStringImpl>, Ref<ArchiveResource>> urlToResourceMap;
    for (auto& subresource : borrow(subresources))
        urlToResourceMap.set(AtomStringImpl::add(subresource->url().string()), subresource.copyRef());

    Vector<SerializedAttachmentData> serializedAttachmentData;
    for (Ref attachment : descendantsOfType<HTMLAttachmentElement>(fragment)) {
        auto resourceURL = HTMLAttachmentElement::archiveResourceURL(attachment->uniqueIdentifier());
        auto resourceURLAtom = toExistingAtomString(resourceURL.string());
        if (!resourceURLAtom)
            continue;
        auto resourceEntry = urlToResourceMap.find(resourceURLAtom);
        if (resourceEntry == urlToResourceMap.end())
            continue;

        auto& resource = resourceEntry->value;
        serializedAttachmentData.append({ attachment->uniqueIdentifier(), resource->mimeType(), protect(resource->data())->makeContiguous() });
    }

    if (!serializedAttachmentData.isEmpty())
        editor->registerAttachments(WTF::move(serializedAttachmentData));

    Vector<Ref<Element>> elementsToRemove;
    Vector<AttachmentInsertionInfo> attachmentInsertionInfo;
    for (Ref image : descendantsOfType<HTMLImageElement>(fragment)) {
        auto resourceURLString = image->attributeWithoutSynchronization(HTMLNames::srcAttr);
        if (isEmpty(resourceURLString))
            continue;

        auto resource = urlToResourceMap.find(resourceURLString);
        if (resource == urlToResourceMap.end())
            continue;

        RefPtr<StringImpl> name = image->attributeWithoutSynchronization(HTMLNames::altAttr);
        if (isEmpty(name))
            name = URL({ }, resourceURLString).lastPathComponent().toString();
        if (isEmpty(name))
            name = "media"_si;

        attachmentInsertionInfo.append({ WTF::move(name), resource->value->mimeType(), protect(protect(resource->value)->data())->makeContiguous(), image.get() });
    }

    for (Ref object : descendantsOfType<HTMLObjectElement>(fragment)) {
        auto resourceURLString = object->attributeWithoutSynchronization(HTMLNames::dataAttr);
        if (isEmpty(resourceURLString)) {
            elementsToRemove.append(object.get());
            continue;
        }

        auto resource = urlToResourceMap.find(resourceURLString);
        if (resource == urlToResourceMap.end())
            continue;

        RefPtr<StringImpl> name = URL({ }, resourceURLString).lastPathComponent().toString();
        if (isEmpty(name))
            name = "file"_si;

        attachmentInsertionInfo.append({ WTF::move(name), resource->value->mimeType(), protect(protect(resource->value)->data())->makeContiguous(), object });
    }

    for (Ref source : descendantsOfType<HTMLSourceElement>(fragment)) {
        auto resourceURLString = source->attributeWithoutSynchronization(HTMLNames::srcsetAttr);
        if (isEmpty(resourceURLString)) {
            elementsToRemove.append(source.get());
            continue;
        }

        auto resource = urlToResourceMap.find(resourceURLString);
        if (resource == urlToResourceMap.end())
            continue;

        RefPtr<StringImpl> name = URL({ }, resourceURLString).lastPathComponent().toString();
        if (isEmpty(name))
            name = "media"_si;

        attachmentInsertionInfo.append({ WTF::move(name), resource->value->mimeType(), protect(protect(resource->value)->data())->makeContiguous(), source });
    }

    for (auto& info : borrow(attachmentInsertionInfo)) {
        auto originalElement = WTF::move(info.originalElement);
        RefPtr parent { originalElement->parentNode() };
        if (!parent)
            continue;

        // If the filename begins with this sentinel value, this means that an existing attachment should be used.
        // See `HTMLConverter.mm` for more details.
        if (startsWith(info.fileName, WebContentReader::placeholderAttachmentFilenamePrefix)) {
            RefPtr document = frame.document();
            if (RefPtr existingAttachment = document->attachmentForIdentifier(StringImpl::createOrNull(byteCast<Latin1Character>(protect(info.data)->span())).get())) {
                parent->replaceChild(*existingAttachment.get(), WTF::move(originalElement));
                continue;
            }
        }

        auto attachment = HTMLAttachmentElement::create(HTMLNames::attachmentTag, protect(fragment.document()));
        if (supportsClientSideAttachmentData(frame)) {
            if (RefPtr image = dynamicDowncast<HTMLImageElement>(originalElement); image && contentTypeIsSuitableForInlineImageRepresentation(info.contentType)) {
                RefPtr document = frame.document();
                Ref data = info.data;
                image->setAttributeWithoutSynchronization(HTMLNames::srcAttr, AtomStringImpl::add(DOMURL::createObjectURL(*document, Blob::create(document.get(), data->copyData(), info.contentType))).get());
                image->setAttachmentElement(attachment.copyRef());
            } else if (RefPtr source = dynamicDowncast<HTMLSourceElement>(originalElement); source && contentTypeIsSuitableForInlineImageRepresentation(info.contentType)) {
                RefPtr document = frame.document();
                Ref data = info.data;
                source->setAttributeWithoutSynchronization(HTMLNames::srcsetAttr, AtomStringImpl::add(DOMURL::createObjectURL(*document, Blob::create(document.get(), data->copyData(), info.contentType))).get());
                source->setAttachmentElement(attachment.copyRef());
            } else {
                attachment->updateAttributes(info.data->size(), AtomStringImpl::add(info.contentType).get(), AtomStringImpl::add(info.fileName).get());
                parent->replaceChild(attachment, WTF::move(originalElement));
            }
            editor->registerAttachmentIdentifier(attachment->ensureUniqueIdentifier(), WTF::move(info.contentType), WTF::move(info.fileName), WTF::move(info.data));
        } else {
            RefPtr document = frame.document();
            Ref data = info.data;
            attachment->setFile(File::create(document.get(), Blob::create(document.get(), data->copyData(), WTF::move(info.contentType)), WTF::move(info.fileName)), HTMLAttachmentElement::UpdateDisplayAttributes::Yes);
            parent->replaceChild(WTF::move(attachment), WTF::move(originalElement));
        }
    }

    for (auto& elementToRemove : borrow(elementsToRemove))
        elementToRemove->remove();
#else
    UNUSED_PARAM(fragment);
    UNUSED_PARAM(subresources);
#endif
}

static void simplifyFragmentForSingleTextAttachment(NSAttributedString *string, DocumentFragment& fragment)
{
    auto stringLength = string.length;
    if (!stringLength || stringLength > 2)
        return;

    RetainPtr plainText = [string string];
    if ([plainText characterAtIndex:0] != objectReplacementCharacter)
        return;

    __block unsigned numberOfTextAttachments = 0;
    [string enumerateAttribute:NSAttachmentAttributeName inRange:NSMakeRange(0, 1) options:0 usingBlock:^(NSTextAttachment *attachment, NSRange, BOOL *) {
        if (attachment)
            numberOfTextAttachments++;
    }];

    if (numberOfTextAttachments != 1)
        return;

    if (stringLength == 2 && [plainText characterAtIndex:1] != newlineCharacter)
        return;

    RefPtr pictureOrImage = [&] -> RefPtr<HTMLElement> {
        for (auto& element : descendantsOfType<HTMLElement>(fragment)) {
            if (isAnyOf<HTMLPictureElement, HTMLImageElement>(element))
                return &element;
        }
        return { };
    }();

    if (!pictureOrImage)
        return;

    fragment.removeChildren();
    fragment.appendChild(pictureOrImage.releaseNonNull());
}

RefPtr<DocumentFragment> createFragment(LocalFrame& frame, NSAttributedString *string, OptionSet<FragmentCreationOptions> fragmentCreationOptions)
{
    if (!frame.page())
        return nullptr;

    RefPtr document = frame.document();
    if (!document)
        return nullptr;

    if (!document->isHTMLDocument() || !string)
        return nullptr;

    DeferredLoadingScope scope(frame);
    auto fragmentAndResources = createFragmentInternal(frame, string, fragmentCreationOptions);
    if (!fragmentAndResources.fragment)
        return nullptr;

    if (fragmentCreationOptions.contains(FragmentCreationOptions::IgnoreResources))
        return fragmentAndResources.fragment;

    if (!DeprecatedGlobalSettings::customPasteboardDataEnabled()) {
        if (RefPtr loader = frame.loader().documentLoader()) {
            for (auto& resource : borrow(fragmentAndResources.resources))
                loader->addArchiveResource(resource.copyRef());
        }
        return WTF::move(fragmentAndResources.fragment);
    }

    if (shouldReplaceRichContentWithAttachments()) {
        replaceRichContentWithAttachments(frame, protect(*fragmentAndResources.fragment), fragmentAndResources.resources);
        return WTF::move(fragmentAndResources.fragment);
    }

    HashMap<RefPtr<AtomStringImpl>, RefPtr<AtomStringImpl>> blobURLMap;
    for (auto& subresource : borrow(fragmentAndResources.resources)) {
        Ref data = subresource->data();
        Ref blob = Blob::create(document.get(), data->copyData(), subresource->mimeType());
        RefPtr<StringImpl> blobURL = DOMURL::createObjectURL(*document, blob);
        blobURLMap.set(AtomStringImpl::add(subresource->url().string()), AtomStringImpl::add(blobURL));
    }

    replaceSubresourceURLs(*fragmentAndResources.fragment, WTF::move(blobURLMap));
    simplifyFragmentForSingleTextAttachment(string, protect(*fragmentAndResources.fragment));
    return WTF::move(fragmentAndResources.fragment);
}

struct MarkupAndArchive {
    RefPtr<StringImpl> markup;
    Ref<ArchiveResource> mainResource;
    Ref<Archive> archive;
};

static std::optional<MarkupAndArchive> extractMarkupAndArchive(SharedBuffer& buffer, NOESCAPE const std::function<bool(const RefPtr<StringImpl>)>& canShowMIMETypeAsHTML)
{
    auto archive = LegacyWebArchive::create(URL(), buffer);
    if (!archive)
        return std::nullopt;

    RefPtr<ArchiveResource> mainResource = archive->mainResource();
    if (!mainResource)
        return std::nullopt;

    auto type = mainResource->mimeType();
    if (!canShowMIMETypeAsHTML(type))
        return std::nullopt;

    return MarkupAndArchive { StringImpl::fromUTF8(protect(protect(mainResource)->data())->makeContiguous()->span()), mainResource.releaseNonNull(), archive.releaseNonNull() };
}

static RefPtr<StringImpl> sanitizeMarkupWithArchive(LocalFrame& frame, Document& destinationDocument, MarkupAndArchive& markupAndArchive, MSOListQuirks msoListQuirks, NOESCAPE const std::function<bool(const RefPtr<StringImpl>)>& canShowMIMETypeAsHTML)
{
    Ref page = createPageForSanitizingWebContent(&destinationDocument);
    RefPtr stagingDocument = page->localTopDocument();
    if (!stagingDocument)
        return nullptr;

    auto fragment = createFragmentFromMarkup(*stagingDocument, markupAndArchive.markup, markupAndArchive.mainResource->url().string(), { });

    if (shouldReplaceRichContentWithAttachments()) {
        replaceRichContentWithAttachments(frame, fragment, markupAndArchive.archive->subresources());
        return sanitizedMarkupForFragmentInDocument(WTF::move(fragment), *stagingDocument, msoListQuirks, markupAndArchive.markup);
    }

    HashMap<RefPtr<AtomStringImpl>, RefPtr<AtomStringImpl>> blobOrDataURLMap;
    bool useDataURLs = linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::DataURLForPastedImages);
    for (const Ref<ArchiveResource>& subresource : markupAndArchive.archive->subresources()) {
        auto& subresourceURL = subresource->url();
        if (!shouldReplaceSubresourceURLWithBlobDuringSanitization(subresourceURL))
            continue;
        RefPtr<StringImpl> replacementURL;
        if (useDataURLs && MIMETypeRegistry::isSupportedImageMIMEType(subresource->mimeType()))
            replacementURL = dataURLForImageData(protect(subresource->data())->makeContiguous()->span(), subresource->mimeType());
        else {
            Ref data = subresource->data();
            auto blob = Blob::create(&destinationDocument, data->copyData(), subresource->mimeType());
            replacementURL = DOMURL::createObjectURL(destinationDocument, blob);
        }
        blobOrDataURLMap.set(AtomStringImpl::add(subresourceURL.string()), AtomStringImpl::add(replacementURL));
    }

    auto contentOrigin = SecurityOrigin::create(markupAndArchive.mainResource->url());
    for (const Ref<Archive>& subframeArchive : markupAndArchive.archive->subframeArchives()) {
        RefPtr<ArchiveResource> subframeMainResource = subframeArchive->mainResource();
        if (!subframeMainResource)
            continue;

        auto type = subframeMainResource->mimeType();
        if (!canShowMIMETypeAsHTML(type))
            continue;

        auto subframeURL = subframeMainResource->url();
        if (!shouldReplaceSubresourceURLWithBlobDuringSanitization(subframeURL))
            continue;

        MarkupAndArchive subframeContent = { StringImpl::fromUTF8(protect(protect(subframeMainResource)->data())->makeContiguous()->span()),
            subframeMainResource.releaseNonNull(), subframeArchive.copyRef() };
        auto subframeMarkup = sanitizeMarkupWithArchive(frame, destinationDocument, subframeContent, MSOListQuirks::Disabled, canShowMIMETypeAsHTML);

        auto blob = Blob::create(&destinationDocument, utf8Bytes(subframeMarkup), type);

        RefPtr<StringImpl> subframeBlobURL = DOMURL::createObjectURL(destinationDocument, blob);
        blobOrDataURLMap.set(AtomStringImpl::add(subframeURL.string()), AtomStringImpl::add(subframeBlobURL));
    }

    replaceSubresourceURLs(fragment.get(), WTF::move(blobOrDataURLMap));

    return sanitizedMarkupForFragmentInDocument(WTF::move(fragment), *stagingDocument, msoListQuirks, markupAndArchive.markup);
}

bool WebContentReader::readWebArchive(SharedBuffer& buffer)
{
    Ref frame = this->frame();
    if (frame->settings().preferMIMETypeForImages() || !frame->document())
        return false;

    DeferredLoadingScope scope(frame);
    auto result = extractMarkupAndArchive(buffer, [&] (StringImpl* type) {
        return frame->loader().client().canShowMIMETypeAsHTML(type);
    });
    if (!result)
        return false;
    
    Ref frameDocument = *frame->document();
    if (!DeprecatedGlobalSettings::customPasteboardDataEnabled()) {
        m_fragment = createFragmentFromMarkup(frameDocument, result->markup, result->mainResource->url().string(), { });
        if (RefPtr loader = frame->loader().documentLoader())
            loader->addAllArchiveResources(result->archive.get());
        return true;
    }

    if (!shouldSanitize()) {
        m_fragment = createFragmentFromMarkup(frameDocument, result->markup, result->mainResource->url().string(), { });
        return true;
    }

    RefPtr<StringImpl> sanitizedMarkup = sanitizeMarkupWithArchive(frame, frameDocument, *result, msoListQuirksForMarkup(), [&] (StringImpl* type) {
        return frame->loader().client().canShowMIMETypeAsHTML(type);
    });
    m_fragment = createFragmentFromMarkup(frameDocument, sanitizedMarkup, aboutBlankURL().string(), { });

    return m_fragment;
}

bool WebContentMarkupReader::readWebArchive(SharedBuffer& buffer)
{
    Ref frame = this->frame();
    if (!frame->document())
        return false;

    auto result = extractMarkupAndArchive(buffer, [&] (StringImpl* type) {
        return frame->loader().client().canShowMIMETypeAsHTML(type);
    });
    if (!result)
        return false;

    if (!shouldSanitize()) {
        m_markup = result->markup;
        return true;
    }

    m_markup = sanitizeMarkupWithArchive(frame, *protect(frame->document()), *result, msoListQuirksForMarkup(), [&] (StringImpl* type) {
        return frame->loader().client().canShowMIMETypeAsHTML(type);
    });

    return true;
}

static RefPtr<StringImpl> stripMicrosoftPrefix(StringImpl* string)
{
#if PLATFORM(MAC)
    // This code was added to make HTML paste from Microsoft Word on Mac work, back in 2004.
    // It's a simple-minded way to ignore the CF_HTML clipboard format, just skipping over the
    // description part and parsing the entire context plus fragment.
    if (startsWith(string, "Version:"_s)) {
        size_t location = findIgnoringASCIICase(string, "<html"_s);
        if (location != notFound)
            return substring(string, location);
    }
#endif
    return string;
}

bool WebContentReader::readHTML(StringImpl* string)
{
    if (frame().settings().preferMIMETypeForImages() || !frame().document())
        return false;
    Ref document = *frame().document();

    RefPtr<StringImpl> stringOmittingMicrosoftPrefix = stripMicrosoftPrefix(string);
    if (isEmpty(stringOmittingMicrosoftPrefix))
        return false;

    RefPtr<StringImpl> markup;
    if (DeprecatedGlobalSettings::customPasteboardDataEnabled() && shouldSanitize()) {
        markup = sanitizeMarkup(stringOmittingMicrosoftPrefix, document.ptr(), msoListQuirksForMarkup(), WTF::Function<void (DocumentFragment&)> { [] (DocumentFragment& fragment) {
            removeSubresourceURLAttributes(fragment, [](auto& url) {
                return url.protocolIsFile();
            });
        } });
    } else
        markup = stringOmittingMicrosoftPrefix;

    addFragment(createFragmentFromMarkup(document, markup, emptyString(), { }));
    return true;
}

bool WebContentMarkupReader::readHTML(StringImpl* string)
{
    if (!frame().document())
        return false;

    RefPtr<StringImpl> rawHTML = stripMicrosoftPrefix(string);
    if (shouldSanitize()) {
        m_markup = sanitizeMarkup(rawHTML, protect(frame().document()).get(), msoListQuirksForMarkup(), WTF::Function<void (DocumentFragment&)> { [] (DocumentFragment& fragment) {
            removeSubresourceURLAttributes(fragment, [](auto& url) {
                return url.protocolIsFile();
            });
        } });
    } else
        m_markup = rawHTML;

    return !isEmpty(m_markup);
}

bool WebContentReader::readRTFD(SharedBuffer& buffer)
{
    Ref frame = this->frame();
    if (frame->settings().preferMIMETypeForImages() || !frame->document())
        return false;

    RetainPtr string = adoptNS([[NSAttributedString alloc] initWithData:buffer.createNSData().get() options:@{ NSDocumentTypeDocumentOption: NSRTFDTextDocumentType } documentAttributes:nil error:nil]);
    auto fragment = createFragment(frame, string.get());
    if (!fragment)
        return false;
    addFragment(fragment.releaseNonNull());

    return true;
}

bool WebContentMarkupReader::readRTFD(SharedBuffer& buffer)
{
    Ref frame = this->frame();
    if (!frame->document())
        return false;
    RetainPtr string = adoptNS([[NSAttributedString alloc] initWithData:buffer.createNSData().get() options:@{ NSDocumentTypeDocumentOption: NSRTFDTextDocumentType } documentAttributes:nil error:nil]);
    auto fragment = createFragment(frame, string.get());
    if (!fragment)
        return false;

    m_markup = serializeFragment(*fragment, SerializedNodes::SubtreeIncludingNode);
    return true;
}

bool WebContentReader::readRTF(SharedBuffer& buffer)
{
    Ref frame = this->frame();
    if (frame->settings().preferMIMETypeForImages())
        return false;

    RetainPtr string = adoptNS([[NSAttributedString alloc] initWithData:buffer.createNSData().get() options:@{ NSDocumentTypeDocumentOption: NSRTFTextDocumentType } documentAttributes:nil error:nil]);
    auto fragment = createFragment(frame, string.get());
    if (!fragment)
        return false;
    addFragment(fragment.releaseNonNull());

    return true;
}

bool WebContentMarkupReader::readRTF(SharedBuffer& buffer)
{
    Ref frame = this->frame();
    if (!frame->document())
        return false;
    RetainPtr string = adoptNS([[NSAttributedString alloc] initWithData:buffer.createNSData().get() options:@{ NSDocumentTypeDocumentOption: NSRTFTextDocumentType } documentAttributes:nil error:nil]);
    auto fragment = createFragment(frame, string.get());
    if (!fragment)
        return false;
    m_markup = serializeFragment(*fragment, SerializedNodes::SubtreeIncludingNode);
    return true;
}

bool WebContentReader::readPlainText(StringImpl* text)
{
    if (!m_allowPlainText)
        return false;

    RefPtr<StringImpl> precomposedString = StringImpl::create([createNSString(text) precomposedStringWithCanonicalMapping]);
    if (RefPtr page = frame().page())
        precomposedString = page->applyLinkDecorationFiltering(precomposedString, LinkDecorationFilteringTrigger::Paste);

    addFragment(createFragmentFromText(m_context, precomposedString));

    m_madeFragmentFromPlainText = true;
    return true;
}

bool WebContentReader::readImage(Ref<FragmentedSharedBuffer>&& buffer, StringImpl* type, PresentationSize preferredPresentationSize)
{
    ASSERT(frame().document());
    Ref frame = this->frame();
    Ref document = *frame->document();
    if (shouldReplaceRichContentWithAttachments())
        addFragment(createFragmentForImageAttachment(frame, document, WTF::move(buffer), type, preferredPresentationSize));
    else {
        RefPtr<StringImpl> imageURL;
        if (linkedOnOrAfterSDKWithBehavior(SDKAlignedBehavior::DataURLForPastedImages))
            imageURL = dataURLForImageData(buffer->makeContiguous()->span(), type);
        else
            imageURL = DOMURL::createObjectURL(document, Blob::create(document.ptr(), buffer->extractData(), type));
        addFragment(createFragmentForImageAndURL(document, imageURL, preferredPresentationSize));
    }

    return m_fragment;
}

#if ENABLE(ATTACHMENT_ELEMENT)

static RefPtr<StringImpl> typeForAttachmentElement(StringImpl* contentType)
{
    if (isEmpty(contentType))
        return { };

    auto mimeType = mimeTypeFromContentType(contentType);
    return isEmpty(mimeType) ? RefPtr { contentType } : mimeType;
}

static Ref<HTMLElement> attachmentForFilePath(LocalFrame& frame, StringImpl* path, PresentationSize preferredSize, StringImpl* explicitContentType)
{
    Ref document = *frame.document();
    auto attachment = HTMLAttachmentElement::create(HTMLNames::attachmentTag, document);
    if (!supportsClientSideAttachmentData(frame)) {
        attachment->setFile(File::create(document.ptr(), path), HTMLAttachmentElement::UpdateDisplayAttributes::Yes);
        return attachment;
    }

    auto fileType = FileSystem::fileTypeFollowingSymlinks(path);
    bool isDirectory = fileType == FileSystem::FileType::Directory;
    RefPtr<StringImpl> contentType = typeForAttachmentElement(explicitContentType);
    if (isEmpty(contentType)) {
        if (isDirectory)
            contentType = StringImpl::create(UTTypeDirectory.identifier);
        else {
            contentType = File::contentTypeForFile(path);
            if (isEmpty(contentType))
                contentType = StringImpl::create(UTTypeData.identifier);
        }
    }

    std::optional<uint64_t> fileSizeForDisplay;
    if (fileType && !isDirectory)
        fileSizeForDisplay = FileSystem::fileSize(path).value_or(0);

    protect(protect(frame)->editor())->registerAttachmentIdentifier(attachment->ensureUniqueIdentifier(), contentType, path);

    if (!fileType)
        attachment->setAttributeWithoutSynchronization(HTMLNames::progressAttr, AtomStringImpl::number(0));
    else if (contentTypeIsSuitableForInlineImageRepresentation(contentType)) {
        auto image = HTMLImageElement::create(document);
        image->setAttributeWithoutSynchronization(HTMLNames::srcAttr, AtomStringImpl::add(DOMURL::createObjectURL(document, File::create(document.ptr(), path))).get());
        image->setAttachmentElement(WTF::move(attachment));
        if (preferredSize.width)
            image->setAttributeWithoutSynchronization(HTMLNames::widthAttr, AtomStringImpl::number(*preferredSize.width));
        if (preferredSize.height)
            image->setAttributeWithoutSynchronization(HTMLNames::heightAttr, AtomStringImpl::number(*preferredSize.height));
        return image;
    }

    attachment->updateAttributes(WTF::move(fileSizeForDisplay), AtomStringImpl::add(contentType).get(), AtomStringImpl::add(FileSystem::pathFileName(path)).get());
    return attachment;
}

static Ref<HTMLElement> attachmentForData(LocalFrame& frame, FragmentedSharedBuffer& buffer, StringImpl* contentType, AtomStringImpl* name, PresentationSize preferredSize)
{
    Ref document = *frame.document();
    auto attachment = HTMLAttachmentElement::create(HTMLNames::attachmentTag, document);
    auto attachmentType = typeForAttachmentElement(contentType);

    // FIXME: We should instead ask CoreServices for a preferred name corresponding to the given content type.
    static constexpr ASCIILiteral defaultAttachmentName = "file"_s;

    RefPtr<AtomStringImpl> fileName;
    if (isEmpty(name))
        fileName = AtomStringImpl::add(defaultAttachmentName);
    else
        fileName = name;

    if (!supportsClientSideAttachmentData(frame)) {
        attachment->setFile(File::create(document.ptr(), Blob::create(document.ptr(), buffer.copyData(), WTF::move(attachmentType)), fileName));
        return attachment;
    }

    protect(protect(frame)->editor())->registerAttachmentIdentifier(attachment->ensureUniqueIdentifier(), attachmentType, fileName, buffer);

    if (contentTypeIsSuitableForInlineImageRepresentation(attachmentType)) {
        auto image = HTMLImageElement::create(document);
        image->setAttributeWithoutSynchronization(HTMLNames::srcAttr, AtomStringImpl::add(DOMURL::createObjectURL(document, File::create(document.ptr(), Blob::create(document.ptr(), buffer.copyData(), WTF::move(attachmentType)), WTF::move(fileName)))).get());
        image->setAttachmentElement(WTF::move(attachment));
        if (preferredSize.width)
            image->setAttributeWithoutSynchronization(HTMLNames::widthAttr, AtomStringImpl::number(*preferredSize.width));
        if (preferredSize.height)
            image->setAttributeWithoutSynchronization(HTMLNames::heightAttr, AtomStringImpl::number(*preferredSize.height));
        return image;
    }

    attachment->updateAttributes({ buffer.size() }, AtomStringImpl::add(attachmentType).get(), WTF::move(fileName));
    return attachment;
}

#endif // ENABLE(ATTACHMENT_ELEMENT)

bool WebContentReader::readFilePath(StringImpl* path, PresentationSize preferredPresentationSize, StringImpl* contentType)
{
    Ref frame = this->frame();
    if (isEmpty(path) || !frame->document())
        return false;

    Ref document = *frame->document();
    if (!m_fragment)
        m_fragment = document->createDocumentFragment();

#if ENABLE(ATTACHMENT_ELEMENT)
    if (DeprecatedGlobalSettings::attachmentElementEnabled())
        protect(fragment())->appendChild(attachmentForFilePath(frame, path, preferredPresentationSize, contentType));
#endif

    return true;
}

bool WebContentReader::readURL(const URL& url, StringImpl* title)
{
    if (url.isEmpty())
        return false;

    Ref frame = this->frame();
#if PLATFORM(IOS_FAMILY)
    // FIXME: This code shouldn't be accessing selection and changing the behavior.
    if (!protect(frame->editor().client())->hasRichlyEditableSelection()) {
        if (readPlainText(StringImpl::create([url.createNSURL() absoluteString]).get()))
            return true;
    }

    if ([url.createNSURL() isFileURL])
        return false;
#endif // PLATFORM(IOS_FAMILY)

    auto sanitizedURLString = [&] {
        if (RefPtr page = frame->page())
            return page->applyLinkDecorationFiltering(url, LinkDecorationFilteringTrigger::Paste);
        return url;
    }().string();

    Ref document = *frame->document();
    auto anchor = HTMLAnchorElement::create(document.get());
    anchor->setAttributeWithoutSynchronization(HTMLNames::hrefAttr, AtomStringImpl::add(sanitizedURLString).get());

    RetainPtr linkText = isEmpty(title) ? createNSString(sanitizedURLString) : createNSString(title);
    anchor->appendChild(document->createTextNode(StringImpl::create([linkText precomposedStringWithCanonicalMapping])));

    auto newFragment = document->createDocumentFragment();
    if (m_fragment)
        newFragment->appendChild(HTMLBRElement::create(document.get()));
    newFragment->appendChild(anchor);
    addFragment(WTF::move(newFragment));
    return true;
}

bool WebContentReader::readDataBuffer(SharedBuffer& buffer, StringImpl* type, AtomStringImpl* name, PresentationSize preferredPresentationSize)
{
    if (buffer.isEmpty())
        return false;

    if (!shouldReplaceRichContentWithAttachments())
        return false;

    Ref frame = this->frame();
    RefPtr document { frame->document() };
    if (!document)
        return false;

    if (!m_fragment)
        m_fragment = document->createDocumentFragment();

#if ENABLE(ATTACHMENT_ELEMENT)
    protect(fragment())->appendChild(attachmentForData(frame, buffer, type, name, preferredPresentationSize));
#else
    UNUSED_PARAM(type);
    UNUSED_PARAM(name);
#endif
    return true;
}

}
