/*
 * Copyright (C) 2015-2021 Apple Inc. All rights reserved.
 * Copyright (C) 2026 Igalia S.L. All rights reserved.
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

#include <JavaScriptCore/Identifier.h>
#include <JavaScriptCore/ParserModes.h>
#include <JavaScriptCore/ScriptFetchParameters.h>
#include <wtf/OrderedHashMap.h>
#include <wtf/OrderedHashSet.h>
#include <wtf/RefCounted.h>
#include <wtf/TZoneMalloc.h>
#include <wtf/Vector.h>

namespace JSC {

class UnlinkedModuleRecord : public RefCounted<UnlinkedModuleRecord> {
    WTF_MAKE_TZONE_ALLOCATED(UnlinkedModuleRecord);
public:
    // https://tc39.github.io/ecma262/#sec-source-text-module-records
    struct ExportEntry {
        enum class Type {
            Local,
            Indirect,
            Namespace,
        };

        NODELETE static ExportEntry createLocal(const Identifier& exportName, const Identifier& localName);
        NODELETE static ExportEntry createIndirect(const Identifier& exportName, const Identifier& importName, const Identifier& moduleName, ScriptFetchParameters::Type moduleRequestType);
        NODELETE static ExportEntry createNamespace(const Identifier& exportName, const Identifier& moduleName, ScriptFetchParameters::Type moduleRequestType);

        Type type;
        ScriptFetchParameters::Type moduleRequestType { ScriptFetchParameters::Type::JavaScript };
        Identifier exportName;
        Identifier moduleName;
        Identifier importName;
        Identifier localName;
    };

    enum class ModulePhase : uint8_t { Evaluation, Defer };

    enum class ImportEntryType { Single, Namespace };
    struct ImportEntry {
        ImportEntryType type;
        ModulePhase phase { ModulePhase::Evaluation };
        ScriptFetchParameters::Type moduleRequestType { ScriptFetchParameters::Type::JavaScript };
        Identifier moduleRequest;
        Identifier importName;
        Identifier localName;
    };

    using StarExportEntry = std::pair<RefPtr<UniquedStringImpl>, ScriptFetchParameters::Type>;

    struct StarExportEntryHash {
        static unsigned hash(const StarExportEntry& entry)
        {
            unsigned identifierHash = entry.first ? entry.first->existingSymbolAwareHash() : 0;
            unsigned enumHash(entry.second);
            return WTF::pairIntHash(identifierHash, enumHash);
        }

        static bool equal(const StarExportEntry& a, const StarExportEntry& b)
        {
            return a == b;
        }

        static constexpr bool safeToCompareToEmptyOrDeleted = false;
    };
    using StarExportEntries = OrderedHashSet<StarExportEntry, StarExportEntryHash>;

    using ImportEntries = OrderedHashMap<RefPtr<UniquedStringImpl>, ImportEntry, IdentifierRepHash, HashTraits<RefPtr<UniquedStringImpl>>>;
    using ExportEntries = OrderedHashMap<RefPtr<UniquedStringImpl>, ExportEntry, IdentifierRepHash, HashTraits<RefPtr<UniquedStringImpl>>>;

    // https://tc39.es/ecma262/#sec-modulerequest-record
    struct ModuleRequest {
        Identifier m_specifier;
        RefPtr<ScriptFetchParameters> m_attributes;
        ModulePhase m_phase { ModulePhase::Evaluation };

        ScriptFetchParameters::Type type(ScriptFetchParameters::Type fallback = ScriptFetchParameters::Type::JavaScript) const;
        bool operator==(const ModuleRequest&) const;
    };

    static Ref<UnlinkedModuleRecord> create(CodeFeatures features = NoFeatures) { return adoptRef(*new UnlinkedModuleRecord(features)); }

    CodeFeatures features() const { return m_features; }
    bool hasTLA() const { return m_hasTLA; }
    void setHasTLA(bool hasTLA) { m_hasTLA = hasTLA; }

    const Vector<ModuleRequest>& requestedModules() const LIFETIME_BOUND { return m_requestedModules; }
    const ImportEntries& importEntries() const LIFETIME_BOUND { return m_importEntries; }
    const ExportEntries& exportEntries() const LIFETIME_BOUND { return m_exportEntries; }
    const StarExportEntries& starExportEntries() const LIFETIME_BOUND { return m_starExportEntries; }

    void appendRequestedModule(const Identifier&, RefPtr<ScriptFetchParameters>&&, ModulePhase = ModulePhase::Evaluation);
    void addImportEntry(const ImportEntry&);
    void addExportEntry(const ExportEntry&);
    void addStarExportEntry(const Identifier& moduleName, ScriptFetchParameters::Type);

    std::optional<ImportEntry> tryGetImportEntry(UniquedStringImpl* localName) const;
    std::optional<ExportEntry> tryGetExportEntry(UniquedStringImpl* exportName) const;

    void dump() const;

private:
    explicit UnlinkedModuleRecord(CodeFeatures features)
        : m_features(features)
    {
    }

    const CodeFeatures m_features;
    bool m_hasTLA { false };

    // Save the occurrence order since the module loader loads and runs the modules in this order.
    // http://www.ecma-international.org/ecma-262/6.0/#sec-moduleevaluation
    const Vector<ModuleRequest> m_requestedModules;

    // Map localName -> ImportEntry.
    const ImportEntries m_importEntries;

    // Map exportName -> ExportEntry.
    const ExportEntries m_exportEntries;

    // Save the occurrence order since resolveExport requires it.
    const StarExportEntries m_starExportEntries;
};

} // namespace JSC
