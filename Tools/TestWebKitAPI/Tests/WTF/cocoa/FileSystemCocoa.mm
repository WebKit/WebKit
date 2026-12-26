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
#import <wtf/FileSystem.h>

#import "Helpers/PlatformUtilities.h"
#import <wtf/RetainPtr.h>
#import <wtf/text/StringImpl.h>

static NSSet<NSString *> *temporaryEntriesWithPrefix(NSString *prefix)
{
    NSArray *entries = [NSFileManager.defaultManager contentsOfDirectoryAtPath:NSTemporaryDirectory() error:nil];
    return [NSSet setWithArray:[entries filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:@"SELF BEGINSWITH %@", prefix]]];
}

static RetainPtr<NSString> createFileThatIsNotAZipArchive()
{
    RetainPtr path = [NSTemporaryDirectory() stringByAppendingPathComponent:[NSUUID UUID].UUIDString];
    if (![@"this is not a zip archive" writeToFile:path.get() atomically:YES encoding:NSUTF8StringEncoding error:nil])
        return nil;
    return path;
}

TEST(FileSystemCocoa, ExtractTemporaryZipArchiveFailureDoesNotLeaveDirectory)
{
    RetainPtr sourcePath = createFileThatIsNotAZipArchive();
    ASSERT_TRUE(!!sourcePath);
    RefPtr sourcePathImpl = StringImpl::create(sourcePath.get());
    RetainPtr before = temporaryEntriesWithPrefix(@"WebKitExtractedArchive");

    auto result = FileSystem::extractTemporaryZipArchive(protect(sourcePathImpl));

    RetainPtr after = temporaryEntriesWithPrefix(@"WebKitExtractedArchive");
    [NSFileManager.defaultManager removeItemAtPath:sourcePath.get() error:nil];

    EXPECT_TRUE(!result);
    EXPECT_TRUE([before isEqualToSet:after.get()]);
}

TEST(FileSystemCocoa, CreateTemporaryZipArchiveFailureDoesNotLeaveFile)
{
    RetainPtr missingPath = [NSTemporaryDirectory() stringByAppendingPathComponent:[NSUUID UUID].UUIDString];
    RefPtr missingPathImpl = StringImpl::create(missingPath.get());
    RetainPtr before = temporaryEntriesWithPrefix(@"WebKitGeneratedFile");

    auto result = FileSystem::createTemporaryZipArchive(protect(missingPathImpl));

    RetainPtr after = temporaryEntriesWithPrefix(@"WebKitGeneratedFile");

    EXPECT_TRUE(!result);
    EXPECT_TRUE([before isEqualToSet:after.get()]);
}

TEST(FileSystemCocoa, CreateAndExtractTemporaryZipArchiveRoundTrip)
{
    RetainPtr directory = [NSTemporaryDirectory() stringByAppendingPathComponent:[NSUUID UUID].UUIDString];
    ASSERT_TRUE([NSFileManager.defaultManager createDirectoryAtPath:directory.get() withIntermediateDirectories:YES attributes:nil error:nil]);
    ASSERT_TRUE([@"hello" writeToFile:[directory stringByAppendingPathComponent:@"a.txt"] atomically:YES encoding:NSUTF8StringEncoding error:nil]);

    RefPtr directoryImpl = StringImpl::create(directory.get());
    auto archive = FileSystem::createTemporaryZipArchive(protect(directoryImpl));
    ASSERT_TRUE(!!archive);

    auto extracted = FileSystem::extractTemporaryZipArchive(protect(archive));
    ASSERT_TRUE(!!extracted);
    EXPECT_TRUE([NSFileManager.defaultManager fileExistsAtPath:[createNSString(extracted).get() stringByAppendingPathComponent:@"a.txt"]]);

    FileSystem::deleteFile(protect(archive));
    RefPtr extractionDirectory = FileSystem::parentPath(protect(extracted));
    FileSystem::deleteNonEmptyDirectory(protect(extractionDirectory));
    [NSFileManager.defaultManager removeItemAtPath:directory.get() error:nil];
}
