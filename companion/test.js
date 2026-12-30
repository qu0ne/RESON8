const fs=require('fs'),cp=require('child_process'),vm=require('vm');
const html=fs.readFileSync(process.argv[2],'utf8');
let js=html.split('<script>')[1].split('</script>')[0];
js=js.split('/* ---- the page ---- */')[0];            // the link and the file code only
const ctx={TextDecoder,setTimeout,clearTimeout,btoa:s=>Buffer.from(s,'binary').toString('base64'),atob:s=>Buffer.from(s,'base64').toString('binary'),Uint8Array,Uint32Array,Promise,console,Date,JSON,String,Math,Error,Set};
vm.createContext(ctx); vm.runInContext(js+';this.Link=Link;this.fileOf=fileOf;this.readFile=readFile;this.crc32=crc32;',ctx);
const dev=cp.spawn(process.env.W8_FLASHTEST || '../reson8-files/w8_flashtest',['--device']);let buf='';
const link=new ctx.Link(b=>dev.stdin.write(Buffer.from(b).toString('hex')+'\n'));
dev.stdout.on('data',d=>{buf+=d;let i;while((i=buf.indexOf('\n'))>=0){const l=buf.slice(0,i);buf=buf.slice(i+1);if(l)link.take(Uint8Array.from(Buffer.from(l,'hex')));}});
let bad=0;const ok=(c,m)=>{console.log((c?'ok   ':'FAIL ')+m);if(!c)bad++;};
(async()=>{
  const h=await link.hello(); ok(h.used===((1<<0)|(1<<4)|(1<<17))&&h.slot===4&&h.npatch===128,'hello: '+JSON.stringify(h));
  const i4=await link.pinfo(4); ok(i4&&i4.pats===12,'project 5 info '+JSON.stringify(i4));
  const d4=await link.readProject(4,i4.size); ok(d4.length===i4.size,'project 5 read, '+d4.length+' B');
  const pts=[];for(let k=0;k<128;k++)pts.push({slot:k,...await link.getPatch(k)});const used=pts.filter(p=>p.used);ok(used.length===6&&used[1].name,'patches read: '+used.map(p=>p.name).join(', '));
  // a file round trip
  const file=JSON.parse(JSON.stringify(ctx.fileOf('everything',[{slot:4,bpm:i4.bpm,pats:i4.pats,data:d4}],used,h.ver,h.patchSize)));
  const back=ctx.readFile(file); ok(back.projects[0].data.length===d4.length&&ctx.crc32(back.projects[0].data)===ctx.crc32(d4)&&back.patches.length===6,'file: everything survives JSON');
  dev.stdin.write('RUN1\n'); let e='';try{await link.writeProject(9,d4);}catch(x){e=x.message;} ok(/PLAYING/.test(e),'refused while playing: '+e); dev.stdin.write('RUN0\n');
  await link.writeProject(9,back.projects[0].data); const h2=await link.hello(); ok(h2.used>>9&1,'project into P10');
  const i9=await link.pinfo(9); const d9=await link.readProject(9,i9.size); ok(ctx.crc32(d9)===ctx.crc32(d4)&&i9.pats===12,'P10 is P5, byte for byte');
  for(let k=0;k<6;k++)await link.putPatch(100+k,back.patches[k].rec); await link.savePatches();
  const p100=await link.getPatch(100),p105=await link.getPatch(105); ok(p100.used&&p100.name===used[0].name&&p105.name===used[5].name,'six patches into 101-106: '+p100.name+' .. '+p105.name);
  const junk=Uint8Array.from(d4);junk[0]=9;e='';try{await link.writeProject(10,junk);}catch(x){e=x.message;} ok(/NOT ACCEPTED/.test(e),'junk refused: '+e);
  // a bigger one: every chunk boundary
  console.log(bad?'COMPANION TESTS FAILED':'all companion tests passed'); dev.stdin.end(); process.exit(bad?1:0);
})().catch(x=>{console.log('FAIL',x.message);process.exit(1);});
