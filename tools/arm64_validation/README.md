# Validação ARM64 das fontes geradas

Pipeline reproduzível que compila o corpus de funções recompiladas, linka com
a camada de execução e roda os testes de regressão em ARM64. Não depende de
nada em `.tmp`: as entradas estão versionadas no repositório.

## Entradas

| Caminho | Papel |
| --- | --- |
| `generated/functions-corpus.tar.gz` | 2.806 fontes `pes17_fn_*.cpp` geradas pelo recompilador |
| `generated/functions.sha256` | manifesto SHA-256 de cada fonte do corpus |
| `runtime/` | camada de execução (`MachineState`, registro, bridges Win32) |
| `tests/arm64/` | arnês de regressão (18 checagens) e stub de `__android_log_vprint` |

O corpus é saída do próprio recompilador (`runtime/android/native_analyzer`)
aplicado ao executável PES 2017. O executável não é versionado; para regenerar
o corpus localmente (com o executável em mãos):

```sh
# build do analisador host, ver CMakeLists.txt / main.cpp
./pes17_host <caminho-do-exe> build/arm64-validation
```

## Uso

```sh
ANDROID_NDK_ROOT=$ANDROID_SDK_ROOT/ndk/25.1.8937393 \
  tools/arm64_validation/build_and_test.sh
```

Variáveis: `ANDROID_NDK_ROOT` (obrigatória), `ANDROID_API` (padrão 21), `JOBS`
(padrão: nº de CPUs), `PES17_VALIDATION_DIR` (padrão `build/arm64-validation`),
`QEMU_AARCH64` (padrão `qemu-aarch64-static`).

O script:

1. extrai o corpus e confere o manifesto SHA-256;
2. compila cada fonte com o clang do NDK para `aarch64-linux-android21`
   (`-std=c++20 -O1 -fPIC`) — nenhum shim ou `-include` externo;
3. compila as sete fontes do runtime;
4. gera `undefined_symbols.txt` e classifica cada símbolo por origem;
5. gera `addresses.h`, linka o binário estático de teste e confere o número de
   funções `pes17_fn_*` definidas;
6. ajusta `PT_TLS` (exigência do loader do qemu com bionic estático) e executa
   o teste, que falha com código diferente de zero em qualquer checagem errada.

Saídas em `build/arm64-validation/`: `summary.txt`, `regression.log`,
`undefined_symbols.txt`, `undefined_symbols_classified.txt` e `logs/`.

## Requisitos

* NDK r25.1 (`25.1.8937393`) — mesmo toolchain do APK; o código gerado usa
  `pes17::bit_cast` (`runtime/execution/bit_cast_compat.h`) e compila sem
  depender de `std::bit_cast` do C++20.
* `qemu-aarch64-static` (pacote `qemu-user-static`) ou host ARM64 para
  executar o binário.
* `python3` para geração de `addresses.h`, verificação do corpus e
  classificação de símbolos.

## Classificação dos símbolos indefinidos

As fontes geradas deixam 29 símbolos indefinidos, todos legítimos:

* **14 do runtime** — `MachineState::reg/fpu/pushFpu/popFpu`,
  `GuestMemory::read8/16/32/64` e `write8/16/32/64`,
  `RegisterRecompiledFunction` e `DispatchCall`, definidos em
  `runtime/execution`.
* **15 de compiler-rt** — `__addtf3`, `__divtf3`, `__multf3`, `__subtf3`,
  `__extenddftf2`, `__extendsftf2`, `__trunctfdf2`, `__trunctfsf2`,
  `__fix*`, `__float*`, `__lttf2`, `__netf2`, `__unordtf2`: suporte de
  `long double` IEEE binary128 no AArch64, fornecido pelo toolchain.

No nível do link completo entra ainda `__android_log_vprint`, do liblog; o
arnês de teste usa `tests/arm64/android_log_stub.cpp` para dispensar `-llog`.
Nenhum símbolo precisa de implementação nova no projeto.
