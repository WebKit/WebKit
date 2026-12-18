/*
 * Copyright (C) 2011 Nokia Corporation and/or its subsidiary(-ies)
 * Copyright (C) 2013-2025 Apple Inc. All rights reserved.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Library General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Library General Public License for more details.
 *
 * You should have received a copy of the GNU Library General Public License
 * along with this library; see the file COPYING.LIB.  If not, write to
 * the Free Software Foundation, Inc., 51 Franklin Street, Fifth Floor,
 * Boston, MA 02110-1301, USA.
 */

#include "config.h"
#include "WebHitTestResultDataWebProcess.h"

#include "WebFrame.h"
#include <WebCore/DocumentView.h>
#include <WebCore/ElementInlines.h>
#include <WebCore/EventHandler.h>
#include <WebCore/FrameDestructionObserverInlines.h>
#include <WebCore/HitTestResult.h>
#include <WebCore/LocalFrame.h>
#include <WebCore/LocalFrameView.h>
#include <WebCore/MIMETypeRegistry.h>
#include <WebCore/NavigationAction.h>
#include <WebCore/Node.h>
#include <WebCore/RenderImage.h>
#include <WebCore/ResourceResponse.h>
#include <WebCore/SharedBuffer.h>
#include <WebCore/Text.h>
#include <wtf/URL.h>
#include <wtf/text/WTFString.h>

