// The Linux side of the pet: a see-through window that floats over everything, the pointer, the
// menu, the settings and the sound. It holds no behaviour; Blood decides what happens and calls
// these functions each frame.
//
// It is an X11 program, because Wayland lets no ordinary window choose its own place. Wayland
// desktops run it through XWayland.
#include "drop_glsl.h"
#include "shared.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <alsa/asoundlib.h>
#include <gdk/gdkx.h>
#include <gtk/gtk.h>
#include <pthread.h>

static void complain(const char *what, const char *why) { fprintf(stderr, "drop: %s: %s\n", what, why); }

#include "bubble.h"
#include "drop_gl.h"

static GtkWidget *gWindow, *gMenu, *gSettings;
static double gSize;
static bool gDown, gPressed, gRight;
static int gChosen;
static double gPressX, gPressY;
static GdkEvent *gRightClick;  // the click that opens the menu
static cairo_surface_t *gFrame;  // what the window shows

// ---- Drawing

static void *findCall(const char *name) { return (void *)eglGetProcAddress(name); }

static bool contextOn(EGLDisplay d) {
    if (d == EGL_NO_DISPLAY || !eglInitialize(d, NULL, NULL)) return false;
    const EGLint wants[] = {EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE};
    const EGLint version[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 3,
                              EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
    const EGLint tiny[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
    EGLConfig config;
    EGLint found = 0;
    if (eglBindAPI(EGL_OPENGL_API) && eglChooseConfig(d, wants, &config, 1, &found) && found) {
        EGLContext c = eglCreateContext(d, config, EGL_NO_CONTEXT, version);
        EGLSurface s = eglCreatePbufferSurface(d, config, tiny);
        if (c != EGL_NO_CONTEXT && s != EGL_NO_SURFACE && eglMakeCurrent(d, s, s, c)) return true;
    }
    eglTerminate(d);
    return false;
}

static bool openContext(void) {
    // Everything is drawn off screen, so any display that offers OpenGL will do.
    GdkDisplay *screen = gdk_display_get_default();
    if (screen && contextOn(eglGetDisplay((EGLNativeDisplayType)gdk_x11_display_get_xdisplay(screen)))) return true;
    if (contextOn(eglGetPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL))) return true;
    if (contextOn(eglGetDisplay(EGL_DEFAULT_DISPLAY))) return true;
    complain("cannot draw", "this computer's graphics driver has no OpenGL 3.3");
    return false;
}

static Words drawWords(const char *text) {
    int scale = gtk_widget_get_scale_factor(gWindow);
    PangoLayout *words = gtk_widget_create_pango_layout(gWindow, text);
    PangoFontDescription *font = pango_font_description_copy(
        pango_context_get_font_description(pango_layout_get_context(words)));
    pango_font_description_set_absolute_size(font, 13.5 * PANGO_SCALE);
    pango_font_description_set_weight(font, PANGO_WEIGHT_SEMIBOLD);
    pango_layout_set_font_description(words, font);
    pango_layout_set_alignment(words, PANGO_ALIGN_CENTER);
    int w, h;
    pango_layout_get_pixel_size(words, &w, &h);
    if (w > BUBBLE_WIDEST) {
        pango_layout_set_width(words, BUBBLE_WIDEST * PANGO_SCALE);
        pango_layout_get_pixel_size(words, &w, &h);
    }
    // The box starts at the leftmost ink when the lines are centred in a wider column.
    PangoRectangle box;
    pango_layout_get_pixel_extents(words, NULL, &box);
    Words m = {calloc((size_t)(w * scale) * (size_t)(h * scale), 1), w * scale, h * scale};
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_A8, m.w, m.h);
    cairo_surface_set_device_scale(s, scale, scale);
    cairo_t *c = cairo_create(s);
    cairo_move_to(c, -box.x, 0);
    pango_cairo_show_layout(c, words);
    cairo_destroy(c);
    cairo_surface_flush(s);
    for (int y = 0; y < m.h; y++)
        memcpy(m.cover + y * m.w, cairo_image_surface_get_data(s) + y * cairo_image_surface_get_stride(s), (size_t)m.w);
    cairo_surface_destroy(s);
    pango_font_description_free(font);
    g_object_unref(words);
    return m;
}

