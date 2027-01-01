# CPPlugin (CarPlay) installer, sourced by the stick's copie_scr.sh. It shares that script's shell: $USB, $PLUG,
# $V (dspload, for byte compares and the DSP image), inst (copy if different, verify, atomic rename), flush and
# CHANGED (1 when anything was installed; copie_scr.sh then reboots once). An error stops the rest of this part
# (CPL_INSTALL_STOPPED, CPL_FAILED=1). prog "<pct> <text>" reports each step (copie_scr.sh's: the install menu's bar).
#
#   HDD   /mnt/hbdebug/cpl         : auxsrc, volbar, statbox, libcicplay.so, CPPlugin.xml, CPPlugin_images.zip, mfi/certificate.p7b + identity.pk8 (from the stick's MFI/)
#   HDD   /mnt/hbdebug/cpl/icons   : OEM exit icon PNGs + optional label.txt (from the stick's ICONS/, if present)
#   HDD   /mnt/hbdebug/cpl         : cicaalive, dspload, h264blob.bin and dvd_dm642_cpl.bin (cpl_dsp below)
#   flash Plugins/CPL              : CPPlugin.so .manifest
#   alt   /mnt/hbuser/*/ro/Plugins/CPL (if present): CPPlugin.manifest
#   logs  /mnt/hbdebug/cpl/logs/*  -> stick CPLOGS/<n>/ (then deleted from the CIC), with sloginfo and a
#         copy of /mnt/hbdebug/core (cpl_logs below)
#   HDD   /mnt/hbdebug/cpl/<switch> : the files of $USB/CPLSET/ named in CPL_SWITCHES (below), as the stick says:
#         one that is not on the stick is removed. Files not in the list (switch files no code reads any more) are
#         never touched. When the CIC's persistency directory has no 00170001.swt (SVS FSC marker), nosvs.on is
#         created automatically (empty; auxsrc nosvs points the speech check at nosvs.on itself) unless the stick
#         provides its own CPLSET/nosvs.on.
# The AirPlay/lockdown state in /mnt/hbdebug/cpl/state is never touched.

# Switch files the stick sets. logs.on, name.txt, drive.txt, buttons.txt, offdelay.txt, popups.on, volbar.off, apnnav.on and
# voicegain.txt (README, "Speech volume") are
# only ever set from the stick, never removed (drive.txt: 0 LHD, 1 RHD; buttons.txt: button remappings; offdelay.txt:
# seconds from the car switched off to CarPlay's disconnect; without one on the stick the car keeps what it has).
# popups.on: the CIC's popups over a full-screen CarPlay (README, "CIC messages over CarPlay"); also switched on the
# CarPlay page's Settings, whose choice a stick without it keeps.
# volbar.off: no volume bar (README, "Volume bar"); on the Settings page too, as popups.on.
# apnnav.on: experimental opt-in switch to patch apnnav in RAM for 0x58 navigation prompts (README); also switched in
# the install menu's Config, whose choice a stick without it keeps.
CPL_SET_ONLY="logs.on name.txt drive.txt buttons.txt offdelay.txt popups.on volbar.off apnnav.on voicegain.txt"
# touch.on: experimental, a tilt left or right swipes (README, "Swiping with the knob").
# split.on: the CIC's split screen may stay open beside CarPlay (README, "The split screen beside CarPlay").
# split_arc.off: with it, the pane without the arc at its left edge.
# cover.off: with it, no album cover in the pane, and the iPhone is not asked for covers.
CPL_SWITCHES="nosvs.on split.on split_arc.off cover.off touch.on"
[ -f "$USB/CPLSET/switches.list" ] && CPL_SWITCHES="$CPL_SWITCHES $(cat "$USB/CPLSET/switches.list")"

# True while the stick is still mounted: checked right before any "not on the stick" removal so a stick pulled early
# is never read as an empty folder.
cpl_here() {
    [ -f "$USB/CPL/install.sh" ]
}

