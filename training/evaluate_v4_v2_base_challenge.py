import json, time, warnings, gc
from pathlib import Path
import torch
from unsloth import FastLanguageModel

warnings.filterwarnings("ignore")
ROOT = Path("D:/NorthAssembly/RDLIT/training")
CHALLENGE = ROOT / "evaluation" / "v3_challenge.jsonl"
TRAIN_DATA = ROOT / "dataset" / "train-v4.jsonl"
V4 = ROOT / "adapters" / "rdlit-qwen3-4b-qlora-v4"
V2 = ROOT / "adapters" / "rdlit-qwen3-4b-qlora-v2"
OUT = ROOT / "evaluation" / "v4-v2-base-challenge-results.jsonl"
MAX_NEW = 256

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
system = train_first["messages"][0]["content"]
rows = [json.loads(x) for x in CHALLENGE.read_text(encoding="utf-8").splitlines() if x.strip()]
print("GPU", torch.cuda.get_device_name(0), "CHALLENGE_CASES", len(rows), flush=True)
print("PROMPT_SYSTEM_CHARS", len(system), "SOURCE", "exact train-v4 system prompt", flush=True)
print("LOAD_V4", str(V4), flush=True)
model, tok = FastLanguageModel.from_pretrained(
    model_name=str(V4), max_seq_length=768, dtype=torch.bfloat16, load_in_4bit=True
)
print("LOAD_V2", str(V2), flush=True)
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
            y4 = model.generate(
                **x, max_new_tokens=MAX_NEW, do_sample=False, use_cache=True,
                pad_token_id=tok.eos_token_id, eos_token_id=tok.eos_token_id
            )
        raw4 = tok.decode(y4[0][x["input_ids"].shape[1]:], skip_special_tokens=True).strip()
        parsed4 = parse_json(raw4)

        model.set_adapter("v2")
        with torch.inference_mode():
            y2 = model.generate(
                **x, max_new_tokens=MAX_NEW, do_sample=False, use_cache=True,
                pad_token_id=tok.eos_token_id, eos_token_id=tok.eos_token_id
            )
        raw2 = tok.decode(y2[0][x["input_ids"].shape[1]:], skip_special_tokens=True).strip()
        parsed2 = parse_json(raw2)

        model.set_adapter("default")
        with model.disable_adapter():
            with torch.inference_mode():
                yb = model.generate(
                    **x, max_new_tokens=MAX_NEW, do_sample=False, use_cache=True,
                    pad_token_id=tok.eos_token_id, eos_token_id=tok.eos_token_id
                )
        rawb = tok.decode(yb[0][x["input_ids"].shape[1]:], skip_special_tokens=True).strip()
        parsedb = parse_json(rawb)

        rec = {
            "index": i, "category": row["category"], "input": original,
            "expected": expected,
            "v4": {"raw": raw4, "parsed": parsed4, "shape_ok": shape_ok(parsed4)},
            "v2": {"raw": raw2, "parsed": parsed2, "shape_ok": shape_ok(parsed2)},
            "base": {"raw": rawb, "parsed": parsedb, "shape_ok": shape_ok(parsedb)}
        }
        w.write(json.dumps(rec, ensure_ascii=False) + chr(10))
        w.flush()

        if i < 6:
            print("CASE", i, row["category"], repr(original),
                  "EXPECTED", canonical(expected),
                  "V4", repr(raw4[:450]), shape_ok(parsed4),
                  "V2", repr(raw2[:450]), shape_ok(parsed2),
                  "BASE", repr(rawb[:450]), shape_ok(parsedb), flush=True)
        if (i + 1) % 5 == 0:
            print("PROGRESS", i + 1, "/", len(rows),
                  "ELAPSED", round(time.time()-start,1), flush=True)
        del x, y4, y2, yb
        if (i + 1) % 10 == 0:
            gc.collect()
            torch.cuda.empty_cache()

print("V4_AB_COMPLETE",
      json.dumps({"cases": len(rows), "elapsed_s": round(time.time()-start,1), "output": str(OUT)}),
      flush=True)