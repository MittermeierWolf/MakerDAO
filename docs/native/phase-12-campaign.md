# Núcleo nativo — Fase 12: configuração de campanha (`CIF`)

## Escopo

Esta fase porta `module_config.py`: lê o `CIF V0.1` de uma campanha, monta a
árvore de RIMs, as variáveis de script e os metadados de entrada, e resolve os
arquivos de uma área no disco sem caixa. Tudo é leitura; a instalação nunca é
escrita.

## Modelo

- `native/include/dao/content/campaign.hpp` +
  `native/src/content/campaign.cpp`.
- `CampaignConfig` guarda caminho, entrada (`entry_area`, `entry_area_list`,
  `entry_script`, `entry_client_script`, posição e orientação), nomes e
  descrições localizados, pacotes, variáveis, a árvore (`RimNode`) e o
  `GFF4File` decodificado.
- `RimNode` tem `tag`, `area`, `environment`, `rim` e filhos. A caminhada é
  pré-ordem (`walk`), igual ao `RimNode.walk` do Python. `area_map` mapeia nome
  de área para nó e, em caso de nome repetido, o **último** nó vence, como o
  dicionário do oráculo. `variable_map` segue a mesma regra.
- `CampaignVariable` guarda o `Value4` cru; `kind()` traduz o tipo numérico em
  `int`, `float`, `string`, `void`, `resource` ou `unknown_N`.

## Semântica do CIF

- Strings são `CEXOSTRING` com NUL final contado pelo formato; o leitor remove
  todos os NULs à direita (`rstrip("\x00")`).
- Campo ausente e campo com valor `None` são tratados igual: valem o default.
- `entry_position`/`entry_orientation` só valem quando o valor é uma lista de
  pelo menos três números; os três primeiros viram `double`.
- Listas de strings ignoram entradas que não sejam `CEXOSTRING` e strings que
  fiquem vazias depois de remover o NUL.
- Variáveis sem `Name` são descartadas. O tipo é truncado para inteiro; o valor
  vem do **primeiro campo** do struct genérico de `ScriptVarValue`, e strings
  recebem o mesmo tratamento de NUL. Tipo `4` (`void`) força valor ausente.
- O leitor rejeita `file_type != "CIF "` e `type_version != "V0.1"`.
- Campos reais: `3290–3294` (árvore), `17000–17003` (variáveis), `17100–17105`
  (entrada), `17106–17114` (nomes por idioma), `17115–17123` (descrições) e
  `17124` (pacotes).

## Resolução de caminhos

- `resolve_path_ci` testa o componente exato primeiro; se não existir, varre o
  diretório atual e aceita o primeiro filho cujo nome dobra para o mesmo valor.
  A dobra é ASCII (`A–Z` → `a–z`), suficiente para os caminhos da instalação;
  `casefold()` do Python é Unicode e fica documentado como diferença teórica.
- O caminho devolvido preserva a caixa real do disco, para abrir em Linux.
- `locate_area_files` usa `packages/core/env/<env>/<env>.rim` e
  `module_directory/data/<rim>.rim`. Quando a resolução sem caixa falha, o
  caminho esperado ainda é devolvido, como no oráculo; quem consome decide se
  o arquivo precisa existir.
- `validate_areas` percorre todas as áreas e separa ambientes e layouts
  ausentes (ordenados e sem duplicatas) de coincidências de caixa (na ordem da
  árvore). Para ambientes, a coincidência exige que o nome do arquivo **e** o
  nome do diretório difiram da referência.

## Ferramenta e comparador

```bash
native/build/dao-campaign "<cif>" > /tmp/campaign.json
native/build/dao-campaign "<cif>" --summary --pretty
native/build/dao-campaign "<cif>" --root "<root>" --validate
PYTHONPATH=src .venv/bin/python native/tools/compare_campaign.py \
    "<root>" --no-validate
```

`dao-campaign` aceita um `CIF` e os modos `--summary`, `--pretty`,
`--root <root>` e `--validate`; a precedência é `--validate` > `--summary` >
dicionário completo. A saída é JSON compacto por padrão.

O comparador roda o binário nativo nos três modos e compara o JSON já
interpretado com `dao_port.module_config`, então diferenças de formatação não
contam. `NaN` é comparado como igual a `NaN`, porque os CIFs de nove Addins têm
posições de entrada `NaN` e `nan != nan` em Python. `Infinity` e `NaN` são
escritos como no `json.dumps`.

## Validação

```text
CIFs           28
verificações   84   (campanha + sumário + validação por CIF)
falhas          0
tempo          ~0,5 s
```

Para `singleplayer.cif`: 431 nós de RIM, 238 áreas, 152 ambientes, 191 layouts,
130 variáveis, entrada `default_start_area` / `sp_module`. A validação contra a
instalação encontra só `al_char_stage` como layout ausente e uma coincidência
de caixa (`Den201d` → `den201d`). O dicionário completo, o sumário e a
validação são idênticos ao oráculo em todos os 28 CIFs.

## Testes nativos

`native/tests/campaign_tests.cpp` cobre:

- contagens do sumário (nós, áreas, ambientes, layouts, variáveis, pacotes);
- caminhada em pré-ordem e `area_map` com nome repetido (último vence);
- `variable_map` com nome repetido e tradução de tipos;
- JSON compacto do sumário, do dicionário e da validação, incluindo `null`,
  listas e `-3.25`;
- `resolve_path_ci` com caixa diferente e componente inexistente;
- `locate_area_files` para caminho existente e área desconhecida;
- `validate_areas` com ambiente ausente, diretório com caixa diferente e
  layout ausente.

Suíte nativa: 12 executáveis (container, GFF3, GFF4, valores GFF4, física, room
layout, conteúdo/índice, layout de área/navegação, colisão, cena de
área/gerenciador de recursos, objetos de área e campanha), além dos 160 testes
Python.

## Próximo

1. Portar o runtime shell (`runtime.py`) sobre `ResourceManager`, `AreaScene`,
   objetos de área e `CampaignConfig` nativos.
2. Resolver templates de objetos de área (`.utc`/`.utp`/`.utt`/`.utm`) e o talk
   table das locstrings.
3. Confirmar nos arquivos de PC os labels de malha/modelo e as curvas `CURV` do
   recompilado de Xbox 360 antes de portar esses leitores.
