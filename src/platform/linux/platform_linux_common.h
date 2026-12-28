#ifndef KHIYAR_PLATFORM_LINUX_COMMON_H
#define KHIYAR_PLATFORM_LINUX_COMMON_H

#if defined(__linux__)

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif

#include "khiyar/config.h"
#include "khiyar/platform.h"

#include <ctype.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int g_kh_linux_lock_fd = -1;

static inline bool kh_linux_acquire_single_instance(void) {
    char dir[512];
    char lock_path[640];
    struct flock fl;
    int fd;
    if (g_kh_linux_lock_fd >= 0) return true;
    if (!kh_platform_config_dir(dir, sizeof(dir))) snprintf(dir, sizeof(dir), "/tmp");
    snprintf(lock_path, sizeof(lock_path), "%s/khiyar.lock", dir);
    fd = open(lock_path, O_CREAT | O_RDWR, 0600);
    if (fd < 0) return true;
    memset(&fl, 0, sizeof(fl));
    fl.l_type = F_WRLCK;
    fl.l_whence = SEEK_SET;
    if (fcntl(fd, F_SETLK, &fl) != 0) {
        close(fd);
        return false;
    }
    g_kh_linux_lock_fd = fd;
    return true;
}

static inline void kh_linux_release_single_instance(void) {
    if (g_kh_linux_lock_fd >= 0) {
        struct flock fl;
        memset(&fl, 0, sizeof(fl));
        fl.l_type = F_UNLCK;
        fl.l_whence = SEEK_SET;
        (void)fcntl(g_kh_linux_lock_fd, F_SETLK, &fl);
        close(g_kh_linux_lock_fd);
        g_kh_linux_lock_fd = -1;
    }
}

static inline uint64_t kh_linux_now_ms(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
        return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)(ts.tv_nsec / 1000000L);
    }
    return 0;
}

static inline bool kh_linux_run_capture(const char *cmd, char *out, size_t cap) {
    FILE *fp;
    size_t total = 0;
    if (!cmd || !out || cap < 2) return false;
    out[0] = '\0';
    fp = popen(cmd, "r");
    if (!fp) return false;
    while (total + 1 < cap) {
        size_t n = fread(out + total, 1, cap - 1 - total, fp);
        if (n == 0) break;
        total += n;
    }
    out[total] = '\0';
    return pclose(fp) == 0;
}

static inline bool kh_linux_is_wayland(void) {
    const char *wl = getenv("WAYLAND_DISPLAY");
    return wl && wl[0] != '\0';
}

static inline bool kh_linux_clipboard_get(char *out, size_t cap) {
    if (!out || cap < 2) return false;
    if (kh_linux_is_wayland()) {
        if (kh_linux_run_capture("wl-paste --no-newline 2>/dev/null", out, cap)) return true;
    }
    if (kh_linux_run_capture("xclip -o -selection clipboard 2>/dev/null", out, cap)) return true;
    if (kh_linux_run_capture("xsel -ob 2>/dev/null", out, cap)) return true;
    return false;
}

static inline bool kh_linux_primary_selection_get(char *out, size_t cap) {
    if (!out || cap < 2) return false;
    out[0] = '\0';
    if (kh_linux_is_wayland()) {
        if (kh_linux_run_capture("wl-paste --primary --no-newline 2>/dev/null", out, cap) && out[0] != '\0') {
            return true;
        }
    }
    if (kh_linux_run_capture("xclip -o -selection primary 2>/dev/null", out, cap) && out[0] != '\0') {
        return true;
    }
    if (kh_linux_run_capture("xsel -op 2>/dev/null", out, cap) && out[0] != '\0') {
        return true;
    }
    return false;
}

static inline bool kh_linux_clipboard_set(const char *text) {
    const char *cmd;
    FILE *fp;
    if (!text) text = "";
    if (kh_linux_is_wayland()) {
        cmd = "wl-copy 2>/dev/null";
    } else {
        cmd = "xclip -i -selection clipboard 2>/dev/null || xsel -ib 2>/dev/null";
    }
    fp = popen(cmd, "w");
    if (!fp) return false;
    if (text[0] != '\0') {
        fwrite(text, 1, strlen(text), fp);
    }
    return pclose(fp) == 0;
}

