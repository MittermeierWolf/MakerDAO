# Fase 30 — Montagem de corpo humanoide (partes)

## Fato observado

Linhas humanoides de `apr_base.gda` (`Human`, `Dwarf`, …) têm `10010` vazio:
não existe malha única. O corpo é base + uma malha por peça equipada.

Cadeia verificada em `gen00fl_leliana.utc` (Gender 2) e `gen00fl_oghren.utc`:

1. `Equip_ItemList[].TemplateResRef` — ex.: `gen_im_cth_cha_a00`,
   `gen_im_arm_bot_lgt_ltr`.
2. `.uti`: `BaseItem` (38 clothing, 1 boots light, 32 gloves …) e
   `ModelVariation` (14, 9 …).
3. Tabela de variação: `ModelVariation` → `(slot, code, suffix)` nas colunas
   `10007`/`10008`/`10009` (nome da linha em `10006`).
   `clothing_variation` linha 14 = `Robe, Chantry` → `rob`/`cha`/`a`.
4. Malha: `<hm|hf>_<slot>_<code><suffix>_<n>.mmh`, `n ∈ {0,2,3}`.
   `rob`+`cha`+`a` → `hf_rob_chaa_{0,2,3}.mmh`;
   `boo`+`lgt`+`a` → `hf_boo_lgta_{0,2,3}.mmh`.

`bodyparts.gda` é a tabela de slots (`0 Torso arm`, `1 Head hed`, `3 Helmet hlm`,
`4 Gloves glv`, `5 Boots boo`, …), não a lista de peças.

## Escolha da tabela

A tabela sai do próprio tag do item (`gen_im_arm_bot_lgt_ltr`):
`arm` + slot (`bot`) + qualidade (`lgt`) → `boots_light_variation.gda`.
`cth` → `clothing_variation.gda`. A qualidade pedida é tentada primeiro e as
outras qualidades da mesma família depois (tolerância a tags fora do padrão).

## Resultado

- `src/dao_port/body_parts.py`: `VariationTables` (cache por tabela),
  `table_candidates()`, `assemble_equipment()`; `ActorBinding.parts`.
- Leliana: 2 peças / 6 malhas (`hf_rob_chaa`, `hf_boo_lgta`).
  Oghren: 3 peças / 9 malhas (`hm_boo_hvyd`, `hm_arm_hvyd`, `hm_glv_hvyd`).
- Varredura de 120 `.cut`: **318 atores `part-model` montados, 4.503 malhas**
  (2.073 só de equipamento; o resto vem de cabeça e peças nuas).

## Base, cabeça e slots descobertos

- **Cabeça**: a linha `apr_base` traz `10050` (`HED_DCPa`); a malha é
  `{hm|hf}_hed_` + `dcp` + `a` → `hf_hed_dcpa_{0,2,3}.mmh`. Verificado em
  Leliana e Oghren.
- **Corpo base (nude)**: `naked_variation.gda` tem 3 linhas (`arm`/`glv`/`boo`,
  código `nud`, sufixo `a`) → `hf_arm_nuda`, `hf_glv_nuda`, `hf_boo_nuda`. A
  montagem preenche com a peça nua **somente** o slot sem peça equipada.
- **Cabelo**: não resolvido. `HeadMorph` aponta para um `.mor`, que só carrega
  o morph facial (nome, expressões, barba) — não há id de cabelo no `.utc`.
  `human_hair.gda`/`elf_hair.gda`/`dwarf_hair.gda` existem, mas a chave vem do
  personagem salvo/chargen, desconhecida aqui.

## Incertezas registradas

- Cabelo e morph facial não entram; um ator fica com cabeça base sem cabelo.
- A ordem de fallback entre qualidades é inferência; nos casos testados a
  tabela da qualidade declarada acerta.
- O porte nativo (`dao::world::VariationTables`, `assemble_body`) existe e o
  digest inclui as partes (item, tabela, slot/código/sufixo, malhas), então a
  paridade cobre a montagem inteira.


## Porte nativo