namespace WebKit {
using namespace WebCore;

static WebHitTestResultData::ElementType elementTypeFromHitTestResult(const HitTestResult& hitTestResult)
{
    if (!hitTestResult.hasMediaElement())
        return WebHitTestResultData::ElementType::None;

    return hitTestResult.mediaIsVideo() ? WebHitTestResultData::ElementType::Video : WebHitTestResultData::ElementType::Audio;
}

static RefPtr<WebFrame> webFrameFromHitTestResult(const HitTestResult& hitTestResult)
{
    auto* coreFrame = hitTestResult.frame();
    if (!coreFrame)
        return nullptr;

    return WebFrame::fromCoreFrame(*coreFrame);
}

static std::optional<ResourceResponse> linkLocalResourceFromHitTestResult(const HitTestResult& hitTestResult)
{
    if (!hitTestResult.hasLocalDataForLinkURL())
        return std::nullopt;

    RefPtr webFrame = webFrameFromHitTestResult(hitTestResult);
    if (!webFrame)
        return std::nullopt;

    return webFrame->resourceResponseForURL(hitTestResult.absoluteLinkURL());
}

static String imageSuggestedFilenameFromHitTestResult(const HitTestResult& hitTestResult)
{
    if (!hitTestResult.hasEntireImage())
        return nullString();

    RefPtr webFrame = webFrameFromHitTestResult(hitTestResult);
    if (!webFrame)
        return nullString();

    auto url = hitTestResult.absoluteImageURL();
    auto filename = webFrame->suggestedFilenameForResourceWithURL(url, WebFrame::ResourceType::Image);
    auto mimeType = webFrame->mimeTypeForResourceWithURL(url, WebFrame::ResourceType::Image);
    return MIMETypeRegistry::correctExtensionForMIMEType(filename, mimeType);
}

static IntRect elementBoundingBoxInMainFrameViewCoordinates(const HitTestResult& hitTestResult)
{
    RefPtr node = hitTestResult.innerNonSharedNode();
    if (!node)
        return IntRect();

    RefPtr frame = node->document().frame();
    if (!frame)
        return IntRect();

    RefPtr view = frame->view();
    if (!view)
        return IntRect();

    CheckedPtr renderer = node->renderer();
    if (!renderer)
        return IntRect();

    return view->contentsToMainFrameView(renderer->absoluteBoundingBoxRect());
}

static std::optional<FrameInfoData> frameInfoDataFromHitTestResult(const HitTestResult& hitTestResult)
{
    RefPtr webFrame = webFrameFromHitTestResult(hitTestResult);
    if (!webFrame)
        return std::nullopt;

    return webFrame->info();
}

static WebHitTestResultData makeWebHitTestResultData(const HitTestResult& hitTestResult, const String& tooltipText, bool includeImage)
{
    WebHitTestResultData data;
    data.absoluteImageURL = hitTestResult.absoluteImageURL().string();
    data.absolutePDFURL = hitTestResult.absolutePDFURL().string();
    data.absoluteLinkURL = hitTestResult.absoluteLinkURL().string();
    data.absoluteMediaURL = hitTestResult.absoluteMediaURL().string();
    data.absoluteModelURL = hitTestResult.absoluteModelURL().string();
    data.linkLabel = hitTestResult.textContent();
    data.linkTitle = hitTestResult.titleDisplayString();
    data.linkSuggestedFilename = hitTestResult.linkSuggestedFilename();
    data.imageSuggestedFilename = imageSuggestedFilenameFromHitTestResult(hitTestResult);
    data.isContentEditable = hitTestResult.isContentEditable();
    data.elementBoundingBox = elementBoundingBoxInMainFrameViewCoordinates(hitTestResult);
    data.isScrollbar = WebHitTestResultData::IsScrollbar::No;
    data.isSelected = hitTestResult.isSelected();
    data.isTextNode = is<Text>(hitTestResult.innerNode());
    data.isOverTextInsideFormControlElement = hitTestResult.isOverTextInsideFormControlElement();
    data.isDownloadableMedia = hitTestResult.isDownloadableMedia();
    data.mediaIsInFullscreen = hitTestResult.mediaIsInFullscreen();
    data.isActivePDFAnnotation = false;
    data.elementType = elementTypeFromHitTestResult(hitTestResult);
    data.frameInfo = frameInfoDataFromHitTestResult(hitTestResult);
    data.targetFrame = hitTestResult.targetFrame() ? std::optional(hitTestResult.targetFrame()->frameID()) : std::nullopt;
    data.tooltipText = tooltipText;
    data.hasEntireImage = hitTestResult.hasEntireImage();
    data.allowsFollowingLink = hitTestResult.allowsFollowingLink();
    data.allowsFollowingImageURL = hitTestResult.allowsFollowingImageURL();
    data.linkLocalResourceResponse = linkLocalResourceFromHitTestResult(hitTestResult);

    if (auto* scrollbar = hitTestResult.scrollbar())
        data.isScrollbar = scrollbar->orientation() == ScrollbarOrientation::Horizontal ? WebHitTestResultData::IsScrollbar::Horizontal : WebHitTestResultData::IsScrollbar::Vertical;

    if (!includeImage)
        return data;

    if (RefPtr image = hitTestResult.image()) {
        if (RefPtr buffer = image->data())
            data.imageSharedMemory = WebCore::SharedMemory::copyBuffer(*buffer);
    }

    if (RefPtr target = hitTestResult.innerNonSharedNode()) {
        if (CheckedPtr renderer = dynamicDowncast<RenderImage>(target->renderer())) {
            data.imageBitmap = renderer->createShareableBitmapForHitTestResult();
            if (RefPtr cachedImage = renderer->cachedImage()) {
                if (RefPtr image = cachedImage->image())
                    data.sourceImageMIMEType = image->mimeType();
            }

            data.imageText = [&] -> String {
                if (auto* element = dynamicDowncast<Element>(target)) {
                    auto& title = element->attributeWithoutSynchronization(HTMLNames::titleAttr);
                    if (!title.isEmpty())
                        return title;
                }

                return renderer->altText();
            }();
        }
    }

    return data;
}

WebHitTestResultData makeWebHitTestResultData(const HitTestResult& hitTestResult, const String& tooltipText)
{
    return makeWebHitTestResultData(hitTestResult, tooltipText, false);
}

WebHitTestResultData makeWebHitTestResultData(const HitTestResult& hitTestResult, bool includeImage)
{
    return makeWebHitTestResultData(hitTestResult, String(), includeImage);
}

} // namespace WebKit
