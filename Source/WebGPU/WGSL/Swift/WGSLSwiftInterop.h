/*
 * Copyright (c) 2026 Apple Inc. All rights reserved.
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
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. ``AS IS'' AND ANY
 * EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL APPLE INC. OR
 * CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL,
 * EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO,
 * PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
 * PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY
 * OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#pragma once

#include <atomic>
#include <cstdint>
#include <span>
#include <stdlib.h>
#include <wtf/StdLibExtras.h>
#include <wtf/SwiftBridging.h>
#include <wtf/Vector.h>
#include <wtf/text/WTFString.h>

namespace WGSLSwiftInterop {

inline size_t maxRetainedCacheBytes()
{
#if PLATFORM(MAC) || PLATFORM(MACCATALYST)
    return 32 * 1024 * 1024;
#else
    return 10 * 1024 * 1024;
#endif
}

inline bool stringIs8Bit(const String& s) { return s.is8Bit(); }
inline size_t stringLength(const String& s) { return s.length(); }
inline uint8_t stringLatin1CodeUnitAt(const String& s, size_t i) { return byteCast<uint8_t>(s.span8())[i]; }
inline uint16_t stringUTF16CodeUnitAt(const String& s, size_t i) { return static_cast<uint16_t>(s.span16()[i]); }
inline void copyLatin1CodeUnits(const String& s, std::span<uint8_t> dst NOESCAPE_FOR_SWIFT) { memcpySpan(dst, byteCast<uint8_t>(s.span8())); }
inline void copyUTF16CodeUnits(const String& s, std::span<char16_t> dst NOESCAPE_FOR_SWIFT) { memcpySpan(dst, s.span16()); }
inline bool stringEqualsLatin1(const String& s, std::span<const uint8_t> bytes NOESCAPE_FOR_SWIFT)
{
    return s.is8Bit() && equalSpans(byteCast<uint8_t>(s.span8()), bytes);
}
inline bool stringEqualsUTF16(const String& s, std::span<const char16_t> units NOESCAPE_FOR_SWIFT)
{
    return !s.is8Bit() && equalSpans(s.span16(), units);
}
inline uint64_t staticCheckHashSeed()
{
    static std::atomic<uint64_t> cachedSeed { 0 };
    uint64_t seed = cachedSeed.load(std::memory_order_relaxed);
    if (seed) [[likely]]
        return seed;
    uint64_t generated = 0;
    do {
        arc4random_buf(&generated, sizeof(generated));
    } while (!generated);
    uint64_t expected = 0;
    if (cachedSeed.compare_exchange_strong(expected, generated, std::memory_order_relaxed, std::memory_order_relaxed))
        return generated;
    return expected;
}

inline uint64_t hashStaticCheckInput(const String& s, uint32_t maxBuffersVertex, uint32_t maxBuffersFragment, uint32_t maxBuffersCompute, uint32_t maxWorkgroupStorageSize, bool hasSupportedExtensions, uint32_t supportedExtensionsMask, size_t featureCount)
{
    uint64_t seed = staticCheckHashSeed();
    uint64_t h = 14695981039346656037ULL ^ seed;
    auto mix = [&](uint64_t v) {
        h ^= v;
        h *= 1099511628211ULL;
        h ^= h >> 33;
    };
    mix(seed);
    mix(static_cast<uint64_t>(maxBuffersVertex) | (static_cast<uint64_t>(maxBuffersFragment) << 32));
    mix(static_cast<uint64_t>(maxBuffersCompute) | (static_cast<uint64_t>(maxWorkgroupStorageSize) << 32));
    mix(static_cast<uint64_t>(supportedExtensionsMask) | (static_cast<uint64_t>(hasSupportedExtensions ? 1 : 0) << 32) | (static_cast<uint64_t>(featureCount) << 40));
    if (s.is8Bit()) {
        auto bytes = byteCast<uint8_t>(s.span8());
        size_t len = bytes.size();
        mix(len);
        size_t offset = 0;
        for (; offset + 8 <= len; offset += 8) {
            uint64_t word = 0;
            memcpySpan(asMutableByteSpan(word), bytes.subspan(offset, 8));
            mix(word);
        }
        for (; offset < len; ++offset)
            mix(bytes[offset]);
    } else {
        auto units = s.span16();
        size_t len = units.size();
        mix(len | (1ULL << 63));
        size_t offset = 0;
        for (; offset + 4 <= len; offset += 4) {
            uint64_t word = 0;
            memcpySpan(asMutableByteSpan(word), asBytes(units.subspan(offset, 4)));
            mix(word);
        }
        for (; offset < len; ++offset)
            mix(static_cast<uint16_t>(units[offset]));
    }
    h ^= seed;
    h ^= h >> 30;
    h *= 0xbf58476d1ce4e5b9ULL;
    h ^= h >> 27;
    h *= 0x94d049bb133111ebULL;
    h ^= h >> 31;
    return h;
}

using StringVector = Vector<String>;
inline size_t stringVectorCount(const StringVector& v) { return v.size(); }
inline String stringVectorAt(const StringVector& v, size_t i) { return v[i]; }

struct Diagnostic {
    String message;
    uint32_t line { 0 };
    uint32_t lineOffset { 0 };
    uint32_t offset { 0 };
    uint32_t length { 0 };
} SWIFT_SELF_CONTAINED;

using Diagnostics = Vector<Diagnostic>;
inline void appendDiagnostic(Diagnostics& v, const Diagnostic& d) { v.append(d); }

struct StaticLocation {
    uint8_t kind { 0 };
    uint32_t location { 0 };
    uint8_t primitiveKind { 0 };
    uint8_t vectorSize { 1 };
    bool hasInterpolation { false };
    uint8_t interpType { 0 };
    uint8_t interpSampling { 0 };
} SWIFT_SELF_CONTAINED;

using StaticLocations = Vector<StaticLocation>;
inline void appendStaticLocation(StaticLocations& v, const StaticLocation& loc) { v.append(loc); }

struct StaticEntryPoint {
    String originalName;
    uint8_t stage { 0 };
    uint32_t clipDistancesCount { 0 };
    uint32_t builtinFlags { 0 };
    StaticLocations locations;
} SWIFT_SELF_CONTAINED;

using StaticEntryPoints = Vector<StaticEntryPoint>;
inline void appendStaticEntryPoint(StaticEntryPoints& v, const StaticEntryPoint& ep) { v.append(ep); }

struct StaticCheckConfig {
    uint32_t maxBuffersVertex { 8 };
    uint32_t maxBuffersFragment { 8 };
    uint32_t maxBuffersCompute { 8 };
    uint32_t maxWorkgroupStorageSize { 16384 };
    StringVector features;
    bool hasSupportedExtensions { false };
    uint32_t supportedExtensionsMask { 0 };
    bool disableCaching { false };
} SWIFT_SELF_CONTAINED;

struct StaticCheckOutput {
    Diagnostics errors;
    Diagnostics warnings;
    StaticEntryPoints entryPoints;
} SWIFT_SELF_CONTAINED;

struct PrepareLayoutEntry {
    uint32_t binding { 0 };
    uint32_t webBinding { 0 };
    uint8_t visibility { 0 };
    uint8_t bindingKind { 0 };
    uint8_t bufferType { 0 };
    bool hasDynamicOffset { false };
    uint64_t minBindingSize { 0 };
    uint8_t samplerType { 0 };
    uint8_t textureSampleType { 0 };
    uint8_t viewDimension { 0 };
    bool multisampled { false };
    uint8_t storageAccess { 0 };
    uint8_t texelFormat { 0 };
    String name;
    uint32_t vertexArgBufIdx { 0xffffffffu };
    uint32_t vertexArgBufSizeIdx { 0xffffffffu };
    uint32_t vertexBufDynOff { 0xffffffffu };
    uint32_t fragmentArgBufIdx { 0xffffffffu };
    uint32_t fragmentArgBufSizeIdx { 0xffffffffu };
    uint32_t fragmentBufDynOff { 0xffffffffu };
    uint32_t computeArgBufIdx { 0xffffffffu };
    uint32_t computeArgBufSizeIdx { 0xffffffffu };
    uint32_t computeBufDynOff { 0xffffffffu };
} SWIFT_SELF_CONTAINED;

using PrepareLayoutEntries = Vector<PrepareLayoutEntry>;
inline size_t prepareLayoutEntryCount(const PrepareLayoutEntries& v) { return v.size(); }
inline PrepareLayoutEntry prepareLayoutEntryAt(const PrepareLayoutEntries& v, size_t i) { return v[i]; }
inline void appendPrepareLayoutEntry(PrepareLayoutEntries& v, const PrepareLayoutEntry& e) { v.append(e); }

struct PrepareLayoutGroup {
    uint32_t group { 0 };
    PrepareLayoutEntries entries;
} SWIFT_SELF_CONTAINED;

using PrepareLayoutGroups = Vector<PrepareLayoutGroup>;
inline size_t prepareLayoutGroupCount(const PrepareLayoutGroups& v) { return v.size(); }
inline uint32_t prepareLayoutGroupNumberAt(const PrepareLayoutGroups& v, size_t i) { return v[i].group; }
inline size_t prepareLayoutGroupEntryCountAt(const PrepareLayoutGroups& v, size_t i) { return v[i].entries.size(); }
inline PrepareLayoutEntry prepareLayoutGroupEntryAt(const PrepareLayoutGroups& v, size_t groupIdx, size_t entryIdx) { return v[groupIdx].entries[entryIdx]; }
inline void appendPrepareLayoutGroup(PrepareLayoutGroups& v, const PrepareLayoutGroup& g) { v.append(g); }

struct PrepareEntryPointRequest {
    String name;
    bool hasLayout { false };
    PrepareLayoutGroups groups;
} SWIFT_SELF_CONTAINED;

using PrepareEntryPointRequests = Vector<PrepareEntryPointRequest>;
inline size_t prepareRequestCount(const PrepareEntryPointRequests& v) { return v.size(); }
inline String prepareRequestNameAt(const PrepareEntryPointRequests& v, size_t i) { return v[i].name; }
inline bool prepareRequestHasLayoutAt(const PrepareEntryPointRequests& v, size_t i) { return v[i].hasLayout; }
inline size_t prepareRequestGroupCountAt(const PrepareEntryPointRequests& v, size_t i) { return v[i].groups.size(); }
inline uint32_t prepareRequestGroupNumberAt(const PrepareEntryPointRequests& v, size_t reqIdx, size_t groupIdx) { return v[reqIdx].groups[groupIdx].group; }
inline size_t prepareRequestGroupEntryCountAt(const PrepareEntryPointRequests& v, size_t reqIdx, size_t groupIdx) { return v[reqIdx].groups[groupIdx].entries.size(); }
inline PrepareLayoutEntry prepareRequestGroupEntryAt(const PrepareEntryPointRequests& v, size_t reqIdx, size_t groupIdx, size_t entryIdx) { return v[reqIdx].groups[groupIdx].entries[entryIdx]; }

struct PrepareSpecConstant {
    String key;
    String mangledName;
    uint8_t type { 0 };
} SWIFT_SELF_CONTAINED;

using PrepareSpecConstants = Vector<PrepareSpecConstant>;
inline void appendPrepareSpecConstant(PrepareSpecConstants& v, const PrepareSpecConstant& c) { v.append(c); }

struct PrepareMinBindingSizeUpdate {
    uint32_t layoutIndex { 0 };
    uint32_t groupIndex { 0 };
    uint32_t entryIndex { 0 };
    uint64_t newMinBindingSize { 0 };
} SWIFT_SELF_CONTAINED;

using PrepareMinBindingSizeUpdates = Vector<PrepareMinBindingSizeUpdate>;
inline void appendPrepareMinBindingSizeUpdate(PrepareMinBindingSizeUpdates& v, const PrepareMinBindingSizeUpdate& u) { v.append(u); }

struct PrepareEntryPointInfo {
    String originalName;
    String mangledName;
    uint8_t stage { 0 };
    bool invariantIsPresent { false };
    uint32_t wgWidthExprId { 0 };
    uint32_t wgHeightExprId { 0 };
    uint32_t wgDepthExprId { 0 };
    uint64_t sizeForWorkgroupVariables { 0 };
    uint64_t bindingCount { 0 };
    uint64_t requiredImmediateSlots { 0 };
    uint32_t immediateSize { 0 };
    bool usesInvariant { false };
    bool usesWorkgroupIndex { false };
    bool usesGlobalInvocationIndex { false };
    bool hasDefaultLayout { false };
    PrepareSpecConstants specConstants;
    PrepareLayoutGroups defaultLayoutGroups;
} SWIFT_SELF_CONTAINED;

using PrepareEntryPointInfos = Vector<PrepareEntryPointInfo>;
inline void appendPrepareEntryPointInfo(PrepareEntryPointInfos& v, const PrepareEntryPointInfo& info) { v.append(info); }

struct PrepareOutput {
    bool hasError { false };
    Diagnostic error;
    PrepareEntryPointInfos entryPoints;
    PrepareMinBindingSizeUpdates minBindingSizeUpdates;
} SWIFT_SELF_CONTAINED;

struct ConstantEntry {
    String key;
    uint8_t kind { 255 };
    int64_t intVal { 0 };
    uint64_t uintVal { 0 };
    double floatVal { 0 };
    uint16_t halfBits { 0 };
} SWIFT_SELF_CONTAINED;

using ConstantEntries = Vector<ConstantEntry>;
inline size_t constantEntryCount(const ConstantEntries& v) { return v.size(); }
inline ConstantEntry constantEntryAt(const ConstantEntries& v, size_t i) { return v[i]; }
inline void appendConstantEntry(ConstantEntries& v, const ConstantEntry& c) { v.append(c); }

struct GenerateOutput {
    bool succeeded { false };
    bool hasError { false };
    Diagnostic error;
    String msl;
    ConstantEntries resolvedConstants;
} SWIFT_SELF_CONTAINED;

struct WorkgroupSizeOutput {
    bool succeeded { false };
    int64_t width { 1 };
    int64_t height { 1 };
    int64_t depth { 1 };
} SWIFT_SELF_CONTAINED;

} // namespace WGSLSwiftInterop
