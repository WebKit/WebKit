// META: script=/common/gc.js
// https://html.spec.whatwg.org/multipage/parsing.html#parsing-main-incdata
// https://html.spec.whatwg.org/multipage/parsing.html#create-an-element-for-the-token

// The HTML parser performs a microtask checkpoint before running a script element or constructing a
// custom element only when the JavaScript execution context stack is empty. document.write() is
// called from script, so writing either into another document must not run pending microtasks; they
// run, in order, once script finishes.

function openedFrame(t) {
  const iframe = document.body.appendChild(document.createElement("iframe"));
  t.add_cleanup(() => iframe.remove());
  const doc = iframe.contentDocument;
  doc.open();
  return { doc, win: iframe.contentWindow };
}

async_test(t => {
  const { doc, win } = openedFrame(t);
  const log = win.log = [];
  queueMicrotask(() => log.push("microtask"));
  doc.write("<script>log.push('script'); queueMicrotask(() => log.push('microtask queued by script'));<\/script>");
  log.push("write returned");
  assert_array_equals(log, ["script", "write returned"], "during script");
  t.step_timeout(t.step_func_done(() => {
    assert_array_equals(log, ["script", "write returned", "microtask", "microtask queued by script"], "after script");
  }), 0);
}, "document.write() of a script into another document does not perform a microtask checkpoint");

async_test(t => {
  // The test page already loaded this script, so it may be available right away and run during
  // document.write(), or it may run later. Either way pending microtasks wait for script to finish.
  const { doc, win } = openedFrame(t);
  const log = win.log = [];
  queueMicrotask(() => log.push("microtask"));
  doc.write('<script src="/common/gc.js"><\/script>');
  log.push("write returned");
  t.step_timeout(t.step_func_done(() => {
    assert_equals(typeof win.garbageCollect, "function", "external script ran");
    assert_array_equals(log, ["write returned", "microtask"]);
  }), 100);
}, "document.write() of an external script into another document does not perform a microtask checkpoint");

async_test(t => {
  const { doc, win } = openedFrame(t);
  const log = win.log = [];
  win.customElements.define("x-element", class extends win.HTMLElement {
    constructor() {
      super();
      log.push("constructor");
      queueMicrotask(() => log.push("microtask queued by constructor"));
    }
  });
  queueMicrotask(() => log.push("microtask"));
  doc.write("<x-element></x-element>");
  log.push("write returned");
  assert_array_equals(log, ["constructor", "write returned"], "during script");
  t.step_timeout(t.step_func_done(() => {
    assert_array_equals(log, ["constructor", "write returned", "microtask", "microtask queued by constructor"], "after script");
  }), 0);
}, "document.write() of a custom element into another document does not perform a microtask checkpoint");
