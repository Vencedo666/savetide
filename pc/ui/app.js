'use strict';
// Interface do SaveTide. Todo texto que vem de saves entra como texto puro (nunca como HTML).
const T = new URLSearchParams(location.search).get('t') || '';
let S = null, sel = null, filter = '', query = '', only = '', busy = 0, pulse = null;
let order = (() => { try { return localStorage.getItem('order') || ''; } catch { return ''; } })(); // 'az' = ordem alfabética dentro do filtro
const $ = q => document.querySelector(q);
const ICON = {
  gear: 'M4 7h9M17 7h3M4 17h3M11 17h9M15 4.5v5M9 14.5v5', sync: 'M4 12a8 8 0 0 1 13.7-5.6L20 8.5M20 4v4.5h-4.5M20 12a8 8 0 0 1-13.7 5.6L4 15.5M4 20v-4.5h4.5',
  up: 'M12 19V6M6.5 11 12 5.5 17.5 11', down: 'M12 5v13M6.5 13l5.5 5.5 5.5-5.5', pin: 'M9 4h6l-1 6 3.5 3.5h-11L10 10 9 4zM12 13.5V20', note: 'M5 19l1-4L16.5 4.5l3 3L9 18l-4 1z', trash: 'M5 7h14M10 7V4.5h4V7M7 7l1 12.5h8L17 7', back: 'M5 5v5h5M5.5 10A7.5 7.5 0 1 1 5 14.5', power: 'M12 3.5v7.5M7.2 6.4a7.5 7.5 0 1 0 9.6 0',
};
// ---------- idiomas ----------
// Os textos aqui são em português; en.txt traz a tradução (o mesmo arquivo vale para o Switch).
// {0} aceita qualquer trecho; {0!} traduz também o trecho. raw() protege nomes de jogos e pastas.
let LANG = 'pt'; const EX = new Map(), RULES = []; const raw = s => new String(s);
async function loadLang() {
  for (const l of (await (await fetch('en.txt')).text()).split(/\r?\n/)) {
    const i = l.indexOf(' => '); if (i < 0 || l[0] === '#') continue; const a = l.slice(0, i), out = l.slice(i + 4); if (!a.includes('{')) { EX.set(a, out); continue; }
    const deep = []; const re = a.split(/(\{\d!?\})/).map(p => { const m = p.match(/^\{\d(!?)\}$/); if (!m) return p.replace(/[.*+?^${}()|[\]\\]/g, '\\$&'); deep.push(!!m[1]); return '([^]+?)'; }).join('');
    RULES.push({ re: new RegExp('^' + re + '$'), deep, out, w: a.replace(/\{\d!?\}/g, '').length });
  } RULES.sort((x, y) => y.w - x.w);
}
function t(s, d = 0) {
  if (LANG !== 'en' || typeof s !== 'string' || !s.trim()) return s; if (EX.has(s)) return EX.get(s);
  for (const r of RULES) { const m = s.match(r.re); if (m) return r.out.replace(/\{(\d)!?\}/g, (_, n) => { const c = m[+n + 1]; return r.deep[n] && d < 5 ? t(c, d + 1) : c; }); }
  (window.__miss ||= new Set()).add(s); return s;
}
const FLAG = { pt: '<rect width="30" height="20" fill="#1f9d55"/><path d="M15 2.6 27 10 15 17.4 3 10z" fill="#ffd23f"/><circle cx="15" cy="10" r="4.3" fill="#24478f"/><path d="M11 9.2q4.400-1 7.800 1.800" stroke="#fff" stroke-width=".9" fill="none"/>',
  en: '<rect width="30" height="20" fill="#fff"/><path d="M0 1.43h30M0 4.29h30M0 7.14h30M0 10h30M0 12.86h30M0 15.71h30M0 18.57h30" stroke="#c8394b" stroke-width="1.43"/><path d="M0 0h13v10H0z" fill="#2c437c"/><path d="M2 2h.01M5 2h.01M8 2h.01M11 2h.01M3.500 5h.01M6.500 5h.01M9.500 5h.01M2 8h.01M5 8h.01M8 8h.01M11 8h.01" stroke="#fff" stroke-width="1.200" stroke-linecap="round"/>' };
function flag(l) { const s = document.createElementNS('http://www.w3.org/2000/svg', 'svg'); s.setAttribute('viewBox', '0 0 30 20'); s.setAttribute('class', 'flag'); s.setAttribute('aria-hidden', 'true'); s.innerHTML = FLAG[l]; return s; }
const setLang = (l, then) => save({ lang: l }).then(then);
const langPills = then => el('div.langs', { role: 'group', 'aria-label': 'Idioma' }, [['pt', 'Português'], ['en', 'English']].map(([l, n]) => el('button', { type: 'button', 'aria-pressed': String(LANG === l), onclick: () => setLang(l, then) }, flag(l), raw(n))));
function el(tag, props, ...kids) {
  const [tn, ...cls] = tag.split('.'), e = document.createElement(tn || 'div');
  if (cls.length) e.className = cls.join(' ');
  for (const [k, v] of Object.entries(props || {})) {
    if (v == null || v === false) continue; if (typeof v === 'string' && ['title', 'placeholder', 'aria-label'].includes(k)) { e.setAttribute(k, t(v)); continue; }
    if (k.startsWith('on')) e.addEventListener(k.slice(2), v); else if (k in e && k !== 'list') e[k] = v; else e.setAttribute(k, v);
  }
  e.append(...kids.flat().filter(k => k != null && k !== false).map(k => typeof k === 'string' ? t(k) : k));
  return e;
}
function icon(n) {
  const s = document.createElementNS('http://www.w3.org/2000/svg', 'svg'), p = document.createElementNS(s.namespaceURI, 'path');
  s.setAttribute('viewBox', '0 0 24 24'); s.setAttribute('aria-hidden', 'true'); p.setAttribute('d', ICON[n]); s.append(p); return s;
}
const btn = (txt, on, cls = '', ic) => el('button.btn' + cls, { onclick: on, type: 'button' }, ic && icon(ic), txt);
const iconBtn = (n, label, on, cls = '') => el('button.ico' + cls, { onclick: on, title: label, 'aria-label': label, type: 'button' }, icon(n));

async function api(p, body = {}) {
  let r;
  try { r = await fetch('/api/' + p, { method: 'POST', headers: { 'X-Token': T }, body: JSON.stringify(body) }); }
  catch { throw Error('O SaveTide foi encerrado. Abra o programa de novo.'); }
  if (!r.ok) throw Error('Pedido recusado (' + r.status + ')');
  const j = await r.json();
  if (j.error && p !== 'state' && p !== 'refresh') throw Error(j.error);
  return j;
}
async function work(f, done) {
  if (!busy++) document.body.append(el('div.busy'));
  try { const r = await f(); if (done) toast(typeof done === 'function' ? done(r) : done); return r ?? true; }
  catch (e) { toast(e.message, true); return null; }
  finally { if (!--busy) $('.busy')?.remove(); }
}
function toast(m, bad) { if (!m) return; const x = el('div.toast' + (bad ? '.bad' : ''), {}, m); $('#toasts').append(x); setTimeout(() => x.remove(), bad ? 8000 : 3800); }
let lastRead = 0;
const load = async (p = 'state') => { if (p === 'refresh') lastRead = Date.now(); S = await api(p); render(); tune(); if (S.stale && !S.offline && p === 'state') setTimeout(() => load('refresh').catch(() => {}), 50); else if (S.config.ready) setTimeout(autoCovers, 300); if (p === 'state') startUpdate(); };