static gboolean onDraw(GtkWidget *w, cairo_t *c, gpointer data) {
    cairo_set_operator(c, CAIRO_OPERATOR_SOURCE);
    if (gFrame) cairo_set_source_surface(c, gFrame, 0, 0);
    else cairo_set_source_rgba(c, 0, 0, 0, 0);
    cairo_paint(c);
    return TRUE;
}

// ---- The window

static int screenHeight(void) { return gdk_window_get_height(gdk_get_default_root_window()); }

static void pointerAt(double *x, double *y) {
    int px, py;
    gdk_device_get_position(gdk_seat_get_pointer(gdk_display_get_default_seat(gdk_display_get_default())), NULL, &px, &py);
    *x = px;
    *y = screenHeight() - py;
}

static GdkMonitor *petMonitor(void) {
    GdkDisplay *d = gdk_display_get_default();
    GdkMonitor *m = gtk_widget_get_visible(gWindow) ? gdk_display_get_monitor_at_window(d, gtk_widget_get_window(gWindow))
                                                    : gdk_display_get_primary_monitor(d);
    return m ? m : gdk_display_get_monitor(d, 0);
}

static gboolean onPress(GtkWidget *w, GdkEventButton *e, gpointer data) {
    if (e->type != GDK_BUTTON_PRESS) return TRUE;
    if (e->button == 1) {
        gDown = gPressed = true;
        gPressX = e->x_root;
        gPressY = screenHeight() - e->y_root;
    } else if (e->button == 3) {
        gRight = true;
        if (gRightClick) gdk_event_free(gRightClick);
        gRightClick = gdk_event_copy((GdkEvent *)e);
    }
    return TRUE;
}
static gboolean onRelease(GtkWidget *w, GdkEventButton *e, gpointer data) {
    if (e->button == 1) gDown = false;
    return TRUE;
}
static gboolean onGrabLost(GtkWidget *w, GdkEvent *e, gpointer data) {
    gDown = false;
    return FALSE;
}

/// Open the window, `size` points square. Returns 0 on success.
int32_t pet_open(double size) {
    gtk_disable_setlocale();  // or decimals would be read and written with commas in some languages
    gdk_set_allowed_backends("x11");
    if (!gtk_init_check(NULL, NULL)) {
        complain("cannot open a window", "this needs an X11 desktop, or a Wayland one with XWayland");
        return 1;
    }
    if (!openDrawing()) return 1;
    gSize = size;
    // A popup window: it may hang off the screen's edge, stays above, and is on every workspace.
    gWindow = gtk_window_new(GTK_WINDOW_POPUP);
    GdkVisual *clear = gdk_screen_get_rgba_visual(gdk_screen_get_default());
    if (clear) gtk_widget_set_visual(gWindow, clear);
    gtk_widget_set_app_paintable(gWindow, TRUE);
    gtk_window_set_title(GTK_WINDOW(gWindow), "Drop");
    gtk_window_set_default_size(GTK_WINDOW(gWindow), (int)size, (int)size);
    gtk_widget_add_events(gWindow, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK);
    g_signal_connect(gWindow, "draw", G_CALLBACK(onDraw), NULL);
    g_signal_connect(gWindow, "button-press-event", G_CALLBACK(onPress), NULL);
    g_signal_connect(gWindow, "button-release-event", G_CALLBACK(onRelease), NULL);
    g_signal_connect(gWindow, "grab-broken-event", G_CALLBACK(onGrabLost), NULL);
    gtk_widget_realize(gWindow);
    return 0;
}

static gboolean onTimeUp(gpointer done) {
    *(bool *)done = true;
    return G_SOURCE_REMOVE;
}

