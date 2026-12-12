import time

import pytest

from webdriver.error import NoSuchElementException

from tests.support.classic.asserts import assert_success
from tests.support.classic.helpers import wait_for_new_handle
from tests.support.sync import Poll


def element_click(session, element):
    return session.transport.send(
        "POST", "session/{session_id}/element/{element_id}/click".format(
            session_id=session.session_id,
            element_id=element.id))


def test_numbers_link(session, inline, url):
    link = "/webdriver/tests/classic/element_click/support/input.html"
    session.url = inline(f"<a href={link}>123456</a>")
    element = session.find.css("a", all=False)
    response = element_click(session, element)
    assert_success(response)

    assert session.url == url(link)


def test_multi_line_link(session, inline, url):
    link = "/webdriver/tests/classic/element_click/support/input.html"
    session.url = inline(f"""
        <p style="background-color: yellow; width: 50px;">
            <a href={link}>Helloooooooooooooooooooo Worlddddddddddddddd</a>
        </p>""")
    element = session.find.css("a", all=False)
    response = element_click(session, element)
    assert_success(response)

    assert session.url == url(link)


def test_navigation_retains_input_state(session, url, server_config, inline):
    link = "/webdriver/tests/classic/element_click/support/input.html"
    session.url = inline(f"""
        <body onpagehide="checkPageHide()">
            <a href="{link}">click here</a>
            <input type="checkbox">
            <script>
                function checkPageHide() {{
                    document.getElementsByTagName("input")[0].checked = true;
                }}
            </script>
        </body>""")

    element = session.find.css("a", all=False)
    response = element_click(session, element)
    assert_success(response)

    assert session.url == url(link)

    session.back()

    element = session.find.css("input", all=False)
    response = session.execute_script("""
        let input = arguments[0];
        return input.checked;
        """, args=(element,))
    assert response is True


def test_link_hash(session, inline):
    id = "anchor"
    session.url = inline("""
        <a href="#{url}">aaaa</a>
        <p id={id} style="margin-top: 5000vh">scroll here</p>
        """.format(url=id, id=id))
    old_url = session.url

    element = session.find.css("a", all=False)
    response = element_click(session, element)
    assert_success(response)

    new_url = session.url
    assert "{url}#{id}".format(url=old_url, id=id) == new_url

    element = session.find.css("p", all=False)
    assert session.execute_script("""
        let input = arguments[0];
        rect = input.getBoundingClientRect();
        return rect["top"] >= 0 && rect["left"] >= 0 &&
            (rect["top"] + rect["height"]) <= window.innerHeight &&
            (rect["left"] + rect["width"]) <= window.innerWidth;
            """, args=(element,)) is True


def test_link_waits_for_slow_beforeunload_handler(session, inline):
    # The new page can only load after the old one's beforeunload handler has run, which takes a second here without
    # asking for a prompt. Element Click waits for the navigation that the click started, so it can't return sooner.
    target_page = inline("<p>target</p>")
    session.url = inline(f"""
        <script>
            addEventListener("beforeunload", () => {{
                const end = performance.now() + 1000;
                while (performance.now() < end) {{ }}
            }});
        </script>
        <a href="{target_page}">click</a>""")
    element = session.find.css("a", all=False)

    start = time.monotonic()
    response = element_click(session, element)
    elapsed = time.monotonic() - start
    assert_success(response)

    assert elapsed >= 1
    assert session.execute_script("return [location.href, document.readyState];") == [target_page, "complete"]


# A task that takes a second, which a click handler queues before it navigates. The navigation can only start after that
# task has run, and Element Click waits for the navigation that the click started, so it can't return sooner.
SLOW_TASK = """
    setTimeout(() => {
        const end = performance.now() + 1000;
        while (performance.now() < end) { }
    }, 0);"""


def click_and_measure(session, element):
    start = time.monotonic()
    response = element_click(session, element)
    elapsed = time.monotonic() - start
    assert_success(response)
    return elapsed


