/*
 * Copyright (C) 2012 Google Inc. All rights reserved.
 * Copyright (C) 2015-2025 Apple Inc. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *     * Redistributions of source code must retain the above copyright
 * notice, this list of conditions and the following disclaimer.
 *     * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following disclaimer
 * in the documentation and/or other materials provided with the
 * distribution.
 *     * Neither the name of Google Inc. nor the names of its
 * contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"
#include "InspectorIndexedDBAgent.h"

#include "DOMStringList.h"
#include "DocumentSecurityOrigin.h"
#include "DocumentView.h"
#include "Event.h"
#include "EventListener.h"
#include "EventNames.h"
#include "EventTarget.h"
#include "IDBBindingUtilities.h"
#include "IDBCursor.h"
#include "IDBCursorWithValue.h"
#include "IDBDatabase.h"
#include "IDBFactory.h"
#include "IDBIndex.h"
#include "IDBKey.h"
#include "IDBKeyPath.h"
#include "IDBKeyRange.h"
#include "IDBObjectStore.h"
#include "IDBOpenDBRequest.h"
#include "IDBRequest.h"
#include "IDBTransaction.h"
#include "InstrumentingAgents.h"
#include "JSDOMWindowCustom.h"
#include "LocalDOMWindow.h"
#include "LocalFrame.h"
#include "LocalFrameInlines.h"
#include "SecurityOrigin.h"
#include "Settings.h"
#include "WindowOrWorkerGlobalScopeIndexedDatabase.h"
#include <JavaScriptCore/HeapInlines.h>
#include <JavaScriptCore/InjectedScript.h>
#include <JavaScriptCore/InjectedScriptManager.h>
#include <JavaScriptCore/InspectorFrontendDispatchers.h>
#include <JavaScriptCore/InspectorFrontendRouter.h>
#include <wtf/Borrow.h>
#include <wtf/JSONValues.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/TZoneMallocInlines.h>
#include <wtf/Vector.h>
#include <wtf/text/MakeString.h>

namespace WebCore {

using namespace Inspector;

WTF_MAKE_TZONE_ALLOCATED_IMPL(InspectorIndexedDBAgent);

namespace {

class ExecutableWithDatabase : public RefCounted<ExecutableWithDatabase> {
public:
    ExecutableWithDatabase(ScriptExecutionContext* context)
        : m_context(context) { }
    virtual ~ExecutableWithDatabase() = default;
    void start(IDBFactory*, SecurityOrigin*, const String& databaseName);
    virtual void execute(IDBDatabase&) = 0;
    virtual BackendDispatcher::CallbackBase& requestCallback() = 0;
    NODELETE ScriptExecutionContext* context() const { return m_context.get(); }
private:
    WeakPtr<ScriptExecutionContext> m_context;
};

class OpenDatabaseCallback final : public EventListener {
public:
    NODELETE static Ref<OpenDatabaseCallback> create(ExecutableWithDatabase& executableWithDatabase)
    {
        return adoptRef(*new OpenDatabaseCallback(executableWithDatabase));
    }

    void handleEvent(ScriptExecutionContext&, Event& event) final
    {
        if (event.type() != eventNames().successEvent) {
            protect(m_executableWithDatabase->requestCallback())->sendFailure("Unexpected event type."_s);
            return;
        }

        Ref request = downcast<IDBOpenDBRequest>(*event.target());

        auto result = request->result();
        if (result.hasException()) {
            protect(m_executableWithDatabase->requestCallback())->sendFailure("Could not get result in callback."_s);
            return;
        }

        auto resultValue = result.releaseReturnValue();
        if (!std::holds_alternative<Ref<IDBDatabase>>(resultValue)) {
            protect(m_executableWithDatabase->requestCallback())->sendFailure("Unexpected result type."_s);
            return;
        }

        Ref databaseResult = std::get<Ref<IDBDatabase>>(resultValue);
        m_executableWithDatabase->execute(databaseResult);
        databaseResult->close();
    }

private:
    OpenDatabaseCallback(ExecutableWithDatabase& executableWithDatabase)
        : EventListener(EventListener::CPPEventListenerType)
        , m_executableWithDatabase(executableWithDatabase) { }
    const Ref<ExecutableWithDatabase> m_executableWithDatabase;
};

void ExecutableWithDatabase::start(IDBFactory* idbFactory, SecurityOrigin*, const String& databaseName)
{
    if (!context()) {
        protect(requestCallback())->sendFailure("Could not open database."_s);
        return;
    }

    auto result = idbFactory->open(*protect(context()), databaseName, std::nullopt);
    if (result.hasException()) {
        protect(requestCallback())->sendFailure("Could not open database."_s);
        return;
    }

    protect(result.returnValue())->addEventListener(eventNames().successEvent, OpenDatabaseCallback::create(*this));
}


static Ref<Inspector::Protocol::IndexedDB::KeyPath> keyPathFromIDBKeyPath(const std::optional<IDBKeyPath>& idbKeyPath)
{
    if (!idbKeyPath)
        return Inspector::Protocol::IndexedDB::KeyPath::create().setType(Inspector::Protocol::IndexedDB::KeyPath::Type::Null).release();

    auto visitor = WTF::makeVisitor([](const String& string) {
        auto keyPath = Inspector::Protocol::IndexedDB::KeyPath::create().setType(Inspector::Protocol::IndexedDB::KeyPath::Type::String).release();
        keyPath->setString(string.impl());
        return keyPath;
    }, [](const Vector<String>& vector) {
        auto array = JSON::ArrayOf<RefPtr<StringImpl>>::create();
        for (auto& string : borrow(vector))
            array->addItem(string.impl());
        auto keyPath = Inspector::Protocol::IndexedDB::KeyPath::create().setType(Inspector::Protocol::IndexedDB::KeyPath::Type::Array).release();
        keyPath->setArray(WTF::move(array));
        return keyPath;
    });
    return WTF::visit(visitor, idbKeyPath.value());
}

static RefPtr<IDBTransaction> transactionForDatabase(IDBDatabase* idbDatabase, const String& objectStoreName, IDBTransactionMode mode = IDBTransactionMode::Readonly)
{
    auto result = idbDatabase->transaction(objectStoreName, mode);
    if (result.hasException())
        return nullptr;
    return result.releaseReturnValue();
}

static RefPtr<IDBObjectStore> objectStoreForTransaction(IDBTransaction* idbTransaction, const String& objectStoreName)
{
    auto result = idbTransaction->objectStore(objectStoreName);
    if (result.hasException())
        return nullptr;
    return result.releaseReturnValue();
}

static RefPtr<IDBIndex> indexForObjectStore(IDBObjectStore* idbObjectStore, const String& indexName)
{
    auto index = idbObjectStore->index(indexName);
    if (index.hasException())
        return nullptr;
    return index.releaseReturnValue();
}

class DatabaseLoader final : public ExecutableWithDatabase {
public:
    NODELETE static Ref<DatabaseLoader> create(ScriptExecutionContext* context, Ref<IndexedDBBackendDispatcherHandler::RequestDatabaseCallback>&& requestCallback)
    {
        return adoptRef(*new DatabaseLoader(context, WTF::move(requestCallback)));
    }

    ~DatabaseLoader() override = default;

    void execute(IDBDatabase& database) override
    {
        if (!requestCallback().isActive())
            return;
    
        auto& databaseInfo = database.info();
        auto objectStores = JSON::ArrayOf<Inspector::Protocol::IndexedDB::ObjectStore>::create();
        auto objectStoreNames = databaseInfo.objectStoreNames();
        for (auto& name : borrow(objectStoreNames)) {
            auto* objectStoreInfo = databaseInfo.infoForExistingObjectStore(name);
            if (!objectStoreInfo)
                continue;

            auto indexes = JSON::ArrayOf<Inspector::Protocol::IndexedDB::ObjectStoreIndex>::create();
    
            for (auto& indexInfo : objectStoreInfo->indexMap().values()) {
                auto objectStoreIndex = Inspector::Protocol::IndexedDB::ObjectStoreIndex::create()
                    .setName(indexInfo.name().impl())
                    .setKeyPath(keyPathFromIDBKeyPath(indexInfo.keyPath()))
                    .setUnique(indexInfo.unique())
                    .setMultiEntry(indexInfo.multiEntry())
                    .release();
                indexes->addItem(WTF::move(objectStoreIndex));
            }
    
            auto objectStore = Inspector::Protocol::IndexedDB::ObjectStore::create()
                .setName(objectStoreInfo->name().impl())
                .setKeyPath(keyPathFromIDBKeyPath(objectStoreInfo->keyPath()))
                .setAutoIncrement(objectStoreInfo->autoIncrement())
                .setIndexes(WTF::move(indexes))
                .release();
            objectStores->addItem(WTF::move(objectStore));
        }
    
        auto result = Inspector::Protocol::IndexedDB::DatabaseWithObjectStores::create()
            .setName(databaseInfo.name().impl())
            .setVersion(databaseInfo.version())
            .setObjectStores(WTF::move(objectStores))
            .release();
        m_requestCallback->sendSuccess(WTF::move(result));
    }

    BackendDispatcher::CallbackBase& requestCallback() override { return m_requestCallback.get(); }
private:
    DatabaseLoader(ScriptExecutionContext* context, Ref<IndexedDBBackendDispatcherHandler::RequestDatabaseCallback>&& requestCallback)
        : ExecutableWithDatabase(context)
        , m_requestCallback(WTF::move(requestCallback)) { }
    const Ref<IndexedDBBackendDispatcherHandler::RequestDatabaseCallback> m_requestCallback;
};

static RefPtr<IDBKey> idbKeyFromInspectorObject(Ref<JSON::Object>&& keyMoveIn)
{
    const Ref key = WTF::move(keyMoveIn);
    String typeString = key->getString("type"_s);
    if (!typeString)
        return nullptr;

    auto type = Inspector::Protocol::Helpers::parseEnumValueFromString<Inspector::Protocol::IndexedDB::Key::Type>(typeString);
    if (!type)
        return nullptr;

    switch (*type) {
    case Inspector::Protocol::IndexedDB::Key::Type::Number: {
        auto number = key->getDouble("number"_s);
        if (!number)
            return nullptr;
        return IDBKey::createNumber(*number);
    }

    case Inspector::Protocol::IndexedDB::Key::Type::String: {
        String string = key->getString("string"_s);
        if (!string)
            return nullptr;
        return IDBKey::createString(string);
    }

    case Inspector::Protocol::IndexedDB::Key::Type::Date: {
        auto date = key->getDouble("date"_s);
        if (!date)
            return nullptr;
        return IDBKey::createDate(*date);
    }

    case Inspector::Protocol::IndexedDB::Key::Type::Array: {
        auto array = key->getArray("array"_s);
        if (!array)
            return nullptr;

        Vector<Ref<IDBKey>> keyArray;
        for (size_t i = 0; i < array->length(); ++i) {
            auto object = array->get(i)->asObject();
            if (!object)
                return nullptr;
            keyArray.append(idbKeyFromInspectorObject(object.releaseNonNull()).releaseNonNull());
        }
        return IDBKey::createArray(WTF::move(keyArray));
    }
    }

    ASSERT_NOT_REACHED();
    return nullptr;
}

static RefPtr<IDBKeyRange> idbKeyRangeFromKeyRange(JSON::Object& keyRange)
{
    RefPtr<IDBKey> idbLower;
    if (auto lower = keyRange.getObject("lower"_s)) {
        idbLower = idbKeyFromInspectorObject(lower.releaseNonNull());
        if (!idbLower)
            return nullptr;
    }

    RefPtr<IDBKey> idbUpper;
    if (auto upper = keyRange.getObject("upper"_s)) {
        idbUpper = idbKeyFromInspectorObject(upper.releaseNonNull());
        if (!idbUpper)
            return nullptr;
    }

    auto lowerOpen = keyRange.getBoolean("lowerOpen"_s);
    if (!lowerOpen)
        return nullptr;

    auto upperOpen = keyRange.getBoolean("upperOpen"_s);
    if (!upperOpen)
        return nullptr;

    return IDBKeyRange::create(WTF::move(idbLower), WTF::move(idbUpper), *lowerOpen, *upperOpen);
}

class OpenCursorCallback final : public EventListener {
public:
    static Ref<OpenCursorCallback> create(InjectedScript injectedScript, Ref<IndexedDBBackendDispatcherHandler::RequestDataCallback>&& requestCallback, int skipCount, unsigned pageSize)
    {
        return adoptRef(*new OpenCursorCallback(injectedScript, WTF::move(requestCallback), skipCount, pageSize));
    }

    ~OpenCursorCallback() override = default;

    void handleEvent(ScriptExecutionContext& context, Event& event) override
    {
        if (event.type() != eventNames().successEvent) {
            m_requestCallback->sendFailure("Unexpected event type."_s);
            return;
        }

        Ref request = downcast<IDBRequest>(*event.target());

        auto result = request->result();
        if (result.hasException()) {
            m_requestCallback->sendFailure("Could not get result in callback."_s);
            return;
        }
        
        auto resultValue = result.releaseReturnValue();
        if (!std::holds_alternative<Ref<IDBCursor>>(resultValue)) {
            end(false);
            return;
        }

        auto cursor = std::get<Ref<IDBCursor>>(resultValue);

        if (m_skipCount) {
            if (cursor->advance(m_skipCount).hasException())
                m_requestCallback->sendFailure("Could not advance cursor."_s);
            m_skipCount = 0;
            return;
        }

        if (m_result->length() == m_pageSize) {
            end(true);
            return;
        }

        // Continue cursor before making injected script calls, otherwise transaction might be finished.
        if (cursor->continueFunction(nullptr).hasException()) {
            m_requestCallback->sendFailure("Could not continue cursor."_s);
            return;
        }

        auto* lexicalGlobalObject = context.globalObject();

        auto key = m_injectedScript.wrapObject(toJS(*lexicalGlobalObject, *lexicalGlobalObject, protect(cursor->key()).get()), nullptr, true);
        if (!key)
            return;

        auto primaryKey = m_injectedScript.wrapObject(toJS(*lexicalGlobalObject, *lexicalGlobalObject, protect(cursor->primaryKey()).get()), nullptr, true);
        if (!primaryKey)
            return;

        auto value = m_injectedScript.wrapObject(deserializeIDBValueToJSValue(*lexicalGlobalObject, cursor->value()), nullptr, true);
        if (!value)
            return;

        auto dataEntry = Inspector::Protocol::IndexedDB::DataEntry::create()
            .setKey(key.releaseNonNull())
            .setPrimaryKey(primaryKey.releaseNonNull())
            .setValue(value.releaseNonNull())
            .release();
        Ref { m_result }->addItem(WTF::move(dataEntry));
    }

    void end(bool hasMore)
    {
        if (!m_requestCallback->isActive())
            return;
        m_requestCallback->sendSuccess(WTF::move(m_result), hasMore);
    }

private:
    OpenCursorCallback(InjectedScript injectedScript, Ref<IndexedDBBackendDispatcherHandler::RequestDataCallback>&& requestCallback, int skipCount, unsigned pageSize)
        : EventListener(EventListener::CPPEventListenerType)
        , m_injectedScript(injectedScript)
        , m_requestCallback(WTF::move(requestCallback))
        , m_result(JSON::ArrayOf<Inspector::Protocol::IndexedDB::DataEntry>::create())
        , m_skipCount(skipCount)
        , m_pageSize(pageSize)
    {
    }
    InjectedScript m_injectedScript;
    const Ref<IndexedDBBackendDispatcherHandler::RequestDataCallback> m_requestCallback;
    Ref<JSON::ArrayOf<Inspector::Protocol::IndexedDB::DataEntry>> m_result;
    int m_skipCount;
    unsigned m_pageSize;
};

class DataLoader final : public ExecutableWithDatabase {
public:
    static Ref<DataLoader> create(ScriptExecutionContext* context, Ref<IndexedDBBackendDispatcherHandler::RequestDataCallback>&& requestCallback, const InjectedScript& injectedScript, StringImpl* objectStoreName, StringImpl* indexName, RefPtr<IDBKeyRange>&& idbKeyRange, int skipCount, unsigned pageSize)
    {
        return adoptRef(*new DataLoader(context, WTF::move(requestCallback), injectedScript, objectStoreName, indexName, WTF::move(idbKeyRange), skipCount, pageSize));
    }

    ~DataLoader() override = default;

    void execute(IDBDatabase& database) override
    {
        if (!requestCallback().isActive())
            return;

        auto idbTransaction = transactionForDatabase(&database, m_objectStoreName);
        if (!idbTransaction) {
            m_requestCallback->sendFailure("Could not get transaction"_s);
            return;
        }

        auto idbObjectStore = objectStoreForTransaction(idbTransaction.get(), m_objectStoreName);
        if (!idbObjectStore) {
            m_requestCallback->sendFailure("Could not get object store"_s);
            return;
        }

        TransactionActivator activator(idbTransaction.get());
        RefPtr<IDBRequest> idbRequest;
        if (!m_indexName.isEmpty()) {
            auto idbIndex = indexForObjectStore(idbObjectStore.get(), m_indexName);
            if (!idbIndex) {
                m_requestCallback->sendFailure("Could not get index"_s);
                return;
            }

            auto result = idbIndex->openCursor(m_idbKeyRange.get(), IDBCursorDirection::Next);
            if (!result.hasException())
                idbRequest = result.releaseReturnValue();
        } else {
            auto result = idbObjectStore->openCursor(m_idbKeyRange.get(), IDBCursorDirection::Next);
            if (!result.hasException())
                idbRequest = result.releaseReturnValue();
        }

        if (!idbRequest) {
            m_requestCallback->sendFailure("Could not open cursor to populate database data"_s);
            return;
        }

        auto openCursorCallback = OpenCursorCallback::create(m_injectedScript, m_requestCallback.copyRef(), m_skipCount, m_pageSize);
        idbRequest->addEventListener(eventNames().successEvent, WTF::move(openCursorCallback));
    }

    BackendDispatcher::CallbackBase& requestCallback() override { return m_requestCallback.get(); }
    DataLoader(ScriptExecutionContext* scriptExecutionContext, Ref<IndexedDBBackendDispatcherHandler::RequestDataCallback>&& requestCallback, const InjectedScript& injectedScript, StringImpl* objectStoreName, StringImpl* indexName, RefPtr<IDBKeyRange>&& idbKeyRange, int skipCount, unsigned pageSize)
        : ExecutableWithDatabase(scriptExecutionContext)
        , m_requestCallback(WTF::move(requestCallback))
        , m_injectedScript(injectedScript)
        , m_objectStoreName(objectStoreName)
        , m_indexName(indexName)
        , m_idbKeyRange(WTF::move(idbKeyRange))
        , m_skipCount(skipCount)
        , m_pageSize(pageSize) { }
    const Ref<IndexedDBBackendDispatcherHandler::RequestDataCallback> m_requestCallback;
    InjectedScript m_injectedScript;
    String m_objectStoreName;
    String m_indexName;
    const RefPtr<IDBKeyRange> m_idbKeyRange;
    int m_skipCount;
    unsigned m_pageSize;
};

} // namespace

InspectorIndexedDBAgent::InspectorIndexedDBAgent(WebAgentContext& context)
    : InspectorAgentBase("IndexedDB"_s, context)
    , m_injectedScriptManager(context.injectedScriptManager)
    , m_backendDispatcher(Inspector::IndexedDBBackendDispatcher::create(Ref { context.backendDispatcher }, this))
{
}

InspectorIndexedDBAgent::~InspectorIndexedDBAgent() = default;

void InspectorIndexedDBAgent::didCreateFrontendAndBackend()
{
}

void InspectorIndexedDBAgent::willDestroyFrontendAndBackend(Inspector::DisconnectReason)
{
    std::ignore = disable();
}

Inspector::Protocol::ErrorStringOr<void> InspectorIndexedDBAgent::enable()
{
    return { };
}

Inspector::Protocol::ErrorStringOr<void> InspectorIndexedDBAgent::disable()
{
    return { };
}

static Inspector::Protocol::ErrorStringOr<RefPtr<Document>> documentFromFrame(LocalFrame* frame)
{
    RefPtr document = frame ? frame->document() : nullptr;
    if (!document)
        return makeUnexpected("Missing document for given frame"_s);
    
    return { WTF::move(document) };
}

static Inspector::Protocol::ErrorStringOr<RefPtr<IDBFactory>> IDBFactoryFromDocument(Document* document)
{
    RefPtr window = document->window();
    if (!window)
        return makeUnexpected("Missing window for given document"_s);

    RefPtr idbFactory = WindowOrWorkerGlobalScopeIndexedDatabase::indexedDB(*window);
    if (!idbFactory)
        return makeUnexpected("Missing IndexedDB factory of window for given document"_s);
    
    return { WTF::move(idbFactory) };
}

static bool getDocumentAndIDBFactoryFromFrameOrSendFailure(LocalFrame* frame, RefPtr<Document>& outDocument, RefPtr<IDBFactory>& outIDBFactory, BackendDispatcher::CallbackBase& callback)
{
    auto document = documentFromFrame(frame);
    if (!document.has_value()) {
        callback.sendFailure(WTF::move(document.error()));
        return false;
    }

    if (!frame->settings().indexedDBAPIEnabled()) {
        callback.sendFailure("IndexedDB is disabled"_s);
        return false;
    }

    auto idbFactory = IDBFactoryFromDocument(RefPtr { document.value() }.get());
    if (!idbFactory.has_value()) {
        callback.sendFailure(WTF::move(idbFactory.error()));
        return false;
    }
    
    outDocument = document.value().get();
    outIDBFactory = idbFactory.value().get();
    return true;
}
    
void InspectorIndexedDBAgent::requestDatabaseNames(StringImpl* securityOrigin, Ref<RequestDatabaseNamesCallback>&& callbackMoveIn)
{
    Ref callback = WTF::move(callbackMoveIn);
    auto frame = frameForSecurityOrigin(securityOrigin);
    if (!frame) {
        callback->sendFailure(WTF::move(frame.error()));
        return;
    }

    RefPtr<Document> document;
    RefPtr<IDBFactory> idbFactory;
    if (!getDocumentAndIDBFactoryFromFrameOrSendFailure(frame->ptr(), document, idbFactory, callback))
        return;

    idbFactory->getAllDatabaseNames(*document, [callback = WTF::move(callback)](auto& databaseNames) {
        if (!callback->isActive())
            return;

        Ref<JSON::ArrayOf<RefPtr<StringImpl>>> databaseNameArray = JSON::ArrayOf<RefPtr<StringImpl>>::create();
        for (auto& databaseName : borrow(databaseNames))
            databaseNameArray->addItem(databaseName.impl());

        callback->sendSuccess(WTF::move(databaseNameArray));
    });
}

void InspectorIndexedDBAgent::requestDatabase(StringImpl* securityOrigin, StringImpl* databaseName, Ref<RequestDatabaseCallback>&& callbackMoveIn)
{
    Ref callback = WTF::move(callbackMoveIn);
    auto frame = frameForSecurityOrigin(securityOrigin);
    if (!frame) {
        callback->sendFailure(WTF::move(frame.error()));
        return;
    }

    RefPtr<Document> document;
    RefPtr<IDBFactory> idbFactory;
    if (!getDocumentAndIDBFactoryFromFrameOrSendFailure(frame->ptr(), document, idbFactory, callback))
        return;

    Ref databaseLoader = DatabaseLoader::create(document, WTF::move(callback));
    databaseLoader->start(idbFactory, protect(document->securityOrigin()).ptr(), databaseName);
}

void InspectorIndexedDBAgent::requestData(StringImpl* securityOrigin, StringImpl* databaseName, StringImpl* objectStoreName, StringImpl* indexName, int skipCount, int pageSize, RefPtr<JSON::Object>&& keyRangeMoveIn, Ref<RequestDataCallback>&& callbackMoveIn)
{
    const RefPtr keyRange = WTF::move(keyRangeMoveIn);
    Ref callback = WTF::move(callbackMoveIn);
    auto frame = frameForSecurityOrigin(securityOrigin);
    if (!frame) {
        callback->sendFailure(WTF::move(frame.error()));
        return;
    }

    RefPtr<Document> document;
    RefPtr<IDBFactory> idbFactory;
    if (!getDocumentAndIDBFactoryFromFrameOrSendFailure(frame->ptr(), document, idbFactory, callback))
        return;

    RefPtr<IDBKeyRange> idbKeyRange;
    if (keyRange) {
        idbKeyRange = idbKeyRangeFromKeyRange(*keyRange);
        if (!idbKeyRange) {
            callback->sendFailure("Could not parse key range."_s);
            return;
        }
    }

    auto injectedScript = m_injectedScriptManager->injectedScriptFor(&mainWorldGlobalObject(*frame));
    auto dataLoader = DataLoader::create(document, WTF::move(callback), injectedScript, objectStoreName, indexName, WTF::move(idbKeyRange), skipCount, pageSize);
    dataLoader->start(idbFactory, protect(document->securityOrigin()).ptr(), databaseName);
}

namespace {

class ClearObjectStoreListener final : public EventListener {
    WTF_MAKE_NONCOPYABLE(ClearObjectStoreListener);
public:
    static Ref<ClearObjectStoreListener> create(Ref<IndexedDBBackendDispatcherHandler::ClearObjectStoreCallback> requestCallback)
    {
        return adoptRef(*new ClearObjectStoreListener(WTF::move(requestCallback)));
    }

    ~ClearObjectStoreListener() override = default;

    void handleEvent(ScriptExecutionContext&, Event& event) override
    {
        if (!m_requestCallback->isActive())
            return;
        if (event.type() != eventNames().completeEvent) {
            m_requestCallback->sendFailure("Unexpected event type."_s);
            return;
        }

        m_requestCallback->sendSuccess();
    }
private:
    ClearObjectStoreListener(Ref<IndexedDBBackendDispatcherHandler::ClearObjectStoreCallback>&& requestCallback)
        : EventListener(EventListener::CPPEventListenerType)
        , m_requestCallback(WTF::move(requestCallback))
    {
    }

    const Ref<IndexedDBBackendDispatcherHandler::ClearObjectStoreCallback> m_requestCallback;
};

class ClearObjectStore final : public ExecutableWithDatabase {
public:
    NODELETE static Ref<ClearObjectStore> create(ScriptExecutionContext* context, StringImpl* objectStoreName, Ref<IndexedDBBackendDispatcherHandler::ClearObjectStoreCallback>&& requestCallback)
    {
        return adoptRef(*new ClearObjectStore(context, objectStoreName, WTF::move(requestCallback)));
    }

    ClearObjectStore(ScriptExecutionContext* context, StringImpl* objectStoreName, Ref<IndexedDBBackendDispatcherHandler::ClearObjectStoreCallback>&& requestCallback)
        : ExecutableWithDatabase(context)
        , m_objectStoreName(objectStoreName)
        , m_requestCallback(WTF::move(requestCallback))
    {
    }

    void execute(IDBDatabase& database) override
    {
        if (!requestCallback().isActive())
            return;

        auto idbTransaction = transactionForDatabase(&database, m_objectStoreName, IDBTransactionMode::Readwrite);
        if (!idbTransaction) {
            m_requestCallback->sendFailure("Could not get transaction"_s);
            return;
        }

        auto idbObjectStore = objectStoreForTransaction(idbTransaction.get(), m_objectStoreName);
        if (!idbObjectStore) {
            m_requestCallback->sendFailure("Could not get object store"_s);
            return;
        }

        TransactionActivator activator(idbTransaction.get());
        auto result = idbObjectStore->clear();
        ASSERT(!result.hasException());
        if (result.hasException()) {
            m_requestCallback->sendFailure(makeString("Could not clear object store '"_s, m_objectStoreName, "': "_s, static_cast<int>(result.releaseException().code())).releaseImpl());
            return;
        }

        idbTransaction->addEventListener(eventNames().completeEvent, ClearObjectStoreListener::create(m_requestCallback.copyRef()));
    }

    BackendDispatcher::CallbackBase& requestCallback() override { return m_requestCallback.get(); }
private:
    const String m_objectStoreName;
    const Ref<IndexedDBBackendDispatcherHandler::ClearObjectStoreCallback> m_requestCallback;
};

} // anonymous namespace

void InspectorIndexedDBAgent::clearObjectStore(StringImpl* securityOrigin, StringImpl* databaseName, StringImpl* objectStoreName, Ref<ClearObjectStoreCallback>&& callbackMoveIn)
{
    Ref callback = WTF::move(callbackMoveIn);
    auto frame = frameForSecurityOrigin(securityOrigin);
    if (!frame) {
        callback->sendFailure(WTF::move(frame.error()));
        return;
    }

    RefPtr<Document> document;
    RefPtr<IDBFactory> idbFactory;
    if (!getDocumentAndIDBFactoryFromFrameOrSendFailure(frame->ptr(), document, idbFactory, callback))
        return;

    Ref<ClearObjectStore> clearObjectStore = ClearObjectStore::create(document, objectStoreName, WTF::move(callback));
    clearObjectStore->start(idbFactory, protect(document->securityOrigin()).ptr(), databaseName);
}

} // namespace WebCore
