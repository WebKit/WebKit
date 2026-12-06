/*
 *  Copyright (C) 2012 Igalia S.L.
 *  Copyright (C) 2012 Samsung Electronics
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
 */

#include "config.h"
#include "TextCheckerEnchant.h"

#if ENABLE(SPELLCHECK)

#include <unicode/ubrk.h>
#include <wtf/Language.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/text/CString.h>
#include <wtf/text/TextBreakIterator.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

WTF_MAKE_TZONE_ALLOCATED_IMPL(TextCheckerEnchant);

TextCheckerEnchant& TextCheckerEnchant::singleton()
{
    static NeverDestroyed<TextCheckerEnchant> textChecker;
    return textChecker;
}

void TextCheckerEnchant::EnchantDictDeleter::operator()(EnchantDict* dictionary) const
{
    enchant_broker_free_dict(TextCheckerEnchant::singleton().m_broker, dictionary);
}

TextCheckerEnchant::TextCheckerEnchant()
    : m_broker(enchant_broker_init())
{
}

void TextCheckerEnchant::ignoreWord(StringImpl* word)
{
    auto utf8Word = makeUTF8CString(word);
    auto characters = byteCast<char>(utf8Word.span());
    for (auto& dictionary : m_enchantDictionaries)
        enchant_dict_add_to_session(dictionary.get(), characters.data(), characters.size());
}

void TextCheckerEnchant::learnWord(StringImpl* word)
{
    auto utf8Word = makeUTF8CString(word);
    auto characters = byteCast<char>(utf8Word.span());
    for (auto& dictionary : m_enchantDictionaries)
        enchant_dict_add(dictionary.get(), characters.data(), characters.size());
}

void TextCheckerEnchant::checkSpellingOfWord(StringImpl* word, int start, int end, int& misspellingLocation, int& misspellingLength)
{
    auto string = makeUTF8CString(substring(word, start, end - start));
    auto characters = byteCast<char>(string.span());

    for (auto& dictionary : m_enchantDictionaries) {
        if (!enchant_dict_check(dictionary.get(), characters.data(), characters.size())) {
            // Stop checking, this word is ok in at least one dict.
            misspellingLocation = -1;
            misspellingLength = 0;
            return;
        }
    }

    misspellingLocation = start;
    misspellingLength = end - start;
}

void TextCheckerEnchant::checkSpellingOfString(StringImpl* string, int& misspellingLocation, int& misspellingLength)
{
    // Assume that the words in the string are spelled correctly.
    misspellingLocation = -1;
    misspellingLength = 0;

    if (!hasDictionary())
        return;

    UBreakIterator* iter = wordBreakIterator(string);
    if (!iter)
        return;

    int start = ubrk_first(iter);
    for (int end = ubrk_next(iter); end != UBRK_DONE; end = ubrk_next(iter)) {
        if (isWordTextBreak(iter)) {
            checkSpellingOfWord(string, start, end, misspellingLocation, misspellingLength);
            // Stop checking the next words If the current word is misspelled, to do not overwrite its misspelled location and length.
            if (misspellingLength)
                return;
        }
        start = end;
    }
}

Vector<RefPtr<StringImpl>> TextCheckerEnchant::getGuessesForWord(StringImpl* word)
{
    if (!hasDictionary())
        return { };

    static const size_t maximumNumberOfSuggestions = 10;

    Vector<RefPtr<StringImpl>> guesses;
    auto utf8Word = makeUTF8CString(word);
    auto characters = byteCast<char>(utf8Word.span());
    for (auto& dictionary : m_enchantDictionaries) {
        size_t numberOfSuggestions;

        char** suggestions = enchant_dict_suggest(dictionary.get(), characters.data(), characters.size(), &numberOfSuggestions);
        if (numberOfSuggestions <= 0)
            continue;

        if (numberOfSuggestions > maximumNumberOfSuggestions)
            numberOfSuggestions = maximumNumberOfSuggestions;

        for (const auto suggestion : unsafeMakeSpan(suggestions, numberOfSuggestions))
            guesses.append(StringImpl::fromUTF8(suggestion));

        enchant_dict_free_string_list(dictionary.get(), suggestions);
    }

    return guesses;
}

void TextCheckerEnchant::updateSpellCheckingLanguages(const Vector<RefPtr<StringImpl>>& languages)
{
    Vector<UniqueEnchantDict> spellDictionaries;
    if (!languages.isEmpty()) {
        for (auto& language : languages) {
            auto currentLanguage = makeUTF8CString(language);
            if (enchant_broker_dict_exists(m_broker, currentLanguage.legacyCStringPointer())) {
                if (auto* dict = enchant_broker_request_dict(m_broker, currentLanguage.legacyCStringPointer()))
                    spellDictionaries.append(dict);
            }
        }
    } else {
        // Languages are not specified by user, try to get default language.
        auto language = makeUTF8CString(defaultLanguage());
        if (enchant_broker_dict_exists(m_broker, language.legacyCStringPointer())) {
            if (auto* dict = enchant_broker_request_dict(m_broker, language.legacyCStringPointer()))
                spellDictionaries.append(dict);
        } else {
            // No dictionaries selected, we get the first one from the list.
            // Per the enchant documentation (http://rrthomas.github.io/enchant/): All inputs and outputs are in UTF-8 encoding. Language tags use
            // the familiar ISO standards, and take the form of "xx_YY" (language_LOCALE), where the locale ("_YY") portion is optional, but encouraged.
            UTF8CString dictLanguage;
            enchant_broker_list_dicts(m_broker, [](const char* const languageTag, const char* const, const char* const, const char* const, void* data) {
                auto* dictLanguage = static_cast<UTF8CString*>(data);
                if (dictLanguage->isNull())
                    *dictLanguage = UTF8CString::unsafeFromUTF8(languageTag);
            }, &dictLanguage);
            if (!dictLanguage.isNull()) {
                if (auto* dict = enchant_broker_request_dict(m_broker, dictLanguage.legacyCStringPointer()))
                    spellDictionaries.append(dict);
            }
        }
    }
    m_enchantDictionaries = WTF::move(spellDictionaries);
}

Vector<RefPtr<StringImpl>> TextCheckerEnchant::loadedSpellCheckingLanguages() const
{
    if (!hasDictionary())
        return { };

    Vector<RefPtr<StringImpl>> languages;
    for (auto& dictionary : m_enchantDictionaries) {
        enchant_dict_describe(dictionary.get(), [](const char* const languageTag, const char* const, const char* const, const char* const, void* data) {
            auto* languages = static_cast<Vector<RefPtr<StringImpl>>*>(data);
            languages->append(StringImpl::fromUTF8(languageTag));
        }, &languages);
    }
    return languages;
}

Vector<RefPtr<StringImpl>> TextCheckerEnchant::availableSpellCheckingLanguages() const
{
    Vector<RefPtr<StringImpl>> languages;
    enchant_broker_list_dicts(m_broker, [](const char* const languageTag, const char* const, const char* const, const char* const, void* data) {
        auto* languages = static_cast<Vector<RefPtr<StringImpl>>*>(data);
        languages->append(StringImpl::fromUTF8(languageTag));
    }, &languages);
    return languages;
}

} // namespace WebCore

#endif // ENABLE(SPELLCHECK)

