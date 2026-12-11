# Fase 37 — Grid de navegação do ARL (walkability)

O `.arl` de um ambiente não guarda só as salas (`3016`) e o nome do ambiente
(`3127`): ele carrega um **grid de navegação** por área, dentro de
`3020` → `3110` (`ARPA_AREA_GRID`). Esse grid é a fonte autoritativa de "o
jogador consegue ficar aqui?".

## Estrutura medida (`lak401d`, templo das cinzas)

| label | conteúdo | valor medido |
| --- | --- | --- |
| `3086` / `3087` | colunas / linhas | **405 × 598** |
| `3088` | tamanho da célula | 0.5 (m) |
| `3089` | clearance | 2.1 (raio do agente) |
| `3090` | base | `(-85.83, -41.33, 41.25)` |
| `3091` | normal | `(0, 0, 1)` |
| `3092` | flag por célula | `10` = **178.220**, `1` = **43.567**, `9` = 20.403 |
| `3093` | altura por célula | valores inteiros |
| `3114` | room id por célula | `-1` = sem sala |
| `3117` | link por célula | `255` predominante |
| `3744` → `3745` | física estática | lista de 1.062.929 inteiros |

Total de células: `405 × 598 = 242.190`.

Relação entre as duas fontes de "caminhável" (medida, não suposta):

| critério | células |
| --- | --- |
| `flag == 1` | 43.567 |
| `room >= 0` | 67.001 (27,7%) |
| `flag == 1` **e** `room >= 0` | **43.567** (todo flag 1 tem sala) |
| `room >= 0` com outro flag | 23.434 (todas flag `10`) |

Ou seja, `flag == 1` é um **subconjunto** das células com sala: existem 23.434
células de sala marcadas com flag `10`, e o significado da diferença (água?
escada? área só de IA?) **não está provado**. A API usa `flag == 1 e room >= 0`
como hipótese de trabalho — os dois pontos amostrados abaixo têm flag 1.

## Amostras

| ponto | walkable | célula (col,row,flag,room) |
| --- | --- | --- |
| genitivi `(0.53, -11.00)` | **sim** | `172, 60, 1, 5` |
| centro da sala 8 `(0, 30)` | **sim** | `171, 142, 1, 0` |
| `(500, 500)` | não | fora do grid |

Conclusão prática: a posição do genitivi **está** no navmesh — aquele ponto é
alcançável pelo jogador. O que falta ali não é walkability, é a **malha de
chão**: o RML da sala correspondente não coloca piso naquela coluna (fase 36).

## O id do grid é **região**, não sala (resolvido)

O campo `3114` **não** é id de sala. Medido em `lak401d`: o grid usa apenas
`{0, 1, 5, 6, 11, 15}` enquanto o conjunto RML tem 30 salas
(`0, 8, 11994, 12065, 12236, …`), e **uma região cobre várias salas**. Join
espacial (célula → sala cujos bounds contêm o centro da célula), topo da tabela:

| região | sala | células |
| --- | --- | --- |
| 5 | 13885 | 34.032 |
| 5 | 8 | 9.447 |
| 11 | 8 | 4.471 |
| 5 | 12236 | 4.123 |
| 0 | 13885 | 2.390 |
| 15 | 13885 | 2.260 |
| 5 | 12468 | 2.010 |
| 5 | 11994 | 1.657 |

Células caminháveis fora de qualquer sala: **0 de 67.001**. Ou seja: o join
espacial funciona (1:1 por posição), o join por id não existe — e a região 5 é
basicamente o exterior/terreno (sala 13885 é a do `_lc` gigante).

Na API, `NavCell.region` é o nome correto (`NavCell.room` fica como alias) e
`NavGrid.cell_center(col,row)` devolve o centro da célula em mundo.

## API (oráculo)

`src/dao_port/nav_grid.py`:

- `parse_nav_grid(grid_struct) -> NavGrid` (dimensões, base, normal, flags,
  alturas, rooms, links), com validação de tamanho.
- `NavGrid.cell_at(x, y)` e `NavGrid.is_walkable(x, y)` — índice row-major a
  partir de `base_position` com `cell_size`.
- `NavGrid.walkable_count()`.
- Célula caminhável = `flag == 1` **e** `room >= 0`.

Testes: `tests/test_nav_grid.py` (9), incluindo grid de dimensões inválidas,
ponto fora do grid e flag sem room id.

