# Ponte COM guest 32-bit → host 64-bit, Direct3D 9 e DirectInput 8

Branch: `batman-compat-experiment` (base `publish-opcodes` @ `5e648f3`).

## Auditoria do host Batman (antes de implementar)

| Batman | PES17 | Decisão |
|---|---|---|
| `host/com.h`, `host/com.c` (`void_com_*`) | novo `runtime/win32/win32_com.*` | protocolo reutilizado, estruturas não |
| `MEM32/GPTR` sobre janela fixa `0x2000000000` | `MachineState::GuestMemory` (vetor plano) + `Win32_GuestToHost` | memória guest vem do `MachineState`; janela fixa descartada |
| `void_thunk`/`WINAPI_EXPORT` (loader Batman) | `Win32_RegisterExport`/`Win32_ResolveThunk` (loader PES17) | thunks reais no loader existente |
| `void_call_guest` (chamada guest a partir do host) | novo `Win32_CallGuest` + `BindWin32Memory` | implementado sobre `DispatchCall(MachineState&)` |
| `g_eax/g_esp` globais (registradores Batman) | `GuestCPU` (view de 3 registradores do `MachineState`) | despacho sem copiar estado |
| `Direct3DCreate9` do Batman (GLES/DXVK, 1000+ linhas) | novo `runtime/win32/d3d9_guest.*` | interface de backend; sem copiar GLES/DXVK |

O header guest tem 16 bytes (vtable VA, índice host, ponteiro host de 8 bytes) —
igual ao Batman — mas alocado **dentro da memória do MachineState**, porque o
código recompilado só enxerga essa memória (o arena do `VirtualAlloc` em
`0x10000000` fica fora do range guest).

## O que é real

- `Win32Com_Wrap/Host/AddRef/Release`: tabela de objetos, validação de `this`
  (nulo, desalinhado, fora do range, objeto liberado), contagem atômica,
  Release duplo rejeitado, header zerado e bloco devolvido ao heap guest.
- Vtables guest com um thunk por slot (`__guestcom__!Classe#slot`), despacho
  stdcall pela `GuestCPU` (argumentos lidos da pilha, callee-pops).
- Slot sem implementação: thunk que registra `classe::metodo`, devolve
  `E_NOTIMPL` e limpa a pilha com o número de argumentos correto.
- Heap guest (bump + free-list) configurado por `BindWin32Memory`
  (7 MiB no topo da memória, com guarda de 1 MiB) e sobrescrevível.
- `Win32_CallGuest`: chamada de função guest a partir do host (callbacks de
  enumeração), com pilha montada e `ESP` restaurado.
- `GuestCPU` do despacho Win32: o bug de inicialização por agregado
  (`{eax, edx, esp}` caía em `eax, ecx, edx`, deixando `esp = 0`) foi corrigido.

### Direct3D 9 (`runtime/win32/d3d9_guest.*`)

- `Direct3DCreate9`/`Direct3DCreate9Ex` → `IDirect3D9` real (17 métodos).
- Consultas reais: `GetAdapterCount`, `GetAdapterIdentifier`,
  `GetAdapterModeCount`, `EnumAdapterModes`, `GetAdapterDisplayMode`,
  `CheckDeviceType`, `CheckDeviceFormat`, `CheckDeviceMultiSampleType`,
  `CheckDepthStencilMatch`, `CheckDeviceFormatConversion`, `GetAdapterMonitor`.
- `GetDeviceCaps` devolve **o blob de 304 bytes do backend registrado**; sem
  backend devolve `D3DERR_NOTAVAILABLE` (não inventa caps).
- `CreateDevice` só cria dispositivo se houver backend: valida
  `D3DPRESENT_PARAMETERS`, chama `backend->createDevice`, cria
  `IDirect3DDevice9` (vtable de 119 slots), swapchain (10) e backbuffer (13).
- `IDirect3DDevice9`: 45 métodos reais — ciclo de vida, `TestCooperativeLevel`,
  `GetDirect3D`, `GetDeviceCaps`, `GetDisplayMode`, `GetCreationParameters`,
  `GetSwapChain`, `GetNumberOfSwapChains`, `Reset`, `Present`, `GetBackBuffer`,
  `GetRasterStatus`, `BeginScene`/`EndScene` (recusa aninhamento),
  `Clear`, transforms (`Set/Get/MultiplyTransform`), viewport, render state,
  sampler/texture stage state, texturas, scissor, FVF, streams, índices,
  shaders, vertex declaration, render target/depth stencil (stub honesto:
  `D3DERR_NOTFOUND` quando não há), software vertex processing, NPatch.
