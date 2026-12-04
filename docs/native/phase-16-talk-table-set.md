# Núcleo nativo — Fase 16: conjunto de talk tables e locstrings

## Escopo

Esta fase conecta `LocName.string_ref` e `Description.string_ref` dos templates
já ligados aos objetos de área a um conjunto explícito de talk tables. O
objetivo não é adivinhar a ordem interna do engine, e sim:

- selecionar tabelas por escopo de conteúdo observado (pacotes da campanha,
  diretório do módulo ativo e Addins habilitados);
- exigir um idioma exato, sem inventar fallback de locale;
- manter a variante `_f` separada do texto base;
- expor conflitos e fontes em vez de resolver duplicatas por uma ordem não
  observada;
- deixar Offers fora do conjunto padrão, porque `OfferItem` não tem `Enabled`.

Nada na instalação é escrito. As tabelas são lidas em memória e apenas os
textos referenciados pelos templates aparecem na saída opt-in.

## Layout observado

A instalação tem 811 `.tlk`, todos `TLK V0.2` (GFF4). Os nomes seguem dois
padrões:

- pacotes: `packages/<pacote>/data/talktables/<pacote>_<idioma>.tlk`;
- módulos e Addins: `.../data/talktables/<nome>_<idioma>.tlk`;
- o diretório `core` de um Addin usa `<addin>_c_<idioma>.tlk`.

Cada tabela tem uma variante `_f` opcional, esparsa. Em inglês não existe
`_f`: as 40 tabelas base selecionadas para a campanha não têm contraparte
feminina. Nas outras línguas, as `_f` têm poucas entradas e nunca introduzem
ids ausentes da base; o texto difere quando presente. Por isso `_f` é
reportado como candidato separado, não como substituto automático.

## Política de seleção

`select_talk_table_paths` monta os diretórios a partir de:

1. `packages/core/data/talktables` e os pacotes listados no `.cif`;
2. `<module_directory>/data/talktables`;
3. `Addins/<addin>/{core,module}/data/talktables` para Addins habilitados
   (ou para a lista explícita `--addin`);
4. `Offers/<offer>/{core,module}/data/talktables` somente quando o Offer é
   passado explicitamente.

Dentro de cada diretório, o idioma é casado por sufixo exato `_<idioma>` e
`_<idioma>_f`. Não há tentativa de `en-us` → `en` nem de base → outra língua.
Essa é uma política documentada do port, não uma prova da ordem de carga do
engine.

## Merge e conflitos

O conjunto carrega todas as tabelas selecionadas e indexa os ids em dois
mapas: base e `_f`.

- texto idêntico em várias tabelas: mantém o texto e todas as fontes;
- textos diferentes para o mesmo id: `status = conflict`, sem escolher um
  vencedor; `base_conflict`/`f_variant_conflict` marcam o lado afetado;
- id só na variante `_f`: `f_variant_only`;
- base e `_f` com textos diferentes: `f_variant_available`;
- `0xFFFFFFFF`: `no_string_ref`;
- id ausente: `not_found`.

No conjunto base inglês da campanha, os 237.587 ids não têm nenhum conflito de
texto. A regra de conflito existe para idiomas/Addins em que isso não foi
verificado, e para não transformar uma duplicata ambígua em resposta silenciosa.

## Resultado nos templates

A varredura dos templates legíveis encontrou 5.532 referências de `LocName`
com id numérico (17 usam `0`/`0xFFFFFFFF`). Com o conjunto padrão da campanha
(sem Offers), 5.521 resolvem e 11 não:

- 10 pertencem a recursos de Offers (`dao_prc_ocp_*`, `dao_prc_onrx_*`) que não
  estão habilitados por padrão; passam a resolver quando o Offer é incluído;
- 1 (`str200ip_sec_spl_fire.utp`, id 458760) não existe em nenhum `.tlk`
  inglês da instalação, inclusive com Offers. Fica `not_found`.

Em Redcliffe (`arl100ar_redcliffe_village`), os 102 templates únicos do
catálogo têm 97 `LocName` e 48 `Description`; todas resolvem no conjunto
padrão. O texto é preservado como armazenado, incluindo o NUL final observado
nas entradas (`'Lloyd\x00'`).

## API e ferramentas

- Python: `src/dao_port/talk_table_set.py` define `TalkTablePaths`,
  `select_talk_table_paths`, `TalkTableSet`, `TalkStringResolution` e
  `load_runtime_talk_tables`. `AreaTemplateBindings.to_dict(talk_tables)`
  acrescenta `loc_name_resolution`/`description_resolution` somente quando o
  conjunto é passado.
- C++: `native/include/dao/content/talk_table_set.hpp` e
  `native/src/content/talk_table_set.cpp` implementam a mesma seleção e merge.
- Runtime: `--resolve-locstrings` (requer `--templates` e `--language`)
  acrescenta as resoluções por template; `--offer <nome>` inclui um Offer
  explicitamente. Sem essas opções o JSON existente não muda.

```bash
native/build/dao-runtime "<root>" --campaign \
    --area arl100ar_redcliffe_village --no-collision \
    --templates --resolve-locstrings --language en-us
native/build/dao-runtime "<root>" --campaign \
    --area arl100ar_redcliffe_village --no-collision \
    --templates --resolve-locstrings --language en-us --offer dao_prc_ocp_1
```

## Comparação e testes

O comparador do runtime ganhou o cenário `campaign-locstrings`, que inclui um
Offer explícito e compara o JSON completo Python/C++:

```text
cenários do runtime      7
checks                   7
falhas                   0
```

`tests/test_talk_table_set.py` cobre merge idêntico, conflito, `_f` separada,
`f_variant_only`, `not_found`, sentinela, seleção por pacote/módulo/Addin e a
exclusão/inclusão de Offers. O teste nativo `talk_table_set_tests.cpp` cobre a
mesma política e as mesmas resoluções. A suíte após esta integração: **181
testes Python e 16 executáveis nativos**, todos passando.

## Limites

- A ordem de carga das tabelas e a prioridade entre módulo, pacote e Addin não
  foram observadas no engine; o merge só aceita duplicatas idênticas e marca o
  resto como conflito.
- Não há fallback de idioma nem de `_f`.
- O texto não é normalizado (NULs permanecem); a decisão de exibição fica para
  a camada de UI.
- Offers continuam opt-in por falta de um bit `Enabled` observado no catálogo.

## Próximo

1. Conectar `Conversation`/`DialogResRef`/`EventScript` aos recursos
   correspondentes sem afirmar semântica de execução não observada. Feito em
   `docs/native/phase-17-template-references.md`.
2. Confirmar por observação em runtime a ordem de busca dentro do pacote e a
   ativação de módulos/Addins, hoje heurísticas.
3. Confirmar nos arquivos de PC os labels de malha/modelo e as curvas `CURV`
   antes de escrever esses leitores.
