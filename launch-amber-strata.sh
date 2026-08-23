#!/usr/bin/env bash
set -euo pipefail

launcher_path="$(readlink -f -- "${BASH_SOURCE[0]}")"
repo_dir="$(cd -- "$(dirname -- "$launcher_path")" && pwd)"
cache_dir="${XDG_CACHE_HOME:-${HOME:?}/.cache}/amber-strata"
helper_source="$repo_dir/experiments/menu-deploy/strata-popover-hook.c"
helper_library="$cache_dir/libstrata-popover-hook.so"

mkdir -p -- "$cache_dir"

if [[ ! -e "$helper_library" || "$helper_source" -nt "$helper_library" ]]; then
    gcc -shared -fPIC -O2 -Wall -Wextra \
        -o "$helper_library" "$helper_source" -ldl
fi

export LD_PRELOAD="$helper_library${LD_PRELOAD:+:$LD_PRELOAD}"
exec /usr/bin/ghostty --gtk-single-instance=true "$@"
