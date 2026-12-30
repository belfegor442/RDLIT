import os,json,re,time,torch
from pathlib import Path
from datasets import load_dataset
from unsloth import FastLanguageModel
ROOT=Path(r'D:\NorthAssembly\RDLIT\training')
ADAPTER=ROOT/'adapters'/'rdlit-qwen3-4b-qlora-v6-universal'
DATA=ROOT/'dataset'/'validation-v6-universal.jsonl'
OUT=ROOT/'evaluation'/'qlora-v1-validation-v6-universal.jsonl'
OUT.parent.mkdir(parents=True,exist_ok=True)
if not torch.cuda.is_available(): raise RuntimeError('CUDA unavailable')
print('Loading trained adapter on',torch.cuda.get_device_name(0),flush=True)
model,tokenizer=FastLanguageModel.from_pretrained(model_name=str(ADAPTER),max_seq_length=768,dtype=torch.bfloat16,load_in_4bit=True)
FastLanguageModel.for_inference(model)
ds=load_dataset('json',data_files=str(DATA),split='train')
results=[]; exact=0; parse_fail=0; evidence_ok=0; fact_count=0; correct_facts=0; review_correct=0; review_count=0
start=time.time()
for i,row in enumerate(ds):
    msgs=row['messages']; user=msgs[1]['content']; original=user.split('ORIGINAL TEXT:\n',1)[1]; expected=json.loads(msgs[2]['content'])
    prompt=tokenizer.apply_chat_template(msgs[:2],tokenize=False,add_generation_prompt=True,enable_thinking=False)
    inputs=tokenizer(prompt,return_tensors='pt').to('cuda')
    with torch.inference_mode():
        output=model.generate(**inputs,max_new_tokens=220,do_sample=False,use_cache=True,pad_token_id=tokenizer.eos_token_id)
    generated=tokenizer.decode(output[0][inputs['input_ids'].shape[1]:],skip_special_tokens=True).strip()
    generated=re.sub(r'^```(?:json)?\s*|\s*```$','',generated,flags=re.I).strip()
    parsed=None
    try:
        m=re.search(r'\{.*\}',generated,re.S)
        if m: parsed=json.loads(m.group(0))
    except Exception: pass
    if parsed is None: parse_fail+=1
    else:
        keys=['persons','facts','review']
        if all(parsed.get(k)==expected.get(k) for k in keys): exact+=1
        for f in parsed.get('facts',[]):
            fact_count+=1
            if f in expected.get('facts',[]): correct_facts+=1
            if f.get('evidence','') and f['evidence'] in original and f.get('subject_name','') in f.get('evidence',''): evidence_ok+=1
        for r in parsed.get('review',[]):
            review_count+=1
            if r in expected.get('review',[]): review_correct+=1
    results.append({'index':i,'input':original,'expected':expected,'generated':generated,'parsed':parsed,'exact_match':bool(parsed and all(parsed.get(k)==expected.get(k) for k in ['persons','facts','review']))})
    if (i+1)%10==0: print(f'EVALUATED {i+1}/{len(ds)} exact={exact} parse_fail={parse_fail}',flush=True)
    del inputs,output
with OUT.open('w',encoding='utf-8') as f:
    for r in results: f.write(json.dumps(r,ensure_ascii=False)+'\n')
summary={'examples':len(ds),'exact_match':exact,'exact_match_rate':round(exact/len(ds),4),'parse_failures':parse_fail,'fact_predictions':fact_count,'correct_fact_predictions':correct_facts,'fact_precision':round(correct_facts/fact_count,4) if fact_count else None,'valid_literal_evidence':evidence_ok,'review_predictions':review_count,'correct_review_predictions':review_correct,'elapsed_seconds':round(time.time()-start,1),'gpu':torch.cuda.get_device_name(0),'results_file':str(OUT)}
(ROOT/'evaluation'/'qlora-v6-universal-summary.json').write_text(json.dumps(summary,ensure_ascii=False,indent=2),encoding='utf-8')
print('EVALUATION SUMMARY',json.dumps(summary,ensure_ascii=False),flush=True)