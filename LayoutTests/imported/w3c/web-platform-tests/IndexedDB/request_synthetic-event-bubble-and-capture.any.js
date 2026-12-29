// META: title=Bubbling and capturing of synthetic events dispatched at requests
// META: global=window,worker
// META: script=resources/support.js

'use strict';

const phases = ['none', 'capture', 'target', 'bubble'];

function recordEventPath(t, targets) {
  const events = [];
  for (const [name, target] of targets) {
    const listener = e => events.push(`${phases[e.eventPhase]} ${name}`);
    target.addEventListener('test', listener, true);
    target.addEventListener('test', listener);
    t.add_cleanup(() => {
      target.removeEventListener('test', listener, true);
      target.removeEventListener('test', listener);
    });
  }
  return events;
}

function createStore(t, db) {
  db.createObjectStore('store');
}

indexeddb_test(createStore, (t, db) => {
  const txn = db.transaction('store', 'readonly');
  const request = txn.objectStore('store').get(0);
  const events = recordEventPath(t, [['db', db], ['txn', txn], ['request', request]]);
  request.dispatchEvent(new Event('test', { bubbles: true }));
  assert_array_equals(events, ['capture db', 'capture txn', 'target request', 'target request', 'bubble txn', 'bubble db']);
  t.done();
}, 'A synthetic bubbling event dispatched at a request should propagate through its transaction and connection');

indexeddb_test(createStore, (t, db) => {
  const txn = db.transaction('store', 'readonly');
  const request = txn.objectStore('store').get(0);
  const events = recordEventPath(t, [['db', db], ['txn', txn], ['request', request]]);
  request.dispatchEvent(new Event('test'));
  assert_array_equals(events, ['capture db', 'capture txn', 'target request', 'target request']);
  t.done();
}, 'A synthetic non-bubbling event dispatched at a request should be captured by its transaction and connection');

indexeddb_test(createStore, (t, db) => {
  const txn = db.transaction('store', 'readonly');
  const request = txn.objectStore('store').get(0);
  txn.oncomplete = t.step_func_done(() => {
    const events = recordEventPath(t, [['db', db], ['txn', txn], ['request', request]]);
    request.dispatchEvent(new Event('test', { bubbles: true }));
    assert_array_equals(events, ['capture db', 'capture txn', 'target request', 'target request', 'bubble txn', 'bubble db']);
  });
}, 'A synthetic bubbling event dispatched at a request should propagate through its transaction and connection after the transaction completes');

indexeddb_test(createStore, (t, db) => {
  const txn = db.transaction('store', 'readonly');
  const events = recordEventPath(t, [['db', db], ['txn', txn]]);
  txn.dispatchEvent(new Event('test', { bubbles: true }));
  assert_array_equals(events, ['capture db', 'target txn', 'target txn', 'bubble db']);
  t.done();
}, 'A synthetic bubbling event dispatched at a transaction should propagate through its connection');

indexeddb_test(createStore, (t, db, open) => {
  const events = recordEventPath(t, [['db', db], ['open', open]]);
  open.dispatchEvent(new Event('test', { bubbles: true }));
  assert_array_equals(events, ['target open', 'target open']);
  t.done();
}, 'A synthetic bubbling event dispatched at an open request after it succeeds should not propagate to the connection');
