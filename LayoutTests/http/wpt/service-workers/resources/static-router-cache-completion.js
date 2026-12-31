promise_test(async t => {
    const worker = await registerAndActivate(t, 'condition-urlpattern-string-source-cache');
    const settings = window.internals?.mockContentFilterSettings;
    if (settings) {
        settings.enabled = true;
        settings.decisionPoint = 'afterFinishedAddingData';
        settings.decision = 'allow';
        t.add_cleanup(() => { settings.enabled = false; });
    }

    const frame = await createIframe(t, new URL('cache.txt', worker.scriptURL));
    assert_equals(frame.contentDocument.body.innerText, 'From cache');
}, 'The frame displays the cached response body when the load finishes.');
