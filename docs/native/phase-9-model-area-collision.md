# Núcleo nativo — Fase 9: colisão de modelo e de área

## Escopo

Esta fase liga os leitores já portados — `ARL`, `RML`, `.phy`, `.opf`, pose e
índice de recursos — para reconstruir a colisão de mundo de um ambiente:

- `model_collision.py`: posiciona cada `PhyScene` no mundo através do `RML`.
- `area_collision.py`: une o `.opf` estático com as malhas `.phy` dos modelos e
  resolve os `.phy` compartilhados pelo índice de recursos.

Tudo é feito em memória; nada é extraído ou escrito na instalação.

## Colisão de modelo

- `native/include/dao/world/model_collision.hpp` +
  `native/src/world/model_collision.cpp`.
- `WorldMesh` guarda vértices `float` xyz e índices `u32` já transformados.
- `WorldPrimitive` guarda o tipo, a pose, raio, altura e dimensões de uma
  primitiva; o escalar por forma (campo 6240) não é escala geométrica e é
  ignorado, como no oráculo.
- `room_model_pose` compõe
  `T(sala) · R(sala) · T(modelo) · R(modelo) · S(modelo)`. A escala do modelo
  multiplica o bloco de rotação e não a translação.
- `place_scene` compõe a pose do modelo com a pose local de cada forma
  (`T(forma) · R(forma)`), transforma os vértices com `transform_points`
  (arredondando para `float`) e calcula os bounds a partir das malhas.
- `find_phy_container` procura `<modelo>.phy` primeiro no container do `RML` e
  depois nos `.rim` irmãos, sem `.gpu.rim`, em ordem de caminho; a comparação
  de nomes ignora maiúsculas/minúsculas.
- `read_model_collision` localiza o modelo no layout (comparação sem caixa),
  lê o `.phy` e devolve a colisão já no mundo.

## Colisão de área

- `native/include/dao/world/area_collision.hpp` +
  `native/src/world/area_collision.cpp`.
- `kModelGroup = -2`: os triângulos estáticos mantêm o grupo do `.opf`; os
  triângulos de modelo recebem `-2`, que não colide com os grupos pequenos e
  não negativos do `.opf`.
- `build_phy_index` indexa todos os `.phy` dos containers do ambiente
  (`<env>.rim` primeiro, depois os `.rim` irmãos ordenados, sem `.gpu.rim`);
  o primeiro nome vence.
- `read_area_collision` aceita um diretório de ambiente, `.arl` ou `.opf`:
  - resolve o `.rim` principal, o `.opf` e o `.arl`;
  - lê o `.opf` estático e monta o `TriangleSoup`;
  - lê todos os `RML` do `.rim` principal, resolve cada modelo primeiro no
    índice local e depois no índice global (quando `root` é informado);
  - modelos sem `.phy` utilizável entram em `missing`, ordenados e sem
    duplicatas;
  - o `.phy` é lido uma vez por `(container, entry)` e reutilizado no ambiente;
  - `merge_collision` reindexa os triângulos de cada malha pelo vértice base e
    recalcula os bounds.
- `AreaCollisionOptions` permite desligar estático/modelos, limitar triângulos,
  informar a raiz e reaproveitar um índice já construído.

## Ferramenta de varredura

```bash
native/build/dao-area-collision-scan "<root>" > /tmp/coll_native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_area_collision_scan.py \
    "<root>" > /tmp/coll_python.tsv
diff /tmp/coll_native.tsv /tmp/coll_python.tsv
```

Cada linha traz o caminho relativo do `.arl`, ambiente, nome da área, caminho
relativo do `.opf`, contagem de triângulos estáticos, instâncias, modelos
distintos, triângulos de modelo, vértices, triângulos e primitivas do soup,
instâncias vazias, bounds, quantidade e lista de modelos ausentes, e um digest
FNV-1a 64 do soup e das instâncias.

Além do resumo, o digest cobre:

- o soup estático e o soup final (vértices `f32` pelo padrão de bits,
  triângulos e grupos `i32`, bounds);
- cada instância na ordem do oráculo: sala, modelo, entrada, container relativo,
  pose de 12 doubles, malhas (vértices, índices, flags), primitivas (tipo, pose,
  raio, altura, dimensões) e bounds.

O comparador Python usa `read_area_collision` com o índice global construído
uma vez e reaproveitado por todas as áreas.

## Validação

Varredura nativa completa:

```text
arquivos          216
lidos             216
instâncias    176.574
triângulos 12.469.031
erros               0
tempo           94,4 s
```

A amostra `brc000d`, `lak100d` e `kcc000d` (ambiente de Addin sem `.opf`) é
idêntica ao oráculo, incluindo todos os digests. `brc000d` ainda cobre 448
instâncias, 248 modelos distintos e 38.970 triângulos estáticos; `lak100d`
cobre 1.301 instâncias e 67.333 triângulos estáticos; `kcc000d` cobre 2.898
instâncias e 5.513 primitivas sem `.opf`.

A comparação completa das 216 linhas com o oráculo Python foi feita com
`LC_ALL=C sort` nos dois lados e é **idêntica**, incluindo todos os digests de
soup, instâncias e containers.

## Testes nativos

`native/tests/collision_tests.cpp` cobre:

- composição de pose sala + modelo (translação e rotação com escala);
- `place_scene` com malha e primitiva, bounds, contagens e propagação de
  nome/entrada;
- cena sem malhas (bounds ausentes, primitivas presentes);
- `merge_collision` com estático e modelo, deslocamento de índices, grupo `-2`,
  bounds e limite de triângulos;
- merge sem estático e merge vazio;
- ambiente inexistente, `.phy` ausente e layout ausente.

Suíte nativa: 9 executáveis (container, GFF3, GFF4, valores GFF4, física, room
layout, conteúdo/índice, layout de área/navegação e colisão).

## Próximo

1. Portar `area_scene.py` e `resource_manager.py` sobre o índice nativo e
   comparar `arena`, `lak100d` e `brc000d`.
2. Reaproveitar o índice em minúsculas entre áreas no futuro carregador de
   runtime, em vez de reconstruí-lo por área.
3. Resolver templates de objetos de área (`.utc`/`.utp`/`.utt`/`.utm`) e o talk
   table das locstrings.
