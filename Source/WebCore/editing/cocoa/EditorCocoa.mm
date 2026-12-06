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
#import "Editor.h"

#import "ArchiveResource.h"
#import "Blob.h"
#import "CSSValueList.h"
#import "CSSValuePool.h"
#import "CachedResourceLoader.h"
#import "ColorMac.h"
#import "DOMURL.h"
#import "DataTransfer.h"
#import "DeprecatedGlobalSettings.h"
#import "DocumentFragment.h"
#import "DocumentLoader.h"
#import "DocumentPage.h"
#import "Editing.h"
#import "EditingStyle.h"
#import "EditorClient.h"
#import "ElementInlines.h"
#import "FontAttributes.h"
#import "FontCascade.h"
#import "TextRecognitionResult.h"
#import "FrameDestructionObserverInlines.h"
#import "FrameLoader.h"
#import "FrameSelection.h"
#import "HTMLAttachmentElement.h"
#import "HTMLImageElement.h"
#import "HTMLPictureElement.h"
#import "HTMLSourceElement.h"
#import "HTMLSpanElement.h"
#import "ImageOverlay.h"
#import "ImageUtilities.h"
#import "LegacyNSPasteboardTypes.h"
#import "LegacyWebArchive.h"
#import "LocalFrame.h"
#import "NodeHTMLConverter.h"
#import "Page.h"
#import "PagePasteboardContext.h"
#import "Pasteboard.h"
#import "PasteboardStrategy.h"
#import "PlatformNSAdaptiveImageGlyph.h"
#import "PlatformStrategies.h"
#import "RemoteFrame.h"
#import "RenderElement.h"
#import "ReplaceSelectionCommand.h"
#import "Settings.h"
#import "StyleComputedStyle.h"
#import "SystemSoundManager.h"
#import "Text.h"
#import "UTIUtilities.h"
#import "WebContentReader.h"
#import "markup.h"
#import <pal/spi/cocoa/NSAttributedStringSPI.h>
#import <ranges>
#import <wtf/BlockObjCExceptions.h>
#import <wtf/Borrow.h>
#import <wtf/HashSet.h>
#import <wtf/cocoa/NSURLExtras.h>
#import <wtf/cocoa/SpanCocoa.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/text/MakeString.h>

