#!/usr/bin/env python3
"""Gera addresses.h a partir do corpus de fontes geradas.

Uso: gen_addresses.py <diretorio-do-corpus> <saida-addresses.h>

Le os nomes pes17_fn_XXXXXXXX.cpp, valida que nao ha enderecos duplicados e
emite a lista ordenada usada pelo teste de regressao para conferir o registro
de todas as funcoes no binario linkado.
"""
import pathlib
import re
import sys

NAME = re.compile(r"^pes17_fn_([0-9a-f]{8})\.cpp$")


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    corpus = pathlib.Path(sys.argv[1])
    output = pathlib.Path(sys.argv[2])
    if not corpus.is_dir():
        print(f"erro: corpus nao encontrado em {corpus}", file=sys.stderr)
        return 2

    addresses = set()
    duplicates = []
    ignored = []
    for entry in sorted(corpus.iterdir()):
        match = NAME.match(entry.name)
        if not match:
            ignored.append(entry.name)
            continue
        address = int(match.group(1), 16)
        if address in addresses:
            duplicates.append(entry.name)
        addresses.add(address)

    if not addresses:
        print(f"erro: nenhuma fonte pes17_fn_*.cpp em {corpus}", file=sys.stderr)
        return 2
    if duplicates:
        print(f"erro: enderecos duplicados: {', '.join(duplicates)}", file=sys.stderr)
        return 2
    if ignored:
        print(f"aviso: arquivos ignorados: {', '.join(ignored)}", file=sys.stderr)

    ordered = sorted(addresses)
    lines = [
        "// Gerado por tools/arm64_validation/gen_addresses.py. Nao editar.",
        "#pragma once",
        "",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        "inline constexpr std::uint32_t kGeneratedAddresses[] = {",
    ]
    lines.extend(f"    0x{address:08x}u," for address in ordered)
    lines.extend([
        "};",
        "",
        f"inline constexpr std::size_t kGeneratedCount = {len(ordered)};",
        "",
    ])
    output.write_text("\n".join(lines), encoding="utf-8")
    print(f"addresses.h: {len(ordered)} funcoes geradas em {output}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
