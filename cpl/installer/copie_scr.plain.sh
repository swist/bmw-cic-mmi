#!/bin/ksh
# CarPlay (CPPlugin) installer for the BMW CIC HIGH (encoded as the stick's copie_scr.sh).
#
#  1. Copies dspload from the stick to /tmp: the helper for byte compares, the DSP image and the reboot.
#  2. CPL/install.sh: logs to the stick, CarPlay's files, its settings.
#  3. Reboots the CIC only if something changed (so it never loops).
# Its report goes to the stick only: CPLINSTALL.TXT.
#
# Run by the install-menu stick (com/instmenu) as a plain script, with settings the CarPlay stick never sets:
#   CPL_PROGRESS      a file: each step writes "<pct> <text>" (or "ERR <text>") to it for the menu's progress bar.
#   CPL_DEFER_REBOOT  a file: when something changed, it is created and the CIC is not rebooted (the menu reboots
#                     once, after the other plugin). Exit 86 when the install stopped on an error.
#   CPL_SKIP_LOGS     set: the logs are not collected (the menu has done it).
#   INST_STICK        the stick's folder, as the menu's launcher got it from the CIC.
#   CPL_FOLDER        the build to install, when it is not the one in CPL: a folder of the stick laid out as CPL is.
#                     Its own install.sh installs it (cpl_other below).
# Exit 79: no stick folder given, or no CPL folder in it.
PATH=/bin:/usr/bin:/sbin:/usr/sbin:/opt/bin:/mnt/EFS_RO/opt/bin:/mnt/EFS_RO/bin:/proc/boot
export PATH
umask 022
# The stick: the install menu's (INST_STICK), else $1. The CIC's script launcher (proc_scriptlauncher) runs a decoded
# copy of this script from /HBpersistence ($0 is no help) and passes the folder it found copie_scr.sh in, the stick's
# own mount (/mnt/umass..., where vdev-medialaunch mounts it). Not a fixed path or a search: with two sticks in, that
# could be the other one.
USB=${INST_STICK:-$1}
if [ -z "$USB" ] || [ ! -d "$USB" ]; then
    # Nowhere on a stick to report it: the menu's INSTALL.TXT (this script's output there), else the CIC's /tmp
    # (until it restarts) and stderr.
    E="NO_STICK (\"$USB\" is not a folder: INST_STICK from the menu, else \$1 from the CIC's script launcher)"
    if [ -n "$INST_STICK" ]; then
        echo "$E"
        [ -n "$CPL_PROGRESS" ] && echo "ERR CARPLAY: NO STICK - SEE INSTALL.TXT" >"$CPL_PROGRESS"
    else
        echo "$E" >>/tmp/cpl_no_stick.txt
        echo "$E" >&2
    fi
    exit 79
fi
FOLDER=${CPL_FOLDER:-CPL}
if [ ! -d "$USB/$FOLDER" ]; then
    E="NO_CPL (no $FOLDER folder in $USB: copy the whole stick)"
    echo "$E"
    [ -n "$INST_STICK" ] || echo "$E" >"$USB/CPLINSTALL.TXT"
    [ -n "$CPL_PROGRESS" ] && echo "ERR CARPLAY: NO $FOLDER FOLDER - SEE INSTALL.TXT" >"$CPL_PROGRESS"
    exit 79
fi
PAY="$USB/$FOLDER"
LOG="$USB/CPLINSTALL.TXT"
PLUG=/mnt/EFS_RO/Hmi/data/ro/Plugins
V=/tmp/cpl_dspload
VER=
[ -f "$USB/VERSION" ] && read VER <"$USB/VERSION"
# VERSION is that of the stick, so of the build in CPL. Another build is named by its folder, and any build by the first
# line of its BUILD.TXT (without the CR of a file saved on Windows), as the menu lists it.
HEAD=${VER:-(no VERSION on the stick)}
[ "$FOLDER" = CPL ] || HEAD="(another build than the stick's $HEAD: see BUILD_FOLDER)"
NAME=
[ -f "$PAY/BUILD.TXT" ] && read -r NAME <"$PAY/BUILD.TXT"
CR=$(print '\r')
NAME=${NAME%"$CR"}
echo "CarPlay installer $HEAD" >"$LOG" || exit 80
exec >>"$LOG" 2>&1
print -r -- "BUILD_FOLDER $FOLDER${NAME:+ ($NAME)}"
flush() {
    /bin/sync 2>/dev/null
    sync 2>/dev/null
}
prog() {
    [ -n "$CPL_PROGRESS" ] && echo "$*" >"$CPL_PROGRESS"
    return 0
}
prog "2 STARTING"

