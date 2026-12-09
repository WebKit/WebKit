/*
 * Copyright (C) 2017-2025 Apple Inc. All rights reserved.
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

#import "config.h"
#import "WebIconUtilities.h"

#if PLATFORM(COCOA)

#if PLATFORM(IOS_FAMILY)
#import "UIKitSPI.h"
#import <MobileCoreServices/MobileCoreServices.h>
#else
#import <CoreServices/CoreServices.h>
#endif

#import "CocoaImage.h"
#import "IconServicesSPI.h"
#import <AVFoundation/AVFoundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreMedia/CoreMedia.h>
#import <ImageIO/ImageIO.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#import <WebCore/FloatSize.h>
#import <WebCore/PlatformImage.h>
#import <WebCore/UTIUtilities.h>
#import <wtf/BlockPtr.h>
#import <wtf/Borrow.h>
#import <wtf/Box.h>
#import <wtf/CallbackAggregator.h>
#import <wtf/CompletionHandler.h>
#import <wtf/MathExtras.h>
#import <wtf/RetainPtr.h>
#import <wtf/RunLoop.h>
#import <wtf/SoftLinking.h>
#import <wtf/Vector.h>
#import <wtf/darwin/DispatchExtras.h>
#import <wtf/text/WTFString.h>

#import <pal/cf/CoreMediaSoftLink.h>
#import <pal/cocoa/AVFoundationSoftLink.h>

#if ENABLE(ATTACHMENT_ELEMENT)
SOFT_LINK_PRIVATE_FRAMEWORK(IconServices)
SOFT_LINK_CLASS(IconServices, ISIcon)
SOFT_LINK_CLASS(IconServices, ISImageDescriptor)
#endif

namespace WebKit {

static const CGFloat iconSideLength = 100;

static CGRect squareCropRectForSize(CGSize size)
{
    CGFloat smallerSide = std::min(size.width, size.height);
    CGRect cropRect = CGRectMake(0, 0, smallerSide, smallerSide);

    if (size.width < size.height)
        cropRect.origin.y = std::round((size.height - smallerSide) / 2);
    else
        cropRect.origin.x = std::round((size.width - smallerSide) / 2);

    return cropRect;
}

static WebCore::PlatformImagePtr squareImage(CGImageRef image)
{
    if (!image)
        return nil;

    CGSize imageSize = CGSizeMake(CGImageGetWidth(image), CGImageGetHeight(image));
    if (imageSize.width == imageSize.height)
        return image;

    CGRect squareCropRect = squareCropRectForSize(imageSize);
    return adoptCF(CGImageCreateWithImageInRect(image, squareCropRect));
}

static RetainPtr<CocoaImage> thumbnailSizedImageForImage(CGImageRef image)
{
    auto squaredImage = squareImage(image);
    if (!squaredImage)
        return nullptr;

    CGRect destinationRect = CGRectMake(0, 0, iconSideLength, iconSideLength);

    RetainPtr colorSpace = CGImageGetColorSpace(image);
    if (!CGColorSpaceSupportsOutput(colorSpace.get()))
        colorSpace = adoptCF(CGColorSpaceCreateWithName(kCGColorSpaceSRGB));

    auto context = adoptCF(CGBitmapContextCreate(nil, iconSideLength, iconSideLength, 8, 4 * iconSideLength, colorSpace.get(), kCGImageAlphaPremultipliedLast));

    CGContextSetInterpolationQuality(context.get(), kCGInterpolationHigh);
    CGContextDrawImage(context.get(), destinationRect, squaredImage.get());

    auto scaledImage = adoptCF(CGBitmapContextCreateImage(context.get()));

    RetainPtr thumbnailImage = scaledImage.get() ?: squaredImage.get();
#if USE(APPKIT)
    return adoptNS([[NSImage alloc] initWithCGImage:thumbnailImage.get() size:NSZeroSize]);
#else
    return adoptNS([[UIImage alloc] initWithCGImage:thumbnailImage.get()]);
#endif
}

RetainPtr<CocoaImage> fallbackIconForFile(NSURL *file)
{
    ASSERT_ARG(file, [file isFileURL]);

#if PLATFORM(MAC)
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    return [[NSWorkspace sharedWorkspace] iconForFileType:retainPtr([@"." stringByAppendingString:retainPtr(file.pathExtension).get()]).get()];
ALLOW_DEPRECATED_DECLARATIONS_END
#else
    NSError *error = nil;
    if (![file checkResourceIsReachableAndReturnError:&error])
        return nil;
    UIDocumentInteractionController *interactionController = [UIDocumentInteractionController interactionControllerWithURL:file];
    if (![interactionController.icons count])
        return nil;
    return thumbnailSizedImageForImage(RetainPtr<CGImageRef> { [protect(interactionController.icons[0]) CGImage] });
#endif
}

const CFStringRef kCGImageSourceEnableRestrictedDecoding = CFSTR("kCGImageSourceEnableRestrictedDecoding");

RetainPtr<CocoaImage> iconForImageFile(NSURL *file)
{
    ASSERT_ARG(file, [file isFileURL]);

    NSDictionary *options = @{
        (id)kCGImageSourceCreateThumbnailFromImageIfAbsent: @YES,
        (id)kCGImageSourceThumbnailMaxPixelSize: @(iconSideLength),
        (id)kCGImageSourceCreateThumbnailWithTransform: @YES,
        (id)kCGImageSourceEnableRestrictedDecoding: @YES
    };
    RetainPtr<CGImageSource> imageSource = adoptCF(CGImageSourceCreateWithURL((CFURLRef)file, 0));
    RetainPtr<CGImageRef> thumbnail = adoptCF(CGImageSourceCreateThumbnailAtIndex(imageSource.get(), 0, (CFDictionaryRef)options));
    if (!thumbnail) {
        LOG_ERROR("Error creating thumbnail image for image: %@", file);
        return fallbackIconForFile(file);
    }

    return thumbnailSizedImageForImage(thumbnail.get());
}

RetainPtr<CocoaImage> iconForVideoFile(NSURL *file)
{
    ASSERT_ARG(file, [file isFileURL]);

    RetainPtr<AVURLAsset> asset = adoptNS([PAL::allocAVURLAssetInstance() initWithURL:file options:nil]);
    RetainPtr<AVAssetImageGenerator> generator = adoptNS([PAL::allocAVAssetImageGeneratorInstance() initWithAsset:asset.get()]);
    [generator setAppliesPreferredTrackTransform:YES];

    NSError *error = nil;
ALLOW_DEPRECATED_DECLARATIONS_BEGIN
    RetainPtr<CGImageRef> imageRef = adoptCF([generator copyCGImageAtTime:PAL::kCMTimeZero actualTime:nil error:&error]);
ALLOW_DEPRECATED_DECLARATIONS_END
    if (!imageRef) {
        LOG_ERROR("Error creating image for video '%@': %@", file, error);
        return fallbackIconForFile(file);
    }

    return thumbnailSizedImageForImage(imageRef.get());
}

RetainPtr<CocoaImage> iconForFiles(const Vector<String>& filenames)
{
    if (!filenames.size())
        return nil;

    // FIXME: We should generate an icon showing multiple files here, if applicable. Currently, if there are multiple
    // files, we only use the first URL to generate an icon.
    RetainPtr file = adoptNS([[NSURL alloc] initFileURLWithPath:borrow(filenames)[0].createNSString().get() isDirectory:NO]);
    if (!file)
        return nil;

    ASSERT_ARG(file, [file isFileURL]);

    RetainPtr<NSString> fileExtension = file.get().pathExtension;
    if (!fileExtension.get().length)
        return nil;

    RetainPtr fileUTI = [UTType typeWithFilenameExtension:fileExtension.get()];
    if ([fileUTI conformsToType:UTTypeImage])
        return iconForImageFile(file.get());

    if ([fileUTI conformsToType:UTTypeMovie])
        return iconForVideoFile(file.get());

    return fallbackIconForFile(file.get());
}

#if ENABLE(ATTACHMENT_ELEMENT)

static bool isFolderType(const String& type)
{
    return equalLettersIgnoringASCIICase(type, "public.directory"_s)
        || equalLettersIgnoringASCIICase(type, "multipart/x-folder"_s)
        || equalLettersIgnoringASCIICase(type, "application/vnd.apple.folder"_s);
}

// Returns the type if it's specific enough to choose an icon with, or nil if we should keep looking.
static UTType *specificType(UTType *type)
{
    if (!type.isDeclared || [type isEqual:UTTypeData])
        return nil;
    return type;
}

static UTType *specificTypeForFileExtension(NSString *fileExtension)
{
    if (!fileExtension.length)
        return nil;
    return specificType([UTType typeWithFilenameExtension:fileExtension]);
}

static RetainPtr<ISIcon> iconForAttachmentAttributes(const String& fileExtension, const String& attachmentType, const String& title)
{
    auto iconForType = [](UTType *type) {
        return adoptNS([allocISIconInstance() initWithType:type.identifier]);
    };

    if (!attachmentType.isEmpty()) {
        if (isFolderType(attachmentType))
            return iconForType(UTTypeFolder);

        if (RetainPtr type = specificType([UTType typeWithIdentifier:attachmentType.createNSString()]))
            return iconForType(type);

        if (RetainPtr type = specificType([UTType typeWithIdentifier:WebCore::UTIFromMIMEType(attachmentType).createNSString()]))
            return iconForType(type);
    }

    if (RetainPtr type = specificTypeForFileExtension(fileExtension.createNSString()))
        return iconForType(type);

    RetainPtr<NSString> titleExtension = [title.createNSString() pathExtension];
    if (RetainPtr type = specificTypeForFileExtension(titleExtension))
        return iconForType(type);

    return iconForType(UTTypeData);
}

void iconForAttachment(const String& fileExtension, const String& attachmentType, const String& title, const WebCore::FloatSize& size, float scale, IncludeDownloadVariant includeDownloadVariant, CompletionHandler<void(RetainPtr<CGImageRef>&& icon, RetainPtr<CGImageRef>&& downloadIcon)>&& completionHandler)
{
#if PLATFORM(MAC)
    // Don't show a generic icon when we know nothing about the attachment.
    // This used to replace directory icons that came from the attachment's file wrapper.
    // FIXME: Directory attachments now get their file wrapper's icon and don't get here, so this may
    // be stale, and if not stale, it should probably be platform-agnostic?
    if (fileExtension.isNull() && attachmentType.isNull() && title.isNull())
        return completionHandler(nullptr, nullptr);
#endif

    auto iconImage = Box<RetainPtr<CGImageRef>>::create();
    auto downloadIconImage = Box<RetainPtr<CGImageRef>>::create();

    Ref aggregator = MainRunLoopCallbackAggregator::create([iconImage, downloadIconImage, completionHandler = WTF::move(completionHandler)] mutable {
        completionHandler(WTF::move(*iconImage), WTF::move(*downloadIconImage));
    });

    dispatch_async(globalDispatchQueueSingleton(QOS_CLASS_USER_INITIATED, 0), makeBlockPtr([fileExtension = fileExtension.isolatedCopy(), attachmentType = attachmentType.isolatedCopy(), title = title.isolatedCopy(), size, scale, includeDownloadVariant, iconImage, downloadIconImage, aggregator = WTF::move(aggregator)] {
        RetainPtr icon = iconForAttachmentAttributes(fileExtension, attachmentType, title);

        auto requestImage = [&](ISImageDescriptor *descriptor, Box<RetainPtr<CGImageRef>> result) {
            [icon getImageForImageDescriptor:descriptor completion:makeBlockPtr([result = WTF::move(result), aggregator](ISImage *image) {
                RunLoop::mainSingleton().dispatch([result, aggregator, cgImage = RetainPtr { [image CGImage] }] mutable {
                    *result = WTF::move(cgImage);
                });
            }).get()];
        };

        RetainPtr descriptor = adoptNS([allocISImageDescriptorInstance() initWithSize:size scale:scale]);
        requestImage(descriptor, iconImage);

        if (includeDownloadVariant == IncludeDownloadVariant::No || ![descriptor respondsToSelector:@selector(setDownloadVariant:)])
            return;

        RetainPtr downloadDescriptor = adoptNS([allocISImageDescriptorInstance() initWithSize:size scale:scale]);
        [downloadDescriptor setDownloadVariant:YES];
        requestImage(downloadDescriptor, downloadIconImage);
    }).get());
}

#endif // ENABLE(ATTACHMENT_ELEMENT)

}

#endif
