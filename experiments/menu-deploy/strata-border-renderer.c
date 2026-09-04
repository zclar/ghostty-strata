#include "strata-border-renderer.h"

#include <gtk/gtk.h>
#include <math.h>

typedef enum {
  STRATA_BORDER_PATROL,
  STRATA_BORDER_FLUORESCENT,
  STRATA_BORDER_MULTIPOINT,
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
  float start_delay;
  float corner_radius;
  guint segment_count;
  gboolean inline_renderer;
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

static float ignition_level(float local) {
  if (local <= 0.0f) return 0.0f;
  if (local < 0.07f) return 0.14f * (local / 0.07f);
  if (local < 0.13f) return 0.14f + 0.76f * ((local - 0.07f) / 0.06f);
  if (local < 0.21f) return 0.90f;
  if (local < 0.29f) return 0.90f - 0.66f * ((local - 0.21f) / 0.08f);
  if (local < 0.37f) return 0.24f;
  if (local < 0.45f) return 0.24f + 0.76f * ((local - 0.37f) / 0.08f);
  return 1.0f;
}

static float fluorescent_level(float progress) {
  return ignition_level(progress - 0.08f);
}

static float circular_distance(float a, float b) {
  float distance = fabsf(a - b);
  return MIN(distance, 1.0f - distance);
}

static float multipoint_level(float progress, float position) {
  /* Independent strike points propagate into neighboring arcs. */
  static const struct { float position, time; } seeds[] = {
    {0.04f, 0.00f}, {0.31f, 0.14f}, {0.58f, 0.05f}, {0.84f, 0.22f},
  };
  float delay = 1.0f;
  for (guint i = 0; i < G_N_ELEMENTS(seeds); i++) {
    float candidate = seeds[i].time +
        circular_distance(position, seeds[i].position) * 0.90f;
    delay = MIN(delay, candidate);
  }
  return ignition_level(progress - delay);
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
  gsk_rounded_rect_init_from_rect(&rounded, bounds, self->corner_radius);
  GskPathBuilder *builder = gsk_path_builder_new();
  gsk_path_builder_add_rounded_rect(builder, &rounded);
  self->path = gsk_path_builder_free_to_path(builder);
  self->measure = gsk_path_measure_new(self->path);
}

static void strata_border_snapshot(GtkWidget *widget, GtkSnapshot *snapshot) {
  StrataBorder *self = (StrataBorder *)widget;
  if (!self->running || !self->target ||
      !gtk_widget_get_mapped(self->target)) return;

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
  if (elapsed < self->start_delay) return;

  GdkRGBA amber = {0.949, 0.604, 0.141, 1.0};
  gtk_widget_get_color(self->target, &amber);
  GskStroke *stroke = gsk_stroke_new(2.0f);

  if (self->mode == STRATA_BORDER_PATROL) {
    float progress = ease_in_out((elapsed - self->start_delay) / 0.52f);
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
  } else if (self->mode == STRATA_BORDER_FLUORESCENT) {
    float progress = CLAMP((elapsed - self->start_delay) / 0.76f, 0.0f, 1.0f);
    float level = fluorescent_level(progress);
    if (progress > 0.86f)
      level += (1.0f - level) * ((progress - 0.86f) / 0.14f);
    if (level > 0.01f) {
      GdkRGBA glow = amber;
      glow.alpha = level * 0.20f;
      GskStroke *glow_stroke = gsk_stroke_new(6.0f);
      gtk_snapshot_append_stroke(snapshot, self->path, glow_stroke, &glow);
      gsk_stroke_free(glow_stroke);
      amber.alpha = level;
      gtk_snapshot_append_stroke(snapshot, self->path, stroke, &amber);
    }
  } else {
    float progress = CLAMP((elapsed - self->start_delay) / 0.90f, 0.0f, 1.0f);
    if (progress >= 0.999f) {
      GdkRGBA glow = amber;
      glow.alpha = 0.20f;
      GskStroke *glow_stroke = gsk_stroke_new(6.0f);
      gtk_snapshot_append_stroke(snapshot, self->path, glow_stroke, &glow);
      gsk_stroke_free(glow_stroke);
      gtk_snapshot_append_stroke(snapshot, self->path, stroke, &amber);
      gsk_stroke_free(stroke);
      return;
    }
    float length = gsk_path_measure_get_length(self->measure);
    /* Compact rows expose segment boundaries more readily than full menus.
     * Supersample the identical ignition field without changing its timing,
     * seeds, stroke, or glow. */
    const guint segment_count = self->segment_count;
    for (guint i = 0; i < segment_count; i++) {
      float level = multipoint_level(progress,
                                     (i + 0.5f) / segment_count);
      if (progress > 0.86f)
        level += (1.0f - level) * ((progress - 0.86f) / 0.14f);
      if (level <= 0.01f) continue;

      GskPathPoint start, end;
      /* Butt-ended GSK strokes can expose subpixel cracks on compact paths.
       * A fixed subpixel join closes them without the bright accumulation
       * caused by the menu renderer's intentionally wider overlap. */
      float overlap = self->inline_renderer ? 0.35f : length * 0.0025f;
      float from = MAX(0.0f, length * i / segment_count - overlap);
      float to = MIN(length, length * (i + 1) / segment_count + overlap);
      gsk_path_measure_get_point(self->measure, from, &start);
      gsk_path_measure_get_point(self->measure, to, &end);
      GskPathBuilder *builder = gsk_path_builder_new();
      gsk_path_builder_add_segment(builder, self->path, &start, &end);
      GskPath *segment_path = gsk_path_builder_free_to_path(builder);

      GdkRGBA glow = amber;
      glow.alpha = level * 0.27f;
      GskStroke *glow_stroke = gsk_stroke_new(8.0f);
      gtk_snapshot_append_stroke(snapshot, segment_path, glow_stroke, &glow);
      gsk_stroke_free(glow_stroke);

      GdkRGBA lit = amber;
      lit.alpha = level;
      gtk_snapshot_append_stroke(snapshot, segment_path, stroke, &lit);
      gsk_path_unref(segment_path);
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
  float duration = self->mode == STRATA_BORDER_PATROL ? 0.52f
      : self->mode == STRATA_BORDER_FLUORESCENT ? 0.76f : 0.90f;
  float elapsed = (g_get_monotonic_time() - self->start_time) / 1000000.0f;
  if (elapsed >= self->start_delay + duration) {
    /* The snapshot function preserves the completed frame. Stop asking the
     * compositor for identical frames until the next explicit restart. */
    self->tick_id = 0;
    return G_SOURCE_REMOVE;
  }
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
  self->start_delay = 0.69f;
  self->corner_radius = 12.0f;
  self->segment_count = 24;
  gtk_widget_set_can_target(GTK_WIDGET(self), FALSE);
  gtk_widget_set_hexpand(GTK_WIDGET(self), TRUE);
  gtk_widget_set_vexpand(GTK_WIDGET(self), TRUE);
  gtk_widget_set_halign(GTK_WIDGET(self), GTK_ALIGN_FILL);
  gtk_widget_set_valign(GTK_WIDGET(self), GTK_ALIGN_FILL);
}

gboolean strata_border_renderer_attach_inline(void *widget_ptr) {
  GtkWidget *widget = GTK_WIDGET(widget_ptr);
  if (!renderer_quark)
    renderer_quark = g_quark_from_static_string("strata-native-border-renderer");
  if (g_object_get_qdata(G_OBJECT(widget), renderer_quark)) return TRUE;

  StrataBorder *renderer = g_object_new(strata_border_get_type(), NULL);
  renderer->target = widget;
  renderer->start_delay = 0.0f;
  /* The path is inset by one pixel in snapshot(). Match each visible CSS
   * radius after that inset: overview cards are 14px, compact rows 12px. */
  renderer->corner_radius = gtk_widget_has_css_class(widget, "card")
      ? 13.0f : 11.0f;
  renderer->inline_renderer = TRUE;
  /* Large card paths hide joins cleanly at half the compact-row density. */
  renderer->segment_count = gtk_widget_has_css_class(widget, "card")
      ? 96 : 192;
  if (GTK_IS_OVERLAY(widget))
    gtk_overlay_add_overlay(GTK_OVERLAY(widget), GTK_WIDGET(renderer));
  else
    gtk_widget_set_parent(GTK_WIDGET(renderer), widget);
  g_object_set_qdata(G_OBJECT(widget), renderer_quark, renderer);
  return TRUE;
}

void strata_border_renderer_start_inline(void *widget_ptr) {
  if (!renderer_quark) return;
  StrataBorder *self =
      g_object_get_qdata(G_OBJECT(widget_ptr), renderer_quark);
  if (!self) return;
  self->mode = STRATA_BORDER_MULTIPOINT;
  self->start_time = g_get_monotonic_time();
  self->running = TRUE;
  if (!self->tick_id)
    self->tick_id = gtk_widget_add_tick_callback(GTK_WIDGET(self), border_tick,
                                                 NULL, NULL);
  gtk_widget_queue_draw(GTK_WIDGET(self));
}

void strata_border_renderer_stop_inline(void *widget_ptr) {
  if (!renderer_quark) return;
  StrataBorder *self =
      g_object_get_qdata(G_OBJECT(widget_ptr), renderer_quark);
  if (!self) return;
  self->running = FALSE;
  if (self->tick_id) {
    gtk_widget_remove_tick_callback(GTK_WIDGET(self), self->tick_id);
    self->tick_id = 0;
  }
  gtk_widget_queue_draw(GTK_WIDGET(self));
}

void strata_border_renderer_detach_inline(void *widget_ptr) {
  if (!renderer_quark) return;
  StrataBorder *self =
      g_object_get_qdata(G_OBJECT(widget_ptr), renderer_quark);
  if (!self) return;
  strata_border_renderer_stop_inline(widget_ptr);
  g_object_set_qdata(G_OBJECT(widget_ptr), renderer_quark, NULL);
  if (gtk_widget_get_parent(GTK_WIDGET(self)) == GTK_WIDGET(widget_ptr)) {
    if (GTK_IS_OVERLAY(widget_ptr))
      gtk_overlay_remove_overlay(GTK_OVERLAY(widget_ptr), GTK_WIDGET(self));
    else
      gtk_widget_unparent(GTK_WIDGET(self));
  }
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

void strata_border_renderer_start(void *popover_ptr, int mode) {
  if (!renderer_quark) return;
  StrataBorder *self = g_object_get_qdata(G_OBJECT(popover_ptr), renderer_quark);
  if (!self) return;
  self->mode = mode == 2 ? STRATA_BORDER_MULTIPOINT :
               mode == 1 ? STRATA_BORDER_FLUORESCENT :
                           STRATA_BORDER_PATROL;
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
