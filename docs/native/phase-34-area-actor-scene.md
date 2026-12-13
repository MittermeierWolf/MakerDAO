# Fase 34 — Cena de atores de uma área (`dao-area-view`)

Primeira ferramenta que junta os três caminhos de dados num só quadro: objetos
colocados de uma área, montagem de corpo humanoide e o backend de render.

## O que faz

1. resolve `<nome>.are` e lê os objetos colocados (`read_area_objects_from_rim`);
2. filtra `kind == "creature"` com `TemplateResRef`;
3. resolve `<template>.utc` → `Appearance Data.Appearance_Type` →
   `apr_base.gda`;
4. se a aparência tem `model`, usa `mesh_names()`; se é humanoide (model vazio),
   `assemble_body` (equipamento + cabeça + slots nus);
5. para cada malha: `<nome>.mmh` → `mesh_name` → `.msh` → `read_render_model`;
6. aplica `placement_matrix` **e** a troca Y-up → Z-up, acumula tudo num único
   `MeshData` e desenha com `SoftwareBackend` (lit, sem textura);
7. enquadra o ator mais próximo do centróide da área e olha para ele
   (`--distance`, padrão 6 unidades ≈ altura de um personagem).

## Medição (`urn200ar_ruined_temple.are`)

```
creatures 79, tried 25, bound 25, part models 23, vertices 279796, triangles 308244
```

- 79 creatures colocados, 25 tentados, **25 resolveram geometria** (23 deles
  são humanoides montados por partes);
- 279.796 vértices / 308.244 triângulos num só buffer — 11k vértices por ator,
  coerente com equipamento + cabeça + slots nus;
- com `--distance 6` o ator central aparece inteiro e ereto (verificado na
  imagem: cultista com elmo, ombreiras, saia de placas, botas);
- `--distance 14` mostra os vizinhos; dois deles aparecem deitados porque são
  criaturas mortas colocadas no chão pela própria área, não por erro de
  transformação.

## Texturas (mesma fase)

Cada sub-mesh traz `RenderSubmesh.material` (ex.: `uh_hed_dcp`). A geometria é
agrupada em **batches por material** e, para cada batch, o `--` agora resolve
`<material>.mao` → `<Texture Name="mml_tDiffuse" ResName=...>` → `.dds` →
`decode_rgba8`, desenhando um `DrawItem` por batch com a textura.

Medição no mesmo recorte: **40 materiais, 40 com difusa resolvida**, e o
cultista central sai com tecido, couro, metal e pele em vez de cinza chapado.
Payload V2.2 continua sendo recusado (retorna sem textura).

## Animação (mesma fase)

`dao-area-view --anim <clipe>.ani --time <t>` deforma cada ator em CPU
(`dao::world::deform` / `deform_normals` sobre `sample_poses` + `node_world_poses`)
antes de acumular a geometria. O caminho funciona de ponta a ponta: o clipe é
lido, o esqueleto é cacheado por malha, a pele é deformada e o quadro muda.

Clipes achados e testados:

- `cs_alistair.*` casam **parte** dos ossos: em `t=20` a diferença contra o bind
  é só 1,11/255 (movimento pequeno).
- **`cs_crowd.*idle*.ani` funciona**: `cs_crowd.idle01.ani` em `t=1,0` (clipe de
  6 s) tira o ator da A-pose — braços caem ao lado do corpo, peso deslocado, um
  pé à frente. Diferença média 1,24/255 no quadro, mas verificada visualmente.
  São 11 clipes `cs_crowd` legíveis, a família de idle humanoide utilizável.
- Os `.ani` humanoides "de verdade" (`hmm1.*`) estão em container protegido V2.2.

`--idle` escolhe **por ator** só a fase (`(hash>>8) % 6000` ms, FNV-1a do `Tag`).
**Correção**: a primeira versão sorteava também entre `cs_crowd.idle01..11`;
o usuário apontou que a pose não parecia idle, e ao inspecionar um ator isolado
`idle01` em `t=1` a pose é humana (braços ao lado do corpo, base afastada) —
os outros clipes da família não foram verificados e podem ser ações de multidão
(comemorar, beber, sentar). Agora só `idle01` é usado automaticamente; fase
varia por ator. Medido contra o quadro em bind: **14.572 pixels mudam** e a
pose lida é idle (braços ao lado do corpo, base afastada), não A-pose.

