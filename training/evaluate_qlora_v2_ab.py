import json, time, warnings
from pathlib import Path
import torch
from datasets import load_dataset
from unsloth import FastLanguageModel

warnings.filterwarnings("ignore")
ROOT = Path("D:/NorthAssembly/RDLIT/training")
ADAPTER = ROOT / "adapters" / "rdlit-qwen3-4b-qlora-v2"
OUT = ROOT / "evaluation" / "qlora-v2-ab-diagnostic.jsonl"
SUMMARY = ROOT / "evaluation" / "qlora-v2-ab-summary.json"
N = 30
MAX_NEW = 180

def parse_json(raw):
    text = raw.strip()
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

def evaluate(parsed, expected, original):
    if not isinstance(parsed, dict):
        return {"json_valid": False, "exact": False, "facts_correct": 0, "facts_predicted": 0,
                "facts_expected": len(expected.get("facts", [])), "bad_evidence": 0}
    valid_shape = all(k in parsed for k in ("persons", "facts", "review"))
    exact = valid_shape and canonical({k: parsed.get(k) for k in ("persons", "facts", "review")}) == canonical(expected)
    facts = parsed.get("facts", []) if isinstance(parsed.get("facts", []), list) else []
    good = 0
    bad_ev = 0
    for f in facts:
        if not isinstance(f, dict):
            bad_ev += 1
            continue
        ev = f.get("evidence", "")
        if not isinstance(ev, str) or not ev or ev not in original:
            bad_ev += 1
        if any(canonical(f) == canonical(e) for e in expected.get("facts", [])):
            good += 1
    return {"json_valid": valid_shape, "exact": exact, "facts_correct": good,
            "facts_predicted": len(facts), "facts_expected": len(expected.get("facts", [])),
            "bad_evidence": bad_ev}

if not torch.cuda.is_available():
    raise RuntimeError("CUDA unavailable; evaluation requires GPU")
print("GPU", torch.cuda.get_device_name(0), flush=True)
print("LOADING_V2", str(ADAPTER), flush=True)
model, tok = FastLanguageModel.from_pretrained(
    model_name=str(ADAPTER), max_seq_length=768, dtype=torch.bfloat16, load_in_4bit=True
)
FastLanguageModel.for_inference(model)
try:
    model.generation_config.max_length = None
except Exception:
    pass

ds = load_dataset("json", data_files=str(ROOT / "dataset" / "validation.jsonl"), split="train").select(range(N))
agg = {
    "adapter": {"exact": 0, "valid": 0, "fact_correct": 0, "fact_predicted": 0, "fact_expected": 0, "bad_evidence": 0},
    "base": {"exact": 0, "valid": 0, "fact_correct": 0, "fact_predicted": 0, "fact_expected": 0, "bad_evidence": 0}
}
start = time.time()
with OUT.open("w", encoding="utf-8") as w:
    for i, row in enumerate(ds):
        msgs = row["messages"]
        original = msgs[1]["content"].split("ORIGINAL TEXT:" + chr(10), 1)[1]
        expected = json.loads(msgs[2]["content"])
        system = msgs[0]["content"] + " No incluyas razonamiento, etiquetas <think> ni llamadas a herramientas. La respuesta debe comenzar directamente con un objeto JSON."
        prompt_msgs = [{"role": "system", "content": system}, msgs[1]]
        prompt = tok.apply_chat_template(prompt_msgs, tokenize=False, add_generation_prompt=True)
        x = tok(prompt, return_tensors="pt", add_special_tokens=False).to("cuda")

        with torch.inference_mode():
            y_adapter = model.generate(
                **x, max_new_tokens=MAX_NEW, do_sample=False, use_cache=True,
                pad_token_id=tok.eos_token_id
            )
        raw_adapter = tok.decode(y_adapter[0][x["input_ids"].shape[1]:], skip_special_tokens=True).strip()
        parsed_adapter = parse_json(raw_adapter)
        met_adapter = evaluate(parsed_adapter, expected, original)

        with model.disable_adapter():
            with torch.inference_mode():
                y_base = model.generate(
                    **x, max_new_tokens=MAX_NEW, do_sample=False, use_cache=True,
                    pad_token_id=tok.eos_token_id
                )
        raw_base = tok.decode(y_base[0][x["input_ids"].shape[1]:], skip_special_tokens=True).strip()
        parsed_base = parse_json(raw_base)
        met_base = evaluate(parsed_base, expected, original)

        for name, met in (("adapter", met_adapter), ("base", met_base)):
            a = agg[name]
            a["exact"] += int(met["exact"])
            a["valid"] += int(met["json_valid"])
            a["fact_correct"] += met["facts_correct"]
            a["fact_predicted"] += met["facts_predicted"]
            a["fact_expected"] += met["facts_expected"]
            a["bad_evidence"] += met["bad_evidence"]

        rec = {
            "index": i, "input": original, "expected": expected,
            "adapter": {"raw": raw_adapter, "parsed": parsed_adapter, **met_adapter},
            "base": {"raw": raw_base, "parsed": parsed_base, **met_base}
        }
        w.write(json.dumps(rec, ensure_ascii=False) + chr(10))
        w.flush()
        if i < 6:
            print("CASE", i, "INPUT", original,
                  "EXPECTED", canonical(expected),
                  "V2", repr(raw_adapter[:700]),
                  "BASE", repr(raw_base[:700]), flush=True)
        if (i + 1) % 5 == 0:
            print("PROGRESS", i + 1, "/", N,
                  "V2 exact", agg["adapter"]["exact"],
                  "base exact", agg["base"]["exact"], flush=True)
        del x, y_adapter, y_base

summary = {"examples": N, "elapsed_s": round(time.time() - start, 1), "results": {}}
for name, a in agg.items():
    summary["results"][name] = {
        **a,
        "exact_rate": round(a["exact"] / N, 4),
        "valid_json_rate": round(a["valid"] / N, 4),
        "fact_precision": round(a["fact_correct"] / max(1, a["fact_predicted"]), 4),
        "fact_recall": round(a["fact_correct"] / max(1, a["fact_expected"]), 4),
        "evidence_error_count": a["bad_evidence"]
    }
SUMMARY.write_text(json.dumps(summary, ensure_ascii=False, indent=2), encoding="utf-8")
print("V2_AB_SUMMARY", json.dumps(summary, ensure_ascii=False), flush=True)