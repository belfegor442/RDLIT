import json,re,time,torch
from pathlib import Path
from unsloth import FastLanguageModel
ROOT=Path(r"D:\NorthAssembly\RDLIT\training")
BASE_MODEL="unsloth/Qwen3-4B-Instruct-2507-unsloth-bnb-4bit"
DATA=ROOT/"dataset"/"stress-v6-unseen-fields.jsonl"
OUT=ROOT/"evaluation"/"v6-unseen-fields-base-results.jsonl"
if not torch.cuda.is_available(): raise RuntimeError("CUDA unavailable")
rows=[json.loads(s) for s in DATA.read_text(encoding="utf-8").splitlines() if s.strip()]
print("STRESS_CASES",len(rows),"GPU",torch.cuda.get_device_name(0),flush=True)
model,tok=FastLanguageModel.from_pretrained(model_name=BASE_MODEL,max_seq_length=768,dtype=torch.bfloat16,load_in_4bit=True)
FastLanguageModel.for_inference(model)
results=[]
expected_fact_total=0; fact_hits=0; fact_misses=0; unexpected_facts=0
valid_evidence=0; invalid_evidence=0; negative_cases=0; negative_false_facts=0
parse_fail=0; exact_cases=0
start=time.time()
for i,row in enumerate(rows,1):
    msgs=row["messages"]; original=msgs[1]["content"].split("ORIGINAL TEXT:\n",1)[1]
    expected=json.loads(msgs[2]["content"])
    prompt=tok.apply_chat_template(msgs[:2],tokenize=False,add_generation_prompt=True,enable_thinking=False)
    enc=tok(prompt,return_tensors="pt").to("cuda")
    with torch.inference_mode():
        out=model.generate(**enc,max_new_tokens=180,do_sample=False,use_cache=True,pad_token_id=tok.eos_token_id)
    generated=tok.decode(out[0][enc["input_ids"].shape[1]:],skip_special_tokens=True).strip()
    parsed=None
    try:
        m=re.search(r"\{.*\}",generated,re.S)
        if m: parsed=json.loads(m.group(0))
    except Exception: pass
    if parsed is None:
        parse_fail+=1; predicted=[]
    else:
        predicted=parsed.get("facts",[]) if isinstance(parsed.get("facts",[]),list) else []
        if all(parsed.get(k)==expected.get(k) for k in ("persons","facts","review")): exact_cases+=1
    exp=expected["facts"]; expected_fact_total+=len(exp)
    for f in exp:
        if f in predicted: fact_hits+=1
        else: fact_misses+=1
    for f in predicted:
        if f not in exp: unexpected_facts+=1
        ev=f.get("evidence","") if isinstance(f,dict) else ""
        sub=f.get("subject_name","") if isinstance(f,dict) else ""
        if ev and ev in original and (not sub or sub in ev): valid_evidence+=1
        else: invalid_evidence+=1
    if not exp:
        negative_cases+=1
        if predicted: negative_false_facts+=len(predicted)
    results.append({"case_id":row["case_id"],"input":original,"expected":expected,"generated":generated,"parsed":parsed,"target_facts_found":[f for f in exp if f in predicted]})
    if i%5==0: print(f"STRESS_EVALUATED {i}/{len(rows)} hits={fact_hits}/{expected_fact_total} parse_fail={parse_fail} unexpected={unexpected_facts}",flush=True)
OUT.parent.mkdir(parents=True,exist_ok=True)
OUT.write_text("".join(json.dumps(x,ensure_ascii=False)+"\n" for x in results),encoding="utf-8")
summary={
 "cases":len(rows),"positive_fact_targets":expected_fact_total,"exact_fact_hits":fact_hits,
 "fact_recall":round(fact_hits/expected_fact_total,4) if expected_fact_total else None,
 "missed_target_facts":fact_misses,"unexpected_fact_predictions":unexpected_facts,
 "valid_literal_evidence":valid_evidence,"invalid_literal_evidence":invalid_evidence,
 "negative_cases":negative_cases,"negative_false_fact_predictions":negative_false_facts,
 "parse_failures":parse_fail,"exact_case_matches":exact_cases,
 "elapsed_seconds":round(time.time()-start,1),"base_model":BASE_MODEL,"results":str(OUT)
}
(ROOT/"evaluation"/"v6-unseen-fields-base-summary.json").write_text(json.dumps(summary,ensure_ascii=False,indent=2),encoding="utf-8")
print("UNSEEN_STRESS_SUMMARY",json.dumps(summary,ensure_ascii=False),flush=True)