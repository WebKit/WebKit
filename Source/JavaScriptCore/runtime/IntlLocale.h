/*
 * Copyright (C) 2020 Sony Interactive Entertainment Inc.
 * Copyright (C) 2021-2023 Apple Inc. All rights reserved.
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

#include "JSObject.h"

namespace JSC {

class IntlLocale final : public JSNonFinalObject {
public:
    using Base = JSNonFinalObject;

    static constexpr DestructionMode needsDestruction = NeedsDestruction;

    static void destroy(JSCell* cell)
    {
        static_cast<IntlLocale*>(cell)->IntlLocale::~IntlLocale();
    }

    template<typename CellType, SubspaceAccess mode>
    static GCClient::IsoSubspace* subspaceFor(VM& vm)
    {
        return vm.intlLocaleSpace<mode>();
    }

    static IntlLocale* create(VM&, Structure*);
    static Structure* createStructure(VM&, JSGlobalObject*, JSValue);

    DECLARE_INFO;

    DECLARE_VISIT_CHILDREN;

    void initializeLocale(JSGlobalObject*, StringImpl& tag, JSValue optionsValue);
    void initializeLocale(JSGlobalObject*, JSValue tagValue, JSValue optionsValue);
    StringImpl* maximal() LIFETIME_BOUND;
    StringImpl* minimal() LIFETIME_BOUND;
    StringImpl* toString() LIFETIME_BOUND;
    StringImpl* baseName() LIFETIME_BOUND;
    StringImpl* language() LIFETIME_BOUND;
    StringImpl* script() LIFETIME_BOUND;
    StringImpl* region() LIFETIME_BOUND;
    StringImpl* variants() LIFETIME_BOUND;

    StringImpl* calendar() LIFETIME_BOUND;
    StringImpl* caseFirst() LIFETIME_BOUND;
    StringImpl* collation() LIFETIME_BOUND;
    StringImpl* firstDayOfWeek() LIFETIME_BOUND;
    StringImpl* hourCycle() LIFETIME_BOUND;
    StringImpl* numberingSystem() LIFETIME_BOUND;
    TriState numeric();

    JSArray* calendars(JSGlobalObject*);
    JSArray* collations(JSGlobalObject*);
    JSArray* hourCycles(JSGlobalObject*);
    JSArray* numberingSystems(JSGlobalObject*);
    JSValue timeZones(JSGlobalObject*);
    JSObject* textInfo(JSGlobalObject*);
    JSObject* weekInfo(JSGlobalObject*);

private:
    IntlLocale(VM&, Structure*);
    DECLARE_DEFAULT_FINISH_CREATION;

    RefPtr<StringImpl> keywordValue(ASCIILiteral, bool isBoolean = false) const;

    ASCIICString m_localeID;

    RefPtr<StringImpl> m_maximal;
    RefPtr<StringImpl> m_minimal;
    RefPtr<StringImpl> m_fullString;
    RefPtr<StringImpl> m_baseName;
    RefPtr<StringImpl> m_language;
    RefPtr<StringImpl> m_script;
    RefPtr<StringImpl> m_region;
    RefPtr<StringImpl> m_variants;
    RefPtr<StringImpl> m_nonUnicodeExtensions;
    // std::nullopt until computed; nullptr if the locale has no such keyword.
    std::optional<RefPtr<StringImpl>> m_calendar;
    std::optional<RefPtr<StringImpl>> m_caseFirst;
    std::optional<RefPtr<StringImpl>> m_collation;
    std::optional<RefPtr<StringImpl>> m_firstDayOfWeek;
    std::optional<RefPtr<StringImpl>> m_hourCycle;
    std::optional<RefPtr<StringImpl>> m_numberingSystem;
    TriState m_numeric { TriState::Indeterminate };
};

} // namespace JSC
