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

#if ENABLE(REMOTE_INSPECTOR) && ENABLE(WEBDRIVER_BIDI) && ENABLE(WK_WEB_EXTENSIONS_IN_WEBDRIVER)

#import "Helpers/PlatformUtilities.h"
#import "Helpers/Test.h"
#import <WebKit/WKProcessPoolPrivate.h>
#import <WebKit/WKWebExtension.h>
#import <WebKit/WKWebExtensionContext.h>
#import <WebKit/WKWebExtensionController.h>
#import <WebKit/WKWebExtensionControllerConfiguration.h>
#import <WebKit/_WKAutomationSession.h>
#import <WebKit/_WKAutomationSessionConfiguration.h>
#import <WebKit/_WKAutomationSessionDelegate.h>
#import <WebKit/_WKAutomationSessionPrivateForTesting.h>
#import <wtf/FileSystem.h>
#import <wtf/RetainPtr.h>

@interface TestBidiWebExtensionAutomationDelegate : NSObject <_WKAutomationSessionDelegate>
@property (nonatomic, readonly, strong) WKWebExtensionController *extensionController;
@property (nonatomic, readonly, copy) NSArray<NSNumber *> *receivedLoadOptions;
@property (nonatomic, readonly, copy) NSArray<NSString *> *unloadRequestedIdentifiers;
@property (nonatomic, readonly, copy) NSArray<NSString *> *unloadedIdentifiers;
@end

@implementation TestBidiWebExtensionAutomationDelegate {
    NSMutableDictionary<NSString *, WKWebExtensionContext *> *_contexts;
    NSMutableArray<NSNumber *> *_receivedLoadOptions;
    NSMutableArray<NSString *> *_unloadRequestedIdentifiers;
    NSMutableArray<NSString *> *_unloadedIdentifiers;
}

- (instancetype)init
{
    if (!(self = [super init]))
        return nil;

    _extensionController = [[WKWebExtensionController alloc] initWithConfiguration:[WKWebExtensionControllerConfiguration nonPersistentConfiguration]];
    _contexts = [[NSMutableDictionary alloc] init];
    _receivedLoadOptions = [[NSMutableArray alloc] init];
    _unloadRequestedIdentifiers = [[NSMutableArray alloc] init];
    _unloadedIdentifiers = [[NSMutableArray alloc] init];
    return self;
}

- (void)dealloc
{
    [_extensionController release];
    [_contexts release];
    [_receivedLoadOptions release];
    [_unloadRequestedIdentifiers release];
    [_unloadedIdentifiers release];
    [super dealloc];
}

- (NSArray<NSNumber *> *)receivedLoadOptions
{
    return [[_receivedLoadOptions copy] autorelease];
}

- (NSArray<NSString *> *)unloadRequestedIdentifiers
{
    return [[_unloadRequestedIdentifiers copy] autorelease];
}

- (NSArray<NSString *> *)unloadedIdentifiers
{
    return [[_unloadedIdentifiers copy] autorelease];
}