cpl_switches() {
    if ! cpl_here; then
        echo "CPL_STICK_GONE (settings)"
        return 1
    fi
    AUTO_NOSVS=0
    PDIR=
    if [ -d /mnt/persistency ]; then
        PDIR=/mnt/persistency
    elif [ -d /mnt/HBpersistence ]; then
        PDIR=/mnt/HBpersistence
    fi
    if [ -n "$PDIR" ]; then
        if [ -f "$PDIR/00170001.swt" ]; then
            echo "SVS_FSC_PRESENT $PDIR/00170001.swt"
        else
            echo "SVS_FSC_MISSING (no $PDIR/00170001.swt)"
            AUTO_NOSVS=1
        fi
    else
        echo "SVS_FSC_DIR_MISSING"
    fi
    for N in $CPL_SET_ONLY; do
        [ -f "$USB/CPLSET/$N" ] || continue
        if inst "$USB/CPLSET/$N" "$CDIR/$N" 644; then
            echo "SWITCH_SET $N"
        else
            cpl_here || {
                echo "CPL_STICK_GONE (settings)"
                return 1
            }
            echo "SWITCH_FAILED $N"
        fi
    done
    for N in $CPL_SWITCHES; do
        case "$N" in */* | .* | -*)
            echo "SWITCH_REFUSED $N"
            continue
            ;;
        esac
        # A switches.list saved with Windows line ends leaves a CR at the end of each name: a last character no
        # switch name ends in is cut.
        N=${N%[!A-Za-z0-9._-]}
        [ -n "$N" ] || continue
        if [ -f "$USB/CPLSET/$N" ]; then
            if inst "$USB/CPLSET/$N" "$CDIR/$N" 644; then
                echo "SWITCH_SET $N"
            else
                cpl_here || {
                    echo "CPL_STICK_GONE (settings)"
                    return 1
                }
                echo "SWITCH_FAILED $N"
            fi
        elif [ "$N" = nosvs.on ] && [ "$AUTO_NOSVS" = 1 ]; then
            continue
        elif [ -f "$CDIR/$N" ]; then
            if ! cpl_here; then
                echo "CPL_STICK_GONE (settings)"
                return 1
            fi
            rm -f "$CDIR/$N" && echo "SWITCH_REMOVED $N (not on stick)"
        fi
    done
    if [ "$AUTO_NOSVS" = 1 ] && [ ! -f "$USB/CPLSET/nosvs.on" ]; then
        if ! cpl_here; then
            echo "CPL_STICK_GONE (settings)"
            return 1
        fi
        if [ -f "$CDIR/nosvs.on" ] && [ ! -s "$CDIR/nosvs.on" ]; then
            echo "SWITCH_KEEP nosvs.on (no 00170001.swt)"
        elif : >"$CDIR/nosvs.on" && chmod 644 "$CDIR/nosvs.on"; then
            echo "SWITCH_AUTO nosvs.on (no 00170001.swt)"
            CHANGED=1
        else
            echo "SWITCH_FAILED nosvs.on (auto, no 00170001.swt)"
        fi
    fi
    return 0
}

# The car's DSP image, read once ("$V" image), before anything is installed: DSP_IMG its name in dspload's table and
# DSP_SB the stick's blob for it. One blob per DSP image: h264blob.bin is for 2356132-20100420 (C13); 2363004 (C1A),
# 2362340 (CIC 1023C's DSP 4.01), 2362232 (CIC 1023B's DSP 3.92) and 2026684 (CIC 0947B's DSP of Sep 4 2009) each have
# a file of their own. An image dspload does not know (or cannot read) stops the install with nothing changed: CarPlay's
# picture needs the patched image.
cpl_image() {
    DSP_IMG=
    OUT=$("$V" image)
    RC=$?
    echo "$OUT"
    set -- $OUT
    if [ "$RC" != 0 ] || [ "$1" != IMAGE ]; then
        if [ "$RC" = 2 ]; then
            echo "DSP_IMAGE_UNREADABLE (the car's DSP image cannot be read; a link left by an earlier CarPlay that" \
                "was removed? Restart the CIC and run the stick again): nothing installed"
        else
            echo "DSP_IMAGE_UNKNOWN rc=$RC (this CarPlay does not know the car's DSP image): nothing installed"
        fi
        return 1
    fi
    DSP_IMG=$2
    case "$DSP_IMG" in
    2356132-20100420) DSP_SB=h264blob.bin ;;
    2363004 | 2362340 | 2362232 | 2026684) DSP_SB="h264blob_$DSP_IMG.bin" ;;
    *)
        echo "DSP_IMAGE_NO_BLOB_NAME $DSP_IMG (dspload knows it, this installer does not): nothing installed"
        return 1
        ;;
    esac
    echo "DSP_IMAGE $DSP_IMG blob file $DSP_SB"
}

# Patch the car's DSP image into /tmp/cpl_dsp.bin without touching /mnt/hbdebug yet.
# Sets DSP_BUILT=1 and DSP_USE_BLOB (1 when the stick's blob was used, 0 without a blob).
cpl_dsp_prepare() {
    [ "$DSP_BUILT" = 1 ] && return 0
    if ! cpl_here; then
        echo "CPL_STICK_GONE (dsp)"
        return 1
    fi
    SB="$CPAY/$DSP_SB"
    echo "DSP_BLOB_FILE $SB"
    rm -f /tmp/cpl_dsp.bin
    DSP_USE_BLOB=0
    if [ -f "$SB" ]; then
        DSP_USE_BLOB=1
        "$V" blob "$SB" || {
            echo "DSP_BLOB_BAD_ON_STICK $SB (copy the stick again): install stopped"
            return 1
        }
        "$V" patch /tmp/cpl_dsp.bin "$SB"
        RC=$?
        [ "$RC" = 6 ] && echo "DSP_BLOB_REJECTED (see the lines above; a blob for another image?): install stopped"
    else
        if ! cpl_here; then
            echo "CPL_STICK_GONE (dsp)"
            return 1
        fi
        "$V" patch /tmp/cpl_dsp.bin -
        RC=$?
    fi
    [ "$RC" = 0 ] || {
        echo "DSP_PATCH_FAILED rc=$RC"
        rm -f /tmp/cpl_dsp.bin
        return 1
    }
    DSP_BUILT=1
    return 0
}

# Account for inst "$1" "$2" on /mnt/hbdebug: unchanged files need 0 KB; a missing or differing file needs
# its size for "$2.new" while the old "$2" (if any) is still present, then frees the old size after mv.
cpl_need_file() {
    [ -f "$1" ] || return 0
    "$V" verify "$2" "$1" && return 0
    cpl_size_kb "$1"
    NEWKB=${SZKB:-0}
    [ "$NEWKB" = 0 ] && [ ! -f "$2" ] && NEWKB=1
    TRYKB=$((CURKB + NEWKB))
    [ "$TRYKB" -gt "$NEEDKB" ] && NEEDKB=$TRYKB
    if [ -f "$2" ]; then
        cpl_size_kb "$2"
        OLDKB=${SZKB:-0}
    else
        OLDKB=0
    fi
    CURKB=$((CURKB + NEWKB - OLDKB))
    [ "$CURKB" -lt 0 ] && CURKB=0
}

# Free-space preflight on /mnt/hbdebug before the first change there: sum the peak KB needed for only
# what is missing or different so updates with little free space still run. If df -k is unreadable,
# continue as before.
cpl_hdd_check() {
    cpl_free_kb /mnt/hbdebug
    [ -n "$FREEKB" ] || return 0
    if ! cpl_here; then
        echo "CPL_STICK_GONE (space check)"
        return 1
    fi
    cpl_dsp_prepare || return 1
    CURKB=0
    NEEDKB=0
    cpl_need_file "$CPAY/cicaalive" "$CDIR/cicaalive"
    cpl_need_file "$CPAY/dspload" "$CDIR/dspload"
    [ "$DSP_USE_BLOB" = 1 ] && cpl_need_file "$CPAY/$DSP_SB" "$CDIR/h264blob.bin"
    cpl_need_file /tmp/cpl_dsp.bin "$CDIR/dvd_dm642_cpl.bin"
    cpl_need_file "$CPAY/libcicplay.so" "$CDIR/libcicplay.so"
    cpl_need_file "$CPAY/$XML" "$CDIR/CPPlugin.xml"
    cpl_need_file "$CPAY/CPPlugin_images.zip" "$CDIR/CPPlugin_images.zip"
    cpl_need_file "$CPAY/auxsrc" "$CDIR/auxsrc"
    MFI="$USB/MFI"
    if [ -f "$MFI/certificate.p7b" ] && [ -f "$MFI/identity.pk8" ]; then
        cpl_need_file "$MFI/certificate.p7b" "$CDIR/mfi/certificate.p7b"
        cpl_need_file "$MFI/identity.pk8" "$CDIR/mfi/identity.pk8"
    fi
    if [ -d "$CPAY/fw" ]; then
        for F in "$CPAY"/fw/*.bin; do
            [ -f "$F" ] || continue
            cpl_need_file "$F" "$CDIR/fw/${F##*/}"
        done
    fi
    if [ -d "$USB/ICONS" ]; then
        for F in "$USB/ICONS"/*.png "$USB/ICONS"/*.PNG; do
            [ -f "$F" ] || continue
            N=${F##*/}
            case "$N" in .* | */*) continue ;; esac
            cpl_need_file "$F" "$CDIR/icons/$N"
        done
        [ -f "$USB/ICONS/label.txt" ] && cpl_need_file "$USB/ICONS/label.txt" "$CDIR/icons/label.txt"
    fi
    for N in $CPL_SET_ONLY; do
        [ -f "$USB/CPLSET/$N" ] || continue
        cpl_need_file "$USB/CPLSET/$N" "$CDIR/$N"
    done
    for N in $CPL_SWITCHES; do
        case "$N" in */* | .* | -*) continue ;; esac
        N=${N%[!A-Za-z0-9._-]}
        [ -n "$N" ] || continue
        [ -f "$USB/CPLSET/$N" ] || continue
        cpl_need_file "$USB/CPLSET/$N" "$CDIR/$N"
    done
    if ! cpl_here; then
        echo "CPL_STICK_GONE (space check)"
        rm -f /tmp/cpl_dsp.bin
        return 1
    fi
    if [ "$NEEDKB" -gt 0 ] && [ "$FREEKB" -lt "$NEEDKB" ]; then
        echo "CPL_HDD_FULL /mnt/hbdebug: $FREEKB KB free, needs $NEEDKB KB. This install stopped before writing anything to the CIC."
        rm -f /tmp/cpl_dsp.bin
        return 1
    fi
    return 0
}

