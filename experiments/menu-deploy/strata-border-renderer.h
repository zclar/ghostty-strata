#pragma once

#include <glib.h>

gboolean strata_border_renderer_attach(void *popover);
void strata_border_renderer_start(void *popover, int mode);
void strata_border_renderer_stop(void *popover);
gboolean strata_border_renderer_attach_inline(void *widget);
void strata_border_renderer_start_inline(void *widget);
void strata_border_renderer_stop_inline(void *widget);
void strata_border_renderer_detach_inline(void *widget);
