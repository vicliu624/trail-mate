// Regression checks for the review model, not native LVGL/evdev acceptance.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const Model = require('./review_model.js');
const output=path.resolve(__dirname,'../../docs/images/cardputerzero/aprs-review');
const catalog=JSON.parse(fs.readFileSync(path.join(output,'catalog.json'),'utf8'));
const m=new Model(catalog);
assert.equal(m.route,'contacts');
m.move(-1);assert.equal(m.peer,0);
m.move(1);assert.equal(m.shownPeer,1);m.move(1);m.move(1);assert.equal(m.shownPeer,2);
m.go('contact-info');m.back();assert.equal(m.route,'contacts');assert.equal(m.peer,2);
m.toggleMenu();m.menuFocus=1;m.activate();assert.deepEqual(m.visiblePeers,[0]);
m.move(1);assert.equal(m.shownPeer,0);
m.toggleMenu();m.back();assert.equal(m.menu,false);assert.equal(m.route,'contacts');
m.back();assert.equal(m.route,'home'); // Card back leaves Contacts.
m.go('settings');m.toggleMenu();m.menuFocus=8;m.activate();assert.equal(m.route,'aprs');
// Every new category and nested array editor is reachable from APRS.
const reached=new Set();
function walk(route){if(reached.has(route))return;reached.add(route);for(const i of catalog[route].items)if(i.target)walk(i.target);}
walk('aprs');
for(const key of Object.keys(catalog).filter(k=>!['settings','categories'].includes(k)))assert.ok(reached.has(key),`Unreachable: ${key}`);
for(const [route,p] of Object.entries(catalog)){
  for(let start=0;start<p.items.length;start+=4)assert.ok(fs.existsSync(path.join(output,`settings-${route}-${start/4}.png`)),`Missing capture ${route}/${start}`);
}
m.go('identity');m.focus=3;m.activate();assert.match(m.notice,/callsign/);assert.equal(m.value('radio_tx_permitted'),'OFF');
m.activate(1);assert.equal(m.save('TOOLONG7'),false);assert.ok(m.editor.error);m.back();assert.equal(m.value('local_station.callsign'),'');
m.activate(1);assert.equal(m.save('n0call'),true);assert.equal(m.value('local_station.callsign'),'N0CALL');assert.equal(m.focus,1);
m.activate(2);assert.equal(m.save('16'),false);assert.equal(m.save('7'),true);
m.activate(3);assert.equal(m.value('radio_tx_permitted'),'ON');
m.go('beacon');m.activate(0);assert.match(m.notice,/position/);assert.equal(m.value('beacon.automatic_enabled'),'OFF');
m.go('position');m.activate(0);assert.equal(m.save('Manual'),true);
m.go('manual');m.activate(1);assert.equal(m.save('91'),false);assert.equal(m.save('31.2'),true);
m.go('beacon');m.activate(0);assert.match(m.notice,/manual position/);assert.equal(m.value('beacon.automatic_enabled'),'OFF');
m.go('messages');m.activate(0);assert.equal(m.save('Internet'),false);m.back();
m.go('internet');for(let i=0;i<m.items.length;i++){m.activate(i);assert.equal(m.editor,null);assert.equal(m.value('internet.enabled'),'OFF / unavailable');}
m.go('beacon');m.focus=6;m.activate();assert.equal(m.route,'smart');m.back();assert.equal(m.route,'beacon');assert.equal(m.focus,6);
m.toggleMenu();m.back();assert.equal(m.focus,6);
m.go('symbols');m.activate(1);assert.equal(m.save('A>'),true);assert.equal(m.value('symbols[1]'),'A>');assert.equal(m.value('selected_symbol'),'1');
m.route='map';m.go('map-info');m.back();assert.equal(m.route,'map');
m.route='contacts';m.filter='All sources';m.toggleMenu();m.menuFocus=2;m.activate();m.save('hiker');assert.deepEqual(m.visiblePeers,[1]);
m.toggleMenu();m.menuFocus=2;m.activate();m.save('missing');assert.deepEqual(m.visiblePeers,[]);m.activate();assert.equal(m.route,'contacts');
console.log(`PASS: ${reached.size} APRS pages reachable; all captures exist; card boundaries/filter/search/back; category menu; editing/validation/cancel/focus; disabled Internet and TX gates.`);
