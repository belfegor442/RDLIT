import os, json, time, traceback
from pathlib import Path
os.environ.setdefault('HF_HOME', r'D:\NorthAssembly\RDLIT\training\hf_cache')
os.environ.setdefault('TOKENIZERS_PARALLELISM','false')
os.environ.setdefault('WANDB_DISABLED','true')
import torch
from datasets import load_dataset
from unsloth import FastLanguageModel
from trl import SFTConfig, SFTTrainer
ROOT=Path(r'D:\NorthAssembly\RDLIT\training')
MODEL='Qwen/Qwen3-4B-Instruct-2507'
SEQ=768
OUT=ROOT/'outputs'/'rdlit-qwen3-4b-qlora-v1'
ADAPTER=ROOT/'adapters'/'rdlit-qwen3-4b-qlora-v1'
OUT.mkdir(parents=True,exist_ok=True); ADAPTER.mkdir(parents=True,exist_ok=True)
if not torch.cuda.is_available(): raise RuntimeError('CUDA is unavailable; refusing CPU training.')
print(f'GPU={torch.cuda.get_device_name(0)} VRAM_GB={torch.cuda.get_device_properties(0).total_memory/1024**3:.2f} BF16={torch.cuda.is_bf16_supported()}',flush=True)
print('Loading 4-bit base model:',MODEL,flush=True)
model,tokenizer=FastLanguageModel.from_pretrained(model_name=MODEL,max_seq_length=SEQ,dtype=torch.bfloat16,load_in_4bit=True,trust_remote_code=False)
model=FastLanguageModel.get_peft_model(model,r=8,target_modules=['q_proj','k_proj','v_proj','o_proj','gate_proj','up_proj','down_proj'],lora_alpha=16,lora_dropout=0,bias='none',use_gradient_checkpointing='unsloth',random_state=20261211,max_seq_length=SEQ)
print('Loading synthetic train/validation datasets',flush=True)
train=load_dataset('json',data_files=str(ROOT/'dataset'/'train.jsonl'),split='train')
valid=load_dataset('json',data_files=str(ROOT/'dataset'/'validation.jsonl'),split='train')
def format_row(row):
    return {'text':tokenizer.apply_chat_template(row['messages'],tokenize=False,add_generation_prompt=False)}
train=train.map(format_row,remove_columns=train.column_names,desc='Formatting train conversations')
valid=valid.map(format_row,remove_columns=valid.column_names,desc='Formatting validation conversations')
print(f'TRAIN={len(train)} VALIDATION={len(valid)}',flush=True)
args=SFTConfig(output_dir=str(OUT),dataset_text_field='text',max_length=SEQ,packing=False,per_device_train_batch_size=1,per_device_eval_batch_size=1,gradient_accumulation_steps=8,num_train_epochs=2,learning_rate=1.0e-4,lr_scheduler_type='cosine',warmup_ratio=0.03,optim='adamw_8bit',weight_decay=0.01,bf16=True,fp16=False,gradient_checkpointing=True,logging_steps=5,save_strategy='epoch',save_total_limit=2,eval_strategy='epoch',report_to='none',seed=20261211,data_seed=20261211,dataloader_num_workers=0,dataset_num_proc=1,max_grad_norm=0.3)
trainer=SFTTrainer(model=model,args=args,train_dataset=train,eval_dataset=valid,processing_class=tokenizer)
start=time.time()
result=trainer.train()
print('TRAINING_METRICS',json.dumps(result.metrics,ensure_ascii=False),flush=True)
print('Saving LoRA adapter',ADAPTER,flush=True)
model.save_pretrained(str(ADAPTER)); tokenizer.save_pretrained(str(ADAPTER))
metrics={'model':MODEL,'dataset_train':len(train),'dataset_validation':len(valid),'sequence_length':SEQ,'epochs':2,'lora_rank':8,'gpu':torch.cuda.get_device_name(0),'elapsed_seconds':round(time.time()-start,2),'train_metrics':result.metrics}
(ADAPTER/'training_metrics.json').write_text(json.dumps(metrics,ensure_ascii=False,indent=2),encoding='utf-8')
print('TRAINING COMPLETE',json.dumps(metrics,ensure_ascii=False),flush=True)