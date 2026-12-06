#!/usr/bin/env python3
"""Classifica os simbolos indefinidos das fontes geradas.

Uso: classify_undefined.py <nm-undefinidos.txt> <relatorio.txt>

Le a lista de simbolos indefinidos (um por linha, saida de `llvm-nm -u`) e
agrupa cada um pela origem que deve satisfaze-lo na linkagem:

  runtime        - funcoes definidas pelo proprio projeto (runtime/execution)
  compiler-rt    - suporte de long double IEEE binary128 do toolchain
  liblog         - liblog do Android (o arnes usa tests/arm64/android_log_stub.cpp)
  libc/libc++    - biblioteca padrao do toolchain
  UNCLASSIFIED   - precisa de implementacao no projeto

Sai com codigo 3 quando existe algum simbolo nao classificado.
"""
import pathlib
import re
import sys

SOFT_FLOAT = {
    "__addtf3", "__divtf3", "__extenddftf2", "__extendsftf2", "__fixtfdi",
    "__fixtfsi", "__floatditf", "__floatsitf", "__lttf2", "__multf3",
    "__netf2", "__subtf3", "__trunctfdf2", "__trunctfsf2", "__unordtf2",
}

LIBC = {
    "memcpy", "memmove", "memset", "memcmp", "abort",
    "__cxa_atexit", "__cxa_finalize", "__cxa_guard_acquire", "__cxa_guard_release",
    "__stack_chk_fail", "__stack_chk_guard", "__errno", "strlen",
}


def classify(symbol: str) -> str:
    if symbol.startswith("_ZN5pes179execution") or symbol.startswith("_ZNK5pes179execution"):
        return "runtime (runtime/execution)"
    if "_ZN5pes17" in symbol or symbol.startswith("pes17::"):
        return "runtime (projeto)"
    if symbol in SOFT_FLOAT:
        return "compiler-rt (soft-float long double)"
    if symbol.startswith("__android_log"):
        return "liblog (Android)"
    if symbol in LIBC or symbol.startswith("_ZdlPv") or symbol.startswith("_Znwm") \
            or symbol.startswith("_Unwind_") or symbol.startswith("__cxa_"):
        return "libc/libc++"
    return "UNCLASSIFIED (precisa de implementacao)"


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    source = pathlib.Path(sys.argv[1])
    destination = pathlib.Path(sys.argv[2])
    symbols = sorted({line.strip() for line in source.read_text().splitlines() if line.strip()})

    groups = {}
    for symbol in symbols:
        groups.setdefault(classify(symbol), []).append(symbol)

    report = [f"simbolos indefinidos nas fontes geradas: {len(symbols)}"]
    for group in sorted(groups):
        report.append(f"\n{group} ({len(groups[group])})")
        report.extend(f"  {symbol}" for symbol in groups[group])
    unclassified = groups.get("UNCLASSIFIED (precisa de implementacao)", [])
    report.append(f"\nnao classificados: {len(unclassified)}")
    destination.write_text("\n".join(report) + "\n", encoding="utf-8")
    print("\n".join(report))
    return 3 if unclassified else 0


if __name__ == "__main__":
    sys.exit(main())
