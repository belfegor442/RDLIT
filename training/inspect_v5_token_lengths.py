import json, statistics
from pathlib import Path
from transformers import AutoTokenizer

ROOT=Path(r"D:\NorthAssembly\RDLIT\training")
tok=AutoTokenizer.from_pretrained(
    str(ROOT/"adapters"/"rdlit-qwen3-4b-qlora-v4"),
    trust_remote_code=True, local_files_only=True
)
def scan(path):
    rows=[json.loads(x) for x in path.read_text(encoding="utf-8").splitlines() if x.strip()]
    prompt_lens=[]; total_lens=[]; trunc=[]
    for r in rows:
        m=r["messages"]
        p=tok.apply_chat_template(
            [{"role":"system","content":m[0]["content"]},m[1]],
            tokenize=True,add_generation_prompt=True
        )
        c=tok(m[2]["content"]+"<|im_end|>",add_special_tokens=False).input_ids
        prompt_lens.append(len(p)); total_lens.append(len(p)+len(c))
        if len(p)+len(c)>768: trunc.append((len(p),len(c),r.get("category","base")))
    return {"rows":len(rows),"prompt_min":min(prompt_lens),"prompt_p50":statistics.median(prompt_lens),
            "prompt_max":max(prompt_lens),"total_p50":statistics.median(total_lens),
            "total_max":max(total_lens),"over_768":len(trunc),"overflow_examples":trunc[:8]}
print("SYSTEM_TOKENS",len(tok("X",add_special_tokens=False).input_ids),flush=True)
for fname in ("train-v5.jsonl","validation-v5.jsonl"):
    print(fname,json.dumps(scan(ROOT/"dataset"/fname),ensure_ascii=False),flush=True)