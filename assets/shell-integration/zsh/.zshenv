# Loaf-FM Zsh .zshenv shim: forward user .zshenv while keeping ZDOTDIR until .zshrc runs.
_loaf_user_zdotdir="${LOAF_ORIG_ZDOTDIR:-$HOME}"
if [[ -r "${_loaf_user_zdotdir}/.zshenv" ]]; then
    builtin source "${_loaf_user_zdotdir}/.zshenv"
fi
unset _loaf_user_zdotdir