Portanto o caminho para pose de NPC de área é `--anim cs_crowd.idleNN.ani` ou
`--idle` (padrão por ator),
não o `.cub` (os tags de creature da área **não** aparecem em cutscene: 0
ocorrências em 250 `.cut` amostrados).

## Cabeça por ator a partir do `.mor`

Cada `.utc` traz `Appearance Data.HeadMorph` (ex.: `hm_urn000_cultist_archer`,
sem extensão — é preciso acrescentar `.mor`). O `dao-area-view` lê esse `.mor`
(`23000` meshes, `23001` tints), **substitui** as malhas genéricas de face/olhos/
cílios e aplica os tints por classe de material (cabelo `14000` com luminância,
pele `14006`, olhos `14000`).

Medição no mesmo recorte: 35 materiais, 34 texturizados, **5 tintados** — antes
eram 33 materiais e 0 tintados. Efeito visível: os atores ganham cabelo próprio
e pele; num deles o capuz/elmo esconde o cabelo, o que é esperado.

Cobertura medida: `morphs 6/6` nos 6 atores do recorte, com 103.318 vértices.
**Correção**: eu havia relatado um ator "sem cabeça" num quadro anterior — estava
errado, era o recorte/ângulo; o usuário abriu a imagem e o rosto está lá. Lição
registrada: não afirmar geometria faltando a partir de recorte pequeno; medir
(neste caso o contador de morphs) antes de declarar.

## Pesos de skin por vértice

A geometria acumulada agora carrega `bones[4]`/`weights[4]` por vértice, com os
índices de blend mapeados pelo palette do sub-mesh (`palette_for`) — é o que o
caminho de skinning em GPU consome (`DrawItem.palette`).

Verificação: em bind pose o desenho tem de continuar idêntico. Medido
`area_heads.bmp` (antes) × `area_skin.bmp` (depois), 1000×760: diferença média
**0,0000**. Ou seja, o formato de vértice mudou sem alterar um pixel — a
próxima etapa (paleta de pose por ator) usa exatamente esse dado.

## Correção importante: variantes desenhadas juntas (fase 35)

`Variation.mesh_names()` devolve **todas** as variantes (`_0`, `_2`, `_3`), que são
o mesmo modelo em níveis de detalhe diferentes. O `dao-area-view` desenhava as
três ao mesmo tempo — daí superfícies dobradas ("duas mãos por lado") e
interpenetração. Agora o viewer mantém **uma por base** (a primeira):

- ator `urn110cr_genitivi`: vértices **9.572 → 7.236**, triângulos 12.684 →
  10.476, sem membros dobrados no quadro.
- Era isso, e não `glv` nu, a origem do "duplicado" — a dedupe de `glv` que eu
  havia adicionado foi **revertida** (medida: `hm_arm_nuda_0` não tem mãos, então
  descartar `glv` removia a peça certa).

**Perna × bota (resolvido):** o traje `hm_cth_comc_0` desce até o chão
(y[-12.04,-10.43]) e a bota nua ocupa o mesmo intervalo (y[-12.03,-11.55]) — as
duas eram desenhadas juntas, daí a "perna atravessando". O viewer agora compara
os limites das malhas (`boo` × `rob`/`cth`) e descarta as botas quando o traje
chega tão baixo quanto elas: vértices 7.236 → **6.757**, sem clipping no quadro.
Ressalva: usa os bounds por chunk (mesmo espaço de rig), não a AABB deformada —
aproximação, suficiente para este caso mas não geral.

Ainda aberto (mesmo ator): mãos, e mãos
pálidas. Sobre as mãos: o traje `hm_cth_comc_0` tem **uma** sub-mesh
(`HM_CTH_COM_ClothesM1`, material `pm_cth_comc`, `Character.mat`, difusa
`pm_cth_comc_0d.dds`) — as mãos estão **pintadas no atlas da roupa**, não numa
malha separada. Tingir aquele material inteiro recoloriria o tecido; o correto é
multiplicar pelo canal de máscara de tint (`mml_tTintMask`).

