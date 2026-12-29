/*
 *  Copyright (C) 1999-2000 Harri Porten (porten@kde.org)
 *  Copyright (C) 2008-2024 Apple Inc. All rights reserved.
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

#include <JavaScriptCore/ErrorType.h>
#include <JavaScriptCore/JSObject.h>
#include <JavaScriptCore/RuntimeType.h>
#include <JavaScriptCore/StackFrame.h>

namespace JSC {

class CallLinkInfo;

class ErrorInstance : public JSNonFinalObject {
public:
    using Base = JSNonFinalObject;

    static constexpr unsigned StructureFlags = Base::StructureFlags | OverridesGetOwnPropertySlot | OverridesGetOwnSpecialPropertyNames | OverridesPut | GetOwnPropertySlotIsImpureForPropertyAbsence;
    static constexpr DestructionMode needsDestruction = NeedsDestruction;

    static void destroy(JSCell* cell)
    {
        static_cast<ErrorInstance*>(cell)->ErrorInstance::~ErrorInstance();
    }

    template<typename CellType, SubspaceAccess mode>
    static GCClient::IsoSubspace* subspaceFor(VM& vm)
    {
        return vm.errorInstanceSpace<mode>();
    }

    enum class SourceTextWhereErrorOccurred { FoundExactSource, FoundApproximateSource };
    typedef RefPtr<StringImpl> (*SourceAppender) (StringImpl* originalMessage, StringView sourceText, RuntimeType, SourceTextWhereErrorOccurred);

    DECLARE_EXPORT_INFO;

    DECLARE_VISIT_CHILDREN_WITH_MODIFIER(JS_EXPORT_PRIVATE);
    JS_EXPORT_PRIVATE static size_t estimatedSize(JSCell*, VM&);

    inline static Structure* createStructure(VM&, JSGlobalObject*, JSValue);

    static ErrorInstance* create(VM&, Structure*, StringImpl* message, JSValue cause, SourceAppender = nullptr, RuntimeType = TypeNothing, ErrorType = ErrorType::Error, bool useCurrentFrame = true, JSCell* subclassCaller = nullptr);
    static ErrorInstance* create(VM&, Structure*, ASCIILiteral message, JSValue cause, SourceAppender = nullptr, RuntimeType = TypeNothing, ErrorType = ErrorType::Error, bool useCurrentFrame = true, JSCell* subclassCaller = nullptr);
    static ErrorInstance* create(VM&, Structure*, StringImpl* message, JSValue cause, ErrorType, JSCell* owner, CallLinkInfo*);

    JS_EXPORT_PRIVATE static ErrorInstance* create(JSGlobalObject*, RefPtr<StringImpl>&& message, ErrorType, LineColumn, RefPtr<StringImpl>&& sourceURL, RefPtr<StringImpl>&& stackString, RefPtr<StringImpl>&& cause = { });
    static ErrorInstance* create(JSGlobalObject*, Structure*, JSValue message, JSValue options, SourceAppender = nullptr, RuntimeType = TypeNothing, ErrorType = ErrorType::Error, bool useCurrentFrame = true, JSCell* subclassCaller = nullptr);

    bool hasSourceAppender() const { return !!m_sourceAppender; }
    SourceAppender sourceAppender() const { return m_sourceAppender; }
    void setSourceAppender(SourceAppender appender) { m_sourceAppender = appender; }
    void clearSourceAppender() { m_sourceAppender = nullptr; }
    void setRuntimeTypeForCause(RuntimeType type) { m_runtimeTypeForCause = type; }
    RuntimeType runtimeTypeForCause() const { return m_runtimeTypeForCause; }
    void clearRuntimeTypeForCause() { m_runtimeTypeForCause = TypeNothing; }

    ErrorType errorType() const { return m_errorType; }
    void setStackOverflowError()
    {
#if ENABLE(WEBASSEMBLY)
        m_catchableFromWasm = false;
#endif
        m_stackOverflowError = true;
    }
    bool isStackOverflowError() const { return m_stackOverflowError; }
    void setOutOfMemoryError()
    {
#if ENABLE(WEBASSEMBLY)
        m_catchableFromWasm = false;
#endif
        m_outOfMemoryError = true;
    }
    bool isOutOfMemoryError() const { return m_outOfMemoryError; }

    void setNativeGetterTypeError() { m_nativeGetterTypeError = true; }
    bool isNativeGetterTypeError() const { return m_nativeGetterTypeError; }

    void setParseError() { m_parseError = true; }
    bool isParseError() const { return m_parseError; }

#if ENABLE(WEBASSEMBLY)
    void setCatchableFromWasm(bool flag) { m_catchableFromWasm = flag; }
    bool isCatchableFromWasm() const { return m_catchableFromWasm; }
#endif

    JS_EXPORT_PRIVATE RefPtr<StringImpl> sanitizedToString(JSGlobalObject*);
    JS_EXPORT_PRIVATE RefPtr<StringImpl> sanitizedMessageString(JSGlobalObject*);
    JS_EXPORT_PRIVATE RefPtr<StringImpl> sanitizedNameString(JSGlobalObject*);
    
    JS_EXPORT_PRIVATE RefPtr<StringImpl> tryGetMessageForDebugging();

    Vector<StackFrame>* stackTrace() LIFETIME_BOUND { return m_stackTrace.get(); }

    bool materializeErrorInfoIfNeeded(VM&);
    bool materializeErrorInfoIfNeeded(VM&, PropertyName);

    // Replaces the stack trace captured by finishCreationForEmbedderError() with information that
    // came from somewhere else, such as a structured clone of an embedder error. The properties are
    // still materialized lazily, exactly as they are for a captured stack trace.
    JS_EXPORT_PRIVATE void setErrorInfoForEmbedderError(LineColumn, RefPtr<StringImpl>&& sourceURL, RefPtr<StringImpl>&& stackString);

    void setStackPropertyProvidedByCapturedStackTrace()
    {
        if (!m_errorInfoMaterialized)
            m_stackPropertyProvidedByCapturedStackTrace = true;
    }

    bool trySaveCapturedStackTraceForLazyMaterialization(VM&, Vector<StackFrame>&);

    JS_EXPORT_PRIVATE void reconcileWeakReferencesAtGCEnd(VM&, CollectionScope);

protected:
    JS_EXPORT_PRIVATE explicit ErrorInstance(VM&, Structure*, ErrorType);

    void finishCreation(VM&, StringImpl* message, JSValue cause, SourceAppender = nullptr, RuntimeType = TypeNothing, bool useCurrentFrame = true, JSCell* subclassCaller = nullptr);
    void finishCreation(VM&, StringImpl* message, JSValue cause, JSCell* owner, CallLinkInfo*);
    void finishCreation(VM&, RefPtr<StringImpl>&& message, LineColumn, RefPtr<StringImpl>&& sourceURL, RefPtr<StringImpl>&& stackString, RefPtr<StringImpl>&& cause);

    // For subclasses (e.g. embedder error wrappers like WebCore's DOMException) that should be
    // ErrorInstances but must not gain own "message" / "cause" properties; they expose those by
    // other means. A stack trace is still captured, so "stack" (and "line" / "column" /
    // "sourceURL") materialize lazily just like they do for a plain Error.
    JS_EXPORT_PRIVATE void finishCreationForEmbedderError(VM&);

    JS_EXPORT_PRIVATE static bool getOwnPropertySlot(JSObject*, JSGlobalObject*, PropertyName, PropertySlot&);
    JS_EXPORT_PRIVATE static void getOwnSpecialPropertyNames(JSObject*, JSGlobalObject*, PropertyNameArrayBuilder&, DontEnumPropertiesMode);
    JS_EXPORT_PRIVATE static bool defineOwnProperty(JSObject*, JSGlobalObject*, PropertyName, const PropertyDescriptor&, bool shouldThrow);
    JS_EXPORT_PRIVATE static bool put(JSCell*, JSGlobalObject*, PropertyName, JSValue, PutPropertySlot&);
    JS_EXPORT_PRIVATE static bool deleteProperty(JSCell*, JSGlobalObject*, PropertyName, DeletePropertySlot&);

    void computeErrorInfo(VM&);
    bool materializeCapturedStackPropertyIfSaved(VM&);

    SourceAppender m_sourceAppender { nullptr };
    // Frames captured by the constructor
    std::unique_ptr<Vector<StackFrame>> m_stackTrace;
    // Frames captured by Error.captureStackTrace()
    std::unique_ptr<Vector<StackFrame>> m_capturedStackTrace;

    LineColumn m_lineColumn;
    RefPtr<StringImpl> m_sourceURL;
    RefPtr<StringImpl> m_stackString;
    RuntimeType m_runtimeTypeForCause { TypeNothing };
    ErrorType m_errorType { ErrorType::Error };
    bool m_stackOverflowError : 1;
    bool m_outOfMemoryError : 1;
    bool m_errorInfoMaterialized : 1;
    bool m_hasErrorInfo : 1;
    bool m_stackPropertyProvidedByCapturedStackTrace : 1;
    bool m_nativeGetterTypeError : 1;
    bool m_parseError : 1;
#if ENABLE(WEBASSEMBLY)
    bool m_catchableFromWasm : 1;
#endif
};

RefPtr<StringImpl> appendSourceToErrorMessage(CodeBlock*, BytecodeIndex, StringImpl*, RuntimeType, ErrorInstance::SourceAppender);

} // namespace JSC
