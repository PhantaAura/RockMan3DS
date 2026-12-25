/* RockMan3DS — Pure Client-Side MAME CHD v5 CD-ROM Reader
 *
 * Supports all standard PS1 CD-ROM CHD v5 codecs created by chdman createcd:
 *   - cdlz (LZMA1 CD base + zlib subcode)
 *   - cdzl (zlib/deflate-raw CD base + zlib subcode)
 *   - cdzs (Zstandard/zstd CD base + zstd subcode — chdman 0.258+ default!)
 *   - none (uncompressed hunks) & self (deduplicated hunks)
 *
 * Reads lazily via File.slice() with an LRU hunk cache so 400+ MB PS1 CHDs
 * extract smoothly right in the browser with minimal RAM.
 */
(function (global) {
  "use strict";

  const CD_FRAME_DATA = 2352;
  const CD_FRAME_TOTAL = 2448;

  function decompressZstd(bytes) {
    const fz = global.fzstd || (typeof require === "function" ? require("./fzstd.js") : null);
    if (!fz || typeof fz.decompress !== "function") {
      throw new Error("Zstandard decoder (fzstd.js) failed to load. Please hard-refresh the page.");
    }
    return fz.decompress(bytes);
  }

  /* --- Pure-JS LZMA1 Decoder (lc=3, lp=0, pb=2 — MAME libchdr cdlz standard) --- */
  function decodeLzma1Raw(src, outLen, lc, lp, pb) {
    const out = new Uint8Array(outLen);
    let inPos = 0;

    // Range decoder init (5 bytes: first byte ignored, next 4 = code)
    let range = 0xFFFFFFFF >>> 0;
    let code = 0;
    inPos++; // skip leading 0x00 byte
    for (let i = 0; i < 4; i++) {
      code = ((code << 8) | (src[inPos++] || 0)) >>> 0;
    }

    const norm = () => {
      if ((range & 0xFF000000) === 0) {
        range = (range << 8) >>> 0;
        code = ((code << 8) | (src[inPos++] || 0)) >>> 0;
      }
    };

    const decodeBit = (probs, idx) => {
      const prob = probs[idx];
      const bound = ((range >>> 11) * prob) >>> 0;
      if (code < bound) {
        range = bound;
        probs[idx] = prob + ((2048 - prob) >>> 5);
        norm();
        return 0;
      } else {
        range = (range - bound) >>> 0;
        code = (code - bound) >>> 0;
        probs[idx] = prob - (prob >>> 5);
        norm();
        return 1;
      }
    };

    const decodeBitTree = (probs, base, numBits) => {
      let m = 1;
      for (let i = 0; i < numBits; i++) {
        m = (m << 1) | decodeBit(probs, base + m);
      }
      return m - (1 << numBits);
    };

    const decodeReverseBitTree = (probs, base, numBits) => {
      let m = 1;
      let sym = 0;
      for (let i = 0; i < numBits; i++) {
        const bit = decodeBit(probs, base + m);
        m = (m << 1) | bit;
        sym |= bit << i;
      }
      return sym;
    };

    const decodeDirectBits = (numBits) => {
      let res = 0;
      for (let i = numBits; i > 0; i--) {
        range >>>= 1;
        code = (code - range) >>> 0;
        const t = (code & 0x80000000) ? 0xFFFFFFFF : 0;
        code = (code + (range & t)) >>> 0;
        res = (res << 1) | (t ? 0 : 1);
        norm();
      }
      return res >>> 0;
    };

    const initProbs = (n) => new Uint16Array(n).fill(1024);

    class LenDecoder {
      constructor() {
        this.choice = initProbs(2);
        this.low = initProbs(16 * 8);
        this.mid = initProbs(16 * 8);
        this.high = initProbs(256);
      }
      decode(posState) {
        if (decodeBit(this.choice, 0) === 0) {
          return decodeBitTree(this.low, posState * 8, 3);
        }
        if (decodeBit(this.choice, 1) === 0) {
          return 8 + decodeBitTree(this.mid, posState * 8, 3);
        }
        return 16 + decodeBitTree(this.high, 0, 8);
      }
    }

    const posStateMask = (1 << pb) - 1;
    const lpMask = (1 << lp) - 1;
    const isMatch = initProbs(12 * 16);
    const isRep = initProbs(12);
    const isRepG0 = initProbs(12);
    const isRepG1 = initProbs(12);
    const isRepG2 = initProbs(12);
    const isRep0Long = initProbs(12 * 16);
    const posSlot = initProbs(4 * 64);
    const specPos = initProbs(115);
    const align = initProbs(16);
    const litProbs = initProbs(0x300 << (lc + lp));
    const lenDec = new LenDecoder();
    const repLenDec = new LenDecoder();

    let state = 0;
    let rep0 = 0, rep1 = 0, rep2 = 0, rep3 = 0;
    let outPos = 0;

    while (outPos < outLen) {
      const posState = outPos & posStateMask;
      if (decodeBit(isMatch, (state << 4) + posState) === 0) {
        // Literal byte
        const prevByte = outPos > 0 ? out[outPos - 1] : 0;
        const litState = ((outPos & lpMask) << lc) + (prevByte >>> (8 - lc));
        const base = litState * 0x300;
        let sym = 1;
        if (state >= 7) {
          let matchByte = outPos > rep0 ? out[outPos - rep0 - 1] : 0;
          do {
            const matchBit = (matchByte >>> 7) & 1;
            matchByte = (matchByte << 1) & 0xFF;
            const bit = decodeBit(litProbs, base + ((1 + matchBit) << 8) + sym);
            sym = (sym << 1) | bit;
            if (matchBit !== bit) break;
          } while (sym < 0x100);
        }
        while (sym < 0x100) {
          sym = (sym << 1) | decodeBit(litProbs, base + sym);
        }
        out[outPos++] = sym & 0xFF;
        state = state < 4 ? 0 : (state < 10 ? state - 3 : state - 6);
      } else {
        let len;
        if (decodeBit(isRep, state) === 1) {
          if (decodeBit(isRepG0, state) === 0) {
            if (decodeBit(isRep0Long, (state << 4) + posState) === 0) {
              // Short rep (1 byte)
              state = state < 7 ? 9 : 11;
              out[outPos] = out[outPos - rep0 - 1];
              outPos++;
              continue;
            }
          } else {
            let dist;
            if (decodeBit(isRepG1, state) === 0) {
              dist = rep1;
            } else {
              if (decodeBit(isRepG2, state) === 0) {
                dist = rep2;
              } else {
                dist = rep3;
                rep3 = rep2;
              }
              rep2 = rep1;
            }
            rep1 = rep0;
            rep0 = dist;
          }
          len = repLenDec.decode(posState) + 2;
          state = state < 7 ? 8 : 11;
        } else {
          rep3 = rep2;
          rep2 = rep1;
          rep1 = rep0;
          len = lenDec.decode(posState) + 2;
          state = state < 7 ? 7 : 10;
          const lenToPos = len - 2 < 4 ? len - 2 : 3;
          const slot = decodeBitTree(posSlot, lenToPos * 64, 6);
          if (slot >= 4) {
            const numDirect = (slot >>> 1) - 1;
            let dist = (2 | (slot & 1)) << numDirect;
            if (slot < 14) {
              dist += decodeReverseBitTree(specPos, dist - slot, numDirect);
            } else {
              dist += decodeDirectBits(numDirect - 4) << 4;
              dist += decodeReverseBitTree(align, 0, 4);
            }
            rep0 = dist >>> 0;
          } else {
            rep0 = slot;
          }
          if (rep0 === 0xFFFFFFFF) break; // EOS marker
        }
        for (let i = 0; i < len && outPos < outLen; i++) {
          out[outPos] = out[outPos - rep0 - 1];
          outPos++;
        }
      }
    }
    return out;
  }

  /* --- Inflate-Raw (browser native DecompressionStream, Node zlib fallback) --- */
  async function inflateRaw(bytes) {
    if (typeof DecompressionStream !== "undefined") {
      const ds = new DecompressionStream("deflate-raw");
      const writer = ds.writable.getWriter();
      writer.write(bytes);
      writer.close();
      const chunks = [];
      let total = 0;
      const reader = ds.readable.getReader();
      while (true) {
        const { done, value } = await reader.read();
        if (done) break;
        chunks.push(value);
        total += value.byteLength;
      }
      const out = new Uint8Array(total);
      let off = 0;
      for (const c of chunks) { out.set(c, off); off += c.byteLength; }
      return out;
    }
    if (typeof require === "function") {
      const zlib = require("zlib");
      const b = zlib.inflateRawSync(Buffer.from(bytes.buffer, bytes.byteOffset, bytes.byteLength));
      return new Uint8Array(b.buffer, b.byteOffset, b.byteLength);
    }
    throw new Error("Browser does not support DecompressionStream('deflate-raw').");
  }

  /* --- MSB-First Bitstream Reader for CHD v5 Hunk Map --- */
  class BitReader {
    constructor(bytes) {
      this.bytes = bytes;
      this.pos = 0;
      this.buf = 0;
      this.bits = 0;
    }
    peek(n) {
      while (this.bits < n) {
        this.buf = ((this.buf << 8) | (this.pos < this.bytes.length ? this.bytes[this.pos++] : 0)) >>> 0;
        this.bits += 8;
      }
      return (this.buf >>> (this.bits - n)) & ((1 << n) - 1);
    }
    remove(n) {
      this.bits -= n;
    }
    read(n) {
      if (n === 0) return 0;
      if (n <= 24) {
        const v = this.peek(n);
        this.remove(n);
        return v;
      }
      const hi = this.read(n - 16);
      const lo = this.read(16);
      return (hi * 65536) + lo;
    }
  }

  /* --- CHD v5 Canonical Huffman Table (16 symbols, max 8 bits) --- */
  function readRleHuffmanTree(br, numCodes, maxBits) {
    const lens = new Uint8Array(numCodes);
    let cur = 0;
    while (cur < numCodes) {
      const val = br.read(4);
      if (val !== 1) {
        lens[cur++] = val;
      } else {
        const val2 = br.read(4);
        if (val2 === 1) {
          lens[cur++] = 1;
        } else {
          const count = br.read(4) + 3;
          for (let i = 0; i < count && cur < numCodes; i++) lens[cur++] = val2;
        }
      }
    }

    // MAME libchdr assigns canonical codes from LONGEST bit length down to 1!
    const bithisto = new Uint32Array(maxBits + 1);
    for (let s = 0; s < numCodes; s++) {
      if (lens[s] > 0) bithisto[lens[s]]++;
    }
    let curstart = 0;
    for (let bitLen = maxBits; bitLen > 0; bitLen--) {
      const nextstart = (curstart + bithisto[bitLen]) >>> 1;
      bithisto[bitLen] = curstart;
      curstart = nextstart;
    }

    const tableSize = 1 << maxBits;
    const symTbl = new Uint8Array(tableSize);
    const lenTbl = new Uint8Array(tableSize);
    for (let sym = 0; sym < numCodes; sym++) {
      const bitLen = lens[sym];
      if (bitLen > 0) {
        const code = bithisto[bitLen]++;
        const shift = maxBits - bitLen;
        const start = code << shift;
        const end = (code + 1) << shift;
        for (let j = start; j < end; j++) {
          symTbl[j] = sym;
          lenTbl[j] = bitLen;
        }
      }
    }
    return { symTbl, lenTbl, maxBits };
  }

  function decodeHuff(br, huff) {
    const idx = br.peek(huff.maxBits);
    const sym = huff.symTbl[idx];
    br.remove(huff.lenTbl[idx]);
    return sym;
  }

  function readU64BE(dv, off) {
    const hi = dv.getUint32(off, false);
    const lo = dv.getUint32(off + 4, false);
    return hi * 4294967296 + lo;
  }

  function fourcc(dv, off) {
    let s = "";
    for (let i = 0; i < 4; i++) {
      const c = dv.getUint8(off + i);
      if (c === 0) break;
      s += String.fromCharCode(c);
    }
    return s;
  }

  async function readSlice(file, start, len) {
    const ab = await file.slice(start, start + len).arrayBuffer();
    return new Uint8Array(ab);
  }

  class ChdCdReader {
    constructor(file, header, map) {
      this.file = file;
      this.header = header;
      this.map = map; // { types: Uint8Array, lengths: Uint32Array, offsets: Float64Array }
      this.framesPerHunk = Math.floor(header.hunkBytes / CD_FRAME_TOTAL);
      this.cache = new Map();
      this.maxCache = 16;
    }

    static async isChd(file) {
      if (!file || file.size < 124) return false;
      const hdr = await readSlice(file, 0, 8);
      return (
        hdr[0] === 0x4D && hdr[1] === 0x43 && hdr[2] === 0x6F && hdr[3] === 0x6D &&
        hdr[4] === 0x70 && hdr[5] === 0x72 && hdr[6] === 0x48 && hdr[7] === 0x44
      );
    }

    static async open(file) {
      const hdrBytes = await readSlice(file, 0, 124);
      const dv = new DataView(hdrBytes.buffer, hdrBytes.byteOffset, hdrBytes.byteLength);
      const version = dv.getUint32(12, false);
      if (version !== 5) {
        throw new Error(`Unsupported CHD version v${version} (only standard CHD v5 is supported).`);
      }
      const compressors = [fourcc(dv, 16), fourcc(dv, 20), fourcc(dv, 24), fourcc(dv, 28)];
      const logicalBytes = readU64BE(dv, 32);
      const mapOffset = readU64BE(dv, 40);
      const hunkBytes = dv.getUint32(56, false);
      const unitBytes = dv.getUint32(60, false);

      if (unitBytes !== CD_FRAME_TOTAL || (hunkBytes % CD_FRAME_TOTAL) !== 0) {
        throw new Error(`Not a CD-ROM CHD (unitBytes=${unitBytes}, expected 2448).`);
      }

      const totalHunks = Math.ceil(logicalBytes / hunkBytes);
      const header = { version, compressors, logicalBytes, mapOffset, hunkBytes, unitBytes, totalHunks };

      // Parse hunk map
      const types = new Uint8Array(totalHunks);
      const lengths = new Uint32Array(totalHunks);
      const offsets = new Float64Array(totalHunks);

      if (compressors[0] === "") {
        // Uncompressed v5 map (4 bytes per hunk = block index)
        const mapRaw = await readSlice(file, mapOffset, totalHunks * 4);
        const mdv = new DataView(mapRaw.buffer, mapRaw.byteOffset, mapRaw.byteLength);
        for (let h = 0; h < totalHunks; h++) {
          const blk = mdv.getUint32(h * 4, false);
          types[h] = 4; // NONE
          lengths[h] = hunkBytes;
          offsets[h] = blk * hunkBytes;
        }
      } else {
        // Compressed v5 map header (16 bytes at mapOffset):
        //   0..3 mapBytes (u32 BE), 4..9 firstOffs (u48 BE), 10..11 mapCrc (u16 BE),
        //   12 lengthBits (u8), 13 hunkBits (u8), 14 parentUnitBits (u8), 15 reserved (u8)
        const mhBytes = await readSlice(file, mapOffset, 16);
        const mhdv = new DataView(mhBytes.buffer, mhBytes.byteOffset, mhBytes.byteLength);
        const mapBytes = mhdv.getUint32(0, false);
        const firstOffs =
          mhdv.getUint16(4, false) * 4294967296 + mhdv.getUint32(6, false);
        const lengthBits = mhBytes[12];
        const hunkBits = mhBytes[13];
        const parentUnitBits = mhBytes[14];
        const bitStreamBytes = await readSlice(file, mapOffset + 16, mapBytes);
        const br = new BitReader(bitStreamBytes);

        // Pass 1: Huffman-decoded compression types with RLE
        const huff = readRleHuffmanTree(br, 16, 8);
        let lastComp = 0;
        let repCount = 0;
        for (let h = 0; h < totalHunks; h++) {
          if (repCount > 0) {
            types[h] = lastComp;
            repCount--;
          } else {
            const sym = decodeHuff(br, huff);
            if (sym === 7) { // COMPRESSION_RLE_SMALL
              types[h] = lastComp;
              repCount = 2 + decodeHuff(br, huff);
            } else if (sym === 8) { // COMPRESSION_RLE_LARGE
              types[h] = lastComp;
              repCount = 2 + 16 + (decodeHuff(br, huff) << 4) + decodeHuff(br, huff);
            } else {
              types[h] = sym;
              lastComp = sym;
            }
          }
        }

        // Pass 2: Per-hunk length, offset, CRC
        let curOffs = firstOffs;
        let lastSelf = 0;
        for (let h = 0; h < totalHunks; h++) {
          const t = types[h];
          if (t <= 3) {
            const len = br.read(lengthBits);
            lengths[h] = len;
            offsets[h] = curOffs;
            curOffs += len;
            br.read(16); // crc16
          } else if (t === 4) {
            lengths[h] = hunkBytes;
            offsets[h] = curOffs;
            curOffs += hunkBytes;
            br.read(16); // crc16
          } else if (t === 5) {
            const s = br.read(hunkBits);
            lastSelf = s;
            offsets[h] = s;
            lengths[h] = 0;
          } else if (t === 6) {
            br.read(parentUnitBits);
          } else if (t === 9) { // SELF_0
            types[h] = 5;
            offsets[h] = lastSelf;
          } else if (t === 10) { // SELF_1
            types[h] = 5;
            offsets[h] = ++lastSelf;
          }
        }
      }

      return new ChdCdReader(file, header, { types, lengths, offsets });
    }

    async readHunkBase2352(hunkIdx) {
      if (this.cache.has(hunkIdx)) {
        const hit = this.cache.get(hunkIdx);
        this.cache.delete(hunkIdx);
        this.cache.set(hunkIdx, hit);
        return hit;
      }

      const t = this.map.types[hunkIdx];
      let out;
      if (t === 5) {
        out = await this.readHunkBase2352(this.map.offsets[hunkIdx]);
      } else {
        const len = this.map.lengths[hunkIdx];
        const off = this.map.offsets[hunkIdx];
        const raw = await readSlice(this.file, off, len);
        const frames = this.framesPerHunk;
        const baseLen = frames * CD_FRAME_DATA;

        if (t === 4) {
          // Uncompressed hunk (interleaved 2352 data + 96 subcode per frame)
          out = new Uint8Array(baseLen);
          for (let f = 0; f < frames; f++) {
            out.set(raw.subarray(f * CD_FRAME_TOTAL, f * CD_FRAME_TOTAL + CD_FRAME_DATA), f * CD_FRAME_DATA);
          }
        } else {
          const codec = this.header.compressors[t];
          if (codec !== "cdlz" && codec !== "cdzl" && codec !== "cdzs") {
            throw new Error(`Unsupported CHD CD codec "${codec}" at hunk ${hunkIdx}. (Supported PS1 codecs: cdlz, cdzl, cdzs.)`);
          }
          const eccBytes = Math.ceil(frames / 8);
          const lenBytes = this.header.hunkBytes < 65536 ? 2 : 3;
          let compBaseLen = 0;
          for (let i = 0; i < lenBytes; i++) compBaseLen = (compBaseLen << 8) | raw[eccBytes + i];
          const compBase = raw.subarray(eccBytes + lenBytes, eccBytes + lenBytes + compBaseLen);

          if (codec === "cdlz") {
            out = decodeLzma1Raw(compBase, baseLen, 3, 0, 2);
          } else if (codec === "cdzs") {
            out = decompressZstd(compBase);
          } else {
            out = await inflateRaw(compBase);
          }

          // Reconstruct 12-byte CD sync header on ECC-stripped frames
          for (let f = 0; f < frames; f++) {
            if (raw[f >> 3] & (1 << (f & 7))) {
              const fo = f * CD_FRAME_DATA;
              out[fo] = 0x00;
              for (let k = 1; k <= 10; k++) out[fo + k] = 0xFF;
              out[fo + 11] = 0x00;
            }
          }
        }
      }

      if (this.cache.size >= this.maxCache) {
        const oldest = this.cache.keys().next().value;
        this.cache.delete(oldest);
      }
      this.cache.set(hunkIdx, out);
      return out;
    }

    async readSectorsRaw2352(startLba, numSectors) {
      const out = new Uint8Array(numSectors * CD_FRAME_DATA);
      const fph = this.framesPerHunk;
      let done = 0;
      while (done < numSectors) {
        const lba = startLba + done;
        const hunkIdx = Math.floor(lba / fph);
        const frameInHunk = lba % fph;
        const hunk = await this.readHunkBase2352(hunkIdx);
        const take = Math.min(numSectors - done, fph - frameInHunk);
        out.set(
          hunk.subarray(frameInHunk * CD_FRAME_DATA, (frameInHunk + take) * CD_FRAME_DATA),
          done * CD_FRAME_DATA
        );
        done += take;
      }
      return out;
    }

    async readIsoFile(lba, size) {
      const sectors = Math.ceil(size / 2048);
      const raw = await this.readSectorsRaw2352(lba, sectors);
      const out = new Uint8Array(size);
      let rem = size;
      let dst = 0;
      for (let s = 0; s < sectors; s++) {
        const take = Math.min(rem, 2048);
        const srcOff = s * CD_FRAME_DATA + 24;
        out.set(raw.subarray(srcOff, srcOff + take), dst);
        dst += take;
        rem -= take;
      }
      return out;
    }
  }

  global.RockManCHD = { ChdCdReader, decodeLzma1Raw };
})(typeof window !== "undefined" ? window : globalThis);
