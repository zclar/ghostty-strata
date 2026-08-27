#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef unsigned long GType;
typedef unsigned int guint;
typedef int gboolean;
typedef struct _GValue GValue;
typedef struct _GSignalInvocationHint GSignalInvocationHint;

typedef GType (*get_type_fn)(void);
typedef guint (*signal_lookup_fn)(const char *, GType);
typedef unsigned long (*signal_hook_fn)(guint, unsigned long,
    gboolean (*)(GSignalInvocationHint *, guint, const GValue *, void *),
    void *, void (*)(void *));
typedef void *(*value_object_fn)(const GValue *);
typedef gboolean (*type_check_fn)(void *, GType);
typedef void (*css_class_fn)(void *, const char *);
typedef gboolean (*has_css_class_fn)(void *, const char *);
typedef guint (*idle_add_fn)(gboolean (*)(void *), void *);
typedef guint (*timeout_add_fn)(guint, gboolean (*)(void *), void *);
typedef void *(*object_ref_fn)(void *);
typedef void (*object_unref_fn)(void *);
typedef gboolean (*widget_mapped_fn)(void *);
typedef void *(*widget_child_fn)(void *);
typedef void *(*widget_parent_fn)(void *);
typedef int (*widget_dimension_fn)(void *);
typedef void *(*menu_button_popover_fn)(void *);
typedef void (*widget_opacity_fn)(void *, double);
typedef void (*popover_arrow_fn)(void *, gboolean);
typedef struct {
  int x;
  int y;
  int width;
  int height;
} GdkRectangle;
typedef void (*popover_pointing_fn)(void *, const GdkRectangle *);
typedef void (*popover_offset_fn)(void *, int, int);
typedef void (*popover_present_fn)(void *);

/* Optional native renderer. These remain weak so the companion can still be
 * built on systems that only have the GTK runtime; CSS is the fallback. */
extern gboolean strata_border_renderer_attach(void *popover)
    __attribute__((weak));
extern void strata_border_renderer_start(void *popover, int mode)
    __attribute__((weak));
extern void strata_border_renderer_stop(void *popover)
    __attribute__((weak));
extern gboolean strata_hover_renderer_maybe_attach(void *widget)
    __attribute__((weak));
extern void strata_hover_renderer_scan_existing(void)
    __attribute__((weak));

static GType popover_type;
static GType menu_button_type;
static value_object_fn value_object;
static type_check_fn type_check;
static css_class_fn add_class;
static css_class_fn remove_class;
static has_css_class_fn has_class;
static object_unref_fn object_unref;
static object_ref_fn object_ref;
static timeout_add_fn timeout_add;
static widget_mapped_fn widget_mapped;
static widget_child_fn first_child;
static widget_child_fn next_sibling;
static widget_parent_fn get_parent;
static menu_button_popover_fn get_popover;
static widget_opacity_fn set_opacity;
static popover_arrow_fn set_has_arrow;
static popover_pointing_fn set_pointing_to;
static widget_dimension_fn get_width;
static widget_dimension_fn get_height;
static popover_offset_fn set_offset;
static popover_present_fn present_popover;
static GType image_type;
static int installed;

typedef struct {
  void *widget;
  guint step;
} DotReveal;

static const char *dot_classes[] = {
  "strata-dot-1", "strata-dot-2", "strata-dot-3",
  "strata-dot-4", "strata-dot-5", "strata-dot-6",
  "strata-dot-7", "strata-dot-8", "strata-dot-9"
};

static void clear_dot_classes(void *widget) {
  for (guint i = 0; i < 9; i++) remove_class(widget, dot_classes[i]);
}

static gboolean reveal_next_dot(void *data) {
  DotReveal *reveal = data;
  if (reveal->step > 0)
    remove_class(reveal->widget, dot_classes[reveal->step - 1]);
  add_class(reveal->widget, dot_classes[reveal->step]);
  reveal->step++;
  if (reveal->step < 9) {
    timeout_add(70, reveal_next_dot, reveal);
  } else {
    object_unref(reveal->widget);
    free(reveal);
  }
  return 0;
}

static void start_dot_reveal(void *widget) {
  DotReveal *reveal = calloc(1, sizeof(*reveal));
  if (!reveal) return;
  reveal->widget = object_ref(widget);
  timeout_add(530, reveal_next_dot, reveal);
}

