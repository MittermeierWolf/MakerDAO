# Núcleo nativo — Fase 7: catálogo e índice de recursos

## Escopo

Esta fase porta para o núcleo nativo as duas camadas que o carregador de área
precisa para descobrir onde cada recurso está: o catálogo de Addins/Offers e o
índice de candidatos por nome. O índice é metadado puro; nenhum payload é
extraído ou decodificado.

## Catálogo de conteúdo

- `native/include/dao/content/catalog.hpp` +
  `native/src/content/catalog.cpp`.
- Lê `Addins/*/manifest.xml` e `Offers/*/manifest.xml` com o parser XML do
  núcleo.
- Cada `AddInItem`/`OfferItem` produz um `ContentItem` com `kind`, `uid`,
  `name`, `extended_module_uid`, `priority`, `enabled`, `state`,
  `requires_authorization`, `presentation`, `format`, `bioware`, `title` e
  `dependencies`.
- O título vem de `DefaultText` ou do primeiro texto não vazio dentro de
  `<Title>`.
- `ordered_items` ordena por prioridade decrescente (ausente por último),
  depois `kind` e `effective_id` em minúsculas.
- `dependency_order` faz uma ordenação estável dependência-primeiro usando
  `ExtendedModuleUID`; ciclos geram diagnóstico e não entram no resultado.
- `State` continua opaco: não é interpretado como licença ou ativação.

## Índice e resolução

- `native/include/dao/content/resource_index.hpp` +
  `native/src/content/resource_index.cpp`.
- `ResourceCandidate` guarda nome, container relativo, versão, offset,
  tamanhos, camada, precedência, metadados do Addin e idioma.
- Camadas e precedência: `override` 400, `Addins` 300,
  `modules/.../patch` 250, `modules` 200, `packages/.../patch` 150,
  `packages` 100, `other` 0.
- Idioma: `audio/vo`, `vo`, `loc` ou `localization` seguido de um segmento
  `xx-yy`; sem isso, o primeiro segmento `xx-yy` do caminho. O resultado é
  normalizado para minúsculas.
- Um container em `Addins/<dir>` herda `uid`, `priority`, `enabled` e
  `extended_module_uid` do item `addin` cujo manifesto está em `<dir>`.
- Ordem dos candidatos: precedência decrescente, `Priority` do manifesto
  decrescente (ausente depois de 0), caminho do container em minúsculas.
- `candidate_is_loadable` descarta `Enabled=0` salvo `include_disabled` e
  descarta idiomas diferentes do pedido.
- `resolve_candidates` devolve os candidatos carregáveis na ordem acima; o
  primeiro é o vencedor provisório.
- O índice usa `std::map`, portanto os nomes já saem em ordem estável.

## Ferramentas

```bash
native/build/dao-content-catalog "<root>" > catalog_native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_content_catalog.py "<root>" \
    > catalog_python.tsv
diff catalog_native.tsv catalog_python.tsv

native/build/dao-resource-index "<root>" > index_native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_resource_index.py "<root>" \
    > index_python.tsv
diff index_native.tsv index_python.tsv

native/build/dao-resource-index "<root>" --summary
native/build/dao-resource-index "<root>" --name 01_fire.dds --language en-us
```

Cada linha do catálogo traz todos os campos do item e o manifesto relativo.
Cada linha do índice traz os 14 campos do candidato; campos ausentes aparecem
como `<null>`.

## Validação contra a instalação

```text
catálogo
  itens                    28
  addins                   19
  offers                    9
  enabled                  19
  erros                     0
  avisos                    0

índice
  recursos            225.128
  candidatos          309.667
  colisões             48.337
  camada addins        85.568
  camada modules       74.177
  camada modules_patch  1.351
  camada other          1.163
  camada packages     139.277
  camada packages_patch 8.131
  idioma en-us         58.886
  idioma de-de          4.075
  idioma fr-fr          4.053
  idioma pl-pl          3.851
  idioma ru-ru          3.663
  colisões só de idioma 4.153
  tempo                 0,5 s
```

As 28 linhas do catálogo e as 309.667 linhas do índice são **idênticas** ao
oráculo Python. A resolução de um nome colidente (`01_fire.dds`) também foi
comparada e coincide.

## Testes nativos

`native/tests/content_index_tests.cpp` monta uma instalação sintética e cobre:

- manifesto Addin e Offer com prioridade, estado, autorização, título e
  dependência;
- ordem dependência-primeiro e itens habilitados;
- detecção de idioma em `audio/vo`, `loc` e caminho neutro;
- precedência de todas as camadas;
- índice com container de Addin herdando metadados, container de pacote neutro
  e container localizado;
- exclusão de conteúdo desabilitado e seleção por idioma;
- ordenação por `Priority` dentro da mesma camada.

Suíte completa: **160 testes Python + suíte nativa** (7 executáveis: container,
GFF3, GFF4, valores GFF4, física, room layout e conteúdo/índice).

## Próximo

1. Portar `resource_manager.py` e `index_cache.py` sobre o índice nativo.
2. Portar o carregador de área, ligando `ARL`/`RML` a `.phy`/`.opf` e ao
   índice.
3. Resolver os templates dos objetos de área (`.utc`/`.utp`/`.utt`/`.utm`) e o
   talk table das locstrings.
