// Included in the S3 settings page only.
function updateRotationSensor(settings, rows) {
  const selector = field('rotation');
  const available = settings.rotationSensor === true;
  let option = selector.querySelector('option[value="4"]');
  if (!option && (available || settings.rotation === 4)) {
    option = new Option('Automatic', 4);
    selector.add(option);
  }
  const label = available ? 'Automatic' : 'Automatic (sensor unavailable)';
  if (option && option.textContent !== label) option.textContent = label;
  let hint = document.querySelector('#rot-sensor');
  if (!hint) {
    hint = document.createElement('p');
    hint.id = 'rot-sensor';
    hint.className = 'hint';
    hint.setAttribute('role', 'status');
    selector.after(hint);
  }
  const text = available ? '' : settings.rotationSensorPending ? 'Checking the motion sensor. Calibration will appear when it is ready.' : 'Motion sensor not detected. Calibration is unavailable. The clock will keep checking.';
  if (hint.textContent !== text) hint.textContent = text;
  hint.hidden = available;
  if (available && !document.querySelector('#rot-cal')) initRotation(rows);
}

// The calibration session belongs to this tab.
function initRotation(rows) {
  const selector = field('rotation'), square = rows === 64;
  const box = document.createElement('div');
  box.id = 'rot-cal';
  box.style.marginTop = '10px';
  selector.after(box);
  const launch = Object.assign(document.createElement('button'), { type: 'button', textContent: 'Calibrate', className: 'secondary' });
  box.append(launch);
  const dialog = document.createElement('dialog');
  dialog.className = 'rotation-dialog';
  dialog.setAttribute('aria-labelledby', 'rotation-heading');
  dialog.innerHTML = `<style>
    .rotation-dialog{width:min(620px,calc(100% - 24px));max-width:620px;max-height:calc(100% - 24px);padding:clamp(20px,5vw,36px)}
    .rotation-dialog h2{font-size:clamp(25px,6vw,36px);line-height:1.15;letter-spacing:-.7px;margin:12px 0;color:#0e1a20}
    .rotation-dialog .rot-step{font-size:13px;font-weight:750;color:#28647a;text-transform:uppercase;letter-spacing:.08em}
    .rotation-dialog .rot-detail{font-size:16px;line-height:1.5;color:#243942;margin:12px 0}
    .rotation-dialog .rot-status{font-size:16px;font-weight:700;color:#174b5c;background:#e6f5fb;border-radius:10px;padding:12px;margin:14px 0}
    .rotation-dialog .rot-progress{display:flex;flex-wrap:wrap;gap:6px;margin:14px 0}
    .rotation-dialog .rot-progress span{border-radius:8px;background:#edf2f4;color:#354b55;padding:7px 10px;font-size:13px;font-weight:650}
    .rotation-dialog .rot-progress .current{background:#053e52;color:white}.rotation-dialog .rot-progress .done{background:#d6f1e2;color:#125a39}
    .rotation-dialog .rot-error{font-size:15px;color:#a42e1e}.rotation-dialog .dialog-actions{flex-wrap:wrap;justify-content:flex-start}
    .rotation-dialog .dialog-actions button,.rotation-dialog .rot-pod button{font-size:15px;padding:13px 16px}.rotation-dialog .rot-pod-buttons{display:flex;flex-wrap:wrap;gap:8px}.rotation-dialog .rot-pod button.selected{background:#053e52;color:white}.rotation-dialog .rot-help{font-size:13px;color:#52666e}
  </style>
  <div class="rot-step"></div><h2 id="rotation-heading" aria-live="polite"></h2>
  <p class="rot-detail"></p><div class="rot-progress" aria-label="Positions checked"></div>
  <p class="rot-status" aria-live="polite"></p><p class="rot-error" role="alert"></p>
  <div class="rot-pod" hidden><p>Where is the button pod while you face the upright clock?</p>
    <div class="rot-pod-buttons"><button type="button" class="secondary" data-side="0">Top</button><button type="button" class="secondary" data-side="1">Right</button><button type="button" class="secondary" data-side="2">Bottom</button><button type="button" class="secondary" data-side="3">Left</button></div>
    <p><button type="button" class="secondary rot-skip">Skip buttons</button> Keep the current button mapping.</p>
  </div>
  <div class="dialog-actions"><button type="button" class="rot-next"></button><button type="button" class="secondary rot-turn"></button><button type="button" class="secondary rot-cancel">Cancel</button></div>
  <p class="rot-help rot-reading"></p><p class="rot-help">Nothing is saved until you confirm the final position.</p>`;
  document.body.append(dialog);
  const stepLabel = dialog.querySelector('.rot-step'), heading = dialog.querySelector('h2'), detail = dialog.querySelector('.rot-detail');
  const reading = dialog.querySelector('.rot-reading');
  const progress = dialog.querySelector('.rot-progress'), info = dialog.querySelector('.rot-status'), error = dialog.querySelector('.rot-error');
  const next = dialog.querySelector('.rot-next'), turn = dialog.querySelector('.rot-turn'), cancel = dialog.querySelector('.rot-cancel');
  const pod = dialog.querySelector('.rot-pod'), sides = [...pod.querySelectorAll('[data-side]')], skip = dialog.querySelector('.rot-skip');
  let session = '', stage = 0, wanted = 0, timer, serial = 0, selectedSide = -1;
  const poses = { 1: 'Top', 2: 'Right', 4: 'Bottom', 8: 'Left' };
  const names = square ? [2, 4, 8, 1] : [4, 1];
  const setText = (node, value) => { if (node.textContent !== value) node.textContent = value; };
  function show(data) {
    stage = data?.stage || 0;
    session = data?.session || '';
    wanted = data?.wanted || 0;
    selectedSide = data?.podSide ?? -1;
    pod.hidden = stage !== 4;
    sides.forEach(button => button.classList.toggle('selected', Number(button.dataset.side) === selectedSide));
    box.hidden = selector.value !== '4';
    turn.hidden = !stage || stage === 4 || (stage === 2 && !square);
    setText(turn, stage === 1 ? 'Turn arrow ' + (square ? '90°' : '180°') : 'Arrow points down — flip 180°');
    setText(next, ['Start', 'Arrow points up', 'Start live preview', wanted === 1 ? 'Arrow points up — save' : 'Arrow points up — confirm', 'Continue'][stage]);
    setText(stepLabel, stage ? 'Step ' + (stage === 4 ? 1 : stage) + ' of 3' : 'Display calibration');
    const target = {1:'Put the pink edge at the top', 2:'Turn the pink edge to the right', 4:'Turn the pink edge to the bottom', 8:'Turn the pink edge to the left'};
    setText(heading, ['', 'Set the arrow upright', 'Turn the clock clockwise', target[wanted] || 'Live preview', 'Locate the buttons'][stage]);
    setText(detail, [
      'Starting calibration…',
      'Face the clock and stand it upright. Use Turn arrow until the blue arrow points up and the yellow bar is below it. Hold still, then press Arrow points up.',
      'Face the clock and turn it 90° clockwise, so the pink edge moves to the right. Hold it there. ' + (square ? 'If the arrow points down, flip it once. When it points up, press Start live preview.' : 'The arrow stays sideways on this panel. Press Start live preview.'),
      'Keep the screen vertical and hold it still. If the blue arrow points up with the yellow bar below, press ' + (wanted === 1 ? 'Arrow points up — save.' : 'Arrow points up — confirm.') + ' If it points down, flip it and recheck the requested positions.',
      selectedSide > 3 ? 'Choose the side where the buttons are.' : selectedSide % 2 ? 'Release both physical buttons. Press and hold the upper button briefly, then release it.' : 'Release both physical buttons. Press and hold the left button briefly, then release it.'
    ][stage]);
    if (stage === 3) {
      const markup = names.map(bit => `<span class="${bit === wanted ? 'current' : data.seen & bit ? 'done' : ''}">${data.seen & bit ? '✓ ' : ''}${poses[bit]}</span>`).join('');
      if (progress.innerHTML !== markup) progress.innerHTML = markup;
    } else if (progress.innerHTML) progress.innerHTML = '';
    const ready = stage && data.ready && (stage !== 3 || data.pose === wanted);
    setText(info, stage === 4 ? (selectedSide > 3 ? 'Choose a side' : data.podLearned ? 'Button recognised — release it and press Continue' : 'Waiting for the button') : !stage ? 'Connecting…' : !data.sensor ? 'Waiting for sensor' : ready ? (stage === 2 && !square ? 'Steady — start live preview' : 'Steady — check the arrow and continue') : stage === 3 && data.sensor === 2 && data.pose !== wanted ? 'Move the pink edge to the requested position' : 'Hold still');
    setText(reading, stage && data.sensor ? 'Picture ' + data.display + '° · X/Y/Z (mg) ' + data.xyz.join(', ') : '');
    next.disabled = !stage || !ready || (stage === 4 && !data.podLearned);
    sides.forEach(button => { button.disabled = stage !== 4; });
    skip.disabled = stage !== 4 || !ready;
    turn.disabled = !stage || (stage === 3 && !ready);
    cancel.disabled = false;
  }
  function post(step, keepalive = false) {
    const body = new URLSearchParams({ step, session });
    if (step === 'pod') body.set('side', selectedSide);
    if (['confirm', 'flip', 'save'].includes(step)) body.set('pose', wanted);
    return fetch('/api/rotate-calibrate', { method: 'POST', body, keepalive });
  }
  function leave() {
    clearTimeout(timer);
    ++serial;
    if (session) post('cancel', true).catch(() => {});
    show();
    if (dialog.open) { dialog.close(); launch.focus(); }
  }
  async function send(step) {
    const id = ++serial;
    clearTimeout(timer);
    if (step !== 'status') {
      next.disabled = turn.disabled = cancel.disabled = true;
      sides.forEach(button => { button.disabled = true; });
      skip.disabled = true;
      setText(error, '');
    }
    try {
      const r = await post(step);
      const text = await r.text();
      if (id !== serial) return;
      if (r.status === 422) {
        setText(error, text);
        cancel.disabled = false;
        sides.forEach(button => { button.disabled = false; });
        skip.disabled = false;
      } else if (!r.ok) {
        leave();
        message(text || 'Calibration unavailable.', true);
      } else if (r.status === 204) {
        show();
        dialog.close();
        launch.focus();
        if (step === 'save') message('Calibration saved.');
      } else {
        const data = JSON.parse(text);
        if (!data.session || (session && data.session !== session)) throw new Error();
        show(data);
      }
    } catch {
      if (id !== serial) return;
      leave();
      message(step === 'save' ? 'Connection lost. Could not confirm the save.' : 'Connection lost. Preview stops within 15 seconds.', true);
    }
    if (session) timer = setTimeout(() => send('status'), 800);
  }
  launch.onclick = () => { setText(error, ''); show(); dialog.showModal(); send('begin'); };
  next.onclick = () => send(['begin', 'first', 'preview', wanted === 1 ? 'save' : 'confirm', 'pod-confirm'][stage]);
  sides.forEach(button => { button.onclick = () => { selectedSide = Number(button.dataset.side); send('pod'); }; });
  skip.onclick = () => send('pod-skip');
  turn.onclick = () => send(stage === 3 ? 'flip' : 'turn');
  cancel.onclick = () => send('cancel');
  dialog.addEventListener('cancel', event => { event.preventDefault(); if (!cancel.disabled) send('cancel'); });
  selector.addEventListener('change', leave);
  selector.addEventListener('rotationstatus', () => { box.hidden = selector.value !== '4'; });
  window.addEventListener('pagehide', leave);
  setTimeout(() => show());
}