namespace WebCore {

Vector<BlockPresentationIntent> Editor::blockPresentationIntentsAtSelectionStart() const
{
    return blockPresentationIntentsAtPosition(document().selection().selection().start());
}

RefPtr<StringImpl> Editor::selectionInHTMLFormat()
{
    if (ImageOverlay::isInsideOverlay(document().selection().selection()))
        return { };
    return serializePreservingVisualAppearance(document().selection().selection(), ResolveURLs::YesExcludingURLsForPrivacy, SerializeComposedTree::Yes, IgnoreUserSelectNone::Yes);
}

#if ENABLE(ATTACHMENT_ELEMENT)

void Editor::getPasteboardTypesAndDataForAttachment(Element& element, Vector<std::pair<RefPtr<StringImpl>, RefPtr<SharedBuffer>>>& outTypesAndData)
{
    auto elementRange = makeRangeSelectingNode(element);
    protect(client())->getClientPasteboardData(elementRange, outTypesAndData);

    outTypesAndData.append(std::make_pair(PasteboardCustomData::cocoaType(), PasteboardCustomData { protect(element.document())->originIdentifierForPasteboard(), { } }.createSharedBuffer()));

    if (elementRange) {
        if (auto archive = LegacyWebArchive::create(*elementRange)) {
            if (auto data = archive->rawDataRepresentation()) {
                outTypesAndData.append(std::make_pair(webArchivePboardTypeString(), SharedBuffer::create(data.get())));
            }
        }
    }
}

#endif

static RetainPtr<NSAttributedString> selectionInImageOverlayAsAttributedString(const VisibleSelection& selection)
{
#if ENABLE(IMAGE_ANALYSIS)
    RefPtr page = selection.document()->page();
    if (!page)
        return nil;

    RefPtr hostElement = dynamicDowncast<HTMLElement>(selection.start().containerNode()->shadowHost());
    if (!hostElement) {
        ASSERT_NOT_REACHED();
        return nil;
    }

    auto cachedResult = page->cachedTextRecognitionResult(*hostElement);
    if (!cachedResult)
        return nil;

    auto characterRange = valueOrDefault(ImageOverlay::characterRange(selection));
    if (!characterRange.length)
        return nil;

    auto string = stringForRange(*cachedResult, characterRange);
    __block bool hasAnyAttributes = false;
    [string enumerateAttributesInRange:NSMakeRange(0, [string length]) options:0 usingBlock:^(NSDictionary *attributes, NSRange, BOOL *stop) {
        if (attributes.count) {
            hasAnyAttributes = true;
            *stop = YES;
        }
    }];

    if (!hasAnyAttributes)
        return nil;

    return string;
#else
    UNUSED_PARAM(selection);
    return nil;
#endif
}

static RetainPtr<NSAttributedString> selectionAsAttributedString(const Document& document)
{
    auto selection = document.selection().selection();
    if (ImageOverlay::isInsideOverlay(selection))
        return selectionInImageOverlayAsAttributedString(selection);
    auto range = selection.firstRange();
    return range ? attributedString(*range, IgnoreUserSelectNone::Yes, MarkRemoteFrameContentPositions::Yes).nsAttributedString() : adoptNS([NSAttributedString new]);
}

static RetainPtr<NSAttributedString> attributedStringByReplacingRemoteFrameMarkers(RetainPtr<NSAttributedString>&& string, const HashMap<FrameIdentifier, AttributedString>& remoteFrameContent)
{
    HashMap<RefPtr<StringImpl>, AttributedString> contentByFrameIdentifier;
    for (auto& [frameIdentifier, content] : remoteFrameContent)
        contentByFrameIdentifier.set(makeString(frameIdentifier.toUInt64()), content);

    RetainPtr result = adoptNS([[NSMutableAttributedString alloc] initWithAttributedString:string]);
    HashSet<RefPtr<StringImpl>> replacedFrameIdentifiers;
    while (true) {
        Vector<std::pair<NSRange, RefPtr<StringImpl>>> markers;
        [result enumerateAttribute:protect(remoteFrameIdentifierAttributeName()) inRange:NSMakeRange(0, [result length]) options:0 usingBlock:[&](id value, NSRange range, BOOL *) {
            if (RetainPtr identifier = dynamic_objc_cast<NSString>(value))
                markers.append({ range, StringImpl::create(identifier.get()) });
        }];

        if (markers.isEmpty())
            break;

        // Replace back to front so that each range stays valid as earlier ones are substituted.
        for (auto& [range, frameIdentifier] : borrow(markers).get() | std::views::reverse) {
            RetainPtr<NSAttributedString> content;
            if (replacedFrameIdentifiers.add(frameIdentifier).isNewEntry) {
                if (auto it = contentByFrameIdentifier.find(frameIdentifier); it != contentByFrameIdentifier.end())
                    content = it->value.nsAttributedString();
            }

            if (content)
                [result replaceCharactersInRange:range withAttributedString:content];
            else
                [result deleteCharactersInRange:range];
        }
    }
    return result;
}

template<typename PasteboardContent>
void populateRichTextDataIfNeeded(PasteboardContent& content, const Document& document, const HashMap<FrameIdentifier, AttributedString>& remoteFrameContent = { })
{
    if (!document.settings().writeRichTextDataWhenCopyingOrDragging())
        return;

    RetainPtr stringWithRemoteFrameMarkers = selectionAsAttributedString(document);
    if (!stringWithRemoteFrameMarkers)
        return;

    auto string = attributedStringByReplacingRemoteFrameMarkers(WTF::move(stringWithRemoteFrameMarkers), remoteFrameContent);
    content.dataInRTFDFormat = [string containsAttachments] ? Editor::dataInRTFDFormat(string.get()) : nullptr;
    content.dataInRTFFormat = Editor::dataInRTFFormat(string.get());
    content.dataInAttributedStringFormat = AttributedString::fromNSAttributedString(string.get());
}

void Editor::writeSelectionToPasteboard(Pasteboard& pasteboard)
{
    Ref document = this->document();
    PasteboardWebContent content;
    content.contentOrigin = document->originIdentifierForPasteboard();
    content.canSmartCopyOrDelete = canSmartCopyOrDelete();
    if (!pasteboard.isStatic()) {
        if (!document->isTextDocument()) {
            content.dataInWebArchiveFormat = selectionInWebArchiveFormat();
            HashMap<FrameIdentifier, AttributedString> remoteFrameContent;
            if (RefPtr page = document->page(); page && page->mainFrame().tree().containsRemoteFrame()) {
                LegacyWebArchive::ArchiveOptions options {
                    LegacyWebArchive::ShouldSaveScriptsFromMemoryCache::Yes,
                    LegacyWebArchive::ShouldArchiveSubframes::No
                };
                content.webArchive = LegacyWebArchive::createFromSelection(protect(document->frame()), WTF::move(options));
                RefPtr localFrame = document->frame();
                if (content.webArchive && localFrame) {
                    auto selectedSubframeIdentifiers = protect(content.webArchive)->subframeIdentifiers();
                    if (!selectedSubframeIdentifiers.isEmpty() && localFrame->tree().containsRemoteFrame())
                        remoteFrameContent = protect(client())->collectAttributedStringsForRemoteFrames(localFrame->frameID(), selectedSubframeIdentifiers);
                }
            }
            populateRichTextDataIfNeeded(content, document, remoteFrameContent);
        }
        protect(client())->getClientPasteboardData(selectedRange(), content.clientTypesAndData);
    }

    if (!document->isTextDocument())
        content.dataInHTMLFormat = selectionInHTMLFormat();

    content.dataInStringFormat = stringSelectionForPasteboardWithImageAltText();

    pasteboard.write(content);
}

void Editor::writeSelection(PasteboardWriterData& pasteboardWriterData)
{
    Ref document = this->document();

    PasteboardWriterData::WebContent webContent;
    webContent.contentOrigin = document->originIdentifierForPasteboard();
    webContent.canSmartCopyOrDelete = canSmartCopyOrDelete();
    if (!document->isTextDocument()) {
        webContent.dataInWebArchiveFormat = selectionInWebArchiveFormat();
        populateRichTextDataIfNeeded(webContent, document);
        webContent.dataInHTMLFormat = selectionInHTMLFormat();
    }
    protect(client())->getClientPasteboardData(selectedRange(), webContent.clientTypesAndData);
    webContent.dataInStringFormat = stringSelectionForPasteboardWithImageAltText();

    pasteboardWriterData.setWebContent(WTF::move(webContent));
}

RefPtr<SharedBuffer> Editor::selectionInWebArchiveFormat()
{
    if (ImageOverlay::isInsideOverlay(document().selection().selection()))
        return nullptr;
    auto archive = LegacyWebArchive::createFromSelection(protect(document().frame()));
    if (!archive)
        return nullptr;
    return SharedBuffer::create(archive->rawDataRepresentation().get());
}

// FIXME: Makes no sense that selectedTextForDataTransfer always includes alt text, but stringSelectionForPasteboard does not.
// This was left in a bad state when selectedTextForDataTransfer was added. Need to look over clients and fix this.
RefPtr<StringImpl> Editor::stringSelectionForPasteboard()
{
    if (!canCopy())
        return emptyString();
    return makeStringByReplacingAll(selectedText(), noBreakSpace, ' ');
}

RefPtr<StringImpl> Editor::stringSelectionForPasteboardWithImageAltText()
{
    if (!canCopy())
        return emptyString();
    return makeStringByReplacingAll(selectedTextForDataTransfer(), noBreakSpace, ' ');
}

void Editor::replaceSelectionWithAttributedString(NSAttributedString *attributedString, MailBlockquoteHandling mailBlockquoteHandling)
{
    Ref document = this->document();
    if (document->selection().isNone())
        return;

    if (document->selection().selection().isContentRichlyEditable()) {
        if (auto fragment = createFragment(protect(*document->frame()), attributedString)) {
            if (shouldInsertFragment(*fragment, selectedRange(), EditorInsertAction::Pasted))
                pasteAsFragment(fragment.releaseNonNull(), false, false, mailBlockquoteHandling);
        }
    } else {
        RefPtr<StringImpl> text = StringImpl::create(attributedString.string);
        if (shouldInsertText(text, selectedRange(), EditorInsertAction::Pasted))
            pasteAsPlainText(text, false);
    }
}

RefPtr<StringImpl> Editor::userVisibleString(const URL& url)
{
    return StringImpl::create(protect(WTF::userVisibleString(url.createNSURL().get())).get());
}

RefPtr<SharedBuffer> Editor::dataInRTFDFormat(NSAttributedString *string)
{
    NSUInteger length = string.length;
    if (!length)
        return nullptr;

    ASSERT(!containsRemoteFrameContentMarkers(string));

    BEGIN_BLOCK_OBJC_EXCEPTIONS
    return SharedBuffer::create(retainPtr([string dataFromRange:NSMakeRange(0, length) documentAttributes:@{ NSDocumentTypeDocumentAttribute: NSRTFDTextDocumentType } error:nil]).get());
    END_BLOCK_OBJC_EXCEPTIONS

    return nullptr;
}

RefPtr<SharedBuffer> Editor::dataInRTFFormat(NSAttributedString *string)
{
    NSUInteger length = string.length;
    if (!length)
        return nullptr;

    ASSERT(!containsRemoteFrameContentMarkers(string));

    BEGIN_BLOCK_OBJC_EXCEPTIONS
    return SharedBuffer::create(retainPtr([string dataFromRange:NSMakeRange(0, length) documentAttributes:@{ NSDocumentTypeDocumentAttribute: NSRTFTextDocumentType } error:nil]).get());
    END_BLOCK_OBJC_EXCEPTIONS

    return nullptr;
}

// FIXME: Should give this function a name that makes it clear it adds resources to the document loader as a side effect.
// Or refactor so it does not do that.
RefPtr<DocumentFragment> Editor::webContentFromPasteboard(Pasteboard& pasteboard, const SimpleRange& context, bool allowPlainText, bool& chosePlainText)
{
    WebContentReader reader(*document().frame(), context, allowPlainText);
    pasteboard.read(reader);
    chosePlainText = reader.madeFragmentFromPlainText();
    return reader.takeFragment();
}

void Editor::takeFindStringFromSelection()
{
    if (!canCopyExcludingStandaloneImages()) {
        SystemSoundManager::singleton().systemBeep();
        return;
    }

    auto stringFromSelection = protect(document().frame())->displayStringModifiedByEncoding(selectedTextForDataTransfer());
#if PLATFORM(MAC)
    Vector<RefPtr<StringImpl>> types;
    types.append(StringImpl::create(legacyStringPasteboardTypeSingleton()));
    auto context = PagePasteboardContext::create(document().pageID());
    platformStrategies()->pasteboardStrategy()->setTypes(types, StringImpl::create(NSPasteboardNameFind).get(), context.get());
    platformStrategies()->pasteboardStrategy()->setStringForType(WTF::move(stringFromSelection), StringImpl::create(legacyStringPasteboardTypeSingleton()).get(), StringImpl::create(NSPasteboardNameFind).get(), context.get());
#else
    if (CheckedPtr client = this->client()) {
        // Since the find pasteboard doesn't exist on iOS, WebKit maintains its own notion of the latest find string,
        // which SPI clients may respect when presenting find-in-page UI.
        client->updateStringForFind(stringFromSelection);
    }
#endif
}

RefPtr<StringImpl> Editor::platformContentTypeForBlobType(StringImpl* type) const
{
    auto utiType = UTIFromMIMEType(type);
    if (!isEmpty(utiType))
        return utiType;
    return type;
}

void Editor::readSelectionFromPasteboard(StringImpl* pasteboardName)
{
    Ref dataTransfer = DataTransfer::createForCopyAndPaste(protect(document()),
        DataTransfer::StoreMode::Readonly,
        makeUnique<Pasteboard>(PagePasteboardContext::create(document().pageID()), pasteboardName));

    if (!dispatchClipboardEvent(findEventTargetFromSelection(), ClipboardEventKind::Paste, dataTransfer.copyRef()))
        return;

    if (!canEdit())
        return;

    if (document().selection().selection().isContentRichlyEditable())
        pasteWithPasteboard(&dataTransfer->pasteboard(), { PasteOption::AllowPlainText });
    else
        pasteAsPlainTextWithPasteboard(dataTransfer->pasteboard());
}

static void maybeCopyNodeAttributesToFragment(const Node& node, DocumentFragment& fragment)
{
    // This is only supported for single-Node fragments.
    if (!fragment.hasOneChild())
        return;

    // And only supported for HTML elements.
    RefPtr oldElement = dynamicDowncast<HTMLElement>(node);
    if (!oldElement)
        return;

    RefPtr newElement = dynamicDowncast<HTMLElement>(*fragment.firstChild());
    if (!newElement)
        return;

    // And only if the source Element and destination Element have the same HTML tag name.
    if (oldElement->localName() != newElement->localName())
        return;

    for (auto& attribute : oldElement->attributes()) {
        if (newElement->hasAttribute(attribute.name()))
            continue;
        newElement->setAttribute(attribute.name(), attribute.value());
    }
}

void Editor::replaceNodeFromPasteboard(Node& node, StringImpl* pasteboardName, EditAction action)
{
    if (&node.document() != &document())
        return;

    auto range = makeRangeSelectingNode(node);
    if (!range)
        return;

    Ref document = this->document();
    document->selection().setSelection({ *range }, FrameSelection::SetSelectionOption::DoNotSetFocus);

    Pasteboard pasteboard(PagePasteboardContext::create(document->pageID()), pasteboardName);
    if (!document->selection().selection().isContentRichlyEditable()) {
        pasteAsPlainTextWithPasteboard(pasteboard);
        return;
    }

#if PLATFORM(MAC)
    // FIXME: How can this hard-coded pasteboard name be right, given that the passed-in pasteboard has a name?
    // FIXME: We can also remove `setInsertionPasteboard` altogether once Mail compose on macOS no longer uses WebKitLegacy,
    // since it's only implemented for WebKitLegacy on macOS, and the only known client is Mail compose.
    protect(client())->setInsertionPasteboard(StringImpl::create(NSPasteboardNameGeneral).get());
#endif

    bool chosePlainText;
    if (auto fragment = webContentFromPasteboard(pasteboard, *range, true, chosePlainText)) {
        maybeCopyNodeAttributesToFragment(node, *fragment);
        if (shouldInsertFragment(*fragment, *range, EditorInsertAction::Pasted))
            pasteAsFragment(fragment.releaseNonNull(), false, false, MailBlockquoteHandling::IgnoreBlockquote, action);
    }

#if PLATFORM(MAC)
    protect(client())->setInsertionPasteboard(nullptr);
#endif
}

#if ENABLE(MULTI_REPRESENTATION_HEIC)

static RetainPtr<CGImageRef> fallbackImageForMultiRepresentationHEIC(std::span<const uint8_t> data)
{
    static constexpr size_t fallbackSize = 24;

    RetainPtr nsData = WTF::toNSData(data);
    RetainPtr adaptiveImageGlyph = adoptNS([[PlatformNSAdaptiveImageGlyph alloc] initWithImageContent:nsData.get()]);

    if (!adaptiveImageGlyph)
        return nullptr;

    CGSize imageSize;
    CGPoint imageOffset;
    RetainPtr image = [adaptiveImageGlyph imageForProposedSize:CGSizeMake(fallbackSize, fallbackSize) scaleFactor:1 imageOffset:&imageOffset imageSize:&imageSize];

    if (!image)
        return nullptr;

    RetainPtr colorSpace = CGImageGetColorSpace(image.get());
    if (!CGColorSpaceSupportsOutput(colorSpace.get()))
        colorSpace = adoptCF(CGColorSpaceCreateWithName(kCGColorSpaceSRGB));

    size_t imageWidth = std::ceil(imageSize.width);
    size_t imageHeight = std::ceil(imageSize.height);

    RetainPtr context = adoptCF(CGBitmapContextCreate(nil, imageWidth, imageHeight, 8, 4 * imageWidth, colorSpace.get(), kCGImageAlphaPremultipliedLast));
    if (!context)
        return nullptr;

    CGContextSetInterpolationQuality(context.get(), kCGInterpolationHigh);

    CGRect destinationRect = CGRectMake((imageWidth - imageSize.width) / 2.f, (imageHeight - imageSize.height) / 2.f, imageSize.width, imageSize.height);
    CGContextDrawImage(context.get(), destinationRect, image.get());

    return adoptCF(CGBitmapContextCreateImage(context.get()));
}

void Editor::insertMultiRepresentationHEIC(const std::span<const uint8_t>& data, StringImpl* altText)
{
    Ref document = this->document();

    RefPtr<StringImpl> primaryType = "image/x-apple-adaptive-glyph"_si;
    Ref primaryBuffer = SharedBuffer::create(data);

    RefPtr<StringImpl> fallbackType = "image/png"_si;
    auto fallbackData = encodeData(fallbackImageForMultiRepresentationHEIC(data).get(), fallbackType, std::nullopt);
    Ref fallbackBuffer = SharedBuffer::create(WTF::move(fallbackData));

    auto picture = HTMLPictureElement::create(HTMLNames::pictureTag, document);

    auto source = HTMLSourceElement::create(document);
    source->setAttributeWithoutSynchronization(HTMLNames::srcsetAttr, AtomStringImpl::add(DOMURL::createObjectURL(document, Blob::create(document.ptr(), primaryBuffer->copyData(), primaryType))).get());
    source->setAttributeWithoutSynchronization(HTMLNames::typeAttr, AtomStringImpl::add(primaryType).get());
    picture->appendChild(WTF::move(source));

    auto image = HTMLImageElement::create(document);
    image->setAttributeWithoutSynchronization(HTMLNames::srcAttr, AtomStringImpl::add(DOMURL::createObjectURL(document, Blob::create(document.ptr(), fallbackBuffer->copyData(), fallbackType))).get());
    if (!isEmpty(altText))
        image->setAttributeWithoutSynchronization(HTMLNames::altAttr, AtomStringImpl::add(altText).get());
    picture->appendChild(WTF::move(image));

    auto fragment = document->createDocumentFragment();
    fragment->appendChild(WTF::move(picture));

#if ENABLE(ATTACHMENT_ELEMENT)
    if (DeprecatedGlobalSettings::attachmentElementEnabled()) {
        auto primaryAttachment = HTMLAttachmentElement::create(HTMLNames::attachmentTag, document.get());
        auto primaryIdentifier = primaryAttachment->ensureUniqueIdentifier();
        registerAttachmentIdentifier(primaryIdentifier, "image/heic"_si, makeString(primaryIdentifier, ".heic"_s), WTF::move(primaryBuffer));
        source->setAttachmentElement(WTF::move(primaryAttachment));

        auto fallbackAttachment = HTMLAttachmentElement::create(HTMLNames::attachmentTag, document.get());
        auto fallbackIdentifier = fallbackAttachment->ensureUniqueIdentifier();
        registerAttachmentIdentifier(fallbackIdentifier, fallbackType, makeString(fallbackIdentifier, ".png"_s), WTF::move(fallbackBuffer));
        image->setAttachmentElement(WTF::move(fallbackAttachment));
    }
#endif

    ReplaceSelectionCommand::create(document.get(), WTF::move(fragment), { ReplaceSelectionCommand::MatchStyle, ReplaceSelectionCommand::PreventNesting }, EditAction::Insert)->apply();
}
#endif

}
