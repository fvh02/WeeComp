"use strict";
const $ = (s, e = document) => e.querySelector(s);
let zustand = null;
let auswahl = localStorage.getItem("auswahl") || "";

const STEUERUNG = [["gc", "GameCube controller"], ["wiimote", "Wii Remote + Nunchuk"], ["seitlich", "Wii Remote sideways"], ["echt", "Real Wii Remote (experimental)"]];

async function api(pfad, daten) {
  const r = await fetch("/api/" + pfad, {method: daten === undefined ? "GET" : "POST",
    headers: {"Content-Type": "application/json"}, body: daten === undefined ? undefined : JSON.stringify(daten)});
  if (!r.ok) { melden(await r.text()); return null; }
  return r.status === 204 ? null : r.json();
}

function melden(t) {
  const m = $("#meldung");
  m.textContent = t; m.hidden = false;
  clearTimeout(melden.t); melden.t = setTimeout(() => (m.hidden = true), 4000);
}

function gb(b) { return (b / 1073741824).toLocaleString("en-US", {maximumFractionDigits: 1}) + " GB"; }
function el(tag, attr = {}, ...kinder) {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(attr)) {
    if (k === "text") e.textContent = v;
    else if (k.startsWith("on")) e.addEventListener(k.slice(2), v);
    else if (v !== false && v != null) e.setAttribute(k, v === true ? "" : v);
  }
  for (const k of kinder) if (k) e.append(k);
  return e;
}

async function laden() {
  zustand = await api("zustand");
  zeichnen();
  return zustand;
}

const GERAETE = [["tv", "Apple TV"], ["ipad", "iPad"]];
const geraete = JSON.parse(localStorage.getItem("geraete") || "{}");

function bereit(g) {
  const w = zustand.werkzeuge;
  if (!(w.clang && w.rcodesign)) return false;
  return g === "ipad" ? !!(w.sdkIOS && w.profilIOS && w.bausatzIOS) : !!(w.sdk && w.profil && w.bausatz);
}

const installation = {};

function zeichnen() {
  if (!zustand) return;
  $("#einrichtung-punkt").hidden = bereit();
  // Liste
  const ul = $("#spielliste");
  ul.replaceChildren();
  if (!zustand.spiele?.some(s => s.pfad === auswahl)) auswahl = zustand.spiele?.[0]?.pfad || "";
  for (const s of zustand.spiele || []) {
    const img = el("img", {src: "/cover/" + s.id + ".png", alt: ""});
    img.onerror = () => img.replaceWith(el("div", {class: "mini-leer"}));
    const meta = el("div", {class: "li-meta"}, s.id + " · " + gb(s.groesse));
    if (s.ipa) meta.append(" · ", el("span", {class: "fertig", text: "IPA"}));
    ul.append(el("li", {"aria-selected": s.pfad === auswahl ? "true" : "false", role: "option",
      onclick: () => { auswahl = s.pfad; localStorage.setItem("auswahl", auswahl); zeichnen(); }},
      img, el("div", {}, el("div", {class: "li-name", text: s.name}), meta)));
  }
  detail();
  einrichtung();
}

