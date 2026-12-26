const $ = s => document.querySelector(s), KEY = 'spf_menu_mockup_1', copy = o => JSON.parse(JSON.stringify(o));
const h = (tag, cls, ...kids) => { const e = document.createElement(tag); if (cls) e.className = cls; e.append(...kids.filter(k => k != null)); return e; };
const NAMES = { window: 'Окно', row: 'Строка', col: 'Колонка', box: 'Рамка', tabs: 'Вкладки', tab: 'Вкладка', section: 'Раздел', heading: 'Заголовок', text: 'Надпись', button: 'Кнопка', check: 'Галочка', combo: 'Список', input: 'Поле ввода', slider: 'Ползунок', table: 'Таблица', log: 'Строки текста', line: 'Линия', gap: 'Отступ', push: 'Распорка', scripts: 'Список скриптов', own: 'Свой блок' };
const FRESH = {
  text: { text: 'Новая надпись' }, heading: { text: 'Заголовок' }, button: { text: 'Кнопка' }, check: { text: 'Галочка', on: true }, combo: { text: 'Вариант 1', w: 200 }, input: { text: 'Подсказка', w: 200 },
  slider: { text: '50', label: 'Название', labelW: 200, w: 200 }, table: { cols: ['Столбец 1', 'Столбец 2'], rows: [['значение', 'значение']] }, log: { lines: ['строка 1', 'строка 2'], h: 120 }, own: { text: 'Опишите, что здесь должно быть', h: 100 },
  line: {}, gap: {}, push: {}, row: { children: [] }, col: { children: [] }, box: { children: [] }, section: { text: 'Раздел', open: true, children: [] },
  tabs: { children: [{ type: 'tab', text: 'Вкладка 1', children: [] }, { type: 'tab', text: 'Вкладка 2', children: [] }] }, tab: { text: 'Новая вкладка', children: [] },
};
const COLORS = { plain: 'Обычный', soft: 'Мягкий', dim: 'Тусклый', good: 'Зелёный', warn: 'Жёлтый', bad: 'Красный', blue: 'Голубой' };
const base = currentMenu();
let doc = copy(base), cur = 'main', sel = null, edit = true, active = {}, undo = [], redo = [], lastKey = null, scale = 1, back = [], full = false;
try { const kept = JSON.parse(localStorage.getItem(KEY)); if (kept?.windows) doc = kept; } catch { /* no storage: the file is still there */ }

const win = () => doc.windows.find(w => w.id === cur) || doc.windows[0];
function find(id, list = doc.windows, parent = null) {
  for (const n of list) { if (n.id === id) return { n, parent, list }; const r = n.children && find(id, n.children, n); if (r) return r; }
  return null;
}
const path = id => { const out = []; for (let f = find(id); f; f = f.parent && find(f.parent.id)) out.unshift(f.n); return out; };
const label = n => { const t = n.name || n.text || n.label || ''; return NAMES[n.type] + (t ? ` «${t.length > 40 ? t.slice(0, 40) + '…' : t}»` : ''); };
const newId = () => 'new' + Date.now().toString(36) + Math.random().toString(36).slice(2, 6);
const renew = n => { n.id = newId(); delete n.key; (n.children || []).forEach(renew); return n; };
const make = type => renew({ type, ...copy(FRESH[type]) });

function change(fn, key = null) {
  if (!key || key !== lastKey) { undo.push(JSON.stringify(doc)); if (undo.length > 200) undo.shift(); redo = []; }
  lastKey = key; fn(); keep(); render(); if (!key) panel();
}
function keep() { try { localStorage.setItem(KEY, JSON.stringify(doc)); } catch { /* see above */ } }
function step(from, to) { if (!from.length) return; to.push(JSON.stringify(doc)); doc = JSON.parse(from.pop()); lastKey = null; if (!find(sel)) sel = null; keep(); render(); panel(); }

