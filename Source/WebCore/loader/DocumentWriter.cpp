/*
 * Copyright (C) 2010. Adam Barth. All rights reserved.
 * Copyright (C) 2016-2025 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 *
 * 1.  Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer. 
 * 2.  Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in the
 *     documentation and/or other materials provided with the distribution. 
 * 3.  Neither the name of Apple Inc. ("Apple") nor the names of
 *     its contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission. 
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE AND ITS CONTRIBUTORS "AS IS" AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
 * WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 * DISCLAIMED. IN NO EVENT SHALL APPLE OR ITS CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
 * (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 * LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
 * ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF
 * THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "DocumentWriter.h"

#include "ContentSecurityPolicy.h"
#include "CrossOriginEmbedderPolicy.h"
#include "CrossOriginOpenerPolicy.h"
#include "DOMImplementation.h"
#include "DocumentInlines.h"
#include "DocumentIsolationPolicy.h"
#include "DocumentLoader.h"
#include "DocumentPage.h"
#include "DocumentView.h"
#include "FrameLoader.h"
#include "FrameLoaderStateMachine.h"
#include "HistoryController.h"
#include "HistoryItem.h"
#include "IntegrityPolicy.h"
#include "LocalDOMWindow.h"
#include "LocalFrame.h"
#include "LocalFrameInlines.h"
#include "LocalFrameLoaderClient.h"
#include "LocalFrameView.h"
#include "MIMETypeRegistry.h"
#include "Navigation.h"
#include "Page.h"
#include "PluginDocument.h"
#include "RawDataDocumentParser.h"
#include "ScriptController.h"
#include "ScriptableDocumentParser.h"
#include "SecurityOrigin.h"
#include "SecurityOriginPolicy.h"
#include "SecurityPolicy.h"
#include "SegmentedString.h"
#include "Settings.h"
#include "SinkDocument.h"
#include "TextResourceDecoder.h"
#include <wtf/Ref.h>

namespace WebCore {

static inline bool canReferToParentFrameEncoding(const LocalFrame* frame, const LocalFrame* parentFrame) 
{
    RefPtr document = frame->document();
    if (is<XMLDocument>(document))
        return false;
    return parentFrame && protect(protect(parentFrame->document())->securityOrigin())->isSameOriginDomain(protect(document->securityOrigin()));
}
    
// This is only called by ScriptController::executeIfJavaScriptURL
// and always contains the result of evaluating a javascript: url.
// This is the <iframe src="javascript:'html'"> case.
void DocumentWriter::replaceDocumentWithResultOfExecutingJavascriptURL(const String& source, Document* ownerDocument)
{
    Ref frame = *m_frame;
    frame->loader().stopAllLoaders();

    // If we are in the midst of changing the frame's document, don't execute script
    // that modifies the document further:
    if (frame->documentIsBeingReplaced())
        return;

    begin(protect(frame->document())->url(), true, ownerDocument);

    setEncoding("UTF-8"_s, IsEncodingUserChosen::No);

    // begin() might fire an unload event, which will result in a situation where no new document has been attached,
    // and the old document has been detached. Therefore, bail out if no document is attached.
    if (!frame->document())
        return;

    if (!source.isNull()) {
        if (!m_hasReceivedSomeData) {
            m_hasReceivedSomeData = true;
            protect(frame->document())->setCompatibilityMode(DocumentCompatibilityMode::NoQuirksMode);
        }

        if (RefPtr parser = frame->document()->parser())
            parser->appendBytes(*this, utf8Bytes(source));
    }

    end();
}

void DocumentWriter::clear()
{
    m_decoder = nullptr;
    m_hasReceivedSomeData = false;
    if (!m_encodingWasChosenByUser)
        m_encoding = String();
}

bool DocumentWriter::begin()
{
    return begin(URL());
}

Ref<Document> DocumentWriter::createDocument(const URL& url, std::optional<ScriptExecutionContextIdentifier> documentIdentifier)
{
    Ref frame = *m_frame;
    Ref frameLoader = frame->loader();

    auto useSinkDocument = [&]() {
#if ENABLE(PDF_PLUGIN)
        if (frameLoader->client().shouldUsePDFPlugin(m_mimeType, url.path()))
            return false;
#endif
#if PLATFORM(IOS_FAMILY)
        if (frame->isMainFrame())
            return true;

        return !frame->settings().useImageDocumentForSubframePDF();
#else
        return false;
#endif
    };

    if (MIMETypeRegistry::isPDFMIMEType(m_mimeType) && useSinkDocument())
        return SinkDocument::create(frame, url);

    if (!frameLoader->client().hasHTMLView())
        return Document::createNonRenderedPlaceholder(frame, url);

    return DOMImplementation::createDocument(m_mimeType, frame.ptr(), frame->settings(), url, documentIdentifier);
}

static void carryOverStickyActivation(FrameLoader& frameLoader, Document& newDocument, const LocalDOMWindow& previousWindow, const Document& previousDocument, bool isJavaScriptURLResult)
{
    RefPtr documentLoader = frameLoader.documentLoader();
    Ref previousOrigin = previousDocument.securityOrigin();

    if (isJavaScriptURLResult) {
        // The result of a javascript: URL gets a new document state in the entry the frame already
        // shows, with no load of its own, so record it on the document loader that entry belongs to.
        if (documentLoader && documentLoader->historyEntryDocumentState()) {
            auto initiatorOrigin = previousOrigin->data();
            if (auto& requester = documentLoader->triggeringAction().requester())
                initiatorOrigin = requester->securityOrigin->data();
            if (RefPtr currentItem = frameLoader.history().currentItem()) {
                currentItem->setInitiatorOrigin(initiatorOrigin);
                currentItem->setWasEverPopulatedViaCrossOriginRedirects(false);
            }
            documentLoader->setHistoryEntryDocumentState({ WTF::move(initiatorOrigin), false });
        }
        if (RefPtr newWindow = newDocument.window())
            newWindow->carryOverStickyActivationFromPreviousWindow(previousWindow, previousOrigin, { });
        return;
    }

    RefPtr newWindow = newDocument.window();
    if (!newWindow || !previousWindow.hasStickyActivation() || !documentLoader)
        return;

    newWindow->carryOverStickyActivationFromPreviousWindow(previousWindow, previousOrigin, {
        .documentWasCreatedViaCrossOriginRedirects = documentLoader->hasCrossOriginRedirect(),
        .isReload = isReloadNavigation(frameLoader.loadType(), *documentLoader),
    });
}

bool DocumentWriter::begin(const URL& urlReference, bool dispatch, Document* ownerDocument, std::optional<ScriptExecutionContextIdentifier> documentIdentifier, const NavigationAction* triggeringAction)
{
    // We grab a local copy of the URL because it's easy for callers to supply
    // a URL that will be deallocated during the execution of this function.
    // For example, see <https://bugs.webkit.org/show_bug.cgi?id=66360>.
    URL url = urlReference;

    // Create a new document before clearing the frame, because it may need to
    // inherit an aliased security context.
    Ref document = createDocument(url, documentIdentifier);
    
    Ref frame = *m_frame;
    Ref frameLoader = frame->loader();

    // If the new document is for a Plugin but we're supposed to be sandboxed from Plugins,
    // then replace the document with one whose parser will ignore the incoming data (bug 39323)
    if (document->isPluginDocument() && document->isSandboxed(SandboxFlag::Plugins))
        document = SinkDocument::create(frame, url);

    // Keep the existing document alive through FrameLoader::detachCurrentDocument(), as FrameLoader::didBeginDocument() still uses the previous window's document.
    RefPtr existingDocument = frame->document();

    if (ownerDocument) {
        // |document| is the result of evaluating a JavaScript URL.
        document->setCookieURL(ownerDocument->cookieURL());
        document->setSecurityOriginPolicy(ownerDocument->securityOriginPolicy());
        document->setCrossOriginEmbedderPolicy(ownerDocument->crossOriginEmbedderPolicy());
        document->setDocumentIsolationPolicy(ownerDocument->documentIsolationPolicy());
        document->setAgentClusterIdentifier(ownerDocument->agentClusterIdentifier());
        document->setIPAddressSpace(ownerDocument->ipAddressSpace());

        document->setContentSecurityPolicy(makeUnique<ContentSecurityPolicy>(URL { url }, document));
        CheckedRef contentSecurityPolicy = *document->contentSecurityPolicy();
        CheckedRef ownerContentSecurityPolicy = *ownerDocument->contentSecurityPolicy();
        contentSecurityPolicy->copyStateFrom(ownerContentSecurityPolicy.ptr());
        contentSecurityPolicy->setInsecureNavigationRequestsToUpgrade(ownerContentSecurityPolicy->takeNavigationRequestsToUpgrade());
    } else if (url.protocolIsAbout() || url.protocolIsData()) {
        // https://html.spec.whatwg.org/multipage/origin.html#determining-navigation-params-policy-container
        RefPtr currentHistoryItem = frame->loader().history().currentItem();

        auto isLoadingBrowserControlledHTML = [frameLoader] {
            RefPtr documentLoader = frameLoader->documentLoader();
            return documentLoader && documentLoader->substituteData().isValid();
        };

        if (triggeringAction && triggeringAction->type() == NavigationType::BackForward && currentHistoryItem && currentHistoryItem->policyContainer()) {
            const auto& policyContainerFromHistory = currentHistoryItem->policyContainer();
            ASSERT(policyContainerFromHistory);
            document->inheritPolicyContainerFrom(*policyContainerFromHistory);
        } else if (url == aboutSrcDocURL()) {
            RefPtr parentFrame = dynamicDowncast<LocalFrame>(frame->tree().parent());
            if (parentFrame && parentFrame->document()) {
                document->inheritPolicyContainerFrom(parentFrame->document()->policyContainer());
                protect(document->contentSecurityPolicy())->updateSourceSelf(protect(protect(parentFrame->document())->securityOrigin()));
            }
        } else if (triggeringAction && triggeringAction->requester() && !isLoadingBrowserControlledHTML()) {
            document->inheritPolicyContainerFrom(triggeringAction->requester()->policyContainer);
            protect(document->contentSecurityPolicy())->updateSourceSelf(triggeringAction->requester()->securityOrigin);
        }

        // https://html.spec.whatwg.org/multipage/origin.html#requires-storing-the-policy-container-in-history
        if (triggeringAction && triggeringAction->type() != NavigationType::BackForward && currentHistoryItem)
            currentHistoryItem->setPolicyContainer(document->policyContainer());
    }

    if (!ownerDocument && frameLoader->stateMachine().isDisplayingInitialEmptyDocument() && existingDocument && existingDocument->contentSecurityPolicy() && document->contentSecurityPolicy())
        protect(document->contentSecurityPolicy())->setInsecureNavigationRequestsToUpgrade(existingDocument->contentSecurityPolicy()->takeNavigationRequestsToUpgrade());

    document->initContentSecurityPolicy();
    if (RefPtr documentLoader = frameLoader->documentLoader()) {
        // The DocumentLoader may have already parsed the CSP header to do some checks. If so, reuse the already parsed version instead of parsing again.
        if (CheckedPtr contentSecurityPolicy = documentLoader->contentSecurityPolicy())
            protect(document->contentSecurityPolicy())->didReceiveHeaders(*contentSecurityPolicy, ContentSecurityPolicy::ReportParsingErrors::No);
        else
            protect(document->contentSecurityPolicy())->didReceiveHeaders(ContentSecurityPolicyResponseHeaders(documentLoader->response()), frameLoader->referrer(), ContentSecurityPolicy::ReportParsingErrors::No);

        if (document->url().protocolIsBlob())
            protect(document->contentSecurityPolicy())->updateSourceSelf(SecurityOrigin::create(document->url()));

        if (documentLoader->isLoadingErrorDocument())
            document->enforceSandboxFlags(SandboxFlag::Origin);
    }

    // FIXME: Do we need to consult the content security policy here about blocked plug-ins?

    bool mayReuseDefaultView = frameLoader->stateMachine().isDisplayingInitialEmptyDocument()
        && frame->document()->isSecureTransitionTo(url)
        && (frame->window() && !frame->window()->wasWrappedWithoutInitializedSecurityOrigin() && frame->window()->mayReuseForNavigation());

    bool shouldReuseDefaultView = [&] {
        if (!mayReuseDefaultView)
            return false;

        ASSERT(frameLoader->documentLoader());
        Ref documentLoader = *frameLoader->documentLoader();
        if (auto* contentSecurityPolicy = documentLoader->contentSecurityPolicy(); contentSecurityPolicy && contentSecurityPolicy->sandboxFlags().contains(SandboxFlag::Origin))
            return false;

        if (!canAccessAgentCluster(protect(protect(frame->document())->securityOrigin()), frame->document()->agentClusterIdentifier(), documentLoader->agentClusterAssignment().identifier))
            return false;

        return true;
    }();

    RefPtr previousWindow = mayReuseDefaultView ? nullptr : frame->window();

    Function<void()> handleDOMWindowCreation = [document, frame, shouldReuseDefaultView] {
        if (shouldReuseDefaultView)
            document->takeDOMWindowFrom(*protect(frame->document()));
        else
            document->createDOMWindow();
    };

    frameLoader->detachCurrentDocument(document.ptr(), shouldReuseDefaultView ? ClearWindowProperties::No : ClearWindowProperties::Yes, shouldReuseDefaultView ? ClearScriptObjects::No : ClearScriptObjects::Yes, ClearFrameView::Yes, WTF::move(handleDOMWindowCreation));
    clear();

    // frameLoader->detachCurrentDocument() might fire unload event which could remove the view of the document.
    // Bail out if document has no view.
    if (!document->view())
        return false;

    if (!shouldReuseDefaultView)
        protect(frame->script())->updatePlatformScriptObjects();

    frameLoader->setOutgoingReferrer(url);

    if (m_decoder)
        document->setDecoder(m_decoder.copyRef());

    if (RefPtr documentLoader = frameLoader->documentLoader()) {
        // Documents that inherit their origin, such as about:blank, keep the identifier they inherited.
        if (auto agentClusterIdentifier = documentLoader->agentClusterAssignment().identifier; agentClusterIdentifier && !frameLoader->stateMachine().creatingInitialEmptyDocument())
            document->setAgentClusterIdentifier(agentClusterIdentifier);

        if (document->url().protocolIsInHTTPFamilyOrBlob()) {
            auto isSecureContext = document->isSecureContext() ? IsSecureContext::Yes : IsSecureContext::No;
            document->setCrossOriginEmbedderPolicy(obtainCrossOriginEmbedderPolicy(documentLoader->response(), isSecureContext, credentiallessSupport(document->settingsValues()), document.ptr()));

            if (auto ipAddressSpace = documentLoader->response().ipAddressSpace(); ipAddressSpace != IPAddressSpace::Unknown)
                document->setIPAddressSpace(ipAddressSpace);

            if (!frameLoader->stateMachine().creatingInitialEmptyDocument()) {
                auto& agentClusterAssignment = documentLoader->agentClusterAssignment();
                if (frame->settings().originAgentClusterEnabled())
                    document->setIsOriginKeyed(agentClusterAssignment.isOriginKeyed);
                // The UI process decides the value, since it determines the agent cluster. The rest is only for reporting.
                DocumentIsolationPolicy documentIsolationPolicy;
                if (frame->settings().documentIsolationPolicyEnabled() && frame->settings().siteIsolationEnabled())
                    documentIsolationPolicy = obtainDocumentIsolationPolicy(documentLoader->response(), isSecureContext, credentiallessSupport(document->settingsValues()));
                ASSERT(documentIsolationPolicy.value == agentClusterAssignment.documentIsolationPolicy);
                documentIsolationPolicy.value = agentClusterAssignment.documentIsolationPolicy;
                document->setDocumentIsolationPolicy(documentIsolationPolicy);
            }
        }

        String referrerPolicy = documentLoader->response().httpHeaderField(HTTPHeaderName::ReferrerPolicy);
        if (!referrerPolicy.isNull())
            document->processReferrerPolicy(referrerPolicy, ReferrerPolicySource::HTTPHeader);

        // https://html.spec.whatwg.org/multipage/browsing-the-web.html#initialise-the-document-object (Step 7)
        if (frame->isMainFrame()) {
            if (auto crossOriginOpenerPolicy = documentLoader->crossOriginOpenerPolicy())
                document->setCrossOriginOpenerPolicy(WTF::move(*crossOriginOpenerPolicy));
        }

        if (auto integrityPolicy = documentLoader->integrityPolicy())
            document->setIntegrityPolicy(WTF::move(integrityPolicy));

        if (auto integrityPolicyReportOnly = documentLoader->integrityPolicyReportOnly())
            document->setIntegrityPolicyReportOnly(WTF::move(integrityPolicyReportOnly));
    }

    frame->setDocument(document.copyRef());

    if (previousWindow && existingDocument)
        carryOverStickyActivation(frameLoader, document, *previousWindow, *existingDocument, !!ownerDocument);

    frameLoader->didBeginDocument(dispatch, previousWindow);

    document->implicitOpen();

    // We grab a reference to the parser so that we'll always send data to the
    // original parser, even if the document acquires a new parser (e.g., via
    // document.open).
    m_parser = document->parser();

    if (frame->view() && frameLoader->client().hasHTMLView())
        protect(frame->view())->setContentsSize(IntSize());

    m_state = State::Started;
    return true;
}

TextResourceDecoder& DocumentWriter::decoder()
{
    if (!m_decoder) {
        Ref frame = *m_frame;
        Ref decoder = MIMETypeRegistry::isSupportedJSONMIMEType(m_mimeType) ? TextResourceDecoder::createUTF8() : TextResourceDecoder::create(TextResourceDecoder::contentTypeForMIMEType(m_mimeType), frame->settings().defaultTextEncodingName(), frame->settings().usesEncodingDetector());
        m_decoder = decoder.copyRef();
        RefPtr parentFrame = dynamicDowncast<LocalFrame>(frame->tree().parent());
        // Set the hint encoding to the parent frame encoding only if
        // the parent and the current frames share the security origin.
        // We impose this condition because somebody can make a child frame
        // containing a carefully crafted html/javascript in one encoding
        // that can be mistaken for hintEncoding (or related encoding) by
        // an auto detector. When interpreted in the latter, it could be
        // an attack vector.
        // FIXME: This might be too cautious for non-7bit-encodings and
        // we may consider relaxing this later after testing.
        if (canReferToParentFrameEncoding(frame.ptr(), parentFrame))
            decoder->setHintEncoding(parentFrame->document()->decoder());
        if (m_encoding.isEmpty()) {
            if (canReferToParentFrameEncoding(frame.ptr(), parentFrame))
                decoder->setEncoding(protect(parentFrame->document())->textEncoding(), TextResourceDecoder::EncodingSource::ParentFrame);
        } else {
            decoder->setEncoding(m_encoding,
                m_encodingWasChosenByUser ? TextResourceDecoder::EncodingSource::UserChosen : TextResourceDecoder::EncodingSource::HTTPHeader);
        }
        protect(frame->document())->setDecoder(WTF::move(decoder));
    }
    return *m_decoder;
}

void DocumentWriter::reportDataReceived()
{
    ASSERT(m_decoder);
    if (m_hasReceivedSomeData)
        return;
    m_hasReceivedSomeData = true;
    Ref document = *m_frame->document();
    if (m_decoder->encoding().usesVisualOrdering())
        document->setVisuallyOrdered();
    document->resolveStyle(Document::ResolveStyleType::Rebuild);
}

void DocumentWriter::addData(const SharedBuffer& data)
{
    // FIXME: Change these to ASSERT once https://bugs.webkit.org/show_bug.cgi?id=80427 has been resolved.
    RELEASE_ASSERT(m_state != State::NotStarted);
    if (m_state == State::Finished) {
        ASSERT_NOT_REACHED();
        return;
    }
    ASSERT(m_parser);
    protect(m_parser)->appendBytes(*this, data.span());
}

void DocumentWriter::insertDataSynchronously(const String& markup)
{
    ASSERT(m_state != State::NotStarted);
    ASSERT(m_state != State::Finished);
    ASSERT(m_parser);
    protect(m_parser)->insert(markup);
}

void DocumentWriter::end()
{
    ASSERT(m_frame->page());
    ASSERT(m_frame->document());

    // The parser is guaranteed to be released after this point. begin() would
    // have to be called again before we can start writing more data.
    m_state = State::Finished;

    // http://bugs.webkit.org/show_bug.cgi?id=10854
    // The frame's last ref may be removed and it can be deleted by checkCompleted(), 
    // so we'll add a protective refcount
    Ref protectedFrame { *m_frame };

    if (!m_parser)
        return;
    // FIXME: m_parser->finish() should imply m_parser->flush().
    protect(m_parser)->flush(*this);
    if (!m_parser)
        return;
    protect(m_parser)->finish();
    m_parser = nullptr;
}

void DocumentWriter::setEncoding(const String& name, IsEncodingUserChosen isUserChosen)
{
    m_encoding = name;
    m_encodingWasChosenByUser = isUserChosen == IsEncodingUserChosen::Yes;
}

void DocumentWriter::setFrame(LocalFrame& frame)
{
    m_frame = frame;
}

void DocumentWriter::setDocumentWasLoadedAsPartOfNavigation()
{
    ASSERT(m_parser && !m_parser->isStopped());
    m_parser->setDocumentWasLoadedAsPartOfNavigation();
}

} // namespace WebCore
