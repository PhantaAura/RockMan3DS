// Private, write-only intake. No user-chosen keys, public reads or issue creation.
const maxBytes = 6144;
const reply = (status, headers = {}) => new Response(null, {
  status, headers: { "Cache-Control": "no-store", ...headers }
});
const allowed = [
  /^Update -?\d{1,10} network -?\d{1,10} detail -?\d{1,10} revision \d{1,10}$/,
  /^Session v\d{1,4}\.\d{1,4}\.\d{1,4} r\d{1,6}$/,
  /^Load stage -?\d{1,10}\/\d{1,10}$/,
  /^Frame \d{1,10} stage \d{1,10}\/\d{1,10} scene \d{1,10} fps \d{1,10}\.\d{1,10} KB \d{1,10} underruns \d{1,10}$/,
  /^(Error|Warning) (texture|vertices|graphics|disc|sound|memory|other)$/
];
export function valid(text) {
  if (!text.endsWith("\n") || /[\x00-\x09\x0b-\x1f\x7f]/.test(text)) return false;
  const [version, model, issue, log, desc, ...lines] = text.slice(0,-1).split("\n");
  if (!/^RockMan3DS v\d{1,4}\.\d{1,4}\.\d{1,4} r\d{1,6}$/.test(version) ||
      !/^Model (3DS|3DS XL|New 3DS|2DS|New 3DS XL|New 2DS XL|3DS family|New 3DS family)$/.test(model) ||
      !/^Issue (Crash|Softlock|Graphics|Sound|Controls|Other)$/.test(issue) ||
      !/^Log (-1|[0-4])$/.test(log) || !desc?.startsWith("Description ") ||
      !desc.slice(12).trim() || desc.slice(12).length > 160) return false;
  return log === "Log -1" ? !lines.length : lines.length > 0 && lines.every(s=>allowed.some(pattern=>pattern.test(s)));
}

export default {
  async fetch(req, env) {
    if (new URL(req.url).pathname !== "/v1/reports") return reply(404);
    if (req.method !== "POST") return reply(405, { Allow: "POST" });
    if (req.headers.get("Content-Type")?.split(";")[0] !== "text/plain" ||
        req.headers.has("Content-Encoding")) return reply(415);
    const size = Number(req.headers.get("Content-Length"));
    if (!Number.isInteger(size) || size < 1 || size > maxBytes) return reply(413);
    try {
      const key = req.headers.get("CF-Connecting-IP") || "local";
      if (!(await env.LIMIT.limit({key})).success) return reply(429);
      const bytes = await req.arrayBuffer();
      if (bytes.byteLength !== size || bytes.byteLength > maxBytes) return reply(413);
      let text;
      try { text = new TextDecoder("utf-8",{fatal:true}).decode(bytes); }
      catch { return reply(400); }
      if (!valid(text)) return reply(400);
      if (!(await env.TOTAL.limit({key:"reports"})).success) return reply(429);
      const id = crypto.randomUUID();
      const path = "mml1/" + new Date().toISOString().slice(0,10) + "/" + id + ".txt";
      await env.REPORTS.put(path,text,{expirationTtl:30*86400});
      return reply(201,{"X-Report-ID":id.slice(-12)});
    } catch { return reply(503); }
  }
};