- (void)_automationSession:(_WKAutomationSession *)automationSession loadWebExtensionWithOptions:(_WKAutomationSessionWebExtensionResourceOptions)options resource:(NSString *)resource completionHandler:(void (^)(NSString *))completionHandler
{
    [_receivedLoadOptions addObject:@(options)];

    // Match embedders (like Safari) that only handle Base64 resources.
    if (options != _WKAutomationSessionWebExtensionResourceOptionsBase64) {
        completionHandler((NSString * _Nonnull)nil);
        return;
    }

    RetainPtr archiveData = adoptNS([[NSData alloc] initWithBase64EncodedString:resource options:NSDataBase64DecodingIgnoreUnknownCharacters]);
    if (![archiveData length]) {
        completionHandler((NSString * _Nonnull)nil);
        return;
    }

    NSString *temporaryFileName = [NSString stringWithFormat:@"TestWebKitAPIBidiExtension-%@.zip", NSUUID.UUID.UUIDString];
    NSURL *temporaryArchiveURL = [NSURL fileURLWithPath:[NSTemporaryDirectory() stringByAppendingPathComponent:temporaryFileName] isDirectory:NO];
    if (![archiveData writeToURL:temporaryArchiveURL options:NSDataWritingAtomic error:nil]) {
        completionHandler((NSString * _Nonnull)nil);
        return;
    }

    [WKWebExtension extensionWithResourceBaseURL:temporaryArchiveURL completionHandler:^(WKWebExtension *extension, NSError *error) {
        [NSFileManager.defaultManager removeItemAtURL:temporaryArchiveURL error:nil];

        if (!extension || error || extension.manifestVersion < 2) {
            completionHandler((NSString * _Nonnull)nil);
            return;
        }

        WKWebExtensionContext *context = [WKWebExtensionContext contextForExtension:extension];
        NSError *loadError = nil;
        if (![_extensionController loadExtensionContext:context error:&loadError] || loadError) {
            completionHandler((NSString * _Nonnull)nil);
            return;
        }

        _contexts[context.uniqueIdentifier] = context;
        completionHandler(context.uniqueIdentifier);
    }];
}

- (WKWebExtensionContext *)_automationSession:(_WKAutomationSession *)automationSession webExtensionContextForIdentifier:(NSString *)identifier
{
    return _contexts[identifier];
}

- (void)_automationSession:(_WKAutomationSession *)automationSession unloadWebExtensionWithIdentifier:(NSString *)identifier completionHandler:(void (^)(BOOL))completionHandler
{
    [_unloadRequestedIdentifiers addObject:identifier];

    WKWebExtensionContext *context = _contexts[identifier];
    if (!context) {
        completionHandler(NO);
        return;
    }

    BOOL unloaded = [_extensionController unloadExtensionContext:context error:nil];
    if (unloaded) {
        [_contexts removeObjectForKey:identifier];
        [_unloadedIdentifiers addObject:identifier];
    }
    completionHandler(unloaded);
}

@end

@interface TestBidiUnsupportedWebExtensionAutomationDelegate : NSObject <_WKAutomationSessionDelegate>
@end

@implementation TestBidiUnsupportedWebExtensionAutomationDelegate
@end

