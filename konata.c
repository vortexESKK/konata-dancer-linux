/* Konata Desktop Dancer — port nativo para Wayland (layer-shell) */
#include <gtk/gtk.h>
#include <libayatana-appindicator/app-indicator.h>
#include <string.h>
#include "frames.h"

#define NS "konata-dancer"
#define NSEQ ((int)G_N_ELEMENTS(SEQ))
#define FPS 15

static GtkWidget *win;
static AppIndicator *tray;
static cairo_surface_t *img[NIMG];
static int cx[NIMG], cy[NIMG];              /* meio do corpo em cada imagem */
#define HIT_W 70
#define HIT_H 110
static char *datadir, *cfgpath;
static int frame;
static gboolean shadow, ghost, follow;
static gint64 t0;

static void save(void) {
    GKeyFile *k = g_key_file_new();
    g_key_file_set_boolean(k, NS, "shadow", shadow);
    g_key_file_set_boolean(k, NS, "transparent", ghost);
    g_key_file_save_to_file(k, cfgpath, NULL);
    g_key_file_free(k);
}

static void load(void) {
    GKeyFile *k = g_key_file_new();
    if (g_key_file_load_from_file(k, cfgpath, 0, NULL)) {
        shadow = g_key_file_get_boolean(k, NS, "shadow", NULL);
        ghost = g_key_file_get_boolean(k, NS, "transparent", NULL);
    }
    g_key_file_free(k);
}

/* só o meio do corpo recebe o mouse; o resto deixa o clique passar */
static void update_shape(void) {
    int i = SEQ[frame];
    cairo_rectangle_int_t r = { cx[i] - HIT_W / 2, cy[i] - HIT_H / 2, HIT_W, HIT_H };
    cairo_region_t *s = cairo_region_create_rectangle(&r);
    gtk_widget_input_shape_combine_region(win, s);
    cairo_region_destroy(s);
}

/* mediana dos pixels visíveis: cabelo e braços esticados quase não puxam o ponto */
static void find_center(int i) {
    static int col[W], row[H];
    memset(col, 0, sizeof col); memset(row, 0, sizeof row);
    cairo_surface_flush(img[i]);
    unsigned char *d = cairo_image_surface_get_data(img[i]);
    int stride = cairo_image_surface_get_stride(img[i]), total = 0;
    for (int yy = 0; yy < H; yy++)
        for (int xx = 0; xx < W; xx++)
            if (((guint32 *)(d + yy * stride))[xx] >> 24 > 128) { col[xx]++; row[yy]++; total++; }
    for (int n = 0; cx[i] < W - 1 && (n += col[cx[i]]) < total / 2;) cx[i]++;
    for (int n = 0; cy[i] < H - 1 && (n += row[cy[i]]) < total / 2;) cy[i]++;
}

/* roda o hyprctl; TRUE se ele respondeu "ok" */
static gboolean hyprctl(const char *a, const char *b, const char *c) {
    char *argv[] = { "hyprctl", (char *)a, (char *)b, (char *)c, NULL }, *out = NULL;
    gboolean ok = g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, &out, NULL, NULL, NULL)
                  && out && g_str_has_prefix(out, "ok");
    g_free(out);
    return ok;
}

/* janela limpa: sem borda, sombra, blur ou escurecimento. Lua (0.55+) ou .conf antigo */
static void hypr_rules(void) {
    if (!g_getenv("HYPRLAND_INSTANCE_SIGNATURE")) return;
    if (!hyprctl("eval", "hl.window_rule({ name = 'konata-dancer', match = { class = '^konata-dancer$' }, "
            "float = true, border_size = 0, rounding = 0, no_blur = true, no_shadow = true, no_dim = true, "
            "opacity = '1.0 override 1.0 override' })", NULL))
        hyprctl("keyword", "windowrule", "match:class ^(konata-dancer)$, float on, border_size 0, rounding 0, "
            "no_blur on, no_shadow on, no_dim on, opacity 1.0 override 1.0 override");
}

/* "pin" do Hyprland: a janela passa a acompanhar os workspaces (é um liga/desliga) */
static void pin(void) {
    char *w = g_strdup_printf("pid:%d", (int)getpid());
    char *lua = g_strdup_printf("hl.dsp.window.pin({ window = '%s' })", w);
    if (!hyprctl("dispatch", lua, NULL)) hyprctl("dispatch", "pin", w);
    g_free(lua); g_free(w);
}

