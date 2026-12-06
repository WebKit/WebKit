/*
 * Copyright (C) 2010-2020 Apple Inc. All rights reserved.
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
#import "SandboxExtension.h"

#if ENABLE(SANDBOX_EXTENSIONS)

#import "Logging.h"
#import <string.h>
#import <wtf/Borrow.h>
#import <wtf/FileSystem.h>
#import <wtf/darwin/DarwinExtras.h>
#import <wtf/posix/POSIXExtras.h>
#import <wtf/text/CString.h>

namespace WebKit {

std::unique_ptr<SandboxExtensionImpl> SandboxExtensionImpl::create(const UTF8CString& path, SandboxExtension::Type type, std::optional<audit_token_t> auditToken, OptionSet<SandboxExtension::Flags> flags)
{
    std::unique_ptr<SandboxExtensionImpl> impl { new SandboxExtensionImpl(path, type, auditToken, flags) };
    if (!impl->m_token.length())
        return nullptr;
    return impl;
}

SandboxExtensionImpl::SandboxExtensionImpl(UTF8CString&& serializedFormat)
    : m_token { WTF::move(serializedFormat) }
{
    ASSERT(!m_token.isEmpty());
}

SandboxExtensionImpl::~SandboxExtensionImpl()
{
    if (!m_token.isNull())
        secureZeroSpan(m_token.mutableSpan());
}

[[nodiscard]] bool SandboxExtensionImpl::consume()
{
    m_handle = sandboxExtensionConsume(m_token);
#if PLATFORM(IOS_FAMILY_SIMULATOR)
    return !sandbox_check(getpid(), 0, SANDBOX_FILTER_NONE);
#else
    if (m_handle == -1) {
        RELEASE_LOG_ERROR(Sandbox, "Could not create a sandbox extension for '%s', errno = %d", m_token, errno);
        return false;
    }
    return true;
#endif
}

bool SandboxExtensionImpl::invalidate()
{
    return !sandbox_extension_release(std::exchange(m_handle, 0));
}

const UTF8CString& SandboxExtensionImpl::getSerializedFormat() LIFETIME_BOUND
{
    ASSERT(m_token.length());
    return m_token;
}

UTF8CString SandboxExtensionImpl::sandboxExtensionForType(const UTF8CString& path, SandboxExtension::Type type, std::optional<audit_token_t> auditToken, OptionSet<SandboxExtension::Flags> flags)
{
    auto sandboxExtension = [&] {
        uint32_t extensionFlags = 0;
        if (flags & SandboxExtension::Flags::NoReport)
            extensionFlags |= SANDBOX_EXTENSION_NO_REPORT;
        if (flags & SandboxExtension::Flags::DoNotCanonicalize)
            extensionFlags |= SANDBOX_EXTENSION_CANONICAL;

        switch (type) {
        case SandboxExtension::Type::ReadOnly:
            return std::unique_ptr<char, decltype(free)*>(sandboxExtensionIssueFile(APP_SANDBOX_READ, path, extensionFlags), free);
        case SandboxExtension::Type::ReadWrite:
            return std::unique_ptr<char, decltype(free)*>(sandboxExtensionIssueFile(APP_SANDBOX_READ_WRITE, path, extensionFlags), free);
        case SandboxExtension::Type::Mach:
            if (!auditToken)
                return std::unique_ptr<char, decltype(free)*>(sandboxExtensionIssueMach("com.apple.webkit.extension.mach", path, extensionFlags), free);
            return std::unique_ptr<char, decltype(free)*>(sandboxExtensionIssueMachToProcess("com.apple.webkit.extension.mach", path, extensionFlags, *auditToken), free);
        case SandboxExtension::Type::IOKit:
            if (!auditToken)
                return std::unique_ptr<char, decltype(free)*>(sandboxExtensionIssueIOKitRegistryEntryClass("com.apple.webkit.extension.iokit", path, extensionFlags), free);
            return std::unique_ptr<char, decltype(free)*>(sandboxExtensionIssueIOKitRegistryEntryClassToProcess("com.apple.webkit.extension.iokit", path, extensionFlags, *auditToken), free);
        case SandboxExtension::Type::Generic:
            return std::unique_ptr<char, decltype(free)*>(sandboxExtensionIssueGeneric(path, extensionFlags), free);
        case SandboxExtension::Type::ReadByProcess:
            if (!auditToken)
                return std::unique_ptr<char, decltype(free)*>(nullptr, free);
#if PLATFORM(MAC)
            extensionFlags |= SANDBOX_EXTENSION_USER_INTENT;
#endif
            return std::unique_ptr<char, decltype(free)*>(sandboxExtensionIssueFileToProcess(APP_SANDBOX_READ, path, extensionFlags, *auditToken), free);
        }
    }();

    return UTF8CString::unsafeFromUTF8(sandboxExtension.get());
}

SandboxExtensionImpl::SandboxExtensionImpl(const UTF8CString& path, SandboxExtension::Type type, std::optional<audit_token_t> auditToken, OptionSet<SandboxExtension::Flags> flags)
    : m_token { sandboxExtensionForType(path, type, auditToken, flags) }
{
}

SandboxExtensionHandle::SandboxExtensionHandle()
{
}

SandboxExtensionHandle::SandboxExtensionHandle(const SandboxExtensionHandle& handle)
{
    m_sandboxExtension = WTF::makeUnique<SandboxExtensionImpl>(UTF8CString { handle.m_sandboxExtension->getSerializedFormat() });
}

SandboxExtensionHandle::SandboxExtensionHandle(SandboxExtensionHandle&&) = default;
SandboxExtensionHandle& SandboxExtensionHandle::operator=(SandboxExtensionHandle&&) = default;

SandboxExtensionHandle::~SandboxExtensionHandle()
{
    if (m_sandboxExtension)
        m_sandboxExtension->invalidate();
}

RefPtr<SandboxExtension> SandboxExtension::create(Handle&& handle)
{
    if (!handle.m_sandboxExtension)
        return nullptr;

    return adoptRef(new SandboxExtension(handle));
}

RefPtr<StringImpl> stringByResolvingSymlinksInPath(StringView path)
{
    char resolvedPath[PATH_MAX] = { 0 };
    posixRealpath(makeUTF8CString(path), resolvedPath);
    return StringImpl::fromUTF8(resolvedPath);
}

RefPtr<StringImpl> resolveAndCreateReadWriteDirectoryForSandboxExtension(StringView path)
{
    NSError *error = nil;
    auto nsPath = path.createNSStringWithoutCopying();

    if (![[NSFileManager defaultManager] createDirectoryAtPath:nsPath.get() withIntermediateDirectories:YES attributes:nil error:&error]) {
        NSLog(@"could not create directory \"%@\" for future sandbox extension, error %@", nsPath.get(), error);
        return { };
    }

    return resolvePathForSandboxExtension(path);
}

RefPtr<StringImpl> resolvePathForSandboxExtension(StringView path)
{
    RefPtr<StringImpl> resolvedPath = stringByResolvingSymlinksInPath(path);
    if (!resolvedPath) {
        RELEASE_LOG_ERROR(Sandbox, "Could not create a valid file system representation for the string '%s' of length %u", makeUTF8CString(resolvedPath), length(resolvedPath));
        return { };
    }

    return resolvedPath;
}

auto SandboxExtension::createHandleWithoutResolvingPath(StringView path, Type type) -> std::optional<Handle>
{
    Handle handle;
    ASSERT(!handle.m_sandboxExtension);

    handle.m_sandboxExtension = SandboxExtensionImpl::create(makeUTF8CString(path), type, std::nullopt, Flags::DoNotCanonicalize);
    if (!handle.m_sandboxExtension) {
        RELEASE_LOG_ERROR(Sandbox, "Could not create a sandbox extension for '%{private}s'", makeUTF8CString(path));
        return std::nullopt;
    }

    RELEASE_LOG(Sandbox, "Successfully created a sandbox extension for '%{private}s'", makeUTF8CString(path));
    return WTF::move(handle);
}

auto SandboxExtension::createHandle(StringView path, Type type) -> std::optional<Handle>
{
    return createHandleWithoutResolvingPath(resolvePathForSandboxExtension(path), type);
}

template<typename Collection, typename Function> static Vector<SandboxExtension::Handle> createHandlesForResources(const Collection& resources, NOESCAPE const Function& createFunction)
{
    return WTF::compactMap(resources, [&](auto& resource) -> std::optional<SandboxExtension::Handle> {
        if (auto handle = createFunction(resource))
            return WTF::move(*handle);
        return std::nullopt;
    });
}

auto SandboxExtension::createReadOnlyHandlesForFiles(ASCIILiteral logLabel, const Vector<RefPtr<StringImpl>>& paths) -> Vector<Handle>
{
    return createHandlesForResources(paths, [&logLabel] (StringImpl* path) {
        auto handle = createHandle(path, Type::ReadOnly);
        if (!handle) {
            // This can legitimately fail if a directory containing the file is deleted after the file was chosen.
            // We also have reports of cases where this likely fails for some unknown reason, <rdar://problem/10156710>.
            SAFE_WTFLOGALWAYS("%s: could not create a sandbox extension for '%s'\n", logLabel, makeUTF8CString(path));
            ASSERT_NOT_REACHED();
        }
        return handle;
    });
}

auto SandboxExtension::createHandleForReadWriteDirectory(StringView path) -> std::optional<Handle>
{
    RefPtr<StringImpl> resolvedPath = resolveAndCreateReadWriteDirectoryForSandboxExtension(path);
    if (!resolvedPath)
        return std::nullopt;
    return createHandleWithoutResolvingPath(resolvedPath, Type::ReadWrite);
}

auto SandboxExtension::createHandleForTemporaryFile(StringView prefix, Type type) -> std::optional<std::pair<Handle, RefPtr<StringImpl>>>
{
    Handle handle;
    ASSERT(!handle.m_sandboxExtension);
    
    Vector<char> path(PATH_MAX);
    if (!confstr(_CS_DARWIN_USER_TEMP_DIR, borrow(path)->mutableSpan().data(), path.size()))
        return std::nullopt;
    
    // Shrink the vector.   
    auto pathLength = strlenSpan(borrow(path)->span());
    path.shrink(pathLength);

    ASSERT(path.last() == '/');

    // Append the file name.
    path.append(makeUTF8CString(prefix).span());

    auto pathString = StringImpl::fromUTF8(borrow(path)->span());
    if (!pathString)
        return std::nullopt;
    
    handle.m_sandboxExtension = SandboxExtensionImpl::create(FileSystem::fileSystemRepresentation(pathString), type);

    if (!handle.m_sandboxExtension) {
        SAFE_WTFLOGALWAYS("Could not create a sandbox extension for temporary file '%s'", makeUTF8CString(pathString));
        return std::nullopt;
    }
    return { { WTF::move(handle), WTF::move(pathString) } };
}

auto SandboxExtension::createHandleForGenericExtension(ASCIILiteral extensionClass) -> std::optional<Handle>
{
    Handle handle;
    ASSERT(!handle.m_sandboxExtension);

    handle.m_sandboxExtension = SandboxExtensionImpl::create(extensionClass, Type::Generic);
    if (!handle.m_sandboxExtension) {
        SAFE_WTFLOGALWAYS("Could not create a '%s' sandbox extension", extensionClass);
        return std::nullopt;
    }
    
    return WTF::move(handle);
}

auto SandboxExtension::createHandleForMachBootstrapExtension() -> Handle
{
    auto handle = SandboxExtension::createHandleForGenericExtension("com.apple.webkit.mach-bootstrap"_s);
    if (handle)
        return WTF::move(*handle);
    return Handle();
}

auto SandboxExtension::createHandleForMachLookup(ASCIILiteral service, std::optional<audit_token_t> auditToken, OptionSet<Flags> flags) -> std::optional<Handle>
{
    Handle handle;
    ASSERT(!handle.m_sandboxExtension);
    
    handle.m_sandboxExtension = SandboxExtensionImpl::create(service, Type::Mach, auditToken, flags);
    if (!handle.m_sandboxExtension) {
        SAFE_WTFLOGALWAYS("Could not create a '%s' sandbox extension", service);
        return std::nullopt;
    }
    
    return WTF::move(handle);
}

auto SandboxExtension::createHandlesForMachLookup(std::span<const ASCIILiteral> services, std::optional<audit_token_t> auditToken, MachBootstrapOptions machBootstrapOptions, OptionSet<Flags> flags) -> Vector<Handle>
{
    auto handles = createHandlesForResources(services, [auditToken, flags] (ASCIILiteral service) -> std::optional<Handle> {
        // Note that createHandleForMachLookup() may return null if the process has just crashed.
        return createHandleForMachLookup(service, auditToken, flags);
    });

#if HAVE(MACH_BOOTSTRAP_EXTENSION)
    if (machBootstrapOptions == MachBootstrapOptions::EnableMachBootstrap)
        handles.append(createHandleForMachBootstrapExtension());
#endif

    return handles;
}

auto SandboxExtension::createHandlesForMachLookup(std::initializer_list<const ASCIILiteral> services, std::optional<audit_token_t> auditToken, MachBootstrapOptions machBootstrapOptions, OptionSet<Flags> flags) -> Vector<Handle>
{
    return createHandlesForMachLookup(std::span { services }, auditToken, machBootstrapOptions, flags);
}

auto SandboxExtension::createHandleForReadByAuditToken(StringView path, audit_token_t auditToken) -> std::optional<Handle>
{
    Handle handle;
    ASSERT(!handle.m_sandboxExtension);

    handle.m_sandboxExtension = SandboxExtensionImpl::create(makeUTF8CString(path), Type::ReadByProcess, auditToken);
    if (!handle.m_sandboxExtension) {
        RELEASE_LOG_ERROR(Sandbox, "Could not create a sandbox extension for '%{private}s'", makeUTF8CString(path));
        return std::nullopt;
    }
    
    RELEASE_LOG(Sandbox, "Successfully created sandbox extension for '%{private}s'", makeUTF8CString(path));
    return WTF::move(handle);
}

auto SandboxExtension::createHandleForIOKitClassExtension(ASCIILiteral ioKitClass, std::optional<audit_token_t> auditToken, OptionSet<Flags> flags) -> std::optional<Handle>
{
    Handle handle;
    ASSERT(!handle.m_sandboxExtension);

    handle.m_sandboxExtension = SandboxExtensionImpl::create(ioKitClass, Type::IOKit, auditToken);
    if (!handle.m_sandboxExtension) {
        RELEASE_LOG_ERROR(Sandbox, "Could not create a sandbox extension for '%s'", ioKitClass.characters());
        return std::nullopt;
    }

    return WTF::move(handle);
}

auto SandboxExtension::createHandlesForIOKitClassExtensions(std::span<const ASCIILiteral> iokitClasses, std::optional<audit_token_t> auditToken, OptionSet<Flags> flags) -> Vector<Handle>
{
    return createHandlesForResources(iokitClasses, [auditToken, flags] (ASCIILiteral iokitClass) {
        auto handle = createHandleForIOKitClassExtension(iokitClass, auditToken, flags);
        ASSERT(handle);
        return handle;
    });
}

SandboxExtension::SandboxExtension(const Handle& handle)
    : m_sandboxExtension(WTF::move(handle.m_sandboxExtension))
{
}

SandboxExtension::~SandboxExtension()
{
    if (!m_sandboxExtension)
        return;

    ASSERT(!m_useCount);
}

bool SandboxExtension::revoke()
{
    ASSERT(m_sandboxExtension);
    ASSERT(m_useCount);
    
    if (--m_useCount)
        return true;

    return m_sandboxExtension->invalidate();
}

bool SandboxExtension::consume()
{
    ASSERT(m_sandboxExtension);

    if (m_useCount++)
        return true;

    return m_sandboxExtension->consume();
}

bool SandboxExtension::consumePermanently()
{
    ASSERT(m_sandboxExtension);

    bool result = m_sandboxExtension->consume();

    // Destroy the extension without invalidating it.
    m_sandboxExtension = nullptr;

    return result;
}

bool SandboxExtension::consumePermanently(const Handle& handle)
{
    if (!handle.m_sandboxExtension)
        return false;

    bool result = handle.m_sandboxExtension->consume();
    
    // Destroy the extension without invalidating it.
    handle.m_sandboxExtension = nullptr;

    return result;
}

bool SandboxExtension::consumePermanently(const Vector<Handle>& handleArray)
{
    bool allSucceeded = true;
    for (auto& handle : borrow(handleArray)) {
        if (!handle.m_sandboxExtension)
            continue;

        bool ok = consumePermanently(handle);
        ASSERT(ok);
        allSucceeded &= ok;
    }

    return allSucceeded;
}

} // namespace WebKit

#endif // ENABLE(SANDBOX_EXTENSIONS)
