#!/usr/bin/env python3
"""Start the Android NDK lldb-server for an authorized debuggable app over ADB."""
from __future__ import annotations

import argparse
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path
from typing import List, Optional


def run(command: List[str], *, timeout: int = 20, check: bool = True) -> str:
    try:
        result = subprocess.run(command, text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=timeout, check=False)
    except (OSError, subprocess.TimeoutExpired) as exc:
        raise RuntimeError(f"Commande impossible: {' '.join(command)}: {exc}") from exc
    output = (result.stdout or "").strip()
    if check and result.returncode != 0:
        raise RuntimeError(f"Commande échouée ({result.returncode}): {' '.join(command)}\n{output}")
    return output


def find_server(script_dir: Path, ndk_root: Optional[str]) -> Path:
    explicit = os.environ.get("ANDROID_LLDB_SERVER")
    candidates: List[Path] = []
    if explicit:
        candidates.append(Path(explicit).expanduser())
    candidates.extend([script_dir / "lldb-server-arm64", script_dir / "lldb-server"])
    root = ndk_root or os.environ.get("ANDROID_NDK_HOME") or os.environ.get("ANDROID_NDK_ROOT")
    if not root:
        sdk = os.environ.get("ANDROID_SDK_ROOT") or os.environ.get("ANDROID_HOME")
        if sdk:
            root = str(Path(sdk) / "ndk")
    if root:
        root_path = Path(root).expanduser()
        if root_path.is_dir():
            candidates.extend(root_path.glob("*/toolchains/llvm/prebuilt/*/lib/clang/*/lib/linux/aarch64/lldb-server"))
            candidates.extend(root_path.glob("toolchains/llvm/prebuilt/*/lib/clang/*/lib/linux/aarch64/lldb-server"))
            candidates.extend(root_path.glob("**/lib/linux/aarch64/lldb-server"))
    for candidate in candidates:
        if candidate.is_file():
            return candidate.resolve()
    raise RuntimeError("lldb-server ARM64 introuvable. Placez lldb-server-arm64 à côté du script ou indiquez le dossier NDK.")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("package", help="Nom du package Android debuggable")
    parser.add_argument("pid", nargs="?", default="", help="PID facultatif (détection automatique sinon)")
    parser.add_argument("port", nargs="?", type=int, default=5039, help="Port ADB (défaut: 5039)")
    parser.add_argument("--serial", default=os.environ.get("ANDROID_SERIAL", ""), help="Identifiant adb devices")
    parser.add_argument("--ndk", default="", help="Dossier racine du NDK")
    parser.add_argument("--adb", default="adb", help="Chemin de l'exécutable adb")
    args = parser.parse_args()

    if not re.fullmatch(r"[A-Za-z0-9_]+(?:\.[A-Za-z0-9_]+)+", args.package):
        parser.error("Nom de package Android invalide.")
    if not 1 <= args.port <= 65535:
        parser.error("Le port doit être compris entre 1 et 65535.")
    if args.pid and not args.pid.isdigit():
        parser.error("Le PID doit être numérique.")
    adb_path = shutil.which(args.adb) if not Path(args.adb).is_file() else args.adb
    if not adb_path:
        raise RuntimeError("adb introuvable. Installez Android Platform-tools et ajoutez adb au PATH.")
    adb = [adb_path] + (["-s", args.serial] if args.serial else [])

    state = run(adb + ["get-state"])
    if state.strip() != "device":
        raise RuntimeError(f"Aucun appareil ADB autorisé (état: {state or 'inconnu'}). Déverrouillez le téléphone et acceptez la clé USB.")
    abi = run(adb + ["shell", "getprop", "ro.product.cpu.abilist"]).replace("\r", "")
    if "arm64-v8a" not in abi:
        raise RuntimeError(f"Appareil non ARM64 (ABI détectées: {abi}).")

    server = find_server(Path(__file__).resolve().parent, args.ndk)
    run(adb + ["shell", "run-as", args.package, "id"])
    pid = args.pid or run(adb + ["shell", "pidof", "-s", args.package]).replace("\r", "").strip()
    if not pid.isdigit():
        raise RuntimeError(f"PID introuvable pour {args.package}. Lancez l'application cible ou fournissez son PID.")
    run(adb + ["shell", "run-as", args.package, "kill", "-0", pid])

    remote_tmp = "/data/local/tmp/debugger-stone-lldb-server"
    app_dir = "files/debugger-stone-lldb"
    remote_server = f"{app_dir}/lldb-server"
    run(adb + ["push", str(server), remote_tmp], timeout=60)
    run(adb + ["shell", "chmod", "755", remote_tmp])
    run(adb + ["shell", "run-as", args.package, "mkdir", "-p", app_dir])
    run(adb + ["shell", "run-as", args.package, "cp", remote_tmp, remote_server])
    run(adb + ["shell", "run-as", args.package, "chmod", "700", remote_server])

    run(adb + ["forward", "--remove", f"tcp:{args.port}"], check=False)
    run(adb + ["forward", f"tcp:{args.port}", f"tcp:{args.port}"])
    remote_command = (
        f"cd {app_dir} && "
        f"(./lldb-server gdbserver 127.0.0.1:{args.port} --attach {pid} "
        ">server.log 2>&1 < /dev/null & echo $! > server.pid)"
    )
    run(adb + ["shell", "run-as", args.package, "sh", "-c", remote_command])
    server_pid = ""
    for _ in range(10):
        server_pid = run(adb + ["shell", "run-as", args.package, "cat", f"{app_dir}/server.pid"], check=False).replace("\r", "").strip()
        if server_pid.isdigit():
            alive = run(adb + ["shell", "run-as", args.package, "kill", "-0", server_pid], check=False)
            if not alive:
                break
        time.sleep(0.5)
    if not server_pid.isdigit() or run(adb + ["shell", "run-as", args.package, "kill", "-0", server_pid], check=False):
        log = run(adb + ["shell", "run-as", args.package, "cat", f"{app_dir}/server.log"], check=False)
        run(adb + ["forward", "--remove", f"tcp:{args.port}"], check=False)
        raise RuntimeError("lldb-server n'est pas resté actif.\n" + log)

    log = run(adb + ["shell", "run-as", args.package, "cat", f"{app_dir}/server.log"], check=False)
    print(f"Appareil ARM64 connecté: {args.serial or 'appareil ADB par défaut'}")
    print(f"Cible: {args.package} (PID {pid})")
    print(f"lldb-server actif: PID {server_pid}")
    print(f"Transfert ADB: 127.0.0.1:{args.port} -> appareil:{args.port}")
    if log:
        print(log)
    print("La session est prête. DEBUGGER-stone va maintenant connecter LLDB-DAP.")
    print(f"Pour fermer le transfert: {shlex_quote(adb_path)} {' '.join(['-s', args.serial]) if args.serial else ''} forward --remove tcp:{args.port}")
    return 0


def shlex_quote(value: str) -> str:
    # Display-only quoting; no shell is used to execute this command.
    return "'" + value.replace("'", "'\\''") + "'"


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except RuntimeError as error:
        print(f"ERREUR: {error}", file=sys.stderr)
        raise SystemExit(1)
