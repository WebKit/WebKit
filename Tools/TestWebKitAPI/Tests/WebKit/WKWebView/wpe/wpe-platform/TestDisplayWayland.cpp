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

#include "WPEWaylandPlatformTest.h"
#include <sys/eventfd.h>
#include <text-input-unstable-v1-server-protocol.h>
#include <text-input-unstable-v3-server-protocol.h>
#include <unistd.h>
#include <wayland-server.h>
#include <wpe/wayland/wpe-wayland.h>
#include <wtf/Lock.h>
#include <wtf/MonotonicTime.h>
#include <wtf/Threading.h>
#include <wtf/text/CString.h>
#include <wtf/text/MakeString.h>

namespace TestWebKitAPI {

static const char* display = g_getenv("WAYLAND_DISPLAY");

#define connectOrSkipIfNotUnderWayland() \
    { \
        if (!display || !*display) { \
            g_test_skip("Not running under Wayland"); \
            return; \
        } \
        GUniqueOutPtr<GError> error; \
        g_assert_true(wpe_display_connect(test->display(), &error.outPtr())); \
        g_assert_no_error(error.get()); \
    }

#define connectOrSkipIfNotUnderTestingWeston() \
    { \
        if (!display || !g_str_has_prefix(display, "WKTesting-weston-")) { \
            g_test_skip("Not running under testing Weston"); \
            return; \
        } \
        GUniqueOutPtr<GError> error; \
        g_assert_true(wpe_display_connect(test->display(), &error.outPtr())); \
        g_assert_no_error(error.get()); \
    }

static void testDisplayWaylandConnect(WPEWaylandPlatformTest* test, gconstpointer)
{
    connectOrSkipIfNotUnderWayland();

    g_assert_nonnull(wpe_display_wayland_get_wl_display(WPE_DISPLAY_WAYLAND(test->display())));

    // Can't connect twice.
    GUniqueOutPtr<GError> error;
    g_assert_false(wpe_display_connect(test->display(), &error.outPtr()));
    g_assert_error(error.get(), WPE_DISPLAY_ERROR, WPE_DISPLAY_ERROR_CONNECTION_FAILED);

    // Connect to invalid display fails.
    GRefPtr<WPEDisplay> display = adoptGRef(wpe_display_wayland_new());
    g_assert_true(WPE_IS_DISPLAY_WAYLAND(display.get()));
    g_assert_false(wpe_display_wayland_connect(WPE_DISPLAY_WAYLAND(display.get()), "invalid", &error.outPtr()));
    g_assert_error(error.get(), WPE_DISPLAY_ERROR, WPE_DISPLAY_ERROR_CONNECTION_FAILED);

    // Connect to the default display using wpe_display_wayland_connect().
    g_assert_true(wpe_display_wayland_connect(WPE_DISPLAY_WAYLAND(display.get()), nullptr, &error.outPtr()));
    g_assert_no_error(error.get());
    g_assert_nonnull(wpe_display_wayland_get_wl_display(WPE_DISPLAY_WAYLAND(display.get())));
}

static void testDisplayWaylandEGLDisplay(WPEWaylandPlatformTest* test, gconstpointer)
{
    connectOrSkipIfNotUnderWayland();

    // The EGL display must be terminated before the Wayland display is disconnected.
    GRefPtr<WPEDisplay> display = adoptGRef(wpe_display_wayland_new());
    GUniqueOutPtr<GError> error;
    g_assert_true(wpe_display_wayland_connect(WPE_DISPLAY_WAYLAND(display.get()), nullptr, &error.outPtr()));
    g_assert_no_error(error.get());
    if (!wpe_display_get_egl_display(display.get(), &error.outPtr()))
        g_test_skip("EGL is not available");
}

static void testDisplayWaylandKeymap(WPEWaylandPlatformTest* test, gconstpointer)
{
    connectOrSkipIfNotUnderWayland();

    auto* keymap = wpe_display_get_keymap(test->display());
    g_assert_true(WPE_IS_KEYMAP_XKB(keymap));
    test->assertObjectIsDeletedWhenTestFinishes(keymap);
}

static void testDisplayWaylandScreens(WPEWaylandPlatformTest* test, gconstpointer)
{
    connectOrSkipIfNotUnderTestingWeston();

    g_assert_cmpuint(wpe_display_get_n_screens(test->display()), ==, 1);
    auto* screen = wpe_display_get_screen(test->display(), 0);
    g_assert_true(WPE_IS_SCREEN_WAYLAND(screen));
    test->assertObjectIsDeletedWhenTestFinishes(screen);
    g_assert_nonnull(wpe_screen_wayland_get_wl_output(WPE_SCREEN_WAYLAND(screen)));
    g_assert_cmpuint(wpe_screen_get_id(screen), >, 0);
    g_assert_cmpint(wpe_screen_get_x(screen), ==, 0);
    g_assert_cmpint(wpe_screen_get_y(screen), ==, 0);
    g_assert_cmpint(wpe_screen_get_width(screen), ==, 1024);
    g_assert_cmpint(wpe_screen_get_height(screen), ==, 768);
    g_assert_cmpfloat(wpe_screen_get_scale(screen), ==, 1.);
    g_assert_cmpint(wpe_screen_get_refresh_rate(screen), ==, 60000);

    g_assert_null(wpe_display_get_screen(test->display(), 1));
}

static void testDisplayWaylandAvailableInputDevices(WPEWaylandPlatformTest* test, gconstpointer)
{
    connectOrSkipIfNotUnderTestingWeston();

    auto devices = wpe_display_get_available_input_devices(test->display());
    g_assert_true(devices & WPE_AVAILABLE_INPUT_DEVICE_MOUSE);
    g_assert_true(devices & WPE_AVAILABLE_INPUT_DEVICE_KEYBOARD);
    g_assert_false(devices & WPE_AVAILABLE_INPUT_DEVICE_TOUCHSCREEN);
}

class TestCompositor {
public:
    TestCompositor()
        : m_display(wl_display_create())
        , m_eventFD(eventfd(0, EFD_CLOEXEC))
    {
        m_socketName = wl_display_add_socket_auto(m_display);
        wl_display_init_shm(m_display);
        wl_global_create(m_display, &wl_compositor_interface, 4, const_cast<struct wl_interface*>(&wl_compositor_interface), bind);
        wl_global_create(m_display, &wl_data_device_manager_interface, 3, const_cast<struct wl_interface*>(&wl_data_device_manager_interface), bind);
        wl_event_loop_add_fd(wl_display_get_event_loop(m_display), m_eventFD, WL_EVENT_READABLE, [](int fd, uint32_t, void* data) -> int {
            uint64_t value;
            if (read(fd, &value, sizeof(value)) != sizeof(value))
                return 0;

            auto& compositor = *static_cast<TestCompositor*>(data);
            Vector<Function<void()>> tasks;
            {
                Locker locker { compositor.m_tasksLock };
                tasks = WTF::move(compositor.m_tasks);
            }
            for (auto& task : tasks)
                task();
            return 0;
        }, this);
        m_thread = Thread::create("TestCompositor"_s, [this] {
            wl_display_run(m_display);
        });
    }

    ~TestCompositor()
    {
        runInCompositorThread([this] {
            wl_display_terminate(m_display);
        });
        m_thread->waitForCompletion();
        wl_display_destroy_clients(m_display);
        wl_display_destroy(m_display);
        close(m_eventFD);
    }

    const char* socketName() const { return m_socketName; }

    void addSeat(uint32_t capabilities)
    {
        runInCompositorThread([this, capabilities] {
            m_seats.append(wl_global_create(m_display, &wl_seat_interface, 5, GUINT_TO_POINTER(capabilities), [](struct wl_client* client, void* data, uint32_t version, uint32_t id) {
                wl_seat_send_capabilities(createResource(client, &wl_seat_interface, version, id), GPOINTER_TO_UINT(data));
            }));
        });
    }

