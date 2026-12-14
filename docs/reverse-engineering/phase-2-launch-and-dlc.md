# Phase 2 — Launcher, installers and DLCs

## Conclusion

The launcher and the DLC installers are distribution and configuration
components, not the core of the port runtime. They matter for understanding the
startup flow and the content state, but they should not be ported literally.

The port should start its own runtime directly and consume the user's data
installation. The equivalent logic required is:

1. locate the installation and the data directories;
2. recognize the `Addins` and `Offers` manifests;
3. order and enable content according to `Priority`, `Enabled` and `State`;
4. resolve dependencies among the base game, Awakening and DLCs;
5. load resources from additional modules;
6. preserve saves and content identifiers.

It is not necessary to run `DAUServiceSetup_Steam.exe` or
`DAOU_UpdateAddinsXML_Steam.exe` on Linux for the port. These executables are
auxiliary Windows installers.

## Launcher

Analyzed file:

```text
/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition/DAOriginsLauncher.exe
```

| Field | Value |
|---|---|
| SHA-256 | `583f3e4c24ad7d79ea1ec10922a704793067bf9498b6b1095e20d90fa09c2698` |
| Format | PE32 x86 |
| Size | 1.246.440 bytes |
| Imports | 442 |
| Delay imports | 2 |
| Imphash | `9e98fa2da6184d0c0e0100d99a5ab263` |
| Referenced PDB | `Autorun.pdb`, age 8, unknown state |

The launcher imports `CreateProcessW`, `GetCommandLineW`, `SetCurrentDirectoryW`,
`GetModuleFileNameW`, `ShellExecuteW` and window APIs. This is consistent with
a component that prepares the working directory and starts another process.

It also imports `WININET.dll` and has strings such as:

- `CheckNewsUpdate`;
- download failure messages;
- XML parser;
- update/news settings.

The REA trace found a reference to `CreateProcessW` at `0x00489320`, but Ghidra
did not associate that address with a complete procedure. It is therefore
possible to confirm the process-creation capability, but not yet the exact
command line used to start `DAOrigins.exe`.

The searches for `DAOrigins.exe`, `DAUService`, `UpdateAddins` and `Steam` found
no strings defined by Ghidra. Those values may be in resources, external XML,
compressed data or constructed dynamically.

## Service/updater installer

File:

```text
/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition/redist/DAUServiceSetup_Steam.exe
```

Identity:

| Field | Value |
|---|---|
| SHA-256 | `098194b17fe3f1f220aedced0ea94c09abac0eca4cb171e6d4cb22a52ae39032` |
| Size | 145.992 bytes |
| Format | PE32 x86 |
| Imports | 155 |
| Imphash | `7fa974366048f9c551ef45714595665e` |
| Technology | Nullsoft NSIS 2.46 |
| Elevation | `requireAdministrator` |

Strings identify the program as:

```text
Dragon Age Updater Installer for Steam
Dragon Age: Origins
```

Relevant imports are registry, file, window, shell and COM APIs. The executable
is native, not .NET/CLI, and contains no managed metadata.

## AddIns XML updater

File:

```text
/mnt/Vinganca_Rainha_Ana/Games/Steam games/steamapps/common/Dragon Age Ultimate Edition/redist/DAOU_UpdateAddinsXML_Steam.exe
```

Identity:

| Field | Value |
|---|---|
| SHA-256 | `6f8ea7cd1f02af8a9c635290ae7169c8728364238a6d7782974279774772c124` |
| Size | 127.459 bytes |
| Format | PE32 x86 |
| Imports | 155 |
| Imphash | `7fa974366048f9c551ef45714595665e` |
| Technology | Nullsoft NSIS 2.46 |
| Elevation | `asInvoker` |

Strings identify the program as:

```text
Dragon Age Addins XML Updater
Dragon Age: Origins
```

It has the same import surface as the previous installer and is also a native
executable, not a .NET assembly.

## Observed Ultimate Edition content

The installation already contains DLC manifests and content, including modules
related to Awakening. Observed examples:

```text
Addins/dao_prc_ep_1/
Addins/dao_prc_drk_ep1/
Addins/dao_prc_gib_ep1/
Addins/dao_prc_lel_ep1/
Addins/dao_prc_str_ep1/
```

The `dao_prc_ep_1` manifest and the associated resources show that Awakening is
not just an external installer: it is an additional module with resources of
its own, including areas, scripts, audio, videos, textures and ERF/RIM files.

The manifests also carry metadata such as:

- `UID`;
- `ExtendedModuleUID`;
- `Priority`;
- `Enabled`;
- `State`;
- `RequiresAuthorization`;
- additional resource folders.

This is directly relevant to the port. The runtime must treat DLCs as a
loadable content layer and not as isolated files with no order or dependencies.

## What not to do

- Do not run the two installers on Linux in an attempt to "activate" the port.
- Do not reproduce the Windows service, the Windows registry or the NSIS installer.
- Do not assume that the presence of a folder means the DLC is enabled.
- Do not distribute the proprietary manifests or assets in the repository.
- Do not depend on the Windows launcher as part of the native runtime.

## Next technical step

The next focus should be the **content manager**, starting with files that
already exist in the installation:

1. inventory `Addins/*/manifest.xml` and `Offers/*/manifest.xml`;
2. extract only structural metadata — UID, dependencies, priority, state and
   paths — without copying proprietary content into Git;
3. identify in `DAOrigins.exe` the functions that read `DragonAge.ini`,
   `DragonAgeAddInsXML` and manifests;
4. correlate those functions with the `Resource Manager`, `FileIO` and
   `Streaming`;
5. define a cross-platform representation for the DLC catalog.

## REA evidence

- Launcher imports:
  `ev_c67e6c52df54f739c5456493c7a289cce8ec20701b6cdec8eef0b0bd16d5d147`
- Launcher `CreateProcessW` trace:
  `ev_ef4d5da6c855c8b54ec7c393b7ee73b65729914d4471f6b505e4636801c8b4e4`
- Service/updater imports:
  `ev_231ecfc1eeb8d970d26466140ffbd14cd0d6156ad72de087c5c7b2a0c8e5122f`
- AddIns XML updater imports:
  `ev_3d0d1deff4abfa3742e98ee0c6758b71649a3c2474298318984b28649db9d46d`