/// Handle events for `wait` seconds, then report into `out`:
/// pointer x, y; button down; newly pressed; press x, y; menu choice or 0; screen left, bottom,
/// right, top; scale; newly right-clicked.
void pet_poll(double wait, double *out, size_t n) {
    if (n < 13) return;
    if (wait > 0) {
        bool done = false;
        g_timeout_add((guint)(wait * 1000), onTimeUp, &done);
        while (!done) gtk_main_iteration_do(TRUE);
    }
    while (gtk_events_pending()) gtk_main_iteration_do(FALSE);
    double x, y;
    pointerAt(&x, &y);
    GdkRectangle area;
    gdk_monitor_get_workarea(petMonitor(), &area);
    // A drag may cross to any screen.
    if (gDown)
        for (int i = 0; i < gdk_display_get_n_monitors(gdk_display_get_default()); i++) {
            GdkRectangle more;
            gdk_monitor_get_workarea(gdk_display_get_monitor(gdk_display_get_default(), i), &more);
            gdk_rectangle_union(&area, &more, &area);
        }
    double high = screenHeight();
    double report[13] = {x, y, gDown, gPressed, gPressX, gPressY, gChosen, area.x, high - area.y - area.height,
                         area.x + area.width, high - area.y, gtk_widget_get_scale_factor(gWindow), gRight};
    memcpy(out, report, sizeof report);
    gPressed = gRight = false;
    gChosen = 0;
}

// Take clicks only where there is liquid. The shape follows it all the time, not just when the
// pointer is near: under XWayland the pointer can only be seen while it is over a window of ours.
static void shapeClicks(const float *u, const float *dots, size_t m) {
    enum { SPAN = 4, CELLS = 200 };
    static bool on[CELLS][CELLS];
    memset(on, 0, sizeof on);
    int cells = (int)(gSize / SPAN) < CELLS ? (int)(gSize / SPAN) : CELLS;
    double reach = 0.6 * u[4];
    for (size_t i = 0; i + 1 < m; i += 2) {
        double x = dots[i], y = gSize - dots[i + 1];
        for (int r = (int)floor((y - reach) / SPAN); r <= (int)floor((y + reach) / SPAN); r++)
            for (int c = (int)floor((x - reach) / SPAN); c <= (int)floor((x + reach) / SPAN); c++)
                if (r >= 0 && c >= 0 && r < cells && c < cells) on[r][c] = true;
    }
    cairo_region_t *shape = cairo_region_create();
    for (int r = 0; r < cells; r++)
        for (int c = 0; c < cells; c++) {
            int from = c;
            while (c < cells && on[r][c]) c++;
            if (c > from) cairo_region_union_rectangle(shape, &(GdkRectangle){from * SPAN, r * SPAN, (c - from) * SPAN, SPAN});
        }
    gdk_window_input_shape_combine_region(gtk_widget_get_window(gWindow), shape, 0, 0);
    // Without a compositor nothing can be see-through, so cut the window to the liquid instead.
    if (!gdk_screen_is_composited(gdk_screen_get_default()))
        gdk_window_shape_combine_region(gtk_widget_get_window(gWindow), gSay.shown > 0 ? NULL : shape, 0, 0);
    else
        gdk_window_shape_combine_region(gtk_widget_get_window(gWindow), NULL, 0, 0);
    cairo_region_destroy(shape);
}

static Ink themeInk(const char *name, Ink otherwise) {
    GdkRGBA c;
    if (!gtk_style_context_lookup_color(gtk_widget_get_style_context(gWindow), name, &c)) return otherwise;
    return (Ink){(float)c.red, (float)c.green, (float)c.blue};
}

// Hold each frame until the screen is ready for another.
static void pace(void) {
    static gint64 due;
    int rate = gdk_monitor_get_refresh_rate(petMonitor());  // in thousandths, or 0 if unknown
    gint64 step = 1000000000LL / (rate >= 30000 && rate <= 120000 ? rate : rate > 120000 ? 120000 : 60000);
    gint64 now = g_get_monotonic_time();
    if (due > now) g_usleep((gulong)(due - now));
    due = (due > now - step ? due : now) + step;
}

