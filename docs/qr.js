/* Minimal zero-dependency QR Code generator (Byte mode, ECC Level M, Versions 1..10).
 * Generates exact ISO/IEC 18004 QR matrices for scannable 3DS FBI Remote Install QR codes. */
(function (global) {
  "use strict";

  // Version 1..10 Level M parameters: [totalCodewords, ecPerBlock, g1Blocks, g1Data, g2Blocks, g2Data, alignCoords]
  const VER_M = [
    null,
    [26,  10, 1, 16, 0,  0, []],
    [44,  16, 1, 28, 0,  0, [6, 18]],
    [70,  26, 1, 44, 0,  0, [6, 22]],
    [100, 18, 2, 32, 0,  0, [6, 26]],
    [134, 24, 2, 43, 0,  0, [6, 30]],
    [172, 16, 4, 27, 0,  0, [6, 34]],
    [196, 18, 4, 31, 0,  0, [6, 22, 38]],
    [242, 22, 2, 38, 2, 39, [6, 24, 42]],
    [292, 22, 3, 36, 2, 37, [6, 26, 46]],
    [346, 26, 4, 43, 1, 44, [6, 28, 50]],
  ];

  // GF(256) with primitive polynomial x^8 + x^4 + x^3 + x^2 + 1 (0x11D)
  const GF_EXP = new Uint8Array(512);
  const GF_LOG = new Uint8Array(256);
  {
    let x = 1;
    for (let i = 0; i < 255; i++) {
      GF_EXP[i] = x;
      GF_LOG[x] = i;
      x <<= 1;
      if (x & 0x100) x ^= 0x11D;
    }
    for (let i = 255; i < 512; i++) GF_EXP[i] = GF_EXP[i - 255];
  }

  function gfMul(a, b) {
    return (a === 0 || b === 0) ? 0 : GF_EXP[GF_LOG[a] + GF_LOG[b]];
  }

  function rsGenerator(degree) {
    let poly = [1];
    for (let i = 0; i < degree; i++) {
      const next = new Array(poly.length + 1).fill(0);
      const factor = GF_EXP[i];
      for (let j = 0; j < poly.length; j++) {
        next[j] ^= poly[j];
        next[j + 1] ^= gfMul(poly[j], factor);
      }
      poly = next;
    }
    return poly;
  }

  function rsRemainder(data, ecLen) {
    const gen = rsGenerator(ecLen);
    const rem = new Uint8Array(ecLen);
    for (let i = 0; i < data.length; i++) {
      const factor = data[i] ^ rem[0];
      for (let j = 0; j < ecLen - 1; j++) rem[j] = rem[j + 1];
      rem[ecLen - 1] = 0;
      for (let j = 0; j < ecLen; j++) rem[j] ^= gfMul(gen[j + 1], factor);
    }
    return rem;
  }

  function bchFormat(data5) {
    let d = data5 << 10;
    const poly = 0x537;
    for (let i = 14; i >= 10; i--) {
      if ((d >> i) & 1) d ^= poly << (i - 10);
    }
    return ((data5 << 10) | d) ^ 0x5412;
  }

  function bchVersion(ver) {
    let d = ver << 12;
    const poly = 0x1F25;
    for (let i = 17; i >= 12; i--) {
      if ((d >> i) & 1) d ^= poly << (i - 12);
    }
    return (ver << 12) | d;
  }

  function encodeQR(text) {
    const bytes = new TextEncoder().encode(text);
    let ver = 0;
    for (let v = 1; v <= 10; v++) {
      const info = VER_M[v];
      const totalDataBytes = info[2] * info[3] + info[4] * info[5];
      const headerBits = 4 + (v < 10 ? 8 : 16);
      if (headerBits + bytes.length * 8 <= totalDataBytes * 8) {
        ver = v;
        break;
      }
    }
    if (!ver) throw new Error("QR payload too long for Versions 1..10");

    const [, ecPerBlock, g1B, g1D, g2B, g2D, align] = VER_M[ver];
    const totalDataBytes = g1B * g1D + g2B * g2D;

    // Build bit stream: mode 0100 (Byte), length, bytes, terminator, pad
    const bits = [];
    const pushBits = (val, n) => {
      for (let i = n - 1; i >= 0; i--) bits.push((val >> i) & 1);
    };
    pushBits(0b0100, 4);
    pushBits(bytes.length, ver < 10 ? 8 : 16);
    for (let i = 0; i < bytes.length; i++) pushBits(bytes[i], 8);
    const maxBits = totalDataBytes * 8;
    for (let i = 0; i < 4 && bits.length < maxBits; i++) bits.push(0);
    while (bits.length % 8 !== 0) bits.push(0);
    const data = new Uint8Array(totalDataBytes);
    for (let i = 0; i < bits.length / 8; i++) {
      let b = 0;
      for (let k = 0; k < 8; k++) b = (b << 1) | bits[i * 8 + k];
      data[i] = b;
    }
    let padIdx = bits.length / 8;
    const padBytes = [0xEC, 0x11];
    for (let p = 0; padIdx < totalDataBytes; padIdx++, p ^= 1) data[padIdx] = padBytes[p];

    // Split into blocks & compute RS ECC
    const blocks = [];
    const ecs = [];
    let off = 0;
    for (let i = 0; i < g1B; i++) {
      const b = data.subarray(off, off + g1D);
      off += g1D;
      blocks.push(b);
      ecs.push(rsRemainder(b, ecPerBlock));
    }
    for (let i = 0; i < g2B; i++) {
      const b = data.subarray(off, off + g2D);
      off += g2D;
      blocks.push(b);
      ecs.push(rsRemainder(b, ecPerBlock));
    }

    // Interleave data codewords, then EC codewords
    const codewords = [];
    const maxD = Math.max(g1D, g2D);
    for (let i = 0; i < maxD; i++) {
      for (let b = 0; b < blocks.length; b++) {
        if (i < blocks[b].length) codewords.push(blocks[b][i]);
      }
    }
    for (let i = 0; i < ecPerBlock; i++) {
      for (let b = 0; b < ecs.length; b++) codewords.push(ecs[b][i]);
    }

    // Build matrix
    const size = 17 + ver * 4;
    const mod = Array.from({ length: size }, () => new Uint8Array(size));
    const fn = Array.from({ length: size }, () => new Uint8Array(size));

    const setFn = (r, c, v) => {
      if (r >= 0 && r < size && c >= 0 && c < size) {
        mod[r][c] = v ? 1 : 0;
        fn[r][c] = 1;
      }
    };

    // Finder patterns + separators
    const drawFinder = (r0, c0) => {
      for (let dr = -1; dr <= 7; dr++) {
        for (let dc = -1; dc <= 7; dc++) {
          const on =
            dr >= 0 && dr <= 6 && dc >= 0 && dc <= 6 &&
            (dr === 0 || dr === 6 || dc === 0 || dc === 6 ||
             (dr >= 2 && dr <= 4 && dc >= 2 && dc <= 4));
          setFn(r0 + dr, c0 + dc, on ? 1 : 0);
        }
      }
    };
    drawFinder(0, 0);
    drawFinder(0, size - 7);
    drawFinder(size - 7, 0);

    // Timing patterns
    for (let i = 8; i < size - 8; i++) {
      setFn(6, i, (i & 1) === 0 ? 1 : 0);
      setFn(i, 6, (i & 1) === 0 ? 1 : 0);
    }

    // Alignment patterns
    for (let i = 0; i < align.length; i++) {
      for (let j = 0; j < align.length; j++) {
        const r = align[i], c = align[j];
        if (fn[r][c]) continue;
        for (let dr = -2; dr <= 2; dr++) {
          for (let dc = -2; dc <= 2; dc++) {
            const on = Math.max(Math.abs(dr), Math.abs(dc)) !== 1;
            setFn(r + dr, c + dc, on ? 1 : 0);
          }
        }
      }
    }

    // Reserve format areas + dark module
    for (let i = 0; i <= 8; i++) {
      if (!fn[8][i]) setFn(8, i, 0);
      if (!fn[i][8]) setFn(i, 8, 0);
    }
    for (let i = size - 8; i < size; i++) {
      setFn(8, i, 0);
      setFn(i, 8, 0);
    }
    setFn(4 * ver + 9, 8, 1);

    // Version info (versions 7..10)
    if (ver >= 7) {
      const vb = bchVersion(ver);
      for (let i = 0; i < 18; i++) {
        const bit = (vb >> i) & 1;
        const a = Math.floor(i / 3), b = size - 11 + (i % 3);
        setFn(a, b, bit);
        setFn(b, a, bit);
      }
    }

    // Place data bits (zigzag)
    let bitIdx = 0;
    const totalBits = codewords.length * 8;
    for (let col = size - 1; col >= 1; col -= 2) {
      if (col === 6) col--;
      const up = (((size - 1 - col) >> 1) & 1) === 0;
      for (let step = 0; step < size; step++) {
        const r = up ? (size - 1 - step) : step;
        for (let k = 0; k < 2; k++) {
          const c = col - k;
          if (!fn[r][c]) {
            let bit = 0;
            if (bitIdx < totalBits) {
              bit = (codewords[bitIdx >> 3] >> (7 - (bitIdx & 7))) & 1;
              bitIdx++;
            }
            mod[r][c] = bit;
          }
        }
      }
    }

    // Evaluate all 8 masks and pick lowest penalty
    const maskFn = [
      (r, c) => ((r + c) & 1) === 0,
      (r, c) => (r & 1) === 0,
      (r, c) => (c % 3) === 0,
      (r, c) => ((r + c) % 3) === 0,
      (r, c) => (((r >> 1) + Math.floor(c / 3)) & 1) === 0,
      (r, c) => (((r * c) & 1) + ((r * c) % 3)) === 0,
      (r, c) => ((((r * c) & 1) + ((r * c) % 3)) & 1) === 0,
      (r, c) => ((((r + c) & 1) + ((r * c) % 3)) & 1) === 0,
    ];

    const applyFormat = (grid, maskId) => {
      // ECC Level M indicator = 00
      const fmt = bchFormat((0b00 << 3) | maskId);
      const getB = (i) => (fmt >> i) & 1;
      for (let i = 0; i <= 5; i++) grid[8][i] = getB(14 - i);
      grid[8][7] = getB(8);
      grid[8][8] = getB(7);
      grid[7][8] = getB(6);
      for (let i = 0; i <= 5; i++) grid[5 - i][8] = getB(5 - i);
      for (let i = 0; i <= 7; i++) grid[8][size - 1 - i] = getB(i);
      for (let i = 0; i <= 6; i++) grid[size - 7 + i][8] = getB(14 - i);
    };

    const penalty = (g) => {
      let pen = 0;
      for (let r = 0; r < size; r++) {
        let run = 1;
        for (let c = 1; c < size; c++) {
          if (g[r][c] === g[r][c - 1]) run++;
          else { if (run >= 5) pen += run - 2; run = 1; }
        }
        if (run >= 5) pen += run - 2;
      }
      for (let c = 0; c < size; c++) {
        let run = 1;
        for (let r = 1; r < size; r++) {
          if (g[r][c] === g[r - 1][c]) run++;
          else { if (run >= 5) pen += run - 2; run = 1; }
        }
        if (run >= 5) pen += run - 2;
      }
      for (let r = 0; r < size - 1; r++) {
        for (let c = 0; c < size - 1; c++) {
          const v = g[r][c];
          if (v === g[r][c + 1] && v === g[r + 1][c] && v === g[r + 1][c + 1]) pen += 3;
        }
      }
      return pen;
    };

    let bestGrid = null;
    let bestPen = 1e9;
    for (let m = 0; m < 8; m++) {
      const g = mod.map((row, r) => {
        const copy = new Uint8Array(row);
        for (let c = 0; c < size; c++) {
          if (!fn[r][c] && maskFn[m](r, c)) copy[c] ^= 1;
        }
        return copy;
      });
      applyFormat(g, m);
      const p = penalty(g);
      if (p < bestPen) { bestPen = p; bestGrid = g; }
    }
    return { size, grid: bestGrid };
  }

  function renderQRToSvg(text, pixelSize) {
    const { size, grid } = encodeQR(text);
    const quiet = 4;
    const total = size + quiet * 2;
    let d = "";
    for (let r = 0; r < size; r++) {
      for (let c = 0; c < size; c++) {
        if (grid[r][c]) {
          d += `M${c + quiet},${r + quiet}h1v1h-1z`;
        }
      }
    }
    return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${total} ${total}" width="${pixelSize}" height="${pixelSize}" shape-rendering="crispEdges"><rect width="${total}" height="${total}" fill="#ffffff"/><path d="${d}" fill="#081326"/></svg>`;
  }

  function mount(container, url, label) {
    const button = document.createElement("button");
    button.type = "button";
    button.className = "qr-open";
    button.setAttribute("aria-label", "Enlarge " + label + " QR code");
    button.setAttribute("aria-haspopup", "dialog");
    button.innerHTML = renderQRToSvg(url, 640) + "<span>Enlarge QR code</span>";
    button.addEventListener("click", () => {
      const dialog = document.createElement("dialog");
      dialog.className = "qr-preview";
      dialog.setAttribute("aria-label", label + " QR code");
      const close = document.createElement("button");
      close.type = "button";
      close.textContent = "Close";
      const title = document.createElement("strong");
      title.textContent = label;
      dialog.append(title, button.querySelector("svg").cloneNode(true), close);
      dialog.addEventListener("click", e => {
        if (e.target === dialog || e.target === close) dialog.close();
      });
      dialog.addEventListener("close", () => dialog.remove(), {once:true});
      document.body.append(dialog);
      dialog.showModal();
    });
    container.replaceChildren(button);
  }

  global.RockManQR = { encodeQR, renderQRToSvg, mount };
})(typeof window !== "undefined" ? window : globalThis);
