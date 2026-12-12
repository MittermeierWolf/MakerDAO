# Fase 40 — Áudio: arquivos soltos e bancos FSB

Primeira fatia de áudio do port: encontrar e ler os bancos de som do jogo. Não há
playback ainda — o que existe é a **tabela de amostras** decodificada e validada
byte a byte nos dois lados.

## Por que isto era necessário

A mídia do jogo **não está dentro de containers**. Medido no install:

| Extensão | No disco | No índice de containers |
|---|---|---|
| `.fsb` | 2.449 | 0 |
| `.fev` | 2.417 | 0 |
| `.bik` | 57 | 0 |

O resolvedor só indexava ERF/RIM, então qualquer ferramenta que pedisse `x.fsb`
recebia "não encontrado" mesmo com o arquivo ali. `src/dao_port/loose_files.py`
resolve isso: índice preguiçoso, caminhamento somente leitura, comparação
caso-insensível por componente de caminho, e resolução por nome-base com aviso
quando há ambiguidade (o motor tem sua própria ordem de camadas, que este índice
não modela). Integrado ao `ResourceManager` como `loose`, `read_loose()`,
`find_loose()` e `list_loose_extension()`.

## Formato FSB4

```
'FSB4'                     tag (literal big-endian)
u32 le sampleCount
u32 le sampleInfoSize      tamanho da tabela
u32 le sampleDataSize
u32 le version             (0x00040000 nos bancos do jogo)
u32 le headerFlags         bit 1 = "simple info"
24 bytes                   desconhecido
--- offset 0x30 ---
registros de amostra, depois os dados
```

Registro completo = 80 bytes: `u16 recordSize`, nome ASCII de 30 bytes, `u32 length`,
`u32 size`, `u32 loopStart`, `u32 loopEnd`, `u32 flags`, `i32 frequency`, `u16 volume`,
`i16 pan`, `u16 priority`, `u16 channels`, `f32 minDistance`, `f32 maxDistance`,
`i32 varianceFrequency`, `u16 varianceVolume`, `i16 variancePan`.

Duas armadilhas que custaram uma rodada cada:

- **`recordSize` conta o registro inteiro**, incluindo os próprios 2 bytes de tamanho.
  Avançar `2 + recordSize` desalinha a tabela e o próximo registro lê lixo (o sintoma
  foi "sample 42 declares a 0-byte record"; o cursor já estava no meio de um blob de
  áudio).
- **`channels` está em `+60`, não `+58`**: a ordem depois da frequência é
  volume, pan, priority, channels. Ler em `+58` devolve `priority`, e o campo entra
  errado no digest sem quebrar a contagem — só a paridade C++×Python acusou.

Códigos de amostra: `0x200` = MP3, `0x400000` = IMA ADPCM. Nos 2.449 bancos só esses
dois aparecem.

## Validação

`src/dao_port/fsb.py` (oráculo) e `native/src/audio/fsb.cpp` + `native/tools/dao-fsb-scan.cpp`
(runtime) decodificam a tabela e projetam os mesmos bytes canônicos (contagem, versão,
flags do header e, por amostra: nome, length, size, flags, offset, frequência, canais,
loop) sob FNV-1a 64.

Varredura completa do install:

```
banks 2449   samples 103439   failed 0
codecs {'mp3': 86600, 'ima_adpcm': 16839}
digest ec84b140fbdc2fd7
```

`native/tools/compare_fsb_scan.py` emite exatamente as mesmas linhas;
`diff` entre as duas saídas: **0 linhas**.

## Origem do conhecimento

O layout veio de xoreos `src/sound/fmodsamplebank.cpp` (GPLv3, commit `6774724`),
reimplementado aqui; o projeto é GPLv3 e o componente está registrado em
`THIRD_PARTY.md`. O texto acima é a nossa leitura, confirmada contra os arquivos.

## Eventos (`.fev`)

Um `.fev` diz quais wave banks um módulo usa e agrupa os eventos. Decodificado e
validado até a árvore de categorias:

```
'FEV1' (big-endian) + 12 bytes + string bankName + u32 numWaveBanks
  por banco: u32 maxStreams, u32 streamingType, string nome
árvore de categorias: string nome, f32 volume, f32 pitch, 8 bytes, u32 subcategorias
```

Varredura completa: `files 2417 categories 13859 failed 0`, digest
`97985aba486a4dab`, `diff` Python×C++ = **0 linhas**. Dos 2.461 wave banks citados,
2.450 resolvem para um `.fsb` do install; os 11 restantes são barramentos lógicos
(`master_reverb`, `audio_categories`, `conv_TEMPLATE_SOUND_BANK_NAME`) e um banco
que não vem nesta edição (`pre440cs_ogre_bank01`) — não são erro de parsing.