static int selected_border_mode(void) {
  const char *config_home = getenv("XDG_CONFIG_HOME");
  const char *home = getenv("HOME");
  char path[1024];
  if (config_home && *config_home)
    snprintf(path, sizeof(path), "%s/ghostty/border-mode", config_home);
  else if (home && *home)
    snprintf(path, sizeof(path), "%s/.config/ghostty/border-mode", home);
  else
    return 0;

  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) return 0;
  char mode[32] = {0};
  ssize_t count = read(fd, mode, sizeof(mode) - 1);
  close(fd);
  if (count > 0 && strncmp(mode, "multipoint", 10) == 0) return 2;
  if (count > 0 && strncmp(mode, "fluorescent", 11) == 0) return 1;
  return 0;
}

static void hide_stock_menu_image(void *widget) {
  if (!widget || !first_child || !next_sibling || !image_type || !set_opacity)
    return;

  for (void *child = first_child(widget); child; child = next_sibling(child)) {
    if (type_check(child, image_type)) set_opacity(child, 0.0);
    hide_stock_menu_image(child);
  }
}

static void mark_menu_owner(void *widget, void *popover, gboolean open) {
  if (!widget || !first_child || !next_sibling || !get_popover) return;

  if (type_check(widget, menu_button_type) && get_popover(widget) == popover) {
    hide_stock_menu_image(widget);
    if (open && set_pointing_to && get_width && get_height) {
      GdkRectangle anchor = {0, 0, get_width(widget), get_height(widget) + 14};
      set_pointing_to(popover, &anchor);
    }
    clear_dot_classes(widget);
    if (open) {
      add_class(widget, "strata-menu-open");
      start_dot_reveal(widget);
    } else {
      remove_class(widget, "strata-menu-open");
    }
    return;
  }

  for (void *child = first_child(widget); child; child = next_sibling(child))
    mark_menu_owner(child, popover, open);
}

static void mark_menu_from_popover(void *popover, gboolean open) {
  if (!get_parent) return;
  void *root = popover;
  while (get_parent(root)) root = get_parent(root);
  mark_menu_owner(root, popover, open);
}

static void install_hooks(void);

static gboolean install_from_idle(void *data) {
  (void)data;
  install_hooks();
  return 0;
}

__attribute__((constructor))
static void strata_load(void) {
  unsetenv("LD_PRELOAD");
  idle_add_fn idle_add = dlsym(RTLD_DEFAULT, "g_idle_add");
  if (idle_add) idle_add(install_from_idle, NULL);
}

static gboolean deploy_after_frame(void *data) {
  void *widget = data;
  if (widget_mapped(widget)) {
    set_offset(widget, 0, 14);
    present_popover(widget);
    add_class(widget, "strata-deploy");
  }
  object_unref(widget);
  return 0;
}

static gboolean on_map(GSignalInvocationHint *hint, guint count,
                       const GValue *values, void *data) {
  (void)hint; (void)count; (void)data;
  void *widget = value_object(values);
  if (widget && strata_hover_renderer_maybe_attach)
    strata_hover_renderer_maybe_attach(widget);
  if (widget && type_check(widget, popover_type)) {
    gboolean warm = has_class(widget, "strata-warmed");
    if (!warm) {
      if (set_has_arrow) set_has_arrow(widget, 0);
      add_class(widget, "strata-warmed");
    }
    int border_mode = selected_border_mode();
    remove_class(widget, "strata-border-patrol");
    remove_class(widget, "strata-border-fluorescent");
    remove_class(widget, "strata-border-multipoint");
    add_class(widget, border_mode == 2 ? "strata-border-multipoint" :
        border_mode == 1 ? "strata-border-fluorescent" :
                           "strata-border-patrol");
    if (strata_border_renderer_attach &&
        strata_border_renderer_attach(widget)) {
      add_class(widget, "strata-native-border");
      strata_border_renderer_start(widget, border_mode);
    }
    mark_menu_from_popover(widget, 1);
    remove_class(widget, "strata-deploy");
    if (timeout_add && object_ref)
      timeout_add(warm ? 34 : 120, deploy_after_frame, object_ref(widget));
  }
  return 1;
}