`dao::world::body_parts` espelha o oráculo: `VariationTables` (cache),
`table_candidates`, `head_variation`, `assemble_equipment`, `assemble_body`,
`gender_code`. `ActorBinding.parts` alimenta o digest FNV-1a64 depois das malhas
diretas, e `dao-actors` monta as partes por padrão. `compare_actors.py` sobre o
corpus completo: **3156 `.cut`, 0 divergências** (com as partes no digest).

## Renderização das partes

`dao-view --assemble` carrega várias malhas e as funde **sem normalizar** (o
`combine` do viewer centraliza e escala cada modelo, o que separaria as peças).
Os esqueletos das partes são Y-up; a câmera do viewer é Z-up, então o modo
`--assemble` rotaciona -90° em X.

Verificado: Leliana montada (robe, botas, braços, mãos, cinto) aparece **em pé**
e coerente — 9.983 vértices / 14.012 triângulos. A **cabeça** não aparece na
posição certa: a malha `hf_hed_dcpa_0` existe, mas é autorada relativa ao osso
`hed`, então a fusão crua (sem a transformação de bind do osso) a deixa fora do
lugar. O próximo passo é aplicar a transformação de bind por osso antes de
fundir.

## Correção (fase 34): o merge de bind está certo

A hipótese de que a cabeça estava "fora de lugar" porque foi autorada relativa ao
osso `hed` (e por isso o merge cru a deslocaria) **está errada**. Medição: as
quatro malhas de Leliana (`hf_rob_chaa_0`, `hf_hed_dcpa_0`, `hf_boo_lgta_0`) têm
o **mesmo esqueleto** — 104 ossos, 133 nós, e `Root`/`Neck` com translações de
repouso idênticas (`Root (0, 0.007, 1.027)`, `Neck (0.096, 0, -0.005)`).
Ou seja, mesclar as partes em bind pose é correto; nada precisa ser
reposicionado por osso.

O `hf_hed_dcpa_0` renderizado com o corpo aparece como um **coto de pescoço**
cilíndrico e sem rosto, encaixado no colarinho — não é um erro de transformação,
é o próprio asset (`HED_DCPa`, sub-mesh `HF_HED_DCP_NeckM1`). Portanto a leitura
da fase 30 continua de pé: o campo `10050` de `apr_base.gda` aponta para um
asset de decapitação, e o modelo do ator vivo vem de outro lugar (hipótese em
aberto: a família `uh_*`).

## Cabeças: correção (fase 35) — `cn_hed_*` são cabeças de criatura, não humanas

**Correção de uma conclusão errada nesta mesma fase.** A varredura encontrou 108
cabeças `cn_hed_<código>_{0,2,3}` com ossos de rosto (`jaw`, `left_brow_in`,
`left_eyelid`, 133 nós) e eu as tratei como "biblioteca de cabeças". Não são:
os códigos nomeiam **criaturas e NPCs específicos**. `cn_hed_adma_0`, que eu
renderizei sobre o corpo de Leliana, é a cabeça do **Archdemon** (`ADM`), o chefe
final — confirmado pelo usuário, não por mim. Encaixar no esqueleto não prova
nada: todas essas cabeças compartilham o rig humanoide, então qualquer uma
"assenta" em qualquer corpo.

Outros códigos seguem o mesmo padrão (`OGR` = Oghren/ogro, `DGL`/`DHL` =
genlock/hurlock, `SKL` = esqueleto, `WER` = werewolf, `REV` = revenant, …).

## Onde está a cabeça humana? RESOLVIDO (fase 35): `.mop` + UHM/UEM/ULM/HAR

`packages/core/data/misc.erf` traz **`chargenmorphcfg.xml`**, que lista as
cabeças de personagem jogável por raça/sexo como **`.mop`**:

```xml
<human_female>
  <resource name="HF_CPS_P01.mop"/> ... <resource name="HF_PCC_B01.mop"/>
</human_female>
```

