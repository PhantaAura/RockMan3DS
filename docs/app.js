/* RockMan3DS — 100% Client-Side Browser Disc Extractor & SD Package Builder
 *
 * Parses a user's legal Mega Man Legends (USA, SLUS-00603) Track 1 .bin (Mode2/2352)
 * locally in the browser using File.slice() — zero data is ever uploaded!
 *
 * Supports:
 *   1. Direct write to 3DS SD card folder (Chrome/Edge File System Access API)
 *   2. Instant STORE-mode .zip download (all browsers — Chrome, Safari, Firefox)
 */
(function (global) {
  "use strict";

  const EXPECTED_ROCK_NEO_SHA1 = "ffc08fd2b6113e84dc0e75ba63a4feaca0eb1d46";
  const RELEASE_BASE = "https://github.com/PhantaAura/RockMan3DS/releases/latest/download";
  const CIA_URL = `${RELEASE_BASE}/RockMan3DS.cia`;
  const DSX_URL = `${RELEASE_BASE}/RockMan3DS.3dsx`;
  const UNISTORE_URL = "https://phantaaura.github.io/RockMan3DS/unistore/rockman3ds.unistore";

  /* --- CRC32 for standard ZIP files --- */
  const CRC_TABLE = new Uint32Array(256);
  for (let i = 0; i < 256; i++) {
    let c = i;
    for (let k = 0; k < 8; k++) c = (c & 1) ? (0xEDB88320 ^ (c >>> 1)) : (c >>> 1);
    CRC_TABLE[i] = c >>> 0;
  }
  function crc32(bytes) {
    let c = 0xFFFFFFFF;
    for (let i = 0; i < bytes.length; i++) {
      c = CRC_TABLE[(c ^ bytes[i]) & 0xFF] ^ (c >>> 8);
    }
    return (c ^ 0xFFFFFFFF) >>> 0;
  }

  /* --- Lightweight STORE-mode ZIP builder (stores Uint8Array parts into a Blob, zero compression CPU!) --- */
  class StoreZipBuilder {
    constructor() {
      this.parts = [];
      this.central = [];
      this.offset = 0;
    }
    addFile(name, data) {
      const nameBytes = new TextEncoder().encode(name);
      const crc = crc32(data);
      const size = data.byteLength;

      const lfh = new ArrayBuffer(30 + nameBytes.length);
      const lv = new DataView(lfh);
      lv.setUint32(0, 0x04034b50, true);
      lv.setUint16(4, 20, true);
      lv.setUint16(6, 0x0800, true); // UTF-8
      lv.setUint16(8, 0, true);      // STORE
      lv.setUint16(10, 0, true);
      lv.setUint16(12, 0x21, true);
      lv.setUint32(14, crc, true);
      lv.setUint32(18, size, true);
      lv.setUint32(22, size, true);
      lv.setUint16(26, nameBytes.length, true);
      lv.setUint16(28, 0, true);
      new Uint8Array(lfh, 30).set(nameBytes);

      this.parts.push(new Uint8Array(lfh), data);

      const cfh = new ArrayBuffer(46 + nameBytes.length);
      const cv = new DataView(cfh);
      cv.setUint32(0, 0x02014b50, true);
      cv.setUint16(4, 20, true);
      cv.setUint16(6, 20, true);
      cv.setUint16(8, 0x0800, true);
      cv.setUint16(10, 0, true);
      cv.setUint16(12, 0, true);
      cv.setUint16(14, 0x21, true);
      cv.setUint32(16, crc, true);
      cv.setUint32(20, size, true);
      cv.setUint32(24, size, true);
      cv.setUint16(28, nameBytes.length, true);
      cv.setUint16(30, 0, true);
      cv.setUint16(32, 0, true);
      cv.setUint16(34, 0, true);
      cv.setUint16(36, 0, true);
      cv.setUint32(38, 0, true);
      cv.setUint32(42, this.offset, true);
      new Uint8Array(cfh, 46).set(nameBytes);
      this.central.push(new Uint8Array(cfh));

      this.offset += 30 + nameBytes.length + size;
    }
    toBlob() {
      let centralSize = 0;
      for (const c of this.central) centralSize += c.byteLength;

      const eocd = new ArrayBuffer(22);
      const ev = new DataView(eocd);
      ev.setUint32(0, 0x06054b50, true);
      ev.setUint16(4, 0, true);
      ev.setUint16(6, 0, true);
      ev.setUint16(8, this.central.length, true);
      ev.setUint16(10, this.central.length, true);
      ev.setUint32(12, centralSize, true);
      ev.setUint32(16, this.offset, true);
      ev.setUint16(20, 0, true);

      return new Blob([...this.parts, ...this.central, new Uint8Array(eocd)], {
        type: "application/zip",
      });
    }
  }

  /* --- ISO-9660 + PS1 Mode2/2352 Reader (works on Browser File or Node buffer adapter) --- */
  async function readSlice(file, start, len) {
    const ab = await file.slice(start, start + len).arrayBuffer();
    return new Uint8Array(ab);
  }

  async function detectDiscFormat(file) {
    // 1. MAME CHD v5 CD-ROM (.chd)
    if (global.RockManCHD && await global.RockManCHD.ChdCdReader.isChd(file)) {
      const chd = await global.RockManCHD.ChdCdReader.open(file);
      const sec16 = await chd.readSectorsRaw2352(16, 1);
      const pvd = sec16.subarray(24, 24 + 2048);
      if (pvd[1] === 0x43 && pvd[2] === 0x44 && pvd[3] === 0x30 && pvd[4] === 0x30 && pvd[5] === 0x31) {
        return { sectorSize: 2352, userOffset: 24, isRaw2352: true, isChd: true, chd, pvd };
      }
      throw new Error("CHD opened, but Track 1 sector 16 is not ISO-9660 (CD001).");
    }
    // 2. Mode2/2352 raw Track 1 .bin (sector 16 * 2352 + 24)
    const m2 = await readSlice(file, 16 * 2352 + 24, 2048);
    if (m2.length >= 6 && m2[1] === 0x43 && m2[2] === 0x44 && m2[3] === 0x30 && m2[4] === 0x30 && m2[5] === 0x31) {
      return { sectorSize: 2352, userOffset: 24, isRaw2352: true, isChd: false, chd: null, pvd: m2 };
    }
    // 3. 2048-byte .iso fallback
    const iso = await readSlice(file, 16 * 2048, 2048);
    if (iso.length >= 6 && iso[1] === 0x43 && iso[2] === 0x44 && iso[3] === 0x30 && iso[4] === 0x30 && iso[5] === 0x31) {
      return { sectorSize: 2048, userOffset: 0, isRaw2352: false, isChd: false, chd: null, pvd: iso };
    }
    return null;
  }

  async function readIsoFile(file, fmt, lba, size) {
    if (fmt.isChd) {
      return await fmt.chd.readIsoFile(lba, size);
    }
    const sectors = Math.ceil(size / 2048);
    if (!fmt.isRaw2352) {
      return await readSlice(file, lba * 2048, size);
    }
    // Read contiguous raw sectors in one slice, then strip 24B header + 280B EDC/ECC per sector
    const raw = await readSlice(file, lba * 2352, sectors * 2352);
    if (raw.length !== sectors * 2352) throw new Error("Truncated raw sector data.");
    const out = new Uint8Array(size);
    let rem = size;
    let dst = 0;
    for (let s = 0; s < sectors; s++) {
      const take = Math.min(rem, 2048);
      const srcOff = s * 2352 + 24;
      out.set(raw.subarray(srcOff, srcOff + take), dst);
      dst += take;
      rem -= take;
    }
    return out;
  }

  async function readRawSectors(file, fmt, lba, size) {
    const sectors = Math.ceil(size / 2048);
    if (fmt.isChd) {
      return await fmt.chd.readSectorsRaw2352(lba, sectors);
    }
    return await readSlice(file, lba * 2352, sectors * 2352);
  }

  async function walkIsoDir(file, fmt, lba, size, prefix) {
    if (size > 1048576 || prefix.split("/").length > 6) throw new Error("Invalid disc directory.");
    const data = await readIsoFile(file, fmt, lba, size);
    const dv = new DataView(data.buffer, data.byteOffset, data.byteLength);
    let pos = 0;
    const results = [];
    while (pos < data.length) {
      const reclen = data[pos];
      if (reclen === 0) {
        pos = (Math.floor(pos / 2048) + 1) * 2048;
        continue;
      }
      const elba = dv.getUint32(pos + 2, true);
      const esize = dv.getUint32(pos + 10, true);
      const flags = data[pos + 25];
      const namelen = data[pos + 32];
      if (!(namelen === 1 && (data[pos + 33] === 0 || data[pos + 33] === 1))) {
        let rawName = "";
        for (let i = 0; i < namelen; i++) rawName += String.fromCharCode(data[pos + 33 + i]);
        const name = rawName.split(";")[0];
        if (!/^[a-z0-9_][a-z0-9_.-]*$/i.test(name) || name.includes("..")) throw new Error("Unexpected disc filename.");
        const rel = prefix ? `${prefix}/${name}` : name;
        if (flags & 2) {
          const sub = await walkIsoDir(file, fmt, elba, esize, rel);
          for (const item of sub) results.push(item);
        } else {
          results.push({ lba: elba, size: esize, rel });
        }
      }
      pos += reclen;
    }
    return results;
  }

  async function sha1Hex(bytes) {
    const hashBuf = await crypto.subtle.digest("SHA-1", bytes);
    return Array.from(new Uint8Array(hashBuf))
      .map((b) => b.toString(16).padStart(2, "0"))
      .join("");
  }

  async function inspectDisc(file, translated = false) {
    const fmt = await detectDiscFormat(file);
    if (!fmt) {
      throw new Error("Not a valid PS1 disc image (.chd, .bin, or .iso). Please select Mega Man Legends (USA) .chd or Track 1 .bin.");
    }
    const dv = new DataView(fmt.pvd.buffer, fmt.pvd.byteOffset, fmt.pvd.byteLength);
    const rootLba = dv.getUint32(156 + 2, true);
    const rootSize = dv.getUint32(156 + 10, true);
    const files = await walkIsoDir(file, fmt, rootLba, rootSize, "");
    files.sort((a, b) => a.lba - b.lba);

    const sysCnf = files.find((f) => f.rel.toUpperCase() === "SYSTEM.CNF");
    let bootId = "";
    if (sysCnf) {
      try {
        const cnfBytes = await readIsoFile(file, fmt, sysCnf.lba, Math.min(sysCnf.size, 512));
        const cnfText = new TextDecoder("ascii").decode(cnfBytes);
        const m = cnfText.match(/([A-Z]{4}[_-]\d{3}\.\d{2})/i);
        if (m) bootId = m[1].toUpperCase().replace("_", "-").replace(".", "");
      } catch (_) {}
    }

    const KNOWN_UNSUPPORTED = {
      "SLES-01402": "Mega Man Legends (Europe PAL — SLES-01402)",
      "SLPS-01141": "Rockman DASH (Japan — SLPS-01141)",
      "SLPS-01680": "Rockman DASH (Japan PlayStation the Best — SLPS-01680)",
      "SLPM-86168": "Rockman DASH (Japan — SLPM-86168)",
      "SLPS-91119": "Rockman DASH (Japan — SLPS-91119)",
      "SLPS-02689": "Rockman DASH 2 (Japan — SLPS-02689)",
      "SLUS-01140": "Mega Man Legends 2 (USA — SLUS-01140)",
    };

    const rockNeo = files.find((f) => f.rel.toUpperCase() === "ROCK_NEO.EXE");
    if (!rockNeo) {
      if (bootId && KNOWN_UNSUPPORTED[bootId]) {
        throw new Error(`Detected ${KNOWN_UNSUPPORTED[bootId]}. RockMan3DS currently requires the USA SLUS-00603 release because the upstream matching decompilation (MegaManLegendsDecomp) targets USA SLUS-00603.`);
      }
      const idNote = bootId ? ` (detected disc ID ${bootId})` : "";
      throw new Error(`ROCK_NEO.EXE not found on this disc${idNote}. Please supply Mega Man Legends (USA, SLUS-00603) .chd or Track 1 .bin.`);
    }
    if (rockNeo.size !== 825344 || (translated && bootId !== "SLUS-00603")) throw new Error("Expected the US SLUS-00603 executable layout.");
    const exeBytes = await readIsoFile(file, fmt, rockNeo.lba, rockNeo.size);
    const sha1 = await sha1Hex(exeBytes);
    if (!translated && sha1 !== EXPECTED_ROCK_NEO_SHA1) {
      if (bootId && KNOWN_UNSUPPORTED[bootId]) {
        throw new Error(`Detected ${KNOWN_UNSUPPORTED[bootId]} (ROCK_NEO.EXE SHA-1 ${sha1.slice(0, 12)}...). RockMan3DS currently requires the USA SLUS-00603 build because the upstream matching C decompilation targets USA SLUS-00603 offsets & English font tables.`);
      }
      const idNote = bootId ? ` [${bootId}]` : "";
      throw new Error(`ROCK_NEO.EXE SHA-1 mismatch${idNote} (got ${sha1.slice(0, 12)}..., expected USA SLUS-00603 ${EXPECTED_ROCK_NEO_SHA1.slice(0, 12)}...).`);
    }

    const xaCount = files.filter((f) => f.rel.toUpperCase().endsWith(".XA")).length;
    const datCount = files.filter((f) => f.rel.toUpperCase().startsWith("CDDATA/DAT/")).length;

    return { fmt, files, sha1, xaCount, datCount, bootId };
  }

  function buildDiscLbaTxt(files) {
    const text = files.map((f) => `${f.lba}\t${f.size}\t${f.rel}\n`).join("");
    return new TextEncoder().encode(text);
  }

  function formatBytes(n) {
    if (n >= 1024 * 1024) return `${(n / (1024 * 1024)).toFixed(1)} MiB`;
    if (n >= 1024) return `${(n / 1024).toFixed(1)} KiB`;
    return `${n} B`;
  }

  // Export core engine for Node.js verification tests as well as Browser UI
  global.RockManExtractor = {
    EXPECTED_ROCK_NEO_SHA1,
    CIA_URL,
    DSX_URL,
    StoreZipBuilder,
    inspectDisc: file => inspectDisc(file),
    inspectTranslation: file => inspectDisc(file, true),
    readIsoFile,
    readRawSectors,
    buildDiscLbaTxt,
  };

  /* --- Browser UI Wiring --- */
  if (typeof document === "undefined") return;

  let currentFile = null;
  let currentDisc = null;

  const $ = (id) => document.getElementById(id);

  function setStatus(kind, html) {
    const el = $("discStatus");
    el.className = `status-box status-${kind}`;
    el.innerHTML = html;
    el.hidden = false;
  }

  function setProgress(pct, label) {
    $("progressWrap").hidden = false;
    $("progressBar").style.width = `${Math.max(0, Math.min(100, pct))}%`;
    $("progressLabel").textContent = label;
  }

  async function handleFileSelected(file) {
    if (!file) return;
    currentFile = file;
    $("packBuild").disabled = true;
    currentDisc = null;
    $("buildActions").classList.add("disabled");
    $("btnBuildZip").disabled = true;
    if ($("btnWriteSd")) $("btnWriteSd").disabled = true;

    setStatus("info", `Inspecting <strong>${file.name}</strong> (${formatBytes(file.size)}) locally in your browser...`);
    try {
      const disc = await inspectDisc(file);
      if (currentFile !== file) return;
      currentDisc = disc;
      const indexBytes = buildDiscLbaTxt(disc.files).byteLength;
      for (const full of [true, false]) {
        const size = getSelectedFiles(disc, full).reduce((sum, file) => sum +
          (/\.xa$/i.test(file.rel) ? Math.ceil(file.size / 2048) * 2352 : file.size), indexBytes);
        $(full ? "fullSize" : "compactSize").textContent = formatBytes(size);
      }
      $("packBuild").disabled = false;
      const modeNote = disc.fmt.isChd
        ? `CHD v5 (${disc.fmt.chd.header.compressors.filter(Boolean).join("/")}, full XA voice & music supported)`
        : disc.fmt.isRaw2352
          ? "Mode 2 / 2352 raw .bin (full XA voice & music supported)"
          : "2048-byte .iso (Compact mode only — use .chd or raw .bin for XA voices)";
      setStatus(
        "ok",
        `<strong>Verified: Mega Man Legends (USA · SLUS-00603)</strong><br>` +
        `SHA-1: <code>${disc.sha1}</code><br>` +
        `Format: ${modeNote} · ${disc.files.length} files (${disc.datCount} stage DATs, ${disc.xaCount} XA audio tracks)`
      );
      if (!disc.fmt.isRaw2352) {
        $("optCompact").checked = true;
        $("optFull").disabled = true;
      } else {
        $("optFull").disabled = false;
      }
      $("buildActions").classList.remove("disabled");
      $("btnBuildZip").disabled = false;
      if ($("btnWriteSd")) $("btnWriteSd").disabled = false;
    } catch (err) {
      if (currentFile !== file) return;
      setStatus("err", `<strong>Verification failed:</strong> ${err.message}`);
    }
  }

  function getSelectedFiles(disc, includeXa) {
    return disc.files.filter((f) => {
      const up = f.rel.toUpperCase();
      if (up.endsWith(".STR")) return false; // CAPCOM20.STR logo FMV is unused by ROCK_NEO.EXE
      if (!includeXa && up.endsWith(".XA")) return false;
      return true;
    });
  }

  async function extractToZip() {
    if (!currentFile || !currentDisc) return;
    const includeXa = $("optFull").checked && currentDisc.fmt.isRaw2352;
    const list = getSelectedFiles(currentDisc, includeXa);

    $("btnBuildZip").disabled = true;
    if ($("btnWriteSd")) $("btnWriteSd").disabled = true;

    try {
      const zip = new StoreZipBuilder();
      zip.addFile("3ds/RockMan3DS/disc_lba.txt", buildDiscLbaTxt(currentDisc.files));

      let totalBytes = 0;
      for (let i = 0; i < list.length; i++) {
        const f = list[i];
        const isXa = f.rel.toUpperCase().endsWith(".XA");
        const bytes = isXa
          ? await readRawSectors(currentFile, currentDisc.fmt, f.lba, f.size)
          : await readIsoFile(currentFile, currentDisc.fmt, f.lba, f.size);
        zip.addFile(`3ds/RockMan3DS/${f.rel}`, bytes);
        totalBytes += bytes.byteLength;
        if (i % 4 === 0 || i === list.length - 1) {
          setProgress(((i + 1) / list.length) * 95, `Extracting ${i + 1}/${list.length}: ${f.rel} (${formatBytes(totalBytes)})`);
          await new Promise((r) => setTimeout(r, 0));
        }
      }

      setProgress(98, "Finalizing RockMan3DS SD package (.zip)...");
      const blob = zip.toBlob();
      const url = URL.createObjectURL(blob);
      const a = document.createElement("a");
      a.href = url;
      a.download = includeXa ? "RockMan3DS-SD-Full.zip" : "RockMan3DS-SD-Compact.zip";
      document.body.appendChild(a);
      a.click();
      a.remove();
      setTimeout(() => URL.revokeObjectURL(url), 60000);

      setProgress(100, `Done! Downloaded ${a.download} (${formatBytes(blob.size)}) — extract to the root of your 3DS SD card, then install the matching RockMan3DS build!`);
    } catch (err) {
      setStatus("err", `<strong>Extraction error:</strong> ${err.message}`);
    } finally {
      $("btnBuildZip").disabled = false;
      if ($("btnWriteSd")) $("btnWriteSd").disabled = false;
    }
  }

  async function ensureSubDir(rootHandle, relDir) {
    let dir = rootHandle;
    for (const part of relDir.split("/").filter(Boolean)) {
      dir = await dir.getDirectoryHandle(part, { create: true });
    }
    return dir;
  }

  async function writeDirectlyToSd() {
    if (!currentFile || !currentDisc || !window.showDirectoryPicker) return;
    const includeXa = $("optFull").checked && currentDisc.fmt.isRaw2352;
    const list = getSelectedFiles(currentDisc, includeXa);

    try {
      const sdRoot = await window.showDirectoryPicker({ mode: "readwrite" });
      $("btnBuildZip").disabled = true;
      $("btnWriteSd").disabled = true;

      const baseDir = await ensureSubDir(sdRoot, "3ds/RockMan3DS");
      await ensureSubDir(baseDir, "mods");
      await ensureSubDir(baseDir, "saves");

      // Write disc_lba.txt
      const lbaFh = await baseDir.getFileHandle("disc_lba.txt", { create: true });
      const lbaWr = await lbaFh.createWritable();
      await lbaWr.write(buildDiscLbaTxt(currentDisc.files));
      await lbaWr.close();

      let totalBytes = 0;
      for (let i = 0; i < list.length; i++) {
        const f = list[i];
        const isXa = f.rel.toUpperCase().endsWith(".XA");
        const bytes = isXa
          ? await readRawSectors(currentFile, currentDisc.fmt, f.lba, f.size)
          : await readIsoFile(currentFile, currentDisc.fmt, f.lba, f.size);

        const parts = f.rel.split("/");
        const fileName = parts.pop();
        const targetDir = parts.length ? await ensureSubDir(baseDir, parts.join("/")) : baseDir;
        const fh = await targetDir.getFileHandle(fileName, { create: true });
        const wr = await fh.createWritable();
        await wr.write(bytes);
        await wr.close();

        totalBytes += bytes.byteLength;
        setProgress(((i + 1) / list.length) * 100, `Writing to SD ${i + 1}/${list.length}: ${f.rel} (${formatBytes(totalBytes)})`);
      }

      setProgress(100, `All ${list.length} files (${formatBytes(totalBytes)}) written directly to 3ds/RockMan3DS/! Now scan the FBI QR code below to install RockMan3DS on your 3DS HOME Menu.`);
    } catch (err) {
      if (err && err.name !== "AbortError") {
        setStatus("err", `<strong>SD write error:</strong> ${err.message}`);
      }
    } finally {
      $("btnBuildZip").disabled = false;
      $("btnWriteSd").disabled = false;
    }
  }

  document.addEventListener("DOMContentLoaded", () => {
    if ($("qrBox")) {
      // Render crisp FBI QR Code for RockMan3DS.cia + RockMan3DS UniStore QR Code
      $("qrBox").innerHTML = global.RockManQR.renderQRToSvg(CIA_URL, 210);
      if ($("qrUniBox")) {
        $("qrUniBox").innerHTML = global.RockManQR.renderQRToSvg(UNISTORE_URL, 175);
        $("uniUrlText").textContent = UNISTORE_URL;
      }
      $("ciaDirectLink").href = CIA_URL;
      $("dsxDirectLink").href = DSX_URL;
      $("qrUrlText").textContent = CIA_URL;
    }

    // Show direct-to-SD button on Chromium/Edge browsers that support File System Access API
    if (typeof window.showDirectoryPicker === "function") {
      $("btnWriteSd").hidden = false;
      $("sdHint").textContent = "After disc verification, choose the root of your 3DS SD card to write files directly.";
    }

    const dropZone = $("dropZone");
    const fileInput = $("fileInput");

    dropZone.addEventListener("click", () => fileInput.click());
    dropZone.addEventListener("keydown", (e) => {
      if (e.key === "Enter" || e.key === " ") { e.preventDefault(); fileInput.click(); }
    });
    fileInput.addEventListener("change", (e) => handleFileSelected(e.target.files[0]));

    dropZone.addEventListener("dragover", (e) => {
      e.preventDefault();
      dropZone.classList.add("dragover");
    });
    dropZone.addEventListener("dragleave", () => dropZone.classList.remove("dragover"));
    dropZone.addEventListener("drop", (e) => {
      e.preventDefault();
      dropZone.classList.remove("dragover");
      if (e.dataTransfer.files && e.dataTransfer.files[0]) {
        handleFileSelected(e.dataTransfer.files[0]);
      }
    });

    global.installPackUI(() => currentDisc && currentFile);
    $("btnBuildZip").addEventListener("click", extractToZip);
    $("btnWriteSd").addEventListener("click", writeDirectlyToSd);
  });
})(typeof window !== "undefined" ? window : globalThis);