static gboolean on_unmap(GSignalInvocationHint *hint, guint count,
                         const GValue *values, void *data) {
  (void)hint; (void)count; (void)data;
  void *widget = value_object(values);
  if (widget && type_check(widget, popover_type)) {
    if (strata_border_renderer_stop) strata_border_renderer_stop(widget);
    mark_menu_from_popover(widget, 0);
    remove_class(widget, "strata-deploy");
  }
  return 1;
}

static void install_hooks(void) {
  if (installed) return;

  get_type_fn widget_get_type = dlsym(RTLD_DEFAULT, "gtk_widget_get_type");
  get_type_fn popover_get_type = dlsym(RTLD_DEFAULT, "gtk_popover_get_type");
  get_type_fn menu_button_get_type =
      dlsym(RTLD_DEFAULT, "gtk_menu_button_get_type");
  signal_lookup_fn signal_lookup = dlsym(RTLD_DEFAULT, "g_signal_lookup");
  signal_hook_fn add_hook = dlsym(RTLD_DEFAULT, "g_signal_add_emission_hook");
  value_object = dlsym(RTLD_DEFAULT, "g_value_get_object");
  type_check = dlsym(RTLD_DEFAULT, "g_type_check_instance_is_a");
  add_class = dlsym(RTLD_DEFAULT, "gtk_widget_add_css_class");
  remove_class = dlsym(RTLD_DEFAULT, "gtk_widget_remove_css_class");
  has_class = dlsym(RTLD_DEFAULT, "gtk_widget_has_css_class");
  object_unref = dlsym(RTLD_DEFAULT, "g_object_unref");
  object_ref = dlsym(RTLD_DEFAULT, "g_object_ref");
  timeout_add = dlsym(RTLD_DEFAULT, "g_timeout_add");
  widget_mapped = dlsym(RTLD_DEFAULT, "gtk_widget_get_mapped");
  first_child = dlsym(RTLD_DEFAULT, "gtk_widget_get_first_child");
  next_sibling = dlsym(RTLD_DEFAULT, "gtk_widget_get_next_sibling");
  get_parent = dlsym(RTLD_DEFAULT, "gtk_widget_get_parent");
  get_popover = dlsym(RTLD_DEFAULT, "gtk_menu_button_get_popover");
  set_opacity = dlsym(RTLD_DEFAULT, "gtk_widget_set_opacity");
  set_has_arrow = dlsym(RTLD_DEFAULT, "gtk_popover_set_has_arrow");
  set_pointing_to = dlsym(RTLD_DEFAULT, "gtk_popover_set_pointing_to");
  get_width = dlsym(RTLD_DEFAULT, "gtk_widget_get_width");
  get_height = dlsym(RTLD_DEFAULT, "gtk_widget_get_height");
  set_offset = dlsym(RTLD_DEFAULT, "gtk_popover_set_offset");
  present_popover = dlsym(RTLD_DEFAULT, "gtk_popover_present");
  get_type_fn image_get_type = dlsym(RTLD_DEFAULT, "gtk_image_get_type");

  if (!widget_get_type || !popover_get_type || !menu_button_get_type ||
      !signal_lookup || !add_hook ||
      !value_object || !type_check || !add_class || !remove_class || !has_class ||
      !object_unref || !object_ref || !timeout_add || !widget_mapped ||
      !first_child || !next_sibling || !get_parent || !get_popover ||
      !set_opacity || !set_pointing_to || !get_width || !get_height ||
      !set_offset || !present_popover || !image_get_type) return;

  GType widget_type = widget_get_type();
  popover_type = popover_get_type();
  menu_button_type = menu_button_get_type();
  image_type = image_get_type();
  guint map_signal = signal_lookup("map", widget_type);
  guint unmap_signal = signal_lookup("unmap", widget_type);
  if (!map_signal || !unmap_signal) return;

  installed = 1;
  if (map_signal) add_hook(map_signal, 0, on_map, NULL, NULL);
  if (unmap_signal) add_hook(unmap_signal, 0, on_unmap, NULL, NULL);
  if (strata_hover_renderer_scan_existing)
    strata_hover_renderer_scan_existing();
}
