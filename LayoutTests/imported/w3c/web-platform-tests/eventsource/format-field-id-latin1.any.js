// META: title=EventSource: Last-Event-ID with a Latin-1 character

async_test(t => {
  const source = new EventSource("resources/last-event-id.py?idvalue=%C3%A9");
  t.add_cleanup(() => source.close());
  let seenHello = false;
  source.onmessage = t.step_func(e => {
    if (!seenHello) {
      seenHello = true;
      assert_equals(e.data, "hello");
      assert_equals(e.lastEventId, "\u00E9");
    } else {
      assert_equals(e.data, "\u00E9");
      assert_equals(e.lastEventId, "\u00E9");
      t.done();
    }
  });
}, "EventSource: Last-Event-ID is sent as UTF-8");
