/*
 * Copyright (C) 2018 Igalia S.L.
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library. If not, see <http://www.gnu.org/licenses/>.
 */

#include "config.h"
#include "BubblewrapLauncher.h"

#if ENABLE(BUBBLEWRAP_SANDBOX)

#include "XDGDBusProxy.h"
#include <fcntl.h>
#include <glib.h>
#include <seccomp.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <wtf/FileSystem.h>
#include <wtf/NeverDestroyed.h>
#include <wtf/UUID.h>
#include <wtf/UniStdExtras.h>
#include <wtf/glib/Application.h>
#include <wtf/glib/GLibExtras.h>
#include <wtf/glib/GRefPtr.h>
#include <wtf/glib/GSpanExtras.h>
#include <wtf/glib/GUniquePtr.h>
#include <wtf/glib/Sandbox.h>
#include <wtf/text/MakeString.h>
#include <wtf/text/UTF8CStringView.h>

#if PLATFORM(GTK)
#include "Display.h"
#endif

#if !defined(MFD_ALLOW_SEALING) && HAVE(LINUX_MEMFD_H)
#include <linux/memfd.h>
#endif

#include "Syscalls.h"

#if !defined(MFD_ALLOW_SEALING) && HAVE(LINUX_MEMFD_H)

// These defines were added in glibc 2.27, the same release that added memfd_create.
// But the kernel added all of this in Linux 3.17. So it's totally safe for us to
// depend on, as long as we define it all ourselves. Remove this once we depend on
// glibc 2.27.

#define F_ADD_SEALS 1033
#define F_GET_SEALS 1034

#define F_SEAL_SEAL   0x0001
#define F_SEAL_SHRINK 0x0002
#define F_SEAL_GROW   0x0004
#define F_SEAL_WRITE  0x0008

static int memfd_create(const char* name, unsigned flags)
{
    return syscall(__NR_memfd_create, name, flags);
}
#endif // #if !defined(MFD_ALLOW_SEALING) && HAVE(LINUX_MEMFD_H)

#if PLATFORM(GTK)
#define BASE_DIRECTORY "webkitgtk"
#elif PLATFORM(WPE)
#define BASE_DIRECTORY "wpe"
#endif

namespace WebKit {
using namespace WebCore;

static bool remoteInspectorEnabled()
{
    static int enabled = -1;

    if (enabled == -1) {
        const char* env = g_getenv("WEBKIT_INSPECTOR_SERVER");
        enabled = env && *env;
    }

    return enabled;
}

static int createSealedMemFdWithData(const char* name, std::span<const char8_t> data)
{
    int fd = memfd_create(name, MFD_ALLOW_SEALING);
    if (fd == -1) {
        g_warning("memfd_create failed: %s", g_strerror(errno));
        return -1;
    }

    ssize_t bytesWritten = write(fd, data.data(), data.size());
    if (bytesWritten < 0) {
        g_warning("Writing args to memfd failed: %s", g_strerror(errno));
        close(fd);
        return -1;
    }

    if (static_cast<size_t>(bytesWritten) != data.size()) {
        g_warning("Failed to write all args to memfd");
        close(fd);
        return -1;
    }

    if (lseek(fd, 0, SEEK_SET) == -1) {
        g_warning("lseek failed: %s", g_strerror(errno));
        close(fd);
        return -1;
    }

    if (fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL) == -1) {
        g_warning("Failed to seal memfd: %s", g_strerror(errno));
        close(fd);
        return -1;
    }

    return fd;
}

int argumentsToFileDescriptor(const Vector<UTF8CString>& args, const char* name)
{
    Vector<char8_t> buffer;
    for (const auto& arg : args)
        buffer.append(arg.spanIncludingNullTerminator());

    int memfd = createSealedMemFdWithData(name, buffer.span());
    if (memfd == -1)
        g_error("Failed to write memfd");

    return memfd;
}

static void createBwrapInfo(GSubprocessLauncher* launcher, Vector<UTF8CString>& args, const char* instanceID)
{
    // This is the hardcoded path expected in xdg-desktop-portal's xdp_app_info_load_bwrap_info() used
    // by xdp_app_info_map_pids() for the Realtime portal.
    GUniquePtr<char> instancePath(g_build_filename(g_get_user_runtime_dir(), ".flatpak", instanceID, nullptr));
    GUniquePtr<char> bwrapInfoPath(g_build_filename(instancePath.get(), "bwrapinfo.json", nullptr));

    if (g_mkdir_with_parents(instancePath.get(), 0700) == -1) {
        g_warning("Failed to create '%s': %s", instancePath.get(), g_strerror(errno));
        return;
    }

    int bwrapInfoFD = open(bwrapInfoPath.get(), O_CREAT | O_RDWR | O_TRUNC, 0644);
    if (bwrapInfoFD == -1) {
        g_warning("Failed to create '%s': %s", bwrapInfoPath.get(), g_strerror(errno));
        return;
    }

    g_subprocess_launcher_take_fd(launcher, bwrapInfoFD, bwrapInfoFD);
    args.appendList<UTF8CString>({ "--info-fd"_s, makeUTF8CString(String::number(bwrapInfoFD)) });
}

static int createFlatpakInfo(const char* instanceID)
{
    static NeverDestroyed<GUniquePtr<char>> data;
    static size_t size;

    if (!data.get()) {
        GUniquePtr<GKeyFile> keyFile(g_key_file_new());
        g_key_file_set_string(keyFile.get(), "Application", "name", WTF::applicationID().legacyCStringPointer());
        g_key_file_set_string(keyFile.get(), "Instance", "instance-id", instanceID);

        if (remoteInspectorEnabled())
            g_key_file_set_string(keyFile.get(), "Context", "shared", "network;");

        data->reset(g_key_file_to_data(keyFile.get(), &size, nullptr));
    }

    return createSealedMemFdWithData("flatpak-info", byteCast<char8_t>(unsafeMakeSpan(data->get(), size)));
}

enum class BindFlags {
    ReadOnly,
    ReadWrite,
    Device,
};

