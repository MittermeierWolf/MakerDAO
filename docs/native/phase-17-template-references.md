# Núcleo nativo — Fase 17: referências de conversa e script

## Escopo

Esta fase liga os campos de referência dos templates de objeto aos recursos que
eles nomeiam:

- `DialogResRef` (UTC) e `Conversation` (UTP) → `.dlg`;
- `EventScript` (UTC/UTP/UTT/UTM) → `.ncs`.

A resolução é apenas de existência: o `.dlg` e o `.ncs` não são lidos,
descompilados nem executados. Nenhuma semântica de diálogo, condição ou script
é inferida. O objetivo é permitir que o runtime saiba se o alvo existe, em qual
container e com qual ambiguidade, sem transformar essa informação em
comportamento de jogo.

## Evidência de extensão

A varredura dos 6.399 templates legíveis encontrou:

```text
EventScript   918 resrefs distintos, 6.390 usos
DialogResRef 1.215 resrefs distintos, 1.520 usos
Conversation  120 resrefs distintos,   129 usos
```

Casando os resrefs contra o índice:

```text
EventScript + .ncs      916 de 918 distintos (6.388 de 6.390 usos)
EventScript + .nss        2 distintos, ambos também têm .ncs
DialogResRef + .dlg   1.497 de 1.520 usos
Conversation + .dlg     129 de 129 usos
```

Não há nenhum resref de script que exista só como `.nss`; por isso não se tenta
fallback `.ncs` → `.nss`. As duas ausências de `.ncs` são
`openthedoor` (de `plc_door01.utp`) e `str400tr_wisp_alpha` (de
`str400tr_wisp_alpha.utt`). As 23 ausências de `.dlg` incluem
`ss_combatbandit_1` e a família `ss_ghoul_*`, que não aparecem no índice.

Essa é uma associação empírica entre campo e sufixo, não uma promessa de que o
engine carrega o recurso naquele momento. O alvo fica registrado como
referência, não como ação.

## Modelo

Cada template resolvido ganha uma lista de referências, uma por campo presente:

- `field`: `conversation`, `dialog_resref` ou `event_script`;
- `resref`: valor literal do campo;
- `extension`: `.dlg` ou `.ncs`;
- `resource_name`: `<resref><extension>`, ou o nome normalizado do vencedor;
- `status`: `resolved`, `not_found`, `protected_v22` ou `missing_resref`;
- `container`, `ambiguous` e `tied` do `ResourceManager`.

`Conversation` e `DialogResRef` continuam campos distintos, mesmo apontando
para o mesmo tipo de arquivo. Um campo vazio produz `missing_resref`; um campo
ausente não produz entrada. Um vencedor em container V2.2 produz
`protected_v22`, sem tentar ler o payload.

A resolução usa o mesmo `ResourceManager` dos templates, portanto respeita
idioma, `Enabled`, escopo de Addin e a precedência heurística atual. Os
flags `ambiguous`/`tied` permanecem visíveis.

## Runtime

A opção `--template-references` (requer `--templates`) acrescenta ao catálogo
de templates:

```json
"references": {
  "dialog_resref": {
    "field": "dialog_resref",
    "resref": "arl150cr_lloyd",
    "extension": ".dlg",
    "resource_name": "arl150cr_lloyd.dlg",
    "status": "resolved",
    "container": "modules/single player/data/al_arl01al_redcliffe_villag.rim",
    "ambiguous": true,
    "tied": true
  }
}
```

Sem a opção, o JSON existente não muda. Em Redcliffe, os 102 templates únicos
têm 102 `event_script`, 48 `dialog_resref` e 49 `conversation`; 47 dos 48
diálogos e todos os scripts resolvem. Quatro `Conversation` resolvem e 45 são
campos vazios (`missing_resref`).

```bash
native/build/dao-runtime "<root>" --campaign \
    --area arl100ar_redcliffe_village --no-collision \
    --templates --template-references
```

## Comparação e testes

`tests/test_area_templates.py` cobre referência resolvida, `not_found` e
`protected_v22`, além da ausência de campos. O teste nativo
`area_templates_tests.cpp` cobre os mesmos estados. O comparador do runtime
ganhou o cenário `campaign-references`:

```text
cenários do runtime      8
checks                   8
falhas                   0
```

A varredura de templates continua com **6.403 checks, 0 falhas** (6.399
árvores e 4 projeções), pois a resolução de referências não altera o digest da
árvore GFF3. A suíte após esta integração: **183 testes Python e 16
executáveis nativos**.

## Limites

- A extensão `.ncs` é uma associação observada; não foi confirmado no binário
  que o engine carrega o script nesse ponto nem em que ordem.
- Referências ausentes podem ser scripts gerados em runtime ou conteúdo de DLC
  criptografado; o estado `not_found` não afirma que o engine falharia.
- Nenhum `.dlg`/`.ncs` é lido, então não há validação de conteúdo, versão ou
  consistência interna.

## Próximo

1. Confirmar por observação em runtime a ordem de busca dentro do pacote e a
   ativação de módulos/Addins, hoje heurísticas.
2. Confirmar nos arquivos de PC os labels de malha/modelo e as curvas `CURV`
   antes de escrever esses leitores.
3. Iniciar a primeira cena renderizada (modelo/material/textura + renderer),
   mantendo o runtime headless como referência.
