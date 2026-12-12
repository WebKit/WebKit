from tests.support.classic.asserts import assert_error


def find_element(session, element_id, using, value):
    return session.transport.send(
        "POST", "session/{session_id}/element/{element_id}/element".format(
            session_id=session.session_id,
            element_id=element_id),
        {"using": using, "value": value})


def test_navigation_started_by_script(session, inline):
    session.url = inline("<div><p>old</p></div>")
    element = session.find.css("div", all=False)

    # The new page's response is held back, so the navigation is still in progress when the command arrives.
    new_url = inline("<div><p>new</p></div>", parameters={"pipe": "trickle(d1)"})
    session.execute_script("location.href = arguments[0]", args=[new_url])

    response = find_element(session, element.id, "css selector", "p")
    assert_error(response, "stale element reference")
