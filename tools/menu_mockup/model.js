// The menu as it is now (src/UI). Texts are keys of lang/ru.json; anything else is sample data.
const N = (type, key, props = {}, children) => {
  const n = { type };
  if (key !== null) { n.text = RU[key] || key; if (key in RU) n.key = key; }
  Object.assign(n, props);
  if (children) n.children = children;
  return n;
};
const L = k => RU[k] || k;
const row = (kids, p) => N('row', null, p, kids), col = (kids, p) => N('col', null, p, kids), box = (kids, p) => N('box', null, p, kids);
const text = (k, p) => N('text', k, p), soft = (k, p) => N('text', k, { color: 'soft', ...p }), dim = (k, p) => N('text', k, { color: 'dim', ...p });
const btn = (k, p) => N('button', k, p), small = (k, p) => N('button', k, { look: 'small', ...p }), check = (k, on = true, p) => N('check', k, { on, ...p });
const input = (k, p) => N('input', k, p), combo = (k, p) => N('combo', k, p), line = () => N('line', null), gap = () => N('gap', null), push = () => N('push', null);
const tab = (k, kids) => N('tab', k, {}, kids), tabs = kids => N('tabs', null, { grow: true }, kids), section = (k, kids, p) => N('section', k, { open: true, ...p }, kids);

