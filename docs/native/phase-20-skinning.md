# Núcleo nativo — Fase 20: esqueleto e skinning (`.mmh`)

## Escopo

Esta fase lê a hierarquia de nós do `.mmh` (o esqueleto) e os pesos/índices de
osso por vértice da malha, preparando a deformação por skinning. Ainda não
anima nem deforma a malha; os leitores apenas extraem e validam os dados, em
lockstep Python/C++.

## Correção: ligação sub-malha por `6006`

O leitor anterior ligava chunk de `.msh` ao `mshh` pelo campo `6000`, mas `6000`
é o nome do *grupo* de malha (ex.: `Mesh1`), não o nome do chunk. O campo que
coincide com o nome do chunk é `6006` (ex.: `C_CHICKEN_Mesh1`). Para modelos
estáticos de um sub-mesh os dois eram iguais, então o erro passou despercebido;
em modelos com vários sub-meshes (ex.: `c_dog_0` com `C_DOG_Mesh1`/`C_DOG_Mesh2`
e materiais `C_DOGa`/`cn_eye_doga`) o material e a palette de ossos eram
ligados ao chunk errado.

`ModelSubmesh` agora carrega `name` (`6006`), `group` (`6000`), `material`
(`6001`), `suffix` (`6004`) e `bone_palette` (`6255`); a ligação usa `6006`.

## Esqueleto

`read_skeleton`/`parse_skeleton` extrai a árvore de nós em ordem depth-first:

- `node` (template 33): nome `6000`, índice de osso `6254` (`-1` = sem osso);
- translação `trsl` `6047` (vector4f xyz) e rotação `rota` `6048`
  (quaternion xyzw), como filhos genéricos do nó;
- `parent_index` é o índice do nó pai na travessia (raiz = `-1`).

O topo do `.mmh` (campo `6256`) dá a contagem de ossos. Modelos como
`c_chicken` têm 17 ossos mas só 15 nós com `bone_index >= 0`: os ossos `4` e
`8` (dedos) existem na contagem e na palette mas não têm nó próprio — a
deformação terá de tratá-los como ossos com transformada implícita (identidade
relativa ao pai). Isso é registrado como observação, não resolvido aqui.

## Skinning

A declaração de vértice de malhas skinadas tem dois elementos a mais:

- `blend_weight` (usage `1`, `float16_4`, offset 36) — até 4 pesos;
- `blend_indices` (usage `2`, `short4`, offset 44) — até 4 índices.

`read_skin_data` decodifica esses elementos por vértice. Os índices são
*brutos*: indexam a `bone_palette` (`6255`) do sub-mesh, que mapeia para os
índices de osso do esqueleto (`palette_for(chunk_name)`). Exemplo de `c_chicken`:
palette `[9, 11, 10, 14, 15, 12, 13, 16, 0, 2, 1, 5, 3, 4, 8, 6, 7]`, então um
vértice com blend index `0` usa o osso `9` (Spine01).

## Validação

- Suíte: 208 testes Python + 20 executáveis nativos (novos testes de skin data
  e esqueleto vazio em `model`), todos verdes.
- Comparador `native/tools/compare_skeleton.py` (Python × C++, digests de
  esqueleto e skin por `(container, entrada)`, pulando V2.2/hierarquias vazias):
  200 modelos, 0 falhas. O comparador de modelo existente
  (`compare_model.py`) também segue com 0 falhas após a correção da ligação.

## Arquivos

- `src/dao_port/model.py`, `tests/test_model.py`
- `native/include/dao/world/model.hpp`, `native/src/world/model.cpp`,
  `native/tests/model_tests.cpp`
- `native/tools/dao-skeleton.cpp`, `native/tools/compare_skeleton.py`
