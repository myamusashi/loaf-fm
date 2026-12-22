# Loaf-FM Fish shell integration (auto-sourced from vendor_conf.d via XDG_DATA_DIRS).
if set -q LOAF_FISH_INJECT_DIR
    set -l cleaned
    for dir in (string split ':' -- "$XDG_DATA_DIRS")
        if test "$dir" != "$LOAF_FISH_INJECT_DIR"
            set -a cleaned "$dir"
        end
    end
    if test (count $cleaned) -gt 0
        set -gx XDG_DATA_DIRS (string join ':' -- $cleaned)
    else
        set -e XDG_DATA_DIRS
    end
    set -e LOAF_FISH_INJECT_DIR
end

if status is-interactive
    function __loaf_emit_osc7 --on-variable PWD
        set -l encoded (string escape --style=url -- "$PWD" | string replace -a '%2F' '/')
        printf '\033]7;file://%s%s\033\\' (hostname) "$encoded"
    end

    function __loaf_fish_prompt --on-event fish_prompt
        __loaf_emit_osc7
        printf '\033]133;A\033\\'
    end

    function __loaf_fish_preexec --on-event fish_preexec
        printf '\033]133;C\033\\'
    end

    function __loaf_fish_postexec --on-event fish_postexec
        printf '\033]133;D;%d\033\\' "$status"
    end

    __loaf_emit_osc7
end
