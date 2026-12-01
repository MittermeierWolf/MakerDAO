# Núcleo nativo — Fase 3: estrutura GFF V4.0

## Escopo

GFF V4.0 é o formato de `CIF` (configuração de campanha), `ARL` (layout de
área), `RML` (layout de sala) e `PHY` (colisão física), entre outros. Diferente
do GFF V3.2, ele usa labels numéricos, templates de struct e flags por campo;
alguns arquivos têm listas com centenas de milhares de células, então o leitor
foi dividido em duas camadas:

1. **estrutura** — cabeçalho, tabela de templates e declarações de campo;
2. **valores** — decodificação das instâncias, referências, listas e genéricos.

Esta fase entrega a camada 1. Ela descreve o esquema de qualquer arquivo sem
decodificar valores, o que já permite inspecionar `ARL`/`RML` grandes e prepara
o decodificador da próxima fase.

## Formato implementado

- assinatura `GFF ` seguida de `V4.0` (ou `V4.1`, rejeitada explicitamente
  porque precisa da tabela de strings compartilhada);
- cabeçalho de `0x1C` bytes: plataforma, tipo de arquivo, versão de tipo,
  contagem de templates (`0x14`) e offset dos dados (`0x18`);
- template de struct de 16 bytes: label em **big-endian**, contagem e offset
  das declarações de campo, tamanho do struct;
- declaração de campo de 12 bytes: label, `typeAndFlags` e offset;
- `typeAndFlags`: tipo nos 16 bits baixos, flags nos 16 bits altos —
  `0x8000` lista, `0x4000` struct, `0x2000` referência;
- `label_tag`: os quatro bytes do label em big-endian, quando todos são ASCII
  imprimíveis (por exemplo `CIF `, `ARL `, `RML `).

O leitor rejeita cabeçalho curto, assinatura ausente, contagem zero de
templates, offset de dados fora do arquivo e tabela de campos que ultrapasse o
buffer.

## API

```cpp
namespace dao::gff4 {

struct FieldDeclaration {
  std::uint32_t label;
  std::uint16_t type;
  std::uint16_t flags;
  std::uint32_t offset;
  bool is_list() const;
  bool is_struct() const;
  bool is_reference() const;
};

struct StructTemplate {
  std::uint32_t index;
  std::uint32_t label;
  std::uint32_t size;
  std::vector<FieldDeclaration> fields;
};

struct GFF4Structure {
  std::string source;
  GFF4Header header;
  std::vector<StructTemplate> templates;
};

GFF4Structure parse_gff4_structure(std::span<const std::byte> data, ...);
GFF4Structure read_gff4_structure(const std::filesystem::path& path);

}
```

Também há `type_name_string`, `label_tag` e `known_field_label` para os labels
de CIF/área já mapeados.

## Ferramentas

```bash
native/build/dao-gff4-scan "<root>" > native.tsv
PYTHONPATH=src .venv/bin/python native/tools/compare_gff4_structure.py "<root>" > python.tsv
diff native.tsv python.tsv
```

O scanner percorre arquivos `.arl`/`.cif` no disco e entradas
`.rml`/`.gff`/`.phy` dentro de ERF/RIM (inflando zlib quando necessário). Cada
linha traz o tipo, a versão, a contagem de templates, o total de campos e um
digest FNV-1a da estrutura. Entradas com essas extensões que não começam com a
assinatura GFF4 são contadas como ignoradas, não como erro.

## Validação contra a instalação

```text
arquivos GFF4            29.767
templates               451.275
campos                3.040.932
ignorados                 2.359
erros                         0
tempo                     20,0 s
```

O digest por arquivo foi comparado com o oráculo Python nos 29.767 arquivos,
incluindo cabeçalho, labels big-endian, flags, offsets e ordem dos campos:
**saída idêntica, sem diferenças**. O subconjunto inclui `CIF`, `ARL`, `RML` e
`PHY`.

## Testes nativos

`native/tests/gff4_tests.cpp` monta cabeçalhos e tabelas sintéticas e cobre:

- leitura de cabeçalho, template e campos;
- label big-endian com tag imprimível e label sem tag;
- flags de lista, struct e referência;
- rejeição de `V4.1`;
- assinatura ausente;
- arquivo sem templates;
- tabela de campos além do buffer.

## Próximo

1. Decodificar valores: escalares, strings UTF-16/ASCII, `tlkstring`,
   vetores, matrizes, referências, listas e campos `generic`.
2. Portar `.opf`/`.phy` e ligar `ARL`/`RML` ao carregador de área.
3. Implementar o índice de recursos e a resolução por camada em C++.
