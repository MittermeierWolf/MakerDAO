# Fase 6 — Configuração de módulo em GFF

## Descoberta

Os módulos não são descritos por XML. O arquivo:

```text
modules/single player/singleplayer.cif
```

tem o cabeçalho:

```text
GFF V4.0
PC
CIF V0.1
```

É um GFF V4.0 do tipo `CIF` (module configuration), com 48.136 bytes nesta
instalação. A instalação contém apenas o módulo `single player`; os demais
conteúdos vivem em `Addins/<uid>/module/...` e são selecionados pelo catálogo.

## Estrutura confirmada

O layout GFF V4.0 foi validado contra a descrição pública do formato e contra
o leitor público xoreos (`gff4file.cpp`, `gff4fields.h`,
`engines/dragonage/campaign.cpp`). O cabeçalho local é:

```text
0x00  "GFF V4.0"
0x08  "PC  "
0x0C  "CIF V0.1"
0x14  3                      número de structs
0x18  0x1F0                  início da seção de dados
0x1C  "CMPN"  + 27 campos
0x2C  "VARS"  +  3 campos
0x3C  "RIM "  +  4 campos
0x1F0 dados
```

Cada template tem 16 bytes. Cada declaração de campo tem 12 bytes:
`label`, `typeAndFlags` e `offset`. O tipo fica nos 16 bits baixos e as flags
nos 16 bits altos:

```text
0x8000 lista
0x4000 struct
0x2000 referência
```

Campos `struct` usam o tipo como índice de template. Campos `generic`
(tipo `65535`) contêm uma sequência de elementos de 8 bytes:
`typeAndFlags` seguido de um ponteiro relativo para o valor. Listas usam um
`uint32` de contagem seguido dos elementos. Strings usam um `uint32` de
comprimento seguido de UTF-16LE; o comprimento inclui o terminador NUL, que é
removido apenas na camada de modelo do port.

## Labels do `CIF`

Os labels numéricos coincidem com a tabela pública de campos GFF4:

| Label | Nome | Uso |
| --- | --- | --- |
| 3290 | `RimTreeRootNode` | raiz da árvore de áreas |
| 3291 | `RimTreeRimList` | duas strings: ambiente e RIM de layout |
| 3292 | `RimTreeChildList` | lista de nós filhos |
| 3293 | `RimTreeNodeTag` | tag do nó |
| 3294 | `RimTreeNodeResRef` | resref da área, quando é folha |
| 17000 | `ScriptVarTable` | lista de variáveis |
| 17001 | `ScriptVarTableName` | nome da variável |
| 17002 | `ScriptVarTableType` | tipo da variável |
| 17003 | `ScriptVarTableValue` | valor genérico |
| 17100–17105 | `CampaignCIFEntry*` | área, lista, posição, orientação e scripts de entrada |
| 17106–17114 | `CampaignCIFDisplayName*` | nome por idioma |
| 17115–17123 | `CampaignCIFDescription*` | descrição por idioma |
| 17124 | `CampaignCIFPackagesList` | lista de pacotes adicionais |

Os idiomas seguem a ordem `en-us`, `fr-fr`, `de-de`, `pl-pl`, `ru-ru`,
`it-it`, `es-es`, `hu-hu`, `cs-cz`.

## Conteúdo observado

Resumo do `singleplayer.cif` local:

```text
área de entrada        default_start_area
script de entrada      sp_module
variáveis               130
nós da árvore RIM       431
áreas                   238
ambientes únicos        152
RIMs de layout únicos   191
pacotes adicionais      nenhum
```

A raiz tem tag `Single Player` e 192 grupos filhos. Nós intermediários
agrupam áreas e não têm resref. Folhas têm `RimTreeNodeResRef` e uma lista de
duas strings. Exemplo:

```text
tag/área:  arl100ar_redcliffe_village
ambiente:  lak100d
layout:    al_arl01al_redcliffe_villag
```

Os resrefs são truncados em 16 caracteres, como no formato original.

## Mapeamento para arquivos

Cada área aponta para dois conjuntos de RIMs:

```text
ambiente  packages/core/env/<ambiente>/<ambiente>.rim
layout    modules/<módulo>/data/<layout>.rim
```

No caso do módulo `single player`:

```text
packages/core/env/lak100d/lak100d.rim
modules/single player/data/al_arl01al_redcliffe_villag.rim
```

O diretório do ambiente contém ainda variantes como
`<ambiente>_0_1_0.rim`, `<ambiente>.gpu.rim` e arquivos `.arl`/`.opf`. O
`CIF` nomeia apenas o RIM principal; as variantes pertencem ao carregamento
interno do ambiente e não são listadas como áreas separadas.

## Variáveis

As 130 variáveis usam tipos `1` (int), `3`/`12` (string/resource) e `4`
(void). Os valores vêm de um campo `generic`, cujo elemento declara o tipo
real e aponta para o dado. Exemplos:

```text
LOG_ACTIVE                   int     0
APP_RANGE_VALUE_CRISIS       int     0
PARTY_BANTER_DIALOG_FILE     string  party_ran_banter.dlg
RUNSCRIPT_VAR                string  (vazio)
```

## Validação contra a instalação

O comando `dao-module-config --validate --root <instalação>` confere todos os
238 pares de RIM sem abrir os arquivos:

```text
áreas                    238
ambientes ausentes         0
layouts ausentes           1  (al_char_stage, área de debug)
divergência de caixa       1  (Den201d no CIF, den201d no disco)
```

Duas consequências para o port:

1. A resolução de caminhos precisa ser case-insensitive por componente, como
   no Windows. Um caminho Linux ingênuo falharia em `Den201d`.
2. `al_char_stage` é referenciado pela área de teste `char_stage`, mas não
   existe no disco. A ausência deve ser tratada como conteúdo opcional, não
   como corrupção da instalação.

## Ferramentas

```bash
PYTHONPATH=src python3 -m dao_port.module_config \
  "<root>/modules/single player/singleplayer.cif" --summary --pretty

PYTHONPATH=src python3 -m dao_port.module_config \
  "<root>/modules/single player/singleplayer.cif" \
  --validate --root "<root>" --pretty
```

O leitor GFF4 genérico está em `src/dao_port/gff4.py` e o modelo de campanha
em `src/dao_port/module_config.py`. Ambos são somente leitura.

## Limitações

- nenhum payload de RIM/ERF foi extraído ou descriptografado;
- a ordem de carregamento dos ambientes e a semântica de `gpu.rim` ainda não
  foram confirmadas no binário;
- a relação entre o `CIF` e os manifests de DLC/AddIn (prioridade, módulo
  estendido) continua sendo o próximo alvo;
- a instalação original permaneceu somente leitura.

## Próximo alvo

1. Abrir um RIM de layout e um RIM de ambiente e mapear os recursos que cada
   um fornece.
2. Correlacionar o `CIF` com o Resource Manager do binário: como a lista de
   `RimTreeNodeResRef` vira carregamento efetivo.
3. Confirmar a regra de precedência entre `packages/core`, `modules`,
   `Addins` e patches depois que a árvore de áreas estiver carregada.
