def test_navigation_started_by_script(session, inline, key_chain):
    session.url = inline("""
        <input>
        <script>document.querySelector("input").focus();</script>
        """)

    # The new page's response is held back, so the navigation is still in progress when the command arrives.
    new_url = inline("""
        <input>
        <script>document.querySelector("input").focus();</script>
        """, parameters={"pipe": "trickle(d1)"})
    session.execute_script("location.href = arguments[0]", args=[new_url])

    key_chain.send_keys("foo").perform()

    assert session.url == new_url
    assert session.execute_script("return document.querySelector('input').value") == "foo"
