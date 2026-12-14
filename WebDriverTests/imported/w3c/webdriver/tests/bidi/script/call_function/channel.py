import pytest
from webdriver.bidi.error import NoSuchHandleException
from webdriver.bidi.modules.script import ContextTarget

from ... import any_string, recursive_compare

pytestmark = pytest.mark.asyncio


@pytest.mark.parametrize(
    "channel, expected_data",
    [
        (
            {"type": "channel", "value": {"channel": "channel_name"}},
            {
                "type": "object",
                "value": [
                    ["foo", {"type": "string", "value": "bar"}],
                    [
                        "baz",
                        {
                            "type": "object",
                            "value": [["1", {"type": "number", "value": 2}]],
                        },
                    ],
                ],
            },
        ),
        (
            {
                "type": "channel",
                "value": {
                    "channel": "channel_name",
                    "serializationOptions": {
                        "maxObjectDepth": 0
                    },
                },
            },
            {"type": "object"},
        ),
        (
            {
                "type": "channel",
                "value": {"channel": "channel_name", "ownership": "root"},
            },
            {
                "handle": any_string,
                "type": "object",
                "value": [
                    ["foo", {"type": "string", "value": "bar"}],
                    [
                        "baz",
                        {
                            "type": "object",
                            "value": [["1", {"type": "number", "value": 2}]],
                        },
                    ],
                ],
            },
        ),
    ],
    ids=["default", "with serializationOptions", "with ownership"],
)
async def test_channel(
    bidi_session, top_context, subscribe_events, wait_for_event, wait_for_future_safe, channel, expected_data
):
    await subscribe_events(["script.message"])

    on_script_message = wait_for_event("script.message")
    result = await bidi_session.script.call_function(
        raw_result=True,
        function_declaration="""(channel) => channel({'foo': 'bar', 'baz': {'1': 2}})""",
        arguments=[channel],
        await_promise=False,
        target=ContextTarget(top_context["context"]),
    )
    event_data = await wait_for_future_safe(on_script_message)

    recursive_compare(
        {
            "channel": "channel_name",
            "data": expected_data,
            "source": {
                "realm": result["realm"],
                "context": top_context["context"],
            },
        },
        event_data,
    )


async def test_channel_with_multiple_arguments(
    bidi_session, top_context, subscribe_events, wait_for_event, wait_for_future_safe
):
    await subscribe_events(["script.message"])

    on_script_message = wait_for_event("script.message")
    result = await bidi_session.script.call_function(
        raw_result=True,
        function_declaration="""(channel) => channel('will_be_send', 'will_be_ignored')""",
        arguments=[{"type": "channel", "value": {"channel": "channel_name"}}],
        await_promise=False,
        target=ContextTarget(top_context["context"]),
    )

    event_data = await wait_for_future_safe(on_script_message)

    recursive_compare(
        {
            "channel": "channel_name",
            "data": {"type": "string", "value": "will_be_send"},
            "source": {
                "realm": result["realm"],
                "context": top_context["context"],
            },
        },
        event_data,
    )


async def test_two_channels(
    bidi_session,
    wait_for_bidi_events,
    top_context,
    subscribe_events,
):
    await subscribe_events(["script.message"])

    # Track all received script.message events in the events array
    events = []

    async def on_event(method, data):
        events.append(data)

    remove_listener = bidi_session.add_event_listener("script.message", on_event)

    result = await bidi_session.script.call_function(
        raw_result=True,
        function_declaration="""(channel_1, channel_2) => {
            channel_1('message_from_channel_1');
            channel_2('message_from_channel_2')
        }""",
        arguments=[
            {"type": "channel", "value": {"channel": "channel_name_1"}},
            {"type": "channel", "value": {"channel": "channel_name_2"}},
        ],
        await_promise=False,
        target=ContextTarget(top_context["context"]),
    )

    # Wait for both events
    await wait_for_bidi_events(events, 2, timeout=0.5)

    recursive_compare(
        {
            "channel": "channel_name_1",
            "data": {"type": "string", "value": "message_from_channel_1"},
            "source": {
                "realm": result["realm"],
                "context": top_context["context"],
            },
        },
        events[0],
    )

    recursive_compare(
        {
            "channel": "channel_name_2",
            "data": {"type": "string", "value": "message_from_channel_2"},
            "source": {
                "realm": result["realm"],
                "context": top_context["context"],
            },
        },
        events[1],
    )

    remove_listener()