function detail() {
  const d = $("#detail");
  const s = (zustand.spiele || []).find(x => x.pfad === auswahl);
  if (!s) {
    d.replaceChildren(el("div", {class: "leer"},
      scheibe(), el("h3", {text: "No games"}),
      el("button", {class: "haupt", text: "Add game", onclick: hinzufuegen})));
    return;
  }
  const a = zustand.auftrag || {};
  const meinAuftrag = a.spiel === s.pfad;
  const evs = meinAuftrag ? (a.ereignisse || []) : [];
  const letztes = evs[evs.length - 1];
  const laeuft = !!a.spiel && evs.length > 0 && !letztes?.fertig && !letztes?.fehler;
  const fremdLaeuft = laeuft && !meinAuftrag;
  const st = zustand.einstellungen.steuerung?.[s.id] || "gc";
  const g = geraete[s.id] || "tv";
  const geraetSeg = el("div", {class: "segment", role: "group", "aria-label": "Device"});
  for (const [k, t] of GERAETE) {
    geraetSeg.append(el("button", {"aria-pressed": g === k ? "true" : "false", disabled: laeuft, text: t,
      onclick: () => { geraete[s.id] = k; localStorage.setItem("geraete", JSON.stringify(geraete)); detail(); }}));
  }

  const cover = el("img", {class: "cover", src: "/cover/" + s.id + ".png", alt: ""});
  cover.onerror = () => cover.replaceWith(el("div", {class: "cover"}));

  const seg = el("div", {class: "segment", role: "group", "aria-label": "Controls"});
  for (const [k, t] of STEUERUNG) {
    seg.append(el("button", {"aria-pressed": st === k ? "true" : "false", disabled: laeuft, text: t,
      onclick: async () => { await api("einstellung", {steuerung: {[s.id]: k}}); zustand.einstellungen.steuerung[s.id] = k; detail(); }}));
  }
  const seedListe = (zustand.seeds?.[s.id] || []).filter(e => !e.plattform || e.plattform === (g === "ipad" ? "ios" : "tvos"));
  const gemerkt = zustand.einstellungen.seeds?.[s.id];
  const gewaehlt = seedListe.some(e => e.hash === gemerkt) ? gemerkt : seedListe[0]?.hash || "";
  const seedFeld = el("select", {class: "seed", id: "seed", disabled: laeuft || !seedListe.length});
  for (const [kanal, titel] of [["official", "Official"], ["experimental", "Experimental"]]) {
    const gruppe = el("optgroup", {label: titel});
    for (const e of seedListe.filter(e => e.kanal === kanal)) {
      const o = el("option", {value: e.hash, text: e.name + " · " + e.hash});
      o.selected = e.hash === gewaehlt;
      gruppe.append(o);
    }
    if (gruppe.children.length) seedFeld.append(gruppe);
  }
  seedFeld.onchange = async () => {
    await api("einstellung", {seeds: {[s.id]: seedFeld.value}});
    zustand.einstellungen.seeds = {...zustand.einstellungen.seeds, [s.id]: seedFeld.value};
  };
  const mit = el("input", {type: "checkbox", id: "mitspiel", disabled: laeuft});
  mit.checked = zustand.einstellungen.mitSpiel;
  mit.onchange = () => { api("einstellung", {mitSpiel: mit.checked}); zustand.einstellungen.mitSpiel = mit.checked; };

  const knoepfe = el("div", {class: "knoepfe"});
  if (laeuft && meinAuftrag) {
    knoepfe.append(el("button", {class: "zweit", text: "Cancel build", onclick: () => api("abbrechen", {})}));
  } else {
    knoepfe.append(el("button", {class: "haupt", text: (g === "ipad" ? s.ipaIOS : s.ipa) ? "Rebuild IPA" : "Build IPA",
      disabled: !bereit(g) || fremdLaeuft, onclick: () => bauen(s, st, g)}));
    if (!bereit(g)) knoepfe.append(el("button", {class: "verweis", text: "Setup incomplete", onclick: () => ansicht("einrichtung")}));
  }
  knoepfe.append(el("button", {class: "zweit gefahr", text: "Remove from list", disabled: laeuft && meinAuftrag,
    onclick: async () => { await api("spiel/entfernen", {pfad: s.pfad}); laden(); }}));

  const buehne = el("div", {class: "buehne"},
    el("div", {class: "buehne-bild", style: `background-image:url("/cover/${s.id}.png")`}));
  const kopf = el("div", {class: "kopf"}, cover,
    el("div", {},
      el("h1", {text: s.name}),
      el("div", {class: "meta", text: s.id + " · " + gb(s.groesse)}),
      el("div", {class: "optionen"},
        el("div", {}, el("div", {class: "feld-titel", text: "Device"}), geraetSeg),
        el("div", {}, el("div", {class: "feld-titel", text: "Controls"}), seg),
        el("div", {}, el("label", {class: "feld-titel", for: "seed", text: "Seed"}), seedFeld),
        el("label", {class: "haken", for: "mitspiel"}, mit, "Include game in IPA"),
        knoepfe)));

  const liste = el("ol", {class: "schritte"});
  const proSchritt = {};
  for (const e of evs) proSchritt[e.schritt] = e;
  zustand.schritte.forEach((name, i) => {
    const e = proSchritt[i];
    let kl = "";
    if (e?.fehler) kl = "fehler";
    else if (e && (e.anteil >= 1 || (letztes && letztes.schritt > i))) kl = "fertig";
    else if (e) kl = "laeuft";
    else if (!evs.length && s.ipa && !laeuft) kl = "fertig";
    const li = el("li", {class: kl},
      el("span", {class: "knoten"}),
      el("span", {class: "nr", text: String(i + 1).padStart(2, "0")}),
      el("span", {class: "name", text: name}),
      el("span", {class: "daten", text: e?.fehler || e?.text || ""}));
    if (kl === "laeuft") li.append(el("span", {class: "spur"}, el("i", {style: "width:" + Math.round((e.anteil || 0) * 100) + "%"})));
    liste.append(li);
  });

  buehne.append(kopf);
  const teile = [buehne, liste];
  const auftragG = a.plattform === "ios" ? "ipad" : "tv";
  const ipa = (letztes?.fertig && auftragG === g && letztes.ipa) || (!laeuft && (g === "ipad" ? s.ipaIOS : s.ipa));
  if (ipa) {
    const ins = installation[s.pfad + "|" + g] || {};
    const insLaeuft = ins.text && !ins.fertig && !ins.fehler;
    teile.push(el("div", {class: "ergebnis"},
      el("span", {class: "datei", text: ipa.split(/[\\/]/).pop()}),
      ins.fehler ? el("span", {class: "fehler", text: ins.fehler}) : null,
      el("button", {class: "zweit", text: "Show in folder", onclick: () => api("zeigen", {pfad: ipa})}),
      el("button", {class: "zweit", text: insLaeuft ? ins.text : ins.fertig ? "Installed" : g === "ipad" ? "Install on iPad" : "Install on Apple TV",
        disabled: insLaeuft || laeuft,
        onclick: () => { installation[s.pfad + "|" + g] = {text: "Connecting"}; detail();
          api(g === "ipad" ? "ipad/installieren" : "installieren", {pfad: s.pfad, ipa}); }})));
  }
  const tv = zustand.werkzeuge.tv || {};
  if (tv.koppelt && g === "tv") teile.push(koppelFeld(tv));
  d.replaceChildren(...teile);
}