São **84 `.mop`** em `packages/core/data/chargen.rim`, versão **GFF V4.0, tipo
`MOP `, V1.0`**. Estrutura decodificada de `hf_cps_p01.mop`:

| campo | conteúdo |
|---|---|
| `23008` (str) | nome do preset (`hf_cps_p01`) |
| `23000` (list) | **malhas da cabeça**: `HF_UHM_BASa_0` (face), `hf_uem_basa_0` (olhos), `hf_har_ha3a_0` (cabelo), `hf_ulm_basa_0` (cílios) |
| `23001` (list) | **texturas**: `t1_skn_001` (pele), `t3_eye_lbl`, `t3_har_bln`, `t1_mue_bl1`, `t1_mub_ro2` … |
| `23014` (structs) | sliders: `23009` nome, `23010` tipo, `23011` int, `23012` float |
| `23015` (structs, 78) | sliders com **cor/valor `vec4`** (`23013`) |
| `23018` (structs) | nome + float (valores escalares) |
| `23022` (structs) | três strings (referências de cor/olho/cabelo) |

As malhas citadas existem e são legíveis (`V2.0`), 27 variantes `*_uhm_*`
(raça × sexo × `_0/_2/_3`):

```
hf_uhm_basa_0 -> hf_uhm_bas_0.msh   sub-mesh HF_UHM_BAS_FaceM1   (face)
hf_uem_basa_0 -> hf_uem_bas_0.msh   sub-mesh HF_UEM_BAS_EyesM1   (olhos)
hf_ulm_basa_0 -> hf_ulm_bas_0.msh   sub-mesh HF_ULM_BAS_LashesM1 (cílios)
hf_har_ha3a_0 -> hf_har_ha3_0.msh   sub-mesh HF_HAR_HA3_HairM1/2 (cabelo)
```

Renderizado `hf_rob_chaa_0` + UHM + UEM + ULM + HAR: aparece uma cabeça humana
assentada no corpo. Dois detalhes medidos depois:

- a **face tem textura** (`uh_hed_fema` → `uh_hed_fema_0d.dds`, pele, lábios,
  sobrancelha), então o material não precisa do preset para a pele;
- o que deixava a cabeça branca era o **cabelo**: `pn_har_all` declara
  `<Material Name="HairAlpha.mat">` e usa `mml_tPackedTexture` + `mml_tTintMask`
  (sem `mml_tDiffuse`), e nós desenhávamos o cabelo **sem alpha test** — uma
  casca branca opaca cobrindo o rosto.

**Correção**: eu havia incluído o `*_hed_dcp_*` na composição ("base do
pescoço/crânio") — está errado, é o adorno de decapitação e aparecia como coto
por cima do rosto. A cabeça viva é **UHM + UEM + ULM (+ HAR escolhido pelo
personagem)** e o `10050` fica fora. Render de conferência sem o `hed_dcp`:
cabeça normal assentada no colarinho, sem coto nem sangue.

Regra implementada: material com `alpha` no nome da declaração
(`HairAlpha.mat`) ou semântica `Eyelash` liga `alpha_test` por sub-mesh no
viewer; `dao-view --yaw` permite olhar de frente. Resultado: rosto visível com
pele, cabelo recortado (mas ainda **branco** — a cor vem do tint, não da difusa,
e isso segue pendente).

Resposta à pergunta "como funciona para o jogador?": a cabeça do personagem
jogável **não** é uma malha única nem a `cn_hed_*` — é a composição
UHM (face) + UEM (olhos) + ULM (cílios) + HAR (cabelo), escolhida por um preset
`.mop` por raça/sexo, com os sliders do editor de personagem guardados nos
campos `23014`/`23015`/`23018` do mesmo `.mop` (ou no save, no caso do jogador).
NPCs de cutscene usam cabeças **pré-cozidas** (`cn_hed_*`), e o coto de
decapitação é `*_hed_dcp_*`.

## Varredura que descartou as alternativas

- **988** malhas com prefixo humano (`hf_`/`hm_`): as **únicas** com geometria
  de cabeça são as 6 `*_hed_dcp_*` — o coto de decapitação.
- **330** malhas `*_har_*` são **cabelo** (sub-mesh `HF_HAR_HA1_HairM1`), não
  cabeça; boa parte delas só existe em containers protegidos V2.2.
- **170** malhas `uh_*` são peças de morfologia facial (`nos`, `mth`, `ear`,
  `tee`, `jaw`, `chm`/`cem`/`cdf`/`cdm`/`chk`/`cef`/`chf`), ou seja o sistema de
  customização, não uma cabeça completa.

Conclusão atual: a cabeça humana **não** é uma malha única legível — ela vem da
composição de `uh_*` sobre uma base que não aparece com esse nome (possivelmente
protegida em V2.2) ou de dados de `.mor`. Isso continua **não resolvido**; o que
está resolvido é que `cn_hed_*` não é o caminho.

## Nota anterior (mantida só como registro do erro)



Varrendo todas as `.mmh` candidatas e inspecionando o esqueleto, existem **108
cabeças** `cn_hed_<código>_{0,2,3}` com ossos de rosto (`jaw`, `left_brow_in`,
`left_eyelid`, …) e 133 nós — o mesmo esqueleto dos corpos. Exemplos dos códigos:
`adma`/`admb` (adulto), `ogra` (ogro), `dgla`/`dhla` (genlock/hurlock),
`sklaa`/`sklfa`/`sklsa` (esqueletos), `graa`, `hdga`, `wera`, `wsva`, `snga`,
`corda`/`corea`/`corsa`, `glk1a`..`glk3a`, `hlk1a`..`hlk3a`.

Verificação de encaixe: `hf_rob_chaa_0` + `cn_hed_adma_0` montados em bind pose
produzem um corpo com **cabeça (cabelo e face) assentada entre os ombros**, sem
deslocamento — coerente com o esqueleto compartilhado de 104 ossos.

Conclusão: o campo `10050` (`HED_DCPa`) de `apr_base.gda` **não** é a cabeça do
ator vivo; a cabeça vem da família `cn_hed_*`, escolhida pelo arquétipo/personagem
(provavelmente dados de chargen/genética), não pela linha de aparência. Onde
essa escolha é gravada continua desconhecido.

## O `.mor` é a receita da cabeça (fase 35)

Correção da fase 30 ("`.mor` carrega só morph facial"). O `.mor` tem **a mesma
estrutura do `.mop`**: meshes, tints e sliders. `hf_genfl_leliana.mor`
(`MORP V0.1`, `packages/core/data/face.erf`):

```
23000 = [HF_UHM_BASa_0, hf_uem_basa_0, hf_har_hb3a_0, '', '', hf_ulm_basa_0]
23001 = [t1_skn_003, t1_mul_br1, t3_eye_ice, t3_har_org, t1_mue_ro3, t1_mub_re1,
         '', '', '', '', t1_stb_org, t1_stb_org]