// ---------- textos ----------
const loc = () => LANG === 'en' ? 'en-US' : 'pt-BR';
function ago(ms) {
  if (!ms) return LANG === 'en' ? 'never' : 'nunca'; const mins = new Intl.RelativeTimeFormat(loc(), { numeric: 'auto' });
  const s = (ms - Date.now()) / 1000, a = Math.abs(s);
  if (a < 50) return LANG === 'en' ? 'just now' : 'agora há pouco';
  for (const [u, n] of [['year', 31536000], ['month', 2592000], ['day', 86400], ['hour', 3600], ['minute', 60]]) if (a >= n || u === 'minute') return mins.format(Math.round(s / n), u);
}
const when = ms => new Date(ms).toLocaleString(loc(), { day: '2-digit', month: 'short', year: 'numeric', hour: '2-digit', minute: '2-digit' });
const size = b => b < 1024 ? b + ' B' : b < 1048576 ? Math.round(b / 1024) + ' KB' : (b / 1048576).toFixed(1).replace('.', LANG === 'en' ? '.' : ',') + ' MB';
const SHORT = { synced: 'Em dia', localNewer: 'Pronto para enviar', cloudNewer: 'Versão nova no cofre', localOnly: 'Ainda não enviado', cloudOnly: 'Só no cofre', conflict: 'Precisa da sua escolha' };
const emuName = id => S.emuNames[id] || id;

// ---------- tela principal ----------
function render() {
  const c = S.config; LANG = c.lang || (navigator.language.startsWith('pt') ? 'pt' : 'en'); document.documentElement.lang = loc();
  document.body.dataset.theme = c.theme; document.body.classList.toggle('still', !c.motion); document.documentElement.classList.toggle('big', c.bigText); document.body.classList.toggle('tall', tall());
  const app = $('#app');
  if (!c.ready) { app.replaceChildren(); return setup(); }
  const items = S.items || [];
  const keep = $('.games')?.scrollTop || 0;
  if (!items.some(i => id(i) === sel)) sel = items[0] ? id(items[0]) : null;
  const pending = items.filter(i => ['localNewer', 'cloudNewer', 'localOnly', 'cloudOnly'].includes(i.state) && i.here).length;
  app.replaceChildren(
    el('div', {}, el('header', {}, logo(),
      el('button.btn.bare', { onclick: () => settings('switch') }, deviceLine()),
      btn(pending ? `Sincronizar tudo (${pending})` : 'Sincronizar tudo', syncAll, '.hot', 'sync'),
      iconBtn('gear', 'Ajustes', () => settings('cofre')), iconBtn('power', 'Encerrar o SaveTide', quit)), ...banners()),
    S.error ? el('div.empty', {}, el('h2', {}, 'Não consegui abrir o cofre'), el('p', {}, S.error), btn('Tentar de novo', () => work(() => load('refresh'))), ' ', btn('Mudar o cofre', () => settings('cofre')))
      : items.length ? el('div.two', {}, shelf(items), el('section.stage', { id: 'stage' })) : el('div.empty', {}, el('h2', {}, 'Nenhum save por aqui ainda'),
        el('p', {}, 'Confira se as pastas dos emuladores estão certas, ou envie um save pelo Switch.'), btn('Ver emuladores', () => settings('emuladores'), '.hot')));
  if ($('.games')) $('.games').scrollTop = keep;
  stage();
}
const id = i => i.emu + '/' + i.key;
const logo = () => { const d = el('div.brand'); d.innerHTML = '<svg viewBox="0 0 48 48" aria-hidden="true"><path fill="var(--calm)" d="M4 26C4 13 13 5 25 5c10 0 18 7 19 17-5 5-10 5-15 1s-10-4-14 0-8 5-11 3z"/><path fill="var(--new)" d="M6 31c4 2 8 0 12-3s8-3 12 0 9 4 13 1c-3 8-10 14-19 14S8 38 6 31z"/></svg>SaveTide'; return d; };
function deviceLine() {
  const sw = (S.devices || []).filter(d => !d.me).sort((a, b) => b.updated - a.updated)[0];
  return sw ? `${sw.name}: ${ago(sw.updated)}` : 'Conectar o Switch';
}
function banners() {
  const out = [];
  if (S.offline) out.push(el('div.banner', {}, el('span', {}, `Mostrando a última lista, porque não consegui ler o cofre: ${S.offline}`), btn('Tentar de novo', () => work(() => load('refresh')), '.sm')));
  if (S.lan.error) out.push(el('div.banner', {}, el('span', {}, 'O Switch não consegue conectar: ' + S.lan.error), btn('Resolver', () => settings('switch'), '.sm')));
  for (const [e, m] of Object.entries(S.emuErrors || {})) out.push(el('div.banner', {}, el('span', {}, raw(`${emuName(e)}: ${t(m)}`)), btn('Escolher pasta', () => settings('emuladores'), '.sm')));
  if (S.warnings?.length) out.push(el('div.banner', {}, el('span', {}, 'Arquivos que não reconheci no cofre (ignorados): ' + S.warnings.join(', '))));
  return out;
}
const tall = () => S.config.thumb === 'v' && (S.sgdb || (S.items || []).some(i => i.cover?.v || i.cover?.h));
function coverPath(i) { const c = i.cover, t = S.config.thumb; if (!c || c.off || t === 'save') return ''; return (t === 'v' ? c.v || c.h : c.h || c.v) || ''; }
function cover(i) {
  const p = coverPath(i); if (p) { const im = el('img.cover', { alt: '', src: `/cover?t=${T}&p=${encodeURIComponent(p)}` }); im.onload = () => fitCover(im); im.onerror = () => im.replaceWith(saveIcon(i)); return im; }
  return saveIcon(i);
}
// Formato parecido preenche o espaço; muito diferente, aparece inteiro sobre o fundo.
function fitCover(im) { const k = im.naturalWidth / im.naturalHeight / (im.clientWidth / im.clientHeight); if (k > 1.7 || k < .58) im.style.objectFit = 'contain'; }
function saveIcon(i) {
  const ini = () => el('div.cover', {}, (i.title.match(/[\p{L}\p{N}]/u) || ['?'])[0].toUpperCase());
  if (!i.hasIcon) return ini();
  const im = el('img.cover', { alt: '', src: `/icon?t=${T}&emu=${encodeURIComponent(i.emu)}&key=${encodeURIComponent(i.key)}` });
  im.onload = () => fitCover(im); im.onerror = () => im.replaceWith(ini()); return im;
}
function shelf(items) {
  const emus = [...new Set(items.map(i => i.emu))], list = el('div.games');
  const abc = (a, b) => a.title.localeCompare(b.title, undefined, { sensitivity: 'base', numeric: true });
  const fill = () => list.replaceChildren(...items.filter(i => (!filter || i.emu === filter) && (!only || i.state !== 'synced') && i.title.toLowerCase().includes(query.toLowerCase())).sort(order === 'az' ? abc : () => 0).map(i =>
    el('button.game.' + i.state, { 'aria-current': String(id(i) === sel), onclick: () => { sel = id(i); list.querySelectorAll('.game').forEach(g => g.setAttribute('aria-current', 'false')); ev(i).setAttribute('aria-current', 'true'); stage(); }, 'data-id': id(i) },
      cover(i), el('span', {}, el('b', {}, raw(i.title)), el('span.st', {}, el('i.dot'), SHORT[i.state])))));
  const ev = i => [...list.children].find(g => g.dataset.id === id(i));
  const pill = (txt, on, f) => el('button.pill', { 'aria-pressed': String(on), onclick: () => { f(); render(); } }, txt);
  fill(); if (!list.children.length) list.append(el('p', { style: 'color:var(--soft);padding:1rem' }, 'Nada com esse filtro.'));
  return el('div.shelf', {}, el('input', { type: 'search', placeholder: 'Buscar jogo', 'aria-label': 'Buscar jogo', value: query, oninput: e => { query = e.target.value; fill(); } }),
    el('div.pills', {}, pill('Todos', !filter && !only, () => { filter = only = ''; }), pill('Pendentes', !!only, () => { only = only ? '' : '1'; }), emus.length > 1 ? emus.map(e => pill(emuName(e), filter === e, () => { filter = filter === e ? '' : e; })) : [],
      el('button.pill.order', { title: 'Ordem da lista', onclick: () => { order = order === 'az' ? '' : 'az'; try { localStorage.setItem('order', order); } catch {} render(); } }, order === 'az' ? 'A a Z' : 'Recentes')), list);
}

