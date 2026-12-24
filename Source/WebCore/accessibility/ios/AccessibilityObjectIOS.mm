/*
 * Copyright (C) 2009 Apple Inc. All rights reserved.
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
#import "AccessibilityObjectInlines.h"

#if PLATFORM(IOS_FAMILY)

#import "AXRemoteFrame.h"
#import "AXRemoteTokenIOS.h"
#import "AXUtilities.h"
#import "AccessibilityRenderObject.h"
#import "EventNames.h"
#import "HTMLInputElement.h"
#import "HTMLNames.h"
#import "LocalFrameView.h"
#import "RenderObject.h"
#import "RenderObjectStyle.h"
#import "StyleTextDecorationLine.h"
#import "WAKView.h"
#import "WebAccessibilityObjectWrapperIOS.h"
#import <pal/cocoa/SPIConstants.h>
#import <pal/spi/ios/AXRuntimeSPI.h>
#import <wtf/RunLoop.h>
#import <wtf/SoftLinking.h>
#import <wtf/cocoa/SpanCocoa.h>
#import <wtf/cocoa/TypeCastsCocoa.h>
#import <wtf/cocoa/VectorCocoa.h>
#import <wtf/text/MakeString.h>
#import <wtf/text/WTFString.h>

#import <pal/ios/UIKitSoftLink.h>

#if !PLATFORM(MACCATALYST)
SOFT_LINK_PRIVATE_FRAMEWORK(AXRuntime);
SOFT_LINK_CLASS_OPTIONAL(AXRuntime, AXRemoteElement);
#endif

namespace WebCore {

void AccessibilityObject::detachPlatformWrapper(AccessibilityDetachmentType)
{
    [protect(wrapper()) detach];
}

void AccessibilityObject::detachFromParent()
{
}

FloatRect AccessibilityObject::convertRectToPlatformSpace(const FloatRect& rect, AccessibilityConversionSpace space) const
{
    RefPtr frameView = documentFrameView();
    RetainPtr documentView = frameView ? frameView->documentView() : nullptr;
    if (documentView) {
        CGRect cgRect = CGRectMake(rect.x(), rect.y(), rect.width(), rect.height());
        cgRect = [documentView convertRect:cgRect toView:nil];

        // we need the web document view to give us our final screen coordinates
        // because that can take account of the scroller
        RetainPtr<id> webDocument = [protect(wrapper()) _accessibilityWebDocumentView];
        if (webDocument)
            cgRect = [webDocument convertRect:cgRect toView:nil];
        return cgRect;
    }

    return convertFrameToSpace(rect, space);
}

// In iPhone only code for now. It's debateable whether this is desired on all platforms.
unsigned AccessibilityObject::accessibilitySecureFieldLength()
{
    CheckedPtr renderer = this->renderer();
    // Only consider secure fields that are rendered (i.e. have a non-null renderer).
    if (!renderer || !isSecureField())
        return 0;

    RefPtr inputElement = dynamicDowncast<HTMLInputElement>(renderer->node());
    return inputElement ? inputElement->value()->length() : 0;
}

void AccessibilityObject::markPlatformWrapperIgnoredStateDirty() const
{
    [protect(wrapper()) _clearCachedIsAccessibilityElementState];
}

bool AccessibilityObject::accessibilityIgnoreAttachment() const
{
    return [[protect(wrapper()) attachmentView] accessibilityIsIgnored];
}

AccessibilityObjectInclusion AccessibilityObject::accessibilityPlatformIncludesObject() const
{
    if (role() == AccessibilityRole::Unknown)
        return AccessibilityObjectInclusion::IgnoreObject;
    return AccessibilityObjectInclusion::DefaultBehavior;
}

bool AccessibilityObject::hasTouchEventListener() const
{
    // Check whether this->node or any of its ancestors has any of the touch-related event listeners.
    auto& eventNames = WebCore::eventNames();
    // If the node is in a shadowRoot, going up the node parent tree will stop and
    // not check the entire chain of ancestors. Thus, use the parentInComposedTree instead.
    for (RefPtr node = this->node(); node; node = node->parentInComposedTree()) {
        if (node->containsMatchingEventListener([&](const AtomString& name, auto&) {
            return eventNames.typeInfoForEvent(name).isInCategory(EventCategory::TouchRelated);
        }))
            return true;
    }
    return false;
}

void AccessibilityObject::setLastPresentedTextPrediction(Node& previousCompositionNode, CompositionState state, const String& text, size_t location, bool handlingAcceptedCandidate)
{
#if HAVE(INLINE_PREDICTIONS)
    if (handlingAcceptedCandidate)
        m_lastPresentedTextPrediction = { text, location };

    if (state == CompositionState::Ended && !lastPresentedTextPrediction().text.isEmpty()) {
        auto* nodeText = dynamicDowncast<Text>(previousCompositionNode);
        String previousCompositionNodeText = nodeText ? nodeText->data() : String();
        size_t wordStart = 0;

        // Find the location of the complete word being predicted by iterating backwards through the text to find whitespace.
        if (previousCompositionNodeText.length()) {
            for (size_t position = previousCompositionNodeText.length() - 1; position > 0; position--) {
                if (isASCIIWhitespace(previousCompositionNodeText[position])) {
                    wordStart = position + 1;
                    break;
                }
            }
        }
        if (wordStart)
            previousCompositionNodeText = previousCompositionNodeText.substring(wordStart);

        m_lastPresentedTextPredictionComplete = { makeString(previousCompositionNodeText, m_lastPresentedTextPrediction.text), wordStart };

        // Reset last presented prediction since a candidate was accepted.
        m_lastPresentedTextPrediction.reset();
    } else if (state == CompositionState::InProgress || state == CompositionState::Started)
        m_lastPresentedTextPredictionComplete.reset();
#else
    UNUSED_PARAM(previousCompositionNode);
    UNUSED_PARAM(state);
    UNUSED_PARAM(text);
    UNUSED_PARAM(location);
    UNUSED_PARAM(handlingAcceptedCandidate);
#endif // HAVE (INLINE_PREDICTIONS)
}

AccessibilityRemoteToken AXRemoteFrame::generateRemoteToken() const
{
    return { WTF::UUID::createVersion4(), getpid() };
}

void AXRemoteFrame::initializePlatformElementWithRemoteToken(AccessibilityRemoteToken token, int processIdentifier)
{
#if !PLATFORM(MACCATALYST)
    m_processIdentifier = processIdentifier;

    // It isn't safe to call -[AXRemoteElement initWithUUID:andRemotePid:andContextId:] if we're in the call stack of
    // an accessibility API call from AXRuntime, so defer actually creating the AXRemoteElement.
    RunLoop::mainSingleton().dispatch([weakThis = WeakPtr<AXRemoteFrame> { *this }, uuid = token.uuid, processIdentifier] {
        RefPtr protectedThis = weakThis;
        if (!protectedThis)
            return;

        // A failed bind yields no process identifier. Drop the element rather than keep one bound to a process that may no longer host the frame.
        if (!processIdentifier)
            protectedThis->m_remoteFramePlatformElement = nil;
        else {
            RetainPtr remoteElement = adoptNS([allocAXRemoteElementInstance() initWithUUID:[uuid.createNSUUID() UUIDString] andRemotePid:processIdentifier andContextId:0]);
            remoteElement.get().onClientSide = YES;
            RefPtr parent = protectedThis->parentObjectUnignored();
            remoteElement.get().accessibilityContainer = parent ? protect(parent->wrapper()).get() : nil;

            protectedThis->m_remoteFramePlatformElement = WTF::move(remoteElement);
        }

        if (CheckedPtr cache = protectedThis->axObjectCache())
            cache->onRemoteFrameInitialized(*protectedThis);
    });
#else
    UNUSED_PARAM(token);
    UNUSED_PARAM(processIdentifier);
#endif // !PLATFORM(MACCATALYST)
}

// NSAttributedString support.

static void attributeStringSetLanguage(NSMutableAttributedString *attrString, RenderObject* renderer, const NSRange& range)
{
    if (!renderer)
        return;

    RefPtr object = protect(protect(renderer->document())->axObjectCache())->getOrCreate(*renderer);
    RetainPtr language = object->languageIncludingAncestors().createNSString();
    if (language.get().length)
        [attrString addAttribute:PAL::UIAccessibilityTokenLanguage value:language.get() range:range];
    else
        [attrString removeAttribute:PAL::UIAccessibilityTokenLanguage range:range];
}

static unsigned blockquoteLevel(RenderObject* renderer)
{
    if (!renderer)
        return 0;

    unsigned result = 0;
    for (Node* node = renderer->node(); node; node = node->parentNode()) {
        if (WebCore::elementName(*node) == ElementName::HTML_blockquote)
            ++result;
    }

    return result;
}

static void attributeStringSetBlockquoteLevel(NSMutableAttributedString *attrString, RenderObject* renderer, const NSRange& range)
{
    unsigned quoteLevel = blockquoteLevel(renderer);

    if (quoteLevel)
        [attrString addAttribute:PAL::UIAccessibilityTokenBlockquoteLevel value:@(quoteLevel) range:range];
    else
        [attrString removeAttribute:PAL::UIAccessibilityTokenBlockquoteLevel range:range];
}

static void attributeStringSetStyle(NSMutableAttributedString *attrString, RenderObject* renderer, const NSRange& range)
{
    if (!renderer)
        return;

    CheckedRef style = renderer->style();

    // Set basic font info.
    attributedStringSetFont(attrString, protect(style->primaryFont().ctFont()), range);

    auto decorations = style->textDecorationLineInEffectOutOfLine();
    if (decorations.hasUnderline())
        attributedStringSetNumber(attrString, PAL::UIAccessibilityTokenUnderline, @YES, range);
    if (decorations.hasLineThrough())
        attributedStringSetNumber(attrString, PAL::UIAccessibilityTokenStrikethrough, @YES, range);

    // Add code context if this node is within a <code> block.
    RefPtr object = protect(protect(renderer->document())->axObjectCache())->getOrCreate(*renderer);
    auto matchFunc = [] (const auto& axObject) {
        return axObject.isCode();
    };

    if (Accessibility::findAncestor<AccessibilityObject>(*object, true, WTF::move(matchFunc)))
        [attrString addAttribute:PAL::get_UIKit_UIAccessibilityTextAttributeContextSingleton() value:PAL::get_UIKit_UIAccessibilityTextualContextSourceCodeSingleton() range:range];

    RefPtr scriptAncestor = Accessibility::findAncestor<AccessibilityObject>(*object, true, [](const auto& axObject) {
        return axObject.isSuperscript() || axObject.isSubscript();
    });
    if (scriptAncestor)
        attributedStringSetNumber(attrString, PAL::UIAccessibilityTokenSuperscript, scriptAncestor->isSuperscript() ? @1 : @(-1), range);

    bool isHighlighted = Accessibility::findAncestor<AccessibilityObject>(*object, true, [](const auto& axObject) {
        return axObject.hasMarkTag() || axObject.role() == AccessibilityRole::Mark;
    });
    if (isHighlighted)
        attributedStringSetNumber(attrString, NSAccessibilityHighlightAttribute, @YES, range);
}

static void attributedStringSetInvalidSpelling(NSMutableAttributedString *attributedString, RenderObject& renderer, const NSRange& range)
{
    CheckedPtr cache = protect(renderer.document())->axObjectCache();
    RefPtr object = cache ? cache->getOrCreate(renderer) : nullptr;
    if (!object)
        return;

    auto isInvalidSpelling = [](const auto& axObject) {
        return axObject.invalidStatusIncludingInferred() == "spelling"_s;
    };
    if (Accessibility::findAncestor<AccessibilityObject>(*object, true, WTF::move(isInvalidSpelling)))
        attributedStringSetNumber(attributedString, PAL::UIAccessibilityTokenMisspelled, @YES, range);
}

static void attributedStringSetCompositionAttributes(NSMutableAttributedString *attributedString, RenderObject* renderer)
{
#if HAVE(INLINE_PREDICTIONS)
    if (!renderer)
        return;

    RefPtr object = protect(protect(renderer->document())->axObjectCache())->getOrCreate(*renderer);

    if (!object)
        return;

    auto& lastPresentedCompleteWord = object->lastPresentedTextPredictionComplete();
    unsigned lastPresentedCompleteWordLength = lastPresentedCompleteWord.text.length();
    unsigned lastPresentedCompleteWordPosition = lastPresentedCompleteWord.location;

    if (!lastPresentedCompleteWord.text.isEmpty() && lastPresentedCompleteWordPosition + lastPresentedCompleteWordLength <= [attributedString length]) {
        NSRange completeWordRange = NSMakeRange(lastPresentedCompleteWordPosition, lastPresentedCompleteWordLength);
        RetainPtr lastPresentedCompleteWordText = lastPresentedCompleteWord.text.createNSString();
        if ([[attributedString.string substringWithRange:completeWordRange] isEqualToString:lastPresentedCompleteWordText.get()])
            [attributedString addAttribute:PAL::UIAccessibilityAcceptedInlineTextCompletion value:lastPresentedCompleteWordText.get() range:completeWordRange];
    }

    auto& lastPresentedTextPrediction = object->lastPresentedTextPrediction();
    unsigned lastPresentedLength = lastPresentedTextPrediction.text.length();
    unsigned lastPresentedPosition = lastPresentedTextPrediction.location;

    if (!lastPresentedTextPrediction.text.isEmpty() && lastPresentedPosition + lastPresentedLength <= [attributedString length]) {
        NSRange presentedRange = NSMakeRange(lastPresentedPosition, lastPresentedLength);
        if (![[attributedString.string substringWithRange:presentedRange] isEqualToString:lastPresentedTextPrediction.text.createNSString().get()])
            return;

        [attributedString addAttribute:PAL::UIAccessibilityInlineTextCompletion value:[attributedString.string substringWithRange:presentedRange] range:presentedRange];
    }
#else
    UNUSED_PARAM(attributedString);
    UNUSED_PARAM(renderer);
#endif // HAVE(INLINE_PREDICTIONS)
}

RetainPtr<NSAttributedString> attributedStringCreate(Node& node, StringView text, const SimpleRange&, AXCoreObject::SpellCheck)
{
    // Skip invisible text.
    CheckedPtr renderer = node.renderer();
    if (!renderer)
        return nil;

    auto result = adoptNS([[NSMutableAttributedString alloc] initWithString:text.createNSStringWithoutCopying().get()]);
    NSRange range = NSMakeRange(0, [result length]);

    // Set attributes.
    attributeStringSetStyle(result.get(), renderer.get(), range);
    attributeStringSetBlockquoteLevel(result.get(), renderer.get(), range);
    attributeStringSetLanguage(result.get(), renderer.get(), range);
    attributedStringSetInvalidSpelling(result.get(), *renderer, range);
    attributedStringSetCompositionAttributes(result.get(), renderer.get());

    return result;
}

} // namespace WebCore

#endif // PLATFORM(IOS_FAMILY)
