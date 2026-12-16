import pytest

from tests.support.sync import AsyncPoll

pytestmark = pytest.mark.asyncio

CONTEXT_CREATED_EVENT = "browsingContext.contextCreated"
CONTEXT_DESTROYED_EVENT = "browsingContext.contextDestroyed"
REALM_CREATED_EVENT = "script.realmCreated"

# Tentative: the spec doesn't say what a client is told about the child navigables of a document that goes into the
# back/forward cache and comes back. HTML doesn't destroy them, but browsers report them destroyed when the document
# is cached, and the document's realms destroyed too. Then the restored document's realms are reported created, but
# its child navigables aren't. This checks that what a client has been told agrees with browsingContext.getTree after
# going back, whether or not the browser restored the document from the cache.


def reported_contexts(info):
    # A destroyed context and its descendants, which aren't reported separately.
    yield info["context"]
    for child in info["children"] or []:
        yield from reported_contexts(child)


@pytest.mark.parametrize("domain", ["", "alt"], ids=["same_site", "cross_site"])
async def test_traverse_back_to_document_with_iframes(
    bidi_session, configuration, subscribe_events, new_tab, inline, domain
):
    inner_url = inline("<div>inner</div>")
    outer_url = inline(f"<div>outer</div><iframe src='{inner_url}'></iframe>")
    url = inline(f"<div>first</div><iframe src='{outer_url}'></iframe>")
    await bidi_session.browsing_context.navigate(
        context=new_tab["context"], url=url, wait="complete"
    )

    # Subscribe before adding the listener, as subscription emits the events
    # for already existing contexts.
    await subscribe_events(
        events=[CONTEXT_CREATED_EVENT, CONTEXT_DESTROYED_EVENT, REALM_CREATED_EVENT]
    )
    events = []

    async def on_event(method, data):
        events.append((method, data))

    remove_listeners = [
        bidi_session.add_event_listener(event, on_event)
        for event in [CONTEXT_CREATED_EVENT, CONTEXT_DESTROYED_EVENT, REALM_CREATED_EVENT]
    ]

    await bidi_session.browsing_context.navigate(
        context=new_tab["context"],
        url=inline("<div>second</div>", domain=domain),
        wait="complete",
    )
    await bidi_session.browsing_context.traverse_history(
        context=new_tab["context"], delta=-1
    )

    # traverseHistory doesn't wait for the traversal yet: https://github.com/w3c/webdriver-bidi/issues/94
    async def check_traversed(_):
        contexts = await bidi_session.browsing_context.get_tree(root=new_tab["context"])
        assert contexts[0]["url"] == url
        assert [child["url"] for child in contexts[0]["children"]] == [outer_url]
        assert [child["url"] for child in contexts[0]["children"][0]["children"]] == [inner_url]
        return contexts

    wait = AsyncPoll(bidi_session, timeout=2 * configuration["timeout_multiplier"])
    contexts = await wait.until(check_traversed)
    outer = contexts[0]["children"][0]["context"]
    inner = contexts[0]["children"][0]["children"][0]["context"]

    def indexes(method, predicate):
        return [index for index, (event_method, data) in enumerate(events) if event_method == method and predicate(data)]

    async def check_realms(_):
        for context in [outer, inner]:
            assert indexes(REALM_CREATED_EVENT, lambda data: data["type"] == "window" and data["context"] == context)

    await wait.until(check_realms)

    last_created = {}
    for context, parent in [(outer, new_tab["context"]), (inner, outer)]:
        created = indexes(CONTEXT_CREATED_EVENT, lambda data: data["context"] == context)
        destroyed = indexes(CONTEXT_DESTROYED_EVENT, lambda data: context in reported_contexts(data))
        realms = indexes(REALM_CREATED_EVENT, lambda data: data["type"] == "window" and data["context"] == context)

        # The context in the tree was announced after it was last reported destroyed, and before its realm.
        assert created
        assert not destroyed or created[-1] > destroyed[-1]
        assert realms[-1] > created[-1]
        assert events[created[-1]][1]["parent"] == parent
        last_created[context] = created[-1]

    # A parent is announced before its child.
    assert last_created[outer] < last_created[inner]

    for remove_listener in remove_listeners:
        remove_listener()