// Kopplung direkt beim Installieren: Weg am Fernseher, dann Code
function koppelFeld(tv) {
  const f = el("div", {class: "koppeln"});
  if (tv.koppelt === "suche") {
    f.append(el("div", {class: "feld-titel", text: "On the Apple TV"}),
      el("ol", {class: "weg"}, el("li", {text: "Settings"}), el("li", {text: "Remotes and Devices"}), el("li", {text: "Remote App and Devices"})));
  } else {
    const code = el("input", {type: "text", inputmode: "numeric", autocomplete: "off", maxlength: "6", "aria-label": "Code on TV"});
    const senden = () => { api("appletv/code", {code: code.value}); code.value = ""; };
    code.onkeydown = e => { if (e.key === "Enter") senden(); };
    f.append(el("div", {class: "feld-titel", text: "Code on TV"}), el("div", {class: "zeile-code"}, code,
      el("button", {class: "haupt", text: "Pair", onclick: senden})));
    setTimeout(() => code.focus(), 0);
  }
  f.append(el("button", {class: "zweit", text: "Cancel pairing", onclick: () => api("appletv/abbrechen", {})}));
  return f;
}

async function bauen(s, st, g) {
  await api("bauen", {pfad: s.pfad, steuerung: st, plattform: g === "ipad" ? "ios" : ""});
  laden();
}

async function hinzufuegen() {
  const vorher = new Set((zustand.spiele || []).map(s => s.pfad));
  await api("spiel/hinzufuegen", {});
  await laden();
  const neu = (zustand.spiele || []).find(s => !vorher.has(s.pfad));
  if (neu) { auswahl = neu.pfad; localStorage.setItem("auswahl", auswahl); zeichnen(); }
}

