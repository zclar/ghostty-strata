#pragma once

#include <glib.h>

gboolean strata_border_renderer_attach(void *popover);
void strata_border_renderer_start(void *popover, gboolean fluorescent);
void strata_border_renderer_stop(void *popover);
