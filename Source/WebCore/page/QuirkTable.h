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

#pragma once

#include <WebCore/QuirkMatchPattern.h>
#include <WebCore/Quirks.h>
#include <WebCore/QuirksData.h>
#include <optional>
#include <wtf/Vector.h>
#include <wtf/text/WTFString.h>

namespace WebCore {

struct Quirk {
    Vector<QuirkMatchPattern> matches;
    Vector<QuirkMatchPattern> embeddedMatches;
    Vector<QuirkMatchPattern> excludeMatches;
    RefPtr<StringImpl> queryContains;
    RefPtr<StringImpl> fragmentContains;
    std::optional<URLEnvironment> environment;

    Vector<QuirkBehavior> behaviors;

    WEBCORE_EXPORT bool appliesTo(const URLMatchContext& topContext, const URLMatchContext& documentContext, IsTopDocument) const;
    void apply(QuirksData&) const;

    friend bool operator==(const Quirk& a, const Quirk& b)
    {
        return a.matches == b.matches
            && a.embeddedMatches == b.embeddedMatches
            && a.excludeMatches == b.excludeMatches
            && contentEquals(a.queryContains, b.queryContains)
            && contentEquals(a.fragmentContains, b.fragmentContains)
            && a.environment == b.environment
            && a.behaviors == b.behaviors;
    }
};

// The contents of QuirkTable.json, parsed at runtime; what quirkTable() and setQuirkTable() hold.
struct QuirkTable {
    Vector<Quirk> quirks;
};

enum class QuirkTableParseErrorKind : uint8_t {
    InvalidDocument,
    InvalidConstant,
    InvalidConstantName,
    UnknownConstant,
    NamespaceReference,
    InvalidRow,
    InvalidBehavior,
    UnknownField,
    MissingField,
    DisallowedField,
    MissingMatches,
    InvalidString,
    InvalidStringArray,
    InvalidMatchPattern,
    InvalidEnvironment,
    InvalidAvailableExpression,
    InvalidOSVersion,
    InvalidBehaviors,
    UnknownBehavior,
    DuplicateBehavior,
    InvalidBugs,
    DuplicateBug,
    InvalidStyleDeclarations,
};

struct QuirkTableParseError {
    struct Location {
        std::optional<size_t> row;
        RefPtr<StringImpl> rowPattern;
        std::optional<size_t> behavior;
        std::optional<QuirkBehaviorID> behaviorID;
    };

    Location location;
    QuirkTableParseErrorKind kind;
    RefPtr<StringImpl> field;
    RefPtr<StringImpl> value;

    WEBCORE_EXPORT RefPtr<StringImpl> description() const;
};

struct QuirkTableParseResult {
    QuirkTable table;
    Vector<QuirkTableParseError> errors;
};

WEBCORE_EXPORT QuirkTableParseResult parseQuirkTable(StringView json);

WEBCORE_EXPORT RefPtr<StringImpl> loadQuirkTableJSON();

WEBCORE_EXPORT const QuirkTable& quirkTable();

WEBCORE_EXPORT void setQuirkTable(QuirkTable&&);

struct QuirkTableOverride {
    WEBCORE_EXPORT static void install(QuirkTable&&);
    WEBCORE_EXPORT static void restore();
};

} // namespace WebCore