// --- drawing -------------------------------------------------------------------------------------
function draw(n) {
  let e, inner; const color = n.color && n.color !== 'plain' ? ' ' + n.color : '';
  const kids = (el, dir) => { el.dataset.drop = n.id; el.dataset.dir = dir; el.append(...n.children.map(draw)); return el; };
  switch (n.type) {
    case 'text': e = h('div', 'txt' + color + (n.dotted ? ' dot' : ''), n.text); break;
    case 'heading': e = h('div', 'txt head' + color, n.text); break;
    case 'check': e = h('div', 'chk' + color, h('i', '', n.on ? '✔' : ''), n.text); break;
    case 'button': case 'combo': case 'input': case 'slider': {
      const f = h('div', n.type === 'button' ? 'b ' + (n.look || '') : 'f ' + ({ combo: 'cmb', slider: 'sl', input: 'dim' })[n.type], n.text);
      if (n.w) f.style.width = n.w + 'px';
      if (n.type === 'button' && !n.label) { e = f; break; }
      const l = n.label && h('div', 'txt', n.label); if (l && n.labelW && n.side !== 'right') l.style.width = n.labelW + 'px';
      e = h('div', 'ctl' + (n.fill ? ' fill' : ''), ...(n.side === 'right' ? [f, l] : [l, f]).filter(Boolean)); break;
    }
    case 'line': e = h('div', 'ln'); break;
    case 'gap': e = h('div', 'gp'); if (n.h) e.style.height = n.h + 'px'; break;
    case 'push': e = h('div', 'ps'); break;
    case 'own': e = h('div', 'own', n.text); break;
    case 'log': e = h('div', 'lg', n.lines.join('\n')); break;
    case 'table': {
      const cell = t => { const td = h('td'); String(t).split(/(\[[^\]]+\])/).forEach(p => p && td.append(/^\[.+\]$/.test(p) ? h('span', 'b small', p.slice(1, -1)) : p)); return td; };
      e = h('div', 'tw', h('table', 't', h('tr', '', ...n.cols.map(c => h('th', '', c))), ...n.rows.map(r => h('tr', '', ...n.cols.map((_, i) => cell(r[i] ?? '')))))); break;
    }
    case 'scripts':
      e = h('div', 'sl-l');
      for (const [g, count, list] of SAMPLE) {
        if (n.groups) e.append(h('div', 'gh', h('span', '', g + (n.counter ? '  ' + count : '')), n.menu ? h('span', 'b small', '...') : null));
        for (const [t, below, on, picked] of list) e.append(h('div', 'sr' + (on ? '' : ' off') + (picked ? ' sel' : ''), n.dot ? h('span', 'd') : null, n.toggle ? h('span', 'r', on ? '☑' : '☐') : null, n.version ? h('span', 'r', '0.2.1') : null, h('p', '', t), n.below ? h('small', '', on ? below : 'Выключен') : null));
      }
      break;
    case 'row': e = kids(h('div', 'row'), 'row'); break;
    case 'col': e = kids(h('div', 'c col'), 'col'); break;
    case 'box': e = kids(h('div', 'c box'), 'col'); break;
    case 'section':
      e = h('div', 'sec', h('div', 'sh', (n.open ? '▼    ' : '►    ') + n.text));
      if (n.open) e.append(kids(h('div', 'c sc'), 'col'));
      break;
    case 'tabs': {
      const all = n.children.filter(c => c.type === 'tab'), on = all.find(t => t.id === active[n.id]) || all[0];
      const bar = h('div', 'bar'); bar.dataset.drop = n.id; bar.dataset.dir = 'row';
      for (const t of all) { const b = h('div', 'tb' + (t === on ? ' on' : ''), t.text); tag(b, t); b.dataset.tabs = n.id; bar.append(b); }
      if (edit) { const add = h('div', 'add', '+'); add.title = 'Добавить вкладку'; add.dataset.add = n.id; bar.append(add); }
      bar.append(...n.children.filter(c => c.type !== 'tab').map(draw));
      e = h('div', 'c tabs', bar);
      if (on) { const p = h('div', 'c pane'); p.dataset.drop = on.id; p.dataset.dir = 'col'; p.append(...on.children.map(draw)); e.append(p); }
      break;
    }
  }
  if (n.grow) e.classList.add('g');
  if (['box', 'col'].includes(n.type) && n.w && !n.grow) { e.style.flex = `0 1 ${n.w}%`; e.style.width = n.w + '%'; }
  if (n.h && n.type !== 'gap') { e.style.height = n.h + 'px'; e.style.flex = 'none'; }
  return tag(e, n);
}
function tag(e, n) {
  e.dataset.id = n.id; if (n.opens) e.dataset.opens = n.opens;
  if (n.id === sel && edit) e.classList.add('sel0');
  if (n.note) { e.classList.add('noted'); e.title = 'Заметка: ' + n.note; }
  return e;
}
const el = id => $(`#stage [data-id="${CSS.escape(id)}"]`);

