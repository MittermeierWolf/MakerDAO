# Fase 23 — Diálogos (`.dlg`)

Status: leitor **oracle em Python** validado sobre a instalação; porte nativo
pendente (próximo passo). Não decodifica curvas de encenação nem as condições de
script (`IMAP`).

## Contêiner e cabeçalho

`.dlg` é um **GFF V4.0** com `file_type` = `DLG`. Lido sem escrita pela mesma
camada `gff4` dos demais formatos (`read_gff4_bytes`). 1.835 arquivos na
instalação.

## Estrutura (labels observadas em `alistair_main.dlg` e `aoa100_alarmed_man.dlg`)

Topo:

| label | tipo | significado |
|-------|------|-------------|
| `0x2ee4` | `str` | nome da conversa (ex.: `alistair_main`) |
| `0x2ee0` | `list` | índices das linhas iniciais (raízes do grafo) |
| `0x2ee2` | `list` | linhas (um `struct` por nó) |
| `0x2ee3` | `struct` | template compartilhado de referência de falante |

Cada nó de `0x2ee2`:

| label | tipo | significado |
|-------|------|-------------|
| `0x2faa` | `str` | falante (`OWNER`, `PLAYER`, nome de objeto) |
| `0x2fab` | `str` | ouvinte |
| `0x2fa9` | talk string | `{strref, text}` — `text` normalmente vazio (vem da talk table) |
| `0x3070` | `list` | índices das linhas de destino (arestas) |
| `0x2fad` `0x2fae` `0x2fb7` `0x2fb8` `0x2fb9` | `int` | flags (semântica não confirmada) |
| `0x2fb3` | `struct` | encenação opcional (ver abaixo) |
| `0x2fb5` | `int` | `0xFFFFFFFF` (sem destino / sentinela) |
| `0x2fb6` | `int` | flag |
| `0x2fba` | `str` | comentário |

Encenação (`0x2fb3.0x0`), quando presente:

| label | tipo | significado |
|-------|------|-------------|
| `0x138f` | `str` | `*.dlb` (banco de fala/áudio) |
| `0x1399` | `str` | `*.stg` (palco) |
| `0x1393` | `list` | `CURV` — curvas de câmera (não decodificadas) |
| `0x1450` | `list` | `ACTR` — atores em cena |
| `0x1388` | `float` | tempo/atraso |

`0x30d4` (`IMAP`) é um mapa de script por linha: condições/ações (não
interpretado).

## Leitor (`src/dao_port/dialog.py`)

Expõe `DialogFile{name, roots, lines}` e `DialogLine{speaker, listener, strref,
text, links, flags(5), has_stage, sound, stage, actor_count, imap_count}`. A
serialização canônica (`canonical`) é o contrato byte-a-byte com o porte nativo;
o corpo livre do texto fica **fora** do digest (só o `strref` entra) para não
depender de codificação.

## Varredura (`native/tools/scan_dialog.py`)

    files 1754  errors 0  skipped_v22 81  lines 124925
    staged_files 707  staged_lines 35253  imap_lines 36850
    name_mismatch 0  root_out_of_range 0  link_out_of_range 0

83 V2.2 (payloads de DLC cifrados) são pulados por regra; nenhum `.dlg` legível
falhou e todos os `roots`/`links` indexam linhas reais.

## Leitor nativo (`dao-dialog`)

`native/include/dao/world/dialog.hpp` + `native/src/world/dialog.cpp` espelham o
oráculo com o mesmo `canonical`/`digest` FNV-1a64:

- `canonical_dialog`/`digest_dialog` produzem a mesma string (`\x1f` entre
  partes, `|` entre campos); o texto livre fica fora do digest.
- A lista de linhas (`0x2ee2`) vem como **lista genérica** (`0xffff`, flags
  `list|ref`): o leitor C++ a expõe como struct indexada por elemento, e
  `parse_dlg` percorre as duas formas (lista plana ou struct-shim), como o
  `_elements` do oráculo.
- Ferramenta: `native/build/dao-dialog "<root>" --dlg alistair_main.dlg
  --verbose` e `--scan`; `compare_dialog.py` faz a varredura.
- Teste nativo: `native/tests/dialog_tests.cpp` (token canônico, texto livre
  excluído, vetores FNV de referência).

Validação: `compare_dialog.py` → **1.754 checks / 0 divergências**, 81 V2.2
pulados, 0 erros de Python. Exemplo: `alistair_main.dlg` → 3.327 linhas,
`digest=bd52c223f03c15c4` (Python = nativo).

## Achado colateral: entradas `zlib` não eram infladas

42 `.dlg` de containers **V2.1** (`0x78 0xda`) chegavam comprimidos ao leitor: o
`ResourceManager.read_resolution` do oracle usava `read_entry` (cru) em vez de
`read_entry_payload` (infla quando há cabeçalho zlib e tamanho não empacotado
maior). As ferramentas nativas já usavam `read_entry_payload`, então o Python era
o lado errado. Corrigido: `read_resolution` agora infla, igualando o nativo.
Revalidado: `pytest` 220, comparadores de modelo/dds/material/skinning/animação
0 falhas e o render de referência `plc_dwarfcrown` continua idêntico.

## Em aberto

- Porte do leitor para o nativo (`native/src/dialog`) com digest idêntico.
- Semântica de cada flag (`0x2fad`…`0x2fb9`, `0x2fb6`) e de `0x2f44`/`0x2f48`.
- Codificação das condições `IMAP` e decodificação de `CURV` (mesmo problema de
  quaternion parado na fase 22).
- Resolver `text` pela talk table a partir do `strref`.