**Eventos: estrutura dos objetos não decodificada** (fora a tabela abaixo). Aplicar o
layout do FEV1 (xoreos) ao que vem depois da árvore de categorias faz o cursor
passar 2–6 bytes do fim de *todos* os arquivos, e o primeiro evento diverge com
`mode == 0`. O rabo de um `.fev` de voz mostra pares nome-de-wave ↔ nome-de-evento
(`416700_m.wav` ↔ `kcc000_dog`), então a ligação existe e é recuperável — mas exige
derivação própria, não layout herdado. `unparsed_bytes` expõe quanto ficou sem ler
em cada arquivo, e a projeção do digest **não** inclui bytes não verificados.

## Amostra → banco (derivado dos arquivos, verificado contra o banco)

**Correção**: a tabela final do `.fev` não liga amostra a evento; o segundo campo é
o **nome do wave bank** daquela amostra. Confirmado num `.fev` com dois bancos
(`glo_prc_kcc.fev`: bancos `glo_prc_kcc` e `glo_prc_kcc_strm`, e a tabela traz
`glo_prc_kcc_strm` nos registros). O elo evento→amostra vive na seção de eventos,
que continua sem decodificação.

O `.fev` guarda uma tabela final que liga cada amostra ao seu banco.
Estrutura, medida nos arquivos:

```
u32 0
u32 count
u32 0
u32 volume padrão (100)
por registro: string wave, string evento, u32 índice da amostra,
              u32 duração em ms, u32 0, u32 volume
```

Como não há um header estável entre arquivos, a tabela é **localizada por conteúdo e
validada contra o `.fsb`**: só é aceita quando cada nome de wave casa com o banco
declarado **e** o índice do registro aponta exatamente para a amostra de mesmo
nome. Um acerto por coincidência não satisfaz as duas condições ao mesmo tempo.

Verificação nos 2.417 `.fev` do install:

```
tabelas verificadas 2314 (95,7%)   entradas 45054
sem banco de amostras 12           não verificadas 69 (2,9%)
```

Os 69 restantes são quase todos variantes de idioma de VO (`pl-pl`, `ru-ru`) cujo
banco tem nomes divergentes do que o `.fev` cita — ficam sem tabela em vez de
serem adivinhados.

**A paridade C++×Python corrigiu a regra de aceitação.** Na primeira versão o
oráculo aceitava uma tabela **parcialmente** parseada (parava no primeiro registro
inválido e validava o que tinha): 2.336 tabelas, 22 a mais, com contagens
divergentes das do runtime (`glo_fly_bf.fev`: 5 contra 8 registros). Exigir que o
parse consuma exatamente `count` registros derrubou para 2.314 nos dois lados e
deixou `diff` em **0 linhas** — um parse parcial é candidato errado, não tabela
curta. Números finais:

```
bancos 2314 (95,7%)   entradas 45054   diff python×C++ 0 linhas
``` Numa amostra conferida à mão (`kcc000_dog.fev`), os 10 registros
usam os índices 0–9 numa permutação completa e `duration_ms` bate com
`length / frequency` dentro do atraso do encoder MP3 (ex.: 4.231 ms medidos contra
4.272 ms de 102.528 amostras a 24 kHz), por isso a duração fica marcada como
**inferida**, não provada.

## Decodificação IMA ADPCM

16.839 das ~103 mil amostras usam IMA ADPCM (o resto é MP3). O payload é MS-IMA
cru: blocos de 36 bytes por canal — header de 4 bytes (preditor int16, índice de
passo, 1 byte reservado) e 64 nibbles por bloco, nibble baixo primeiro; dados
intercalados em grupos de 4 bytes por canal.

Implementado em `src/dao_port/adpcm.py` (oráculo) e `native/src/audio/adpcm.cpp`
(runtime), com testes unitários dos dois lados usando blocos com saída derivável à
mão (`native/tests/adpcm_tests.cpp`, `tests/test_adpcm.py`).

**`length` do banco conta FRAMES, não amostras intercaladas.** Num bloco estéreo de
72 bytes saem 128 amostras = 64 frames; o campo declara 64 por bloco. Comparar
`len(pcm)` direto com `length` acusa erro em todo sample estéreo — o correto é
`len(pcm) // channels == length`.

Três defeitos encontrados, todos por verificação e não por leitura:

1. **O oráculo não gravava o preditor de volta** (`predictors[channel] = predictor`
   ausente): cada nibble partia do seed do bloco e a saída ficava constante
   (`0x11` repetido dava `1,1,1,1…` em vez de `1,2,3,4…`).