# CarPlay's DSP pieces, in $CDIR. The stick decides the blob: with CPL/<DSP_SB> on the stick, it is checked
# ("$V" blob), the image is patched with it from the stick ("$V" patch ... "$SB": dspload's own checks against the
# car's image) and only then are both installed; any of that failing stops the install (a picture without the blob
# would be the old 720-px decoder's, and a half-installed pair is refused by dspload "on"). Without a blob on the
# stick, the image is built without one and the CIC's copy of a blob is removed. The image is always rebuilt from
# the car's own copy and installed only if different; a changed blob gives a new image (and the one reboot).
cpl_dsp() {
    if ! cpl_here; then
        echo "CPL_STICK_GONE (dsp)"
        rm -f /tmp/cpl_dsp.bin
        return 1
    fi
    inst "$CPAY/cicaalive" "$CDIR/cicaalive" 755 || {
        rm -f /tmp/cpl_dsp.bin
        return 1
    }
    inst "$CPAY/dspload" "$CDIR/dspload" 755 || {
        rm -f /tmp/cpl_dsp.bin
        return 1
    }
    BLOB="$CDIR/h264blob.bin"
    SB="$CPAY/$DSP_SB"
    cpl_dsp_prepare || return 1
    if [ "$DSP_USE_BLOB" = 1 ]; then
        inst "$SB" "$BLOB" 644 || {
            echo "DSP_BLOB_INSTALL_FAILED $BLOB: install stopped"
            rm -f /tmp/cpl_dsp.bin
            return 1
        }
    elif [ -f "$BLOB" ]; then
        if ! cpl_here; then
            echo "CPL_STICK_GONE (dsp)"
            rm -f /tmp/cpl_dsp.bin
            return 1
        fi
        if rm -f "$BLOB" && [ ! -f "$BLOB" ]; then
            echo "DSP_BLOB_REMOVED (not on the stick)"
            CHANGED=1
        else
            echo "DSP_BLOB_REMOVE_FAILED $BLOB: install stopped"
            rm -f /tmp/cpl_dsp.bin
            return 1
        fi
    fi
    inst /tmp/cpl_dsp.bin "$CDIR/dvd_dm642_cpl.bin" 644 || {
        rm -f /tmp/cpl_dsp.bin
        return 1
    }
    rm -f /tmp/cpl_dsp.bin
}

