# Loaf-FM Bash shell integration (loaded via bash --posix with ENV=...)
# Restores normal Bash mode, loads user startup files, and emits OSC 7 + OSC 133.

if [ -n "${LOAF_ORIG_ENV:-}" ]; then
    export ENV="$LOAF_ORIG_ENV"
    unset LOAF_ORIG_ENV
else
    unset ENV
fi

set +o posix

if shopt -q login_shell 2>/dev/null; then
    [ -r /etc/profile ] && . /etc/profile
    if [ -r "$HOME/.bash_profile" ]; then
        . "$HOME/.bash_profile"
    elif [ -r "$HOME/.bash_login" ]; then
        . "$HOME/.bash_login"
    elif [ -r "$HOME/.profile" ]; then
        . "$HOME/.profile"
    fi
else
    [ -r /etc/bash.bashrc ] && . /etc/bash.bashrc
    [ -r "$HOME/.bashrc" ] && . "$HOME/.bashrc"
fi

case ":${HISTCONTROL:-}:" in
    *:ignorespace:*|*:ignoreboth:*) ;;
    "") export HISTCONTROL="ignorespace" ;;
    *) export HISTCONTROL="${HISTCONTROL}:ignorespace" ;;
esac

__loaf_urlencode() {
    local str="$1"
    local len="${#str}"
    local out=""
    local i ch hex
    local LC_ALL=C
    for ((i = 0; i < len; i++)); do
        ch="${str:i:1}"
        case "$ch" in
            [a-zA-Z0-9.~_/-]) out+="$ch" ;;
            *)
                printf -v hex '%%%02X' "'$ch"
                out+="$hex"
                ;;
        esac
    done
    printf '%s' "$out"
}

__loaf_in_command=0
__loaf_has_run=0

__loaf_preexec() {
    [ "$__loaf_in_command" -eq 1 ] && return
    case "$BASH_COMMAND" in
        __loaf_precmd*|__loaf_preexec*) return ;;
    esac
    __loaf_in_command=1
    __loaf_has_run=1
    printf '\033]133;C\033\\'
}

__loaf_precmd() {
    local last_status="$?"
    if [ "$__loaf_has_run" -eq 1 ]; then
        printf '\033]133;D;%d\033\\' "$last_status"
    fi
    __loaf_in_command=0
    local encoded_pwd
    encoded_pwd="$(__loaf_urlencode "$PWD")"
    printf '\033]7;file://%s%s\033\\' "${HOSTNAME:-localhost}" "$encoded_pwd"
    printf '\033]133;A\033\\'
}

if [[ "$PS1" != *$'\033]133;B'* ]]; then
    PS1="${PS1}\[\033]133;B\033\\\]"
fi

if [[ "$(declare -p PROMPT_COMMAND 2>/dev/null)" == "declare -a"* ]]; then
    PROMPT_COMMAND+=(__loaf_precmd)
elif [ -n "${PROMPT_COMMAND:-}" ]; then
    PROMPT_COMMAND="${PROMPT_COMMAND}; __loaf_precmd"
else
    PROMPT_COMMAND="__loaf_precmd"
fi

trap '__loaf_preexec' DEBUG