static void bindSymlinksRealPath(Vector<UTF8CString>& args, const String& path, const ASCIILiteral bindOption = "--ro-bind"_s)
{
    String realPath = FileSystem::realPath(path.impl());
    if (path != realPath) {
        auto rpath = makeUTF8CString(realPath);
        args.appendList<UTF8CString>({ bindOption, rpath, rpath });
    }
}

static void bindIfExists(Vector<UTF8CString>& args, const UTF8CStringView& path, BindFlags bindFlags = BindFlags::ReadOnly)
{
    if (path.isEmpty())
        return;

    const ASCIILiteral bindType = [&] () {
        switch (bindFlags) {
        case BindFlags::Device:
            return "--dev-bind-try"_s;
        case BindFlags::ReadOnly:
            return "--ro-bind-try"_s;
        default:
            return "--bind-try"_s;
        }
    }();

    // Canonicalize the source path, otherwise a symbolic link could
    // point to a location outside of the namespace.
    bindSymlinksRealPath(args, path.span(), bindType);

    // As /etc is exposed wholesale, do not layer extraneous bind
    // directives on top, which could fail in the presence of symbolic
    // links.
    if (!startsWith(path.span(), "/etc/"_s)) {
        UTF8CString pathString { path.span() };
        args.appendList<UTF8CString>({ bindType, pathString, pathString });
    }
}

static void bindIfExists(Vector<UTF8CString>& args, const char* path, BindFlags bindFlags = BindFlags::ReadOnly)
{
    bindIfExists(args, UTF8CStringView::unsafeFromUTF8(path), bindFlags);
}

static void bindDBusSession(Vector<UTF8CString>& args, XDGDBusProxy& dbusProxy, bool allowPortals)
{
    auto dbusSessionProxyPath = dbusProxy.dbusSessionProxy(BASE_DIRECTORY, allowPortals ? XDGDBusProxy::AllowPortals::Yes : XDGDBusProxy::AllowPortals::No);
    if (!dbusSessionProxyPath)
        return;

    auto sandboxedSessionBusPath = FileSystem::pathByAppendingComponent(String { sandboxedUserRuntimeDirectory() }, "bus"_s);
    args.appendList<UTF8CString>({
        "--ro-bind"_s, *dbusSessionProxyPath, makeUTF8CString(sandboxedSessionBusPath),
        "--setenv"_s, "DBUS_SESSION_BUS_ADDRESS"_s, makeUTF8CString("unix:path="_s, sandboxedSessionBusPath)
    });
}

#if PLATFORM(X11)
static void bindX11(Vector<UTF8CString>& args)
{
    auto display = String::fromUTF8(g_getenv("DISPLAY"));
    if (!display.isNull() && display[0] == ':' && isASCIIDigit(display[1])) {
        auto displayNumberEnd = display.find([](char16_t c) {
            return !isASCIIDigit(c);
        }, 1);
        auto displayString = display.substring(1, displayNumberEnd - 1);
        auto x11File = makeString("/tmp/.X11-unix/X"_s, displayString);
        bindIfExists(args, makeUTF8CString(x11File), BindFlags::ReadWrite);
    }

    const char* xauth = g_getenv("XAUTHORITY");
    if (!xauth) {
        const char* homeDir = g_get_home_dir();
        GUniquePtr<char> xauthFile(g_build_filename(homeDir, ".Xauthority", nullptr));
        bindIfExists(args, xauthFile.get());
    } else
        bindIfExists(args, xauth);
}
#endif

#if PLATFORM(WAYLAND)
static void bindWayland(Vector<UTF8CString>& args)
{
    const char* display = g_getenv("WAYLAND_DISPLAY");
    if (!display)
        display = "wayland-0";

    const char* runtimeDir = g_get_user_runtime_dir();
    GUniquePtr<char> waylandRuntimeFile(g_build_filename(runtimeDir, display, nullptr));
    bindIfExists(args, waylandRuntimeFile.get(), BindFlags::ReadWrite);
}
#endif

static void bindPulse(Vector<UTF8CString>& args)
{
    // FIXME: The server can be defined in config files we'd have to parse.
    // They can also be set as X11 props but that is getting a bit ridiculous.
    const char* pulseServer = g_getenv("PULSE_SERVER");
    if (pulseServer) {
        auto pulseServerString = UTF8CStringView::unsafeFromUTF8(pulseServer);
        if (startsWith(pulseServerString.span(), "unix:"_s))
            bindIfExists(args, UTF8CStringView::fromUTF8(pulseServerString.spanIncludingNullTerminator().subspan(5)), BindFlags::ReadWrite);
        // else it uses tcp
    } else {
        const char* runtimeDir = g_get_user_runtime_dir();
        GUniquePtr<char> pulseRuntimeDir(g_build_filename(runtimeDir, "pulse", nullptr));
        bindIfExists(args, pulseRuntimeDir.get(), BindFlags::ReadWrite);
    }

    const char* pulseConfig = g_getenv("PULSE_CLIENTCONFIG");
    if (pulseConfig)
        bindIfExists(args, pulseConfig);

    const char* configDir = g_get_user_config_dir();
    GUniquePtr<char> pulseConfigDir(g_build_filename(configDir, "pulse", nullptr));
    bindIfExists(args, pulseConfigDir.get());

    const char* homeDir = g_get_home_dir();
    GUniquePtr<char> pulseHomeConfigDir(g_build_filename(homeDir, ".pulse", nullptr));
    GUniquePtr<char> asoundHomeConfigDir(g_build_filename(homeDir, ".asoundrc", nullptr));
    bindIfExists(args, pulseHomeConfigDir.get());
    bindIfExists(args, asoundHomeConfigDir.get());

    // Pulseaudio service ran as system daemon, allows multi-user setups
    bindIfExists(args, "/run/pulse", BindFlags::ReadWrite);

    // This is the ultimate fallback to raw ALSA
    bindIfExists(args, "/dev/snd", BindFlags::Device);
}

