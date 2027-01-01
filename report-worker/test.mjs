import assert from "node:assert/strict";
import api from "./worker.mjs";
import { readFileSync } from "node:fs";
const sample = "RockMan3DS v1.5.4 r16\nModel New 3DS XL\nIssue Crash\nLog -1\nDescription After the door opens\n";
const writes=[];
const allow={limit:async()=>({success:true})};
const env={LIMIT:allow,TOTAL:allow,REPORTS:{put:async(k,t,o)=>{writes.push([k,t,o])}}};
const post=(text,bindings=env,route="/v1/reports")=>api.fetch(new Request("https://worker.invalid"+route,{
  method:"POST",headers:{"Content-Type":"text/plain; charset=utf-8","Content-Length":String(Buffer.byteLength(text))},body:text
}),bindings);
const saved=await post(sample);
assert.equal(saved.status,201);
assert.match(saved.headers.get("X-Report-ID"),/^[a-f0-9]{12}$/);
assert.equal(writes[0][1],sample);
assert.equal(writes[0][2].expirationTtl,2592000);
assert.match(writes[0][0],/^mml1\/\d{4}-\d{2}-\d{2}\/[a-f0-9-]{36}\.txt$/);
assert.equal((await api.fetch(new Request("https://worker.invalid/v1/reports"),env)).status,405);
assert.equal((await post(sample.repeat(100))).status,413);
assert.equal((await post(sample+"sdmc:/file\n")).status,400);
assert.equal((await post(sample.replace("-1","1")+"ERR: sdmc:/file\n")).status,400);
assert.equal((await post(sample.replace("After the door opens","  "))).status,400);
assert.equal((await post(sample,{...env,LIMIT:{limit:async()=>({success:false})}})).status,429);
assert.equal((await post(sample,{...env,REPORTS:{put:async()=>{throw Error()}}})).status,503);
assert.equal(writes.length,1);
if(process.argv[2])assert.equal((await post(readFileSync(process.argv[2],"utf8"))).status,201);
console.log("PASS private reports, validation, receipts, limits and storage errors");
const second = sample.replace("RockMan3DS v1.5.4 r16","RockManDash2 Preview 1").replace("Log -1","Log 1")+
  "Session Preview 1\nFrame 120 stage 12/2 mode 3 fps 29.9 KB 14000 underruns 0\n";
const route2="/v1/dash2/reports";
assert.equal((await post(second)).status,400);
assert.equal((await post(sample,env,route2)).status,400);
assert.equal((await post(second+"sdmc:/saves/file\n",env,route2)).status,400);
assert.equal((await post(second,env,route2)).status,201);
assert.match(writes.at(-1)[0],/^mml2\//);
assert.equal(writes.at(-1)[1],second);
assert.equal(writes.at(-1)[2].expirationTtl,2592000);
console.log("PASS separate MML2 route, format, retention and storage prefix");