# OEM exit icons (optional, from the stick's ICONS/: *.png + optional label.txt).
# Without ICONS/ on the stick the CIC's installed icons are left untouched; when ICONS/ is
# present on the stick its PNGs replace the CIC's copy (stale PNGs removed) and label.txt
# is installed if present (or removed if absent).
cpl_icons() {
    if ! cpl_here; then
        echo "CPL_STICK_GONE (icons)"
        return 1
    fi
    IDIR="$USB/ICONS"
    [ -d "$IDIR" ] || return 0
    for F in "$CDIR/icons"/*.png "$CDIR/icons"/*.PNG; do
        [ -f "$F" ] || continue
        N=${F##*/}
        if [ ! -f "$IDIR/$N" ]; then
            if ! cpl_here; then
                echo "CPL_STICK_GONE (icons)"
                return 1
            fi
            rm -f "$F" && echo "ICON_REMOVED $N"
        fi
    done
    for F in "$IDIR"/*.png "$IDIR"/*.PNG; do
        [ -f "$F" ] || continue
        N=${F##*/}
        case "$N" in .* | */*) continue ;; esac
        if inst "$F" "$CDIR/icons/$N" 644; then
            echo "ICON_SET $N"
        else
            cpl_here || {
                echo "CPL_STICK_GONE (icons)"
                return 1
            }
            echo "ICON_FAILED $N"
        fi
    done
    if [ -f "$IDIR/label.txt" ]; then
        if inst "$IDIR/label.txt" "$CDIR/icons/label.txt" 644; then
            echo "ICON_LABEL_SET"
        else
            cpl_here || {
                echo "CPL_STICK_GONE (icons)"
                return 1
            }
            echo "ICON_LABEL_FAILED"
        fi
    elif [ -f "$CDIR/icons/label.txt" ]; then
        if ! cpl_here; then
            echo "CPL_STICK_GONE (icons)"
            return 1
        fi
        rm -f "$CDIR/icons/label.txt" && echo "ICON_LABEL_REMOVED"
    fi
    return 0
}

cpl_install() {
    CPAY="$USB/CPL"
    CDIR=/mnt/hbdebug/cpl
    CTARGET="$PLUG/CPL"
    DSP_BUILT=0
    DSP_USE_BLOB=0
    [ -d "$CPAY" ] || {
        echo "CPL_NO_PAYLOAD"
        return 0
    }
    # First, before anything on the CIC is touched: the car's DSP image must be one dspload knows.
    prog "3 CHECKING DSP"
    cpl_image || return 1

    prog "5 SAVING LOGS"
    if [ -n "$CPL_SKIP_LOGS" ]; then
        echo "LOGS_SKIPPED (the install menu copied them)"
    else
        cpl_logs
    fi

    if ! cpl_here; then
        echo "CPL_STICK_GONE"
        return 1
    fi
    prog "15 PATCHING DSP"
    # listicon.on: an icon on CarPlay's entry in CD/Multimedia (README, "CarPlay in the status bar").
    # split.on: the page's layout that allows the CIC's split screen (README, "The split screen beside CarPlay").
    XML=CPPlugin
    [ -f "$USB/CPLSET/split.on" ] && XML=$XML-split
    [ -f "$USB/CPLSET/listicon.on" ] && XML=$XML-listicon
    XML=$XML.xml
    cpl_hdd_check || return 1
    # One level at a time: the CIC's mkdir -p walks up to /mnt, which fails there.
    for D in "$CDIR" "$CDIR/mfi" "$CDIR/icons" "$CDIR/fw"; do
        [ -d "$D" ] && continue
        E=$(mkdir "$D" 2>&1) && continue
        echo "$E"
        echo "CPL_NO_HDD_DIR $D"
        cpl_no_space "$E"
        rm -f /tmp/cpl_dsp.bin
        return 1
    done
    cpl_dsp || return 1
    prog "50 COPYING FILES"
    inst "$CPAY/libcicplay.so" "$CDIR/libcicplay.so" 644 || return 1
    inst "$CPAY/$XML" "$CDIR/CPPlugin.xml" 644 || return 1
    inst "$CPAY/CPPlugin_images.zip" "$CDIR/CPPlugin_images.zip" 644 || return 1
    inst "$CPAY/auxsrc" "$CDIR/auxsrc" 755 || return 1
    inst "$CPAY/volbar" "$CDIR/volbar" 755 || return 1
    inst "$CPAY/statbox" "$CDIR/statbox" 755 || return 1
    # The MFi identity, from the stick's MFI/: certificate.p7b and identity.pk8 (the key, PKCS#8 DER).
    MFI="$USB/MFI"
    if [ -f "$MFI/certificate.p7b" ] && [ -f "$MFI/identity.pk8" ]; then
        # umask 077: inst's .new copy of the key is not readable by others while cp writes it or if a failed cp leaves it.
        OLDMASK=$(umask)
        umask 077
        inst "$MFI/certificate.p7b" "$CDIR/mfi/certificate.p7b" 600 && inst "$MFI/identity.pk8" "$CDIR/mfi/identity.pk8" 600
        RC=$?
        umask "$OLDMASK"
        [ "$RC" = 0 ] || return 1
    elif ! cpl_here; then
        echo "CPL_STICK_GONE (mfi)"
        return 1
    elif [ ! -f "$CDIR/mfi/identity.pk8" ]; then
        echo "WARNING no MFI/ on the stick and none installed: CarPlay will not connect"
    fi

    if [ -d "$CPAY/fw" ]; then
        for F in "$CPAY"/fw/*.bin; do
            [ -f "$F" ] || continue
            inst "$F" "$CDIR/fw/${F##*/}" 644 || return 1
        done
    elif ! cpl_here; then
        echo "CPL_STICK_GONE (fw)"
        return 1
    fi
    prog "70 SETTINGS"
    cpl_icons || return 1
    cpl_switches || return 1
    prog "80 INSTALLING PLUGIN"
    # Read and verify both plugin files into /tmp (plain files: /tmp is /dev/shmem on the CIC, no mkdir or mv)
    # before mounting /mnt/EFS_RO writable, so a stick pulled during the flash step or its low-space fallback
    # never deletes the installed plugin without a verified replacement already in RAM.
    rm -f /tmp/cpl_plugin.so /tmp/cpl_plugin.manifest
    for S in so manifest; do
        if ! cp "$CPAY/CPPlugin.$S" "/tmp/cpl_plugin.$S" || ! "$V" verify "/tmp/cpl_plugin.$S" "$CPAY/CPPlugin.$S"; then
            echo "CPL_PLUGIN_STAGE_FAILED CPPlugin.$S"
            rm -f /tmp/cpl_plugin.so /tmp/cpl_plugin.manifest
            return 1
        fi
    done
    CCHG=0
    for S in so manifest; do "$V" verify "$CTARGET/CPPlugin.$S" "/tmp/cpl_plugin.$S" || CCHG=1; done
    [ -f "$CTARGET/CPPlugin.xml" ] && CCHG=1
    if [ "$CCHG" = 1 ]; then
        flush
        mount -uw /mnt/EFS_RO || mount -u -w /dev/fs0p3 /mnt/EFS_RO || {
            echo CPL_REMOUNT_RW_FAIL_NO_CHANGE
            rm -f /tmp/cpl_plugin.so /tmp/cpl_plugin.manifest
            return 1
        }
        COK=1
        CGONE=
        # One level at a time: the CIC's mkdir -p walks up to /mnt, which fails there.
        [ -d "$PLUG" ] || mkdir "$PLUG" || COK=0
        [ "$COK" = 1 ] && { [ -d "$CTARGET" ] || mkdir "$CTARGET" || COK=0; }
        rm -f "$CTARGET"/.CPPlugin.*.new
        if [ -f "$CTARGET/CPPlugin.xml" ]; then
            rm -f "$CTARGET/CPPlugin.xml" && echo "CPL_FLASH_XML_REMOVED"
        fi
        for S in so manifest; do
            [ "$COK" = 1 ] || break
            "$V" verify "$CTARGET/CPPlugin.$S" "/tmp/cpl_plugin.$S" && continue
            if cp "/tmp/cpl_plugin.$S" "$CTARGET/.CPPlugin.$S.new" && "$V" verify "$CTARGET/.CPPlugin.$S.new" "/tmp/cpl_plugin.$S"; then
                chmod 555 "$CTARGET/.CPPlugin.$S.new"
                mv -f "$CTARGET/.CPPlugin.$S.new" "$CTARGET/CPPlugin.$S" && "$V" verify "$CTARGET/CPPlugin.$S" "/tmp/cpl_plugin.$S" || COK=0
            else
                # Tight /mnt/EFS_RO NOR flash: remove the old file first so we do not need 2x live space at once,
                # unless df shows that even then the new one would not fit (no df figure: try anyway).
                rm -f "$CTARGET/.CPPlugin.$S.new"
                if [ -f "$CTARGET/CPPlugin.$S" ]; then
                    cpl_free_kb "$CTARGET"
                    cpl_size_kb "$CTARGET/CPPlugin.$S"
                    OLDKB=$SZKB
                    cpl_size_kb "/tmp/cpl_plugin.$S"
                    if [ -n "$FREEKB" ] && [ -n "$OLDKB" ] && [ -n "$SZKB" ] && [ $((FREEKB + OLDKB)) -lt "$SZKB" ]; then
                        echo "CPL_PLUGIN_NO_SPACE CPPlugin.$S (needs $SZKB KB, $FREEKB KB free + $OLDKB KB of the old file; old file kept)"
                        COK=0
                    else
                        echo "CPL_PLUGIN_LOW_SPACE_FALLBACK CPPlugin.$S"
                        rm -f "$CTARGET/CPPlugin.$S"
                        CGONE=1
                        flush
                        cp "/tmp/cpl_plugin.$S" "$CTARGET/CPPlugin.$S" && chmod 555 "$CTARGET/CPPlugin.$S" && "$V" verify "$CTARGET/CPPlugin.$S" "/tmp/cpl_plugin.$S" || COK=0
                    fi
                else
                    COK=0
                fi
            fi
        done
        rm -f "$CTARGET"/.CPPlugin.*.new
        flush
        mount -ur /mnt/EFS_RO || mount -u -r /dev/fs0p3 /mnt/EFS_RO
        flush
        if [ "$COK" != 1 ]; then
            if [ -n "$CGONE" ]; then
                echo "CPL_PLUGIN_WRITE_FAILED (plugin removed, reinstall needed)"
            else
                echo "CPL_PLUGIN_WRITE_FAILED (old files left in place)"
            fi
            ls -l "$CTARGET"
            rm -f /tmp/cpl_plugin.so /tmp/cpl_plugin.manifest
            return 1
        fi
        echo CPL_PLUGIN_INSTALLED
        CHANGED=1
    else
        echo CPL_PLUGIN_SAME
    fi

    for ALT in /mnt/hbuser/*/ro/Plugins; do
        [ -d "$ALT" ] || continue
        [ -d "$ALT/CPL" ] || mkdir "$ALT/CPL" || {
            echo "CPL_ALT_DIR_FAIL $ALT"
            continue
        }
        rm -f "$ALT/CPL/CPPlugin.xml"
        inst "/tmp/cpl_plugin.manifest" "$ALT/CPL/CPPlugin.manifest" 644
    done
    rm -f /tmp/cpl_plugin.so /tmp/cpl_plugin.manifest
    ls -l "$CTARGET" "$CDIR"
    return 0
}

# FREEKB: free KB on the file system holding $1, from df -k (the number just before the "nn%" column); empty when
# df's output is not understood.
cpl_free_kb() {
    FREEKB=
    P=
    for W in $(df -k "$1" 2>/dev/null); do
        case "$W" in
        *%) case "$P" in '' | *[!0-9]*) ;; *) FREEKB=$P ;; esac ;;
        esac
        P=$W
    done
}

# cpl_no_space MKDIR_ERROR: when a folder on /mnt/hbdebug could not be made for lack of space, says which lack in the
# log (the screen keeps the general stop line). df -k counts free blocks only: a
# file system with blocks free but no free inode (or a damaged one) gives "No space left on device" on every new file
# while df shows plenty free.
cpl_no_space() {
    case "$1" in *"No space left"*) ;; *) return 0 ;; esac
    cpl_free_kb /mnt/hbdebug
    if [ -n "$FREEKB" ] && [ "$FREEKB" -ge 1024 ]; then
        echo "CPL_HDD_TAKES_NO_NEW_FILES /mnt/hbdebug: mkdir says no space left, but df -k shows $FREEKB KB free" \
            "there, so its file system takes no new file (no free inode left, or damaged). This install stopped" \
            "before writing anything to the CIC, and cannot go on until /mnt/hbdebug takes new files again."
    else
        echo "CPL_HDD_FULL /mnt/hbdebug: ${FREEKB:-an unknown number of} KB free. This install stopped before" \
            "writing anything to the CIC."
    fi
}

# SZKB: size of the file $1 in KB, rounded up (from ls -l); empty when unknown.
cpl_size_kb() {
    SZKB=
    set -- $(ls -l "$1" 2>/dev/null)
    case "$5" in '' | *[!0-9]*) return 0 ;; esac
    SZKB=$((($5 + 1023) / 1024))
}

# Logs of the CarPlay that ran since the last install, each collection in its own folder CPLOGS/<n>/, the first
# free of 1..30. In it: the system log first (it keeps only the last minutes), a copy of BMW's crash dumps
# and reset logs (/mnt/hbdebug/core, left on the car), then the CarPlay logs, moved (deleted from the car).
# No arithmetic (the CIC has no expr): n from a fixed list.
cpl_logs() {
    [ -d "$USB/CPLOGS" ] || mkdir "$USB/CPLOGS" || {
        echo "CPL_LOGS_NO_DIR CPLOGS (logs left on the car)"
        return 0
    }
    L=
    for N in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30; do
        [ -d "$USB/CPLOGS/$N" ] && continue
        L="$USB/CPLOGS/$N"
        break
    done
    if [ -z "$L" ] || ! mkdir "$L"; then
        echo "CPL_LOGS_NO_DIR (CPLOGS holds 30 folders: copy it off the stick and delete it; logs left on the car)"
        return 0
    fi
    echo "LOGS -> CPLOGS/${L##*/}"
    sloginfo >"$L/slog.txt" 2>&1 && echo "LOG_SLOG" || echo "LOG_SLOG_FAILED"
    if [ -d /mnt/hbdebug/core ] && mkdir "$L/core"; then
        ls -l /mnt/hbdebug/core >"$L/core/ls.txt" 2>&1
        for F in /mnt/hbdebug/core/*; do
            [ -f "$F" ] || continue
            cp "$F" "$L/core/" && echo "LOG_CORE_COPIED ${F##*/}" || echo "LOG_CORE_COPY_FAILED ${F##*/}"
        done
    fi
    for F in "$CDIR"/logs/*; do
        [ -f "$F" ] || continue
        B=${F##*/}
        cp "$F" "$L/$B" && rm -f "$F" && echo "LOG_COPIED cpl/$B" || echo "LOG_COPY_FAILED cpl/$B"
    done
    flush
}