static void bindSndio(Vector<UTF8CString>& args)
{
    bindIfExists(args, "/tmp/sndio", BindFlags::ReadWrite);

    GUniquePtr<char> sndioUidDir(g_strdup_printf("/tmp/sndio-%d", getuid()));
    bindIfExists(args, sndioUidDir.get(), BindFlags::ReadWrite);

    const char* homeDir = g_get_home_dir();
    GUniquePtr<char> sndioHomeDir(g_build_filename(homeDir, ".sndio", nullptr));
    bindIfExists(args, sndioHomeDir.get(), BindFlags::ReadWrite);
}

static void bindFonts(Vector<UTF8CString>& args)
{
    const char* configDir = g_get_user_config_dir();
    const char* homeDir = g_get_home_dir();
    const char* dataDir = g_get_user_data_dir();
    const char* cacheDir = g_get_user_cache_dir();
    const char* const * dataDirs = g_get_system_data_dirs();

    // Configs can include custom dirs but then we have to parse them...
    GUniquePtr<char> fontConfig(g_build_filename(configDir, "fontconfig", nullptr));
    GUniquePtr<char> fontConfigHome(g_build_filename(homeDir, ".fontconfig", nullptr));
    GUniquePtr<char> fontCache(g_build_filename(cacheDir, "fontconfig", nullptr));
    GUniquePtr<char> fontHomeConfig(g_build_filename(homeDir, ".fonts.conf", nullptr));
    GUniquePtr<char> fontHomeConfigDir(g_build_filename(configDir, ".fonts.conf.d", nullptr));
    GUniquePtr<char> fontData(g_build_filename(dataDir, "fonts", nullptr));
    GUniquePtr<char> fontHomeData(g_build_filename(homeDir, ".fonts", nullptr));
    bindIfExists(args, fontConfig.get());
    bindIfExists(args, fontConfigHome.get());
    bindIfExists(args, fontCache.get(), BindFlags::ReadWrite);
    bindIfExists(args, fontHomeConfig.get());
    bindIfExists(args, fontHomeConfigDir.get());
    bindIfExists(args, fontData.get());
    bindIfExists(args, fontHomeData.get());
    for (const auto* dataDir : span(dataDirs)) {
        GUniquePtr<char> fontDataDir(g_build_filename(dataDir, "fonts", nullptr));
        bindIfExists(args, fontDataDir.get());
    }
    bindIfExists(args, "/var/cache/fontconfig"); // Used by Debian.
}

#if USE(LIBHYPHEN)
static void bindHyphenationDictionaries(Vector<UTF8CString>& args)
{
    GUniquePtr<char> userHyphenDir(g_build_filename(g_get_user_data_dir(), "hyphen", nullptr));
    bindIfExists(args, userHyphenDir.get());
    for (const auto* dataDir : span(g_get_system_data_dirs())) {
        GUniquePtr<char> hyphenDir(g_build_filename(dataDir, "hyphen", nullptr));
        bindIfExists(args, hyphenDir.get());
    }
}
#endif

#if PLATFORM(GTK)
static void bindGtkData(Vector<UTF8CString>& args)
{
    const char* configDir = g_get_user_config_dir();
    const char* dataDir = g_get_user_data_dir();
    const char* homeDir = g_get_home_dir();

    GUniquePtr<char> gtkConfig(g_build_filename(configDir, "gtk-3.0", nullptr));
    GUniquePtr<char> themeData(g_build_filename(dataDir, "themes", nullptr));
    GUniquePtr<char> themeHomeData(g_build_filename(homeDir, ".themes", nullptr));
    GUniquePtr<char> iconHomeData(g_build_filename(homeDir, ".icons", nullptr));
    bindIfExists(args, gtkConfig.get());
    bindIfExists(args, themeData.get());
    bindIfExists(args, themeHomeData.get());
    bindIfExists(args, iconHomeData.get());
}
#endif

#if USE(ATSPI)
static void bindA11y(Vector<UTF8CString>& args, XDGDBusProxy& dbusProxy, const String& accessibilityBusAddress, const String& accessibilityBusName, const String& sandboxedAccessibilityBusAddress)
{
    auto accessibilityProxyPath = dbusProxy.accessibilityProxy(BASE_DIRECTORY, accessibilityBusAddress, accessibilityBusName);
    if (!accessibilityProxyPath)
        return;

    ASSERT(sandboxedAccessibilityBusAddress.startsWith("unix:path="_s));
    auto sandboxedAccessibilityBusPath = makeUTF8CString(sandboxedAccessibilityBusAddress.substring(strlen("unix:path=")));
    args.appendList<UTF8CString>({
        "--ro-bind"_s, *accessibilityProxyPath, sandboxedAccessibilityBusPath,
        "--setenv"_s, "AT_SPI_BUS_ADDRESS"_s, makeUTF8CString(sandboxedAccessibilityBusAddress),
    });
}
#endif

static bool bindPathVar(Vector<UTF8CString>& args, const char* varname)
{
    const char* pathValue = g_getenv(varname);
    if (!pathValue)
        return false;

    GUniquePtr<char*> splitPaths(g_strsplit(pathValue, ":", -1));
    for (const auto* path : span(splitPaths))
        bindIfExists(args, path);

    return true;
}

static const char* environmentVariableValue(const char* name, const char* defaultValue)
{
    const char* value = g_getenv(name);
    return value ? value : defaultValue;
}