Medido com o ARL real: `grid 405 x 598 cell 0.5 clearance 2.1`,
`walkable 67001 of 242190`.

## Port para C++ e paridade

`native/include/dao/world/nav_grid.hpp` + `native/src/world/nav_grid.cpp`:

- `NavGrid::parse(grid_struct)` e `NavGrid::parse_from_arl(bytes)` (lê
  `3020 -> 3110`, com limite de 5 milhões de elementos por lista),
- `index`, `cell_at`, `cell_center`, `is_walkable`, `walkable_count`,
- `digest()` FNV-1a 64 sobre `columns`, `rows`, `flags.size()`, `flags[]` e
  `regions[]` — mesmo cálculo do oráculo Python (`NavGrid.digest`).

Ferramentas: `dao-nav-dump <root> <arl>` (colunas, linhas, célula, clearance,
base, normal, flags, walkable, digest) e `native/tools/compare_nav.py`, que roda
os dois lados e compara campo a campo.

Resultado em `packages/core/env/lak401d.arl`: **ok**, `405 x 598`,
`walkable 67001`, digest `4c9fa44690b1b929` nos dois lados.

Sweep nas **158** `.arl` soltas de `packages/core/env`:

- **157** com grid, todas com digest idêntico entre C++ e oráculo;
- **1** sem navegação (`den510c.arl`): o ARL não tem `3020` — os dois leitores
  concordam (o C++ lança "ARL has no navigation wrapper (3020)" e o Python
  retorna ausência); o comparador passou a marcar isso como *skipped*, não como
  erro.

Erro encontrado no caminho: a base do FNV-1a 64 no C++ estava com um dígito a
menos (`1469598103934665603` em vez de `14695981039346656037`), o que fazia os
digests divergirem com os mesmos dados — corrigido.

## Uso: validar a colocação dos atores

`dao-area-view` agora resolve o `.arl` do ambiente (via `Layout` do `.are`,
procurando `packages/core/env/<env>.arl` e `Addins/*/core/env/<env>.arl`) e
imprime a checagem de walkability de todos os creatures da área:

```
area urn200ar_ruined_temple.are: creatures 79, tried 40, ...
nav 405x598 walkable 79/79 cells 67001
```

**79 de 79** creatures do templo caem em células caminháveis do nav grid. Isso
fecha a validação de colocação com dado do jogo, não com inspeção visual: as
posições do `.are` são consistentes com o navmesh.

## Movimento sobre o grid (`dao-walk`)

Primeiro passo do personagem controlável, sem janela: `native/tools/dao-walk.cpp`
anda um ponto pelo grid, aceitando só células caminháveis, com slide em um eixo
quando a diagonal está bloqueada.

```
dao-walk "<root>" --arl packages/core/env/lak401d.arl --from 0.53 -11.0 \
  --yaw 0 --steps 200 --speed 1.6
```

Medições a partir da posição do genitivi:

| direção | aceitos | recusados | distância | velocidade |
| --- | --- | --- | --- | --- |
| yaw 0 (norte) | 200 | 0 | 32,00 m | 1,60 m/s |
| yaw ±π (sul) | 183 | 17 | 29,28 m | 1,46 m/s |
| yaw −π/2 (oeste) | 17 | 183 | 2,72 m | 0,14 m/s |

Ou seja: a oeste há parede a ~2,7 m, norte/sul são corredor livre — coerente com
a praça do templo.

**Armadilha registrada**: o teste de "deslizar" não pode usar a célula atual como
sucesso. `cos(π/2)` deixa ~4e-6 de deslocamento, então o passo "andava" 4e-6 m e
contava como aceito (200 aceitos, 0 recusados, 2,7 m andados). O limiar agora é
0,1% de um passo (`1e-3 * speed * dt`).

O campo `3093` (altura por célula) aparece na saída (ex.: `height -58 … -6` ao
longo de 9,6 m), mas a **semântica não está provada** — por isso o movimento
ainda não usa altura; ele decide só por walkability.

## Pendências

- Ligar `room id` da navegação ao `room_id` do RML.
- Usar o grid para (a) validar posições de atores, (b) escolher posição de
  câmera sem sair da área caminhável, (c) alimentar o movimento/colisão.
- Portar para C++ (`dao::world::NavGrid`) e comparar por digest com o Python.
