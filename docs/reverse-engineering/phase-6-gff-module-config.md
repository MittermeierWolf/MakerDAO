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

## Estrutura observada

Leitura somente de cabeçalho, sem copiar payloads:

```text
0x00  "GFF V4.0"
0x08  "PC  "
0x0C  "CIF V0.1"
0x14  3
0x18  0x1F0
0x1C  "CMPN"  + 27, 76, 144
0x2C  "VARS"  +  3, 400, 16
0x3C  "RIM "  +  4, 436, 16
0x1F0 dados de campo (floats observados)
```

Os três registros de 16 bytes em `0x1C`, `0x2C` e `0x3C` começam com rótulos
`CMPN`, `VARS` e `RIM `. O valor `0x1F0` em `0x18` coincide com o início dos
dados de campo. O layout exato ainda não foi mapeado; ele não deve ser
confundido com o GFF V3.2 usado por `.gda`/`.utc`.

## Por que isso importa

O runtime precisará de um parser GFF próprio para:

1. ler a configuração do módulo (`CIF`);
2. obter a lista de recursos que o módulo monta;
3. distinguir dados fixos de listas de recursos;
4. correlacionar `ModuleResourceManager` com os containers ERF/RIM.

O parser GFF também será reutilizável para outros formatos do jogo, mas o
escopo imediato é apenas o `CIF` do módulo.

## Limitações

- nenhum payload foi copiado ou interpretado além do cabeçalho;
- o mapa completo de structs, campos e listas ainda não foi confirmado;
- a relação entre `CIF`, `Priority` dos manifests e ordem de carga continua
  sendo hipótese;
- a instalação original permaneceu somente leitura.

## Próximo alvo

1. Mapear o layout GFF V4.0 com um arquivo sintético e comparação estrutural.
2. Identificar no `CIF` a lista de recursos e o identificador do módulo.
3. Confirmar no binário como `ModuleResourceManager` consome esse arquivo.
