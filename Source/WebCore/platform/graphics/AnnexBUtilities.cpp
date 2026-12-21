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

#include "config.h"
#include "AnnexBUtilities.h"

#include "H264Utilities.h"
#include "HEVCUtilities.h"
#include <array>
#include <wtf/Borrow.h>
#include <wtf/FlipBytes.h>
#include <wtf/StdLibExtras.h>

namespace WebCore {

Vector<NaluIndex> findNaluIndices(std::span<const uint8_t> buffer)
{
    // This is sorta like Boyer-Moore, but with only the first optimization step: given a 3-byte
    // sequence we're looking at, if the 3rd byte isn't 1 or 0, skip ahead to the next 3-byte
    // sequence. 0s and 1s are relatively rare, so this will skip the majority of reads/checks.
    constexpr size_t naluShortStartSequenceSize = 3;
    Vector<NaluIndex> indices;
    if (buffer.size() < naluShortStartSequenceSize)
        return indices;

    size_t end = buffer.size() - naluShortStartSequenceSize;
    for (size_t i = 0; i < end;) {
        if (buffer[i + 2] > 1) {
            i += 3;
            continue;
        }
        if (buffer[i + 2] == 1) {
            if (!buffer[i + 1] && !buffer[i]) {
                NaluIndex index { i, i + 3, 0 };
                if (index.startOffset > 0 && !buffer[index.startOffset - 1])
                    --index.startOffset;

                if (!indices.isEmpty())
                    indices.last().payloadSize = index.startOffset - indices.last().payloadStartOffset;

                indices.append(index);
            }
            i += 3;
        } else
            ++i;
    }

    if (!indices.isEmpty())
        indices.last().payloadSize = buffer.size() - indices.last().payloadStartOffset;

    return indices;
}

Vector<uint8_t> parseRbsp(std::span<const uint8_t> data)
{
    Vector<uint8_t> out(ReserveCapacityTag { }, data.size());
    for (size_t i = 0; i < data.size();) {
        if (data.size() - i >= 3 && !data[i] && !data[i + 1] && data[i + 2] == 3) {
            out.append(data[i++]);
            out.append(data[i++]);
            // Skip the emulation prevention byte.
            i++;
        } else
            out.append(data[i++]);
    }
    return out;
}

Vector<uint8_t> annexBToLengthPrefixed(std::span<const uint8_t> data, std::span<const NaluIndex> naluIndices)
{
    size_t totalSize = 0;
    for (auto& index : naluIndices) {
        if (index.payloadSize)
            totalSize += sizeof(uint32_t) + index.payloadSize;
    }

    Vector<uint8_t> result(ReserveCapacityTag { }, totalSize);
    for (auto& index : naluIndices) {
        if (!index.payloadSize)
            continue;
        uint32_t length = flipBytes(static_cast<uint32_t>(index.payloadSize));
        result.append(asByteSpan(length));
        result.append(data.subspan(index.payloadStartOffset, index.payloadSize));
    }

    return result;
}

static constexpr std::array<uint8_t, 4> annexBStartCode { 0, 0, 0, 1 };
// lengthPrefixedToAnnexB only supports 4 byte NALU lengths.
static constexpr size_t supportedLengthFieldSize = 4;

static void appendAnnexBNalu(Vector<uint8_t>& result, std::span<const uint8_t> nalu)
{
    result.append(std::span { annexBStartCode });
    result.append(nalu);
}

std::optional<Vector<uint8_t>> annexBParameterSetsFromAVCDecoderConfigurationRecord(std::span<const uint8_t> record)
{
    auto parameterSets = parseAVCCParameterSets(record);
    if (!parameterSets || parameterSets->lengthFieldSize != supportedLengthFieldSize)
        return { };

    Vector<uint8_t> result;
    for (auto nalu : borrow(parameterSets->sequenceParameterSets))
        appendAnnexBNalu(result, nalu);
    for (auto nalu : borrow(parameterSets->pictureParameterSets))
        appendAnnexBNalu(result, nalu);
    return result;
}

std::optional<Vector<uint8_t>> annexBParameterSetsFromHEVCDecoderConfigurationRecord(std::span<const uint8_t> record)
{
    auto parameterSets = parseHVCCParameterSets(record);
    if (!parameterSets || parameterSets->lengthFieldSize != supportedLengthFieldSize)
        return { };

    Vector<uint8_t> result;
    for (auto& parameterSet : borrow(parameterSets->paramSets))
        appendAnnexBNalu(result, parameterSet.data);
    return result;
}

std::optional<Vector<uint8_t>> lengthPrefixedToAnnexB(std::span<const uint8_t> data, std::span<const uint8_t> annexBPrefix)
{
    Vector<uint8_t> result(ReserveCapacityTag { }, annexBPrefix.size() + data.size());
    result.append(annexBPrefix);

    while (!data.empty()) {
        if (data.size() < sizeof(uint32_t))
            return { };
        uint32_t naluSize = data[0] << 24 | data[1] << 16 | data[2] << 8 | data[3];
        skip(data, sizeof(uint32_t));
        if (naluSize > data.size())
            return { };
        appendAnnexBNalu(result, consumeSpan(data, naluSize));
    }

    return result;
}

}