/// Move the window's corner to (x, y) and draw. `solid` is not needed: the window's shape decides
/// which clicks it takes.
void pet_show(const float *u, size_t n, const float *dots, size_t m, const double *edge, size_t en,
              double x, double y, bool solid) {
    int side = pictureSide(u);
    if (!gFrame || cairo_image_surface_get_width(gFrame) != side) {
        if (gFrame) cairo_surface_destroy(gFrame);
        gFrame = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, side, side);
        cairo_surface_set_device_scale(gFrame, u[1], u[1]);
    }
    cairo_surface_flush(gFrame);
    uint8_t *px = cairo_image_surface_get_data(gFrame);
    if (drawPet(u, n, dots, m, px)) {
        GdkRectangle area;
        gdk_monitor_get_workarea(petMonitor(), &area);
        double low = screenHeight() - area.y - area.height - y;
        paintBubble(px, side, u[1], (Pt){fmax(0, area.x - x), fmax(0, low)},
                    (Pt){fmin(gSize, area.x + area.width - x), fmin(gSize, low + area.height)},
                    themeInk("theme_bg_color", (Ink){0.13f, 0.13f, 0.14f}), themeInk("theme_fg_color", (Ink){1, 1, 1}));
    }
    cairo_surface_mark_dirty(gFrame);
    gtk_window_move(GTK_WINDOW(gWindow), (int)x, (int)(screenHeight() - y - gSize));
    if (!gtk_widget_get_visible(gWindow)) gtk_widget_show(gWindow);
    shapeClicks(u, dots, m);
    // Windows opened later can cover it, so come back up now and then.
    static gint64 raised;
    if (g_get_monotonic_time() - raised > 1000000 && !(gMenu && gtk_widget_get_visible(gMenu))) {
        raised = g_get_monotonic_time();
        gdk_window_raise(gtk_widget_get_window(gWindow));
    }
    gtk_widget_queue_draw(gWindow);
    gdk_window_process_updates(gtk_widget_get_window(gWindow), TRUE);
    gdk_display_flush(gdk_display_get_default());
    pace();
}

/// Linux doesn't slow down programs in the background.
void pet_busy(bool on) {}

// ---- The menu

static guint gSaving;  // set while changed settings wait to be written
static gboolean save(gpointer data);

static GtkWidget *gTitles[MAX_ROWS];

static void onChoose(GtkMenuItem *item, gpointer act) { gChosen = GPOINTER_TO_INT(act); }

// The nearest icon in the desktop's own set to each of Apple's symbols.
static const char *iconFor(const char *symbol) {
    static const char *names[][2] = {
        {"timer", "alarm-symbolic"}, {"play.fill", "media-playback-start-symbolic"},
        {"pause.fill", "media-playback-pause-symbolic"}, {"stop.fill", "media-playback-stop-symbolic"},
        {"forward.end.fill", "media-skip-forward-symbolic"}, {"slider.horizontal.3", "emblem-system-symbolic"},
        {"power", "system-shutdown-symbolic"}};
    for (size_t i = 0; i < G_N_ELEMENTS(names); i++)
        if (!strcmp(symbol, names[i][0])) return names[i][1];
    return "image-missing";
}

