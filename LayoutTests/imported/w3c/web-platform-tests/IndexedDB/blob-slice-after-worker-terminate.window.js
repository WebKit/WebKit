// META: title=IndexedDB: Blob slices stored by a terminated worker keep only the sliced bytes
// META: script=resources/support-promises.js
'use strict';

const expectations = {
  'prefix': 'abc',
  'middle': 'cde',
  'suffix': 'hij',
  'multi-part': 'cdefg',
  'nested': 'de',
};

promise_test(async t => {
  const dbName = databaseName(t);

  const worker = new Worker('resources/blob-slice-worker.js');
  const message = new Promise(resolve => worker.onmessage = e => resolve(e.data));
  worker.postMessage({ dbName });
  assert_equals(await message, 'done', 'worker should store the blobs');
  worker.terminate();

  const db = await new Promise((resolve, reject) => {
    const request = indexedDB.open(dbName);
    request.onsuccess = () => resolve(request.result);
    request.onerror = () => reject(request.error);
  });
  t.add_cleanup(() => db.close());

  const store = db.transaction('store', 'readonly').objectStore('store');
  const results = await Promise.all(Object.keys(expectations).map(key => new Promise((resolve, reject) => {
    const request = store.get(key);
    request.onsuccess = () => resolve([key, request.result]);
    request.onerror = () => reject(request.error);
  })));

  for (const [key, blob] of results) {
    assert_equals(blob.size, expectations[key].length, `size of ${key} slice`);
    assert_equals(await blob.text(), expectations[key], `contents of ${key} slice`);
  }
}, 'Blob slices written by a terminated worker read back as the slice, not the whole blob');
