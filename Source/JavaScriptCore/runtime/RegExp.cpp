/*
 *  Copyright (C) 1999-2001, 2004 Harri Porten (porten@kde.org)
 *  Copyright (c) 2007-2021 Apple Inc. All rights reserved.
 *  Copyright (C) 2009 Torch Mobile, Inc.
 *  Copyright (C) 2010 Peter Varga (pvarga@inf.u-szeged.hu), University of Szeged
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

#include "config.h"
#include "RegExp.h"

#include "Lexer.h"
#include "RegExpCache.h"
#include "RegExpInlines.h"
#include "SourceCharacters.h"
#include "YarrJIT.h"
#include "YarrPattern.h"
#include <wtf/Assertions.h>
#include <wtf/Atomics.h>
#include <wtf/DataLog.h>
#include <wtf/Scope.h>
#include <wtf/text/MakeString.h>

namespace JSC {

const ClassInfo RegExp::s_info = { "RegExp"_s, nullptr, nullptr, nullptr, CREATE_METHOD_TABLE(RegExp) };

#if REGEXP_FUNC_TEST_DATA_GEN
const char* const RegExpFunctionalTestCollector::s_fileName = "/tmp/RegExpTestsData";
RegExpFunctionalTestCollector* RegExpFunctionalTestCollector::s_instance = 0;

RegExpFunctionalTestCollector* RegExpFunctionalTestCollector::get()
{
    if (!s_instance)
        s_instance = new RegExpFunctionalTestCollector();

    return s_instance;
}

void RegExpFunctionalTestCollector::outputOneTest(RegExp* regExp, StringView s, int startOffset, int* ovector, int result)
{
    if ((!m_lastRegExp) || (m_lastRegExp != regExp)) {
        m_lastRegExp = regExp;
        fputc('/', m_file);
        outputEscapedString(regExp->pattern(), true);
        fputc('/', m_file);
        SAFE_FPRINTF(m_file, "%s\n", Yarr::flagsString(regExp->flags()));
    }

    fprintf(m_file, " \"");
    outputEscapedString(s);
    fprintf(m_file, "\", %d, %d, (", startOffset, result);
    for (unsigned i = 0; i <= regExp->numSubpatterns(); i++) {
        int subpatternBegin = ovector[i * 2];
        int subpatternEnd = ovector[i * 2 + 1];
        if (subpatternBegin == -1 || subpatternEnd < subpatternBegin) {
            subpatternBegin = -1;
            subpatternEnd = -1;
        }
        fprintf(m_file, "%d, %d", subpatternBegin, subpatternEnd);
        if (i < regExp->numSubpatterns())
            fputs(", ", m_file);
    }

    fprintf(m_file, ")\n");
    fflush(m_file);
}

RegExpFunctionalTestCollector::RegExpFunctionalTestCollector()
{
    m_file = fopen(s_fileName, "r+");
    if  (!m_file)
        m_file = fopen(s_fileName, "w+");

    fseek(m_file, 0L, SEEK_END);
}

RegExpFunctionalTestCollector::~RegExpFunctionalTestCollector()
{
    fclose(m_file);
    s_instance = 0;
}

void RegExpFunctionalTestCollector::outputEscapedString(StringView s, bool escapeSlash)
{
    int len = s.length();
    
    for (int i = 0; i < len; ++i) {
        char16_t c = s[i];

        switch (c) {
        case '\0':
            fputs("\\0", m_file);
            break;
        case '\a':
            fputs("\\a", m_file);
            break;
        case '\b':
            fputs("\\b", m_file);
            break;
        case '\f':
            fputs("\\f", m_file);
            break;
        case '\n':
            fputs("\\n", m_file);
            break;
        case '\r':
            fputs("\\r", m_file);
            break;
        case '\t':
            fputs("\\t", m_file);
            break;
        case '\v':
            fputs("\\v", m_file);
            break;
        case '/':
            if (escapeSlash)
                fputs("\\/", m_file);
            else
                fputs("/", m_file);
            break;
        case '\"':
            fputs("\\\"", m_file);
            break;
        case '\\':
            fputs("\\\\", m_file);
            break;
        case '\?':
            fputs("\?", m_file);
            break;
        default:
            if (c > 0x7f)
                fprintf(m_file, "\\u%04x", c);
            else 
                fputc(c, m_file);
            break;
        }
    }
}
#endif

RegExp::RegExp(VM& vm, StringImpl* patternString, OptionSet<Yarr::Flags> flags)
    : JSCell(vm, vm.regExpStructure.get())
    , m_patternString(patternString)
    , m_flags(flags)
{
    ASSERT(m_flags != Yarr::Flags::DeletedValue);
}

void RegExp::finishCreation(VM& vm)
{
    Base::finishCreation(vm);
    Yarr::YarrPattern pattern(m_patternString, m_flags, m_constructionErrorCode);
    if (!isValid()) {
        m_state = ParseError;
        return;
    }

    updateMetadataFromPattern(pattern);
}

void RegExp::updateMetadataFromPattern(Yarr::YarrPattern& pattern)
{
    // We don't need to rebuild the metadata because m_patternString and m_flags never
    // change and all the YarrPatterns that end up here are constructed from them.
    if (m_hasMetadata) {
        ASSERT(equal(m_atom.get(), pattern.m_atom.get()));
        ASSERT(m_specificPattern == pattern.m_specificPattern);
        ASSERT(m_numSubpatterns == pattern.m_numSubpatterns);
        ASSERT(!!m_rareData == (!pattern.m_captureGroupNames.isEmpty() || !pattern.m_namedGroupToParenIndices.isEmpty()));
        ASSERT(!m_rareData || m_rareData->m_captureGroupNames.size() == pattern.m_captureGroupNames.size());
        ASSERT(!m_rareData || m_rareData->m_numDuplicateNamedCaptureGroups == pattern.m_numDuplicateNamedCaptureGroups);
        return;
    }

    m_atom = WTF::move(pattern.m_atom);
    m_specificPattern = pattern.m_specificPattern;
    m_numSubpatterns = pattern.m_numSubpatterns;

    if (!pattern.m_captureGroupNames.isEmpty() || !pattern.m_namedGroupToParenIndices.isEmpty()) {
        auto rareData = makeUnique<RareData>();
        rareData->m_numDuplicateNamedCaptureGroups = pattern.m_numDuplicateNamedCaptureGroups;
        rareData->m_captureGroupNames = FixedVector<RefPtr<AtomStringImpl>>::map(pattern.m_captureGroupNames, [](auto& name) {
            return AtomStringImpl::add(name);

        });
        rareData->m_namedGroupToParenIndices.swap(pattern.m_namedGroupToParenIndices);
        // The concurrent GC thread reads m_rareData in visitChildren, so it must observe a fully initialized RareData.
        WTF::storeStoreFence();
        m_rareData = WTF::move(rareData);
    }

    unsigned offsetVectorSize = offsetVectorBaseForNamedCaptures();
    if (hasNamedCaptures())
        offsetVectorSize += m_rareData->m_numDuplicateNamedCaptureGroups;
    if (m_ovector.size() != offsetVectorSize)
        m_ovector = FixedVector<int>(offsetVectorSize);

    m_hasMetadata = true;
}

void RegExp::destroy(JSCell* cell)
{
    RegExp* thisObject = static_cast<RegExp*>(cell);
#if REGEXP_FUNC_TEST_DATA_GEN
    RegExpFunctionalTestCollector::get()->clearRegExp(this);
#endif
    thisObject->RegExp::~RegExp();
}

size_t RegExp::estimatedSize(JSCell* cell, VM& vm)
{
    RegExp* thisObject = static_cast<RegExp*>(cell);
    size_t regexDataSize = thisObject->m_regExpBytecode ? thisObject->m_regExpBytecode->estimatedSizeInBytes() : 0;
#if ENABLE(YARR_JIT)
    if (auto* jitCode = thisObject->m_regExpJITCode.get())
        regexDataSize += jitCode->size();
#endif
    regexDataSize += thisObject->m_ovector.byteSize();
    if (thisObject->m_firstCharacterBitmap.get())
        regexDataSize += sizeof(WTF::BitSet<256>);
    return Base::estimatedSize(cell, vm) + regexDataSize;
}

template<typename Visitor>
void RegExp::visitChildrenImpl(JSCell* cell, Visitor& visitor)
{
    auto* thisObject = uncheckedDowncast<RegExp>(cell);
    ASSERT_GC_OBJECT_INHERITS(thisObject, info());
    Base::visitChildren(thisObject, visitor);
    if (thisObject->m_rareData)
        visitor.append(thisObject->m_rareData->m_cachedGroupsStructureID);
}

DEFINE_VISIT_CHILDREN(RegExp);

Structure* RegExp::ensureGroupsStructure(VM& vm, JSGlobalObject* globalObject)
{
    ASSERT(hasNamedCaptures());
    if (Structure* cached = m_rareData->m_cachedGroupsStructureID.get()) {
        if (cached->realm() == globalObject)
            return cached;
    }

    Structure* baseStructure = globalObject->nullPrototypeObjectStructure();
    if (m_rareData->m_namedGroupToParenIndices.size() > baseStructure->inlineCapacity())
        return nullptr;

    Structure* structure = baseStructure;
    PropertyOffset offset = invalidOffset;
    PropertyOffset expectedOffset = 0;
    for (auto& name : m_rareData->m_captureGroupNames) {
        if (isEmpty(name))
            continue;
        structure = Structure::addPropertyTransition(vm, structure, Identifier::fromString(vm, name), 0, offset);
        // Callers store via putDirectOffset assuming sequential inline offsets.
        if (offset != expectedOffset || structure->isDictionary())
            return nullptr;
        expectedOffset++;
    }
    ASSERT(!structure->outOfLineCapacity());
    m_rareData->m_cachedGroupsStructureID.set(vm, this, structure);
    return structure;
}

RegExp* RegExp::createWithoutCaching(VM& vm, StringImpl* patternString, OptionSet<Yarr::Flags> flags)
{
    RegExp* regExp = new (NotNull, allocateCell<RegExp>(vm)) RegExp(vm, patternString, flags);
    regExp->finishCreation(vm);
    return regExp;
}

RegExp* RegExp::create(VM& vm, StringImpl* patternString, OptionSet<Yarr::Flags> flags)
{
    return vm.regExpCache()->lookupOrCreate(vm, patternString, flags);
}


static std::unique_ptr<Yarr::BytecodePattern> byteCodeCompilePattern(VM* vm, Yarr::YarrPattern& pattern, Yarr::ErrorCode& errorCode)
{
    return Yarr::byteCompile(pattern, &vm->m_regExpAllocator, errorCode, &vm->m_regExpAllocatorLock);
}

void RegExp::updateDirectMatchOnly8BitJITCode()
{
#if ENABLE(YARR_JIT)
    if (m_state == JITCode && !hasValidAtom() && m_regExpJITCode && m_regExpJITCode->has8BitCodeMatchOnly()) {
        m_directMatchOnly8BitJITCode = m_regExpJITCode->matchOnly8BitCode();
        return;
    }
#endif
    m_directMatchOnly8BitJITCode = nullptr;
}

void RegExp::byteCodeCompileIfNecessary(VM* vm)
{
    Locker locker { cellLock() };

    if (m_regExpBytecode)
        return;

    auto updateDirectCode = makeScopeExit([&] {
        updateDirectMatchOnly8BitJITCode();
    });

    Yarr::YarrPattern pattern(m_patternString, m_flags, m_constructionErrorCode);
    if (hasError(m_constructionErrorCode)) {
        m_state = ParseError;
        return;
    }
    updateMetadataFromPattern(pattern);

    m_regExpBytecode = byteCodeCompilePattern(vm, pattern, m_constructionErrorCode);
    if (!m_regExpBytecode) {
        m_state = ParseError;
        return;
    }
}

void RegExp::compile(VM* vm, Yarr::CharSize charSize, std::optional<StringView> sampleString)
{
    Locker locker { cellLock() };
    auto updateDirectCode = makeScopeExit([&] {
        updateDirectMatchOnly8BitJITCode();
    });
    
    Yarr::YarrPattern pattern(m_patternString, m_flags, m_constructionErrorCode);
    if (hasError(m_constructionErrorCode)) {
        m_state = ParseError;
        return;
    }
    updateMetadataFromPattern(pattern);

    if (!hasCode()) {
        ASSERT(m_state == NotCompiled);
        if (!m_isComingFromLiteral)
            vm->regExpCache()->addToStrongCache(this);
        m_state = ByteCode;
    }

#if ENABLE(YARR_JIT)
    if (!pattern.containsUnsignedLengthPattern() && Options::useRegExpJIT()) {
        auto& jitCode = ensureRegExpJITCode();
        Yarr::jitCompile(pattern, m_patternString, charSize, sampleString, vm, jitCode, Yarr::ExecutionMode::IncludeSubpatterns);
        if (!jitCode.failureReason()) {
            m_state = JITCode;
            m_minimumSize = pattern.m_body->m_minimumSize;
            return;
        }
    }
#else
    UNUSED_PARAM(charSize);
    UNUSED_PARAM(sampleString);
#endif

    dataLogLnIf(Options::dumpCompiledRegExpPatterns(), "Can't JIT this regular expression: \"/", m_patternString, "/\"");

    m_state = ByteCode;
    m_regExpBytecode = byteCodeCompilePattern(vm, pattern, m_constructionErrorCode);
    if (!m_regExpBytecode) {
        m_state = ParseError;
        return;
    }
    m_minimumSize = pattern.m_body->m_minimumSize;
}

const WTF::BitSet<256>* RegExp::firstCharacterBitmap(FirstCharacterFilterPosition position)
{
    ASSERT_UNUSED(position, position == FirstCharacterFilterPosition::AtStart ? !globalOrSticky() : sticky());
    const auto& result = m_firstCharacterBitmap.ensure([&] {
        auto bitmap = Yarr::computeFirstCharacterBitmap(m_patternString, m_flags);
        if (!bitmap || bitmap->isFull()) {
            WTF::BitSet<256> full;
            full.setAll();
            return makeUnique<WTF::BitSet<256>>(WTF::move(full));
        }
        return makeUnique<WTF::BitSet<256>>(*bitmap);
    });

    if (result.isFull())
        return nullptr;
    return &result;
}

int RegExp::match(JSGlobalObject* globalObject, StringView s, unsigned startOffset, std::span<int> ovector)
{
    return matchInline(globalObject, globalObject->vm(), s, startOffset, ovector);
}

bool RegExp::matchConcurrently(
    VM& vm, StringView s, unsigned startOffset, int& position, std::span<int> ovector)
{
    Locker locker { cellLock() };

    if (!hasCodeFor(s.is8Bit() ? Yarr::CharSize::Char8 : Yarr::CharSize::Char16))
        return false;

    position = matchInline<Yarr::MatchFrom::CompilerThread>(nullptr, vm, s, startOffset, ovector);
    if (position == static_cast<int>(Yarr::JSRegExpResult::JITCodeFailure))
        return false;
    if (m_state == ParseError)
        return false;
    return true;
}

void RegExp::compileMatchOnly(VM* vm, Yarr::CharSize charSize, std::optional<StringView> sampleString)
{
    Locker locker { cellLock() };
    auto updateDirectCode = makeScopeExit([&] {
        updateDirectMatchOnly8BitJITCode();
    });

    Yarr::YarrPattern pattern(m_patternString, m_flags, m_constructionErrorCode, Yarr::ExecutionMode::MatchOnly);
    if (hasError(m_constructionErrorCode)) {
        m_state = ParseError;
        return;
    }
    updateMetadataFromPattern(pattern);

    if (!hasCode()) {
        ASSERT(m_state == NotCompiled);
        if (!m_isComingFromLiteral)
            vm->regExpCache()->addToStrongCache(this);
        m_state = ByteCode;
    }

#if ENABLE(YARR_JIT)
    if (!pattern.containsUnsignedLengthPattern() && Options::useRegExpJIT()) {
        auto& jitCode = ensureRegExpJITCode();
        Yarr::jitCompile(pattern, m_patternString, charSize, sampleString, vm, jitCode, Yarr::ExecutionMode::MatchOnly);
        if (!jitCode.failureReason()) {
            m_state = JITCode;
            m_minimumSize = pattern.m_body->m_minimumSize;
            return;
        }
    }
#else
    UNUSED_PARAM(charSize);
    UNUSED_PARAM(sampleString);
#endif

    dataLogLnIf(Options::dumpCompiledRegExpPatterns(), "Can't JIT this regular expression: \"/", m_patternString, "/\"");

    m_state = ByteCode;
    // m_regExpBytecode is shared with capture-observing operations (exec/match) and the Yarr
    // interpreter has no StringList fast path, so compile it from a capture-complete pattern rather
    // than the match-only one above, whose capturing fixed-string alternations may have been
    // flattened (dropping their subpatterns) for the JIT.
    Yarr::YarrPattern bytecodePattern(m_patternString, m_flags, m_constructionErrorCode, Yarr::ExecutionMode::IncludeSubpatterns);
    if (hasError(m_constructionErrorCode)) {
        m_state = ParseError;
        return;
    }
    m_regExpBytecode = byteCodeCompilePattern(vm, bytecodePattern, m_constructionErrorCode);
    if (!m_regExpBytecode) {
        m_state = ParseError;
        return;
    }
    m_minimumSize = bytecodePattern.m_body->m_minimumSize;
}

MatchResult RegExp::match(JSGlobalObject* globalObject, StringView s, unsigned startOffset)
{
    return matchInline(globalObject, globalObject->vm(), s, startOffset);
}

bool RegExp::matchConcurrently(VM& vm, StringView s, unsigned startOffset, MatchResult& result)
{
    Locker locker { cellLock() };

    if (!hasMatchOnlyCodeFor(s.is8Bit() ? Yarr::CharSize::Char8 : Yarr::CharSize::Char16))
        return false;

    result = matchInline<Yarr::MatchFrom::CompilerThread>(nullptr, vm, s, startOffset);
    if (result.start == static_cast<size_t>(Yarr::JSRegExpResult::JITCodeFailure))
        return false;
    return true;
}

void RegExp::deleteCode()
{
    Locker locker { cellLock() };
    
    if (!hasCode())
        return;
    m_state = NotCompiled;
    m_minimumSize = 0;
#if ENABLE(YARR_JIT)
    if (m_regExpJITCode)
        m_regExpJITCode->clear(locker);
#endif
    m_regExpBytecode = nullptr;
    updateDirectMatchOnly8BitJITCode();
}

#if ENABLE(YARR_JIT)
Yarr::YarrCodeBlock& RegExp::ensureRegExpJITCode()
{
    if (!m_regExpJITCode) {
        auto result = makeUnique<Yarr::YarrCodeBlock>(this);
        WTF::storeStoreFence();
        m_regExpJITCode = WTF::move(result);
    }
    return *m_regExpJITCode.get();
}
#endif

#if ENABLE(YARR_JIT_DEBUG)
void RegExp::matchCompareWithInterpreter(StringView s, int startOffset, int* offsetVector, int jitResult)
{
    int offsetVectorSize = (m_numSubpatterns + 1) * 2;
    Vector<int> interpreterOvector(offsetVectorSize);
    int* interpreterOffsetVector = interpreterOvector.data();
    int interpreterResult = 0;
    int differences = 0;

    // Initialize interpreterOffsetVector with the return value (index 0) and the 
    // first subpattern start indices (even index values) set to -1.
    // No need to init the subpattern end indices.
    for (unsigned j = 0, i = 0; i < m_numSubpatterns + 1; j += 2, i++)
        interpreterOffsetVector[j] = -1;

    interpreterResult = Yarr::interpret(m_regExpBytecode.get(), s, startOffset, reinterpret_cast<unsigned*>(interpreterOffsetVector));

    if (jitResult != interpreterResult)
        differences++;

    for (unsigned j = 2, i = 0; i < m_numSubpatterns; j +=2, i++)
        if ((offsetVector[j] != interpreterOffsetVector[j])
            || ((offsetVector[j] >= 0) && (offsetVector[j+1] != interpreterOffsetVector[j+1])))
            differences++;

    if (differences) {
        dataLog("RegExp Discrepency for ", toSourceString(), "\n    string input ");
        unsigned segmentLen = s.length() - static_cast<unsigned>(startOffset);

        SAFE_DATALOGF((segmentLen < 150) ? "\"%s\"\n" : "\"%148s...\"\n", s.substring(startOffset));

        if (jitResult != interpreterResult) {
            dataLogF("    JIT result = %d, interpreted result = %d\n", jitResult, interpreterResult);
            differences--;
        } else {
            dataLogF("    Correct result = %d\n", jitResult);
        }

        if (differences) {
            for (unsigned j = 2, i = 0; i < m_numSubpatterns; j +=2, i++) {
                if (offsetVector[j] != interpreterOffsetVector[j])
                    dataLogF("    JIT offset[%d] = %d, interpreted offset[%d] = %d\n", j, offsetVector[j], j, interpreterOffsetVector[j]);
                if ((offsetVector[j] >= 0) && (offsetVector[j+1] != interpreterOffsetVector[j+1]))
                    dataLogF("    JIT offset[%d] = %d, interpreted offset[%d] = %d\n", j+1, offsetVector[j+1], j+1, interpreterOffsetVector[j+1]);
            }
        }
    }
}
#endif

#if ENABLE(REGEXP_TRACING)
void RegExp::printTraceHeader()
{
    dataLogF("\nRegExp Tracing\n");
    dataLogF("Regular Expression");
    for (unsigned i = 0; i < SameLineFormatedRegExpnWidth - 16; ++i)
        dataLogF(" ");
    dataLogF("    8 Bit       16 Bit     match()    Matches    Average\n");
    dataLogF(" <Match only / Match>");
    for (unsigned i = 0; i < RegExp::SameLineFormatedRegExpnWidth - 21; ++i)
        dataLogF(" ");
    dataLogF("    JIT Addr     JIT Addr     calls      found   String len\n");
    for (unsigned i = 0; i < RegExp::SameLineFormatedRegExpnWidth; ++i)
        dataLogF("-");

    dataLogF("+------------+------------+----------+----------+-----------\n");
}

void RegExp::printTraceData()
{
    UTF8CString formattedRegExp = ""_s;
    char rawPatternBuffer[SameLineFormatedRegExpnWidth + 1];
    RefPtr<StringImpl> rawPattern;

    auto patternCStr = makeUTF8CString(pattern()); // Hold a reference so it doesn't get destroyed.
    auto patternStr = patternCStr.legacyCStringPointer();
    auto patternLength = WTF::length(pattern());

    auto appendRawPatternBuffer = [&] (size_t& index) {
        if (!index)
            return;

        rawPatternBuffer[index] = '\0';

        rawPattern = makeString(rawPattern, rawPatternBuffer);

        index = 0;
    };

    // Escape literal TAB characters.
    size_t dstIdx = 0;
    for (size_t srcIdx = 0; srcIdx < patternLength; ++srcIdx) {
        auto c = patternStr[srcIdx];
        if (c == '\t') {
            rawPatternBuffer[dstIdx++] = '\\';
            if (dstIdx >= SameLineFormatedRegExpnWidth)
                appendRawPatternBuffer(dstIdx);
            c = 't';
        }

        rawPatternBuffer[dstIdx++] = c;
        if (dstIdx >= SameLineFormatedRegExpnWidth)
            appendRawPatternBuffer(dstIdx);
    }

    appendRawPatternBuffer(dstIdx);

    if (WTF::length(rawPattern) + Yarr::flagsString(flags()).span().size() + 2 <= SameLineFormatedRegExpnWidth)
        formattedRegExp = makeUTF8CString(makeString('/', rawPattern, '/', Yarr::flagsString(flags()).span()));
    else
        SAFE_DATALOGF("/%s/%s\n", rawPattern, Yarr::flagsString(flags()));

    constexpr int addrWidth = 12;
#if ENABLE(YARR_JIT)
    constexpr char hexDigits[] = "0123456789abcdef";
    constexpr char fallback[] = "fallback  ";
    constexpr char dashes[] = "----    ";

    RefPtr<StringImpl> jit8BitMatchOnlyAddr;
    RefPtr<StringImpl> jit16BitMatchOnlyAddr;
    RefPtr<StringImpl> jit8BitMatchAddr;
    RefPtr<StringImpl> jit16BitMatchAddr;

    auto formatAddress = [&] (void* addr) {
        constexpr int jitAddrSignificantWidth = addrWidth - 2;
        uintptr_t addrAsUint = reinterpret_cast<uintptr_t>(addr);

        RefPtr<StringImpl> formatResult;
        for (int digit = jitAddrSignificantWidth; digit; --digit) {
            auto nibble = (addrAsUint >> ((digit - 1) * 4)) & 0xf;
            if (!WTF::length(formatResult)) {
                if (!nibble && digit > 8)
                    continue;

                formatResult = makeString("0x");
            }
            formatResult = makeString(formatResult, hexDigits[nibble]);
        }

        return formatResult;
    };

    switch (m_state) {
    case ParseError:
    case NotCompiled:
        break;
    case ByteCode:
        jit8BitMatchOnlyAddr = makeString(fallback);
        jit16BitMatchOnlyAddr = makeString(dashes);
        jit8BitMatchAddr = makeString(fallback);
        jit16BitMatchAddr = makeString(dashes);
        break;
    case JITCode: {
        Yarr::YarrCodeBlock& codeBlock = *m_regExpJITCode.get();
        jit8BitMatchOnlyAddr = formatAddress(codeBlock.get8BitMatchOnlyAddr());
        jit16BitMatchOnlyAddr = formatAddress(codeBlock.get16BitMatchOnlyAddr());
        jit8BitMatchAddr = formatAddress(codeBlock.get8BitMatchAddr());
        jit16BitMatchAddr = formatAddress(codeBlock.get16BitMatchAddr());
        break;
    }
    }
#else
    constexpr char jitOff[] = "JIT Off";
    RefPtr<StringImpl> jit8BitMatchOnlyAddr = makeString(jitOff);
    RefPtr<StringImpl> jit16BitMatchOnlyAddr;
    RefPtr<StringImpl> jit8BitMatchAddr = makeString(jitOff);
    RefPtr<StringImpl> jit16BitMatchAddr;
#endif
    unsigned averageMatchOnlyStringLen = (unsigned)(m_rtMatchOnlyTotalSubjectStringLen / m_rtMatchOnlyCallCount);
    unsigned averageMatchStringLen = (unsigned)(m_rtMatchTotalSubjectStringLen / m_rtMatchCallCount);

    SAFE_DATALOGF("%-*.*s %*.*s %*.*s %10d %10d %10u\n", SameLineFormatedRegExpnWidth, SameLineFormatedRegExpnWidth, formattedRegExp, addrWidth, addrWidth, jit8BitMatchOnlyAddr, addrWidth, addrWidth, jit16BitMatchOnlyAddr, m_rtMatchOnlyCallCount, m_rtMatchOnlyFoundCount, averageMatchOnlyStringLen);
    for (unsigned i = 0; i < SameLineFormatedRegExpnWidth; ++i)
        dataLog(" ");
    SAFE_DATALOGF(" %*.*s %*.*s %10d %10d %10u\n", addrWidth, addrWidth, jit8BitMatchAddr, addrWidth, addrWidth, jit16BitMatchAddr, m_rtMatchCallCount, m_rtMatchFoundCount, averageMatchStringLen);
}
#endif

void RegExp::dumpToStream(const JSCell* cell, PrintStream& out)
{
    auto* regExp = uncheckedDowncast<RegExp>(cell);
    out.print(toUTF8CString("/", regExp->pattern(), "/", StringView { Yarr::flagsString(regExp->flags()).span() }));
}

template <typename CharacterType>
static inline void appendLineTerminatorEscape(StringBuilder&, CharacterType);

template <>
inline void appendLineTerminatorEscape<Latin1Character>(StringBuilder& builder, Latin1Character lineTerminator)
{
    if (lineTerminator == '\n')
        builder.append('n');
    else
        builder.append('r');
}

template <>
inline void appendLineTerminatorEscape<char16_t>(StringBuilder& builder, char16_t lineTerminator)
{
    if (lineTerminator == '\n')
        builder.append('n');
    else if (lineTerminator == '\r')
        builder.append('r');
    else if (lineTerminator == 0x2028)
        builder.append("u2028"_s);
    else
        builder.append("u2029"_s);
}

template <typename CharacterType>
static inline RefPtr<StringImpl> escapePattern(StringImpl* pattern, std::span<const CharacterType> characters)
{
    bool previousCharacterWasBackslash = false;
    bool inBrackets = false;
    bool shouldEscape = false;

    // 15.10.6.4 specifies that RegExp.prototype.toString must return '/' + source + '/',
    // and also states that the result must be a valid RegularExpressionLiteral. '//' is
    // not a valid RegularExpressionLiteral (since it is a single line comment), and hence
    // source cannot ever validly be "". If the source is empty, return a different Pattern
    // that would match the same thing.
    if (characters.empty())
        return "(?:)"_s;

    // early return for strings that don't contain a forwards slash and LineTerminator
    for (auto ch : characters) {
        if (!previousCharacterWasBackslash) {
            if (inBrackets) {
                if (ch == ']')
                    inBrackets = false;
            } else {
                if (ch == '/') {
                    shouldEscape = true;
                    break;
                }
                if (ch == '[')
                    inBrackets = true;
            }
        }

        if (isLineTerminator<CharacterType>(ch)) {
            shouldEscape = true;
            break;
        }

        if (previousCharacterWasBackslash)
            previousCharacterWasBackslash = false;
        else
            previousCharacterWasBackslash = ch == '\\';
    }

    if (!shouldEscape)
        return pattern;

    previousCharacterWasBackslash = false;
    inBrackets = false;
    StringBuilder result;
    for (auto ch : characters) {
        if (!previousCharacterWasBackslash) {
            if (inBrackets) {
                if (ch == ']')
                    inBrackets = false;
            } else {
                if (ch == '/')
                    result.append('\\');
                else if (ch == '[')
                    inBrackets = true;
            }
        }

        // escape LineTerminator
        if (isLineTerminator<CharacterType>(ch)) {
            if (!previousCharacterWasBackslash)
                result.append('\\');

            appendLineTerminatorEscape<CharacterType>(result, ch);
        } else
            result.append(ch);

        if (previousCharacterWasBackslash)
            previousCharacterWasBackslash = false;
        else
            previousCharacterWasBackslash = ch == '\\';
    }

    return result.releaseStringImpl();
}

RefPtr<StringImpl> RegExp::escapedPattern() const
{
    if (m_sourceIsKnownToBePattern)
        return m_patternString;
    RefPtr<StringImpl> source = is8Bit(m_patternString) ? escapePattern(m_patternString.get(), span8(m_patternString)) : escapePattern(m_patternString.get(), span16(m_patternString));
    if (source.get() == m_patternString.get())
        m_sourceIsKnownToBePattern = true;
    return source;
}

RefPtr<StringImpl> RegExp::toSourceString() const
{
    return makeString('/', escapedPattern(), '/', Yarr::flagsString(flags()).span()).releaseImpl();
}

} // namespace JSC
