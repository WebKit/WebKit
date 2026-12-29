import pytest

from tests.support.classic.asserts import assert_success
from . import execute_async_script

# HTML performs a microtask checkpoint as soon as a script ends, so a result that the script reports synchronously
# settles before a task that it queued can run.
QUEUE_TASK = {
    "timeout": "setTimeout(() => {{ {action} }}, 0);",
    "message": "window.addEventListener('message', () => {{ {action} }}, {{ once: true }}); window.postMessage('', '*');",
}


@pytest.mark.parametrize("task", QUEUE_TASK.keys())
def test_frame_removed_by_task(session, inline, iframe, task):
    session.url = inline(iframe("<p>frame</p>"))
    session.switch_to_frame(session.find.css("iframe", all=False))

    queue_task = QUEUE_TASK[task].format(action="window.frameElement.remove();")
    response = execute_async_script(session, f"{queue_task} arguments[0](1);")
    assert_success(response, 1)
