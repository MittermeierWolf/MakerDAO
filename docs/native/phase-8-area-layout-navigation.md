# Núcleo nativo — Fase 8: layout de área e navegação

## Escopo

Esta fase porta para o núcleo nativo a leitura dos arquivos `ARL V4.0` de
`packages/core/env/<env>.arl`: metadados da área, lista de salas e o grid de
navegação (`NAVI`) com as matrizes por célula. Tudo é lido em memória; nada é
extraído ou escrito na instalação.

## Layout de área

- `native/include/dao/world/area_layout.hpp` +
  `native/src/world/area_layout.cpp`.
- `AreaLayout` guarda `area_id`, `area_name`, `layout_name`,
  `start_point_name`, `skydome_model`, `global_wind`, `center`, minimapa,
  `cutoff_height`, `cutoff_enabled`, `light_subset_entries`, salas, navegação e
  chunk.
- `RoomInfo` lê `ROOM_ID` (3031), `ROOM_FILE` (3033), `ROOM_LOWER_LEFT` (3140)
  e `ROOM_UPPER_RIGHT` (3141).
- `NavigationInfo` lê apenas a descrição escalar do grid: colunas, linhas,
  tamanho da célula, clearance, posição base, normal, setor abstrato,
  `link_room_id` e presença de física estática.
- `ChunkInfo` só existe quando `AREA_CHUNK_IS_CHUNK` (3122) está presente.
- Strings perdem apenas os `\0` finais; vetores exigem pelo menos três
  componentes; inteiros aceitam campos inteiros ou floats, como no oráculo.
- `parse_area_layout` usa `parse_gff4_selected` com
  `include = AREA_METADATA_LABELS` e `skip = NAVI_BULK_LABELS`. O `include`
  limita só o struct de topo; structs aninhados mantêm todos os campos. O
  `skip` vale em qualquer profundidade.
- Um payload cujo `file_type` não seja `ARL ` é rejeitado com
  `AreaLayoutError`.

## Navegação

- `native/include/dao/world/navigation.hpp` +
  `native/src/world/navigation.cpp`.
- `parse_navigation` lê o `ARL`, localiza `AREA_PATHFIND_EXPORT` (3020),
  entra em `ARPA_AREA_GRID` (3110) e lê o `NAVI`.
- `TypedArray` guarda o bloco homogêneo cru: tipo GFF, tamanho do elemento,
  contagem e bytes little-endian. Os tipos aceitos são os mesmos do oráculo
  Python (`0`–`9`: `u8`, `i8`, `u16`, `i16`, `u32`, `i32`, `u64`, `i64`,
  `f32`, `f64`).
- `locate_list` localiza `NAVI_GRID_DATA` (3092), `NAVI_GRID_HEIGHT` (3093),
  `NAVI_ROOM_ID` (3114), `NAVI_LINK` (3117) e `NAVI_LINK_ID` (3118) sem
  decodificar as listas como árvore GFF4.
- Contagens vêm do bloco cru; arrays ausentes ficam `std::nullopt` e contam
  zero. `range_text` devolve `min max` com inteiros ou seis casas decimais,
  usado pela ferramenta de varredura.
- O limite padrão é 4.000.000 de células e o maior grid observado tem
  1.074.744 células.
- `HEIGHT_SCALE = 16.0`: `height / 16` corresponde ao Z de mundo da colisão
  estática `.opf` em 116 ambientes.

## Ferramenta

```bash
native/build/dao-area-layout-scan "<root>" > /tmp/arl_native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_area_layout_scan.py "<root>" \
    > /tmp/arl_python.tsv
diff /tmp/arl_native.tsv /tmp/arl_python.tsv
```

Cada linha traz os metadados da área, a contagem de salas, a descrição da
navegação, o chunk, contagens e faixas de cada matriz e um digest FNV-1a 64 de
toda a árvore lida. Valores ausentes aparecem como `-`; números usam seis
casas decimais; `NaN` é impresso como `nan`.

## Validação contra a instalação

```text
arquivos          216
lidos             216
salas           5.465
células    35.830.775
erros             0
tempo          1,3 s
```

As 216 linhas — incluindo todas as matrizes de navegação, faixas, contagens e
digests — são **idênticas** ao oráculo Python. O oráculo leva cerca de 18 s.

Observações confirmadas nos arquivos reais:

- `data` é `u8`, `height` é `i16`, `room_id` é `i8` e `link` é `u8`.
- `link_id` não aparece nas áreas amostradas.
- `den510c` não tem export de pathfinding; a navegação fica ausente e a linha
  marca `navigation_present = 0`.
- `arena2` tem `link_room_id` NaN; o formato normalizado evita a diferença
  `-nan`/`nan` entre C++ e Python.

## Testes nativos

`native/tests/area_layout_tests.cpp` monta um `ARL` sintético com:

- metadados escalares, vetor, string com `\0`, chunk, corte e subconjunto de
  luz;
- uma sala com id, arquivo e bounds;
- `ARPA`/`NAVI` com física estática e quatro listas (`u8`, `i16`, `i8`, `u8`);
- leitura só de metadados (`load_grid = false`);
- rejeição de um payload que não seja `ARL `;
- leitura e faixa de um `TypedArray` de floats.

Suíte completa: **160 testes Python + suíte nativa** (8 executáveis: container,
GFF3, GFF4, valores GFF4, física, room layout, conteúdo/índice e layout de
área/navegação).

## Próximo

1. Portar `model_collision.py` e `area_collision.py` sobre pose, `.phy`,
   `.opf`, `.rml` e o índice nativo; unir o `.opf` estático às malhas `.phy`
   dos modelos com `MODEL_GROUP = -2`.
2. Portar `area_scene.py` e `resource_manager.py` e comparar uma amostra de
   áreas (`arena`, `lak100d`, `brc000d`).
3. Resolver templates de objetos de área (`.utc`/`.utp`/`.utt`/`.utm`) e o talk
   table das locstrings.