function render() {
  const w = win(), scrolls = {};
  document.querySelectorAll('#stage [data-id],#stage [data-drop]').forEach(x => { if (x.scrollTop) scrolls[(x.dataset.drop || x.dataset.id)] = x.scrollTop; });
  document.body.classList.toggle('edit', edit);
  const body = h('div', 'c body', ...w.children.map(draw)); body.dataset.drop = w.id; body.dataset.dir = 'col';
  const box = h('div', 'w', w.popup ? null : h('div', 'title', h('span', '', w.text), '✕'), body);
  box.style.width = w.w + 'px'; if (w.h) box.style.height = w.h + 'px'; tag(box, w);
  $('#stage').replaceChildren(box);
  const room = $('#area').clientWidth - 48; scale = full ? 1 : Math.min(1, room / w.w);
  $('#stage').style.transform = `scale(${scale})`; $('#fit').style.width = w.w * scale + 'px'; $('#fit').style.height = box.offsetHeight * scale + 'px';
  document.querySelectorAll('#stage [data-id],#stage [data-drop]').forEach(x => { const s = scrolls[x.dataset.drop || x.dataset.id]; if (s) x.scrollTop = s; });
  if (drag?.on && !drag.fresh) el(drag.id)?.classList.add('drag');
  $('#wins').replaceChildren(...doc.windows.map(x => { const b = h('button', 'ui win' + (x.id === w.id ? ' on' : ''), x.name); b.dataset.win = x.id; b.onclick = () => go(x.id); return b; }));
  $('#undo').disabled = !undo.length; $('#redo').disabled = !redo.length;
  $('#mode').textContent = edit ? 'Просмотр' : 'Вернуться к правке'; $('#mode').classList.toggle('on', !edit);
  $('#back').hidden = edit || !back.length; $('#zoom').textContent = full ? 'По ширине' : '100 %'; handles();
}
function go(id, remember) { if (remember) back.push(cur); cur = id; sel = null; render(); panel(); }
function pick(id) { sel = id; lastKey = null; render(); panel(); }

