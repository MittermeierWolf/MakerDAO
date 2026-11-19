# Fase 5 — Índice lógico de recursos

## Resultado

Foi criado `src/dao_port/resource_index.py`, que constrói um índice somente de
metadados sobre os recursos encontrados nas tabelas ERF/RIM.

Cada candidato registra:

- nome do recurso;
- container de origem;
- versão ERF;
- offset;
- tamanho armazenado;
- tamanho descomprimido quando disponível;
- camada heurística de origem.
- UID do AddIn correspondente, quando identificado;
- prioridade e estado `Enabled` do manifest correspondente;
- idioma detectado no caminho do container, quando presente.

O índice não lê os payloads. O parser agora lê apenas o cabeçalho e a tabela
de cada container.

## Precedência atual

A ordem abaixo é uma política explícita de investigação, ainda não uma prova
da ordem exata usada pelo jogo:

| Camada | Precedência |
|---|---:|
| `override` | 400 |
| `Addins` | 300 |
| `modules/*/patch` | 250 |
| `modules` | 200 |
| `packages/*/patch` | 150 |
| `packages` | 100 |
| outros | 0 |

Todos os candidatos são preservados. O candidato de maior precedência é
apenas o primeiro resultado da ordenação e não deve ser tratado como decisão
definitiva do runtime até ser comparado com comportamento observado.

## Resultado na instalação real

```text
Recursos únicos: 225.128
Candidatos totais: 309.667
Nomes com colisões: 48.337
```

As colisões confirmam que o sistema de override é central para o port. Uma
reimplementação que carregue apenas o primeiro container encontrado terá
comportamento incorreto em grande parte do conteúdo.

Um conflito observado concretamente é `abi_gxa.gda`, presente em:

```text
Addins/dao_prc_gib/...  Priority=595
Addins/dao_prc_str/...  Priority=100
packages/core_ep1/...   sem Priority de AddIn
```

Dentro da camada `Addins`, o índice já ordena pelo `Priority` do manifest. A
escolha final ainda precisa ser confirmada contra o comportamento do jogo,
mas o caso demonstra que ordenar apenas por caminho seria incorreto.

Quando um container está sob `Addins/<diretório>`, o índice tenta associá-lo ao
manifest do mesmo diretório. A prioridade do manifest é preservada como
metadado adicional; ela ainda não é declarada como a regra final de override.

## Idioma

O caminho de alguns containers inclui uma região de idioma. O índice detecta
esse valor sem inferir que ele já é a política final de localização.

```text
Candidatos com idioma: 74.528
en-us: 58.886
de-de:  4.075
fr-fr:  4.053
pl-pl:  3.851
ru-ru:  3.663
```

Colisões causadas apenas pela variação de idioma:

```text
4.153 de 48.337
```

Ao colapsar o segmento de idioma, 4.092 colisões desaparecem. As outras
44.184 colisões não envolvem variação de idioma e continuam sendo duplicatas
reais entre containers, patches e AddIns.

`select_for_language` mantém candidatos neutros e apenas o idioma pedido. Essa
função é um auxiliar de seleção, não uma prova da ordem de fallback do jogo.

### Variantes `_m` e `_f` em FaceFX

Todos os `*.fxe` da instalação estão sob `audio/vo/<idioma>/facialanimations`.
A distribuição não é uniforme:

```text
_m.fxe   en-us 58.886  de-de 4.051  fr-fr 4.004  pl-pl 3.605  ru-ru 3.605
_f.fxe   en-us      0  de-de    24  fr-fr    49  pl-pl   246  ru-ru    58
```

Os 289 nomes `_f.fxe` têm contraparte `_m.fxe` em todos os idiomas. Isso mostra
que `_m` e `_f` são eixos de variante dentro do mesmo recurso, e não recursos
ausentes. Uma resolução que trate `_f` como obrigatório em `en-us` falharia em
762 nomes; uma resolução baseada apenas em idioma também erraria.

A regra real de escolha entre `_m` e `_f` ainda não foi confirmada. Ela precisa
ser verificada no binário antes de ser implementada no runtime.

## Resolução heurística

`resolve_candidates` aplica, nesta ordem:

1. descarta candidatos com `Enabled=0`, salvo `include_disabled`;
2. descarta candidatos localizados em outro idioma, salvo candidatos neutros;
3. ordena por precedência de camada, `Priority` do manifest e caminho.

O primeiro candidato é o vencedor provisório. O relatório abaixo mostra quanto
cada filtro muda a decisão:

```text
                        sem idioma        en-us
recursos:                 225.128        225.128
0 candidatos:                   0            762
1 candidato:              176.791        180.168
2+ candidatos:             48.337         44.198
vencedor alterado:              0          3.531
```

Os 762 recursos sem candidato em `en-us` são todos `_f.fxe` sem contraparte
inglesa, conforme a seção anterior. Eles não são recursos órfãos.

## Uso

Resumo:

```bash
.venv/bin/dao-content-resource-index \
  "/caminho/para/Dragon Age Ultimate Edition" --summary
```

Consultar um recurso específico:

```bash
.venv/bin/dao-content-resource-index \
  "/caminho/para/Dragon Age Ultimate Edition" \
  --name "algum_recurso.gda" --pretty
```

Filtrar por idioma (mantém candidatos neutros):

```bash
.venv/bin/dao-content-resource-index \
  "/caminho/para/Dragon Age Ultimate Edition" \
  --name "algum_recurso.gda" --language en-us --pretty
```

Resumo da resolução heurística:

```bash
.venv/bin/dao-content-resource-index \
  "/caminho/para/Dragon Age Ultimate Edition" \
  --resolve-summary --language en-us --pretty
```

## Limitações

- a precedência ainda é heurística;
- `Priority` é metadado de ordenação, não a regra final de override;
- a detecção de idioma depende do layout de caminhos observado;
- estados de autorização não são decididos pelo índice;
- V2.2 tem metadados estruturais, mas seus payloads protegidos não são lidos;
- nenhum conteúdo é extraído ou decodificado.
- a instalação original é sempre aberta somente para leitura; o índice não
  cria, modifica, remove ou renomeia arquivos dentro dela.

## Próximo alvo

Correlacionar a precedência dos containers com:

1. `Priority` dos `AddInItem` e `OfferItem`;
2. `ExtendedModuleUID`;
3. arquivos em `packages/core/patch`;
4. diretórios `override`;
5. variantes `_m`/`_f` de FaceFX;
6. comportamento de mods conhecidos;
7. funções de `ModuleResourceManager` encontradas na engenharia reversa.
