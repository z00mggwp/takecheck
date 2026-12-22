#!/bin/bash
# Records with the real OBS on a screen that does not exist, with a sound that comes and goes and a black picture.
# obs.sh PLUGIN_FOLDER OUTPUT_FOLDER [muted]: with muted, the microphone is off while there is sound
set -u
MUTED=false; [ "${3:-}" = muted ] && MUTED=true
PLUGIN=$1; OUT=$(realpath -m "$2"); mkdir -p "$OUT"
export HOME=/tmp/takecheck-home XDG_CONFIG_HOME=/tmp/takecheck-home/.config XDG_RUNTIME_DIR=/tmp/takecheck-run LIBGL_ALWAYS_SOFTWARE=1 DISPLAY=:77
rm -rf $HOME $XDG_RUNTIME_DIR; mkdir -p $HOME/video $XDG_CONFIG_HOME/obs-studio/{plugins,basic/profiles/Test,basic/scenes} $XDG_RUNTIME_DIR; chmod 700 $XDG_RUNTIME_DIR
cp -r "$PLUGIN" $XDG_CONFIG_HOME/obs-studio/plugins/takecheck

Xvfb :77 -screen 0 1400x900x24 >/dev/null 2>&1 & X=$!
sleep 1
openbox >/dev/null 2>&1 &
dbus-daemon --session --address=unix:path=$XDG_RUNTIME_DIR/bus --fork; export DBUS_SESSION_BUS_ADDRESS=unix:path=$XDG_RUNTIME_DIR/bus
pulseaudio --daemonize --exit-idle-time=-1 --load="module-null-sink sink_name=voice" --load="module-native-protocol-unix" -n
pactl set-default-source voice.monitor

C=$XDG_CONFIG_HOME/obs-studio
printf '[General]\nFirstRun=true\nLastVersion=553648128\nInfoIncrement=9999\nPre31Migrated=true\n[Basic]\nProfile=Test\nProfileDir=Test\nSceneCollection=Test\nSceneCollectionFile=Test\nConfigOnNewProfile=false\n' | tee $C/global.ini > $C/user.ini
printf '[General]\nName=Test\n[Output]\nMode=Simple\n[SimpleOutput]\nFilePath=%s\nRecFormat2=mkv\nRecQuality=Small\nRecEncoder=x264\n[Video]\nBaseCX=640\nBaseCY=360\nOutputCX=640\nOutputCY=360\nFPSCommon=30\n' $HOME/video > $C/basic/profiles/Test/basic.ini
sed "s/MUTED/$MUTED/" > $C/basic/scenes/Test.json <<'J'
{"name":"Test","current_scene":"Scene","current_program_scene":"Scene","scene_order":[{"name":"Scene"}],
 "AuxAudioDevice1":{"id":"pulse_input_capture","versioned_id":"pulse_input_capture","name":"Mic/Aux","settings":{"device_id":"default"},"mixers":255,"volume":1.0,"enabled":true,"muted":MUTED},
 "sources":[{"id":"scene","versioned_id":"scene","name":"Scene","enabled":true,"settings":{"items":[]}}]}
J

obs --multi --collection Test --profile Test --startrecording --disable-shutdown-check --disable-updater --disable-missing-files-check > "$OUT/obs.log" 2>&1 & O=$!
for i in $(seq 40); do grep -q "Recording Start" "$OUT/obs.log" && break; sleep 0.5; done
paplay --device=voice --raw --rate=48000 --channels=2 --format=s16le <(python3 -c "
import math,struct,sys
sys.stdout.buffer.write(b''.join(struct.pack('<hh',*(int(9000*math.sin(i/20)),)*2) for i in range(48000*12)))") &
sleep 7
# Docks -> Take Check, which is the last one of the menu
xdotool mousemove 146 35 click 1; sleep 0.7; xdotool key Up; sleep 0.3; import -window root "$OUT/obs-menu.png"; xdotool key Return; sleep 1
import -window root "$OUT/obs-recording.png"
$MUTED && sleep 6 || sleep 36
import -window root "$OUT/obs-silent.png"
kill -INT $O; for i in $(seq 20); do kill -0 $O 2>/dev/null || break; sleep 0.5; done
kill -9 $O 2>/dev/null; pulseaudio --kill; kill $X
grep -E "takecheck|Recording|crash|Failed|rror" "$OUT/obs.log" | head -40; ls -la $HOME/video

grep -q "\[takecheck\] loaded" "$OUT/obs.log" || { echo "FAILED: the plugin was not loaded"; exit 1; }
grep -q "takecheck\] at .*The picture was black" "$OUT/obs.log" || { echo "FAILED: the black picture was not noticed"; exit 1; }
if $MUTED; then
    grep -qE "takecheck\] at 0:[0-9]+: You talked while Mic/Aux was muted" "$OUT/obs.log" || { echo "FAILED: talking while muted was not noticed"; exit 1; }
    echo "all passed"; exit 0
fi
AT=$(grep -oE "takecheck\] at [0-9:]+: Mic/Aux recorded nothing" "$OUT/obs.log" | grep -oE "[0-9]+:[0-9]+" | tr -d :)
[ -n "$AT" ] || { echo "FAILED: the silent microphone was not noticed"; exit 1; }
# The sound lasts 12 seconds, so silence cannot begin at the start of the file
[ "$((10#$AT))" -ge 8 ] || { echo "FAILED: the sound was not heard, silence since $AT"; exit 1; }
echo "all passed"
