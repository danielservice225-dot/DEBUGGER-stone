#!/usr/bin/env python3
"""Compare DEBUGGER-stone source evidence with the documented x64dbg feature set.

This is a source inventory, not a runtime proof. A feature is only marked
partial when implementation evidence exists in application source; tests are
reported separately and must pass on their own CI runner.
"""
from __future__ import annotations
import argparse
import json
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

FEATURES = [
    ("debug_launch", "Démarrage / débogage EXE-DLL", "src/gui/debug_adapter_client.cpp", [r'QStringLiteral\("launch"\)', r'process_\.start']),
    ("x86_x64_targets", "Cibles x86 et x64", "src", [r'X86|x86|x64|X64|Architecture::X86|Architecture::X64']),
    ("execution_control", "Continuer, pause, pas à pas", "src/gui/debug_adapter_client.cpp", [r'continueExecution', r'pauseExecution', r'stepOver', r'stepInto', r'stepOut']),
    ("disassembler", "Désassembleur", "src", [r'Capstone|cs_disasm|cs_open']),
    ("assembler", "Assembleur intégré", "src", [r'XEDParse|asmjit|assembleInstruction']),
    ("expression_parser", "Moteur d'expressions C-like", "src/gui/debug_adapter_client.cpp", [r'setExpression|evaluate']),
    ("logging", "Journal / console de débogage", "src/gui/debug_adapter_client.cpp", [r'outputLine|output']),
    ("notes", "Notes", "src", [r'\bnotes?\b']),
    ("memory_map", "Carte mémoire des processus", "src", [r'memory.?map|queryVirtualMemory|VirtualQueryEx|GetMemoryRegionInfo']),
    ("modules_symbols", "Modules et symboles", "src", [r'modules|symbol(?:s|ication)?|PDB']),
    ("source_view", "Vue du code source", "src/gui", [r'sourcePath|sourcePath|QPlainTextEdit']),
    ("threads", "Vue des threads", "src/gui/debug_adapter_client.cpp", [r'requestThreads|QStringLiteral\("threads"\)']),
    ("register_view", "Vue des registres CPU", "src/gui", [r'registersUpdated|registerScopeReference_|QTableWidget']),
    ("register_edit", "Modification des registres", "src/gui/debug_adapter_client.cpp", [r'setExpression|setRegisterValue']),
    ("call_stack", "Pile d'appels", "src/gui/debug_adapter_client.cpp", [r'requestStackTrace|QStringLiteral\("stackTrace"\)']),
    ("seh", "Vue SEH", "src", [r'\bSEH\b|exception chain']),
    ("handles_privileges_tcp", "Handles, privilèges et connexions TCP", "src", [r'enumerateHandles|GetProcessHandle|TCP connections']),
    ("memory_dump", "Dump mémoire multi-formats", "src/gui", [r'readMemory|memoryUpdated']),
    ("memory_write", "Écriture mémoire du processus", "src/gui/debug_adapter_client.cpp", [r'writeMemory|memoryWriteCompleted']),
    ("dynamic_stack", "Pile dynamique", "src", [r'dynamic stack|stack memory']),
    ("executable_patching", "Patch d'exécutable", "src", [r'patchExecutable|executable patch|writeFile']),
    ("module_string_recognition", "Reconnaissance dynamique modules/chaînes", "src", [r'string recognition|module recognition']),
    ("user_database", "Base utilisateur JSON (labels/commentaires/bookmarks)", "src", [r'QJsonDocument|bookmark|user database']),
    ("pdb", "Symboles PDB", "src", [r'PDB|CodeView|DbgHelp']),
    ("scripting", "Langage de scripts de débogage", "src", [r'script engine|script command|automation script']),
    ("plugins", "API de plugins", "src", [r'plugin API|QPluginLoader|addPlugin']),
    ("anti_debug", "Outils anti-debug", "src", [r'anti.?debug']),
    ("import_reconstruction", "Reconstruction de table d'import (Scylla)", "src", [r'Scylla|import reconstruction']),
    ("analysis", "Analyse statique / annotations", "src", [r'BinaryAnalyzer|analyzeBinary|analysis']),
    ("conditional_breakpoints", "Points d'arrêt conditionnels", "src/gui/debug_adapter_client.cpp", [r'condition|hitCondition']),
    ("source_breakpoints", "Points d'arrêt source", "src/gui/debug_adapter_client.cpp", [r'toggleSourceBreakpoint|setBreakpoints']),
    ("hardware_watchpoints", "Watchpoints de données (matériels selon LLDB/cible)", "src/gui/debug_adapter_client.cpp", [r'dataBreakpointInfo|setDataBreakpoints']),
    ("trace", "Traçage flexible et collecte de données", "src", [r'trace session|trace event|trace data']),
    ("control_flow_graph", "Graphe de flot de contrôle", "src", [r'control.?flow graph|CFG']),
    ("jump_sidebar", "Barre latérale des sauts", "src/gui", [r'jump arrows|jump target']),
    ("syntax_highlight", "Coloration des instructions/registres", "src/gui", [r'instruction token|syntax highlighter']),
    ("themes_hotkeys", "Thèmes et raccourcis personnalisables", "src/gui", [r'theme|QKeySequence']),
    ("mnemonic_help", "Aide mnémoniques et registres", "src", [r'mnemonic help|register help']),
    ("code_folding", "Repli de code", "src/gui", [r'code folding|setFolding']),
    ("favorites", "Menu d'outils favoris", "src/gui", [r'favourites|favorites menu']),
    ("native_x64dbg", "Moteur / interface x64dbg officiels intégrés", "src/gui/main_window.cpp", [r'x64dbg\.exe|startDetached']),
]