// ---------- jogo selecionado ----------
let stopTide = () => {};
function stage() {
  const box = $('#stage'); stopTide(); if (!box) return;
  const i = (S.items || []).find(x => id(x) === sel); if (!i) return box.replaceChildren();
  const head = i.revs[0], cv = el('canvas'), me = S.config.deviceName;
  const pool = (x, name, big, sub, empty) => el('div.pool' + (empty ? '.empty' : ''), { style: `left:${x}` }, el('small', {}, name === me ? raw(name) : name), el('div.disp', {}, big), el('span', {}, sub));
  const tide = el('div.tide', { role: 'img', 'aria-label': SHORT[i.state] }, cv,
    i.hasLocal ? pool('max(min(8.2rem,24%),20%)', me, ago(i.localAt), when(i.localAt) + ', ' + size(i.localSize)) : pool('max(min(8.2rem,24%),20%)', me, i.emu === 'switch' ? 'No Switch' : 'Vazio', i.here ? 'sem save deste jogo' : i.emu === 'switch' ? 'jogo do próprio console' : 'emulador sem pasta', true),
    head ? pool('min(max(calc(100% - 8.2rem),76%),80%)', 'Cofre', ago(head.savedAt), when(head.savedAt) + ', ' + size(head.size)) : pool('min(max(calc(100% - 8.2rem),76%),80%)', 'Cofre', 'Vazio', 'nada enviado ainda', true));
  const last = i.revs[0] ? `Última transferência: ${when(i.revs[0].createdAt)}, por ${i.revs[0].device}` : 'Nenhuma transferência ainda';
  const V = {
    synced: ['Tudo em dia', 'Este PC e o cofre têm exatamente o mesmo save.'],
    localNewer: ['O save deste PC é o mais recente', 'Envie para o cofre e ele fica disponível nos outros dispositivos.'],
    cloudNewer: [`O cofre tem um save mais recente${head ? ', enviado por ' + head.device : ''}`, 'Baixe para continuar de onde parou. O save daqui continua no histórico.'],
    localOnly: ['Este save só existe aqui', 'Envie para o cofre para ter uma cópia segura e continuar em outro dispositivo.'],
    cloudOnly: ['Este jogo ainda não está neste PC', i.here ? 'Baixe para jogar aqui.' : `Primeiro escolha a pasta de saves do ${emuName(i.emu)}.`],
    conflict: ['Os dois lados mudaram', `Você jogou em ${me} e também em ${head?.device || t('outro dispositivo')} sem sincronizar. Escolha qual continua; o outro fica guardado no histórico.`],
  }[i.state];
  const nat = i.emu === 'switch' && !i.here; // jogo do próprio Switch: o PC só guarda
  if (nat) [V[0], V[1]] = ['Save de um jogo do Switch', 'O cofre guarda todas as versões deste jogo. Para trocar o save no console, use o SaveTide no Switch: Y mostra as versões.'];
  const send = (hot, t = 'Enviar para o cofre') => btn(t, () => act('push', i), hot ? '.hot' : '', 'up'), get = (hot, t = 'Baixar do cofre') => btn(t, () => act('pull', i), hot ? '.hot' : '', 'down');
  const acts = nat ? [] : !i.here ? [btn('Escolher pasta', () => settings('emuladores'), '.hot')] : {
    synced: [], localNewer: [send(1), btn('Descartar e baixar do cofre', () => ask('Trocar pelo save do cofre?', 'O save mais recente deste PC vai para o histórico antes da troca.', 'Baixar', () => act('pull', i)), '.bare')],
    cloudNewer: [get(1)], localOnly: [send(1)], cloudOnly: [get(1)],
    conflict: [send(1, 'Continuar com o deste PC'), get(1, `Continuar com o do cofre (${head?.device})`)],
  }[i.state];
  box.replaceChildren(el('div.title', {}, cover(i), el('div', {}, el('h1', {}, raw(i.title)), el('p', {}, raw(`${emuName(i.emu)}, ${i.key}`)), S.sgdb && btn('Trocar capa', () => pickCover(i), '.sm'))), tide,
    el('h2.verdict', {}, V[0]), el('p.why', {}, V[1], el('br'), last), el('div.acts', {}, acts), i.revs.length ? el('h3', {}, i.revs.length === 1 ? 'Uma versão guardada' : `${i.revs.length} versões guardadas`) : '',
    el('ul.hist', {}, i.revs.map((r, n) => revRow(i, r, n))));
  stopTide = runTide(cv, i.state, i.hasLocal, !!head);
}
function revRow(i, r, n) {
  const ts = i.revs.map(x => x.savedAt), many = ts.length > 1, pos = many && n === ts.indexOf(Math.max(...ts)) ? 'mais recente' : many && n === ts.lastIndexOf(Math.min(...ts)) ? 'mais antiga' : '';
  const mark = (o, m) => work(async () => { await api('mark', { rev: r.id, ...o }); await load(); }, m);
  return el('li' + (n ? '' : '.head'), {}, el('div.what', {}, el('b', {}, when(r.savedAt)), n === 0 && el('span.tag', {}, 'atual'), pos && el('span.tag', {}, pos), r.current && el('span.tag', {}, 'neste PC'), r.pinned && el('span.tag', {}, 'fixada'),
    r.note && el('div', {}, el('em', {}, raw(r.note))), el('div', {}, `Enviada de ${r.device} em ${when(r.createdAt)}, ${size(r.size)}` + (r.restoredFrom ? '. Restaurada de uma versão antiga' : '') + (r.auto ? '. Guardada sozinha antes de uma troca' : ''))),
    el('div.more', {}, iconBtn('pin', r.pinned ? 'Soltar' : 'Fixar para nunca apagar', () => mark({ pinned: !r.pinned }, r.pinned ? 'Versão solta' : 'Versão fixada'), r.pinned ? '.on' : ''),
      iconBtn('note', 'Anotar', () => noteFor(r, mark)), n > 0 && iconBtn('trash', 'Apagar', () => ask('Apagar esta versão?', `${when(r.savedAt)}, de ${r.device}. Ela some de todos os dispositivos e não volta.`, 'Apagar', () => mark({ delete: true }, 'Versão apagada')))),
    i.here && !r.current && btn('Restaurar', () => ask('Voltar para esta versão?', `O save de ${when(r.savedAt)} passa a valer em todos os dispositivos. O atual continua no histórico.`, 'Restaurar', () => act('pull', i, r.id)), '.sm', 'back'));
}
function noteFor(r, mark) {
  const inp = el('input', { value: r.note || '', maxLength: 120, placeholder: 'Ex.: antes do chefe final' });
  modal(el('h2', {}, 'Anotação'), inp, el('div.row', {}, btn('Cancelar', close, '.bare'), btn('Salvar', () => { close(); mark({ note: inp.value.trim() }, 'Anotação salva'); }, '.hot'))); inp.focus();
}
const quit = () => ask('Encerrar o SaveTide?', 'O Switch não vai conseguir conectar pelo Wi-Fi até você abrir de novo. Os saves não mudam.', 'Encerrar', () => work(() => api('quit'), 'Encerrado. Pode fechar a janela.'));
const act = (p, i, rev = '') => work(async () => { try { await api(p, { emu: i.emu, key: i.key, rev }); } finally { await load(); } }, p === 'push' ? 'Save enviado para o cofre' : rev ? 'Versão restaurada' : 'Save baixado para este PC');
const syncAll = () => work(async () => { const r = await api('sync'); await load(); r.errors.forEach(e => toast(e, true)); return r; }, r => {
  const p = []; if (r.sent) p.push(t(`${r.sent} enviado${r.sent > 1 ? 's' : ''}`)); if (r.received) p.push(t(`${r.received} baixado${r.received > 1 ? 's' : ''}`));
  if (r.conflicts) p.push(t(`${r.conflicts} precisa${r.conflicts > 1 ? 'm' : ''} da sua escolha`)); return p.length ? raw(p.join(', ')) : r.errors.length ? '' : 'Tudo já estava em dia';
});

