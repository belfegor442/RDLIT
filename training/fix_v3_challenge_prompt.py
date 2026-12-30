import json
from pathlib import Path
ROOT = Path("D:/NorthAssembly/RDLIT/training")
val = [json.loads(x) for x in (ROOT / "dataset" / "validation.jsonl").read_text(encoding="utf-8").splitlines() if x.strip()]
policy = val[0]["messages"][0]["content"]
extra = (" Regla crítica de atribución: 'nació en X' solo declara lugar de nacimiento y NUNCA demuestra "
         "origin_country. Solo extrae origin_country cuando una cláusula independiente diga explícitamente "
         "que esa misma persona es de, procede de, proviene de o es originaria de un país.")
suffix = (" No incluyas razonamiento, etiquetas <think> ni llamadas a herramientas. "
          "La respuesta debe comenzar directamente con un objeto JSON.")
if "Formato:" not in policy or "persons" not in policy or "facts" not in policy or "review" not in policy:
    raise RuntimeError("The reference system prompt does not contain the RDLIT JSON output format.")
if "Evidencia:" not in policy:
    raise RuntimeError("The reference system prompt is missing evidence policy.")
prompt = policy + extra + suffix
path = ROOT / "evaluation" / "v3_challenge.jsonl"
rows = [json.loads(x) for x in path.read_text(encoding="utf-8").splitlines() if x.strip()]
for row in rows:
    row["messages"][0]["content"] = prompt
path.write_text("".join(json.dumps(r, ensure_ascii=False) + "\n" for r in rows), encoding="utf-8", newline="\n")
print("CHALLENGE_PROMPT_FIXED", json.dumps({
    "cases": len(rows),
    "system_chars": len(prompt),
    "has_json_contract": "Formato:" in prompt,
    "has_evidence_policy": "Evidencia:" in prompt,
    "has_birthplace_origin_guard": "NUNCA demuestra origin_country" in prompt,
    "has_no_think": "No incluyas razonamiento" in prompt
}, ensure_ascii=False), flush=True)