23002 = 19 sliders de morph (ex. "Sneer"), com 8013/8024/23004..23006
```

Ou seja: o `.mor` **diz qual cabelo** o ator usa — Leliana é `hf_har_hb3a_0` com
tint `t3_har_org`. Isso fecha a pergunta "onde está o cabelo de cada ator":
está no `.mor` apontado por `Appearance Data.HeadMorph` do `.utc` (e
`HairColor = 0` no mesmo bloco).

Render conferido com `--model hf_har_hb3a_0 --hair-tint t3_har_org`: cabelo
vermelho-acobreado com mechas, rosto com pele — a personagem é reconhecível como
Leliana.

Verificação visual: `--focus-top 1` enquadra a **sub-mesh de rosto pelo nome**
(`*_FaceM1`), não por "topo do modelo" — tentar achar o topo pelo eixo falhou
duas vezes (enquadrou os pés e depois o tecido), porque o eixo vertical varia
com a montagem. Com o enquadramento por nome a 640×640 os olhos, cílios,
sobrancelhas, nariz, lábios e cabelo ficam legíveis — é a referência para
conferir tints de pele/olho, que antes eram 2–3 pixels.

Consumo no runtime: `dao-view --morph <nome>.mor` lê `23000` (meshes), `23001`
(tints) e aplica o cabelo e a cor automaticamente —
`--model hf_rob_chaa_0 --morph hf_genfl_leliana.mor` produz Leliana com cabelo
vermelho sem passar nada à mão. Tints aplicados por classe de material: cabelo (`hair`, luminância), pele
(declaração de face) e olhos (`eye`), cada um pelo id do `.mor`.

Verificação da cor dos olhos (o caso que parecia impossível no plano aberto):
com `--focus-top 1` a 640×640, comparar antes/depois do tint muda **407
pixels**, todos em `x 299–405 / y 190–218` (a faixa dos olhos), com delta máximo
de 221/255 — e o recorte mostra íris **azul-gelo**, de `t3_eye_ice`
(`14000 = (0.456, 0.530, 0.559)`). Ou seja: dá sim para medir a mudança.

Pele: o slot de cor **não** é o mesmo do cabelo. Em `t1_skn_004.tnt`,
`14000..14005` são brancos e **`14006 = (0.74, 0.56, 0.45)`** é o tom de pele.
Passando o multiplicador a ler `14006` para tints de pele, o close do rosto
muda **31.461 pixels** (x 236–414, y 127–471) e a pele sai em tom quente de
pêssego, sem estourar para laranja. Regra registrada: cabelo/olho → `14000`,
pele → `14006`.

### Shading do cabelo

`pn_har_all` não tem `mml_tDiffuse`: o mapa é `mml_tPackedTexture` e o texel
**não** é cor (multiplicar texel×tint deu magenta). O correto é usar a
**luminância** do texel como detalhe de mecha e a cor do `tint` como matiz
(`DrawItem.tint_luminance`). Com `t1_skn_*`/`t3_har_*` vindo do `.mor`, cor e
detalhe batem.

## Cor de cabelo: `.tnt` (fase 35)

Os ids de textura do preset (`.mop` campo `23001`: `t3_har_bln`, `t1_skn_001`,
`t3_eye_lbl`, …) **não** são DDS: são **`.tnt`** (441 na instalação). Um `.tnt`
é GFF4 tipo `GFF ` com listas de RGBA em `float`:

```
t3_har_bln.tnt (336 bytes)
  14000 = (0.753, 0.710, 0.615, 1.0)   <- cor base (loiro)
  14001 = (0.380, 0.319, 0.243, 1.0)   <- tom escuro
  ...
  14009 = (0.509, 1.000, 0.363, 0.0)
