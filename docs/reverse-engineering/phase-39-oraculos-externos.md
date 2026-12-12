# Fase 39 — Oráculos externos (DAODecomp, xoreos, nwnxee, fnv_decomp)

Análise feita em 2026-12-12 sobre quatro projetos externos baixados em
`/home/mittermeier/development/dragonagedecomp/` (fora do repositório, não versionado).
Este documento fixa **o que pode ser usado**, **o que não pode**, e **o que isso muda
no plano**.

## Regra de uso (vale para os quatro)

| Projeto | Licença | O que é | O que podemos tirar |
|---|---|---|---|
| DAODecomp | GPLv3 | Decompilação byte-a-byte de `DAOrigins.exe` (GOG 1.05.13263.0, VC8) | **Fatos**: nomes de classes, schemas de formato, ids de campo, tabelas de opcode, semânticas. Nunca código. |
| xoreos | GPLv3 | Reimplementação da Aurora (KotOR → DA:O) | **Fatos** de formato e semântica de motor. Nunca código. |
| nwnxee/unified | GPLv3 | Extensor de servidor (NWN:EE) com headers RE da Aurora | **Fatos** de modelo de objetos, script, área. Nunca código. |
| fnv_decomp | CC0 | Decompilação do Fallout: New Vegas | **Estratégia** de projeto/verificação (domínio público, pode ser adaptada). |

Continua valendo a regra do projeto (`AGENTS.md`): código derivado do executável
original fica estritamente separado da nossa implementação. Aqui isso significa:
**ler para obter fatos, reimplementar do zero, verificar contra o nosso próprio
install**. Um id de campo ou um nome de enum é fato; uma função copiada não é.

## DAODecomp — o que ele é

- 684.257 linhas; 785 unidades de tradução `.cpp`; 2.205 headers canônicos.
- Alvo: `DAOrigins.exe` GOG `1.05.13263.0`, MSVC 8 (2005 SP1).
- Cada função traz o endereço original (`// FUNCTION: 0x00A2DC10`) e o TU de origem.
- Cobertura por subsistema (nº de `.cpp`): Rendering 145, ThirdParty_Scaleform 113,
  GUI 65, Game 55, Core 50, Resources 41, ThirdParty_FaceFX 36, Animation 31,
  World 29, Physics 27, AI 23, App 18, GameModes 13, Scripting 10, Data 10.

É o **oráculo de especificação** que faltava: o jogo original com nomes reais, e um
mapa do que cada subsistema faz. Serve para responder "existe campo para isso?" antes
de qualquer heurística — exatamente o tipo de pergunta que já custou tempo aqui
(`--interior` por nome, `_ll` como LOD, `10050` como cabeça).

### Achado 1 — `.phy` é GFF4 (desbloqueia a física)

O item "physics mesh vertex array / index format undecoded" estava errado na
premissa: o `.phy` **não é um blob opaco**, é um GFF4 (`GFF ` V4.0) com árvore de
nós, cada nó com formas de colisão. Schema lido de `src/Physics/PHYLoader.cpp`
(`ReadPHYRoot`, `ReadPHYNode`, `ReadPHYShape`, `ReadPhyCookedData`):

| Label | Dec | Conteúdo |
|---|---|---|
| `0x1770` | 6000 | nome do objeto (o `.mmh` dono, ex. `c_berkbeara_0.mmh`) |
| `0x185d` | 6237 | volume do objeto (float) |
| `0x1b57` | 6999 | filhos (struct indexada: nós e `cobj`) |
| `0x1770` | 6000 | nome do nó (`SpineControl`, `Spine05`, …) |
| `0x17aa` | 6058 | **tipo da forma**: 1 esfera, 2 caixa, 3 cápsula, 4 malha cozida, 5 heightfield |
| `0x17ab` | 6059 | nome do material físico |
| `0x17ac` | 6060 | rotação (quaternion, default 0,0,0,1) |
| `0x17ad` | 6061 | posição (vetor4, w=1) |
| `0x17af`–`0x17b6`, `0x1885`, `0x1897`, `0x18a1` | 6063–6070, 6277, 6295, 6305 | bits de máscara de colisão (byte cada) |
| `0x1860` | 6240 | volume da forma (float) |
| `0x1861` | 6241 | nome da forma (`CollisionBox03`) |
| `0x1864` | 6244 | permite spawn de emissor (byte) |
| `0x1865` | 6245 | grupo de colisão (default `0x1f`) |
| `0x186c` | 6252 | fadeable (byte) |
| `0x1b56` | 6998 | sub-struct por tipo |
| `0x17b7` | 6071 | dimensões da caixa (vec3) |
| `0x17b8` | 6072 | raio (esfera/cápsula) |
| `0x17b9` | 6073 | altura (cápsula) |
| `0x17bb` / `0x17bc` | 6075 / 6076 | eixo e extensão do heightfield |
| `0x17bd` | 6077 | **malha cozida**: lista → `u32 count` + payload PhysX 2.8.1 |