function wertSetzen(id, text, ok) {
  const w = $("#" + id + " .wert");
  w.textContent = text; w.title = ok ? text : "";
  w.className = "wert " + (ok ? "ok" : "fehlt");
}

function einrichtung() {
  const w = zustand.werkzeuge, e = zustand.einstellungen;
  wertSetzen("z-clang", w.clang || "Missing", !!w.clang);
  wertSetzen("z-rcodesign", w.rcodesign || "Missing", !!w.rcodesign);
  wertSetzen("z-sdk", w.laden?.sdk !== undefined ? "Importing" : (w.sdk || "Missing"), !!w.sdk);
  wertSetzen("z-profil", w.profil ? `${w.profil.name} · ${w.profil.appid}` : "Missing", !!w.profil);
  wertSetzen("z-sdkios", w.laden?.sdkios !== undefined ? "Importing" : (w.sdkIOS || "Missing"), !!w.sdkIOS);
  wertSetzen("z-profilios", w.profilIOS ? `${w.profilIOS.name} · ${w.profilIOS.appid}` : "Missing", !!w.profilIOS);
  wertSetzen("z-p12", w.p12 ? w.p12.split(/[\\/]/).pop() : "Missing", !!w.p12);
  wertSetzen("z-ausgabe", e.ausgabe, true);
  wertSetzen("z-miis", w.miis ? w.miis.split(/[\\/]/).pop() : "None", true);
  $("#miis-loeschen").disabled = !w.miis;
  for (const was of ["llvm", "rcodesign", "sdk", "sdkios"]) {
    const z = was === "llvm" ? "z-clang" : "z-" + was;
    const b = $("#" + z + " .balken");
    const a = w.laden?.[was];
    b.classList.toggle("an", a !== undefined);
    if (a !== undefined) b.firstElementChild.style.width = Math.round(a * 100) + "%";
    for (const k of document.querySelectorAll(`#${z} button`)) k.disabled = a !== undefined;
  }
  const j = $("#jobs");
  if (document.activeElement !== j) { j.value = e.jobs || ""; j.placeholder = e.kerne; }
  $("#helfen").checked = !!e.helfen;
  const k = $("#schluessel");
  if (document.activeElement !== k) k.placeholder = e.schluessel ? "••••••••••••••••" : "";
  $("#schluessel-loeschen").disabled = !e.schluessel;
  const tv = w.tv || {};
  wertSetzen("z-tv", tv.koppelt === "suche" ? "Searching" : tv.koppelt === "code" ? "Code on TV" : (tv.gekoppelt ? [tv.name || "Paired", tv.udid].filter(Boolean).join(" · ") : "Not paired"), tv.gekoppelt || !!tv.koppelt);
  $("#tv-koppeln").hidden = !!tv.koppelt;
  $("#tv-abbrechen").hidden = !tv.koppelt;
  $("#z-tvweg").hidden = tv.koppelt !== "suche";
  $("#z-tvcode").hidden = tv.koppelt !== "code";
  $("#tv-udid").hidden = !tv.udid || !!tv.koppelt;
  const p = $("#p12pass");
  if (document.activeElement !== p) p.placeholder = e.p12pass ? "••••••" : "";
}

function scheibe() {
  const s = document.createElementNS("http://www.w3.org/2000/svg", "svg");
  s.setAttribute("viewBox", "0 0 56 56");
  s.innerHTML = '<circle cx="28" cy="28" r="25" fill="none" stroke="currentColor" stroke-width="2"/>' +
    '<circle cx="28" cy="28" r="6" fill="none" stroke="currentColor" stroke-width="2"/>' +
    '<path d="M28 9a19 19 0 0 1 19 19" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" opacity=".5"/>';
  return s;
}

function ansicht(n) {
  for (const b of document.querySelectorAll(".tabs button")) b.setAttribute("aria-selected", b.dataset.ansicht === n ? "true" : "false");
  $("#spiele").hidden = n !== "spiele";
  $("#einrichtung").hidden = n !== "einrichtung";
}