/// Show `text` as the menu's rows. With `open` it appears at the pointer; without, it only updates
/// a menu that is already open.
void pet_menu(const char *text, size_t n, bool open) {
    static Row was[MAX_ROWS];
    static int wasCount;
    bool shown = gMenu && gtk_widget_get_visible(gMenu);
    if (!open && !shown) return;
    Row rows[MAX_ROWS];
    int count = readRows(text, n, rows);
    if (!open && !sameRows(rows, count, was, wasCount)) {
        // Its choices are out of date, for example because the break began.
        gtk_menu_popdown(GTK_MENU(gMenu));
        return;
    }
    if (open) {
        // Quit is in the menu, so don't leave anything unwritten.
        if (gSaving) {
            g_source_remove(gSaving);
            save(NULL);
        }
        if (gMenu) gtk_widget_destroy(gMenu);
        gMenu = gtk_menu_new();
        for (int i = 0; i < count; i++) {
            GtkWidget *item;
            gTitles[i] = NULL;
            if (!rows[i].title[0]) {
                item = gtk_separator_menu_item_new();
            } else {
                item = gtk_menu_item_new();
                GtkWidget *line = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 9);
                if (rows[i].act)
                    gtk_container_add(GTK_CONTAINER(line), gtk_image_new_from_icon_name(iconFor(rows[i].symbol), GTK_ICON_SIZE_MENU));
                gTitles[i] = gtk_label_new(NULL);
                gtk_container_add(GTK_CONTAINER(line), gTitles[i]);
                gtk_container_add(GTK_CONTAINER(item), line);
                if (rows[i].act) g_signal_connect(item, "activate", G_CALLBACK(onChoose), GINT_TO_POINTER(rows[i].act));
                else gtk_widget_set_sensitive(item, FALSE);
            }
            gtk_menu_shell_append(GTK_MENU_SHELL(gMenu), item);
        }
    }
    for (int i = 0; i < count; i++)
        if (gTitles[i] && strcmp(gtk_label_get_text(GTK_LABEL(gTitles[i])), rows[i].title))
            gtk_label_set_text(GTK_LABEL(gTitles[i]), rows[i].title);
    memcpy(was, rows, sizeof was);
    wasCount = count;
    if (!open) return;
    gtk_widget_show_all(gMenu);
    double x, y;
    pointerAt(&x, &y);
    GdkRectangle at = {(int)x, screenHeight() - (int)y, 1, 1};
    gtk_menu_popup_at_rect(GTK_MENU(gMenu), gdk_get_default_root_window(), &at, GDK_GRAVITY_SOUTH_EAST,
                           GDK_GRAVITY_NORTH_WEST, gRightClick);
}

// ---- The settings

static GtkWidget *gControls[MAX_KNOBS];

static char *savePath(void) { return g_build_filename(g_get_user_config_dir(), "drop", "settings.ini", NULL); }

static GKeyFile *saved(void) {
    static GKeyFile *file;
    if (!file) {
        file = g_key_file_new();
        char *path = savePath();
        g_key_file_load_from_file(file, path, G_KEY_FILE_NONE, NULL);
        g_free(path);
    }
    return file;
}

static gboolean save(gpointer data) {
    gSaving = 0;
    char *path = savePath(), *folder = g_path_get_dirname(path);
    g_mkdir_with_parents(folder, 0755);
    GError *error = NULL;
    if (!g_key_file_save_to_file(saved(), path, &error)) {
        complain("could not save the settings", error->message);
        g_error_free(error);
    }
    g_free(folder);
    g_free(path);
    return G_SOURCE_REMOVE;
}
// A drag changes a setting many times a second; write the file once it pauses.
static void saveSoon(void) {
    if (gSaving) g_source_remove(gSaving);
    gSaving = g_timeout_add(300, save, NULL);
}

static void showKnob(int i) {
    if (!gControls[i]) return;
    if (gKnobs[i].kind == TOGGLE) gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(gControls[i]), gKnobs[i].value > 0.5);
    else gtk_range_set_value(GTK_RANGE(gControls[i]), gKnobs[i].value);
}

static void onChange(GtkWidget *w, gpointer data) {
    int i = GPOINTER_TO_INT(data);
    double v = gKnobs[i].kind == TOGGLE ? gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w)) : gtk_range_get_value(GTK_RANGE(w));
    if (gKnobs[i].kind == WHOLE) v = round(v);
    if (v == gKnobs[i].value) return;
    gKnobs[i].value = v;
    g_key_file_set_double(saved(), "Settings", gKnobs[i].label, v);
    saveSoon();
}

static char *onFormat(GtkScale *s, double v, gpointer data) {
    Knob k = gKnobs[GPOINTER_TO_INT(data)];
    k.value = v;
    char text[32];
    writeKnob(&k, text, sizeof text);
    return g_strdup(text);
}

static void onReset(GtkButton *b, gpointer book) {
    const char *page = NULL;
    if (book)
        page = gtk_notebook_get_tab_label_text(book, gtk_notebook_get_nth_page(book, gtk_notebook_get_current_page(book)));
    for (int i = 0; i < gKnobCount; i++) {
        if (page && strcmp(page, gKnobs[i].page)) continue;
        gKnobs[i].value = gKnobs[i].start;
        showKnob(i);
        g_key_file_remove_key(saved(), "Settings", gKnobs[i].label, NULL);
    }
    saveSoon();
}

