/*
 * Copyright (C) 2021-2026 Apple Inc. All rights reserved.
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

#pragma once

#include <JavaScriptCore/MarkedBlock.h>
#include <JavaScriptCore/PropertyOffset.h>
#include <JavaScriptCore/WriteBarrier.h>
#include <array>
#include <optional>
#include <span>
#include <wtf/BitSet.h>
#include <wtf/Noncopyable.h>
#include <wtf/SIMDHelpers.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/text/AtomStringImpl.h>
#include <wtf/text/Latin1Character.h>

namespace JSC {

class Structure;
class VM;

// The index of the first lane of a SIMD vector of characters that strict JSON must escape between quotes: '"', '\',
// or a control character.
template<typename UnsignedType, typename VectorType>
ALWAYS_INLINE auto findUnsafeJSONStringCharacter(VectorType input)
{
    auto quotes = SIMD::equal(input, SIMD::splat<UnsignedType>('"'));
    auto escapes = SIMD::equal(input, SIMD::splat<UnsignedType>('\\'));
    auto controls = SIMD::lessThan(input, SIMD::splat<UnsignedType>(' '));
    return SIMD::findFirstNonZeroIndex(SIMD::bitOr(quotes, escapes, controls));
}

// Caches for JSON.parse: atoms and JSStrings for short keys and values, a map from (Structure, property
// name) to the Structure's existing property addition transition, so that a key seen before skips the
// atom lookup and the transition table lookup, name tables that let such a key be matched directly
// against the source text, and object templates that let a repeated object be made without reading its keys.
//
// Transition, name, and object template entries are stored without write barriers and are not otherwise marked. While a
// parse is running, visitAggregate() marks every entry; otherwise they are cleared at the end of every GC, before
// anything is swept. Both decisions are made with the mutator stopped: the final marking fixpoint runs every
// constraint, and the collector goes from it to the end phase without resuming the mutator, so the two see
// the same m_isParsing. Every transition and name entry therefore refers to live cells. A GC clears an object template
// only by zeroing its hash and textLength, so the other fields of a cleared template can refer to freed cells, and
// every reader of a template checks one of the two first.
class JSONCache {
    WTF_MAKE_NONCOPYABLE(JSONCache);
    WTF_MAKE_TZONE_ALLOCATED(JSONCache);
public:
    static constexpr auto maxStringLengthForCache = 27;
    static constexpr unsigned primaryStringCapacity = 256;
    static constexpr unsigned secondaryStringCapacity = 64;
    static constexpr unsigned stringCapacity = primaryStringCapacity + secondaryStringCapacity;

    struct AtomStringSlot {
        char16_t m_buffer[maxStringLengthForCache] { };
        char16_t m_length { 0 };
        RefPtr<AtomStringImpl> m_impl;
    };
    static_assert(sizeof(AtomStringSlot) <= 64);

    static constexpr unsigned maxLongStringLength = 256;

    static constexpr unsigned primaryTransitionCapacity = 256;
    static constexpr unsigned secondaryTransitionCapacity = 64;

    struct TransitionEntry {
        WriteBarrierStructureID from;
        WriteBarrierStructureID to;
    };
    static_assert(sizeof(TransitionEntry) == 8);

    static constexpr unsigned nameEntrySize = 256;

    // A Structure's property addition transition, with the source text that names it: the quoted
    // key and the colon after it, as JSON.stringify writes them. The next object of the same shape can
    // then match its key with two vector comparisons against the source.
    struct NameEntry {
        WriteBarrierStructureID from;
        WriteBarrierStructureID to;
        PropertyOffset offset;
        uint8_t textLength;
        // How many objects in a row JSON.parse has read as this property's value, or as elements of its array value,
        // without making them from a template or recording them as one. triesObjectTemplate() uses it to decide
        // whether to try a template for the next such object.
        mutable uint8_t objectTemplateMisses;
        uint16_t toNameIndex;
    };
    static_assert(sizeof(NameEntry) == 16);
    static_assert(nameEntrySize <= std::numeric_limits<uint16_t>::max());

    static constexpr unsigned stringEntrySize = 128;
    static constexpr unsigned longStringEntrySize = 256;
    static constexpr unsigned secondaryLongStringEntrySize = 128;

    struct StringEntry {
        static constexpr unsigned pointerBits = 48;
        static_assert(OS_CONSTANT(EFFECTIVE_ADDRESS_WIDTH) <= pointerBits);
        static constexpr unsigned textLengthBits = 9;
        static constexpr uint64_t textLengthMask = ((1ULL << textLengthBits) - 1) << pointerBits;
        static constexpr uint64_t pointerMask = ((1ULL << pointerBits) - 1) & ~static_cast<uint64_t>(MarkedBlock::atomSize - 1);

        static constexpr uint64_t makeKey(unsigned textLength, uint64_t hashBits = 0) { return (static_cast<uint64_t>(textLength) << pointerBits) | hashBits; }

        StringEntry() = default;
        StringEntry(JSString* string, uint64_t key)
            : m_bits(static_cast<uint64_t>(std::bit_cast<uintptr_t>(string)) | key)
        {
            ASSERT(!(std::bit_cast<uintptr_t>(string) & ~pointerMask));
            ASSERT(!(key & pointerMask));
        }

        JSString* string() const { return std::bit_cast<JSString*>(static_cast<uintptr_t>(m_bits & pointerMask)); }
        uint64_t key() const { return m_bits & ~pointerMask; }
        // The length of the value's source text from its opening quote to its closing one. That text has no escapes.
        unsigned textLength() const { return (m_bits & textLengthMask) >> pointerBits; }

        uint64_t m_bits { 0 };
    };
    static_assert(sizeof(StringEntry) == 8);
    static_assert(maxLongStringLength + 2 < (1U << StringEntry::textLengthBits));

    class ParsingScope {
        WTF_MAKE_NONCOPYABLE(ParsingScope);
    public:
        explicit ParsingScope(JSONCache& cache)
            : m_cache(cache)
            , m_wasParsing(cache.m_isParsing)
        {
            cache.m_isParsing = true;
        }

        ~ParsingScope()
        {
            m_cache.m_isParsing = m_wasParsing;
        }

    private:
        JSONCache& m_cache;
        bool m_wasParsing;
    };

    JSONCache() = default;

    template<typename CharacterType>
    ALWAYS_INLINE Ref<AtomStringImpl> makeIdentifier(VM&, std::span<const CharacterType> characters);

    template<typename CharacterType>
    ALWAYS_INLINE AtomStringImpl* existingIdentifier(VM&, std::span<const CharacterType> characters);

    // isSourceText tells whether the string token is JSON text whose characters, between its quotes, are the
    // string's characters.
    template<typename CharacterType>
    ALWAYS_INLINE JSString* makeJSString(VM&, std::span<const CharacterType> characters, bool isSourceText);

    template<typename CharacterType> ALWAYS_INLINE Structure* getTransition(Structure* from, std::span<const CharacterType> name);
    template<typename CharacterType> ALWAYS_INLINE void addTransition(Structure* from, Structure* to, std::span<const CharacterType> name);

    static ALWAYS_INLINE unsigned nameIndex(StructureID);
    // Returns the entry whose text the source starts with, for a transition from the Structure whose
    // nameIndex() is index. The caller consumes entry->textLength characters of the source.
    template<typename CharacterType> ALWAYS_INLINE const NameEntry* findName(StructureID from, unsigned index, std::span<const CharacterType> source) const LIFETIME_BOUND;

    // addName() serves Structures with a single transition. addPrefixedName() serves the others: the first
    // four characters of the key's source text are part of its index, so that a Structure with several transitions
    // can have an entry for each of them.
    void addName(Structure* from, Structure* to, PropertyOffset);
    void addPrefixedName(Structure* from, Structure* to, PropertyOffset);

    // Returns the cached value whose source text the source starts with. A long value without escapes that is
    // not cached yet is created and cached, which can run a GC, so the Structure of keepAlive, which the caller
    // holds only as an ID, is kept alive until then. Returns null when the lexer has to read the value. The caller
    // consumes entry->textLength() characters of the source.
    ALWAYS_INLINE const StringEntry* findOrCreateString(VM&, std::span<const Latin1Character> source, StructureID keepAlive) LIFETIME_BOUND;
    // Records the first textLength characters of source, a string token without escapes, as the text of string.
    ALWAYS_INLINE void addString(std::span<const Latin1Character> source, unsigned textLength, JSString*);

    // JSON arrays often repeats an object exactly, such as a stack frame, so it's advantageous to to record an object with its text.
    // The same text later makes a new object with the same Structure and values. Values that are objects are made anew, so only empty
    // arrays and objects whose own values are not objects can be part of a template, up to a small cap.
    static constexpr unsigned maxObjectTemplateProperties = 6;
    static constexpr unsigned maxObjectTemplateTextLength = 256;
    static constexpr unsigned maxObjectTemplateObjectValues = 2;
    static constexpr unsigned objectTemplateLookAhead = 32;
    struct ObjectTemplateValue {
        // The value is an empty array if the structure ID here is null.
        WriteBarrierStructureID structure;
        unsigned offset;
        std::array<WriteBarrier<Unknown>, maxObjectTemplateProperties> values;
    };
    struct ObjectTemplate {
        // A hash of the first objectTemplateLookAhead characters after the "{". These characters can extend past the "}".
        uint64_t hash;
        // The Structure of an empty object of the global object that the template was made in. JSONCache is shared by
        // the global objects of a VM, and a template makes objects only for the one whose Structures it has.
        StructureID emptyObjectStructureID;
        WriteBarrierStructureID structure;
        // The length of the text after the object's opening "{", up to and including its closing "}".
        unsigned textLength;
        uint8_t objectValueCount;
        // The index of the template predicted for the array element following one made from this template.
        uint8_t successor;
        // When the template was last recorded or found. Corresponds to ObjectTemplates::m_clock.
        uint16_t lastUse;
        // Values that are objects are empty here and described by objectValues instead.
        std::array<WriteBarrier<Unknown>, maxObjectTemplateProperties> values;
        std::array<ObjectTemplateValue, maxObjectTemplateObjectValues> objectValues;
        std::array<Latin1Character, maxObjectTemplateTextLength> text;
    };
    // The source starts after a "{". Returns the template whose text it starts with, among those made for the global
    // object whose empty objects have emptyObjectStructureID.
    ALWAYS_INLINE const ObjectTemplate* findObjectTemplate(std::span<const Latin1Character> source, StructureID emptyObjectStructureID) LIFETIME_BOUND;
    // Tries to record the object as a template and returns whether it did. source starts just after the object's "{", and its
    // first textLength characters are the rest of the object's text, up to and including its closing "}". The object is not
    // recorded if its properties do not all fit in inline storage, if one of its values cannot be part of a template,
    // or if every entry of the set its text hashes to is in use and the same text has not been offered before.
    // The caller must already have looked the object up with findObjectTemplate() or findNextElementObjectTemplate()
    // and not found it, so that no set holds the same text twice.
    bool addObjectTemplate(std::span<const Latin1Character> source, unsigned textLength, JSObject*, StructureID emptyObjectStructureID);
    // Like findObjectTemplate, for the array element after one made from previous. It tries the successor of previous
    // first, so that elements that repeat in the same order are found without hashing the source.
    ALWAYS_INLINE const ObjectTemplate* findNextElementObjectTemplate(const ObjectTemplate* previous, std::span<const Latin1Character> source, StructureID emptyObjectStructureID) LIFETIME_BOUND;

    // Where objects do not repeat, such as ones with an ID, looking them up and offering them costs more than templates
    // save. So JSON.parse counts, for each place that it reads objects in (the values of a property, the elements of
    // an array value, or the objects at depth 0 of a frame), the objects read there since the last one that was made
    // from a template or recorded as one. Once the count reaches objectTemplateMissesBeforeBackOff, an object there is
    // neither looked up nor offered, except for one in every objectTemplateBackOffPeriod, so that a place where objects
    // start to repeat uses templates again.
    static constexpr uint8_t objectTemplateMissesBeforeBackOff = 8;
    static constexpr uint8_t objectTemplateBackOffPeriod = 32;
    static constexpr ALWAYS_INLINE bool shouldTryObjectTemplate(uint8_t misses)
    {
        static_assert(objectTemplateMissesBeforeBackOff + objectTemplateBackOffPeriod <= std::numeric_limits<uint8_t>::max());
        return misses < objectTemplateMissesBeforeBackOff || misses == objectTemplateMissesBeforeBackOff + objectTemplateBackOffPeriod - 1;
    }
    // The count after an object that was read rather than made from a template.
    // `recorded` indicates whether addObjectTemplate() recorded it.
    static constexpr ALWAYS_INLINE uint8_t objectTemplateMissesAfter(uint8_t misses, bool recorded)
    {
        if (recorded)
            return 0;
        if (misses >= objectTemplateMissesBeforeBackOff + objectTemplateBackOffPeriod - 1)
            return objectTemplateMissesBeforeBackOff;
        return static_cast<uint8_t>(misses + 1);
    }

    ALWAYS_INLINE void clearStrings()
    {
        m_atomStrings.fill({ });
        clearJSStrings();
    }

    ALWAYS_INLINE void clearJSStrings()
    {
        m_jsStrings.fill(nullptr);
        m_strings.m_entries.fill({ });
        m_longStrings.fill({ });
        m_secondaryLongStrings.fill({ });
    }

    template<typename Visitor> void visitAggregate(Visitor&);

    void reconcileTransitionsAtGCEnd()
    {
        if (m_isParsing)
            return;
        m_primaryTransitions.fill({ });
        m_secondaryTransitions.fill({ });
        m_names.m_entries.fill({ });
        m_prefixedNames.m_entries.fill({ });
        if (m_objectTemplates) {
            ObjectTemplates& templates = *m_objectTemplates;
            if (templates.m_recorded.isEmpty())
                m_objectTemplates = nullptr;
            else {
                templates.m_recorded.forEachSetBit([&](size_t index) {
                    templates.m_entries[index].hash = 0;
                    templates.m_entries[index].textLength = 0;
                });
                templates.m_recorded.clearAll();
            }
        }
    }

private:
    // A new entry replaces the one in its slot, or in the 2-way prefixed table demotes way 0 to way 1,
    // because consecutive objects usually have the same shape, so only recent entries matter. The string
    // table is 2-way for the same reason: it only needs to hold the values seen most recently.
    static constexpr unsigned prefixedNameEntrySize = 128;
    static constexpr unsigned prefixedNameWays = 2;
    static constexpr unsigned stringWays = 2;
    // Values too long to atomize are shared through a 4-way table. A value of longStringSearchLength characters
    // or more is indexed by its first longStringSearchLength only, so that a lookup before its token is lexed
    // searches no further for the closing quote: searching to the end costs more than the hits it adds.
    static constexpr unsigned maxAtomizeStringLength = 16;
    static constexpr unsigned longStringWays = 4;
    static constexpr unsigned longStringSearchLength = 64;

    static constexpr unsigned maxNameTextLength = 32;
    static constexpr unsigned maxNameLength = maxNameTextLength - 3;
    using NameText = std::array<Latin1Character, maxNameTextLength>;
    template<typename CharacterType> using NameSource = std::span<const CharacterType, maxNameTextLength>;

    // Slots [0, primaryStringCapacity) are the primary table and the rest the secondary one. A new string
    // takes its primary slot and demotes the previous occupant to that string's secondary slot, so that two
    // strings sharing a primary slot can both stay cached.
    static ALWAYS_INLINE uint64_t atomStringKey(char16_t firstCharacter, char16_t lastCharacter, unsigned length);
    static ALWAYS_INLINE unsigned primaryAtomStringIndex(uint64_t key);
    static ALWAYS_INLINE unsigned secondaryAtomStringIndex(uint64_t key);
    template<typename CharacterType> static ALWAYS_INLINE uint64_t atomStringKey(std::span<const CharacterType>);
    template<typename CharacterType> ALWAYS_INLINE bool atomStringMatches(unsigned index, std::span<const CharacterType>) const;
    // Returns stringCapacity if characters is not cached.
    template<typename CharacterType> unsigned findAtomString(uint64_t key, std::span<const CharacterType>) const;
    template<typename CharacterType> unsigned addAtomString(uint64_t key, std::span<const CharacterType>, Ref<AtomStringImpl>&&);
    // Only the primary probe is inlined into the parser. Inlining the secondary probe too slows down
    // JSON.parse of 8-bit text, where most strings that miss the primary slot are not cached at all.
    template<typename CharacterType> Ref<AtomStringImpl> makeIdentifierSlow(uint64_t key, std::span<const CharacterType>);
    template<typename CharacterType> AtomStringImpl* existingIdentifierSlow(uint64_t key, std::span<const CharacterType>);
    template<typename CharacterType> JSString* makeJSStringSlow(VM&, uint64_t key, std::span<const CharacterType>);

    template<typename CharacterType>
    JSString* makeLongJSString(VM&, std::span<const CharacterType> characters, bool isSourceText);

    static ALWAYS_INLINE uint64_t transitionKey(StructureID, unsigned length, Latin1Character first, Latin1Character last);
    template<typename CharacterType> static ALWAYS_INLINE uint64_t transitionKey(StructureID, std::span<const CharacterType> name);
    static ALWAYS_INLINE unsigned primaryTransitionIndex(uint64_t key);
    static ALWAYS_INLINE unsigned secondaryTransitionIndex(uint64_t key);
    template<typename CharacterType> static ALWAYS_INLINE Structure* transitionIfMatches(const TransitionEntry&, StructureID from, std::span<const CharacterType> name);
    static ALWAYS_INLINE unsigned prefixedNameIndex(StructureID, uint32_t prefix);
    static constexpr unsigned objectTemplateSize = 128;
    static constexpr unsigned objectTemplateWays = 4;
    static constexpr unsigned objectTemplateCandidateSize = 1024;
    static ALWAYS_INLINE uint64_t objectTemplateHash(std::span<const Latin1Character> source);
    static ALWAYS_INLINE unsigned objectTemplateIndex(uint64_t hash);
    static ALWAYS_INLINE bool objectTemplateMatches(const ObjectTemplate&, uint64_t hash, StructureID emptyObjectStructureID, std::span<const Latin1Character> source);
    static ALWAYS_INLINE bool objectTemplateTextMatches(const ObjectTemplate&, StructureID emptyObjectStructureID, std::span<const Latin1Character> source);
    struct ObjectTemplates {
        WTF_MAKE_STRUCT_TZONE_ALLOCATED(ObjectTemplates);
        std::array<ObjectTemplate, objectTemplateSize> m_entries { };
        // Each bit in this indicates whether the corresponding template entry currently holds something.
        WTF::BitSet<objectTemplateSize> m_recorded;
        uint16_t m_clock { 0 };
    };
    // Characters are folded to bytes before they are hashed, so that 16-bit text finds the names and long
    // strings recorded from the same 8-bit text.
    static ALWAYS_INLINE uint32_t sourcePrefix(std::span<const Latin1Character> source);
    static ALWAYS_INLINE uint32_t sourcePrefix(std::span<const char16_t> source);
    static ALWAYS_INLINE uint64_t stringPrefix(const Latin1Character*);
    static ALWAYS_INLINE uint64_t stringPrefix(const char16_t*);
    static ALWAYS_INLINE unsigned stringIndex(std::span<const Latin1Character> source);
    struct LongStringIndex {
        unsigned set;
        // Includes sourceTextKeyBit. Values that need escapes are recorded without it, so that only
        // makeLongJSString() finds them: their source text is not their characters between quotes.
        uint64_t hashBits;
    };
    static constexpr uint64_t sourceTextKeyBit = 1;
    // Length is the value's length, or longStringSearchLength for any longer value.
    template<typename CharacterType> static ALWAYS_INLINE LongStringIndex longStringIndex(const CharacterType* characters, size_t length);
    // The secondary table is direct-mapped and indexed by the whole value, so that values sharing their first
    // longStringSearchLength characters are still shared when more of them repeat than a set of the main table holds.
    template<typename CharacterType> static ALWAYS_INLINE LongStringIndex secondaryLongStringIndex(const CharacterType* characters, size_t length);
    template<typename CharacterType> static ALWAYS_INLINE uint64_t longStringHash(const CharacterType* characters, size_t length);
    template<typename CharacterType> static ALWAYS_INLINE bool longStringMatches(JSString*, std::span<const CharacterType> characters);
    template<unsigned setBits> static ALWAYS_INLINE uint64_t longStringHashBits(uint64_t hash);
    static ALWAYS_INLINE void insertLongString(std::span<StringEntry, longStringWays>, JSString*, uint64_t key);
    // Returns the length of the value that the source starts with, a string token, or longStringSearchLength if
    // its closing quote is not among the next longStringSearchLength characters.
    static ALWAYS_INLINE std::optional<size_t> boundedValueLength(std::span<const Latin1Character> source);
    static ALWAYS_INLINE bool longTextMatches(std::span<const Latin1Character> expected, std::span<const Latin1Character> source);
    ALWAYS_INLINE const StringEntry* findShortString(std::span<const Latin1Character> source) LIFETIME_BOUND;
    ALWAYS_INLINE const StringEntry* findLongString(VM&, std::span<const Latin1Character> source, StructureID keepAlive) LIFETIME_BOUND;
    // Records a value that findLongString() did not find, and returns its entry, unless the lexer has to read it.
    const StringEntry* addLongString(VM&, std::span<const Latin1Character> source, size_t searchedLength, LongStringIndex, StructureID keepAlive) LIFETIME_BOUND;
    // Whether JSON must escape any of these characters between quotes: '"', '\', or a control character.
    template<typename CharacterType> static ALWAYS_INLINE bool hasUnsafeStringCharacter(std::span<const CharacterType>);
    static std::span<const Latin1Character> recordableName(Structure* from, Structure* to, PropertyOffset);
    static unsigned makeText(NameText&, std::span<const Latin1Character> name);
    static uint32_t textPrefix(std::span<const Latin1Character> name);
    // The first maxNameTextLength characters of the source, as bytes.
    struct TextWindow {
        std::array<simde_uint8x16_t, 2> characters;
        // The high bytes of 16-bit characters, so that a character outside Latin-1 matches no text.
        std::array<simde_uint8x16_t, 2> nonLatin1;
    };
    template<typename CharacterType> static ALWAYS_INLINE TextWindow loadTextWindow(NameSource<CharacterType>);
    static ALWAYS_INLINE bool textMatches(const NameText&, unsigned length, const TextWindow&);
    template<typename CharacterType> static ALWAYS_INLINE bool textMatches(const NameText& text, unsigned length, NameSource<CharacterType> source) { return textMatches(text, length, loadTextWindow(source)); }

    // Texts are kept apart from the entries, which a parse reads for every key, so that the entries
    // occupy fewer cache lines. A text is only meaningful while its entry has a source Structure.
    template<unsigned size>
    struct NameTable {
        template<typename CharacterType> ALWAYS_INLINE const NameEntry* match(unsigned index, StructureID from, std::span<const CharacterType> source) const LIFETIME_BOUND;
        template<unsigned ways> void insert(unsigned set, Structure* from, Structure* to, PropertyOffset, const NameText&, unsigned textLength);

        std::array<NameEntry, size> m_entries { };
        std::array<NameText, size> m_texts { };
    };

    // Laid out like NameTable. A text is only meaningful while its entry has a string.
    struct StringTable {
        ALWAYS_INLINE const StringEntry* match(unsigned index, const TextWindow&) const LIFETIME_BOUND;
        ALWAYS_INLINE void insert(unsigned set, JSString*, std::span<const Latin1Character> source, unsigned textLength);

        std::array<StringEntry, stringEntrySize> m_entries { };
        std::array<NameText, stringEntrySize> m_texts { };
    };

    std::array<AtomStringSlot, stringCapacity> m_atomStrings { };
    std::array<JSString*, stringCapacity> m_jsStrings { };
    std::array<TransitionEntry, primaryTransitionCapacity> m_primaryTransitions { };
    std::array<TransitionEntry, secondaryTransitionCapacity> m_secondaryTransitions { };
    NameTable<nameEntrySize> m_names { };
    NameTable<prefixedNameEntrySize> m_prefixedNames { };
    StringTable m_strings { };
    std::array<StringEntry, longStringEntrySize> m_longStrings { };
    std::array<StringEntry, secondaryLongStringEntrySize> m_secondaryLongStrings { };
    std::unique_ptr<ObjectTemplates> m_objectTemplates;
    std::array<uint16_t, objectTemplateCandidateSize> m_objectTemplateCandidates { };
    bool m_isParsing { false };
};

} // namespace JSC
