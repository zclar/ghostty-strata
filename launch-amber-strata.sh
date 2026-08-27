#!/usr/bin/env bash
set -euo pipefail

launcher_path="$(readlink -f -- "${BASH_SOURCE[0]}")"
repo_dir="$(cd -- "$(dirname -- "$launcher_path")" && pwd)"
cache_dir="${XDG_CACHE_HOME:-${HOME:?}/.cache}/amber-strata"
helper_source="$repo_dir/experiments/menu-deploy/strata-popover-hook.c"
renderer_source="$repo_dir/experiments/menu-deploy/strata-border-renderer.c"
hover_source="$repo_dir/experiments/menu-deploy/strata-hover-renderer.c"
helper_library="$cache_dir/libstrata-popover-hook.so"

mkdir -p -- "$cache_dir"

if [[ ! -e "$helper_library" || "$helper_source" -nt "$helper_library" || "$renderer_source" -nt "$helper_library" || "$hover_source" -nt "$helper_library" ]]; then
    if pkg-config --exists gtk4; then
        # Native GSK/frame-clock border renderer. Static CSS remains available
        # as a runtime fallback if this optional build path is unavailable.
        gcc -shared -fPIC -O2 -Wall -Wextra \
            -o "$helper_library" "$helper_source" "$renderer_source" "$hover_source" \
            $(pkg-config --cflags --libs gtk4) -ldl -lm
    else
        gcc -shared -fPIC -O2 -Wall -Wextra \
            -o "$helper_library" "$helper_source" -ldl
    fi
fi

export LD_PRELOAD="$helper_library${LD_PRELOAD:+:$LD_PRELOAD}"
exec /usr/bin/ghostty --gtk-single-instance=true "$@"
