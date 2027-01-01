// New builds get a new tag and immutable filenames. Keep older entries intact.
(function(global) {
  "use strict";
  const builds = [
  {
    "tag": "v1.6.0",
    "revision": 19,
    "built": "2027-01-01",
    "notes": "Fixes off-center text clipping, improves audio recovery after sleep and adds Options > Quit with confirmation.",
    "sha256": {
      "cia": "7ec53bdecb567ebaa7136ed87766df7756614a850d357bc86dafa31869616751",
      "3dsx": "826f9b8b5f93944f1a7dbb78cab28deff118f0188f757aa601d8bf76fa4524bf"
    }
  },
  {
    "tag": "v1.5.6",
    "revision": 18,
    "built": "2027-01-01",
    "notes": "Reduces scenery pop-in at screen edges in widescreen and keeps visible sections of large walls and floors on screen.",
    "sha256": {
      "cia": "8fa52a2ebc0c35d5d218b86fe55c22b07f6bb4dcd5a2c0630c6a70b2437027fd",
      "3dsx": "0ba8914bfe903fd7315c540280f5b23ae8cc07658f58c71e201d1101c012fbd9"
    }
  },
  {
    "tag": "v1.5.5",
    "revision": 17,
    "built": "2026-12-31",
    "notes": "Fixes cutscene crashes and improves dialogue rendering, audio recovery, area loading and Wi-Fi timeouts.",
    "sha256": {
      "cia": "31781c4eb272fb35b7793e6693a06daa307eead44614dc0ab7d2852552332c64",
      "3dsx": "c1b678c6c90df31f1fe19af8248c2d1ea3a229ce0655d600ba6984e3aefba589"
    }
  },
  {
    "tag": "v1.5.4",
    "revision": 16,
    "built": "2026-12-30",
    "notes": "Eliminates double-VSync stall and optimizes Old 3DS GTE, OT walk, texture cache and PICA200 rendering for locked 30 FPS.",
    "sha256": {
      "cia": "d79c90f2ecf3ac78184cfc26a2512ee9cf2cec2453d598a2cebc94b9e5c60872",
      "3dsx": "1c40c2b9cc578b3382a952dbbdfcbb5af12e27fc0ace5c0ca3a39e8746334d0f"
    }
  },
  {
    "tag": "v1.5.3",
    "revision": 15,
    "built": "2026-12-29",
    "notes": "Guards Kattelox and late-game scenes, fixes palette and clipping issues, and restores secure update checks.",
    "sha256": {
      "cia": "c9ca1fd52980ea91917210af6e63efe9bd9a719fae3ec084dba96d3362276db9",
      "3dsx": "28d9108f10b1f642fddd9a43295db66593995375544427f6792398264dca9464"
    }
  },
  {
    "tag": "v1.5.2",
    "revision": 14,
    "built": "2026-12-28",
    "notes": "Fixes City Hall crashes, improves New 3DS frame pacing and moves Finds above Options.",
    "sha256": {
      "cia": "fe172c33b656651375622f822636709176601354a2a36bcae3d027a4cca18516",
      "3dsx": "4de9a0235feeffb419e519b23ce231e56a5a6a05185eebf076a42001f96e88b1"
    }
  },
  {
    "tag": "v1.5.1",
    "revision": 13,
    "built": "2026-12-28",
    "notes": "Guards against map and music crashes. Fixes Old 3DS R lock-on and Classic camera centering.",
    "sha256": {
      "cia": "9d6c2ded0d2769706419921d2d9bcc1f7d12af4a12d089bad80d1c29778e9d1b",
      "3dsx": "b50cf35447dec1f1b29d3885c65907f5f702a400b1ce43f5c275208715a27056"
    }
  },
  {
    "tag": "v1.5.0",
    "revision": 12,
    "built": "2026-12-27",
    "notes": "Adds touch menus, area Finds and manual downloads. Fixes room transitions and reduces texture pressure.",
    "sha256": {
      "cia": "a2e19e38283470c32731eb8f697d5a6f1bb83ee82e9498cd6189d6422d0bce81",
      "3dsx": "7c16fdd766f8f59182a8eef32e9b9c6f6b3ea0cdd7214d85a7f650a2a458b340"
    }
  },
  {
    "tag": "v1.1.0",
    "revision": 11,
    "built": "2026-12-26",
    "notes": "Fixed XA playback position, CD read retries and handling of truncated sectors. Improved texture cache and settings recovery.",
    "sha256": {
      "cia": "6eaab0bd6aaadb3551caffd1735b0e2459a741af92036ddd757b37bf1ef7de0a",
      "3dsx": "b8dc2f8fbaf4d49560b82cba7f6bf262221eafb357b80074c47b542e548b1d50"
    }
  },
  {
    "tag": "v1.1.0",
    "revision": 10,
    "built": "2026-12-26",
    "notes": "Restored the original HOME Menu banner and icons. This replaces revision 9, which shipped with incorrect artwork.",
    "sha256": {
      "cia": "e92c9dfb73644578422c6e2a9c14d8d80b138b9205dd58ced9cf468181177e44",
      "3dsx": "6d6c4d59c32656260dabf618ac525aff75c0bd9085778aa7523a856777f25a6e"
    }
  },
  {
    "tag": "v1.0.0",
    "revision": null,
    "built": null,
    "notes": "First public release for Old and New 3DS. This historical build uses earlier artwork. The original revision and build date were not recorded.",
    "sha256": {
      "cia": "3e59bab33cd787dacae0b0f2e3a543fc97e22fbb3e59afe94ed63df20d9a307c",
      "3dsx": "4880374ea4bd4b5e192b008e622ef17f0268748d8c01967f3037b3b8ff7688b9"
    }
  }
];
  const repo = 'https://github.com/PhantaAura/RockMan3DS/releases';
  const types = ['cia', '3dsx'];
  for (const b of builds) {
    b.name = b.revision ? 'RockMan3DS-' + b.tag + '-r' + b.revision : 'RockMan3DS';
    b.label = b.tag + (b.revision ? ' · Revision ' + b.revision : ' · Launch');
    b.date = b.built ? 'Built ' + b.built : 'Published 2026-12-25';
    for (const type of types) b[type] = repo + '/download/' + b.tag + '/' + b.name + '.' + type;
  }
  const current = builds[0];
  const byId = id => document.getElementById(id);
  function available(build, type, assets) {
    return assets.some(a => a.name === build.name + '.' + type &&
      a.state === 'uploaded' && a.digest === 'sha256:' + build.sha256[type]);
  }
  function buttons(build, links, qr, status, assets) {
    links.replaceChildren();
    qr.replaceChildren();
    const missing = [];
    for (const type of types) {
      if (assets && !available(build, type, assets)) {
        missing.push(type.toUpperCase());
        continue;
      }
      const a = document.createElement('a');
      a.href = build[type];
      if (links.id === "stableLinks") a.id = type === "cia" ? "ciaDirectLink" : "dsxDirectLink";
      a.className = 'btn';
      a.textContent = '↓ .' + type.toUpperCase();
      a.setAttribute('aria-label', build.label + ' ' + type.toUpperCase());
      links.append(a);
      if (type === 'cia') global.RockManQR.mount(qr, a.href, build.label + ' · CIA');
    }
    if (qr.id === 'qrBox') qr.parentElement.hidden = !qr.childElementCount;
    status.textContent = missing.length ? missing.join(' and ') + ' missing or changed. Check GitHub.' :
      assets ? 'Both files match the release checksums.' :
      assets === null ? 'Live status unavailable. Links use the archived filenames.' : 'Checking availability…';
  }
  async function lookup(tag) {
    if (location.protocol === 'file:') return null;
    const ctrl = new AbortController();
    const timeout = setTimeout(() => ctrl.abort(), 6500);
    try {
      const res = await fetch('https://api.github.com/repos/PhantaAura/RockMan3DS/releases/tags/' + tag,
        {signal: ctrl.signal, credentials: 'omit', referrerPolicy: 'no-referrer'});
      if (res.status === 404) return [];
      if (!res.ok) return null;
      const data = await res.json();
      return Array.isArray(data.assets) ? data.assets : null;
    } catch { return null; }
    finally { clearTimeout(timeout); }
  }
  function init() {
    const tags = new Set(builds.map(b => b.tag));
    byId('releaseCount').textContent = tags.size + ' releases · ' + builds.length +
      ' archived builds · ' + (tags.size - 1) + (tags.size === 2 ? ' update' : ' updates') + ' since launch';
    byId('stableBuild').textContent = current.label + ' · ' + current.date;
    const checks = new Map([...tags].map(tag => [tag, lookup(tag)]));
    builds.forEach((b, i) => {
      const row = document.createElement('article');
      if (i === 1) row.id = 'rollback';
      row.innerHTML = '<div><small></small><h3></h3><p></p><a>GitHub release ↗</a></div>' +
        '<div class="qr"></div><div><div class="downloads"></div><small role="status"></small></div>';
      row.querySelector('small').textContent = ['Current stable','Previous stable','Historical'][Math.min(i,2)] + ' · ' + b.date;
      row.querySelector('h3').textContent = b.label;
      row.querySelector('p').textContent = b.notes;
      row.querySelector('a').href = repo + '/tag/' + b.tag;
      byId('archive').append(row);
      function show(assets) {
        buttons(b,row.querySelector('.downloads'),row.querySelector('.qr'),row.querySelector('[role=status]'),assets);
        if (!i) buttons(b,byId('stableLinks'),byId('qrBox'),byId('stableStatus'),assets);
      }
      show();
      checks.get(b.tag).then(show);
    });
  }
  global.RockManReleases = {init, builds, current, available};
})(globalThis);
