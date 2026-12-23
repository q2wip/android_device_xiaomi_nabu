#!/vendor/bin/sh
#
# ACK 7.3 vendor module loader (run from vendor early-init).
#
# Config format (one entry per line, "<action>|<arg>"):
#   state|<prop-prefix>  initialize/own <prefix>.{status,ready,done,errors}
#   modprobe|<modules|*> preserve original expansion rules; "*/""-b" read
#                        <MODULES_DIR>/modules.load
#   insmod|<path/args>   load a single module
#   setprop|<name>       set property to 1
#   enable|<path>        write 1 to path
#
# Properties maintained when a state directive is present:
#   <prefix>.status : running | ok | failed | timeout
#   <prefix>.ready  : 1 only when every entry succeeded; never on failure/timeout
#   <prefix>.done   : 1 once the run reached a terminal state (success or error)
#   <prefix>.errors : number of failed entries
#
# Every action is logged to stdout/stderr (use init stdio_to_kmsg on the
# service) together with its return code. modprobe and insmod are bounded by
# a timeout so a stuck probe cannot hold the boot forever.

log() {
    printf 'init.insmod: %s\n' "$*"
}

now_sec() {
    date +%s 2>/dev/null || printf '0'
}

STATE_PREFIX=""

prop_set() {
    [ -n "$STATE_PREFIX" ] || return 0
    if ! setprop "${STATE_PREFIX}.$1" "$2"; then
        log "ERROR failed to setprop ${STATE_PREFIX}.$1=$2"
        return 1
    fi
    return 0
}

if [ "$#" -ne 1 ]; then
    log "ERROR usage: $0 <cfg>"
    exit 1
fi

cfg_file="$1"
if [ ! -f "$cfg_file" ]; then
    log "ERROR cfg not found: $cfg_file"
    exit 1
fi

MODULES_DIR="${INIT_INSMOD_MODDIR:-/vendor/lib/modules}"
MODPROBE_BIN="${INIT_INSMOD_MODPROBE:-modprobe}"
MODULE_TIMEOUT="${INIT_INSMOD_MODPROBE_TIMEOUT:-45}"
case "$MODULE_TIMEOUT" in
    ''|*[!0-9]*|0) MODULE_TIMEOUT=45 ;;
esac

log "BEGIN cfg=$cfg_file modules_dir=$MODULES_DIR per_cmd_timeout=${MODULE_TIMEOUT}s"

entries=0
failures=0
timeouts=0
line_no=0

