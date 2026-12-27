// Standalone, opt-in conversion. No translation data is part of the base ZIP.
(function(root){
  "use strict";
  const e = root.RockManExtractor;
  const folder = "3ds/RockMan3DS/language/";
  const layout = "ba2cd04c9e07709e210f069a6776460f7d93ad0b4ec6c683e76a6f9b82a36045";
  const hash = async bytes => Array.from(new Uint8Array(await crypto.subtle.digest("SHA-256",bytes)),
    b=>b.toString(16).padStart(2,"0")).join("");
  function requirePack(ok, message) { if(!ok) throw new Error(message); }
  function equal(a,b) {
    if(a.length!==b.length)return false;
    for(let i=0;i<a.length;i++)if(a[i]!==b[i])return false;
    return true;
  }
  // A rebuilt track often changes every sector timestamp and EDC. Only the
  // XA subheader and audio payload affect the native decoder.
  function sameXA(a,b) {
    if(a.length!==b.length || a.length%2352)return false;
    for(let start=0;start<a.length;start+=2352){
      // psx_snd.c uses the first subheader, then 18 ADPCM groups of 128 bytes.
      for(let i=start+16;i<start+20;i++)if(a[i]!==b[i])return false;
      if(a[start+18]&4)
        for(let i=start+24;i<start+2328;i++)if(a[i]!==b[i])return false;
    }
    return true;
  }
  function nativeExe(clean, exe, files) {
    const view = new DataView(exe.buffer,exe.byteOffset,exe.byteLength);
    const subtitle = view.getUint32(0xd7dc,true)===0x0802438b &&
      view.getUint32(0xd7e0,true)===0 && view.getUint32(0x543a8,true)===0x08024397 &&
      view.getUint32(0x543ac,true)===0;
    if(subtitle){
      // The native ring reader consumes the flag. Reset is already native.
      const hook = "d02c248c0a80023cc2270400010084300200801000000000b08744acd02c248c0100022440200400f9730008422004000a80013cec8e0108b08720ac";
      requirePack(equal(exe.subarray(0x8162c,0x81668),Uint8Array.from(hook.match(/../g),h=>parseInt(h,16))),"Unrecognized subtitle routine.");
      for(const [a,b] of [[0xd7dc,0xd7e4],[0x543a8,0x543b0],[0x8162c,0x81668]])exe.set(clean.subarray(a,b),a);
    }
    requirePack(equal(clean.subarray(0,2048),exe.subarray(0,2048)) &&
      equal(clean.subarray(0x1cb8,0x70ec4),exe.subarray(0x1cb8,0x70ec4)),
      "This translation changes PS1 code that needs a separate native adaptation.");
    // Map by clean file ID, never by a translated file's position in the directory.
    for(let i=0;i<files.length;i++){
      const f=files[i], off=0x734d0+12*i;
      const sector=view.getUint32(off,true);
      const marker=sector & 0x80000000;
      requirePack(!marker || (subtitle && f.rel.startsWith("CDDATA/DAT/")),"Unknown CD flag.");
      if(f.rel.startsWith("CDDATA/DAT/")){
        requirePack((sector&0x7fffffff)===f.lba && view.getUint32(off+4,true)===f.size,
          "The translated file table disagrees with "+f.rel);
      }
      // Rebuilt discs can move XA even when their EXE still uses stock offsets.
      view.setUint32(off,f.lba|marker,true);
    }
    return subtitle;
  }
  function validateUI(bytes) {
    requirePack(bytes.length<=24576,"UI dictionary exceeds 24 KiB.");
    const lines=new TextDecoder("utf-8",{fatal:true}).decode(bytes).split(/\r?\n/);
    const seen=new Set();
    for(const line of lines){
      if(!line || line.startsWith("#"))continue;
      const [key,value,...rest]=line.split("\t");
      const formats=s=>(s.match(/%[0-9.l]*[dsuX%]|%/g)||[]).join("|");
      requirePack(key && value && !rest.length && !seen.has(key) && seen.size<256 &&
        new TextEncoder().encode(value).length<=192 && !/[\x00-\x1f\x7f]/.test(value) &&
        formats(key)===formats(value),"Invalid or duplicate UI entry: "+key);
      seen.add(key);
    }
    requirePack(seen.size,"Empty UI dictionary.");
    return new TextEncoder().encode(lines.join("\n"));
  }
  async function convert(file,patch,{full=true,ui,progress=()=>{}}={}){
    const base=await e.inspectDisc(file);
    requirePack(base.bootId==="SLUS-00603" && await hash(e.buildDiscLbaTxt(base.files))===layout,
      "Use the original US Track 1 with the standard file layout.");
    const zip=new e.StoreZipBuilder();
    if(ui)zip.addFile(folder+"ui.tsv",validateUI(ui));
    const raw=/\.(bin|iso|chd|img)$/i.test(patch.name);
    if(!raw)requirePack(base.fmt.isRaw2352 && !base.fmt.isChd,"Direct xdelta input requires a raw US Track 1 BIN.");
    const target=raw?patch:await root.applyXdelta(file,patch,n=>progress("Applying patch · "+Math.floor(n/1048576)+" MiB"));
    const disc=await e.inspectTranslation(target);
    requirePack(!full || (base.fmt.isRaw2352 && disc.fmt.isRaw2352),"Full voice packs require raw sectors on both discs.");
    const paths=new Map(disc.files.map(f=>[f.rel.toUpperCase(),f]));
    requirePack(paths.size===247 && disc.files.length===247,"Unexpected disc file count.");
    let end=0;
    for(const f of disc.files){
      requirePack(f.lba>=end && f.size>0 && f.size<=160*1048576,"Invalid or overlapping disc files.");
      end=f.lba+Math.ceil(f.size/2048);
      requirePack(end<=449849 && (disc.fmt.isChd || end*disc.fmt.sectorSize<=target.size),"Incomplete translated disc.");
    }
    const files=base.files.map(f=>{
      const b=paths.get(f.rel);
      requirePack(b && (b.size===f.size || (f.rel.startsWith("CDDATA/DAT/") && b.size<=2097152)),
        "Missing or incompatible asset: "+f.rel);
      return {...b,rel:f.rel};
    });
    const read=(blob,fmt,f,xa=false)=>(xa?e.readRawSectors:e.readIsoFile)(blob,fmt,f.lba,f.size);
    const exe=await read(target,disc.fmt,files[1]);
    const clean=await read(file,base.fmt,base.files[1]);
    const subtitle=nativeExe(clean,exe,files);
    let assets=0,audio=0;
    for(let i=3;i<files.length;i++){
      const f=files[i],xa=f.rel.endsWith(".XA");
      if(f.rel.endsWith(".STR") || (xa&&!full))continue;
      progress("Comparing "+f.rel+" · "+(i+1)+"/247");
      const old=await read(file,base.fmt,base.files[i],xa);
      const data=await read(target,disc.fmt,f,xa);
      requirePack(data.length===(xa?Math.ceil(f.size/2048)*2352:f.size),"Truncated "+f.rel);
      if(xa?sameXA(old,data):equal(old,data))continue;
      zip.addFile(folder+f.rel,data);
      f.rel="language/"+f.rel;
      if(xa)audio++;else assets++;
    }
    requirePack(assets||audio||!equal(clean,exe),"No translated content detected for this edition.");
    zip.addFile(folder+"ROCK_NEO.EXE",exe);
    zip.addFile(folder+"disc_lba.txt",e.buildDiscLbaTxt(files));
    return {blob:zip.toBlob(),assets,audio,subtitle};
  }
  root.RockManLanguage={convert,validateUI,nativeExe,sameXA};
})(globalThis);