# What the head unit has room for (free flash and HDD, RAM, CPU, running
# processes, network and USB drivers): read-only commands, output to the
# stick's CICINFO.TXT only. A command missing on this CIC just logs an error.
cpl_info() {
    I="$USB/CICINFO.TXT"
    {
        echo "== uname"
        uname -a
        echo "== df"
        df -k
        echo "== pidin info"
        pidin info
        echo "== pidin mem (HmiMain)"
        pidin -p HmiMain mem
        echo "== pidin"
        pidin -f nab
        echo "== ifconfig"
        ifconfig -a | while IFS= read -r L || [ -n "$L" ]; do
            case "$L" in
            *"address: "*) echo "${L%%address: *}address: -" ;;
            *) echo "$L" ;;
            esac
        done
        echo "== /proc/boot"
        ls -l /proc/boot
        for D in /lib/dll /usr/lib/dll /mnt/EFS_RO/lib/dll /mnt/EFS_RO/usr/lib/dll; do
            [ -d "$D" ] && {
                echo "== $D"
                ls -l "$D"
            }
        done
        echo "== plugins"
        ls -lR "$PLUG"
        echo "== hbdebug"
        ls -l /mnt/hbdebug /mnt/hbdebug/aap /mnt/hbdebug/cpl
        echo "== eeprom"
        ls -l /dev/eeprom/Coding /dev/eeprom/Coding/Cod_Master /dev/eeprom/Coding/Cod_Backup /dev/eeprom/Logistic_L6
    } >"$I" 2>&1
    echo "CICINFO_WRITTEN"
}

cpl_install || {
    echo "CPL_INSTALL_STOPPED (what was installed before the error stays; CarPlay may not work)"
    CPL_FAILED=1
}
prog "95 READING CIC INFO"
cpl_info
flush
