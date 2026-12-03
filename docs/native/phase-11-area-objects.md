# Núcleo nativo — Fase 11: objetos de área (`ARE`)

## Escopo

Esta fase porta `area_objects.py`: lê o `ARE V3.2` de uma área e extrai as
listas de objetos colocados (criaturas, placeables, triggers, waypoints, sons e
stages), a `VarTable` e os metadados da área. Os templates (`.utc`/`.utp`/...)
ainda não são resolvidos; o objeto guarda apenas `TemplateResRef`.

Tudo é lido em memória. A instalação nunca é escrita.

## Extração

- `native/include/dao/world/area_objects.hpp` +
  `native/src/world/area_objects.cpp`.
- A ordem das listas é fixa e igual ao oráculo: `CreatureList`,
  `PlaceableList`, `TriggerList`, `WaypointList`, `SoundList`, `StageList`.
  Lista ausente vale zero; lista presente que não é `LIST` é erro.
- Campos por objeto:
  - `kind` derivado da lista;
  - `TemplateResRef`, `Tag`, `Sound` (somente quando o valor é `CEXOSTRING`);
  - `XPosition`/`YPosition`/`ZPosition` e as quatro componentes de orientação,
    com campo ausente valendo `0.0`;
  - `Active` convertido para booleano;
  - `RoomID1` e `Group` truncados para inteiro como `int(...)` no Python.
- O oráculo escreve `_number(...) or 0.0`; por isso todo zero, inclusive
  `-0.0`, vira `+0.0` antes do digest. O leitor nativo normaliza do mesmo jeito,
  o que foi confirmado em duas áreas de `designerareas.erf` que contêm `-0.0`.
- `VarTable`: entradas sem `Name` são ignoradas; `Type` é truncado para inteiro;
  `Value` guarda o valor GFF3 cru (inteiro, real, string, locstring, struct,
  lista ou ausente).
- `NoTeleport` vira booleano e `North` inteiro; `Tag`, `Layout`,
  `MusicPreset` e `ReverbPreset` são strings opcionais.
- Um payload cujo `file_type` não é `ARE` é rejeitado com `AreaObjectsError`.

## Leitura de containers

`read_area_objects_from_rim` usa `read_entry_payload`, ou seja, infla entradas
zlib marcadas pela tabela antes de interpretar o GFF3. Isso é necessário para
18 `.are` comprimidos da instalação. A camada Python agora oferece o mesmo
`read_entry_payload` reutilizável e `area_objects.py` também o usa; o comparador
continua verificando a leitura de runtime contra a árvore GFF3 independente.
As 52 entradas de DLC V2.2 criptografadas continuam ilegíveis e são
contabilizadas como erro nos dois lados.

## Ferramenta e comparador

```bash
native/build/dao-area-objects "<root>" > /tmp/objects_native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_area_objects.py \
    "<root>" > /tmp/objects_python.tsv
diff /tmp/objects_native.tsv /tmp/objects_python.tsv
```

Cada linha traz container e entrada, metadados da área, as seis contagens,
total de objetos, total de variáveis e um digest FNV-1a. O digest cobre:

- metadados opcionais (com marcador de presença);
- cada objeto na ordem do oráculo: tipo, template, tag, posição `f64`,
  orientação `f64`, `Active`, `RoomID1`, `Sound` e `Group`;
- cada variável: nome, tipo e valor GFF3 pela mesma codificação canônica usada
  em `compare_gff3_hash.py` (inteiro, real, string latina, locstring, void,
  struct e lista, com detecção de recursão).

## Validação

```text
containers   10.506
arquivos        680
objetos       81.220
variáveis     31.280
erros             52   (DLC V2.2 criptografado)
tempo          0,39 s
```

As 680 linhas, incluindo todos os digests, são **idênticas** ao comparador
Python. Das 680, 662 são entradas não comprimidas e 18 são zlib infladas pelo
leitor. As 52 entradas criptografadas falham nos dois lados com o mesmo tipo de
erro e não entram na comparação.

## Testes nativos

`native/tests/area_objects_tests.cpp` cobre:

- metadados (`Tag`, `Layout`, música, reverb, `NoTeleport`, `North`);
- contagens e ordem das seis listas;
- posição, orientação, `Active`, `RoomID1`, `Group` e `Sound`;
- `TemplateResRef` ausente em waypoint;
- `VarTable` com valor inteiro;
- listas ausentes e arquivo inexistente;
- normalização de `-0.0`;
- payload que não é `ARE` e lista com tipo errado.

Suíte nativa: 11 executáveis (container, GFF3, GFF4, valores GFF4, física, room
layout, conteúdo/índice, layout de área/navegação, colisão, cena de
área/gerenciador de recursos e objetos de área), além dos 160 testes Python.

## Próximo

1. Portar `module_config.py` (campanha `CIF`, árvore de RIMs e resolução de
   caminhos de área sem caixa) e o runtime shell nativo.
2. Resolver templates de objetos de área (`.utc`/`.utp`/`.utt`/`.utm`) e o talk
   table das locstrings.
3. Confirmar nos arquivos de PC os labels de malha/modelo e as curvas `CURV` do
   recompilado de Xbox 360 antes de portar esses leitores.