globalThis.installPackUI = function(getDisc) {
  const el = id => document.getElementById(id);
  const locale = el("packLocale"), build = el("packBuild");
  const progress = message => { el("packStatus").textContent=message; };
  locale.onchange = () => { el("customRow").hidden=locale.value!=="custom"; };
  let busy=false;
  build.onclick=async () => {
    if(busy)return;
    const file=getDisc(), patch=el("packPatch").files[0], tag=locale.value;
    if(!file || !patch)return progress("Select your clean US disc above and a patch here.");
    busy=true;
    build.disabled=true;
    try{
      const full=el("optFull").checked;
      let ui;
      if(tag==="custom"){
        const custom=el("packCustom").files[0];
        if(!custom || custom.size>24576)throw new Error("Choose a UTF-8 .tsv file up to 24 KiB.");
        ui=new Uint8Array(await custom.arrayBuffer());
      }else if(tag && globalThis.localLabels?.[tag]){
        ui=new TextEncoder().encode(globalThis.localLabels[tag]);
      }else if(tag){
        if(location.protocol==="file:")throw new Error("For offline use choose Community translation and open languages/"+tag+".tsv.");
        const res=await fetch("languages/"+encodeURIComponent(tag)+".tsv");
        if(!res.ok)throw new Error("Could not load the touchscreen translation.");
        ui=new Uint8Array(await res.arrayBuffer());
      }
      progress("Checking original disc…");
      const pack=await globalThis.RockManLanguage.convert(file,patch,{full,ui,progress});
      if(getDisc()!==file || patch!==el("packPatch").files[0] || tag!==locale.value ||
          full!==el("optFull").checked)throw new Error("Selection changed. Build again.");
      const a=document.createElement("a");
      a.href=URL.createObjectURL(pack.blob);
      a.download="RockMan3DS-language-"+(tag||"en")+"-"+(full?"Full":"Compact")+".zip";
      document.body.appendChild(a);
      a.click();
      a.remove();
      setTimeout(()=>URL.revokeObjectURL(a.href),60000);
      progress("Built "+pack.assets+" changed data files and "+pack.audio+" XA tracks. "+
        (pack.subtitle?"Native subtitle support recognized. ":"")+"Keep the generated ZIP private.");
    }catch(err){progress(err.message);}
    finally{busy=false;build.disabled=!getDisc();}
  };
};