static void bindGStreamerData(Vector<UTF8CString>& args)
{
    if (!bindPathVar(args, "GST_PLUGIN_PATH_1_0"))
        bindPathVar(args, "GST_PLUGIN_PATH");

    if (!bindPathVar(args, "GST_PLUGIN_SYSTEM_PATH_1_0"))
        bindPathVar(args, "GST_PLUGIN_SYSTEM_PATH");

    // The plugin scanner needs write permissions in the parent directory of GST_REGISTRY in order to
    // write the registry file.
    GUniquePtr<char> defaultRegistryPath(g_build_filename(g_get_user_cache_dir(), "gstreamer-1.0", nullptr));
    const char* registryPath = environmentVariableValue("GST_REGISTRY", defaultRegistryPath.get());
    auto registryDir = FileSystem::parentPath(FileSystem::stringFromFileSystemRepresentation(registryPath));
    bindIfExists(args, makeUTF8CString(registryDir), BindFlags::ReadWrite);

    bindPathVar(args, "GST_PRESET_PATH");

    // GST_DEBUG_FILE points to an absolute file path, so we need write permissions for its parent directory.
    if (const char* debugFilePath = g_getenv("GST_DEBUG_FILE")) {
        auto parentDir = FileSystem::parentPath(FileSystem::stringFromFileSystemRepresentation(debugFilePath));
        bindIfExists(args, makeUTF8CString(parentDir), BindFlags::ReadWrite);
    }

    // GST_DEBUG_DUMP_DOT_DIR might not exist when the application starts, so we need write
    // permissions for its parent directory.
    if (const char* dotDir = g_getenv("GST_DEBUG_DUMP_DOT_DIR")) {
        auto parentDir = FileSystem::parentPath(FileSystem::stringFromFileSystemRepresentation(dotDir));
        bindIfExists(args, makeUTF8CString(parentDir), BindFlags::ReadWrite);
    }

    // /usr/lib is already added so this is only required for other dirs.
    const char* scannerPath = environmentVariableValue("GST_PLUGIN_SCANNER", "/usr/libexec/gstreamer-1.0/gst-plugin-scanner");
    const char* installPluginsHelperPath = environmentVariableValue("GST_INSTALL_PLUGINS_HELPER", "/usr/libexec/gstreamer-1.0/gst-install-plugins-helper");
    const char* ptpHelperPath = environmentVariableValue("GST_PTP_HELPER", "/usr/libexec/gstreamer-1.0/gst-ptp-helper");

    // Workaround for UsrMerge systems, where /lib64 on host is a symlink and bwrap doesn't handle this.
    // See also https://gitlab.freedesktop.org/gstreamer/gstreamer/-/issues/2877#note_2042004
    bindIfExists(args, "/lib64/../libexec/gstreamer-1.0/gst-plugin-scanner");
    bindIfExists(args, "/lib64/../libexec/gstreamer-1.0/gst-ptp-helper");

    bindIfExists(args, scannerPath);
    bindIfExists(args, installPluginsHelperPath);
    bindIfExists(args, ptpHelperPath);

    // Since GStreamer 1.28.0 software video decoders are likely to use a udmabuf allocator, so
    // allow access to the corresponding device in the sandbox. Note: We are in the UIProcess so a
    // runtime GStreamer version check is not wanted here.
    args.appendList({ "--dev-bind-try"_s, "/dev/udmabuf"_s, "/dev/udmabuf"_s });
}

static void bindOpenGL(Vector<UTF8CString>& args)
{
    args.appendList({
        "--dev-bind-try"_s, "/dev/dri"_s, "/dev/dri"_s,
        // Mali
        "--dev-bind-try"_s, "/dev/mali"_s, "/dev/mali"_s,
        "--dev-bind-try"_s, "/dev/mali0"_s, "/dev/mali0"_s,
        "--dev-bind-try"_s, "/dev/umplock"_s, "/dev/umplock"_s,
        // Nvidia
        "--dev-bind-try"_s, "/dev/nvidiactl"_s, "/dev/nvidiactl"_s,
        "--dev-bind-try"_s, "/dev/nvidia0"_s, "/dev/nvidia0"_s,
        "--dev-bind-try"_s, "/dev/nvidia"_s, "/dev/nvidia"_s,
        // Adreno
        "--dev-bind-try"_s, "/dev/kgsl-3d0"_s, "/dev/kgsl-3d0"_s,
        "--dev-bind-try"_s, "/dev/ion"_s, "/dev/ion"_s,
        // WSL2 (Mesa d3d12)
        "--dev-bind-try"_s, "/dev/dxg"_s, "/dev/dxg"_s,
#if PLATFORM(WPE)
        "--dev-bind-try"_s, "/dev/fb0"_s, "/dev/fb0"_s,
        "--dev-bind-try"_s, "/dev/fb1"_s, "/dev/fb1"_s,
#endif
    });
}

static void bindV4l(Vector<UTF8CString>& args)
{
    args.appendList({
        "--dev-bind-try"_s, "/dev/v4l"_s, "/dev/v4l"_s,
    });

    for (StringView fileName : FileSystem::listDirectory("/dev"_si)) {
        bool isV4LNode = [&] () {
            static constexpr std::array<ASCIILiteral, 3> nodeNames = { "video"_s, "media"_s, "v4l-subdev"_s };
            for (const auto& nodeName : nodeNames) {
                if (fileName.startsWith(nodeName) && fileName.substring(nodeName.length()).containsOnly<isASCIIDigit>())
                    return true;
            }
            return false;
        }();

        if (!isV4LNode)
            continue;

        auto path = makeUTF8CString(FileSystem::pathByAppendingComponent("/dev"_s, fileName));
        args.appendList<UTF8CString>({
            "--dev-bind-try"_s, path, path,
        });
    }
}

static bool enableDebugPermissions()
{
    static int enabled = -1;

    if (enabled == -1) {
        const char* env = g_getenv("WEBKIT_ENABLE_DEBUG_PERMISSIONS_IN_SANDBOX");
        enabled = !g_strcmp0(env, "1");
    }

    return enabled;
}

// Translate a libseccomp error code into an error message. libseccomp
// mostly returns negative errno values such as -ENOMEM, but some
// standard errno values are used for non-standard purposes where their
// strerror() would be misleading.
static const char* seccompStrerror(int negativeErrno)
{
    RELEASE_ASSERT_WITH_MESSAGE(negativeErrno < 0, "Non-negative error value from libseccomp?");
    RELEASE_ASSERT_WITH_MESSAGE(negativeErrno > INT_MIN, "Out of range error value from libseccomp?");

    switch (negativeErrno) {
    case -EDOM:
        return "Architecture-specific failure";
    case -EFAULT:
        return "Internal libseccomp failure (unknown syscall?)";
    case -ECANCELED:
        return "System failure beyond the control of libseccomp";
    }

    // e.g. -ENOMEM: the result of strerror() is good enough
    return g_strerror(-negativeErrno);
}

