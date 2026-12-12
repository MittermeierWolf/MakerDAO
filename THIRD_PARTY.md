# Third-party code — registro e licenças

Fonte da verdade do que está **em uso** no projeto e sob qual licença. Regra completa em
`AGENTS.md` → "Third-party code policy".

## Em uso

| Componente | Licença | Uso | Registro |
|---|---|---|---|
| SDL2 | zlib | janela, entrada, superfície Vulkan | sistema |
| Vulkan loader + headers | Apache-2.0 | backend gráfico | sistema |
| FFmpeg (`libavcodec`/`libavformat`) | LGPL-2.1+ | planejado: `.bik` (binkvideo/binkaudio) e `.fsb` (demuxer `fsb`) | verificado na máquina: decoders `binkvideo`, `binkaudio_dct`, `binkaudio_rdft`; demuxers `bink`, `fsb` |

Nada de código do xoreos, nwnxee, DAODecomp ou fnv_decomp está incorporado. Eles são
consultados para **fatos** (ver `docs/reverse-engineering/phase-39-oraculos-externos.md`).

## Avaliados e não incorporados

| Projeto | Licença | O que tem de útil | Por que não está em uso |
|---|---|---|---|
| xoreos | GPLv3 | `video/bink.cpp`, `sound/fmodsamplebank.cpp`, `sound/fmodeventfile.cpp`, `aurora/erffile.cpp`, `gff4file.cpp`, `script/function_tables.h` (863 funções) | Copyleft: exigiria o projeto inteiro em GPLv3. Coberto por FFmpeg (mídia) e por leitores próprios já validados. |
| nwnxee/unified | GPLv3 | semânticas de motor (objeto, VM, efeitos, área, pathfinding) | Copyleft + bytes de NWN:EE não transferem para o DAO; usado como desenho, não código. |
| DAODecomp | GPLv3 | schema de `.phy`, tabela de opcodes da VM, semânticas de material, mapa de subsistemas | Código derivado de `DAOrigins.exe`: a licença não cobre o binário da BioWare. Fatos apenas. |
| fnv_decomp | CC0 | disciplina de verificação e progresso | Idem: derivado de binário proprietário (Fallout: New Vegas). Estratégia apenas. |

## Se o projeto adotar GPLv3

Passos, nesta ordem:

1. `LICENSE` na raiz com GPLv3 e aviso de copyright do projeto.
2. Registrar aqui cada arquivo do xoreos/nwnxee usado: caminho de origem, commit,
   adaptação feita, e a nota de que o runtime inteiro passa a ser GPLv3.
3. Manter a separação de `AGENTS.md`: mesmo sob GPL, **código de decompilação**
   (DAODecomp/fnv) continua fora — a GPL dele não alcança o binário do jogo.
