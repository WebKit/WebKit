/*
 * Copyright (C) 2005, 2006, 2007 Apple Inc. All rights reserved.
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

#if !PLATFORM(IOS_FAMILY)

#import "WebNSPasteboardExtras.h"

#import "DOMElementInternal.h"
#import "WebArchive.h"
#import "WebFrameInternal.h"
#import "WebHTMLViewInternal.h"
#import "WebNSURLExtras.h"
#import "WebResourcePrivate.h"
#import "WebURLsWithTitles.h"
#import "WebViewPrivate.h"
#import <WebCore/CachedImage.h>
#import <WebCore/ContainerNodeInlines.h>
#import <WebCore/DrawableImage.h>
#import <WebCore/Element.h>
#import <WebCore/Image.h>
#import <WebCore/LegacyNSPasteboardTypes.h>
#import <WebCore/MIMETypeRegistry.h>
#import <WebCore/NodeDocument.h>
#import <WebCore/PasteboardCustomData.h>
#import <WebCore/RenderAttachment.h>
#import <WebCore/RenderImage.h>
#import <WebKitLegacy/DOMExtensions.h>
#import <WebKitLegacy/DOMPrivate.h>
#import <wtf/Assertions.h>
#import <wtf/RetainPtr.h>
#import <wtf/StdLibExtras.h>


NSString * const WebURLPboardType = @"public.url";
NSString * const WebURLNamePboardType = @"public.url-name";

@implementation NSPasteboard (WebExtras)

+ (NSArray *)_web_writableTypesForURL
{
    static NeverDestroyed<RetainPtr<NSArray>> types = adoptNS([[NSArray alloc] initWithObjects:
        WebURLsWithTitlesPboardType,
        WebCore::legacyURLPasteboardTypeSingleton(),
        WebURLPboardType,
        WebURLNamePboardType,
        WebCore::legacyStringPasteboardTypeSingleton(),
        nil]);
    return types.get();
}

static NSArray *writableTypesForImageWithoutArchive()
{
    static NeverDestroyed types = [] {
        auto types = adoptNS([[NSMutableArray alloc] initWithObjects:WebCore::legacyTIFFPasteboardTypeSingleton(), nil]);
        [types addObjectsFromArray:[NSPasteboard _web_writableTypesForURL]];
        return types;
    }();
    return types.get().get();
}

static NSArray *writableTypesForImageWithArchive()
{
    static NeverDestroyed types = [] {
        auto types = adoptNS([writableTypesForImageWithoutArchive() mutableCopy]);
        [types addObject:WebCore::legacyRTFDPasteboardTypeSingleton()];
        [types addObject:protect(WebArchivePboardType)];
        return types;
    }();
    return types.get().get();
}

+ (NSArray *)_web_writableTypesForImageIncludingArchive:(BOOL)hasArchive
{
    return hasArchive ? writableTypesForImageWithArchive() : writableTypesForImageWithoutArchive();
}

+ (NSArray *)_web_dragTypesForURL
{
    return @[
        WebURLsWithTitlesPboardType,
        WebCore::legacyURLPasteboardTypeSingleton(),
        WebURLPboardType,
        WebURLNamePboardType,
        WebCore::legacyStringPasteboardTypeSingleton(),
        WebCore::legacyFilenamesPasteboardTypeSingleton(),
        WebCore::legacyFilesPromisePasteboardTypeSingleton(),
    ];
}

- (NSURL *)_web_bestURL
{
    NSArray *types = [self types];

    if ([types containsObject:WebCore::legacyURLPasteboardTypeSingleton()]) {
        NSURL *URLFromPasteboard = [NSURL URLFromPasteboard:self];
        NSString *scheme = [URLFromPasteboard scheme];
        if ([scheme isEqualToString:@"http"] || [scheme isEqualToString:@"https"]) {
            return [URLFromPasteboard _webkit_canonicalize];
        }
    }

    if ([types containsObject:WebCore::legacyStringPasteboardTypeSingleton()]) {
        NSString *URLString = [self stringForType:WebCore::legacyStringPasteboardTypeSingleton()];
        if ([URLString _webkit_looksLikeAbsoluteURL]) {
            NSURL *URL = [[NSURL _webkit_URLWithUserTypedString:URLString] _webkit_canonicalize];
            if (URL) {
                return URL;
            }
        }
    }

    if ([types containsObject:WebCore::legacyFilenamesPasteboardTypeSingleton()]) {
        NSArray *files = [self propertyListForType:WebCore::legacyFilenamesPasteboardTypeSingleton()];
        // FIXME: Maybe it makes more sense to allow multiple files and only use the first one?
        if ([files count] == 1) {
            NSString *file = [files objectAtIndex:0];
            // FIXME: We are filtering out directories because that's what the original code used to
            // do. Without this check, if the URL points to a local directory, Safari will open the
            // parent directory of the directory in Finder. This check should go away as soon as
            // possible.
            BOOL isDirectory;
            if ([[NSFileManager defaultManager] fileExistsAtPath:file isDirectory:&isDirectory] && isDirectory)
                return nil;
            return [[NSURL fileURLWithPath:file] _webkit_canonicalize];
        }
    }

    return nil;
}

- (void)_web_writeURL:(NSURL *)URL andTitle:(NSString *)title types:(NSArray *)types
{
    ASSERT(URL);

    if ([title length] == 0) {
        title = [[URL path] lastPathComponent];
        if ([title length] == 0)
            title = [URL _web_userVisibleString];
    }
    
    if ([types containsObject:WebCore::legacyURLPasteboardTypeSingleton()])
        [URL writeToPasteboard:self];
    if ([types containsObject:WebURLPboardType])
        [self setString:[URL _web_originalDataAsString] forType:WebURLPboardType];
    if ([types containsObject:WebURLNamePboardType])
        [self setString:title forType:WebURLNamePboardType];
    if ([types containsObject:WebCore::legacyStringPasteboardTypeSingleton()])
        [self setString:[URL _web_userVisibleString] forType:WebCore::legacyStringPasteboardTypeSingleton()];
    if ([types containsObject:WebURLsWithTitlesPboardType])
        [WebURLsWithTitles writeURLs:@[URL] andTitles:@[title] toPasteboard:self];
}

+ (int)_web_setFindPasteboardString:(NSString *)string withOwner:(id)owner
{
    NSPasteboard *findPasteboard = [NSPasteboard pasteboardWithName:NSPasteboardNameFind];
    [findPasteboard declareTypes:@[WebCore::legacyStringPasteboardTypeSingleton()] owner:owner];
    [findPasteboard setString:string forType:WebCore::legacyStringPasteboardTypeSingleton()];
    return [findPasteboard changeCount];
}

- (void)_web_writeFileWrapperAsRTFDAttachment:(NSFileWrapper *)wrapper
{
    auto attachment = adoptNS([[NSTextAttachment alloc] initWithFileWrapper:wrapper]);
    NSAttributedString *string = [NSAttributedString attributedStringWithAttachment:attachment.get()];
    
    NSData *RTFDData = [string RTFDFromRange:NSMakeRange(0, [string length]) documentAttributes:@{ }];
    [self setData:RTFDData forType:WebCore::legacyRTFDPasteboardTypeSingleton()];
}


- (void)_web_writePromisedRTFDFromArchive:(WebArchive*)archive containsImage:(BOOL)containsImage
{
    ASSERT(archive);
    // This image data is either the only subresource of an archive (HTML image case)
    // or the main resource (standalone image case).
    NSArray *subresources = [archive subresources];
    RetainPtr resource = [archive mainResource];
    if (containsImage && [subresources count] > 0) {
        WebResource *subresource = [subresources objectAtIndex:0];
        NSString *subresourceMIMEType = [subresource MIMEType];
        if (WebCore::MIMETypeRegistry::isSupportedImageMIMEType(StringImpl::create(subresourceMIMEType).get()) || WebCore::MIMETypeRegistry::isPDFMIMEType(StringImpl::create(subresourceMIMEType).get()))
            resource = subresource;
    }
    ASSERT(resource);

    ASSERT(!containsImage || WebCore::MIMETypeRegistry::isSupportedImageMIMEType(StringImpl::create([resource.get() MIMEType]).get()) || WebCore::MIMETypeRegistry::isPDFMIMEType(StringImpl::create([resource.get() MIMEType]).get()));
    if (!containsImage || WebCore::MIMETypeRegistry::isSupportedImageMIMEType(StringImpl::create([resource.get() MIMEType]).get()) || WebCore::MIMETypeRegistry::isPDFMIMEType(StringImpl::create([resource.get() MIMEType]).get()))
        [self _web_writeFileWrapperAsRTFDAttachment:[resource.get() _fileWrapperRepresentation]];
    
}

- (void)_web_writeImage:(NSImage *)image
                element:(DOMElement *)element
                    URL:(NSURL *)URL 
                  title:(NSString *)title
                archive:(WebArchive *)archive
                  types:(NSArray *)types
                 source:(WebHTMLView *)source
{
    ASSERT(image || element);
    ASSERT(URL);

    [self _web_writeURL:URL andTitle:title types:types];
    
    if ([types containsObject:WebCore::legacyTIFFPasteboardTypeSingleton()]) {
        if (image)
            [self setData:[image TIFFRepresentation] forType:WebCore::legacyTIFFPasteboardTypeSingleton()];
        else if (source && element) {
            auto result = [&] -> std::optional<std::pair<Ref<WebCore::CachedImage>, WebCore::ImageDrawDescriptor>> {
                RefPtr coreElement = core(element);
                if (!coreElement)
                    return std::nullopt;
                CheckedPtr renderImage = dynamicDowncast<WebCore::RenderImage>(coreElement->renderer());
                if (!renderImage)
                    return std::nullopt;
                RefPtr image = renderImage->cachedImage();
                if (!image)
                    return std::nullopt;
                auto drawableImage = renderImage->drawableImageForPasteboard();
                if (!drawableImage)
                    return std::nullopt;
                return std::pair { image.releaseNonNull(), WTF::move(drawableImage->descriptor) };
            }();
            if (result)
                [source setPromisedDragTIFFDataSource:result->first.ptr() descriptor:result->second];
            else
                [source clearPromisedDragTIFFDataSource];
        } else if (element)
            [self setData:[element _imageTIFFRepresentation] forType:WebCore::legacyTIFFPasteboardTypeSingleton()];
    }
    
    if (archive) {
        RetainPtr webArchivePboardType = WebArchivePboardType;
        if ([types containsObject:webArchivePboardType])
            [self setData:[archive data] forType:webArchivePboardType];
        return;
    }

    // We should not have declared types that we aren't going to write (4031826).
    ASSERT(![types containsObject:WebCore::legacyRTFDPasteboardTypeSingleton()]);
    ASSERT(![types containsObject:WebArchivePboardType]);
}

- (id)_web_declareAndWriteDragImageForElement:(DOMElement *)element
                                       URL:(NSURL *)URL 
                                     title:(NSString *)title
                                   archive:(WebArchive *)archive
                                    source:(WebHTMLView *)source
{
    ASSERT(self == [NSPasteboard pasteboardWithName:NSPasteboardNameDrag]);

    RetainPtr<NSString> extension = @"";
    RetainPtr<NSMutableArray> types = adoptNS([[NSMutableArray alloc] initWithObjects:WebCore::legacyFilesPromisePasteboardTypeSingleton(), nil]);
    RefPtr coreElement = core(element);
    RetainPtr originIdentifier = createNSString(protect(coreElement->document())->originIdentifierForPasteboard());
    RetainPtr<NSData> customDataBuffer;
    if (originIdentifier.get().length) {
        [types addObject:@(WebCore::PasteboardCustomData::cocoaType().characters())];
        WebCore::PasteboardCustomData customData;
        customData.setOrigin(StringImpl::create(originIdentifier.get()));
        customDataBuffer = customData.createSharedBuffer()->createNSData();
    }

    if (CheckedPtr renderer = coreElement->renderer()) {
        if (is<WebCore::RenderImage>(*renderer)) {
            if (RefPtr image = downcast<WebCore::RenderImage>(*renderer).cachedImage()) {
                // FIXME: This doesn't check errorOccured the way _web_writeImage does.
                extension = createNSString(protect(image->image())->filenameExtension());
                if (![extension length])
                    return nullptr;
                [types addObjectsFromArray:[NSPasteboard _web_writableTypesForImageIncludingArchive:(archive != nil)]];
                [self declareTypes:types.get() owner:source];
            }
        }
#if ENABLE(ATTACHMENT_ELEMENT)
        else if (is<WebCore::RenderAttachment>(*renderer)) {
            extension = URL.pathExtension;
            [types addObjectsFromArray:[NSPasteboard _web_dragTypesForURL]];
            [self declareTypes:types.get() owner:source];
            [self setPropertyList:@[title] forType:WebCore::legacyFilenamesPasteboardTypeSingleton()];
        }
#endif
    }

    [self _web_writeImage:nil element:element URL:URL title:title archive:archive types:types.get() source:source];
    if (customDataBuffer)
        [self setData:customDataBuffer.get() forType:@(WebCore::PasteboardCustomData::cocoaType().characters())];

    [self setPropertyList:@[extension.get()] forType:WebCore::legacyFilesPromisePasteboardTypeSingleton()];

    return source;
}

@end

#endif // !PLATFORM(IOS_FAMILY)
