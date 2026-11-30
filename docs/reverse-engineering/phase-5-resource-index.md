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

Um caso observado é `abi_gxa.gda`, presente em:

```text
Addins/dao_prc_gib/...          DAO_PRC_GIB   Priority=595  unpacked=47.938
Addins/dao_prc_str/...          DAO_PRC_STR   Priority=100  unpacked=47.938
packages/core_ep1/...           —             unpacked=n/a
```

Os três payloads têm o mesmo tamanho descomprimido. `DAO_PRC_GIB` (Golems of
Amgarrak) e `DAO_PRC_STR` (Witch Hunt) são campanhas independentes, com
`ExtendedModuleUID` ausente, e `packages/core_ep1` pertence a Awakening. Uma
campanha não carrega as outras, então isso parece duplicação de conteúdo entre
módulos, não um conflito de override. A confirmação exige comparar o conteúdo,
o que está fora do escopo do índice.

## Módulos de conteúdo

`ExtendedModuleUID` não é apenas dependência: ele indica o módulo que o AddIn
estende. Os títulos confirmam, por exemplo `"Witchcraft (for Awakening)"` para
`DAO_PRC_STR_EP1` com `ExtendedModuleUID=DAO_PRC_EP_1`.

Candidatos por módulo de destino:

```text
Single Player:     16.122
DAO_PRC_EP_1:          36
sem destino:       69.410  (campanhas independentes)
```

Distribuição dos maiores AddIns:

```text
DAO_PRC_EP_1   24.850  próprio módulo (Awakening)
DAO_PRC_STR    20.506  próprio módulo (Witch Hunt)
DAO_PRC_GIB    12.836  próprio módulo (Golems of Amgarrak)
DAO_PRC_LEL    10.637  próprio módulo (Leliana's Song)
DAO_PRC_CP_2    7.418  estende Single Player
DAO_PRC_NRX_1   5.343  estende Single Player
DAO_PRC_CP_1    2.463  estende Single Player
```

Os AddIns `*_DAO` e `*_EP1` têm apenas 7 a 12 candidatos cada: são patches
pequenos que estendem a campanha base ou Awakening, não campanhas completas.

Hipótese principal: o override é **escopado por módulo ativo**, não global.
Isso ainda precisa ser confirmado no binário antes de ser adotado no runtime.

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

## Escopo por módulo

`resource_manager.py` é a busca voltada ao runtime: normaliza o nome, aplica os
filtros acima e lê o payload vencedor do container em memória. A validação na
instalação mostrou que camada e `Priority` **não** decidem a maior parte das
colisões:

```text
nomes:                          225.128
com mais de um container:        48.337
empatados em camada + Priority:  30.767   (63,6% das colisões)
decididos por camada/Priority:   17.570
```

Os empates, agrupados pela camada dos candidatos empatados:

```text
packages         15.698   todos dentro de packages/core
addins            7.240   todos dentro do mesmo Addin
modules           6.854
modules_patch       656
other               195
packages_patch      124
```

Nenhum empate é entre Addins diferentes: conflitos entre DLCs são resolvidos
por `Priority`. Os empates são de outro tipo:

- `h_cailanprca_0.dds` aparece em
  `Addins/dao_prc_cp_1/core/textures/high/texturepack.erf` e em
  `.../core/textures/medium/texturepack.erf`; a escolha depende da qualidade
  de textura, não do nome.
- `texturecategories.xml` aparece em
  `Addins/dao_prc_gib/core/data/resmetrics.erf` e em
  `.../module/data/resmetrics.erf`.
- `c_beara.amb_feed.ani` aparece em `packages/core/data/anims.erf`,
  `packages/core/data/abilities/bearform.rim` e
  `packages/core/data/abilities/summonbear.rim`; são RIMs de habilidade que
  repetem a animação agregada.

Ou seja, o que falta não é a ordem entre pacotes, e sim a ordem de busca
**dentro** de um pacote (RIM solto contra ERF agregado, `core` contra `module`,
qualidade de textura). Nada disso é decidido pelo caminho do container.