Labels `0x65646f6e` (`node`/`mshh`), `0x6a626f63` (`cobj`) marcam o tipo de filho.

**Verificado no nosso install** (`packages/core/data/abilities/bearform.rim`,
`c_berkbeara_0.phy`, 8.220 bytes): `GFF ` presente, topo com `0x1770`
(`c_berkbeara_0.mmh`) e `0x1b57`; descendo: `SpineControl` → `Spine05` →
forma tipo `2` (`0x17aa`) com `0x1861` = `CollisionBox03`, `0x1860` = 0,0897,
`0x1864` = 1, máscaras em `0x17b1..0x17b6`. O schema fecha.

Observação: os 19.090 `.phy` do install incluem cópias em `Addins/...` cujo
payload é protegido (`e3 d2 2f 9a …`) — são DLC V2.2, seguem opacos.

### Achado 2 — VM de scripts (opcodes)

`include/Scripting/VMOpcodes.h` dá a tabela completa: NWScript clássico `0x01`–`0x2D`
mais extensões de DAO:

| Opcode | Nome | Observação |
|---|---|---|
| `0x2E` | WaitFor | espera corrotina (segundos) |
| `0x2F` | WaitUntil | espera por delay |
| `0x30`–`0x33` | WriteArray / WriteArrayBP / ReadArray / ReadArrayBP | arrays |
| `0x34` | StoreStateAll2 | duplicata de StoreStateAll |
| `0x35` | Stop | halt / retorna Success |
| `0x36` | SetWaitTimeout | timeout em ms |
| `0x37` / `0x39` | GetRef / GetRefArray | referências (não tratadas no chunk) |

Comentários trazem detalhes que um teste de conformidade não dá: `SHRIGHTII` arredonda
negativos para zero (`neg; sar; neg`, `0x00A312BB`) e `USHRIGHTII` usa `sar` **com
sinal** (`0x00A3131C`), não `shr`. O cabeçalho do recurso é `NCS Vx.y` (versão lida de
`data[5]`/`data[7]`; `data[8] == 'B'` para variante binária).

### Achado 3 — semânticas de material do engine

`src/Rendering/MaterialSemantic.cpp` lista as classificações que o engine usa:
`opaque`, `punchthrough`, `transparent`, `additive`, `hair`, `MultipassHair`,
`LowLOD`, `static0..static3`, `terrain`, `cloth`, `distortion`,
`distortion_diffuse`, `emitter`, `emittersplat`, `emittergroup`, `occluder`,
`shadowreceiver`, `speedtree`, `character`, `face`, `prop`, `primitive`,
`closeup`, `debug`, `tooloverlay`, `StaticBlendFlat`.

Isso resolve por regra o que aqui foi resolvido por heurística de nome:

- **alpha test** = semântica `punchthrough` (e `hair`), não "tem alpha no nome".
- **transparência** = `transparent`/`additive`, não alpha do DDS.
- **duas faces**: `hair`/`MultipassHair` desenham em múltiplos passes — o "strand
  layer nunca desenhado" é um passe extra, não um submesh perdido.
- **LOD** = `LowLOD` declarado, reforçando que o sufixo `_ll` do nome não é a regra.

### Achado 4 — arquitetura de gameplay

`src/GameModes/`: `GameModeExplore` (andar pelo mapa), `GameModeCharGen`,
`GameModeDialog`, `GameModeCutscene`, `GameModeLoading`, `GameModePartyPicker`,
`GameModeMovie`, `GameModeGUI`, `GameModePregame`. É o esqueleto do "personagem
controlável": estado de modo + entrada + câmera por modo. `src/Data/` traz
atributos e smart objects (`SmartObject`, `Attribute`, `TokenStringReplacer`).

### Como consultar sem copiar

1. Buscar o subsistema (`grep -rn "<termo>" src/<Sub>`) e ler **a assinatura e os
   comentários**, não o corpo.
