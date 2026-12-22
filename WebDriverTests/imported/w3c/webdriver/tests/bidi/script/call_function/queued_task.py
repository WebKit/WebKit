import pytest
from webdriver.bidi.modules.script import ContextTarget

pytestmark = pytest.mark.asyncio

# The result is serialized when the function returns, or with awaitPromise, when the promise settles at the microtask
# checkpoint that follows the call. Both happen before a task that the function queued can run.
QUEUE_TASK = {
    "timeout": "setTimeout(() => {{ {action} }}, 0);",
    "message": "window.addEventListener('message', () => {{ {action} }}, {{ once: true }}); window.postMessage('', '*');",
}


@pytest.mark.parametrize("task", QUEUE_TASK.keys())
@pytest.mark.parametrize("await_promise", [False, True])
async def test_frame_removed_by_task(bidi_session, top_context, inline, iframe, await_promise, task):
    await bidi_session.browsing_context.navigate(
        context=top_context["context"], url=inline(iframe("<p>frame</p>")), wait="complete")
    contexts = await bidi_session.browsing_context.get_tree(root=top_context["context"])
    frame_context = contexts[0]["children"][0]["context"]

    queue_task = QUEUE_TASK[task].format(action="window.frameElement.remove();")
    value = "Promise.resolve(1)" if await_promise else "1"
    result = await bidi_session.script.call_function(
        function_declaration=f"() => {{ {queue_task} return {value}; }}", target=ContextTarget(frame_context),
        await_promise=await_promise)
    assert result == {"type": "number", "value": 1}
