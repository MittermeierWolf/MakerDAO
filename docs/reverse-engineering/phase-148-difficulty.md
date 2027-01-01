# Reverse-engineering — difficulty.gda (phase 148)

Extracted with the read-only Python oracle:

```
PYTHONPATH=src .venv/bin/python - <<'PY'
from dao_port.resource_manager import ResourceManager
import hashlib
ROOT='<DAO_ROOT>'
rm=ResourceManager(ROOT)
r=rm.resolve('difficulty.gda')
data=rm.read_resolution(r)
print(r.winner.container, len(data), hashlib.sha256(data).hexdigest())
PY
```

Resolution: winner `packages/core/patch/patch003.erf` (tie among 3 containers;
patch precedence chooses patch003); 1016 bytes; sha256
`f303597c5b51a9ed3fea00d2f5adc92101d5d84d5eb69b2418df0e40123e547d`.

GDA columns (10002 list -> 10001 hashes, 10999 type codes); rows observed:
- id 10005, label 10006 = Casual/Normal/Hardcore/Nightmare, name strref 10007 =
  371126 / 371127 / 371128 / 397737, description strref 10008 =
  398111 / 398112 / 398113 / 398114, short name 10012 = Casual / Normal / Hard /
  Nmare.
- ids 0..3; numeric columns 10013..10025 hold per-difficulty tuning values
  (e.g. 10015: 7.0/1.0/0.0/0.0; 10016: 1.75/1.0/0.85/0.85; 10018: -10/1.5/2.5/5.0).
  Column semantic names are not decoded yet; runtime stores only the selected row.

`script.ldf` declares `int GetGameDifficulty() = 15;`. Implemented in both the native
VM (`kGetGameDifficulty = 15`) and Python oracle (`GET_GAME_DIFFICULTY = 15`),
returning `GameState::game_difficulty` (default 1 Normal; chargen forwards the
chosen `ChargenSelection::difficulty_id` via `--hero-difficulty`).