// ---------- a maré: duas poças ligadas por uma corrente que corre do mais novo para o mais antigo ----------
function runTide(cv, st, hasL, hasR) {
  const css = getComputedStyle(document.body), col = n => css.getPropertyValue(n).trim(), g = cv.getContext('2d'); let on = true, t0 = performance.now();
  const calm = [col('--calm'), col('--calm2')], fresh = [col('--new'), col('--new2')], ink = col('--soft'), dir = { localNewer: 1, localOnly: 1, cloudNewer: -1, cloudOnly: -1 }[st] || 0;
  function frame(now) {
    if (!on || !cv.isConnected) return;
    const t = S.config.motion && !matchMedia('(prefers-reduced-motion:reduce)').matches ? (now - t0) / 1000 : 1.3, d = devicePixelRatio || 1, w = cv.clientWidth, h = cv.clientHeight, rem = parseFloat(getComputedStyle(document.documentElement).fontSize);
    if (cv.width !== Math.round(w * d)) { cv.width = Math.round(w * d); cv.height = Math.round(h * d); }
    g.setTransform(d, 0, 0, d, 0, 0); g.clearRect(0, 0, w, h);
    const R = Math.min(h * .44, w * .19), y = h / 2, xl = Math.max(Math.min(8.2 * rem, w * .24), w * .2), xr = w - xl; // tela estreita: as poças não se encostam
    const grad = (x, c) => { const q = g.createLinearGradient(x - R, y - R, x + R, y + R); q.addColorStop(0, c[0]); q.addColorStop(1, c[1]); return q; };
    const blob = (x, ph, c, empty) => {
      g.beginPath(); for (let k = 0; k <= 72; k++) { const a = k / 72 * Math.PI * 2, r = R * (1 + .028 * Math.sin(3 * a + t * .9 + ph) + .02 * Math.sin(5 * a - t * .7 + ph)); g[k ? 'lineTo' : 'moveTo'](x + Math.cos(a) * r, y + Math.sin(a) * r); } g.closePath();
      if (empty) { g.setLineDash([7, 9]); g.lineWidth = 2.5; g.lineCap = 'round'; g.strokeStyle = ink; g.stroke(); g.setLineDash([]); } else { g.fillStyle = grad(x, c); g.fill(); }
    };
    const cl = dir === 1 || st === 'conflict' ? fresh : calm, cr = dir === -1 || st === 'conflict' ? fresh : calm, a = xl + R * .72, b = xr - R * .72, L = b - a;
    if (st !== 'conflict') {
      const mix = g.createLinearGradient(a, 0, b, 0); mix.addColorStop(0, hasL ? cl[1] : cr[0] + '00'); mix.addColorStop(1, hasR ? cr[0] : cl[1] + '00');
      const thick = u => { const e = Math.abs(u * 2 - 1); return R * ((dir ? .07 : .2) + (dir ? .5 : .38) * Math.pow(e, dir ? 5 : 3.2)); };
      g.beginPath(); for (let k = 0; k <= 60; k++) { const u = k / 60; g[k ? 'lineTo' : 'moveTo'](a + L * u, y - thick(u) + Math.sin(u * 7 - t * 1.4) * R * .035); } for (let k = 60; k >= 0; k--) { const u = k / 60; g.lineTo(a + L * u, y + thick(u) + Math.sin(u * 6 - t * 1.1) * R * .035); } g.fillStyle = mix; g.fill();
      if (dir) for (let k = 0; k < 3; k++) { let u = (t * .22 + k / 3) % 1; const s = Math.sin(u * Math.PI); if (dir < 0) u = 1 - u; g.beginPath(); g.ellipse(a + L * u, y, R * .2 * s + 1, R * .165 * s + 1, 0, 0, 7); g.fillStyle = fresh[0]; g.fill(); }
    } else for (const s of [1, -1]) { // conflito: as duas correntes se empurram e não se encontram
      const x0 = s > 0 ? a : b, reach = L * (.36 + .035 * Math.sin(t * 2 + s)); g.beginPath(); g.moveTo(x0, y - R * .5); g.quadraticCurveTo(x0 + s * reach * .45, y - R * .1, x0 + s * reach, y); g.quadraticCurveTo(x0 + s * reach * .45, y + R * .1, x0, y + R * .5); g.fillStyle = s > 0 ? cl[1] : cr[0]; g.fill();
    }
    blob(xl, 0, cl, !hasL); blob(xr, 2, cr, !hasR);
    if (S.config.motion) requestAnimationFrame(frame);
  }
  requestAnimationFrame(frame); const rs = () => requestAnimationFrame(frame); addEventListener('resize', rs);
  return () => { on = false; removeEventListener('resize', rs); };
}

// ---------- janelas ----------
let onClose = null;
let locked = false; // atualizando: a janela não pode ser fechada
function modal(...kids) { const s = el('div.sheet', { role: 'dialog', 'aria-modal': 'true' }, ...kids); $('#layer').replaceChildren(s); return s; }
function close() { $('#layer').replaceChildren(); const f = onClose; onClose = null; f?.(); }
addEventListener('keydown', e => { if (e.key === 'Escape' && !locked && $('#layer').children.length && S?.config.ready) close(); if (e.key === 'F5') { e.preventDefault(); if (S?.config.ready) work(() => load('refresh')); } });
$('#layer').addEventListener('mousedown', e => { if (e.target.id === 'layer' && !locked && S?.config.ready) close(); });
function ask(title, text, ok, f) { const b = btn(ok, () => { close(); f(); }, '.hot'); modal(el('h2', {}, title), el('p', {}, text), el('div.row', {}, btn('Cancelar', close, '.bare'), b)); b.focus(); }