**Implementado**: `DrawItem.tint_mask` (amostra no mesmo UV; canal R é o peso do
blend entre texel cru e texel tingido, no backend de software), e o
`dao-area-view` carrega `mml_tTintMask` do material e aplica em toda a família
`Character.mat` — a máscara decide quais texels são pele, então o tecido fica
intacto. Resultado: 6 materiais tintados no ator, mãos em tom de pele pálida e
roupa com as cores corretas (verificado no quadro).

## Problemas abertos no render do ator (medidos, não resolvidos)

- **Mãos brancas**: continuam sem tom de pele mesmo com o tint aplicado
  (material `hf_arm_nuda`/`Character.mat`, difusa `hf_arm_nuda_0d.dds`). Não é
  falta de textura resolvida — é preciso descobrir qual sub-mesh/material
  desenha a mão (a malha `arm` cobre braço; as mãos podem vir de `glv`
  equipado, cujo material pode ser outro atlas).
- ~~Perna atravessando a bota~~ resolvido acima (botas descartadas por medida).
- **Correção: não há capuz.** O head close mostra cabeça **careca**, sem elmo e
  sem capuz — o "duplo" era o escalpe (`pn_har_bld`, `Face.mat`) contra a gola.
  Diagnóstico real, pelos batches: aparece `pn_har_bld` mas **não** `pn_har_all`
  (a camada de mechas), e `pn_har_bld` está classificado como pele
  (`tint_class 2`), porque a declaração dele é `Face.mat`. Ou seja: falta a
  segunda sub-mesh do cabelo e a classificação de cabelo precisa ser por
  **material/tag** (`har`), não pela declaração `Face.mat`.
  Falta ainda confirmar por que a camada `PN_HAR_ALL` (sub-mesh
  `HM_HAR_HC1_HairM2`, presente no `.msh` e no `.mmh`) não aparece no draw list —
  provável descasamento no binding chunk→sub-mesh dentro de `build_render_model`.
  Registro anterior (hipótese de capuz) mantido abaixo apenas como histórico:
  o `.mor` do cultista dá
  `hm_har_hc1a_0` + `hm_ulm_basa_0`, mas o elmo/capuz não vem como peça `hlm`
  separada — vem embutido na malha de armadura, então a guarda "esconde cabelo
  quando `hlm` existe" (implementada) **não dispara** e o cabelo aparece por
  cima do capuz. Também descartei malhas genéricas `_uhm_/_uem_/_ulm_` e
  duplicatas quando o `.mor` existe (contagem de vértices do ator testado não
  mudou: 9.572, ou seja não havia genéricas nesse caso).
  Próxima pista: identificar a peça que cobre a cabeça pelo `.uti`
  (`BaseItem` de armadura/`hlm`) em vez do tipo da parte montada.
- Duplicação de luvas nuas: `assemble_body` agora descarta `glv` nu quando há
  `arm` nu (arm já inclui mão); contagem de vértices do ator testado não mudou
  (9.572), então esse não era o caso desse ator — mantido como guarda.

## Carga e artefato (medido)

Recorte de 25 creatures com `--idle --distance 12`, 1100×800: **25/25 com
geometria, 23 com `.mor`** (os outros 2 não são humanoides), 283.481 vértices /
365.978 triângulos, **2,17 s** de execução total (índice + parse + deform + raster).

**Causa do artefato: câmera dentro da geometria.** Com `--distance 8` na mesma
cena o quadro sai limpo assim que a distância cresce: `distance 12 → 0.986` de
pixels extremos (ruído), `25 → 0.002`, `60 → 0.001`. Ou seja, não era o
rasterizador nem os atores: a câmera ficava dentro da malha e o interior de um
mesh (atlas esticado) parece "glifos". Medições que sustentam:

- 1..6 atores: 0.003–0.007; 8+ atores: 0.986 — o salto coincide com o alvo da
  câmera passar a ser um ator grande.
- `--idle`, `--time 0` e bind pose dão o mesmo resultado → não é skinning.
- culling (dois sentidos) e supersampling 2× não mudam → não é aliasing.

**Correção**: sem `--distance`, a distância agora vem da altura do ator alvo
(`2.4 × altura`, mínimo 3) em vez do 6 fixo. Quadro de 8 e 12 atores passa a sair
limpo (1 figura sólida; sem pontilhado).

