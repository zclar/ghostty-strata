#include "strata-border-renderer.h"

#include <gtk/gtk.h>
#include <math.h>

typedef enum {
  STRATA_BORDER_PATROL,
  STRATA_BORDER_FLUORESCENT,
} StrataBorderMode;

typedef struct _StrataBorder StrataBorder;
typedef struct _StrataBorderClass StrataBorderClass;

struct _StrataBorder {
  GtkWidget parent_instance;
  GtkWidget *target;
  GskPath *path;
  GskPathMeasure *measure;
  graphene_rect_t cached_bounds;
  gint64 start_time;
  guint tick_id;
  StrataBorderMode mode;
  gboolean running;
};

struct _StrataBorderClass {
  GtkWidgetClass parent_class;
};

G_DEFINE_TYPE(StrataBorder, strata_border, GTK_TYPE_WIDGET)

static GQuark renderer_quark;

static float ease_in_out(float value) {
  value = CLAMP(value, 0.0f, 1.0f);
  return value * value * (3.0f - 2.0f * value);
}

static float fluorescent_level(float value) {
  static const struct { float at, level; } keys[] = {
    {0.00f, 0.00f}, {0.08f, 0.34f}, {0.12f, 0.00f},
    {0.21f, 0.82f}, {0.27f, 0.20f}, {0.34f, 0.00f},
    {0.45f, 1.00f}, {0.52f, 0.42f}, {0.60f, 0.86f},
    {0.68f, 0.12f}, {0.74f, 0.12f}, {0.75f, 1.00f},
    {0.83f, 0.58f}, {0.90f, 0.82f}, {1.00f, 0.82f},
  };
  for (guint i = 1; i < G_N_ELEMENTS(keys); i++) {
    if (value <= keys[i].at) {
      float span = keys[i].at - keys[i - 1].at;
      float mix = span > 0 ? (value - keys[i - 1].at) / span : 1.0f;
      return keys[i - 1].level + (keys[i].level - keys[i - 1].level) * mix;
    }
  }
  return keys[G_N_ELEMENTS(keys) - 1].level;
}

static gboolean same_bounds(const graphene_rect_t *a,
                            const graphene_rect_t *b) {
  return fabsf(a->origin.x - b->origin.x) < 0.25f &&
         fabsf(a->origin.y - b->origin.y) < 0.25f &&
         fabsf(a->size.width - b->size.width) < 0.25f &&
         fabsf(a->size.height - b->size.height) < 0.25f;
}

static void rebuild_path(StrataBorder *self, const graphene_rect_t *bounds) {
  if (self->path) gsk_path_unref(self->path);
  if (self->measure) gsk_path_measure_unref(self->measure);

  self->cached_bounds = *bounds;
  GskRoundedRect rounded;
  gsk_rounded_rect_init_from_rect(&rounded, bounds, 12.0f);
  GskPathBuilder *builder = gsk_path_builder_new();
  gsk_path_builder_add_rounded_rect(builder, &rounded);
  self->path = gsk_path_builder_free_to_path(builder);
  self->measure = gsk_path_measure_new(self->path);
}

static void strata_border_snapshot(GtkWidget *widget, GtkSnapshot *snapshot) {
  StrataBorder *self = (StrataBorder *)widget;
  if (!self->target || !gtk_widget_get_mapped(self->target)) return;

  graphene_rect_t bounds;
  if (!gtk_widget_compute_bounds(self->target, widget, &bounds)) return;
  bounds.origin.x += 1.0f;
  bounds.origin.y += 1.0f;
  bounds.size.width = MAX(0.0f, bounds.size.width - 2.0f);
  bounds.size.height = MAX(0.0f, bounds.size.height - 2.0f);
  if (!self->path || !same_bounds(&bounds, &self->cached_bounds))
    rebuild_path(self, &bounds);

  gint64 now = g_get_monotonic_time();
  float elapsed = (now - self->start_time) / 1000000.0f;
  if (elapsed < 0.69f) return;

  GdkRGBA amber = {0.784, 0.451, 0.118, 1.0};
  GskStroke *stroke = gsk_stroke_new(2.0f);

  if (self->mode == STRATA_BORDER_PATROL) {
    float progress = ease_in_out((elapsed - 0.69f) / 0.52f);
    if (progress < 0.999f) {
      GskPathPoint start, end;
      float length = gsk_path_measure_get_length(self->measure);
      gsk_path_measure_get_point(self->measure, 0.0f, &start);
      gsk_path_measure_get_point(self->measure, length * progress, &end);
      GskPathBuilder *builder = gsk_path_builder_new();
      gsk_path_builder_add_segment(builder, self->path, &start, &end);
      GskPath *segment = gsk_path_builder_free_to_path(builder);
      gtk_snapshot_append_stroke(snapshot, segment, stroke, &amber);
      gsk_path_unref(segment);
    } else {
      gtk_snapshot_append_stroke(snapshot, self->path, stroke, &amber);
    }
  } else {
    float progress = CLAMP((elapsed - 0.69f) / 0.76f, 0.0f, 1.0f);
    float level = fluorescent_level(progress);
    if (level > 0.01f) {
      amber.alpha = level;
      GskRoundedRect glow_rect;
      gsk_rounded_rect_init_from_rect(&glow_rect, &bounds, 12.0f);
      GdkRGBA glow = amber;
      glow.alpha *= 0.28f;
      gtk_snapshot_append_outset_shadow(snapshot, &glow_rect, &glow,
                                        0, 0, 0, 5.0f);
      gtk_snapshot_append_stroke(snapshot, self->path, stroke, &amber);
    }
  }

  gsk_stroke_free(stroke);
}

