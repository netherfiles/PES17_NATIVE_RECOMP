#!/usr/bin/env python3
"""Ajusta o alinhamento de PT_TLS para executar o binario bionic sob qemu.

Os binarios estaticos do bionic declaram PT_TLS com alinhamento de 8 bytes,
mas o loader exige 64 no ARM64. O qemu aplica essa exigencia ao binario do
convidado e aborta com "executable's TLS segment is underaligned"; o Android
real nao. O script copia o binario e eleva p_align do PT_TLS para 64.

Uso: fix_tls_alignment.py <entrada> <saida>
"""
import shutil
import struct
import sys

PT_TLS = 7
REQUIRED_ALIGN = 64


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    source, destination = sys.argv[1], sys.argv[2]
    data = bytearray(open(source, "rb").read())
    if data[:4] != b"\x7fELF" or data[4] != 2:
        print(f"erro: {source} nao e um ELF64", file=sys.stderr)
        return 2

    program_offset = struct.unpack_from("<Q", data, 0x20)[0]
    entry_size = struct.unpack_from("<H", data, 0x36)[0]
    entry_count = struct.unpack_from("<H", data, 0x38)[0]

    patched = False
    for index in range(entry_count):
        offset = program_offset + index * entry_size
        if struct.unpack_from("<I", data, offset)[0] != PT_TLS:
            continue
        previous = struct.unpack_from("<Q", data, offset + 0x30)[0]
        if previous < REQUIRED_ALIGN:
            struct.pack_into("<Q", data, offset + 0x30, REQUIRED_ALIGN)
            patched = True
        print(f"PT_TLS align {previous} -> {max(previous, REQUIRED_ALIGN)}")

    if not patched:
        print("PT_TLS ja alinhado; copiando sem alteracao")
    open(destination, "wb").write(data)
    shutil.copymode(source, destination)
    return 0


if __name__ == "__main__":
    sys.exit(main())