    // text-input-v1: the compositor keeps the text input the client creates, to send it events. It ignores the
    // client's requests.
    void addTextInputManagerV1()
    {
        runInCompositorThread([this] {
            wl_global_create(m_display, &zwp_text_input_manager_v1_interface, 1, this, [](struct wl_client* client, void* data, uint32_t version, uint32_t id) {
                auto* resource = wl_resource_create(client, &zwp_text_input_manager_v1_interface, version, id);
                wl_resource_set_dispatcher(resource, dispatchTextInputManagerV1, data, nullptr, nullptr);
            });
        });
    }

    // Sends delete_surrounding_text and the commit_string that makes the client apply it.
    void sendTextInputV1DeleteSurroundingTextAndCommitString(int32_t index, uint32_t length, uint32_t serial, const char* text)
    {
        runInCompositorThread([this, index, length, serial, text = UTF8CString::unsafeFromUTF8(text)] {
            // The request that creates the text input may not have been handled yet: try again on the next pass.
            if (!m_textInputV1) {
                sendTextInputV1DeleteSurroundingTextAndCommitString(index, length, serial, text.legacyCStringPointer());
                return;
            }
            zwp_text_input_v1_send_delete_surrounding_text(m_textInputV1, index, length);
            zwp_text_input_v1_send_commit_string(m_textInputV1, serial, text.legacyCStringPointer());
        });
    }

    struct TextInputV1PreeditStyling {
        uint32_t index;
        uint32_t length;
        uint32_t style;
    };

    // Sends the styling and cursor events of a pre-edit and the preedit_string that makes the client apply them, in
    // the protocol's units: bytes.
    void sendTextInputV1PreeditString(const char* text, int32_t cursor, Vector<TextInputV1PreeditStyling>&& stylings, uint32_t serial = 0)
    {
        runInCompositorThread([this, text = UTF8CString::unsafeFromUTF8(text), cursor, stylings = WTF::move(stylings), serial] mutable {
            // The request that creates the text input may not have been handled yet: try again on the next pass.
            if (!m_textInputV1) {
                sendTextInputV1PreeditString(text.legacyCStringPointer(), cursor, WTF::move(stylings), serial);
                return;
            }
            for (const auto& styling : stylings)
                zwp_text_input_v1_send_preedit_styling(m_textInputV1, styling.index, styling.length, styling.style);
            zwp_text_input_v1_send_preedit_cursor(m_textInputV1, cursor);
            zwp_text_input_v1_send_preedit_string(m_textInputV1, serial, text.legacyCStringPointer(), "");
        });
    }

    // Sends the events the function sends, in one pass, as an input method sends a burst of them.
    void sendTextInputV1Events(Function<void(struct wl_resource*)>&& send)
    {
        runInCompositorThread([this, send = WTF::move(send)] mutable {
            // The request that creates the text input may not have been handled yet: try again on the next pass.
            if (!m_textInputV1) {
                sendTextInputV1Events(WTF::move(send));
                return;
            }
            send(m_textInputV1);
        });
    }

    void removeFirstSeat()
    {
        runInCompositorThread([this] {
            wl_global_destroy(m_seats[0]);
            m_seats.removeAt(0);
        });
    }

    // text-input-v3: the compositor plays the input method. It records the requests the client sends and counts
    // its commits, which is the serial a done event must carry to be applied.
    void addTextInputManagerV3()
    {
        runInCompositorThread([this] {
            wl_global_create(m_display, &zwp_text_input_manager_v3_interface, 1, this, [](struct wl_client* client, void* data, uint32_t version, uint32_t id) {
                auto* resource = wl_resource_create(client, &zwp_text_input_manager_v3_interface, version, id);
                wl_resource_set_dispatcher(resource, dispatchTextInputManagerV3, data, nullptr, nullptr);
            });
        });
    }

    Vector<UTF8CString> textInputV3Requests()
    {
        Locker locker { m_textInputV3Lock };
        // A CString can be sent to another thread as is.
        return m_textInputV3Requests;
    }

    void clearTextInputV3Requests()
    {
        Locker locker { m_textInputV3Lock };
        m_textInputV3Requests.clear();
    }

    uint32_t textInputV3Serial()
    {
        Locker locker { m_textInputV3Lock };
        return m_textInputV3Serial;
    }

    void sendTextInputV3Enter(uint32_t surfaceID)
    {
        runInCompositorThread([this, surfaceID] {
            // The request that creates the surface may not have been handled yet: try again on the next pass.
            auto* surface = wl_client_get_object(wl_resource_get_client(m_textInputV3), surfaceID);
            if (!surface) {
                sendTextInputV3Enter(surfaceID);
                return;
            }
            zwp_text_input_v3_send_enter(m_textInputV3, surface);
        });
    }

    void sendTextInputV3Leave(uint32_t surfaceID)
    {
        runInCompositorThread([this, surfaceID] {
            zwp_text_input_v3_send_leave(m_textInputV3, wl_client_get_object(wl_resource_get_client(m_textInputV3), surfaceID));
        });
    }

    void sendTextInputV3PreeditString(const char* text, int32_t cursorBegin, int32_t cursorEnd)
    {
        runInCompositorThread([this, text = UTF8CString::unsafeFromUTF8(text), cursorBegin, cursorEnd] {
            zwp_text_input_v3_send_preedit_string(m_textInputV3, text.legacyCStringPointer(), cursorBegin, cursorEnd);
        });
    }

    void sendTextInputV3CommitString(const char* text)
    {
        runInCompositorThread([this, text = UTF8CString::unsafeFromUTF8(text)] {
            zwp_text_input_v3_send_commit_string(m_textInputV3, text.legacyCStringPointer());
        });
    }

    void sendTextInputV3DeleteSurroundingText(uint32_t beforeLength, uint32_t afterLength)
    {
        runInCompositorThread([this, beforeLength, afterLength] {
            zwp_text_input_v3_send_delete_surrounding_text(m_textInputV3, beforeLength, afterLength);
        });
    }

    // Sends done with the serial of the last commit received when the event is sent, or with the given one.
    void sendTextInputV3Done(std::optional<uint32_t> serial = std::nullopt)
    {
        runInCompositorThread([this, serial] {
            zwp_text_input_v3_send_done(m_textInputV3, serial.value_or(textInputV3Serial()));
        });
    }

private:
    void runInCompositorThread(Function<void()>&& task)
    {
        {
            Locker locker { m_tasksLock };
            m_tasks.append(WTF::move(task));
        }
        uint64_t value = 1;
        if (write(m_eventFD, &value, sizeof(value)) != sizeof(value))
            g_assert_not_reached();
    }

    static struct wl_resource* createResource(struct wl_client* client, const struct wl_interface* interface, uint32_t version, uint32_t id)
    {
        auto* resource = wl_resource_create(client, interface, version, id);
        wl_resource_set_dispatcher(resource, dispatch, nullptr, nullptr, nullptr);
        return resource;
    }

    static void bind(struct wl_client* client, void* data, uint32_t version, uint32_t id)
    {
        createResource(client, static_cast<const struct wl_interface*>(data), version, id);
    }

    static int dispatch(const void*, void* target, uint32_t, const struct wl_message* message, union wl_argument* arguments)
    {
        auto* resource = static_cast<struct wl_resource*>(target);
        if (!g_strcmp0(message->name, "destroy") || !g_strcmp0(message->name, "release")) {
            wl_resource_destroy(resource);
            return 0;
        }

        unsigned argument = 0;
        for (const char* signature = message->signature; *signature; ++signature) {
            if (g_ascii_isdigit(*signature) || *signature == '?')
                continue;
            if (*signature == 'n')
                createResource(wl_resource_get_client(resource), message->types[argument], wl_resource_get_version(resource), arguments[argument].n);
            ++argument;
        }
        return 0;
    }

    static int dispatchTextInputManagerV1(const void* implementation, void* target, uint32_t, const struct wl_message* message, union wl_argument* arguments)
    {
        auto* resource = static_cast<struct wl_resource*>(target);
        g_assert_cmpstr(message->name, ==, "create_text_input");
        auto& compositor = *static_cast<TestCompositor*>(const_cast<void*>(implementation));
        g_assert_null(compositor.m_textInputV1);
        compositor.m_textInputV1 = wl_resource_create(wl_resource_get_client(resource), &zwp_text_input_v1_interface, wl_resource_get_version(resource), arguments[0].n);
        wl_resource_set_dispatcher(compositor.m_textInputV1, dispatch, nullptr, const_cast<void*>(implementation), [](struct wl_resource* resource) {
            static_cast<TestCompositor*>(wl_resource_get_user_data(resource))->m_textInputV1 = nullptr;
        });
        return 0;
    }