- Cadeia de apresentação: backbuffer é um bloco real na memória guest;
  `LockRect` devolve `pitch = largura*4` e ponteiro guest válido; `Present`
  (device ou swapchain) chama `backend->present` e incrementa o contador real
  `Win32D3D9_FrameCount()`.
- Sem backend registrado, `CreateDevice` devolve `D3DERR_NOTAVAILABLE` e loga
  o motivo: nenhum frame falso é produzido.

Ainda **shim/trap** (E_NOTIMPL, nunca sucesso): criação de texturas, volumes,
vertex/index buffers, render targets, shaders, state blocks, queries,
`ValidateDevice`, `ProcessVertices`, desenho (`DrawPrimitive*`) e
`GetNPatchMode` (retorno FLOAT em `st0`, não suportado pela ponte).

### DirectInput 8 (`runtime/win32/dinput8_guest.*`)

- `DirectInput8Create` com `IID_IDirectInput8A/W` (11 métodos), `E_NOINTERFACE`
  para outros IIDs, versão 0x0800 e agregação recusada.
- `EnumDevices` percorre o registro real publicado pela plataforma
  (`Win32Input_RegisterDevice`) e chama o callback guest via `Win32_CallGuest`,
  preenchendo `DIDEVICEINSTANCEA/W` (1100/580 bytes) com GUIDs e nomes.
- `GetDeviceStatus` e `FindDevice` comparam GUIDs do registro; teclado e mouse
  do sistema são registrados na inicialização.
- `IDirectInputDevice8` **não** foi criado: sem um backend Android de leitura,
  `CreateDevice` devolve `DIERR_UNSUPPORTED` e loga o motivo — próximo bloqueio
  de entrada.

## Backend gráfico (investigação)

Nada aqui presume Turnip/Adreno. O contrato é `Win32D3D9Backend`
(`createDevice/destroyDevice/reset/beginScene/endScene/clear/present` + blob de
caps + modo de display). No Android ARM64 a escolha realista é:

- **OpenGL ES 3.2** via EGL/`android_native_window` — obrigatório em qualquer
  dispositivo com Vulkan 1.x e disponível no Exynos Xclipse (RDNA) e Adreno;
- **Vulkan** (com tradução D3D9→Vulkan tipo DXVK) só onde o driver expõe
  Vulkan 1.1+ estável; no Xclipse o driver Vulkan existe, mas não foi validado
  neste projeto e nenhum caminho de shader/spirv foi implementado ainda.

O próximo passo de GPU é registrar um backend GLES que preencha o blob de caps
e possua `createDevice`, mantendo a ponte COM como está. Nenhum driver foi
testado em hardware até agora.

## Testes

`tools/run_host_tests.sh` (x86-64) compila e executa:

| Suíte | Cobertura |
|---|---|
| `pes17_com_bridge_test` (35) | vtable, despacho, stdcall, AddRef/Release, `this` inválido, objeto liberado, trap slot, heap |
| `pes17_d3d9_guest_test` (84) | `Direct3DCreate9`, adaptador/formato/caps, `CreateDevice`, swapchain, backbuffer `LockRect`, `Clear`/`Present` com backend de teste, `Reset`, ciclo de vida |
| `pes17_dinput8_guest_test` (35) | `DirectInput8Create`, IIDs, `EnumDevices` com callback guest, `GetDeviceStatus`, `FindDevice`, recusa honesta de `CreateDevice` |
| `pes17_d3dx_test`, `pes17_bat_test`, `pes17_win32_find_test` | regressão |
| `pes17_pe_loader_test` | PE real (quando `PES17_TEST_PE` ou `.tmp/exe/pes2013.exe` existe) |

No GitHub Actions, o job `host-tests` roda esse script e o job `build-apk`
depende dele: o APK só é gerado se os testes passarem.

## Estado da inicialização

Imports do PE real: 684 total, 407 resolvidos, 277 pendentes. Essenciais não
resolvidos: 159; primeiro bloqueio `advapi32.dll!ConvertSidToStringSidW`.
`entryPoint canExecute = false` — o portão continua ativo.

## Próximos bloqueios, em ordem

1. Backend GLES 3.2 real (caps + `createDevice` + `present` via EGL/Surface) e
   então recursos/desenho (`CreateTexture`, `CreateVertexBuffer`, shaders).
2. `IDirectInputDevice8` sobre o sistema de entrada Android (JNI), registrando
   dispositivos em `Win32Input_RegisterDevice` e implementando
   `Acquire/GetDeviceState/Poll`.
3. Reduzir os 159 imports essenciais (advapi32, msvcr100, d3d9, dinput8) para
   liberar o EntryPoint.