while IFS='|' read -r action arg _rest || [ -n "$action" ]; do
    line_no=$((line_no + 1))

    case "$action" in
        ''|\#*) continue ;;
    esac

    case "$action" in
        "state")
            case "$arg" in
                ''|*[!A-Za-z0-9._-]*)
                    failures=$((failures + 1))
                    log "ERROR line=$line_no invalid state prefix='$arg'"
                    ;;
                *)
                    STATE_PREFIX="$arg"
                    prop_set status running
                    prop_set errors 0
                    prop_set ready 0
                    prop_set done 0
                    log "STATE prefix=$STATE_PREFIX status=running ready=0 done=0 errors=0"
                    ;;
            esac
            ;;

        "insmod")
            entries=$((entries + 1))
            log "ACTION line=$line_no action=insmod arg=$arg start"
            t0="$(now_sec)"
            # Word splitting of $arg is intentional (module + parameters).
            timeout -k 5 "$MODULE_TIMEOUT" insmod $arg
            rc=$?
            t1="$(now_sec)"
            if [ "$rc" -eq 0 ]; then
                log "ACTION line=$line_no action=insmod arg=$arg result=ok rc=$rc elapsed=$((t1 - t0))s"
            else
                failures=$((failures + 1))
                result=failed
                if [ "$rc" -eq 124 ] || [ "$rc" -eq 137 ]; then
                    timeouts=$((timeouts + 1))
                    result=timeout
                fi
                log "ERROR line=$line_no action=insmod arg=$arg result=$result rc=$rc elapsed=$((t1 - t0))s"
            fi
            ;;

        "setprop")
            entries=$((entries + 1))
            log "ACTION line=$line_no action=setprop arg=$arg value=1 start"
            if setprop "$arg" 1; then
                log "ACTION line=$line_no action=setprop arg=$arg value=1 result=ok rc=0"
            else
                rc=$?
                failures=$((failures + 1))
                log "ERROR line=$line_no action=setprop arg=$arg value=1 result=failed rc=$rc"
            fi
            ;;

        "enable")
            entries=$((entries + 1))
            log "ACTION line=$line_no action=enable arg=$arg start"
            if echo 1 > "$arg"; then
                log "ACTION line=$line_no action=enable arg=$arg result=ok rc=0"
            else
                rc=$?
                failures=$((failures + 1))
                log "ERROR line=$line_no action=enable arg=$arg result=failed rc=$rc"
            fi
            ;;

        "modprobe")
            entries=$((entries + 1))
            log "ACTION line=$line_no action=modprobe arg=$arg start"
            mod_arg=""
            need_load_file=0
            case "$arg" in
                "-b *"|"-b") need_load_file=1 ;;
                \*|"") need_load_file=1 ;;
                *) mod_arg="$arg" ;;
            esac
            if [ "$need_load_file" -eq 1 ]; then
                if [ ! -r "$MODULES_DIR/modules.load" ]; then
                    failures=$((failures + 1))
                    log "ERROR line=$line_no action=modprobe arg=$arg result=failed rc=1 reason=modules.load-unreadable"
                    continue
                fi
                loaded="$(cat "$MODULES_DIR/modules.load")"
                if [ -z "$loaded" ]; then
                    failures=$((failures + 1))
                    log "ERROR line=$line_no action=modprobe arg=$arg result=failed rc=1 reason=empty-module-list"
                    continue
                fi
                case "$arg" in
                    "-b *"|"-b") mod_arg="-b $loaded" ;;
                    *) mod_arg="$loaded" ;;
                esac
            fi
            if [ -z "$mod_arg" ]; then
                failures=$((failures + 1))
                log "ERROR line=$line_no action=modprobe arg=$arg result=failed rc=1 reason=empty-module-list"
                continue
            fi
            t0="$(now_sec)"
            # Word splitting of $mod_arg is intentional; modprobe parses the
            # module list and optional parameters.
            timeout -k 5 "$MODULE_TIMEOUT" "$MODPROBE_BIN" -v -a -d "$MODULES_DIR" $mod_arg
            rc=$?
            t1="$(now_sec)"
            if [ "$rc" -eq 0 ]; then
                log "ACTION line=$line_no action=modprobe arg=$arg result=ok rc=$rc elapsed=$((t1 - t0))s"
            else
                failures=$((failures + 1))
                result=failed
                if [ "$rc" -eq 124 ] || [ "$rc" -eq 137 ]; then
                    timeouts=$((timeouts + 1))
                    result=timeout
                fi
                log "ERROR line=$line_no action=modprobe arg=$arg result=$result rc=$rc elapsed=$((t1 - t0))s"
            fi
            ;;

        *)
            entries=$((entries + 1))
            failures=$((failures + 1))
            log "ERROR line=$line_no action='$action' arg='$arg' result=failed rc=1 reason=unknown-action"
            ;;
    esac
done < "$cfg_file"

summary="cfg=$cfg_file entries=$entries failures=$failures timeouts=$timeouts"

if [ -n "$STATE_PREFIX" ]; then
    # If the bounded-wait watchdog already timed us out, keep the timeout
    # status and never flip ready to 1 after the deadline.
    current_status="$(getprop "${STATE_PREFIX}.status" 2>/dev/null)"
    if [ "$current_status" = "timeout" ]; then
        log "WARNING late completion after watchdog timeout: $summary"
        prop_set errors "$failures"
        prop_set ready 0
        prop_set done 1
        log "SUMMARY $summary status=timeout ready=0 done=1 errors=$failures (timeout preserved)"
        exit 124
    fi

    if [ "$failures" -eq 0 ]; then
        final_status=ok
        final_ready=1
        exit_code=0
    elif [ "$timeouts" -gt 0 ]; then
        final_status=timeout
        final_ready=0
        exit_code=124
    else
        final_status=failed
        final_ready=0
        exit_code=1
    fi

    prop_set errors "$failures"
    prop_set status "$final_status"
    prop_set ready "$final_ready"
    prop_set done 1
    log "SUMMARY $summary status=$final_status ready=$final_ready done=1 errors=$failures"
    exit "$exit_code"
fi

if [ "$failures" -eq 0 ]; then
    log "SUMMARY $summary status=ok"
    exit 0
elif [ "$timeouts" -gt 0 ]; then
    log "SUMMARY $summary status=timeout"
    exit 124
else
    log "SUMMARY $summary status=failed"
    exit 1
fi
