import asyncio

import pytest

from webdriver.bidi.modules.script import ContextTarget

pytestmark = pytest.mark.asyncio


@pytest.mark.parametrize("type_hint", ["tab", "window"])
async def test_add_preload_script(
    bidi_session, add_preload_script, top_context, inline, type_hint
):
    await add_preload_script(function_declaration="() => { window.foo='bar'; }")

    # Check that preload script didn't apply the changes to the current context
    result = await bidi_session.script.evaluate(
        expression="window.foo",
        target=ContextTarget(top_context["context"]),
        await_promise=True,
    )
    assert result == {"type": "undefined"}

    new_context = await bidi_session.browsing_context.create(type_hint=type_hint)

    # Check that preload script applied the changes to the window
    result = await bidi_session.script.evaluate(
        expression="window.foo",
        target=ContextTarget(new_context["context"]),
        await_promise=True,
    )
    assert result == {"type": "string", "value": "bar"}

    await bidi_session.browsing_context.reload(
        context=new_context["context"], wait="complete"
    )

    # Check that preload script was applied after reload
    result = await bidi_session.script.evaluate(
        expression="window.foo",
        target=ContextTarget(new_context["context"]),
        await_promise=True,
    )
    assert result == {"type": "string", "value": "bar"}

    url = inline("<div>foo</div>")
    await bidi_session.browsing_context.navigate(
        context=new_context["context"],
        url=url,
        wait="complete",
    )

    # Check that preload script was applied after navigation
    result = await bidi_session.script.evaluate(
        expression="window.foo",
        target=ContextTarget(new_context["context"]),
        await_promise=True,
    )
    assert result == {"type": "string", "value": "bar"}


async def test_add_same_preload_script_twice(
    bidi_session, add_preload_script, inline, new_tab
):
    function_declaration = "() => { window.preloadRuns = (window.preloadRuns ?? 0) + 1; }"
    script_1 = await add_preload_script(
        function_declaration=function_declaration, arguments=[]
    )
    script_2 = await add_preload_script(function_declaration=function_declaration)

    # Make sure that preload scripts have different ids
    assert script_1 != script_2

    context = new_tab["context"]
    await bidi_session.browsing_context.navigate(
        context=context, url=inline("<p>Test</p>"), wait="complete"
    )
    result = await bidi_session.script.evaluate(
        expression="window.preloadRuns",
        target=ContextTarget(context),
        await_promise=False,
    )
    assert result == {"type": "number", "value": 2}


async def test_script_order(
    bidi_session, add_preload_script, subscribe_events, new_tab, inline
):
    preload_script_console_text = "preload script"

    await add_preload_script(
        function_declaration=f"() => {{ console.log('{preload_script_console_text}') }}"
    )
    await subscribe_events(events=["log.entryAdded"], contexts=[new_tab["context"]])

    events = []

    async def on_event(method, data):
        # Ignore errors and warnings which might occur during test execution
        if data["level"] == "info":
            events.append(data)

    remove_listener = bidi_session.add_event_listener("log.entryAdded", on_event)

    user_console_text = "user script"
    url = inline(f"<script>console.log('{user_console_text}')</script>")

    await bidi_session.browsing_context.navigate(
        context=new_tab["context"],
        url=url,
        wait="complete",
    )

    assert len(events) > 0
    # Make sure that console event from preload script comes first
    assert events[0]["text"] == preload_script_console_text

    remove_listener()


async def test_add_preload_script_in_iframe(
    bidi_session, add_preload_script, new_tab, test_page_same_origin_frame
):
    await add_preload_script(function_declaration="() => { window.bar='foo'; }")

    await bidi_session.browsing_context.navigate(
        context=new_tab["context"],
        url=test_page_same_origin_frame,
        wait="complete",
    )

    # Check that preload script applied the changes to the window
    result = await bidi_session.script.evaluate(
        expression="window.bar",
        target=ContextTarget(new_tab["context"]),
        await_promise=True,
    )
    assert result == {"type": "string", "value": "foo"}

    contexts = await bidi_session.browsing_context.get_tree(root=new_tab["context"])

    assert len(contexts[0]["children"]) == 1
    frame_context = contexts[0]["children"][0]

    # Check that preload script applied the changes to the iframe
    result = await bidi_session.script.evaluate(
        expression="window.bar",
        target=ContextTarget(frame_context["context"]),
        await_promise=True,
    )
    assert result == {"type": "string", "value": "foo"}