static void buildSettings(void) {
    gSettings = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(gSettings), "Drop Settings");
    gtk_window_set_icon_name(GTK_WINDOW(gSettings), "preferences-system");
    gtk_window_set_type_hint(GTK_WINDOW(gSettings), GDK_WINDOW_TYPE_HINT_UTILITY);
    gtk_window_set_resizable(GTK_WINDOW(gSettings), FALSE);
    gtk_window_set_keep_above(GTK_WINDOW(gSettings), TRUE);
    g_signal_connect(gSettings, "delete-event", G_CALLBACK(gtk_widget_hide_on_delete), NULL);
    GtkWidget *all = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0), *book = gtk_notebook_new(), *grid = NULL;
    gtk_container_add(GTK_CONTAINER(gSettings), all);
    gtk_container_add(GTK_CONTAINER(all), book);
    int row = 0;
    for (int i = 0; i < gKnobCount; i++) {
        const Knob *k = &gKnobs[i];
        // Settings arrive page by page.
        if (!i || strcmp(k->page, gKnobs[i - 1].page)) {
            grid = gtk_grid_new();
            gtk_container_set_border_width(GTK_CONTAINER(grid), 14);
            gtk_grid_set_column_spacing(GTK_GRID(grid), 12);
            gtk_grid_set_row_spacing(GTK_GRID(grid), 2);
            gtk_notebook_append_page(GTK_NOTEBOOK(book), grid, gtk_label_new(k->page));
            row = 0;
        }
        if (k->absent) continue;
        GtkWidget *label = gtk_label_new(k->label), *control;
        gtk_label_set_xalign(GTK_LABEL(label), 1);
        gtk_widget_set_size_request(label, 110, 30);
        gtk_widget_set_tooltip_text(label, k->tip);
        if (k->kind == TOGGLE) {
            control = gtk_check_button_new();
        } else {
            double step = k->kind == WHOLE ? 1 : (k->hi - k->lo) / 100;
            control = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, k->lo, k->hi, step);
            gtk_scale_set_value_pos(GTK_SCALE(control), GTK_POS_RIGHT);
            // Keep fractions, which the scale would otherwise round to its step.
            gtk_range_set_round_digits(GTK_RANGE(control), k->kind == WHOLE ? 0 : 4);
            g_signal_connect(control, "format-value", G_CALLBACK(onFormat), GINT_TO_POINTER(i));
            gtk_widget_set_size_request(control, 320, -1);
            gtk_widget_set_hexpand(control, TRUE);
        }
        gtk_widget_set_tooltip_text(control, k->tip);
        atk_object_set_name(gtk_widget_get_accessible(control), k->label);
        gControls[i] = control;
        showKnob(i);
        g_signal_connect(control, k->kind == TOGGLE ? "toggled" : "value-changed", G_CALLBACK(onChange), GINT_TO_POINTER(i));
        gtk_grid_attach(GTK_GRID(grid), label, 0, row, 1, 1);
        gtk_grid_attach(GTK_GRID(grid), control, 1, row++, 1, 1);
    }
    GtkWidget *foot = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_container_set_border_width(GTK_CONTAINER(foot), 10);
    GtkWidget *one = gtk_button_new_with_label("Reset This Page"), *every = gtk_button_new_with_label("Reset Everything");
    gtk_widget_set_tooltip_text(one, "Put the settings on this page back to how they started.");
    gtk_widget_set_tooltip_text(every, "Put every setting on every page back to how it started.");
    g_signal_connect(one, "clicked", G_CALLBACK(onReset), book);
    g_signal_connect(every, "clicked", G_CALLBACK(onReset), NULL);
    gtk_box_pack_start(GTK_BOX(foot), one, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(foot), every, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(all), foot);
    gtk_widget_show_all(all);
}