**Cabelo × elmo (resolvido).** O elmo do arqueiro cultista é a peça
`hm_hlh_l01b_0` — slot **`hlh`**, não `hlm`; a guarda só olhava `hlm` e por isso
não disparava. Agora `hlh` também esconde o cabelo do `.mor`: o arqueiro aparece
com o elmo fechado, sem cabelo atravessando e sem camada branca. A camada de mechas
`pn_har_all` também estava sem textura **no viewer de área**: ele só usava
`mml_tDiffuse` e não tinha o fallback para `mml_tPackedTexture` que o `dao-view`
já tinha. Com o fallback (resolvendo `uh_har_0d.dds`, 1024×1024, RGBA4444 sem
compressão — o decodificador já suportava via máscaras), o batch passa a
`pn_har_all tex 1024x1024` e o cabelo do mago cultista aparece com mechas
castanho-acinzentadas em vez de branco chapado.

**De cabeça para baixo (resolvido).** A ordem estava invertida:
`placement * y_up_to_z_up()` gira o ator em torno do eixo errado depois da troca
de eixos. O correto é `y_up_to_z_up() * placement` (converter Y-up→Z-up e só
então aplicar o yaw do posicionamento). Verificado com o arqueiro cultista
(`quat z≈-0.985`, yaw ≈ -160°): passa a ficar em pé, cabeça no topo.

Registro anterior: (com `--distance 5` o mesmo ator saía em pé) — orientação ainda não
explicada. Abaixo o registro original do artefato:
(1-bit, dither). Investigado até aqui: (a) **não** há dois atores na mesma
posição (0 duplicatas em 25), (b) aumentar a resolução de 900×700 para 1800×1400
reduz mas não elimina, (c) `--supersample 2` (render em dobro + box filter,
implementado) **também não elimina** — logo não é só aliasing de triângulos
pequenos. (d) **back-face culling** (implementado e testado nos **dois** sentidos de
winding) também não elimina, então não é frente/verso coincidentes; a mudança foi
revertida para não deixar comportamento não verificado no backend.
O padrão visual lembra **glifos repetidos** ("0"/"O" em linhas), o que aponta
para uma malha/ator específico cobrindo a tela com uma textura de atlas (por
exemplo, skinning quebrado gerando triângulos gigantes). Próximo passo:
renderizar os 12 atores **um a um** e comparar, para achar o culpado, em vez de
mexer no rasterizador. Abaixo o registro original:
(monocromático, tipo dither) em vez de figuras — 0 personagens identificáveis na
leitura visual. Hipótese: superfícies coincidentes/depth de muitos atores
sobrepostos no rasterizador por software (a cena de 1 ator renderiza normal).
Não investigado; registrar antes de usar essa vista como referência.

## Limitações (explícitas)

- **Sem skin**: ver abaixo.
- **Câmera/orientação**: o enquadramento ganhou pitch e yaw, e a troca de eixos
  do modelo passou a ser `(x, y, z) -> (x, -z, y)` — com `(x, z, -y)` o ator
  saía **de ponta-cabeça** na cena de área. Isso foi medido por render, não
  deduzido: as duas variantes foram desenhadas e comparadas. Suspeita em
  aberto: a troca pode estar compensando a convenção do quaternion de
  colocação (se a matriz de `placement_matrix` estiver transposta, ela aplica a
  rotação inversa). Não verificado — o teste de colocação só comparou
  identidade (0,0,0,1) e "a imagem mudou" para 160°, não o sentido do giro.
- **Sem skin**: cada malha é desenhada em bind pose; o corpo não é deformado por
  osso (o clip de roupa da fase 30 continua em aberto).
- **Sem props**: só `creature`. Sondagem feita para `placeable`:
  `urn200ip_to_village.utp` traz `Appearance = 225`, mas `apr_base.gda` tem
  **91 linhas** e nenhuma 225 — ou seja, placeables usam **outra tabela de
  aparência**, ainda não localizada. Nomes de template também não batem com
  malhas (`urn200ip_to_village.mmh` não existe; 0 de 40 testados). Próxima
  sonda: achar a tabela `Appearance` de placeables (candidatos: um `.gda` com
  linhas `plc_*`, ou a tabela usada por `placeable_types_*`).
- O enquadramento é heurístico (centróide + distância), não uma câmera de jogo.


