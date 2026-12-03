# Núcleo nativo — Fase 2: GFF V3.2 (`ARE`)

## Escopo

Depois dos containers, a próxima camada é o GFF V3.2, o formato dos arquivos de
área (`ARE`), dos templates de objeto (`UTC`, `UTP`, `UTT`, `UTM`) e de outros
recursos de gameplay. Diferente do GFF V4.0 (`ARL`/`RML`/`PHY`), ele usa labels
por nome e é lido inteiro em memória.

`native/src/gff3/gff3.cpp` implementa:

- cabeçalho de 56 bytes (`tipo`, `versão`, 12 contagens/offsets);
- tabelas de struct, field e label, com o tamanho derivado dos intervalos entre
  elas — a mesma decisão do oráculo Python, porque as contagens de field-index e
  list-index no cabeçalho são bytes, não entradas;
- todos os tipos de campo: inteiros de 8/16/32/64 bits, `float`, `double`,
  `CEXOSTRING` (prefixo `u32`), `RESREF` (prefixo `u8`), `CEXOLOCSTRING`,
  `void`, struct aninhada e lista;
- `DataOrDataOffset` de struct é sobrecarregado: para um campo é o índice
  direto na tabela de fields; para dois ou mais campos é um offset em bytes na
  tabela de field-indices. O offset de lista é em bytes;
- semântica de dicionário para labels repetidos (o último valor vence, mas a
  posição do primeiro é mantida), igual ao `Struct3` do Python;
- proteção contra aninhamento excessivo e referências fora da tabela.

O leitor não interpreta o significado dos campos: quem decide o que é
`CreatureList` ou `XPosition` é a camada de área, como no Python.

## Payload em memória

O jogo guarda alguns `.are` de Addins dentro de RIMs V2.1 comprimidos com zlib
(`stored_bytes` menor que `unpacked_bytes`). `dao::content::read_entry_payload`
lê a entrada e infla o payload quando o cabeçalho é zlib. Nada é escrito em
disco; os bytes ficam em memória.

Entradas V2.2 de `designerareas.erf` continuam opacas: o payload não é zlib e
está protegido. Elas são contabilizadas como erro e ficam para a camada de
proteção/decodificação.

## Ferramentas

- `dao-gff3-dump <file>` imprime a árvore em JSON; `--summary` mostra só as
  contagens.
- `dao-area-scan <root>` percorre todos os ERF/RIM, lê cada `.are`, conta os
  objetos por lista e imprime um digest FNV-1a 64 da árvore inteira.
- `native/tools/compare_gff3_hash.py` gera o mesmo digest com o oráculo Python.

Uso:

```bash
native/build/dao-gff3-dump "<area.are>" --summary
native/build/dao-area-scan "<root>" > native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_gff3_hash.py "<root>" > python.tsv
diff native.tsv python.tsv
```

## Validação contra a instalação

Na instalação de referência, `dao-area-scan` encontra:

```text
containers               10.506
arquivos .are               680
structs                 259.100
criaturas                20.720
placeables               17.937
triggers                 11.149
waypoints                15.057
sons                     13.109
stages                    3.248
objetos                  81.220
erros                        52   (V2.2 protegidos)
tempo                     2,74 s
```

O subconjunto `modules/` tem **605 arquivos e 71.706 objetos**, exatamente os
números da validação Python anterior. Além das contagens, o digest por arquivo
foi comparado com o oráculo nos 680 arquivos, incluindo structs aninhadas,
listas, locstrings e todos os tipos escalares: **saída idêntica, sem
diferenças**.

## Correção do caso de struct com um campo

A varredura inicial dos templates encontrou `abomination_a.utc` com structs de
um campo cujos valores `DataOrDataOffset` são `36`, `37` e `328`–`336`. Esses
valores não são offsets alinhados para a tabela de field-indices; são índices
válidos da tabela de fields. O formato GFF BioWare, tabela 3.3 de
`Struct.DataOrDataOffset` ([cópia arquivada do PDF oficial](https://nwn.wiki/download/attachments/327727/Bioware_Aurora_GFF_Format.pdf?api=v2)),
especifica essa codificação: quando
`FieldCount == 1`, o valor é índice direto na tabela de fields; com mais de um
campo, é offset em bytes para uma sequência de índices. O parser Python, o
parser nativo e o fixture builder agora aplicam essa distinção. A regra foi
exercitada em fixtures sintéticas e será validada na leitura dos templates
reais antes de avançar o leitor de templates.

## Testes nativos

`native/tests/gff3_tests.cpp` monta payloads sintéticos em memória e cobre:

- string, resref e inteiro inline;
- locstring com múltiplos idiomas;
- lista com struct aninhada;
- label repetido (último valor vence);
- versão não suportada;
- contagem de structs inconsistente;
- string truncada.

## Próximo

1. Ler os templates de objeto (`.utc`, `.utp`, `.utt`, `.utm`) e o talk table
   das locstrings.
2. Portar GFF V4.0 (`ARL`/`RML`/`PHY`) e `.opf`/`.phy`.
3. Implementar o índice de recursos e a resolução por camada/`Priority`/idioma
   em C++.
