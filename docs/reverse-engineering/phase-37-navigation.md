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

## O que ainda não fecha: os room ids não são os do RML

O grid diz "room 5" para o genitivi, mas o conjunto de salas do RML é
`0, 8, 11994, 12065, 12236, …` e **não existe** `lak401d_5.rml`. Ou seja, há
dois espaços de ids (navegação × sala de geometria) que ainda precisam ser
ligados. Candidatos: a lista `3016` traz `room_id` + `file`, e o grid pode usar
um índice local por "ilha" de navegação, não o id da sala.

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

## Pendências

- Ligar `room id` da navegação ao `room_id` do RML.
- Usar o grid para (a) validar posições de atores, (b) escolher posição de
  câmera sem sair da área caminhável, (c) alimentar o movimento/colisão.
- Portar para C++ (`dao::world::NavGrid`) e comparar por digest com o Python.
