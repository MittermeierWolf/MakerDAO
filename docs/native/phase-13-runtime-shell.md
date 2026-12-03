# Núcleo nativo — Fase 13: runtime shell

## Escopo

Esta fase porta `runtime.py`: uma camada fina que possui a raiz da instalação,
o gerenciador de recursos, a campanha e o carregador de área, mede o tempo de
cada etapa e registra falhas. Ela ainda não cria janela, renderer ou game loop;
esses vêm depois que os leitores estiverem rápidos e estáveis.

Tudo é leitura. O índice é construído uma vez por instância e compartilhado com
a colisão de área. O `use_cache`/`cache_dir` do oráculo continuam aceitos na
configuração, mas o núcleo nativo ainda não implementa o cache em disco; o
índice é sempre construído em memória (~0,6 s).

## Modelo

- `native/include/dao/runtime/runtime.hpp` +
  `native/src/runtime/runtime.cpp`.
- `RuntimeConfig` guarda raiz, idioma, Addins ativos, `include_disabled`,
  `max_triangles`, `use_cache`, `cache_dir` e um `verbose` que só controla o
  log (não entra no JSON).
- `Runtime`:
  - normaliza a raiz como o Python: expande `~`, exige diretório e canonicaliza
    (resolve symlinks);
  - `resources()` constrói `ResourceManager` no primeiro uso e mede o tempo;
  - `campaign_path()` aponta para
    `modules/single player/singleplayer.cif`;
  - `load_campaign` aceita um CIF explícito, resolve caminho relativo contra a
    raiz e mede o tempo;
  - `area_path` e `area_environment` usam `CampaignConfig` +
    `locate_area_files`;
  - `load_area_objects` lê `<área>.are` do RIM de layout;
  - `load_area_by_name` mapeia área de campanha para o diretório de ambiente e
    delega a `load_area`;
  - `load_area` passa a raiz, o limite de triângulos e o índice compartilhado
    para `load_area_scene`.
- O índice compartilhado vem de `ResourceManager::index()`, novo acessor que
  expõe o mapa normalizado já usado nas resoluções.

## JSON e logs

- `describe_json` reproduz `Runtime.describe()`: raiz, idioma, Addins,
  `include_disabled`, `max_triangles`, `use_cache`, `index_names` (nulo antes de
  construir o índice), campanha (`path`, `areas`, `entry_area`) e `timings`
  arredondados a três casas.
- `area_scene_json` reproduz `area_scene.to_dict`, incluindo navegação, colisão
  (contagens, `missing`, bounds) e `room_list` opcional.
- `area_objects_json` reproduz `area_objects.to_dict` sem a lista de objetos:
  metadados, as seis contagens, total de objetos e variáveis com o valor GFF3
  cru (inteiro, real, string, locstring, void, struct ou lista).
- `area_entry_json` acrescenta `objects` ao objeto da área quando o CLI usa
  `--objects`.
- Um `dao::json::Writer` compartilhado (`native/include/dao/json/writer.hpp`)
  substituiu o escritor local da fase 12. Ele emite JSON compacto ou indentado,
  usa a representação mais curta que volta ao mesmo `double` e escreve `NaN` e
  `Infinity` como `json.dumps`.
- Os logs vão para `stderr` (`INFO` sempre, `DEBUG` com `-v`) e o JSON para
  `stdout`, então a saída é comparável mesmo com logging ligado.

## Ferramenta e comparador

```bash
native/build/dao-runtime "<root>" --area brc000d --rooms
native/build/dao-runtime "<root>" --campaign --area arl100ar_redcliffe_village \
    --rooms --objects
PYTHONPATH=src .venv/bin/python native/tools/compare_runtime.py "<root>"
```

O CLI aceita `--area` (repetível), `--campaign`, `--cif`, `--language`,
`--addin` (repetível), `--no-navigation`, `--no-collision`, `--no-cache`,
`--cache-dir`, `--rooms`, `--objects`, `--pretty` e `-v`. As áreas são
carregadas antes do bloco `runtime` ser serializado, porque o oráculo chama
`describe()` no fim; assim `index_names` reflete o índice construído para a
colisão.

O comparador roda cinco cenários (descrição sem carregar área, navegação +
salas, campanha + objetos, colisão e idioma + Addin), executa o binário nativo e
compara o JSON interpretado. `timings` é removido dos dois lados e `NaN`
compara igual a `NaN`.

## Validação

```text
cenários   5
checks     5
falhas     0
tempo     ~10 s (quase todo no oráculo Python com colisão)
```

Cenários idênticos:

- `describe-only`: `arena`, sem navegação e sem colisão, índice não construído;
- `navigation-rooms`: `lak100d` com `--rooms`;
- `campaign-objects`: `arl100ar_redcliffe_village` via campanha, com
  `--rooms --objects`;
- `collision`: `brc000d` com `--rooms`, índice de 225.128 nomes, 114.649
  triângulos e 129 salas;
- `language-addin`: `brc000d` com `--language en-us --addin dao_prc_ep_1`.

## Testes nativos

`native/tests/runtime_tests.cpp` cobre:

- raiz inexistente, caminho do CIF e `describe_json` antes de qualquer carga;
- erro ao resolver área ou carregar campanha sem campanha pronta;
- JSON de cena com navegação, `room_list` opcional, `cutoff` e ausência de
  colisão;
- JSON de objetos com metadados, contagens e variáveis inteira/string;
- `area_entry_json` anexando o membro `objects`.

Suíte nativa: 13 executáveis (container, GFF3, GFF4, valores GFF4, física, room
layout, conteúdo/índice, layout de área/navegação, colisão, cena de
área/gerenciador de recursos, objetos de área, campanha e runtime), além dos
160 testes Python.

## Próximo

1. Resolver templates de objetos de área (`.utc`/`.utp`/`.utt`/`.utm`) e o talk
   table das locstrings.
2. Levar o runtime para uma janela/renderer quando os loaders estiverem
   estáveis.
3. Confirmar nos arquivos de PC os labels de malha/modelo e as curvas `CURV` do
   recompilado de Xbox 360 antes de portar esses leitores.