// --- properties ----------------------------------------------------------------------------------
function panel() {
  const p = $('#props'), f = sel && find(sel); p.replaceChildren();
  if (!edit) { p.append(h('p', 'hint', 'Просмотр: вкладки, галочки и разделы нажимаются, кнопки открывают свои окна.')); return; }
  if (!f) { p.append(h('h2', '', 'Как править'), h('p', 'hint', 'Нажмите на элемент, чтобы изменить его. Тащите мышкой, чтобы переставить: синяя полоса покажет, куда он встанет. Чтобы поставить рядом, ведите к боку другого элемента.'), h('p', 'hint', 'Чтобы перенести в другую вкладку или окно, задержите элемент над её названием.'), h('p', 'hint', 'Del — удалить, Ctrl+Z — отменить, Ctrl+D — копия, Esc — выбрать то, внутри чего лежит элемент, стрелки — сдвинуть.')); return; }
  const n = f.n, set = (k, v) => change(() => { if (v === '' || v == null || v === false) delete n[k]; else n[k] = v; }, sel + k);
  const crumbs = h('div', 'crumbs'); path(sel).forEach(x => { const b = h('button', 'ui' + (x.id === sel ? ' on' : ''), NAMES[x.type]); b.title = label(x); b.onclick = () => pick(x.id); crumbs.append(b); }); p.append(crumbs);
  const field = (title, k, kind = 'text') => {
    const i = document.createElement(kind === 'area' ? 'textarea' : 'input'); if (kind === 'number') i.type = 'number'; if (kind === 'area') i.rows = 3; i.value = n[k] ?? ''; i.dataset.k = k;
    i.oninput = () => { if (k === 'text' && !i.value) { change(() => { n.text = ''; }, sel + k); return; } set(k, kind === 'number' ? (+i.value > 0 ? +i.value : null) : i.value); }; p.append(h('label', 'p', title, i));
  };
  const flag = (title, k) => { const i = h('input'); i.type = 'checkbox'; i.checked = !!n[k]; i.onchange = () => { set(k, i.checked); }; p.append(h('label', 'p c', i, title)); };
  const choice = (title, k, map, none) => { const s = h('select'); for (const [v, t] of Object.entries(map)) { const o = h('option', '', t); o.value = v; s.append(o); } s.value = n[k] || none; s.onchange = () => set(k, s.value === none ? null : s.value); p.append(h('label', 'p', title, s)); };
  const listOf = (title, get, put) => { const i = h('textarea'); i.rows = 5; i.value = get(); i.oninput = () => change(() => put(i.value), sel + title); p.append(h('label', 'p', title, i)); };
  const t = n.type, holds = !!n.children, control = ['button', 'combo', 'input', 'slider'].includes(t);
  if ('text' in n) field({ combo: 'Выбранное значение', input: 'Текст в поле', slider: 'Значение', window: 'Заголовок окна' }[t] || 'Текст', 'text', ['text', 'own'].includes(t) ? 'area' : 'text');
  if (['row', 'col', 'box'].includes(t)) field('Название для себя (в меню не видно)', 'name');
  if (control) { field('Подпись рядом', 'label'); if (n.label) { field('Ширина подписи', 'labelW', 'number'); choice('Подпись стоит', 'side', { left: 'Слева', right: 'Справа' }, 'left'); } }
  if (['text', 'heading', 'check'].includes(t)) choice('Цвет', 'color', COLORS, 'plain');
  if (t === 'text') flag('Точка перед текстом', 'dotted');
  if (t === 'button') choice('Вид', 'look', { normal: 'Обычная', small: 'Маленькая', danger: 'Красная', menu: 'Без фона' }, 'normal');
  if (t === 'check') flag('Включена', 'on');
  if (t === 'section') flag('Развёрнут', 'open');
  if (['button', 'text'].includes(t)) choice('По нажатию открывает', 'opens', { '-': 'Ничего', ...Object.fromEntries(doc.windows.map(w => [w.id, w.name])) }, '-');
  if (t === 'scripts') { p.append(h('p', 'hint', 'Имена здесь для примера: в игре список строится сам. Выберите, что показывать.')); flag('Группы', 'groups'); flag('Счётчик у группы', 'counter'); flag('Кнопка «...» у группы', 'menu'); flag('Точка состояния', 'dot'); flag('Описание под именем', 'below'); flag('Галочка включения в строке', 'toggle'); flag('Версия в строке', 'version'); }
  if (t === 'log') listOf('Строки (пример)', () => n.lines.join('\n'), v => { n.lines = v.split('\n'); });
  if (t === 'table') { listOf('Столбцы, по одному в строке', () => n.cols.join('\n'), v => { n.cols = v.split('\n'); }); listOf('Данные: ячейки через |, кнопка в [скобках]', () => n.rows.map(r => r.join(' | ')).join('\n'), v => { n.rows = v.split('\n').map(r => r.split('|').map(c => c.trim())); }); }
  if (control || t === 'window') field('Ширина', 'w', 'number');
  if (['box', 'col'].includes(t) && !n.grow) field('Ширина, % строки', 'w', 'number');
  if (['box', 'log', 'table', 'own', 'window', 'gap'].includes(t)) field('Высота (пусто — по содержимому)', 'h', 'number');
  if (['box', 'col', 'row', 'log', 'table', 'own', 'scripts', 'tabs', 'input', 'combo', 'slider'].includes(t)) flag('Занять всё свободное место', 'grow');
  field('Заметка для Claude: что это должно делать', 'note', 'area');
  if (t === 'window') return;
  const acts = h('div', 'acts'), act = (title, fn, off) => { const b = h('button', 'ui', title); b.onclick = fn; b.disabled = !!off; acts.append(b); };
  const at = f.list.indexOf(n);
  act('Раньше', () => shift(-1), at === 0); act('Позже', () => shift(1), at === f.list.length - 1); act('Копия', dup); act('Удалить', del);
  if (holds && !['tab', 'tabs'].includes(t)) act('Разобрать', () => change(() => { f.list.splice(at, 1, ...n.children); sel = null; }));
  p.append(acts);
}
function shift(d) { const f = find(sel); if (!f?.parent) return; const i = f.list.indexOf(f.n), j = i + d; if (j < 0 || j >= f.list.length) return; change(() => { f.list.splice(i, 1); f.list.splice(j, 0, f.n); }); }
function del() { const f = find(sel); if (!f?.parent) return; change(() => { f.list.splice(f.list.indexOf(f.n), 1); sel = f.parent.id; }); }
function dup() { const f = find(sel); if (!f?.parent) return; change(() => { const c = renew(copy(f.n)); f.list.splice(f.list.indexOf(f.n) + 1, 0, c); sel = c.id; }); }

