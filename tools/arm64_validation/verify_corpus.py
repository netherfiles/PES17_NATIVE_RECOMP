#!/usr/bin/env python3
"""Confere o manifesto SHA-256 do corpus de fontes geradas.

Uso: verify_corpus.py <diretorio-do-corpus> <manifesto>

O manifesto usa o formato "sha256  nome-do-arquivo" (um por linha), gerado a
partir do mesmo corpus empacotado em generated/functions-corpus.tar.gz.
"""
import hashlib
import pathlib
import sys


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    corpus = pathlib.Path(sys.argv[1])
    manifest = pathlib.Path(sys.argv[2])
    if not manifest.is_file():
        print(f"erro: manifesto nao encontrado em {manifest}", file=sys.stderr)
        return 2

    checked = 0
    failed = []
    for line in manifest.read_text(encoding="utf-8").splitlines():
        if not line.strip():
            continue
        digest, name = line.split(None, 1)
        path = corpus / name.strip()
        checked += 1
        if not path.is_file():
            failed.append(f"ausente: {name.strip()}")
            continue
        actual = hashlib.sha256(path.read_bytes()).hexdigest()
        if actual != digest:
            failed.append(f"divergente: {name.strip()}")

    if failed:
        print(f"corpus: {checked} arquivos conferidos, {len(failed)} problemas", file=sys.stderr)
        for item in failed[:20]:
            print(f"  {item}", file=sys.stderr)
        return 1
    print(f"corpus: {checked} arquivos conferidos, SHA-256 OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
