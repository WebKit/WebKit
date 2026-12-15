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

#if ENABLE(BLOCKING_OF_WEBCONTENT_FILE_WRITE)

#import <ImageIO/CGImageSource.h>
#import <wtf/FileSystem.h>
#import <wtf/Lock.h>
#import <wtf/ObjCRuntimeExtras.h>
#import <wtf/SoftLinking.h>

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wnullability-completeness"

@protocol TSPDataStorage <NSObject>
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

SOFT_LINK_PRIVATE_FRAMEWORK_OPTIONAL(iWorkImport)
SOFT_LINK_CLASS_OPTIONAL(iWorkImport, TSPTemporaryDataStorage)
SOFT_LINK_CLASS_OPTIONAL(iWorkImport, TSAPdfRenderingExporterDelegate)
SOFT_LINK_CLASS_OPTIONAL(iWorkImport, TPRenderingExporter)

static IMP originalCreateDirectoryAtPath;
static IMP originalInitWithContentsOfFile;
static IMP originalWriteToURL;
static IMP originalWriteToURLWithOptions;
static IMP originalCheckResourceIsReachable;
static IMP originalAttributesOfItemAtPath;
static IMP originalRemoveItemAtPath;
static IMP originalRemoveItemAtURL;
static IMP originalNewCGImageSource;
static IMP originalNewCGContextForURL;
static IMP originalPreparePage;

static Lock temporaryFileDataLock;

static HashMap<String, RetainPtr<NSData>>& temporaryFileData()
{
    static NeverDestroyed<HashMap<String, RetainPtr<NSData>>> tempFileData;
    return tempFileData.get();
}

constexpr ASCIILiteral quickLookPathSubstring = "com.apple.iwork.iWorkQuickLookGenerator"_s;
static NSString *nsQuickLookPathSubstring = @"com.apple.iwork.iWorkQuickLookGenerator";

static BOOL createDirectoryAtPath(id self, SEL cmd, NSString *path, BOOL withIntermediateDirectories, NSDictionary<NSString *, id> * attributes, NSError **error)
{
    if ([path rangeOfString:nsQuickLookPathSubstring options:NSCaseInsensitiveSearch].location != NSNotFound)
        return TRUE;
    return wtfCallIMP<BOOL>(originalCreateDirectoryAtPath, self, cmd, path, withIntermediateDirectories, attributes, error);
}

static NSData *initWithContentsOfFile(id self, SEL cmd, NSString *path)
{
    if ([path rangeOfString:nsQuickLookPathSubstring options:NSCaseInsensitiveSearch].location != NSNotFound) {
        NSData *data = self;
        String filePath = String::fromUTF8(path.fileSystemRepresentation);
        Locker locker(temporaryFileDataLock);
        RetainPtr cachedData = temporaryFileData().get(filePath);
        if (cachedData)
            return [data initWithData:cachedData.get()];
    }
    return wtfCallIMP<NSData *>(originalInitWithContentsOfFile, self, cmd, path);
}

static BOOL writeToURL(id self, SEL cmd, NSURL *url, BOOL atomically)
{
    String filePath = String::fromUTF8([url fileSystemRepresentation]);
    if (filePath.containsIgnoringASCIICase(quickLookPathSubstring)) {
        RetainPtr<NSData> data = adoptNS([self copy]);
        Locker locker(temporaryFileDataLock);
        temporaryFileData().set(filePath, data);
        return TRUE;
    }
    return wtfCallIMP<BOOL>(originalWriteToURL, self, cmd, url, atomically);
}

static BOOL writeToURLWithOptions(id self, SEL cmd, NSURL *url, NSDataWritingOptions options, NSError **error)
{
    String filePath = String::fromUTF8([url fileSystemRepresentation]);
    if (filePath.containsIgnoringASCIICase(quickLookPathSubstring)) {
        RetainPtr<NSData> data = adoptNS([self copy]);
        Locker locker(temporaryFileDataLock);
        temporaryFileData().set(filePath, data);
        return TRUE;
    }
    return wtfCallIMP<BOOL>(originalWriteToURLWithOptions, self, cmd, url, options, error);
}

static BOOL checkResourceIsReachable(id self, SEL cmd, NSError **error)
{
    NSURL *url = self;
    String filePath = String::fromUTF8([url fileSystemRepresentation]);
    if (filePath.containsIgnoringASCIICase(quickLookPathSubstring))
        return TRUE;
    return wtfCallIMP<BOOL>(originalCheckResourceIsReachable, self, cmd, error);
}

