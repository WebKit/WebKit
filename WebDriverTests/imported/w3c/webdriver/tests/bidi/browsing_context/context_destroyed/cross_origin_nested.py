import pytest
from webdriver.bidi.modules.script import ContextTarget

from .. import assert_browsing_context

pytestmark = pytest.mark.asyncio

CONTEXT_DESTROYED_EVENT = "browsingContext.contextDestroyed"


@pytest.mark.parametrize(
    "inner_domain", ["", "alt"], ids=["inner_same_origin_as_top", "inner_same_origin_as_parent"]
)
async def test_delete_cross_origin_iframe_with_nested_iframe(
    bidi_session, subscribe_events, new_tab, inline, inner_domain
):
    inner_url = inline("<div>inner</div>", domain=inner_domain)
    outer_url = inline(f"<div>outer</div><iframe src='{inner_url}'></iframe>", domain="alt")
    await bidi_session.browsing_context.navigate(
        context=new_tab["context"], url=inline(f"<iframe src='{outer_url}'></iframe>"), wait="complete"
    )

    contexts = await bidi_session.browsing_context.get_tree(root=new_tab["context"])
    outer_info = contexts[0]["children"][0]
    inner_info = outer_info["children"][0]

    await subscribe_events([CONTEXT_DESTROYED_EVENT])

    # Track all received browsingContext.contextDestroyed events in the events array
    events = []

    async def on_event(method, data):
        events.append(data)

    remove_listener = bidi_session.add_event_listener(CONTEXT_DESTROYED_EVENT, on_event)

    await bidi_session.script.evaluate(
        expression="document.querySelector('iframe').remove()",
        target=ContextTarget(new_tab["context"]),
        await_promise=False,
    )

    # The removed iframe is reported once, with its own iframe inside.
    assert len(events) == 1
    assert_browsing_context(
        events[0],
        outer_info["context"],
        children=1,
        url=outer_url,
        parent=new_tab["context"],
        client_window=contexts[0]["clientWindow"],
    )
    assert_browsing_context(
        events[0]["children"][0],
        inner_info["context"],
        children=0,
        parent_expected=False,
        url=inner_url,
        client_window=contexts[0]["clientWindow"],
    )

    remove_listener()
