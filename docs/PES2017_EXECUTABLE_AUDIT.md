# Auditoria de integridade do executável disponível

Este documento registra o que foi medido no único binário do jogo presente no
workspace, sem inferência.

## Arquivo analisado

```
caminho : .tmp/exe/pes2013.exe        (nome do arquivo)
tamanho : 110.181.376 bytes
sha256  : 771d69d42cea26cffa5ab54d28985a99207d093fcac054c8a2c24297ca64dc45
```

O nome do arquivo engana: o conteúdo é **Pro Evolution Soccer 2017**.

- recurso de manifesto (`GameExecutable path="PES2017.exe"`),
- `\KONAMI\Pro Evolution Soccer 2017\settings.dat`,
- `Copyright (C) 2016 Konami Digital Entertainment Co., Ltd.`,
- ícone/PES_ICON e XML de instalação com `Pro Evolution Soccer 2017`.

Portanto não existe um segundo executável PES 2017 no workspace: só este
arquivo, renomeado.

## Cabeçalho PE

```
machine 0x014C (i386, PE32)      linker 12.0 (VS2013)
ImageBase 0x00400000             SizeOfImage 0x0691D000
EntryPoint 0x047D6000            subsystem 2 (GUI, 5.1)
seções 14                        overlay 0 bytes
```

## Seções (entropia de Shannon sobre o primeiro MiB de cada uma)

| seção | VA | vsize | raw | flags | entropia | leitura |
| --- | --- | --- | --- | --- | --- | --- |
| .srdata | 0x1000 | 0x1A80400 | 0x1A80400 | R | 0.30 | 27 MB praticamente zerados (conteúdo original removido) |
| .sdata | 0x1A82000 | 0x22600 | 0x22600 | R | 1.75 | dados pequenos |
| .xtls | 0x1AA5000 | 0x5C2600 | 0x5C2600 | RW | 6.28 | bloco cifrado do protetor |
| .code | 0x2068000 | 0x523B3C | 0x523C00 | RX | 5.46 | código comprimido/cifrado do protetor |
| .text | 0x258C000 | 0x200 | 0x200 | RX | 0.00 | 512 bytes vazios |
| .idata | 0x258D000 | 0x72A00 | 0x72A00 | RX | 1.12 | tabela de imports |
| .trace | 0x2600000 | 0x1DB0123 | 0x1DB0200 | RWX | 6.08 | bloco do protetor |
| .xcode | 0x43B1000 | 0x22C23 | 0x22E00 | RWX | 5.90 | bloco do protetor |
| .data1 | 0x43D4000 | 0x170 | 0x200 | RWX | 3.71 | — |
| .reloc | 0x43D5000 | 0x3B | 0x200 | R | 0.97 | 0 relocations reais |
| .link | 0x43D6000 | 0x22 | 0x200 | RX | 0.61 | stub de 34 bytes do EntryPoint |
| .xtext | 0x43D7000 | 0x58EA | 0x5A00 | RWX | 5.90 | bloco do protetor |
| .data | 0x43DD000 | 0x24E19D2 | 0x24E1A00 | RWX | 8.00 | 38 MB de alta entropia (cifrado) |
| .edata | 0x68BF000 | 0x5D256 | 0x5D400 | RW | 7.89 | exports do protetor (`optiprojects.js`) |

Conclusão objetiva: a `.text` original está vazia (512 bytes, entropia 0) e a
`.srdata` está zerada. O código que sobrou está em blocos cifrados/comprimidos
do protetor (`.xtls`, `.xcode`, `.xtext`, `.trace`, `.data`). O EntryPoint
aponta para um stub de 34 bytes em `.link`.

## O que isso significa para o recompilador

- Não existe código x86 do jogo em forma executável no arquivo. Não há o que
  recompilar estaticamente antes do unpack.
- Reconstruir o código a partir desses blocos exigiria reverter a proteção
  (WinLicense/Themida) — o que este projeto **não** faz (sem bypass de DRM).
- Os dois imports não resolvidos (`optiprojects.js!Opti`, `!Projects`) são do
  protetor, não do jogo; por isso ficam como os únicos pendentes.

## Arquivo legítimo que falta

Um executável **PES 2017 não protegido** (o `PES2017.exe` de uma build sem
empacotador, ou o resultado de um unpack legítimo feito pelo próprio dono da
licença). Enquanto ele não existir no workspace, o portão continua abrindo e a
transferência continua parando em `0x047D6000` com a mensagem real
`nenhuma funcao recompilada registrada`.

## O que foi feito independentemente desse arquivo

O caminho D3D9 ganhou o que o jogo vai precisar quando houver código:

- `CreateVertexShader`/`CreatePixelShader` criam objetos COM reais, copiam o
  bytecode para o heap guest e traduzem para GLSL ES 3.2
  (`runtime/win32/d3d9_shader.cpp`);
- `Set/GetVertexShaderConstantF` e `Set/GetPixelShaderConstantF` guardam as
  constantes no device;
- `CreateVertexDeclaration`/`Set/GetVertexDeclaration` passaram a ler
  `D3DVERTEXELEMENT9` de verdade — e os slots 86..89 da vtable estavam
  deslocados em relação ao `d3d9.h` (SetFVF caía em GetFVF), o que faria o jogo
  escrever no endereço errado; isso foi corrigido.
