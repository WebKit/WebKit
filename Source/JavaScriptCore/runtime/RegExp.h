/*
 *  Copyright (C) 1999-2000 Harri Porten (porten@kde.org)
 *  Copyright (C) 2007-2022 Apple Inc. All rights reserved.
 *  Copyright (C) 2009 Torch Mobile, Inc.
 *
 *  This library is free software; you can redistribute it and/or
 *  modify it under the terms of the GNU Lesser General Public
 *  License as published by the Free Software Foundation; either
 *  version 2 of the License, or (at your option) any later version.
 *
 *  This library is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 *  Lesser General Public License for more details.
 *
 *  You should have received a copy of the GNU Lesser General Public
 *  License along with this library; if not, write to the Free Software
 *  Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 */

#pragma once

#include <JavaScriptCore/JSCPtrTag.h>
#include <JavaScriptCore/MatchResult.h>
#include <JavaScriptCore/RegExpKey.h>
#include <JavaScriptCore/Structure.h>
#include <JavaScriptCore/Yarr.h>
#include <JavaScriptCore/YarrErrorCode.h>
#include <wtf/Atomics.h>
#include <wtf/BitSet.h>
#include <wtf/CodePtr.h>
#include <wtf/FixedVector.h>
#include <wtf/Forward.h>
#include <wtf/ThreadSafeLazyUniquePtr.h>
#include <wtf/text/WTFString.h>

#if ENABLE(YARR_JIT)
#include <JavaScriptCore/YarrJIT.h>
#endif

namespace JSC {

namespace Yarr {
struct YarrPatternMetadata;
}

struct RegExpRepresentation;
class VM;

// Where a first-character fast-fail filter reads the byte it tests.
enum class FirstCharacterFilterPosition : uint8_t {
    // Reads input[0]. Sound only when every match must begin at index 0.
    AtStart,
    // Reads input[lastIndex]. Sound only for a sticky pattern.
    AtLastIndex,
};

class RegExp final : public JSCell {
    friend class CachedRegExp;

public:
    using Base = JSCell;
    static constexpr unsigned StructureFlags = Base::StructureFlags | StructureIsImmortal;
    static constexpr DestructionMode needsDestruction = NeedsDestruction;

    template<typename CellType, SubspaceAccess mode>
    static GCClient::IsoSubspace* subspaceFor(VM&); // Defined in RegExpInlines.h

    JS_EXPORT_PRIVATE static RegExp* create(VM&, StringImpl* pattern, OptionSet<Yarr::Flags>);
    static void destroy(JSCell*);
    static size_t estimatedSize(JSCell*, VM&);
    DECLARE_VISIT_CHILDREN;
    JS_EXPORT_PRIVATE static void dumpToStream(const JSCell*, PrintStream&);
    void dumpSimpleName(PrintStream&) const;

    static constexpr ptrdiff_t offsetOfFlags() { return OBJECT_OFFSETOF(RegExp, m_flags); }
    static constexpr ptrdiff_t offsetOfMinimumSize() { return OBJECT_OFFSETOF(RegExp, m_minimumSize); }
    static constexpr ptrdiff_t offsetOfDirectMatchOnly8BitJITCode() { return OBJECT_OFFSETOF(RegExp, m_directMatchOnly8BitJITCode); }
    static constexpr uint16_t globalOrStickyFlagsMask = OptionSet<Yarr::Flags> { Yarr::Flags::Global, Yarr::Flags::Sticky }.toRaw();

    OptionSet<Yarr::Flags> flags() const { return m_flags; }
    unsigned minimumSize() const { return m_minimumSize; }
#define JSC_DEFINE_REGEXP_FLAG_ACCESSOR(key, name, lowerCaseName, index) bool lowerCaseName() const { return m_flags.contains(Yarr::Flags::name); }
    JSC_REGEXP_FLAGS(JSC_DEFINE_REGEXP_FLAG_ACCESSOR)
#undef JSC_DEFINE_REGEXP_FLAG_ACCESSOR
    bool globalOrSticky() const { return global() || sticky(); }
    bool eitherUnicode() const { return unicode() || unicodeSets(); }

    StringImpl* pattern() const LIFETIME_BOUND { return m_patternString.get(); }

