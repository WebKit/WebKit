'use strict';

const cases = {
  'prefix': new Blob(['abcdefghij']).slice(0, 3),
  'middle': new Blob(['abcdefghij']).slice(2, 5),
  'suffix': new Blob(['abcdefghij']).slice(7),
  'multi-part': new Blob(['abc', 'def', 'ghi']).slice(2, 7),
  'nested': new Blob(['abcdefghij']).slice(1, 9).slice(2, 4),
};

onmessage = e => {
  const request = indexedDB.open(e.data.dbName);
  request.onupgradeneeded = () => {
    const store = request.result.createObjectStore('store');
    for (const [key, blob] of Object.entries(cases))
      store.put(blob, key);
  };
  request.onsuccess = () => {
    request.result.close();
    postMessage('done');
  };
  request.onerror = () => postMessage('error');
};