TESTS = {
    "register_edit": ("tests/lldb_dap_smoke.py", [r'register write', r'read-back mismatch']),
    "memory_write": ("tests/lldb_dap_smoke.py", [r'writeMemory', r'readback mismatch']),
    "source_breakpoints": ("tests/lldb_dap_smoke.py", [r'setBreakpoints', r'verified']),
    "hardware_watchpoints": ("tests/lldb_dap_smoke.py", [r"dataBreakpointInfo", r"setDataBreakpoints", r"event", r"stopped"]),
}

def read_scope(scope: str) -> str:
    base = ROOT / scope
    if base.is_file():
        return base.read_text(encoding="utf-8", errors="ignore")
    if base.is_dir():
        chunks = []
        for path in sorted(base.rglob("*")):
            if path.is_file() and path.suffix.lower() in {".cpp", ".hpp", ".h", ".cc", ".c", ".py", ".cmake", ".txt"}:
                if ".git" not in path.parts and "vendor" not in path.parts:
                    chunks.append(path.read_text(encoding="utf-8", errors="ignore"))
        return "\n".join(chunks)
    return ""

def audit():
    rows = []
    for key, label, scope, patterns in FEATURES:
        content = read_scope(scope)
        matched = [p for p in patterns if re.search(p, content, re.I)]
        status = "partiel" if matched else "absent"
        if key == "native_x64dbg" and matched:
            status = "externe uniquement"
        test = TESTS.get(key)
        test_status = "aucun test d'intégration dédié"
        if test:
            test_text = read_scope(test[0])
            test_status = "assertions présentes" if all(re.search(p, test_text, re.I) for p in test[1]) else "test incomplet"
        rows.append({"id": key, "fonctionnalite": label, "etat_source": status,
                     "preuves_source": matched, "preuve_test": test_status})
    return rows

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--format", choices=("markdown", "json"), default="markdown")
    args = parser.parse_args()
    rows = audit()
    if args.format == "json":
        print(json.dumps({"avertissement": "Inventaire statique du code, pas une validation runtime.", "fonctionnalites": rows}, ensure_ascii=False, indent=2))
        return
    print("# Comparaison de parité x64dbg / DEBUGGER-stone")
    print()
    print("> Audit statique des sources. « Partiel » signifie qu'un début d'implémentation est repéré, pas que la fonctionnalité est équivalente ni validée. Les tests sont indiqués séparément.")
    print()
    print("| Fonctionnalité x64dbg | État dans DEBUGGER-stone | Test d'intégration |")
    print("|---|---|---|")
    for row in rows:
        print(f"| {row['fonctionnalite']} | {row['etat_source']} | {row['preuve_test']} |")
    partial = sum(r["etat_source"] != "absent" for r in rows)
    print()
    print(f"**{partial}/{len(rows)} fonctionnalités** présentent au moins une preuve source. Cela ne constitue pas une parité fonctionnelle.")
    print("Référence : https://help.x64dbg.com/en/latest/introduction/Feature-set.html")

if __name__ == "__main__":
    main()
