# Fase 33 — Colocação de objetos de área

## O dado

Cada objeto colocado de um `.are` traz `XPosition`/`YPosition`/`ZPosition`
(`float32` × 3) e `XOrientation`/`YOrientation`/`ZOrientation`/`WOrientation`
(`float32` × 4) — o quaternion `(x, y, z, w)`. Confirmado nos dados reais:
a maioria dos creatures de `urn200ar_ruined_temple.are` tem orientação
identidade `(0, 0, 0, 1)`, e `urn200cr_cultist_archer` tem
`(0, 0, -0.984808, 0.173648)`, ou seja `w = cos(80°)`, um giro de ~160° em Z.

## O transform

`placement_matrix(position, orientation)` (C++ `dao::render`, oracle Python
`dao_port.placement`) constrói a matriz coluna-a-coluna `Mat4`: rotação do
quaternion (normalizado; quaternion nulo degaba para translação pura) seguida
da translação. O mundo é Z-up, então a rotação entra sem troca de eixos; quem
renderiza malha Y-up compõe a troca por fora.

Ordem das operações é verificada por teste: `P · translate(1,0,0)` com giro de
90° em Z coloca o ponto em `(10, 1, 0)`, não em `(11, 0, 0)`.

## Paridade

O digest de objetos de área (`dao-area-objects` × `compare_area_objects.py`)
passou a incluir os **16 floats** da matriz de colocação. Varredura completa:
**680 áreas, arquivos idênticos** (nenhuma linha difere). Ou seja, a matriz é a
mesma nos dois lados para cada objeto colocado da instalação.

## No viewer

`dao-view --area <nome> --object <n>` escolhe o n-ésimo creature/placeable
colocado, aplica a matriz como transform de instância e centraliza a câmera na
posição do objeto.

- objeto com orientação identidade: render **pixel-idêntico** ao modelo sem
  colocação (diferença média 0,000) — a translação realmente cancela com a
  câmera;
- objeto com giro de ~160°: diferença média 9,131 e o personagem aparece de
  costas/três-quartos, coerente com o quaternion.

## O que ainda não existe

- Colocar **todos** os atores de uma área de uma vez (hoje é um objeto por
  execução).
- O corpo continua montado em bind pose, sem transformações por osso: o
  encaixe (e o clip de roupa) segue em aberto desde a fase 30.
- Nada de LOD/streaming por distância; ver a correção da fase 28 (`_ll` não é
  LOD).