// --- dragging ------------------------------------------------------------------------------------
let drag = null, hover = null;
function start(e, d) { drag = { ...d, x: e.clientX, y: e.clientY, on: false }; }
function moveDrag(e) {
  if (!drag) return;
  if (!drag.on) { if (Math.hypot(e.clientX - drag.x, e.clientY - drag.y) < 5) return; drag.on = true; $('#ghost').textContent = drag.fresh ? NAMES[drag.fresh] : label(find(drag.id).n); if (!drag.fresh) el(drag.id)?.classList.add('drag'); $('#hr').style.display = $('#hb').style.display = 'none'; }
  const g = $('#ghost').style; g.display = 'block'; g.left = e.clientX + 14 + 'px'; g.top = e.clientY + 14 + 'px';
  const under = document.elementFromPoint(e.clientX, e.clientY), over = under?.closest('.tb:not(.on),[data-win]:not(.on)');
  const type = drag.fresh || find(drag.id).n.type;
  if (over !== hover) { clearTimeout(drag.timer); hover = over; if (over && !(type === 'tab' && over.dataset.tabs)) drag.timer = setTimeout(() => { if (over.dataset.win) cur = over.dataset.win; else active[over.dataset.tabs] = over.dataset.id; hover = null; render(); }, 450); }
  const area = $('#area').getBoundingClientRect(); if (e.clientY > area.bottom - 30) $('#area').scrollTop += 12; else if (e.clientY < area.top + 30) $('#area').scrollTop -= 12;
  drag.to = target(e.clientX, e.clientY, type); mark(drag.to);
}
function target(x, y, type) {
  let c = document.elementFromPoint(x, y)?.closest('#stage [data-drop]') || null;
  const inside = id => !drag.fresh && path(id).some(n => n.id === drag.id);
  const up = e => e.parentElement?.closest('#stage [data-drop]') || null;
  while (c) {
    const n = find(c.dataset.drop)?.n; if (!n) return null;
    const r = c.getBoundingClientRect(), own = c.dataset.id === n.id && ['row', 'col', 'box'].includes(n.type), side = Math.min(7, r.height / 5);
    if (inside(n.id) || (type === 'tab' ? n.type !== 'tabs' : own && n.children.length && (y < r.top + side || y > r.bottom - side || x < r.left + 5 || x > r.right - 5))) { c = up(c); continue; }
    break;
  }
  if (!c) return null;
  const n = find(c.dataset.drop).n, horiz = c.dataset.dir === 'row', kids = n.children.filter(k => k.id !== drag.id).map(k => ({ k, e: el(k.id) })).filter(k => k.e && k.e.getClientRects().length);
  for (let i = 0; i < kids.length; i++) {
    const { k, e } = kids[i], r = e.getBoundingClientRect();
    if (horiz) { if (y < r.top - 4 || (y <= r.bottom + 4 && x < r.left + r.width / 2)) return { in: n.id, before: k.id, r, line: 'l' }; continue; }
    const level = y > r.top + r.height * .2 && y < r.bottom - r.height * .2;
    if (level && type !== 'line' && !['line', 'gap', 'tabs', 'row'].includes(k.type)) { const edge = Math.min(16, r.width / 4); if (x > r.right - edge) return { beside: k.id, after: true, r, line: 'r' }; if (x < r.left + edge) return { beside: k.id, r, line: 'l' }; }
    if (y < r.top + r.height / 2) return { in: n.id, before: k.id, r, line: 't' };
  }
  const last = kids.at(-1); return { in: n.id, before: null, r: last ? last.e.getBoundingClientRect() : c.getBoundingClientRect(), line: last ? (horiz ? 'r' : 'b') : 'box' };
}
function mark(t) {
  const m = $('#mark').style; if (!t) { m.display = 'none'; return; } const r = t.r; m.display = 'block'; m.opacity = t.line === 'box' ? .35 : 1;
  const v = t.line === 'l' || t.line === 'r', b = t.line === 'box';
  m.left = (v ? (t.line === 'l' ? r.left - 5 : r.right + 1) : r.left) + 'px'; m.top = (v || b ? r.top : t.line === 't' ? r.top - 4 : r.bottom) + 'px'; m.width = (v ? 4 : r.width) + 'px'; m.height = (v || b ? r.height : 4) + 'px';
}
function endDrag() {
  if (!drag) return; const d = drag; drag = null; clearTimeout(d.timer); hover = null; $('#mark').style.display = $('#ghost').style.display = 'none';
  if (!d.on) { if (d.fresh) insert(d.fresh); return; }
  if (!d.to) { render(); return; }
  change(() => {
    let n; if (d.fresh) n = make(d.fresh); else { const f = find(d.id); n = f.n; f.list.splice(f.list.indexOf(n), 1); }
    if (d.to.beside) { const f = find(d.to.beside), pair = d.to.after ? [f.n, n] : [n, f.n]; f.list.splice(f.list.indexOf(f.n), 1, { type: 'row', id: newId(), children: pair, ...(f.n.grow || n.grow ? { grow: true } : {}) }); }
    else { const p = find(d.to.in).n, i = d.to.before ? p.children.findIndex(k => k.id === d.to.before) : p.children.length; p.children.splice(i, 0, n); if (n.type === 'tab') active[p.id] = n.id; }
    sel = n.id;
  });
}
function insert(type) {
  const n = make(type), chain = sel ? path(sel) : [win()];
  let host = null, at = 0;
  for (let i = chain.length - 1; i >= 0 && !host; i--) { const c = chain[i]; if (c.children && (type === 'tab') === (c.type === 'tabs')) { host = c; at = chain[i + 1] ? c.children.indexOf(chain[i + 1]) + 1 : c.children.length; } }
  if (type !== 'tab' && host?.type === 'window' && host.children[0]?.type === 'tabs' && !sel) { const t = host.children[0], all = t.children.filter(c => c.type === 'tab'); const on = all.find(x => x.id === active[t.id]) || all[0]; if (on) { host = on; at = on.children.length; } }
  if (!host) { alert('Вкладку можно добавить только туда, где уже есть вкладки. Выберите одну из них или добавьте элемент «Вкладки».'); return; }
  change(() => { host.children.splice(at, 0, n); if (type === 'tab') active[host.id] = n.id; sel = n.id; }); el(n.id)?.scrollIntoView({ block: 'nearest' });
}

