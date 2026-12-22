// META: title=Bubbling and capturing of synthetic events dispatched at an open request during its upgrade
// META: global=window,worker
// META: script=resources/support.js

// The specification gives an open request no parent, but implementations use
// its upgrade transaction: https://github.com/w3c/IndexedDB/issues/522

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

indexeddb_test((t, db, txn, open) => {
  const events = recordEventPath(t, [['db', db], ['txn', txn], ['open', open]]);
  open.dispatchEvent(new Event('test', { bubbles: true }));
  assert_array_equals(events, ['capture db', 'capture txn', 'target open', 'target open', 'bubble txn', 'bubble db']);
}, t => t.done(), 'A synthetic bubbling event dispatched at an open request during its upgrade should propagate through the upgrade transaction and connection');

indexeddb_test((t, db, txn, open) => {
  const events = recordEventPath(t, [['db', db], ['txn', txn], ['open', open]]);
  open.dispatchEvent(new Event('test'));
  assert_array_equals(events, ['capture db', 'capture txn', 'target open', 'target open']);
}, t => t.done(), 'A synthetic non-bubbling event dispatched at an open request during its upgrade should be captured by the upgrade transaction and connection');