@pytest.mark.parametrize(
    "function_declaration, expected_text",
    [
        pytest.param(
            "() => { throw Error('error in preload script'); }",
            "Error: error in preload script",
            id="runtime-error",
        ),
        pytest.param("() => {} // trailing comment", None, id="syntax-error"),
        pytest.param("42", None, id="non-callable"),
    ],
)
async def test_add_preload_script_with_error(
    bidi_session,
    add_preload_script,
    subscribe_events,
    inline,
    new_tab,
    wait_for_event,
    wait_for_future_safe,
    function_declaration,
    expected_text,
):
    context = new_tab["context"]
    await add_preload_script(function_declaration=function_declaration)
    await add_preload_script(
        function_declaration="() => { window.laterPreloadRan = true; }"
    )

    await subscribe_events(events=["log.entryAdded"], contexts=[context])

    on_entry = wait_for_event("log.entryAdded")
    await bidi_session.browsing_context.navigate(
        context=context, url=inline("<p>Test</p>"), wait="complete"
    )
    error_event = await wait_for_future_safe(on_entry)
    assert error_event["type"] == "javascript"
    assert error_event["level"] == "error"
    if expected_text is not None:
        assert error_event["text"] == expected_text

    result = await bidi_session.script.evaluate(
        expression="window.laterPreloadRan",
        target=ContextTarget(context),
        await_promise=False,
    )
    assert result == {"type": "boolean", "value": True}


async def test_preload_script_runs_before_parsing(
    bidi_session, add_preload_script, inline, new_tab
):
    await add_preload_script(
        function_declaration="""() => {
            window.preloadRanBeforeParser =
                document.readyState === "loading" && document.documentElement === null;
            document.addEventListener("DOMContentLoaded", () => {
                window.preloadSawMarker = !!document.querySelector("#marker");
            }, { once: true });
        }"""
    )
    context = new_tab["context"]
    await bidi_session.browsing_context.navigate(
        context=context,
        url=inline("<p id='marker'>No author script</p>"),
        wait="complete",
    )
    result = await bidi_session.script.evaluate(
        expression="[window.preloadRanBeforeParser, window.preloadSawMarker]",
        target=ContextTarget(context),
        await_promise=False,
    )
    assert result == {
        "type": "array",
        "value": [
            {"type": "boolean", "value": True},
            {"type": "boolean", "value": True},
        ],
    }


@pytest.mark.parametrize(
    "sandboxed", [False, True], ids=["ordinary", "author-scripting-disabled"]
)
async def test_preload_script_runs_once_per_iframe_window(
    bidi_session, add_preload_script, inline, new_tab, sandboxed
):
    context = new_tab["context"]
    await bidi_session.browsing_context.navigate(
        context=context, url=inline("<p>Parent</p>"), wait="complete"
    )
    await add_preload_script(
        function_declaration="() => { window.preloadRuns = (window.preloadRuns ?? 0) + 1; }"
    )

    result = await bidi_session.script.call_function(
        function_declaration="""async (url, sandboxed) => {
            const iframe = document.createElement("iframe");
            if (sandboxed)
                iframe.setAttribute("sandbox", "allow-same-origin");
            iframe.src = url;
            const loaded = new Promise(resolve => {
                iframe.addEventListener("load", resolve, { once: true });
            });
            document.body.append(iframe);
            const windowMarker = {};
            iframe.contentWindow.preloadWindowMarker = windowMarker;
            const initialRuns = iframe.contentWindow.preloadRuns;
            await loaded;
            return [
                initialRuns,
                iframe.contentWindow.preloadRuns,
                iframe.contentWindow.preloadWindowMarker === windowMarker,
                iframe.contentWindow.authorScriptRan === true,
            ];
        }""",
        arguments=[
            {
                "type": "string",
                "value": inline("<script>window.authorScriptRan = true;</script>"),
            },
            {"type": "boolean", "value": sandboxed},
        ],
        target=ContextTarget(context),
        await_promise=True,
    )
    assert result == {
        "type": "array",
        "value": [
            {"type": "number", "value": 1},
            {"type": "number", "value": 1},
            {"type": "boolean", "value": True},
            {"type": "boolean", "value": not sandboxed},
        ],
    }


async def test_preload_script_can_remove_its_iframe(
    bidi_session, add_preload_script, inline, new_tab
):
    context = new_tab["context"]
    await bidi_session.browsing_context.navigate(
        context=context, url=inline("<p>Parent</p>"), wait="complete"
    )
    await add_preload_script(
        function_declaration="""() => {
            const iframe = window.frameElement;
            if (iframe?.id === "removed-by-preload")
                iframe.remove();
        }"""
    )
    # A second registration puts detachment in the middle of the preload list.
    await add_preload_script(function_declaration="() => {}")

    result = await bidi_session.script.evaluate(
        expression="""(() => {
            const iframe = document.createElement("iframe");
            iframe.id = "removed-by-preload";
            document.body.append(iframe);
            return iframe.isConnected;
        })()""",
        target=ContextTarget(context),
        await_promise=False,
    )
    assert result == {"type": "boolean", "value": False}


