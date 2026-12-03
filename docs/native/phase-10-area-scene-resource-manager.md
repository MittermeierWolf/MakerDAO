# Núcleo nativo — Fase 10: cena de área e gerenciador de recursos

## Escopo

Esta fase fecha a camada voltada ao runtime sobre os leitores já portados:

- `resource_manager.py`: normaliza o índice, aplica a política de seleção e lê os
  bytes do candidato vencedor.
- `area_scene.py`: junta `ARL`, navegação, `RML` e colisão de uma área em uma
  única descrição.

Tudo é lido em memória; nada é escrito na instalação.

## Gerenciador de recursos

- `native/include/dao/content/resource_manager.hpp` +
  `native/src/content/resource_manager.cpp`.
- O construtor resolve a raiz (`~` e caminho canônico), normaliza o idioma e os
  Addins ativos para minúsculas e indexa os nomes sem caixa, preservando os
  candidatos e reordenando cada lista com `candidate_order_less`.
- `resolve` aplica, nesta ordem:
  1. escopo de Addin (`Addins/<nome>/...`; conteúdo fora de `Addins` sempre
     entra);
  2. `Enabled` (salvo `include_disabled`);
  3. idioma (candidatos neutros sempre entram);
  4. precedência de camada, `Priority` e caminho do container.
- `ambiguous` indica mais de um container entre os candidatos mantidos;
  `tied` indica que o vencedor empata em camada e `Priority` com outro
  candidato. A política continua heurística: 30.767 nomes empatam na instalação
  real.
- `read`/`read_resolution` devolvem os bytes **armazenados** do vencedor
  (sem inflar), como `read_entry` no oráculo.
- `list_extension` devolve nomes ordenados e sem duplicatas, filtrando apenas
  pelo escopo de Addin, sem aplicar idioma ou `Enabled`.
- `addin_of` aceita `/` e `\` no caminho do container.

## Cena de área

- `native/include/dao/world/area_scene.hpp` +
  `native/src/world/area_scene.cpp`.
- `resolve_environment` reproduz o oráculo:
  - nome sem separador, sem extensão e que não é diretório →
    `<root>/packages/core/env/<nome>` e `<nome>.arl` no diretório pai (exige
    `root`);
  - diretório → `<dir>/../<dir>.arl`;
  - `.arl` → diretório irmão sem extensão e o próprio `.arl`;
  - `.opf` → diretório irmão sem extensão e `.arl` correspondente;
  - qualquer outra coisa → `AreaSceneError`.
- `load_area_scene` valida o `.arl` e `<env>.rim`, lê o layout, tenta a
  navegação (a ausência vira aviso, não erro), lê as salas do `.rim` principal e
  monta a colisão quando pedida. O índice de recursos pode ser compartilhado
  entre áreas.
- `AreaScene` expõe `room_count`, `model_instances` e `navigation_cells`.

## Ferramentas

```bash
# Cena de uma ou mais áreas
native/build/dao-area-scene "<root>" --target arena --target lak100d --target brc000d
PYTHONPATH=src .venv/bin/python native/tools/compare_area_scene.py \
    "<root>" --target arena --target lak100d --target brc000d
diff /tmp/scene_native.tsv /tmp/scene_python.tsv

# Resolução de recursos
native/build/dao-resource-manager "<root>" --resolve 01_fire.dds --read \
    --list-ext utc
PYTHONPATH=src .venv/bin/python native/tools/compare_resource_manager.py \
    "<root>" --resolve 01_fire.dds --read --list-ext utc
diff /tmp/res_native.tsv /tmp/res_python.tsv
```

`dao-area-scene` imprime uma linha por alvo com diretório e `.arl` relativos,
ambiente, nome/layout/ponto inicial/skydome, corte, salas, instâncias,
metadados e contagens da navegação, resumo da colisão, modelos ausentes, lista
de salas opcional (`--rooms`) e um digest FNV-1a dos próprios campos. O digest
facilita localizar a primeira diferença; os campos também podem ser lidos
diretamente.

`dao-resource-manager` imprime registros `R` (resolução), `C` (candidato), `B`
(tamanho lido), `E` (erro de leitura), `L`/`N` (extensão e nomes). O comparador
Python usa `ResourceManager(use_cache=False)` para construir o índice e aplicar
a mesma política.

## Validação

- Cena: `arena`, `lak100d` e `brc000d`, com `--rooms`, produzem exatamente as
  mesmas três linhas no nativo e no Python, incluindo o digest e a lista de
  salas.
- Recursos:
  - `01_fire.dds` (empate em `packages`, 2 containers), `creature_core.nss`
    (3 containers), `aoa100cr_armored_ogre_boss.utc` (Addin),
    `brc000d_mmi.gff`, `abomination_a.utc` e um nome inexistente;
  - `--read` em todos, comparando o tamanho dos bytes armazenados;
  - `--list-ext utc` com 3.456 nomes na mesma ordem;
  - `--language en-us --include-disabled`;
  - escopo com `--addin dao_prc_ep_1` e com um Addin inexistente.
  Todas as execuções são **idênticas** ao oráculo Python.
- Colisão: a varredura completa das 216 áreas com o binário final também é
  idêntica ao Python, confirmando que a nova camada não alterou as anteriores.

## Testes nativos

`native/tests/area_scene_tests.cpp` cobre:

- resolução de ambiente por nome, `.arl`, `.opf` e entradas inválidas;
- `addin_of` com `/` e `\`;
- precedência de camada e ordenação do vencedor;
- escopo de Addin ativo e ausente;
- idioma e `Enabled` com `include_disabled`;
- empate, ambiguidade, nome ausente e erro de leitura;
- `list_extension` sem caixa, com ponto opcional e escopo;
- helpers de resumo da cena (`room_count`, `model_instances`,
  `navigation_cells`).

Suíte nativa: 10 executáveis (container, GFF3, GFF4, valores GFF4, física, room
layout, conteúdo/índice, layout de área/navegação, colisão e cena de
área/gerenciador de recursos), além dos 160 testes Python.

## Próximo

1. Consolidar o carregador de runtime sobre `AreaScene` e `ResourceManager`.
2. Resolver templates de objetos de área (`.utc`/`.utp`/`.utt`/`.utm`) e o talk
   table das locstrings.
3. Confirmar nos arquivos de PC os labels de malha/modelo e as curvas `CURV` do
   recompilado de Xbox 360 antes de portar esses leitores.