/// Open the settings beside the pointer, on whichever side has room.
void pet_settings(void) {
    if (!gSettings) buildSettings();
    if (!gtk_widget_get_visible(gSettings)) {
        GdkRectangle area;
        gdk_monitor_get_workarea(petMonitor(), &area);
        GtkRequisition size;
        gtk_widget_get_preferred_size(gSettings, NULL, &size);
        double x, y;
        pointerAt(&x, &y);
        y = screenHeight() - y;
        x = x + 120 + size.width < area.x + area.width ? x + 120 : x - 120 - size.width;
        gtk_window_move(GTK_WINDOW(gSettings), (int)fmax(area.x + 10, x),
                        (int)fmax(area.y + 10, fmin(y - size.height, area.y + area.height - size.height - 50)));
    }
    gtk_window_present(GTK_WINDOW(gSettings));
}

/// Add a setting. Its saved value wins over `start` if it is still in range.
void pet_knob(const char *page, size_t pn, const char *label, size_t ln, const char *tip, size_t tn,
              double lo, double hi, double start, int32_t kind) {
    Knob *k = addKnob(page, pn, label, ln, tip, tn, lo, hi, start, kind);
    if (!k || k->absent) return;
    GError *error = NULL;
    double v = g_key_file_get_double(saved(), "Settings", k->label, &error);
    if (error) g_error_free(error);
    else if (isfinite(v)) k->value = clampTo(v, lo, hi);
}

// ---- The sound

static pthread_mutex_t gLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gWake = PTHREAD_COND_INITIALIZER;
static bool gPlaying;  // guarded by gLock
static _Atomic int gSound;  // 0 not started, 1 running, 2 stopped by an error

static void quietAlsa(const char *file, int line, const char *function, int error, const char *text, ...) {}

static void *soundThread(void *data) {
    snd_pcm_t *out = NULL;
    snd_lib_error_set_handler(quietAlsa);
    int error = snd_pcm_open(&out, "default", SND_PCM_STREAM_PLAYBACK, 0);
    // Forty thousandths of a second: short enough to feel immediate, long enough not to crackle.
    if (error >= 0) error = snd_pcm_set_params(out, SND_PCM_FORMAT_FLOAT, SND_PCM_ACCESS_RW_INTERLEAVED, 1, RATE, 1, 40000);
    while (error >= 0) {
        pthread_mutex_lock(&gLock);
        if (!gPlaying) {
            snd_pcm_drop(out);
            while (!gPlaying) pthread_cond_wait(&gWake, &gLock);
            snd_pcm_prepare(out);
        }
        pthread_mutex_unlock(&gLock);
        float some[RATE / 100];
        takeSamples(some, G_N_ELEMENTS(some));
        snd_pcm_sframes_t wrote = snd_pcm_writei(out, some, G_N_ELEMENTS(some));
        if (wrote < 0) error = snd_pcm_recover(out, (int)wrote, 1);
    }
    if (out) snd_pcm_close(out);
    static bool told;
    if (!told) complain("no sound", snd_strerror(error));
    told = true;
    gSound = 2;
    return NULL;
}

/// How many samples to make so that `seconds` are waiting to be played. Wakes the audio up.
uint32_t pet_sound_room(double seconds) {
    static gint64 tried;
    if (gSound != 1) {
        // After an error, look again now and then in case speakers were plugged in.
        if (gSound == 2 && g_get_monotonic_time() - tried < 5000000) return 0;
        tried = g_get_monotonic_time();
        gSound = 1;
        pthread_t thread;
        if (pthread_create(&thread, NULL, soundThread, NULL)) {
            gSound = 2;
            return 0;
        }
        pthread_detach(thread);
    }
    pthread_mutex_lock(&gLock);
    if (!gPlaying) {
        gPlaying = true;
        pthread_cond_signal(&gWake);
    }
    pthread_mutex_unlock(&gLock);
    return roomFor(seconds);
}

/// Let the audio hardware sleep.
void pet_sound_rest(void) {
    pthread_mutex_lock(&gLock);
    gPlaying = false;
    pthread_mutex_unlock(&gLock);
}
