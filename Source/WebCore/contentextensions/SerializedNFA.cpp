/*
 * Copyright (C) 2020 Apple Inc. All rights reserved.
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
#include "SerializedNFA.h"

#include "NFA.h"
#include <wtf/Borrow.h>
#include <wtf/FileHandle.h>
#include <wtf/FileSystem.h>
#include <wtf/text/ParsingUtilities.h>

#if ENABLE(CONTENT_EXTENSIONS)

namespace WebCore::ContentExtensions {

// Creating, mapping and deleting a temporary file costs more than converting a small NFA to a DFA.
static constexpr size_t maxInMemoryNFASize = 512 * KB;

template<typename T>
bool writeAllToFile(FileSystem::FileHandle& file, const T& container)
{
    Borrow borrowedContainer { container };
    auto bytes = spanReinterpretCast<const uint8_t>(borrowedContainer->span());
    while (!bytes.empty()) {
        auto written = file.write(bytes);
        if (!written)
            return false;
        skip(bytes, *written);
    }
    return true;
}

template<typename T>
static std::span<const T> consumeElements(std::span<const uint8_t>& bytes, const Vector<T, 0, ContentExtensionsOverflowHandler>& writtenVector)
{
    return spanReinterpretCast<const T>(consumeSpan(bytes, writtenVector.size() * sizeof(T)));
}

template<typename> inline constexpr bool hasZeroInlineCapacity = false;
template<typename T, typename OverflowHandler, size_t minCapacity, typename Malloc>
inline constexpr bool hasZeroInlineCapacity<Vector<T, 0, OverflowHandler, minCapacity, Malloc>> = true;

std::optional<SerializedNFA> SerializedNFA::serialize(NFA&& nfa)
{
    static_assert(hasZeroInlineCapacity<decltype(NFA::nodes)>
        && hasZeroInlineCapacity<decltype(NFA::transitions)>
        && hasZeroInlineCapacity<decltype(NFA::targets)>
        && hasZeroInlineCapacity<decltype(NFA::epsilonTransitionsTargets)>
        && hasZeroInlineCapacity<decltype(NFA::actions)>,
        "SerializedNFA stores spans into m_storage, which requires zero inline capacity so moving NFA preserves element addresses.");

    if (nfa.memoryUsed() <= maxInMemoryNFASize) {
        Spans spans { nfa.nodes.span(), nfa.transitions.span(), nfa.targets.span(), nfa.epsilonTransitionsTargets.span(), nfa.actions.span() };
        return SerializedNFA { WTF::move(nfa), spans };
    }

    auto [filename, fileHandle] = FileSystem::openTemporaryFile("SerializedNFA"_s);
    if (!fileHandle)
        return std::nullopt;

    bool wroteSuccessfully = writeAllToFile(fileHandle, nfa.nodes)
        && writeAllToFile(fileHandle, nfa.transitions)
        && writeAllToFile(fileHandle, nfa.targets)
        && writeAllToFile(fileHandle, nfa.epsilonTransitionsTargets)
        && writeAllToFile(fileHandle, nfa.actions);
    if (!wroteSuccessfully) {
        fileHandle = { };
        FileSystem::deleteFile(filename);
        return std::nullopt;
    }

    auto mappedFile = fileHandle.map(FileSystem::MappedFileMode::Private);
    fileHandle = { };
    FileSystem::deleteFile(filename);
    if (!mappedFile)
        return std::nullopt;

    auto remainingBytes = mappedFile->span();
    Spans spans {
        consumeElements(remainingBytes, nfa.nodes),
        consumeElements(remainingBytes, nfa.transitions),
        consumeElements(remainingBytes, nfa.targets),
        consumeElements(remainingBytes, nfa.epsilonTransitionsTargets),
        consumeElements(remainingBytes, nfa.actions)
    };
    ASSERT(remainingBytes.empty());

    nfa.clear();

    return SerializedNFA { WTF::move(*mappedFile), spans };
}

SerializedNFA::SerializedNFA(Storage&& storage, const Spans& spans)
    : m_storage(WTF::move(storage))
    , m_spans(spans)
{
}

} // namespace WebCore::ContentExtensions

#endif // ENABLE(CONTENT_EXTENSIONS)