async def test_channel_and_nonchannel_arguments(
    bidi_session,
    top_context,
    wait_for_event,
    wait_for_future_safe,
    subscribe_events,
):
    await subscribe_events(["script.message"])

    on_script_message = wait_for_event("script.message")
    result = await bidi_session.script.call_function(
        raw_result=True,
        function_declaration="""(string, channel) => {
            channel(string);
        }""",
        arguments=[
            {"type": "string", "value": "foo"},
            {"type": "channel", "value": {"channel": "channel_name"}},
        ],
        await_promise=False,
        target=ContextTarget(top_context["context"]),
    )
    event_data = await wait_for_future_safe(on_script_message)

    recursive_compare(
        {
            "channel": "channel_name",
            "data": {"type": "string", "value": "foo"},
            "source": {
                "realm": result["realm"],
                "context": top_context["context"],
            },
        },
        event_data,
    )


async def test_saved_channel_uses_current_subscription(
    bidi_session, new_tab, evaluate, subscribe_events, wait_for_bidi_events
):
    context = new_tab["context"]
    result = await bidi_session.script.call_function(
        raw_result=True,
        function_declaration="channel => { globalThis.testChannel = channel; }",
        arguments=[{"type": "channel", "value": {"channel": "saved"}}],
        await_promise=False,
        target=ContextTarget(context),
    )
    assert result["type"] == "success"

    events = []

    async def on_message(_, event):
        events.append(event)

    remove_listener = bidi_session.add_event_listener("script.message", on_message)
    try:
        await evaluate("testChannel('before subscription')", context=context)

        scoped = await subscribe_events(["script.message"], contexts=[context])
        global_subscription = await subscribe_events(["script.message"])
        await evaluate("testChannel('both subscriptions')", context=context)
        await wait_for_bidi_events(events, 1)

        await bidi_session.session.unsubscribe(subscriptions=[global_subscription["subscription"]])
        await evaluate("testChannel('scoped subscription')", context=context)
        await wait_for_bidi_events(events, 2)

        await bidi_session.session.unsubscribe(subscriptions=[scoped["subscription"]])
        await evaluate("testChannel('after unsubscribe')", context=context)

        await subscribe_events(["script.message"], contexts=[context])
        await evaluate("testChannel('new subscription')", context=context)
        await wait_for_bidi_events(events, 3)

        for event, message in zip(events, ["both subscriptions", "scoped subscription", "new subscription"]):
            recursive_compare(
                {
                    "channel": "saved",
                    "data": {"type": "string", "value": message},
                    "source": {"realm": result["realm"], "context": context},
                },
                event,
            )
    finally:
        remove_listener()


async def test_nested_channel_handle_lifetime(
    bidi_session, new_tab, create_iframe, inline, call_function, subscribe_events, wait_for_event, wait_for_future_safe
):
    frame = await create_iframe(new_tab, inline("<p>Child</p>"))
    context = frame["context"]
    target = ContextTarget(context)
    await subscribe_events(["script.message"], contexts=[new_tab["context"]])

    on_message = wait_for_event("script.message")
    channel = {"type": "channel", "value": {"channel": "nested", "ownership": "root"}}
    result = await bidi_session.script.call_function(
        raw_result=True,
        function_declaration="({send}) => send({value: 42})",
        arguments=[{"type": "object", "value": [["send", channel]]}],
        await_promise=False,
        target=target,
    )
    assert result["type"] == "success"
    event = await wait_for_future_safe(on_message)
    expected = {"type": "number", "value": 42}
    recursive_compare(
        {
            "channel": "nested",
            "data": {"type": "object", "handle": any_string, "value": [["value", expected]]},
            "source": {"realm": result["realm"], "context": context},
        },
        event,
    )

    reference = {"handle": event["data"]["handle"]}
    assert await call_function("object => object.value", [reference], context=context) == expected

    await bidi_session.script.disown(handles=[reference["handle"]], target=target)
    with pytest.raises(NoSuchHandleException):
        await call_function("object => object.value", [reference], context=context)