static inline bool kh_linux_active_app_name(char *out, size_t cap) {
    static uint64_t last_ms = 0;
    static char cached[128] = "";
    uint64_t now = kh_linux_now_ms();
    char buf[128];
    char proc_path[128];
    FILE *fp;

    if (!out || cap < 2) return false;
    if (now - last_ms < 250ULL && cached[0] != '\0') {
        snprintf(out, cap, "%s", cached);
        return true;
    }
    last_ms = now;
    cached[0] = '\0';

    /* Try X11 active window PID via xdotool */
    if (!kh_linux_is_wayland() &&
        kh_linux_run_capture("xdotool getwindowfocus getwindowpid 2>/dev/null", buf, sizeof(buf))) {
        long pid = strtol(buf, NULL, 10);
        if (pid > 0) {
            snprintf(proc_path, sizeof(proc_path), "/proc/%ld/comm", pid);
            fp = fopen(proc_path, "r");
            if (fp) {
                if (fgets(cached, sizeof(cached), fp)) {
                    size_t n = strlen(cached);
                    while (n > 0 && (cached[n - 1] == '\n' || cached[n - 1] == '\r')) cached[--n] = '\0';
                }
                fclose(fp);
            }
        }
    }

    /* Try Hyprland activewindow class on Wayland */
    if (cached[0] == '\0' && getenv("HYPRLAND_INSTANCE_SIGNATURE") != NULL) {
        if (kh_linux_run_capture("hyprctl activewindow -j 2>/dev/null | sed -n 's/.*\"class\"[[:space:]]*:[[:space:]]*\"\\([^\"]*\\)\".*/\\1/p' | head -n 1",
                                 cached, sizeof(cached))) {
            size_t n = strlen(cached);
            while (n > 0 && (cached[n - 1] == '\n' || cached[n - 1] == '\r')) cached[--n] = '\0';
        }
    }

    snprintf(out, cap, "%s", cached);
    return cached[0] != '\0';
}

static inline bool kh_linux_is_excluded_app(const kh_config_t *cfg) {
    char app[128];
    int i;
    if (!cfg || cfg->excluded_app_count <= 0) return false;
    if (!kh_linux_active_app_name(app, sizeof(app))) return false;
    for (i = 0; i < cfg->excluded_app_count; i++) {
        const char *a = app;
        const char *b = cfg->excluded_apps[i];
        size_t j = 0;
        while (a[j] && b[j] && tolower((unsigned char)a[j]) == tolower((unsigned char)b[j])) j++;
        if (a[j] == '\0' && b[j] == '\0') return true;
        if (strstr(app, cfg->excluded_apps[i]) != NULL) return true;
    }
    return false;
}

static inline void kh_linux_switch_layout(kh_lang_t target) {
    const char *cmd = NULL;
    if (target == KH_LANG_FA) {
        cmd = "(ibus engine xkb:ir::fas 2>/dev/null || setxkbmap ir 2>/dev/null) &";
    } else if (target == KH_LANG_EN) {
        cmd = "(ibus engine xkb:us::eng 2>/dev/null || setxkbmap us 2>/dev/null) &";
    }
    if (cmd) {
        int rc = system(cmd);
        (void)rc;
    }
}