@pytest.mark.capabilities({"unhandledPromptBehavior": {"default": "ignore"}})
async def test_update_preload_scripts_while_dialog_is_open(
    bidi_session,
    add_preload_script,
    inline,
    new_tab,
    subscribe_events,
    wait_for_event,
    wait_for_future_safe,
):
    context = new_tab["context"]
    removed_script = await add_preload_script(
        function_declaration="() => { window.removedPreloadRan = true; }"
    )
    await subscribe_events(
        events=["browsingContext.userPromptOpened"], contexts=[context]
    )
    on_open = wait_for_event("browsingContext.userPromptOpened")
    alert = asyncio.create_task(
        bidi_session.script.evaluate(
            expression="alert('preload test')",
            target=ContextTarget(context),
            await_promise=False,
        )
    )
    await wait_for_future_safe(on_open)

    try:
        await wait_for_future_safe(
            asyncio.create_task(
                add_preload_script(
                    function_declaration="() => { window.addedPreloadRan = true; }"
                )
            )
        )
        await wait_for_future_safe(
            asyncio.create_task(
                bidi_session.script.remove_preload_script(script=removed_script)
            )
        )
    finally:
        await bidi_session.browsing_context.handle_user_prompt(context=context)
        await wait_for_future_safe(alert)

    await bidi_session.browsing_context.navigate(
        context=context, url=inline("<p>Test</p>"), wait="complete"
    )
    result = await bidi_session.script.evaluate(
        expression="[window.addedPreloadRan, window.removedPreloadRan]",
        target=ContextTarget(context),
        await_promise=False,
    )
    assert result == {
        "type": "array",
        "value": [{"type": "boolean", "value": True}, {"type": "undefined"}],
    }


async def test_page_script_can_access_preload_script_properties(
    bidi_session, add_preload_script, new_tab, inline
):
    await add_preload_script(
        function_declaration="() => { window.preloadScriptFunction = () => window.baz = 42; }"
    )

    url = inline("<script>window.preloadScriptFunction()</script>")
    await bidi_session.browsing_context.navigate(
        context=new_tab["context"],
        url=url,
        wait="complete",
    )

    # Check that page script could access a function set up by the preload script
    result = await bidi_session.script.evaluate(
        expression="window.baz",
        target=ContextTarget(new_tab["context"]),
        await_promise=True,
    )
    assert result == {"type": "number", "value": 42}


@pytest.mark.parametrize(
    "types",
    [
        ("global", "userContexts", "contexts"),
        ("global", "contexts", "userContexts"),
        ("contexts", "global", "userContexts"),
        ("contexts", "userContexts", "global"),
        ("userContexts", "contexts", "global"),
        ("userContexts", "global", "contexts"),
    ],
)
async def test_add_preload_script_order_with_different_configuration(
    bidi_session, add_preload_script, inline, create_user_context, types
):

    async def add_preload_script_of_type(type):
        function_declaration = f"""() => {{
            window.preloadScriptApplied = window.preloadScriptApplied || [];
            window.preloadScriptApplied.push("{type}");
        }}"""

        if type == "global":
            await add_preload_script(function_declaration=function_declaration)

        elif type == "userContexts":
            await add_preload_script(
                function_declaration=function_declaration,
                user_contexts=[user_context],
            )

        elif type == "contexts":
            await add_preload_script(
                function_declaration=function_declaration,
                contexts=[new_context_in_user_context["context"]],
            )

    user_context = await create_user_context()
    new_context_in_user_context = await bidi_session.browsing_context.create(
        user_context=user_context, type_hint="tab"
    )

    for type in types:
        await add_preload_script_of_type(type)

    await bidi_session.browsing_context.navigate(
        context=new_context_in_user_context["context"],
        url=inline("<div>test</div>"),
        wait="complete",
    )

    # Check that preload script was applied after navigation
    result = await bidi_session.script.evaluate(
        expression="window.preloadScriptApplied",
        target=ContextTarget(new_context_in_user_context["context"]),
        await_promise=True,
    )

    expected_result = {"type": "array", "value": []}
    for type in types:
        expected_result["value"].append({"type": "string", "value": type})

    assert result == expected_result
