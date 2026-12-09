/*
 * Copyright (C) 2017 Apple Inc. All rights reserved.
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
#include "DOMFileSystem.h"

#include "ContextDestructionObserverInlines.h"
#include "Document.h"
#include "ExceptionOr.h"
#include "File.h"
#include "FileSystemDirectoryEntry.h"
#include "FileSystemFileEntry.h"
#include "GCPersistent.h"
#include "ScriptExecutionContext.h"
#include "ScriptWrappableInlines.h"
#include <wtf/Borrow.h>
#include <wtf/CrossThreadCopier.h>
#include <wtf/FileSystem.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/UUID.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/StringBuilder.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(DOMFileSystem);

struct ListedChild {
    String filename;
    FileSystem::FileType type;
};

static std::optional<FileSystem::FileType> fileTypeIgnoringHiddenFiles(const String& fullPath)
{
    if (FileSystem::isHiddenFile(fullPath.impl()))
        return std::nullopt;
    return FileSystem::fileType(fullPath.impl());
}

static ExceptionOr<Vector<ListedChild>> listDirectoryWithMetadata(const String& fullPath)
{
    ASSERT(!isMainThread());
    if (FileSystem::fileType(fullPath.impl()) != FileSystem::FileType::Directory)
        return Exception { ExceptionCode::NotFoundError, "Path no longer exists or is no longer a directory"_s };

    Vector<ListedChild> result;
    FileSystem::traverseDirectory(fullPath.impl(), [&](const String& childName, FileSystem::FileType type) {
        auto childPath = FileSystem::pathByAppendingComponent(fullPath, childName);
        if (!FileSystem::isHiddenFile(childPath))
            result.append(ListedChild { childName, type });
    });
    return result;
}

static ExceptionOr<Vector<Ref<FileSystemEntry>>> toFileSystemEntries(ScriptExecutionContext& context, DOMFileSystem& fileSystem, ExceptionOr<Vector<ListedChild>>&& listedChildren, const String& parentVirtualPath)
{
    RELEASE_ASSERT(isMainThread());
    if (listedChildren.hasException())
        return listedChildren.releaseException();

    return WTF::compactMap(listedChildren.returnValue(), [&](auto& child) -> RefPtr<FileSystemEntry> {
        auto virtualPath = makeString(parentVirtualPath, '/', child.filename);
        switch (child.type) {
        case FileSystem::FileType::Regular:
            return FileSystemFileEntry::create(context, fileSystem, virtualPath);
        case FileSystem::FileType::Directory:
            return FileSystemDirectoryEntry::create(context, fileSystem, virtualPath);
        default:
            break;
        }
        return nullptr;
    });
}

// https://wicg.github.io/entries-api/#name
NODELETE static bool isValidPathNameCharacter(char16_t c)
{
    return c != '\0' && c != '/' && c != '\\';
}

// https://wicg.github.io/entries-api/#path-segment
static bool isValidPathSegment(StringView segment)
{
    if (segment.isEmpty() || segment == "."_s || segment == ".."_s)
        return true;

    for (auto character : segment.codeUnits()) {
        if (!isValidPathNameCharacter(character))
            return false;
    }
    return true;
}

static bool isZeroOrMorePathSegmentsSeparatedBySlashes(StringView string)
{
    auto segments = string.split('/');
    for (auto segment : segments) {
        if (!isValidPathSegment(segment))
            return false;
    }
    return true;
}

// https://wicg.github.io/entries-api/#relative-path
static bool isValidRelativeVirtualPath(StringView virtualPath)
{
    if (virtualPath.isEmpty())
        return false;

    if (virtualPath[0] == '/')
        return false;

    return isZeroOrMorePathSegmentsSeparatedBySlashes(virtualPath);
}

// https://wicg.github.io/entries-api/#valid-path
static bool isValidVirtualPath(StringView virtualPath)
{
    if (virtualPath.isEmpty())
        return true;
    if (virtualPath[0] == '/') {
        // An absolute path is a string consisting of '/' (U+002F SOLIDUS) followed by one or more path segments joined by '/' (U+002F SOLIDUS).
        return isZeroOrMorePathSegmentsSeparatedBySlashes(virtualPath.substring(1));
    }
    return isValidRelativeVirtualPath(virtualPath);
}

DOMFileSystem::DOMFileSystem(Ref<File>&& file)
    : m_name(createVersion4UUIDString())
    , m_file(WTF::move(file))
    , m_rootPath(FileSystem::parentPath(m_file->path().impl()))
    , m_workQueue(WorkQueue::create("DOMFileSystem work queue"_s))
{
    ASSERT(!m_rootPath.endsWith('/'));
}

DOMFileSystem::~DOMFileSystem() = default;

Ref<FileSystemDirectoryEntry> DOMFileSystem::root(ScriptExecutionContext& context)
{
    return FileSystemDirectoryEntry::create(context, *this, "/"_s);
}

Ref<FileSystemEntry> DOMFileSystem::fileAsEntry(ScriptExecutionContext& context)
{
    if (m_file->isDirectory())
        return FileSystemDirectoryEntry::create(context, *this, makeString('/', m_file->name()));
    return FileSystemFileEntry::create(context, *this, makeString('/', m_file->name()));
}

static ExceptionOr<String> validatePathIsExpectedType(const String& fullPath, String&& virtualPath, FileSystem::FileType expectedType)
{
    ASSERT(!isMainThread());

    auto fileType = fileTypeIgnoringHiddenFiles(fullPath);
    if (!fileType)
        return Exception { ExceptionCode::NotFoundError, "Path does not exist"_s };

    if (*fileType != expectedType)
        return Exception { ExceptionCode::TypeMismatchError, "Entry at path does not have expected type"_s };

    return WTF::move(virtualPath);
}

// https://wicg.github.io/entries-api/#resolve-a-relative-path
static String resolveRelativeVirtualPath(StringView baseVirtualPath, StringView relativeVirtualPath)
{
    ASSERT(baseVirtualPath[0] == '/');
    if (!relativeVirtualPath.isEmpty() && relativeVirtualPath[0] == '/')
        return relativeVirtualPath.length() == 1 ? relativeVirtualPath.toString() : resolveRelativeVirtualPath("/"_s, relativeVirtualPath.substring(1));

    Vector<StringView> virtualPathSegments;
    for (auto segment : baseVirtualPath.split('/'))
        virtualPathSegments.append(segment);

    for (auto segment : relativeVirtualPath.split('/')) {
        ASSERT(!segment.isEmpty());
        if (segment == "."_s)
            continue;
        if (segment == ".."_s) {
            if (!virtualPathSegments.isEmpty())
                virtualPathSegments.removeLast();
            continue;
        }
        virtualPathSegments.append(segment);
    }

    if (virtualPathSegments.isEmpty())
        return "/"_s;

    StringBuilder builder;
    for (auto& segment : borrow(virtualPathSegments))
        builder.append('/', segment);
    return builder.toString();
}

// https://wicg.github.io/entries-api/#evaluate-a-path
String DOMFileSystem::evaluatePath(StringView virtualPath)
{
    ASSERT(virtualPath[0] == '/');

    Vector<StringView> resolvedComponents;
    for (auto component : virtualPath.split('/')) {
        if (component == "."_s)
            continue;
        if (component == ".."_s) {
            if (!resolvedComponents.isEmpty())
                resolvedComponents.removeLast();
            continue;
        }
        resolvedComponents.append(component);
    }

    return FileSystem::pathByAppendingComponents(m_rootPath, borrow(resolvedComponents)->span());
}

void DOMFileSystem::listDirectory(ScriptExecutionContext& context, FileSystemDirectoryEntry& directory, DirectoryListingCallback&& completionHandler)
{
    ASSERT(&directory.filesystem() == this);

    auto directoryVirtualPath = directory.virtualPath();
    auto fullPath = evaluatePath(directoryVirtualPath);
    if (fullPath == m_rootPath) {
        Vector<Ref<FileSystemEntry>> children;
        children.append(fileAsEntry(context));
        completionHandler(WTF::move(children));
        return;
    }

    if (m_rootPath.isEmpty())
        return completionHandler(Exception { ExceptionCode::NotFoundError, "Path does not exist"_s });

    m_workQueue->dispatch([protectedThis = Ref { *this }, contextIdentifier = context.identifier(), completionHandler = WTF::move(completionHandler), fullPath = WTF::move(fullPath), directoryVirtualPath = WTF::move(directoryVirtualPath)] mutable {
        auto listedChildren = listDirectoryWithMetadata(fullPath);
        callOnMainThread([protectedThis = WTF::move(protectedThis), contextIdentifier, completionHandler = WTF::move(completionHandler), listedChildren = WTF::move(listedChildren), directoryVirtualPath = WTF::move(directoryVirtualPath)] mutable {
            if (auto* document = Document::allDocumentsMap().get(contextIdentifier))
                completionHandler(toFileSystemEntries(*document, protectedThis, WTF::move(listedChildren), directoryVirtualPath));
        });
    });
}

void DOMFileSystem::getParent(ScriptExecutionContext& context, FileSystemEntry& entry, GetParentCallback&& completionCallback)
{
    ASSERT(&entry.filesystem() == this);

    auto virtualPath = resolveRelativeVirtualPath(entry.virtualPath(), ".."_s);
    ASSERT(virtualPath[0] == '/');
    auto fullPath = evaluatePath(virtualPath);

    if (m_rootPath.isEmpty())
        return completionCallback(Exception { ExceptionCode::NotFoundError, "Path does not exist"_s });

    m_workQueue->dispatch([protectedThis = Ref { *this }, contextIdentifier = context.identifier(), fullPath = WTF::move(fullPath), virtualPath = WTF::move(virtualPath), completionCallback = WTF::move(completionCallback)] mutable {
        auto validatedVirtualPath = validatePathIsExpectedType(fullPath, WTF::move(virtualPath), FileSystem::FileType::Directory);
        callOnMainThread([protectedThis = WTF::move(protectedThis), contextIdentifier, validatedVirtualPath = WTF::move(validatedVirtualPath), completionCallback = WTF::move(completionCallback)] mutable {
            auto* document = Document::allDocumentsMap().get(contextIdentifier);
            if (!document)
                return;
            if (validatedVirtualPath.hasException())
                completionCallback(validatedVirtualPath.releaseException());
            else
                completionCallback(FileSystemDirectoryEntry::create(*document, protectedThis.get(), validatedVirtualPath.releaseReturnValue()));
        });
    });
}

// https://wicg.github.io/entries-api/#dom-filesystemdirectoryentry-getfile
// https://wicg.github.io/entries-api/#dom-filesystemdirectoryentry-getdirectory
void DOMFileSystem::getEntry(ScriptExecutionContext& context, FileSystemDirectoryEntry& directory, const String& virtualPath, const FileSystemDirectoryEntry::Flags& flags, GetEntryCallback&& completionCallback)
{
    ASSERT(&directory.filesystem() == this);

    if (!isValidVirtualPath(virtualPath)) {
        callOnMainThread([completionCallback = WTF::move(completionCallback)] {
            completionCallback(Exception { ExceptionCode::TypeMismatchError, "Path is invalid"_s });
        });
        return;
    }

    if (flags.create) {
        callOnMainThread([completionCallback = WTF::move(completionCallback)] {
            completionCallback(Exception { ExceptionCode::SecurityError, "create flag cannot be true"_s });
        });
        return;
    }

    auto resolvedVirtualPath = resolveRelativeVirtualPath(directory.virtualPath(), virtualPath);
    ASSERT(resolvedVirtualPath[0] == '/');
    auto fullPath = evaluatePath(resolvedVirtualPath);
    if (fullPath == m_rootPath) {
        callOnMainThread([this, protectedThis = Ref { *this }, context = GCPersistent { context }, completionCallback = WTF::move(completionCallback)] mutable {
            completionCallback(Ref<FileSystemEntry> { root(*context) });
        });
        return;
    }

    if (m_rootPath.isEmpty())
        return completionCallback(Exception { ExceptionCode::NotFoundError, "Path does not exist"_s });

    m_workQueue->dispatch([protectedThis = Ref { *this }, contextIdentifier = context.identifier(), fullPath = WTF::move(fullPath), resolvedVirtualPath = WTF::move(resolvedVirtualPath), completionCallback = WTF::move(completionCallback)] mutable {
        auto entryType = fileTypeIgnoringHiddenFiles(fullPath);
        callOnMainThread([protectedThis = WTF::move(protectedThis), contextIdentifier, resolvedVirtualPath = WTF::move(resolvedVirtualPath), entryType, completionCallback = WTF::move(completionCallback)] mutable {
            auto* document = Document::allDocumentsMap().get(contextIdentifier);
            if (!document)
                return;
            if (!entryType) {
                completionCallback(Exception { ExceptionCode::NotFoundError, "Cannot find entry at given path"_s });
                return;
            }
            switch (entryType.value()) {
            case FileSystem::FileType::Directory:
                completionCallback(Ref<FileSystemEntry> { FileSystemDirectoryEntry::create(*document, protectedThis.get(), resolvedVirtualPath) });
                break;
            case FileSystem::FileType::Regular:
                completionCallback(Ref<FileSystemEntry> { FileSystemFileEntry::create(*document, protectedThis.get(), resolvedVirtualPath) });
                break;
            default:
                completionCallback(Exception { ExceptionCode::NotFoundError, "Cannot find entry at given path"_s });
                break;
            }
        });
    });
}

void DOMFileSystem::getFile(ScriptExecutionContext& context, FileSystemFileEntry& fileEntry, GetFileCallback&& completionCallback)
{
    if (m_rootPath.isEmpty())
        return completionCallback(Exception { ExceptionCode::NotFoundError, "Path does not exist"_s });
    auto virtualPath = fileEntry.virtualPath();
    auto fullPath = evaluatePath(virtualPath);
    m_workQueue->dispatch([fullPath = WTF::move(fullPath), virtualPath = WTF::move(virtualPath), contextIdentifier = context.identifier(), completionCallback = WTF::move(completionCallback)] mutable {
        auto validatedVirtualPath = validatePathIsExpectedType(fullPath, WTF::move(virtualPath), FileSystem::FileType::Regular);
        callOnMainThread([fullPath = WTF::move(fullPath), validatedVirtualPath = WTF::move(validatedVirtualPath), contextIdentifier, completionCallback = WTF::move(completionCallback)] mutable {
            auto* document = Document::allDocumentsMap().get(contextIdentifier);
            if (!document)
                return;
            if (validatedVirtualPath.hasException())
                completionCallback(validatedVirtualPath.releaseException());
            else
                completionCallback(File::create(document, fullPath));
        });
    });
}

} // namespace WebCore