```

Implementado: `DrawItem.tint[4]` (multiplicado no texel pelo backend software),
`load_tint()` no viewer lendo `<id>.tnt` → campo `14000`, e
`dao-view --hair-tint t3_har_bln`. Aplicado apenas a materiais de cabelo
(declaração com `hair`, ex. `HairAlpha.mat`): cabelo sai loiro em vez de branco,
pele intacta. Vulkan ainda não aplica o tint (o caminho software é a referência).

`hair_tints.gda` é resíduo de desenvolvimento (Red/Green/Blue → `.tnt`), não a
tabela de cores.

## Sobrancelhas: geometria separada, seleção desconhecida (fase 35)

Exportando a difusa da face (`uh_hed_fema_0d.dds`, 512×512) e olhando o mapa em
`native/build/scratch/face_tex.bmp`: **não há sobrancelha pintada**. O mapa tem
pele, olhos pintados, nariz, lábios, orelha e dentes; a região da sobrancelha é
pele lisa. Ou seja, a ausência de sobrancelha no render **não** é falha de
textura nem de material.

As sobrancelhas são **malhas** `uh_brw_{01,02,04,05}a_0` (4 arquivos; não existe
`03`), sub-mesh `UH_BRW_01_FaceM1`, material `uh_hed_masa` (`Face.mat`) — o mesmo
material de face masculino, com difusa `uh_hed_masa_0d.dds`, ou seja geometria
extra usando o atlas da face.

Onde o jogo escolhe qual delas: **não localizado**. Não está no `.mor`
(`23000` tem slot vazio, `23001` não tem id de sobrancelha) nem no
`chargenmorphcfg.xml` (que só lista `.mop`). Hipótese: vem da UI de chargen e é
salva no save do jogador; para NPCs pode vir de dados de personagem não lidos
ainda. Não adicionei por conta própria — escolher `01a` sem evidência seria
inventar asset.
