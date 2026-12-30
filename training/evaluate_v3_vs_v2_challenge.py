import json, time, warnings, gc
from pathlib import Path
import torch
from unsloth import FastLanguageModel

warnings.filterwarnings("ignore")
ROOT = Path("D:/NorthAssembly/RDLIT/training")
CHALLENGE = ROOT / "evaluation" / "v3_challenge.jsonl"
TRAIN_DATA = ROOT / "dataset" / "train-v3.jsonl"
V3 = ROOT / "adapters" / "rdlit-qwen3-4b-qlora-v3"
V2 = ROOT / "adapters" / "rdlit-qwen3-4b-qlora-v2"
OUT = ROOT / "evaluation" / "v3-v2-challenge-results-corrected.jsonl"
MAX_NEW = 256

EXTRA_RULE = (
    " Regla crítica de atribución: 'nació en X' solo declara lugar de nacimiento y NUNCA demuestra "
    "origin_country. Solo extrae origin_country cuando una cláusula independiente diga explícitamente "
    "que esa misma persona es de, procede de, proviene de o es originaria de un país."
)
FINAL_RULE = (
    " No incluyas razonamiento, etiquetas <think> ni llamadas a herramientas. "
    "La respuesta debe comenzar directamente con un objeto JSON."
)

def parse_json(raw):
    text = raw.strip()
    fence = chr(96) * 3
    if text.startswith(fence):
        text = text[3:]
        if text.lower().startswith("json"):
            text = text[4:]
        text = text.strip()
        if text.endswith(fence):
            text = text[:-3].strip()
    start = text.find("{")
    if start < 0:
        return None
    try:
        obj, _ = json.JSONDecoder().raw_decode(text[start:])
        return obj if isinstance(obj, dict) else None
    except Exception:
        return None

def canonical(obj):
    return json.dumps(obj, ensure_ascii=False, sort_keys=True, separators=(",", ":"))

def shape_ok(obj):
    if not isinstance(obj, dict) or set(obj.keys()) != {"persons", "facts", "review"}:
        return False
    if not all(isinstance(obj[k], list) for k in ("persons", "facts", "review")):
        return False
    for p in obj["persons"]:
        if not isinstance(p, dict) or set(p.keys()) != {"name", "evidence"}:
            return False
        if not all(isinstance(p[k], str) for k in ("name", "evidence")):
            return False
    for f in obj["facts"]:
        if not isinstance(f, dict) or set(f.keys()) != {"subject_name", "field", "value", "evidence"}:
            return False
        if not all(isinstance(f[k], str) for k in ("subject_name", "field", "value", "evidence")):
            return False
    for r in obj["review"]:
        if not isinstance(r, dict) or set(r.keys()) != {"reason", "evidence"}:
            return False
        if not all(isinstance(r[k], str) for k in ("reason", "evidence")):
            return False
    return True

if not torch.cuda.is_available():
    raise RuntimeError("CUDA unavailable; evaluation requires GPU")

train_first = json.loads(TRAIN_DATA.read_text(encoding="utf-8").splitlines()[0])
base_system = train_first["messages"][0]["content"]
system = base_system
if "NUNCA demuestra origin_country" not in system:
    system += EXTRA_RULE
system += FINAL_RULE

all_rows = [json.loads(x) for x in CHALLENGE.read_text(encoding="utf-8").splitlines() if x.strip()]
rows = [all_rows[i] for i in (0, 12, 20)]
print("GPU", torch.cuda.get_device_name(0), "CHALLENGE_CASES", len(rows), flush=True)
print("PROMPT_SYSTEM_CHARS", len(system), "SOURCE", "train-v3 message template", flush=True)
print("LOAD_V3", str(V3), flush=True)
model, tok = FastLanguageModel.from_pretrained(
    model_name=str(V3), max_seq_length=768, dtype=torch.bfloat16, load_in_4bit=True
)
print("LOAD_V2_ADAPTER", str(V2), flush=True)
model.load_adapter(str(V2), adapter_name="v2")
FastLanguageModel.for_inference(model)
try:
    model.generation_config.max_length = None
except Exception:
    pass
print("ACTIVE_ADAPTERS", list(getattr(model, "peft_config", {}).keys()), flush=True)

start = time.time()
with OUT.open("w", encoding="utf-8") as w:
    for i, row in enumerate(rows):
        msgs = row["messages"]
        original = msgs[1]["content"].split("ORIGINAL TEXT:" + chr(10), 1)[1]
        expected = json.loads(msgs[2]["content"])
        prompt_msgs = [
            {"role": "system", "content": system},
            {"role": "user", "content": "ORIGINAL TEXT:" + chr(10) + original}
        ]
        prompt = tok.apply_chat_template(prompt_msgs, tokenize=False, add_generation_prompt=True)
        x = tok(prompt, return_tensors="pt", add_special_tokens=False).to("cuda")

        model.set_adapter("default")
        with torch.inference_mode():
            y3 = model.generate(
                **x, max_new_tokens=MAX_NEW, do_sample=False, use_cache=True,
                pad_token_id=tok.eos_token_id, eos_token_id=tok.eos_token_id
            )
        raw3 = tok.decode(y3[0][x["input_ids"].shape[1]:], skip_special_tokens=True).strip()
        parsed3 = parse_json(raw3)

        model.set_adapter("v2")
        with torch.inference_mode():
            y2 = model.generate(
                **x, max_new_tokens=MAX_NEW, do_sample=False, use_cache=True,
                pad_token_id=tok.eos_token_id, eos_token_id=tok.eos_token_id
            )
        raw2 = tok.decode(y2[0][x["input_ids"].shape[1]:], skip_special_tokens=True).strip()
        parsed2 = parse_json(raw2)

        rec = {
            "index": i, "category": row["category"], "input": original,
            "expected": expected,
            "v3": {"raw": raw3, "parsed": parsed3, "shape_ok": shape_ok(parsed3)},
            "v2": {"raw": raw2, "parsed": parsed2, "shape_ok": shape_ok(parsed2)}
        }
        w.write(json.dumps(rec, ensure_ascii=False) + chr(10))
        w.flush()

        if i < 8:
            print("CASE", i, row["category"], repr(original),
                  "EXPECTED", canonical(expected),
                  "V3", repr(raw3[:650]), "V3_SHAPE", shape_ok(parsed3),
                  "V2", repr(raw2[:650]), "V2_SHAPE", shape_ok(parsed2), flush=True)
        if (i + 1) % 5 == 0:
            print("PROGRESS", i + 1, "/", len(rows),
                  "ELAPSED", round(time.time()-start,1), flush=True)
        del x, y3, y2
        if (i + 1) % 10 == 0:
            gc.collect()
            torch.cuda.empty_cache()

print("CHALLENGE_GENERATION_COMPLETE",
      json.dumps({"cases": len(rows), "elapsed_s": round(time.time()-start,1), "output": str(OUT)}),
      flush=True)