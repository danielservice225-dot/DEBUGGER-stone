#!/usr/bin/env bash
set -euo pipefail

usage() {
  echo "Usage: $0 <debuggable.package.name> [pid] [port]" >&2
  echo "Example: $0 org.example.nativetestapp 12345 5039" >&2
  exit 2
}

[[ $# -ge 1 && $# -le 3 ]] || usage
PACKAGE="$1"
PID="${2:-}"
PORT="${3:-5039}"

[[ "$PACKAGE" =~ ^[A-Za-z0-9_]+(\.[A-Za-z0-9_]+)+$ ]] || usage
[[ "$PORT" =~ ^[0-9]+$ ]] && (( PORT > 0 && PORT < 65536 )) || usage

command -v adb >/dev/null 2>&1 || { echo "adb is required (Android platform-tools)." >&2; exit 1; }
adb get-state >/dev/null 2>&1 || { echo "No authorized Android device. Check USB debugging and adb devices." >&2; exit 1; }
ABI_LIST="$(adb shell getprop ro.product.cpu.abilist 2>/dev/null | tr -d '\\r')"
[[ "$ABI_LIST" == *"arm64-v8a"* ]] || { echo "Connected device is not ARM64 (reported ABIs: $ABI_LIST)." >&2; exit 1; }

SCRIPT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
NDK_ROOT="${ANDROID_NDK_HOME:-${ANDROID_NDK_ROOT:-}}"
if [[ -z "$NDK_ROOT" && -n "${ANDROID_HOME:-}" ]]; then NDK_ROOT="$ANDROID_HOME/ndk"; fi
if [[ -z "$NDK_ROOT" && -n "${ANDROID_SDK_ROOT:-}" ]]; then NDK_ROOT="$ANDROID_SDK_ROOT/ndk"; fi

SERVER="${ANDROID_LLDB_SERVER:-}"
if [[ -z "$SERVER" && -f "$SCRIPT_DIR/lldb-server-arm64" ]]; then SERVER="$SCRIPT_DIR/lldb-server-arm64"; fi
if [[ -z "$SERVER" && -f "$SCRIPT_DIR/lldb-server" ]]; then SERVER="$SCRIPT_DIR/lldb-server"; fi
if [[ -z "$SERVER" && -d "$NDK_ROOT" ]]; then
  while IFS= read -r candidate; do SERVER="$candidate"; done < <(
    find "$NDK_ROOT" -type f \\( -path '*/lib/linux/aarch64/lldb-server' -o -path '*/lib64/clang/*/lib/linux/aarch64/lldb-server' \\) -print 2>/dev/null | sort -V
  )
fi
[[ -n "$SERVER" && -f "$SERVER" ]] || {
  echo "ARM64 lldb-server not found. Put lldb-server-arm64 beside this script or set ANDROID_NDK_HOME." >&2
  exit 1
}

if ! adb shell run-as "$PACKAGE" id >/dev/null 2>&1; then
  echo "run-as failed for $PACKAGE. The target app must be installed as debuggable." >&2
  exit 1
fi

if [[ -z "$PID" ]]; then
  PID="$(adb shell pidof -s "$PACKAGE" 2>/dev/null | tr -d '\r' || true)"
fi
[[ "$PID" =~ ^[0-9]+$ ]] || {
  echo "No process PID found for $PACKAGE. Launch the app or pass its PID explicitly." >&2
  exit 1
}
adb shell run-as "$PACKAGE" kill -0 "$PID" >/dev/null 2>&1 || {
  echo "PID $PID is not accessible with the target application's UID. Check the package and PID." >&2
  exit 1
}

REMOTE_TMP="/data/local/tmp/debugger-stone-lldb-server"
APP_DIR="files/debugger-stone-lldb"
REMOTE_APP="$APP_DIR/lldb-server"

echo "Using NDK server: $SERVER"
echo "Target package: $PACKAGE (PID $PID; ABI: $ABI_LIST)"
adb push "$SERVER" "$REMOTE_TMP" >/dev/null
adb shell chmod 755 "$REMOTE_TMP"
adb shell run-as "$PACKAGE" mkdir -p "$APP_DIR"
adb shell run-as "$PACKAGE" cp "$REMOTE_TMP" "$REMOTE_APP"
adb shell run-as "$PACKAGE" chmod 700 "$REMOTE_APP"

# Run under the target app UID. This is intentionally limited to debuggable
# applications for which Android's run-as policy grants access.
adb forward --remove "tcp:$PORT" >/dev/null 2>&1 || true
adb forward "tcp:$PORT" "tcp:$PORT" >/dev/null
echo "Starting lldb-server for PID $PID on device port $PORT..."
adb shell run-as "$PACKAGE" sh -c "cd $APP_DIR && (./lldb-server gdbserver 127.0.0.1:$PORT --attach $PID >server.log 2>&1 < /dev/null & echo \\$! > server.pid)"
SERVER_PID="$(adb shell run-as "$PACKAGE" cat "$APP_DIR/server.pid" 2>/dev/null | tr -d '\\r')"
[[ "$SERVER_PID" =~ ^[0-9]+$ ]] || {
  adb shell run-as "$PACKAGE" cat "$APP_DIR/server.log" >&2 || true
  echo "Could not obtain the remote lldb-server PID." >&2
  exit 1
}
for attempt in {1..10}; do
  if ! adb shell run-as "$PACKAGE" kill -0 "$SERVER_PID" >/dev/null 2>&1; then
    adb shell run-as "$PACKAGE" cat "$APP_DIR/server.log" >&2 || true
    echo "lldb-server exited before the remote debugging session was ready." >&2
    exit 1
  fi
  sleep 0.5
done
adb shell run-as "$PACKAGE" cat "$APP_DIR/server.log" || true

echo
echo "ADB forwarding configured: 127.0.0.1:$PORT -> Android 127.0.0.1:$PORT"
echo "lldb-server process $SERVER_PID is alive under UID for $PACKAGE."
echo "In another terminal, run:"
echo "  lldb"
echo "  (lldb) gdb-remote 127.0.0.1:$PORT"
echo
echo "This attaches only if Android permits the target app's UID to ptrace it."
echo "Stop the session with: adb forward --remove tcp:$PORT"
