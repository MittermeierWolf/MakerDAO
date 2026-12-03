# Núcleo nativo do port

Implementação nativa em C++20. O Python em `src/dao_port` continua sendo o
oráculo de engenharia reversa e a referência de validação; o código que vai
executar o jogo mora aqui.

## Estado

- camada de containers ERF/RIM V2.0, V2.1 e V2.2 (`dao_core`);
- leitura de payload por entrada, com inflate zlib para entradas V2.1;
- leitor GFF V3.2 (`ARE`, `.utp`, `.utc`, ...) com structs, fields, locstrings
  e listas; structs com um campo usam índice direto na tabela de fields;
- leitor de templates GFF3 `.utc`/`.utp`/`.utt`/`.utm`, preservando a árvore e
  projetando identidade, locstrings e referências de conversa/script;
- leitor e decodificador GFF V4.0 (`CIF`, `ARL`, `RML`, `PHY`, `TLK`), incluindo
  valores, listas e strings UTF-16;
- leitores de `.opf`/`.phy`, colisão de modelos e área, navegação, campanha,
  objetos, talk tables, índice de recursos e runtime shell headless;
- scanners/dumpers, incluindo `dao-area-templates`, e testes nativos de todos os
  módulos anteriores.

## Build

```bash
cmake -S native -B native/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build native/build
ctest --test-dir native/build --output-on-failure
```

O build usa `zlib` para descomprimir entradas V2.1.

## Uso

```bash
native/build/dao-container-scan "<root>" --json
native/build/dao-container-scan --list "<root>/packages/core/env/lak100d/lak100d.rim"

native/build/dao-gff3-dump "<file.are>" --summary
native/build/dao-area-scan "<root>" > areas.tsv
native/build/dao-area-templates "<root>" > templates.tsv
native/build/dao-area-templates "<root>" --template abomination_a.utc --pretty
native/build/dao-gff4-scan "<root>" > gff4.tsv
native/build/dao-runtime "<root>" --campaign --area arl100ar_redcliffe_village --no-collision
```

Os scanners leem cabeçalhos, tabelas e payloads em memória. Os vencedores V2.2
protegidos continuam opacos. Nada é extraído para disco e nada é escrito dentro
da instalação.

## Validação

`dao-area-scan` emite uma linha por área (contagens por tipo e um digest FNV-1a
da árvore GFF3). O mesmo digest pode ser gerado pelo oráculo Python:

```bash
PYTHONPATH=src .venv/bin/python native/tools/compare_gff3_hash.py "<root>" > python.tsv
native/build/dao-area-scan "<root>" > native.tsv
diff native.tsv python.tsv

PYTHONPATH=src .venv/bin/python native/tools/compare_area_templates.py "<root>"

PYTHONPATH=src .venv/bin/python native/tools/compare_gff4_structure.py "<root>" > python4.tsv
native/build/dao-gff4-scan "<root>" > native4.tsv
diff native4.tsv python4.tsv
```

## Próximas camadas

1. Ligar templates aos objetos do `.are` por `TemplateResRef` e resolver
   `LocName` com as talk tables do módulo/Addins ativos.
2. Construir a primeira cena renderizada; o runtime atual ainda é headless.
3. Implementar loop de simulação, scripts, AI, interface e áudio em camadas
   validadas, sem confundir parser parity com fidelidade de comportamento.
