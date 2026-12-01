# Fase 9 — fatos do recompilado de Xbox 360

## Fonte

`https://github.com/96dot/Dragon-Age-Origins-Recomp` — recompilação estática
da versão Xbox 360 de Dragon Age: Origins para x86-64 Windows, usando
XenonRecomp para traduzir PowerPC em C++ e o renderer D3D12 do Xenia.

O repositório é MIT, não contém código nem dados do jogo (`game/`, `ppc/`,
`analysis/`, DLC, title updates e dumps ficam fora do git) e não é reutilizável
como runtime do port de PC: ele executa o binário do console. O valor para este
projeto está nos **fatos de formato e de comportamento do engine** que o
conversor de mods e os hooks revelam.

Nada foi copiado do repositório. As seções abaixo registram fatos e foram
cruzadas com a instalação de PC e com os leitores deste projeto.

## Formatos de PC confirmados

### GFF V4.0

- Cabeçalho de 28 bytes: `GFF V4.0` (8), plataforma (4), tipo (4), versão do
  tipo (4), contagem de templates em `0x14` e `data_offset` em `0x18`.
- A plataforma de PC é `PC  `; a de Xbox 360 é `X360`. O port só precisa de
  `PC  ` e little-endian, mas o campo existe e deve ser validado.
- Strings são `u32` + unidades **UTF-16LE**. O leitor nativo já fazia isso.
- Talk string é `(talk table id, string ref)`; `ref` `0` ou `0xFFFFFFFF`
  significa sem string inline.
- Campo `generic` é `(typeAndFlags, ref)`; `ref` é relativo ao `data_offset`.
- Lista de `u8` é compactada: contagem + bytes.
- O engine procura campos **por label** e usa um valor padrão quando o campo
  falta. Campos extras ou ausentes são seguros; isso confirma a leitura
  orientada a labels usada pelo port.
- Structs inline com `vec4`/`quat`/`color`/`matrix` (diretos ou aninhados até
  16 níveis) alinham em 16 bytes; os demais em 4. Isso importa para escrever
  arquivos, não para ler.

### ERF/RIM de PC

- V2.0 e V2.2 têm a assinatura em **UTF-16LE** (`E\0R\0F\0...`), contagem em
  `0x10` e entradas em `0x20` (V2.0) ou `0x38` (V2.2).
- Entrada V2.0: 72 bytes — nome de 32 caracteres UTF-16 (64 bytes), offset em
  `+64`, tamanho armazenado em `+68`.
- Entrada V2.2: 76 bytes — os mesmos campos e o tamanho descompactado em `+72`.
- Flags V2.2 em `0x20`: campo de criptografia em `(flags >> 4) & 0xF` e
  compressão no bit 29.
- V2.1 é ASCII (`ERF V2.1`), entradas de 44 bytes e nome de 32 bytes. O
  repositório a trata como formato do console, mas a instalação de PC também a
  usa nos RIMs de ambiente de `Addins/dao_prc_str` e `Addins/dao_prc_gib`.
- Compressão de PC pode ser zlib normal, deflate cru, ou o zlib da BioWare
  (um byte seguido de deflate cru). O leitor nativo hoje infla apenas zlib
  detectado por `0x78`; a variante BioWare fica para quando houver um arquivo
  real que a use.

O leitor nativo `native/src/content/container.cpp` já usava exatamente esses
layouts (`0x20`/72/64, `0x20`/44/32, `0x38`/76/64), o que é uma confirmação
independente.

### Criptografia V2.2

Na instalação, **todos os 346 containers V2.2 têm flags `0x21`**: campo de
criptografia `2`, sem compressão. Todos ficam sob `Addins/` e os payloads não
começam com uma assinatura legível. Isso explica os 52 `.are` de
`designerareas.erf` que o leitor de áreas não abre: são conteúdo de DLC
criptografado, não zlib. O repositório também recusa esses arquivos
("it's encrypted (downloadable content)") e não traz a chave.

### Malhas e modelos

Labels de malha (GFF V4.0, tipo `MESH`), usados tanto no PC quanto no console:

| Label | Campo |
|---|---|
| 8021 | chunks (lista de structs) |
| 8022 | vertex data (lista de bytes) |
| 8023 | index data (lista de bytes) |
| 8000 | vertex size |
| 8001 | vertex count |
| 8002 | index count |
| 8006 | vertex offset |
| 8009 | index start |
| 8025 | declaration (lista de structs) |
| 8026 | decl stream |
| 8027 | decl offset |
| 8028 | decl type |
| 8029 | decl usage |
| 8030 | decl method |
| 8031 | decl usage index |
| 8035 | x360-only |

- Fim da declaração: `stream = 0xFFFFFFFF` (`D3DDECL_END`).
- Tipos de declaração seguem `D3DDECLTYPE` (0–16): `F1/F2/F3/F4`, `COLOR`,
  `UB4`, `S2/S4`, `UB4N`, `S2N/S4N`, `US2N/US4N`, `UDEC3`, `DEC3N`, `H2/H4`.
- Usos seguem `D3DDECLUSAGE`: 0 position, 1 blend weight, 2 blend indices,
  3 normal, 5 texcoord, 6 tangent, 7 binormal, 10 vertex color.
- No console, cada chunk começa em múltiplo de 16 bytes, o fim do último bloco
  de vértices é alinhado em 16 (16 inteiros se já estiver alinhado) e os
  índices são alinhados em 32. São detalhes de escrita do formato do console;
  o PC não precisa do byte swap.

