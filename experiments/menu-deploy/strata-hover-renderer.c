#include "strata-hover-renderer.h"

#include <gtk/gtk.h>
#include <math.h>
#include <string.h>

typedef enum {
  STRATA_GLYPH_MINIMIZE,
  STRATA_GLYPH_MAXIMIZE,
  STRATA_GLYPH_CLOSE,
  STRATA_GLYPH_TABS,
  STRATA_GLYPH_MENU,
  STRATA_GLYPH_NEW_TAB,
  STRATA_GLYPH_SPLIT,
} StrataGlyph;

typedef struct _StrataHover StrataHover;
typedef struct _StrataHoverClass StrataHoverClass;

struct _StrataHover {
  GtkWidget parent_instance;
  GtkWidget *button;
  gint64 start_time;
  guint tick_id;
  StrataGlyph glyph;
  gboolean hovering;
};

struct _StrataHoverClass { GtkWidgetClass parent_class; };

G_DEFINE_TYPE(StrataHover, strata_hover, GTK_TYPE_WIDGET)

static GQuark hover_quark;

static const graphene_point_t minimize_points[] = {
  {8, 23}, {12, 23}, {16, 23}, {20, 23}, {24, 23},
};
static const graphene_point_t maximize_points[] = {
  {10, 17}, {16, 17}, {22, 17}, {10, 23},
  {22, 23}, {10, 29}, {16, 29}, {22, 29},
};
static const graphene_point_t close_points[] = {
  {10, 17}, {22, 17}, {13, 20}, {19, 20}, {16, 23},
  {13, 26}, {19, 26}, {10, 29}, {22, 29},
};
static const graphene_point_t tabs_points[] = {
  {10, 17}, {16, 17}, {22, 17}, {10, 23}, {16, 23},
  {22, 23}, {10, 29}, {16, 29}, {22, 29},
};
static const graphene_point_t menu_points[] = {
  {8, 18}, {12, 18}, {16, 18}, {20, 18}, {24, 18},
  {12, 23}, {16, 23}, {20, 23}, {16, 28},
};
static const graphene_point_t new_tab_points[] = {
  {16, 15}, {16, 19}, {8, 23}, {12, 23}, {16, 23},
  {20, 23}, {24, 23}, {16, 27}, {16, 31},
};
static const graphene_point_t split_points[] = {
  {10, 18}, {22, 18}, {13, 23}, {19, 23}, {16, 28},
};

static void glyph_points(StrataGlyph glyph, const graphene_point_t **points,
                         guint *count) {
  switch (glyph) {
    case STRATA_GLYPH_MINIMIZE: *points = minimize_points; *count = G_N_ELEMENTS(minimize_points); break;
    case STRATA_GLYPH_MAXIMIZE: *points = maximize_points; *count = G_N_ELEMENTS(maximize_points); break;
    case STRATA_GLYPH_CLOSE: *points = close_points; *count = G_N_ELEMENTS(close_points); break;
    case STRATA_GLYPH_TABS: *points = tabs_points; *count = G_N_ELEMENTS(tabs_points); break;
    case STRATA_GLYPH_MENU: *points = menu_points; *count = G_N_ELEMENTS(menu_points); break;
    case STRATA_GLYPH_NEW_TAB: *points = new_tab_points; *count = G_N_ELEMENTS(new_tab_points); break;
    case STRATA_GLYPH_SPLIT: *points = split_points; *count = G_N_ELEMENTS(split_points); break;
  }
}

static float ease_out(float value) {
  value = CLAMP(value, 0.0f, 1.0f);
  float inverse = 1.0f - value;
  return 1.0f - inverse * inverse * inverse;
}

static void strata_hover_snapshot(GtkWidget *widget, GtkSnapshot *snapshot) {
  StrataHover *self = (StrataHover *)widget;
  if (!self->hovering || !self->button) return;

  graphene_rect_t bounds;
  if (!gtk_widget_compute_bounds(self->button, widget, &bounds)) return;
  float elapsed = (g_get_monotonic_time() - self->start_time) / 1000000.0f;
  float rise = ease_out(elapsed / 0.28f);

  GskRoundedRect clip;
  gsk_rounded_rect_init_from_rect(&clip, &bounds, 6.0f);
  gtk_snapshot_push_rounded_clip(snapshot, &clip);
  graphene_rect_t fill = GRAPHENE_RECT_INIT(
      bounds.origin.x,
      bounds.origin.y + bounds.size.height * (1.0f - rise),
      bounds.size.width,
      bounds.size.height * rise);
  GdkRGBA wash = {0.918, 0.522, 0.114, 0.22};
  gtk_snapshot_append_color(snapshot, &wash, &fill);
  gtk_snapshot_pop(snapshot);

  const graphene_point_t *points;
  guint count;
  glyph_points(self->glyph, &points, &count);
  guint visible = MIN(count, (guint)floorf(CLAMP(elapsed / 0.38f, 0, 1) * (count + 1)));
  GdkRGBA amber = {0.918, 0.522, 0.114, 1.0};
  for (guint i = 0; i < visible; i++) {
    graphene_point_t center = {
      bounds.origin.x + points[i].x,
      bounds.origin.y + points[i].y,
    };
    GskPathBuilder *builder = gsk_path_builder_new();
    gsk_path_builder_add_circle(builder, &center, 1.3f);
    GskPath *dot = gsk_path_builder_free_to_path(builder);
    gtk_snapshot_append_fill(snapshot, dot, GSK_FILL_RULE_WINDING, &amber);
    gsk_path_unref(dot);
  }
}

