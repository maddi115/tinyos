# shell.sh - neon blue means "you are in maddis". Your ~/.bashrc loads this file.
#
# Go into ~/maddis and the logo shows once and your prompt turns blue. Leave, and your own prompt
# is back. Your prompt is only colored, never replaced. To switch it off, delete the
# "maddis blue" line at the end of ~/.bashrc.

[ -n "$BASH_VERSION" ] && [ -n "$PS1" ] || return 0

__maddis_home="$(cd "${MADDIS_HOME:-$HOME/maddis}" 2>/dev/null && pwd -P)"
[ -n "$__maddis_blue" ] && [ "$PS1" = "$__maddis_blue" ] || __maddis_own="$PS1"     # (loaded twice: keep your real prompt)
__maddis_in=0

__maddis_prompt() {
    local was=$? here
    here="$(pwd -P 2>/dev/null)"
    [ "$PS1" = "$__maddis_blue" ] || __maddis_own="$PS1"          # something else changed the prompt: that is yours now
    case "$here/" in
    "$__maddis_home"/*)
        [ "$__maddis_in" = 1 ] || "$__maddis_home/build/maddis" logo
        __maddis_in=1
        # take the colors out of your prompt, then color all of it blue
        __maddis_blue="$(printf '%s' "$__maddis_own" | sed -E 's/\\\[(\\033|\\e|\x1b)\[[0-9;]*m\\\]//g')"
        __maddis_blue='\[\e[1;38;5;45m\]'"$__maddis_blue"'\[\e[0m\]'
        PS1="$__maddis_blue" ;;
    *)
        __maddis_in=0
        PS1="$__maddis_own" ;;
    esac
    return $was
}

# starting the island takes you to the directory
maddis() {
    "$__maddis_home/build/maddis" "$@" || return
    [ "$1" != island ] || cd "$__maddis_home"
}

if [ -n "$__maddis_home" ]; then
    case "$(declare -p PROMPT_COMMAND 2>/dev/null)" in
    *__maddis_prompt*) ;;
    "declare -a"*) PROMPT_COMMAND+=(__maddis_prompt) ;;
    *) PROMPT_COMMAND="${PROMPT_COMMAND:+$PROMPT_COMMAND$'\n'}__maddis_prompt" ;;
    esac
fi
