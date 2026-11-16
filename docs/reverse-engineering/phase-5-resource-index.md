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
- prioridade e estado `Enabled` do manifest correspondente.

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

## Limitações

- a precedência ainda é heurística;
- `Priority` dos manifests ainda não está integrado ao índice;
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
5. comportamento de mods conhecidos;
6. funções de `ModuleResourceManager` encontradas na engenharia reversa.