static gboolean on_draw(GtkWidget *w, cairo_t *cr, gpointer u) {
    static const double blue[] = { 1.0, 0.8, 0.6 };   /* 0000FF, 0000CC, 000099 */
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_rgba(cr, 0, 0, 0, 0);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    if (shadow)                                       /* rastro: quadros atrasados */
        for (int i = 2; i >= 0; i--) {
            cairo_set_source_rgba(cr, 0, 0, blue[i], (ghost ? .35 : .55) - i * .10);
            cairo_mask_surface(cr, img[SEQ[(frame - i + NSEQ) % NSEQ]], 0, 0);
        }
    cairo_set_source_surface(cr, img[SEQ[frame]], 0, 0);
    cairo_paint_with_alpha(cr, ghost ? .65 : 1.0);
    return TRUE;
}

static gboolean tick(gpointer u) {
    int f = (g_get_monotonic_time() - t0) * FPS / G_USEC_PER_SEC % NSEQ;
    if (f != frame) { frame = f; if (gtk_widget_get_visible(win)) { update_shape(); gtk_widget_queue_draw(win); } }
    return G_SOURCE_CONTINUE;
}

static void hide(void) { follow = FALSE; gtk_widget_hide(win); }

/* abre (ou traz) a janela no workspace atual */
static void show_here(void) {
    gtk_widget_hide(win);
    gdk_display_flush(gdk_display_get_default());
    follow = FALSE;
    gtk_widget_show_all(win);
    update_shape();
}

static GtkWidget *build_menu(void);
static gboolean refresh_tray(gpointer u) {
    app_indicator_set_menu(tray, GTK_MENU(build_menu()));
    return G_SOURCE_REMOVE;
}
static void changed(void) { save(); gtk_widget_queue_draw(win); g_idle_add(refresh_tray, NULL); }

static void on_shadow(GtkCheckMenuItem *i, gpointer u) { shadow = gtk_check_menu_item_get_active(i); changed(); }
static void on_ghost(GtkCheckMenuItem *i, gpointer u) { ghost = gtk_check_menu_item_get_active(i); changed(); }
static void on_follow(GtkCheckMenuItem *i, gpointer u) {
    if (gtk_check_menu_item_get_active(i) == follow) return;
    follow = !follow; pin(); changed();
}
static void on_about(void) {
    GtkWidget *d = gtk_message_dialog_new(NULL, 0, GTK_MESSAGE_INFO, GTK_BUTTONS_OK,
        "Konata Desktop Dancer\nPort nativo para Linux (Wayland)\nAnimação extraída do programa original.");
    gtk_window_set_resizable(GTK_WINDOW(d), FALSE);   /* tamanho fixo: Hyprland deixa flutuando */
    g_signal_connect(d, "response", G_CALLBACK(gtk_widget_destroy), NULL);
    gtk_widget_show(d);
}
static void on_quit(void) { save(); g_application_quit(g_application_get_default()); }

static GtkWidget *add(GtkWidget *m, GtkWidget *i, const char *sig, GCallback cb, gpointer u) {
    if (cb) g_signal_connect(i, sig, cb, u);
    gtk_menu_shell_append(GTK_MENU_SHELL(m), i);
    return i;
}

static GtkWidget *build_menu(void) {
    GtkWidget *m = gtk_menu_new(), *i;
    add(m, gtk_menu_item_new_with_label("Trazer para cá"), "activate", G_CALLBACK(show_here), NULL);
    i = gtk_check_menu_item_new_with_label("Transparente");
    gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(i), ghost);
    add(m, i, "toggled", G_CALLBACK(on_ghost), NULL);
    i = gtk_check_menu_item_new_with_label("Mostrar sombra");
    gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(i), shadow);
    add(m, i, "toggled", G_CALLBACK(on_shadow), NULL);
    add(m, gtk_separator_menu_item_new(), NULL, NULL, NULL);
    if (g_getenv("HYPRLAND_INSTANCE_SIGNATURE")) {
        i = gtk_check_menu_item_new_with_label("Seguir meus workspaces");
        gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(i), follow);
        add(m, i, "toggled", G_CALLBACK(on_follow), NULL);
    }
    add(m, gtk_menu_item_new_with_label("Esconder"), "activate", G_CALLBACK(hide), NULL);
    add(m, gtk_separator_menu_item_new(), NULL, NULL, NULL);
    add(m, gtk_menu_item_new_with_label("Sobre"), "activate", G_CALLBACK(on_about), NULL);
    add(m, gtk_menu_item_new_with_label("Sair"), "activate", G_CALLBACK(on_quit), NULL);
    gtk_widget_show_all(m);
    return m;
}