// --- sizes ---------------------------------------------------------------------------------------
let size = null;
const wide = n => ['window', 'box', 'col', 'button', 'combo', 'input', 'slider'].includes(n.type), high = n => ['window', 'box', 'log', 'table', 'own', 'gap'].includes(n.type);
const sized = (n, e) => n.type === 'button' && !n.label ? e : ['combo', 'input', 'slider', 'button'].includes(n.type) ? e.querySelector('.f,.b') : e;
function handles() {
  const f = edit && sel && find(sel), e = f && el(sel), a = $('#hr').style, b = $('#hb').style; a.display = b.display = 'none'; if (!e || drag?.on) return;
  const r = sized(f.n, e).getBoundingClientRect(), area = $('#area').getBoundingClientRect(), seen = (x, y) => x > area.left && x < area.right && y > area.top && y < area.bottom;
  if (wide(f.n) && seen(r.right, r.top + r.height / 2)) { a.display = 'block'; a.left = r.right - 6 + 'px'; a.top = r.top + r.height / 2 - 13 + 'px'; }
  if (high(f.n) && seen(r.left + r.width / 2, r.bottom)) { b.display = 'block'; b.left = r.left + r.width / 2 - 13 + 'px'; b.top = r.bottom - 6 + 'px'; }
}
function startSize(e, axis) { e.preventDefault(); e.stopPropagation(); const n = find(sel).n, x = el(sel); size = { axis, n, r: sized(n, x).getBoundingClientRect(), full: x.parentElement.getBoundingClientRect().width, key: 'size' + Date.now() }; }
function moveSize(e) {
  const { axis, n, r, full, key } = size;
  change(() => {
    if (axis === 'h') { n.h = Math.max(10, Math.round((e.clientY - r.top) / scale)); if (n.type !== 'window') delete n.grow; return; }
    const w = (e.clientX - r.left); delete n.fill; if (n.type !== 'window') delete n.grow;
    n.w = ['box', 'col'].includes(n.type) ? Math.min(100, Math.max(8, Math.round(w / full * 100))) : Math.max(n.type === 'window' ? 200 : 30, Math.round(w / scale));
  }, key);
}