    bool isValid() const { return !Yarr::hasError(m_constructionErrorCode); }
    ASCIILiteral errorMessage() const { return Yarr::errorMessage(m_constructionErrorCode); }
    JSObject* errorToThrow(JSGlobalObject* globalObject) { return Yarr::errorToThrow(globalObject, m_constructionErrorCode); }
    void reset()
    {
        m_state = NotCompiled;
        m_minimumSize = 0;
        m_constructionErrorCode = Yarr::ErrorCode::NoError;
        updateDirectMatchOnly8BitJITCode();
    }

    JS_EXPORT_PRIVATE int match(JSGlobalObject*, StringView, unsigned startOffset, std::span<int> ovector);

    // Returns false if we couldn't run the regular expression for any reason.
    bool matchConcurrently(VM&, StringView, unsigned startOffset, int& position, std::span<int> ovector);
    
    JS_EXPORT_PRIVATE MatchResult match(JSGlobalObject*, StringView, unsigned startOffset);

    bool matchConcurrently(VM&, StringView, unsigned startOffset, MatchResult&);

    // Call these versions of the match functions if you're desperate for performance.
    template<Yarr::MatchFrom thread = Yarr::MatchFrom::VMThread>
    int matchInline(JSGlobalObject* nullOrGlobalObject, VM&, StringView, unsigned startOffset, std::span<int> ovector);
    template<Yarr::MatchFrom thread = Yarr::MatchFrom::VMThread>
    MatchResult matchInline(JSGlobalObject* nullOrGlobalObject, VM&, StringView, unsigned startOffset);
    
    unsigned numSubpatterns() const { return m_numSubpatterns; }

    unsigned offsetVectorBaseForNamedCaptures() const
    {
        return (numSubpatterns() + 1) * 2;
    }

    int offsetVectorSize() const { return m_ovector.size(); }

    std::span<int> ovectorSpan() { return m_ovector.mutableSpan(); }

    bool hasNamedCaptures() const
    {
        return m_rareData && !m_rareData->m_captureGroupNames.isEmpty();
    }

    bool hasDuplicateNamedCaptureGroups() const
    {
        return m_rareData && m_rareData->m_numDuplicateNamedCaptureGroups;
    }

    AtomStringImpl* getCaptureGroupNameForSubpatternId(unsigned i) const
    {
        if (!i || !m_rareData || m_rareData->m_captureGroupNames.isEmpty())
            return nullptr;
        ASSERT(m_rareData);
        return m_rareData->m_captureGroupNames[i].get();
    }

    bool hasCaptureGroupNameForSubpatternId(unsigned i) const
    {
        return !isEmpty(getCaptureGroupNameForSubpatternId(i));
    }

    Structure* ensureGroupsStructure(VM&, JSGlobalObject*);

WTF_ALLOW_UNSAFE_BUFFER_USAGE_BEGIN
    template <typename Offsets>
    unsigned subpatternIdForGroupName(StringView groupName, const Offsets ovector) const
    {
        if (!m_rareData)
            return 0;
        auto it = m_rareData->m_namedGroupToParenIndices.find<StringViewHashTranslator>(groupName);
        if (it == m_rareData->m_namedGroupToParenIndices.end())
            return 0;
        if (it->value.size() == 1)
            return it->value[0];

        return ovector[offsetVectorBaseForNamedCaptures() + it->value[0] - 1];
    }
WTF_ALLOW_UNSAFE_BUFFER_USAGE_END

    bool hasCode()
    {
        return m_state == JITCode || m_state == ByteCode;
    }

    bool hasCodeFor(Yarr::CharSize);
    bool hasMatchOnlyCodeFor(Yarr::CharSize);

    void deleteCode();

#if ENABLE(REGEXP_TRACING)
    constexpr static unsigned SameLineFormatedRegExpnWidth = 74;
    static void printTraceHeader();
    void printTraceData();
#endif

    inline static Structure* createStructure(VM&, JSGlobalObject*, JSValue);

    DECLARE_INFO;

    RegExpKey key() { return RegExpKey(m_flags, m_patternString); }

    RefPtr<StringImpl> escapedPattern() const;

    RefPtr<StringImpl> toSourceString() const;

#if ENABLE(YARR_JIT)
    Yarr::YarrCodeBlock* getRegExpJITCodeBlock()
    {
        if (m_state != JITCode)
            return nullptr;

        return m_regExpJITCode.get();
    }

