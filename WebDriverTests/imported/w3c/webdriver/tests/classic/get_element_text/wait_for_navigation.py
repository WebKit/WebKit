from tests.support.classic.asserts import assert_error


def get_element_text(session, element_id):
    return session.transport.send(
        "GET", "session/{session_id}/element/{element_id}/text".format(
            session_id=session.session_id,
            element_id=element_id))


def test_navigation_started_by_script(session, inline):
    session.url = inline("<p>old</p>")
    element = session.find.css("p", all=False)

    # The new page's response is held back, so the navigation is still in progress when the command arrives.
    new_url = inline("<p>new</p>", parameters={"pipe": "trickle(d1)"})
    session.execute_script("location.href = arguments[0]", args=[new_url])

    response = get_element_text(session, element.id)
    assert_error(response, "stale element reference")