// --- what was changed ----------------------------------------------------------------------------
function changes() {
  const flat = d => { const m = new Map(); const walk = (n, parent, w) => { m.set(n.id, { n, parent, w }); (n.children || []).forEach(c => walk(c, n, w)); }; d.windows.forEach(w => walk(w, null, w)); return m; };
  const a = flat(base), b = flat(doc), out = [], where = x => { const t = [], m = b.has(x.n.id) && b.get(x.n.id) === x ? b : a; for (let p = x.parent; p; p = m.get(p.id).parent) if (['window', 'tab', 'section'].includes(p.type) || p.name) t.unshift(p.name || p.text); return t.join(' > '); };
  for (const [id, x] of a) if (!b.has(id) && (!x.parent || b.has(x.parent.id))) out.push(`Удалено: ${label(x.n)} (${where(x)})`);
  for (const [id, x] of b) {
    const o = a.get(id);
    if (!o) { if (!x.parent || a.has(x.parent.id) || x.parent.children.some(c => a.has(c.id))) out.push(`Добавлено: ${label(x.n)} (${where(x)})`); }
    else {
      if (o.parent && o.parent.id !== x.parent?.id) out.push(`Перенесено: ${label(x.n)}: ${where(o)} → ${where(x)}`);
      for (const k of new Set([...Object.keys(o.n), ...Object.keys(x.n)])) { if (['children', 'id', 'note'].includes(k) || JSON.stringify(o.n[k]) === JSON.stringify(x.n[k])) continue; out.push(`Изменено: ${label(o.n)}, ${k}: ${JSON.stringify(o.n[k]) ?? 'нет'} → ${JSON.stringify(x.n[k]) ?? 'нет'} (${where(x)})`); }
      if (x.n.children) { const now = x.n.children.map(c => c.id), was = o.n.children.map(c => c.id), p = was.filter(i => now.includes(i)), q = now.filter(i => was.includes(i)); if (p.join() !== q.join()) out.push(`Новый порядок: ${label(x.n)} (${where(x)}): ${x.n.children.map(label).join(', ')}`); }
    }
    if (x.n.note) out.push(`Заметка: ${label(x.n)} (${where(x)}): ${x.n.note}`);
  }
  return out;
}
function save() {
  const a = h('a'); a.href = URL.createObjectURL(new Blob([JSON.stringify({ format: KEY, changes: changes(), windows: doc.windows }, null, 1)], { type: 'application/json' })); a.download = 'menu_layout.json'; a.click(); setTimeout(() => URL.revokeObjectURL(a.href), 5000);
}
async function open(file) {
  try { const d = JSON.parse(await file.text()); if (d.format !== KEY || !Array.isArray(d.windows)) throw 0; change(() => { doc = { windows: d.windows }; sel = null; cur = 'main'; }); } catch { alert('Это не файл раскладки меню. Нужен menu_layout.json, сохранённый здесь.'); }
}