2. Extrair o fato: id de campo, constante, ordem de leitura, enum.
3. Escrever o nosso leitor do zero (Python oracle + C++), com digest FNV-1a64.
4. Validar contra o install — o repo é de GOG `1.05.13263.0`; o nosso é Steam, e
   qualquer divergência de versão aparece no sweep, não na leitura de um arquivo.

## xoreos

Reimplementação da Aurora em C++ (GPLv3). **Não é dumper**: o único binário é o
engine (precisa de GPU/janela); não há CLI headless. O valor é ser uma **segunda
implementação independente** cujas constantes e semânticas podemos confrontar.

O que cobre / o que não cobre:

| Nosso leitor | xoreos | Valor |
|---|---|---|
| ERF/containers | V1.0/1.1/2.0/2.1/2.2/3.0, Blowfish DAO/DA2, zlib | **Alto** — layout por versão |
| GFF4/GFF3 | V4.0 + V4.1 (tabela de strings compartilhada), 19 tipos de campo | **Alto** |
| `.msh`/`.mmh` | geometria completa, **sem pesos de skin** | Alto p/ geometria, nulo p/ skinning |
| materiais + DDS | MAO (GFF4 e XML), DXT1/3/5, RGB(A)8, RGB5(A1) | Médio-alto |
| `.phy` | **ausente** (só o mapa de extensão) | nenhum |
| `.arl` nav | só `ID/Name/SkydomeModel/StartPointName/LayoutName/RoomList`; **sem navmesh** | baixo |
| `.cut`/`.cub` | **sem leitor**; 146 labels `kGFF4Cutscene*` (5000–5750) em `gff4fields.h` | médio (nomes de campo) |
| GFx/.gfx | leitor SWF/GFX parcial (30 tags, `DefineShape2/3/4`, AVM1 `DoAction`) | médio |
| índice de recursos | completo: FNV64, camadas por prioridade, `.rim`→ERF | **alto** (ver armadilha) |

Fatos que valem correção nossa:

- **Prioridades de camada** (`dragonage.cpp:210-245`, `game.cpp:105-122`):
  `packages/core` 0; RIMs fixos 450–463; `modules/single player` 500; ERFs em
  `data` +100/+200; **`/patch` `0x40000000|p`**; **`/override` `0x40000000|(p+499)`**;
  texture packs +300; RIMs de área 11000/11001-2; room RIMs 12000-12003.
  Isso responde o defeito aberto "empate de prioridade 150 / ordem de patch": o
  patch NÃO é uma camada plana com prioridade 150 — é `0x40000000 | número do patch`,
  e override fica **+499 acima** do patch correspondente.
- **Divisão GFF3 × GFF4 confirmada**: o ARE é GFF3; ARL/RML/CIF/MOR/VAR/MMH/MSH/MAO/GDA
  são GFF4 (concorda com o que medimos).
- **ERF V2.2**: `flags` codifica encriptação nos bits 4–7 e compressão nos 29–31;
  header tem `moduleID` e um digest MD5 de 16 bytes; resList em `0x38`.
- **MAO**: cadeia de fallback é `mml_tDiffuse` → `mml_tPackedTexture` → `LowLodMap`
  (é exatamente por isso que o cabelo funciona com o packed map).
- **GDA**: colunas são CRC32 do nome em UTF-16LE minúsculo (`gdafile.cpp:124`) —
  2.205 nomes de coluna já catalogados lá.
- **Scripts**: `engines/dragonage/script/function_tables.h` traz **863 funções**
  (ids 0–862) com nome, assinatura e defaults. É a tabela que falta para a VM;
  o decoder NCS deles aceita só `V1.0`.

**Armadilha**: o "FNV" do xoreos é **FNV-1**, não FNV-1a
(`hash = hash*prime ^ byte`). Comparar os hashes deles com os nossos digests
FNV-1a nunca bate — usar só como conferência de nomes, nunca de digest.

## nwnxee/unified

Não é decompilação: é a plataforma de plugins do NWN:EE sobre **layouts de classe
feitos à mão** (`NWNXLib/API/API/*.hpp`, 325 headers) + documentação de
comportamento (`Plugins/*/README.md`, 364 hooks `NWNX_ON_*`). Mesma linhagem Aurora,
mas build de 2002–2018 — os *bytes* não transferem, as **semânticas** sim.

Contratos que valem copiar conceitualmente:

1. **Identidade de objeto**: `OBJECT_INVALID = 0x7F000000`, ids de criatura em
   `0x7F000001..0x7FFFFFFF`, não-criaturas em `0..0x7EFFFFFF`; sem RTTI — tag de tipo
   + downcasts virtuais (`AsNWSObject`, `AsNWSCreature`); tabela de ponteiros
   indexada por id com contadores de reciclagem.