/* Optional X11 window show/hide via dlopen so builds never require extra X11 headers */
static inline void kh_linux_x11_set_visible(void *native_window, bool visible) {
    typedef void *(*xopen_fn)(const char *);
    typedef int (*xclose_fn)(void *);
    typedef int (*xflush_fn)(void *);
    typedef int (*xmap_fn)(void *, unsigned long);
    void *lib;
    void *dpy;
    unsigned long win;
    xopen_fn fn_open;
    xclose_fn fn_close;
    xflush_fn fn_flush;
    xmap_fn fn_op;

    if (!native_window || kh_linux_is_wayland()) return;
    win = (unsigned long)(uintptr_t)native_window;
    if (win == 0) return;

    lib = dlopen("libX11.so.6", RTLD_LAZY);
    if (!lib) return;
    fn_open  = (xopen_fn)dlsym(lib, "XOpenDisplay");
    fn_close = (xclose_fn)dlsym(lib, "XCloseDisplay");
    fn_flush = (xflush_fn)dlsym(lib, "XFlush");
    fn_op    = (xmap_fn)dlsym(lib, visible ? "XMapRaised" : "XUnmapWindow");
    if (fn_open && fn_close && fn_flush && fn_op) {
        dpy = fn_open(NULL);
        if (dpy) {
            fn_op(dpy, win);
            fn_flush(dpy);
            fn_close(dpy);
        }
    }
    dlclose(lib);
}

#ifdef KHIYAR_HAVE_GIO
#include <gio/gio.h>

typedef struct kh_linux_sni {
    GDBusConnection *conn;
    guint reg_id;
    guint name_id;
    GMainLoop *loop;
    pthread_t thread;
    bool running;
    kh_platform_callbacks_t cb;
    void *user;
    char icon_path[512];
} kh_linux_sni_t;

static const gchar kh_sni_xml[] =
    "<node>"
    "  <interface name='org.kde.StatusNotifierItem'>"
    "    <property name='Category' type='s' access='read'/>"
    "    <property name='Id' type='s' access='read'/>"
    "    <property name='Title' type='s' access='read'/>"
    "    <property name='Status' type='s' access='read'/>"
    "    <property name='IconName' type='s' access='read'/>"
    "    <property name='IconThemePath' type='s' access='read'/>"
    "    <property name='ItemIsMenu' type='b' access='read'/>"
    "    <method name='Activate'><arg name='x' type='i' direction='in'/><arg name='y' type='i' direction='in'/></method>"
    "    <method name='SecondaryActivate'><arg name='x' type='i' direction='in'/><arg name='y' type='i' direction='in'/></method>"
    "    <method name='ContextMenu'><arg name='x' type='i' direction='in'/><arg name='y' type='i' direction='in'/></method>"
    "  </interface>"
    "</node>";

static void kh_sni_method_call(GDBusConnection *conn, const gchar *sender, const gchar *obj_path,
                               const gchar *iface, const gchar *method, GVariant *params,
                               GDBusMethodInvocation *inv, gpointer user_data) {
    kh_linux_sni_t *sni = (kh_linux_sni_t *)user_data;
    gint32 x = 0, y = 0;
    (void)conn; (void)sender; (void)obj_path; (void)iface;
    if (params && g_variant_n_children(params) >= 2) {
        g_variant_get(params, "(ii)", &x, &y);
    }
    if (sni) {
        if (strcmp(method, "ContextMenu") == 0) {
            if (sni->cb.on_tray_menu) sni->cb.on_tray_menu((int)x, (int)y, sni->user);
        } else if (strcmp(method, "SecondaryActivate") == 0) {
            if (sni->cb.on_tray_toggle) sni->cb.on_tray_toggle(sni->user);
        } else if (strcmp(method, "Activate") == 0) {
            if (sni->cb.on_tray_show) sni->cb.on_tray_show(sni->user);
        }
    }
    g_dbus_method_invocation_return_value(inv, NULL);
}

static GVariant *kh_sni_get_prop(GDBusConnection *conn, const gchar *sender, const gchar *obj_path,
                                 const gchar *iface, const gchar *prop, GError **error, gpointer user_data) {
    kh_linux_sni_t *sni = (kh_linux_sni_t *)user_data;
    (void)conn; (void)sender; (void)obj_path; (void)iface; (void)error;
    if (strcmp(prop, "Category") == 0)      return g_variant_new_string("ApplicationStatus");
    if (strcmp(prop, "Id") == 0)            return g_variant_new_string("Khiyar");
    if (strcmp(prop, "Title") == 0)         return g_variant_new_string("Khiyar");
    if (strcmp(prop, "Status") == 0)        return g_variant_new_string("Active");
    if (strcmp(prop, "IconName") == 0)      return g_variant_new_string("khiyar");
    if (strcmp(prop, "IconThemePath") == 0) return g_variant_new_string(sni ? sni->icon_path : "");
    if (strcmp(prop, "ItemIsMenu") == 0)    return g_variant_new_boolean(FALSE);
    return NULL;
}

