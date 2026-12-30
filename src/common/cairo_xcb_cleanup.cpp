#include <cairo/cairo-xcb.h>
#include <xcb/xcb.h>

#include <mutex>
#include <unordered_map>

namespace {

std::mutex& deviceMapMutex() {
    static std::mutex m;
    return m;
}

std::unordered_map<xcb_connection_t*, cairo_device_t*>& connectionDevices() {
    static std::unordered_map<xcb_connection_t*, cairo_device_t*> m;
    return m;
}

} // namespace

extern "C" {

cairo_surface_t* __real_cairo_xcb_surface_create(xcb_connection_t* connection,
                                                   xcb_drawable_t drawable,
                                                   xcb_visualtype_t* visual,
                                                   int width,
                                                   int height);

void __real_xcb_disconnect(xcb_connection_t* c);

// VSTGUI's X11::RunLoop::Impl::exit() calls xcb_disconnect() without calling
// cairo_device_finish() on the Cairo XCB device created by X11::Frame::DrawHandler.
// Without cairo_device_finish(), libcairo keeps a stale _cairo_xcb_connection_t
// keyed by the freed xcb_connection_t* pointer, causing crashes if a later
// xcb_connect() reuses the same heap address.
cairo_surface_t* __wrap_cairo_xcb_surface_create(xcb_connection_t* connection,
                                                   xcb_drawable_t drawable,
                                                   xcb_visualtype_t* visual,
                                                   int width,
                                                   int height) {
    cairo_surface_t* surface =
        __real_cairo_xcb_surface_create(connection, drawable, visual, width, height);
    if (surface && connection) {
        if (cairo_device_t* device = cairo_surface_get_device(surface)) {
            std::lock_guard<std::mutex> lock(deviceMapMutex());
            auto& map = connectionDevices();
            auto it = map.find(connection);
            if (it == map.end()) {
                map.emplace(connection, cairo_device_reference(device));
            } else if (it->second != device) {
                cairo_device_destroy(it->second);
                it->second = cairo_device_reference(device);
            }
        }
    }
    return surface;
}

void __wrap_xcb_disconnect(xcb_connection_t* c) {
    cairo_device_t* device = nullptr;
    if (c) {
        std::lock_guard<std::mutex> lock(deviceMapMutex());
        auto& map = connectionDevices();
        auto it = map.find(c);
        if (it != map.end()) {
            device = it->second;
            map.erase(it);
        }
    }

    if (device) {
        // Must finish while the xcb_connection_t is still valid, before xcb_disconnect() frees it.
        cairo_device_finish(device);
        cairo_device_destroy(device);
    }

    __real_xcb_disconnect(c);
}

} // extern "C"