2. **Contexto de evento é estado do objeto**, não argumento: `LastAttacker`,
   `LastDamager`, `LastSpeaker` etc. ficam no objeto e o script os lê.
3. **VM**: pilha com tag de tipo (`0x03` int, `0x04` float, `0x05` string, `0x06`
   object, `0x10–0x19` estruturas); estruturas do engine são **opacas** para a VM
   (create/destroy/copy por id numérico); comandos por tabela densa
   `(commandId, nParameters)`; **8 contextos aninhados**, pilha de IP de **128**,
   orçamento de instruções por execução; erros são **strrefs negativos** da TLK.
   Um script suspenso é serializável (nome, IP, pilha, objeto dono).
4. **Fila de ações**: nó genérico com `actionId` + **12 pares (tipo, valor)** + id de
   grupo + flag interrompível; grupos permitem interromper uma sequência atomicamente.
5. **Efeitos são dados**: tipo, subtipo **bit-packed** (bits 0–2 duração, 3–5
   potência/classe), expiração absoluta (`calendarDay`+`timeOfDay`), criador, spell,
   nível, payload genérico; aplicar/remover por duas tabelas paralelas indexadas por
   tipo; persistidos em GFF (com a assimetria conhecida: efeito `EQUIPPED` não vai
   para o TURD e é re-derivado dos itens equipados).
6. **Relógio**: tempo é (dia do calendário, hora do dia) **inteiro**, não wall clock;
   eventos agendados em fila única delta/absoluta, persistida em GFF; dia/noite é
   máquina de estados por área; pausa é troca de timer, não flag.
7. **Área**: **mundo de colisão estático à parte** (structure-of-arrays: faixas de
   vértices, faixas de índices, AABBs) — consultas de andabilidade por interseção de
   segmento, independentes do A*. Pathfinding em **dois níveis** (grafo inter-células
   + A* intra-célula), **fatiado no tempo e retomável** (`PlotPath(..., nTimeSlice)`,
   cursor `CNWGridSearchPath`), caminho suavizado em pós-processamento, criaturas
   como obstáculos **moles** (empurrar), não geometria.
8. **Recursos**: chave é o par **(nome, tipo)**; proveniência é `RESID{source, fileId,
   tableId, itemId}`; tabelas em ordem de prioridade **primeiro que casa vence**, com
   override acima de tudo; cache com demand/release sob orçamento de memória.
9. **Save**: lista fixa de sub-estruturas nomeadas (`ObjectState`, `ActionQueue`,
   `VarTable`, `EffectList`, `ListenData`, `VisualTransform`, `MaterialOverrides`) —
   serve de checklist para não perder estado de IA no save.

O que **não** transfere: regras de D&D (rounds de 6 s, tabelas de classe/talento),
ids de comando da VM do NWN, tilesets, KEY/BIF/hak, separação ARE+GIT e os 22 slots
de script de módulo.

Pontos a **verificar** no DAO antes de assumir: convenção `0x7F000000`, ordem do enum
de tipos de objeto, empacotamento `0x7`/`0x38` de efeito, limites 8/128 da VM.

## fnv_decomp (estratégia)

CC0, 2.989 unidades de tradução; `build/units.json` (26 MB) é a receita que amarra
cada unidade a compilador, flags e funções (endereço, tamanho, símbolo, EH, literais).
Placar fechado: "70.611 of 70.611 in scope, 11.537.067 of 11.537.067 bytes", com a
lista de exclusões escrita.

Práticas que adaptamos (e o nosso equivalente):