static int setupSeccomp()
{
    // NOTE: This is shared code (flatpak-run.c - LGPLv2.1+)
    // There are today a number of different Linux container
    // implementations. That will likely continue for long into the
    // future. But we can still try to share code, and it's important
    // to do so because it affects what library and application writers
    // can do, and we should support code portability between different
    // container tools.
    //
    // This syscall block list is copied from linux-user-chroot, which was in turn
    // clearly influenced by the Sandstorm.io block list.
    //
    // If you make any changes here, I suggest sending the changes along
    // to other sandbox maintainers. Using the libseccomp list is also
    // an appropriate venue:
    // https://groups.google.com/forum/#!topic/libseccomp
    //
    // A non-exhaustive list of links to container tooling that might
    // want to share this block list:
    //
    //  https://github.com/sandstorm-io/sandstorm
    //    in src/sandstorm/supervisor.c++
    //  http://cgit.freedesktop.org/xdg-app/xdg-app/
    //    in common/flatpak-run.c
    //  https://git.gnome.org/browse/linux-user-chroot
    //    in src/setup-seccomp.c
    //
    // Other useful resources:
    // https://github.com/systemd/systemd/blob/HEAD/src/shared/seccomp-util.c
    // https://github.com/moby/moby/blob/HEAD/profiles/seccomp/default.json

#if defined(__s390__) || defined(__s390x__) || defined(__CRIS__)
    // Architectures with CONFIG_CLONE_BACKWARDS2: the child stack
    // and flags arguments are reversed so the flags come second.
    struct scmp_arg_cmp cloneArg = SCMP_A1(SCMP_CMP_MASKED_EQ, CLONE_NEWUSER, CLONE_NEWUSER);
#else
    // Normally the flags come first.
    struct scmp_arg_cmp cloneArg = SCMP_A0(SCMP_CMP_MASKED_EQ, CLONE_NEWUSER, CLONE_NEWUSER);
#endif

    struct scmp_arg_cmp tiocstiArg = SCMP_A1(SCMP_CMP_MASKED_EQ, 0xFFFFFFFFu, TIOCSTI);
    struct scmp_arg_cmp tioclinuxArg = SCMP_A1(SCMP_CMP_MASKED_EQ, 0xFFFFFFFFu, TIOCLINUX);
    struct {
        int scall;
        int errnum;
        struct scmp_arg_cmp* arg;
    } syscallBlockList[] = {
        // Block dmesg
        { SCMP_SYS(syslog), EPERM, nullptr },
        // Useless old syscall.
        { SCMP_SYS(uselib), EPERM, nullptr },
        // Don't allow disabling accounting.
        { SCMP_SYS(acct), EPERM, nullptr },
        // 16-bit code is unnecessary in the sandbox, and modify_ldt is a
        // historic source of interesting information leaks.
        { SCMP_SYS(modify_ldt), EPERM, nullptr },
        // Don't allow reading current quota use.
        { SCMP_SYS(quotactl), EPERM, nullptr },

        // Don't allow access to the kernel keyring.
        { SCMP_SYS(add_key), EPERM, nullptr },
        { SCMP_SYS(keyctl), EPERM, nullptr },
        { SCMP_SYS(request_key), EPERM, nullptr },

        // Scary VM/NUMA ops 
        { SCMP_SYS(move_pages), EPERM, nullptr },
        { SCMP_SYS(mbind), EPERM, nullptr },
        { SCMP_SYS(get_mempolicy), EPERM, nullptr },
        { SCMP_SYS(set_mempolicy), EPERM, nullptr },
        { SCMP_SYS(migrate_pages), EPERM, nullptr },

        // Don't allow subnamespace setups:
        { SCMP_SYS(unshare), EPERM, nullptr },
        { SCMP_SYS(setns), EPERM, nullptr },
        { SCMP_SYS(mount), EPERM, nullptr },
        { SCMP_SYS(umount), EPERM, nullptr },
        { SCMP_SYS(umount2), EPERM, nullptr },
        { SCMP_SYS(pivot_root), EPERM, nullptr },
        { SCMP_SYS(chroot), EPERM, nullptr },
        { SCMP_SYS(clone), EPERM, &cloneArg },

        // Don't allow faking input to the controlling tty (CVE-2017-5226)
        { SCMP_SYS(ioctl), EPERM, &tiocstiArg },
        // In the unlikely event that the controlling tty is a Linux virtual
        // console (/dev/tty2 or similar), copy/paste operations have an effect
        // similar to TIOCSTI (CVE-2023-28100).
        { SCMP_SYS(ioctl), EPERM, &tioclinuxArg },

        // seccomp can't look into clone3()'s struct clone_args to check whether
        // the flags are OK, so we have no choice but to block clone3().
        // Return ENOSYS so user-space will fall back to clone().
        // (GHSA-67h7-w3jq-vh4q; see also https://github.com/moby/moby/commit/9f6b562d)
        { SCMP_SYS(clone3), ENOSYS, nullptr },

        // New mount manipulation APIs can also change our VFS. There's no
        // legitimate reason to do these in the sandbox, so block all of them
        // rather than thinking about which ones might be dangerous.
        // (GHSA-67h7-w3jq-vh4q)
        { SCMP_SYS(open_tree), ENOSYS, nullptr },
        { SCMP_SYS(move_mount), ENOSYS, nullptr },
        { SCMP_SYS(fsopen), ENOSYS, nullptr },
        { SCMP_SYS(fsconfig), ENOSYS, nullptr },
        { SCMP_SYS(fsmount), ENOSYS, nullptr },
        { SCMP_SYS(fspick), ENOSYS, nullptr },
        { SCMP_SYS(mount_setattr), ENOSYS, nullptr },
    };

    struct {
        int scall;
        int errnum;
        struct scmp_arg_cmp* arg;
    } nonDebugSyscallBlockList[] = {
        // Profiling operations; we expect these to be done by tools from outside
        // the sandbox. In particular perf has been the source of many CVEs.
        { SCMP_SYS(perf_event_open), EPERM, nullptr },
        // Don't allow you to switch to bsd emulation or whatnot.
        { SCMP_SYS(personality), EPERM, nullptr },
        { SCMP_SYS(ptrace), EPERM, nullptr }
    };

    scmp_filter_ctx seccomp = seccomp_init(SCMP_ACT_ALLOW);
    if (!seccomp)
        g_error("Failed to init seccomp");

    for (auto& rule : syscallBlockList) {
        int r;
        if (rule.arg)
            r = seccomp_rule_add(seccomp, SCMP_ACT_ERRNO(rule.errnum), rule.scall, 1, *rule.arg);
        else
            r = seccomp_rule_add(seccomp, SCMP_ACT_ERRNO(rule.errnum), rule.scall, 0);
        // EFAULT means "internal libseccomp error", but in practice we get
        // this for syscall numbers added via Syscalls.h (flatpak-syscalls-private.h)
        // when trying to filter them on a non-native architecture, because
        // libseccomp cannot map the syscall number to a name and back to a
        // number for the non-native architecture.
        if (r == -EFAULT)
            g_info("Unable to block syscall %d: syscall not known to libseccomp?", rule.scall);
        else if (r < 0)
            g_error("Failed to block syscall %d: %s", rule.scall, seccompStrerror(r));
    }

    if (!enableDebugPermissions()) {
        for (auto& rule : nonDebugSyscallBlockList) {
            int r;
            if (rule.arg)
                r = seccomp_rule_add(seccomp, SCMP_ACT_ERRNO(rule.errnum), rule.scall, 1, *rule.arg);
            else
                r = seccomp_rule_add(seccomp, SCMP_ACT_ERRNO(rule.errnum), rule.scall, 0);
            if (r == -EFAULT)
                g_info("Unable to block syscall %d: syscall not known to libseccomp?", rule.scall);
            else if (r < 0)
                g_error("Failed to block syscall %d: %s", rule.scall, seccompStrerror(r));
        }
    }

    int tmpfd = memfd_create("seccomp-bpf", 0);
    if (tmpfd == -1)
        g_error("Failed to create memfd: %s", g_strerror(errno));

    if (int r = seccomp_export_bpf(seccomp, tmpfd))
        g_error("Failed to export seccomp bpf: %s", seccompStrerror(r));

    if (lseek(tmpfd, 0, SEEK_SET) < 0)
        g_error("lseek failed: %s", g_strerror(errno));

    seccomp_release(seccomp);
    return tmpfd;
}

