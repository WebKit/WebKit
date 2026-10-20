// Worker half of sar4/storage/indexeddb/cursor-wrappers-on-worker-terminate.html.
// See that file for what the race is.

const databaseName = 'cursor-wrappers-on-worker-terminate';
const updateCount = 20;
const pinElementCount = 8000000;

function openDatabase()
{
    const openRequest = indexedDB.open(databaseName);
    return new Promise((resolve, reject) => {
        openRequest.onsuccess = (event) => { resolve(event.target.result); };
        openRequest.onerror = reject;
    });
}

openDatabase().then((database) => {
    const transaction = database.transaction('store', 'readwrite');
    transaction.onabort = transaction.onerror = () => { };
    const cursorRequest = transaction.objectStore('store').openCursor();
    cursorRequest.onerror = () => { };
    cursorRequest.addEventListener('success', function firstResult(event) {
        const cursor = event.target.result;
        if (!cursor)
            return;
        cursorRequest.removeEventListener('success', firstResult);

        // Read the three cached attributes, so that the cursor holds a JSC::Weak handle into this
        // worker's heap for each of them.
        const key = cursor.key;
        const primaryKey = cursor.primaryKey;
        const value = cursor.value;

        // Each update request keeps the cursor alive through IDBRequest::m_source, ...
        for (let i = 0; i < updateCount; ++i) {
            const updateRequest = cursor.update({ i: i });
            updateRequest.onerror = () => { };
        }
        // ... and continue() moves the cursor out of the open request's result and into its
        // pending cursor, so that no request holds it as its result any more.
        cursor.continue();

        postMessage('issued');

        // Stay in uninterruptible native code, so that terminate() cannot start this worker's
        // shutdown until the main thread is busy handing the update replies back to us.
        setTimeout(() => { JSON.parse('[' + '1,'.repeat(pinElementCount) + '1]'); }, 0);
    });
}).catch(() => { });