static gboolean border_tick(GtkWidget *widget, GdkFrameClock *clock,
                            gpointer data) {
  (void)clock; (void)data;
  StrataBorder *self = (StrataBorder *)widget;
  if (!self->running) return G_SOURCE_REMOVE;
  gtk_widget_queue_draw(widget);
  return G_SOURCE_CONTINUE;
}

static void strata_border_dispose(GObject *object) {
  StrataBorder *self = (StrataBorder *)object;
  if (self->tick_id) gtk_widget_remove_tick_callback(GTK_WIDGET(self), self->tick_id);
  self->tick_id = 0;
  g_clear_pointer(&self->path, gsk_path_unref);
  g_clear_pointer(&self->measure, gsk_path_measure_unref);
  self->target = NULL;
  G_OBJECT_CLASS(strata_border_parent_class)->dispose(object);
}

static void strata_border_class_init(StrataBorderClass *klass) {
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS(klass);
  GObjectClass *object_class = G_OBJECT_CLASS(klass);
  widget_class->snapshot = strata_border_snapshot;
  object_class->dispose = strata_border_dispose;
}

static void strata_border_init(StrataBorder *self) {
  gtk_widget_set_can_target(GTK_WIDGET(self), FALSE);
  gtk_widget_set_hexpand(GTK_WIDGET(self), TRUE);
  gtk_widget_set_vexpand(GTK_WIDGET(self), TRUE);
  gtk_widget_set_halign(GTK_WIDGET(self), GTK_ALIGN_FILL);
  gtk_widget_set_valign(GTK_WIDGET(self), GTK_ALIGN_FILL);
}

static GtkWidget *find_first_stack(GtkWidget *widget) {
  if (GTK_IS_STACK(widget)) return widget;
  for (GtkWidget *child = gtk_widget_get_first_child(widget); child;
       child = gtk_widget_get_next_sibling(child)) {
    GtkWidget *found = find_first_stack(child);
    if (found) return found;
  }
  return NULL;
}

gboolean strata_border_renderer_attach(void *popover_ptr) {
  GtkPopover *popover = GTK_POPOVER(popover_ptr);
  if (!renderer_quark)
    renderer_quark = g_quark_from_static_string("strata-native-border-renderer");
  if (g_object_get_qdata(G_OBJECT(popover), renderer_quark)) return TRUE;

  GtkWidget *content = gtk_popover_get_child(popover);
  if (!content) return FALSE;
  GtkWidget *stack = find_first_stack(content);
  GtkWidget *section = stack ? gtk_widget_get_first_child(stack) : NULL;
  GtkWidget *target = section ? gtk_widget_get_first_child(section) : NULL;
  if (!target) return FALSE;

  GtkWidget *overlay = gtk_overlay_new();
  g_object_ref(content);
  gtk_popover_set_child(popover, NULL);
  gtk_overlay_set_child(GTK_OVERLAY(overlay), content);
  g_object_unref(content);

  StrataBorder *renderer = g_object_new(strata_border_get_type(), NULL);
  renderer->target = target;
  gtk_overlay_add_overlay(GTK_OVERLAY(overlay), GTK_WIDGET(renderer));
  gtk_popover_set_child(popover, overlay);
  g_object_set_qdata(G_OBJECT(popover), renderer_quark, renderer);
  return TRUE;
}

void strata_border_renderer_start(void *popover_ptr, gboolean fluorescent) {
  if (!renderer_quark) return;
  StrataBorder *self = g_object_get_qdata(G_OBJECT(popover_ptr), renderer_quark);
  if (!self) return;
  self->mode = fluorescent ? STRATA_BORDER_FLUORESCENT : STRATA_BORDER_PATROL;
  self->start_time = g_get_monotonic_time();
  self->running = TRUE;
  if (!self->tick_id)
    self->tick_id = gtk_widget_add_tick_callback(GTK_WIDGET(self), border_tick,
                                                 NULL, NULL);
  gtk_widget_queue_draw(GTK_WIDGET(self));
}

void strata_border_renderer_stop(void *popover_ptr) {
  if (!renderer_quark) return;
  StrataBorder *self = g_object_get_qdata(G_OBJECT(popover_ptr), renderer_quark);
  if (!self) return;
  self->running = FALSE;
  if (self->tick_id) {
    gtk_widget_remove_tick_callback(GTK_WIDGET(self), self->tick_id);
    self->tick_id = 0;
  }
  gtk_widget_queue_draw(GTK_WIDGET(self));
}
