/*
 * Copyright (C) 2015-2018 Apple Inc. All rights reserved.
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

#include "config.h"
#include "HTMLAttachmentElement.h"

#if ENABLE(ATTACHMENT_ELEMENT)

#include "AttachmentAssociatedElement.h"
#include "AttachmentElementClient.h"
#include "ContainerNodeInlines.h"
#include "CSSPropertyNames.h"
#include "CSSUnits.h"
#include "DOMRectReadOnly.h"
#include "DOMTokenList.h"
#include "DOMURL.h"
#include "Document.h"
#include "Editor.h"
#include "ElementInlines.h"
#include "EventNames.h"
#include "File.h"
#include "HTMLButtonElement.h"
#include "HTMLDivElement.h"
#include "HTMLElementTypeHelpers.h"
#include "HTMLImageElement.h"
#include "HTMLNames.h"
#include "HTMLStyleElement.h"
#include "ImageUtilities.h"
#include "JSHTMLAttachmentElement.h"
#include "LocalFrame.h"
#include "LocalizedStrings.h"
#include "Logging.h"
#include "MIMETypeRegistry.h"
#include "MouseEvent.h"
#include "NodeName.h"
#include "RenderAttachment.h"
#include "RenderObjectInlines.h"
#include "SVGCircleElement.h"
#include "SVGNames.h"
#include "SVGSVGElement.h"
#include "Settings.h"
#include "ShadowRoot.h"
#include "SharedBuffer.h"
#include "UserAgentStyleSheets.h"
#include <pal/FileSizeFormatter.h>
#include <unicode/ubidi.h>
#include <wtf/FileSystem.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/UUID.h>
#include <wtf/URLParser.h>
#include <wtf/text/MakeString.h>
#include <wtf/unicode/CharacterNames.h>

#if ENABLE(SERVICE_CONTROLS)
#include "ImageControlsMac.h"
#endif

#if PLATFORM(COCOA)
#include "UTIUtilities.h"
#endif

#include <JavaScriptCore/AbstractSlotVisitorInlines.h>
#include <JavaScriptCore/SlotVisitorInlines.h>

namespace WebCore {

WEBCORE_MAKE_NODE_ALLOCATED_IMPL(HTMLAttachmentElement);

using namespace HTMLNames;

#if PLATFORM(VISION)
constexpr float attachmentIconSize = 40;
#elif PLATFORM(IOS_FAMILY)
constexpr float attachmentIconSize = 72;
#else
constexpr float attachmentIconSize = 52;
#endif

#define DEFINE_STATIC_ATOM_STRING(name, literal) \
    static const AtomString& name() \
    { \
        static MainThreadNeverDestroyed<const AtomString> atom(literal); \
        return atom; \
    }

// FIXME: Remove after rdar://99228361 is fixed.
#define ATTACHMENT_LOG_DOCUMENT_TRAFFIC !RELEASE_LOG_DISABLED
#if ATTACHMENT_LOG_DOCUMENT_TRAFFIC
// Given a StackTrace, output one minimally-sized function identifier per line, so that more frames can fit in a log message.
static UTF8CString compactStackTrace(StackTrace& stackTrace)
{
    StringPrintStream stack;
    stackTrace.forEachFrame([&stack](int, void*, const char* fullName) {
        constexpr size_t maxWorkLength = 1023;
        auto name = StringView::fromLatin1(fullName ? fullName : "?").left(maxWorkLength);
        for (const auto& prefix : { "auto void "_s, "auto "_s }) {
            if (name.startsWith(prefix)) {
                name = name.substring(prefix.length());
                break;
            }
        }

        if (name.startsWith("decltype("_s)) {
            int depth = 1;
            for (unsigned i = "decltype("_s.length(); i < name.length(); ++i) {
                auto c = name[i];
                if (c == ')') {
                    if (!--depth) {
                        name = name.substring(i + 1);
                        if (name.startsWith(" "_s))
                            name = name.substring(" "_s.length());
                        break;
                    }
                } else if (c == '(')
                    ++depth;
            }
        }

        if (name.startsWith("std::"_s))
            return;

        for (const auto& prefix : { "WebCore::"_s, "WebKit::"_s, "IPC::"_s }) {
            if (name.startsWith(prefix)) {
                name = name.substring(prefix.length());
                break;
            }
        }

        for (unsigned i = 0; i < name.length(); ++i) {
            auto c = name[i];
            // If we find '(' first, assume it's the function parameter list, drop it and whatever follows.
            if (c == '(') {
                name = name.left(i);
                break;
            }
            // If we find '[' first, assume it's an Objective C method call, keep everything.
            if (c == '[')
                break;
        }

        constexpr unsigned maxLen = 48;
        name = name.left(maxLen);

        stack.print("\n> "_s, name);
    });
    return stack.toUTF8CString();
}
#endif // ATTACHMENT_LOG_DOCUMENT_TRAFFIC

HTMLAttachmentElement::HTMLAttachmentElement(const QualifiedName& tagName, Document& document)
    : HTMLElement(tagName, document)
{
    ASSERT(hasTagName(attachmentTag));
}

HTMLAttachmentElement::~HTMLAttachmentElement() = default;

HTMLAttachmentElement& HTMLAttachmentElement::create(const QualifiedName& tagName, Document& document)
{
    GCKeepAliveRef attachment = *new HTMLAttachmentElement(tagName, document);
    if (document.settings().attachmentWideLayoutEnabled()) {
        ASSERT(attachment->m_implementation == Implementation::NarrowLayout);
        ASSERT(!attachment->renderer()); // Switch to wide-layout style *must* be done before renderer is created!
        attachment->m_implementation = document.settings().attachmentInlineProgressEnabled() ? Implementation::WideInlineProgressLayout : Implementation::WideLayout;
        attachment->ensureUserAgentShadowRoot();
    }
    return attachment;
}

void HTMLAttachmentElement::didAddUserAgentShadowRoot(ShadowRoot& root)
{
    if (isWideLayout())
        ensureWideLayoutShadowTree(root);
}

DEFINE_STATIC_ATOM_STRING(attachmentContainerIdentifier, "attachment-container"_s)
DEFINE_STATIC_ATOM_STRING(attachmentBackgroundIdentifier, "attachment-background"_s)
DEFINE_STATIC_ATOM_STRING(attachmentPreviewAreaIdentifier, "attachment-preview-area"_s)
DEFINE_STATIC_ATOM_STRING(attachmentPlaceholderIdentifier, "attachment-placeholder"_s)
DEFINE_STATIC_ATOM_STRING(attachmentIconIdentifier, "attachment-icon"_s)
DEFINE_STATIC_ATOM_STRING(attachmentDownloadIconIdentifier, "attachment-download-icon"_s)
DEFINE_STATIC_ATOM_STRING(attachmentProgressIdentifier, "attachment-progress"_s)
DEFINE_STATIC_ATOM_STRING(attachmentProgressCSSProperty, "--progress"_s)
DEFINE_STATIC_ATOM_STRING(attachmentInformationAreaIdentifier, "attachment-information-area"_s)
DEFINE_STATIC_ATOM_STRING(attachmentInformationBlockIdentifier, "attachment-information-block"_s)
DEFINE_STATIC_ATOM_STRING(attachmentActionIdentifier, "attachment-action"_s)
DEFINE_STATIC_ATOM_STRING(attachmentTitleIdentifier, "attachment-title"_s)
DEFINE_STATIC_ATOM_STRING(attachmentSubtitleIdentifier, "attachment-subtitle"_s)
DEFINE_STATIC_ATOM_STRING(attachmentSaveAreaIdentifier, "attachment-save-area"_s)
DEFINE_STATIC_ATOM_STRING(attachmentSaveButtonIdentifier, "attachment-save-button"_s)
DEFINE_STATIC_ATOM_STRING(attachmentPressedOverlayIdentifier, "attachment-pressed-overlay"_s)
DEFINE_STATIC_ATOM_STRING(attachmentIconScaleIdentifier, "attachment-icon-scale"_s)
DEFINE_STATIC_ATOM_STRING(attachmentIconPopIdentifier, "attachment-icon-pop"_s)
DEFINE_STATIC_ATOM_STRING(attachmentProgressTrackIdentifier, "attachment-progress-track"_s)
DEFINE_STATIC_ATOM_STRING(attachmentProgressBarIdentifier, "attachment-progress-bar"_s)
DEFINE_STATIC_ATOM_STRING(attachmentProgressActionIdentifier, "attachment-progress-action"_s)
DEFINE_STATIC_ATOM_STRING(attachmentProgressActionEntranceIdentifier, "attachment-progress-action-entrance"_s)
DEFINE_STATIC_ATOM_STRING(attachmentProgressActionPulseIdentifier, "attachment-progress-action-pulse"_s)
DEFINE_STATIC_ATOM_STRING(attachmentSaveButtonBackgroundIdentifier, "attachment-save-button-background"_s)
DEFINE_STATIC_ATOM_STRING(attachmentSaveButtonGlyphIdentifier, "attachment-save-button-glyph"_s)
DEFINE_STATIC_ATOM_STRING(attachmentIconSizeProperty, "--icon-size"_s)
DEFINE_STATIC_ATOM_STRING(saveAtom, "save"_s)

String HTMLAttachmentElement::shadowUserAgentStyleSheetText()
{
    static MainThreadNeverDestroyed<const String> shadowStyle(StringImpl::createWithoutCopying(attachmentElementShadowUserAgentStyleSheet));
    return shadowStyle;
}

String HTMLAttachmentElement::inlineProgressShadowUserAgentStyleSheetText()
{
    static MainThreadNeverDestroyed<const String> shadowStyle(StringImpl::createWithoutCopying(attachmentElementInlineProgressShadowUserAgentStyleSheet));
    return shadowStyle;
}

class AttachmentImageEventsListener final : public EventListener {
public:
    static void addToImageForAttachment(HTMLImageElement& image, HTMLAttachmentElement& attachment)
    {
        auto listener = create(attachment);
        image.addEventListener(eventNames().loadEvent, listener);
        image.addEventListener(eventNames().errorEvent, listener);
    }

    void handleEvent(ScriptExecutionContext&, Event& event) final
    {
        const auto& type = event.type();
        if (type == eventNames().loadEvent || type == eventNames().errorEvent)
            Ref { *m_attachment }->dispatchEvent(Event::create(type, Event::CanBubble::No, Event::IsCancelable::No));
        else
            ASSERT_NOT_REACHED();
    }

private:
    explicit AttachmentImageEventsListener(HTMLAttachmentElement& attachment)
        : EventListener(CPPEventListenerType)
        , m_attachment(attachment)
    {
    }

    NODELETE static Ref<AttachmentImageEventsListener> create(HTMLAttachmentElement& attachment) { return adoptRef(*new AttachmentImageEventsListener(attachment)); }

    WeakPtr<HTMLAttachmentElement, WeakPtrImplWithEventTargetData> m_attachment;
};

template <typename ElementType>
static Ref<ElementType> createContainedElement(HTMLElement& container, const AtomString& id, String&& textContent = { })
{
    Ref<ElementType> element = ElementType::create(protect(container.document()));
    element->setIdAttribute(id);
    if (!textContent.isEmpty())
        element->setTextContent(WTF::move(textContent));
    container.appendChild(element);
    return element;
}

void HTMLAttachmentElement::ensureWideLayoutShadowTree(ShadowRoot& root)
{
    ASSERT(isWideLayout());
    if (m_titleElement)
        return;

    bool usesInlineProgress = this->usesInlineProgress();

    GCKeepAliveRef document = this->document();
    Ref style = HTMLStyleElement::create(HTMLNames::styleTag, document, false);
    style->setTextContent(usesInlineProgress ? inlineProgressShadowUserAgentStyleSheetText() : shadowUserAgentStyleSheetText());
    root.appendChild(WTF::move(style));

    m_containerElement.set(*this, HTMLDivElement::create(document));
    m_containerElement->setIdAttribute(attachmentContainerIdentifier());
    m_containerElement->setInlineStyleCustomProperty(attachmentIconSizeProperty(), makeString(attachmentIconSize, "px"_s));
    root.appendChild(*m_containerElement);

    Ref background = createContainedElement<HTMLDivElement>(*m_containerElement, attachmentBackgroundIdentifier());
    if (usesInlineProgress)
        createContainedElement<HTMLDivElement>(background, attachmentPressedOverlayIdentifier());

    Ref previewArea = createContainedElement<HTMLDivElement>(background, attachmentPreviewAreaIdentifier());

    if (usesInlineProgress) {
        // The icon is wrapped twice so that the completion "pop" can run two scale transitions with different timing.
        Ref iconScale = createContainedElement<HTMLDivElement>(previewArea, attachmentIconScaleIdentifier());
        Ref iconPop = createContainedElement<HTMLDivElement>(iconScale, attachmentIconPopIdentifier());
        m_downloadImageElement.set(*this, createContainedElement<HTMLImageElement>(iconPop, attachmentDownloadIconIdentifier()));
        m_downloadImageElement->setAttributeWithoutSynchronization(HTMLNames::aria_hiddenAttr, trueAtom());
        m_imageElement.set(*this, createContainedElement<HTMLImageElement>(iconPop, attachmentIconIdentifier()));
    } else
        m_imageElement.set(*this, createContainedElement<HTMLImageElement>(previewArea, attachmentIconIdentifier()));
    AttachmentImageEventsListener::addToImageForAttachment(*m_imageElement, *this);
    updateImage(m_icon);

    m_placeholderElement.set(*this, createContainedElement<HTMLDivElement>(previewArea, attachmentPlaceholderIdentifier()));

    m_progressElement.set(*this, createContainedElement<HTMLDivElement>(previewArea, attachmentProgressIdentifier()));
    if (usesInlineProgress) {
        GCKeepAliveRef progressRing = SVGSVGElement::create(document);
        progressRing->setAttributeWithoutSynchronization(SVGNames::viewBoxAttr, "0 0 101 101"_s);
        progressRing->setAttributeWithoutSynchronization(HTMLNames::aria_hiddenAttr, trueAtom());
        m_progressElement->appendChild(progressRing);
        for (auto& identifier : { attachmentProgressTrackIdentifier(), attachmentProgressBarIdentifier() }) {
            GCKeepAliveRef circle = SVGCircleElement::create(SVGNames::circleTag, document);
            circle->setIdAttribute(identifier);
            circle->setAttributeWithoutSynchronization(SVGNames::cxAttr, "50.5"_s);
            circle->setAttributeWithoutSynchronization(SVGNames::cyAttr, "50.5"_s);
            circle->setAttributeWithoutSynchronization(SVGNames::rAttr, "45.5"_s);
            circle->setAttributeWithoutSynchronization(SVGNames::pathLengthAttr, "100"_s);
            progressRing->appendChild(circle);
        }
    }

    Ref informationArea = createContainedElement<HTMLDivElement>(background, attachmentInformationAreaIdentifier());

    m_informationBlock.set(*this, createContainedElement<HTMLDivElement>(informationArea, attachmentInformationBlockIdentifier()));

    m_actionTextElement.set(*this, createContainedElement<HTMLDivElement>(*m_informationBlock, attachmentActionIdentifier(), String { attachmentActionForDisplay() }));
    m_actionTextElement->setAttributeWithoutSynchronization(HTMLNames::dirAttr, autoAtom());

    if (usesInlineProgress) {
        Ref progressAction = createContainedElement<HTMLDivElement>(*m_informationBlock, attachmentProgressActionIdentifier());
        progressAction->setAttributeWithoutSynchronization(HTMLNames::dirAttr, autoAtom());
        Ref progressActionEntrance = createContainedElement<HTMLDivElement>(progressAction, attachmentProgressActionEntranceIdentifier());
        createContainedElement<HTMLDivElement>(progressActionEntrance, attachmentProgressActionPulseIdentifier(), attachmentDownloadingText());
    }

    m_titleElement.set(*this, createContainedElement<HTMLDivElement>(*m_informationBlock, attachmentTitleIdentifier(), String { attachmentTitleForDisplay() }));
    m_titleElement->setAttributeWithoutSynchronization(HTMLNames::dirAttr, autoAtom());

    m_subtitleElement.set(*this, createContainedElement<HTMLDivElement>(*m_informationBlock, attachmentSubtitleIdentifier(), String { attachmentSubtitleForDisplay() }));
    m_subtitleElement->setAttributeWithoutSynchronization(HTMLNames::dirAttr, autoAtom());

    updateProgress(attributeWithoutSynchronization(progressAttr));
    updateSaveButton(!attributeWithoutSynchronization(saveAttr).isNull());
}

DEFINE_STATIC_ATOM_STRING(attachmentClassHasSelection, "attachment-has-selection"_s)
DEFINE_STATIC_ATOM_STRING(attachmentClassSelectionContinuesLeft, "attachment-selection-continues-left"_s)
DEFINE_STATIC_ATOM_STRING(attachmentClassSelectionContinuesRight, "attachment-selection-continues-right"_s)

void HTMLAttachmentElement::addSelectionClasses(HighlightState state)
{
    if (RefPtr container = m_containerElement.copyRef()) {
        Ref classList = container->classList();
        auto set = [&](bool add, const AtomString& className) {
            if (add)
                classList->add(className);
            else
                classList->remove(className);
        };
        auto setSelection = [&](bool selected) {
            set(selected, attachmentClassHasSelection());
        };
        auto continuesLeft = [&](bool continues) {
            set(continues, attachmentClassSelectionContinuesLeft());
        };
        auto continuesRight = [&](bool continues) {
            set(continues, attachmentClassSelectionContinuesRight());
        };

        switch (state) {
        case HighlightState::None:   setSelection(false); continuesLeft(false); continuesRight(false); break;
        case HighlightState::Start:  setSelection(true);  continuesLeft(false); continuesRight(true);  break;
        case HighlightState::Inside: setSelection(true);  continuesLeft(true);  continuesRight(true);  break;
        case HighlightState::End:    setSelection(true);  continuesLeft(true);  continuesRight(false); break;
        case HighlightState::Both:   setSelection(true);  continuesLeft(false); continuesRight(false); break;
        }
    }
}

class AttachmentSaveEventListener final : public EventListener {
public:
    NODELETE static Ref<AttachmentSaveEventListener> create(HTMLAttachmentElement& attachment) { return adoptRef(*new AttachmentSaveEventListener(attachment)); }

    void handleEvent(ScriptExecutionContext&, Event& event) final
    {
        if (isAnyClick(event)) {
            auto& mouseEvent = downcast<MouseEvent>(event);
            auto copiedEvent = MouseEvent::create(saveAtom(), Event::CanBubble::No, Event::IsCancelable::No, Event::IsComposed::No, MonotonicTime::now(),
                mouseEvent.view(), mouseEvent.detail(), mouseEvent.screenX(), mouseEvent.screenY(), mouseEvent.clientX(), mouseEvent.clientY(),
                mouseEvent.modifierKeys(), mouseEvent.button(), mouseEvent.buttons(), mouseEvent.syntheticClickType(), nullptr);

            event.preventDefault();
            event.stopPropagation();
            event.stopImmediatePropagation();

            Ref { *m_attachment }->dispatchEvent(copiedEvent);
        } else
            ASSERT_NOT_REACHED();
    }

private:
    explicit AttachmentSaveEventListener(HTMLAttachmentElement& attachment)
        : EventListener(CPPEventListenerType)
        , m_attachment(attachment)
    {
    }

    WeakPtr<HTMLAttachmentElement, WeakPtrImplWithEventTargetData> m_attachment;
};

DEFINE_STATIC_ATOM_STRING(attachmentClassIdle, "attachment-idle"_s)
DEFINE_STATIC_ATOM_STRING(attachmentClassDownloading, "attachment-downloading"_s)
DEFINE_STATIC_ATOM_STRING(attachmentClassComplete, "attachment-complete"_s)
DEFINE_STATIC_ATOM_STRING(attachmentClassIndeterminate, "attachment-indeterminate"_s)
DEFINE_STATIC_ATOM_STRING(attachmentClassWasIndeterminate, "attachment-was-indeterminate"_s)
DEFINE_STATIC_ATOM_STRING(attachmentClassCanSave, "attachment-can-save"_s)

#undef DEFINE_STATIC_ATOM_STRING

struct AttachmentProgress {
    enum class Kind : uint8_t { None, NotStarted, Determinate, Indeterminate };

    static AttachmentProgress parse(const AtomString& attributeValue)
    {
        // "indeterminate" means downloading with unknown progress (only shown by WideInlineProgressLayout).
        if (equalLettersIgnoringASCIICase(attributeValue, "indeterminate"_s))
            return { Kind::Indeterminate, 0 };

        // Anything else that isn't a number, including no attribute, means there is nothing to download.
        bool isValid = false;
        float value = attributeValue.toFloat(&isValid);
        if (!isValid || !std::isfinite(value))
            return { Kind::None, 0 };

        // "0" means the file isn't downloaded yet.
        if (!value)
            return { Kind::NotStarted, 0 };

        // A number above 0 is the fraction downloaded.
        return { Kind::Determinate, std::clamp(value, 0.0f, 1.0f) };
    }

    Kind kind;
    float value;
};

void HTMLAttachmentElement::updateProgress(const AtomString& attributeValue)
{
    if (!m_progressElement)
        return;

    auto progress = AttachmentProgress::parse(attributeValue);
    using Kind = AttachmentProgress::Kind;

    if (usesInlineProgress()) {
        // An action (e.g. "Tap to Download") without progress also means the file isn't downloaded yet.
        if (progress.kind == Kind::None && !m_inlineProgressHasStartedDownload && !attributeWithoutSynchronization(actionAttr).isEmpty())
            progress.kind = Kind::NotStarted;

        using enum InlineProgressState;
        auto& state = m_inlineProgressState;
        switch (progress.kind) {
        case Kind::NotStarted:
            state = Idle;
            m_inlineProgressHasStartedDownload = false;
            m_inlineProgressWasIndeterminate = false;
            break;
        case Kind::Determinate:
        case Kind::Indeterminate:
            if (state != Downloading) {
                state = Downloading;
                m_inlineProgressHasStartedDownload = true;
                m_inlineProgressWasIndeterminate = false;
            }
            if (progress.kind == Kind::Indeterminate)
                m_inlineProgressWasIndeterminate = true;
            break;
        case Kind::None:
            state = Complete;
            break;
        }

        Ref classList = m_containerElement->classList();
        classList->toggle(attachmentClassIdle(), state == Idle);
        classList->toggle(attachmentClassDownloading(), state == Downloading);
        classList->toggle(attachmentClassComplete(), state == Complete);
        classList->toggle(attachmentClassIndeterminate(), progress.kind == Kind::Indeterminate);
        classList->toggle(attachmentClassWasIndeterminate(), m_inlineProgressWasIndeterminate);

        if (progress.kind != Kind::None)
            m_progressElement->setInlineStyleCustomProperty(attachmentProgressCSSProperty(), String::number(progress.value));
        return;
    }

    switch (progress.kind) {
    case Kind::NotStarted:
        m_imageElement->setInlineStyleProperty(CSSPropertyID::Display, CSSValueID::None);
        m_placeholderElement->removeInlineStyleProperty(CSSPropertyID::Display);
        m_progressElement->setInlineStyleProperty(CSSPropertyID::Display, CSSValueID::None);
        m_progressElement->removeInlineStyleCustomProperty(attachmentProgressCSSProperty());
        return;
    case Kind::Determinate:
        m_imageElement->setInlineStyleProperty(CSSPropertyID::Display, CSSValueID::None);
        m_placeholderElement->setInlineStyleProperty(CSSPropertyID::Display, CSSValueID::None);
        m_progressElement->removeInlineStyleProperty(CSSPropertyID::Display);
        m_progressElement->setInlineStyleCustomProperty(attachmentProgressCSSProperty(), String::number(progress.value));
        return;
    case Kind::None:
    case Kind::Indeterminate:
        m_imageElement->removeInlineStyleProperty(CSSPropertyID::Display);
        m_placeholderElement->setInlineStyleProperty(CSSPropertyID::Display, CSSValueID::None);
        m_progressElement->setInlineStyleProperty(CSSPropertyID::Display, CSSValueID::None);
        m_progressElement->removeInlineStyleCustomProperty(attachmentProgressCSSProperty());
        return;
    }
}

void HTMLAttachmentElement::updateSaveButton(bool show)
{
    // With inline progress, the save button stays in the tree so that the text doesn't reflow when it appears, and the
    // save attribute only changes its visibility.
    bool usesInlineProgress = this->usesInlineProgress();
    if (usesInlineProgress && m_containerElement) {
        Ref classList = m_containerElement->classList();
        classList->toggle(attachmentClassCanSave(), show);
    }

    if (!show && !usesInlineProgress) {
        if (m_saveButton) {
            m_informationBlock->removeChild(Ref { *m_saveArea });
            m_saveButton.clear(*this);
            m_saveArea.clear(*this);
        }
        return;
    }

    if (!m_saveButton && m_titleElement) {
        Ref saveArea = createContainedElement<HTMLDivElement>(*m_informationBlock, attachmentSaveAreaIdentifier());
        m_saveArea.set(*this, saveArea.copyRef());

        Ref saveButton = createContainedElement<HTMLButtonElement>(saveArea, attachmentSaveButtonIdentifier());
        m_saveButton.set(*this, saveButton.copyRef());
        saveButton->addEventListener(eventNames().clickEvent, AttachmentSaveEventListener::create(*this));
        saveButton->addEventListener(eventNames().auxclickEvent, AttachmentSaveEventListener::create(*this));

        if (usesInlineProgress) {
            createContainedElement<HTMLDivElement>(saveButton, attachmentSaveButtonBackgroundIdentifier());
            createContainedElement<HTMLDivElement>(saveButton, attachmentSaveButtonGlyphIdentifier());
        }
    }
}

DOMRectReadOnly* HTMLAttachmentElement::saveButtonClientRect() const
{
    RefPtr saveButton = m_saveButton.copyRef();
    if (!saveButton)
        return nullptr;

    if (usesInlineProgress() && !hasAttributeWithoutSynchronization(saveAttr))
        return nullptr;

    bool unusedIsReplaced;
    auto rect = saveButton->pixelSnappedAbsoluteBoundingRect(&unusedIsReplaced);
    m_saveButtonClientRect = DOMRectReadOnly::create(rect.x(), rect.y(), rect.width(), rect.height());
    return m_saveButtonClientRect.get();
}

HTMLElement* HTMLAttachmentElement::wideLayoutImageElement() const
{
    return m_imageElement.get();
}

RenderPtr<RenderElement> HTMLAttachmentElement::createElementRenderer(UniqueRef<Style::ComputedStyle>&& style, const RenderTreePosition&)
{
    return createRenderer<RenderAttachment>(*this, WTF::move(style));
}

void HTMLAttachmentElement::invalidateRendering()
{
    if (CheckedPtr renderer = this->renderer()) {
        renderer->setNeedsLayout();
        renderer->repaint();
    }
}

String HTMLAttachmentElement::getAttachmentIdentifier(HTMLElement& element)
{
    RefPtr attachmentAssociatedElement = element.asAttachmentAssociatedElement();
    if (!attachmentAssociatedElement)
        return nullString();

    if (auto* attachment = attachmentAssociatedElement->attachmentElement())
        return attachment->uniqueIdentifier();

    GCKeepAliveRef document = element.document();
    Ref attachment = create(HTMLNames::attachmentTag, document);
    auto identifier = attachment->ensureUniqueIdentifier();

    document->registerAttachmentIdentifier(identifier, *attachmentAssociatedElement);
    attachmentAssociatedElement->setAttachmentElement(WTF::move(attachment));

    return identifier;
}

void HTMLAttachmentElement::copyNonAttributePropertiesFromElement(const Element& source)
{
    m_uniqueIdentifier = downcast<HTMLAttachmentElement>(source).uniqueIdentifier();
    HTMLElement::copyNonAttributePropertiesFromElement(source);
}

URL HTMLAttachmentElement::archiveResourceURL(const String& identifier)
{
    auto resourceURL = URL({ }, "applewebdata://attachment/"_s);
    resourceURL.setPath(identifier);
    return resourceURL;
}

File* HTMLAttachmentElement::file() const
{
    return m_file.get();
}

URL HTMLAttachmentElement::blobURL() const
{
    return { { }, attributeWithoutSynchronization(HTMLNames::webkitattachmentbloburlAttr).string() };
}

void HTMLAttachmentElement::setFile(RefPtr<File>&& file, UpdateDisplayAttributes updateAttributes)
{
    m_file = WTF::move(file);

    if (updateAttributes == UpdateDisplayAttributes::Yes) {
        if (m_file) {
            setAttributeWithoutSynchronization(HTMLNames::titleAttr, AtomString { m_file->name() });
            setAttributeWithoutSynchronization(subtitleAttr, PAL::fileSizeDescription(protect(m_file)->size()));
            setAttributeWithoutSynchronization(HTMLNames::typeAttr, AtomString { m_file->type() });
        } else {
            removeAttribute(HTMLNames::titleAttr);
            removeAttribute(HTMLNames::subtitleAttr);
            removeAttribute(HTMLNames::typeAttr);
        }
    }

    setNeedsIconRequest();
    invalidateRendering();
}

#if ATTACHMENT_LOG_DOCUMENT_TRAFFIC
class AttachmentEvent {
public:
    NODELETE uintptr_t attachment() const { return m_attachment; }
    NODELETE uintptr_t document() const { return m_document; }
    NODELETE String uniqueIdentifier() const { return m_uniqueIdentifier; }
    NODELETE WTF::MonotonicTime time() const { return m_time; }
    NODELETE StackTrace& stackTrace() const { return *m_stackTrace; }

    void capture(const HTMLAttachmentElement& a, WTF::MonotonicTime t)
    {
        m_attachment = reinterpret_cast<uintptr_t>(&a);
        m_document = reinterpret_cast<uintptr_t>(&a.document());
        m_uniqueIdentifier = a.uniqueIdentifier();
        ASSERT(!!t);
        m_time = t;
        m_stackTrace = StackTrace::captureStackTrace(64);
    }

    void reset()
    {
        m_attachment = 0;
        m_stackTrace = 0;
    }

    NODELETE explicit operator bool() const
    {
        ASSERT(!m_attachment == !m_stackTrace);
        return !!m_attachment;
    }

private:
    uintptr_t m_attachment { };
    uintptr_t m_document { };
    String m_uniqueIdentifier;
    WTF::MonotonicTime m_time;
    std::unique_ptr<StackTrace> m_stackTrace;
};

static AttachmentEvent& lastInsertionInDocument()
{
    IGNORE_CLANG_WARNINGS_BEGIN("exit-time-destructors")
    static AttachmentEvent event;
    IGNORE_CLANG_WARNINGS_END
    return event;
}

static AttachmentEvent& lastRemovalFromDocument()
{
    IGNORE_CLANG_WARNINGS_BEGIN("exit-time-destructors")
    static AttachmentEvent event;
    IGNORE_CLANG_WARNINGS_END
    return event;
}

static bool shouldMonitorDocumentTraffic(Document& document)
{
    static constexpr auto sequenceMaxTime = 1_s .seconds();
    return document.monotonicTimestamp() < sequenceMaxTime;
}
#endif // ATTACHMENT_LOG_DOCUMENT_TRAFFIC

Node::NeedsPostConnectionSteps HTMLAttachmentElement::insertionSteps(InsertionType type, ContainerNode& ancestor)
{
    auto result = HTMLElement::insertionSteps(type, ancestor);
    if (isWideLayout()) {
        double margin = usesInlineProgress() ? 2 : 1;
        setInlineStyleProperty(CSSPropertyID::MarginLeft, margin, CSSUnitType::Px);
        setInlineStyleProperty(CSSPropertyID::MarginRight, margin, CSSUnitType::Px);
        setInlineStyleProperty(CSSPropertyID::MarginTop, margin, CSSUnitType::Px);
        setInlineStyleProperty(CSSPropertyID::MarginBottom, margin, CSSUnitType::Px);
    }

    auto& document = this->document();
#if ATTACHMENT_LOG_DOCUMENT_TRAFFIC
    if (type.connectedToDocument && shouldMonitorDocumentTraffic(document)) {
        auto& lastInsertion = lastInsertionInDocument();
        auto& lastRemoval = lastRemovalFromDocument();
        auto now = WTF::MonotonicTime::now();
        if (lastInsertion && lastRemoval && lastRemoval.attachment() != reinterpret_cast<uintptr_t>(this) && lastRemoval.document() == reinterpret_cast<uintptr_t>(&document)) {
            RELEASE_LOG(Editing, "HTMLAttachmentElement - quick insert(A)-remove(A)-insert(B) within %fs of the first document[%p] load, stacks below:", document.monotonicTimestamp(), reinterpret_cast<const void*>(lastRemoval.document()));
            RELEASE_LOG(Editing, "HTMLAttachmentElement[%p uuid=%s] - 1st insertion %fms ago:%s", reinterpret_cast<const void*>(lastInsertion.attachment()), makeUTF8CString(lastInsertion.uniqueIdentifier()), (now - lastInsertion.time()).milliseconds(), compactStackTrace(lastInsertion.stackTrace()));
            lastInsertion.reset();
            RELEASE_LOG(Editing, "HTMLAttachmentElement[%p uuid=%s] - removal %fms ago:%s", reinterpret_cast<const void*>(lastRemoval.attachment()), makeUTF8CString(lastRemoval.uniqueIdentifier()), (now - lastRemoval.time()).milliseconds(), compactStackTrace(lastRemoval.stackTrace()));
            lastRemoval.reset();
            lastInsertion.capture(*this, now);
            RELEASE_LOG(Editing, "HTMLAttachmentElement[%p uuid=%s] - 2nd insertion:%s", reinterpret_cast<const void*>(lastInsertion.attachment()), makeUTF8CString(lastInsertion.uniqueIdentifier()), compactStackTrace(lastInsertion.stackTrace()));
        } else {
            lastInsertion.capture(*this, now);
            lastRemoval.reset();
        }
    }
#endif // ATTACHMENT_LOG_DOCUMENT_TRAFFIC

    if (type.connectedToDocument)
        document.didInsertAttachmentElement(*this);
    return result;
}

void HTMLAttachmentElement::removingSteps(RemovalType type, ContainerNode& ancestor)
{
    HTMLElement::removingSteps(type, ancestor);

    auto& document = this->document();
#if ATTACHMENT_LOG_DOCUMENT_TRAFFIC
    if (type.disconnectedFromDocument && shouldMonitorDocumentTraffic(document)) {
        if (auto& lastInsertion = lastInsertionInDocument(); lastInsertion && lastInsertion.attachment() == reinterpret_cast<uintptr_t>(this))
            lastRemovalFromDocument().capture(*this, WTF::MonotonicTime::now());
    }
#endif // ATTACHMENT_LOG_DOCUMENT_TRAFFIC

    if (type.disconnectedFromDocument)
        document.didRemoveAttachmentElement(*this);
}

String HTMLAttachmentElement::ensureUniqueIdentifier()
{
    if (m_uniqueIdentifier.isEmpty())
        m_uniqueIdentifier = createVersion4UUIDString();
    return m_uniqueIdentifier;
}

void HTMLAttachmentElement::setUniqueIdentifier(const String& uniqueIdentifier)
{
    if (m_uniqueIdentifier == uniqueIdentifier)
        return;

    m_uniqueIdentifier = uniqueIdentifier;

    if (RefPtr associatedElement = this->associatedElement())
        associatedElement->didUpdateAttachmentIdentifier();
}

AttachmentAssociatedElement* HTMLAttachmentElement::associatedElement() const
{
    if (auto* host = shadowHost())
        return host->asAttachmentAssociatedElement();
    return nullptr;
}

AttachmentAssociatedElementType HTMLAttachmentElement::associatedElementType() const
{
    if (RefPtr associatedElement = this->associatedElement())
        return associatedElement->attachmentAssociatedElementType();

    return AttachmentAssociatedElementType::None;
}

void HTMLAttachmentElement::attributeChanged(const QualifiedName& name, const AtomString& oldValue, const AtomString& newValue, AttributeModificationReason attributeModificationReason)
{
    switch (name.nodeName()) {
    case AttributeNames::actionAttr:
    case AttributeNames::subtitleAttr:
    case AttributeNames::titleAttr:
    case AttributeNames::typeAttr:
        invalidateRendering();
        break;
    case AttributeNames::progressAttr:
        if (m_implementation == Implementation::NarrowLayout)
            invalidateRendering();
        break;
    default:
        break;
    }

    HTMLElement::attributeChanged(name, oldValue, newValue, attributeModificationReason);

    switch (name.nodeName()) {
    case AttributeNames::actionAttr:
        if (m_actionTextElement)
            m_actionTextElement->setTextContent(String(attachmentActionForDisplay()));
        if (usesInlineProgress())
            updateProgress(attributeWithoutSynchronization(progressAttr));
        break;
    case AttributeNames::titleAttr:
        if (m_titleElement)
            m_titleElement->setTextContent(attachmentTitleForDisplay());
        setNeedsIconRequest();
        break;
    case AttributeNames::subtitleAttr:
        if (m_subtitleElement)
            m_subtitleElement->setTextContent(String(attachmentSubtitleForDisplay()));
        break;
    case AttributeNames::progressAttr:
        updateProgress(newValue);
        break;
    case AttributeNames::saveAttr:
        updateSaveButton(!newValue.isNull());
        break;
    case AttributeNames::typeAttr:
#if ENABLE(SERVICE_CONTROLS)
        if (attachmentType() == "application/pdf"_s) {
            setImageMenuEnabled(true);
            ImageControlsMac::updateImageControls(*this);
        }
#endif
        setNeedsIconRequest();
        break;
    default:
        break;
    }
}

String HTMLAttachmentElement::attachmentTitle() const
{
    auto& title = attributeWithoutSynchronization(titleAttr);
    if (!title.isEmpty())
        return title;
    return m_file ? m_file->name() : String();
}

const AtomString& HTMLAttachmentElement::attachmentSubtitle() const
{
    return attributeWithoutSynchronization(subtitleAttr);
}

const AtomString& HTMLAttachmentElement::attachmentActionForDisplay() const
{
    return attributeWithoutSynchronization(actionAttr);
}

String HTMLAttachmentElement::attachmentTitleForDisplay() const
{
    auto title = attachmentTitle();
    auto indexOfLastDot = title.reverseFind('.');
    if (indexOfLastDot == notFound)
        return title;

    auto filename = StringView(title).left(indexOfLastDot);
    auto extension = StringView(title).substring(indexOfLastDot);

    if (isWideLayout() && !filename.is8Bit() && ubidi_getBaseDirection(filename.span16().data(), filename.length()) == UBIDI_RTL) {
        // The filename is deemed RTL, it should be exposed as RTL overall, but keeping the extension to the right.
        return makeString(
            rightToLeftMark, // Make this whole text appear as RTL, the element's `dir="auto"` will right-align and put ellipsis on the left (if needed)
            leftToRightIsolate, // Isolate the filename+extension, and force LTR to ensure that the extension always stays on the right.
            firstStrongIsolate, // Isolate the filename.
            filename, // Note: The filename contains its own bidi characters.
            popDirectionalIsolate, // End isolation of the filename.
            zeroWidthSpace, // Add a preferred breakpoint before the extension when word-wrapping (so the extension doesn't get split).
            extension,
            popDirectionalIsolate // And end the filename+extension LTR isolation.
        );
    }

    // Non-RTL or narrow layout: Keep the extension to the right, but the overall direction doesn't need to be exposed.
    return makeString(
        leftToRightMark, // Force LTR to ensure that the extension always stays on the right.
        firstStrongIsolate, // Isolate the filename.
        filename, // Note: The filename contains its own bidi characters.
        popDirectionalIsolate, // End isolation of the filename.
        zeroWidthSpace, // Add a preferred breakpoint before the extension when word-wrapping (so the extension doesn't get split).
        extension
    );
}

const AtomString& HTMLAttachmentElement::attachmentSubtitleForDisplay() const
{
    return attachmentSubtitle();
}

String HTMLAttachmentElement::attachmentType() const
{
    return attributeWithoutSynchronization(typeAttr);
}

String HTMLAttachmentElement::attachmentPath() const
{
    return attributeWithoutSynchronization(webkitattachmentpathAttr);
}

void HTMLAttachmentElement::updateAttributes(std::optional<uint64_t>&& newFileSize, const AtomString& newContentType, const AtomString& newFilename)
{
    RefPtr<HTMLImageElement> enclosingImage;
    if (RefPtr associatedElement = this->associatedElement())
        enclosingImage = dynamicDowncast<HTMLImageElement>(protect(associatedElement->asHTMLElement()));

    if (!newFilename.isNull()) {
        if (enclosingImage)
            enclosingImage->setAttributeWithoutSynchronization(HTMLNames::altAttr, newFilename);
        setAttributeWithoutSynchronization(HTMLNames::titleAttr, newFilename);
    } else {
        if (enclosingImage)
            enclosingImage->removeAttribute(HTMLNames::altAttr);
        removeAttribute(HTMLNames::titleAttr);
    }

    if (!newContentType.isNull())
        setAttributeWithoutSynchronization(HTMLNames::typeAttr, newContentType);
    else
        removeAttribute(HTMLNames::typeAttr);

    if (newFileSize)
        setAttributeWithoutSynchronization(subtitleAttr, PAL::fileSizeDescription(*newFileSize));
    else
        removeAttribute(subtitleAttr);

    setNeedsIconRequest();
    invalidateRendering();
}

static bool mimeTypeIsSuitableForInlineImageAttachment(const String& mimeType)
{
    return MIMETypeRegistry::isSupportedImageMIMEType(mimeType) || MIMETypeRegistry::isPDFMIMEType(mimeType);
}

void HTMLAttachmentElement::updateAssociatedElementWithData(const String& contentType, Ref<FragmentedSharedBuffer>&& buffer)
{
    if (buffer->isEmpty())
        return;

    RefPtr associatedElement = this->associatedElement();
    if (!associatedElement)
        return;

    String mimeType = contentType;
#if PLATFORM(COCOA)
    if (isDeclaredUTI(contentType))
        mimeType = MIMETypeFromUTI(contentType);
#endif

    if (!mimeTypeIsSuitableForInlineImageAttachment(mimeType))
        return;

    auto associatedElementType = associatedElement->attachmentAssociatedElementType();
    GCKeepAliveRef document = this->document();
    associatedElement->asHTMLElement().setAttributeWithoutSynchronization((associatedElementType == AttachmentAssociatedElementType::Source) ? HTMLNames::srcsetAttr : HTMLNames::srcAttr, AtomString { DOMURL::createObjectURL(document, Blob::create(document.ptr(), buffer->extractData(), mimeType)) });
}

bool HTMLAttachmentElement::updateImage(const AttachmentIcon& icon)
{
    if (!m_imageElement)
        return true;

    RefPtr downloadImage = m_downloadImageElement.copyRef();

    if (!icon.icon) {
        m_imageElement->removeAttribute(srcAttr);
        if (downloadImage)
            downloadImage->removeAttribute(srcAttr);
        return true;
    }

    auto iconData = encodeData(icon.icon, "image/png"_s);
    if (iconData.isEmpty())
        return false;

    GCKeepAliveRef document = this->document();
    auto createImageURL = [&document](Vector<uint8_t>&& data) {
        return AtomString { DOMURL::createObjectURL(document, Blob::create(document.ptr(), WTF::move(data), "image/png"_s)) };
    };

    auto iconURL = createImageURL(WTF::move(iconData));

    // Without a download icon (for example, if IconServices can't make one), show the icon itself during downloads.
    if (downloadImage) {
        auto downloadIconData = encodeData(icon.downloadIcon, "image/png"_s);
        downloadImage->setAttributeWithoutSynchronization(srcAttr, downloadIconData.isEmpty() ? iconURL : createImageURL(WTF::move(downloadIconData)));
    }

    dispatchEvent(Event::create(eventNames().loadeddataEvent, Event::CanBubble::No, Event::IsCancelable::No));
    m_imageElement->setAttributeWithoutSynchronization(srcAttr, iconURL);
    return true;
}

void HTMLAttachmentElement::updateIcon(AttachmentIcon&& icon)
{
    if (!icon.icon) {
        dispatchEvent(Event::create(eventNames().loadingerrorEvent, Event::CanBubble::No, Event::IsCancelable::No));
        return;
    }

    if (isWideLayout()) {
        if (!updateImage(icon)) {
            dispatchEvent(Event::create(eventNames().loadingerrorEvent, Event::CanBubble::No, Event::IsCancelable::No));
            return;
        }

        m_icon = WTF::move(icon);
        return;
    }

    m_icon = WTF::move(icon);
    invalidateRendering();
    dispatchEvent(Event::create(eventNames().loadEvent, Event::CanBubble::No, Event::IsCancelable::No));
}

void HTMLAttachmentElement::deviceScaleFactorChanged()
{
    setNeedsIconRequest();
    invalidateRendering();
}

void HTMLAttachmentElement::setNeedsIconRequest()
{
    m_needsIconRequest = true;
}

void HTMLAttachmentElement::requestWideLayoutIconIfNeeded()
{
    if (!m_needsIconRequest)
        return;

    if (!document().page() || !document().page()->attachmentElementClient())
        return;

    m_needsIconRequest = false;

    if (!m_imageElement)
        return;

// FIXME: Remove after rdar://136373445 is fixed.
#if PLATFORM(MAC)
    RELEASE_LOG(Editing, "HTMLAttachmentElement[uuid=%s] requestAttachmentIcon with type='%s'", makeUTF8CString(uniqueIdentifier()), makeUTF8CString(attachmentType()));
#endif

    dispatchEvent(Event::create(eventNames().beforeloadEvent, Event::CanBubble::No, Event::IsCancelable::No));
    requestIcon(*document().page()->attachmentElementClient(), FloatSize(attachmentIconSize, attachmentIconSize));
}

void HTMLAttachmentElement::requestIconIfNeededWithSize(const FloatSize& size)
{
    ASSERT(!isWideLayout());
    if (!m_needsIconRequest)
        return;

    if (!document().page() || !document().page()->attachmentElementClient())
        return;

    m_needsIconRequest = false;

    queueTaskToDispatchEvent(TaskSource::InternalAsyncTask, Event::create(eventNames().beforeloadEvent, Event::CanBubble::No, Event::IsCancelable::No));
    requestIcon(*document().page()->attachmentElementClient(), size);
}

void HTMLAttachmentElement::requestIcon(AttachmentElementClient& client, const FloatSize& size)
{
    String type = attachmentType();
    String fileExtension;
    if (RefPtr file = m_file) {
        fileExtension = FileSystem::pathExtension(file->name()).toString();
        if (type.isEmpty() && file->isDirectory())
            type = "public.folder"_s;
    }

    AttachmentIconRequest request {
        .identifier = uniqueIdentifier(),
        .contentType = WTF::move(type),
        .fileExtension = WTF::move(fileExtension),
        .title = attachmentTitle(),
        .size = size,
        .includeDownloadVariant = usesInlineProgress(),
    };

    auto requestID = ++m_latestIconRequestID;
    client.requestAttachmentIcon(WTF::move(request), [weakThis = WeakPtr { *this }, requestID](AttachmentIcon&& icon) {
        RefPtr protectedThis = weakThis;
        if (!protectedThis || protectedThis->m_latestIconRequestID != requestID)
            return;
        protectedThis->updateIcon(WTF::move(icon));
    });
}

#if ENABLE(SERVICE_CONTROLS)
bool HTMLAttachmentElement::childShouldCreateRenderer(const Node& child) const
{
    return hasShadowRootParent(child) && HTMLElement::childShouldCreateRenderer(child);
}
#endif

template<typename Visitor>
void HTMLAttachmentElement::visitGCMembers(Visitor& visitor) const
{
    HTMLElement::visitGCMembers(visitor);
    m_imageElement.visit(visitor, *this);
    m_downloadImageElement.visit(visitor, *this);
    m_containerElement.visit(visitor, *this);
    m_placeholderElement.visit(visitor, *this);
    m_progressElement.visit(visitor, *this);
    m_informationBlock.visit(visitor, *this);
    m_actionTextElement.visit(visitor, *this);
    m_titleElement.visit(visitor, *this);
    m_subtitleElement.visit(visitor, *this);
    m_saveArea.visit(visitor, *this);
    m_saveButton.visit(visitor, *this);
}

template void HTMLAttachmentElement::visitGCMembers(JSC::AbstractSlotVisitor&) const;
template void HTMLAttachmentElement::visitGCMembers(JSC::SlotVisitor&) const;

} // namespace WebCore

#endif // ENABLE(ATTACHMENT_ELEMENT)
