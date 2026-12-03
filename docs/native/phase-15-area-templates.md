# Núcleo nativo — Fase 15: templates de objetos de área

## Escopo

Esta fase lê os templates GFF3 referenciados pelos objetos de área:
`.utc` (criatura), `.utp` (placeable), `.utt` (trigger) e `.utm` (merchant).
O leitor mantém a árvore GFF3 completa e projeta os campos comuns usados para
identidade, nome, conversa e script. Nenhum recurso é extraído para disco.

A resolução usa o `ResourceManager` existente, cuja precedência ainda é uma
heurística. A ferramenta segue o vencedor provisório dessa política, não a
ordem comprovada do engine em todos os conflitos. Entradas protegidas V2.2 são
contabilizadas e ignoradas; não são descriptografadas.

## Campos observados

Todos os recursos legíveis nesta varredura são GFF V3.2 e o `file_type` casa
com a extensão. No conjunto amostrado/varrido:

- `UTC`: `TemplateResRef`, `Tag`, `EventScript`, `LocName` e normalmente
  `Description`; a conversa usa `DialogResRef`.
- `UTP`: `TemplateResRef`, `Tag`, `EventScript`, `LocName` e `Conversation`.
- `UTT`: `TemplateResRef`, `Tag` e `EventScript`; não há `LocName` nos 850
  templates legíveis.
- `UTM`: `Tag`, `EventScript` e `LocName`; não há `TemplateResRef` nos 66
  templates legíveis.

`LocName` e `Description` são `CEXOLOCSTRING`: o leitor preserva `string_ref`
e as strings inline. A maioria das locstrings observadas usa só a referência
numérica e não tem texto inline. A conversão para texto via TLK ainda é uma
operação separada; este leitor não escolhe idioma nem substitui um valor ausente.
`Conversation` e `DialogResRef` ficam distintos. `EventScript` é exposto como
RESREF, sem inferir a execução do script.

`TemplateResRef` é preservado literalmente. Em dois `.utc` legíveis ele não
coincide com o nome do recurso (um valor vazio e um valor `dog`); o leitor não
força o nome do arquivo como fallback. Campos específicos de cada tipo ficam
acessíveis pela árvore completa `root`, sem descartar campos ainda não
projetados.

## GFF3: struct com um campo

O levantamento revelou que o campo `DataOrDataOffset` de um struct GFF3 tem
duas codificações: com `FieldCount == 1`, é o índice direto na tabela de fields;
com mais de um campo, é um offset em bytes na tabela de field-indices (formato
GFF BioWare, tabela 3.3). Os parsers Python e C++ e o gerador de fixtures foram
corrigidos na fase 2; `docs/native/phase-2-gff3-core.md` registra a evidência e
os testes. Essa correção é necessária para muitos structs aninhados dos
templates.

## Cobertura local

O índice provisório lista 7.267 nomes nos quatro sufixos. A varredura encontrou:

```text
templates vencedores legíveis      6.399
templates vencedores V2.2 opacos      868  (420 UTC, 347 UTP, 95 UTT, 6 UTM)
erros nos vencedores legíveis           0
payloads zlib inflados                  99
tempo nativo                         ~0,9 s
```

Os 868 V2.2 foram pulados pelo identificador da versão do container, antes da
leitura do payload. A contagem não é uma afirmação de que o engine usaria
exatamente o mesmo vencedor: colisões ainda dependem da política heurística do
índice.

## API e ferramentas

- Python: `src/dao_port/area_templates.py` define `AreaTemplate`,
  `read_area_template_bytes`, `read_area_template_resource`, `summary` e um
  digest FNV-1a da árvore GFF3 inteira. `resource_container.read_entry_payload`
  infla zlib reconhecido em memória; `ResourceManager.read()` continua
  retornando bytes armazenados.
- C++: `native/include/dao/world/area_templates.hpp` e
  `native/src/world/area_templates.cpp` fornecem a mesma projeção e digest.
- CLIs: `dao-area-templates <root>` varre os quatro tipos; `--template
  abomination_a.utc --pretty` mostra a projeção de um recurso sem despejar a
  árvore toda. A saída da varredura é TSV de container/entrada/tipo/contagem e
  digest; a lista não inclui o texto do jogo.

```bash
native/build/dao-area-templates "<root>" > /tmp/templates-native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_area_templates.py "<root>"
native/build/dao-area-templates "<root>" --template abomination_a.utc --pretty
PYTHONPATH=src .venv/bin/python -m dao_port.area_templates "<root>" \
    --template abomination_a.utc --pretty
```

## Comparação e testes

O comparador lê os mesmos recursos vencedores nos dois leitores e compara
contagem, `file_type`, número de structs e digest de cada árvore completa.
Também compara a projeção JSON de uma amostra de cada tipo:

```text
recursos no escopo             7.267
árvores comparadas             6.399
V2.2 protegidos pulados          868
projeções JSON                     4
falhas                             0
```

`tests/test_area_templates.py` cobre extração de campos, locstrings, digest,
tipo/sufixo, preservação da árvore e leitura de arquivo. Os testes nativos
cobrem a mesma projeção, digest fixo e rejeições. `test_resource_container.py`
confere inflação zlib e preservação de payload não reconhecido. A suíte após
esta fase: 176 testes Python e 15 executáveis nativos.

## Próximo

1. Ligar templates aos objetos de área pelo `TemplateResRef`, mantendo o campo
   desconhecido/missing explícito em vez de inventar defaults.
2. Resolver `LocName` contra as talk tables do módulo e dos Addins habilitados,
   depois de fixar o conjunto de tabelas e a política de idioma/variante `_f`.
3. Só então levar esses dados ao runtime shell; a resolução final de conflitos
   permanece pendente de observação do engine.
