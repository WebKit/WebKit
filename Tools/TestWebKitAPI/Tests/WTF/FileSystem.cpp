/*
 * Copyright (C) 2015 Canon Inc. All rights reserved.
 * Copyright (C) 2017-2022 Apple Inc. All rights reserved.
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

#include "Helpers/Test.h"
#include "Helpers/Utilities.h"
#include <ranges>
#include <wtf/FileHandle.h>
#include <wtf/FileSystem.h>
#include <wtf/MainThread.h>
#include <wtf/MappedFileData.h>
#include <wtf/StdLibExtras.h>
#include <wtf/text/MakeString.h>

namespace TestWebKitAPI {

constexpr auto FileSystemTestData = "This is a test"_s;

static void createTestFile(StringImpl* path)
{
    auto written = FileSystem::overwriteEntireFile(path, byteCast<uint8_t>(FileSystemTestData.span()));
    EXPECT_TRUE(written);
    EXPECT_GE(*written, 0u);
}

// FIXME: Refactor FileSystemTest and FragmentedSharedBufferTest as a single class.
class FileSystemTest : public testing::Test {
public:
    void SetUp() override
    {
        WTF::initializeMainThread();

        // create temp file.
        auto result = FileSystem::openTemporaryFile("tempTestFile"_s);
        m_tempFilePath = result.first;
        auto handle = WTF::move(result.second);
        handle.write(byteCast<uint8_t>(FileSystemTestData.span()));
        handle = { };

        m_tempFileSymlinkPath = FileSystem::createTemporaryFile("tempTestFile-symlink"_s);
        FileSystem::deleteFile(protect(m_tempFileSymlinkPath));
        FileSystem::createSymbolicLink(protect(m_tempFilePath), protect(m_tempFileSymlinkPath));

        // Create temp directory.
        m_tempEmptyFolderPath = FileSystem::createTemporaryFile("tempEmptyFolder"_s);
        FileSystem::deleteFile(protect(m_tempEmptyFolderPath));
        FileSystem::makeAllDirectories(protect(m_tempEmptyFolderPath));

        m_tempEmptyFolderSymlinkPath = FileSystem::createTemporaryFile("tempEmptyFolder-symlink"_s);
        FileSystem::deleteFile(protect(m_tempEmptyFolderSymlinkPath));
        FileSystem::createSymbolicLink(protect(m_tempEmptyFolderPath), protect(m_tempEmptyFolderSymlinkPath));

        m_tempEmptyFilePath = FileSystem::createTemporaryFile("tempEmptyTestFile"_s);
        m_spaceContainingFilePath = FileSystem::createTemporaryFile("temp Empty Test File"_s);
        m_bangContainingFilePath = FileSystem::createTemporaryFile("temp!Empty!Test!File"_s);
        m_quoteContainingFilePath = FileSystem::createTemporaryFile("temp\"Empty\"TestFile"_s);
    }

    void TearDown() override
    {
        FileSystem::deleteFile(protect(m_tempFilePath));
        FileSystem::deleteFile(protect(m_tempFileSymlinkPath));
        FileSystem::deleteNonEmptyDirectory(protect(m_tempEmptyFolderPath));
        FileSystem::deleteFile(protect(m_tempEmptyFolderSymlinkPath));
        FileSystem::deleteFile(protect(m_tempEmptyFilePath));
        FileSystem::deleteFile(protect(m_spaceContainingFilePath));
        FileSystem::deleteFile(protect(m_bangContainingFilePath));
        FileSystem::deleteFile(protect(m_quoteContainingFilePath));
    }

    StringImpl* tempFilePath() const LIFETIME_BOUND { return m_tempFilePath.get(); }
    StringImpl* tempFileSymlinkPath() const LIFETIME_BOUND { return m_tempFileSymlinkPath.get(); }
    StringImpl* tempEmptyFolderPath() const LIFETIME_BOUND { return m_tempEmptyFolderPath.get(); }
    StringImpl* tempEmptyFolderSymlinkPath() const LIFETIME_BOUND { return m_tempEmptyFolderSymlinkPath.get(); }
    StringImpl* tempEmptyFilePath() const LIFETIME_BOUND { return m_tempEmptyFilePath.get(); }
    StringImpl* spaceContainingFilePath() const LIFETIME_BOUND { return m_spaceContainingFilePath.get(); }
    StringImpl* bangContainingFilePath() const LIFETIME_BOUND { return m_bangContainingFilePath.get(); }
    StringImpl* quoteContainingFilePath() const LIFETIME_BOUND { return m_quoteContainingFilePath.get(); }

private:
    RefPtr<StringImpl> m_tempFilePath;
    RefPtr<StringImpl> m_tempFileSymlinkPath;
    RefPtr<StringImpl> m_tempEmptyFolderPath;
    RefPtr<StringImpl> m_tempEmptyFolderSymlinkPath;
    RefPtr<StringImpl> m_tempEmptyFilePath;
    RefPtr<StringImpl> m_spaceContainingFilePath;
    RefPtr<StringImpl> m_bangContainingFilePath;
    RefPtr<StringImpl> m_quoteContainingFilePath;
};

TEST_F(FileSystemTest, MappingMissingFile)
{
    auto mappedFileData = FileSystem::mapFile("not_existing_file"_si, FileSystem::MappedFileMode::Shared);
    EXPECT_FALSE(!!mappedFileData);
}

TEST_F(FileSystemTest, MappingExistingFile)
{
    auto mappedFileData = FileSystem::mapFile(protect(tempFilePath()), FileSystem::MappedFileMode::Shared);
    EXPECT_TRUE(!!mappedFileData);
    EXPECT_TRUE(mappedFileData->size() == strlen(FileSystemTestData));
    EXPECT_TRUE(contains(FileSystemTestData.span(), mappedFileData->span()));
}

TEST_F(FileSystemTest, MappingExistingEmptyFile)
{
    auto mappedFileData = FileSystem::mapFile(protect(tempEmptyFilePath()), FileSystem::MappedFileMode::Shared);
    EXPECT_TRUE(!!mappedFileData);
    EXPECT_TRUE(!!*mappedFileData);
    EXPECT_EQ(mappedFileData->size(), 0u);
}

TEST_F(FileSystemTest, FilesHaveSameVolume)
{
    EXPECT_TRUE(FileSystem::filesHaveSameVolume(protect(tempFilePath()), protect(spaceContainingFilePath())));
    EXPECT_TRUE(FileSystem::filesHaveSameVolume(protect(spaceContainingFilePath()), protect(bangContainingFilePath())));
    EXPECT_TRUE(FileSystem::filesHaveSameVolume(protect(bangContainingFilePath()), protect(quoteContainingFilePath())));
}

TEST_F(FileSystemTest, fileType)
{
    auto doesNotExistPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "does-not-exist"_s);
    EXPECT_FALSE(FileSystem::fileType(doesNotExistPath));

    EXPECT_EQ(FileSystem::fileType(protect(tempFilePath())), FileSystem::FileType::Regular);
    EXPECT_EQ(FileSystem::fileType(protect(tempFileSymlinkPath())), FileSystem::FileType::SymbolicLink);
    EXPECT_EQ(FileSystem::fileType(protect(tempEmptyFolderSymlinkPath())), FileSystem::FileType::SymbolicLink);
    EXPECT_EQ(FileSystem::fileType(protect(tempEmptyFolderPath())), FileSystem::FileType::Directory);

    // Symlink to file symlink case.
    auto symlinkToFileSymlinkPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "symlinkToSymlink"_s);
    EXPECT_TRUE(FileSystem::createSymbolicLink(protect(tempFileSymlinkPath()), symlinkToFileSymlinkPath));
    EXPECT_EQ(FileSystem::fileType(symlinkToFileSymlinkPath), FileSystem::FileType::SymbolicLink);

    // Symlink to directory symlink case.
    auto symlinkToDirectorySymlinkPath = FileSystem::createTemporaryFile("tempTestFile-symlink"_s);
    FileSystem::deleteFile(symlinkToDirectorySymlinkPath);
    EXPECT_TRUE(FileSystem::createSymbolicLink(protect(tempEmptyFolderSymlinkPath()), symlinkToDirectorySymlinkPath));
    EXPECT_EQ(FileSystem::fileType(symlinkToDirectorySymlinkPath), FileSystem::FileType::SymbolicLink);

    // Broken file symlink case.
    EXPECT_TRUE(FileSystem::deleteFile(protect(tempFilePath())));
    EXPECT_EQ(FileSystem::fileType(protect(tempFileSymlinkPath())), FileSystem::FileType::SymbolicLink);

    // Broken directory symlink case.
    EXPECT_TRUE(FileSystem::deleteNonEmptyDirectory(protect(tempEmptyFolderPath())));
    EXPECT_EQ(FileSystem::fileType(protect(tempEmptyFolderSymlinkPath())), FileSystem::FileType::SymbolicLink);
}

#if OS(UNIX)
// FIXME: https://webkit.org/b/283603 Test crashes on Windows
TEST_F(FileSystemTest, fileTypeFollowingSymlinks)
{
    auto doesNotExistPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "does-not-exist"_s);
    EXPECT_FALSE(FileSystem::fileTypeFollowingSymlinks(doesNotExistPath));

    EXPECT_EQ(FileSystem::fileTypeFollowingSymlinks(protect(tempFilePath())), FileSystem::FileType::Regular);
    EXPECT_EQ(FileSystem::fileTypeFollowingSymlinks(protect(tempFileSymlinkPath())), FileSystem::FileType::Regular);
    EXPECT_EQ(FileSystem::fileTypeFollowingSymlinks(protect(tempEmptyFolderSymlinkPath())), FileSystem::FileType::Directory);
    EXPECT_EQ(FileSystem::fileTypeFollowingSymlinks(protect(tempEmptyFolderPath())), FileSystem::FileType::Directory);

    // Symlink to file symlink case.
    auto symlinkToFileSymlinkPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "symlinkToSymlink"_s);
    EXPECT_TRUE(FileSystem::createSymbolicLink(protect(tempFileSymlinkPath()), symlinkToFileSymlinkPath));
    EXPECT_EQ(FileSystem::fileTypeFollowingSymlinks(symlinkToFileSymlinkPath), FileSystem::FileType::Regular);

    // Symlink to directory symlink case.
    auto symlinkToDirectorySymlinkPath = FileSystem::createTemporaryFile("tempTestFile-symlink"_s);
    FileSystem::deleteFile(symlinkToDirectorySymlinkPath);
    EXPECT_TRUE(FileSystem::createSymbolicLink(protect(tempEmptyFolderSymlinkPath()), symlinkToDirectorySymlinkPath));
    EXPECT_EQ(FileSystem::fileTypeFollowingSymlinks(symlinkToDirectorySymlinkPath), FileSystem::FileType::Directory);

    // Broken file symlink case.
    EXPECT_TRUE(FileSystem::deleteFile(protect(tempFilePath())));
    EXPECT_FALSE(FileSystem::fileTypeFollowingSymlinks(protect(tempFileSymlinkPath())));

    // Broken directory symlink case.
    EXPECT_TRUE(FileSystem::deleteNonEmptyDirectory(protect(tempEmptyFolderPath())));
    EXPECT_FALSE(FileSystem::fileTypeFollowingSymlinks(protect(tempEmptyFolderSymlinkPath())));
}

TEST_F(FileSystemTest, isHiddenFile)
{
    auto hiddenFilePath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), ".hiddenFile"_s);
    EXPECT_TRUE(FileSystem::isHiddenFile(hiddenFilePath));

    EXPECT_FALSE(FileSystem::isHiddenFile(protect(tempFilePath())));
}
#endif

TEST_F(FileSystemTest, UnicodeDirectoryName)
{
    RefPtr path = StringImpl::fromUTF8("/test/a\u0308lo/test.txt");
    RefPtr directoryName = FileSystem::parentPath(path);
    RefPtr expectedDirectoryName = StringImpl::fromUTF8("/test/a\u0308lo");
    EXPECT_TRUE(equal(expectedDirectoryName, directoryName));
}

// ===========================================================
// Tests for all the combinations for openFile, in this order:
// Level 1: ExistingFile, NonExistingFile
// Level 2: Truncate, ReadWrite, ReadOnly
// Level 3: default, FailIfFileExists

// =================== ExistingFile ==========================

// --------------------- Truncate ----------------------------
TEST_F(FileSystemTest, openExistingFileTruncate)
{
    auto handle = FileSystem::openFile(protect(tempFilePath()), FileSystem::FileOpenMode::Truncate, FileSystem::FileAccessPermission::All, { }, false);
    EXPECT_TRUE(!!handle);
    // Check the existing file WAS truncated when the operation succeded.
    EXPECT_EQ(FileSystem::fileSize(protect(tempFilePath())), 0);
    // Write data to it and check the file size grows.
    handle.write(byteCast<uint8_t>(FileSystemTestData.span()));
    EXPECT_EQ(FileSystem::fileSize(protect(tempFilePath())), strlen(FileSystemTestData));
}

TEST_F(FileSystemTest, openExistingFileTruncateFailIfFileExists)
{
    auto handle = FileSystem::openFile(protect(tempFilePath()), FileSystem::FileOpenMode::Truncate, FileSystem::FileAccessPermission::All, { }, true);
    EXPECT_TRUE(!handle);
    // Check the existing file wasn't truncated when the operation failed.
    EXPECT_EQ(FileSystem::fileSize(protect(tempFilePath())), strlen(FileSystemTestData));
}

// -------------------- ReadWrite ----------------------------
TEST_F(FileSystemTest, openExistingFileReadWrite)
{
    auto handle = FileSystem::openFile(protect(tempFilePath()), FileSystem::FileOpenMode::ReadWrite, FileSystem::FileAccessPermission::All, { }, false);
    EXPECT_TRUE(!!handle);
    // ReadWrite mode shouldn't truncate the contents of the file.
    EXPECT_EQ(FileSystem::fileSize(protect(tempFilePath())), strlen(FileSystemTestData));
    // Write data to it and check the file size grows.
    handle.write(byteCast<uint8_t>(FileSystemTestData.span()));
    handle.write(byteCast<uint8_t>(FileSystemTestData.span()));
    EXPECT_EQ(FileSystem::fileSize(protect(tempFilePath())), strlen(FileSystemTestData) * 2);
}

TEST_F(FileSystemTest, openExistingFileReadWriteFailIfFileExists)
{
    auto handle = FileSystem::openFile(protect(tempFilePath()), FileSystem::FileOpenMode::ReadWrite, FileSystem::FileAccessPermission::All, { }, true);
    EXPECT_TRUE(!handle);
    // Check the existing file wasn't truncated when the operation failed.
    EXPECT_EQ(FileSystem::fileSize(protect(tempFilePath())), strlen(FileSystemTestData));
}

// --------------------- ReadOnly ----------------------------
TEST_F(FileSystemTest, openExistingFileReadOnly)
{
    auto handle = FileSystem::openFile(protect(tempFilePath()), FileSystem::FileOpenMode::Read, FileSystem::FileAccessPermission::All);
    EXPECT_TRUE(!!handle);
    EXPECT_EQ(FileSystem::fileSize(protect(tempFilePath())), strlen(FileSystemTestData));
}

// ================== NonExistingFile ========================

// --------------------- Truncate ----------------------------

TEST_F(FileSystemTest, openNonExistingFileTruncate)
{
    auto doesNotExistPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "does-not-exist"_s);
    EXPECT_FALSE(FileSystem::fileExists(doesNotExistPath));

    auto handle = FileSystem::openFile(doesNotExistPath, FileSystem::FileOpenMode::Truncate, FileSystem::FileAccessPermission::All, { }, false);
    EXPECT_TRUE(!!handle);

    // The file exists at the latest by the time we request a flush (or close the handle).
    handle.flush();
    EXPECT_TRUE(FileSystem::fileExists(doesNotExistPath));
}

TEST_F(FileSystemTest, openNonExistingFileTruncateFailIfFileExists)
{
    auto doesNotExistPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "does-not-exist"_s);
    EXPECT_FALSE(FileSystem::fileExists(doesNotExistPath));

    auto handle = FileSystem::openFile(doesNotExistPath, FileSystem::FileOpenMode::Truncate, FileSystem::FileAccessPermission::All, { }, true);
    EXPECT_TRUE(!!handle);

    // The file exists at the latest by the time we request a flush (or close the handle).
    handle.flush();
    EXPECT_TRUE(FileSystem::fileExists(doesNotExistPath));
}

// -------------------- ReadWrite ----------------------------

TEST_F(FileSystemTest, openNonExistingFileReadWrite)
{
    auto doesNotExistPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "does-not-exist"_s);
    EXPECT_FALSE(FileSystem::fileExists(doesNotExistPath));

    auto handle = FileSystem::openFile(doesNotExistPath, FileSystem::FileOpenMode::ReadWrite, FileSystem::FileAccessPermission::All, { }, false);
    EXPECT_TRUE(!!handle);

    // The file exists at the latest by the time we request a flush (or close the handle).
    handle.flush();
    EXPECT_TRUE(FileSystem::fileExists(doesNotExistPath));
}
TEST_F(FileSystemTest, openNonExistingFileReadWriteFailIfFileExists)
{
    auto doesNotExistPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "does-not-exist"_s);
    EXPECT_FALSE(FileSystem::fileExists(doesNotExistPath));

    auto handle = FileSystem::openFile(doesNotExistPath, FileSystem::FileOpenMode::ReadWrite, FileSystem::FileAccessPermission::All, { }, true);
    EXPECT_TRUE(!!handle);

    // The file exists at the latest by the time we request a flush (or close the handle).
    handle.flush();
    EXPECT_TRUE(FileSystem::fileExists(doesNotExistPath));
}

// --------------------- ReadOnly ----------------------------
TEST_F(FileSystemTest, openNonExistingFileReadOnly)
{
    auto doesNotExistPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "does-not-exist"_s);
    EXPECT_FALSE(FileSystem::fileExists(doesNotExistPath));

    auto handle = FileSystem::openFile(doesNotExistPath, FileSystem::FileOpenMode::Read, FileSystem::FileAccessPermission::All);
    EXPECT_TRUE(!handle);
}

// ===========================================================

TEST_F(FileSystemTest, deleteNonEmptyDirectory)
{
    auto temporaryTestFolder = FileSystem::createTemporaryFile("deleteNonEmptyDirectoryTest"_s);

    EXPECT_TRUE(FileSystem::deleteFile(temporaryTestFolder));
    EXPECT_TRUE(FileSystem::makeAllDirectories(FileSystem::pathByAppendingComponents(temporaryTestFolder, std::initializer_list<StringView>({ "subfolder"_s }))));
    createTestFile(FileSystem::pathByAppendingComponent(temporaryTestFolder, "file1.txt"_s));
    createTestFile(FileSystem::pathByAppendingComponent(temporaryTestFolder, "file2.txt"_s));
    createTestFile(FileSystem::pathByAppendingComponents(temporaryTestFolder, std::initializer_list<StringView>({ "subfolder"_s, "file3.txt"_s })));
    createTestFile(FileSystem::pathByAppendingComponents(temporaryTestFolder, std::initializer_list<StringView>({ "subfolder"_s, "file4.txt"_s })));
    EXPECT_FALSE(FileSystem::deleteEmptyDirectory(temporaryTestFolder));
    EXPECT_TRUE(FileSystem::fileExists(temporaryTestFolder));
    EXPECT_TRUE(FileSystem::deleteNonEmptyDirectory(temporaryTestFolder));
    EXPECT_FALSE(FileSystem::fileExists(temporaryTestFolder));
}

TEST_F(FileSystemTest, fileExists)
{
    EXPECT_TRUE(FileSystem::fileExists(protect(tempFilePath())));
    EXPECT_TRUE(FileSystem::fileExists(protect(tempFileSymlinkPath())));
    EXPECT_TRUE(FileSystem::fileExists(protect(tempEmptyFilePath())));
    EXPECT_TRUE(FileSystem::fileExists(protect(tempEmptyFolderPath())));
    EXPECT_FALSE(FileSystem::fileExists(FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "does-not-exist"_s)));
}

TEST_F(FileSystemTest, fileExistsBrokenSymlink)
{
    auto doesNotExistPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "does-not-exist"_s);
    auto symlinkPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "does-not-exist-symlink"_s);
    EXPECT_TRUE(FileSystem::createSymbolicLink(doesNotExistPath, symlinkPath));
    EXPECT_FALSE(FileSystem::fileExists(doesNotExistPath));
    EXPECT_FALSE(FileSystem::fileExists(symlinkPath)); // fileExists() follows symlinks.
    EXPECT_EQ(FileSystem::fileType(symlinkPath), FileSystem::FileType::SymbolicLink);
    EXPECT_TRUE(FileSystem::deleteFile(symlinkPath));
}

TEST_F(FileSystemTest, fileExistsSymlinkToSymlink)
{
    // Create a valid symlink to a symlink to a regular file.
    auto symlinkPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "symlink"_s);
    EXPECT_TRUE(FileSystem::createSymbolicLink(protect(tempFileSymlinkPath()), symlinkPath));
    EXPECT_TRUE(FileSystem::fileExists(symlinkPath));
    EXPECT_EQ(FileSystem::fileType(symlinkPath), FileSystem::FileType::SymbolicLink);
    EXPECT_EQ(FileSystem::fileTypeFollowingSymlinks(symlinkPath), FileSystem::FileType::Regular);

    // Break the symlink by deleting the target.
    EXPECT_TRUE(FileSystem::deleteFile(protect(tempFilePath())));

    EXPECT_FALSE(FileSystem::fileExists(protect(tempFilePath())));
    EXPECT_FALSE(FileSystem::fileExists(protect(tempFileSymlinkPath()))); // fileExists() follows symlinks.
    EXPECT_FALSE(FileSystem::fileExists(symlinkPath)); // fileExists() follows symlinks.

    EXPECT_EQ(FileSystem::fileType(symlinkPath), FileSystem::FileType::SymbolicLink);
    EXPECT_EQ(FileSystem::fileType(protect(tempFileSymlinkPath())), FileSystem::FileType::SymbolicLink);

    EXPECT_FALSE(FileSystem::fileTypeFollowingSymlinks(protect(tempFileSymlinkPath())));
    EXPECT_FALSE(FileSystem::fileTypeFollowingSymlinks(symlinkPath));

    EXPECT_TRUE(FileSystem::deleteFile(symlinkPath));
}

TEST_F(FileSystemTest, deleteSymlink)
{
    EXPECT_TRUE(FileSystem::fileExists(protect(tempFilePath())));
    EXPECT_TRUE(FileSystem::fileExists(protect(tempFileSymlinkPath())));

    EXPECT_TRUE(FileSystem::deleteFile(protect(tempFileSymlinkPath())));

    // Should have deleted the symlink but not the target file.
    EXPECT_TRUE(FileSystem::fileExists(protect(tempFilePath())));
    EXPECT_FALSE(FileSystem::fileExists(protect(tempFileSymlinkPath())));
}

TEST_F(FileSystemTest, deleteFile)
{
    EXPECT_TRUE(FileSystem::fileExists(protect(tempFilePath())));
    EXPECT_TRUE(FileSystem::deleteFile(protect(tempFilePath())));
    EXPECT_FALSE(FileSystem::fileExists(protect(tempFilePath())));
    EXPECT_FALSE(FileSystem::deleteFile(protect(tempFilePath())));
}

TEST_F(FileSystemTest, deleteFileOnEmptyDirectory)
{
    EXPECT_TRUE(FileSystem::fileExists(protect(tempEmptyFolderPath())));
    EXPECT_FALSE(FileSystem::deleteFile(protect(tempEmptyFolderPath())));
    EXPECT_TRUE(FileSystem::fileExists(protect(tempEmptyFolderPath())));
}

TEST_F(FileSystemTest, deleteEmptyDirectory)
{
    EXPECT_TRUE(FileSystem::fileExists(protect(tempEmptyFolderPath())));
    EXPECT_TRUE(FileSystem::deleteEmptyDirectory(protect(tempEmptyFolderPath())));
    EXPECT_FALSE(FileSystem::fileExists(protect(tempEmptyFolderPath())));
    EXPECT_FALSE(FileSystem::deleteEmptyDirectory(protect(tempEmptyFolderPath())));
}

#if PLATFORM(MAC)
TEST_F(FileSystemTest, deleteEmptyDirectoryContainingDSStoreFile)
{
    EXPECT_TRUE(FileSystem::fileExists(protect(tempEmptyFolderPath())));

    // Create .DSStore file.
    auto dsStorePath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), ".DS_Store"_s);
    auto dsStoreHandle = FileSystem::openFile(dsStorePath, FileSystem::FileOpenMode::Truncate);
    dsStoreHandle.write(byteCast<uint8_t>(FileSystemTestData.span()));
    dsStoreHandle = { };
    EXPECT_TRUE(FileSystem::fileExists(dsStorePath));

    EXPECT_TRUE(FileSystem::deleteEmptyDirectory(protect(tempEmptyFolderPath())));
    EXPECT_FALSE(FileSystem::fileExists(protect(tempEmptyFolderPath())));
}
#endif

TEST_F(FileSystemTest, deleteEmptyDirectoryOnNonEmptyDirectory)
{
    EXPECT_TRUE(FileSystem::fileExists(protect(tempEmptyFolderPath())));

    // Create .DSStore file.
    auto dsStorePath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), ".DS_Store"_s);
    auto dsStoreHandle = FileSystem::openFile(dsStorePath, FileSystem::FileOpenMode::Truncate);
    dsStoreHandle.write(byteCast<uint8_t>(FileSystemTestData.span()));
    dsStoreHandle = { };
    EXPECT_TRUE(FileSystem::fileExists(dsStorePath));

    // Create a dummy file.
    auto dummyFilePath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "dummyFile"_s);
    auto dummyFileHandle = FileSystem::openFile(dummyFilePath, FileSystem::FileOpenMode::Truncate);
    dummyFileHandle.write(byteCast<uint8_t>(FileSystemTestData.span()));
    dummyFileHandle = { };
    EXPECT_TRUE(FileSystem::fileExists(dummyFilePath));

    EXPECT_FALSE(FileSystem::deleteEmptyDirectory(protect(tempEmptyFolderPath())));
    EXPECT_TRUE(FileSystem::fileExists(protect(tempEmptyFolderPath())));
    EXPECT_TRUE(FileSystem::fileExists(dsStorePath));
    EXPECT_TRUE(FileSystem::fileExists(dummyFilePath));

    EXPECT_TRUE(FileSystem::deleteNonEmptyDirectory(protect(tempEmptyFolderPath())));
    EXPECT_FALSE(FileSystem::fileExists(protect(tempEmptyFolderPath())));
}

TEST_F(FileSystemTest, deleteEmptyDirectoryOnARegularFile)
{
    EXPECT_TRUE(FileSystem::fileExists(protect(tempFilePath())));
    EXPECT_FALSE(FileSystem::deleteEmptyDirectory(protect(tempFilePath())));
    EXPECT_TRUE(FileSystem::fileExists(protect(tempFilePath())));
}

TEST_F(FileSystemTest, deleteEmptyDirectoryDoesNotExist)
{
    auto doesNotExistPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "does-not-exist"_s);
    EXPECT_FALSE(FileSystem::fileExists(doesNotExistPath));
    EXPECT_FALSE(FileSystem::deleteEmptyDirectory(doesNotExistPath));
}

TEST_F(FileSystemTest, moveFile)
{
    auto destination = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "tempFile-moved"_s);
    EXPECT_TRUE(FileSystem::fileExists(protect(tempFilePath())));
    EXPECT_FALSE(FileSystem::fileExists(destination));
    EXPECT_TRUE(FileSystem::moveFile(protect(tempFilePath()), destination));
    EXPECT_FALSE(FileSystem::fileExists(protect(tempFilePath())));
    EXPECT_TRUE(FileSystem::fileExists(destination));
    EXPECT_FALSE(FileSystem::moveFile(protect(tempFilePath()), destination));
}

TEST_F(FileSystemTest, moveFileOverwritesDestination)
{
    EXPECT_TRUE(FileSystem::fileExists(protect(tempFilePath())));
    EXPECT_TRUE(FileSystem::fileExists(protect(tempEmptyFilePath())));

    auto fileSize = FileSystem::fileSize(protect(tempFilePath()));
    ASSERT_TRUE(fileSize);
    EXPECT_GT(*fileSize, 0U);

    fileSize = FileSystem::fileSize(protect(tempEmptyFilePath()));
    ASSERT_TRUE(fileSize);
    EXPECT_EQ(*fileSize, 0U);

    EXPECT_TRUE(FileSystem::moveFile(protect(tempFilePath()), protect(tempEmptyFilePath())));
    EXPECT_FALSE(FileSystem::fileExists(protect(tempFilePath())));
    EXPECT_TRUE(FileSystem::fileExists(protect(tempEmptyFilePath())));

    fileSize = FileSystem::fileSize(protect(tempEmptyFilePath()));
    ASSERT_TRUE(fileSize);
    EXPECT_GT(*fileSize, 0U);
}

TEST_F(FileSystemTest, moveDirectory)
{
    auto temporaryTestFolder = FileSystem::createTemporaryFile("moveDirectoryTest"_s);

    EXPECT_TRUE(FileSystem::deleteFile(temporaryTestFolder));
    EXPECT_TRUE(FileSystem::makeAllDirectories(temporaryTestFolder));
    auto testFilePath = FileSystem::pathByAppendingComponent(temporaryTestFolder, "testFile"_s);
    auto fileHandle = FileSystem::openFile(testFilePath, FileSystem::FileOpenMode::Truncate);
    fileHandle.write(byteCast<uint8_t>(FileSystemTestData.span()));
    fileHandle = { };

    EXPECT_TRUE(FileSystem::fileExists(testFilePath));

    auto destinationPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "moveDirectoryTest"_s);
    EXPECT_TRUE(FileSystem::moveFile(temporaryTestFolder, destinationPath));
    EXPECT_FALSE(FileSystem::fileExists(temporaryTestFolder));
    EXPECT_FALSE(FileSystem::fileExists(testFilePath));
    EXPECT_TRUE(FileSystem::fileExists(destinationPath));
    EXPECT_TRUE(FileSystem::fileExists(FileSystem::pathByAppendingComponent(destinationPath, "testFile"_s)));

    EXPECT_FALSE(FileSystem::deleteEmptyDirectory(destinationPath));
    EXPECT_TRUE(FileSystem::fileExists(destinationPath));
}

TEST_F(FileSystemTest, fileSize)
{
    EXPECT_TRUE(FileSystem::fileExists(protect(tempFilePath())));
    EXPECT_TRUE(FileSystem::fileExists(protect(tempEmptyFilePath())));

    auto fileSize = FileSystem::fileSize(protect(tempFilePath()));
    ASSERT_TRUE(fileSize);
    EXPECT_GT(*fileSize, 0U);

    fileSize = FileSystem::fileSize(protect(tempEmptyFilePath()));
    ASSERT_TRUE(fileSize);
    EXPECT_EQ(*fileSize, 0U);

    RefPtr fileThatDoesNotExist = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "does-not-exist"_s);
    fileSize = FileSystem::fileSize(fileThatDoesNotExist);
    EXPECT_TRUE(!fileSize);
}

TEST_F(FileSystemTest, makeAllDirectories)
{
    EXPECT_TRUE(FileSystem::fileExists(protect(tempEmptyFolderPath())));
    EXPECT_EQ(FileSystem::fileType(protect(tempEmptyFolderPath())), FileSystem::FileType::Directory);
    EXPECT_TRUE(FileSystem::makeAllDirectories(protect(tempEmptyFolderPath())));
    RefPtr subFolderPath = FileSystem::pathByAppendingComponents(tempEmptyFolderPath(), std::initializer_list<StringView>({ "subFolder1"_s, "subFolder2"_s, "subFolder3"_s }));
    EXPECT_FALSE(FileSystem::fileExists(subFolderPath));
    EXPECT_TRUE(FileSystem::makeAllDirectories(subFolderPath));
    EXPECT_TRUE(FileSystem::fileExists(subFolderPath));
    EXPECT_EQ(FileSystem::fileType(subFolderPath), FileSystem::FileType::Directory);
    EXPECT_TRUE(FileSystem::deleteNonEmptyDirectory(protect(tempEmptyFolderPath())));
    EXPECT_FALSE(FileSystem::fileExists(subFolderPath));
    RefPtr invalidFolderPath = makeString('\0', 'a').releaseImpl();
    EXPECT_FALSE(FileSystem::makeAllDirectories(invalidFolderPath));
    EXPECT_FALSE(FileSystem::makeAllDirectories(emptyString().impl()));
}

TEST_F(FileSystemTest, volumeFreeSpace)
{
    auto freeSpace = FileSystem::volumeFreeSpace(protect(tempFilePath()));
    ASSERT_TRUE(freeSpace);
    EXPECT_GT(*freeSpace, 0U);

    RefPtr fileThatDoesNotExist = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "does-not-exist"_s);
    EXPECT_FALSE(FileSystem::volumeFreeSpace(fileThatDoesNotExist));
}

TEST_F(FileSystemTest, createSymbolicLink)
{
    auto symlinkPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "tempFile-symlink"_s);
    EXPECT_FALSE(FileSystem::fileExists(symlinkPath));
    EXPECT_TRUE(FileSystem::createSymbolicLink(protect(tempFilePath()), symlinkPath));
    EXPECT_TRUE(FileSystem::fileExists(symlinkPath));

    EXPECT_EQ(FileSystem::fileType(symlinkPath), FileSystem::FileType::SymbolicLink);

    EXPECT_TRUE(FileSystem::deleteFile(symlinkPath));
    EXPECT_FALSE(FileSystem::fileExists(symlinkPath));
    EXPECT_TRUE(FileSystem::fileExists(protect(tempFilePath())));
}

#if OS(UNIX)
// FIXME: https://webkit.org/b/283603 Test crashes on Windows
TEST_F(FileSystemTest, createSymbolicLinkFolder)
{
    RefPtr symlinkPath = tempEmptyFolderSymlinkPath();
    EXPECT_TRUE(FileSystem::deleteFile(symlinkPath));
    EXPECT_FALSE(FileSystem::fileExists(symlinkPath));
    EXPECT_TRUE(FileSystem::createSymbolicLink(protect(tempEmptyFolderPath()), symlinkPath));
    EXPECT_TRUE(FileSystem::fileExists(symlinkPath));

    EXPECT_EQ(FileSystem::fileType(symlinkPath), FileSystem::FileType::SymbolicLink);

    EXPECT_TRUE(FileSystem::deleteFile(symlinkPath));
    EXPECT_FALSE(FileSystem::fileExists(symlinkPath));
    EXPECT_TRUE(FileSystem::fileExists(protect(tempEmptyFolderPath())));
}
#endif

TEST_F(FileSystemTest, createSymbolicLinkFileDoesNotExist)
{
    RefPtr fileThatDoesNotExist = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "does-not-exist"_s);
    EXPECT_FALSE(FileSystem::fileExists(fileThatDoesNotExist));

    auto symlinkPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "does-not-exist-symlink"_s);
    EXPECT_FALSE(FileSystem::fileExists(symlinkPath));
    EXPECT_TRUE(FileSystem::createSymbolicLink(fileThatDoesNotExist, symlinkPath));
    EXPECT_FALSE(FileSystem::fileExists(symlinkPath));
}

TEST_F(FileSystemTest, createHardLink)
{
    auto hardlinkPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "tempFile-hardlink"_s);
    EXPECT_FALSE(FileSystem::fileExists(hardlinkPath));

    auto fileSize = FileSystem::fileSize(protect(tempFilePath()));
    ASSERT_TRUE(fileSize);
    EXPECT_GT(*fileSize, 0U);

    EXPECT_TRUE(FileSystem::hardLink(protect(tempFilePath()), hardlinkPath));

    EXPECT_TRUE(FileSystem::fileExists(hardlinkPath));

    auto linkFileSize = FileSystem::fileSize(hardlinkPath);
    ASSERT_TRUE(linkFileSize);
    EXPECT_EQ(*linkFileSize, *fileSize);

    EXPECT_EQ(FileSystem::fileType(hardlinkPath), FileSystem::FileType::Regular);

    EXPECT_TRUE(FileSystem::deleteFile(protect(tempFilePath())));
    EXPECT_FALSE(FileSystem::fileExists(protect(tempFilePath())));
    EXPECT_TRUE(FileSystem::fileExists(hardlinkPath));

    linkFileSize = FileSystem::fileSize(hardlinkPath);
    ASSERT_TRUE(linkFileSize);
    EXPECT_EQ(*linkFileSize, *fileSize);
}

TEST_F(FileSystemTest, createHardLinkOrCopyFile)
{
    auto hardlinkPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "tempFile-hardlink"_s);
    EXPECT_FALSE(FileSystem::fileExists(hardlinkPath));

    auto fileSize = FileSystem::fileSize(protect(tempFilePath()));
    ASSERT_TRUE(fileSize);
    EXPECT_GT(*fileSize, 0U);

    EXPECT_TRUE(FileSystem::hardLinkOrCopyFile(protect(tempFilePath()), hardlinkPath));

    EXPECT_TRUE(FileSystem::fileExists(hardlinkPath));

    auto linkFileSize = FileSystem::fileSize(hardlinkPath);
    ASSERT_TRUE(linkFileSize);
    EXPECT_EQ(*linkFileSize, *fileSize);

    EXPECT_EQ(FileSystem::fileType(hardlinkPath), FileSystem::FileType::Regular);

    EXPECT_TRUE(FileSystem::deleteFile(protect(tempFilePath())));
    EXPECT_FALSE(FileSystem::fileExists(protect(tempFilePath())));
    EXPECT_TRUE(FileSystem::fileExists(hardlinkPath));

    linkFileSize = FileSystem::fileSize(hardlinkPath);
    ASSERT_TRUE(linkFileSize);
    EXPECT_EQ(*linkFileSize, *fileSize);
}

TEST_F(FileSystemTest, hardLinkCount)
{
    auto linkCount = FileSystem::hardLinkCount(protect(tempFilePath()));
    ASSERT_TRUE(!!linkCount);
    EXPECT_EQ(*linkCount, 1U);

    auto hardlink1Path = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "tempFile-hardlink1"_s);
    EXPECT_TRUE(FileSystem::hardLink(protect(tempFilePath()), hardlink1Path));
    linkCount = FileSystem::hardLinkCount(protect(tempFilePath()));
    ASSERT_TRUE(!!linkCount);
    EXPECT_EQ(*linkCount, 2U);

    auto hardlink2Path = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "tempFile-hardlink2"_s);
    EXPECT_TRUE(FileSystem::hardLink(protect(tempFilePath()), hardlink2Path));
    linkCount = FileSystem::hardLinkCount(protect(tempFilePath()));
    ASSERT_TRUE(!!linkCount);
    EXPECT_EQ(*linkCount, 3U);

    EXPECT_TRUE(FileSystem::deleteFile(hardlink1Path));
    linkCount = FileSystem::hardLinkCount(protect(tempFilePath()));
    ASSERT_TRUE(!!linkCount);
    EXPECT_EQ(*linkCount, 2U);

    EXPECT_TRUE(FileSystem::deleteFile(hardlink2Path));
    linkCount = FileSystem::hardLinkCount(protect(tempFilePath()));
    ASSERT_TRUE(!!linkCount);
    EXPECT_EQ(*linkCount, 1U);

    EXPECT_TRUE(FileSystem::deleteFile(protect(tempFilePath())));
    linkCount = FileSystem::hardLinkCount(protect(tempFilePath()));
    EXPECT_TRUE(!linkCount);
}

static void runGetFileModificationTimeTest(StringImpl* path, Function<std::optional<WallTime>(StringImpl*)>&& fileModificationTime)
{
    auto modificationTime = fileModificationTime(path);
    EXPECT_TRUE(!!modificationTime);
    if (!modificationTime)
        return;

    unsigned timeout = 0;
    while (*modificationTime >= WallTime::now() && ++timeout < 20)
        TestWebKitAPI::Util::runFor(0.1_s);
    EXPECT_LT(modificationTime->secondsSinceEpoch().value(), WallTime::now().secondsSinceEpoch().value());

    auto timeBeforeModification = WallTime::now();

    TestWebKitAPI::Util::runFor(2_s);

    // Modify the file.
    auto fileHandle = FileSystem::openFile(path, FileSystem::FileOpenMode::ReadWrite);
    EXPECT_TRUE(!!fileHandle);
    fileHandle.write(byteCast<uint8_t>("foo"_span));
    fileHandle = { };

    auto newModificationTime = fileModificationTime(path);
    EXPECT_TRUE(!!newModificationTime);
    if (!newModificationTime)
        return;

    EXPECT_GT(newModificationTime->secondsSinceEpoch().value(), modificationTime->secondsSinceEpoch().value());
    EXPECT_GT(newModificationTime->secondsSinceEpoch().value(), timeBeforeModification.secondsSinceEpoch().value());
}

TEST_F(FileSystemTest, fileModificationTime)
{
    runGetFileModificationTimeTest(protect(tempFilePath()), [](StringImpl* path) {
        return FileSystem::fileModificationTime(path);
    });
}

TEST_F(FileSystemTest, updateFileModificationTime)
{
    auto modificationTime = FileSystem::fileModificationTime(protect(tempFilePath()));
    ASSERT_TRUE(!!modificationTime);

    unsigned timeout = 0;
    while (*modificationTime >= WallTime::now() && ++timeout < 20)
        TestWebKitAPI::Util::runFor(0.1_s);
    EXPECT_LT(modificationTime->secondsSinceEpoch().value(), WallTime::now().secondsSinceEpoch().value());

    TestWebKitAPI::Util::runFor(1_s);

    EXPECT_TRUE(FileSystem::updateFileModificationTime(protect(tempFilePath())));
    auto newModificationTime = FileSystem::fileModificationTime(protect(tempFilePath()));
    ASSERT_TRUE(!!newModificationTime);
    EXPECT_GT(newModificationTime->secondsSinceEpoch().value(), modificationTime->secondsSinceEpoch().value());

    auto doesNotExistPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "does-not-exist"_s);
    EXPECT_FALSE(FileSystem::updateFileModificationTime(doesNotExistPath));
}

TEST_F(FileSystemTest, pathExtension)
{
    EXPECT_EQ("txt"_s, FileSystem::pathExtension("filename.txt"_s));
    EXPECT_EQ("gz"_s, FileSystem::pathExtension("archive.tar.gz"_s));
    EXPECT_EQ("bashrc"_s, FileSystem::pathExtension(".bashrc"_s));
    EXPECT_TRUE(FileSystem::pathExtension("filename"_s).isEmpty());
    EXPECT_TRUE(FileSystem::pathExtension("filename."_s).isEmpty());
    EXPECT_TRUE(FileSystem::pathExtension(""_s).isEmpty());
    EXPECT_TRUE(FileSystem::pathExtension(StringView { }).isEmpty());

    auto testPath = FileSystem::pathByAppendingComponents(tempEmptyFolderPath(), std::initializer_list<StringView>({ "sub.folder"_s, "filename.txt"_s }));
    EXPECT_EQ("txt"_s, FileSystem::pathExtension(testPath));
    auto pathWithoutExtension = FileSystem::pathByAppendingComponents(tempEmptyFolderPath(), std::initializer_list<StringView>({ "sub.folder"_s, "filename"_s }));
    EXPECT_TRUE(FileSystem::pathExtension(pathWithoutExtension).isEmpty());
}

TEST_F(FileSystemTest, pathFileName)
{
    auto testPath = FileSystem::pathByAppendingComponents(tempEmptyFolderPath(), std::initializer_list<StringView>({ "subfolder"_s, "filename.txt"_s }));
    EXPECT_EQ("filename.txt"_s, FileSystem::pathFileName(testPath));

#if OS(UNIX)
    EXPECT_EQ("."_s, FileSystem::pathFileName("."_si));
    EXPECT_EQ(".."_s, FileSystem::pathFileName(".."_si));
    EXPECT_EQ(""_s, FileSystem::pathFileName("/"_si));
    EXPECT_EQ("."_s, FileSystem::pathFileName("/foo/."_si));
    EXPECT_EQ(".."_s, FileSystem::pathFileName("/foo/.."_si));
    EXPECT_EQ(""_s, FileSystem::pathFileName("/foo/"_si));
    EXPECT_EQ("host"_s, FileSystem::pathFileName("//host"_si));
#endif
#if OS(WINDOWS)
    EXPECT_EQ(""_s, FileSystem::pathFileName("C:\\"_si));
    EXPECT_EQ("foo"_s, FileSystem::pathFileName("C:\\foo"_si));
    EXPECT_EQ(""_s, FileSystem::pathFileName("C:\\foo\\"_si));
    EXPECT_EQ("bar.txt"_s, FileSystem::pathFileName("C:\\foo\\bar.txt"_si));
#endif
}

TEST_F(FileSystemTest, parentPath)
{
    auto testPath = FileSystem::pathByAppendingComponents(tempEmptyFolderPath(), std::initializer_list<StringView>({ "subfolder"_s, "filename.txt"_s }));
    EXPECT_EQ(FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "subfolder"_s), FileSystem::parentPath(testPath));
#if OS(UNIX)
    EXPECT_EQ("/var/tmp"_s, FileSystem::parentPath("/var/tmp/example.txt"_si));
    EXPECT_EQ("/var/tmp"_s, FileSystem::parentPath("/var/tmp/"_si));
    EXPECT_EQ("/var/tmp"_s, FileSystem::parentPath("/var/tmp/."_si));
    EXPECT_EQ("/"_s, FileSystem::parentPath("/"_si));
#endif
#if OS(WINDOWS)
    EXPECT_EQ("C:\\foo"_s, FileSystem::parentPath("C:\\foo\\example.txt"_si));
    EXPECT_EQ("C:\\"_s, FileSystem::parentPath("C:\\"_si));
#endif
}

TEST_F(FileSystemTest, pathByAppendingComponent)
{
#if OS(UNIX)
    EXPECT_EQ("/var"_s, FileSystem::pathByAppendingComponent("/"_s, "var"_s));
    EXPECT_EQ("/var/tmp"_s, FileSystem::pathByAppendingComponent("/var/"_s, "tmp"_s));
    EXPECT_EQ("/var/tmp"_s, FileSystem::pathByAppendingComponent("/var"_s, "tmp"_s));
    EXPECT_EQ("/var/tmp/file.txt"_s, FileSystem::pathByAppendingComponent("/var/tmp"_s, "file.txt"_s));
    EXPECT_EQ("/var/"_s, FileSystem::pathByAppendingComponent("/var"_s, ""_s));
    EXPECT_EQ("/var/"_s, FileSystem::pathByAppendingComponent("/var/"_s, ""_s));
#endif
#if OS(WINDOWS)
    EXPECT_EQ("C:\\Foo"_s, FileSystem::pathByAppendingComponent("C:\\"_s, "Foo"_s));
    EXPECT_EQ("C:\\Foo\\Bar"_s, FileSystem::pathByAppendingComponent("C:\\Foo"_s, "Bar"_s));
    EXPECT_EQ("C:\\Foo\\Bar\\File.txt"_s, FileSystem::pathByAppendingComponent("C:\\Foo\\Bar"_s, "File.txt"_s));
#endif
}

TEST_F(FileSystemTest, pathByAppendingComponents)
{
    EXPECT_EQ(tempEmptyFolderPath(), FileSystem::pathByAppendingComponents(tempEmptyFolderPath(), { }));
    EXPECT_EQ(FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "file.txt"_s), FileSystem::pathByAppendingComponents(tempEmptyFolderPath(), std::initializer_list<StringView>({ "file.txt"_s })));
#if OS(UNIX)
    EXPECT_EQ("/var/tmp/file.txt"_s, FileSystem::pathByAppendingComponents("/"_s, std::initializer_list<StringView>({ "var"_s, "tmp"_s, "file.txt"_s })));
    EXPECT_EQ("/var/tmp/file.txt"_s, FileSystem::pathByAppendingComponents("/var"_s, std::initializer_list<StringView>({ "tmp"_s, "file.txt"_s })));
    EXPECT_EQ("/var/tmp/file.txt"_s, FileSystem::pathByAppendingComponents("/var/"_s, std::initializer_list<StringView>({ "tmp"_s, "file.txt"_s })));
    EXPECT_EQ("/var/tmp/file.txt"_s, FileSystem::pathByAppendingComponents("/var/tmp"_s, std::initializer_list<StringView>({ "file.txt"_s })));
#endif
#if OS(WINDOWS)
    EXPECT_EQ("C:\\Foo\\Bar\\File.txt"_s, FileSystem::pathByAppendingComponents("C:\\"_s, std::initializer_list<StringView>({ "Foo"_s, "Bar"_s, "File.txt"_s })));
    EXPECT_EQ("C:\\Foo\\Bar\\File.txt"_s, FileSystem::pathByAppendingComponents("C:\\Foo"_s, std::initializer_list<StringView>({ "Bar"_s, "File.txt"_s })));
    EXPECT_EQ("C:\\Foo\\Bar\\File.txt"_s, FileSystem::pathByAppendingComponents("C:\\Foo\\"_s, std::initializer_list<StringView>({ "Bar"_s, "File.txt"_s })));
    EXPECT_EQ("C:\\Foo\\Bar\\File.txt"_s, FileSystem::pathByAppendingComponents("C:\\Foo\\Bar"_s, std::initializer_list<StringView>({ "File.txt"_s })));
    EXPECT_EQ("C:\\Foo\\Bar\\File.txt"_s, FileSystem::pathByAppendingComponents("C:\\Foo\\Bar\\"_s, std::initializer_list<StringView>({ "File.txt"_s })));
#endif
}

TEST_F(FileSystemTest, listDirectory)
{
    createTestFile(FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "a.txt"_s));
    createTestFile(FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "b.txt"_s));
    createTestFile(FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "bar.png"_s));
    createTestFile(FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "foo.png"_s));
    FileSystem::makeAllDirectories(FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "subfolder"_s));
    createTestFile(FileSystem::pathByAppendingComponents(tempEmptyFolderPath(), std::initializer_list<StringView>({ "subfolder"_s, "c.txt"_s })));
    createTestFile(FileSystem::pathByAppendingComponents(tempEmptyFolderPath(), std::initializer_list<StringView>({ "subfolder"_s, "d.txt"_s })));

    auto matches = FileSystem::listDirectory(protect(tempEmptyFolderPath()));
    ASSERT_EQ(matches.size(), 5U);
    std::ranges::sort(matches, WTF::codePointCompareLessThan);
    EXPECT_EQ(matches[0], "a.txt"_s);
    EXPECT_EQ(matches[1], "b.txt"_s);
    EXPECT_EQ(matches[2], "bar.png"_s);
    EXPECT_EQ(matches[3], "foo.png"_s);
    EXPECT_EQ(matches[4], "subfolder"_s);

    matches = FileSystem::listDirectory(FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "subfolder"_s));
    ASSERT_EQ(matches.size(), 2U);
    std::ranges::sort(matches, WTF::codePointCompareLessThan);
    EXPECT_EQ(matches[0], "c.txt"_s);
    EXPECT_EQ(matches[1], "d.txt"_s);

    matches = FileSystem::listDirectory(FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "does-not-exist"_s));
    ASSERT_EQ(matches.size(), 0U);

    matches = FileSystem::listDirectory(FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "a.txt"_s));
    ASSERT_EQ(matches.size(), 0U);

    EXPECT_TRUE(FileSystem::deleteNonEmptyDirectory(protect(tempEmptyFolderPath())));
}

#if OS(UNIX)
// FIXME: https://webkit.org/b/283603 Test crashes on Windows
TEST_F(FileSystemTest, realPath)
{
    auto doesNotExistPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "does-not-exist"_s);
    EXPECT_EQ(FileSystem::realPath(doesNotExistPath), doesNotExistPath);

    auto resolvedTempFilePath = FileSystem::realPath(protect(tempFilePath()));
    EXPECT_EQ(FileSystem::realPath(resolvedTempFilePath), resolvedTempFilePath);
    EXPECT_EQ(FileSystem::realPath(protect(tempFileSymlinkPath())), resolvedTempFilePath); // Should resolve file symlink.

    auto resolvedTempEmptyFolderPath = FileSystem::realPath(protect(tempEmptyFolderPath()));
    EXPECT_EQ(FileSystem::realPath(resolvedTempEmptyFolderPath), resolvedTempEmptyFolderPath);
    EXPECT_EQ(FileSystem::realPath(protect(tempEmptyFolderSymlinkPath())), resolvedTempEmptyFolderPath); // Should resolve directory symlink.

    // Symlink to symlink case.
    auto symlinkToSymlinkPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "symlinkToSymlink"_s);
    EXPECT_TRUE(FileSystem::createSymbolicLink(protect(tempFileSymlinkPath()), symlinkToSymlinkPath));
    EXPECT_EQ(FileSystem::realPath(symlinkToSymlinkPath), resolvedTempFilePath); // Should resolve all symlinks.

    auto subFolderPath = FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "subfolder"_s);
    FileSystem::makeAllDirectories(subFolderPath);
    auto resolvedSubFolderPath = FileSystem::realPath(subFolderPath);
    EXPECT_EQ(FileSystem::realPath(FileSystem::pathByAppendingComponent(subFolderPath, ".."_s)), resolvedTempEmptyFolderPath); // Should resolve "..".
    EXPECT_EQ(FileSystem::realPath(FileSystem::pathByAppendingComponents(subFolderPath, std::initializer_list<StringView>({ ".."_s, "subfolder"_s }))), resolvedSubFolderPath); // Should resolve "..".
    EXPECT_EQ(FileSystem::realPath(FileSystem::pathByAppendingComponents(subFolderPath, std::initializer_list<StringView>({ ".."_s, "."_s, "."_s, "subfolder"_s }))), resolvedSubFolderPath); // Should resolve ".." and "."
}
#endif

TEST_F(FileSystemTest, readEntireFile)
{
    FileSystem::FileHandle fileHandle;
    EXPECT_FALSE(fileHandle.readAll());
    EXPECT_FALSE(FileSystem::readEntireFile(emptyString().impl()));
    EXPECT_FALSE(FileSystem::readEntireFile(FileSystem::pathByAppendingComponent(tempEmptyFolderPath(), "does-not-exist"_s)));
    EXPECT_FALSE(FileSystem::readEntireFile(protect(tempEmptyFilePath())));

    auto buffer = FileSystem::readEntireFile(protect(tempFilePath()));
    EXPECT_TRUE(buffer);
    auto contents = makeUTF8CString(byteCast<Latin1Character>(buffer.value().span()));
    EXPECT_EQ(contents, FileSystemTestData);
}

TEST_F(FileSystemTest, makeSafeToUseMemoryMapForPath)
{
    EXPECT_TRUE(FileSystem::makeSafeToUseMemoryMapForPath(protect(tempFilePath())));
    auto result = FileSystem::makeSafeToUseMemoryMapForPath("Thisisnotarealfile"_si);
#if PLATFORM(IOS_FAMILY) && !PLATFORM(IOS_FAMILY_SIMULATOR)
    // NSFileProtectionKey only actually means anything on-device.
    EXPECT_FALSE(result);
#else
    EXPECT_TRUE(result);
#endif
}

TEST_F(FileSystemTest, isAncestor)
{
    Vector<std::pair<std::pair<ASCIILiteral, ASCIILiteral>, bool>> narrowString {
        { { "/a/b/c/"_s, "/a/b/c/d"_s }, true },
        { { "/a/b/c"_s, "/a/b/c/d/e/.."_s }, true },
        { { "/a/b/c/."_s, "/a/b/c/d"_s }, true },
        { { "/a/b/c"_s, "/a/b/c"_s }, false },
        { { "/a/b/c/x/.."_s, "/a/b/c"_s }, false },
        { { "/a/b/c/dir1"_s, "/a/b/c/dir2"_s }, false },
        { { "/a/b/c"_s, "/a/b/cd"_s }, false },
        { { "/a/b/c"_s, "/a/b/c/"_s }, false },
        { { "/a/b/c"_s, "/a/b/c/."_s }, false },
        { { "a/b/c"_s, "/a/b/c/"_s }, false },
        { { "a/b/c"_s, "a/b/c/"_s }, false },
        { { "/a/b/c"_s, "a/b/c/"_s }, false }
    };
    std::ranges::for_each(narrowString, [](auto input) {
        Ref first = StringImpl::create(input.first.first);
        Ref second = StringImpl::create(input.first.second);
        EXPECT_EQ(
            input.second,
                FileSystem::isAncestor(
                    first.ptr(),
                    second.ptr()
                )
            );
        }
    );

    Vector<std::pair<std::pair<const char16_t *, const char16_t *>, bool>> wideString {
        { { u"/a/b/c/", u"/a/b/c/d" }, true },
        { { u"/a/b/c", u"/a/b/c/d/e/.." }, true },
        { { u"/a/b/c/.", u"/a/b/c/d" }, true },
        { { u"/a/b/c", u"/a/b/c" }, false },
        { { u"/a/b/c/x/..", u"/a/b/c" }, false },
        { { u"/a/b/c/dir1", u"/a/b/c/dir2" }, false },
        { { u"/a/b/c", u"/a/b/cd" }, false },
        { { u"/a/b/c", u"/a/b/c/" }, false },
        { { u"/a/b/c", u"/a/b/c/." }, false },
        { { u"a/b/c", u"/a/b/c/" }, false },
        { { u"a/b/c", u"a/b/c/" }, false },
        { { u"/a/b/c", u"a/b/c/" }, false }
    };
    std::ranges::for_each(wideString, [](auto input) {
        EXPECT_EQ(
            input.second,
                FileSystem::isAncestor(
                    StringImpl::create(std::span<const char16_t> { static_cast<const char16_t *>(input.first.first), std::char_traits<char16_t>::length(input.first.first) }).ptr(),
                    StringImpl::create(std::span<const char16_t> { static_cast<const char16_t*>(input.first.second), std::char_traits<char16_t>::length(input.first.second) }).ptr()
                )
            );
        }
    );
}

TEST_F(FileSystemTest, pathIsSameOrDescendantOf)
{
    EXPECT_TRUE(FileSystem::pathIsSameOrDescendantOf("/Users/x/Downloads"_s, "/Users/x/Downloads"_s));
    EXPECT_TRUE(FileSystem::pathIsSameOrDescendantOf("/Users/x/Downloads/"_s, "/Users/x/Downloads"_s));
    EXPECT_TRUE(FileSystem::pathIsSameOrDescendantOf("/Users/x/Downloads"_s, "/Users/x/Downloads/"_s));
    EXPECT_TRUE(FileSystem::pathIsSameOrDescendantOf("/Users/x/Downloads/file.html"_s, "/Users/x/Downloads"_s));
    EXPECT_TRUE(FileSystem::pathIsSameOrDescendantOf("/Users/x/Downloads/a/b/file.html"_s, "/Users/x/Downloads"_s));

    EXPECT_FALSE(FileSystem::pathIsSameOrDescendantOf("/Users/x/Downloads-evil/secret"_s, "/Users/x/Downloads"_s));
    EXPECT_FALSE(FileSystem::pathIsSameOrDescendantOf("/Users/x/Downloadsx"_s, "/Users/x/Downloads"_s));
    EXPECT_FALSE(FileSystem::pathIsSameOrDescendantOf("/Users/x"_s, "/Users/x/Downloads"_s));
    EXPECT_FALSE(FileSystem::pathIsSameOrDescendantOf("/Users/y/Downloads"_s, "/Users/x/Downloads"_s));

    EXPECT_TRUE(FileSystem::pathIsSameOrDescendantOf("/Users/x/Downloads/"_s, "/Users/x/Downloads/"_s));
    EXPECT_TRUE(FileSystem::pathIsSameOrDescendantOf("/Users/x/Downloads/file.html"_s, "/Users/x/Downloads/"_s));
    EXPECT_FALSE(FileSystem::pathIsSameOrDescendantOf("/Users/x/Downloads-evil/secret"_s, "/Users/x/Downloads/"_s));
    EXPECT_TRUE(FileSystem::pathIsSameOrDescendantOf("/"_s, "/"_s));
    EXPECT_TRUE(FileSystem::pathIsSameOrDescendantOf("/Users/x/file.html"_s, "/"_s));

    EXPECT_FALSE(FileSystem::pathIsSameOrDescendantOf("/Users/x/file.html"_s, ""_s));
    EXPECT_FALSE(FileSystem::pathIsSameOrDescendantOf(""_s, ""_s));
    EXPECT_FALSE(FileSystem::pathIsSameOrDescendantOf(""_s, "/Users/x/Downloads"_s));
}

#if !OS(WINDOWS)
// The third parameter to WTF::openTemporaryFile() is ignored on Windows.
TEST_F(FileSystemTest, createTemporaryFileInDirectory)
{
    auto [filePath, fileHandle] = FileSystem::openTemporaryFile("tempTestFile"_s, { }, protect(tempEmptyFolderPath()));
    EXPECT_TRUE(!!fileHandle);
    EXPECT_TRUE(FileSystem::fileType(filePath) == FileSystem::FileType::Regular);
    EXPECT_TRUE(FileSystem::isAncestor(protect(tempEmptyFolderPath()), filePath));
    EXPECT_TRUE(equal(FileSystem::parentPath(filePath), tempEmptyFolderPath()));
}

#if !PLATFORM(PLAYSTATION)
// The WTF::openTemporaryFile() implementation on Windows and Playstation asserts that the suffix is empty.
TEST_F(FileSystemTest, createTemporaryFileInDirectoryWithSuffix)
{
    auto [filePath, fileHandle] = FileSystem::openTemporaryFile("tempTestFile"_s, ".html"_s, protect(tempEmptyFolderPath()));
    EXPECT_TRUE(!!fileHandle);
    EXPECT_TRUE(FileSystem::fileType(filePath) == FileSystem::FileType::Regular);
    EXPECT_TRUE(FileSystem::isAncestor(protect(tempEmptyFolderPath()), filePath));
    EXPECT_TRUE(equal(FileSystem::parentPath(filePath), tempEmptyFolderPath()));
    EXPECT_TRUE(endsWith(filePath, ".html"_s));
}
#endif // !PLATFORM(PLAYSTATION)
#endif // !OS(WINDOWS)

} // namespace TestWebKitAPI
