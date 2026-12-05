/*
 * Copyright (C) 2026 Apple Inc. All rights reserved.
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
#import "PreviewConverterMethodOverrides.h"

#import <ImageIO/CGImageSource.h>
#import <wtf/ObjCRuntimeExtras.h>
#import <wtf/SoftLinking.h>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wnullability-completeness"

@protocol TSPDataStorage <NSObject>
- (nullable CGDataProviderRef)newCGDataProvider;
- (nullable CGImageSourceRef)newCGImageSource;
@end

@interface TSPStreamDataStorage : NSObject <TSPDataStorage>
@end

@interface TSPFileDataStorage : TSPStreamDataStorage
@end

@interface TSPTemporaryDataStorageURL : NSURL
@end

@interface TSPTemporaryDataStorage : TSPFileDataStorage
@end

@protocol TSKExporter <NSObject>
@end

@protocol TSKRenderingExporter <TSKExporter>
- (BOOL)preparePage:(NSUInteger)pageNumber;
@end

@interface TSARenderingExporter : NSObject <TSKRenderingExporter>
- (CGRect)boundsRect;
@end

@interface TPRenderingExporter : TSARenderingExporter
@end

@interface TPRenderingExporterPageEntry : NSObject
@end

@interface TPRenderingExporter ()
@property (nonatomic, nullable) NSMutableArray<TPRenderingExporterPageEntry *> *outputPageList;
@end

@protocol TSARenderingExporterDelegate
- (CGContextRef _Nullable)newCGContextForURL:(NSURL *)url;
@end

@interface TSAPdfRenderingExporterDelegate : NSObject <TSARenderingExporterDelegate> {
    TSARenderingExporter *__weak mRenderingExporter;
    NSString *mPassphraseOpen;
    NSString *mPassphrasePrintCopy;
    BOOL mRequireOpenPassword;
    BOOL mRequireCopyPassword;
    BOOL mRequirePrintPassword;
}
@end

SOFT_LINK_PRIVATE_FRAMEWORK(iWorkImport)
SOFT_LINK_CLASS(iWorkImport, TSPTemporaryDataStorage)
SOFT_LINK_CLASS(iWorkImport, TSAPdfRenderingExporterDelegate)
SOFT_LINK_CLASS(iWorkImport, TPRenderingExporter)

static IMP originalCreateDirectoryAtPath;
static IMP originalInitWithContentsOfFile;
static IMP originalWriteToURL;
static IMP originalWriteToURLWithOptions;
static IMP originalCheckResourceIsReachable;
static IMP originalAttributesOfItemAtPath;
static IMP originalRemoveItemAtPath;
static IMP originalNewCGImageSource;
static IMP originalNewCGContextForURL;
static IMP originalPreparePage;

static HashMap<String, RetainPtr<NSData>>& temporaryFileData()
{
    static NeverDestroyed<HashMap<String, RetainPtr<NSData>>> tempFileData;
    return tempFileData.get();
}

constexpr ASCIILiteral iWorkPathPrefix = "com.apple.iwork.iWorkQuickLookGenerator"_s;

static BOOL createDirectoryAtPath(id self, SEL cmd, NSString *path, BOOL withIntermediateDirectories, NSDictionary<NSString *, id> * attributes, NSError **error)
{
    String filePath(path);
    if (filePath.containsIgnoringASCIICase(iWorkPathPrefix))
        return TRUE;
    return wtfCallIMP<BOOL>(originalCreateDirectoryAtPath, self, cmd, path, withIntermediateDirectories, attributes, error);
}

static NSData *initWithContentsOfFile(id self, SEL cmd, NSString *path)
{
    NSData *data = self;
    String filePath(path);
    if (filePath.containsIgnoringASCIICase(iWorkPathPrefix)) {
        RetainPtr cachedData = temporaryFileData().get(filePath);
        if (cachedData)
            return [data initWithData:cachedData.get()];
    }
    return wtfCallIMP<NSData *>(originalInitWithContentsOfFile, self, cmd, path);
}

static BOOL writeToURL(id self, SEL cmd, NSURL *url, BOOL atomically)
{
    RetainPtr<NSData> data = self;
    String filePath = String::fromUTF8([url fileSystemRepresentation]);
    if (filePath.containsIgnoringASCIICase(iWorkPathPrefix)) {
        temporaryFileData().set(filePath, data);
        return TRUE;
    }
    return wtfCallIMP<BOOL>(originalWriteToURL, self, cmd, url, atomically);
}

static BOOL writeToURLWithOptions(id self, SEL cmd, NSURL *url, NSDataWritingOptions options, NSError **error)
{
    RetainPtr<NSData> data = self;
    String filePath = String::fromUTF8([url fileSystemRepresentation]);
    if (filePath.containsIgnoringASCIICase(iWorkPathPrefix)) {
        temporaryFileData().set(filePath, data);
        return TRUE;
    }
    return wtfCallIMP<BOOL>(originalWriteToURLWithOptions, self, cmd, url, options, error);
}

static BOOL checkResourceIsReachable(id self, SEL cmd, NSError **error)
{
    NSURL *url = self;
    String filePath = String::fromUTF8([url fileSystemRepresentation]);
    if (filePath.containsIgnoringASCIICase(iWorkPathPrefix))
        return TRUE;
    return wtfCallIMP<BOOL>(originalCheckResourceIsReachable, self, cmd, error);
}

static NSDictionary *attributesOfItemAtPath(id self, SEL cmd, NSString* path, NSError **error)
{
    String filePath(path);
    if (filePath.containsIgnoringASCIICase(iWorkPathPrefix)) {
        RetainPtr data = temporaryFileData().get(filePath);
        if (data) {
            NSNumber *number = [NSNumber numberWithUnsignedLongLong:data.get().length];
            NSDictionary *dictionary = [NSDictionary dictionaryWithObject:number forKey:NSFileSize];
            return dictionary;
        }
    }
    return wtfCallIMP<NSDictionary*>(originalAttributesOfItemAtPath, self, cmd, path, error);
}

static BOOL removeItemAtPath(id self, SEL cmd, NSString* path, NSError **error)
{
    String filePath(path);
    if (filePath.containsIgnoringASCIICase(iWorkPathPrefix)) {
        temporaryFileData().remove(filePath);
        return TRUE;
    }
    return wtfCallIMP<BOOL>(originalRemoveItemAtPath, self, cmd, path, error);
}

static CGImageSourceRef newCGImageSource(id self, SEL cmd)
{
    TSPTemporaryDataStorage *storage = self;
    if (![storage.class isSubclassOfClass:getTSPTemporaryDataStorageClassSingleton()])
        return wtfCallIMP<CGImageSourceRef>(originalNewCGImageSource, self, cmd);
    TSPTemporaryDataStorageURL *url = [storage valueForKey:@"temporaryDataStorageURL"];
    String filePath = String::fromUTF8([url fileSystemRepresentation]);
    if (filePath.containsIgnoringASCIICase(iWorkPathPrefix)) {
        RetainPtr data = temporaryFileData().get(filePath);
        if (data)
            return CGImageSourceCreateWithData((__bridge CFDataRef)data.get(), nullptr);
    }
    return wtfCallIMP<CGImageSourceRef>(originalNewCGImageSource, self, cmd);
}

static CGContextRef newCGContextForURL(id self, SEL cmd, NSURL *url)
{
    String filePath = String::fromUTF8([url fileSystemRepresentation]);
    if (filePath.containsIgnoringASCIICase(iWorkPathPrefix)) {
        RetainPtr data = adoptNS([[NSMutableData alloc] initWithLength:0]);
        temporaryFileData().set(filePath, data);
        RetainPtr consumer = adoptCF(CGDataConsumerCreateWithCFData((__bridge CFMutableDataRef)data.get()));
        TSAPdfRenderingExporterDelegate *delegate = self;
        TPRenderingExporter *renderingExporter = [delegate valueForKey:@"mRenderingExporter"];
        NSNumber *requireOpenPassword = [delegate valueForKey:@"mRequireOpenPassword"];
        NSNumber *requireCopyPassword = [delegate valueForKey:@"mRequireCopyPassword"];
        NSNumber *requirePrintPassword = [delegate valueForKey:@"mRequirePrintPassword"];
        NSString *passphraseOpen = [delegate valueForKey:@"mPassphraseOpen"];
        NSString *passphrasePrintCopy = [delegate valueForKey:@"mPassphrasePrintCopy"];

        CGRect boundsRect = [renderingExporter boundsRect];
        CGRect mediaBox = { CGPointZero, boundsRect.size };

        RetainPtr docTitle = [[url lastPathComponent] stringByDeletingPathExtension];
        RetainPtr auxiliaryInfo = [NSMutableDictionary dictionaryWithObjectsAndKeys:[[NSBundle mainBundle] objectForInfoDictionaryKey:@"CFBundleName"], kCGPDFContextCreator, docTitle.get(), kCGPDFContextTitle, nil];

        if (requireOpenPassword.boolValue) {
            [auxiliaryInfo setObject:passphraseOpen forKey:(NSString *)kCGPDFContextOwnerPassword];
            [auxiliaryInfo setObject:passphraseOpen forKey:(NSString *)kCGPDFContextUserPassword];
            [auxiliaryInfo setObject:@(128) forKey:(NSString *)kCGPDFContextEncryptionKeyLength];
        }

        if (requireCopyPassword.boolValue || requirePrintPassword.boolValue) {
            if (requirePrintPassword.boolValue)
                [auxiliaryInfo setObject:(id)kCFBooleanFalse forKey:(NSString *)kCGPDFContextAllowsPrinting];
            if (requireCopyPassword.boolValue)
                [auxiliaryInfo setObject:(id)kCFBooleanFalse forKey:(NSString *)kCGPDFContextAllowsCopying];
            [auxiliaryInfo setObject:passphrasePrintCopy forKey:(NSString *)kCGPDFContextOwnerPassword];
        }

        return CGPDFContextCreate(consumer, &mediaBox, (__bridge CFDictionaryRef)auxiliaryInfo.get());
    }
    return wtfCallIMP<CGContextRef>(originalNewCGContextForURL, self, cmd, url);
}

static BOOL preparePage(id self, SEL cmd, NSUInteger pageNumber)
{
    TPRenderingExporter *exporter = self;
    if (![exporter.class isSubclassOfClass:getTPRenderingExporterClassSingleton()])
        return wtfCallIMP<BOOL>(originalPreparePage, self, cmd, pageNumber);
    // The index is 1 based.
    if (pageNumber > exporter.outputPageList.count)
        return FALSE;
    return wtfCallIMP<BOOL>(originalPreparePage, self, cmd, pageNumber);
}

namespace WebCore {

void initializeMethodOverrides()
{
    static bool initialized = false;
    if (initialized)
        return;
    initialized = true;

    Method methodCreateDirectoryAtPath = class_getInstanceMethod([NSFileManager class], @selector(createDirectoryAtPath:withIntermediateDirectories:attributes:error:));
    originalCreateDirectoryAtPath = method_setImplementation(methodCreateDirectoryAtPath, reinterpret_cast<IMP>(createDirectoryAtPath));

    Method methodInitWithContentsOfFile = class_getInstanceMethod([NSData class], @selector(initWithContentsOfFile:));
    originalInitWithContentsOfFile = method_setImplementation(methodInitWithContentsOfFile, reinterpret_cast<IMP>(initWithContentsOfFile));

    Method methodWriteToURL = class_getInstanceMethod([NSData class], @selector(writeToURL:atomically:));
    originalWriteToURL = method_setImplementation(methodWriteToURL, reinterpret_cast<IMP>(writeToURL));

    Method method = class_getInstanceMethod([NSData class], @selector(writeToURL:options:error:));
    originalWriteToURLWithOptions = method_setImplementation(method, reinterpret_cast<IMP>(writeToURLWithOptions));

    Method methodCheckResourceIsReachable = class_getInstanceMethod([NSURL class], @selector(checkResourceIsReachableAndReturnError:));
    originalCheckResourceIsReachable = method_setImplementation(methodCheckResourceIsReachable, reinterpret_cast<IMP>(checkResourceIsReachable));

    Method methodAttributesOfItemAtPath = class_getInstanceMethod([NSFileManager class], @selector(attributesOfItemAtPath:error:));
    originalAttributesOfItemAtPath = method_setImplementation(methodAttributesOfItemAtPath, reinterpret_cast<IMP>(attributesOfItemAtPath));

    Method methodRemoveItemAtPath = class_getInstanceMethod([NSFileManager class], @selector(removeItemAtPath:error:));
    originalRemoveItemAtPath = method_setImplementation(methodRemoveItemAtPath, reinterpret_cast<IMP>(removeItemAtPath));

    Method methodNewCGImageSource = class_getInstanceMethod(getTSPTemporaryDataStorageClassSingleton(), @selector(newCGImageSource));
    originalNewCGImageSource = method_setImplementation(methodNewCGImageSource, reinterpret_cast<IMP>(newCGImageSource));

    Method methodNewCGContextForURL = class_getInstanceMethod(getTSAPdfRenderingExporterDelegateClassSingleton(), @selector(newCGContextForURL:));
    originalNewCGContextForURL = method_setImplementation(methodNewCGContextForURL, reinterpret_cast<IMP>(newCGContextForURL));

    Method methodPreparePage = class_getInstanceMethod(getTPRenderingExporterClassSingleton(), @selector(preparePage:));
    originalPreparePage = method_setImplementation(methodPreparePage, reinterpret_cast<IMP>(preparePage));
}

}

#pragma clang diagnostic pop
