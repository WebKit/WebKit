from tests.support.classic.asserts import assert_success


def get_page_source(session):
    return session.transport.send(
        "GET", "session/{session_id}/source".format(**vars(session)))


def test_navigation_started_by_script(session, inline):
    session.url = inline("<p>old</p>")

    # The new page's response is held back, so the navigation is still in progress when the command arrives.
    new_url = inline("<p>new</p>", parameters={"pipe": "trickle(d1)"})
    session.execute_script("location.href = arguments[0]", args=[new_url])

    response = get_page_source(session)

    expected = session.execute_script("return document.documentElement.outerHTML")
    assert "<p>new</p>" in expected
    assert_success(response, expected)