static bool shouldUnshareNetwork(ProcessLauncher::ProcessType processType, Vector<char*>& argv)
{
    // gdbserver requires network access for remote debugging.
    if (enableDebugPermissions() && endsWith(UTF8CStringView::unsafeFromUTF8(argv[0]).span(), "gdbserver"_s))
        return false;

    if (remoteInspectorEnabled())
        return false;

    // xdg-dbus-proxy needs access to host abstract sockets to connect to the a11y bus. Secure
    // host services must not use abstract sockets.
    if (processType == ProcessLauncher::ProcessType::DBusProxy)
        return false;

#if PLATFORM(GTK)
    // Also, the web process needs access to host networking if the X server is running over TCP or
    // on a different host's Unix socket; this is likely the case if the first character of DISPLAY
    // is not a colon.
    if (processType == ProcessLauncher::ProcessType::Web && Display::singleton().isX11()) {
        const char* display = g_getenv("DISPLAY");
        if (display && display[0] != ':')
            return false;
    }
#endif

    // Otherwise, only the network process should have network access. If we are the network
    // process, then we are not sandboxed and have already bailed out before this point.
    return true;
}

static std::optional<UTF8CString> directoryContainingDBusSocket(StringView dbusAddressString)
{
    static constexpr auto unixTransportPrefix = "unix:"_s;
    static constexpr auto pathKeyPrefix = "path="_s;

    // A D-Bus address is a ;-separated list of transport:key=value,... entries whose values have
    // every byte outside [-0-9A-Za-z_/.\*] escaped as %xx, so a socket under /run/user/1000@host
    // comes as path=/run/user/1000%40host/bus. The first unix:path= entry is the one bound.
    for (auto entry : dbusAddressString.split(';')) {
        if (!entry.startsWith(unixTransportPrefix))
            continue;

        for (auto keyValue : entry.substring(unixTransportPrefix.length()).split(',')) {
            if (!keyValue.startsWith(pathKeyPrefix))
                continue;

            // Unescape into bytes as GDBus does, which fails for a malformed escape and for %00.
            auto escapedPath = makeUTF8CString(keyValue.substring(pathKeyPrefix.length()));
            GUniquePtr<char> path(g_uri_unescape_segment(UTF8CStringView { escapedPath }.utf8(), nullptr, nullptr));
            // Sandbox arguments are UTF-8, so a socket path that is not cannot be bound.
            if (!path || !*path || !g_utf8_validate(path.get(), -1, nullptr))
                return std::nullopt;

            GRefPtr<GFile> file = gFileNewForPath(UTF8CStringView::unsafeFromUTF8(path.get()));
            GRefPtr<GFile> parent = adoptGRef(g_file_get_parent(file.get()));
            if (!parent)
                return std::nullopt;

            return UTF8CString::unsafeFromUTF8(g_file_peek_path(parent.get()));
        }
    }

    return std::nullopt;
}

static void addExtraPaths(const HashMap<UTF8CString, SandboxPermission>& paths, Vector<UTF8CString>& args)
{
    for (const auto& pathAndPermission : paths) {
        args.appendList<UTF8CString>({
            pathAndPermission.value == SandboxPermission::ReadOnly ? "--ro-bind-try"_s : "--bind-try"_s,
            pathAndPermission.key, pathAndPermission.key
        });
    }
}