for (const b of document.querySelectorAll(".tabs button")) b.onclick = () => ansicht(b.dataset.ansicht);
$("#hinzufuegen").onclick = hinzufuegen;
for (const b of document.querySelectorAll("[data-waehlen]")) b.onclick = async () => { await api("waehlen", {was: b.dataset.waehlen}); laden(); };
for (const b of document.querySelectorAll("[data-laden]")) b.onclick = async () => { await api("laden", {was: b.dataset.laden}); laden(); };
$("#jobs").onchange = e => api("einstellung", {jobs: Number(e.target.value) || 0});
$("#helfen").onchange = async e => {
  await api("einstellung", {helfen: e.target.checked});
  laden();
};
$("#schluessel").onchange = async e => { const r = await api("einstellung", {schluessel: e.target.value}); e.target.value = ""; laden(); };
$("#miis-loeschen").onclick = async () => { await api("einstellung", {miis: ""}); laden(); };
$("#schluessel-loeschen").onclick = async () => { await api("einstellung", {schluessel: ""}); laden(); };
$("#p12pass").onchange = e => { api("einstellung", {p12pass: e.target.value}); e.target.value = ""; laden(); };

$("#tv-koppeln").onclick = async () => { await api("appletv/koppeln", {}); laden(); };
$("#tv-abbrechen").onclick = () => api("appletv/abbrechen", {});
$("#tv-code").onclick = () => { api("appletv/code", {code: $("#tvcode").value}); $("#tvcode").value = ""; };
$("#tvcode").onkeydown = e => { if (e.key === "Enter") $("#tv-code").click(); };
$("#tv-udid").onclick = async e => {
  await navigator.clipboard.writeText(zustand.werkzeuge.tv.udid);
  e.target.textContent = "UDID copied";
  setTimeout(() => (e.target.textContent = "Copy UDID"), 2000);
};
$("#anfrage").onclick = () => api("zertifikat/anfrage", {});

function verbinden() {
  const quelle = new EventSource("/api/ereignisse");
  quelle.onmessage = m => {
    const {art, daten} = JSON.parse(m.data);
    if (art === "fortschritt") {
      const a = zustand.auftrag;
      const evs = a.ereignisse || (a.ereignisse = []);
      if (evs.length && evs[evs.length - 1].schritt === daten.schritt && !daten.fehler) evs[evs.length - 1] = daten;
      else evs.push(daten);
      if (daten.fertig || daten.fehler) laden(); else detail();
    } else if (art === "laden") {
      zustand.werkzeuge.laden = {...zustand.werkzeuge.laden, [daten.was]: daten.anteil};
      einrichtung();
    } else if (art === "werkzeuge") {
      const vorher = zustand.werkzeuge.tv?.koppelt;
      zustand.werkzeuge = daten;
      if (vorher === "code" && daten.tv?.koppelt === "code" && document.activeElement?.tagName === "INPUT") einrichtung();
      else zeichnen();
    } else if (art === "installieren") {
      installation[daten.pfad + "|" + (daten.ios ? "ipad" : "tv")] = daten; detail();
    } else if (art === "fehler") {
      melden(daten);
    }
  };
}
setTimeout(verbinden, 1500);
// Startziel über die Adresse: #einrichtung oder #spiel=<ID>
const ziel = location.hash.slice(1);
// Links im System-Browser öffnen, nicht im App-Fenster
document.addEventListener("click", e => {
  const a = e.target.closest("a[href^='https://']");
  if (a) { e.preventDefault(); api("oeffnen", {url: a.href}); }
});
$("#anleitung-oeffnen").onclick = () => $("#anleitung").showModal();
if (!localStorage.getItem("anleitung")) {
  const d = $("#anleitung");
  d.showModal();
  d.addEventListener("close", () => localStorage.setItem("anleitung", "1"));
}
laden().then(() => {
  if (ziel === "einrichtung") ansicht("einrichtung");
  else if (ziel.startsWith("spiel=")) {
    const s = zustand.spiele?.find(x => x.id === ziel.slice(6));
    if (s) { auswahl = s.pfad; zeichnen(); }
  }
});
