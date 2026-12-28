"""Linux tool window for the local Studio assistant. GTK stays in the tool process."""

import os
import sys
from urllib.parse import urlsplit


def set_x11_parent(surface, parent):
    from ctypes import CDLL, c_char_p, c_int, c_ulong, c_void_p

    xlib = CDLL("libX11.so.6")
    xlib.XOpenDisplay.argtypes = [c_char_p]
    xlib.XOpenDisplay.restype = c_void_p
    xlib.XSetTransientForHint.argtypes = [c_void_p, c_ulong, c_ulong]
    xlib.XSetTransientForHint.restype = c_int
    xlib.XCloseDisplay.argtypes = [c_void_p]
    display = xlib.XOpenDisplay(None)
    if not display:
        return False
    try:
        surface.get_display().sync()
        return bool(xlib.XSetTransientForHint(display, surface.get_xid(), int(parent)))
    finally:
        xlib.XCloseDisplay(display)


def open_window(url, server, token, backend, parent):
    try:
        import gi

        gi.require_version("Gtk", "4.0")
        gi.require_version("Gdk", "4.0")
        gi.require_version("WebKit", "6.0")
        gi.require_version("GdkWayland" if backend == "wayland" else "GdkX11", "4.0")
        os.environ["GDK_BACKEND"] = backend
        from gi.repository import Gdk, GLib, Gtk, WebKit

        if backend == "wayland":
            from gi.repository import GdkWayland
        else:
            from gi.repository import GdkX11
        GLib.set_prgname("org.libsimple.Studio.Assistant")
        Gtk.init()
        if not Gdk.Display.get_default():
            return False
        settings = Gtk.Settings.get_default()
        if settings.find_property("gtk-interface-color-scheme"):
            scheme = Gtk.InterfaceColorScheme
            settings.set_property(
                "gtk-interface-color-scheme",
                scheme.DARK if server.agent.dark else scheme.LIGHT,
            )
        else:
            settings.set_property(
                "gtk-application-prefer-dark-theme", server.agent.dark
            )
        window = Gtk.Window(title="Studio 助手", default_width=950, default_height=660)
        window.realize()
        surface = window.get_surface()
        if backend == "wayland":
            if not isinstance(
                surface, GdkWayland.WaylandToplevel
            ) or not surface.set_transient_for_exported(parent):
                window.destroy()
                return False
        else:
            if not isinstance(surface, GdkX11.X11Surface) or not set_x11_parent(
                surface, parent
            ):
                window.destroy()
                return False
        view = WebKit.WebView(network_session=WebKit.NetworkSession.new_ephemeral())
        # A software-only compositor can otherwise present an entirely white web view.
        view.get_settings().set_hardware_acceleration_policy(
            WebKit.HardwareAccelerationPolicy.NEVER
        )
        window.set_child(view)
    except (ImportError, ValueError, AttributeError, OSError) as error:
        print("Studio 助手将使用默认浏览器", type(error).__name__, file=sys.stderr)
        return False

    loop = GLib.MainLoop()
    origin = urlsplit(url)

    def navigation(view, decision, kind):
        if kind == WebKit.PolicyDecisionType.RESPONSE:
            return False
        target = urlsplit(decision.get_navigation_action().get_request().get_uri())
        if kind == WebKit.PolicyDecisionType.NEW_WINDOW_ACTION or (
            target.scheme,
            target.netloc,
            target.path,
        ) != (origin.scheme, origin.netloc, origin.path):
            decision.ignore()
            return True
        return False

    def deny_permission(view, request):
        request.deny()
        return True

    def present(activation):
        if activation and backend == "wayland":
            surface.set_startup_id(activation)
        window.present()
        if backend == "wayland":
            surface.set_application_id("org.libsimple.Studio.Assistant")
        return False

    def serve(*_):
        server.handle_request()
        return True

    def close(*_):
        loop.quit()
        return False

    view.connect("decide-policy", navigation)
    view.connect("permission-request", deny_permission)
    view.connect("create", lambda *_: None)
    window.connect("close-request", close)
    server.focus = lambda activation: GLib.idle_add(present, activation)
    GLib.io_add_watch(server.fileno(), GLib.IO_IN, serve)
    if os.environ.pop("STUDIO_AGENT_OWNER_PIPE", ""):
        GLib.io_add_watch(sys.stdin, GLib.IO_HUP | GLib.IO_ERR | GLib.IO_IN, close)
    present(token)
    view.load_uri(url)
    loop.run()
    window.destroy()
    return True
