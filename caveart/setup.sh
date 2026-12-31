#!/system/bin/sh
# Settings > Display > Lock screen styles, switched on. init runs this in KernelSU-Next's domain
# (init.caveart.rc) and waits until it is done. It used to run in the background of a module
# install, where init killed it as soon as ksud was finished.
#
# Installs NeoZygisk, Vector and kiwi_caveart, then gives CaveArt its photos permission and
# root. Kiwi Parts follows persist.vendor.kiwi.caveart.state: installing, then restart,
# install_failed or no_ksu. A module the user had already installed is left alone and is not
# removed when the switch is turned off again; ours are the ones listed as ours_* in $S.
S=/data/adb/kiwi_caveart
E=${1:-/system_ext/etc/caveart}
M=/data/adb/modules
KSUD=/data/adb/ksud
PKG=com.android.CaveArt
state() { setprop persist.vendor.kiwi.caveart.state "$1"; }
log() { echo "$(date '+%m-%d %H:%M:%S') $*"; }

# The KernelSU-Next manager puts ksud there the first time it is opened.
if [ ! -x $KSUD ]; then
    state no_ksu
    exit 0
fi
mkdir -p $S
exec > $S/setup.log 2>&1 < /dev/null
state installing
log "$($KSUD -V), $($KSUD debug version)"

failed=
new=
for m in zygisksu:NeoZygisk.zip zygisk_vector:Vector.zip kiwi_caveart:kiwi_caveart.zip; do
    id=${m%%:*}
    zip=${m#*:}
    if [ -f $M/$id/module.prop ] && [ ! -f $M/$id/remove ] && [ ! -f $S/ours_$id ] && [ $id != kiwi_caveart ]; then
        log "$id was installed by the user, keeping it"
        continue
    fi
    log "installing $zip"
    [ -d $M/$id ] || new="$new $id"
    if $KSUD module install $E/$zip; then
        touch $S/ours_$id
        # left from switching it off earlier; ksud would carry them over to the new copy
        rm -f "/data/adb/modules/${id:?}/remove" "/data/adb/modules/${id:?}/disable"
    else
        log "!! $zip did not install"
        failed=1
        break
    fi
done

if [ -n "$failed" ]; then
    # Half of it is no use: take out what this run added.
    for id in $new; do
        rm -rf "/data/adb/modules/${id:?}" "/data/adb/modules_update/${id:?}"
        rm -f "/data/adb/kiwi_caveart/ours_${id:?}"
    done
    log "done: install_failed"
    state install_failed
    exit 0
fi

# The photos access it asks for in its manifest. Through cat, because system_server may not
# write to a log file in /data/adb.
for p in READ_MEDIA_IMAGES READ_MEDIA_VISUAL_USER_SELECTED; do
    pm grant $PKG android.permission.$p 2>&1 | cat
done
# It uses su to copy the wallpaper that is set, the only one it lists by itself, and to set live
# wallpapers.
printf '{"key":"%s","allow_su":true,"root":{"use_default":true,"uid":0,"gid":0,"groups":[],"capabilities":[],"selinux_domain":"u:r:ksu:s0","namespace":"inherited","flags":[]}}\n' \
    $PKG > $S/profile.json
$KSUD profile set $S/profile.json || log "!! could not give $PKG root (grant it in the KernelSU-Next manager)"

log "done: restart"
state restart
