# Fase 25 — Blend trees de cutscene (`.cub`, GFF4 `ANBT V1.0`)

Status: leitor completo (Python + nativo, digest idêntico). A decodificação das
curvas de câmera (`CURV`) do `.cut` continua em aberto.

## Contêiner

`.cub` é um **GFF V4.0** com `file_type` `ANBT` e `type_version` `V1.0`. É a
árvore de mistura que o `.cut` referencia (`0x138f`) para encadear vários clipes
`.ani` numa cutscene.

| label | tipo | significado |
|-------|------|-------------|
| `0xfb6` | `str` | nome da árvore (= radical do arquivo) |
| `0xfb5` | `list` | nós da árvore (lista plana) |

## Nó (`0xfb5` elemento)

| label | tipo | significado |
|-------|------|-------------|
| `0xfb8` | `str` | nome do nó (ex.: `transition_9_8`) |
| `0xfb9` | `str` | arquivo de clipe (`*.ani`); vazio no nó raiz |
| `0xfba` | `float` | peso (0,0 ou 1,0 observados) |
| `0xfbb` | `int` | link (índice de nó, `-1` = nenhum) |
| `0xfbc` | `int` | link |
| `0xfbd` | `int` | link |
| `0xfbe` | `int` | link |

Os quatro inteiros são índices dentro da própria lista de nós; nos arquivos
observados `0xfbe` costuma apontar para o nó seguinte e `-1` marca ausência.

## Leitor

`src/dao_port/cub.py` (`CubTree`/`CubNode`) e
`native/include/dao/world/cub.hpp` + `native/src/world/cub.cpp`, com
`canonical_bytes` little-endian e digest FNV-1a64 idênticos. Ferramentas:
`dao-cub` (`--cub <name>`/`--scan`) e `compare_cub.py`.

## Validação

- 150 arquivos: **103.338 nós**; `0xfb6` bate com o radical do arquivo (0
  divergências); `0xfb9` sempre vazio (nó raiz, 150 = 1 por arquivo) ou `*.ani`
  (10.188, nenhuma outra extensão); todos os links em `[-1, nº_nós)` (0 fora).
- `compare_cub.py` (Python ↔ `dao-cub`): digests idênticos, 0 divergências.
- Testes: `tests/test_cub.py`.

## Em aberto

- Semântica exata dos quatro links (filhos × irmãos × tempo) e da ordem de
  reprodução.
- Decodificar `CURV` do `.cut` (splines: `VERT` `5370`/`5371` são pontos de
  controle; `TRAN` `5380`/`5381`/`5382` são tangentes) para posicionar a câmera.
- Montar a cena: `.cut` → `.cub` → `.ani` + atores → reprodução.
```