### Reverificação por render (depois do tint na GPU)

Render de `urn110ar_chantry` (13 criaturas, 19 materiais, todos tintados):

```
dao-area-view <root> --area urn110ar_chantry --offscreen native/build/scratch/hands_check.bmp
area urn110ar_chantry.are: creatures 13, bound 13, part models 12, morphs 13
materials 19 (19 with diffuse texture, 19 tinted)
```

O que o quadro mostra, visto de costas e ampliado 3×:

* **cabelo: renderiza** — há cabelo cinza/escuro na nuca; o cutout e a cor do
  material estão funcionando;
* **perna × bota: resolvido**, sem tecido atravessando nem perna saindo da bota;
* **mãos: continuam claras** nas pontas dos braços, sem tom de pele.

Então, do trio que ficou aberto, dois caíram (cabelo, bota) e um permanece (mãos). A
explicação antiga continua válida para o caso observado: nesses trajes as mãos estão
**pintadas no atlas da roupa**, e tingir o material inteiro recoloriria o tecido — o
caminho certo é uma máscara por região no atlas, não um tint por material.

**Ressalva**: o quadro é escuro e de baixa resolução; a leitura de "mãos claras" é
visual, não medida por pixel contra a pele do rosto. Se o seu render mostrar as mãos
com pele, provavelmente é outro ator/traje — vale registrar qual área e qual criatura.


### As mãos existem como malha (medido)

O texto acima supunha que as mãos estavam "pintadas no atlas". Render isolado do
traje diz outra coisa:

```
dao-view <root> --model hm_cth_comc_0 --offscreen native/build/scratch/cth.bmp
wrote "...cth.bmp" (800x800, 3480 vertices, 4990 triangles)
```

O traje **tem mãos modeladas**, com dedos e polegar visíveis nas pontas das mangas —
não são mangas fechadas nem geometria ausente. O que aparece errado é a **cor**: as
mãos saem pálidas (branco-acinzentado), não em tom de pele.

Isso muda a pergunta. Não é "falta geometria" nem "falta material": é preciso medir
**o que a textura difusa (`pm_cth_comc_0d.dds`) tem nas coordenadas UV desses
vértices**. Se ali houver pele e o render sair branco, o defeito é nosso (UV, tint ou
amostragem); se ali for branco, o dado espera um tint de pele que não aplicamos. Essa
medição (vértice da mão → UV → texel) é o próximo passo, e é barata.

## Pescoço: o que os números dizem (fase 41.3)

Relato: "os NPCs não têm pescoço, a cabeça parece colada no torso". Medido, não
estimado.

### Onde as peças estão no espaço do modelo (`.msh`, eixo `z` = altura)

| peça | arquivo | x | y | z |
|---|---|---|---|---|
| corpo nú (m) | `nm_bdy_dun_0.msh` | −0,646…+0,647 | −0,212…+0,187 | **−0,007…+1,603** |
| casaco nobre | `hm_cth_nbl_0.msh` | −0,647…+0,647 | −0,170…+0,159 | **−0,010…+1,633** |
| cabeça base | `hm_uhm_bas_0.msh` | −0,090…+0,090 | −0,085…+0,154 | **+1,526…+1,817** |

A cabeça começa em 1,526 e o topo do corpo nú está em 1,603: a **base do pescoço
da cabeça fica 7,7 cm dentro do tronco**, que é como o ativo foi feito (é o
"stub" do pescoço). O colarinho do casaco nobre chega a 1,633, ou seja **3 cm
acima do topo do pescoço** — o queixo fica na altura da gola.

### Como isso chega ao render

Com `DAO_ACTOR_BBOX=1`, os limites por peça em espaço de mundo (ator
`bhn100cr_father`, área `bhn100ar_castle_cousland`):

```
part pm_cth_nblc   y[+0,037,+1,680]     (corpo/casaco)
part uh_hed_masa   y[+1,573,+1,864]     (cabeça)
part pn_eye_nrma   y[+1,768,+1,802]     (olhos)
part pn_har_bld    y[+1,685,+1,904]     (cabelo)
part pm_ulm_bas    y[+1,776,+1,792]     (cílios)
```

Isto é exatamente a relação dos ativos, deslocada por +0,047 (pés no chão):
1,526 + 0,047 = 1,573 e 1,633 + 0,047 = 1,680. **A montagem não move a cabeça**;
ela obedece ao arquivo.