static gboolean on_press(GtkWidget *w, GdkEventButton *e, gpointer u) {
    if (e->type != GDK_BUTTON_PRESS) return TRUE;
    if (e->button == 3) {
        GtkWidget *m = build_menu();
        gtk_menu_attach_to_widget(GTK_MENU(m), w, NULL);
        gtk_menu_popup_at_pointer(GTK_MENU(m), (GdkEvent *)e);
    } else if (e->button == 1) {      /* arraste nativo de janela */
        gtk_window_begin_move_drag(GTK_WINDOW(win), e->button, e->x_root, e->y_root, e->time);
    }
    return TRUE;
}

static void startup(GApplication *app) {
    for (int i = 0; i < NIMG; i++) {
        char *p = g_strdup_printf("%s/frames/%03d.png", datadir, i);
        img[i] = cairo_image_surface_create_from_png(p);
        if (cairo_surface_status(img[i])) g_error("não consegui abrir %s", p);
        find_center(i);
        g_free(p);
    }
    load();

    hypr_rules();
    win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_application_add_window(GTK_APPLICATION(app), GTK_WINDOW(win));
    gtk_window_set_title(GTK_WINDOW(win), "Konata Desktop Dancer");
    gtk_window_set_decorated(GTK_WINDOW(win), FALSE);
    gtk_window_set_resizable(GTK_WINDOW(win), FALSE);   /* tamanho fixo = flutuante */
    g_signal_connect(win, "delete-event", G_CALLBACK(gtk_widget_hide_on_delete), NULL);
    gtk_widget_set_app_paintable(win, TRUE);
    GdkVisual *v = gdk_screen_get_rgba_visual(gtk_widget_get_screen(win));
    if (v) gtk_widget_set_visual(win, v);
    GtkWidget *a = gtk_drawing_area_new();
    gtk_widget_set_size_request(a, W, H);
    gtk_container_add(GTK_CONTAINER(win), a);
    gtk_widget_add_events(win, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(a, "draw", G_CALLBACK(on_draw), NULL);
    g_signal_connect(win, "button-press-event", G_CALLBACK(on_press), NULL);
    gtk_widget_show_all(win);
    update_shape();

    char *icons = g_strdup(datadir);
    tray = app_indicator_new_with_path(NS, NS, APP_INDICATOR_CATEGORY_APPLICATION_STATUS, icons);
    app_indicator_set_status(tray, APP_INDICATOR_STATUS_ACTIVE);
    refresh_tray(NULL);
    g_free(icons);
    t0 = g_get_monotonic_time();
    g_timeout_add(15, tick, NULL);
}

/* rodar "konata-dancer" de novo esconde/mostra; "--quit" fecha */
static int command_line(GApplication *app, GApplicationCommandLine *cl, gpointer u) {
    char **v = g_application_command_line_get_arguments(cl, NULL);
    if (v[1] && !g_strcmp0(v[1], "--quit")) on_quit();
    else if (g_application_command_line_get_is_remote(cl)) show_here();
    g_strfreev(v);
    return 0;
}

int main(int argc, char **argv) {
    g_set_prgname(NS);                  /* classe da janela no Hyprland */
    gdk_set_allowed_backends("wayland");
    char *exe = g_file_read_link("/proc/self/exe", NULL), *bin = g_path_get_dirname(exe);
    datadir = g_build_filename(bin, "..", "share", NS, NULL);
    if (!g_file_test(datadir, G_FILE_TEST_IS_DIR)) datadir = g_build_filename(bin, "assets", NULL);
    cfgpath = g_build_filename(g_get_user_config_dir(), NS ".ini", NULL);
    GtkApplication *app = gtk_application_new("io.github.vortexesk.KonataDancer", G_APPLICATION_HANDLES_COMMAND_LINE);
    g_signal_connect(app, "startup", G_CALLBACK(startup), NULL);
    g_signal_connect(app, "command-line", G_CALLBACK(command_line), NULL);
    return g_application_run(G_APPLICATION(app), argc, argv);
}