cp "$PAY/dspload" "$V" && chmod 755 "$V" || {
    echo NO_HELPER
    prog "ERR CARPLAY: NO HELPER - SEE CPLINSTALL.TXT"
    flush
    exit 81
}
"$V" verify "$V" "$PAY/dspload" || {
    echo HELPER_BAD
    prog "ERR CARPLAY: HELPER BAD - SEE CPLINSTALL.TXT"
    flush
    exit 81
}
CHANGED=0
CPL_FAILED=0
# inst SRC DST MODE: copy only if different, verify, atomic rename
inst() {
    if "$V" verify "$2" "$1"; then
        echo "SAME $2"
        return 0
    fi
    cp "$1" "$2.new" || {
        echo "CP_FAIL $2"
        rm -f "$2.new"
        return 1
    }
    # before verify, which takes a while: the CIC's cp gives .new the source's mode when it is done, whatever the umask
    chmod "$3" "$2.new"
    "$V" verify "$2.new" "$1" || {
        echo "VERIFY_FAIL $2"
        rm -f "$2.new"
        return 1
    }
    mv -f "$2.new" "$2" || {
        echo "MV_FAIL $2"
        rm -f "$2.new"
        return 1
    }
    "$V" verify "$2" "$1" || {
        echo "FINAL_FAIL $2"
        return 1
    }
    echo "INSTALLED $2"
    CHANGED=1
}

# cpl_other: every build's install.sh names the folder CPL itself, in one line. For a build kept in another folder a copy
# with that line changed is made in /tmp; the stick is left as it is. 1 when the line is not there exactly once, or the
# copy is not whole (read back: a cut one must not run).
SCRIPT="$PAY/install.sh"
cpl_other() {
    SCRIPT=/tmp/cpl_install.sh
    HITS=
    N=0
    while IFS= read -r L || [ -n "$L" ]; do
        case "$L" in
        '    CPAY="$USB/CPL"')
            L='    CPAY="$PAY"'
            HITS="x$HITS"
            ;;
        esac
        N=$((N + 1))
        LAST=$L
        print -r -- "$L" || return 1
    done <"$PAY/install.sh" >"$SCRIPT"
    [ "$HITS" = x ] || return 1
    while IFS= read -r L; do
        N=$((N - 1))
        BACK=$L
    done <"$SCRIPT"
    [ "$N" = 0 ] && [ "$BACK" = "$LAST" ]
}
if [ "$FOLDER" != CPL ] && ! cpl_other; then
    echo "CPL_OTHER_FAILED ($FOLDER/install.sh is not one this can use, or /tmp is full: nothing installed)"
    prog "ERR CARPLAY: CANNOT USE $FOLDER - SEE CPLINSTALL.TXT"
    rm -f /tmp/cpl_install.sh
    flush
    exit 86
fi

. "$SCRIPT"
[ "$FOLDER" = CPL ] || rm -f /tmp/cpl_install.sh

flush
if [ "$CPL_FAILED" = 1 ]; then
    prog "ERR CARPLAY INSTALL STOPPED - SEE CPLINSTALL.TXT"
elif [ "$CHANGED" = 1 ]; then
    prog "100 CARPLAY INSTALLED"
else
    prog "100 CARPLAY UP TO DATE"
fi
if [ "$CHANGED" = 1 ] && [ -n "$CPL_DEFER_REBOOT" ]; then
    if [ "$CPL_FAILED" = 1 ]; then
        echo "FAILED_REBOOT_DEFERRED (changes need the restart; the install menu reboots)"
    else
        echo "INSTALLED_REBOOT_DEFERRED (the install menu reboots)"
    fi
    : >"$CPL_DEFER_REBOOT"
elif [ "$CHANGED" = 1 ]; then
    if [ "$CPL_FAILED" = 1 ]; then
        echo "FAILED_REBOOTING (changes need the restart)"
    else
        echo "INSTALLED_REBOOTING"
    fi
    flush
    "$V" sysreboot
elif [ "$CPL_FAILED" = 1 ]; then
    echo "STOPPED_ON_AN_ERROR"
else
    echo "UP_TO_DATE_NO_REBOOT"
fi
flush
[ "$CPL_FAILED" = 1 ] && exit 86
exit 0
