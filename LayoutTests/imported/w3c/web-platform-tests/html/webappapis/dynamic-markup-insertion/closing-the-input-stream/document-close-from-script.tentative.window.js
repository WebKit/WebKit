// https://html.spec.whatwg.org/multipage/dynamic-markup-insertion.html#dom-document-close
// https://html.spec.whatwg.org/multipage/parsing.html#the-end
// https://github.com/whatwg/html/issues/13361
// https://github.com/whatwg/html/issues/13375

// document.close() is called from script. It must not perform a microtask checkpoint, and it must not
// run deferred scripts while that script is still running: they run from a task, in document order,
// followed by DOMContentLoaded and then load.

function openedFrame(t) {
  const iframe = document.body.appendChild(document.createElement("iframe"));
  t.add_cleanup(() => iframe.remove());
  const doc = iframe.contentDocument;
  doc.open();
  return { doc, win: iframe.contentWindow };
}

function classicScript(name) {
  return "data:text/javascript," + encodeURIComponent(`log.push(${JSON.stringify(name)});`);
}

// Writes the given deferred scripts, gives them time to load, then calls document.close() and
// returns the log once the document has loaded.
function closeWithDeferredScripts(t, scriptsMarkup) {
  const { doc, win } = openedFrame(t);
  const log = win.log = [];
  doc.write(scriptsMarkup);
  doc.addEventListener("DOMContentLoaded", () => log.push(`DOMContentLoaded (${doc.readyState})`));
  win.addEventListener("load", () => log.push(`load (${doc.readyState})`));
  return new Promise(resolve => {
    win.addEventListener("load", () => t.step_timeout(() => resolve(log), 0));
    t.step_timeout(() => {
      queueMicrotask(() => log.push("microtask"));
      doc.close();
      log.push(`close returned (${doc.readyState})`);
    }, 100);
  });
}

test(t => {
  const { doc, win } = openedFrame(t);
  const log = win.log = [];
  doc.write("<p>x</p>");
  queueMicrotask(() => log.push("microtask"));
  doc.close();
  log.push("close returned");
  assert_array_equals(log, ["close returned"]);
}, "document.close() does not perform a microtask checkpoint");

promise_test(async t => {
  const log = await closeWithDeferredScripts(t, `<script defer src="${classicScript("deferred")}"><\/script>`);
  assert_array_equals(log, ["close returned (interactive)", "microtask", "deferred", "DOMContentLoaded (interactive)", "load (complete)"]);
}, "document.close() runs a deferred classic script after script finishes, then fires DOMContentLoaded and load");

promise_test(async t => {
  const log = await closeWithDeferredScripts(t, `<script type="module" src="${classicScript("module")}"><\/script>`);
  assert_array_equals(log, ["close returned (interactive)", "microtask", "module", "DOMContentLoaded (interactive)", "load (complete)"]);
}, "document.close() runs a deferred module script after script finishes, then fires DOMContentLoaded and load");

promise_test(async t => {
  const log = await closeWithDeferredScripts(t,
    `<script defer src="${classicScript("classic 1")}"><\/script>` +
    `<script type="module" src="${classicScript("module")}"><\/script>` +
    `<script defer src="${classicScript("classic 2")}"><\/script>`);
  assert_array_equals(log, ["close returned (interactive)", "microtask", "classic 1", "module", "classic 2", "DOMContentLoaded (interactive)", "load (complete)"]);
}, "document.close() runs deferred classic and module scripts in document order");
