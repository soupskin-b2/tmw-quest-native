#!/usr/bin/env bash
# Quest helper (Git Bash on Windows). Drives the debug Amphora app (app.amphora) over adb.
#   q.sh start <exe-on-device> ["<args>"] [setting=value ...]
#   q.sh end | log [lines] | logs | shot <file.png> | wine [lines] | env
export MSYS_NO_PATHCONV=1
S="${ANDROID_SERIAL:-192.168.0.232:5555}"
PKG=app.amphora
A() { adb -s "$S" "$@"; }
sh() { A shell "$@"; }
poll() { sh "i=0; while [ \$i -lt $(($1 * 5)) ]; do if $2; then exit 0; fi; sleep 0.2; i=\$((i+1)); done; exit 1"; }
case "${1:-}" in
  prep) sh "setprop debug.oculus.guardian_pause 1; input keyevent KEYCODE_WAKEUP; am broadcast -a com.oculus.vrpowermanager.prox_close >/dev/null"
        sh "dumpsys activity activities | grep -m1 topResumedActivity" ;;
  cleanup) sh "am force-stop $PKG; am broadcast -a com.oculus.vrpowermanager.automation_disable >/dev/null; setprop debug.oculus.guardian_pause 0" ;;
  top) sh "dumpsys activity activities | grep -m1 topResumedActivity" ;;
  start)
    "$0" prep >/dev/null
    # Horizon's shell re-delivers to a live RunActivity panel, which ignores the new intent.
    sh "am force-stop $PKG"
    exe="$2"; set_extra="$(IFS='|'; echo "${*:4}")"
    A logcat -c
    sh "am start -n $PKG/.debug.RunActivity --es exe '$exe' --es args '${3:-}' --es set '$set_extra'" >/dev/null
    poll 120 "logcat -d -s AmphoraRun | grep -q -e started -e failed" || { echo "no answer from the app" >&2; exit 1; }
    sh "logcat -d -s AmphoraRun" | grep -e started -e failed | tail -1 | sed 's/.*AmphoraRun: //' ;;
  end)
    A logcat -c; sh "am start -n $PKG/.debug.RunActivity --es end 1" >/dev/null
    poll 10 "logcat -d -s AmphoraRun | grep -q ended" || true
    # Horizon may hand the intent to a stale panel: make sure the session is really gone.
    sh "am force-stop $PKG"
    poll 10 "! pidof $PKG:wine >/dev/null && ! ps -A -o ARGS | grep -i -q 'shipping.exe'" && echo ended ;;
  logs) sh "run-as $PKG ls -la files/amphora/logs | tail -8" ;;
  log) sh "run-as $PKG sh -c 'cd files/amphora/logs; f=\$(ls -t | head -1); echo == \$f; grep -v \"amphora: env\" \$f | tail -${2:-60}'" ;;
  env) sh "run-as $PKG sh -c 'cd files/amphora/logs; f=\$(ls -t | head -1); grep \"amphora: env\" \$f'" ;;
  pull) sh "run-as $PKG sh -c 'cd files/amphora/logs; cat \$(ls -t | head -1)'" > "${2:?out file}" ;;
  shot) A exec-out screencap -p > "${2:?file.png}" ;;
  running) sh "pidof $PKG:wine; ps -A -o PID,RSS,NAME | grep -i -E 'wine|amphora|\.exe'" ;;
  *) sed -n '2,5p' "$0" >&2; exit 2 ;;
esac
