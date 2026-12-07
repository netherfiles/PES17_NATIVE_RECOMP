#!/usr/bin/env bash
# Compila as fontes C++ geradas, linka e executa os testes de regressao ARM64.
#
# Entradas versionadas no repositorio:
#   generated/functions-corpus.tar.gz   corpus de fontes geradas (sem .tmp)
#   generated/functions.sha256          manifesto SHA-256 do corpus
#   runtime/                            camada de execucao
#   tests/arm64/                        arnes de teste
#
# Saidas (por padrao em build/arm64-validation, ignorado pelo git):
#   functions/  obj/  obj-runtime/  pes17_arm64_test  pes17_arm64_test_patched
#   regression.log  summary.txt  undefined_symbols.txt
#   undefined_symbols_classified.txt  logs/
#
# Uso:
#   ANDROID_NDK_ROOT=/caminho/ndk/25.1.8937393 tools/arm64_validation/build_and_test.sh
#
# Variaveis:
#   ANDROID_NDK_ROOT        NDK r25.1 (obrigatorio)
#   ANDROID_API             API level do alvo (padrao 21)
#   JOBS                    compilacoes paralelas (padrao: nproc)
#   PES17_VALIDATION_DIR    diretorio de saida (padrao: build/arm64-validation)
#   QEMU_AARCH64            comando do qemu (padrao: qemu-aarch64-static)

set -euo pipefail

script_dir=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
repo_root=$(cd "$script_dir/../.." && pwd)

ndk=${ANDROID_NDK_ROOT:-${ANDROID_NDK_HOME:-${ANDROID_NDK:-}}}
if [[ -z $ndk || ! -d $ndk ]]; then
    echo "erro: defina ANDROID_NDK_ROOT apontando para o NDK r25.1 (ex.: \$ANDROID_SDK_ROOT/ndk/25.1.8937393)" >&2
    exit 2
fi

api=${ANDROID_API:-21}
case $(uname -s) in
    Linux) host_tag=linux-x86_64 ;;
    Darwin) host_tag=darwin-x86_64 ;;
    *) echo "erro: host nao suportado: $(uname -s)" >&2; exit 2 ;;
esac
toolchain=$ndk/toolchains/llvm/prebuilt/$host_tag
cxx=$toolchain/bin/aarch64-linux-android${api}-clang++
nm=$toolchain/bin/llvm-nm
[[ -x $cxx ]] || { echo "erro: compilador nao encontrado: $cxx" >&2; exit 2; }
[[ -x $nm ]] || { echo "erro: llvm-nm nao encontrado: $nm" >&2; exit 2; }
command -v python3 >/dev/null || { echo "erro: python3 e necessario" >&2; exit 2; }

out=${PES17_VALIDATION_DIR:-$repo_root/build/arm64-validation}
jobs=${JOBS:-$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)}
corpus_archive=$repo_root/generated/functions-corpus.tar.gz
corpus_manifest=$repo_root/generated/functions.sha256
functions=$out/functions
objects=$out/obj
runtime_objects=$out/obj-runtime
logs=$out/logs

[[ -f $corpus_archive ]] || { echo "erro: corpus ausente: $corpus_archive" >&2; exit 2; }
[[ -f $corpus_manifest ]] || { echo "erro: manifesto ausente: $corpus_manifest" >&2; exit 2; }

mkdir -p "$out" "$logs" "$objects" "$runtime_objects"

hash_file() {
    python3 - "$1" <<'PY'
import hashlib, sys
print(hashlib.sha256(open(sys.argv[1], "rb").read()).hexdigest())
PY
}

# ---------------------------------------------------------------- 1. corpus
corpus_hash=$(hash_file "$corpus_archive")
if [[ ! -f $out/corpus.sha256 || $(cat "$out/corpus.sha256") != "$corpus_hash" ]]; then
    echo "== corpus: extraindo $corpus_archive"
    rm -rf "$functions"
    mkdir -p "$functions"
    tar -xzf "$corpus_archive" -C "$out"
    printf '%s\n' "$corpus_hash" > "$out/corpus.sha256"
else
    echo "== corpus: ja extraido em $functions"
fi
python3 "$script_dir/verify_corpus.py" "$functions" "$corpus_manifest"

