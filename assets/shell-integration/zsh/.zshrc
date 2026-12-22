# Loaf-FM Zsh .zshrc shim: restore ZDOTDIR, source user .zshrc, and hook OSC 7 + OSC 133.
if [[ -n "${LOAF_ORIG_ZDOTDIR:-}" ]]; then
    export ZDOTDIR="$LOAF_ORIG_ZDOTDIR"
    unset LOAF_ORIG_ZDOTDIR
else
    unset ZDOTDIR
fi

_loaf_user_rc="${ZDOTDIR:-$HOME}/.zshrc"
if [[ -r "$_loaf_user_rc" ]]; then
    builtin source "$_loaf_user_rc"
fi
unset _loaf_user_rc

setopt HIST_IGNORE_SPACE 2>/dev/null

autoload -Uz add-zsh-hook 2>/dev/null

_loaf_osc7() {
    emulate -L zsh
    setopt extendedglob
    local encoded="${PWD//(#m)[^A-Za-z0-9.~_\/-]/%${(l:2::0:)$(([##16]#MATCH))}}"
    builtin printf '\033]7;file://%s%s\033\\' "${HOST:-localhost}" "$encoded"
}

_loaf_has_run=0

_loaf_precmd() {
    local last_status="$?"
    if (( _loaf_has_run )); then
        builtin printf '\033]133;D;%d\033\\' "$last_status"
    fi
    _loaf_osc7
    builtin printf '\033]133;A\033\\'
    if [[ "$PROMPT" != *$'\033]133;B'* ]]; then
        PROMPT="${PROMPT}%{\033]133;B\033\\%}"
    fi
}

_loaf_preexec() {
    _loaf_has_run=1
    builtin printf '\033]133;C\033\\'
}

add-zsh-hook precmd _loaf_precmd
add-zsh-hook preexec _loaf_preexec