### O teste que descarta "cabeça baixa demais"

`DAO_HEAD_LIFT=<metros>` levanta as peças de cabeça/cabelo para medir a hipótese
de deslocamento. Com 0,06 m aparece um **vão entre o queixo e a gola** (cabeça
flutuando), não um pescoço. Logo não há offset escondido a corrigir: o pescoço
visível depende da altura da gola da roupa.

### A causa: prefixo de raça, não altura de gola

Comparando as peças por raça no espaço do modelo (topo em `z`):

| peça | humano | elfo | anão |
|---|---|---|---|
| casaco `?f_cth_comk` | `hf_` **1,567** | `ef_` **1,442** | `df_` **1,311** |
| cabeça `?F_UHM_BASa` | 1,817 | **1,612** | — |

A montagem usava **só o gênero** do `.utc` (`hf`/`hm`) em todas as peças de corpo,
inclusive para elfos e anões. Resultado: a `iona` (elfa, `bhn100cr_iona`) recebia
`hf_cth_comk` — casaco **humano**, gola em 1,567 — com cabeça élfica terminando em
1,612 e começando em 1,372. Ou seja **19,5 cm da cabeça dentro do casaco**: exatamente
"sem pescoço, cabeça colada no torso". O pai (`bhn100cr_father`, humano) tinha
apenas 10,7 cm de sobreposição — por isso só algumas figuras pareciam erradas.

Correção: o prefixo das peças passa a ser `<raça><gênero>` (`ef`, `df`, `qm`…),
derivado da linha de aparência, como o prefixo da cabeça já fazia
(`body_prefix` no Python, o mesmo cálculo em `assemble_body` no C++).

Verificação em `bhn100cr_iona`: as peças viraram `ef_cth_comk`, `ef_boo_nuda`,
`ef_uem_basa`…, o topo do casaco caiu de 7,529 para **7,404** (mundo) e a base da
cabeça ficou em 7,334 — sobreposição de **7 cm**, a mesma ordem do caso masculino.
No render, o pescoço aparece acima da gola. `pytest` 425, `ctest` 34.

### Ferramentas que ficaram

- `DAO_ACTOR_BBOX=1`: limites por peça em espaço de mundo (é o que permitiu ver a
  cabeça enterrada sem adivinhar eixo).
- `DAO_HEAD_LIFT=<metros>`: levanta cabeça/cabelo — usado para descartar "offset
  escondido" (com 0,06 m aparece vão, não pescoço). Não é correção, é experimento.

## Cabeça ausente quando o corpo é um modelo único (fase 41.4)

Relato: o NPC `bhn100cr_duncan` aparece sem cabeça (dá para reconhecer pela armadura).
Dado do `.utc`: `Appearance_Type` 46, `HeadMorph hm_gen_duncan.mor`, `Gender` 1. A
linha de aparência nomeia **um modelo de corpo** (`nm_bdy_duna`), e o renderizador
tratava isso como "não é humanóide modular": no ramo do modelo único ele usava só
`mesh_names()` e **nunca olhava o `.mor`**.

Ou seja, a cabeça (face, olhos, cílios, cabelo, barba) é independente de o corpo ser
montado por peças ou vir inteiro num modelo. Corrigido: o merge do `.mor` saiu de
dentro do ramo `appearance->model.empty()` e vale para os dois casos.

Verificado em `bhn100cr_duncan` (área `bhn100ar_castle_cousland`):

```
antes: nm_bdy_duna_0..3.mmh
depois: nm_bdy_duna_0..3.mmh HM_UHM_BASa_0.mmh hm_uem_basa_0.mmh
        hm_har_duca_0.mmh hm_brd_duca_0.mmh hm_ulm_basa_0.mmh
```

Render: cabeça com cabelo e barba assentada no corpo, sem costura visível no
pescoço.

**Divergência conhecida:** o oráculo Python (`actor_binding.py`) tem o mesmo ramo e
**não** tem leitor de `.mor`, então ali atores com modelo de corpo continuam sem
cabeça. Fechar isso exige um leitor de `.mor` em Python; até lá, a paridade de
digests de `bind_actor` não cobre cabeça de morfologia.