const save = async (ch, msg) => { const c = { ...S.config, ...ch }; delete c.davPass; if (ch.davPass) c.davPass = ch.davPass; const r = await work(async () => { await api('config', { config: c }); await load(); return true; }, msg); return r; };
// emu: id do emulador, para o programa achar a pasta de saves dentro da pasta do emulador.
function pickFolder(title, start, f, back, emu) {
  const list = el('div.dirs'), here = el('input', { placeholder: 'Cole ou digite o endereço da pasta', 'aria-label': 'Endereço da pasta', spellcheck: 'false', autocomplete: 'off' }); let cur = '';
  const ok = btn('Usar esta pasta', async () => { const r = await work(() => api('resolve', { path: here.value, id: emu || '' })); if (!r) return; if (emu && r.path !== here.value.trim() && r.path !== cur) toast(`Encontrei os saves em ${r.path}`); f(r.path); }, '.hot');
  const go = async (p, typed) => { const r = await work(() => api('ls', { path: p })); if (!r) { if (p && !typed) go(''); return; } cur = r.path; here.value = cur; sync(); up.disabled = mk.disabled = !cur; up.onclick = () => go(r.parent);
    list.replaceChildren(...r.dirs.map(d => el('button', { onclick: () => go(d.path), type: 'button' }, raw(d.name)))); list.scrollTop = 0; if (!r.dirs.length) list.append(el('p', {}, `Sem subpastas. ${r.files} arquivo${r.files === 1 ? '' : 's'} aqui.`)); };
  const sync = () => { ok.disabled = !here.value.trim(); }; here.oninput = sync;
  here.onkeydown = e => { if (e.key === 'Enter') { e.preventDefault(); go(here.value, true); } }; here.onpaste = () => setTimeout(() => here.value.trim() && go(here.value, true));
  const up = btn('Voltar um nível', null, '.sm'), mk = btn('Criar pasta', () => { const n = el('input', { placeholder: 'Nome da pasta nova', value: 'SaveTide' }); mk.replaceWith(n, btn('Criar', async () => { const p = cur + (/[\\/]$/.test(cur) ? '' : S.platform === 'windows' ? '\\' : '/') + n.value.trim(); if (n.value.trim() && await work(() => api('mkdir', { path: p }))) go(p); }, '.sm')); n.focus(); }, '.sm');
  modal(el('h2', {}, title), el('div.path', {}, here), list, el('div.path', {}, up, mk), el('div.row', {}, btn('Cancelar', back, '.bare'), ok)); go(start || '');
}
function vaultFields(redraw, done) {
  const c = S.config; let kind = vaultFields.kind || c.vaultKind; const wrap = el('div');
  const ch = (k, tt, d) => el('button', { type: 'button', 'aria-pressed': String(kind === k), onclick: () => { vaultFields.kind = k; redraw(); } }, el('b', {}, tt), el('span', {}, d));
  const choices = el('div.choice', {}, ch('gdrive', 'Google Drive', 'Recomendado. Cada dispositivo fala direto com o seu Drive, sem depender de nenhum outro estar ligado.'),
    ch('folder', 'Numa pasta deste PC', 'Sem conta nenhuma. O Switch só conecta pelo Wi-Fi e com este PC ligado.'),
    ch('webdav', 'Outra nuvem (WebDAV)', 'Para quem usa Koofr, Nextcloud ou um NAS.'));
  const easy = S.googleApp && !c.ready && kind === 'gdrive'; if (!easy) wrap.append(choices);
  if (kind === 'gdrive') { wrap.append(googleFields(done)); if (easy) wrap.append(el('details.steps', { style: 'margin-top:1.4rem' }, el('summary', {}, 'Guardar em outro lugar'), choices)); } else
  if (kind === 'folder') wrap.append(el('div.field', {}, el('b', {}, 'Pasta do cofre'), el('div.path', {}, el('code', {}, c.vaultKind === 'folder' && c.vaultPath || 'Nenhuma ainda'), btn('Escolher', () => pickFolder('Onde guardar o cofre?', c.vaultPath, async p => { if (await save({ vaultKind: 'folder', vaultPath: p }, 'Cofre definido')) delete vaultFields.kind; done(); }, done)))));
  else {
    const u = el('input', { value: c.davUrl, placeholder: 'https://app.koofr.net/dav/Koofr/SaveTide' }), n = el('input', { value: c.davUser, autocomplete: 'off' }), p = el('input', { type: 'password', placeholder: S.hasDavPass ? 'Já salva; preencha só para trocar' : '', autocomplete: 'off' });
    wrap.append(el('div.field', {}, el('label', {}, 'Endereço'), u, el('small', {}, 'No Koofr, use uma senha de aplicativo, criada em Preferências, Senha.')), el('div.field', {}, el('label', {}, 'Usuário ou e-mail'), n), el('div.field', {}, el('label', {}, 'Senha de aplicativo'), p, el('small', {}, 'Fica guardada só neste PC, sem criptografia, no config.json.')),
      btn('Testar e usar', async () => { if (await work(() => api('testdav', { url: u.value.trim(), user: n.value.trim(), pass: p.value })) && await save({ vaultKind: 'webdav', davUrl: u.value.trim(), davUser: n.value.trim(), davPass: p.value }, 'Nuvem conectada')) { delete vaultFields.kind; done(); } }, '.hot'));
  }
  return wrap;
}
const STEPS = [['projeto', 'Crie um projeto', 'Dê o nome SaveTide e clique em Criar.'], ['api', 'Ative a Google Drive API', 'Confira se o projeto SaveTide está selecionado no topo e clique em Ativar.'],
  ['login', 'Configure a tela de login', 'Clique em Começar. Nome: SaveTide. E-mail: o seu. Público: Externo.'], ['publico', 'Publique o app', 'Em Público-alvo, clique em Publicar app. Sem isso, o Google pede login de novo a cada 7 dias. O botão só libera depois de preencher, em Branding, a página inicial, a política de privacidade e o domínio delas.'],
  ['cliente', 'Crie o cliente', 'Criar cliente, tipo "TVs e dispositivos com entrada limitada". Copie o ID e a chave secreta para cá.']];
