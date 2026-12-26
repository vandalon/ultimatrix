'use strict';
const form = document.querySelector('#settings-form');
const controls = document.querySelector('#controls');
const save = document.querySelector('#save');
const saveBar = document.querySelector('.save-bar');
const notice = document.querySelector('#notice');
let invaders = false, pongSlide = false, tetris = false, plumber = false;  // the Invaders face: a tap on the controller fires
let ownNight = false;  // Mario and Luigi paint their own night from the sun: the schedule only dims, the red clock needs a dark room
let initial = '', busy = false, saving = false, savedSwap = false, saveTimer = 0, noticeTimer = 0;
const field = name => form.elements.namedItem(name);
const encoded = () => new URLSearchParams(new FormData(form));
// Everything applies live except the panel colour swap, which only takes effect after a restart:
// automatic saves keep sending the last saved value for it.
function payload(withRestart) {
  const params = encoded();
  params.set('ldrGap', field('ldrGapMode').value === 'fixed' ? field('ldrGapCounts').valueAsNumber : -1);
  if (!withRestart) { if (savedSwap) params.set('swapBlueGreen', 'on'); else params.delete('swapBlueGreen'); }
  return params;
}
function message(text, error = false) { clearTimeout(noticeTimer); notice.textContent = text; notice.classList.toggle('error', error); notice.hidden = false; }
// Every slider also gets a number field beside it for precise tuning (not submitted: no name)
// Collapsible sections remember open or closed in this browser (each section by its id, the inner ones by their title); a link to a closed section opens it
{
  const keyOf = d => 'um-open-' + ((d.closest('section[id]') || {}).id || '') + '-' + (d.parentElement.matches('section') ? '' : (d.querySelector(':scope>summary') || {}).textContent);
  const all = () => document.querySelectorAll('details');
  for (const d of all()) {
    try { const v = localStorage.getItem(keyOf(d)); if (v !== null) d.open = v === '1'; } catch (_) {}
    d.addEventListener('toggle', () => { try { localStorage.setItem(keyOf(d), d.open ? '1' : '0'); } catch (_) {} });
  }
  const reveal = () => { const target = location.hash.length > 1 ? document.getElementById(decodeURIComponent(location.hash.slice(1))) : null; const d = target && target.querySelector(':scope>details'); if (d) d.open = true; };
  window.addEventListener('hashchange', reveal);
  document.addEventListener('click', event => { const link = event.target.closest('a[href^="#"]'); if (!link) return; const target = document.getElementById(link.getAttribute('href').slice(1)); const d = target && target.querySelector(':scope>details'); if (d) d.open = true; });
  reveal();
}
const rangeNums = [];
// The blue fill of a single slider follows its value (see theme.css); values set from script fire no event, so it is refreshed twice a second too
function syncFill() { for (const r of document.querySelectorAll('input[type=range]')) { const f = (r.value - r.min) / ((r.max || 100) - r.min || 1); r.style.setProperty('--f', Math.min(1, Math.max(0, f))); } }
document.addEventListener('input', syncFill, true);
setInterval(syncFill, 500);
syncFill();
function syncNums() { for (const [range, num] of rangeNums) if (document.activeElement !== num) num.value = range.value; }
function addRangeNums() {
  const groups = new Map();
  for (const range of document.querySelectorAll('input[type=range]')) {
    const anchor = range.closest('.dual') || range;
    if (!groups.has(anchor)) groups.set(anchor, []);
    groups.get(anchor).push(range);
  }
  for (const [anchor, ranges] of groups) {
    const box = document.createElement('div'); box.className = 'range-nums';
    for (const range of ranges) {
      const label = document.createElement('label'), num = document.createElement('input');
      if (ranges.length > 1) label.textContent = (range.getAttribute('aria-label') || 'Value') + ' ';
      num.setAttribute('aria-label', range.getAttribute('aria-label') || 'Value');
      num.type = 'number'; num.min = range.min; num.max = range.max; num.step = range.step || 1; num.value = range.value; num.inputMode = 'numeric';
      num.addEventListener('input', () => { if (num.value === '' || isNaN(+num.value)) return; range.value = num.value; range.dispatchEvent(new Event('input', { bubbles: true })); });
      num.addEventListener('change', () => { num.value = range.value; range.dispatchEvent(new Event('change', { bubbles: true })); });
      label.append(num); box.append(label); rangeNums.push([range, num]);
    }
    if (ranges.length > 1) {  // two knobs: the boxes go below the slider and its labels
      box.classList.add('below');
      (anchor.nextElementSibling?.classList.contains('range-labels') ? anchor.nextElementSibling : anchor).after(box);
    } else {
      const row = document.createElement('div'); row.className = 'range-row';
      anchor.replaceWith(row); row.append(anchor, box);
    }
  }
}
addRangeNums();
document.addEventListener('click', () => setTimeout(syncNums, 0));
function brightness(event) {
  const high = field('brightness'), low = field('minimumBrightness'), auto = field('autoBrightness').checked;
  if (auto) {
    if (event && event.target === low) high.value = Math.max(Number(high.value), Number(low.value));
    else low.value = Math.min(Number(low.value), Number(high.value));
  }
  document.querySelector('#brightness-value').textContent = auto ? low.value + ' – ' + high.value : high.value;
  document.querySelector('#brightness-dual').classList.toggle('auto', auto);
  const dual = document.querySelector('#brightness-dual');
  dual.style.setProperty('--lo', auto ? (Number(low.value) - 1) / 254 : 0);
  dual.style.setProperty('--hi', (Number(high.value) - 1) / 254);
  const nightOn = field('nightEnabled').checked, clockOn = field('nightClock').checked;
  document.querySelector('#night-binary').hidden = !clockOn;
  document.querySelector('#night-fields').hidden = !nightOn;
  document.querySelector('#own-night').hidden = !ownNight;
  document.querySelector('#night-times').hidden = field('nightSun').checked;
  const sunHint = document.querySelector('#sun-hint'); sunHint.hidden = !field('nightSun').checked || !sunHint.textContent;
  document.querySelector('#range-low').textContent = auto ? 'Dimmest' : 'Minimum';
  const minNum = rangeNums.find(([range]) => range === low); if (minNum) minNum[1].parentElement.hidden = !auto;
  syncNums();
}
let sensorState = {}, sensorRevision = 0;
function activeLightReading() {
  const { settings, lightControl } = sensorState;
  if (field('autoBrightness').checked && settings?.ldrPin === +field('ldrPin').value &&
      settings.ldrAverageSeconds === +field('ldrAverageSeconds').value) return lightControl;
}
function sensor(event) {
  const dark = field('ldrDark'), light = field('ldrLight');
  const fixedGap = field('ldrGapMode').value === 'fixed';
  field('ldrGapCounts').disabled = !fixedGap;
  document.querySelector('#ldr-gap-fixed').hidden = !fixedGap;
  if (event && event.target === light) dark.value = Math.min(Number(dark.value), Math.max(Number(light.value) - 1, 0));
  else light.value = Math.max(Number(light.value), Number(dark.value) + 1);
  if (Number(dark.value) >= Number(light.value)) dark.value = Math.max(Number(light.value) - 1, 0);
  const box = document.querySelector('#sensor-dual'), mark = document.querySelector('#sensor-mark');
  box.style.setProperty('--lo', Number(dark.value) / 4095);
  box.style.setProperty('--hi', Number(light.value) / 4095);
  document.querySelector('#sensor-range').textContent = dark.value + ' – ' + light.value;
  const control = activeLightReading(), reading = control?.average == null ? -1 : Math.round(control.average);
  const ldr = document.querySelector('#brightness-ldr');
  ldr.hidden = mark.hidden = reading < 0;
  if (reading >= 0) ldr.textContent = 'Light sensor reading: ' + reading + ' (' + control.average.toFixed(3) + ')';
  box.style.setProperty('--mark', reading / 4095);
  syncNums();

  const seconds = +field('ldrAverageSeconds').value, auto = field('autoBrightness').checked;
  const label = seconds ? seconds + ' s average' : '0 s (latest sample)';
  let status = auto ? 'Waiting for selected window' : 'Sensor is off';
  if (control) {
    const { average, samples, windowSamples } = control;
    status = samples ? average.toFixed(3) + ' counts' : 'Collecting samples';
    if (samples && seconds * 10 > windowSamples) status += ' · Low memory, using ' + windowSamples / 10 + ' s';
    if (samples < windowSamples) status += ' · ' + samples + '/' + windowSamples + ' samples';
  }
  document.querySelector('#sensor-averaging').textContent = label + ' · ' + status;

  const { lightReadingAverage: two, lightReadingAverage5s: five, lightReadingAverage10s: ten, nightWhy } = sensorState;
  const averageText = value => value == null ? '—' : value.toFixed(2);
  document.querySelector('#sensor-reading').textContent = auto && sensorState.settings?.ldrPin === +field('ldrPin').value ?
    '2 s: ' + averageText(two) + ' · 5 s: ' + averageText(five) + ' · 10 s: ' + averageText(ten) +
    (nightWhy ? ' · Night clock trigger: ' + (nightWhy === 'dark' ? 'the light sensor detected a dark room' : 'the night schedule says so') : '') : '';
}
function locationMode(data) {   // the place the clock uses, and the fields for a place typed by hand
  const own = field('locationManual').checked;
  field('latitude').disabled = !own; field('longitude').disabled = !own;
  if (!data) return;
  const s = data.settings, source = { own: 'set by you', wifi: 'from the Wi-Fi networks nearby', zone: 'from your time zone (its main city)', network: 'from your network', none: '' }[s.locationSource] || '';
  document.querySelector('#location-now').textContent = s.hasLocation ? 'Current location: ' + s.latitude + ', ' + s.longitude + (source ? ' (' + source + ')' : '') : 'The clock does not know its location yet.';
}
function timezoneMode() {
  const auto = field('autoTimezone').checked;
  field('timezone').disabled = auto; document.querySelector('#device-timezone').disabled = auto;
  document.querySelector('#timezone-field').style.opacity = auto ? 0.45 : 1;
}
// Sports: which sports may take the panel, in priority order (hidden field sportsOrder, "f1,football")
// The default order is by popularity (NFL, NBA, MLB); the order the user drags is saved in sportsOrder
const SPORTS = [['football', 'Football'], ['f1', 'F1'], ['motogp', 'MotoGP'], ['nfl', 'NFL'], ['nba', 'NBA'], ['mlb', 'MLB']];
// Freedom mode: for our American friends, football is called soccer in the face picker and the sports list (this browser only)
function freedomMode() { try { return localStorage.getItem('freedom') === '1'; } catch (_) { return false; } }
function applyFreedom() {
  const soccer = freedomMode();
  SPORTS.find(s => s[0] === 'football')[1] = soccer ? 'Soccer' : 'Football';
  const label = document.querySelector('#faces [data-face="football"] b');
  if (label) label.textContent = soccer ? 'Soccer' : 'Football';
}
const NBA_TEAMS = [['ATL', 'Atlanta Hawks'], ['BOS', 'Boston Celtics'], ['BKN', 'Brooklyn Nets'], ['CHA', 'Charlotte Hornets'], ['CHI', 'Chicago Bulls'], ['CLE', 'Cleveland Cavaliers'], ['DAL', 'Dallas Mavericks'], ['DEN', 'Denver Nuggets'], ['DET', 'Detroit Pistons'], ['GS', 'Golden State Warriors'], ['HOU', 'Houston Rockets'], ['IND', 'Indiana Pacers'], ['LAC', 'LA Clippers'], ['LAL', 'Los Angeles Lakers'], ['MEM', 'Memphis Grizzlies'], ['MIA', 'Miami Heat'], ['MIL', 'Milwaukee Bucks'], ['MIN', 'Minnesota Timberwolves'], ['NO', 'New Orleans Pelicans'], ['NY', 'New York Knicks'], ['OKC', 'Oklahoma City Thunder'], ['ORL', 'Orlando Magic'], ['PHI', 'Philadelphia 76ers'], ['PHX', 'Phoenix Suns'], ['POR', 'Portland Trail Blazers'], ['SAC', 'Sacramento Kings'], ['SA', 'San Antonio Spurs'], ['TOR', 'Toronto Raptors'], ['UTAH', 'Utah Jazz'], ['WSH', 'Washington Wizards']].map(([value, label]) => ({ value, label }));
const NFL_TEAMS = [['ARI', 'Arizona Cardinals'], ['ATL', 'Atlanta Falcons'], ['BAL', 'Baltimore Ravens'], ['BUF', 'Buffalo Bills'], ['CAR', 'Carolina Panthers'], ['CHI', 'Chicago Bears'], ['CIN', 'Cincinnati Bengals'], ['CLE', 'Cleveland Browns'], ['DAL', 'Dallas Cowboys'], ['DEN', 'Denver Broncos'], ['DET', 'Detroit Lions'], ['GB', 'Green Bay Packers'], ['HOU', 'Houston Texans'], ['IND', 'Indianapolis Colts'], ['JAX', 'Jacksonville Jaguars'], ['KC', 'Kansas City Chiefs'], ['LAC', 'Los Angeles Chargers'], ['LAR', 'Los Angeles Rams'], ['LV', 'Las Vegas Raiders'], ['MIA', 'Miami Dolphins'], ['MIN', 'Minnesota Vikings'], ['NE', 'New England Patriots'], ['NO', 'New Orleans Saints'], ['NYG', 'New York Giants'], ['NYJ', 'New York Jets'], ['PHI', 'Philadelphia Eagles'], ['PIT', 'Pittsburgh Steelers'], ['SEA', 'Seattle Seahawks'], ['SF', 'San Francisco 49ers'], ['TB', 'Tampa Bay Buccaneers'], ['TEN', 'Tennessee Titans'], ['WSH', 'Washington Commanders']].map(([value, label]) => ({ value, label }));
const MLB_TEAMS = [['ARI', 'Arizona Diamondbacks'], ['ATH', 'Athletics'], ['ATL', 'Atlanta Braves'], ['BAL', 'Baltimore Orioles'], ['BOS', 'Boston Red Sox'], ['CHC', 'Chicago Cubs'], ['CHW', 'Chicago White Sox'], ['CIN', 'Cincinnati Reds'], ['CLE', 'Cleveland Guardians'], ['COL', 'Colorado Rockies'], ['DET', 'Detroit Tigers'], ['HOU', 'Houston Astros'], ['KC', 'Kansas City Royals'], ['LAA', 'Los Angeles Angels'], ['LAD', 'Los Angeles Dodgers'], ['MIA', 'Miami Marlins'], ['MIL', 'Milwaukee Brewers'], ['MIN', 'Minnesota Twins'], ['NYM', 'New York Mets'], ['NYY', 'New York Yankees'], ['PHI', 'Philadelphia Phillies'], ['PIT', 'Pittsburgh Pirates'], ['SD', 'San Diego Padres'], ['SF', 'San Francisco Giants'], ['SEA', 'Seattle Mariners'], ['STL', 'St. Louis Cardinals'], ['TB', 'Tampa Bay Rays'], ['TEX', 'Texas Rangers'], ['TOR', 'Toronto Blue Jays'], ['WSH', 'Washington Nationals']].map(([value, label]) => ({ value, label }));
// The plan under Sports: what the clock found in the schedules and what it will do about it (computed here from /api/sports)
let sportsPlanTimer = 0;
const prepPicker = document.querySelector('#sportsPrep');
let prepChoiceChanged = false;
async function sportsPlan() {
  const box = document.querySelector('#sports-plan');
  clearTimeout(sportsPlanTimer);
  sportsPlanTimer = setTimeout(sportsPlan, 60000);
  if (document.hidden) return;
  let d;
  try { d = await (await fetch('/api/sports', { cache: 'no-store' })).json(); } catch (_) { box.textContent = 'The clock did not answer.'; return; }
  sportsPrepWatch();  // a face the clock prepares by itself shows its progress too
  let readyOption;
  for (const option of prepPicker.options) {
    option.dataset.label ??= option.textContent;
    const ready = option.value === d.spare;
    option.textContent = option.dataset.label + (ready ? ' (ready)' : '');
    option.style.fontWeight = ready ? 'bold' : '';
    if (ready) readyOption = option;
  }
  if (readyOption && (!prepChoiceChanged || prepPicker.value === readyOption.value)) {
    prepPicker.value = readyOption.value;
    prepChoiceChanged = false;
  }
  if (!d.order.length) { box.textContent = 'Tick a sport above to see what the clock will switch to.'; return; }
  const names = Object.fromEntries(SPORTS), rows = [];
  const esc = s => String(s ?? '').replace(/[&<>"']/g, c => '&#' + c.charCodeAt(0) + ';');  // event names come from the feeds and go into innerHTML below
  d.order.forEach((id, rank) => (d.sports[id]?.events || []).forEach(e => rows.push({ id, rank, ...e, n: esc(e.n) })));
  rows.sort((a, b) => a.s - b.s || a.rank - b.rank);
  const clock = t => new Date(t * 1000).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' });
  // A start further than a week away shows its date instead of the weekday, the time below it in the table
  const time = (t, br) => t - d.now > 7 * 86400 ? new Date(t * 1000).toLocaleDateString([], { day: 'numeric', month: 'short' }) + (br ? '<br>' : ', ') + clock(t) : new Date(t * 1000).toLocaleString([], { weekday: 'short', hour: '2-digit', minute: '2-digit' });
  const on = r => r.l || (d.now >= r.s - d.lead && d.now < r.e);
  const lines = rows.filter(r => r.e + d.hold > d.now).map(r => {
    const from = r.s - d.lead, until = r.e;
    const overlaps = rows.filter(o => o !== r && o.rank < r.rank && o.s - d.lead < until && Math.max(o.e, o.l ? d.now : 0) > from);  // higher-ranked events on during this one
    const before = overlaps.find(o => o.s - d.lead <= from);  // already on when this one would start
    const later = overlaps.filter(o => o.s - d.lead > from).sort((x, y) => x.s - y.s)[0];  // takes over part-way
    const rival = before && Math.max(before.e, before.l ? d.now : 0) >= until ? before : null;  // covers all of it: never shown
    let status;
    const finished = r.e <= d.now && !r.l;
    const next = finished && rows.find(o => o.id === r.id && o.s >= r.e && o.s - r.e <= d.bridge);
    if (next) status = d.mode === r.id ? 'Finished, stays for ' + next.n : 'Finished';
    else if (finished) status = d.mode === r.id ? 'Finished, home at ' + time(r.e + d.hold) : 'Finished';
    else if (d.paused > from) status = 'Paused: you chose a face by hand';
    else if (rival) status = 'Skipped: ' + names[rival.id] + ' ' + rival.n + ' is on';
    else if (before && later) status = 'From ' + clock(before.e) + ' (after ' + names[before.id] + '), until ' + names[later.id] + ' ' + later.n + ' at ' + clock(later.s - d.lead);
    else if (before) status = 'From ' + clock(before.e) + ', after ' + names[before.id] + ' ' + before.n;
    else if (later) status = (on(r) ? 'On now' : 'Switches at ' + time(from)) + ', until ' + names[later.id] + ' ' + later.n + ' at ' + clock(later.s - d.lead);
    else if (on(r)) status = d.mode === r.id ? 'On now' : 'On now, switching';
    else status = 'Switches at ' + time(from);
    return '<tr><td>' + names[r.id] + '</td><td>' + (r.n || '') + '</td><td>' + time(r.s, true) + '</td><td>' + status + '</td></tr>';
  });
  const upcoming = id => (d.sports[id]?.events || []).some(e => e.e + d.hold > d.now);
  const seasons = d.order.filter(id => !upcoming(id) && d.sports[id]?.next > d.now).map(id => names[id] + ' ' + (d.sports[id].nextName ? esc(d.sports[id].nextName) + ', ' : '') + time(d.sports[id].next));
  const checked = Math.max(0, ...Object.values(d.sports).map(x => x.checked || 0));
  box.innerHTML = (lines.length ? '<table class="plan"><thead><tr><th>Sport</th><th>What</th><th>Starts</th><th>Plan</th></tr></thead><tbody>' + lines.join('') + '</tbody></table>' : 'Nothing found yet. The clock reads the schedules every few minutes.')
    + (seasons.length ? '<small>Next season: ' + seasons.join('; ') + '.</small> ' : '') + '<small>' + (checked ? 'Schedules read ' + time(checked) + '. ' : '') + d.today + ' of ' + d.max + ' automatic switches used today. ' + (d.spare ? 'Ready in the spare slot: ' + (SPORTS.find(s => s[0] === d.spare)?.[1] || esc(d.spare)) + ' (a switch to it takes seconds).' : 'Nothing is prepared in the spare slot yet.') + (d.home ? '' : ' No home face: the clock stays on the sport face after the event.') + '</small>';
}
// Progress of a face being prepared (also one the clock started by itself): message and bar under the button, the list locked meanwhile
prepPicker.addEventListener('change', () => { prepChoiceChanged = true; });
let prepTimer = 0, prepSeenBusy = false, prepWatchUntil = 0;
async function sportsPrepWatch() {
  clearTimeout(prepTimer);
  const bar = document.querySelector('#sportsPrepBar'), msg = document.querySelector('#sportsPrepMsg'), pick = document.querySelector('#sportsPrep'), go = document.querySelector('#sportsPrepGo');
  if (!bar || document.hidden) return;
  let d;
  try { d = await (await fetch('/api/firmware', { cache: 'no-store' })).json(); } catch (_) { return; }
  if (d.busy) {
    prepSeenBusy = true;
    msg.textContent = d.message;
    bar.hidden = !d.total; bar.value = d.total ? d.received / d.total * 100 : 0;
    pick.disabled = go.disabled = true;
    prepTimer = setTimeout(sportsPrepWatch, 2000);
    return;
  }
  pick.disabled = go.disabled = false;
  bar.hidden = true;
  if (prepSeenBusy) { prepSeenBusy = false; msg.textContent = d.failed ? d.message : 'Done. The face is ready in the spare slot.'; sportsPlan(); }
  else if (Date.now() < prepWatchUntil) prepTimer = setTimeout(sportsPrepWatch, 2000);  // asked, but it has not started yet (it waits for an album cover)
}
document.querySelector('#sportsPrepGo')?.addEventListener('click', async () => {
  const msg = document.querySelector('#sportsPrepMsg'), mode = document.querySelector('#sportsPrep').value;
  msg.textContent = 'Asking the clock…';
  try {
    const r = await fetch('/api/sports/prepare', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: 'mode=' + encodeURIComponent(mode) });
    const j = await r.json().catch(() => ({}));
    msg.textContent = j.message || (r.ok ? 'Done.' : 'The clock refused.');
    if (r.status === 202) { prepWatchUntil = Date.now() + 180000; sportsPrepWatch(); }
  } catch (_) { msg.textContent = 'The clock did not answer.'; }
});
function sportsInit(settings) {
  const list = document.querySelector('#sports-list'), box = field('sportsOrder');
  const chosen = (settings.sportsOrder || '').split(',').filter(id => SPORTS.some(s => s[0] === id));
  // the clock keeps only the sports that are on, in order; the places of the ones that are off are kept in this browser, so moving one still sticks
  let kept = [];
  try { kept = JSON.parse(localStorage.getItem('sportsAll') || '[]').filter(id => SPORTS.some(s => s[0] === id)); } catch (_) {}
  const all = SPORTS.map(s => s[0]), on = new Set(chosen);
  let order = kept.length ? [...kept, ...all.filter(id => !kept.includes(id))] : [...chosen, ...all.filter(id => !chosen.includes(id))];
  const places = order.map((id, i) => on.has(id) ? i : -1).filter(i => i >= 0);
  chosen.forEach((id, k) => { order[places[k]] = id; });  // the sports that are on take their places in the order the clock has them
  const save = () => { try { localStorage.setItem('sportsAll', JSON.stringify(order)); } catch (_) {} box.value = order.filter(id => on.has(id)).join(','); render(); dirty(); setTimeout(sportsPlan, 2500); };
  function render() {
    list.replaceChildren(...order.map((id, i) => {
      const row = document.createElement('div'); row.className = 'bday';
      const check = document.createElement('input'); check.type = 'checkbox'; check.checked = on.has(id); check.ariaLabel = SPORTS.find(s => s[0] === id)[1];
      check.onchange = () => { check.checked ? on.add(id) : on.delete(id); save(); };
      const name = document.createElement('span'); name.textContent = (i + 1) + '. ' + SPORTS.find(s => s[0] === id)[1];
      const grip = document.createElement('span'); grip.textContent = '⋮⋮'; grip.title = 'Drag to change the order'; grip.ariaLabel = 'Drag to reorder ' + SPORTS.find(s => s[0] === id)[1];
      grip.style.cssText = 'cursor:grab;touch-action:none;user-select:none;padding:6px 10px;font-weight:700;opacity:.7';
      row.dataset.id = id;
      // the move and the drop are followed on the window, so the drag goes on wherever the pointer is, with or without pointer capture
      // the grabbed row lifts (shadow, a little larger) and follows the pointer; the rows it passes slide out of the way
      let grabDy = 0, shift = 0;
      const follow = e => { const top = row.getBoundingClientRect().top - shift; shift = e.clientY - grabDy - top; row.style.transform = 'translateY(' + shift + 'px) scale(1.03)'; };
      const move = e => {
        for (const other of list.children) {
          if (other === row) continue;
          const r = other.getBoundingClientRect();
          if (e.clientY > r.top && e.clientY < r.bottom) {
            const before = new Map([...list.children].filter(c => c !== row).map(c => [c, c.getBoundingClientRect().top]));
            list.insertBefore(row, e.clientY < r.top + r.height / 2 ? other : other.nextSibling);
            before.forEach((top, c) => {
              const dy = top - c.getBoundingClientRect().top;
              if (!dy) return;
              c.style.transition = 'none'; c.style.transform = 'translateY(' + dy + 'px)';
              c.getBoundingClientRect();
              c.style.transition = 'transform .15s ease'; c.style.transform = '';
            });
            break;
          }
        }
        follow(e);
      };
      const drop = () => {
        window.removeEventListener('pointermove', move); window.removeEventListener('pointerup', drop); window.removeEventListener('pointercancel', drop);
        row.style.cssText = '';
        order = [...list.children].map(r => r.dataset.id); save();
      };
      grip.onpointerdown = e => {
        e.preventDefault();
        try { grip.setPointerCapture(e.pointerId); } catch (_) {}
        grabDy = e.clientY - row.getBoundingClientRect().top; shift = 0;
        row.style.cssText = 'position:relative;z-index:5;transition:box-shadow .15s;box-shadow:0 10px 24px rgba(14,26,32,.28);background:#fff;border-radius:12px;transform:scale(1.03)';
        window.addEventListener('pointermove', move); window.addEventListener('pointerup', drop); window.addEventListener('pointercancel', drop);
      };
      row.append(check, name, grip); return row;
    }));
  }
  const freedom = document.querySelector('#freedom');
  freedom.checked = freedomMode();
  freedom.onchange = () => { try { localStorage.setItem('freedom', freedom.checked ? '1' : '0'); } catch (_) {} applyFreedom(); render(); sportsPlan(); };
  applyFreedom();
  box.value = chosen.join(',');
  const home = field('sportsHome');
  home.replaceChildren(new Option('Stay on the sports face', ''), new Option('The face it switched from', 'previous'), ...[...document.querySelectorAll('#faces [data-face]')].map(b => new Option(b.querySelector('b').textContent, b.dataset.face)));
  home.value = settings.sportsHome || '';
  document.querySelector('#sportsPrep').replaceChildren(...[...document.querySelectorAll('#faces [data-face]')].map(b => new Option(b.querySelector('b').textContent, b.dataset.face)));
  sportsPlan();  // marks the prepared face in the list
  render();
}

function dirty() {
  if (busy) return;
  const pending = field('swapBlueGreen').checked !== savedSwap;
  document.querySelector('#save-status').textContent = 'Restart needed to apply the colour swap';
  save.hidden = !pending; saveBar.hidden = !pending;
  if (payload(false).toString() !== initial) { clearTimeout(saveTimer); saveTimer = setTimeout(autosave, 700); }
}
async function autosave() {
  if (busy || controls.disabled) return;
  if (saving) { saveTimer = setTimeout(autosave, 300); return; }
  if (!form.checkValidity()) return;  // wait until the field is valid; no popups while typing
  const body = payload(false), sent = body.toString();
  if (sent === initial) return;
  saving = true;
  const previous = new URLSearchParams(initial);
  if (['ldrAverageSeconds', 'ldrPin', 'autoBrightness'].some(key => body.get(key) !== previous.get(key))) {
    ++sensorRevision; sensorState = {}; sensor();
  }
  try {
    const response = await fetch('/api/settings', { method: 'POST', body });
    const result = await response.json();
    if (!response.ok) throw new Error(result.message || 'The clock could not save your settings.');
    initial = sent; networkAddress(result.network); message('Saved'); noticeTimer = setTimeout(() => { notice.hidden = true; }, 2000);
    if (payload(false).toString() !== initial) saveTimer = setTimeout(autosave, 300);
  } catch (error) { message(error.message, true); }
  saving = false;
}
function networkAddress(network) {
  if (!network) return;
  const url = network.hostname ? 'http://' + network.hostname + '/' : '';
  for (const id of ['#network-host', '#welcome-name']) {
    const link = document.querySelector(id);
    if (link) { link.textContent = url || '—'; link.href = url || '#'; }
  }
  // Keep this page reachable when its old .local address stops being advertised.
  if (network.ip && network.hostname && location.hostname.endsWith('.local') && location.hostname !== network.hostname)
    location.replace('http://' + network.ip + location.pathname + location.search + location.hash);
}
function section(selector, show) { document.querySelectorAll(selector).forEach(node => { node.hidden = !show; node.querySelectorAll('input,select').forEach(input => input.disabled = !show); }); }
function choices(id, name, entries, values) {
  const selected = new Set((values || '').split(','));
  const target = document.querySelector(id);
  const grouped = entries.some(entry => entry.group);
  target.replaceChildren();
  let group = null;
  // Continents in a fixed order, then any other group with a selection, then A-Z (stable sort keeps league order)
  const pinned = ['Europe', 'South America', 'Asia', 'North America', 'National teams'];
  const rank = group => pinned.includes(group) ? pinned.indexOf(group) - pinned.length : entries.some(entry => entry.group === group && selected.has(entry.value)) ? 0 : 1;
  (grouped ? [...entries].sort((a, b) => a.group === b.group ? 0 : rank(a.group) - rank(b.group) || a.group.localeCompare(b.group)) : [...entries].sort((a, b) => selected.has(b.value) - selected.has(a.value))).forEach(entry => {
    if (grouped && entry.group !== group) {
      group = entry.group; const heading = document.createElement('div'); heading.className = 'choice-group'; heading.dataset.group = group; heading.textContent = group;
      heading.setAttribute('role', 'button'); heading.tabIndex = 0;
      const toggle = () => foldGroup(target, heading.dataset.group, heading.getAttribute('aria-expanded') === 'true');
      heading.addEventListener('click', toggle);
      heading.addEventListener('keydown', event => { if (event.key === 'Enter' || event.key === ' ') { event.preventDefault(); toggle(); } });
      target.append(heading);
    }
    const label = document.createElement('label'); label.className = 'choice';
    const input = document.createElement('input'); input.type = 'checkbox'; input.name = name; input.value = entry.value; input.checked = selected.has(entry.value);
    const text = document.createElement('span'); text.textContent = entry.label;
    label.dataset.search = (entry.label + ' ' + (entry.group || '')).toLowerCase();
    if (grouped) label.dataset.group = entry.group;
    label.append(input, text); target.append(label);
  });
  // Countries and regions start folded, unless something in them is selected
  if (grouped) target.querySelectorAll('.choice-group').forEach(heading => {
    const group = heading.dataset.group;
    foldGroup(target, group, ![...target.querySelectorAll('label.choice')].some(label => label.dataset.group === group && label.querySelector('input').checked));
  });
}
function foldGroup(target, group, fold) {
  target.querySelectorAll('.choice-group').forEach(heading => { if (heading.dataset.group === group) heading.setAttribute('aria-expanded', String(!fold)); });
  target.querySelectorAll('label.choice').forEach(label => { if (label.dataset.group === group) label.classList.toggle('folded', fold); });
}
const TEAM_LIMIT = 8;
let teamCatalog = [], favourites = [];
const parseTeams = text => (text || '').split(',').filter(Boolean).map(item => { const [id, abbr, kind] = [item.slice(0, item.indexOf(':')), item.slice(item.indexOf(':') + 1, item.lastIndexOf(':')), item.slice(item.lastIndexOf(':') + 1)]; return { id, abbr, kind }; });
function teamName(team) { const known = teamCatalog.find(entry => String(entry[0]) === team.id); return known ? known[2] : team.abbr; }
let suggestions = [], active = 0;
function renderTeams() {
  const input = document.querySelector('#team-search'), tags = document.querySelector('#team-tags'), box = document.querySelector('#team-suggest');
  const query = input.value.trim().toLowerCase(), chosen = new Set(favourites.map(team => team.id));
  tags.replaceChildren(...favourites.map(team => {
    const tag = document.createElement('span'); tag.className = 'tag'; tag.append(teamName(team) + (team.kind === 'n' ? ' 🏳' : ''));
    const remove = document.createElement('button'); remove.type = 'button'; remove.className = 'tag-x'; remove.textContent = '×'; remove.setAttribute('aria-label', 'Remove ' + teamName(team));
    remove.addEventListener('click', () => { removeTeam(team.id); input.focus(); });
    tag.append(remove); return tag;
  }));
  suggestions = query ? teamCatalog.filter(entry => !chosen.has(String(entry[0])) && (entry[2].toLowerCase().includes(query) || entry[1].toLowerCase() === query)).sort((a, b) => b[2].toLowerCase().startsWith(query) - a[2].toLowerCase().startsWith(query)).slice(0, 8) : [];
  active = Math.min(active, Math.max(suggestions.length - 1, 0));
  box.replaceChildren(...suggestions.map((entry, i) => {
    const item = document.createElement('div'); item.className = 'suggest-item' + (i === active ? ' active' : ''); item.setAttribute('role', 'option');
    item.textContent = entry[2] + (entry[3] === 'n' ? ' (national team)' : '');
    item.addEventListener('mousedown', event => { event.preventDefault(); addTeam(entry); });
    return item;
  }));
  if (query && !suggestions.length) { const none = document.createElement('div'); none.className = 'suggest-none'; none.textContent = 'No team found'; box.append(none); }
  box.hidden = !query; input.setAttribute('aria-expanded', String(!!query));
  document.querySelector('#team-count').textContent = favourites.length + ' of ' + TEAM_LIMIT + ' selected';
}
function saveTeams() { field('fbTeams').value = favourites.map(team => team.id + ':' + team.abbr + ':' + team.kind).join(','); renderTeams(); dirty(); }
function addTeam(entry) {
  if (favourites.length >= TEAM_LIMIT) { message('Choose up to ' + TEAM_LIMIT + ' teams. Remove one to add another.', true); return; }
  favourites.push({ id: String(entry[0]), abbr: entry[1], kind: entry[3] });
  document.querySelector('#team-search').value = ''; active = 0; saveTeams();
}
function removeTeam(id) { favourites = favourites.filter(team => team.id !== id); saveTeams(); }
function countLeagues() { const count = form.querySelectorAll('[name=fbLeagues]:checked').length; document.querySelector('#league-count').textContent = count + ' of 10 selected'; }
// Birthdays: one hidden "MMDD:NAME:YYYY,..." field, edited as rows; "_" stands for a space in a name
const bdayList = document.querySelector('#bday-list'), bdayAdd = document.querySelector('#bday-add');
const MONTHS = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'];
const daysIn = month => [31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31][month - 1];
const bdayName = value => value.normalize('NFD').replace(/[\u0300-\u036f]/g, '').toUpperCase().replace(/[^A-Z0-9 ]/g, '').slice(0, 12);  // what the panel's small font can draw
function fillDays(select, month, day) { select.replaceChildren(...Array.from({ length: daysIn(month) }, (_, i) => new Option(i + 1, i + 1))); select.value = Math.min(day, daysIn(month)); }
function bdayRow(b) {
  const part = (tag, cls, label) => { const el = document.createElement(tag); el.className = cls; el.setAttribute('aria-label', label); return el; };
  const row = part('div', 'bday', 'Birthday');
  const name = part('input', 'n', 'Name'), day = part('select', 'd', 'Day'), month = part('select', 'm', 'Month'), year = part('input', 'y', 'Birth year (optional)'), drop = part('button', 'x', 'Remove');
  name.type = 'text'; name.maxLength = 12; name.placeholder = 'Name'; name.autocomplete = 'off'; name.value = b.name;
  MONTHS.forEach((label, i) => month.add(new Option(label, i + 1))); month.value = b.month; fillDays(day, b.month, b.day);
  year.type = 'text'; year.inputMode = 'numeric'; year.maxLength = 4; year.placeholder = 'Year'; year.value = b.year;
  drop.type = 'button'; drop.textContent = '\u00d7';
  row.append(name, day, month, year, drop);
  return row;
}
function bdayCount() { bdayAdd.hidden = bdayList.children.length >= 10; const named = field('birthdays').value ? field('birthdays').value.split(',').length : 0; document.querySelector('#bday-count').textContent = named ? named + (named === 1 ? ' birthday' : ' birthdays') : ''; }
function bdaySync() {
  field('birthdays').value = [...bdayList.children].map(row => {
    const name = bdayName(row.querySelector('.n').value).trim();
    return name ? String(row.querySelector('.m').value).padStart(2, '0') + String(row.querySelector('.d').value).padStart(2, '0') + ':' + name.replace(/ /g, '_') + ':' + row.querySelector('.y').value.replace(/\D/g, '') : '';
  }).filter(Boolean).join(',');
  bdayCount();
}
function loadBirthdays(text) {
  bdayList.replaceChildren(...text.split(',').filter(Boolean).map(entry => { const [date = '', name = '', year = ''] = entry.split(':'); return bdayRow({ month: Number(date.slice(0, 2)) || 1, day: Number(date.slice(2)) || 1, name: name.replace(/_/g, ' '), year }); }));
  bdayCount();
}
bdayList.addEventListener('input', event => {
  const el = event.target;
  if (el.classList.contains('n')) { const clean = bdayName(el.value); if (clean !== el.value) el.value = clean; }
  bdaySync();
});
bdayList.addEventListener('change', event => {
  const row = event.target.closest('.bday');
  if (event.target.classList.contains('m')) fillDays(row.querySelector('.d'), Number(event.target.value), Number(row.querySelector('.d').value));
  bdaySync();
});
bdayList.addEventListener('click', event => { if (event.target.classList.contains('x')) { event.target.closest('.bday').remove(); bdaySync(); field('birthdays').dispatchEvent(new Event('input', { bubbles: true })); } });
bdayAdd.addEventListener('click', () => { const now = new Date(); bdayList.append(bdayRow({ month: now.getMonth() + 1, day: now.getDate(), name: '', year: '' })); bdayCount(); bdayList.lastChild.querySelector('.n').focus(); });
// The sections are shown, hidden and filled after the settings arrive, so the browser's own jump to #network lands before the layout is final: jump once more when it is.
let jumped = false;
function jumpToHash() {
  if (jumped || !location.hash) return;
  jumped = true;
  const target = document.getElementById(decodeURIComponent(location.hash.slice(1)));
  if (target && !target.hidden) requestAnimationFrame(() => target.scrollIntoView());
}
async function load() {
  try {
    const response = await fetch('/api/settings', { cache: 'no-store' });
    if (!response.ok) throw new Error('The clock could not load its settings. Reload this page to try again.');
    const data = await response.json();
    panelRows = data.panelRows || 64;
    if (panelRows < 64) for (const o of [...field('rotation').options]) if (o.value === '1' || o.value === '3') o.remove();  // a 64x32 picture does not fit turned 90 degrees
    if (!window.wledStarted) { window.wledStarted = true; initWled(); }
    document.querySelector('#nvs-banner').hidden = !(data.nvsFree < 40);
    showPin(data.pinSet);
    const racing = data.mode === 'F1' || data.mode === 'MotoGP', sporty = racing || data.mode === 'Football';
    const pacman = data.mode === 'Pac-Man'; plumber = data.mode === 'Mario' || data.mode === 'Luigi'; const arcade = pacman || plumber || data.mode === 'Invaders' || data.mode === 'Pong' || data.mode === 'Tetris';   // faces you can play from this page
    const homeFace = data.mode === 'Home'; document.querySelector('#homeassistant').hidden = !homeFace; document.querySelector('#nav-ha').hidden = !homeFace;
    if (homeFace) { initHomeAssistant(); document.querySelector('.sidebar nav a.active')?.classList.remove('active'); document.querySelector('#nav-ha').classList.add('active'); }
    section('[data-radar]', data.mode === 'Flight Radar'); section('[data-sports]', sporty || data.mode === 'Flight Radar' || data.mode === 'NBA' || data.mode === 'MLB' || data.mode === 'NFL' || data.mode === 'Words' || data.mode === 'Mario' || data.mode === 'Luigi' || data.mode === 'Binary' || data.mode === 'Beat Time' || arcade); section('[data-sportfields]', sporty || data.mode === 'NBA' || data.mode === 'MLB' || data.mode === 'NFL'); section('[data-clockanim]', sporty); section('[data-word]', data.mode === 'Words'); section('[data-mario]', data.mode === 'Mario' || data.mode === 'Luigi'); section('[data-pacman]', arcade); section('[data-binary]', data.mode === 'Binary'); section('[data-beat]', data.mode === 'Beat Time');
    section('[data-football]', data.mode === 'Football'); section('[data-f1]', racing); section('[data-nba]', data.mode === 'NBA'); section('[data-mlb]', data.mode === 'MLB'); section('[data-nfl]', data.mode === 'NFL');
    if (data.mode === 'NBA') choices('#nba-teams', 'nbaTeams', NBA_TEAMS, data.settings.nbaTeams);
    if (data.mode === 'MLB') { choices('#mlb-teams', 'mlbTeams', MLB_TEAMS, data.settings.mlbTeams); for (const name of ['mlbHours', 'mlbMinutes']) field(name).replaceChildren(...['Pastel green', 'Pastel pink', 'Pastel blue', 'Lemon', 'Peach', 'Pastel purple', 'Red', 'Orange', 'Cyan', 'White'].map((label, i) => new Option(label, i + 1))); }
    if (data.mode === 'NFL') { choices('#nfl-teams', 'nflTeams', NFL_TEAMS, data.settings.nflTeams); for (const name of ['nflHours', 'nflMinutes']) field(name).replaceChildren(...['Pastel green', 'Pastel pink', 'Pastel blue', 'Lemon', 'Peach', 'Pastel purple', 'Red', 'Orange', 'Cyan', 'White'].map((label, i) => new Option(label, i + 1))); }
    if (sporty || data.mode === 'Flight Radar' || data.mode === 'NBA' || data.mode === 'MLB' || data.mode === 'NFL' || data.mode === 'Words' || data.mode === 'Mario' || data.mode === 'Luigi' || data.mode === 'Binary' || data.mode === 'Beat Time' || arcade) { document.querySelector('.sidebar nav a.active')?.classList.remove('active'); document.querySelector('.sidebar nav a[href="#mode"]').classList.add('active'); }
    if (data.mode === 'Binary') for (const name of ['binHours', 'binMinutes', 'binSeconds', 'binDay', 'binMonth']) field(name).replaceChildren(...['Default', 'Pastel green', 'Pastel pink', 'Pastel blue', 'Lemon', 'Peach', 'Pastel purple', 'Red', 'Orange', 'Cyan', 'White'].map((label, value) => new Option(label, value)));
    invaders = data.mode === 'Invaders'; pongSlide = data.mode === 'Pong'; tetris = data.mode === 'Tetris'; for (const b of document.querySelectorAll('#ctrl-computer, #pad [data-dir="-1"]')) b.textContent = plumber ? 'Computer' : 'Show Time';   // the plumbers hand the game back to the computer player
    document.querySelector('#play').hidden = !arcade || (pacman && data.panelRows < 64);   // Pac-Man has no game on a 32-row panel
    if (arcade && !pacman) {   // no colours and no Bluetooth controller (yet) on these faces, and their own instructions
      for (const node of document.querySelectorAll('[data-pacman] > :not(#play):not(#pong-opts):not(#pong-speed):not(#pong-level):not(#tet-style):not(#tet-level):not(#pong-date):not(#pong-day):not(#arc-colors):not(#arc-play-h):not(#arc-clock-h), #pad-status, #pad-power')) node.hidden = true;
      document.querySelector('#pad-power').closest('.row').hidden = true;
      document.querySelector('#pong-opts').hidden = data.mode !== 'Pong'; document.querySelector('#pong-speed').hidden = data.mode !== 'Pong'; document.querySelector('#pong-level').hidden = data.mode !== 'Pong'; document.querySelector('#tet-style').hidden = !tetris; document.querySelector('#tet-random').hidden = !tetris; document.querySelector('#tet-level').hidden = !tetris;
      document.querySelector('#play > .hint').textContent = plumber
        ? 'Open the full-screen controller: touch and drag anywhere to walk (drag all the way to run). Tap to jump, or flick up while you hold, or tap with a second finger. The arrow keys or A D walk, down stops, up or the space bar jumps. Jump on a Goomba, collect coins and mushrooms, and jump the pipe and the ledge. The clock keeps the time, and plays again after a minute without a move, or when your game ends.'
        : tetris
        ? 'Open the full-screen controller: swipe left or right to move the piece, tap to turn it, swipe down to speed it up and flick down to drop it at once. The arrow keys or W A S D move, up turns, the space bar drops, and a game controller works too. A game that was playing continues from where it is. The computer plays again after 20 seconds without a move, or when your game ends.'
        : data.mode === 'Pong'
        ? 'Open the full-screen controller (a joystick appears wherever you touch), use the arrow keys or W S, or use a game controller. Turn the dial like the original game, by swiping up and down anywhere on the screen: your paddle (the left, orange one) follows it and stops when you stop. With the keys, up and down move it and left or right stops it. A match goes to 7 points and the score on top is yours; then, and after 20 seconds without a move, the computer players take over again.'
        : 'Open the full-screen controller: swipe left and right anywhere to move the cannon, and every touch fires, so a second finger can fire while the first one steers. The arrow keys or A D move, the space bar fires, and so does a game controller. The clock plays again after 20 seconds without a move.';
    }
    for (const a of document.querySelectorAll('.sidebar nav a[href="/wled"], .sidebar nav a[href="/canvas"], .sidebar nav a[href="/gifs"]')) a.hidden = !!data.btPad;   // off while the Bluetooth controller is on
    if (pacman) field('clockShade').closest('.field').hidden = true;   // this face has no background clock to dim
    if (arcade && !pacman && !plumber) {   // Invaders and Pong: the clock and the score
      document.querySelector('#arc-colors').hidden = tetris; document.querySelector('#pong-date').hidden = data.mode !== 'Pong'; document.querySelector('#pong-day').hidden = data.mode !== 'Pong';
      { const score = field('arcScore').closest('.field'), p = data.mode === 'Pong'; score.hidden = p; score.style.display = p ? 'none' : ''; score.querySelector('select').disabled = p; field('arcHours').closest('.field').querySelector('label').textContent = p ? 'Hours colour (left player)' : 'Clock hours colour'; field('arcMinutes').closest('.field').querySelector('label').textContent = p ? 'Minutes colour (right player)' : 'Clock minutes colour'; } document.querySelector('#arc-play-h').hidden = false; document.querySelector('#arc-clock-h').hidden = tetris;
      for (const name of ['arcHours', 'arcMinutes', 'arcScore']) field(name).replaceChildren(...['Default', 'Pastel green', 'Pastel pink', 'Pastel blue', 'Lemon', 'Peach', 'Pastel purple', 'Red', 'Orange', 'Cyan', 'White'].map((label, value) => new Option(label, value)));
    }
    if (pacman) {
      const colours = ['Default', 'Pastel green', 'Pastel pink', 'Pastel blue', 'Lemon', 'Peach', 'Pastel purple', 'Red', 'Orange', 'Cyan', 'White'];
      for (const name of ['ghost1Color', 'ghost2Color', 'ghost3Color', 'ghost4Color', 'dotColor', 'pacmanClockColor', 'clockMinutesColor']) field(name).replaceChildren(...colours.map((label, value) => new Option(label, value)));
    }
    if (data.mode === 'MotoGP') document.querySelector('[data-f1] .field > label').textContent = 'Favourite riders';
    if (racing) form.querySelector('[name=timeStyle] option[value="0"]').remove();
    for (const [name, outId] of [['pongLevel', '#pong-level-out'], ['tetrisLevel', '#tet-level-out']]) { const lv = field(name), out = document.querySelector(outId); if (lv && !lv.dataset.wired) { lv.dataset.wired = '1'; lv.addEventListener('input', () => { out.textContent = +lv.value + 1; }); } }
    if (data.settings.rotationSensor && !document.querySelector('#rot-cal')) {
      field('rotation').add(new Option('Automatic', 4));
      const cal = Object.assign(document.createElement('button'), { type: 'button', id: 'rot-cal', className: 'secondary', textContent: 'Calibrate' });
      cal.style.marginTop = '10px';
      const hint = Object.assign(document.createElement('p'), { className: 'hint', textContent: 'For Automatic: if the picture is turned the wrong way, hold the clock the right way up and press Calibrate. The clock remembers that position as upright.' });
      const show = () => { cal.hidden = hint.hidden = field('rotation').value !== '4'; };
      field('rotation').addEventListener('change', show); setTimeout(show);
      cal.addEventListener('click', async () => { const r = await fetch('/api/rotate-calibrate', { method: 'POST' }).catch(() => null); message(r && r.ok ? 'Calibrated: this position is now upright.' : (r && await r.text()) || 'Could not calibrate.', !(r && r.ok)); });
      field('rotation').after(cal, hint);
    }
    if (data.settings.ldrPin < 32) field('ldrPin').replaceChildren(...[['A1 (GPIO 3)', 3], ['A2 (GPIO 9)', 9], ['A3 (GPIO 10)', 10]].map(([label, pin]) => new Option(label, pin)));  // ESP32-S3
    Object.entries(data.settings).forEach(([name, value]) => { const input = field(name); if (!input) return; if (input.tagName === 'SELECT' && ![...input.options].some(o => o.value === String(value))) input.add(new Option(value, value)); if (input.type === 'checkbox') input.checked = Boolean(value); else input.value = name === 'use24h' ? (value ? '1' : '0') : name === 'timeStyle' && racing && Number(value) === 0 ? 2 : value; });
    for (const [name, outId] of [['pongLevel', '#pong-level-out'], ['tetrisLevel', '#tet-level-out']]) { const lv = field(name); if (lv) document.querySelector(outId).textContent = +lv.value + 1; }
    loadBirthdays(field('birthdays').value);
    if (data.settings.sportsOrder !== undefined) { document.querySelector('#sports').hidden = false; document.querySelector('#nav-sports').hidden = false; sportsInit(data.settings); }
    document.querySelector('#sun-hint').textContent = data.sunTimes || '';
    document.querySelector('#mode-name').textContent = data.mode; currentFace = data.modeId; markFace();
    document.querySelector('#sport-heading').textContent = data.mode + ' preferences';
    networkAddress(data.network);
    document.querySelector('#network-name').textContent = data.network.ssid || 'Not connected';
    document.querySelector('#network-ip').textContent = data.network.ip || '—';
    document.querySelector('#sidebar-ip').textContent = data.network.ip || 'Offline';
    if (data.welcomeHidden && !data.welcomeMode) hideWelcome();
    document.body.classList.toggle('welcome-only', !!data.welcomeMode);
    window.calWelcome?.();
    { const start = document.querySelector('#welcome-start'); if (start) start.hidden = !data.welcomeMode; const dismiss = document.querySelector('#welcome-dismiss'); if (dismiss) dismiss.parentElement.hidden = !!data.welcomeMode; }
    { const link = document.querySelector('#welcome-ip'); const url = data.network.ip ? 'http://' + data.network.ip + '/' : ''; if (link) { link.textContent = url || '—'; link.href = url || '#'; } }
    const gap = data.settings.ldrGap;
    field('ldrGapMode').value = gap >= 0 ? 'fixed' : 'auto';
    if (gap >= 0) field('ldrGapCounts').value = gap;
    sensorState = data;
    document.querySelector('#time-status').textContent = data.timeSynced ? 'Time is synced automatically' : 'Waiting for the first time sync';
    if (sporty || data.mode === 'Words') {
      const catalogResponse = await fetch('/api/catalog');
      if (!catalogResponse.ok) throw new Error('The selection list could not load. Reload this page before saving.');
      const catalog = await catalogResponse.json();
      if (data.mode === 'Football') {
        choices('#leagues', 'fbLeagues', catalog.map(([value, , label, group]) => ({ value, label, group })), data.settings.fbLeagues);
        const teamResponse = await fetch('/api/teams');
        if (!teamResponse.ok) throw new Error('The team list could not load. Reload this page before saving.');
        teamCatalog = await teamResponse.json(); favourites = parseTeams(data.settings.fbTeams); renderTeams();
      }
      else if (data.mode === 'Words') {
        const select = field('wordLanguage');
        select.replaceChildren(...catalog.map(entry => new Option(entry.label, entry.value)));
        select.value = data.settings.wordLanguage;
      } else choices('#drivers', 'f1Drivers', catalog, data.settings.f1Drivers);
    }
    controls.disabled = false; save.disabled = false; savedSwap = field('swapBlueGreen').checked; ownNight = data.mode === 'Mario' || data.mode === 'Luigi'; brightness(); sensor(); timezoneMode(); locationMode(data); countLeagues(); initial = payload(false).toString(); dirty();
    if (sessionStorage.getItem('ultimatrix-saved')) { sessionStorage.removeItem('ultimatrix-saved'); message('Settings saved. Your clock is ready.'); }
    jumpToHash();
  } catch (error) { message(error.message, true); document.querySelector('#save-status').textContent = 'Settings could not load'; saveBar.hidden = false; }
}
form.addEventListener('input', event => { brightness(event); sensor(event); timezoneMode(); locationMode(); if (!/^(text|search|url)$/.test(event.target.type)) dirty(); });  // typed text saves on change (blur)
for (const [id, name] of [['#set-dark', 'ldrDark'], ['#set-light', 'ldrLight']]) {
  document.querySelector(id).addEventListener('click', () => { const average = activeLightReading()?.average; if (average == null) return; field(name).value = Math.round(average); sensor({ target: field(name) }); dirty(); });
}
let networkPollAt = 0;
setInterval(async () => {
  if (document.hidden || controls.disabled || busy || saving) return;
  if (!field('autoBrightness').checked && Date.now() - networkPollAt < 10000) return;
  networkPollAt = Date.now();
  const revision = sensorRevision;
  try { const data = await (await fetch('/api/settings', { cache: 'no-store' })).json(); networkAddress(data.network); if (revision === sensorRevision) { sensorState = data; sensor(); } } catch (error) { /* next poll retries */ }
}, 2000);
form.addEventListener('change', event => {
  if (event.target.name === 'fbLeagues') {
    if (form.querySelectorAll('[name=fbLeagues]:checked').length > 10) { event.target.checked = false; message('Choose up to 10 competitions. Unselect one to add another.', true); }
    countLeagues();
  }
  dirty();
});
document.querySelector('#league-search').addEventListener('input', event => {
  const query = event.target.value.toLowerCase(); let heading = null, shown = 0;
  document.querySelector('#leagues').classList.toggle('searching', query !== '');  // folded groups open up while searching
  const finish = () => { if (heading) heading.hidden = !shown; };
  document.querySelectorAll('#leagues > *').forEach(node => {
    if (node.classList.contains('choice-group')) { finish(); heading = node; shown = 0; return; }
    node.hidden = !node.dataset.search.includes(query); if (!node.hidden) shown++;
  });
  finish();
});
const teamInput = document.querySelector('#team-search');
teamInput.addEventListener('input', () => { active = 0; renderTeams(); });
teamInput.addEventListener('blur', () => { teamInput.value = ''; renderTeams(); });
teamInput.addEventListener('keydown', event => {
  if (event.key === 'ArrowDown' || event.key === 'ArrowUp') { event.preventDefault(); if (suggestions.length) { active = (active + (event.key === 'ArrowDown' ? 1 : suggestions.length - 1)) % suggestions.length; renderTeams(); } }
  else if (event.key === 'Enter' || event.key === ',') { event.preventDefault(); if (suggestions[active]) addTeam(suggestions[active]); }
  else if (event.key === 'Escape') { teamInput.value = ''; renderTeams(); }
  else if (event.key === 'Backspace' && !teamInput.value && favourites.length) removeTeam(favourites[favourites.length - 1].id);
});
document.querySelector('#team-box').addEventListener('click', () => teamInput.focus());
document.querySelector('#device-timezone').addEventListener('click', () => {
  const zone = Intl.DateTimeFormat().resolvedOptions().timeZone;
  if (!zone) { message('Device timezone unavailable. Choose a timezone manually.', true); return; }
  field('timezone').value = zone;
  dirty();
  message('Device timezone selected: ' + zone + '.');
});
let zonesLoaded = false;
field('timezone').addEventListener('focus', async () => {
  if (zonesLoaded) return;
  try {
    const response = await fetch('/api/timezones'); if (!response.ok) return;
    const zones = await response.json();
    const list = document.querySelector('#timezones'); list.replaceChildren();
    zones.forEach(zone => { const option = document.createElement('option'); option.value = zone; list.append(option); }); zonesLoaded = true;
  } catch (_) { /* The existing suggestions and server validation remain available. */ }
});
form.addEventListener('submit', async event => {
  event.preventDefault(); if (busy || !form.reportValidity()) return;
  clearTimeout(saveTimer); while (saving) await new Promise(resolve => setTimeout(resolve, 100));
  const body = payload(true); busy = true; save.disabled = true; save.textContent = 'Saving…';
  try {
    const response = await fetch('/api/settings', { method: 'POST', body });
    const result = await response.json();
    if (!response.ok) throw new Error(result.message || 'The clock could not save your settings.');
    if (!result.restart) { busy = false; save.disabled = false; save.textContent = 'Save & restart'; savedSwap = field('swapBlueGreen').checked; initial = payload(false).toString(); dirty(); message(result.message); return; }
    controls.disabled = true; save.textContent = 'Restarting…'; document.querySelector('#save-status').textContent = 'Settings saved'; saveBar.hidden = false; message('Saved. Your clock is restarting. This page will reconnect automatically.');
    sessionStorage.setItem('ultimatrix-saved', '1');
    setTimeout(reconnect, 2500);
  } catch (error) { busy = false; save.disabled = false; save.textContent = 'Save & restart'; message(error.message, true); dirty(); }
});
async function reconnect() {
  const deadline = Date.now() + 45000;
  while (Date.now() < deadline) {
    try { const response = await fetch('/api/settings', { cache: 'no-store', signal: typeof AbortSignal.timeout === 'function' ? AbortSignal.timeout(2500) : undefined }); if (response.ok) { location.reload(); return; } } catch (_) {}
    await new Promise(resolve => setTimeout(resolve, 1500));
  }
  message('Your settings were saved. The clock is taking longer to reconnect. Reload this page once it is back online.');
}
const dialog = document.querySelector('#wifi-dialog');
document.querySelector('#change-wifi').addEventListener('click', () => { if (!busy) dialog.showModal(); });
document.querySelector('#wifi-cancel').addEventListener('click', () => dialog.close());
document.querySelector('#wifi-confirm').addEventListener('click', async () => {
  const button = document.querySelector('#wifi-confirm'); button.disabled = true;
  try { const response = await fetch('/api/wifi/setup', { method: 'POST' }); const result = await response.json(); if (!response.ok) throw new Error(result.message); dialog.close(); busy = true; controls.disabled = true; save.disabled = true; message('Your clock is restarting into Wi-Fi setup. Join the Ultimatrix network and open 192.168.4.1, or scan the QR code on the clock.'); }
  catch (error) { dialog.close(); message(error.message || 'Could not open Wi-Fi setup. Try again.', true); button.disabled = false; }
});
document.querySelectorAll('.sidebar nav a').forEach(link => link.addEventListener('click', () => { if (link.hash === '#birthdays') document.querySelector('#birthdays details').open = true; document.querySelector('.sidebar nav a.active')?.classList.remove('active'); link.classList.add('active'); }));
load();

let updatePolling = false, currentFace = '';
const betaServer = 'https://raw.githubusercontent.com/vandalon/ultimatrix/beta';
const betaServerOld = betaServer + '-updates';  // the earlier branch name, still saved on some clocks
async function refreshFirmware() {
  try {
    const response = await fetch('/api/firmware', {cache:'no-store'}); if (!response.ok) return;
    const state = await response.json();
    document.querySelector('#firmware-version').textContent = state.version;
    { const field = document.querySelector('#update-server'); if (document.activeElement !== field) field.value = state.server || ''; document.querySelector('#update-beta').checked = [betaServer, betaServerOld].includes(state.server || ''); }
    document.querySelector('#firmware-memory').textContent = Math.round(state.freeHeap / 1024) + ' KiB';
    document.querySelector('#firmware-status').textContent = state.message;
    document.querySelector('#firmware-latest').textContent = state.checking ? 'Checking…' : state.available ? state.latest + ' available' : state.checkedAt ? 'Up to date' : '—';
    document.querySelector('#firmware-checked').textContent = state.checkedAt ? new Date(state.checkedAt * 1000).toLocaleString() : 'Not yet';
    document.querySelector('#firmware-summary').textContent = state.checking ? 'Checking for updates…' : state.checkError ? 'Last check failed: ' + state.checkError : state.available ? 'Version ' + state.latest + ' is available. Install it from the banner at the top, or leave it for later.' : state.checkedAt ? 'You are up to date (' + state.version + ').' : 'Running ' + state.version + '. Not checked yet.';
    const banner = document.querySelector('#update-banner'), install = document.querySelector('#update-banner-install');
    forceMode = !state.busy && state.failed && state.message.includes('been used');   // a signed release the clock has used or passed: the banner offers to install it anyway
    banner.hidden = !(state.available || state.busy || forceMode) || state.ready;
    const bar = document.querySelector('#update-banner-progress'); bar.hidden = !state.busy || !state.total; bar.value = state.total ? state.received / state.total * 100 : 0;
    document.querySelector('#update-banner-text').textContent = state.busy || forceMode ? state.message : 'Version ' + state.latest + ' is ready. You are on ' + state.version + '.';
    install.hidden = state.busy || state.ready; install.textContent = forceMode ? 'Force update' : 'Update now';
    { const notes = document.querySelector('#update-banner-notes'); const tag = (state.latest || '').replace(/-[a-z]+$/, ''); notes.hidden = !tag || state.busy; if (tag) notes.href = 'https://github.com/vandalon/ultimatrix/releases/tag/' + encodeURIComponent(tag); }  // the release notes of the version on offer (the tag is the version without the face name)
    document.querySelector('#nav-update-dot').hidden = !state.available;
    document.querySelector('#firmware-check').disabled = state.busy || state.checking;
    if (state.checking && !updatePolling) setTimeout(refreshFirmware, 1500);
    const progress = document.querySelector('#firmware-progress');
    progress.hidden = !state.busy || !state.total; progress.value = state.total ? state.received / state.total * 100 : 0;
    document.querySelector('#firmware-update').disabled = state.busy || state.ready || !state.available;
    if (state.ready) { busy = true; controls.disabled = true; save.disabled = true; message('Firmware verified. Your clock is restarting.'); setTimeout(reconnect, 2500); updatePolling = false; }
    else if (state.lowMemory && updatePolling) { updatePolling = false; document.querySelector('#firmware-update').disabled = false; offerReboot(state.message).catch(error => message(error.message, true)); }
    else if (state.busy) { updatePolling = true; setTimeout(refreshFirmware, 1200); }
    else { if (updatePolling && state.failed) message(state.message, true); updatePolling = false; }   // the banner goes away when it fails: say why
  } catch (_) { if (updatePolling) setTimeout(refreshFirmware, 1500); }
}
let updateMode = '', forceMode = false;
// The install question already warned about the restart, so low memory restarts straight away.
async function offerReboot(text) {
  document.querySelector('#firmware-status').textContent = text;
  const reboot = await fetch('/api/firmware/reboot' + (updateMode ? '?mode=' + encodeURIComponent(updateMode) : ''), {method:'POST'}); const result = await reboot.json();
  if (!reboot.ok) throw new Error(result.message);
  busy = true; controls.disabled = true; save.disabled = true; message('Restarting to install the update. This page will reconnect automatically.'); setTimeout(reconnect, 2500);
}
const liveQuestion = 'A live match or session is running. Pause its live data for a moment and continue anyway?';
async function startUpdate(question, mode, force) {
  if (busy || updatePolling || (!force && !window.confirm(question))) return;
  updateMode = mode || '';
  try {
    const query = new URLSearchParams(); if (mode) query.set('mode', mode); if (force) query.set('force', '1');
    const response = await fetch('/api/firmware' + (query.size ? '?' + query : ''), {method:'POST'}); const result = await response.json();
    if (response.status === 409 && result.live) { if (window.confirm(liveQuestion)) await startUpdate(question, mode, true); else document.querySelector('#firmware-status').textContent = result.message; return; }
    if (response.status === 409 && result.lowMemory) { await offerReboot(result.message); return; }
    if (!response.ok) throw new Error(result.message);
    updatePolling = true; document.querySelector('#firmware-update').disabled = true;
    document.querySelector('#firmware-status').textContent = result.message; setTimeout(refreshFirmware, 500);
  } catch (error) { message(error.message || 'Could not start the update.', true); }
}
const installQuestion = 'Download and install the signed update? Your clock will restart. Unsaved settings will be discarded.';
document.querySelector('#firmware-update').addEventListener('click', () => startUpdate(installQuestion));
document.querySelector('#update-banner-install').addEventListener('click', () => startUpdate(installQuestion, forceMode ? updateMode : '', forceMode));
async function saveUpdateServer(url) {
  const body = new URLSearchParams({url});
  try { const response = await fetch('/api/firmware/server', {method:'POST', body}); const result = await response.json(); document.querySelector('#firmware-status').textContent = result.message; } catch (_) {}
  setTimeout(refreshFirmware, 500);
}
document.querySelector('#update-server-save').addEventListener('click', () => saveUpdateServer(document.querySelector('#update-server').value.trim()));
document.querySelector('#update-beta').addEventListener('change', event => saveUpdateServer(event.target.checked ? betaServer : ''));
async function runCheck(force) {
  document.querySelector('#firmware-check').disabled = true;
  try {
    const response = await fetch('/api/firmware/check' + (force ? '?force=1' : ''), {method:'POST'}); const result = await response.json();
    document.querySelector('#firmware-status').textContent = result.message;
    if (result.live && !force && window.confirm(liveQuestion)) return runCheck(true);
  } catch (_) {}
  setTimeout(refreshFirmware, 1200);
}
document.querySelector('#firmware-check').addEventListener('click', () => runCheck(false));
function markFace() { document.querySelectorAll('.face').forEach(b => { const on = b.dataset.face === currentFace; b.classList.toggle('current', on); b.setAttribute('aria-pressed', on); }); }
document.querySelector('#faces').addEventListener('click', event => {
  const button = event.target.closest('.face'); if (!button) return;
  const name = button.querySelector('b').textContent;
  if (button.dataset.face === currentFace) { message('This clock is already showing ' + name + '.', true); return; }
  startUpdate('Switch to the ' + name + ' clock face? Your clock will restart. Unsaved settings will be discarded.', button.dataset.face);
});
refreshFirmware();

function hideWelcome() { document.querySelector('#welcome')?.remove(); document.querySelector('.sidebar nav a[href="#welcome"]')?.remove(); }
document.querySelector('#welcome-dismiss')?.addEventListener('click', async () => {
  try { const response = await fetch('/api/welcome/dismiss', { method: 'POST' }); if (response.ok) hideWelcome(); } catch (_) {}
});
document.querySelector('#welcome-start-button')?.addEventListener('click', async event => {
  const button = event.currentTarget, note = document.querySelector('#welcome-start-note');
  button.disabled = true;
  try {
    const response = await fetch('/api/welcome/start', { method: 'POST' });
    note.textContent = response.ok ? 'Restarting… this page reloads in a few seconds.' : 'That did not work. Try again.';
    if (response.ok) setTimeout(() => location.reload(), 8000); else button.disabled = false;
  } catch (_) { note.textContent = 'That did not work. Try again.'; button.disabled = false; }
});

// Home Assistant (Home face): its own card and save button, outside the autosaving form so the token is only sent when typed
const HA_TILES = ['Temperature', 'Humidity', 'People home', 'Power', 'Custom number', 'CO₂ (ppm)', 'Rain', 'EV charge (%)', 'Energy price', 'Outdoor humidity', 'Weather', 'Off'], HA_TILE_AUTO = [true, true, true, false, false, false, false, false, true, true, true, false];
const HA_ICONS = ['Door', 'Window', 'Garage door', 'Washer', 'Dryer', 'Lights', 'Unlocked locks', 'Charger', 'Off', 'Occupied rooms', 'Low batteries', 'Offline devices', 'Water leaks', 'Blinds open', 'Media playing', 'Heating'], HA_ICON_AUTO = [true, true, true, false, false, true, true, true, false, true, true, true, true, true, true, true];
const HA_TILE_KIND = ['temperature', 'humidity', 'person', 'power', 'sensor', 'co2', 'rain', 'battery', 'price', 'humidity', 'weather', 'any'], HA_ICON_KIND = ['door', 'window', 'garage', 'any', 'any', 'light', 'lock', 'any', 'any', 'presence', 'battery_status', 'any', 'leak', 'blinds', 'media', 'climate'];
// What Auto detects for each type, shown as grey tags while the entity field is empty
const HA_TILE_DETECT = {0: 'temperature', 1: 'humidity', 2: 'person', 9: 'weather', 10: 'weather'}, HA_TILE_NOTE = {8: 'The tariff of the Energy dashboard’s grid source'};
const HA_ICON_DETECT = {0: 'door', 1: 'window', 2: 'garage', 5: 'light', 6: 'lock', 7: 'charging', 9: 'presence', 10: 'battery_status', 12: 'leak', 13: 'blinds', 14: 'media', 15: 'climate'}, HA_ICON_NOTE = {11: 'Every device Home Assistant reports as unavailable'};
const HA_CAR = /car|ev_|_ev|tesla|vehicle|charger|wallbox/;
const HA_ENERGY_KIND = ['power', 'power', 'power', 'battery', 'power', 'energy', 'energy', 'energy', 'energy'];
const HA_ENERGY = ['House power now', 'Solar power now', 'Battery power now', 'Battery charge (%)', 'Grid power now', 'House energy today', 'Solar energy today', 'Battery energy today', 'Grid energy today'];
let haStarted = false, haTimer = 0;
let panelRows = 64;  // a 32-row panel has no Now playing page and no album art: their options are hidden
const haEl = (tag, attrs = {}, ...kids) => { const node = Object.assign(document.createElement(tag), attrs); node.append(...kids); return node; };
function haInput(value, placeholder, extra = {}) { return haEl('input', Object.assign({type: 'text', value: value || '', placeholder, autocomplete: 'off', spellcheck: false}, extra)); }
function haSelect(names, value) { const select = haEl('select'); names.forEach((name, index) => select.add(new Option(name, index))); select.value = value; return select; }
function haGroup(title, hint) { return haEl('div', {className: 'ha-group'}, haEl('h3', {textContent: title}), haEl('p', {className: 'hint', textContent: hint})); }
// Rows that can be dragged into another order by their grip, like the sports list; onDrop gets called after every move
function haSortable(list, onDrop) {
  for (const row of list.children) {
    const grip = row.querySelector('.grip');
    let grabDy = 0, shift = 0;
    const follow = e => { const top = row.getBoundingClientRect().top - shift; shift = e.clientY - grabDy - top; row.style.transform = 'translateY(' + shift + 'px) scale(1.03)'; };
    const move = e => {
      for (const other of list.children) {
        if (other === row) continue;
        const r = other.getBoundingClientRect();
        if (e.clientY > r.top && e.clientY < r.bottom) {
          const before = new Map([...list.children].filter(c => c !== row).map(c => [c, c.getBoundingClientRect().top]));
          list.insertBefore(row, e.clientY < r.top + r.height / 2 ? other : other.nextSibling);
          before.forEach((top, c) => {
            const dy = top - c.getBoundingClientRect().top;
            if (!dy) return;
            c.style.transition = 'none'; c.style.transform = 'translateY(' + dy + 'px)';
            c.getBoundingClientRect();
            c.style.transition = 'transform .15s ease'; c.style.transform = '';
          });
          break;
        }
      }
      follow(e);
    };
    const drop = () => {
      window.removeEventListener('pointermove', move); window.removeEventListener('pointerup', drop); window.removeEventListener('pointercancel', drop);
      row.style.cssText = '';
      onDrop();
    };
    grip.onpointerdown = e => {
      e.preventDefault();
      try { grip.setPointerCapture(e.pointerId); } catch (_) {}
      grabDy = e.clientY - row.getBoundingClientRect().top; shift = 0;
      row.style.cssText = 'position:relative;z-index:5;transition:box-shadow .15s;box-shadow:0 10px 24px rgba(14,26,32,.28);background:#fff;border-radius:12px;transform:scale(1.03)';
      window.addEventListener('pointermove', move); window.addEventListener('pointerup', drop); window.addEventListener('pointercancel', drop);
    };
  }
}
function haCheck(label, checked) { const box = haEl('input', {type: 'checkbox', checked}); return [box, haEl('label', {className: 'ha-auto'}, box, label)]; }
// Autocomplete from Home Assistant: the clock asks it for matching entities of the right kind while you type
let haList = null, haSuggestTimer = 0, haSuggestSeq = 0;
// The entities of each kind are fetched once and kept in this browser (localStorage), then filtered here while typing
const haCache = {};
async function haEntities(kind) {
  if (haCache[kind]) return haCache[kind];
  try { const kept = JSON.parse(localStorage.getItem('ha-' + kind)); if (kept && Date.now() - kept.at < 36e5 && kept.list.length) return (haCache[kind] = kept.list); } catch (_) {}
  const answer = await (await fetch('/api/ha/suggest?kind=' + encodeURIComponent(kind) + '&q=', {cache: 'no-store'})).json();
  if (answer.entities.length) { haCache[kind] = answer.entities; try { localStorage.setItem('ha-' + kind, JSON.stringify({at: Date.now(), list: answer.entities})); } catch (_) {} }
  return answer.entities;
}
function haBindSuggest(input, kind) {
  input.setAttribute('list', 'ha-suggest');
  const ask = () => {
    clearTimeout(haSuggestTimer);
    haSuggestTimer = setTimeout(async () => {
      const seq = ++haSuggestSeq;
      try {
        const typed = input.value.trim().toLowerCase();
        let list = (await haEntities(kind())).filter(item => !typed || item.id.includes(typed) || item.name.toLowerCase().includes(typed));
        if (seq !== haSuggestSeq) return;
        haList.replaceChildren(...list.slice(0, 40).map(item => { const option = document.createElement('option'); option.value = item.id; option.label = item.name + (item.unit ? ' (' + item.unit + ')' : ''); return option; }));
      } catch (_) {}
    }, 150);
  };
  input.addEventListener('focus', ask);
  input.addEventListener('input', ask);
}
// Several entities in one field, as tags (like the favourite teams): the value stays "id,id,id", with "auto" as a single tag
const HA_TILE_MULTI = [0, 1, 2, 3];  // temperature, humidity, people and power tiles combine several entities
function haLock(root, off) { root.querySelector('input').disabled = off; root.style.opacity = off ? 0.5 : ''; root.style.pointerEvents = off ? 'none' : ''; }
function haTags(value, placeholder, kind, limit = 95, sortable = false) {
  let ids = (value || '').split(',').map(id => id.trim()).filter(Boolean);
  const list = haEl('div', {className: sortable ? 'choice-list' : 'tags'}), input = haEl('input', {type: 'text', placeholder, autocomplete: 'off', spellcheck: false});
  const box = haEl('div', {className: 'tag-box'}, list, input), menu = haEl('div', {className: 'suggest', hidden: true}), note = haEl('p', {className: 'hint'});
  const root = haEl('div', {}, box, menu, note);
  let shown = [], active = 0, seq = 0;
  const changed = () => { render(); root.dispatchEvent(new Event('change', {bubbles: true})); };
  const render = () => {
    list.replaceChildren(...ids.map(id => {
      const remove = haEl('button', {type: 'button', className: 'tag-x', textContent: '×'}); remove.setAttribute('aria-label', 'Remove ' + id);
      remove.addEventListener('click', () => { ids = ids.filter(one => one !== id); changed(); input.focus(); });
      if (!sortable) return haEl('span', {className: 'tag'}, id, remove);
      const grip = haEl('span', {className: 'grip', textContent: '⋮⋮', title: 'Drag to change the order'});  // a row per entry, dragged like the page order
      grip.style.cssText = 'cursor:grab;touch-action:none;user-select:none;padding:6px 10px;font-weight:700;opacity:.7';
      const row = haEl('div', {className: 'bday'}, haEl('span', {textContent: id}), remove, grip);
      row.dataset.id = id;
      return row;
    }));
    if (sortable) haSortable(list, () => { ids = [...list.children].map(r => r.dataset.id); root.dispatchEvent(new Event('change', {bubbles: true})); });
    note.textContent = ids.join(',').length > limit ? 'Too many for the clock to store: remove one.' : '';
    note.hidden = !note.textContent;
  };
  const add = id => {
    id = id.trim().toLowerCase();
    if (!/^[a-z_]+\.[a-z0-9_]+$/.test(id) || ids.includes(id)) return false;
    ids = ids.filter(one => one !== 'auto' && one !== 'off' && one[0] !== '-'); ids.push(id); input.value = ''; menu.hidden = true; changed(); return true;
  };
  const suggest = async () => {
    const mine = ++seq, typed = input.value.trim().toLowerCase();
    try {
      const all = await haEntities(kind());
      if (mine !== seq) return;
      shown = all.filter(item => !ids.includes(item.id) && (!typed || item.id.includes(typed) || item.name.toLowerCase().includes(typed))).slice(0, 8); active = 0;
      menu.replaceChildren(...shown.map((item, i) => {
        const row = haEl('div', {className: 'suggest-item' + (i === active ? ' active' : ''), textContent: item.name + ' · ' + item.id + (item.unit ? ' (' + item.unit + ')' : '')});
        row.addEventListener('mousedown', event => { event.preventDefault(); add(item.id); input.focus(); });
        return row;
      }));
      menu.hidden = !shown.length;
    } catch (_) { menu.hidden = true; }
  };
  const mark = () => [...menu.children].forEach((row, i) => row.classList.toggle('active', i === active));
  input.addEventListener('focus', suggest); input.addEventListener('input', suggest);
  input.addEventListener('blur', () => { if (input.value.trim()) add(input.value); menu.hidden = true; });
  input.addEventListener('keydown', event => {
    if (event.key === 'ArrowDown' || event.key === 'ArrowUp') { if (shown.length) { event.preventDefault(); active = (active + (event.key === 'ArrowDown' ? 1 : shown.length - 1)) % shown.length; mark(); } }
    else if (event.key === 'Enter' || event.key === ',') { event.preventDefault(); if (!menu.hidden && shown[active] && !/^[a-z_]+\.[a-z0-9_]+$/.test(input.value.trim().toLowerCase())) add(shown[active].id); else add(input.value); }
    else if (event.key === 'Escape') menu.hidden = true;
    else if (event.key === 'Backspace' && !input.value && ids.length) { ids.pop(); changed(); }
  });
  box.addEventListener('click', () => input.focus());
  Object.defineProperty(root, 'value', {get: () => ids.join(','), set: text => { ids = (text || '').split(',').map(id => id.trim()).filter(Boolean); render(); }});
  render();
  return root;
}
// An empty entity field means Auto: the entities found in Home Assistant show as grey tags (refresh detects again). Removing one of them, or typing your own entity, turns it into your own list.
function haAutoRow(type, autoBox, entity, off, can, detect, notes, allowNone = false, exclude = false) {
  const preview = haEl('div', {className: 'ha-detected'}), refresh = haEl('button', {type: 'button', className: 'ha-refresh', title: 'Detect again', textContent: '↻'}), field = entity.querySelector('input');
  let seq = 0;
  const parts = () => entity.value.split(',').map(t => t.trim()).filter(Boolean);  // exclude: "-id" parts are detected ones left out
  const show = async fresh => {
    const mine = ++seq, t = type.value;
    preview.hidden = !autoBox.checked;
    if (!autoBox.checked) return;
    if (notes[t]) { preview.textContent = notes[t]; return; }
    preview.textContent = 'Detecting…';
    try {
      const kind = detect[t] === 'ev_battery' ? 'battery' : detect[t];
      if (fresh) { delete haCache[kind]; try { localStorage.removeItem('ha-' + kind); } catch (_) {} }
      let list = await haEntities(kind);
      if (detect[t] === 'charging' || detect[t] === 'ev_battery') list = list.filter(item => HA_CAR.test(item.id));
      if (mine !== seq) return;
      const left = exclude ? parts().filter(t => t[0] === '-').map(t => t.slice(1)) : [];
      const ids = list.map(item => item.id).filter(id => !left.includes(id));
      if (!ids.length) { preview.textContent = 'Nothing found in Home Assistant.'; return; }
      preview.replaceChildren(...ids.slice(0, 12).map(id => {
        const tag = haEl('span', {className: 'tag tag-auto'}, id);
        {
          const x = haEl('button', {type: 'button', className: 'tag-x', textContent: '×'}); x.setAttribute('aria-label', 'Remove ' + id);
          x.addEventListener('click', () => { entity.value = exclude ? [...parts(), '-' + id].join(',') : ids.filter(one => one !== id).join(',') || (allowNone ? 'off' : ''); entity.dispatchEvent(new Event('change', {bubbles: true})); });
          tag.append(x);
        }
        return tag;
      }), ...(ids.length > 12 ? [haEl('span', {className: 'hint', textContent: '+' + (ids.length - 12) + ' more'})] : []));
    } catch (_) { preview.textContent = 'Could not ask Home Assistant.'; }
  };
  const sync = () => {
    const ok = !!can[type.value];
    autoBox.checked = ok && (exclude ? parts().every(t => t[0] === '-') : !entity.value.trim());
    refresh.style.visibility = ok ? '' : 'hidden';
    haLock(entity, off(type.value));
    field.placeholder = autoBox.checked ? (exclude && entity.value.trim() ? 'Using what was detected, except the tags here. Type to choose your own…' : 'Using what was detected. Type to choose your own…') : 'Type to find an entity…';
    show(false);
  };
  type.addEventListener('change', sync); entity.addEventListener('change', sync);
  refresh.addEventListener('click', () => show(true));
  return {refresh, preview, sync};
}
// The three entities of the EV tile as "charge,charging,plugged": "-" for one left to detection, "off" for one that is not used, nothing at all when all three are
function haEvEntity(ev) { const ids = ev.map(e => e.field.value.split(',')[0] || '-'); /* one entity per part */ while (ids.length && ids[ids.length - 1] === '-') ids.pop(); return ids.join(','); }
// WLED overlay: switch and stream status
async function initWled() {
  const $ = (id) => document.querySelector('#wled-' + id);
  const show = async () => {
    try {
      const o = await (await fetch('/api/wled', { cache: 'no-store' })).json();
      $('enabled').checked = o.enabled; $('ignore').checked = o.ignoreLive; if (document.activeElement !== $('timeout')) $('timeout').value = o.timeoutMin;
      $('status').textContent = !o.enabled ? 'Off.' : !o.listening ? 'On, but the pixel stream listeners are closed (not enough free memory right now).'
        : o.live ? 'Receiving pixels over ' + o.source + '.' : o.on ? 'Showing an effect.' : 'On: showing the clock until content arrives. ' + o.packets + ' packets received.';
    } catch (_) {}
  };
  const save = async () => {
    const body = new URLSearchParams({ enabled: $('enabled').checked ? '1' : '0', timeoutMin: $('timeout').value || '0', ignoreLive: $('ignore').checked ? '1' : '0' });
    try { const r = await fetch('/api/wled', { method: 'POST', body }); if (!r.ok) $('status').textContent = (await r.json()).message; else show(); } catch (_) {}
  };
  $('enabled').addEventListener('change', save); $('timeout').addEventListener('change', save); $('ignore').addEventListener('change', save);
  show(); setInterval(show, 5000);
}

async function initHomeAssistant() {
  if (haStarted) return;
  haStarted = true;
  // The card sits among the settings, but saves by itself: keep its fields out of the form's autosave and its Enter key from submitting
  const card = document.querySelector('#homeassistant');
  for (const type of ['input', 'change']) card.addEventListener(type, event => event.stopPropagation());
  card.addEventListener('keydown', event => { if (event.key === 'Enter' && event.target.tagName === 'INPUT') event.preventDefault(); });
  const state = await (await fetch('/api/ha', {cache: 'no-store'})).json();
  const body = document.querySelector('#ha-body');
  haList = haEl('datalist', {id: 'ha-suggest'}); body.append(haList);
  const host = haInput(state.host, 'homeassistant.local'), port = haEl('input', {type: 'number', min: 1, max: 65535, value: state.port});
  const token = haEl('input', {type: 'password', placeholder: state.tokenSet ? 'Saved. Type to replace it.' : 'Long-lived access token', autocomplete: 'off'});
  const [tlsBox, tlsLabel] = haCheck('Use a secure connection (https)', state.tls);
  body.append(haEl('div', {className: 'ha-two'}, haEl('div', {}, haEl('label', {textContent: 'Address'}), host), haEl('div', {}, haEl('label', {textContent: 'Port'}), port)),
    haEl('p', {className: 'hint', textContent: 'Name or IP address of Home Assistant. The port is 8123 on its own, or 443 behind a reverse proxy with https.'}),
    haEl('div', {className: 'field'}, haEl('label', {textContent: 'Access token'}), token, haEl('p', {className: 'hint', textContent: 'Create one in Home Assistant under your profile, Security, Long-lived access tokens. The clock keeps it and never shows it again.'})), tlsLabel);
  // A pasted address (https://name:port) fills the other fields; switching https moves the port between its two usual values
  const readAddress = () => {
    let text = host.value.trim();
    if (/^https:\/\//i.test(text)) { tlsBox.checked = true; if (!/:\d+(\/|$)/.test(text.replace(/^https:\/\//i, ''))) port.value = 443; }
    else if (/^http:\/\//i.test(text)) { tlsBox.checked = false; if (!/:\d+(\/|$)/.test(text.replace(/^http:\/\//i, ''))) port.value = 8123; }
    text = text.replace(/^https?:\/\//i, '').replace(/\/.*$/, '');
    const colon = text.lastIndexOf(':');
    if (colon > 0 && /^\d+$/.test(text.slice(colon + 1))) { port.value = text.slice(colon + 1); text = text.slice(0, colon); }
    host.value = text;
  };
  host.addEventListener('change', readAddress);
  tlsBox.addEventListener('change', () => { if (tlsBox.checked && ['8123', '80'].includes(port.value)) port.value = 443; else if (!tlsBox.checked && port.value === '443') port.value = 8123; });

  const [energyBox, energyLabel] = haCheck('Energy page', state.pages & 2), [homeBox, homeLabel] = haCheck('Home page', state.pages & 1);
  const [mediaBox, mediaLabel] = haCheck('Now playing page', state.pages & 4), [devicesBox, devicesLabel] = haCheck('Device problems page', state.pages & 8), [backdropBox, backdropLabel] = haCheck('Show the album art, dimmed, behind every page', state.pages & 16), [onlineBox, onlineLabel] = haCheck('Find missing album art online', state.pages & 32), [logoBox, logoLabel] = haCheck('Radio stations: show the song\'s album art when there is one (otherwise the station logo)', state.coverFirst), [offlineBox, offlineLabel] = haCheck('Device problems page only when a device is offline', state.pages & 128), [phonoBox, phonoLabel] = haCheck('Show the Line-in source as a record player (Phono)', state.phono), [bareBox, bareLabel] = haCheck('Skip Now playing when there is no song info', state.noinfo), [exportBox, exportLabel] = haCheck('Energy page: three rows (solar by day, battery at night) and a graph that also shows the power sent out', state.export), [thinBox, thinLabel] = haCheck('Time and date at the top in thin letters (1 px) instead of fat ones (2 px)', state.thin);
  const secs = haEl('input', {type: 'number', min: 3, max: 120, value: state.pageSecs});
  const weeks = haEl('input', {type: 'number', min: 1, max: 26, value: state.weeks || 13});
  const pages = haGroup('Pages', 'The pages rotate in the order below; a page without data is skipped. Device problems lists low batteries (20% or less) and offline devices, and only shows while there are any.');
  const pageLabels = {E: energyLabel, H: homeLabel, M: mediaLabel, D: devicesLabel};
  const pageList = haEl('div', {className: 'choice-list'});
  for (const id of [...(state.order || 'EHMD')]) {
    const grip = haEl('span', {className: 'grip', textContent: '⋮⋮', title: 'Drag to change the order'});
    grip.style.cssText = 'cursor:grab;touch-action:none;user-select:none;padding:6px 10px;font-weight:700;opacity:.7';
    const row = haEl('div', {className: 'bday'}, pageLabels[id], grip);
    row.dataset.id = id;
    row.hidden = id === 'M' && panelRows < 64;  // kept in the list, so the saved order and choice stay as they are
    pageList.append(row);
  }
  const pageOrder = () => [...pageList.children].map(r => r.dataset.id).join('');
  let weeksField;
  const tall = label => { const field = haEl('div', {className: 'field'}, label); field.hidden = panelRows < 64; return field; };  // only on a 64-row panel
  haSortable(pageList, () => pageList.dispatchEvent(new Event('change', {bubbles: true})));
  pages.append(haEl('div', {className: 'field'}, haEl('label', {textContent: 'Page order, drag to change'}), pageList), tall(backdropLabel), tall(onlineLabel), tall(logoLabel), haEl('div', {className: 'field'}, offlineLabel), tall(phonoLabel), tall(bareLabel), tall(exportLabel), haEl('div', {className: 'field'}, thinLabel), haEl('div', {className: 'field'}, haEl('label', {textContent: 'Seconds per page'}), secs), weeksField = haEl('div', {className: 'field'}, haEl('label', {textContent: 'Energy graph: weeks of history for the expected usage'}), weeks, haEl('small', {textContent: 'The expected usage of the coming hours is the average of the same weekday over this many weeks. Use 8 or more if you travel a lot. Needs a house or grid power sensor with statistics.'})));
  weeksField.hidden = panelRows < 64;  // 32 rows: the Energy page has no graph
  body.append(pages);
  const playing = haGroup('Now playing', 'Pick up to four media players (drag to change the order). The page shows the first one that is playing and is skipped when none is. Album art needs a JPEG picture from Home Assistant.');
  const rooms = haTags((state.media || []).filter(Boolean).join(','), 'Type to find a media player…', () => 'media', 400, true);
  playing.append(haEl('div', {className: 'field'}, haEl('label', {textContent: 'Rooms'}), rooms));
  playing.hidden = panelRows < 64;  // 32 rows: no Now playing page
  body.append(playing);

  const rows = {tiles: [], icons: []};
  const tiles = haGroup('Tiles (up to six)', 'Choose what each tile shows, or Off to hide it. The tiles that are on spread evenly over the panel, in this order. EV charge, CO₂, rain and price need a sensor. An empty entity field uses what the clock detects (grey tags; ↻ detects again); type an entity or remove a grey tag to use your own. Temperature and humidity tiles average several entities, the power tile adds them up, and the people tile counts how many of its entities are home.');
  state.tiles.forEach(slot => {
    const type = haSelect(HA_TILES, slot.type), autoBox = {checked: slot.auto}, entity = haTags(slot.type === 7 ? '' : slot.entity, 'Type to find an entity…', () => HA_TILE_KIND[type.value] || 'sensor'), unit = haInput(slot.unit, 'unit', {maxLength: 3});
    const auto = haAutoRow(type, autoBox, entity, value => value === '11', HA_TILE_AUTO, HA_TILE_DETECT, HA_TILE_NOTE);
    // EV charge is one tile with three entities: the charge, whether it charges and whether it is plugged in (an empty one is detected)
    const parts = (slot.type === 7 ? slot.entity : '').split(',').map(id => id.trim() === '-' ? '' : id.trim()), evKind = ['battery', 'charging', 'plug'], evName = ['Charge', 'Charging', 'Plugged in'], evDetect = ['ev_battery', 'charging', 'plug'];
    const ev = evName.map((name, k) => { const field = haTags(parts[k] || '', 'Type to find an entity…', () => evKind[k]), found = haAutoRow(type, {checked: false}, field, () => false, {7: true}, {7: evDetect[k]}, {}, true); return {field, found, name}; });
    const evBlock = haEl('div', {className: 'ha-ev'}, ...ev.map(e => haEl('div', {className: 'ha-ev-row'}, haEl('span', {className: 'hint', textContent: e.name, title: 'One entity. Remove the others from the detected list to choose.'}), e.found.refresh, haEl('div', {}, e.field, e.found.preview))));
    const sync = () => { const isEv = type.value === '7'; if (!isEv && !HA_TILE_MULTI.includes(+type.value) && entity.value.includes(',')) entity.value = entity.value.split(',')[0]; unit.hidden = type.value !== '4'; entity.style.display = isEv ? 'none' : ''; auto.preview.style.display = isEv ? 'none' : ''; evBlock.hidden = !isEv; };
    type.addEventListener('change', sync); sync(); auto.sync(); ev.forEach(e => e.found.sync());
    tiles.append(haEl('div', {className: 'ha-row'}, type, auto.refresh, haEl('div', {className: 'ha-entities'}, entity, auto.preview, evBlock), unit));
    rows.tiles.push({type, autoBox, entity, unit, ev});
  });
  body.append(tiles);

  const icons = haGroup('State icons', 'An icon lights when something of that kind is open, running or on. Low batteries counts devices at 20% or less, Offline counts unavailable devices. Lights and Occupied rooms count rooms (areas), not bulbs or sensors; those without an area are left out. An empty field uses what the clock detects (grey tags; ↻ detects again); type an entity or remove a grey tag to use your own. Alert after: flash a message once an icon has been lit that many minutes (doors, windows, garage), 0 for never.');
  state.icons.forEach(slot => {
    const type = haSelect(HA_ICONS, slot.type), autoBox = {checked: slot.auto}, entity = haTags(slot.entity, 'Type to find an entity…', () => HA_ICON_KIND[type.value] || 'any', 1023), alert = haEl('input', {type: 'number', min: 0, max: 240, value: slot.alertMins, title: 'Alert after (minutes)'});
    const auto = haAutoRow(type, autoBox, entity, value => value === '8', HA_ICON_AUTO, HA_ICON_DETECT, HA_ICON_NOTE, false, true);
    const sync = () => { alert.hidden = !['0', '1', '2'].includes(type.value); };
    type.addEventListener('change', sync); sync(); auto.sync();
    icons.append(haEl('div', {className: 'ha-row'}, type, auto.refresh, haEl('div', {className: 'ha-entities'}, entity, auto.preview), alert));
    rows.icons.push({type, autoBox, entity, alert});
  });
  body.append(icons);

  const energy = haGroup('Energy page', 'Your power and energy sensors (watts or kilowatts; meters that count forever are fine). Type to get suggestions, or use Fill from Home Assistant. The power and energy rows can hold several sensors, which are added up; Battery charge (%) takes one. Leave a row empty to hide it. The middle row shows solar, or the battery while it powers the house and there is no solar.');
  const energyFields = [];
  const energyInputs = state.energy.map((id, index) => { const input = haTags(id, 'Type to find ' + (HA_ENERGY_KIND[index] === 'battery' ? 'a battery' : 'a ' + HA_ENERGY_KIND[index]) + ' sensor…', () => HA_ENERGY_KIND[index]); const field = haEl('div', {className: 'field'}, haEl('label', {textContent: HA_ENERGY[index]}), input); energyFields.push(field); energy.append(field); return input; });
  const detectNote = haEl('p', {className: 'hint', textContent: ''});
  const detectButton = haEl('button', {type: 'button', className: 'secondary', textContent: 'Fill from Home Assistant'});
  // The sensors of Home Assistant's own Energy dashboard: empty fields are filled, anything already typed stays
  const detect = async quiet => {
    detectButton.disabled = true; detectNote.textContent = 'Asking Home Assistant…';
    try {
      const ask = await fetch('/api/ha/detect', {method: 'POST'});
      if (!ask.ok) { detectNote.textContent = (await ask.json()).message; detectButton.disabled = false; return; }
      for (let tries = 0; tries < 14; tries++) {
        await new Promise(resolve => setTimeout(resolve, 700));
        const answer = await (await fetch('/api/ha/detect', {cache: 'no-store'})).json();
        if (answer.state === 'pending') continue;
        if (answer.state === 'ready') {
          let filled = 0;
          answer.entities.forEach((id, index) => { const had = energyInputs[index].value.trim(); if (id && (!had || (id !== had && id.split(',').length > had.split(',').length && had.split(',').every(one => id.split(',').includes(one))))) { energyInputs[index].value = id; filled++; } });  // empty fields, or a field that holds only some of the detected meters
          if (filled) card.dispatchEvent(new Event('change'));
          detectNote.textContent = filled ? 'Filled ' + filled + ' from the Energy dashboard. Check them, add the rest, then save. Clear a field and press the button to refill it.' : 'Nothing new to fill: the Energy dashboard sensors are already entered.';
        } else detectNote.textContent = answer.note || 'Home Assistant did not answer.';
        detectButton.disabled = false; return;
      }
      detectNote.textContent = 'Home Assistant took too long.';
    } catch (_) { detectNote.textContent = 'The clock did not answer.'; }
    detectButton.disabled = false;
  };
  detectButton.addEventListener('click', () => detect(false));
  const fillField = haEl('div', {className: 'field'}, detectButton, detectNote);
  energy.insertBefore(fillField, energy.children[2]);
  // Auto: the clock takes the sensors from the Energy dashboard of Home Assistant itself, every time it connects
  const [autoBox, autoLabel] = haCheck('Auto: use the Energy dashboard of Home Assistant', state.energy.includes('auto'));
  const autoNote = haEl('p', {className: 'hint', textContent: ''});
  const manual = state.energy.map(id => id === 'auto' ? '' : id);
  const showUsed = async () => {
    autoNote.textContent = 'Asking Home Assistant…';
    try {
      const ask = await fetch('/api/ha/detect', {method: 'POST'});
      if (!ask.ok) { autoNote.textContent = (await ask.json()).message; return; }
      for (let tries = 0; tries < 14 && autoBox.checked; tries++) {
        await new Promise(resolve => setTimeout(resolve, 700));
        const answer = await (await fetch('/api/ha/detect', {cache: 'no-store'})).json();
        if (answer.state === 'pending') continue;
        const used = answer.state === 'ready' ? answer.entities.map((id, index) => id ? HA_ENERGY[index] + ': ' + id.split(',').join(', ') : '').filter(Boolean) : [];
        autoNote.textContent = used.length ? 'Using ' + used.join(' · ') : (answer.note || 'Home Assistant did not answer.');
        return;
      }
      autoNote.textContent = 'Home Assistant took too long.';
    } catch (_) { autoNote.textContent = 'The clock did not answer.'; }
  };
  const applyAuto = fromUser => {
    const on = autoBox.checked;
    energyFields.forEach(field => { field.hidden = on; });
    fillField.hidden = on;
    if (on) {
      energyInputs.forEach((input, index) => { if (input.value !== 'auto') manual[index] = input.value; input.value = index === 3 ? '' : 'auto'; });
      showUsed();
    } else {
      energyInputs.forEach((input, index) => { if (input.value === 'auto') input.value = manual[index]; });
      autoNote.textContent = '';
    }
  };
  autoBox.addEventListener('change', () => applyAuto(true));
  energy.insertBefore(haEl('div', {className: 'field'}, autoLabel, autoNote), energy.children[2]);
  applyAuto(false);
  // Fill the autocomplete cache in the background, one kind at a time (the clock answers one request at a time)
  if (state.state === 4) (async () => {
    const kinds = new Set(['any', 'sensor', ...Object.values(HA_TILE_KIND), ...Object.values(HA_ICON_KIND), ...HA_ENERGY_KIND]);
    for (const kind of kinds) { try { await haEntities(kind); } catch (_) {} }
  })();
  if (state.state === 4 && !autoBox.checked && energyInputs.every(input => !input.value.trim())) detect(true);  // a first visit: fill it in by itself
  const [gridBox, gridLabel] = haCheck('Grid power is positive when importing', state.gridImportPositive), [batteryBox, batteryLabel] = haCheck('Battery power is positive when discharging', state.batteryDischargePositive);
  energy.append(haEl('div', {className: 'ha-two'}, gridLabel, batteryLabel));
  body.append(energy);

  const alerts = haGroup('Alerts', 'The alarm needs no setup: any alarm panel that triggers shows ALARM. Washer alerts work on their own; dryer and charger alerts use their state icons.');
  const doorbell = haInput(state.doorbell, 'binary_sensor.doorbell');
  haBindSuggest(doorbell, () => 'binary');
  alerts.append(haEl('div', {className: 'field'}, haEl('label', {textContent: 'Doorbell (turns on when pressed)'}), doorbell));
  const washer = haInput(state.washer?.entity || '', 'binary_sensor.washer_running');
  haBindSuggest(washer, () => 'any');
  alerts.append(haEl('div', {className: 'field'}, haEl('label', {textContent: 'Washer running (popup when it finishes)'}), washer));
  body.append(alerts);

  const popups = haGroup('Popups', 'Also at night: show it through the night clock. Full brightness: light the panel fully while it is up. Flash: flash the whole panel in the popup\'s colour.');
  const addPopup = (label, flags) => {
    const [night, nightLabel] = haCheck('Also at night', flags & 1), [bright, brightLabel] = haCheck('Full brightness', flags & 2), [flash, flashLabel] = haCheck('Flash', flags & 4);
    const name = haEl('span', {textContent: label, className: 'ha-popup-name'});
    const row = haEl('div', {className: 'ha-row ha-popup'}, name, nightLabel, brightLabel, flashLabel);
    popups.append(row);
    return {row, name, value: () => (night.checked ? 1 : 0) | (bright.checked ? 2 : 0) | (flash.checked ? 4 : 0)};
  };
  const alarmPopup = addPopup('Alarm triggered', state.alarmFlags), bellPopup = addPopup('Doorbell', state.doorbellFlags), washerPopup = addPopup('Washer finished', state.washer?.flags || 0);
  rows.icons.forEach((row, i) => {
    row.popup = addPopup('', state.icons[i].flags);
    const refresh = () => {
      const type = Number(row.type.value), open = type <= 2, done = type === 3 || type === 4 || type === 7;
      row.popup.row.hidden = !open && !done;
      row.popup.name.textContent = HA_ICONS[type] + (open ? ' left open' : ' finished');
    };
    row.type.addEventListener('change', refresh); refresh();
  });
  body.append(popups);
  body.insertBefore(energy, tiles);  // the Energy page is the main one: its entities come first

  const status = document.querySelector('#ha-status'), result = document.querySelector('#ha-result'), button = document.querySelector('#ha-save');
  const showStatus = async () => { try { const s = await (await fetch('/api/ha', {cache: 'no-store'})).json(); status.textContent = 'Connection: ' + s.status + '.' + ((mediaBox.checked || backdropBox.checked) && s.art ? ' Album art: ' + s.art + '.' : ''); } catch (_) {} haTimer = setTimeout(showStatus, 4000); };
  showStatus();
  let lastSent = '', haSaving = false, haSaveTimer;
  const build = () => {
    const body = new URLSearchParams({host: host.value, port: port.value || '8123', tls: tlsBox.checked ? '1' : '0', order: pageOrder(), pages: String((homeBox.checked ? 1 : 0) | (energyBox.checked ? 2 : 0) | (mediaBox.checked ? 4 : 0) | (devicesBox.checked ? 8 : 0) | (backdropBox.checked ? 16 : 0) | (onlineBox.checked ? 32 : 0) | (offlineBox.checked ? 128 : 0)), pageSecs: secs.value, phono: phonoBox.checked ? '1' : '0', noinfo: bareBox.checked ? '1' : '0', coverFirst: logoBox.checked ? '1' : '0', export: exportBox.checked ? '1' : '0', thin: thinBox.checked ? '1' : '0', weeks: weeks.value,
      gridImportPositive: gridBox.checked ? '1' : '0', batteryDischargePositive: batteryBox.checked ? '1' : '0', doorbell: doorbell.value, washerEntity: washer.value, washerFlags: String(washerPopup.value()),
      alarmFlags: String(alarmPopup.value()), doorbellFlags: String(bellPopup.value())});
    if (token.value.trim()) body.set('token', token.value.trim());
    for (let i = 0; i < 4; i++) body.set('media' + i, rooms.value.split(',').map(id => id.trim()).filter(Boolean)[i] || '');
    rows.tiles.forEach((row, i) => { body.set('tile' + i + 'Type', row.type.value); body.set('tile' + i + 'Auto', (row.type.value === '7' ? row.ev.every(e => !e.field.value) : row.autoBox.checked) ? '1' : '0'); body.set('tile' + i + 'Entity', row.type.value === '7' ? haEvEntity(row.ev) : row.entity.value); body.set('tile' + i + 'Unit', row.unit.value); });
    rows.icons.forEach((row, i) => { body.set('icon' + i + 'Type', row.type.value); body.set('icon' + i + 'Auto', row.autoBox.checked ? '1' : '0'); body.set('icon' + i + 'Entity', row.entity.value); body.set('icon' + i + 'Alert', row.alert.value || '0'); body.set('icon' + i + 'Flags', String(row.popup.value())); });
    energyInputs.forEach((input, i) => body.set('energy' + i, input.value));
    return body;
  };
  const saveHa = async () => {
    if (haSaving) { haSaveTimer = setTimeout(saveHa, 500); return; }
    readAddress();
    const body = build(), sent = body.toString();
    if (sent === lastSent) return;
    haSaving = true; result.textContent = 'Saving…';
    try {
      const response = await fetch('/api/ha', {method: 'POST', body}); const answer = await response.json();
      result.textContent = answer.message || (response.ok ? 'Saved.' : 'Not saved.');
      result.classList.toggle('bad', !response.ok);
      if (!response.ok) message(result.textContent, true); else if (!notice.hidden && notice.classList.contains('error')) notice.hidden = true;
      if (response.ok) { lastSent = sent; if (token.value) { token.value = ''; token.placeholder = 'Saved. Type to replace it.'; lastSent = build().toString(); } clearTimeout(haTimer); setTimeout(showStatus, 1500); }
    } catch (_) { result.textContent = 'The clock did not answer.'; result.classList.add('bad'); message(result.textContent, true); }
    haSaving = false;
  };
  // Saves by itself a moment after the last change (a fix to an invalid entry is saved again the same way)
  lastSent = (readAddress(), build().toString());
  for (const type of ['input', 'change']) card.addEventListener(type, () => { clearTimeout(haSaveTimer); haSaveTimer = setTimeout(saveHa, 1500); });
  button.hidden = true;
}

// Home Assistant over MQTT (optional, off by default)
{
  const $ = (id) => document.querySelector('#mqtt-' + id);
  let timer;
  const load = async (fill) => {
    try {
      const state = await (await fetch('/api/mqtt')).json();
      $('status').textContent = state.status;
      if (fill) {
        $('enabled').checked = state.enabled; $('screen-camera').checked = state.screenCamera; $('host').value = state.host; $('port').value = state.port === 1883 ? '' : state.port;
        $('user').value = state.user; $('password').placeholder = state.passwordSet ? 'Saved: leave empty to keep' : 'No password';
      }
      clearTimeout(timer);
      if (state.enabled && !state.connected) timer = setTimeout(() => load(false), 4000);
    } catch (_) {}
  };
  $('save').addEventListener('click', async () => {
    const body = new URLSearchParams({enabled: $('enabled').checked ? '1' : '0', screenCamera: $('screen-camera').checked ? '1' : '0', host: $('host').value.trim(), port: $('port').value.trim(),
      user: $('user').value.trim(), password: $('password').value, passwordClear: $('password-clear').checked ? '1' : '0'});
    try {
      const response = await fetch('/api/mqtt', {method:'POST', body}); const result = await response.json();
      $('status').textContent = result.message;
      if (response.ok) { $('password').value = ''; $('password-clear').checked = false; setTimeout(() => load(true), 1500); }
    } catch (_) { $('status').textContent = 'Could not reach the clock.'; }
  });
  load(true);
}

async function loadStorage() {
  const summary = document.querySelector('#storage-summary'), list = document.querySelector('#storage-list'), clear = document.querySelector('#storage-clear');
  try {
    const state = await (await fetch('/api/storage', { cache: 'no-store' })).json(), kb = bytes => Math.ceil(bytes / 1024) + ' KB';
    if (state.available === false) { summary.textContent = 'The flash disk cannot be read. Formatting it below fixes that, but removes saved drawings.'; list.replaceChildren(); clear.hidden = true; return; }
    summary.textContent = kb(state.free) + ' free of ' + kb(state.total) + '. Saved drawings: ' + state.drawings.files + ' (' + kb(state.drawings.bytes) + '). Cached data: ' + state.other.files + ' file' + (state.other.files === 1 ? '' : 's') + ' (' + kb(state.other.bytes) + ').';
    list.replaceChildren(...state.other.list.map(file => { const line = document.createElement('small'); line.style.display = 'block'; line.textContent = file.n + ' · ' + (file.b / 1024).toFixed(1) + ' KB'; return line; }));
    clear.hidden = !state.other.files; clear.dataset.count = state.other.files; clear.dataset.bytes = state.other.bytes;
  } catch (_) { summary.textContent = 'Could not read the storage.'; }
}
document.querySelector('#storage-card').addEventListener('toggle', event => { if (event.target.open) loadStorage(); });
document.querySelector('#storage-updates').addEventListener('click', async () => {
  if (!confirm('Clear the update records?')) return;
  try { const response = await fetch('/api/storage/clear?updates=1', { method: 'POST' }); if (!response.ok) throw new Error('Could not clear the update records.'); message('Cleared'); await loadStorage(); }
  catch (error) { message(error.message, true); }
});
document.querySelector('#storage-clear').addEventListener('click', async event => {
  const button = event.currentTarget;
  if (!confirm('Remove ' + button.dataset.count + ' cached item(s), ' + Math.ceil(button.dataset.bytes / 1024) + ' KB? Saved drawings stay.')) return;
  try { const response = await fetch('/api/storage/clear', { method: 'POST' }); if (!response.ok) throw new Error('Could not clear the cached data.'); message('Cleared'); await loadStorage(); }
  catch (error) { message(error.message, true); }
});
function showPin(set) {
  document.querySelector('#pin-status').textContent = set ? 'A PIN is set.' : 'No PIN is set. Anyone on your network can change this clock.';
  document.querySelector('#pin-save').textContent = set ? 'Change PIN' : 'Set PIN';
  document.querySelector('#pin-remove').hidden = !set;
}
async function savePin(pin) {
  
  try {
    const response = await fetch('/api/pin', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: 'pin=' + encodeURIComponent(pin) });
    const data = await response.json().catch(() => ({}));
    if (!response.ok) throw new Error(data.message || 'Could not save the PIN.');
    window.umToken(data.token || '');
    document.querySelector('#pin-input').value = '';
    showPin(data.pinSet);
    message(data.message);
  } catch (error) { message(error.message, true); }
}
document.querySelector('#pin-save').addEventListener('click', () => {
  const pin = document.querySelector('#pin-input').value;
  if (!/^[0-9]{4,8}$/.test(pin)) { message('The PIN is 4 to 8 digits.', true); return; }
  savePin(pin);
});
document.querySelector('#pin-remove').addEventListener('click', () => { if (confirm('Remove the PIN? Anyone on your network can then change this clock.')) savePin(''); });
document.querySelector('#storage-reformat').addEventListener('click', async () => {
  if (!confirm('Format the flash disk? Every saved drawing and cached file is deleted and the clock restarts. This cannot be undone.')) return;
  try { const response = await fetch('/api/storage/reformat', { method: 'POST' }); if (!response.ok) throw new Error('Could not format the flash disk.'); message('Formatted. The clock restarts.'); }
  catch (error) { message(error.message, true); }
});

// Pac-Man: play yourself. Arrow keys, the full-screen touch controller or a game controller; the clock sends the direction on to the face.
(function () {
  const pad = document.querySelector('#pad'), play = document.querySelector('#play');
  if (!pad) return;
  let busy = false, queued = null;
  // Pong and Invaders take their moves over one open WebSocket (/play); until it is up, or when it cannot be opened
  // (Pac-Man has none), every move is a POST as before. Paddle positions (200..300) are sent at most every 16 ms, newest only.
  let ws = null, wsUp = false, wsDead = false, wsRetry = 0, posPending = null, posTimer = 0, posAt = 0;
  function socketOpen() {
    if (ws || wsDead || !window.WebSocket) return;
    let opened = false;
    try { ws = new WebSocket('ws://' + location.host + '/play'); } catch (_) { wsDead = true; return; }
    ws.onopen = () => {
      opened = true;
      try { const t = sessionStorage.getItem('umToken'); if (t) ws.send('t' + t); } catch (_) { /* no token: only matters with a PIN */ }
      wsUp = true; wsRetry = 0;
    };
    ws.onclose = ws.onerror = () => {
      const was = ws; ws = null; wsUp = false;
      if (was && was.readyState < 2) { try { was.close(); } catch (_) { /* gone */ } }
      if (!opened) { if (++wsRetry >= 3) wsDead = true; }   // never opened: the face has no socket, or the clock is busy; stop after a few tries
      if (!wsDead) setTimeout(socketOpen, 1000);
    };
  }
  function socketSend(dir) {
    if (dir >= 200) {
      posPending = dir;
      const wait = posAt + 16 - performance.now();
      if (wait <= 0) flushPos(); else if (!posTimer) posTimer = setTimeout(flushPos, wait);
      return;
    }
    flushPos();   // a pending position goes first, so the order is kept
    ws.send(String(dir));
  }
  function flushPos() {
    posTimer = 0;
    if (posPending === null || !wsUp) return;
    ws.send(String(posPending)); posPending = null; posAt = performance.now();
  }
  async function steer(dir) {
    if (!wsDead && !ws) socketOpen();
    if (wsUp) { try { socketSend(+dir); return; } catch (_) { /* fall back to a POST */ } }
    if (busy) { queued = dir; return; }
    busy = true;
    try { await fetch('/api/play/steer', { method: 'POST', body: new URLSearchParams({ dir }) }); } catch (_) { /* the next move tries again */ }
    busy = false;
    if (queued !== null) { const next = queued; queued = null; steer(next); }
  }
  // Android vibrates; iPhones tick when a hidden switch checkbox is toggled from a touch (iOS 17.4 and later, best effort)
  const tick = document.createElement('label');
  tick.style.cssText = 'position:absolute;width:1px;height:1px;opacity:0;overflow:hidden;pointer-events:none';
  tick.innerHTML = '<input type="checkbox" switch tabindex="-1" aria-hidden="true">';
  pad.appendChild(tick);
  const buzz = (ms) => { try { if (navigator.vibrate) navigator.vibrate(ms); else tick.click(); } catch (_) { /* no haptics on this device */ } };
  pad.addEventListener('click', (event) => { const b = event.target.closest('[data-dir]'); if (b) { buzz(25); steer(b.dataset.dir); } });
  // Full-screen controller: the joystick appears wherever a finger lands and trails the drag; letting go keeps him going.
  const ctrl = document.querySelector('#ctrl'), base = document.querySelector('#ctrl-base'), cknob = document.querySelector('#ctrl-knob');
  if (ctrl) {
    let id = null, ox = 0, oy = 0, cdir = null;
    const sens = document.querySelector('#ctrl-sens');   // 1 to 5, kept in this browser
    try { sens.value = localStorage.getItem('ctrlSens') || '3'; } catch (_) { /* the default stays */ }
    sens.addEventListener('input', () => { try { localStorage.setItem('ctrlSens', sens.value); } catch (_) { /* not kept */ } });
    const gain = () => [1, 1.5, 2.2, 3.2, 4.5][(+sens.value || 3) - 1];
    const open = (on) => { ctrl.hidden = !on; document.body.style.overflow = on ? 'hidden' : ''; if (!on) { id = null; base.hidden = true; if (plumber) steer(2); } };
    document.querySelector('#ctrl-open').addEventListener('click', () => open(true));
    document.querySelector('#ctrl-close').addEventListener('click', () => open(false));
    document.querySelector('#ctrl-computer').addEventListener('click', () => { buzz(25); steer(-1); });
    document.addEventListener('keydown', (event) => { if (event.key === 'Escape' && !ctrl.hidden) open(false); });
    // Pong: a dial like the original paddle controller. Turning it (going round it with a finger, anywhere on the screen) moves the paddle; the angle is kept between grips.
    const dial = document.createElement('div'), mark = document.createElement('div');
    dial.style.cssText = 'position:absolute;left:50%;top:44%;width:240px;height:240px;margin:-120px 0 0 -120px;border-radius:50%;border:3px solid rgba(255,255,255,.55);background:radial-gradient(circle,rgba(255,255,255,.14),rgba(255,255,255,.04));pointer-events:none;display:none';
    mark.style.cssText = 'position:absolute;left:50%;top:10px;width:10px;height:44px;margin-left:-5px;border-radius:5px;background:var(--accent,#e8b400)';
    dial.append(mark); ctrl.append(dial);
    let dialAngle = 0, lastY = 0, lastX = 0;   // degrees, -120 to 120
    // Invaders: the same, sideways. A swipe left or right moves a slider (the cannon); any touch fires
    const track = document.createElement('div'), puck = document.createElement('div');
    track.style.cssText = 'position:absolute;left:8%;right:8%;top:44%;height:8px;margin-top:-4px;border-radius:4px;background:rgba(255,255,255,.3);pointer-events:none;display:none';
    puck.style.cssText = 'position:absolute;top:50%;width:34px;height:34px;margin:-17px 0 0 -17px;border-radius:50%;background:var(--accent,#e8b400);box-shadow:0 2px 8px rgba(0,0,0,.5)';
    track.append(puck); ctrl.append(track);
    const hint = ctrl.querySelector('p');
    const showDial = () => {
      hint.textContent = plumber ? 'Drag to walk, drag far to run. Tap, flick up or tap with a second finger to jump' : tetris ? 'Swipe left or right to move, tap to turn, swipe down to speed up, flick down to drop' : invaders ? 'Swipe left and right to move. Tap to shoot.' : pongSlide ? 'Swipe up and down to turn the dial' : 'Touch anywhere and drag';
      dial.style.display = pongSlide ? 'block' : 'none'; dial.style.transform = 'rotate(' + dialAngle + 'deg)';
      track.style.display = invaders ? 'block' : 'none'; puck.style.left = Math.round((dialAngle + 120) / 240 * 100) + '%';
    };
    new MutationObserver(showDial).observe(ctrl, { attributes: true, attributeFilter: ['hidden'] });
    const turn = (event) => {   // a swipe up or down turns the dial, wherever it is on the screen
      const d = (event.clientY - lastY) * 240 / (innerHeight * 0.5); lastY = event.clientY;
      dialAngle = Math.max(-120, Math.min(120, dialAngle + d * gain()));   // stops exactly at the ends, so reversing reacts at once
      dial.style.transform = 'rotate(' + dialAngle + 'deg)';
      const pct = Math.round((dialAngle + 120) / 240 * 100);
      if (pct !== cdir) { cdir = pct; if (pct % 4 === 0) buzz(6); steer(200 + pct); }
    };
    const slide = (event) => {   // a swipe left or right moves the slider, wherever it is on the screen
      const d = (event.clientX - lastX) * 240 / (innerWidth * 0.6); lastX = event.clientX;
      dialAngle = Math.max(-120, Math.min(120, dialAngle + d * gain()));
      puck.style.left = Math.round((dialAngle + 120) / 240 * 100) + '%';
      const pct = Math.round((dialAngle + 120) / 240 * 100);
      if (pct !== cdir) { cdir = pct; if (pct % 4 === 0) buzz(6); steer(200 + pct); }
    };
    // Tetris: swipes move the piece one column per step, a tap turns it, a swipe down speeds it up and a flick down drops it
    let tx = 0, ty = 0, tMoved = false, tDown = 0, tVy = 0, tLastY = 0, tLastAt = 0, pJumped = false;
    const tetrisMove = (event) => {
      const cell = 36 / gain(), now = performance.now();
      while (event.clientX - tx >= cell) { tx += cell; tMoved = true; buzz(6); steer(1); }
      while (tx - event.clientX >= cell) { tx -= cell; tMoved = true; buzz(6); steer(3); }
      if (event.clientY < ty) ty = event.clientY;   // going back up starts the next downward step from there
      while (event.clientY - ty >= cell * 0.9) { ty += cell * 0.9; tMoved = true; steer(2); }
      if (now > tLastAt) tVy = 0.6 * tVy + 0.4 * (event.clientY - tLastY) / Math.max(1, now - tLastAt);
      tLastY = event.clientY; tLastAt = now;
    };
    const move = (event) => {   // the stick
      if (tetris) return tetrisMove(event);
      if (pongSlide) return turn(event);
      if (invaders) return slide(event);
      let dx = event.clientX - ox, dy = event.clientY - oy;
      const length = Math.hypot(dx, dy), reach = (plumber ? 100 : 40) / gain();
      if (length > reach) { ox += dx * (length - reach) / length; oy += dy * (length - reach) / length; dx = event.clientX - ox; dy = event.clientY - oy; base.style.left = ox + 'px'; base.style.top = oy + 'px'; }
      cknob.style.transform = 'translate(' + dx + 'px,' + dy + 'px)';
      if (plumber) {   // walk, run (the stick at its end) or stand; only the horizontal part counts
        const a = Math.abs(dx), code = a < 14 ? 2 : dx > 0 ? (a >= reach * 0.8 ? 5 : 1) : 3;
        if (dy < -reach * 0.8 && !pJumped) { pJumped = true; tMoved = true; buzz(15); steer(4); }   // flick up while holding: jump once
        else if (dy > -reach * 0.4) pJumped = false;
        if (a >= 14) tMoved = true;
        if (code !== cdir) { cdir = code; buzz(12); steer(code); }
        return;
      }
      if (Math.hypot(dx, dy) < 22 / gain()) return;
      const dir = Math.abs(dx) > Math.abs(dy) ? (dx > 0 ? 1 : 3) : (dy > 0 ? 2 : 0);
      if (dir !== cdir) { cdir = dir; buzz(12); steer(dir); }
    };
    ctrl.addEventListener('pointerdown', (event) => {
      if (event.target.closest('button')) return;
      if (invaders) { event.preventDefault(); buzz(15); steer(4); }   // every touch fires, also a second finger while the first one steers
      if (plumber && id !== null) { event.preventDefault(); buzz(15); steer(4); return; }   // a second finger, anywhere, jumps while the first one steers
      if (id !== null) return;
      event.preventDefault(); id = event.pointerId; ctrl.setPointerCapture(id);
      ox = event.clientX; oy = event.clientY; cdir = null; cknob.style.transform = ''; if (plumber) { tDown = performance.now(); tMoved = false; pJumped = false; } if (tetris) { tx = ty = tLastY = 0; tx = event.clientX; ty = tLastY = event.clientY; tLastAt = performance.now(); tDown = tLastAt; tMoved = false; tVy = 0; showDial(); return; } if (pongSlide) { lastY = event.clientY; showDial(); return; }
      if (invaders) { lastX = event.clientX; showDial(); return; }
      base.style.left = ox + 'px'; base.style.top = oy + 'px'; base.hidden = false; buzz(8);
    });
    ctrl.addEventListener('pointermove', (event) => { if (event.pointerId === id) move(event); });
    const end = (event) => { if (event.pointerId !== id) return; if (tetris) { if (tVy > 1.1 && event.clientY - ty > 0) { buzz(20); steer(4); } else if (!tMoved && performance.now() - tDown < 350) { buzz(10); steer(0); } } if (pongSlide || (invaders && cdir !== null)) { steer(200 + Math.round((dialAngle + 120) / 240 * 100)); /* the final place once more, in case the last move was dropped */ } if (plumber) { if (!tMoved && performance.now() - tDown < 300) { buzz(15); steer(4); } steer(2); } id = null; base.hidden = true; };
    ctrl.addEventListener('pointerup', end); ctrl.addEventListener('pointercancel', end);
  }
  // A Bluetooth controller paired with the clock itself: status, Pair (a minute of listening) and Forget.
  const label = { off: 'The Bluetooth controller is off. Turning it on restarts the clock. It only uses memory (about 90 KB) while a controller is paired, and then everything except Home Assistant MQTT is switched off.', starting: 'Bluetooth is starting…', idle: 'Bluetooth is on but sleeping: it costs no memory until a controller is paired. Press Pair to start it (the clock restarts).', ready: 'No controller paired.', pairing: 'Switch your controller to pairing mode now…', searching: 'Paired. Waiting for the controller to be switched on.', connecting: 'Connecting…', connected: 'Controller connected.' };
  const status = document.querySelector('#pad-status'), pair = document.querySelector('#pad-pair'), forget = document.querySelector('#pad-forget'), power = document.querySelector('#pad-power');
  let btOn = false;
  let polling = 0;
  async function padState() {
    try {
      const r = await (await fetch('/api/gamepad')).json();
      status.textContent = (label[r.state] || '') + (r.state === 'connected' && r.name ? ' (' + r.name + ')' : '');
      btOn = r.enabled; power.textContent = btOn ? 'Turn Bluetooth off' : 'Turn Bluetooth on';
      pair.hidden = !btOn; forget.hidden = !r.bonded; pair.disabled = r.state === 'pairing' || r.state === 'starting';
    } catch (_) { status.textContent = ''; }
  }
  function watchPad() { if (!polling) { padState(); polling = setInterval(() => { if (play.hidden || document.hidden) return; padState(); }, 1500); } }
  if (status) {
    new MutationObserver(watchPad).observe(play, { attributes: true, attributeFilter: ['hidden'] });
    if (!play.hidden) watchPad();
    pair.addEventListener('click', async () => { try { await fetch('/api/gamepad/pair', { method: 'POST' }); } catch (_) { /* shown by the next status */ } padState(); });
    power.addEventListener('click', async () => {
      if (!confirm(btOn ? 'Turn Bluetooth off? The clock restarts.' : 'Turn Bluetooth on? The clock restarts. Once a controller is paired it uses about 90 KB of memory, and then WLED, Canvas, Animations, DLNA, notifications and telnet are switched off (Home Assistant MQTT stays). Updates restart the clock first.')) return;
      try { const r = await fetch('/api/gamepad/enable', { method: 'POST', body: new URLSearchParams({ on: btOn ? 0 : 1 }) }); if (!r.ok) throw new Error(await r.text()); message('Restarting…'); } catch (error) { message(error.message, true); }
    });
    forget.addEventListener('click', async () => { if (!confirm('Forget the paired controller?')) return; try { await fetch('/api/gamepad/forget', { method: 'POST' }); } catch (_) { /* shown by the next status */ } padState(); });
  }
  const keys = { ArrowUp: 0, ArrowRight: 1, ArrowDown: 2, ArrowLeft: 3, w: 0, d: 1, s: 2, a: 3, W: 0, D: 1, S: 2, A: 3 };
  document.addEventListener('keydown', (event) => {
    if (tetris && event.key === ' ' && !event.repeat && !play.hidden && !/^(INPUT|SELECT|TEXTAREA|BUTTON)$/.test(document.activeElement.tagName)) { event.preventDefault(); steer(4); return; }
    if ((invaders || plumber) && event.key === ' ' && !play.hidden && !/^(INPUT|SELECT|TEXTAREA|BUTTON)$/.test(document.activeElement.tagName)) { event.preventDefault(); steer(4); return; }
    if (play.hidden || (event.repeat && !(tetris && event.key !== 'ArrowUp' && event.key !== 'w' && event.key !== 'W')) || event.ctrlKey || event.metaKey || !(event.key in keys) || /^(INPUT|SELECT|TEXTAREA)$/.test(document.activeElement.tagName)) return;
    event.preventDefault(); steer(keys[event.key]);
  });
  // A game controller paired with this phone or computer (Bluetooth or USB): d-pad or left stick steers, Start gives him back to the clock.
  let last = null;
  setInterval(() => {
    if (play.hidden || document.hidden) return;
    const pads = navigator.getGamepads ? navigator.getGamepads() : [];
    for (const g of pads) {
      if (!g) continue;
      const on = (i) => g.buttons[i] && g.buttons[i].pressed, x = g.axes[0] || 0, y = g.axes[1] || 0;
      let dir = null;
      if (on(12) || y < -0.5) dir = 0; else if (on(15) || x > 0.5) dir = 1; else if (on(13) || y > 0.5) dir = 2; else if (on(14) || x < -0.5) dir = 3;
      else if (on(9)) dir = -1;
      if (dir !== null && dir !== last) steer(dir);
      last = dir;
      return;
    }
  }, 50);
})();

{  // Display > Calibrate colours: the lowest panel brightness that keeps this panel's colours right (POST /api/dim-colour floor=); brightness 1 then means that level
  const card = document.querySelector('#calibrate-card');
  if (card) {
    const q = selector => card.querySelector(selector);
    const level = q('#cal-level'), out = q('#cal-out'), start = q('#cal-start'), save = q('#cal-save'), cancel = q('#cal-cancel'), clear = q('#cal-clear'), run = q('#cal-run'), status = q('#cal-status'), map = q('#cal-map');
    let floorNow = 0, timer = 0, keep = 0;
    const post = (path, params) => fetch(path + '?' + new URLSearchParams(params), { method: 'POST' });
    const show = () => { const percent = +level.value, value = Math.round(percent * 2.55); out.textContent = percent + '% (' + value + '/255)'; map.textContent = 'After saving, brightness 1 means ' + percent + '% on the panel and 255 still means full brightness.'; return value; };
    const grid = () => post('/api/hue-test', { b: Math.max(1, show()), secs: 90, wide: 1, deep: 1 }).catch(() => {});
    const welcome = () => { const notice = document.querySelector('#welcome-cal'); if (notice) notice.hidden = !!floorNow || document.body.classList.contains('welcome-only'); };
    window.calWelcome = welcome;
    const refresh = async () => {
      try { floorNow = (await (await fetch('/api/dim-colour', { cache: 'no-store' })).json()).floor || 0; } catch (_) {}
      status.textContent = floorNow ? 'Calibrated: brightness 1 is ' + Math.round(floorNow / 2.55) + '% on the panel.' : "Not calibrated: brightness 1 is the panel's lowest step.";
      clear.hidden = !floorNow || !run.hidden; welcome();
    };
    const stop = () => { clearTimeout(timer); clearInterval(keep); run.hidden = save.hidden = cancel.hidden = true; start.hidden = false; post('/api/hue-test', { b: 0 }).catch(() => {}); };
    start.addEventListener('click', () => { level.value = floorNow ? Math.round(floorNow / 2.55) : 0; run.hidden = save.hidden = cancel.hidden = false; start.hidden = true; clear.hidden = true; grid(); clearInterval(keep); keep = setInterval(grid, 60000); });
    level.addEventListener('input', () => { show(); clearTimeout(timer); timer = setTimeout(grid, 250); });
    cancel.addEventListener('click', () => { stop(); refresh(); });
    save.addEventListener('click', async () => {
      const value = show();
      try { if (!(await post('/api/dim-colour', { floor: value })).ok) throw new Error('save'); } catch (_) { status.textContent = 'Could not save.'; return; }
      stop(); await refresh();
      const minimum = field('minimumBrightness');  // the old minimum would sit on top of the new floor
      if (minimum && +minimum.value > 1) { minimum.value = 1; minimum.dispatchEvent(new Event('input', { bubbles: true })); }
    });
    clear.addEventListener('click', async () => { try { await post('/api/dim-colour', { floor: 0 }); } catch (_) {} refresh(); });
    document.querySelector('#welcome-cal-button')?.addEventListener('click', () => { card.open = true; card.scrollIntoView({ behavior: 'smooth', block: 'center' }); start.click(); });
    refresh();
  }
}

{  // Display > Night mode brightness: the panel brightness in night mode (POST /api/dim-colour night=; previewed with POST /api/night-test)
  const level = document.querySelector('#nt-level'), out = document.querySelector('#nt-out');
  if (level) {
    let timer = 0;
    const post = (path, params) => fetch(path + '?' + new URLSearchParams(params), { method: 'POST' });
    const show = () => { out.textContent = level.value; return +level.value; };
    fetch('/api/dim-colour', { cache: 'no-store' }).then(r => r.json()).then(d => { level.value = d.nightOff ? 0 : (d.night || 31); show(); syncNums(); }).catch(() => {});
    level.addEventListener('input', () => { show(); clearTimeout(timer); timer = setTimeout(() => post('/api/night-test', { b: +level.value, secs: 90, off: 1 }).catch(() => {}), 250); });
    level.addEventListener('change', async () => {
      clearTimeout(timer);
      try { await post('/api/dim-colour', { night: show() }); } catch (_) { message('Could not save the night brightness.', true); }
      post('/api/night-test', { b: 0 }).catch(() => {});
    });
  }
}
