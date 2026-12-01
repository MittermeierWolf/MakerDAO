# Núcleo nativo — Fase 4: valores GFF V4.0

## Escopo

A fase 3 entregou a estrutura de um arquivo GFF V4.0: cabeçalho, templates e
declarações de campo. Esta fase decodifica as instâncias: escalares, strings,
talk strings, vetores, matrizes, referências, listas e campos `generic`.

O leitor foi mantido separado em duas camadas. A estrutura pode ser inspecionada
sem tocar nas listas gigantes de `ARL`/`NAVI`, e a decodificação de valores usa
seleção por tipo de arquivo para ler apenas os campos que o runtime precisa.

## Formato implementado

- `Value4` é uma união explícita:
  `none`, `integer`, `number`, `text`, `tlk`, `numbers`, `struct_value` e
  `list`; structs recursivas usam `std::shared_ptr`.
- Escalares: `u8`, `i8`, `u16`, `i16`, `u32`, `i32`, `u64`, `i64`, `f32`,
  `f64`, incluindo o tipo `18` (inteiro dividido por 65536).
- Strings: `string` (tipo 14) é `u32` + unidades UTF-16LE; `ascii_string`
  (tipo 15) é `u32` + bytes. A substituição de UTF-16 inválido por `U+FFFD` é
  idêntica à do Python.
- Talk string: `(talk table id, string ref)`; `ref` `0` ou `0xFFFFFFFF`
  significa sem string inline.
- Vetores e matrizes: `vector3f`, `vector4f`, `quaternionf`, `color4f`,
  `matrix4x4f`.
- Structs: referência direta, lista de structs e lista de referências. A lista
  de referências adiciona uma indireção `u32` por elemento; a lista de structs
  real usa `0xC000` sem indireção extra.
- `generic`: elemento `(typeAndFlags, payload)`; o payload é relativo ao
  `data_offset` quando o campo é referência, e inline caso contrário. Um
  `generic` não-lista mantém a posição do próprio campo. Structs sintéticas
  recebem `position = 0`, igual ao oráculo Python.
- `include` limita apenas os campos de topo; `skip` vale em qualquer
  profundidade, espelhando `area_layout.py`, `room_layout.py` e `phy_scene.py`.
- `V4.1` continua rejeitado: ele exige a tabela de strings compartilhada.

## Limite de profundidade

O limite era 32 níveis, mas 50 arquivos `.phy` de
`packages/core/data/modelhierarchies.erf` e
`packages/core_ep1/data/modelhierarchies.erf` falhavam com
`generic nesting exceeds the depth limit`.

O oráculo Python falhava exatamente nos mesmos 50 arquivos, então não era uma
diferença de semântica do C++. A causa é a árvore de hierarquia de modelo:
cada nó adiciona níveis de struct e de `generic`. A maior profundidade medida
na instalação é **37** (`c_mtenclea_0.phy`).

O limite foi elevado para **64** nos dois leitores. Ele continua sendo uma
proteção contra referências cíclicas, não um limite do formato. Com 64, os 50
arquivos passam e a varredura completa da instalação fica com **0 erros**. O
leitor GFF do recompilado de Xbox 360 também usa 64 como limite, o que
corrobora a escolha.

## API

```cpp
namespace dao::gff4 {

enum class ValueKind : std::uint8_t {
  none, integer, number, text, tlk, numbers, struct_value, list
};

struct Value4 {
  ValueKind kind;
  std::int64_t integer;
  double number;
  std::string text;
  std::uint32_t strref;          // talk-string table id
  std::vector<double> numbers;   // vectors and matrices
  Struct4Ptr structure;
  std::vector<Value4> list;
};

struct FieldValue4 {
  std::uint32_t label;
  std::uint16_t type;
  std::string type_name;
  bool is_list;
  Value4 value;
};

struct Struct4 {
  std::int32_t template_index;
  std::uint32_t label;
  std::uint32_t position;
  std::vector<FieldValue4> fields;
};

GFF4File parse_gff4(std::span<const std::byte> data, std::string source = {});
GFF4File parse_gff4_selected(std::span<const std::byte> data,
                             const LabelSet* include = nullptr,
                             const LabelSet& skip = {},
                             std::string source = {});
GFF4File read_gff4(const std::filesystem::path& path);
GFF4File read_gff4_selected(const std::filesystem::path& path,
                            const LabelSet* include = nullptr,
                            const LabelSet& skip = {});

}
```

## Ferramentas

```bash
native/build/dao-gff4-values "<root>" > native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_gff4_values.py "<root>" > python.tsv
diff native.tsv python.tsv
```

Cada linha traz caminho, tipo, número de structs, número de campos e um digest
FNV-1a 64 da árvore de valores. A codificação canônica do digest é a mesma do
Python: `S` + template/label/position/field_count, e por campo
label/tipo/is_list/type_name/valor, com `n`, `i`, `d`, `s`, `k`, `v`, `L`.

## Validação contra a instalação

```text
arquivos GFF4          29.767
structs             1.547.144
campos              6.784.384
ignorados               2.359
erros                       0
tempo                   20,5 s
```

O digest por arquivo foi comparado com o oráculo Python nos 29.767 arquivos:
**saída idêntica, sem diferenças**. Isso inclui os 50 `.phy` de hierarquia de
modelo que antes falhavam nos dois lados.

## Testes nativos

`native/tests/gff4_values_tests.cpp` monta arquivos sintéticos e cobre:

- escalares, strings UTF-16 e talk strings;
- vetores e matrizes;
- referências e listas de structs;
- listas de escalares;
- `generic` inline, em lista e por referência;
- `include` e `skip`;
- substituição de UTF-16 inválido e fallback ASCII;
- referências nulas;
- rejeição de `V4.1`.

Suíte completa: **160 testes Python + 31 testes nativos**.

## Próximo

1. Portar `.opf` e os campos de colisão de `.phy` usados por `area_scene.py`.
2. Implementar o índice e a resolução de recursos em C++.
3. Montar o carregador de área nativo sobre containers, GFF3, GFF4 e colisão.
