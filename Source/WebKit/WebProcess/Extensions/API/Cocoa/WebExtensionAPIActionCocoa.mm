/*
 * Copyright (C) 2023 Apple Inc. All rights reserved.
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

#if !__has_feature(objc_arc)
#error This file requires ARC. Add the "-fobjc-arc" compiler flag for this file.
#endif

#import "config.h"
#import "WebExtensionAPIAction.h"
#import "WebExtensionAPIKeys.h"

#if ENABLE(WK_WEB_EXTENSIONS)

#import "CocoaHelpers.h"
#import "Logging.h"
#import "MessageSenderInlines.h"
#import "WebExtensionAPINamespace.h"
#import "WebExtensionAPITabs.h"
#import "WebExtensionAPIWindows.h"
#import "WebExtensionContextMessages.h"
#import "WebExtensionContextProxy.h"
#import "WebExtensionUtilities.h"
#import "WebFrame.h"
#import "WebProcess.h"
#import <WebCore/LocalFrameInlines.h>
#import <wtf/cocoa/TypeCastsCocoa.h>

#if PLATFORM(IOS_FAMILY)
#import <UIKit/UIKit.h>
#endif

#if ENABLE(WK_WEB_EXTENSIONS_ICON_VARIANTS)
// FIXME: <https://webkit.org/b/300927> Deprecate `color_schemes` key.
#endif

namespace WebKit {

std::expected<void, String> WebExtensionAPIAction::parseActionDetails(NSDictionary *details, std::optional<WebExtensionWindowIdentifier>& windowIdentifier, std::optional<WebExtensionTabIdentifier>& tabIdentifier)
{
    static NSDictionary<NSString *, id> *types = @{
        tabIdKey: [NSOrderedSet orderedSetWithObjects:NSNumber.class, NSNull.class, nil],
        windowIdKey: [NSOrderedSet orderedSetWithObjects:NSNumber.class, NSNull.class, nil],
    };

    NSString *outExceptionString;

    if (!validateDictionary(details, @"details", nil, types, &outExceptionString))
        return makeUnexpected(String(outExceptionString));

    auto *tabID = objectForKey<NSNumber>(details, tabIdKey);
    auto *windowID = objectForKey<NSNumber>(details, windowIdKey);

    if (tabID && windowID) {
        outExceptionString = toErrorString(nullString(), @"details", @"it cannot specify both 'tabId' and 'windowID'").createNSString().autorelease();
        return makeUnexpected(String(outExceptionString));
    }

    if (tabID) {
        tabIdentifier = toWebExtensionTabIdentifier(tabID.doubleValue);
        if (!isValid(tabIdentifier, &outExceptionString))
            return makeUnexpected(String(outExceptionString));
    }

    if (windowID) {
        windowIdentifier = toWebExtensionWindowIdentifier(windowID.doubleValue);
        if (!isValid(windowIdentifier, &outExceptionString))
            return makeUnexpected(String(outExceptionString));
    }

    return { };
}

void WebExtensionAPIAction::getTitle(NSDictionary *details, Ref<WebExtensionCallbackHandler>&& callback, String& outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/action/getTitle

    std::optional<WebExtensionWindowIdentifier> windowIdentifier;
    std::optional<WebExtensionTabIdentifier> tabIdentifier;
    if (auto actionDetailsResult = parseActionDetails(details, windowIdentifier, tabIdentifier); !actionDetailsResult) {
        outExceptionString = actionDetailsResult.error();
        return;
    }

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::ActionGetTitle(windowIdentifier, tabIdentifier), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<String, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error().createNSString().get());
            return;
        }

        callback->call(JSValueMakeString(callback->globalContext(), toJSString(result.value()).get()));
    }, extensionContext().identifier());
}

void WebExtensionAPIAction::setTitle(NSDictionary *details, Ref<WebExtensionCallbackHandler>&& callback, String& outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/action/setTitle

    static NSArray<NSString *> *requiredKeys = @[ titleKey ];

    static NSDictionary<NSString *, id> *types = @{
        titleKey: [NSOrderedSet orderedSetWithObjects:NSString.class, NSNull.class, nil],
    };

    NSString *cocoaExceptionString;

    if (!validateDictionary(details, @"details", requiredKeys, types, &cocoaExceptionString)) {
        outExceptionString = String(cocoaExceptionString);
        return;
    }

    std::optional<WebExtensionWindowIdentifier> windowIdentifier;
    std::optional<WebExtensionTabIdentifier> tabIdentifier;
    if (auto actionDetailsResult = parseActionDetails(details, windowIdentifier, tabIdentifier); !actionDetailsResult) {
        outExceptionString = actionDetailsResult.error();
        return;
    }

    String title = nullString();
    if (NSString *string = objectForKey<NSString>(details, titleKey, false))
        title = string;

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::ActionSetTitle(windowIdentifier, tabIdentifier, title), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<void, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error().createNSString().get());
            return;
        }

        callback->call();
    }, extensionContext().identifier());
}

void WebExtensionAPIAction::getBadgeText(NSDictionary *details, Ref<WebExtensionCallbackHandler>&& callback, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/action/getBadgeText

    std::optional<WebExtensionWindowIdentifier> windowIdentifier;
    std::optional<WebExtensionTabIdentifier> tabIdentifier;
    if (auto actionDetailsResult = parseActionDetails(details, windowIdentifier, tabIdentifier); !actionDetailsResult) {
        *outExceptionString = actionDetailsResult.error().createNSString().get();
        return;
    }

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::ActionGetBadgeText(windowIdentifier, tabIdentifier), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<String, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error().createNSString().get());
            return;
        }

        callback->call(JSValueMakeString(callback->globalContext(), toJSString(result.value()).get()));
    }, extensionContext().identifier());
}

void WebExtensionAPIAction::setBadgeText(NSDictionary *details, Ref<WebExtensionCallbackHandler>&& callback, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/action/setBadgeText

    static NSArray<NSString *> *requiredKeys = @[ textKey ];

    static NSDictionary<NSString *, id> *types = @{
        textKey: [NSOrderedSet orderedSetWithObjects:NSString.class, NSNull.class, nil],
    };

    if (!validateDictionary(details, @"details", requiredKeys, types, outExceptionString))
        return;

    std::optional<WebExtensionWindowIdentifier> windowIdentifier;
    std::optional<WebExtensionTabIdentifier> tabIdentifier;
    if (auto actionDetailsResult = parseActionDetails(details, windowIdentifier, tabIdentifier); !actionDetailsResult) {
        *outExceptionString = actionDetailsResult.error().createNSString().get();
        return;
    }

    String text = nullString();
    if (NSString *string = objectForKey<NSString>(details, textKey, false))
        text = string;

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::ActionSetBadgeText(windowIdentifier, tabIdentifier, text), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<void, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error().createNSString().get());
            return;
        }

        callback->call();
    }, extensionContext().identifier());
}

void WebExtensionAPIAction::getBadgeBackgroundColor(NSDictionary *details, Ref<WebExtensionCallbackHandler>&& callbackMoveIn, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/action/getBadgeBackgroundColor
    const Ref callback = WTF::move(callbackMoveIn);

    std::optional<WebExtensionWindowIdentifier> windowIdentifier;
    std::optional<WebExtensionTabIdentifier> tabIdentifier;
    if (auto actionDetailsResult = parseActionDetails(details, windowIdentifier, tabIdentifier); !actionDetailsResult) {
        *outExceptionString = actionDetailsResult.error().createNSString().get();
        return;
    }

    // FIXME: <rdar://problem/57666368> Implement getting/setting the extension toolbar item's badge background color.

    callback->call(fromArray(callback->globalContext(), { 255, 0, 0, 255 }));
}

void WebExtensionAPIAction::setBadgeBackgroundColor(NSDictionary *details, Ref<WebExtensionCallbackHandler>&& callbackMoveIn, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/action/setBadgeBackgroundColor
    const Ref callback = WTF::move(callbackMoveIn);

    std::optional<WebExtensionWindowIdentifier> windowIdentifier;
    std::optional<WebExtensionTabIdentifier> tabIdentifier;
    if (auto actionDetailsResult = parseActionDetails(details, windowIdentifier, tabIdentifier); !actionDetailsResult) {
        *outExceptionString = actionDetailsResult.error().createNSString().get();
        return;
    }

    // FIXME: <rdar://problem/57666368> Implement getting/setting the extension toolbar item's badge background color.

    callback->call();
}

void WebExtensionAPIAction::enable(NSObject *details, Ref<WebExtensionCallbackHandler>&& callback, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/action/enable

    setEnabled(details, true, WTF::move(callback), outExceptionString);
}

void WebExtensionAPIAction::disable(NSObject *details, Ref<WebExtensionCallbackHandler>&& callback, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/action/disable

    setEnabled(details, false, WTF::move(callback), outExceptionString);
}

bool WebExtensionAPIAction::parseTabIdentifierOrActionDetails(NSObject *details, std::optional<WebExtensionWindowIdentifier>& windowIdentifier, std::optional<WebExtensionTabIdentifier>& tabIdentifier, NSString **outExceptionString)
{
    if (auto *number = dynamic_objc_cast<NSNumber>(details)) {
        tabIdentifier = toWebExtensionTabIdentifier(number.doubleValue);
        return !tabIdentifier || isValid(tabIdentifier, outExceptionString);
    }

    if (auto *dictionary = dynamic_objc_cast<NSDictionary>(details)) {
        if (auto actionDetailsResult = parseActionDetails(dictionary, windowIdentifier, tabIdentifier); !actionDetailsResult) {
            *outExceptionString = actionDetailsResult.error().createNSString().autorelease();
            return false;
        }

        return true;
    }

    if (details) {
        *outExceptionString = toErrorString(nullString(), @"details", @"a number or an object is expected").createNSString().autorelease();
        return false;
    }

    return true;
}

void WebExtensionAPIAction::setEnabled(NSObject *details, bool enabled, Ref<WebExtensionCallbackHandler>&& callback, NSString **outExceptionString)
{
    std::optional<WebExtensionWindowIdentifier> windowIdentifier;
    std::optional<WebExtensionTabIdentifier> tabIdentifier;
    if (!parseTabIdentifierOrActionDetails(details, windowIdentifier, tabIdentifier, outExceptionString))
        return;

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::ActionSetEnabled(windowIdentifier, tabIdentifier, enabled), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<void, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error().createNSString().get());
            return;
        }

        callback->call();
    }, extensionContext().identifier());
}

void WebExtensionAPIAction::isEnabled(NSObject *details, Ref<WebExtensionCallbackHandler>&& callback, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/action/isEnabled

    std::optional<WebExtensionWindowIdentifier> windowIdentifier;
    std::optional<WebExtensionTabIdentifier> tabIdentifier;
    if (!parseTabIdentifierOrActionDetails(details, windowIdentifier, tabIdentifier, outExceptionString))
        return;

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::ActionGetEnabled(windowIdentifier, tabIdentifier), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<bool, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error().createNSString().get());
            return;
        }

        callback->call(JSValueMakeBoolean(callback->globalContext(), result.value()));
    }, extensionContext().identifier());
}

static NSString *dataURLFromImageData(JSValue *imageData, size_t *outWidth, NSString *sourceKey, NSString **outExceptionString)
{
    if (outWidth)
        *outWidth = 0;

    static NSString * const notImageDataError = @"it is not an ImageData object";

    auto *imageDataConstructor = imageData.context[@"ImageData"];
    if (![imageData isInstanceOf:imageDataConstructor]) {
        *outExceptionString = toErrorString(nullString(), sourceKey, notImageDataError).createNSString().autorelease();
        return nil;
    }

    auto *dataObject = imageData[@"data"];
    if (!dataObject.isObject) {
        *outExceptionString = toErrorString(nullString(), sourceKey, notImageDataError).createNSString().autorelease();
        return nil;
    }

    auto context = imageData.context.JSGlobalContextRef;
    auto dataObjectRef = JSValueToObject(context, dataObject.JSValueRef, nullptr);

    auto dataArrayType = JSValueGetTypedArrayType(context, dataObjectRef, nullptr);
    if (dataArrayType != kJSTypedArrayTypeUint8ClampedArray) {
        *outExceptionString = toErrorString(nullString(), sourceKey, notImageDataError).createNSString().autorelease();
        return nil;
    }

    auto *pixelData = [[NSData alloc] initWithBytes:JSObjectGetTypedArrayBytesPtr(context, dataObjectRef, nullptr) length:JSObjectGetTypedArrayByteLength(context, dataObjectRef, nullptr)];
    auto width = imageData[@"width"].toNumber.unsignedLongValue;
    auto height = imageData[@"height"].toNumber.unsignedLongValue;
    auto *colorSpaceString = imageData[@"colorSpace"].toString;

    ASSERT([colorSpaceString isEqualToString:@"srgb"] || [colorSpaceString isEqualToString:@"display-p3"]);

    constexpr size_t bitsPerComponent = 8;
    constexpr size_t bitsPerPixel = 32;
    const size_t bytesPerRow = 4 * width;
    RetainPtr colorSpace = adoptCF(CGColorSpaceCreateWithName([colorSpaceString isEqualToString:@"display-p3"] ? kCGColorSpaceDisplayP3 : kCGColorSpaceSRGB));

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-anon-enum-enum-conversion"
    constexpr CGBitmapInfo bitmapInfo = kCGBitmapByteOrderDefault | kCGImageAlphaPremultipliedLast;
#pragma clang diagnostic pop

    constexpr CGColorRenderingIntent renderingIntent = kCGRenderingIntentDefault;
    constexpr CGFloat *decode = nullptr;
    constexpr bool shouldInterpolate = YES;

    RetainPtr dataProvider = adoptCF(CGDataProviderCreateWithCFData((__bridge CFDataRef)pixelData));
    RetainPtr cgImage = adoptCF(CGImageCreate(width, height, bitsPerComponent, bitsPerPixel, bytesPerRow, colorSpace.get(), bitmapInfo, dataProvider.get(), decode, shouldInterpolate, renderingIntent));

    if (!cgImage) {
        *outExceptionString = toErrorString(nullString(), sourceKey, notImageDataError).createNSString().autorelease();
        return nil;
    }

#if USE(APPKIT)
    auto *imageRep = [[NSBitmapImageRep alloc] initWithCGImage:cgImage.get()];
    auto *pngData = [imageRep representationUsingType:NSBitmapImageFileTypePNG properties:@{ }];
#else
    auto *image = [UIImage imageWithCGImage:cgImage.get()];
    auto *pngData = UIImagePNGRepresentation(image);
#endif

    if (!pngData.length) {
        *outExceptionString = toErrorString(nullString(), sourceKey, notImageDataError).createNSString().autorelease();
        return nil;
    }

    auto *base64String = [pngData base64EncodedStringWithOptions:0];
    if (!base64String.length) {
        *outExceptionString = toErrorString(nullString(), sourceKey, notImageDataError).createNSString().autorelease();
        return nil;
    }

    if (outWidth)
        *outWidth = width;

    return [NSString stringWithFormat:@"data:image/png;base64,%@", base64String];
}

bool WebExtensionAPIAction::isValidDimensionKey(NSString *dimension)
{
#if ENABLE(WK_WEB_EXTENSIONS_ICON_VARIANTS)
    if ([dimension isEqualToString:anyKey])
        return true;
#endif

    double value = dimension.doubleValue;
    if (!value)
        return false;

    if (!std::isfinite(value) || value <= 0 || value >= static_cast<double>(std::numeric_limits<size_t>::max()))
        return false;

    double integral;
    if (std::modf(value, &integral) != 0.0) {
        // Only integral numbers can be used.
        return false;
    }

    return true;
}

NSString *WebExtensionAPIAction::parseIconPath(NSString *path, const URL& baseURL)
{
    // Resolve paths as relative against the base URL, unless it is a data or symbol URL.
    if ([path hasPrefix:@"data:"] || [path hasPrefix:@"symbol:"])
        return path;
    return URL { baseURL, StringImpl::create(path).get() }.path().createNSString().autorelease();
}

NSMutableDictionary *WebExtensionAPIAction::parseIconPathsDictionary(NSDictionary *input, const URL& baseURL, bool forVariants, NSString *inputKey, NSString **outExceptionString)
{
    auto *result = [NSMutableDictionary dictionaryWithCapacity:input.count];

    for (NSString *key in input) {
#if ENABLE(WK_WEB_EXTENSIONS_ICON_VARIANTS)
        if (forVariants && ([key isEqualToString:colorSchemesKey] || [key isEqualToString:deprecatedColorSchemesKey]))
            continue;
#endif

        if (!isValidDimensionKey(key)) {
            if (outExceptionString)
                *outExceptionString = toErrorString(nullString(), inputKey, makeString("'"_s, String(key), "' is not a valid dimension"_s)).createNSString().autorelease();
            return nil;
        }

        NSString *path = input[key];
        if (!validateObject(path, adoptNS([[NSString alloc] initWithFormat:@"%@[%@]", inputKey, key]).get(), NSString.class, outExceptionString))
            return nil;

        result[key] = parseIconPath(path, baseURL);
    }

    return result;
}

NSMutableDictionary *WebExtensionAPIAction::parseIconImageDataDictionary(NSDictionary *input, bool forVariants, NSString *inputKey, NSString **outExceptionString)
{
    auto *result = [NSMutableDictionary dictionaryWithCapacity:input.count];

    for (NSString *key in input) {
#if ENABLE(WK_WEB_EXTENSIONS_ICON_VARIANTS)
        if (forVariants && ([key isEqualToString:colorSchemesKey] || [key isEqualToString:deprecatedColorSchemesKey]))
            continue;
#endif

        if (!isValidDimensionKey(key)) {
            if (outExceptionString)
                *outExceptionString = toErrorString(nullString(), inputKey, makeString("'"_s, String(key), "' is not a valid dimension"_s)).createNSString().autorelease();
            return nil;
        }

        id value = input[key];
        if (!validateObject(dynamic_objc_cast<NSObject>(value), adoptNS([[NSString alloc] initWithFormat:@"%@[%@]", inputKey, key]).get(), JSValue.class, outExceptionString))
            return nil;

        auto *dataURLString = dataURLFromImageData(checked_objc_cast<JSValue>(value), nullptr, key, outExceptionString);
        if (!dataURLString)
            return nil;

        result[key] = dataURLString;
    }

    return result;
}

#if ENABLE(WK_WEB_EXTENSIONS_ICON_VARIANTS)
NSArray *WebExtensionAPIAction::parseIconVariants(NSArray *input, const URL& baseURL, NSString *inputKey, NSString **outExceptionString)
{
    auto *result = [NSMutableArray arrayWithCapacity:input.count];

    NSString *firstExceptionString;
    for (NSUInteger index = 0; index < input.count; ++index) {
        NSDictionary *dictionary = input[index];
        auto *compositeKey = [NSString stringWithFormat:@"%@[%lu]", inputKey, index];

        // Try parsing the variant as image data first.
        auto *parsedDictionary = parseIconImageDataDictionary(dictionary, true, compositeKey, !firstExceptionString ? &firstExceptionString : nullptr);

        // If image data failed, try parsing as paths.
        if (!parsedDictionary)
            parsedDictionary = parseIconPathsDictionary(dictionary, baseURL, true, compositeKey, !firstExceptionString ? &firstExceptionString : nullptr);

        // If all types failed, continue.
        if (!parsedDictionary) {
            ASSERT(firstExceptionString);
            continue;
        }

        auto *usedColorSchemesKey = dictionary[colorSchemesKey] ? colorSchemesKey : deprecatedColorSchemesKey;
        if (NSArray *colorSchemes = dictionary[usedColorSchemesKey]) {
            auto *colorSchemesCompositeKey = [NSString stringWithFormat:@"%@['%@']", compositeKey, usedColorSchemesKey];
            if (!validateObject(colorSchemes, colorSchemesCompositeKey, @[ NSString.class ], !firstExceptionString ? &firstExceptionString : nullptr))
                continue;

            if (![colorSchemes containsObject:lightKey] && ![colorSchemes containsObject:darkKey]) {
                if (!firstExceptionString)
                    firstExceptionString = toErrorString(nullString(), colorSchemesCompositeKey, @"it must specify either 'light' or 'dark'").createNSString().autorelease();
                continue;
            }

            parsedDictionary[usedColorSchemesKey] = colorSchemes;
        }

        ASSERT(parsedDictionary);
        [result addObject:parsedDictionary];
    }

    if (input.count && !result.count) {
        // An exception is only set if no valid icon variants were found,
        // maintaining flexibility for future support of different inputs.
        if (!firstExceptionString)
            firstExceptionString = toErrorString(nullString(), inputKey, @"it didn't contain any valid icon variants").createNSString().autorelease();
        if (outExceptionString)
            *outExceptionString = firstExceptionString;
        return nil;
    }

    return [result copy];
}
#endif // ENABLE(WK_WEB_EXTENSIONS_ICON_VARIANTS)

void WebExtensionAPIAction::setIcon(WebFrame& frame, NSDictionary *details, Ref<WebExtensionCallbackHandler>&& callbackMoveIn, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/action/setIcon
    // Icon Variants: https://github.com/w3c/webextensions/blob/main/proposals/dark_mode_extension_icons.md
    Ref callback = WTF::move(callbackMoveIn);

    std::optional<WebExtensionWindowIdentifier> windowIdentifier;
    std::optional<WebExtensionTabIdentifier> tabIdentifier;
    if (auto actionDetailsResult = parseActionDetails(details, windowIdentifier, tabIdentifier); !actionDetailsResult) {
        *outExceptionString = actionDetailsResult.error().createNSString().get();
        return;
    }

    static NSDictionary<NSString *, id> *types = @{
        pathKey: [NSOrderedSet orderedSetWithObjects:NSString.class, NSDictionary.class, NSNull.class, nil],
        imageDataKey: [NSOrderedSet orderedSetWithObjects:JSValue.class, NSDictionary.class, NSNull.class, nil],
#if ENABLE(WK_WEB_EXTENSIONS_ICON_VARIANTS)
        variantsKey: [NSOrderedSet orderedSetWithObjects:@[ NSDictionary.class ], NSNull.class, nil],
#endif
    };

    if (!validateDictionary(details, @"details", nil, types, outExceptionString))
        return;

    // Without a known property the call changes nothing. An explicit null still resets the icon.
    bool hasIconProperty = details[pathKey] || details[imageDataKey];
#if ENABLE(WK_WEB_EXTENSIONS_ICON_VARIANTS)
    hasIconProperty = hasIconProperty || details[variantsKey];
#endif

    if (!hasIconProperty) {
        callback->call();
        return;
    }

    if (details[pathKey] && details[imageDataKey]) {
        *outExceptionString = toErrorString(nullString(), @"details", @"it cannot specify both 'path' and 'imageData'").createNSString().autorelease();
        return;
    }

    NSDictionary *iconDictionary;

    if (auto *imageData = objectForKey<JSValue>(details, imageDataKey)) {
        size_t width;
        auto *dataURLString = dataURLFromImageData(imageData, &width, imageDataKey, outExceptionString);
        if (!dataURLString)
            return;

        iconDictionary = @{ @(width).stringValue: dataURLString };
    }

    if (auto *images = objectForKey<NSDictionary>(details, imageDataKey)) {
        iconDictionary = parseIconImageDataDictionary(images, false, imageDataKey, outExceptionString);
        if (!iconDictionary)
            return;
    }

    if (auto *path = objectForKey<NSString>(details, pathKey)) {
        // Chrome documentation states that 'details.path = foo' is equivalent to 'details.path = { '16': foo }'.
        // Documentation: https://developer.chrome.com/docs/extensions/reference/action/#method-setIcon
        iconDictionary = @{ @"16": parseIconPath(path, frame.url()) };
    }

    if (auto *paths = objectForKey<NSDictionary>(details, pathKey)) {
        iconDictionary = parseIconPathsDictionary(paths, frame.url(), false, pathKey, outExceptionString);
        if (!iconDictionary)
            return;
    }

#if ENABLE(WK_WEB_EXTENSIONS_ICON_VARIANTS)
    NSArray *iconVariants;
    if (auto *variants = objectForKey<NSArray>(details, variantsKey)) {
        iconVariants = parseIconVariants(variants, frame.url(), variantsKey, outExceptionString);
        if (!iconVariants)
            return;
    }

    auto *iconsJSON = encodeJSONString(iconVariants ?: iconDictionary, JSONOptions::FragmentsAllowed);
#else
    auto *iconsJSON = encodeJSONString(iconDictionary);
#endif

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::ActionSetIcon(windowIdentifier, tabIdentifier, iconsJSON), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<void, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error().createNSString().get());
            return;
        }

        callback->call();
    }, extensionContext().identifier());
}

void WebExtensionAPIAction::getPopup(NSDictionary *details, Ref<WebExtensionCallbackHandler>&& callback, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/action/getPopup

    std::optional<WebExtensionWindowIdentifier> windowIdentifier;
    std::optional<WebExtensionTabIdentifier> tabIdentifier;
    if (auto actionDetailsResult = parseActionDetails(details, windowIdentifier, tabIdentifier); !actionDetailsResult) {
        *outExceptionString = actionDetailsResult.error().createNSString().get();
        return;
    }

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::ActionGetPopup(windowIdentifier, tabIdentifier), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<String, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error().createNSString().get());
            return;
        }

        callback->call(JSValueMakeString(callback->globalContext(), toJSString(result.value()).get()));
    }, extensionContext().identifier());
}

void WebExtensionAPIAction::setPopup(NSDictionary *details, Ref<WebExtensionCallbackHandler>&& callback, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/action/setPopup

    static NSArray<NSString *> *requiredKeys = @[ popupKey ];

    static NSDictionary<NSString *, id> *types = @{
        popupKey: [NSOrderedSet orderedSetWithObjects:NSString.class, NSNull.class, nil],
    };

    if (!validateDictionary(details, @"details", requiredKeys, types, outExceptionString))
        return;

    std::optional<WebExtensionWindowIdentifier> windowIdentifier;
    std::optional<WebExtensionTabIdentifier> tabIdentifier;
    if (auto actionDetailsResult = parseActionDetails(details, windowIdentifier, tabIdentifier); !actionDetailsResult) {
        *outExceptionString = actionDetailsResult.error().createNSString().get();
        return;
    }

    String popup = nullString();
    if (NSString *string = objectForKey<NSString>(details, popupKey, false))
        popup = string;

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::ActionSetPopup(windowIdentifier, tabIdentifier, popup), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<void, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error().createNSString().get());
            return;
        }

        callback->call();
    }, extensionContext().identifier());
}

void WebExtensionAPIAction::openPopup(WebPageProxyIdentifier webPageProxyIdentifier, NSDictionary *details, Ref<WebExtensionCallbackHandler>&& callback, NSString **outExceptionString)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/action/openPopup

    std::optional<WebExtensionWindowIdentifier> windowIdentifier;
    std::optional<WebExtensionTabIdentifier> tabIdentifier;
    if (auto actionDetailsResult = parseActionDetails(details, windowIdentifier, tabIdentifier); !actionDetailsResult) {
        *outExceptionString = actionDetailsResult.error().createNSString().get();
        return;
    }

    WebProcess::singleton().sendWithAsyncReply(Messages::WebExtensionContext::ActionOpenPopup(webPageProxyIdentifier, windowIdentifier, tabIdentifier), [protectedThis = Ref { *this }, callback = WTF::move(callback)](std::expected<void, WebExtensionError>&& result) {
        if (!result) {
            callback->reportError(result.error().createNSString().get());
            return;
        }

        callback->call();
    }, extensionContext().identifier());
}

WebExtensionAPIEvent& WebExtensionAPIAction::onClicked() LIFETIME_BOUND
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/action/onClicked

    if (!m_onClicked)
        lazyInitialize(m_onClicked, WebExtensionAPIEvent::create(*this, WebExtensionEventListenerType::ActionOnClicked));

    return *m_onClicked;
}

// Matches the modifier names Firefox reports for a click. Control reports both Ctrl and MacCtrl.
static NSArray *toWebAPI(OptionSet<WebExtensionClickModifier> modifiers)
{
    auto *result = [NSMutableArray array];

    if (modifiers.contains(WebExtensionClickModifier::Shift))
        [result addObject:@"Shift"];

    if (modifiers.contains(WebExtensionClickModifier::Option))
        [result addObject:@"Alt"];

    if (modifiers.contains(WebExtensionClickModifier::Command))
        [result addObject:@"Command"];

    if (modifiers.contains(WebExtensionClickModifier::Control))
        [result addObjectsFromArray:@[ @"Ctrl", @"MacCtrl" ]];

    return result;
}

static NSInteger toWebAPI(WebExtensionClickButton button)
{
    switch (button) {
    case WebExtensionClickButton::Primary:
        return 0;

    case WebExtensionClickButton::Middle:
        return 1;

    case WebExtensionClickButton::Secondary:
        return 2;
    }

    ASSERT_NOT_REACHED();
    return 0;
}

void WebExtensionContextProxy::dispatchActionClickedEvent(const std::optional<WebExtensionTabParameters>& tabParameters, OptionSet<WebExtensionClickModifier> modifiers, WebExtensionClickButton button)
{
    // Documentation: https://developer.mozilla.org/docs/Mozilla/Add-ons/WebExtensions/API/action/onClicked

    auto *tab = tabParameters ? toWebAPI(tabParameters.value()) : nil;
    auto *clickData = @{ @"modifiers": toWebAPI(modifiers), @"button": @(toWebAPI(button)) };

    enumerateFramesAndNamespaceObjects([&](auto& frame, auto& namespaceObject) {
        RefPtr coreFrame = frame.coreLocalFrame();
        WebCore::UserGestureIndicator gestureIndicator(WebCore::IsProcessingUserGesture::Yes, protect(coreFrame ? coreFrame->document() : nullptr));
        protect(protect(namespaceObject.action())->onClicked())->invokeListenersWithArgument(tab, clickData);
    });
}

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)
