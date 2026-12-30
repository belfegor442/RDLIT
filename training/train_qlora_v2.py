import os,json,time,torch
from pathlib import Path
from datasets import Dataset
from unsloth import FastLanguageModel
from trl import SFTConfig,SFTTrainer
ROOT=Path(r'D:\NorthAssembly\RDLIT\training'); MODEL='Qwen/Qwen3-4B-Instruct-2507'; SEQ=768
OUT=ROOT/'outputs'/'rdlit-qwen3-4b-qlora-v2'; ADAPTER=ROOT/'adapters'/'rdlit-qwen3-4b-qlora-v2'
OUT.mkdir(parents=True,exist_ok=True); ADAPTER.mkdir(parents=True,exist_ok=True)
if not torch.cuda.is_available(): raise RuntimeError('CUDA unavailable; refusing CPU training')
print('GPU',torch.cuda.get_device_name(0),'VRAM_GB',round(torch.cuda.get_device_properties(0).total_memory/1024**3,2),flush=True)
model,tok=FastLanguageModel.from_pretrained(model_name=MODEL,max_seq_length=SEQ,dtype=torch.bfloat16,load_in_4bit=True)
model=FastLanguageModel.get_peft_model(model,r=8,target_modules=['q_proj','k_proj','v_proj','o_proj','gate_proj','up_proj','down_proj'],lora_alpha=16,lora_dropout=0,bias='none',use_gradient_checkpointing='unsloth',random_state=20261212,max_seq_length=SEQ)
# Use prompt-completion records so the loss is applied only to the desired assistant JSON, not the system/user prompt.
rows=[]
for split in ['train','validation']:
 data=[]
 for line in (ROOT/'dataset'/f'{split}.jsonl').read_text(encoding='utf-8').splitlines():
  row=json.loads(line); msgs=row['messages']
  system=msgs[0]['content']+' No incluyas razonamiento, etiquetas <think> ni llamadas a herramientas. La respuesta debe comenzar directamente con un objeto JSON.'
  prompt_msgs=[{'role':'system','content':system},msgs[1]]
  prompt=tok.apply_chat_template(prompt_msgs,tokenize=False,add_generation_prompt=True)
  completion=msgs[2]['content']+'<|im_end|>'
  data.append({'prompt':prompt,'completion':completion})
 rows.append(Dataset.from_list(data))
train,valid=rows
print('TRAIN',len(train),'VALID',len(valid),flush=True)
print('PROMPT_TAIL',repr(train[0]['prompt'][-100:]),'COMPLETION_HEAD',repr(train[0]['completion'][:100]),flush=True)
args=SFTConfig(output_dir=str(OUT),max_length=SEQ,packing=False,completion_only_loss=True,per_device_train_batch_size=1,per_device_eval_batch_size=1,gradient_accumulation_steps=8,num_train_epochs=1,learning_rate=1.0e-5,lr_scheduler_type='cosine',warmup_ratio=0.05,optim='adamw_8bit',weight_decay=0.01,bf16=True,fp16=False,gradient_checkpointing=True,logging_steps=5,save_strategy='epoch',save_total_limit=1,eval_strategy='epoch',report_to='none',seed=20261212,data_seed=20261212,dataloader_num_workers=0,dataset_num_proc=1,max_grad_norm=0.3)
trainer=SFTTrainer(model=model,args=args,train_dataset=train,eval_dataset=valid,processing_class=tok)
start=time.time(); result=trainer.train()
print('TRAIN_METRICS',json.dumps(result.metrics,ensure_ascii=False),flush=True)
model.save_pretrained(str(ADAPTER)); tok.save_pretrained(str(ADAPTER))
metrics={'model':MODEL,'dataset_train':len(train),'dataset_validation':len(valid),'sequence_length':SEQ,'epochs':1,'lora_rank':8,'learning_rate':1e-5,'completion_only_loss':True,'gpu':torch.cuda.get_device_name(0),'elapsed_seconds':round(time.time()-start,2),'train_metrics':result.metrics}
(ADAPTER/'training_metrics.json').write_text(json.dumps(metrics,ensure_ascii=False,indent=2),encoding='utf-8')
print('TRAINING_V2_COMPLETE',json.dumps(metrics,ensure_ascii=False),flush=True)