namespace TestWebKitAPI {

static NSString *bidiWebExtensionJSONString(id object)
{
    return adoptNS([[NSString alloc] initWithData:[NSJSONSerialization dataWithJSONObject:object options:0 error:nil] encoding:NSUTF8StringEncoding]).autorelease();
}

static id bidiWebExtensionJSONObject(NSString *string)
{
    return [NSJSONSerialization JSONObjectWithData:[string dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
}

class WebAutomationBidiWebExtension : public testing::Test {
public:
    void SetUp() override
    {
        RetainPtr sessionConfiguration = adoptNS([_WKAutomationSessionConfiguration new]);
        m_session = adoptNS([[_WKAutomationSession alloc] initWithConfiguration:sessionConfiguration.get()]);
        [m_session setSessionIdentifier:@"BidiWebExtensionTest"];

        m_delegate = adoptNS([TestBidiWebExtensionAutomationDelegate new]);
        [m_session setDelegate:m_delegate.get()];

        m_processPool = adoptNS([WKProcessPool new]);
        [m_processPool _setAutomationSession:m_session.get()];

        m_bidiMessages = adoptNS([NSMutableArray new]);
        m_automationReplies = adoptNS([NSMutableArray new]);
        [m_session _setMessageToFrontendHandlerForTesting:^(NSString *message) {
            NSDictionary *automationMessage = bidiWebExtensionJSONObject(message);
            if (automationMessage[@"id"] && !automationMessage[@"method"]) {
                [m_automationReplies addObject:automationMessage];
                return;
            }
            if (![automationMessage[@"method"] isEqualToString:@"Automation.bidiMessageSent"])
                return;
            [m_bidiMessages addObject:bidiWebExtensionJSONObject(automationMessage[@"params"][@"message"])];
        }];
    }

    void TearDown() override
    {
        for (NSString *path in m_temporaryPaths.get())
            [NSFileManager.defaultManager removeItemAtPath:path error:nil];

        [m_session setDelegate:nil];
        [m_session _setMessageToFrontendHandlerForTesting:nil];
        [m_processPool _setAutomationSession:nil];
    }

    NSDictionary *sendBidiCommand(NSString *method, NSDictionary *parameters)
    {
        NSNumber *commandID = @(++m_lastCommandID);
        NSString *bidiCommand = bidiWebExtensionJSONString(@{ @"id": commandID, @"method": method, @"params": parameters });
        [m_session _dispatchMessageFromRemoteForTesting:bidiWebExtensionJSONString(@{ @"id": commandID, @"method": @"Automation.processBidiMessage", @"params": @{ @"message": bidiCommand } })];

        NSDictionary *response = nil;
        Util::waitFor([&] {
            for (NSDictionary *message in m_bidiMessages.get()) {
                if ([message[@"id"] isEqual:commandID])
                    response = message;
            }
            return !!response;
        });
        return response;
    }

    NSDictionary *sendAutomationCommand(NSString *method, NSDictionary *parameters)
    {
        NSNumber *commandID = @(++m_lastCommandID);
        [m_session _dispatchMessageFromRemoteForTesting:bidiWebExtensionJSONString(@{ @"id": commandID, @"method": method, @"params": parameters })];

        NSDictionary *reply = nil;
        Util::waitFor([&] {
            for (NSDictionary *message in m_automationReplies.get()) {
                if ([message[@"id"] isEqual:commandID])
                    reply = message;
            }
            return !!reply;
        });
        return reply;
    }

    NSString *createTemporaryExtensionDirectory(NSDictionary *manifest)
    {
        NSString *directory = [NSTemporaryDirectory() stringByAppendingPathComponent:[NSString stringWithFormat:@"WebAutomationBidiExtension-%@", NSUUID.UUID.UUIDString]];
        [NSFileManager.defaultManager createDirectoryAtPath:directory withIntermediateDirectories:YES attributes:nil error:nil];
        if (!m_temporaryPaths)
            m_temporaryPaths = adoptNS([NSMutableArray new]);
        [m_temporaryPaths addObject:directory];

        if (manifest) {
            NSData *manifestData = [NSJSONSerialization dataWithJSONObject:manifest options:0 error:nil];
            [manifestData writeToFile:[directory stringByAppendingPathComponent:@"manifest.json"] atomically:YES];
        }
        return directory;
    }

    NSString *createTemporaryZipArchiveForExtensionDirectory(NSString *directory)
    {
        String archivePath = FileSystem::createTemporaryZipArchive(StringImpl::create(directory).get());
        EXPECT_FALSE(archivePath.isNull());
        NSString *nsArchivePath = archivePath.createNSString().autorelease();
        [m_temporaryPaths addObject:nsArchivePath];
        return nsArchivePath;
    }

    NSString *createTemporaryCrxArchiveFromZip(NSString *zipPath)
    {
        NSData *zipData = [NSData dataWithContentsOfFile:zipPath];
        EXPECT_NOT_NULL(zipData);

        RetainPtr crxData = adoptNS([[NSMutableData alloc] initWithBytes:"Cr24\x03\x00\x00\x00\x00\x00\x00\x00" length:12]);
        [crxData appendData:zipData];

        NSString *crxPath = [NSTemporaryDirectory() stringByAppendingPathComponent:[NSString stringWithFormat:@"WebAutomationBidiExtension-%@.crx", NSUUID.UUID.UUIDString]];
        [crxData writeToFile:crxPath atomically:YES];
        [m_temporaryPaths addObject:crxPath];
        return crxPath;
    }

    RetainPtr<_WKAutomationSession> m_session;
    RetainPtr<TestBidiWebExtensionAutomationDelegate> m_delegate;
    RetainPtr<WKProcessPool> m_processPool;
    RetainPtr<NSMutableArray<NSDictionary *>> m_bidiMessages;
    RetainPtr<NSMutableArray<NSDictionary *>> m_automationReplies;
    RetainPtr<NSMutableArray<NSString *>> m_temporaryPaths;
    unsigned m_lastCommandID { 0 };
};

static NSDictionary *validManifest()
{
    return @{
        @"manifest_version": @3,
        @"name": @"Test BiDi Extension",
        @"description": @"Test BiDi Extension",
        @"version": @"1.0",
    };
}

TEST_F(WebAutomationBidiWebExtension, InstallAndUninstallFromPath)
{
    NSString *extensionDirectory = createTemporaryExtensionDirectory(validManifest());

    NSDictionary *installResponse = sendBidiCommand(@"webExtension.install", @{
        @"extensionData": @{
            @"type": @"path",
            @"path": extensionDirectory,
        },
    });
    ASSERT_NOT_NULL(installResponse);
    EXPECT_WK_STREQ("success", (NSString *)installResponse[@"type"]);

    NSString *extensionID = installResponse[@"result"][@"extension"];
    EXPECT_GT(extensionID.length, 0u);
    EXPECT_EQ(1u, m_delegate.get().extensionController.extensionContexts.count);
    EXPECT_EQ(1u, m_delegate.get().receivedLoadOptions.count);
    EXPECT_EQ(_WKAutomationSessionWebExtensionResourceOptionsBase64, m_delegate.get().receivedLoadOptions.firstObject.integerValue);

    NSDictionary *uninstallResponse = sendBidiCommand(@"webExtension.uninstall", @{
        @"extension": extensionID,
    });
    ASSERT_NOT_NULL(uninstallResponse);
    EXPECT_WK_STREQ("success", (NSString *)uninstallResponse[@"type"]);
    EXPECT_EQ(0u, m_delegate.get().extensionController.extensionContexts.count);

    NSDictionary *secondUninstallResponse = sendBidiCommand(@"webExtension.uninstall", @{
        @"extension": extensionID,
    });
    ASSERT_NOT_NULL(secondUninstallResponse);
    EXPECT_WK_STREQ("error", (NSString *)secondUninstallResponse[@"type"]);
    EXPECT_WK_STREQ("no such web extension", (NSString *)secondUninstallResponse[@"error"]);
}

TEST_F(WebAutomationBidiWebExtension, InstallFromArchivePathZipAndCrx)
{
    NSString *extensionDirectory = createTemporaryExtensionDirectory(validManifest());
    NSString *zipPath = createTemporaryZipArchiveForExtensionDirectory(extensionDirectory);
    NSString *crxPath = createTemporaryCrxArchiveFromZip(zipPath);

    for (NSString *archivePath in @[ zipPath, crxPath ]) {
        NSDictionary *installResponse = sendBidiCommand(@"webExtension.install", @{
            @"extensionData": @{
                @"type": @"archivePath",
                @"path": archivePath,
            },
        });
        ASSERT_NOT_NULL(installResponse);
        EXPECT_WK_STREQ("success", (NSString *)installResponse[@"type"]);
        EXPECT_EQ(_WKAutomationSessionWebExtensionResourceOptionsBase64, m_delegate.get().receivedLoadOptions.lastObject.integerValue);

        NSString *extensionID = installResponse[@"result"][@"extension"];
        EXPECT_GT(extensionID.length, 0u);

        NSDictionary *uninstallResponse = sendBidiCommand(@"webExtension.uninstall", @{
            @"extension": extensionID,
        });
        EXPECT_WK_STREQ("success", (NSString *)uninstallResponse[@"type"]);
    }
}

TEST_F(WebAutomationBidiWebExtension, InstallFromBase64)
{
    NSString *extensionDirectory = createTemporaryExtensionDirectory(validManifest());
    NSString *zipPath = createTemporaryZipArchiveForExtensionDirectory(extensionDirectory);
    NSData *zipData = [NSData dataWithContentsOfFile:zipPath];
    NSString *base64String = [zipData base64EncodedStringWithOptions:0];

    NSDictionary *installResponse = sendBidiCommand(@"webExtension.install", @{
        @"extensionData": @{
            @"type": @"base64",
            @"value": base64String,
        },
    });
    ASSERT_NOT_NULL(installResponse);
    EXPECT_WK_STREQ("success", (NSString *)installResponse[@"type"]);
    NSString *extensionID = installResponse[@"result"][@"extension"];
    EXPECT_GT(extensionID.length, 0u);

    NSDictionary *invalidBase64Response = sendBidiCommand(@"webExtension.install", @{
        @"extensionData": @{
            @"type": @"base64",
            @"value": @"not a base64",
        },
    });
    EXPECT_WK_STREQ("error", (NSString *)invalidBase64Response[@"type"]);
    EXPECT_WK_STREQ("unknown error", (NSString *)invalidBase64Response[@"error"]);

    for (NSString *invalidZipBase64 in @[ @"", @"dGVzdA==" ]) {
        NSDictionary *response = sendBidiCommand(@"webExtension.install", @{
            @"extensionData": @{
                @"type": @"base64",
                @"value": invalidZipBase64,
            },
        });
        EXPECT_WK_STREQ("error", (NSString *)response[@"type"]);
        EXPECT_WK_STREQ("invalid web extension", (NSString *)response[@"error"]);
    }
}

TEST_F(WebAutomationBidiWebExtension, InstallInvalidArguments)
{
    NSArray<NSDictionary *> *invalidPayloads = @[
        @{ @"extensionData": @"not-an-object" },
        @{ @"extensionData": @{ } },
        @{ @"extensionData": @{ @"type": @42 } },
        @{ @"extensionData": @{ @"type": @"unknown-type" } },
        @{ @"extensionData": @{ @"type": @"path" } },
        @{ @"extensionData": @{ @"type": @"path", @"path": @42 } },
        @{ @"extensionData": @{ @"type": @"archivePath" } },
        @{ @"extensionData": @{ @"type": @"archivePath", @"path": @NO } },
        @{ @"extensionData": @{ @"type": @"base64" } },
        @{ @"extensionData": @{ @"type": @"base64", @"value": @[] } },
    ];

    for (NSDictionary *params in invalidPayloads) {
        NSDictionary *response = sendBidiCommand(@"webExtension.install", params);
        ASSERT_NOT_NULL(response);
        EXPECT_WK_STREQ("error", (NSString *)response[@"type"]);
        EXPECT_WK_STREQ("invalid argument", (NSString *)response[@"error"]);
    }
}

TEST_F(WebAutomationBidiWebExtension, InstallInvalidWebExtensionAndMissingPaths)
{
    NSString *extensionDirectory = createTemporaryExtensionDirectory(validManifest());
    NSString *zipPath = createTemporaryZipArchiveForExtensionDirectory(extensionDirectory);
    NSString *missingManifestDirectory = createTemporaryExtensionDirectory(nil);

    for (NSString *type in @[ @"path", @"archivePath" ]) {
        for (NSString *missingPath in @[ @"", @"/nonexistent/path/for/webextension" ]) {
            NSDictionary *response = sendBidiCommand(@"webExtension.install", @{
                @"extensionData": @{
                    @"type": type,
                    @"path": missingPath,
                },
            });
            EXPECT_WK_STREQ("error", (NSString *)response[@"type"]);
            EXPECT_WK_STREQ("unknown error", (NSString *)response[@"error"]);
        }
    }

    // Archive file passed to type: "path" must fail with invalid web extension.
    NSDictionary *archiveAsPathResponse = sendBidiCommand(@"webExtension.install", @{
        @"extensionData": @{
            @"type": @"path",
            @"path": zipPath,
        },
    });
    EXPECT_WK_STREQ("error", (NSString *)archiveAsPathResponse[@"type"]);
    EXPECT_WK_STREQ("invalid web extension", (NSString *)archiveAsPathResponse[@"error"]);

    // Directory passed to type: "archivePath" must fail with invalid web extension.
    NSDictionary *dirAsArchiveResponse = sendBidiCommand(@"webExtension.install", @{
        @"extensionData": @{
            @"type": @"archivePath",
            @"path": extensionDirectory,
        },
    });
    EXPECT_WK_STREQ("error", (NSString *)dirAsArchiveResponse[@"type"]);
    EXPECT_WK_STREQ("invalid web extension", (NSString *)dirAsArchiveResponse[@"error"]);

    // Directory without manifest.json must fail with invalid web extension.
    NSDictionary *missingManifestResponse = sendBidiCommand(@"webExtension.install", @{
        @"extensionData": @{
            @"type": @"path",
            @"path": missingManifestDirectory,
        },
    });
    EXPECT_WK_STREQ("error", (NSString *)missingManifestResponse[@"type"]);
    EXPECT_WK_STREQ("invalid web extension", (NSString *)missingManifestResponse[@"error"]);

    // Directory with unsupported/missing manifest_version must fail with invalid web extension.
    NSString *missingVersionDirectory = createTemporaryExtensionDirectory(@{
        @"name": @"Missing Manifest Version",
        @"version": @"1.0",
    });
    NSDictionary *missingVersionResponse = sendBidiCommand(@"webExtension.install", @{
        @"extensionData": @{
            @"type": @"path",
            @"path": missingVersionDirectory,
        },
    });
    EXPECT_WK_STREQ("error", (NSString *)missingVersionResponse[@"type"]);
    EXPECT_WK_STREQ("invalid web extension", (NSString *)missingVersionResponse[@"error"]);
}

TEST_F(WebAutomationBidiWebExtension, UninstallInvalidAndMissing)
{
    for (id invalidExtension in @[ @42, @NO, @{ }, @[] ]) {
        NSDictionary *response = sendBidiCommand(@"webExtension.uninstall", @{
            @"extension": invalidExtension,
        });
        EXPECT_WK_STREQ("error", (NSString *)response[@"type"]);
        EXPECT_WK_STREQ("invalid argument", (NSString *)response[@"error"]);
    }

    for (NSString *missingExtension in @[ @"", @"unknown-ext" ]) {
        NSDictionary *response = sendBidiCommand(@"webExtension.uninstall", @{
            @"extension": missingExtension,
        });
        EXPECT_WK_STREQ("error", (NSString *)response[@"type"]);
        EXPECT_WK_STREQ("no such web extension", (NSString *)response[@"error"]);
    }
    EXPECT_EQ(0u, m_delegate.get().unloadRequestedIdentifiers.count);
}

TEST_F(WebAutomationBidiWebExtension, UnsupportedWhenDelegateLacksWebExtensionSupport)
{
    RetainPtr unsupportedDelegate = adoptNS([TestBidiUnsupportedWebExtensionAutomationDelegate new]);
    [m_session setDelegate:unsupportedDelegate.get()];

    NSString *extensionDirectory = createTemporaryExtensionDirectory(validManifest());

    NSDictionary *installResponse = sendBidiCommand(@"webExtension.install", @{
        @"extensionData": @{
            @"type": @"path",
            @"path": extensionDirectory,
        },
    });
    EXPECT_WK_STREQ("error", (NSString *)installResponse[@"type"]);
    EXPECT_WK_STREQ("unsupported operation", (NSString *)installResponse[@"error"]);

    NSDictionary *uninstallResponse = sendBidiCommand(@"webExtension.uninstall", @{
        @"extension": @"test",
    });
    EXPECT_WK_STREQ("error", (NSString *)uninstallResponse[@"type"]);
    EXPECT_WK_STREQ("no such web extension", (NSString *)uninstallResponse[@"error"]);
}

TEST_F(WebAutomationBidiWebExtension, SessionWillEndUnloadsInstalledExtensions)
{
    NSString *extensionDirectory = createTemporaryExtensionDirectory(validManifest());

    NSDictionary *installResponse = sendBidiCommand(@"webExtension.install", @{
        @"extensionData": @{
            @"type": @"path",
            @"path": extensionDirectory,
        },
    });
    ASSERT_NOT_NULL(installResponse);
    EXPECT_WK_STREQ("success", (NSString *)installResponse[@"type"]);
    NSString *extensionID = installResponse[@"result"][@"extension"];
    EXPECT_EQ(1u, m_delegate.get().extensionController.extensionContexts.count);

    [m_processPool _setAutomationSession:nil];

    EXPECT_EQ(0u, m_delegate.get().extensionController.extensionContexts.count);
    EXPECT_TRUE([m_delegate.get().unloadedIdentifiers containsObject:extensionID]);
}

TEST_F(WebAutomationBidiWebExtension, BrowsingContextCommandsRejectExtensionPageHandles)
{
    NSString *extensionDirectory = createTemporaryExtensionDirectory(@{
        @"manifest_version": @3,
        @"name": @"Test BiDi Extension",
        @"description": @"Test BiDi Extension",
        @"version": @"1.0",
        @"background": @{ @"scripts": @[ @"background.js" ], @"persistent": @NO },
    });
    [@"" writeToFile:[extensionDirectory stringByAppendingPathComponent:@"background.js"] atomically:YES encoding:NSUTF8StringEncoding error:nil];

    NSDictionary *installResponse = sendBidiCommand(@"webExtension.install", @{
        @"extensionData": @{
            @"type": @"path",
            @"path": extensionDirectory,
        },
    });
    ASSERT_NOT_NULL(installResponse);
    EXPECT_WK_STREQ("success", (NSString *)installResponse[@"type"]);
    NSString *extensionID = installResponse[@"result"][@"extension"];

    NSDictionary *pagesReply = sendAutomationCommand(@"Automation.getWebExtensionPages", @{ @"identifier": extensionID });
    ASSERT_NOT_NULL(pagesReply);
    NSArray *pages = pagesReply[@"result"][@"pages"];
    ASSERT_EQ(1u, pages.count);
    NSString *handle = pages.firstObject[@"handle"];
    EXPECT_GT(handle.length, 0u);

    NSDictionary *commands = @{
        @"browsingContext.activate": @{ @"context": handle },
        @"browsingContext.close": @{ @"context": handle },
        @"browsingContext.getTree": @{ @"root": handle },
        @"browsingContext.navigate": @{ @"context": handle, @"url": @"about:blank" },
        @"browsingContext.reload": @{ @"context": handle },
        @"script.evaluate": @{ @"expression": @"1", @"target": @{ @"context": handle }, @"awaitPromise": @NO },
        @"script.getRealms": @{ @"context": handle },
    };
    for (NSString *method in commands) {
        NSDictionary *response = sendBidiCommand(method, commands[method]);
        ASSERT_NOT_NULL(response);
        EXPECT_WK_STREQ("error", (NSString *)response[@"type"]);
        EXPECT_WK_STREQ("no such frame", (NSString *)response[@"error"]);
    }
}

TEST_F(WebAutomationBidiWebExtension, SessionWillEndDoesNotUnloadWhenDelegateClearedBeforeDetach)
{
    NSString *extensionDirectory = createTemporaryExtensionDirectory(validManifest());

    NSDictionary *installResponse = sendBidiCommand(@"webExtension.install", @{
        @"extensionData": @{
            @"type": @"path",
            @"path": extensionDirectory,
        },
    });
    ASSERT_NOT_NULL(installResponse);
    EXPECT_WK_STREQ("success", (NSString *)installResponse[@"type"]);
    EXPECT_EQ(1u, m_delegate.get().extensionController.extensionContexts.count);

    [m_session setDelegate:nil];
    [m_processPool _setAutomationSession:nil];

    EXPECT_EQ(0u, m_delegate.get().unloadRequestedIdentifiers.count);
    EXPECT_EQ(0u, m_delegate.get().unloadedIdentifiers.count);
    EXPECT_EQ(1u, m_delegate.get().extensionController.extensionContexts.count);
}

} // namespace TestWebKitAPI

#endif // ENABLE(REMOTE_INSPECTOR) && ENABLE(WEBDRIVER_BIDI) && ENABLE(WK_WEB_EXTENSIONS_IN_WEBDRIVER)