function currentMenu() {
  const scripts = tab('Scripts', [row([
    box([
      input('Find a script', { fill: true }),
      small('+ ' + L('New group'), { opens: 'newgroup' }),
      N('scripts', null, { grow: true, below: true, dot: true, counter: true, groups: true, toggle: false, version: false, menu: true }),
    ], { w: 33, name: 'Список скриптов' }),
    box([
      row([N('heading', 'Беседы'), push(), check('On')]),
      soft('Люди, которые стоят рядом, заводят разговор, говорят по очереди и замолкают, когда вы подслушиваете.'),
      soft('Uses if installed: Ashe - Crystal Heart'),
      row([soft('Group'), combo('Immersion', { w: 250 }), push(), dim(L('Version') + ' 0.2.1')]),
      line(),
      col([
        check('Люди говорят друг с другом'), check('Замолкают, когда вы подслушиваете'),
        N('slider', '15', { label: 'Перерыв между беседами, с', labelW: 390, w: 234 }),
        small('Back to defaults'),
      ], { name: 'Настройки скрипта (у каждого свои)' }),
      col([soft('Keys'), row([btn('Alt+F12', { opens: 'hotkey' })])], { name: 'Клавиши скрипта (если есть)' }),
      line(),
      row([btn('Log', { opens: 'log' }), btn('Edit the code', { opens: 'editor' }), btn('Save as a mod', { opens: 'export' }), btn('...', { opens: 'more' })]),
    ], { grow: true, name: 'Карточка скрипта' }),
  ], { grow: true })]);

  const ai = tab('AI Assistant', [
    row([text(null, { text: 'Управляет Claude Code:', key: '%s is in control', color: 'good' }), text('выполняет код:  1 s')]),
    row([btn('Stop', { look: 'danger', w: 126 }), check('Assistant on'), check('Sign on the screen'), check('My movement keys stop it')]),
    line(),
    section('Programs with access', [
      N('table', null, { cols: [L('Program'), L('Access'), L('Last seen'), ''], rows: [['Claude Code', L('Allowed for good'), '26.12 12:56  (9)', '[' + L('Revoke') + '] [' + L('Forget') + ']'], ['Cursor', L('Asks for access'), '26.12 12:40  (1)', '[' + L('Allow') + '] [' + L('Forget') + ']']] }),
    ]),
    section('Connect a program', [
      text('Press a button once. After that the program connects by itself, each time you play.'),
      row([text('Claude Code', { color: 'good' }), text('connected'), btn('Disconnect'), btn('Claude Desktop'), btn(L('Connect') + ' Cursor')]),
      row([btn('Copy the command for Claude Code'), btn('Copy the settings for other programs'), btn('Test the connection')]),
    ]),
    line(),
    row([text(null, { text: 'Действий: 2, неудачных: 0', key: 'Actions: %d, failed: %d' }), small('Copy')]),
    N('table', null, { grow: true, cols: [L('Time'), L('Action'), L('Answer'), L('Seconds')], rows: [['12:56:10', 'look_around {}', 'Гарцующая кобыла, 7 человек рядом', '0.4'], ['12:56:02', 'walk_to {"name": "Садия"}', 'дошёл', '3.1']] }),
  ]);

  const form = { label: '', labelW: 306 };
  const settings = tab('Settings', [
    soft('Appearance'),
    combo('Русский', { ...form, label: L('Language'), w: 216 }),
    combo('100 %', { ...form, label: L('Size of the menu'), w: 216 }),
    gap(), soft('Keys'),
    btn('Shift+F5', { ...form, label: L('Open this menu'), opens: 'hotkey' }),
    btn('Shift+F9', { ...form, label: 'Подойди сюда' }),
    btn('Alt+F12', { ...form, label: 'Команды NPC' }),
    gap(), soft('Scripts'),
    btn('Restart all scripts'),
    gap(), dim('The Elder Python Scrolls 0.1.3'),
  ]);

  const developer = tab('For developers', [tabs([
    tab('State', [
      row([text(null, { text: 'Версия: 0.1.3', key: 'SPF Version: %s' }), text('Python works', { color: 'good' })]),
      text('Поколение сессии: 2 | В игре: да'), line(),
      row([btn('Reload All Scripts'), btn('Save Global Storage'), btn('Emit Test Event')]), line(),
      text('Событий получено: 5120 (потеряно: 0, в очереди: 0)'), text('Задачи игрового потока: 840/840 (потеряно: 0, в очереди: 0)'),
      text('Синхронных запросов: 311 (таймаутов: 0)'), text('Обработка в игровом потоке, мкс (посл. / макс.): 12 / 900'),
      text('Горячих перезагрузок: 1 | Ошибок Python: 0'), text('Правил боя до урона: 0 | Нативных плагинов: 0'), line(),
      text('Optional Skyrim Plugins:'), text('•  PapyrusExtender (po3_PapyrusExtender.dll): загружен'), text('•  PapyrusUtil (PapyrusUtil.dll): загружен'),
    ]),
    tab('Performance', [
      text('How long the scripts work. Python has a thread of its own, so a slow script delays other scripts, not the picture.'),
      N('table', null, { cols: ['ID', 'Version', 'Trust', 'Calls / Err / TO', 'Avg / Max ms', 'Total, ms', ''].map(L), rows: [['small_talk', '0.2.1', 'trusted', '412 / 0 / 0', '0.31 / 4.2', '128', '[' + L('Log') + ']'], ['npc_orders', '0.1.0', 'trusted', '37 / 0 / 0', '0.12 / 0.9', '4', '[' + L('Log') + ']']] }),
      text('Механики (1)'), check('tavern_life.dance (tavern_life)'),
    ]),
    tab('Events', [
      input('spf_ui_ping', { label: L('Event Name'), side: 'right', w: 396 }), input('{"ping": true}', { label: L('Payload JSON'), side: 'right', w: 396 }),
      btn('Emit Synthetic Event'), line(),
      row([input('filter (name / source / payload)', { w: 260 }), check('Pause', false)]),
      N('log', null, { grow: true, lines: ['cell_changed  [game, gen 2]  {"cell": "WhiterunBanneredMare"}', 'hit  [game, gen 2]  {"target": 20, "damage": 4.0}', 'menu_opened  [game, gen 2]  {"menu": "InventoryMenu"}'] }),
    ]),
    tab('Console', [
      row([input('Python (persistent namespace; e.g. spf.get_player())', { grow: true }), btn('Run', { w: 100 })]),
      row([check('info'), check('warn'), check('error'), input('filter', { w: 220 }), btn('Copy')]), line(),
      N('log', null, { grow: true, lines: ['[info] [Runtime] 21 modules loaded', '[info] [Repl] <Actor "Аргус" 0x14>'] }),
    ]),
    tab('Inspector', [
      row([input('0x14', { label: L('Target FormID (hex)'), side: 'right', w: 144 }), btn('Inspect Player (0x14)'), btn('Inspect FormID')]), line(),
      text("Ячейка: 'Гарцующая кобыла' (0x0001605E) | Мир: '' | Час: 11.75 | Погода: SkyrimClear"),
      text("Актёр 'Аргус' (0x00000014) ур. 1 | ЗД 105/105 | МА 89/89 | ЗС 89/89 | Золото 10064"),
      gap(), text('Объекты рядом (2)'), N('log', null, { grow: true, lines: ['0x00013BA3 | Садия | 210u | Актёр', '0x0006D4B2 | Кружка | 95u | Предмет'] }),
    ]),
    tab('Papyrus Explorer', [
      text('Inspect any Papyrus script loaded by the VM - vanilla, SKSE, or natives added by other plugins (PapyrusExtender, PapyrusUtil, JContainers...) - and call its functions. Python: spf.papyrus.script(name).Func(...)'),
      row([input('StorageUtil', { label: L('Script'), side: 'right', w: 260 }), btn('Describe'), btn('List loaded scripts')]),
      section('Known Papyrus extensions', [row([small('SKSE (SKSE)'), small('PapyrusUtil (StorageUtil)'), small('JContainers (JValue)')])], { open: false }), line(),
      text('StorageUtil наследует (none)'),
      N('log', null, { h: 220, lines: ['Глобальные функции (2)', 'Int GetIntValue(Form akObj, String key, Int missing) native', 'Int SetIntValue(Form akObj, String key, Int value) native'] }),
      text('Вызвать StorageUtil.GetIntValue'), row([input('[20, "", 0]', { grow: true }), btn('Call', { w: 90 })]),
      dim('Args are a JSON array; object params take FormIDs; types are coerced from the VM signature.'),
    ]),
  ])]);

  const main = { id: 'main', type: 'window', name: 'Главное окно', text: 'The Elder Python Scrolls (Shift+F5)', w: 1080, h: 684, children: [
    tabs([scripts, ai, settings, developer, N('text', 'Everything works', { color: 'good', dotted: true })]),
  ] };
  const win = (id, name, title, w, h, children) => ({ id, type: 'window', name, text: title, w, h, children });
  const pop = (id, name, w, children) => ({ id, type: 'window', popup: true, name, w, children });
  const windows = [main,
    win('log', 'Журнал скрипта', L('Log') + ': Беседы', 756, 560, [
      row([combo('Беседы', { w: 234 }), input('filter text', { w: 198 }), check('Pause', false), check('Follow'), btn('Clear')]),
      row([check('Log'), check('Warnings', true, { color: 'warn' }), check('Errors', true, { color: 'bad' }), check('Events', true, { color: 'blue' }), check('Framework', true, { color: 'good' }), btn('Copy')]),
      N('log', null, { grow: true, lines: ['12:56:01  Скрипт запущен', '12:56:14  Беседа: Садия и Хульда', '12:57:20  Беседа окончена'] }),
    ]),
    win('editor', 'Редактор кода', L('Script Editor') + ': Беседы', 960, 640, [
      row([btn('Save', { look: 'menu' }), btn('Revert', { look: 'menu' }), btn('Reload module', { look: 'menu' }), btn('Refresh file list', { look: 'menu' })], { name: 'Верхнее меню' }),
      row([box([text('main.py'), text('spf_module.json'), text('lang\\ru.json')], { w: 21, name: 'Файлы' }),
        col([dim('small_talk\\main.py'), N('log', null, { grow: true, lines: ['import spf', '', 'DEFAULTS = {"enabled": True, "privacy": True, "pause": 15.0}'] }), text(null, { text: 'Строк: 240', key: 'Lines' })], { grow: true })], { grow: true }),
    ]),
    pop('newgroup', 'Новая группа', 380, [row([input('Name of the group', { w: 216 }), btn('Create')])]),
    pop('groupmenu', 'Меню группы «...»', 320, [text('Enable all'), text('Disable all'), line(), text('Up'), text('Down'), row([input('Погружение', { w: 150 }), btn('Rename')]), text('Remove the group')]),
    pop('more', 'Меню скрипта «...»', 260, [text('Restart the script'), line(), text('Delete the script...', { color: 'bad', opens: 'delete' })]),
    pop('delete', 'Удаление скрипта', 460, [text('Удалить «Беседы»?'), text('Its folder goes to the Recycle Bin, you can restore it from there.'), dim('...\\PythonScripts\\small_talk'), row([btn('Delete'), btn('Cancel')])]),
    pop('export', 'Сохранить как мод', 500, [text('Сохранить «Беседы» отдельным модом'), input('Small Talk', { w: 324 }), row([soft('Group'), combo('Immersion', { w: 216 }), btn('Save')]),
      soft('The script itself stays where it is. In Mod Organizer 2: the button "Install a new mod from an archive".')]),
    pop('hotkey', 'Выбор клавиши', 400, [combo('F5', { w: 162 }), row([check('Shift'), check('Ctrl', false), check('Alt', false)]), row([btn('Apply'), btn('Reset to default'), btn('Cancel')])]),
  ];
  const ids = (n, id) => { n.id = id; (n.children || []).forEach((c, i) => ids(c, `${id}/${c.type}${i}`)); };
  windows.forEach(w => ids(w, w.id));
  return { windows };
}
const SAMPLE = [
  ['Игровой процесс', '2/2', [['Автолечение', 'Пьёт зелье, когда здоровья мало.', 1], ['Стартовый набор', 'Выдаёт вещи и заклинания в начале игры.', 1]]],
  ['Проверки', '1/3', [['Возмездие', '', 0], ['Команды NPC', 'Alt+F12: окно команд для NPC под прицелом: поесть, напасть.', 1], ['Проверка анимаций', '', 0]]],
  ['Погружение', '4/5', [['Беседы', 'Люди, которые стоят рядом, заводят разговор.', 1, 1], ['Жизнь таверны', 'Гости хлопают и танцуют под песни барда.', 1], ['Мерзлявые', 'В снег люди растирают руки, греют ладони и дрожат.', 1], ['Настороженные', '', 0], ['Порядок на столах', 'Жители поднимают упавшие вещи.', 1]]],
  ['Без группы', '1/2', [['Мастерская копий', '', 0], ['Подойди сюда', 'Shift+F9: позвать человека под прицелом.', 1]]],
];
