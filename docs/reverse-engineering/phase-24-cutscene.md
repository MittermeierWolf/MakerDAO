# Fase 24 — Cutscenes (`.cut`, GFF4 `CUT V1.0`)

Status: leitor estrutural (Python + C++, digest idêntico). Não decodifica os
valores das curvas (`CURV`), os keyframes internos nem os eventos de script.

## Contêiner e topo

`.cut` é um **GFF V4.0** (`file_type` `CUT `, `type_version` `V1.0`). O struct de
topo é a mesma estrutura de *stage* que o `.dlg` embute por linha de diálogo:
referência a um `.cub`, duração, e a lista de atores. 3.698 arquivos na
instalação.

| label | tipo | significado |
|-------|------|-------------|
| `0x1389` | `str` | tag do stage (ex.: `gen00cs_cutscene_end`) |
| `0x138f` | `str` | referência `.cub` (blend tree) — sempre presente |
| `0x1388` | `float` | duração, em segundos |
| `0x1398` | `int` | flag de stage (30/100); semântica não confirmada, exposta crua |
| `0x1393` | `list` | curvas de câmera (`CURV`) — contadas, não decodificadas |
| `0x1450` | `list` | atores |

Cada elemento de `0x1393` tem `0x14e6` (float, tempo) e `0x14e7`/`0x14e8`
(listas) — payload de curva, fora deste recorte.

## Ator (`0x1450`)

| label | tipo | significado |
|-------|------|-------------|
| `0x2` | `str` | tag do ator (ex.: `MASTER`, `fxa_...`) |
| `0x1451` | `int` | índice |
| `0x1452` | `str` | resname de template (`tools_null`, `plc_small_dagger_0`, ...) |
| `0x1456` | `struct` | trilhas (campos `0x0`…`0x3`) |

## Trilha (`0x1456.0xN`)

| label | tipo | significado |
|-------|------|-------------|
| `0x14b4` | `int` | id de tipo da trilha (4, 11, 13, 17, 18, 19, 20, 23, 24, 25, ...) |
| `0x14b5` | `float` | início (s) |
| `0x14b6` | `float` | fim (s) |
| `0x14b7` | `list` | keyframes (`0x14e6` tempo, `0x14e7`/`0x14e8` listas) |
| `0x1591` | `str` | nome opcional da trilha (ex.: `da_colorfade`) |
| `0x1592` | `list` | parâmetros nomeados (`0x1593` nome, `0x1594` float, ...) |

## Leitor

`src/dao_port/cutscene.py` (`CutScene`/`CutActor`/`CutTrack`) e
`native/include/dao/world/cutscene.hpp` + `native/src/world/cutscene.cpp`, com o
mesmo `canonical_bytes` (little-endian binário) e digest FNV-1a64. Expõe tag,
`cub`, duração, flag, contagem de curvas e, por ator, tag/template/índice e as
trilhas (tipo, início, fim, nº de keyframes, nome).

## Validação

- 120 arquivos: **9.437/9.437** trilhas com `início <= fim`; `0x138f` sempre
  `.cub`; templates `tools_null` (1.348) e resnames reais; durações `0x1388`
  típicas 2–3,7 s; tipos de trilha num conjunto estável.
- Varredura `scan_cutscene.py` (200 arquivos): 2.435 atores, 15.444 trilhas, 0
  erros, 0 violações de invariante.
- `compare_cutscene.py` (Python ↔ `dao-cut`): digests idênticos (0 divergências).

## Em aberto

- Decodificar o payload das curvas (`CURV`, `0x1393`) e dos keyframes
  (`0x14e6`/`0x14e7`/`0x14e8`).
- Semântica dos ids de trilha e da flag `0x1398`.
- Eventos de script e associação ator ↔ objeto de área.
- `.cub` (blend trees, GFF `ANBT`) para montar a cena completa a partir de várias
  `.ani`.
```
