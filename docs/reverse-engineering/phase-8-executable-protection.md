# Phase 8 — Executable protection

## Result

The `DAOrigins.exe` from the Steam installation is a PE32 with the code section encrypted
at rest. This explains why earlier searches for strings and for GFF4 labels in the code
found no references: the code that would use them is not readable in the file.

```text
file              10,594,144 bytes
SHA-256           400c2c9e97bb1a534121553be66f202429ef6f7320c93c86f9b7a491864647bd
format            PE32 (i386), image base 0x00400000
entry point RVA   0x009ED2EE  ->  VA 0x00DED2EE
```

Section table (RVA, virtual size, raw size, characteristics):

```text
.text   RVA 0x001000  vsize 0x6D86AA  raw 0x6D9000  CODE | EXEC | READ
.rdata  RVA 0x6DA000  vsize 0x115120  raw 0x116000  READ
.data   RVA 0x7F0000  vsize 0x05DAE8  raw 0x02E000  READ | WRITE
.tls    RVA 0x84E000  vsize 0x00008E  raw 0x001000  READ | WRITE
.rsrc   RVA 0x84F000  vsize 0x11A4AC  raw 0x11B000  READ
.reloc  RVA 0x96A000  vsize 0x0820A2  raw 0x083000  READ
.bind   RVA 0x9ED000  vsize 0x05C000  raw 0x05C000  EXEC | READ
```

Entropy per 64 KB block (REA `inspect_byte_entropy`, 1 MB window starting at the
beginning of `.text`):

```text
.text   0x001000..0x6D9FFF   7.997 in all measured blocks
.bind   0x9ED000..0xA48FFF   7.996 over the whole file
.rdata  0x6DA000..0x7EFFFF   4.985 over the whole file
```

Normal x86 code sits near 6.0–6.5; 7.997 is indistinguishable from random data. The
7.18 MB of `.text` is the only large block with that entropy.

The entry point is in `.bind`, not `.text`. The first bytes of `.bind` are real code:

```text
0x00DED000  55 8B EC 5D C3                 push ebp; mov ebp, esp; pop ebp; ret
0x00DED005  55 8B EC 83 EC 30              push ebp; mov ebp, esp; sub esp, 0x30
0x00DED00B  8B 45 08 ... 0F B7 00           reads a word from the argument
0x00DED011  3D 4D 5A 00 00                 cmp eax, "MZ"
0x00DED01C  3D 50 45 00 00                 cmp eax, "PE"
```

That is, `.bind` starts with a PE header validator. At the entry point:

```text
0x00DED2EE  53 51 52 56 57 55             push ebx, ecx, edx, esi, edi, ebp
0x00DED2F4  8B EC                          mov ebp, esp
0x00DED2F6  81 EC 00 10 00 00              sub esp, 0x1000
0x00DED2FC  C7 45 80 EC EA DE 00           mov dword [ebp-0x80], 0x00DEEAEC
0x00DED303  B9 C2 00 00 00                 mov ecx, 0xC2
0x00DED308  F3 A5                          rep movsd        ; 0xC2 * 4 = 776 bytes
```

The stub copies 776 bytes from `0x00DEEAEC` to the stack, decrypts and executes. This is
the pattern of the Steam DRM wrapper (CEG/SteamStub).

The import table is intact and points to the game's DLLs, which rules out a classic
packer (which would reduce the imports to `LoadLibrary`/`GetProcAddress`):

```text
KERNEL32(152) USER32(51) GDI32(21) ADVAPI32(10) WINMM(1) NETAPI32(1)
VERSION(3) SHELL32(2) PSAPI(1) WS2_32(36) ole32(1) OLEAUT32(4)
d3d9(1) d3dx9_36(11) DINPUT8(1) fmod_event(32) fmodex(35)
PhysXLoader(3) NxCharacter(2) NxCooking(5) SpeedTreeRT(61) umbra(44) binkw32(15)
```

Ghidra recovers 538 procedures: 411 external imports, 120 addresses in `.text` and 7 in
`.bind`. For 7.18 MB of code, 120 procedures is orders of magnitude below what is
expected.

`.rdata` is readable: entropy 4.985 and 11,530 typed strings. Even so, strings such as
`packages\core\override\`, `AddIns\`, `ExtendedModuleUID` and the attribute pool at
`0x00AEC700` have no direct reference, and the GFF4 labels of the navigation grid
(`3086`, `3087`) do not appear as an immediate in `.text`:

```text
search for "0E 0C 00 00" (3086): 1 occurrence, in .rsrc, none in .text
search for "B0 F9 AD 00" (packages\core\override\): 0 occurrences
search for "4C FA AD 00" (AddIns\): 0 occurrences
```

## Interpretation

The executable uses the Steam DRM wrapper: `.text` is encrypted on disk and decrypted in
memory by the `.bind` stub during initialization. The file on disk, therefore, does not
contain the game logic in analyzable form.

This reorganizes what we already knew:

- the negative searches for `ARL`/`NAVI` and for xrefs of the attribute pool are not
  evidence that the code is absent; they are a consequence of the encryption;
- the discovery of the attribute pool and of the manifest strings remains valid,
  because it came from `.rdata`, which is in plaintext;
- all the format reverse engineering done so far (ERF/RIM, GFF4, `ARL`/`NAVI`, `.opf`,
  `.phy`, `.rml`) came from the data and does not depend on the executable.

## What this changes

The confirmations that depend on code — container search order, `AreaGridData` semantics,
activation of modules and Addins, `Priority`, `ExtendedModuleUID` — cannot be obtained
statically from this binary. They require one of two routes:

1. dump of the already-decrypted image from a running process, done by the user in a
   local session (Windows or Wine), followed by reanalysis in Ghidra;
2. runtime observation (log, hook, trace) of the actual behavior.

Neither is part of the port and neither distributes game bytes.

## Next target

- Keep the port based on format and empirical validation against the installation, which
  is what supports the current readers.
- If code analysis is resumed, start with the dump of the decrypted image and record only
  facts, without storing or distributing executable bytes.
- Do not repeat string/label searches in the `.text` of the file on disk: the negative
  result is already explained.
