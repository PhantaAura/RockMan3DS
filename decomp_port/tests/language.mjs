// node decomp_port/tests/language.mjs [clean-track.bin translation.xdelta]
import assert from "node:assert/strict";
import {openAsBlob,readFileSync} from "node:fs";
import "../../docs/app.js";
import "../../docs/xdelta.js";
import "../../docs/language.js";
const {validateUI,nativeExe,sameXA,convert}=globalThis.RockManLanguage;
const blob=bytes=>new Blob([Uint8Array.from(bytes)]);
const enc=s=>new TextEncoder().encode(s);
const header=[214,195,196,0,0];
const clean=new Blob(["ABCD"]);
// Source COPY, ADD and overlapping target COPY.
const patch=[...header,1,4,0,12,9,0,1,4,2,33,20,2,19,4,0,8];
assert.equal(await (await applyXdelta(clean,blob(patch))).text(),"ABCD!!!!!");
await assert.rejects(applyXdelta(clean,blob(patch.slice(0,-1))));
await assert.rejects(applyXdelta(clean,blob([...header,1,8,0,0])));
await assert.rejects(applyXdelta(clean,blob([...header,4,12,1,0,1,1,0,0,0,0,0,65,2])));
await assert.rejects(applyXdelta(clean,blob([...header,0,8,1,0,1,1,0,65,2])));
console.log("PASS xdelta COPY, ADD, overlap, bad checksum, invalid lengths and truncation");
const a=new Uint8Array(2352*2),b=a.slice();
a[18]=b[18]=4;
b[12]=b[21]=b[2348]=42;
assert(sameXA(a,b));
b[2327]=1;
assert(!sameXA(a,b));
b[2327]=0;b[2352+17]=1;
assert(!sameXA(a,b));
const exe=new Uint8Array(825344),mod=exe.slice();
mod[0x7b700]=1;
nativeExe(exe,mod,[{lba:40,rel:"CDDATA/XA/TEST.XA"}]);
assert.equal(mod[0x734d0],40);
assert.equal(mod[0x7b700],1);
mod[0x1cb8]=42;
assert.throws(()=>nativeExe(exe,mod,[]));
console.log("PASS XA metadata, payload, channel, EXE data, native code rejection and XA relocation");
let keys;
for(const lang of ["template","es-419","es-ES","pt-BR","it"]){
  const bytes=readFileSync(new URL("../../docs/languages/"+lang+".tsv",import.meta.url));
  const labels=new TextDecoder().decode(validateUI(bytes)).trim().split("\n").map(line=>line.split("\t")[0]);
  if(!keys)keys=labels;
  assert.deepEqual(labels,keys);
}
for(const bad of ["","One\tA\nOne\tB","Room %02d\tSala %s","Key\t"+"a".repeat(193)]){
  assert.throws(()=>validateUI(enc(bad)));
}
console.log("PASS all dictionaries, duplicate keys, placeholder mismatches and oversize labels");
if(process.argv[2]){
  const file=await openAsBlob(process.argv[2]);
  const input=await openAsBlob(process.argv[3]);
  const selected=new File([input],process.argv[3]);
  const result=await convert(file,selected,{full:!process.argv.includes("--compact")});
  console.log("PASS local conversion",result.assets,"data files",result.audio,"XA files",result.subtitle?"with subtitle adapter":"");
}
