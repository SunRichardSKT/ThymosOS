// SPDX-License-Identifier: AGPL-3.0-only
// Only injected by test_os_ui.cjs into the exported offline preview.
window.osPreview=(()=>{
 const rule=(label,mask=0,mood=1)=>({label,mask,count:1,window:5000,pose:0,hold:0,cooldown:1200,mood,level:65,minutes:10,beat:true})
 const inputs=['头顶','左手','右手','肩膀','后背','肚子','左脚','右脚'].map((name,id)=>({name,id,enabled:true,raw:120+id*35,on:1200}))
 let c={name:'小芽',character:'温柔，好奇，喜欢被轻轻抱着。',external:false,api:false,url:'',model:'',revision:1,
  parts:Array.from({length:16},(_,channel)=>({channel,name:''})),ttl:3000,immediate:false,
  low:3,high:30,mode:0,bpm:70,phoneCount:50,phoneMinutes:1440,aiCount:5,aiMinutes:10,
  rules:inputs.map(p=>rule('触摸',1<<p.id)),virtuals:[rule('摸头'),rule('握手',0,3),rule('拥抱',0,2)]}
 let entries=[],mood=0,start=0,duration=0,power=0
 const reset=()=>({
  bridge:false,direct:false,ports:[0,1,2].map(()=>({online:false,ready:false,active:false})),
  chips:[-1,-1,-1,-1],media:'off',brightness:15,threshold:400,heatLimit:0,distance:-1,badge:-1
 })
 let modules=reset()
 function simulate(cmd,now){
  const i=cmd.index,op=cmd.op,p=modules.ports[i]
  if(op==='off'){modules=reset();return}
  if(op==='links'){
   modules.bridge=cmd.bridge;modules.direct=cmd.direct
   modules.ports.forEach((p,j)=>{
    p.active=false;p.online=p.ready=j===2?cmd.direct:cmd.bridge
    p.values=j===2?[241,242,0,0]:[0,0,0,0]
   })
  }
  if(op==='set'){
   if(!p.ready||i===2)throw Error('未就绪')
   p.active=true;p.until=now+(i?1500:60000);p.values=cmd.values
  }
  if(op==='stop')p.active=false
  if(op==='bind'){
   if(cmd.channel<2||modules.chips.some((ch,n)=>ch===cmd.channel&&n!==i))throw Error('分支已占用')
   modules.chips[i]=cmd.channel
   if(i===0){modules.brightness=cmd.level;modules.breathe=cmd.breathe}
   if(i===1){modules.distance=320;modules.near=320<=cmd.limit;modules.threshold=cmd.limit}
   if(i===2)modules.xyz=[124,-85,231]
   if(i===3)modules.nose={c:24.1,rh:56.2,pa:101200,ohm:33000}
  }
  if(op==='unbind')modules.chips[i]=-1
  if(op==='learn'&&modules.chips[2]>=0)modules.badge=cmd.slot
  if(op==='baseline'&&modules.chips[3]>=0)modules.nose.change=0
  if(['snap','record','play','clear'].includes(op)){
   modules.media=({snap:'jpeg',record:'wav',play:'playing',clear:'off'})[op]
   modules.expires=now+60000;modules.played=now+2000
  }
 }
 return async(q,b)=>{
  const now=Date.now()
  if(b?.op==='module')simulate(b.command,now)
  for(const p of modules.ports)if(p.active&&now>=p.until)p.active=false
  if(modules.media==='playing'&&now>=modules.played)modules.media='wav'
  if(now>=modules.expires)modules.media='off'
  if(b?.op==='import'){
   c={...b.config,revision:c.revision+1};mood=duration=power=0
  }
  if(b?.op==='save')c={...b.config,revision:c.revision+1}
  if(b?.op==='stop'){c.mode=0;c.revision++}
  if(b?.op==='touch'){
   const r=c.virtuals[b.index]
   if(r.mood!==6){
    start=now;power=r.level;mood=r.mood
    duration=mood?Math.min(c.high,Math.max(c.low,r.minutes))*60:0
   }
   entries.unshift({...r,source:b.index+1,owner:0,beat:r.beat&&c.mode===1,when:now})
  }
  entries=entries.filter(e=>now-e.when<c.phoneMinutes*60000).slice(0,c.phoneCount)
  if(q.startsWith('?view=history')){
   const i=+new URLSearchParams(q).get('offset')
   return {total:entries.length,items:entries.slice(i,i+12).map(e=>({...e,age:(now-e.when)/1000}))}
  }
  const seconds=Math.max(0,duration-(now-start)/1000)
  const level=seconds?Math.round(power*(Math.pow(2,2*seconds/duration)-1)/3):0
  const body={drivers:["ads1115","bmi270","drv2605l","extensions"],active:0,uptime_ms:now,events:[],conflicts:0,output:'none'}
  const mapped=inputs.map(x=>{
   const slot=c.parts.findIndex(p=>p.channel===x.id)
   return {...x,slot:slot<0?null:slot}
  })
  return {modules,body,flashBytes:16777216,psramBytes:8388608,version:'doll-lab-0.7.0',device:'mock',recentCount:entries.length,recentVersion:start,
   latest:entries.length?{label:entries[0].label,source:entries[0].source,age:Math.floor((now-entries[0].when)/1000)}:undefined,
   config:q==='?view=config'||['stop','save','import'].includes(b?.op)?JSON.parse(JSON.stringify(c)):undefined,name:c.name,revision:c.revision,clock:now,
   ai:0,api:'off',waiting:0,mood:level?mood:0,seconds,level,mode:c.mode,bpm:c.bpm,heart:['off','ready','running'][c.mode],
   orientation:'+Z',reference:true,angle:12,storage:true,inputs:mapped}
 }
})()
