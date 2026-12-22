import pytest

from webdriver.error import NoSuchAlertException

from tests.support.classic.asserts import assert_success
from tests.support.sync import Poll
from . import execute_script

# HTML performs a microtask checkpoint as soon as a script ends, so the script's result settles before a task that it
# queued can run.
QUEUE_TASK = {
    "timeout": "setTimeout(() => {{ {action} }}, 0);",
    "message": "window.addEventListener('message', () => {{ {action} }}, {{ once: true }}); window.postMessage('', '*');",
}


@pytest.mark.parametrize("task", QUEUE_TASK.keys())
def test_frame_removed_by_task(session, inline, iframe, task):
    session.url = inline(iframe("<p>frame</p>"))
    session.switch_to_frame(session.find.css("iframe", all=False))

    queue_task = QUEUE_TASK[task].format(action="window.frameElement.remove();")
    response = execute_script(session, f"{queue_task} return 1;")
    assert_success(response, 1)


@pytest.mark.parametrize("task", QUEUE_TASK.keys())
@pytest.mark.parametrize("dialog_type", ["alert", "confirm", "prompt"])
def test_user_prompt_opened_by_task(session, inline, dialog_type, task):
    session.url = inline("<p>page</p>")

    queue_task = QUEUE_TASK[task].format(action=f"window.{dialog_type}('Hello');")
    response = execute_script(session, f"{queue_task} return 1;")
    assert_success(response, 1)

    Poll(session, timeout=5, ignored_exceptions=NoSuchAlertException,
         message="The user prompt did not open").until(lambda s: s.alert.text == "Hello")
    session.alert.accept()
