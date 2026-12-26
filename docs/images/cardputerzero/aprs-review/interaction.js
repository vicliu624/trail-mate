/* DOM overlay on native LVGL captures. Only this isolated review uses the model. */
let model = new AprsReviewModel(window.REVIEW_CATALOG);
const device = document.getElementById('device'), screen = document.getElementById('screen');
const overlay = document.getElementById('overlay');
const peers = ['N0CALL-7', 'Hiker 02', 'Base camp'];
function el(tag, text, cls, parent = overlay) {
  const node = document.createElement(tag); if (text != null) node.textContent = text;
  if (cls) node.className = cls; parent.appendChild(node); return node;
}
function hit(label, x, y, w, h, action) {
  const b = el('button', label, 'hit'); b.setAttribute('aria-label', label);
  Object.assign(b.style, { left:x+'px', top:y+'px', width:w+'px', height:h+'px' });
  b.onclick = () => { action(); render(); }; return b;
}
function showMenu() {
  const panel = el('div', null, 'modal menu');
  panel.setAttribute('role','menu');
  model.menuItems.forEach((label, i) => {
    const b = el('button', label, i === model.menuFocus ? 'selected' : '', panel);
    b.setAttribute('role', 'menuitem'); b.onclick = () => { model.menuFocus = i; model.activate(); render(); };
    b.onfocus=()=>{model.menuFocus=i;[...panel.children].forEach((n,k)=>n.classList.toggle('selected',k===i));};
  });
  panel.children[model.menuFocus]?.scrollIntoView({block:'nearest'});
}
function showEditor() {
  const ed = model.editor, item = ed.item, panel = el('div', null, 'modal');
  if(item.kind==='symbol'){panel.remove();showSymbolEditor();return;}
  panel.setAttribute('role', 'dialog'); panel.setAttribute('aria-label', item.label);
  el('h2', item.label, null, panel);
  let input, read;
  if (item.kind.startsWith('mask')) {
    const list = el('div', null, 'checklist', panel);
    item.options.forEach((option,i) => { const label=el('label', null, null,list); const check=el('input',null,null,label);check.type='checkbox';check.checked=!!(Number(item.value)&(1<<i)); label.append(' '+option); });
    read=()=>String([...list.querySelectorAll('input')].reduce((v,c,i)=>v|(c.checked?1<<i:0),0));
    input=list.querySelector('input');
  } else if (item.kind === 'choice' || item.kind === 'device') {
    input = el('select', null, null, panel);
    const options = item.kind === 'device' ? ['None', 'Sample K10 Pro ...A4:7C'] : item.options;
    for (const v of options) { const option=el('option',v,null,input);option.value=v; }
    input.value = item.value; read=()=>input.value;
  } else {
    input = el('input', null, null, panel); input.value=item.value; read=()=>input.value;
  }
  input?.setAttribute('aria-label', item.label);
  el('div', ed.error || 'Preview memory only', 'error', panel);
  const actions = el('div',null,'actions',panel);
  const save=el('button','Save',null,actions), cancel=el('button','Cancel',null,actions);
  save.onclick=()=>{const ok=model.save(read());render();if(ok)focusField();};
  cancel.onclick=()=>{model.back();render();focusField();};
  panel.onkeydown=e=>{
    if(e.key==='Escape'){e.preventDefault();e.stopPropagation();cancel.click();}
    else if(e.key==='Enter' && e.target.tagName==='INPUT' && e.target.type!=='checkbox'){e.preventDefault();save.click();}
    else if(e.key==='Tab'){const targets=[...panel.querySelectorAll('input,select,button')];const i=targets.indexOf(document.activeElement);e.preventDefault();targets[(i+(e.shiftKey?-1:1)+targets.length)%targets.length].focus();}
  };
  input?.focus();
}
function showSymbolEditor() {
  const ed=model.editor;overlay.replaceChildren();
  const table=ed.symbolTable||'primary',part=ed.symbolPage||0;
  screen.src=`symbols-${table}-${part}.png`;
  hit('Cancel symbol selection',4,2,32,20,()=>model.back());
  for(let j=0;j<4&&part*4+j<94;j++){
    const art=window.REVIEW_SYMBOLS[(table==='primary'?0:94)+part*4+j];
    hit(art.name,0,26+j*30,320,28,()=>{ed.picked=art;});
  }
  const foot=el('div',null,'foot');foot.style.width='320px';foot.style.padding='1px 3px';
  for(const [label,action] of [['Prev',()=>{ed.symbolPage=Math.max(0,part-1);}],['Next',()=>{ed.symbolPage=Math.min(23,part+1);}],['Table',()=>{ed.symbolTable=table==='primary'?'alternate':'primary';ed.symbolPage=0;}],['Cancel',()=>model.back()]]){
    const b=el('button',label,null,foot);b.style.cssText='height:21px;font:10px Arial;background:#faf0d8;border:1px solid #e7c98f;border-radius:4px;margin-right:4px';b.onclick=()=>{action();render();};
  }
  if(ed.picked){
    const art=ed.picked,p=el('div',null,'modal');p.setAttribute('role','dialog');p.setAttribute('aria-label','Symbol preview');
    el('h2',art.name,null,p);el('div',`Base: ${art.table}${art.code} / native 24 x 24 art`,'error',p);
    const choice=el('select',null,null,p);choice.setAttribute('aria-label','Symbol overlay');
    for(const v of ['',...'0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ']){const o=el('option',v||'No overlay',null,choice);o.value=v;}
    choice.disabled=art.table==='/';
    el('div',art.assigned?'Save updates the preview preset only.':'Unassigned: no invented artwork.','error',p);
    const actions=el('div',null,'actions',p),save=el('button','Save & use',null,actions),cancel=el('button','Back to symbols',null,actions);
    save.disabled=!art.assigned;save.onclick=()=>{model.save((art.table==='\\'&&choice.value?choice.value:art.table)+art.code);render();focusField();};
    cancel.onclick=()=>{ed.picked=null;render();};
  }
}
function focusField(){ overlay.querySelector(`[data-index="${model.focus}"]`)?.focus(); }
function render() {
  overlay.replaceChildren(); const route=model.route; let image='07-contacts';
  if(route==='contacts') image=['07-contacts','contacts-mt','contacts-mc'][model.shownPeer];
  else if(model.catalog[route]) image=`settings-${route}-${Math.floor(model.focus/4)}`;
  else if(route==='diagnostics') image='09-diagnostics';
  else if(route==='extensions') image='01-extensions';
  else if(route==='map') image='08-map';
  else if(route==='map-info') image='symbols-node-info';
  screen.src=image+'.png';
  if(model.catalog[route]) {
    const start=Math.floor(model.focus/4)*4;
    model.items.slice(start,start+4).forEach((item,j)=>{
      const i=start+j,b=el('button',null,'setting'+(i===model.focus?' focus':''));
      b.style.top=(26+j*30)+'px';b.dataset.index=i;
      el('span',item.label,null,b);
      const shown=item.kind.startsWith('mask')?(Number(item.value)===0?'None':item.options.filter((_,k)=>Number(item.value)&(1<<k)).join(', ')):(item.value||'Not configured');
      el('span',shown,null,b);b.setAttribute('aria-label',item.label);
      if(item.kind==='symbol'){
        const value=item.value,code=value.charCodeAt(1),table=value[0];
        const index=value==='YY'?188:(table==='/'?0:94)+code-33;
        const icon=el('img',null,null,b);icon.src=`symbol-icons/${index}.png`;icon.alt='';icon.style.cssText='position:absolute;left:5px;top:1px;width:24px;height:24px;image-rendering:pixelated';
        b.firstElementChild.style.marginLeft='30px';b.firstElementChild.style.width='125px';
      }
      b.onfocus=()=>{model.focus=i;overlay.querySelectorAll('.setting').forEach(n=>n.classList.toggle('focus',Number(n.dataset.index)===i));};
      b.onclick=()=>{model.activate(i);render();};
    });
    el('div', `${model.focus+1}/${model.items.length}  Up/Down: scroll  Enter: edit`,'foot');
  } else if(route==='contacts') {
    if(model.visiblePeers.length) hit('Contact actions',3,27,314,116,()=>model.activate());
    else el('div','No matches','body');
    const count=el('div',`${model.visiblePeers.length?model.peer+1:0} / ${model.visiblePeers.length}`,'');
    Object.assign(count.style,{position:'absolute',top:'129px',left:'7px',width:'305px',height:'11px',textAlign:'center',background:'#fffcf5',font:'10px Arial'});
    const prev=hit('Previous card',0,146,48,24,()=>model.move(-1));prev.disabled=model.peer===0;
    const next=hit('Next card',51,146,48,24,()=>model.move(1));next.disabled=model.peer>=model.visiblePeers.length-1;
    const info=hit('Contact info',102,146,48,24,()=>model.go('contact-info'));info.disabled=!model.visiblePeers.length;
  } else if(route==='map') {
    hit('Selected APRS node info',224,149,34,20,()=>model.go('map-info'));
  } else if(route==='map-info') {
    // Native node-info capture; callsign is deliberately absent from Map.
  } else if(['contact-info','contact-actions','home'].includes(route)) {
    screen.src='07-contacts.png';
    el('div',route==='home'?'Trail Mate':peers[model.shownPeer],'top');
    const body=el('div',null,'body');
    if(route==='home') ['Contacts','Settings','Extensions'].forEach(label=>{const b=el('button',label,null,body);b.onclick=()=>{model.go(label.toLowerCase());render();};});
    else if(route==='contact-info') {
      ['Protocol: '+['APRS','Meshtastic','MeshCore'][model.shownPeer], 'Identity: '+peers[model.shownPeer], 'Position unknown', 'No distance without a local fix', 'APRS transport: UV-K10 Pro (sample)'].slice(0,model.shownPeer===0?5:4).forEach(s=>el('p',s,null,body));
    } else ['Message','Info','Cancel'].forEach(label=>{const b=el('button',label,null,body);b.onclick=()=>{if(label==='Info')model.go('contact-info');else if(label==='Cancel')model.back();else model.notice='Message action preview: RF TX remains disabled.';render();};});
  } else if(route==='extensions') hit('UV-K10 Pro adapter',0,59,320,52,()=>model.go('radio'));
  hit('Back',4,2,32,20,()=>model.back());
  hit('Menu',260,149,55,19,()=>model.toggleMenu());
  if(model.menu) showMenu();
  if(model.editor) showEditor();
  document.getElementById('notice').textContent=model.notice||model.catalog[route]?.note||'';
  document.getElementById('state').textContent=`Route: ${route} | Focus: ${model.focus} | Source filter: ${model.filter}\nPeer: ${peers[model.shownPeer]} | History: ${model.history.map(h=>h.route).join(' > ')||'(root)'}\nScope: in-memory review only. No Bluetooth, RF, disk settings or product routing.`;
}
device.addEventListener('keydown',e=>{
  if(model.editor?.item.kind==='symbol'){
    const ed=model.editor;
    if(e.key==='Escape'){e.preventDefault();if(ed.picked)ed.picked=null;else model.back();render();device.focus();}
    else if(!ed.picked&&['ArrowDown','ArrowUp'].includes(e.key)){e.preventDefault();ed.symbolFocus=Math.max(0,Math.min(93,(ed.symbolFocus||0)+(e.key==='ArrowDown'?1:-1)));ed.symbolPage=Math.floor(ed.symbolFocus/4);render();device.focus();}
    else if(!ed.picked&&e.key.toLowerCase()==='m'){e.preventDefault();ed.symbolTable=ed.symbolTable==='alternate'?'primary':'alternate';ed.symbolPage=ed.symbolFocus=0;render();device.focus();}
    else if(!ed.picked&&e.key==='Enter'&&e.target===device){e.preventDefault();ed.picked=window.REVIEW_SYMBOLS[(ed.symbolTable==='alternate'?94:0)+(ed.symbolFocus||0)];render();device.focus();}
    return;
  }
  if(model.editor) return;
  if(['ArrowDown','ArrowRight','ArrowUp','ArrowLeft'].includes(e.key)) {e.preventDefault();model.move(['ArrowDown','ArrowRight'].includes(e.key)?1:-1);render();device.focus();}
  else if(e.key==='Escape'||e.key==='Backspace'){e.preventDefault();model.back();render();device.focus();}
  else if(e.key.toLowerCase()==='m'){e.preventDefault();model.toggleMenu();render();device.focus();}
  else if(e.key==='Enter'&& (e.target===device || model.menu)){e.preventDefault();model.activate();render();if(!model.editor)device.focus();}
});
for(const name of ['contacts','map','settings','aprs','extensions']) document.getElementById(name).onclick=()=>{model=new AprsReviewModel(window.REVIEW_CATALOG);model.route=name;render();device.focus();};
document.getElementById('reset').onclick=()=>{model=new AprsReviewModel(window.REVIEW_CATALOG);render();device.focus();};
render();