static gboolean hover_tick(GtkWidget *widget, GdkFrameClock *clock,
                           gpointer data) {
  (void)clock; (void)data;
  StrataHover *self = (StrataHover *)widget;
  if (!self->hovering) return G_SOURCE_REMOVE;
  gtk_widget_queue_draw(widget);
  return G_SOURCE_CONTINUE;
}

static void hover_enter(GtkEventControllerMotion *controller,
                        double x, double y, gpointer data) {
  (void)controller; (void)x; (void)y;
  StrataHover *self = data;
  self->hovering = TRUE;
  self->start_time = g_get_monotonic_time();
  gtk_widget_add_css_class(self->button, "strata-native-hover-active");
  if (!self->tick_id)
    self->tick_id = gtk_widget_add_tick_callback(GTK_WIDGET(self), hover_tick,
                                                 NULL, NULL);
  gtk_widget_queue_draw(GTK_WIDGET(self));
}

static void hover_leave(GtkEventControllerMotion *controller, gpointer data) {
  (void)controller;
  StrataHover *self = data;
  self->hovering = FALSE;
  gtk_widget_remove_css_class(self->button, "strata-native-hover-active");
  if (self->tick_id) {
    gtk_widget_remove_tick_callback(GTK_WIDGET(self), self->tick_id);
    self->tick_id = 0;
  }
  gtk_widget_queue_draw(GTK_WIDGET(self));
}

static void strata_hover_dispose(GObject *object) {
  StrataHover *self = (StrataHover *)object;
  if (self->tick_id)
    gtk_widget_remove_tick_callback(GTK_WIDGET(self), self->tick_id);
  self->tick_id = 0;
  self->button = NULL;
  G_OBJECT_CLASS(strata_hover_parent_class)->dispose(object);
}

static void strata_hover_class_init(StrataHoverClass *klass) {
  GTK_WIDGET_CLASS(klass)->snapshot = strata_hover_snapshot;
  G_OBJECT_CLASS(klass)->dispose = strata_hover_dispose;
}

static void strata_hover_init(StrataHover *self) {
  gtk_widget_set_can_target(GTK_WIDGET(self), FALSE);
  gtk_widget_set_overflow(GTK_WIDGET(self), GTK_OVERFLOW_VISIBLE);
  gtk_widget_set_hexpand(GTK_WIDGET(self), TRUE);
  gtk_widget_set_vexpand(GTK_WIDGET(self), TRUE);
}

static gboolean ancestor_named(GtkWidget *widget, const char *fragment) {
  for (GtkWidget *parent = gtk_widget_get_parent(widget); parent;
       parent = gtk_widget_get_parent(parent)) {
    const char *name = G_OBJECT_TYPE_NAME(parent);
    if (name && strstr(name, fragment)) return TRUE;
  }
  return FALSE;
}

static gboolean classify_button(GtkWidget *button, StrataGlyph *glyph) {
  if (gtk_widget_has_css_class(button, "minimize")) { *glyph = STRATA_GLYPH_MINIMIZE; return TRUE; }
  if (gtk_widget_has_css_class(button, "maximize")) { *glyph = STRATA_GLYPH_MAXIMIZE; return TRUE; }
  if (gtk_widget_has_css_class(button, "close")) { *glyph = STRATA_GLYPH_CLOSE; return TRUE; }
  if (ancestor_named(button, "SplitButton")) {
    *glyph = ancestor_named(button, "MenuButton") ? STRATA_GLYPH_SPLIT : STRATA_GLYPH_NEW_TAB;
    return TRUE;
  }
  if (ancestor_named(button, "MenuButton")) { *glyph = STRATA_GLYPH_MENU; return TRUE; }
  if (GTK_IS_TOGGLE_BUTTON(button) && ancestor_named(button, "TabBar")) {
    *glyph = STRATA_GLYPH_TABS;
    return TRUE;
  }
  return FALSE;
}

gboolean strata_hover_renderer_maybe_attach(void *widget_ptr) {
  GtkWidget *button = widget_ptr;
  if (!GTK_IS_BUTTON(button)) return FALSE;
  if (!hover_quark)
    hover_quark = g_quark_from_static_string("strata-native-hover-renderer");
  if (g_object_get_qdata(G_OBJECT(button), hover_quark)) return TRUE;

  StrataGlyph glyph;
  if (!classify_button(button, &glyph)) return FALSE;
  GtkWidget *content = gtk_button_get_child(GTK_BUTTON(button));
  if (!content) return FALSE;

  GtkWidget *overlay = gtk_overlay_new();
  gtk_widget_set_overflow(overlay, GTK_OVERFLOW_VISIBLE);
  g_object_ref(content);
  gtk_button_set_child(GTK_BUTTON(button), overlay);
  gtk_overlay_set_child(GTK_OVERLAY(overlay), content);
  g_object_unref(content);

  StrataHover *renderer = g_object_new(strata_hover_get_type(), NULL);
  renderer->button = button;
  renderer->glyph = glyph;
  gtk_overlay_add_overlay(GTK_OVERLAY(overlay), GTK_WIDGET(renderer));

  GtkEventController *motion = gtk_event_controller_motion_new();
  g_signal_connect(motion, "enter", G_CALLBACK(hover_enter), renderer);
  g_signal_connect(motion, "leave", G_CALLBACK(hover_leave), renderer);
  gtk_widget_add_controller(button, motion);
  gtk_widget_add_css_class(button, "strata-native-hover");
  g_object_set_qdata(G_OBJECT(button), hover_quark, renderer);
  return TRUE;
}