GRefPtr<GSubprocess> bubblewrapSpawn(GSubprocessLauncher* launcher, const ProcessLauncher::LaunchOptions& launchOptions, XDGDBusProxy& dbusProxy, Vector<char*>& argv, GError **error)
{
    ASSERT(launcher);

    // For now we are just considering the network process trusted as it
    // requires a lot of access but doesn't execute arbitrary code like
    // the WebProcess where our focus lies.
    if (launchOptions.processType == ProcessLauncher::ProcessType::Network)
        return adoptGRef(g_subprocess_launcher_spawnv(launcher, argv.span().data(), error));

    auto runDir = UTF8CString::unsafeFromUTF8(g_get_user_runtime_dir());
    Vector<UTF8CString> sandboxArgs = {
        "--unshare-uts"_s,

        // We assume /etc has safe permissions.
        // At a later point we can start masking privacy-concerning files.
        "--ro-bind"_s, "/etc"_s, "/etc"_s,
        "--dev"_s, "/dev"_s,
        "--proc"_s, "/proc"_s,
        "--tmpfs"_s, "/tmp"_s,
        "--unsetenv"_s, "TMPDIR"_s,
        "--dir"_s, runDir,
        "--setenv"_s, "XDG_RUNTIME_DIR"_s, runDir,
        "--symlink"_s, "../run"_s, "/var/run"_s,
        "--symlink"_s, "../tmp"_s, "/var/tmp"_s,
        "--ro-bind"_s, "/sys/block"_s, "/sys/block"_s,
        "--ro-bind"_s, "/sys/bus"_s, "/sys/bus"_s,
        "--ro-bind"_s, "/sys/class"_s, "/sys/class"_s,
        "--ro-bind"_s, "/sys/dev"_s, "/sys/dev"_s,
        "--ro-bind"_s, "/sys/devices"_s, "/sys/devices"_s,

        "--ro-bind-try"_s, "/usr/share"_s, "/usr/share"_s,
        "--ro-bind-try"_s, "/usr/local/share"_s, "/usr/local/share"_s,
        "--ro-bind-try"_s, ASCIILiteral { DATADIR }, ASCIILiteral { DATADIR },

        // We only grant access to the libdirs webkit is built with and
        // guess system libdirs. This will always have some edge cases.
        "--ro-bind-try"_s, "/lib"_s, "/lib"_s,
        "--ro-bind-try"_s, "/usr/lib"_s, "/usr/lib"_s,
        "--ro-bind-try"_s, "/usr/local/lib"_s, "/usr/local/lib"_s,
        "--ro-bind-try"_s, ASCIILiteral { LIBDIR }, ASCIILiteral { LIBDIR },
#if defined(WEBKIT_SWIFT_STDLIB_LIBRARY_PATH)
        "--ro-bind-try"_s, ASCIILiteral { WEBKIT_SWIFT_STDLIB_LIBRARY_PATH }, ASCIILiteral { WEBKIT_SWIFT_STDLIB_LIBRARY_PATH },
#endif
#if CPU(ADDRESS64)
        "--ro-bind-try"_s, "/lib64"_s, "/lib64"_s,
        "--ro-bind-try"_s, "/usr/lib64"_s, "/usr/lib64"_s,
        "--ro-bind-try"_s, "/usr/local/lib64"_s, "/usr/local/lib64"_s,
#else
        "--ro-bind-try"_s, "/lib32"_s, "/lib32"_s,
        "--ro-bind-try"_s, "/usr/lib32"_s, "/usr/lib32"_s,
        "--ro-bind-try"_s, "/usr/local/lib32"_s, "/usr/local/lib32"_s,
#endif

        "--ro-bind-try"_s, ASCIILiteral { PKGLIBEXECDIR }, ASCIILiteral { PKGLIBEXECDIR },
    };

    if (enableDebugPermissions()) {
        auto rrOutputDir = makeUTF8CString(FileSystem::pathByAppendingComponent(FileSystem::stringFromFileSystemRepresentation(g_get_user_data_dir()), "rr"_s));

        sandboxArgs.appendList<UTF8CString>({
            // Other binaries are helpful for debugging such as gdbserver.
            "--ro-bind-try"_s, "/bin"_s, "/bin"_s,
            "--ro-bind-try"_s, "/usr/bin"_s, "/usr/bin"_s,
            // rr writes to this directory.
            "--bind-try"_s, rrOutputDir, rrOutputDir,
        });
    } else {
        // In some configurations cross pid namespace debugging has issues.
        sandboxArgs.append("--unshare-pid"_s);
        sandboxArgs.append("--new-session"_s);
    }

    addExtraPaths(launchOptions.extraSandboxPaths, sandboxArgs);

    if (launchOptions.processType == ProcessLauncher::ProcessType::DBusProxy) {
        sandboxArgs.appendList<UTF8CString>({
            "--ro-bind"_s, ASCIILiteral { DBUS_PROXY_EXECUTABLE }, ASCIILiteral { DBUS_PROXY_EXECUTABLE },
            "--bind"_s, sandboxedUserRuntimeDirectory(), sandboxedUserRuntimeDirectory(),
        });

        // xdg-dbus-proxy is trusted, so it's OK to mount the directories that contain the session
        // bus and a11y bus sockets wherever they may be. xdg-dbus-proxy is sandboxed only because
        // we have to mount .flatpak-info in its mount namespace so that portals may use it as a
        // trusted way to get the app ID of the process that is using it.
        if (auto sessionBusDirectory = directoryContainingDBusSocket(String::fromUTF8(g_getenv("DBUS_SESSION_BUS_ADDRESS")))) {
            sandboxArgs.appendList<UTF8CString>({
                "--bind"_s, *sessionBusDirectory, *sessionBusDirectory,
            });
        }

#if USE(ATSPI)
        if (auto a11yBusDirectory = directoryContainingDBusSocket(launchOptions.extraInitializationData.get("accessibilityBusAddress"_s))) {
            sandboxArgs.appendList<UTF8CString>({
                "--bind"_s, *a11yBusDirectory, *a11yBusDirectory,
            });
        }
#endif
    }

    if (shouldUnshareNetwork(launchOptions.processType, argv))
        sandboxArgs.append("--unshare-net"_s);

    // We would have to parse ld config files for more info.
    bindPathVar(sandboxArgs, "LD_LIBRARY_PATH");

    const char* libraryPath = g_getenv("LD_LIBRARY_PATH");
    if (libraryPath && libraryPath[0]) {
        // On distros using a suid bwrap it drops this env var
        // so we have to pass it through to the children.
        sandboxArgs.appendList<UTF8CString>({
            "--setenv"_s, "LD_LIBRARY_PATH"_s, UTF8CString::unsafeFromUTF8(libraryPath),
        });
    }

    bindSymlinksRealPath(sandboxArgs, "/etc/resolv.conf"_s);
    bindSymlinksRealPath(sandboxArgs, "/etc/localtime"_s);

    // xdg-desktop-portal defaults to assuming you are host application with
    // full permissions unless it can identify you as a snap or flatpak.
    // The easiest method is for us to pretend to be a flatpak and if that
    // fails just blocking portals entirely as it just becomes a sandbox escape.
    GUniquePtr<char> instanceID(g_strdup_printf("webkit-%d-%" PRIu64, getpid(), launchOptions.processIdentifier.toUInt64()));
    int flatpakInfoFd = createFlatpakInfo(instanceID.get());
    if (flatpakInfoFd != -1) {
        g_subprocess_launcher_take_fd(launcher, flatpakInfoFd, flatpakInfoFd);
        sandboxArgs.appendList<UTF8CString>({
            "--ro-bind-data"_s, makeUTF8CString(String::number(flatpakInfoFd)), "/.flatpak-info"_s
        });
    }

    bindIfExists(sandboxArgs, "/run/systemd/journal/socket");
    bindIfExists(sandboxArgs, "/run/systemd/journal/stdout");

    createBwrapInfo(launcher, sandboxArgs, instanceID.get());

    if (launchOptions.processType == ProcessLauncher::ProcessType::Web) {
#if PLATFORM(GTK)
#if PLATFORM(WAYLAND)
        if (Display::singleton().isWayland()) {
            bindWayland(sandboxArgs);
            sandboxArgs.append("--unshare-ipc"_s);
        }
#endif
#if PLATFORM(X11)
        if (Display::singleton().isX11())
            bindX11(sandboxArgs);
#endif
#endif

        Vector<String> extraPaths = { "mediaKeysDirectory"_s, "waylandSocket"_s };
        for (const auto& path : extraPaths) {
            auto extraPath = makeUTF8CString(launchOptions.extraInitializationData.get(path));
            if (!extraPath.isEmpty())
                sandboxArgs.appendList<UTF8CString>({ "--bind-try"_s, extraPath, extraPath });
        }

        bindDBusSession(sandboxArgs, dbusProxy, flatpakInfoFd != -1);
        // FIXME: We should move to Pipewire as soon as viable, Pulse doesn't restrict clients atm.
        bindPulse(sandboxArgs);
        bindSndio(sandboxArgs);
        bindFonts(sandboxArgs);
#if USE(LIBHYPHEN)
        bindHyphenationDictionaries(sandboxArgs);
#endif
        bindGStreamerData(sandboxArgs);
        bindOpenGL(sandboxArgs);

        // Although cameras can be managed via the DesktopPortal, we still need v4l2 for video decoding.
        bindV4l(sandboxArgs);

#if USE(ATSPI)
        auto accessibilityBusAddress = launchOptions.extraInitializationData.get("accessibilityBusAddress"_s);
        auto sandboxedAccessibilityBusAddress = launchOptions.extraInitializationData.get("sandboxedAccessibilityBusAddress"_s);
        if (!accessibilityBusAddress.isEmpty() && !sandboxedAccessibilityBusAddress.isEmpty()) {
            auto a11yBusName = launchOptions.extraInitializationData.get<HashTranslatorASCIILiteral>("accessibilityBusName"_s);
            bindA11y(sandboxArgs, dbusProxy, accessibilityBusAddress, a11yBusName, sandboxedAccessibilityBusAddress);
        }
#endif
#if PLATFORM(GTK)
        bindGtkData(sandboxArgs);
#endif
        dbusProxy.launch(launchOptions);
    } else {
        // Only X11 users need this for XShm which is only the Web process.
        sandboxArgs.append("--unshare-ipc"_s);
    }

#if ENABLE(DEVELOPER_MODE)
    const char* execDirectory = g_getenv("WEBKIT_EXEC_PATH");
    if (execDirectory) {
        auto parentDir = FileSystem::parentPath(FileSystem::stringFromFileSystemRepresentation(execDirectory));
        bindIfExists(sandboxArgs, makeUTF8CString(parentDir));
    }

    auto executablePath = FileSystem::currentExecutablePath();
    if (!executablePath.isNull()) {
        // Our executable is `/foo/bar/bin/Process`, we want `/foo/bar` as a usable prefix
        auto parentDir = FileSystem::parentPath(FileSystem::parentPath(FileSystem::stringFromFileSystemRepresentation(executablePath)));
        bindIfExists(sandboxArgs, makeUTF8CString(parentDir));
    }
#endif

    int seccompFd = setupSeccomp();
    g_subprocess_launcher_take_fd(launcher, seccompFd, seccompFd);
    sandboxArgs.appendList<UTF8CString>({ "--seccomp"_s, makeUTF8CString(String::number(seccompFd)) });

    int bwrapFd = argumentsToFileDescriptor(sandboxArgs, "bwrap");
    g_subprocess_launcher_take_fd(launcher, bwrapFd, bwrapFd);

    Vector<UTF8CString> bwrapArgs = {
        ASCIILiteral { BWRAP_EXECUTABLE },
        "--args"_s,
        makeUTF8CString(String::number(bwrapFd)),
        "--"_s,
    };

    Vector<char*> newArgv(bwrapArgs.size() + argv.size());
    size_t i = 0;

    for (auto& arg : bwrapArgs)
        newArgv[i++] = const_cast<char*>(arg.legacyCStringPointer());
    for (auto& arg : argv)
        newArgv[i++] = arg;

    return adoptGRef(g_subprocess_launcher_spawnv(launcher, newArgv.span().data(), error));
}

};

#endif // ENABLE(BUBBLEWRAP_SANDBOX)