static void *kh_sni_thread_main(void *arg) {
    kh_linux_sni_t *sni = (kh_linux_sni_t *)arg;
    static const GDBusInterfaceVTable vtable = { kh_sni_method_call, kh_sni_get_prop, NULL, { 0 } };
    GDBusNodeInfo *intro;
    GError *err = NULL;
    char bus_name[96];

    sni->conn = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, &err);
    if (!sni->conn) {
        if (err) g_error_free(err);
        return NULL;
    }
    intro = g_dbus_node_info_new_for_xml(kh_sni_xml, NULL);
    if (!intro) return NULL;

    sni->reg_id = g_dbus_connection_register_object(
        sni->conn, "/StatusNotifierItem", intro->interfaces[0], &vtable, sni, NULL, &err);
    g_dbus_node_info_unref(intro);
    if (err) { g_error_free(err); return NULL; }

    snprintf(bus_name, sizeof(bus_name), "org.kde.StatusNotifierItem-%d-1", (int)getpid());
    sni->name_id = g_bus_own_name_on_connection(sni->conn, bus_name, G_BUS_NAME_OWNER_FLAGS_NONE, NULL, NULL, NULL, NULL);

    g_dbus_connection_call(
        sni->conn,
        "org.kde.StatusNotifierWatcher",
        "/StatusNotifierWatcher",
        "org.kde.StatusNotifierWatcher",
        "RegisterStatusNotifierItem",
        g_variant_new("(s)", bus_name),
        NULL, G_DBUS_CALL_FLAGS_NONE, -1, NULL, NULL, NULL);

    sni->loop = g_main_loop_new(NULL, FALSE);
    g_main_loop_run(sni->loop);
    g_main_loop_unref(sni->loop);
    sni->loop = NULL;

    if (sni->name_id) { g_bus_unown_name(sni->name_id); sni->name_id = 0; }
    if (sni->reg_id) { g_dbus_connection_unregister_object(sni->conn, sni->reg_id); sni->reg_id = 0; }
    g_object_unref(sni->conn);
    sni->conn = NULL;
    return NULL;
}

static inline kh_linux_sni_t *kh_linux_tray_start(const kh_platform_callbacks_t *cb, void *user) {
    kh_linux_sni_t *sni = (kh_linux_sni_t *)calloc(1, sizeof(*sni));
    char exe_dir[448];
    if (!sni) return NULL;
    if (cb) sni->cb = *cb;
    sni->user = user;
    if (kh_platform_exe_dir(exe_dir, sizeof(exe_dir))) {
        snprintf(sni->icon_path, sizeof(sni->icon_path), "%s/assets/icons", exe_dir);
    }
    sni->running = true;
    pthread_create(&sni->thread, NULL, kh_sni_thread_main, sni);
    return sni;
}

static inline void kh_linux_tray_stop(kh_linux_sni_t *sni) {
    if (!sni) return;
    sni->running = false;
    if (sni->loop) g_main_loop_quit(sni->loop);
    pthread_join(sni->thread, NULL);
    free(sni);
}
#else
typedef struct kh_linux_sni { int unused; } kh_linux_sni_t;
static inline kh_linux_sni_t *kh_linux_tray_start(const kh_platform_callbacks_t *cb, void *user) {
    (void)cb; (void)user; return NULL;
}
static inline void kh_linux_tray_stop(kh_linux_sni_t *sni) { (void)sni; }
#endif

#endif /* __linux__ */
#endif /* KHIYAR_PLATFORM_LINUX_COMMON_H */