let gTimer = 0;
function googleFields(done, again) {
  const box = el('div'); clearTimeout(gTimer);
  if (S.google && S.config.vaultKind === 'gdrive' && !again) { box.append(el('p', {}, 'Conectado. Seus saves ficam na pasta SaveTide do seu Google Drive. O programa só enxerga os arquivos que ele mesmo criou.'), btn('Entrar de novo ou trocar de conta', () => box.replaceWith(googleFields(done, true)), '.sm')); return box; }
  const i = el('input', { placeholder: 'termina em .apps.googleusercontent.com', value: S.googleId || '', autocomplete: 'off' }), k = el('input', { type: 'password', autocomplete: 'off', placeholder: S.google ? 'Já salva; deixe vazio para manter' : '' });
  const go = async own => {
    const same = !own || S.google && !k.value && i.value.trim() === S.googleId, r = await work(() => api('gstart', same ? {} : { id: i.value.trim(), secret: k.value.trim() })); if (!r) return;
    let wait = r.interval * 1000; const end = Date.now() + r.expires * 1000;
    box.replaceChildren(el('p', {}, 'Cole este código na página do Google e permita o acesso. Também dá para fazer pelo celular, em google.com/device.'), el('div.code', {}, raw(r.code)), el('div.row', { style: 'justify-content:flex-start' }, btn('Copiar o código e abrir o Google', async () => { try { await navigator.clipboard.writeText(r.code); toast('Código copiado: cole na página do Google'); } catch { toast('Digite o código na página do Google'); } work(() => api('gopen')); }, '.hot'), btn('Cancelar', () => box.replaceWith(googleFields(done, true)), '.bare')), el('p', { style: 'margin-top:.8rem' }, 'Esperando sua autorização...'));
    const tick = async () => {
      if (!box.isConnected) return;
      try { const p = await api('gpoll'); if (p.done) { await load(); toast('Google Drive conectado'); delete vaultFields.kind; return done(); } if (p.slow) wait += 5000; if (Date.now() > end) throw Error('O código venceu; peça outro.'); }
      catch (e) { toast(e.message, true); return box.replaceWith(googleFields(done, true)); }
      gTimer = setTimeout(tick, wait);
    }; gTimer = setTimeout(tick, wait);
  };
  const simple = S.googleApp && !googleFields.own;
  if (simple) { box.append(el('p', {}, 'Clique no botão, confirme na página do Google e pronto. O SaveTide só enxerga os arquivos que ele mesmo criar.'), btn('Entrar com o Google', () => go(false), '.hot'), ' ', btn('Usar meu próprio cadastro', () => { googleFields.own = true; box.replaceWith(googleFields(done, true)); }, '.sm.bare')); return box; }
  box.append(el('details.steps', { open: !S.googleId }, el('summary', {}, 'Como conseguir o ID e a chave (uma vez só, uns 10 minutos, de graça)'), el('ol', {}, STEPS.map(([l, t, d]) => el('li', {}, el('div', {}, el('b', {}, t), el('span', {}, d)), btn('Abrir', () => work(() => api('link', { key: l })), '.sm'))))),
    el('div.field', {}, el('label', {}, 'ID do cliente'), i), el('div.field', {}, el('label', {}, 'Chave secreta do cliente'), k), btn('Entrar com o Google', () => go(true), '.hot')); return box;
}
const KINDS = { psp: 'Saves do PPSSPP (agrupa por código do jogo)', folders: 'Cada subpasta é um jogo', files: 'Cada arquivo é um jogo', single: 'A pasta inteira é um save só', switch: 'Jogos do Switch (Ryujinx, Eden, Citron, yuzu)' };
function emuFields(back) {
  const c = S.config, wrap = el('div'), set = (l, m) => save({ emulators: l }, m).then(back);
  for (const e of c.emulators || []) wrap.append(el('div.emu', {}, el('div', {}, el('b', {}, e.name + (e.enabled ? '' : ' (pausado)')), el('br'), el('small', {}, raw(e.path))), el('div', {},
    btn('Pasta', () => pickFolder('Pasta de saves do ' + e.name, e.path, p => set(c.emulators.map(x => x === e ? { ...x, path: p } : x), 'Pasta atualizada'), back, e.id), '.sm'), btn(e.enabled ? 'Pausar' : 'Ativar', () => set(c.emulators.map(x => x === e ? { ...x, enabled: !x.enabled } : x)), '.sm'), btn('Remover', () => set(c.emulators.filter(x => x !== e), 'Removido da lista; os saves não foram tocados'), '.sm.bare'))));
  if (!c.emulators?.length) wrap.append(el('p', {}, 'Nenhum emulador ainda.'));
  wrap.append(el('div.row', { style: 'justify-content:flex-start' }, btn('Procurar no PC', async () => { const f = await work(() => api('detect')); if (!f) return; const nw = f.filter(p => p.found && !(c.emulators || []).some(e => e.id === p.id) && p.id !== 'ppsspp-states');
    if (!nw.length) return toast('Não achei nenhum emulador novo. Use "Adicionar" e escolha a pasta.'); set([...(c.emulators || []), ...nw.map(p => ({ id: p.id, name: p.name, kind: p.kind, path: p.found, enabled: true }))], 'Encontrei: ' + nw.map(p => p.name).join(', ')); }, '.hot'), btn('Adicionar', () => addEmu(back))));
  return wrap;
}
async function addEmu(back) {
  const ps = await work(() => api('detect')); if (!ps) return; const have = new Set((S.config.emulators || []).map(e => e.id)), vault = Object.entries(S.emuNames).filter(([i]) => i !== 'switch' && !have.has(i) && !ps.some(p => p.id === i));
  const opts = [...ps.filter(p => !have.has(p.id)), ...vault.map(([i, n]) => ({ id: i, name: n + ' (já no cofre)', kind: 'folders' })), { id: '', name: 'Outro emulador...', kind: 'files' }];
  const s = el('select', { onchange: upd }, opts.map((o, i) => el('option', { value: i }, o.name))), n = el('input', { placeholder: 'Nome do emulador' }), k = el('select', {}, Object.entries(KINDS).map(([v, t]) => el('option', { value: v }, t))), f = el('div', {}, el('div.field', {}, el('label', {}, 'Nome'), n, el('small', {}, 'Use o mesmo nome em todos os dispositivos.')));
  function upd() { const o = opts[s.value]; f.hidden = !!o.id; k.value = o.kind; }
  modal(el('h2', {}, 'Adicionar emulador'), el('div.field', {}, el('label', {}, 'Emulador'), s), f, el('div.field', {}, el('label', {}, 'Como os saves são organizados'), k), el('div.row', {}, btn('Cancelar', back, '.bare'), btn('Escolher pasta', () => {
    const o = opts[s.value], name = o.id ? o.name.replace(' (já no cofre)', '') : n.value.trim(), eid = o.id || name.toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, ''), kind = k.value; if (!eid) return toast('Dê um nome ao emulador', true);
    pickFolder('Pasta de saves do ' + name, o.found, p => save({ emulators: [...(S.config.emulators || []), { id: eid, name, kind, path: p, enabled: true }] }, name + ' adicionado').then(back), back, eid); }, '.hot'))); upd();
}
function switchFields(back) { // lista primeiro; o código do Wi-Fi só importa para quem conecta pelo PC
  const l = S.lan, c = S.config, need = c.vaultKind === 'folder';
  if (c.vaultKind === 'webdav') return el('div', {}, devs(back), el('p', { style: 'margin-top:1rem' }, 'Seu cofre está numa nuvem WebDAV. No Switch, abra Ajustes, Cofre, Conexão, Outra nuvem, e use o mesmo endereço, usuário e senha.'));
  const wifi = el('div', {}, l.on ? el('div', {}, el('p', {}, need ? 'No Switch, abra o SaveTide, escolha "Procurar meu PC" e digite este código:' : 'O Switch entra no seu Google Drive com login próprio. Este código só serve se ele pedir "Pegar do meu PC", para não digitar o ID e a chave no console:'), el('div.code', {}, raw(l.code.slice(0, 4) + ' ' + l.code.slice(4))),
    el('p', {}, `Se ele não achar sozinho, digite o endereço ${l.ips[0] || '?'}:${l.port}. Os dois precisam estar no mesmo Wi-Fi. Se o Windows perguntar sobre o firewall, permita em redes privadas.`), btn('Trocar o código', () => ask('Trocar o código?', 'O Switch vai pedir o código novo na próxima vez.', 'Trocar', async () => { await work(() => api('newcode'), 'Código trocado'); await load(); back(); }), '.sm')) : el('p', {}, l.error || 'A conexão com o Switch está desligada ou o cofre ainda não foi escolhido.'),
    el('div', { style: 'height:1rem' }), sw('lanOn', 'Permitir que dispositivos da rede conectem', 'Só aceita quem está no seu Wi-Fi e tem o código.', back));
  return el('div', {}, !need && S.googleApp && c.vaultKind === 'gdrive' && el('p', {}, 'No Switch, abra o SaveTide e aperte A para entrar com o Google. Ele usa o seu Drive direto, sem depender deste PC.'), devs(back),
    el('details.steps', { open: need || !!l.error, style: 'margin-top:1.2rem' }, el('summary', {}, need ? 'Conectar o Switch pelo Wi-Fi' : 'Código do PC, pelo Wi-Fi'), wifi));
}
const devName = d => d.name + ((S.devices || []).filter(x => x.name === d.name).length > 1 ? ` (${d.id.slice(0, 4).toUpperCase()})` : ''); // nomes iguais: o código curto separa
const devs = back => el('div', {}, el('h3', { style: 'margin:.2rem 0 .7rem' }, 'Dispositivos neste cofre'), (S.devices || []).map(d => el('div.emu', {}, el('div', {}, el('b', {}, raw(devName(d))), d.me && el('span.tag', {}, 'este PC'), el('br'), el('small', {}, `Visto ${ago(d.updated)}, ${d.sent} envio${d.sent === 1 ? '' : 's'}`)), !d.me && btn('Remover', () => ask(`Remover ${devName(d)} do cofre?`, 'Os saves e as versões que ele enviou continuam no cofre. Se o SaveTide for aberto nele de novo, ele volta para a lista. Se você perdeu o dispositivo, tire também o acesso dele: ' + (S.config.vaultKind === 'gdrive' ? 'em myaccount.google.com/permissions (os outros vão pedir login outra vez).' : 'troque o código ou a senha do cofre.'), 'Remover', async () => { await work(async () => { await api('rmdevice', { id: d.id }); await load(); }, d.name + ' removido'); back(); }), '.sm.bare'))));
function sw(key, t, d, back) { const on = !!S.config[key]; return el('button.sw', { type: 'button', role: 'switch', 'aria-checked': String(on), onclick: () => save({ [key]: !on }).then(back) }, el('i'), el('span', {}, el('b', {}, t), el('span', {}, d))); }
// ---------- capas ----------
let coverRun = false;
async function autoCovers(retry) { // busca em segundo plano, sem travar a tela
  if (coverRun || !S?.sgdb || S.config.thumb === 'save' || !(S.items || []).some(i => !i.cover || (retry && i.cover.none))) return retry && toast('Nenhuma capa faltando');
  coverRun = true; if (retry) toast('Procurando capas...');
  try { const r = await api('sgauto', { retry: !!retry }); if (r.found) { if (!$('#layer').children.length) await load(); toast(r.found === 1 ? '1 capa nova' : r.found + ' capas novas'); } else if (retry) toast('Não achei capas novas. Use "Trocar capa" no jogo para procurar à mão.'); }
  catch (e) { toast(e.message, true); } finally { setTimeout(() => { coverRun = false; }, 30000); }
}
function pickCover(i) {
  let kind = S.config.thumb === 'h' ? 'h' : 'v', data = null, game = null; const q = el('input', { type: 'search', value: i.cover?.name || i.title.replace(/[®™©]/g, '').replace(/\([^)]*\)|\[[^\]]*\]/g, '').trim(), 'aria-label': 'Nome do jogo' }), games = el('select', { 'aria-label': 'Jogo encontrado' }), grid = el('div.covers'), tabs = el('div.pills');
  const img = u => `/sgimg?t=${T}&p=${encodeURIComponent(u)}`;
  const draw = () => {
    tabs.replaceChildren(...[['v', 'Em pé'], ['h', 'Deitada']].map(([k, t]) => el('button.pill', { type: 'button', 'aria-pressed': String(kind === k), onclick: () => { kind = k; draw(); } }, t))); const l = data?.[kind] || [];
    grid.className = 'covers ' + kind; grid.replaceChildren(...l.map((m, n) => el('button', { type: 'button', 'aria-label': 'Usar a opção ' + (n + 1), onclick: () => use(m) }, el('img', { src: img(m.thumb), alt: '', loading: 'lazy' })))); if (data && !l.length) grid.append(el('p', {}, 'Sem capas neste formato.'));
  };
  const use = m => { close(); work(async () => { await api('sgpick', { emu: i.emu, key: i.key, game, [kind]: m.thumb }); await load(); }, 'Capa trocada'); };
  const pick = async () => { game = JSON.parse(games.value || 'null'); data = null; grid.replaceChildren(); if (!game) return; data = await work(() => api('sgimages', { game })); draw(); };
  const find = async () => { const r = await work(() => api('sgsearch', { key: q.value })); if (!r) return; games.replaceChildren(...r.map(g => el('option', { value: JSON.stringify({ id: g.id, name: g.name }) }, raw(g.name)))); games.hidden = !r.length; if (!r.length) { data = null; grid.replaceChildren(el('p', {}, 'Nada encontrado. Tente o nome em inglês.')); return; } pick(); };
  games.onchange = pick; q.addEventListener('keydown', e => { if (e.key === 'Enter') find(); });
  const s = modal(el('h2', {}, 'Escolher capa'), el('div.path', {}, q, btn('Buscar', find)), el('div', { style: 'height:.6rem' }), games, el('div', { style: 'height:.7rem' }), tabs, grid, el('div.row', {}, btn('Usar a imagem do save', () => { close(); work(async () => { await api('sgdrop', { emu: i.emu, key: i.key }); await load(); }, 'Usando a imagem do save'); }, '.bare'), btn('Fechar', close))); s.classList.add('wide'); draw(); find();
}
function coverFields(me) {
  const c = S.config, k = el('input', { type: 'password', autocomplete: 'off', placeholder: 'Cole a chave aqui' });
  const ch = (v, tt, d) => el('button', { type: 'button', 'aria-pressed': String(c.thumb === v), onclick: () => save({ thumb: v }).then(me) }, el('b', {}, tt), el('span', {}, d));
  const link = key => work(async () => { await api('sgkey', { key }); await load(); }, key ? 'SteamGridDB conectado' : 'SteamGridDB desconectado').then(ok => { if (ok) { me(); if (key) autoCovers(); } });
  return el('div', {}, S.sgdb ? el('div.field', {}, el('b', {}, 'SteamGridDB conectado'), el('small', {}, 'As capas vão para o cofre e aparecem em todos os dispositivos.'), el('div.row', { style: 'justify-content:flex-start;margin-top:.7rem' }, btn('Procurar as que faltam', () => { coverRun = false; autoCovers(true); }, '.sm'), btn('Desconectar', () => link(''), '.sm.bare')))
    : el('div', {}, el('p', {}, 'Conecte o SteamGridDB para baixar as capas. É grátis: entre no site com a conta Steam, gere a chave na página Preferências, API, e cole aqui. O Switch recebe a chave pelo cofre.'), el('div.field', {}, el('label', {}, 'Chave da API'), el('div.path', {}, k, btn('Abrir o site', () => work(() => api('link', { key: 'sgdb' }))), btn('Conectar', () => k.value.trim() ? link(k.value.trim()) : toast('Cole a chave primeiro', true), '.hot')))),
    el('b', {}, 'Miniaturas neste PC'), el('div.choice', {}, ch('v', 'Capa em pé', 'Como a caixa do jogo.'), ch('h', 'Capa deitada', 'Como na biblioteca da Steam.'), ch('save', 'Imagem do save', 'A imagem que o próprio jogo grava. Só o PPSSPP tem.')));
}
const TABS = { cofre: 'Cofre', switch: 'Dispositivos', emuladores: 'Emuladores', capas: 'Capas', aparencia: 'Aparência e som', comportamento: 'Comportamento', sobre: 'Sobre' };
let draft = null; // nome digitado e ainda não salvo
function settings(tab) {
  if (tab === 'som') tab = 'aparencia';
  const c = S.config, me = () => settings(tab), body = {
    cofre: () => [el('p', {}, 'O cofre guarda todas as versões dos seus saves, separadas por jogo.'), vaultFields(me, me), c.vaultKind === 'folder' && c.vaultPath && btn('Abrir a pasta', () => work(() => api('open')), '.sm')],
    switch: () => [switchFields(me)], emuladores: () => [el('p', {}, 'Diga onde cada emulador guarda os saves neste PC.'), emuFields(me)],
    capas: () => [coverFields(me)],
    comportamento: () => {
      const nm = el('input', { value: draft ?? c.deviceName, maxLength: 30, oninput: () => { draft = nm.value; ns.disabled = !nm.value.trim() || nm.value.trim() === S.config.deviceName; }, onkeydown: e => { if (e.key === 'Enter' && !ns.disabled) ns.click(); } }), ns = btn('Salvar', async () => { ns.disabled = true; if (await save({ deviceName: nm.value.trim() }, 'Nome salvo')) draft = null; else ns.disabled = false; }),  kp = el('select', { onchange: () => save({ keep: +kp.value }, 'Salvo').then(me) }, [[5, '5 versões'], [10, '10 versões'], [20, '20 versões'], [50, '50 versões'], [0, 'Todas, sem limite']].map(([v, t]) => el('option', { value: v, selected: c.keep === v }, t)));
      ns.disabled = !nm.value.trim() || nm.value.trim() === c.deviceName; return [el('div.field', {}, el('label', {}, 'Nome deste dispositivo'), el('div.path', {}, nm, ns)), el('div.field', {}, el('label', {}, 'Quantas versões guardar por jogo'), kp, el('small', {}, 'As mais antigas são apagadas a cada envio. Versões fixadas nunca são apagadas.')), sw('autoPush', 'Enviar sozinho', 'Manda para o cofre quando um save muda neste PC.', me), sw('autoPull', 'Baixar sozinho', 'Atualiza os saves deste PC quando o Switch envia algo novo. Nunca com o emulador aberto, nem quando os dois lados mudaram.', me), sw('background', 'Continuar ligado em segundo plano', 'Abre junto com o Windows e deixa o Switch conectar mesmo com a janela fechada.', me)];
    },
    aparencia: () => [el('div.field', {}, el('b', {}, 'Idioma'), langPills(me)), el('div.field', {}, el('b', {}, 'Tema'), el('div.themes', {}, [['mare', 'Maré'], ['crepusculo', 'Crepúsculo'], ['mata', 'Mata'], ['espuma', 'Espuma']].map(([v, t]) => el('button', { type: 'button', 'aria-pressed': String(c.theme === v), onclick: () => save({ theme: v }).then(me) }, el('i', { 'data-theme': v }), t)))), sw('motion', 'Movimento', 'Anima o fundo e a corrente entre os saves.', me), sw('bigText', 'Letras maiores', 'Aumenta todos os textos.', me), el('div', { style: 'height:.4rem' }), ...soundFields(me)],
    sobre: () => [el('p', {}, `SaveTide ${S.version}, por Vencedo. Leva saves de emulador entre PC e Switch, com histórico.`), el('p', {}, 'Atalhos: F5 relê o cofre, Esc fecha janelas. No terminal, SaveTide.exe --help mostra os comandos.'), el('p', {}, btn('Buscar atualização', e => lookUpdate(e.currentTarget))), sw('updates', 'Avisar ao abrir quando houver versão nova', 'Consulta a página do SaveTide no GitHub. Nada é instalado sem a sua confirmação.', me)],
  }[tab]();
  const s = modal(el('div.tabs', {}, el('nav', {}, el('h2', {}, 'Ajustes'), Object.entries(TABS).map(([k, t]) => el('button', { type: 'button', 'aria-current': String(k === tab), onclick: () => { delete vaultFields.kind; draft = null; settings(k); } }, t))), el('div.pane', {}, body)), el('div.row', {}, btn('Fechar', () => { draft = null; close(); }, '.hot')));
  s.classList.add('wide');
}
// ---------- atualização ----------
let upAsked = false;
async function startUpdate() { // uma vez por abertura; sem internet, fica quieto
  if (upAsked || !S?.config.ready) return; upAsked = true; if (S.updated) toast(`SaveTide atualizado para a versão ${S.version}`);
  if (!S.config.updates) return; try { const u = await api('update'); if (!u.newer) return; while (busy || $('#layer').children.length) await new Promise(f => setTimeout(f, 700)); offerUpdate(u); } catch { }
}
async function lookUpdate(b) { b.disabled = true; const u = await work(() => api('update')); b.disabled = false; if (!u) return; if (u.newer) offerUpdate(u); else toast('Você já tem a versão mais nova'); }
function offerUpdate(u) {
  const notes = (u.notes?.[LANG] || u.notes?.pt || '').split('\n').filter(Boolean), go = btn('Atualizar agora', () => runUpdate(u), '.hot');
  modal(el('h2', {}, `Versão ${u.version} disponível`), el('p', {}, `Você tem a ${S.version}. O programa baixa a nova do GitHub, troca e reabre sozinho. Seus saves e ajustes não mudam.`), notes.length > 0 && el('ul.news', {}, notes.map(n => el('li', {}, raw(n)))), el('div.row', {}, btn('Agora não', close, '.bare'), go)); go.focus();
}
async function runUpdate(u) {
  const bar = el('i'), msg = el('p', {}, 'Baixando do GitHub...'), s = modal(el('h2', {}, `Atualizando para a ${u.version}`), el('div.bar', { role: 'progressbar' }, bar), msg); s.addEventListener('mousedown', e => e.stopPropagation()); locked = true;
  const tick = setInterval(async () => { try { bar.style.width = (await api('upstat')).pct + '%'; } catch { } }, 350);
  try { await api('upgrade'); clearInterval(tick); bar.style.width = '100%'; msg.textContent = t('Pronto. Reabrindo...'); if (S.platform !== 'windows') setTimeout(() => { msg.textContent = t('Pode fechar esta aba: a versão nova abriu em outra.'); }, 4000); }
  catch (e) { clearInterval(tick); locked = false; close(); toast(e.message, true); }
}
// ---------- música de fundo ----------
// Toca só com a janela em uso: ao trocar de janela (para jogar, por exemplo), ela some aos poucos.
let au = null, away = false, level = null;
async function tune() {
  const c = S?.config; if (!c) return; const v = level ?? c.volume, on = c.music && v > 0 && !away && !document.hidden;
  if (!au) { if (!on) return; const x = new AudioContext(), g = x.createGain(); g.gain.value = 0; g.connect(x.destination); au = { x, g, ok: false };
    try { const b = await x.decodeAudioData(await (await fetch('musica.ogg')).arrayBuffer()), n = x.createBufferSource(); n.buffer = b; n.loop = true; n.loopStart = .5; n.loopEnd = .5 + 24 * 4 * 60 / 84; n.connect(g); n.start(0, .5); au.ok = true; } catch { return; } return tune(); }
  if (!au.ok) return; clearTimeout(au.stop); if (on && au.x.state !== 'running') au.x.resume(); const p = au.g.gain, t0 = au.x.currentTime, dur = on ? (level === null ? 1.6 : .08) : .7;
  p.cancelScheduledValues(t0); p.setValueAtTime(p.value, t0); p.linearRampToValueAtTime(on ? Math.pow(v / 100, 1.7) : 0, t0 + dur); if (!on) au.stop = setTimeout(() => au.x.suspend(), dur * 1000 + 100);
}
addEventListener('blur', () => { away = true; tune(); }); addEventListener('focus', () => { away = false; tune(); }); document.addEventListener('visibilitychange', tune);
for (const e of ['pointerdown', 'keydown']) addEventListener(e, () => { away = false; if (!au || au.x.state !== 'running') tune(); });
function soundFields(me) {
  const c = S.config, out = el('output', {}, raw(c.volume + '%')), r = el('input', { type: 'range', min: 0, max: 100, step: 5, value: c.volume, 'aria-label': 'Volume da música', disabled: !c.music });
  const fill = () => r.style.setProperty('--v', r.value + '%'); fill(); r.oninput = () => { level = +r.value; out.textContent = level + '%'; fill(); tune(); }; r.onchange = async () => { const v = +r.value; await save({ volume: v }); level = null; };
  return [sw('music', 'Música de fundo', 'Toca baixinho enquanto a janela está em uso e para quando você troca de janela.', me), el('div.field', { style: 'margin-top:1rem' }, el('b', {}, 'Volume da música'), el('div.vol', {}, r, out))];
}
// ---------- primeira vez ----------
let step = 0;
function setup() {
  const again = () => setup(), c = S.config, hasV = c.vaultKind === 'gdrive' ? S.google : c.vaultKind === 'folder' ? !!c.vaultPath : !!c.davUrl;
  const nav = (ok, label = 'Continuar') => el('div.row', {}, step > 0 && btn('Voltar', () => { step--; setup(); }, '.bare'), el('button.btn.hot', { disabled: !ok, onclick: () => { if (step < 2) { step++; setup(); } else save({ ready: true }).then(() => close()); } }, label));
  const s = [() => modal(el('div.top', {}, logo(), langPills(again)), el('h2', { style: 'margin-top:1rem' }, 'Onde seus saves vão morar?'), el('p', {}, 'É daqui que todos os seus dispositivos vão pegar a versão mais nova.'), vaultFields(again, again), nav(hasV)),
    () => modal(el('h2', {}, 'Quais emuladores você usa neste PC?'), el('p', {}, 'Posso procurar, ou você escolhe a pasta.'), emuFields(again), nav(true, c.emulators?.length ? 'Continuar' : 'Pular por enquanto')),
    () => modal(el('h2', {}, 'Agora o Switch'), switchFields(again), nav(true, 'Começar a usar'))][step]();
  s.style.width = 'min(640px,100%)';
}
// Percebe quando o Switch envia algo e atualiza a tela sozinho.
setInterval(async () => {
  if (busy || document.hidden) return;
  try { const p = await api('pulse'), first = !pulse, ch = !first && p.changes !== pulse.changes, au = !first && p.autoN !== pulse.autoN; pulse = p; if ((ch || au) && !$('#layer').children.length) { await load('refresh'); toast(au ? `Sincronizado sozinho: ${p.auto.sent} enviado(s), ${p.auto.received} baixado(s)` : `Novidade de ${p.by || 'outro dispositivo'}`); } } catch { }
}, 3000);
addEventListener('focus', () => { if (S?.config.ready && Date.now() - lastRead > 20000 && !busy && !$('#layer').children.length) load('refresh').catch(() => {}); });
loadLang().then(() => work(() => load()));
