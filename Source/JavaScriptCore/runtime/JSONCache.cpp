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
#include "JSONCache.h"

#include "JSArray.h"
#include "JSONCacheInlines.h"
#include "JSObjectInlines.h"
#include <wtf/StdLibExtras.h>

namespace JSC {

std::span<const Latin1Character> JSONCache::recordableName(Structure* from, Structure* to, PropertyOffset offset)
{
    ASSERT_UNUSED(from, !from->isDictionary());
    ASSERT(to->transitionKind() == TransitionKind::PropertyAddition);
    ASSERT(!to->transitionPropertyAttributes());
    ASSERT(to->previousID() == from);
    ASSERT_UNUSED(offset, to->transitionOffset() == offset);
    SUPPRESS_UNCOUNTED_LOCAL UniquedStringImpl* name = to->transitionPropertyName();
    if (!name->is8Bit() || name->length() > maxNameLength)
        return { };
    // Matching the raw source text is only equivalent to lexing the key when the key needs no escaping.
    auto characters = name->span8();
    if (hasUnsafeStringCharacter(characters))
        return { };
    return characters;
}

const JSONCache::StringEntry* JSONCache::addLongString(VM& vm, std::span<const Latin1Character> source, size_t searchedLength, LongStringIndex index, StructureID keepAlive)
{
    ASSERT(maxAtomizeStringLength < searchedLength && searchedLength <= longStringSearchLength);
    EnsureStillAliveScope keepAliveScope(keepAlive ? keepAlive.decode() : nullptr);
    size_t length = searchedLength;
    if (length == longStringSearchLength) {
        auto characters = source.subspan(1, std::min<size_t>(source.size() - 1, maxLongStringLength + 1));
        auto vectorMatch = [](simde_uint8x16_t input) ALWAYS_INLINE_LAMBDA {
            return SIMD::findFirstNonZeroIndex(SIMD::equal(input, SIMD::splat<uint8_t>('"')));
        };
        auto scalarMatch = [](Latin1Character character) ALWAYS_INLINE_LAMBDA {
            return character == '"';
        };
        auto rest = characters.subspan(longStringSearchLength);
        length = longStringSearchLength + (SIMD::find(rest, vectorMatch, scalarMatch) - rest.data());
        if (length == characters.size())
            return nullptr;
    }
    auto characters = source.subspan(1, length);
    if (hasUnsafeStringCharacter(characters))
        return nullptr;

    uint64_t key = StringEntry::makeKey(length + 2, index.hashBits);
    std::span<StringEntry, longStringWays> entries { std::span { m_longStrings }.subspan(index.set, longStringWays) };
    JSString* string = nullptr;
    if (length >= longStringSearchLength) {
        auto secondaryIndex = secondaryLongStringIndex(characters.data(), length);
        auto& secondary = m_secondaryLongStrings[secondaryIndex.set];
        uint64_t secondaryKey = StringEntry::makeKey(length + 2, secondaryIndex.hashBits);
        if (secondary.key() == secondaryKey && longStringMatches(secondary.string(), characters))
            string = secondary.string();
        else {
            string = jsNontrivialString(vm, String(characters).releaseImpl());
            m_secondaryLongStrings[secondaryIndex.set] = { string, secondaryKey };
        }
    } else
        string = jsNontrivialString(vm, String(characters).releaseImpl());
    insertLongString(entries, string, key);
    addString(source, length + 2, string);
    return &entries[0];
}

template<unsigned size>
template<unsigned ways>
void JSONCache::NameTable<size>::insert(unsigned set, Structure* from, Structure* to, PropertyOffset offset, const NameText& text, unsigned textLength)
{
    for (unsigned way = ways - 1; way; --way) {
        m_entries[set + way] = m_entries[set + way - 1];
        m_texts[set + way] = m_texts[set + way - 1];
    }
    auto& entry = m_entries[set];
    entry.from.setWithoutWriteBarrier(from);
    entry.to.setWithoutWriteBarrier(to);
    entry.offset = offset;
    entry.textLength = textLength;
    entry.objectTemplateMisses = 0;
    entry.toNameIndex = nameIndex(StructureID::encode(to));
    m_texts[set] = text;
}

unsigned JSONCache::makeText(NameText& text, std::span<const Latin1Character> name)
{
    text.fill(0);
    text[0] = '"';
    WTF::copyElements(std::span { text }.subspan(1, name.size()), name);
    text[name.size() + 1] = '"';
    text[name.size() + 2] = ':';
    return name.size() + 3;
}

uint32_t JSONCache::textPrefix(std::span<const Latin1Character> name)
{
    std::array<Latin1Character, sizeof(uint32_t) + 2> bytes { };
    auto head = name.first(std::min<size_t>(name.size(), sizeof(uint32_t) - 1));
    bytes[0] = '"';
    WTF::copyElements(std::span { bytes }.subspan(1, head.size()), head);
    bytes[head.size() + 1] = '"';
    bytes[head.size() + 2] = ':';
    return WTF::unalignedLoad<uint32_t>(bytes.data());
}

void JSONCache::addPrefixedName(Structure* from, Structure* to, PropertyOffset offset)
{
    SUPPRESS_UNCOUNTED_LOCAL UniquedStringImpl* transitionName = to->transitionPropertyName();
    if (!transitionName->is8Bit() || transitionName->length() > maxNameLength)
        return;
    uint32_t prefix = textPrefix(transitionName->span8());
    StructureID toID = StructureID::encode(to);
    unsigned set = prefixedNameIndex(StructureID::encode(from), prefix);
    for (unsigned way = 0; way < prefixedNameWays; ++way) {
        if (m_prefixedNames.m_entries[set + way].to.value() == toID)
            return;
    }
    auto name = recordableName(from, to, offset);
    if (name.empty())
        return;
    NameText text;
    unsigned textLength = makeText(text, name);
    ASSERT(WTF::unalignedLoad<uint32_t>(text.data()) == prefix);
    m_prefixedNames.insert<prefixedNameWays>(set, from, to, offset, text, textLength);
}

static bool hasInlineValuesOnly(JSObject* object)
{
    Structure* structure = object->structure();
    ASSERT(structure->inlineCapacity() == JSONCache::maxObjectTemplateProperties);
    return object->type() == FinalObjectType && !structure->outOfLineCapacity() && !structure->isDictionary() && !object->butterfly();
}

bool JSONCache::addObjectTemplate(std::span<const Latin1Character> source, unsigned textLength, JSObject* object, StructureID emptyObjectStructureID)
{
    static_assert(maxObjectTemplateProperties == JSFinalObject::defaultInlineCapacity);
    ASSERT(source.size() >= objectTemplateLookAhead && textLength <= source.size());
    ASSERT(textLength <= maxObjectTemplateTextLength);
    if (!hasInlineValuesOnly(object))
        return false;
    std::array<ObjectTemplateValue, maxObjectTemplateObjectValues> objectValues { };
    unsigned objectValueCount = 0;
    for (unsigned offset = 0; offset < maxObjectTemplateProperties; ++offset) {
        JSValue value = object->getDirect(offset);
        // A non-int32 number is probably a timestamp or some other kind of measurement that makes the object unique.
        if (value && value.isDouble())
            return false;
        if (!value || !value.isObject())
            continue;
        if (objectValueCount == maxObjectTemplateObjectValues)
            return false;
        ObjectTemplateValue& objectValue = objectValues[objectValueCount++];
        objectValue.offset = offset;
        JSObject* valueObject = asObject(value);
        if (isJSArray(valueObject)) {
            // If any array value in the object is nonempty, the object is not eligible for templating.
            if (asArray(valueObject)->length() || valueObject->structure()->maxOffset() != invalidOffset)
                return false;
            // Otherwise, we can skip the remaining check (because JSON provides no means to attach named properties to array literals),
            // setting the structure ID (we want it to remain empty to indicate an empty array) and recording the (missing) properties.
            continue;
        }
        if (!hasInlineValuesOnly(valueObject))
            return false;
        objectValue.structure.setWithoutWriteBarrier(valueObject->structure());
        for (unsigned valueOffset = 0; valueOffset < maxObjectTemplateProperties; ++valueOffset) {
            JSValue innerValue = valueObject->getDirect(valueOffset);
            if (innerValue && (innerValue.isObject() || innerValue.isDouble()))
                return false;
            objectValue.values[valueOffset].setWithoutWriteBarrier(innerValue);
        }
    }

    uint64_t hash = objectTemplateHash(source);
    unsigned set = objectTemplateIndex(hash);
#if ASSERT_ENABLED
    if (m_objectTemplates) {
        for (ObjectTemplate& way : std::span { m_objectTemplates->m_entries }.subspan(set, objectTemplateWays))
            ASSERT(!objectTemplateMatches(way, hash, emptyObjectStructureID, source));
    }
#endif
    // The template replaces an empty entry of its set if there is one, or the one used least recently.
    ObjectTemplate* entry = nullptr;
    if (m_objectTemplates) {
        uint16_t clock = m_objectTemplates->m_clock;
        for (ObjectTemplate& way : std::span { m_objectTemplates->m_entries }.subspan(set, objectTemplateWays)) {
            if (!way.textLength) {
                entry = &way;
                break;
            }
            if (!entry || static_cast<uint16_t>(clock - way.lastUse) > static_cast<uint16_t>(clock - entry->lastUse))
                entry = &way;
        }
    }

    // A template that would replace another is recorded only the second time the same text is offered, so that objects
    // that do not repeat, such as ones with an ID, neither pay for recording nor replace a template that is used.
    // The tag tells apart objects that share their first objectTemplateLookAhead characters by their length and the
    // rest of their text, all of which is hashed because an ID can be anywhere in it.
    if (entry && entry->textLength) {
        uint64_t candidateKey = hash ^ (textLength * 0x9E3779B97F4A7C15ULL);
        // The last characters hashed overlap the ones before them rather than going past the text.
        for (unsigned offset = objectTemplateLookAhead; offset < textLength; offset += objectTemplateLookAhead) {
            candidateKey = (candidateKey ^ objectTemplateHash(source.subspan(std::min(offset, textLength - objectTemplateLookAhead)))) * 0xC2B2AE3D27D4EB4FULL;
            candidateKey ^= candidateKey >> 29;
        }
        static_assert(hasOneBitSet(objectTemplateCandidateSize));
        uint16_t& candidate = m_objectTemplateCandidates[candidateKey >> (64 - WTF::fastLog2(objectTemplateCandidateSize))];
        // The tag comes from the middle because the low bits of a product depend only on the low bits of its factors.
        uint16_t tag = static_cast<uint16_t>((candidateKey >> 32) | 1);
        if (candidate != tag) {
            candidate = tag;
            return false;
        }
    } else if (!m_objectTemplates) {
        m_objectTemplates = makeUnique<ObjectTemplates>();
        entry = &m_objectTemplates->m_entries[set];
    }

    m_objectTemplates->m_recorded.set(static_cast<size_t>(entry - m_objectTemplates->m_entries.data()));
    entry->hash = hash;
    entry->emptyObjectStructureID = emptyObjectStructureID;
    entry->structure.setWithoutWriteBarrier(object->structure());
    entry->textLength = textLength;
    entry->objectValueCount = objectValueCount;
    entry->lastUse = ++m_objectTemplates->m_clock;
    for (unsigned offset = 0; offset < maxObjectTemplateProperties; ++offset) {
        JSValue value = object->getDirect(offset);
        entry->values[offset].setWithoutWriteBarrier(value && value.isObject() ? JSValue() : value);
    }
    entry->objectValues = objectValues;
    WTF::copyElements(std::span { entry->text }.first(textLength), source.first(textLength));
    return true;
}

void JSONCache::addName(Structure* from, Structure* to, PropertyOffset offset)
{
    StructureID fromID = StructureID::encode(from);
    unsigned set = nameIndex(fromID);
    if (m_names.m_entries[set].from.value() == fromID)
        return;
    auto name = recordableName(from, to, offset);
    if (name.empty())
        return;
    NameText text;
    unsigned textLength = makeText(text, name);
    m_names.insert<1>(set, from, to, offset, text, textLength);
}

} // namespace JSC
