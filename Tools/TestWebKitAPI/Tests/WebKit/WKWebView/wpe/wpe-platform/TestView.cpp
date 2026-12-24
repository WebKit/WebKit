/*
 * Copyright (C) 2025 Igalia, S.L.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY APPLE INC. AND ITS CONTRIBUTORS ``AS IS''
 * AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
 * THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR
 * PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL APPLE INC. OR ITS CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
 * CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
 * ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
 * THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "config.h"

#include "WPEDisplayMock.h"
#include "WPEMockPlatformTest.h"
#include "WPEScreenMock.h"
#include "WPEToplevelMock.h"
#include "WPEViewMock.h"
#include <wpe/GRefPtrWPE.h>

namespace TestWebKitAPI {

class WPEMockViewTest : public WPEMockPlatformTest {
public:
    WPE_PLATFORM_TEST_FIXTURE(WPEMockViewTest);

    WPEMockViewTest()
        : m_view(adoptGRef(wpe_view_new(m_display.get())))
    {
        assertObjectIsDeletedWhenTestFinishes(m_view.get());
        g_assert_true(wpe_view_get_display(m_view.get()) == display());
    }

    WPEView* view() const { return m_view.get(); }

private:
    GRefPtr<WPEView> m_view;
};

static void testViewToplevel(WPEMockViewTest* test, gconstpointer)
{
    auto* toplevel = wpe_view_get_toplevel(test->view());
    g_assert_true(WPE_IS_TOPLEVEL_MOCK(toplevel));
    test->assertObjectIsDeletedWhenTestFinishes(toplevel);
    g_assert_true(wpe_toplevel_get_display(toplevel) == wpe_view_get_display(test->view()));
}

static void testViewSize(WPEMockViewTest* test, gconstpointer)
{
    g_assert_cmpint(wpe_view_get_width(test->view()), ==, 1024);
    g_assert_cmpint(wpe_view_get_height(test->view()), ==, 768);
    auto* toplevel = wpe_view_get_toplevel(test->view());
    g_assert_true(WPE_IS_TOPLEVEL_MOCK(toplevel));
    test->assertObjectIsDeletedWhenTestFinishes(toplevel);
    int width, height;
    wpe_toplevel_get_size(toplevel, &width, &height);
    g_assert_cmpint(wpe_view_get_width(test->view()), ==, width);
    g_assert_cmpint(wpe_view_get_height(test->view()), ==, height);

    gboolean viewResized = FALSE;
    auto viewResizedID = g_signal_connect(test->view(), "resized", G_CALLBACK(+[](WPEView*, gboolean* viewResized) {
        *viewResized = TRUE;
    }), &viewResized);

    g_assert_true(wpe_toplevel_resize(toplevel, 800, 600));
    g_assert_true(viewResized);
    g_assert_cmpint(wpe_view_get_width(test->view()), ==, 800);
    g_assert_cmpint(wpe_view_get_height(test->view()), ==, 600);
    wpe_toplevel_get_size(toplevel, &width, &height);
    g_assert_cmpint(wpe_view_get_width(test->view()), ==, width);
    g_assert_cmpint(wpe_view_get_height(test->view()), ==, height);
    g_signal_handler_disconnect(test->view(), viewResizedID);
}

static void testViewScale(WPEMockViewTest* test, gconstpointer)
{
    g_assert_cmpfloat(wpe_view_get_scale(test->view()), ==, 1.);
    auto* toplevel = wpe_view_get_toplevel(test->view());
    g_assert_true(WPE_IS_TOPLEVEL_MOCK(toplevel));
    test->assertObjectIsDeletedWhenTestFinishes(toplevel);
    g_assert_cmpfloat(wpe_view_get_scale(test->view()), ==, wpe_toplevel_get_scale(toplevel));

    wpeDisplayMockAddSecondaryScreen(WPE_DISPLAY_MOCK(test->display()));
    gboolean viewScaleChanged = FALSE;
    auto viewScaleChangedID = g_signal_connect(test->view(), "notify::scale", G_CALLBACK(+[](WPEView*, GParamSpec*, gboolean* viewScaleChanged) {
        *viewScaleChanged = TRUE;
    }), &viewScaleChanged);
    wpeToplevelMockSwitchToScreen(WPE_TOPLEVEL_MOCK(toplevel), 1);
    g_assert_true(viewScaleChanged);
    g_assert_cmpfloat(wpe_view_get_scale(test->view()), ==, 2.);
    g_signal_handler_disconnect(test->view(), viewScaleChangedID);
}

static void testViewToplevelState(WPEMockViewTest* test, gconstpointer)
{
    auto state = wpe_view_get_toplevel_state(test->view());
    g_assert_cmpuint(state, ==, 0);
    auto* toplevel = wpe_view_get_toplevel(test->view());
    g_assert_true(WPE_IS_TOPLEVEL_MOCK(toplevel));
    test->assertObjectIsDeletedWhenTestFinishes(toplevel);
    g_assert_cmpuint(wpe_view_get_toplevel_state(test->view()), ==, wpe_toplevel_get_state(toplevel));

    gboolean viewStateChanged = FALSE;
    auto viewStateChangedID = g_signal_connect(test->view(), "notify::toplevel-state", G_CALLBACK(+[](WPEView*, GParamSpec*, gboolean* viewStateChanged) {
        *viewStateChanged = TRUE;
    }), &viewStateChanged);

    wpeToplevelMockSetActive(WPE_TOPLEVEL_MOCK(toplevel), TRUE);
    g_assert_true(viewStateChanged);
    state = wpe_view_get_toplevel_state(test->view());
    g_assert_true(state & WPE_TOPLEVEL_STATE_ACTIVE);
    g_assert_false(state & WPE_TOPLEVEL_STATE_FULLSCREEN);
    g_assert_false(state & WPE_TOPLEVEL_STATE_MAXIMIZED);
    g_assert_cmpuint(state, ==, wpe_toplevel_get_state(toplevel));

    gboolean viewResized = FALSE;
    auto viewResizedID = g_signal_connect(test->view(), "resized", G_CALLBACK(+[](WPEView*, gboolean* viewResized) {
        *viewResized = TRUE;
    }), &viewResized);

    viewStateChanged = FALSE;
    g_assert_true(wpe_toplevel_fullscreen(toplevel));
    g_assert_true(viewStateChanged);
    state = wpe_view_get_toplevel_state(test->view());
    g_assert_true(state & WPE_TOPLEVEL_STATE_ACTIVE);
    g_assert_true(state & WPE_TOPLEVEL_STATE_FULLSCREEN);
    g_assert_false(state & WPE_TOPLEVEL_STATE_MAXIMIZED);
    g_assert_cmpuint(state, ==, wpe_toplevel_get_state(toplevel));
    g_assert_true(viewResized);
    g_assert_cmpint(wpe_view_get_width(test->view()), ==, 1920);
    g_assert_cmpint(wpe_view_get_height(test->view()), ==, 1080);

    viewStateChanged = FALSE;
    viewResized = FALSE;
    g_assert_true(wpe_toplevel_unfullscreen(toplevel));
    g_assert_true(viewStateChanged);
    state = wpe_view_get_toplevel_state(test->view());
    g_assert_true(state & WPE_TOPLEVEL_STATE_ACTIVE);
    g_assert_false(state & WPE_TOPLEVEL_STATE_FULLSCREEN);
    g_assert_false(state & WPE_TOPLEVEL_STATE_MAXIMIZED);
    g_assert_cmpuint(state, ==, wpe_toplevel_get_state(toplevel));
    g_assert_true(viewResized);
    g_assert_cmpint(wpe_view_get_width(test->view()), ==, 1024);
    g_assert_cmpint(wpe_view_get_height(test->view()), ==, 768);

    viewStateChanged = FALSE;
    g_assert_true(wpe_toplevel_maximize(toplevel));
    g_assert_true(viewStateChanged);
    state = wpe_view_get_toplevel_state(test->view());
    g_assert_true(state & WPE_TOPLEVEL_STATE_ACTIVE);
    g_assert_false(state & WPE_TOPLEVEL_STATE_FULLSCREEN);
    g_assert_true(state & WPE_TOPLEVEL_STATE_MAXIMIZED);
    g_assert_cmpuint(state, ==, wpe_toplevel_get_state(toplevel));
    g_assert_true(viewResized);
    g_assert_cmpint(wpe_view_get_width(test->view()), ==, 1920);
    g_assert_cmpint(wpe_view_get_height(test->view()), ==, 1040);

    viewStateChanged = FALSE;
    viewResized = FALSE;
    g_assert_true(wpe_toplevel_unmaximize(toplevel));
    g_assert_true(viewStateChanged);
    state = wpe_view_get_toplevel_state(test->view());
    g_assert_true(state & WPE_TOPLEVEL_STATE_ACTIVE);
    g_assert_false(state & WPE_TOPLEVEL_STATE_FULLSCREEN);
    g_assert_false(state & WPE_TOPLEVEL_STATE_MAXIMIZED);
    g_assert_cmpuint(state, ==, wpe_toplevel_get_state(toplevel));
    g_assert_true(viewResized);
    g_assert_cmpint(wpe_view_get_width(test->view()), ==, 1024);
    g_assert_cmpint(wpe_view_get_height(test->view()), ==, 768);

    g_signal_handler_disconnect(test->view(), viewStateChangedID);
    g_signal_handler_disconnect(test->view(), viewResizedID);
}

static void assertColor(const WPEColor* color, const WPEColor& expected)
{
    g_assert_cmpfloat(color->red, ==, expected.red);
    g_assert_cmpfloat(color->green, ==, expected.green);
    g_assert_cmpfloat(color->blue, ==, expected.blue);
    g_assert_cmpfloat(color->alpha, ==, expected.alpha);
}

static void testViewInputMethodUnderlineColor(WPEMockViewTest*, gconstpointer)
{
    auto* underline = wpe_input_method_underline_new(2, 5);
    WPEColor color = { 0.25, 0.5, 0.75, 0.125 };
    wpe_input_method_underline_set_color(underline, &color);
    assertColor(wpe_input_method_underline_get_color(underline), color);

    // nullptr is documented as valid and must leave the colour unchanged.
    wpe_input_method_underline_set_color(underline, nullptr);
    assertColor(wpe_input_method_underline_get_color(underline), color);

    auto* copy = wpe_input_method_underline_copy(underline);
    g_assert_cmpuint(wpe_input_method_underline_get_start_offset(copy), ==, 2);
    g_assert_cmpuint(wpe_input_method_underline_get_end_offset(copy), ==, 5);
    assertColor(wpe_input_method_underline_get_color(copy), color);

    wpe_input_method_underline_free(copy);
    wpe_input_method_underline_free(underline);
}

static void testViewGestureZoom(WPEMockViewTest* test, gconstpointer)
{
    auto* controller = wpe_view_get_gesture_controller(test->view());
    g_assert_true(WPE_IS_GESTURE_CONTROLLER(controller));

    auto handleTouch = [&](WPEEventType type, uint32_t sequenceID, double x, double y) -> bool {
        GRefPtr<WPEEvent> event = adoptGRef(wpe_event_touch_new(type, test->view(), WPE_INPUT_SOURCE_TOUCHSCREEN, 0, static_cast<WPEModifiers>(0), sequenceID, x, y));
        return wpe_gesture_controller_handle_event(controller, event.get());
    };
    auto assertZoom = [&](double expectedScale, double expectedX, double expectedY) {
        g_assert_cmpint(wpe_gesture_controller_get_gesture(controller), ==, WPE_GESTURE_ZOOM);
        double x, y, scale;
        g_assert_true(wpe_gesture_controller_get_gesture_scale(controller, &scale));
        g_assert_cmpfloat_with_epsilon(scale, expectedScale, 0.0001);
        g_assert_true(wpe_gesture_controller_get_gesture_position(controller, &x, &y));
        g_assert_cmpfloat(x, ==, expectedX);
        g_assert_cmpfloat(y, ==, expectedY);
        g_assert_false(wpe_gesture_controller_is_drag_begin(controller));
    };
    double scale;

    // A single finger has no scale.
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_DOWN, 1, 100, 100));
    g_assert_cmpint(wpe_gesture_controller_get_gesture(controller), ==, WPE_GESTURE_TAP);
    g_assert_false(wpe_gesture_controller_get_gesture_scale(controller, &scale));

    // The zoom doesn't change the scale until the distance changes by more than the drag threshold.
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_DOWN, 2, 200, 100));
    assertZoom(1, 150, 100);
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_MOVE, 2, 204, 100));
    assertZoom(1, 152, 100);
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_MOVE, 2, 220, 100));
    assertZoom(1, 160, 100);
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_MOVE, 2, 340, 100));
    assertZoom(2, 220, 100);
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_MOVE, 1, 280, 100));
    assertZoom(0.5, 310, 100);

    // A third finger is ignored.
    g_assert_false(handleTouch(WPE_EVENT_TOUCH_DOWN, 3, 10, 10));
    g_assert_false(handleTouch(WPE_EVENT_TOUCH_UP, 3, 10, 10));
    assertZoom(0.5, 310, 100);

    // Lifting a finger ends the zoom. The other one makes no gesture on its own.
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_UP, 1, 280, 100));
    assertZoom(0.5, 310, 100);
    g_assert_false(handleTouch(WPE_EVENT_TOUCH_MOVE, 2, 400, 100));

    // But it zooms again with another finger.
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_DOWN, 1, 300, 100));
    assertZoom(1, 350, 100);
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_UP, 1, 300, 100));
    g_assert_false(handleTouch(WPE_EVENT_TOUCH_UP, 2, 400, 100));
    g_assert_cmpint(wpe_gesture_controller_get_gesture(controller), ==, WPE_GESTURE_NONE);

    // A finger that touches down again without having been lifted starts over.
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_DOWN, 1, 100, 100));
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_DOWN, 2, 200, 100));
    assertZoom(1, 150, 100);
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_DOWN, 1, 100, 100));
    g_assert_cmpint(wpe_gesture_controller_get_gesture(controller), ==, WPE_GESTURE_TAP);
    g_assert_false(wpe_gesture_controller_get_gesture_scale(controller, &scale));
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_UP, 1, 100, 100));

    // A second finger doesn't stop a drag.
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_DOWN, 1, 100, 100));
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_MOVE, 1, 100, 150));
    g_assert_cmpint(wpe_gesture_controller_get_gesture(controller), ==, WPE_GESTURE_DRAG);
    g_assert_false(handleTouch(WPE_EVENT_TOUCH_DOWN, 2, 200, 100));
    g_assert_cmpint(wpe_gesture_controller_get_gesture(controller), ==, WPE_GESTURE_DRAG);
    g_assert_false(wpe_gesture_controller_get_gesture_scale(controller, &scale));
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_UP, 1, 100, 150));

    // Two fingers that move together drag with the first one, even if their moves are reported one after the other
    // and change the distance in between.
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_DOWN, 1, 100, 200));
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_DOWN, 2, 100, 300));
    assertZoom(1, 100, 250);
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_MOVE, 1, 100, 180));
    assertZoom(1, 100, 240);
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_MOVE, 2, 100, 280));
    g_assert_cmpint(wpe_gesture_controller_get_gesture(controller), ==, WPE_GESTURE_DRAG);
    g_assert_true(wpe_gesture_controller_is_drag_begin(controller));
    g_assert_false(wpe_gesture_controller_get_gesture_scale(controller, &scale));
    double x, y;
    g_assert_true(wpe_gesture_controller_get_gesture_position(controller, &x, &y));
    g_assert_cmpfloat(x, ==, 100);
    g_assert_cmpfloat(y, ==, 200);
    g_assert_true(wpe_gesture_controller_get_gesture_delta(controller, &x, &y));
    g_assert_cmpfloat(x, ==, 0);
    g_assert_cmpfloat(y, ==, -20);
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_MOVE, 1, 100, 150));
    g_assert_false(wpe_gesture_controller_is_drag_begin(controller));
    g_assert_true(wpe_gesture_controller_get_gesture_delta(controller, &x, &y));
    g_assert_cmpfloat(y, ==, -30);
    g_assert_false(handleTouch(WPE_EVENT_TOUCH_MOVE, 2, 100, 250));
    g_assert_false(handleTouch(WPE_EVENT_TOUCH_UP, 2, 100, 250));
    g_assert_cmpint(wpe_gesture_controller_get_gesture(controller), ==, WPE_GESTURE_DRAG);
    g_assert_true(handleTouch(WPE_EVENT_TOUCH_UP, 1, 100, 150));

    wpe_gesture_controller_cancel(controller);
    g_assert_cmpint(wpe_gesture_controller_get_gesture(controller), ==, WPE_GESTURE_NONE);
}

void beforeAll()
{
    WPEMockViewTest::add("View", "toplevel", testViewToplevel);
    WPEMockViewTest::add("View", "size", testViewSize);
    WPEMockViewTest::add("View", "scale", testViewScale);
    WPEMockViewTest::add("View", "toplevel-state", testViewToplevelState);
    WPEMockViewTest::add("View", "input-method-underline-color", testViewInputMethodUnderlineColor);
    WPEMockViewTest::add("View", "gesture-zoom", testViewGestureZoom);
}

void afterAll()
{
}

} // namespace TestWebKitAPI
