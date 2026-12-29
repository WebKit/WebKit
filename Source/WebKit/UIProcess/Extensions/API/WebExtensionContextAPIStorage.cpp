/*
 * Copyright (C) 2024-2026 Apple Inc. All rights reserved.
 * Copyright (C) 2025 Igalia S.L. All rights reserved.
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
#include "WebExtensionContext.h"

#if ENABLE(WK_WEB_EXTENSIONS)

#include "WebExtensionConstants.h"
#include "WebExtensionContextProxy.h"
#include "WebExtensionContextProxyMessages.h"
#include "WebExtensionDataType.h"
#include "WebExtensionPermission.h"
#include "WebExtensionStorageAccessLevel.h"
#include "WebExtensionStorageSQLiteStore.h"
#include "WebExtensionUtilities.h"
#include <wtf/Borrow.h>
#include <wtf/text/MakeString.h>

namespace WebKit {

static WorkQueue& extensionStorageQueue()
{
    static NeverDestroyed<Ref<WorkQueue>> queue = WorkQueue::create("com.apple.WebKit.WebExtensionContextAPIStorage"_s);
    return queue.get().get();
}

template<typename Result>
static CompletionHandler<void(Result&&)> finishingStorageOperation(CompletionHandler<void(Result&&)>&& completionHandler, CompletionHandler<void()>&& operationFinished)
{
    return [completionHandler = WTF::move(completionHandler), operationFinished = WTF::move(operationFinished)](Result&& result) mutable {
        completionHandler(WTF::move(result));
        operationFinished();
    };
}

WebExtensionContext::StorageOperationQueue& WebExtensionContext::storageOperationQueue(WebExtensionDataType dataType)
{
    switch (dataType) {
    case WebExtensionDataType::Local:
        return m_localStorageOperations;
    case WebExtensionDataType::Session:
        return m_sessionStorageOperations;
    case WebExtensionDataType::Sync:
        return m_syncStorageOperations;
    }

    return m_sessionStorageOperations;
}

void WebExtensionContext::runStorageOperation(WebExtensionDataType dataType, StorageOperation&& operation)
{
    storageOperationQueue(dataType).pendingOperations.append(WTF::move(operation));

    startNextStorageOperation(dataType);
}

void WebExtensionContext::startNextStorageOperation(WebExtensionDataType dataType)
{
    auto& queue = storageOperationQueue(dataType);
    if (queue.isRunning || queue.pendingOperations.isEmpty())
        return;

    queue.isRunning = true;

    auto operation = queue.pendingOperations.takeFirst();
    operation([this, protectedThis = Ref { *this }, dataType] mutable {
        storageOperationQueue(dataType).isRunning = false;

        // Continue from the main queue so operations that finish synchronously don't recurse.
        WorkQueue::mainSingleton().dispatch([protectedThis = WTF::move(protectedThis), dataType] {
            protectedThis->startNextStorageOperation(dataType);
        });
    });
}

bool WebExtensionContext::isStorageMessageAllowed(IPC::Decoder& message)
{
    return isLoaded() && (hasPermission(WebExtensionPermission::storage()) || hasPermission(WebExtensionPermission::unlimitedStorage()));
}

void WebExtensionContext::storageGet(WebPageProxyIdentifier webPageProxyIdentifier, WebExtensionDataType dataType, const Vector<String>& keys, CompletionHandler<void(std::expected<Vector<String>, WebExtensionError>&&)>&& completionHandler)
{
    runStorageOperation(dataType, [this, protectedThis = Ref { *this }, dataType, keys = keys, completionHandler = WTF::move(completionHandler)](CompletionHandler<void()>&& operationFinished) mutable {
        auto callingAPIName = makeString("browser.storage."_s, toAPIString(dataType), ".get()"_s);

        Ref storage = storageForType(dataType);
        storage->getValuesForKeys(keys, [callingAPIName, dataType, maximumBytesPerCall = storageMaximumBytesPerCall(inTestingMode()), completionHandler = finishingStorageOperation(WTF::move(completionHandler), WTF::move(operationFinished))](HashMap<String, String> values, const String& errorMessage) mutable {
            if (!errorMessage.isEmpty())
                completionHandler(toWebExtensionError(callingAPIName, nullString(), errorMessage));
            else {
                Ref jsonObject = JSON::Object::create();
                for (auto& entry : borrow(values))
                    jsonObject->setString(entry.key.impl(), entry.value.impl());

                size_t size = 0;
                Vector<String> serializedJSONStrings;
                serializeToMultipleJSONStrings(jsonObject, [&](String&& jsonChunk) {
                    size += jsonChunk.sizeInBytes();
                    serializedJSONStrings.append(WTF::move(jsonChunk));
                });

                if (size > maximumBytesPerCall) {
                    ASSERT_UNUSED(dataType, dataType == WebExtensionDataType::Local);
                    completionHandler(toWebExtensionError(callingAPIName, nullString(), "it exceeded maximum data size allowed per call"_s));
                    return;
                }

                completionHandler(serializedJSONStrings);
            }
        });
    });
}

void WebExtensionContext::storageGetKeys(WebPageProxyIdentifier webPageProxyIdentifier, WebExtensionDataType dataType, CompletionHandler<void(std::expected<Vector<String>, WebExtensionError>&&)>&& completionHandler)
{
    runStorageOperation(dataType, [this, protectedThis = Ref { *this }, dataType, completionHandler = WTF::move(completionHandler)](CompletionHandler<void()>&& operationFinished) mutable {
        auto callingAPIName = makeString("browser.storage."_s, toAPIString(dataType), ".getKeys()"_s);

        Ref storage = storageForType(dataType);
        storage->getAllKeys([callingAPIName, completionHandler = finishingStorageOperation(WTF::move(completionHandler), WTF::move(operationFinished))](Vector<String>&& keys, const String& errorMessage) mutable {
            if (!errorMessage.isEmpty())
                completionHandler(toWebExtensionError(callingAPIName, nullString(), errorMessage));
            else
                completionHandler(WTF::move(keys));
        });
    });
}

void WebExtensionContext::storageGetBytesInUse(WebPageProxyIdentifier webPageProxyIdentifier, WebExtensionDataType dataType, const Vector<String>& keys, CompletionHandler<void(std::expected<uint64_t, WebExtensionError>&&)>&& completionHandler)
{
    runStorageOperation(dataType, [this, protectedThis = Ref { *this }, dataType, keys = keys, completionHandler = WTF::move(completionHandler)](CompletionHandler<void()>&& operationFinished) mutable {
        auto callingAPIName = makeString("browser.storage."_s, toAPIString(dataType), ".getBytesInUse()"_s);

        Ref storage = storageForType(dataType);
        storage->getStorageSizeForKeys(keys, [callingAPIName, completionHandler = finishingStorageOperation(WTF::move(completionHandler), WTF::move(operationFinished))](size_t size, const String& errorMessage) mutable {
            if (!errorMessage.isEmpty())
                completionHandler(toWebExtensionError(callingAPIName, nullString(), errorMessage));
            else
                completionHandler(size);
        });
    });
}

void WebExtensionContext::storageSet(WebPageProxyIdentifier webPageProxyIdentifier, WebExtensionDataType dataType, const String& dataJSON, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    runStorageOperation(dataType, [this, protectedThis = Ref { *this }, dataType, dataJSON = dataJSON, completionHandler = WTF::move(completionHandler)](CompletionHandler<void()>&& operationFinished) mutable {
        auto callingAPIName = makeString("browser.storage."_s, toAPIString(dataType), ".set()"_s);

        HashMap<String, String> data = { };
        if (RefPtr json = JSON::Value::parseJSON(dataJSON)) {
            if (RefPtr object = json->asObject()) {
                for (const auto& key : object->keys())
                    data.set(key.get(), object->getString(key));
            }
        }

        Ref storage = storageForType(dataType);
        storage->getStorageSizeForAllKeys(data, [this, protectedThis = Ref { *this }, callingAPIName, dataType, data = WTF::move(data), completionHandler = finishingStorageOperation(WTF::move(completionHandler), WTF::move(operationFinished))](size_t size, size_t previousSize, int numberOfKeys, HashMap<String, String> existingKeysAndValues, const String& errorMessage) mutable {
            if (!errorMessage.isEmpty()) {
                completionHandler(toWebExtensionError(callingAPIName, nullString(), errorMessage));
                return;
            }

            // Data that is already over the quota can still be replaced with something no larger.
            if (size > quotaForStorageType(dataType) && size > previousSize) {
                completionHandler(toWebExtensionError(callingAPIName, nullString(), "exceeded storage quota"_s));
                return;
            }

            if (dataType == WebExtensionDataType::Sync && static_cast<size_t>(numberOfKeys) > webExtensionStorageAreaSyncMaximumItems) {
                completionHandler(toWebExtensionError(callingAPIName, nullString(), "exceeded maximum number of items"_s));
                return;
            }

            Ref storage = storageForType(dataType);
            storage->setKeyedData(data, [this, protectedThis = Ref { *this }, callingAPIName, data, dataType, existingKeysAndValues = WTF::move(existingKeysAndValues), completionHandler = WTF::move(completionHandler)](Vector<String>&& keysSuccessfullySet, const String& errorMessage) mutable {
                if (!errorMessage.isEmpty())
                    completionHandler(toWebExtensionError(callingAPIName, nullString(), errorMessage));
                else
                    completionHandler({ });

                // Only fire an onChanged event for the keys that were successfully set.
                if (!keysSuccessfullySet.size())
                    return;

                if (keysSuccessfullySet.size() != data.size()) {
                    data.removeIf([&](auto& entry) {
                        return !keysSuccessfullySet.contains(entry.key);
                    });
                }

                fireStorageChangedEventIfNeeded(existingKeysAndValues, data, dataType);
            });
        });
    });
}

void WebExtensionContext::storageRemove(WebPageProxyIdentifier webPageProxyIdentifier, WebExtensionDataType dataType, const Vector<String>& keys, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    runStorageOperation(dataType, [this, protectedThis = Ref { *this }, dataType, keys = keys, completionHandler = WTF::move(completionHandler)](CompletionHandler<void()>&& operationFinished) mutable {
        auto callingAPIName = makeString("browser.storage."_s, toAPIString(dataType), ".remove()"_s);

        auto finishingHandler = finishingStorageOperation(WTF::move(completionHandler), WTF::move(operationFinished));

        // An empty key list would otherwise read as "all keys" when fetching the old values.
        if (keys.isEmpty()) {
            finishingHandler({ });
            return;
        }

        Ref storage = storageForType(dataType);
        storage->getValuesForKeys(keys, [this, protectedThis = Ref { *this }, callingAPIName, keys, dataType, completionHandler = WTF::move(finishingHandler)](HashMap<String, String> oldValuesAndKeys, const String& errorMessage) mutable {
            if (!errorMessage.isEmpty()) {
                completionHandler(toWebExtensionError(callingAPIName, nullString(), errorMessage));
                return;
            }

            Ref storage = storageForType(dataType);
            storage->deleteValuesForKeys(keys, [this, protectedThis = Ref { *this }, callingAPIName, dataType, oldValuesAndKeys = WTF::move(oldValuesAndKeys), completionHandler = WTF::move(completionHandler)](const String& errorMessage) mutable {
                if (!errorMessage.isEmpty()) {
                    completionHandler(toWebExtensionError(callingAPIName, nullString(), errorMessage));
                    return;
                }

                fireStorageChangedEventIfNeeded(oldValuesAndKeys, { }, dataType);

                completionHandler({ });
            });
        });
    });
}

void WebExtensionContext::storageClear(WebPageProxyIdentifier webPageProxyIdentifier, WebExtensionDataType dataType, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    runStorageOperation(dataType, [this, protectedThis = Ref { *this }, dataType, completionHandler = WTF::move(completionHandler)](CompletionHandler<void()>&& operationFinished) mutable {
        auto callingAPIName = makeString("browser.storage."_s, toAPIString(dataType), ".clear()"_s);

        Ref storage = storageForType(dataType);
        storage->getValuesForKeys({ }, [this, protectedThis = Ref { *this }, callingAPIName, dataType, completionHandler = finishingStorageOperation(WTF::move(completionHandler), WTF::move(operationFinished))](HashMap<String, String> oldValuesAndKeys, const String& errorMessage) mutable {
            if (!errorMessage.isEmpty()) {
                completionHandler(toWebExtensionError(callingAPIName, nullString(), errorMessage));
                return;
            }

            Ref storage = storageForType(dataType);
            storage->deleteDatabase([this, protectedThis = Ref { *this }, callingAPIName, oldValuesAndKeys = WTF::move(oldValuesAndKeys), dataType, completionHandler = WTF::move(completionHandler)](const String& errorMessage) mutable {
                if (!errorMessage.isEmpty()) {
                    completionHandler(toWebExtensionError(callingAPIName, nullString(), errorMessage));
                    return;
                }

                fireStorageChangedEventIfNeeded(oldValuesAndKeys, { }, dataType);

                completionHandler({ });
            });
        });
    });
}

void WebExtensionContext::storageSetAccessLevel(WebPageProxyIdentifier webPageProxyIdentifier, WebExtensionDataType dataType, const WebExtensionStorageAccessLevel accessLevel, CompletionHandler<void(std::expected<void, WebExtensionError>&&)>&& completionHandler)
{
    setStorageAccessLevel(dataType, accessLevel);

    completionHandler({ });
}

void WebExtensionContext::fireStorageChangedEventIfNeeded(HashMap<String, String> oldKeysAndValues, HashMap<String, String> newKeysAndValues, WebExtensionDataType dataType)
{
    static constexpr auto newValueKey = "newValue"_s;
    static constexpr auto oldValueKey = "oldValue"_s;

    if (!oldKeysAndValues.size() && !newKeysAndValues.size())
        return;

    // Dispatch this work to a background thread to avoid hangs on the main thread. See https://webkit.org/b/305347.
    Ref queue = extensionStorageQueue();
    queue->dispatch([this, protectedThis = Ref { *this }, oldKeysAndValues = WTF::move(oldKeysAndValues), newKeysAndValues = WTF::move(newKeysAndValues), dataType] mutable {
        Ref changedData = JSON::Object::create();

        // Process new or changed keys
        for (auto& entry : borrow(newKeysAndValues)) {
            const auto& key = entry.key;
            const auto& value = entry.value;

            String oldValue = oldKeysAndValues.get(key);

            if (oldValue.isEmpty() || oldValue != value) {
                RefPtr parsedNewValue = JSON::Value::parseJSON(value);
                RefPtr parsedOldValue = JSON::Value::parseJSON(oldValue);
                Ref data = JSON::Object::create();
                if (parsedOldValue)
                    data->setValue(oldValueKey, *parsedOldValue);
                if (parsedNewValue)
                    data->setValue(newValueKey, *parsedNewValue);
                changedData->setObject(key.impl(), data);
            }
        }

        // Process removed keys.
        for (auto& entry : borrow(oldKeysAndValues)) {
            const auto& key = entry.key;
            const auto& value = entry.value;

            if (!newKeysAndValues.contains(key)) {
                RefPtr parsedNewValue = JSON::Value::parseJSON(value);
                Ref data = JSON::Object::create();
                if (parsedNewValue)
                    data->setValue(oldValueKey, *parsedNewValue);
                changedData->setObject(key.impl(), data);
            }
        }

        if (!changedData->size())
            return;

        constexpr auto type = WebExtensionEventListenerType::StorageOnChanged;

        Vector<String> serializedJSONStrings;
        serializeToMultipleJSONStrings(changedData, [&](String&& jsonChunk) {
            serializedJSONStrings.append(WTF::move(jsonChunk));
        });

        WorkQueue::mainSingleton().dispatch([this, protectedThis = Ref { *this }, serializedJSONStrings = WTF::move(serializedJSONStrings), dataType] mutable {
            // The extension could have been unloaded while the change was processed on the storage queue.
            if (!isLoaded())
                return;

            // Unlike other extension events which are only dispatched to the web process that hosts all the extension-related web views (background page, popup, full page extension content),
            // content scripts are allowed to listen to storage.onChanged events.
            if (isStorageAllowedInUntrustedContexts(dataType))
                sendToContentScriptProcessesForEvent(type, Messages::WebExtensionContextProxy::DispatchStorageChangedEvent(serializedJSONStrings, dataType, WebExtensionContentWorldType::ContentScript));

            wakeUpBackgroundContentIfNecessaryToFireEvents({ type }, [=, this, protectedThis = Ref { *this }] {
                sendToProcessesForEvent(type, Messages::WebExtensionContextProxy::DispatchStorageChangedEvent(serializedJSONStrings, dataType, WebExtensionContentWorldType::Main));
            });
        });
    });
}

} // namespace WebKit

#endif // ENABLE(WK_WEB_EXTENSIONS)