Já os 17.570 casos decididos por camada/`Priority` podem estar errados quando
um DLC tem `Priority` alta: `abi_gxa.gda` existe em
`Addins/dao_prc_gib/.../2da.erf` (`Priority` 595),
`Addins/dao_prc_str/.../2da.erf` (100) e `packages/core_ep1/data/2da.erf`.
Sem escopo, o conteúdo de *The Golems of Amgarrak* vence o jogo base só por ter
`Priority` maior.

Por isso o gerenciador aceita `active_addins` (`--addin` na CLI): candidatos em
`Addins/<nome>/...` cujo `<nome>` não está no conjunto ativo são descartados.

```text
sem escopo:   ace_arch01_0.phy -> Addins/dao_prc_gib/module/data/modelhierarchies.erf
com escopo:   ace_arch01_0.phy -> packages/core_ep1/data/modelhierarchies.erf
```

A evidência para o escopo é indireta mas consistente: cada módulo tem seu
próprio manifest e só os quatro módulos da família Awakening declaram
`packages=('core_ep1',)` no `.cif`, indicando que o pacote é ativado pelo
módulo que o exige. A regra exata de ativação (e o papel de
`ExtendedModuleUID`) continua pendente de confirmação no binário.

O campo `tied` do `Resolution` marca os casos em que camada e `Priority`
empatam; só esses geram aviso. `ambiguous` continua significando "mais de um
container", mesmo quando a camada decide.

## Cache do índice

Montar o índice lê a tabela de entradas de 10.506 containers e leva cerca de
22 s. O resultado é função apenas dos cabeçalhos e dos manifests, então
`index_cache.py` o grava comprimido fora da instalação:

```text
cache:    $DAO_PORT_CACHE | $XDG_CACHE_HOME/dao-port | ~/.cache/dao-port
formato:  JSON gzip com tabela de containers e uma linha por candidato
tamanho:  3,3 MB para 309.667 candidatos
tempo:    21,5 s (build)  ->  1,6 s (cache)
chave:    versão + max_entries + nome, tamanho e mtime de cada arquivo
```

A gravação é atômica (arquivo temporário + `os.replace`) e mantém os três
caches mais recentes. Cache ilegível é ignorado e o índice é reconstruído.
Nada é escrito dentro da instalação.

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

Resolver e ler um recurso com escopo de módulo:

```bash
.venv/bin/dao-resource-manager \
  "/caminho/para/Dragon Age Ultimate Edition" \
  --addin dao_prc_cp_1 --resolve ace_arch01_0.phy --read --pretty
```

Listar todos os nomes de uma extensão que sobrevivem ao escopo:

```bash
.venv/bin/dao-resource-manager \
  "/caminho/para/Dragon Age Ultimate Edition" --list-ext phy
```

## Limitações

- a precedência ainda é heurística;
- `Priority` é metadado de ordenação, não a regra final de override;
- 30.767 nomes empatam em camada e `Priority`; o desempate por caminho é
  arbitrário e não representa o motor;
- a ordem de busca dentro de um pacote (RIM solto contra ERF agregado,
  `core` contra `module`, qualidade de textura) não está modelada;
- o escopo por Addin é uma inferência a partir dos manifests e dos `.cif` dos
  módulos, não uma regra confirmada no binário;
- a ordem de busca entre pacotes (`core` contra `core_ep1`) ainda não existe;
- a detecção de idioma depende do layout de caminhos observado;
- estados de autorização não são decididos pelo índice;
- V2.2 tem metadados estruturais, mas seus payloads protegidos não são lidos;
- nenhum conteúdo é extraído ou decodificado.
- a instalação original é sempre aberta somente para leitura; o índice não
  cria, modifica, remove ou renomeia arquivos dentro dela.

## Próximo alvo

A confirmação em código não está disponível de forma estática: `.text` do
executável está cifrado (ver `phase-8-executable-protection.md`). A ordem de
busca precisa ser observada em runtime.

Correlacionar a precedência dos containers com:

1. `Priority` dos `AddInItem` e `OfferItem`;
2. `ExtendedModuleUID`;
3. ordem de busca de containers dentro de um pacote e ativação de módulos;
4. arquivos em `packages/core/patch`;
5. diretórios `override`;
6. variantes `_m`/`_f` de FaceFX;
7. comportamento de mods conhecidos;
8. funções de `ModuleResourceManager` encontradas na engenharia reversa.