    static int dispatchTextInputManagerV3(const void* implementation, void* target, uint32_t, const struct wl_message* message, union wl_argument* arguments)
    {
        auto* resource = static_cast<struct wl_resource*>(target);
        if (!g_strcmp0(message->name, "destroy")) {
            wl_resource_destroy(resource);
            return 0;
        }

        g_assert_cmpstr(message->name, ==, "get_text_input");
        auto& compositor = *static_cast<TestCompositor*>(const_cast<void*>(implementation));
        g_assert_null(compositor.m_textInputV3);
        compositor.m_textInputV3 = wl_resource_create(wl_resource_get_client(resource), &zwp_text_input_v3_interface, wl_resource_get_version(resource), arguments[0].n);
        wl_resource_set_dispatcher(compositor.m_textInputV3, dispatchTextInputV3, implementation, const_cast<void*>(implementation), [](struct wl_resource* resource) {
            static_cast<TestCompositor*>(wl_resource_get_user_data(resource))->m_textInputV3 = nullptr;
        });
        return 0;
    }

    // Records each request as its name followed by its arguments, e.g. "set_surrounding_text(ab, 2, 2)".
    static int dispatchTextInputV3(const void* implementation, void* target, uint32_t, const struct wl_message* message, union wl_argument* arguments)
    {
        auto* resource = static_cast<struct wl_resource*>(target);
        if (!g_strcmp0(message->name, "destroy")) {
            wl_resource_destroy(resource);
            return 0;
        }

        GString* request = g_string_new(message->name);
        unsigned argument = 0;
        for (const char* signature = message->signature; *signature; ++signature) {
            if (g_ascii_isdigit(*signature) || *signature == '?')
                continue;
            g_string_append(request, argument ? ", " : "(");
            switch (*signature) {
            case 's':
                g_string_append(request, arguments[argument].s ? arguments[argument].s : "(null)");
                break;
            case 'i':
                g_string_append_printf(request, "%d", arguments[argument].i);
                break;
            case 'u':
                g_string_append_printf(request, "%u", arguments[argument].u);
                break;
            default:
                g_assert_not_reached();
            }
            ++argument;
        }
        if (argument)
            g_string_append_c(request, ')');

        auto& compositor = *static_cast<TestCompositor*>(const_cast<void*>(implementation));
        Locker locker { compositor.m_textInputV3Lock };
        if (!g_strcmp0(message->name, "commit"))
            ++compositor.m_textInputV3Serial;
        compositor.m_textInputV3Requests.append(UTF8CString::unsafeFromUTF8(request->str));
        g_string_free(request, TRUE);
        return 0;
    }

