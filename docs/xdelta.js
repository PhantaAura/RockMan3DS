// Local VCDIFF decoder for xdelta3's default code table (RFC 3284).
// Bound each window and the complete Track 1 output. No secondary codecs.
(function(root) {
  "use strict";
  const limit = 800 * 1024 * 1024;
  function check(ok, why = "Invalid or incomplete xdelta patch") {
    if (!ok) throw new Error(why);
  }
  class Reader {
    constructor(bytes) { this.bytes = bytes; this.pos = 0; }
    byte() { check(this.pos < this.bytes.length); return this.bytes[this.pos++]; }
    number() {
      let value = 0, b;
      do {
        b = this.byte();
        value = value * 128 + (b & 127);
        check(value <= 0xffffffff);
      } while (b & 128);
      return value;
    }
    take(n) {
      const start = this.pos;
      check(start + n <= this.bytes.length);
      this.pos += n;
      return this.bytes.subarray(start, this.pos);
    }
    done() { return this.pos === this.bytes.length; }
  }
  function adler(bytes) {
    let a = 1, b = 0;
    for (let i = 0; i < bytes.length; ) {
      const end = Math.min(bytes.length, i + 5552);
      while (i < end) { a += bytes[i++]; b += a; }
      a %= 65521; b %= 65521;
    }
    return (b * 65536 + a) >>> 0;
  }
  function decodeWindow(delta, source, flags) {
    const size = delta.number();
    check(size > 0 && size <= 64 * 1024 * 1024);
    check(delta.byte() === 0, "Secondary compression requires external patching. Select the resulting BIN instead.");
    const d = delta.number(), i = delta.number(), a = delta.number();
    const checksum = flags & 4 ? new DataView(delta.take(4).slice().buffer).getUint32(0) : null;
    const data = new Reader(delta.take(d)), ops = new Reader(delta.take(i)), addr = new Reader(delta.take(a));
    check(delta.done());
    const out = new Uint8Array(size), near = new Uint32Array(4), same = new Uint32Array(768);
    let at = 0, next = 0;
    function length(n) {
      n = n || ops.number();
      check(n > 0 && at + n <= size);
      return n;
    }
    function add(n) {
      n = length(n);
      out.set(data.take(n), at);
      at += n;
    }
    function copy(mode, n) {
      n = length(n);
      const here = source.length + at;
      let p = mode >= 6 ? same[(mode - 6) * 256 + addr.byte()] : addr.number();
      if (mode === 1) p = here - p;
      if (mode >= 2 && mode <= 5) p += near[mode - 2];
      check(p >= 0 && p < here);
      near[next++ % 4] = p;
      same[p % 768] = p;
      if (p < source.length) {
        check(p + n <= source.length);
        out.set(source.subarray(p, p + n), at);
      } else {
        p -= source.length;
        for (let j = 0; j < n; j++) out[at + j] = out[p + j];
      }
      at += n;
    }
    while (!ops.done()) {
      const op = ops.byte();
      if (op === 0) {
        const n = length(0);
        out.fill(data.byte(), at, at + n);
        at += n;
      } else if (op <= 18) add(op - 1);
      else if (op <= 162) {
        const k = op - 19;
        copy(k >> 4, (k & 15) ? (k & 15) + 3 : 0);
      } else if (op <= 234) {
        const k = op - 163;
        add(1 + Math.floor((k % 12) / 3));
        copy(Math.floor(k / 12), 4 + k % 3);
      } else if (op <= 246) {
        add(1 + (op - 235) % 4);
        copy(6 + Math.floor((op - 235) / 4), 4);
      } else { copy(op - 247, 4); add(1); }
    }
    check(at === size && data.done() && addr.done());
    if (checksum !== null) check(adler(out) === checksum, "Patch checksum failed. Check your clean Track 1 and patch revision.");
    return out;
  }
  root.applyXdelta = async function(file, patch, progress = () => {}) {
    check(patch.size > 5 && patch.size <= 384 * 1024 * 1024, "Select an extracted xdelta patch.");
    const input = new Reader(new Uint8Array(await patch.arrayBuffer()));
    check(input.byte() === 214 && input.byte() === 195 && input.byte() === 196 && input.byte() === 0, "Extract the .xdelta file from the archive first.");
    const header = input.byte();
    check(!(header & ~5), "Custom code table unsupported. Use a patched BIN.");
    if (header & 1) input.byte();
    if (header & 4) input.take(input.number());
    let total = 0;
    const parts = [];
    while (!input.done()) {
      const flags = input.byte();
      check(!(flags & ~5), "Unsupported window. Use a patched BIN.");
      let source = new Uint8Array();
      if (flags & 1) {
        const n = input.number(), pos = input.number();
        check(n <= 128 * 1024 * 1024 && pos + n <= file.size);
        source = new Uint8Array(await file.slice(pos, pos + n).arrayBuffer());
        check(source.length === n);
      }
      const out = decodeWindow(new Reader(input.take(input.number())), source, flags);
      total += out.length;
      check(total <= limit && parts.length < 2048);
      parts.push(new Blob([out]));
      progress(total);
    }
    check(total > 0);
    return new Blob(parts);
  };
})(globalThis);