sources=()
while IFS= read -r source; do sources+=("$source"); done < <(find "$functions" -maxdepth 1 -name 'pes17_fn_*.cpp' | sort)
echo "== corpus: ${#sources[@]} fontes"
[[ ${#sources[@]} -gt 0 ]] || { echo "erro: corpus vazio" >&2; exit 2; }

# ------------------------------------------------------- 2. objetos gerados
echo "== compilando ${#sources[@]} fontes para aarch64-linux-android${api}"
: > "$out/compile_failures.txt"
compile_one() {
    local source=$1
    local base
    base=$(basename "${source%.cpp}")
    local object=$objects/$base.o
    [[ -s $object ]] && return 0
    if ! "$cxx" -std=c++20 -O1 -fPIC \
            -I"$repo_root" -I"$repo_root/runtime" -I"$repo_root/runtime/win32" \
            -c "$source" -o "$object" > "$logs/$base.compile.log" 2>&1; then
        printf '%s\n' "$base" >> "$out/compile_failures.txt"
    fi
}
export -f compile_one
export cxx repo_root objects logs

printf '%s\0' "${sources[@]}" | xargs -0 -P "$jobs" -I{} bash -c 'compile_one "$@"' _ {}

compiled=$(find "$objects" -maxdepth 1 -name '*.o' | wc -l | tr -d ' ')
failed=$(wc -l < "$out/compile_failures.txt" | tr -d ' ')
echo "== objetos gerados: $compiled/${#sources[@]} (falhas: $failed)"
if [[ $failed -ne 0 ]]; then
    echo "erro: $failed fonte(s) nao compilaram; primeiros logs:" >&2
    head -5 "$out/compile_failures.txt" | while read -r base; do
        echo "--- $base" >&2
        sed -n '1,15p' "$logs/$base.compile.log" >&2
    done
    exit 1
fi

# ------------------------------------------------------ 3. objetos runtime
runtime_sources=(
    runtime/execution/machine_state.cpp
    runtime/execution/function_registry.cpp
    runtime/ir/ir.cpp
    runtime/ir/operand.cpp
    runtime/win32/win32_stubs.cpp
    runtime/win32/win32_file_stubs.cpp
    runtime/win32/crt_stubs.cpp
    runtime/win32/win32_bridge.cpp
)
echo "== compilando ${#runtime_sources[@]} fontes do runtime"
for source in "${runtime_sources[@]}"; do
    base=$(basename "${source%.cpp}")
    "$cxx" -std=c++20 -O1 -fPIC \
        -I"$repo_root" -I"$repo_root/runtime" -I"$repo_root/runtime/win32" \
        -c "$repo_root/$source" -o "$runtime_objects/$base.o"
done

# --------------------------------------------------------- 4. censo de simbolos
echo "== censo de simbolos indefinidos"
python3 - "$nm" "$objects" > "$out/undefined_symbols.txt" <<'PY'
import pathlib, subprocess, sys
nm, directory = sys.argv[1], pathlib.Path(sys.argv[2])
symbols = set()
for obj in sorted(directory.glob("*.o")):
    output = subprocess.run([nm, "-u", "--format=posix", str(obj)],
                            check=True, capture_output=True, text=True).stdout
    for line in output.splitlines():
        if line.strip():
            symbols.add(line.split()[0].split("@")[0])
print("\n".join(sorted(symbols)))
PY
symbol_count=$(wc -l < "$out/undefined_symbols.txt" | tr -d ' ')
echo "== simbolos indefinidos unicos: $symbol_count"
python3 "$script_dir/classify_undefined.py" "$out/undefined_symbols.txt" "$out/undefined_symbols_classified.txt"

# ------------------------------------------------------- 5. addresses e link
python3 "$script_dir/gen_addresses.py" "$functions" "$out/addresses.h"

echo "== linkando binario de teste estatico"
find "$objects" "$runtime_objects" -maxdepth 1 -name '*.o' | sort > "$out/objects.rsp"
"$cxx" -std=c++20 -O1 -static \
    -I"$repo_root" -I"$repo_root/runtime" -I"$repo_root/runtime/win32" -I"$out" \
    "$repo_root/tests/arm64/arm64_regression_test.cpp" \
    "$repo_root/tests/arm64/android_log_stub.cpp" \
    @"$out/objects.rsp" -o "$out/pes17_arm64_test" -lm

size=$(wc -c < "$out/pes17_arm64_test" | tr -d ' ')
linked=$("$nm" --defined-only --format=posix "$out/pes17_arm64_test" | grep -c '^_Z17pes17_fn_' || true)
echo "== link OK: $size bytes, $linked funcoes pes17_fn_* definidas"

# ------------------------------------------------------------- 6. execucao
qemu=${QEMU_AARCH64:-qemu-aarch64-static}
python3 "$script_dir/fix_tls_alignment.py" "$out/pes17_arm64_test" "$out/pes17_arm64_test_patched"

if command -v "$qemu" >/dev/null 2>&1; then
    echo "== executando sob $qemu"
    set +e
    "$qemu" "$out/pes17_arm64_test_patched" 2>&1 | tee "$out/regression.log"
    status=${PIPESTATUS[0]}
    set -e
elif [[ $(uname -m) == aarch64* || $(uname -m) == arm64* ]]; then
    echo "== executando no host ARM64"
    set +e
    "$out/pes17_arm64_test_patched" 2>&1 | tee "$out/regression.log"
    status=${PIPESTATUS[0]}
    set -e
else
    echo "erro: $qemu nao encontrado e o host nao e ARM64; binario linkado mas nao executado" >&2
    exit 3
fi

checks_ok=$(grep -c '^\[ OK \]' "$out/regression.log" || true)
if [[ $status -ne 0 ]]; then
    echo "erro: teste de regressao falhou (exit $status)" >&2
    exit 1
fi

cat > "$out/summary.txt" <<EOF
PES17 ARM64 validation
======================
NDK: $ndk (API $api)
fontes geradas: ${#sources[@]}
objetos gerados: $compiled
falhas de compilacao: $failed
fontes do runtime: ${#runtime_sources[@]}
simbolos indefinidos unicos: $symbol_count
binario de teste: $size bytes
funcoes pes17_fn_* definidas: $linked
execucao: exit $status ($checks_ok checagens OK)
resultado: PASSOU
EOF

echo
cat "$out/summary.txt"