| Prática do fnv_decomp | No nosso port |
|---|---|
| Receita por unidade com invariantes válidos por máquina (`units.json`, flags de lista fechada) | Manifesto por leitor (`oracle/manifest.json`): arquivo, amostra do corpus, digest FNV-1a, contagens, ordem, campos congelados |
| Gate binário: bytes idênticos no endereço original, sem julgamento | Gate de digest: saída C++ **idêntica** à do oráculo Python na amostra congelada; nada de "parece certo" |
| `plan` → `shard` → `report` (conjunto afetado por grafo de includes, shards paralelos, resultado com SHA de base) | Mesmo trio para leitores: diff → quais leitores amostras precisam re-digestar → executar em paralelo → veredito único |
| Progresso com denominador defendido (`funções/bytes`, exclusões escritas) | Tabela por subsistema/format com `artefatos feitos/total` e `bytes feitos/total`; exclusões = regras duras (V2.2 DLC, CEG, instaladores) |
| `staging/` para implementar antes de decidir arquitetura | Camada `provisional/` por família de formato, com dívida no caminho e script gerador nomeado |
| Ambigüidade como eixo nomeado (`_ob1_variant`, `_rtm_variant`), nunca palpite | Leitor parametrizado por eixo (versão/endianness/variante DLC) e o valor que reproduz o digest **é** o achado |
| Proveniência com vocabulário fechado e revogável (`// src: TAG 0xADDR`, `GUESS(confidence: low)`) | `// ev: EXE_BYTES | ORACLE_DIGEST | DOC | COMMUNITY_NAME | GUESS(c)` por campo; nome `GUESS` nunca entra em API/schema público |
| Confiança medida com holdout e rebaixamento em discordância | Amostra de corpus não usada no desenvolvimento; divergência entre oráculo/observação rebaixa, não escolhe vencedor |
| Registro "por que não" + riscos conhecidos, com contagens | Duas tabelas no `PROJECT_STATE` (não modelado e por quê; riscos com raio de dano) |
| Regras legais como teste, não prosa (allow-list por SHA, CI rejeitando binários) | Teste que verifica o install não modificado (stat/digest antes/depois), scan pré-commit/CI rejeitando assets/binários/saves no repo, corpus como hashes + contagens |
| Escape hatch auditado para o que o check não prova | Registro de "fatos verificados": fato, evidência, verificador, data, baseline do oráculo; invalidado quando o baseline muda |

**A ressalva que decide a adaptação**: o gate do fnv_decomp é barato porque o alvo é
um binário fixo. Nós não temos binário fixo — então o "binário" é **o nosso oráculo
Python congelado**, e fabricá-lo é o primeiro milestone: manifesto de corpus
(amostra → hash), conjunto de digests de base e **uma execução ponta a ponta validada
à mão** contra o install somente-leitura. Depois disso §2–§3 valem sem mudança.
Pular esse passo degrada tudo para "roda os testes e olha o diff", que é exatamente
o que o gate foi feito para eliminar.

## O que muda no plano

1. **Física deixa de ser bloqueio.** `.phy` vira leitor (GFF4 + formas + payload
   PhysX por forma, tipo 4). Isso habilita colisão real (chão, degraus, paredes) e
   tira o modo `walk` da dependência exclusiva do grid de navegação.
2. **Materiais passam a ser por semântica.** Ler a semântica do `.mao` e aplicar
   `punchthrough`/`hair`/`transparent`/`LowLOD` como regras do engine, substituindo
   as heurísticas por nome (inclusive o filtro `--interior`).
3. **Culling por semântica**, não global: `opaque`/`punchthrough` de duas faces
   conforme o engine declara. É a correção certa para a cintilação de piso
   (faces internas de slabs empilhados) sem apagar o piso.
4. **Script VM entra no roadmap** com tabela de opcodes verificada, começando por
   `WaitFor`/`WaitUntil`/arrays (extensões DAO) que um VM de NWScript padrão não tem.
5. **Gameplay por modos** (`Explore` primeiro), em vez de um loop de câmera livre.
6. **Precedência de recursos resolvida por dado de engine**: `/patch` é
   `0x40000000 | número do patch` e `/override` é `0x40000000 | (patch + 499)` —
   não existe "prioridade 150 empatada". O defeito aberto (7.795 nomes que mudariam
   de vencedor) deve ser re-medido contra essa regra antes de qualquer mudança de
   ordenação.
7. **VM cedo, não depois**: as 863 assinaturas de função do xoreos
   (`function_tables.h`) + a tabela de opcodes do DAODecomp dão um VM implementável
   ponta a ponta; o decoder NCS é `V1.0` com cabeçalho `NCS Vx.y`.
8. **Infraestrutura de verificação antes do próximo leitor** (adaptação do
   fnv_decomp): manifesto de corpus + conjunto de digests de base + uma execução
   ponta a ponta validada à mão, e **progresso com denominador** por subsistema
   (artefatos e bytes). Sem isso o gate continua sendo "rodar pytest e olhar".
9. **Contratos de gameplay do nwnxee** (identidade de objeto, contexto de evento
   como estado, fila de ações de 12 slots, efeitos como dados, tempo inteiro
   calendário/hora, colisão estática separada do A*, pathfinding fatiado e
   retomável) entram como desenho quando o `GameModeExplore` começar — com a lista
   explícita de pontos a verificar no DAO, não assumidos.
