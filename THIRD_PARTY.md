# Third-party code — registro e licenças

Fonte da verdade do que está **em uso** no projeto e sob qual licença.
Regra completa em `AGENTS.md` → "Third-party code policy".

**Licença do projeto: GPL-3.0-only** (`LICENSE`). Isso permite usar código original
de projetos copyleft (xoreos, nwnxee) desde que registrado aqui. Código de
**decompilação** (DAODecomp, fnv_decomp) permanece fora: a licença desses repositórios
cobre o trabalho dos contribuidores, não o binário do jogo.

## Em uso

| Componente | Licença | Uso | Registro |
|---|---|---|---|
| SDL2 | zlib | janela, entrada, superfície Vulkan | sistema |
| Vulkan loader + headers | Apache-2.0 | backend gráfico | sistema |
| **xoreos `src/sound/fmodsamplebank.cpp`** (adaptado) | GPLv3 | layout do FSB4 em `src/dao_port/fsb.py` e `native/src/audio/fsb.cpp` | commit `6774724`; reimplementado nas duas linguagens, sem copiar estrutura de classes; paridade FNV-1a64 em 2.449 bancos |
| **xoreos `src/sound/fmodeventfile.cpp`** (adaptado, parte verificada) | GPLv3 | header, tabela de wave banks e árvore de categorias do `.fev`, em `src/dao_port/fev.py` e `native/src/audio/fev.cpp` | commit `6774724`; a seção de eventos foi medida e **não** segue esse layout (ver fase 40) |
| FreeType | FreeType License (BSD-style) / GPLv2 dual | opcional para texto da HUD: rasteriza um TTF do sistema num atlas; sem ele o runtime usa a fonte 5x7 embutida (`native/src/ui/font_face.cpp`, `DAO_HAVE_FREETYPE`) | sistema |
| FFmpeg (`libavcodec`/`libavformat`) | LGPL-2.1+ | opcional para `.bik`/`.fsb`: decoders `binkvideo`, `binkaudio_dct`, `binkaudio_rdft`; demuxers `bink`, `fsb` — verificados na máquina | sistema |
| **Jolt Physics** (`native/third_party/JoltPhysics/`) | MIT | solver de corpo rígido atrás de `dao::physics::World` (`native/src/physics/world.cpp`): shapes caixa/esfera/cápsula/malha, `step`, consulta de pose; `CharacterVirtual` planejado | commit `188b780ec42eeb4f70464864e7f16dee7ea98968` (v5.7.0); `LICENSE` preservada; só o núcleo é compilado (compute/hair/cloth, samples, testes, instalação, LTO e `-Werror` desligados) |

## Disponível sob GPLv3 (apto a incorporar)

Origem local: `/home/mittermeier/development/dragonagedecomp/<projeto>` (não versionado).
Ao incorporar, registrar abaixo **arquivo de origem + adaptação**, e manter o aviso de
copyright do xoreos/nwnxee no topo do arquivo derivado.

| Componente xoreos | Commit | Por que é útil | Estado |
|---|---|---|---|
| `src/video/bink.cpp` + `binkdata.h` | `6774724` | decodificar `.bik` (57 arquivos, cutscenes) sem depender de FFmpeg | candidato |
| `src/sound/fmodsamplebank.cpp` | `6774724` | `.fsb` (2.449 arquivos: voz e SFX) | **em uso** (adaptado; ver acima) |
| `src/sound/fmodeventfile.cpp` | `6774724` | `.fev` (2.417 arquivos: eventos FMOD) | **em uso parcial** (header/banks/categorias; eventos não decodificados) |
| `src/aurora/gff4file.cpp` | `6774724` | 2ª implementação de GFF4 (nossa já validada) | referência |
| `src/engines/dragonage/script/function_tables.h` | `6774724` | 863 assinaturas de função do DAO | candidato |
| `src/aurora/erffile.cpp` | `6774724` | ERF V1–V3 com Blowfish DAO/DA2 | referência |

| Componente nwnxee | Commit | Por que é útil | Estado |
|---|---|---|---|
| `NWNXLib/API/API/CVirtualMachine*.hpp` | — | contrato de VM (tipos de pilha, tabela de comandos, limites) | desenho, não código |

### Fatos extraídos, sem código copiado

- **xoreos** (`6774724d5c05e09ce0d01e00b8b62f956ddcb74b`), GPLv3:
  `src/aurora/nwscript/ncsfile.cpp` e `ncsfile.h` foram lidos para a tabela de
  opcodes do NWScript, os códigos de tipo de instrução (0 nenhum, 1 direto, 3 int,
  4 float, 5 string, 6 objeto, 96 recurso, 16–19 tipos do motor) e os tamanhos de
  operando por opcode. Nenhuma linha copiada: `src/dao_port/ncs.py` é implementação
  própria guiada por esses fatos.

## Avaliados e não incorporáveis

| Projeto | Licença | O que tem de útil | Por que fica de fora |
|---|---|---|---|
| DAODecomp | GPLv3 | schema de `.phy`, opcodes da VM, semânticas de material | código derivado de `DAOrigins.exe`; licença não alcança o binário |
| fnv_decomp | CC0 | disciplina de verificação e progresso | idem (binário de Fallout: New Vegas) |