    Yarr::YarrCodeBlock* getRegExpJITCodeBlockConcurrently()
    {
        return m_regExpJITCode.get();
    }
#endif

    bool hasValidAtom() const { return !!m_atom; }
    StringImpl* atom() const LIFETIME_BOUND { return m_atom.get(); }
    Yarr::SpecificPattern specificPattern() const { return m_specificPattern; }

    void setIsComingFromLiteral() { m_isComingFromLiteral = true; }

    const WTF::BitSet<256>* firstCharacterBitmap(FirstCharacterFilterPosition);

private:
    friend class RegExpCache;
    RegExp(VM&, StringImpl*, OptionSet<Yarr::Flags>);
    void finishCreation(VM&);

    void updateMetadata(Yarr::YarrPatternMetadata&);
    void updateDirectMatchOnly8BitJITCode();

    static RegExp* createWithoutCaching(VM&, StringImpl*, OptionSet<Yarr::Flags>);

    enum RegExpState : uint8_t {
        ParseError,
        JITCode,
        ByteCode,
        NotCompiled
    };

    void byteCodeCompileIfNecessary(VM*);

    void compile(VM*, Yarr::CharSize, std::optional<StringView> sampleString);
    void compileIfNecessary(VM&, Yarr::CharSize, std::optional<StringView> sampleString);

    void compileMatchOnly(VM*, Yarr::CharSize, std::optional<StringView> sampleString);
    void compileIfNecessaryMatchOnly(VM&, Yarr::CharSize, std::optional<StringView> sampleString);

#if ENABLE(YARR_JIT_DEBUG)
    void matchCompareWithInterpreter(StringView, int startOffset, int* offsetVector, int jitResult);
#endif

#if ENABLE(YARR_JIT)
    Yarr::YarrCodeBlock& ensureRegExpJITCode();
#endif

    struct RareData {
        WTF_DEPRECATED_MAKE_STRUCT_FAST_ALLOCATED(RareData);
        unsigned m_numDuplicateNamedCaptureGroups;
        FixedVector<RefPtr<AtomStringImpl>> m_captureGroupNames;

        // This first element of the RHS vector is the subpatternId in the non-duplicate case.
        // For the duplicate case, the first element is the namedCaptureGroupId.
        // The remaining elements are the subpatternIds for each of the duplicate groups.
        HashMap<RefPtr<StringImpl>, Vector<unsigned>> m_namedGroupToParenIndices;
        WriteBarrierStructureID m_cachedGroupsStructureID;
    };

    const RefPtr<StringImpl> m_patternString;
    RefPtr<StringImpl> m_atom;
    OptionSet<Yarr::Flags> m_flags;
    RegExpState m_state { NotCompiled };
    Yarr::SpecificPattern m_specificPattern { Yarr::SpecificPattern::None };
    Yarr::ErrorCode m_constructionErrorCode { Yarr::ErrorCode::NoError };
    bool m_isComingFromLiteral : 1 { false };
    mutable bool m_sourceIsKnownToBePattern : 1 { false };
    bool m_hasMetadata : 1 { false };
    unsigned m_numSubpatterns { 0 };
    unsigned m_minimumSize { 0 };
    std::unique_ptr<Yarr::BytecodePattern> m_regExpBytecode;
#if ENABLE(YARR_JIT)
    std::unique_ptr<Yarr::YarrCodeBlock> m_regExpJITCode;
#endif
    CodePtr<YarrMatchOnly8BitPtrTag> m_directMatchOnly8BitJITCode;
    std::unique_ptr<RareData> m_rareData;
    FixedVector<int> m_ovector;
    mutable ThreadSafeLazyUniquePtr<const WTF::BitSet<256>> m_firstCharacterBitmap;
#if ENABLE(REGEXP_TRACING)
    double m_rtMatchOnlyTotalSubjectStringLen { 0.0 };
    double m_rtMatchTotalSubjectStringLen { 0.0 };
    unsigned m_rtMatchOnlyCallCount { 0 };
    unsigned m_rtMatchOnlyFoundCount { 0 };
    unsigned m_rtMatchCallCount { 0 };
    unsigned m_rtMatchFoundCount { 0 };
#endif
};

} // namespace JSC
