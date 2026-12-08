# EntryPoint: import batch, loader audit and first real attempt

This document records the actual state of the EntryPoint gate after the import
and loader work. Numbers below come from running the auditor against the
supplied image, not from estimates.

## Imports

| metric | before | now |
| --- | --- | --- |
| total | 684 | 684 |
| resolved | 407 | **682** |
| unresolved | 277 | **2** |
| essential unresolved | 159 | **0** |

The two remaining imports belong to the packer, not to the game:

```
UNRESOLVED: optiprojects.js!Opti
UNRESOLVED: optiprojects.js!Projects
```

`optiprojects.js` is the WinLicense/Themida runtime DLL JScript host. Those
entry points exist only inside the protector, so they cannot be implemented
without unpacking the image. They are the only unresolved names, and they are
not on the essential list.

Everything else resolves to a real implementation, including:

- data imports (`__argc`, `__argv`, `_acmdln`, `_fmode`, `_commode`, `_HUGE`)
  backed by a guest-heap blob, not by thunks;
- imports by ordinal (`dsound.dll`, `ws2_32.dll`, `xinput1_3.dll`,
  `oleaut32.dll`), including `ws2_32!#151` `__WSAFDIsSet`, which reads the
  guest `fd_set` (`fd_count` + `fd_array`) directly;
- the wide CRT/vararg family (`printf`/`wprintf`/`sprintf_s`/`_vsnwprintf`/
  `sscanf`/`wsprintfA|W`), implemented by a hand-written guest vararg engine
  because `GuestThunk` cannot read variable arguments;
- `double` returns, now carried through `GuestCPU::st0` / `st0Set`.

## Loader audit

```
sizeOfImage      = 0x0691d000 (from the optional header, not inferred)
sections         = 14
image fits memory= true
relocations      = delta 0x00000000, 0 entries, ok=true
TLS              = index 0x02659d2c, 1 callback (0x047d40a0)
EntryPoint       = 0x047d6000 -> section .link (executable)
```

### The image is protected

The audit detects WinLicense/Themida marks programmatically:

- EntryPoint inside a 34-byte `.link` stub (`55 89 e5 8d ...`);
- sections `.xtls`, `.trace`, `.link`, `.xcode`, `.xtext`, `.srdata`;
- imports from `optiprojects.js`.

Therefore the EntryPoint of the *supplied* file is a protector stub. The game's
x86 code is not present in executable form until the image is unpacked. This is
reported as the blocker instead of being worked around.

## First real attempt

With the gate open (`canExecute = true`, `essential unresolved = 0`):

```
stack built at 0x06d5dfc8 (argc=1, argv=0x06d5dfd8, return address pushed)
TLS callback 0x047d40a0: no recompiled code registered (skipped, logged)
transfer NOT performed: nenhuma funcao recompilada registrada em
0x047d6000 (secao .link)
```

So the pipeline reaches the transfer with a valid stack, argument block and
TLS index, and stops at the first concrete failure: the target address has no
recompiled function. That is exactly what the protector implies, and the gate
stays closed for execution rather than pretending success.

## Real runtime bugs fixed along the way

1. `Win32_GuestToHost` contract. `Win32_ConfigureGuestMemory` takes the **host
   pointer of the first guest byte** and maps `host = base + (guest - lo)`.
   `BindWin32Memory` was passing `data() - base` (already adjusted), so every
   guest access was shifted by the ImageBase. The caller was fixed, not the
   contract; the COM/VB/draw host tests caught the regression immediately.
2. `DispatchWin32Thunk` discarded `EAX`/`EDX`/`ESP` written by the thunk, so
   every Win32 API return value was lost.
3. `FILE*` cannot be a 32-bit guest pointer: `crt_stubs` now keeps a handle
   table (`0xF0000000+`) and translates both ways.

## Host test suites

`tools/run_host_tests.sh` runs nine suites, all green:

| suite | result |
| --- | --- |
| bat | PASS |
| d3dx | PASS (0 failures) |
| win32 find | PASS |
| com bridge | 35 PASS / 0 FAIL |
| d3d9 guest | 86 PASS / 0 FAIL |
| d3d9 draw | 59 PASS / 0 FAIL |
| import essentials (new) | 30 PASS / 0 FAIL |
| dinput8 guest | 35 PASS / 0 FAIL |
| pe loader (build/audit) | basic checks PASS |

## What is still missing

The only blocker for real execution is the protected input image. With an
unpacked PE32 of the game, the same auditor would report the game's real
EntryPoint and the gate would attempt the transfer against recompiled code.
Nothing in the loader, import table or ABI layer is waiting on a decision.