    struct wl_display* m_display { nullptr };
    Vector<struct wl_global*> m_seats;
    const char* m_socketName { nullptr };
    int m_eventFD { -1 };
    RefPtr<Thread> m_thread;
    Lock m_tasksLock;
    Vector<Function<void()>> m_tasks WTF_GUARDED_BY_LOCK(m_tasksLock);
    struct wl_resource* m_textInputV1 { nullptr };
    struct wl_resource* m_textInputV3 { nullptr };
    Lock m_textInputV3Lock;
    Vector<UTF8CString> m_textInputV3Requests WTF_GUARDED_BY_LOCK(m_textInputV3Lock);
    uint32_t m_textInputV3Serial WTF_GUARDED_BY_LOCK(m_textInputV3Lock) { 0 };
};

static void waitForAvailableInputDevices(WPEDisplay* display, WPEAvailableInputDevices expected)
{
    bool timedOut = false;
    auto timeoutID = g_timeout_add_seconds(5, [](gpointer data) -> gboolean {
        *static_cast<bool*>(data) = true;
        return G_SOURCE_REMOVE;
    }, &timedOut);
    while (wpe_display_get_available_input_devices(display) != expected && !timedOut)
        g_main_context_iteration(nullptr, TRUE);
    if (!timedOut)
        g_source_remove(timeoutID);
    g_assert_cmpuint(wpe_display_get_available_input_devices(display), ==, expected);
}

static void testDisplayWaylandSeatAddedAndRemoved(WPEWaylandPlatformTest* test, gconstpointer)
{
    TestCompositor compositor;
    if (!compositor.socketName()) {
        g_test_skip("Could not create a Wayland socket");
        return;
    }

    GUniqueOutPtr<GError> error;
    g_assert_true(wpe_display_wayland_connect(WPE_DISPLAY_WAYLAND(test->display()), compositor.socketName(), &error.outPtr()));
    g_assert_no_error(error.get());
    g_assert_cmpuint(wpe_display_get_available_input_devices(test->display()), ==, WPE_AVAILABLE_INPUT_DEVICE_NONE);
    g_assert_true(WPE_IS_CLIPBOARD_WAYLAND(wpe_display_get_clipboard(test->display())));

    compositor.addSeat(WL_SEAT_CAPABILITY_TOUCH);
    waitForAvailableInputDevices(test->display(), WPE_AVAILABLE_INPUT_DEVICE_TOUCHSCREEN);

    compositor.removeFirstSeat();
    waitForAvailableInputDevices(test->display(), WPE_AVAILABLE_INPUT_DEVICE_NONE);

    compositor.addSeat(WL_SEAT_CAPABILITY_TOUCH);
    waitForAvailableInputDevices(test->display(), WPE_AVAILABLE_INPUT_DEVICE_TOUCHSCREEN);

    compositor.addSeat(WL_SEAT_CAPABILITY_POINTER);
    compositor.removeFirstSeat();
    waitForAvailableInputDevices(test->display(), WPE_AVAILABLE_INPUT_DEVICE_MOUSE);
}

static void testDisplayWaylandInputMethodContextV1Reset(WPEWaylandPlatformTest* test, gconstpointer)
{
    TestCompositor compositor;
    if (!compositor.socketName()) {
        g_test_skip("Could not create a Wayland socket");
        return;
    }
    compositor.addTextInputManagerV1();

    GUniqueOutPtr<GError> error;
    g_assert_true(wpe_display_wayland_connect(WPE_DISPLAY_WAYLAND(test->display()), compositor.socketName(), &error.outPtr()));
    g_assert_no_error(error.get());

    auto* settings = wpe_display_get_settings(test->display());
    wpe_settings_set_boolean(settings, WPE_SETTING_CREATE_VIEWS_WITH_A_TOPLEVEL, FALSE, WPE_SETTINGS_SOURCE_APPLICATION, &error.outPtr());
    g_assert_no_error(error.get());
    GRefPtr<WPEView> view = adoptGRef(wpe_view_new(test->display()));
    GRefPtr<WPEInputMethodContext> context = adoptGRef(wpe_input_method_context_new(view.get()));
    g_assert_nonnull(context.get());
    g_assert_cmpstr(G_OBJECT_TYPE_NAME(context.get()), ==, "WPEIMContextWaylandV1");

    // Resetting a context that is not focused must not crash.
    wpe_input_method_context_reset(context.get());
}

// Spins the main loop, which sends the client's requests and handles the compositor's events, until the condition
// holds. It polls because the compositor's state changes on its own thread.
static void waitUntil(const Function<bool()>& condition)
{
    auto timeout = MonotonicTime::now() + 4_s;
    while (!condition()) {
        g_assert_true(MonotonicTime::now() < timeout);
        g_main_context_iteration(nullptr, FALSE);
        sleep(1_ms);
    }
}

static void testDisplayWaylandInputMethodContextV3(WPEWaylandPlatformTest* test, gconstpointer)
{
    TestCompositor compositor;
    if (!compositor.socketName()) {
        g_test_skip("Could not create a Wayland socket");
        return;
    }
    // The display only uses the text-input-v3 manager if a seat exists when it connects.
    compositor.addSeat(0);
    compositor.addTextInputManagerV3();

    GUniqueOutPtr<GError> error;
    g_assert_true(wpe_display_wayland_connect(WPE_DISPLAY_WAYLAND(test->display()), compositor.socketName(), &error.outPtr()));
    g_assert_no_error(error.get());

    auto* settings = wpe_display_get_settings(test->display());
    wpe_settings_set_boolean(settings, WPE_SETTING_CREATE_VIEWS_WITH_A_TOPLEVEL, FALSE, WPE_SETTINGS_SOURCE_APPLICATION, &error.outPtr());
    g_assert_no_error(error.get());
    GRefPtr<WPEView> view = adoptGRef(wpe_view_new(test->display()));
    GRefPtr<WPEInputMethodContext> context = adoptGRef(wpe_input_method_context_new(view.get()));
    g_assert_nonnull(context.get());
    g_assert_cmpstr(G_OBJECT_TYPE_NAME(context.get()), ==, "WPEIMContextWaylandV3");

    unsigned preeditChangedCount = 0;
    g_signal_connect(context.get(), "preedit-changed", G_CALLBACK(+[](WPEInputMethodContext*, unsigned* count) {
        ++*count;
    }), &preeditChangedCount);
    GUniquePtr<char> committed;
    g_signal_connect(context.get(), "committed", G_CALLBACK(+[](WPEInputMethodContext*, const char* text, GUniquePtr<char>* committed) {
        committed->reset(g_strdup(text));
    }), &committed);

    // A view without a toplevel has no surface, and enter needs one.
    auto* surface = wl_compositor_create_surface(wpe_display_wayland_get_wl_compositor(WPE_DISPLAY_WAYLAND(test->display())));
    wpe_input_method_context_set_surrounding(context.get(), "ab", 2, 2, 2);
    wpe_input_method_context_focus_in(context.get());
    g_assert_cmpuint(compositor.textInputV3Serial(), ==, 0);

    // Enabling commits twice: Mutter shows its on-screen keyboard only on a second enable.
    compositor.sendTextInputV3Enter(wl_proxy_get_id(reinterpret_cast<struct wl_proxy*>(surface)));
    waitUntil([&] {
        return compositor.textInputV3Serial() == 2;
    });
    auto requests = compositor.textInputV3Requests();
    g_assert_cmpuint(requests.size(), >=, 4);
    g_assert_cmpstr(requests[0].legacyCStringPointer(), ==, "enable");
    g_assert_cmpstr(requests[1].legacyCStringPointer(), ==, "set_surrounding_text(ab, 2, 2)");
    g_assert_cmpstr(requests.last().legacyCStringPointer(), ==, "commit");
    compositor.clearTextInputV3Requests();

    compositor.sendTextInputV3PreeditString("ka", 2, 2);
    compositor.sendTextInputV3Done();
    // Applying the pre-edit makes the client send its state again, with a commit.
    waitUntil([&] {
        return preeditChangedCount == 1 && compositor.textInputV3Serial() == 3;
    });
    GUniqueOutPtr<char> preedit;
    wpe_input_method_context_get_preedit_string(context.get(), &preedit.outPtr(), nullptr, nullptr);
    g_assert_cmpstr(preedit.get(), ==, "ka");

    compositor.sendTextInputV3CommitString("か");
    compositor.sendTextInputV3Done();
    waitUntil([&] {
        return !!committed;
    });
    g_assert_cmpstr(committed.get(), ==, "か");

    wpe_input_method_context_focus_out(context.get());
    waitUntil([&] {
        return compositor.textInputV3Requests().containsIf([](const UTF8CString& request) {
            return !g_strcmp0(request.legacyCStringPointer(), "disable");
        });
    });

    wl_surface_destroy(surface);
}

struct SurroundingDeletion {
    int offset { 0 };
    unsigned count { 0 };
    unsigned emissions { 0 };
};

static void surroundingDeleted(WPEInputMethodContext*, int offset, unsigned count, SurroundingDeletion* deletion)
{
    deletion->offset = offset;
    deletion->count = count;
    deletion->emissions++;
}

static void testDisplayWaylandInputMethodContextV1DeleteSurrounding(WPEWaylandPlatformTest* test, gconstpointer)
{
    TestCompositor compositor;
    if (!compositor.socketName()) {
        g_test_skip("Could not create a Wayland socket");
        return;
    }
    compositor.addTextInputManagerV1();

    GUniqueOutPtr<GError> error;
    g_assert_true(wpe_display_wayland_connect(WPE_DISPLAY_WAYLAND(test->display()), compositor.socketName(), &error.outPtr()));
    g_assert_no_error(error.get());

    auto* settings = wpe_display_get_settings(test->display());
    wpe_settings_set_boolean(settings, WPE_SETTING_CREATE_VIEWS_WITH_A_TOPLEVEL, FALSE, WPE_SETTINGS_SOURCE_APPLICATION, &error.outPtr());
    g_assert_no_error(error.get());
    GRefPtr<WPEView> view = adoptGRef(wpe_view_new(test->display()));
    GRefPtr<WPEInputMethodContext> context = adoptGRef(wpe_input_method_context_new(view.get()));
    g_assert_cmpstr(G_OBJECT_TYPE_NAME(context.get()), ==, "WPEIMContextWaylandV1");

    SurroundingDeletion deletionInBytes;
    g_signal_connect(context.get(), "delete-surrounding-bytes", G_CALLBACK(surroundingDeleted), &deletionInBytes);
    SurroundingDeletion deletionInCodeUnits;
    g_signal_connect(context.get(), "delete-surrounding", G_CALLBACK(surroundingDeleted), &deletionInCodeUnits);
    GUniquePtr<char> committed;
    g_signal_connect(context.get(), "committed", G_CALLBACK(+[](WPEInputMethodContext*, const char* text, GUniquePtr<char>* committed) {
        committed->reset(g_strdup(text));
    }), &committed);

    // Without a seat the context is not activated, but it is the current one and gets the events. It has sent no
    // state, so its serial is 0.
    wpe_input_method_context_set_surrounding(context.get(), "aé", 3, 3, 3);
    wpe_input_method_context_focus_in(context.get());

    // The protocol counts in bytes, and "é" is two. The context passes the bytes on: it does not convert them with
    // its own copy of the text, which may be old.
    compositor.sendTextInputV1DeleteSurroundingTextAndCommitString(-2, 2, 0, "x");
    waitUntil([&] {
        return !!committed;
    });
    g_assert_cmpstr(committed.get(), ==, "x");
    g_assert_cmpuint(deletionInBytes.emissions, ==, 1);
    g_assert_cmpint(deletionInBytes.offset, ==, -2);
    g_assert_cmpuint(deletionInBytes.count, ==, 2);
    g_assert_cmpuint(deletionInCodeUnits.emissions, ==, 0);

    wpe_input_method_context_focus_out(context.get());
}

static void testDisplayWaylandInputMethodContextV1Preedit(WPEWaylandPlatformTest* test, gconstpointer)
{
    TestCompositor compositor;
    if (!compositor.socketName()) {
        g_test_skip("Could not create a Wayland socket");
        return;
    }
    compositor.addTextInputManagerV1();

    GUniqueOutPtr<GError> error;
    g_assert_true(wpe_display_wayland_connect(WPE_DISPLAY_WAYLAND(test->display()), compositor.socketName(), &error.outPtr()));
    g_assert_no_error(error.get());

    auto* settings = wpe_display_get_settings(test->display());
    wpe_settings_set_boolean(settings, WPE_SETTING_CREATE_VIEWS_WITH_A_TOPLEVEL, FALSE, WPE_SETTINGS_SOURCE_APPLICATION, &error.outPtr());
    g_assert_no_error(error.get());
    GRefPtr<WPEView> view = adoptGRef(wpe_view_new(test->display()));
    GRefPtr<WPEInputMethodContext> context = adoptGRef(wpe_input_method_context_new(view.get()));
    g_assert_cmpstr(G_OBJECT_TYPE_NAME(context.get()), ==, "WPEIMContextWaylandV1");

    unsigned preeditChangedCount = 0;
    g_signal_connect(context.get(), "preedit-changed", G_CALLBACK(+[](WPEInputMethodContext*, unsigned* count) {
        ++*count;
    }), &preeditChangedCount);

    // Without a seat the context is not activated, but it is the current one and gets the events. It has sent no
    // state, so its serial is 0.
    wpe_input_method_context_focus_in(context.get());

    // The protocol counts in bytes: "😀" is four and "é" two, so the characters start at bytes 0, 4, 6 and 10. The
    // context gives code points. An underline from inside "é" to inside the second emoji grows to both.
    compositor.sendTextInputV1PreeditString("😀é😀a", 10, {
        { 4, 2, ZWP_TEXT_INPUT_V1_PREEDIT_STYLE_INCORRECT },
        { 5, 3, ZWP_TEXT_INPUT_V1_PREEDIT_STYLE_UNDERLINE },
    });
    waitUntil([&] {
        return preeditChangedCount == 1;
    });
    GUniqueOutPtr<char> preedit;
    GList* underlines = nullptr;
    guint cursorOffset = 0;
    wpe_input_method_context_get_preedit_string(context.get(), &preedit.outPtr(), &underlines, &cursorOffset);
    g_assert_cmpstr(preedit.get(), ==, "😀é😀a");
    g_assert_cmpuint(cursorOffset, ==, 3);
    g_assert_cmpuint(g_list_length(underlines), ==, 2);
    auto* underline = static_cast<WPEInputMethodUnderline*>(g_list_nth_data(underlines, 0));
    g_assert_cmpuint(wpe_input_method_underline_get_start_offset(underline), ==, 1);
    g_assert_cmpuint(wpe_input_method_underline_get_end_offset(underline), ==, 2);
    // The style's colour is kept: red for an incorrect word, the default black for a plain underline.
    const auto* color = wpe_input_method_underline_get_color(underline);
    g_assert_cmpfloat(color->red, ==, 1.);
    g_assert_cmpfloat(color->green, ==, 0.);
    g_assert_cmpfloat(color->blue, ==, 0.);
    underline = static_cast<WPEInputMethodUnderline*>(g_list_nth_data(underlines, 1));
    g_assert_cmpuint(wpe_input_method_underline_get_start_offset(underline), ==, 1);
    g_assert_cmpuint(wpe_input_method_underline_get_end_offset(underline), ==, 3);
    color = wpe_input_method_underline_get_color(underline);
    g_assert_cmpfloat(color->red, ==, 0.);
    g_assert_cmpfloat(color->green, ==, 0.);
    g_assert_cmpfloat(color->blue, ==, 0.);
    g_list_free_full(underlines, reinterpret_cast<GDestroyNotify>(wpe_input_method_underline_free));

    // A cursor inside a character moves after it.
    compositor.sendTextInputV1PreeditString("😀a", 2, { });
    waitUntil([&] {
        return preeditChangedCount == 2;
    });
    wpe_input_method_context_get_preedit_string(context.get(), nullptr, nullptr, &cursorOffset);
    g_assert_cmpuint(cursorOffset, ==, 1);

    // A negative cursor is not shown: it is at the end of the pre-edit.
    compositor.sendTextInputV1PreeditString("😀a", -1, { });
    waitUntil([&] {
        return preeditChangedCount == 3;
    });
    wpe_input_method_context_get_preedit_string(context.get(), nullptr, nullptr, &cursorOffset);
    g_assert_cmpuint(cursorOffset, ==, 2);

    wpe_input_method_context_focus_out(context.get());
}

static void testDisplayWaylandInputMethodContextV1StaleSerial(WPEWaylandPlatformTest* test, gconstpointer)
{
    TestCompositor compositor;
    if (!compositor.socketName()) {
        g_test_skip("Could not create a Wayland socket");
        return;
    }
    compositor.addTextInputManagerV1();

    GUniqueOutPtr<GError> error;
    g_assert_true(wpe_display_wayland_connect(WPE_DISPLAY_WAYLAND(test->display()), compositor.socketName(), &error.outPtr()));
    g_assert_no_error(error.get());

    auto* settings = wpe_display_get_settings(test->display());
    wpe_settings_set_boolean(settings, WPE_SETTING_CREATE_VIEWS_WITH_A_TOPLEVEL, FALSE, WPE_SETTINGS_SOURCE_APPLICATION, &error.outPtr());
    g_assert_no_error(error.get());
    GRefPtr<WPEView> view = adoptGRef(wpe_view_new(test->display()));
    GRefPtr<WPEInputMethodContext> context = adoptGRef(wpe_input_method_context_new(view.get()));
    g_assert_cmpstr(G_OBJECT_TYPE_NAME(context.get()), ==, "WPEIMContextWaylandV1");

    unsigned preeditStartedCount = 0;
    g_signal_connect(context.get(), "preedit-started", G_CALLBACK(+[](WPEInputMethodContext*, unsigned* count) {
        ++*count;
    }), &preeditStartedCount);
    unsigned preeditChangedCount = 0;
    g_signal_connect(context.get(), "preedit-changed", G_CALLBACK(+[](WPEInputMethodContext*, unsigned* count) {
        ++*count;
    }), &preeditChangedCount);
    SurroundingDeletion deletion;
    g_signal_connect(context.get(), "delete-surrounding-bytes", G_CALLBACK(surroundingDeleted), &deletion);
    // Like the web view, send the text expected after a commit at once, while the event is handled. Each one commits
    // the state, so the serial goes up in the middle of a burst.
    String committed;
    g_signal_connect(context.get(), "committed", G_CALLBACK(+[](WPEInputMethodContext* context, const char* text, String* committed) {
        *committed = makeString(*committed, String::fromUTF8(text));
        auto utf8 = makeUTF8CString(*committed);
        auto bytes = byteCast<char>(utf8.span());
        wpe_input_method_context_set_surrounding(context, bytes.data(), bytes.size(), bytes.size(), bytes.size());
    }), &committed);

    // Without a seat the context is not activated, but it is the current one and gets the events. It has sent no
    // state, so its serial is 0.
    wpe_input_method_context_focus_in(context.get());

    // A pre-edit after a commit, in the same burst: the commit's state makes the serial 1, and the pre-edit, sent with
    // 0, is still applied. It came with no cursor, so the cursor is at its end.
    compositor.sendTextInputV1Events([](struct wl_resource* textInput) {
        zwp_text_input_v1_send_commit_string(textInput, 0, "x");
        zwp_text_input_v1_send_preedit_string(textInput, 0, "yz", "");
    });
    waitUntil([&] {
        return preeditChangedCount == 1;
    });
    g_assert_true(committed == "x"_s);
    GUniqueOutPtr<char> preedit;
    guint cursorOffset = 0;
    wpe_input_method_context_get_preedit_string(context.get(), &preedit.outPtr(), nullptr, &cursorOffset);
    g_assert_cmpstr(preedit.get(), ==, "yz");
    g_assert_cmpuint(cursorOffset, ==, 2);

    // Two commits in one burst, both sent with 1: the serial is 3 after them.
    compositor.sendTextInputV1Events([](struct wl_resource* textInput) {
        zwp_text_input_v1_send_commit_string(textInput, 1, "a");
        zwp_text_input_v1_send_commit_string(textInput, 1, "b");
    });
    waitUntil([&] {
        return committed == "xab"_s;
    });
    g_assert_cmpuint(preeditChangedCount, ==, 2);

    // A reset commits the state with serial 4. Events sent before the input method saw it are dropped, with the
    // deletion, the styling and the cursor sent for them; the next pre-edit has none of them.
    wpe_input_method_context_reset(context.get());
    compositor.sendTextInputV1Events([](struct wl_resource* textInput) {
        zwp_text_input_v1_send_delete_surrounding_text(textInput, -1, 1);
        zwp_text_input_v1_send_commit_string(textInput, 3, "c");
        zwp_text_input_v1_send_preedit_styling(textInput, 0, 1, ZWP_TEXT_INPUT_V1_PREEDIT_STYLE_INCORRECT);
        zwp_text_input_v1_send_preedit_cursor(textInput, 0);
        zwp_text_input_v1_send_preedit_string(textInput, 3, "old", "");
        zwp_text_input_v1_send_preedit_string(textInput, 4, "new", "");
    });
    waitUntil([&] {
        return preeditChangedCount == 3;
    });
    GList* underlines = nullptr;
    wpe_input_method_context_get_preedit_string(context.get(), &preedit.outPtr(), &underlines, &cursorOffset);
    g_assert_cmpstr(preedit.get(), ==, "new");
    g_assert_null(underlines);
    g_assert_cmpuint(cursorOffset, ==, 3);

    // A commit at the current serial ends the pre-edit. The dropped commit and its deletion were not applied.
    compositor.sendTextInputV1Events([](struct wl_resource* textInput) {
        zwp_text_input_v1_send_commit_string(textInput, 4, "d");
    });
    waitUntil([&] {
        return committed == "xabd"_s;
    });
    g_assert_cmpuint(preeditChangedCount, ==, 4);
    g_assert_cmpuint(deletion.emissions, ==, 0);
    g_assert_cmpuint(preeditStartedCount, ==, 2);

    // A reset drops an open pre-edit (serial 5 after the commit's state, 6 after the reset). A commit sent before the
    // input method saw the reset is dropped, and the next pre-edit starts a new composition.
    compositor.sendTextInputV1Events([](struct wl_resource* textInput) {
        zwp_text_input_v1_send_preedit_string(textInput, 5, "p", "");
    });
    waitUntil([&] {
        return preeditChangedCount == 5;
    });
    g_assert_cmpuint(preeditStartedCount, ==, 3);
    wpe_input_method_context_reset(context.get());
    compositor.sendTextInputV1Events([](struct wl_resource* textInput) {
        zwp_text_input_v1_send_commit_string(textInput, 5, "e");
        zwp_text_input_v1_send_preedit_string(textInput, 6, "q", "");
    });
    waitUntil([&] {
        return preeditChangedCount == 6;
    });
    g_assert_cmpuint(preeditStartedCount, ==, 4);
    g_assert_true(committed == "xabd"_s);

    wpe_input_method_context_focus_out(context.get());
}

static void testDisplayWaylandInputMethodContextV3DeleteSurrounding(WPEWaylandPlatformTest* test, gconstpointer)
{
    TestCompositor compositor;
    if (!compositor.socketName()) {
        g_test_skip("Could not create a Wayland socket");
        return;
    }
    compositor.addSeat(0);
    compositor.addTextInputManagerV3();

    GUniqueOutPtr<GError> error;
    g_assert_true(wpe_display_wayland_connect(WPE_DISPLAY_WAYLAND(test->display()), compositor.socketName(), &error.outPtr()));
    g_assert_no_error(error.get());

    auto* settings = wpe_display_get_settings(test->display());
    wpe_settings_set_boolean(settings, WPE_SETTING_CREATE_VIEWS_WITH_A_TOPLEVEL, FALSE, WPE_SETTINGS_SOURCE_APPLICATION, &error.outPtr());
    g_assert_no_error(error.get());
    GRefPtr<WPEView> view = adoptGRef(wpe_view_new(test->display()));
    GRefPtr<WPEInputMethodContext> context = adoptGRef(wpe_input_method_context_new(view.get()));
    g_assert_cmpstr(G_OBJECT_TYPE_NAME(context.get()), ==, "WPEIMContextWaylandV3");

    SurroundingDeletion deletionInBytes;
    g_signal_connect(context.get(), "delete-surrounding-bytes", G_CALLBACK(surroundingDeleted), &deletionInBytes);
    SurroundingDeletion deletionInCodeUnits;
    g_signal_connect(context.get(), "delete-surrounding", G_CALLBACK(surroundingDeleted), &deletionInCodeUnits);
    GUniquePtr<char> committed;
    g_signal_connect(context.get(), "committed", G_CALLBACK(+[](WPEInputMethodContext*, const char* text, GUniquePtr<char>* committed) {
        committed->reset(g_strdup(text));
    }), &committed);

    auto* surface = wl_compositor_create_surface(wpe_display_wayland_get_wl_compositor(WPE_DISPLAY_WAYLAND(test->display())));
    wpe_input_method_context_set_surrounding(context.get(), "aéb", 4, 3, 3);
    wpe_input_method_context_focus_in(context.get());
    compositor.sendTextInputV3Enter(wl_proxy_get_id(reinterpret_cast<struct wl_proxy*>(surface)));
    waitUntil([&] {
        return compositor.textInputV3Serial() == 2;
    });

    // The protocol counts in bytes, and "é" is two. The context passes the bytes on.
    compositor.sendTextInputV3DeleteSurroundingText(2, 0);
    compositor.sendTextInputV3Done();
    waitUntil([&] {
        return deletionInBytes.emissions == 1;
    });
    g_assert_cmpint(deletionInBytes.offset, ==, -2);
    g_assert_cmpuint(deletionInBytes.count, ==, 2);

    // A deletion that only has text after the cursor is dropped too when its done is older than the last enable (both
    // commits of the focus in enable). The commit that follows shows that the done was handled.
    compositor.sendTextInputV3DeleteSurroundingText(0, 1);
    compositor.sendTextInputV3Done(1);
    compositor.sendTextInputV3CommitString("x");
    compositor.sendTextInputV3Done();
    waitUntil([&] {
        return !!committed;
    });
    g_assert_cmpuint(deletionInBytes.emissions, ==, 1);

    // Applying the commit made the client send its state again.
    waitUntil([&] {
        return compositor.textInputV3Serial() == 3;
    });
    compositor.sendTextInputV3DeleteSurroundingText(0, 1);
    compositor.sendTextInputV3Done();
    waitUntil([&] {
        return deletionInBytes.emissions == 2;
    });
    g_assert_cmpint(deletionInBytes.offset, ==, 0);
    g_assert_cmpuint(deletionInBytes.count, ==, 1);
    g_assert_cmpuint(deletionInCodeUnits.emissions, ==, 0);

    wpe_input_method_context_focus_out(context.get());
    wl_surface_destroy(surface);
}

static bool hasTextInputV3Request(const Vector<UTF8CString>& requests, const char* name)
{
    return requests.containsIf([&](const UTF8CString& request) {
        return !g_strcmp0(request.legacyCStringPointer(), name);
    });
}

static void testDisplayWaylandInputMethodContextV3Reset(WPEWaylandPlatformTest* test, gconstpointer)
{
    TestCompositor compositor;
    if (!compositor.socketName()) {
        g_test_skip("Could not create a Wayland socket");
        return;
    }
    compositor.addSeat(0);
    compositor.addTextInputManagerV3();

    GUniqueOutPtr<GError> error;
    g_assert_true(wpe_display_wayland_connect(WPE_DISPLAY_WAYLAND(test->display()), compositor.socketName(), &error.outPtr()));
    g_assert_no_error(error.get());

    auto* settings = wpe_display_get_settings(test->display());
    wpe_settings_set_boolean(settings, WPE_SETTING_CREATE_VIEWS_WITH_A_TOPLEVEL, FALSE, WPE_SETTINGS_SOURCE_APPLICATION, &error.outPtr());
    g_assert_no_error(error.get());
    GRefPtr<WPEView> view = adoptGRef(wpe_view_new(test->display()));
    GRefPtr<WPEInputMethodContext> context = adoptGRef(wpe_input_method_context_new(view.get()));
    g_assert_cmpstr(G_OBJECT_TYPE_NAME(context.get()), ==, "WPEIMContextWaylandV3");

    unsigned preeditChangedCount = 0;
    g_signal_connect(context.get(), "preedit-changed", G_CALLBACK(+[](WPEInputMethodContext*, unsigned* count) {
        ++*count;
    }), &preeditChangedCount);
    GUniquePtr<char> committed;
    g_signal_connect(context.get(), "committed", G_CALLBACK(+[](WPEInputMethodContext*, const char* text, GUniquePtr<char>* committed) {
        committed->reset(g_strdup(text));
    }), &committed);

    auto* surface = wl_compositor_create_surface(wpe_display_wayland_get_wl_compositor(WPE_DISPLAY_WAYLAND(test->display())));
    wpe_input_method_context_set_surrounding(context.get(), "ab", 2, 2, 2);
    wpe_input_method_context_focus_in(context.get());
    compositor.sendTextInputV3Enter(wl_proxy_get_id(reinterpret_cast<struct wl_proxy*>(surface)));
    waitUntil([&] {
        return compositor.textInputV3Serial() == 2;
    });
    compositor.clearTextInputV3Requests();

    // Without a pre-edit, a reset only sends the state again.
    wpe_input_method_context_reset(context.get());
    waitUntil([&] {
        return compositor.textInputV3Serial() == 3;
    });
    auto requests = compositor.textInputV3Requests();
    g_assert_false(hasTextInputV3Request(requests, "disable"));
    g_assert_false(hasTextInputV3Request(requests, "enable"));
    g_assert_cmpstr(requests.last().legacyCStringPointer(), ==, "commit");

    compositor.sendTextInputV3PreeditString("ka", 2, 2);
    compositor.sendTextInputV3Done();
    waitUntil([&] {
        return preeditChangedCount == 1 && compositor.textInputV3Serial() == 4;
    });
    compositor.clearTextInputV3Requests();

    // With a pre-edit, sending the state again doesn't make the input method drop it. The reset disables and enables
    // the text input, which resets the input method's state, and enables it only once, so it doesn't ask for the
    // onscreen keyboard.
    wpe_input_method_context_reset(context.get());
    waitUntil([&] {
        return compositor.textInputV3Serial() == 6;
    });
    requests = compositor.textInputV3Requests();
    g_assert_cmpuint(requests.size(), >=, 4);
    g_assert_cmpstr(requests[0].legacyCStringPointer(), ==, "disable");
    g_assert_cmpstr(requests[1].legacyCStringPointer(), ==, "commit");
    g_assert_cmpstr(requests[2].legacyCStringPointer(), ==, "enable");
    g_assert_cmpstr(requests.last().legacyCStringPointer(), ==, "commit");
    g_assert_cmpuint(std::ranges::count_if(requests, [](const UTF8CString& request) {
        return !g_strcmp0(request.legacyCStringPointer(), "enable");
    }), ==, 1);

    // The caller has already dropped its pre-edit, so the context drops its own without signals.
    GUniqueOutPtr<char> preedit;
    wpe_input_method_context_get_preedit_string(context.get(), &preedit.outPtr(), nullptr, nullptr);
    g_assert_cmpstr(preedit.get(), ==, "");
    g_assert_cmpuint(preeditChangedCount, ==, 1);

    // GNOME Shell commits the open preedit when the text input is disabled. That text belongs to the composition the
    // reset ended, so commits are ignored for a short time. Applying the commit makes the client send its state again.
    compositor.sendTextInputV3CommitString("ka");
    compositor.sendTextInputV3Done();
    waitUntil([&] {
        return compositor.textInputV3Serial() == 7;
    });
    g_assert_null(committed.get());

    sleep(100_ms);
    compositor.sendTextInputV3CommitString("か");
    compositor.sendTextInputV3Done();
    waitUntil([&] {
        return !!committed;
    });
    g_assert_cmpstr(committed.get(), ==, "か");

    // The text input lost the focus before the reset, for example because the compositor's leave came before the
    // caller's focus out. The reset still drops the context's pre-edit.
    compositor.sendTextInputV3PreeditString("ka", 2, 2);
    compositor.sendTextInputV3Done();
    waitUntil([&] {
        return preeditChangedCount == 2;
    });
    compositor.clearTextInputV3Requests();
    compositor.sendTextInputV3Leave(wl_proxy_get_id(reinterpret_cast<struct wl_proxy*>(surface)));
    waitUntil([&] {
        return hasTextInputV3Request(compositor.textInputV3Requests(), "disable");
    });
    wpe_input_method_context_reset(context.get());
    GUniqueOutPtr<char> preeditAfterLeave;
    wpe_input_method_context_get_preedit_string(context.get(), &preeditAfterLeave.outPtr(), nullptr, nullptr);
    g_assert_cmpstr(preeditAfterLeave.get(), ==, "");
    g_assert_cmpuint(preeditChangedCount, ==, 2);

    wpe_input_method_context_focus_out(context.get());
    wl_surface_destroy(surface);
}

struct StaleSerialTest {
    WPEInputMethodContext* context { nullptr };
    // Whether applying an edit sends the state at once, as the web view does with the text it predicts.
    bool sendsStateOnEdit { false };
    unsigned preeditChangedCount { 0 };
    GUniquePtr<char> committed;
    SurroundingDeletion deletion;
};

static void sendStateOnEdit(StaleSerialTest* test)
{
    if (test->sendsStateOnEdit)
        wpe_input_method_context_set_surrounding(test->context, "edited", 6, 6, 6);
}

static GUniquePtr<char> currentPreedit(WPEInputMethodContext* context)
{
    GUniqueOutPtr<char> preedit;
    wpe_input_method_context_get_preedit_string(context, &preedit.outPtr(), nullptr, nullptr);
    return GUniquePtr<char>(preedit.release());
}

static void testDisplayWaylandInputMethodContextV3StaleSerial(WPEWaylandPlatformTest* test, gconstpointer)
{
    TestCompositor compositor;
    if (!compositor.socketName()) {
        g_test_skip("Could not create a Wayland socket");
        return;
    }
    compositor.addSeat(0);
    compositor.addTextInputManagerV3();

    GUniqueOutPtr<GError> error;
    g_assert_true(wpe_display_wayland_connect(WPE_DISPLAY_WAYLAND(test->display()), compositor.socketName(), &error.outPtr()));
    g_assert_no_error(error.get());

    auto* settings = wpe_display_get_settings(test->display());
    wpe_settings_set_boolean(settings, WPE_SETTING_CREATE_VIEWS_WITH_A_TOPLEVEL, FALSE, WPE_SETTINGS_SOURCE_APPLICATION, &error.outPtr());
    g_assert_no_error(error.get());
    GRefPtr<WPEView> view = adoptGRef(wpe_view_new(test->display()));
    GRefPtr<WPEInputMethodContext> context = adoptGRef(wpe_input_method_context_new(view.get()));
    g_assert_cmpstr(G_OBJECT_TYPE_NAME(context.get()), ==, "WPEIMContextWaylandV3");

    StaleSerialTest state;
    state.context = context.get();
    g_signal_connect(context.get(), "preedit-changed", G_CALLBACK(+[](WPEInputMethodContext*, StaleSerialTest* state) {
        ++state->preeditChangedCount;
    }), &state);
    g_signal_connect(context.get(), "committed", G_CALLBACK(+[](WPEInputMethodContext*, const char* text, StaleSerialTest* state) {
        state->committed.reset(g_strdup(text));
        sendStateOnEdit(state);
    }), &state);
    g_signal_connect(context.get(), "delete-surrounding-bytes", G_CALLBACK(+[](WPEInputMethodContext* context, int offset, unsigned count, StaleSerialTest* state) {
        surroundingDeleted(context, offset, count, &state->deletion);
        sendStateOnEdit(state);
    }), &state);

    auto* surface = wl_compositor_create_surface(wpe_display_wayland_get_wl_compositor(WPE_DISPLAY_WAYLAND(test->display())));
    wpe_input_method_context_set_surrounding(context.get(), "ab", 2, 2, 2);
    wpe_input_method_context_focus_in(context.get());
    compositor.sendTextInputV3Enter(wl_proxy_get_id(reinterpret_cast<struct wl_proxy*>(surface)));
    waitUntil([&] {
        return compositor.textInputV3Serial() == 2;
    });

    // The client sends its state while the input method is sending changes for the state before.
    wpe_input_method_context_set_surrounding(context.get(), "abc", 3, 3, 3);
    waitUntil([&] {
        return compositor.textInputV3Serial() == 3;
    });
    compositor.clearTextInputV3Requests();

    // A done with an older serial is applied as the protocol asks: the pre-edit, the deletion and the commit.
    compositor.sendTextInputV3PreeditString("ka", 2, 2);
    compositor.sendTextInputV3Done(2);
    waitUntil([&] {
        return state.preeditChangedCount == 1;
    });
    auto preedit = currentPreedit(context.get());
    g_assert_cmpstr(preedit.get(), ==, "ka");

    compositor.sendTextInputV3DeleteSurroundingText(1, 0);
    compositor.sendTextInputV3CommitString("か");
    compositor.sendTextInputV3Done(2);
    waitUntil([&] {
        return !!state.committed;
    });
    g_assert_cmpstr(state.committed.get(), ==, "か");
    g_assert_cmpuint(state.deletion.emissions, ==, 1);
    g_assert_cmpint(state.deletion.offset, ==, -1);
    g_assert_cmpuint(state.deletion.count, ==, 1);
    g_assert_cmpuint(state.preeditChangedCount, ==, 2);

    // Only the state is not sent for an older serial. A done with the current one makes the client send it, once.
    compositor.sendTextInputV3PreeditString("ki", 2, 2);
    compositor.sendTextInputV3Done();
    waitUntil([&] {
        return compositor.textInputV3Serial() == 4;
    });
    g_assert_cmpuint(state.preeditChangedCount, ==, 3);
    g_assert_cmpuint(std::ranges::count_if(compositor.textInputV3Requests(), [](const UTF8CString& request) {
        return !g_strcmp0(request.legacyCStringPointer(), "commit");
    }), ==, 1);

    // The web view sends its state when an edit is applied, so applying one change of a done makes the done's serial
    // older. The changes after it in the same done are applied too: the pre-edit after a commit...
    state.sendsStateOnEdit = true;
    state.committed = nullptr;
    compositor.sendTextInputV3CommitString("き");
    compositor.sendTextInputV3PreeditString("ku", 2, 2);
    compositor.sendTextInputV3Done();
    waitUntil([&] {
        return !!state.committed;
    });
    g_assert_cmpstr(state.committed.get(), ==, "き");
    g_assert_cmpuint(state.preeditChangedCount, ==, 4);
    preedit = currentPreedit(context.get());
    g_assert_cmpstr(preedit.get(), ==, "ku");

    // ...and the commit after a deletion.
    waitUntil([&] {
        return compositor.textInputV3Serial() == 5;
    });
    state.committed = nullptr;
    compositor.sendTextInputV3DeleteSurroundingText(1, 0);
    compositor.sendTextInputV3CommitString("x");
    compositor.sendTextInputV3Done();
    waitUntil([&] {
        return state.deletion.emissions == 2;
    });
    g_assert_cmpstr(state.committed.get(), ==, "x");
    state.sendsStateOnEdit = false;

    // A done older than the last enable or disable was sent for a previous enablement: a reset disables and enables
    // the text input while there is a pre-edit, and the pre-edit and the deletion sent before it are dropped.
    waitUntil([&] {
        return compositor.textInputV3Serial() == 7;
    });
    compositor.sendTextInputV3PreeditString("ka", 2, 2);
    compositor.sendTextInputV3Done();
    waitUntil([&] {
        return compositor.textInputV3Serial() == 8;
    });
    wpe_input_method_context_reset(context.get());
    waitUntil([&] {
        return compositor.textInputV3Serial() == 10;
    });
    unsigned preeditChangedCountAfterReset = state.preeditChangedCount;
    compositor.sendTextInputV3PreeditString("ke", 2, 2);
    compositor.sendTextInputV3DeleteSurroundingText(1, 0);
    compositor.sendTextInputV3Done(9);
    compositor.sendTextInputV3PreeditString("ko", 2, 2);
    compositor.sendTextInputV3Done();
    waitUntil([&] {
        return state.preeditChangedCount > preeditChangedCountAfterReset;
    });
    preedit = currentPreedit(context.get());
    g_assert_cmpstr(preedit.get(), ==, "ko");
    g_assert_cmpuint(state.preeditChangedCount, ==, preeditChangedCountAfterReset + 1);
    g_assert_cmpuint(state.deletion.emissions, ==, 2);

    wpe_input_method_context_focus_out(context.get());
    wl_surface_destroy(surface);
}

static void testDisplayWaylandCreateView(WPEWaylandPlatformTest* test, gconstpointer)
{
    connectOrSkipIfNotUnderWayland();

    GRefPtr<WPEView> view1 = adoptGRef(wpe_view_new(test->display()));
    g_assert_true(WPE_IS_VIEW_WAYLAND(view1.get()));
    test->assertObjectIsDeletedWhenTestFinishes(view1.get());
    g_assert_true(wpe_view_get_display(view1.get()) == test->display());
    auto* toplevel = wpe_view_get_toplevel(view1.get());
    g_assert_true(WPE_IS_TOPLEVEL_WAYLAND(toplevel));
    test->assertObjectIsDeletedWhenTestFinishes(toplevel);
    g_assert_cmpuint(wpe_toplevel_get_max_views(toplevel), ==, 1);

    auto* settings = wpe_display_get_settings(test->display());
    GUniqueOutPtr<GError> error;
    wpe_settings_set_boolean(settings, WPE_SETTING_CREATE_VIEWS_WITH_A_TOPLEVEL, FALSE, WPE_SETTINGS_SOURCE_APPLICATION, &error.outPtr());
    g_assert_no_error(error.get());
    GRefPtr<WPEView> view2 = adoptGRef(wpe_view_new(test->display()));
    g_assert_true(WPE_IS_VIEW_WAYLAND(view2.get()));
    test->assertObjectIsDeletedWhenTestFinishes(view2.get());
    g_assert_true(wpe_view_get_display(view2.get()) == test->display());
    g_assert_null(wpe_view_get_toplevel(view2.get()));
}

void beforeAll()
{
    WPEWaylandPlatformTest::add("DisplayWayland", "connect", testDisplayWaylandConnect);
    WPEWaylandPlatformTest::add("DisplayWayland", "egl-display", testDisplayWaylandEGLDisplay);
    WPEWaylandPlatformTest::add("DisplayWayland", "keymap", testDisplayWaylandKeymap);
    WPEWaylandPlatformTest::add("DisplayWayland", "screens", testDisplayWaylandScreens);
    WPEWaylandPlatformTest::add("DisplayWayland", "available-input-devices", testDisplayWaylandAvailableInputDevices);
    WPEWaylandPlatformTest::add("DisplayWayland", "create-view", testDisplayWaylandCreateView);
    WPEWaylandPlatformTest::add("DisplayWayland", "seat-added-and-removed", testDisplayWaylandSeatAddedAndRemoved);
    WPEWaylandPlatformTest::add("DisplayWayland", "input-method-context-v1-reset", testDisplayWaylandInputMethodContextV1Reset);
    WPEWaylandPlatformTest::add("DisplayWayland", "input-method-context-v1-delete-surrounding", testDisplayWaylandInputMethodContextV1DeleteSurrounding);
    WPEWaylandPlatformTest::add("DisplayWayland", "input-method-context-v1-preedit", testDisplayWaylandInputMethodContextV1Preedit);
    WPEWaylandPlatformTest::add("DisplayWayland", "input-method-context-v1-stale-serial", testDisplayWaylandInputMethodContextV1StaleSerial);
    WPEWaylandPlatformTest::add("DisplayWayland", "input-method-context-v3", testDisplayWaylandInputMethodContextV3);
    WPEWaylandPlatformTest::add("DisplayWayland", "input-method-context-v3-delete-surrounding", testDisplayWaylandInputMethodContextV3DeleteSurrounding);
    WPEWaylandPlatformTest::add("DisplayWayland", "input-method-context-v3-reset", testDisplayWaylandInputMethodContextV3Reset);
    WPEWaylandPlatformTest::add("DisplayWayland", "input-method-context-v3-stale-serial", testDisplayWaylandInputMethodContextV3StaleSerial);
}

void afterAll()
{
}

} // namespace TestWebKitAPI
