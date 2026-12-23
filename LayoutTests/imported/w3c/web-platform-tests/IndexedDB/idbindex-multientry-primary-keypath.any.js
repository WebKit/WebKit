// META: global=window,worker
// META: script=resources/support.js
// META: title=IDBIndex multiEntry with the object store's keyPath
// META: spec=https://w3c.github.io/IndexedDB/#store-a-record-into-an-object-store

'use strict';

function collectIndexKeys(t, db, callback) {
  const keys = [];
  const request = db.transaction('store', 'readonly')
                      .objectStore('store')
                      .index('index')
                      .openKeyCursor();
  request.onerror = t.unreached_func('openKeyCursor should succeed');
  request.onsuccess = t.step_func(() => {
    const cursor = request.result;
    if (cursor) {
      keys.push({key: cursor.key, primaryKey: cursor.primaryKey});
      cursor.continue();
      return;
    }
    callback(keys);
  });
}

function assertIndexRecords(actual, expected) {
  assert_equals(actual.length, expected.length, 'number of index records');
  for (let i = 0; i < expected.length; ++i) {
    assert_key_equals(actual[i].key, expected[i].key, `key of index record ${i}`);
    assert_key_equals(actual[i].primaryKey, expected[i].primaryKey, `primary key of index record ${i}`);
  }
}

indexeddb_test(
  (t, db) => {
    const store = db.createObjectStore('store', {keyPath: 'id'});
    store.createIndex('index', 'id', {multiEntry: true});
    store.add({id: [1, 2]});
  },
  (t, db) => {
    collectIndexKeys(t, db, keys => {
      assertIndexRecords(keys, [
        {key: 1, primaryKey: [1, 2]},
        {key: 2, primaryKey: [1, 2]},
      ]);
      t.done();
    });
  },
  'multiEntry index on the object store keyPath stores each subkey of an array primary key');

indexeddb_test(
  (t, db) => {
    const store = db.createObjectStore('store', {keyPath: 'id'});
    store.add({id: [1, 2]});
    store.createIndex('index', 'id', {multiEntry: true});
  },
  (t, db) => {
    collectIndexKeys(t, db, keys => {
      assertIndexRecords(keys, [
        {key: 1, primaryKey: [1, 2]},
        {key: 2, primaryKey: [1, 2]},
      ]);
      t.done();
    });
  },
  'multiEntry index created on the object store keyPath after the record was added stores each subkey');

indexeddb_test(
  (t, db) => {
    const store = db.createObjectStore('store', {keyPath: 'id'});
    store.createIndex('index', 'id', {multiEntry: true});
    store.add({id: [3, 'a', 3]});
  },
  (t, db) => {
    collectIndexKeys(t, db, keys => {
      assertIndexRecords(keys, [
        {key: 3, primaryKey: [3, 'a', 3]},
        {key: 'a', primaryKey: [3, 'a', 3]},
      ]);
      t.done();
    });
  },
  'multiEntry index on the object store keyPath stores duplicate subkeys of an array primary key once');

indexeddb_test(
  (t, db) => {
    const store = db.createObjectStore('store', {keyPath: 'id'});
    store.createIndex('index', 'id', {multiEntry: true});
    store.add({id: 5});
  },
  (t, db) => {
    collectIndexKeys(t, db, keys => {
      assertIndexRecords(keys, [
        {key: 5, primaryKey: 5},
      ]);
      t.done();
    });
  },
  'multiEntry index on the object store keyPath stores a non-array primary key as is');