def test_click_handler_navigation_waits_for_earlier_task(session, inline):
    target_page = inline("<p>target</p>")
    session.url = inline(f"""<button onclick='{SLOW_TASK} location.href = "{target_page}";'>click</button>""")
    element = session.find.css("button", all=False)

    assert click_and_measure(session, element) >= 1
    assert session.execute_script("return [location.href, document.readyState];") == [target_page, "complete"]


def test_click_handler_navigation_in_frame_waits_for_earlier_task(session, inline, iframe):
    target_page = inline("<p>target</p>")
    session.url = inline(iframe(f"""<button onclick='{SLOW_TASK} location.href = "{target_page}";'>click</button>"""))
    session.switch_to_frame(session.find.css("iframe", all=False))
    element = session.find.css("button", all=False)

    assert click_and_measure(session, element) >= 1
    assert session.execute_script("return [location.href, document.readyState];") == [target_page, "complete"]


def test_click_handler_javascript_url_after_earlier_task(session, inline):
    # A javascript: URL runs its script instead of loading a page, so the click has no navigation to wait for.
    session.timeouts.page_load = 5
    page = inline(f"""<button onclick='{SLOW_TASK} location.href = "javascript:void(document.title = 1)";'>click</button>""")
    session.url = page
    element = session.find.css("button", all=False)

    click_and_measure(session, element)
    Poll(session, timeout=5, message="The javascript: URL did not run").until(lambda s: s.title == "1")
    assert session.url == page


@pytest.mark.parametrize("target", [
    "",
    "_blank",
    "_parent",
    "_self",
    "_top",
])
def test_link_from_toplevel_context_with_target(session, inline, target):
    target_page = inline("<p id='foo'>foo</p>")

    session.url = inline("<a href='{}' target='{}'>click</a>".format(target_page, target))
    element = session.find.css("a", all=False)

    orig_handles = session.handles

    response = element_click(session, element)
    assert_success(response)

    if target == "_blank":
        session.window_handle = wait_for_new_handle(session, orig_handles)

    wait = Poll(
        session,
        timeout=5,
        ignored_exceptions=NoSuchElementException,
        message="Expected element '#foo' was not found")
    wait.until(lambda s: s.find.css("#foo"))


@pytest.mark.parametrize("target", [
    "",
    "_blank",
    "_parent",
    "_self",
    "_top",
])
def test_link_from_nested_context_with_target(session, inline, iframe, target):
    target_page = inline("<p id='foo'>foo</p>")

    session.url = inline(iframe("<a href='{}' target='{}'>click</a>".format(target_page, target)))
    frame = session.find.css("iframe", all=False)
    session.switch_to_frame(frame)
    element = session.find.css("a", all=False)

    orig_handles = session.handles

    response = element_click(session, element)
    assert_success(response)

    if target == "_blank":
        session.window_handle = wait_for_new_handle(session, orig_handles)

    # With the current browsing context removed the navigation should
    # not timeout. Switch to the target context, and wait until the expected
    # element is available.
    if target == "_parent":
        session.switch_to_parent_frame()
    elif target == "_top":
        session.switch_to_frame(None)

    wait = Poll(
        session,
        timeout=5,
        ignored_exceptions=NoSuchElementException,
        message="Expected element '#foo' was not found")
    wait.until(lambda s: s.find.css("#foo"))


def test_link_cross_origin(session, inline, url):
    base_path = ("/webdriver/tests/support/html/subframe.html" +
                 "?pipe=header(Cross-Origin-Opener-Policy,same-origin)")
    target_page = url(base_path, protocol="https", domain="alt")

    session.url = inline("<a href='{}'>click me</a>".format(target_page), protocol="https")
    link = session.find.css("a", all=False)

    response = element_click(session, link)
    assert_success(response)

    assert session.url == target_page

    session.find.css("#delete", all=False)


def test_link_closes_window(session, inline):
    new_handle = session.new_window()
    session.window_handle = new_handle

    session.url = inline("""<a href="javascript:window.close()">Close me</a>""")
    element = session.find.css("a", all=False)

    response = element_click(session, element)
    assert_success(response)

    assert new_handle not in session.handles