Labels de modelo (`.mmh`):

| Label | Campo |
|---|---|
| 6000 | nome do nó |
| 6005 | nome da malha |
| 6254 | bone index |
| 6255 | bone palette (lista de `u32`) |
| 6256 | bone count |

- `0xFFFFFFFF` em `bone index` significa "sem osso".
- A hierarquia é uma árvore de structs aninhadas; é ela que produz a
  profundidade 37 observada nos `.phy` de `modelhierarchies.erf`.
- O PC tem 104 ossos nos modelos das raças jogáveis; o console tem 92 (36 nos
  modelos distantes). A ordem da palette é preservada e os ossos são casados
  por nome.
- Dedos anelar e mindinho, no console, usam as juntas do dedo médio; modelos
  distantes dobram juntas omitidas no ancestral retido mais próximo.

### Curvas de animação (`CURV`)

- No PC, `CURV` guarda keyframes em uma lista de structs `VERT` (5370 tempo,
  5371 valor) e tangentes em uma lista de structs `TRAN` (5380 tipo).
- No console, os mesmos dados viram uma única lista de floats (5354): `0`,
  depois pares tempo/valor.
- Todas as 13.853 curvas de diálogo analisadas pelo recompilador têm tangentes
  retas (`TRAN` tipo 1, sem pontos de controle). O port de PC deve preservar a
  forma do PC; o fato serve para interpretar as duas variantes.

### Texturas e materiais

- Texturas de PC são `.dds`: DXT1/DXT3/DXT5, ATI2/BC5U (DXN), e formatos sem
  compressão de 8/16/24/32 bits.
- Normal maps de PC são DXT5 com X no alpha; o recompilador os converte para
  DXN.
- Materiais são `.mao` (XML) e nomeiam as texturas em `<Texture ResName=...>`.
- Menus usam Scaleform Flash 8 / ActionScript 2 (`.gfx`) dentro de ERF. O
  campo de comprimento do `CFX` pode ser menor que o real; inflar sem confiar
  nele.
- Atlases de menu usam `atl_<nome>_dat.xml` e páginas `atl_<nome>_00.dds`.

### Saves e scripts

- No console, o nome do save é `0x<crc32 do nome do personagem em UTF-16BE>`.
  O esquema do PC ainda precisa ser confirmado nos saves locais.
- `.ncs` tem o mesmo formato nas duas versões, mas um script de PC pode chamar
  funções de engine mais novas que as do console.

## Comportamento do engine

- `packages/core/override` é aberto e listado mesmo quando não existe. O port
  já trata `override` como camada; isso confirma que a camada é válida mesmo
  sem o diretório na instalação.
- No VFS do recompilado, overlays de mod são aplicados **antes** do disco, do
  mais prioritário para o menos prioritário, e `packages/core/override` é um
  desses overlays. Isso confirma `override` acima do conteúdo base, mas é o VFS
  do host, não a ordem de busca interna do engine.
- O indexador de arquivos do jogo no recompilado lê primeiro
  `packages/core/data` e depois cada `modules/<módulo>/data`, mantendo o
  primeiro nome encontrado. É uma pista de que o core vence empates com
  módulos, mas não é prova da ordem do engine: o indexador existe para o
  conversor de mods e ignora `Addins`.
- A resolução de caminhos é case-insensitive por componente, como já observado
  no port.
- Os arquivos do jogo são ERF V2.0; V2.2 é o formato de DLC do PC (e o
  recompilado recusa seu campo de criptografia). V2.1 ASCII aparece nos RIMs de
  ambiente de alguns Addins.
- O engine tem um caminho próprio de "sem occlusion queries" (um byte de flag
  que faz as queries reportarem visibilidade total). Útil se o renderer
  nativo tiver problemas com queries.
- O intervalo de apresentação (`frontbuffer | interval << 8`) controla o lock
  de 30 fps; o jogo lê o intervalo, não os contadores de vblank, para a lógica.
- Opções de engine são registradas em uma tabela `(grupo, nome, &campo)` com
  aplicação por diff no commit. É o modelo a imitar para opções gráficas.
- O jogo mantém a própria lista de arquivos de `override`; qualquer arquivo
  servido ali precisa que as pastas pai sejam resolvíveis e listáveis.

## O que não se aplica ao port de PC

- Endereços, hooks e tabelas de switch do binário do console.
- XEX, STFS, XMA, tiling Xenos, `.xds` e o trailer de 52 bytes.
- Máscara de licença de DLC do `XamContentCreateEx`.
- Conversão de mods de PC para 360 (o port carrega os formatos de PC
  diretamente).
- O renderer D3D12 do Xenia: o port terá renderer próprio.

## Próximo

1. Confirmar nos arquivos de PC os labels de malha/modelo e as curvas `CURV`
   antes de escrever os leitores correspondentes.
2. Usar a tabela `(grupo, nome, &campo)` como referência para as opções do
   runtime, não como código a portar.
3. Manter a criptografia V2.2 documentada como bloqueio de conteúdo de DLC; não
   tentar quebrá-la.
4. Ao aceitar mods, aplicar as defesas do leitor do recompilado: limite de
   profundidade 64 e orçamento de memória proporcional ao tamanho do arquivo,
   para que referências compartilhadas não explodam o consumo.
