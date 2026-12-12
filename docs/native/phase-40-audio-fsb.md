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

## Limites e próximo passo

- Decodifica **só a tabela**: nenhum sample é decodificado nem tocado.
- `.fev` (eventos FMOD) ainda não; `.bik` (vídeo) ainda não.
- O caminho de reprodução precisa de decodificador (MP3 e IMA ADPCM) e de mistura;
  `ffmpeg` no sistema já decodifica ambos, e o xoreos tem as implementações.