2. **Amostras por bloco dividiam pelo número de canais**, cortando metade do áudio
   estéreo (528.000 amostras em vez de 1.056.000).
3. **Comparação de `length` sem dividir por canais**, que acusava todo sample
   estéreo como inválido.

Verificação completa (lado C++, rápido):

```
samples 16839   pcm 1461655104   mismatched 0
```

`mismatched 0` aqui significa que os frames decodificados batem com o `length`
declarado em **todos** os 16.839 samples. A paridade Python×C++ roda sobre amostras **estratificadas por banco**
(`--stride`): 484 samples de 98 bancos, 26.009.600 samples de PCM, 12 s no oráculo,
`diff` = **0 linhas**. O laço por nibble foi reescrito com as tabelas em locais e
duas nibbles desenroladas (mesmo resultado, ~3× mais rápido), porque a primeira
versão era lenta demais para varrer o corpus.

Escuta: `dao_port.adpcm --export <bank.fsb> <índice|nome> <saida.wav>` escreve WAV
s16. Conferido com `ffprobe`/`volumedetect`: mono 8 kHz 1,584 s (média −23,6 dB,
pico −10,8 dB) e estéreo 32 kHz 16,5 s (média −16,2 dB, pico −0,2 dB) — áudio real,
não silêncio.

## Objetos de som do `ARE` → famílias de amostras

O `SoundList` do `ARE` não traz nome de recurso: traz um caminho lógico de evento
(``global_amb_glo/sea_lakeside/3d_placeables/3d_areaeffect/amb_wallcrk_sgl``). O
motor casa esse caminho na árvore de eventos do `.fev`; as amostras por trás dele
são as entradas do `.fsb` com o mesmo nome-base, em **variantes numeradas**
(`amb_wallcrk1_sgl` … `amb_wallcrk4_sgl`).

`src/dao_port/sounds.py` resolve o que é verificável hoje: normaliza o nome
removendo só os **números de variante** (dígitos colados a uma letra e seguidos de
`_` ou fim — `amb_wallcrk1_sgl` → `amb_wallcrk_sgl`), preservando os dígitos que
fazem parte do nome (linhas de voz são `416698_m`).

Corpus (303 áreas, índice de 70.052 famílias em 2.449 bancos):

```
sound objects 5442   ativos 5313   resolvidos 4713 (86,6%)   não resolvidos 729
variantes 310.967    codecs {'ima_adpcm': 310961, 'mp3': 6}
```

Os 729 restantes não são erro de parsing: o nome do evento não coincide com o da
amostra (`amb_medfire_wnd_lp` vs `amb_ext_medfire1_lp`), então a ligação depende da
seção de eventos do `.fev`. Os mais frequentes: `amb_medfire_wnd_lp` (99),
`amb_ext_treemv_sgl` (53), `sfx_flies` (48), `amb_vent_lp` (47).

## Por que o elo evento → amostra para em 86,6 %

O motor **não lê o `.fev`**: `src/Audio/CContent_FMOD.cpp` do DAODecomp entrega o
arquivo ao `FMOD::EventSystem` (`g_fmodEventSystem`), e a árvore de eventos é o
formato compilado do FMOD Ex, não um formato da BioWare. Ou seja: decodificar a
seção de eventos equivale a reimplementar o compilador de projetos do FMOD, não a
um leitor de formato do jogo.

Tentativas medidas antes de concluir isso:

- layout do FEV1 do xoreos: passa 2–6 bytes do fim de todos os arquivos e o primeiro
  evento lê `mode == 0`;
- variante com um **GUID de 16 bytes** depois do nome do evento (a hipótese que
  parecia certa pelos bytes): chega mais longe, mas desalinha em ~457–498 em ambos
  os arquivos testados, sempre ao ler um comprimento de string absurdo;
- somar as ondas declaradas nas tabelas dos `.fev` (37.337 caminhos) ao índice de
  famílias: **não muda a cobertura** (4.713/729 antes e depois) — os nomes de evento
  simplesmente não são os nomes de onda (`amb_medfire_wnd_lp` vs
  `amb_ext_medfire1_lp` / `area_load_sound/…`).

Conclusão honesta: os 4.713 objetos resolvidos são o teto do que o nome permite; os
729 restantes exigiriam o mapeamento interno do FMOD. Fica registrado com números em
vez de virar uma busca aberta.

## Limites e próximo passo

- Decodifica **só a tabela**: nenhum sample é decodificado nem tocado.
- `.fev`: header/banks/categorias sim; eventos ainda não (ver acima).
- `.bik` (vídeo) ainda não.
- O caminho de reprodução precisa de decodificador (MP3 e IMA ADPCM) e de mistura;
  `ffmpeg` no sistema já decodifica ambos, e o xoreos tem as implementações.