// --- wiring --------------------------------------------------------------------------------------
$('#pal').append(...['text', 'heading', 'button', 'check', 'combo', 'input', 'slider', 'table', 'log', 'own', 'line', 'gap', 'push', 'row', 'col', 'box', 'section', 'tab', 'tabs'].map(t => { const b = h('button', 'ui', NAMES[t]); b.title = ({ push: 'Прижимает к правому краю всё, что стоит в строке после неё', row: 'Элементы внутри стоят рядом', col: 'Элементы внутри стоят друг под другом', own: 'Пустое место с описанием: что здесь должно быть' })[t] || 'Перетащите в меню или нажмите'; b.onpointerdown = e => { if (edit && e.button === 0) { e.preventDefault(); start(e, { fresh: t }); } }; b.onkeydown = e => { if (edit && e.key === 'Enter') insert(t); }; return b; }));
$('#stage').addEventListener('pointerdown', e => {
  if (!edit || e.button !== 0) return; if (e.target.dataset.add) return; const t = e.target.closest('[data-id]'); if (!t) return; e.preventDefault(); document.activeElement?.blur();
  const n = find(t.dataset.id).n; if (n.type === 'tab') active[t.dataset.tabs] = n.id; if (n.type !== 'window') start(e, { id: n.id }); pick(n.id);
});
$('#stage').addEventListener('click', e => {
  if (e.target.dataset.add) { const p = find(e.target.dataset.add).n, n = make('tab'); change(() => { p.children.splice(p.children.filter(c => c.type === 'tab').length, 0, n); active[p.id] = n.id; sel = n.id; }); return; }
  if (edit) return; const t = e.target.closest('[data-id]'); if (!t) return; const n = find(t.dataset.id).n;
  if (n.type === 'tab') active[t.dataset.tabs] = n.id; else if (n.type === 'check') { look(n, 'on'); } else if (n.type === 'section' && e.target.classList.contains('sh')) look(n, 'open'); else if (n.type === 'scripts' && e.target.classList.contains('b')) return go('groupmenu', true); else if (n.opens && doc.windows.some(w => w.id === n.opens)) return go(n.opens, true); render();
});
let looked = new Map(); // what was pressed while looking is put back afterwards
function look(n, k) { const id = n.id + ' ' + k; if (!looked.has(id)) looked.set(id, n[k]); n[k] = !n[k]; }
$('#stage').addEventListener('dblclick', () => { const i = edit && $('#props [data-k=text]'); if (i) { i.focus(); i.select(); } });
addEventListener('pointermove', e => size ? moveSize(e) : moveDrag(e)); addEventListener('pointerup', () => { if (size) { size = null; lastKey = null; panel(); } else endDrag(); });
addEventListener('pointercancel', () => { size = null; if (drag) { drag.on = true; drag.to = null; endDrag(); } });
$('#hr').onpointerdown = e => startSize(e, 'w'); $('#hb').onpointerdown = e => startSize(e, 'h');
document.addEventListener('scroll', handles, true); addEventListener('resize', render);
$('#undo').onclick = () => step(undo, redo); $('#redo').onclick = () => step(redo, undo);
$('#mode').onclick = () => { edit = !edit; if (edit) { for (const [id, v] of looked) { const i = id.lastIndexOf(' '), f = find(id.slice(0, i)); if (f) f.n[id.slice(i + 1)] = v; } looked.clear(); back = []; } sel = null; render(); panel(); };
$('#back').onclick = () => { cur = back.pop(); render(); panel(); }; $('#zoom').onclick = () => { full = !full; render(); };
$('#reset').onclick = () => { if (confirm('Вернуть меню, как оно сейчас в игре? Правки можно будет вернуть кнопкой «Отменить».')) change(() => { doc = copy(base); sel = null; cur = 'main'; }); };
$('#save').onclick = save; $('#open').onclick = () => $('#file').click(); $('#file').onchange = e => { if (e.target.files[0]) open(e.target.files[0]); e.target.value = ''; };
$('#diff').onclick = () => { $('#list').value = changes().join('\n') || 'Пока ничего не изменено.'; $('#dlg').showModal(); };
$('#copy').onclick = async () => { const t = $('#list'); try { await navigator.clipboard.writeText(t.value); } catch { t.select(); document.execCommand('copy'); } $('#copy').textContent = 'Скопировано'; setTimeout(() => { $('#copy').textContent = 'Скопировать'; }, 1500); };
addEventListener('keydown', e => {
  if (/INPUT|TEXTAREA|SELECT/.test(e.target.tagName) || !edit || $('#dlg').open) return; const c = e.ctrlKey || e.metaKey;
  if (c && e.code === 'KeyZ') { e.preventDefault(); e.shiftKey ? step(redo, undo) : step(undo, redo); } else if (c && e.code === 'KeyY') { e.preventDefault(); step(redo, undo); } else if (c && e.code === 'KeyS') { e.preventDefault(); save(); }
  else if (e.key === 'Escape' && drag) { drag.on = true; drag.to = null; endDrag(); } else if (!sel) return; else if (e.key === 'Delete' || e.key === 'Backspace') { e.preventDefault(); del(); } else if (c && e.code === 'KeyD') { e.preventDefault(); dup(); }
  else if (e.key === 'Escape') { const f = find(sel); pick(f.parent ? f.parent.id : null); } else if (['ArrowUp', 'ArrowLeft'].includes(e.key)) { e.preventDefault(); shift(-1); } else if (['ArrowDown', 'ArrowRight'].includes(e.key)) { e.preventDefault(); shift(1); }
});
render(); panel();