static NSDictionary *attributesOfItemAtPath(id self, SEL cmd, NSString* path, NSError **error)
{
    if ([path rangeOfString:nsQuickLookPathSubstring options:NSCaseInsensitiveSearch].location != NSNotFound) {
        String filePath = String::fromUTF8(path.fileSystemRepresentation);
        Locker locker(temporaryFileDataLock);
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
    if ([path rangeOfString:nsQuickLookPathSubstring options:NSCaseInsensitiveSearch].location != NSNotFound) {
        String filePath = String::fromUTF8(path.fileSystemRepresentation);
        Locker locker(temporaryFileDataLock);
        temporaryFileData().removeIf([&](auto& keyAndValue) {
            return filePath == keyAndValue.key || FileSystem::isAncestor(filePath.impl(), keyAndValue.key.impl());
        });
        return YES;
    }
    return wtfCallIMP<BOOL>(originalRemoveItemAtPath, self, cmd, path, error);
}

static BOOL removeItemAtURL(id self, SEL cmd, NSURL* url, NSError **error)
{
    String filePath = String::fromUTF8(url.fileSystemRepresentation);
    if (filePath.containsIgnoringASCIICase(quickLookPathSubstring)) {
        Locker locker(temporaryFileDataLock);
        temporaryFileData().removeIf([&](auto& keyAndValue) {
            return filePath == keyAndValue.key || FileSystem::isAncestor(filePath.impl(), keyAndValue.key.impl());
        });
        return YES;
    }
    return wtfCallIMP<BOOL>(originalRemoveItemAtURL, self, cmd, url, error);
}

static CGImageSourceRef newCGImageSource(id self, SEL cmd)
{
    TSPTemporaryDataStorage *storage = self;
    const char *temporaryDataStorageURLString = "temporaryDataStorageURL";
    if (![storage.class isSubclassOfClass:getTSPTemporaryDataStorageClassSingleton()] || !class_getInstanceVariable([storage class], temporaryDataStorageURLString))
        return wtfCallIMP<CGImageSourceRef>(originalNewCGImageSource, self, cmd);
    TSPTemporaryDataStorageURL *url = [storage valueForKey:[NSString stringWithUTF8String:temporaryDataStorageURLString]];
    String filePath = String::fromUTF8([url fileSystemRepresentation]);
    if (filePath.containsIgnoringASCIICase(quickLookPathSubstring)) {
        Locker locker(temporaryFileDataLock);
        RetainPtr data = temporaryFileData().get(filePath);
        if (data)
            return CGImageSourceCreateWithData((__bridge CFDataRef)data.get(), nullptr);
    }
    return wtfCallIMP<CGImageSourceRef>(originalNewCGImageSource, self, cmd);
}

static CGContextRef newCGContextForURL(id self, SEL cmd, NSURL *url)
{
    String filePath = String::fromUTF8([url fileSystemRepresentation]);
    if (filePath.containsIgnoringASCIICase(quickLookPathSubstring)) {
        TSAPdfRenderingExporterDelegate *delegate = self;
        const char* mRenderingExporterKey = "mRenderingExporter";
        const char* mRequireOpenPasswordKey = "mRequireOpenPassword";
        const char* mRequireCopyPasswordKey = "mRequireCopyPassword";
        const char* mRequirePrintPasswordKey = "mRequirePrintPassword";
        const char* mPassphraseOpenKey = "mPassphraseOpen";
        const char* mPassphrasePrintCopyKey = "mPassphrasePrintCopy";
        if (!class_getInstanceVariable(delegate.class, mRenderingExporterKey)
            || !class_getInstanceVariable(delegate.class, mRequireOpenPasswordKey)
            || !class_getInstanceVariable(delegate.class, mRequireCopyPasswordKey)
            || !class_getInstanceVariable(delegate.class, mRequirePrintPasswordKey)
            || !class_getInstanceVariable(delegate.class, mPassphraseOpenKey)
            || !class_getInstanceVariable(delegate.class, mPassphrasePrintCopyKey))
            return wtfCallIMP<CGContextRef>(originalNewCGContextForURL, self, cmd, url);

        RetainPtr data = adoptNS([[NSMutableData alloc] initWithLength:0]);
        RetainPtr consumer = adoptCF(CGDataConsumerCreateWithCFData((__bridge CFMutableDataRef)data.get()));
        {
            Locker locker(temporaryFileDataLock);
            temporaryFileData().set(filePath, data);
        }

        TPRenderingExporter *renderingExporter = [delegate valueForKey:[NSString stringWithUTF8String:mRenderingExporterKey]];
        NSNumber *requireOpenPassword = [delegate valueForKey:[NSString stringWithUTF8String:mRequireOpenPasswordKey]];
        NSNumber *requireCopyPassword = [delegate valueForKey:[NSString stringWithUTF8String:mRequireCopyPasswordKey]];
        NSNumber *requirePrintPassword = [delegate valueForKey:[NSString stringWithUTF8String:mRequirePrintPasswordKey]];
        NSString *passphraseOpen = [delegate valueForKey:[NSString stringWithUTF8String:mPassphraseOpenKey]];
        NSString *passphrasePrintCopy = [delegate valueForKey:[NSString stringWithUTF8String:mPassphrasePrintCopyKey]];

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

// The original method has a bug where the outputPageList array is indexed out of bounds, which is why this method is overridden.
static BOOL preparePage(id self, SEL cmd, NSUInteger pageNumber)
{
    TPRenderingExporter *exporter = self;
    if (![exporter.class isSubclassOfClass:getTPRenderingExporterClassSingleton()])
        return wtfCallIMP<BOOL>(originalPreparePage, self, cmd, pageNumber);
    // The index is 1 based.
    if (!pageNumber || pageNumber > exporter.outputPageList.count)
        return FALSE;
    return wtfCallIMP<BOOL>(originalPreparePage, self, cmd, pageNumber);
}

namespace WebCore {

void initializeMethodOverrides()
{
    Method methodCreateDirectoryAtPath = class_getInstanceMethod([NSFileManager class], @selector(createDirectoryAtPath:withIntermediateDirectories:attributes:error:));
    originalCreateDirectoryAtPath = method_getImplementation(methodCreateDirectoryAtPath);
    method_setImplementation(methodCreateDirectoryAtPath, reinterpret_cast<IMP>(createDirectoryAtPath));

    Method methodInitWithContentsOfFile = class_getInstanceMethod([NSData class], @selector(initWithContentsOfFile:));
    originalInitWithContentsOfFile = method_getImplementation(methodInitWithContentsOfFile);
    method_setImplementation(methodInitWithContentsOfFile, reinterpret_cast<IMP>(initWithContentsOfFile));

    Method methodWriteToURL = class_getInstanceMethod([NSData class], @selector(writeToURL:atomically:));
    originalWriteToURL = method_getImplementation(methodWriteToURL);
    method_setImplementation(methodWriteToURL, reinterpret_cast<IMP>(writeToURL));

    Method methodWriteToURLWithOptions = class_getInstanceMethod([NSData class], @selector(writeToURL:options:error:));
    originalWriteToURLWithOptions = method_getImplementation(methodWriteToURLWithOptions);
    method_setImplementation(methodWriteToURLWithOptions, reinterpret_cast<IMP>(writeToURLWithOptions));

    Method methodCheckResourceIsReachable = class_getInstanceMethod([NSURL class], @selector(checkResourceIsReachableAndReturnError:));
    originalCheckResourceIsReachable = method_getImplementation(methodCheckResourceIsReachable);
    method_setImplementation(methodCheckResourceIsReachable, reinterpret_cast<IMP>(checkResourceIsReachable));

    Method methodAttributesOfItemAtPath = class_getInstanceMethod([NSFileManager class], @selector(attributesOfItemAtPath:error:));
    originalAttributesOfItemAtPath = method_getImplementation(methodAttributesOfItemAtPath);
    method_setImplementation(methodAttributesOfItemAtPath, reinterpret_cast<IMP>(attributesOfItemAtPath));

    Method methodRemoveItemAtPath = class_getInstanceMethod([NSFileManager class], @selector(removeItemAtPath:error:));
    originalRemoveItemAtPath = method_getImplementation(methodRemoveItemAtPath);
    method_setImplementation(methodRemoveItemAtPath, reinterpret_cast<IMP>(removeItemAtPath));

    Method methodRemoveItemAtURL = class_getInstanceMethod([NSFileManager class], @selector(removeItemAtURL:error:));
    originalRemoveItemAtURL = method_getImplementation(methodRemoveItemAtURL);
    method_setImplementation(methodRemoveItemAtURL, reinterpret_cast<IMP>(removeItemAtURL));

    Method methodNewCGImageSource = class_getInstanceMethod(getTSPTemporaryDataStorageClassSingleton(), @selector(newCGImageSource));
    originalNewCGImageSource = method_getImplementation(methodNewCGImageSource);
    method_setImplementation(methodNewCGImageSource, reinterpret_cast<IMP>(newCGImageSource));

    Method methodNewCGContextForURL = class_getInstanceMethod(getTSAPdfRenderingExporterDelegateClassSingleton(), @selector(newCGContextForURL:));
    originalNewCGContextForURL = method_getImplementation(methodNewCGContextForURL);
    method_setImplementation(methodNewCGContextForURL, reinterpret_cast<IMP>(newCGContextForURL));

    Method methodPreparePage = class_getInstanceMethod(getTPRenderingExporterClassSingleton(), @selector(preparePage:));
    originalPreparePage = method_getImplementation(methodPreparePage);
    method_setImplementation(methodPreparePage, reinterpret_cast<IMP>(preparePage));
}

}

#pragma clang diagnostic pop

#endif // ENABLE(BLOCKING_OF_WEBCONTENT_FILE_WRITE)
