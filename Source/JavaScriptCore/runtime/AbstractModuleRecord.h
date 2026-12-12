/*
 * Copyright (C) 2015-2021 Apple Inc. All rights reserved.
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

#include <JavaScriptCore/Identifier.h>
#include <JavaScriptCore/JSGenerator.h>
#include <JavaScriptCore/JSInternalFieldObjectImpl.h>
#include <JavaScriptCore/ModuleMap.h>
#include <JavaScriptCore/ModulePhase.h>
#include <JavaScriptCore/ScriptFetchParameters.h>
#include <JavaScriptCore/ScriptFetcher.h>
#include <ranges>
#include <wtf/OrderedHashMap.h>
#include <wtf/OrderedHashSet.h>
#include <wtf/RefPtr.h>

namespace JSC {

class CyclicModuleRecord;
class JSModuleEnvironment;
class JSModuleNamespaceObject;
class JSMap;
class JSPromise;

enum class SourceProviderSourceType : uint8_t;

// Based on the Source Text Module Record
// http://www.ecma-international.org/ecma-262/6.0/#sec-source-text-module-records
class AbstractModuleRecord : public JSInternalFieldObjectImpl<2> {
    friend class LLIntOffsetsExtractor;
public:
    using Base = JSInternalFieldObjectImpl<2>;

    static constexpr DestructionMode needsDestruction = NeedsDestruction;

    template<typename CellType, SubspaceAccess>
    static void subspaceFor(VM&)
    {
        RELEASE_ASSERT_NOT_REACHED();
    }

    enum class Argument : int32_t {
        ThisValue = static_cast<int32_t>(JSGenerator::Argument::ThisValue),
        Generator = static_cast<int32_t>(JSGenerator::Argument::Generator),
        State = static_cast<int32_t>(JSGenerator::Argument::State),
        Value = static_cast<int32_t>(JSGenerator::Argument::Value),
        ResumeMode = static_cast<int32_t>(JSGenerator::Argument::ResumeMode),
        Frame,
        NumberOfArguments = Frame,
    };

    using State = JSGenerator::State;
    using ResumeMode = JSGenerator::ResumeMode;

    enum class Field : uint32_t {
        State,
        Frame,
    };

    static_assert(numberOfInternalFields == 2);
    static std::array<JSValue, numberOfInternalFields> initialValues()
    {
        return { {
            jsNumber(static_cast<int32_t>(State::Init)),
            jsUndefined(),
        } };
    }

    // https://tc39.github.io/ecma262/#sec-source-text-module-records
    struct ExportEntry {
        enum class Type {
            Local,
            Indirect,
            Namespace,
            Source,
        };

        NODELETE static ExportEntry createLocal(const Identifier& exportName, const Identifier& localName);
        NODELETE static ExportEntry createIndirect(const Identifier& exportName, const Identifier& importName, const Identifier& moduleName, ScriptFetchParameters::Type moduleRequestType);
        NODELETE static ExportEntry createNamespace(const Identifier& exportName, const Identifier& moduleName, ScriptFetchParameters::Type moduleRequestType);
        NODELETE static ExportEntry createSource(const Identifier& exportName, const Identifier& moduleName, ScriptFetchParameters::Type moduleRequestType);

        Type type;
        ScriptFetchParameters::Type moduleRequestType { ScriptFetchParameters::Type::JavaScript };
        Identifier exportName;
        Identifier moduleName;
        Identifier importName;
        Identifier localName;
    };

    enum class ImportEntryType { Single, Namespace, Source };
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

    struct ModuleRequest {
        Identifier m_specifier;
        RefPtr<ScriptFetchParameters> m_attributes;
        ModulePhase m_phase { ModulePhase::Evaluation };

        ScriptFetchParameters::Type type(ScriptFetchParameters::Type fallback = ScriptFetchParameters::Type::JavaScript) const;
        bool operator==(const ModuleRequest&) const;
    };

    struct LoadedModuleRequest : ModuleRequest {
        LoadedModuleRequest() = default;
        LoadedModuleRequest(VM&, ModuleRequest, AbstractModuleRecord* loadedModule, JSCell* owner);
        WriteBarrier<AbstractModuleRecord> m_module;
    };

    DECLARE_EXPORT_INFO;

    void appendRequestedModule(const Identifier&, RefPtr<ScriptFetchParameters>&&, ModulePhase = ModulePhase::Evaluation);
    void addStarExportEntry(const Identifier&, ScriptFetchParameters::Type);
    void addImportEntry(const ImportEntry&);
    void addExportEntry(const ExportEntry&);

    std::optional<ImportEntry> tryGetImportEntry(UniquedStringImpl* localName);
    std::optional<ExportEntry> tryGetExportEntry(UniquedStringImpl* exportName);

    class AsyncEvaluationOrder {
    public:
        AsyncEvaluationOrder() = default;
        AsyncEvaluationOrder(int64_t order);

        bool isDone() const { return m_order == Done; }
        bool isUnset() const { return m_order == Unset; }
        bool hasOrder() const { return m_order >= 0; }
        void setDone() { m_order = Done; }

        int64_t order() const;
        AsyncEvaluationOrder& order(int64_t);

        static AsyncEvaluationOrder done() { return { Done }; }

    private:
        static constexpr int64_t Unset = -2;
        static constexpr int64_t Done = -1;
        int64_t m_order { Unset };
    };

    const Identifier& moduleKey() const LIFETIME_BOUND { return m_moduleKey; }
    ScriptFetchParameters::Type moduleType() const;
    const Vector<ModuleRequest>& requestedModules() const LIFETIME_BOUND { return m_requestedModules; }
    auto requestedModulesToLink() const LIFETIME_BOUND { return m_requestedModules | std::views::filter([](const ModuleRequest& request) { return request.m_phase != ModulePhase::Source; }); }
    ModuleMap<LoadedModuleRequest>& loadedModules() LIFETIME_BOUND { return m_loadedModules; }
    const ModuleMap<LoadedModuleRequest>& loadedModules() const LIFETIME_BOUND { return m_loadedModules; }
    const ExportEntries& exportEntries() const LIFETIME_BOUND { return m_exportEntries; }
    const ImportEntries& importEntries() const LIFETIME_BOUND { return m_importEntries; }
    const StarExportEntries& starExportEntries() const LIFETIME_BOUND { return m_starExportEntries; }
    const Vector<WriteBarrier<AbstractModuleRecord>>& asyncParentModules() const LIFETIME_BOUND { return m_asyncParentModules; }
    CyclicModuleRecord* cycleRoot() const { return m_cycleRoot.get(); }
    AsyncEvaluationOrder asyncEvaluationOrder() const { return m_asyncEvaluationOrder; }
    std::optional<int> pendingAsyncDependencies() const { return m_pendingAsyncDependencies; }
    bool hasTLA() const { return m_hasTLA; }

    JSPromise* topLevelCapability() const { return m_topLevelCapability.get(); }
    void setCycleRoot(VM&, CyclicModuleRecord*);
    void setAsyncEvaluationOrder(AsyncEvaluationOrder newOrder) { m_asyncEvaluationOrder = newOrder; }
    void setPendingAsyncDependencies(std::optional<int> newDependencies) { m_pendingAsyncDependencies = newDependencies; }

    void appendAsyncParentModule(VM&, AbstractModuleRecord*);
    void setTopLevelCapability(VM&, JSPromise*);
    void setHasTLA(bool);

    void dump();

    struct Resolution {
        enum class Type { Resolved, NotFound, Ambiguous, Error };

        NODELETE static Resolution notFound();
        NODELETE static Resolution error();
        NODELETE static Resolution ambiguous();

        bool isSameBinding(const Resolution& other) const { return moduleRecord == other.moduleRecord && localName == other.localName; }

        Type type;
        AbstractModuleRecord* moduleRecord;
        Identifier localName;
    };

    Resolution resolveExport(JSGlobalObject*, const Identifier& exportName);
    Resolution resolveImport(JSGlobalObject*, const Identifier& localName);

    AbstractModuleRecord* hostResolveImportedModule(JSGlobalObject*, const Identifier& moduleName, ScriptFetchParameters::Type moduleRequestType);

    JSModuleNamespaceObject* getModuleNamespace(JSGlobalObject*, ModulePhase = ModulePhase::Evaluation);

    // Returns nullptr if the module does not have a source representation.
    JSObject* moduleSource();

    // A module that is imported only at the source phase is not linked, so it does not have a module environment.
    // This creates the place where the binding "*source*" of a Resolution lives. It is called when a module that has
    // a source phase import of this module is linked, which comes before any read of a re-export of that import.
    void materializeSourceEnvironment(JSGlobalObject*);

    JSModuleEnvironment* environmentForBinding(const Identifier& localName);

    void gatherAsynchronousTransitiveDependencies(OrderedHashSet<AbstractModuleRecord*>& result, HashSet<AbstractModuleRecord*>& seen);
    bool readyForSyncExecution();
    void evaluateSync(JSGlobalObject*);

    JSPromise* asyncCapability() const;
    void asyncCapability(VM&, JSPromise*);
    
    JSModuleEnvironment* moduleEnvironment()
    {
        ASSERT(m_moduleEnvironment);
        return m_moduleEnvironment.get();
    }

    JSModuleEnvironment* moduleEnvironmentMayBeNull()
    {
        return m_moduleEnvironment.get();
    }

    void link(JSGlobalObject*, RefPtr<ScriptFetcher> = nullptr);
    JS_EXPORT_PRIVATE JSValue evaluate(JSGlobalObject*, JSValue sentValue, JSValue resumeMode);
    WriteBarrier<Unknown>& internalField(Field field) LIFETIME_BOUND { return Base::internalField(static_cast<uint32_t>(field)); }
    WriteBarrier<Unknown> internalField(Field field) const { return Base::internalField(static_cast<uint32_t>(field)); }

    void evaluateModuleSync(JSGlobalObject*);
    unsigned innerModuleEvaluation(JSGlobalObject*, Vector<AbstractModuleRecord*, 8>& stack, unsigned index);
    unsigned innerModuleLinking(JSGlobalObject*, Vector<CyclicModuleRecord*, 8>& stack, unsigned index, RefPtr<ScriptFetcher>);

    DECLARE_VISIT_CHILDREN;

    JSPromise* evaluate(JSGlobalObject*);

protected:
    AbstractModuleRecord(VM&, Structure*, Identifier, SourceProviderSourceType);
    void finishCreation(JSGlobalObject*, VM&);

    void setModuleEnvironment(JSGlobalObject*, JSModuleEnvironment*);

private:
    struct ResolveQuery;
    static Resolution resolveExportImpl(JSGlobalObject*, const ResolveQuery&);
    NODELETE std::optional<Resolution> tryGetCachedResolution(UniquedStringImpl* exportName);
    void cacheResolution(UniquedStringImpl* exportName, const Resolution&);

    // The loader resolves the given module name to the module key. The module key is the unique value to represent this module.
    Identifier m_moduleKey;

    // Map localName -> ImportEntry.
    ImportEntries m_importEntries;

    // Map exportName -> ExportEntry.
    ExportEntries m_exportEntries;

    // Save the occurrence order since resolveExport requires it.
    StarExportEntries m_starExportEntries;

    // Save the occurrence order since the module loader loads and runs the modules in this order.
    // http://www.ecma-international.org/ecma-262/6.0/#sec-moduleevaluation
    Vector<ModuleRequest> m_requestedModules;

    WriteBarrier<JSModuleNamespaceObject> m_moduleNamespaceObject;
    WriteBarrier<JSModuleNamespaceObject> m_deferredNamespaceObject;

    WriteBarrier<JSPromise> m_asyncCapability;

    // We assume that all the AbstractModuleRecord are retained by JSModuleLoader's registry.
    // So here, we don't visit each object for GC. The resolution cache map caches the once
    // looked up correctly resolved resolution, since (1) we rarely looked up the non-resolved one,
    // and (2) if we cache all the attempts the size of the map becomes infinitely large.
    typedef HashMap<RefPtr<UniquedStringImpl>, Resolution, IdentifierRepHash, HashTraits<RefPtr<UniquedStringImpl>>> Resolutions;
    Resolutions m_resolutionCache;

protected:
    WriteBarrier<JSModuleEnvironment> m_moduleEnvironment;
    WriteBarrier<JSModuleEnvironment> m_sourceEnvironment;

    ModuleMap<LoadedModuleRequest> m_loadedModules;

    Vector<WriteBarrier<AbstractModuleRecord>> m_asyncParentModules;

    WriteBarrier<CyclicModuleRecord> m_cycleRoot;

    AsyncEvaluationOrder m_asyncEvaluationOrder { };

    WriteBarrier<JSPromise> m_topLevelCapability;

    std::optional<int> m_pendingAsyncDependencies;

    bool m_hasTLA { false };
    SourceProviderSourceType m_sourceType;
};

} // namespace JSC
