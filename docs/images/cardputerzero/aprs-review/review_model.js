/* Review-only in-memory interaction model. No persistence and no radio API. */
class AprsReviewModel {
  constructor(catalog) {
    this.catalog = JSON.parse(JSON.stringify(catalog));
    this.route = 'contacts'; this.focus = 0; this.peer = 0;
    this.history = []; this.menu = false; this.menuFocus = 0;
    this.editor = null; this.notice = ''; this.filter = 'All sources';
  }
  get items() { return this.catalog[this.route]?.items || []; }
  get visiblePeers() {
    if (this.filter === 'APRS only') return [0];
    if (this.filter.startsWith('Search: ')) return ['N0CALL-7','Hiker 02','Base camp'].map((n,i)=>[n,i]).filter(([n])=>n.toLowerCase().includes(this.filter.slice(8).toLowerCase())).map(([,i])=>i);
    return [0,1,2];
  }
  get shownPeer() { return this.visiblePeers[this.peer] ?? 0; }
  get menuItems() {
    return this.route === 'contacts'
      ? ['All sources', 'APRS only', 'Search', 'Settings', 'Close']
      : ['Profile', 'Mesh', 'Radio', 'Wi-Fi', 'Reticulum', 'Location', 'Device', 'Maintenance', 'APRS', 'Close'];
  }
  go(route, focus = 0) {
    this.history.push({ route: this.route, focus: this.focus });
    this.route = route; this.focus = focus; this.menu = false; this.notice = '';
  }
  back() {
    if (this.editor) { this.editor = null; return; }
    if (this.menu) { this.menu = false; return; }
    const previous = this.history.pop();
    if (previous) { this.route = previous.route; this.focus = previous.focus; }
    else { this.route = 'home'; this.focus = 0; }
    this.notice = '';
  }
  move(delta) {
    if (this.menu) this.menuFocus = Math.max(0, Math.min(this.menuItems.length - 1, this.menuFocus + delta));
    else if (this.route === 'contacts') this.peer = Math.max(0, Math.min(this.visiblePeers.length - 1, this.peer + delta));
    else this.focus = Math.max(0, Math.min(this.items.length - 1, this.focus + delta));
  }
  toggleMenu() { if (!this.editor) { this.menu = !this.menu; this.menuFocus = this.route === 'contacts' ? 0 : 8; } }
  value(key) { for (const p of Object.values(this.catalog)) for (const i of p.items) if (i.key === key) return i.value; return ''; }
  enableError(item) {
    if (item.kind === 'tx' || item.kind === 'auto') {
      if (!this.value('local_station.callsign')) return 'Configure callsign before TX.';
      if (item.kind === 'auto' && this.value('radio_tx_permitted') !== 'ON') return 'Enable RF transmit first.';
      if (item.kind === 'auto' && this.value('position.source') === 'None') return 'Select a valid position source.';
      if (item.kind === 'auto' && this.value('position.source') === 'Manual' && this.value('position.manual.configured') !== 'ON') return 'Configure the manual position first.';
      if (item.kind === 'auto' && this.value('position.source') === 'Saved' && this.value(`position.saved[${this.value('position.saved_slot')}].location.configured`) !== 'ON') return 'Configure the saved position first.';
      if (item.kind === 'auto' && this.value('position.source') === 'Local GNSS') return 'No fresh GNSS fix in this preview.';
    }
    return '';
  }
  activate(index = this.focus) {
    if (this.menu) {
      const item = this.menuItems[this.menuFocus];
      this.menu = false;
      if (item === 'Close') return;
      if (this.route === 'contacts') {
        if (item === 'Settings') this.go('settings');
        else if (item === 'Search') this.editor = { item: { kind: 'search', label: 'Search contacts', value: '' } };
        else { this.filter = item; this.peer = 0; }
      } else if (item === 'APRS') this.go('aprs');
      else this.notice = 'Existing category unchanged: ' + item;
      return;
    }
    this.focus = index;
    if (this.route === 'contacts') { if (this.visiblePeers.length) this.go('contact-actions'); return; }
    const item = this.items[index];
    if (!item) return;
    this.notice = '';
    if (item.target) { this.go(item.target); return; }
    if (item.locked || item.kind === 'info') { this.notice = item.locked ? 'Unavailable in radio-only delivery.' : 'Read-only information.'; return; }
    if (['toggle', 'tx', 'auto'].includes(item.kind)) {
      const error = item.value === 'OFF' ? this.enableError(item) : '';
      if (error) { this.notice = error; return; }
      item.value = item.value === 'ON' ? 'OFF' : 'ON';
      this.notice = 'Applied in preview memory only.'; return;
    }
    if (item.kind === 'diagnostics') { this.go('diagnostics'); return; }
    if (item.kind === 'connect') { this.notice = 'Preview only: no Bluetooth connection.'; return; }
    this.editor = { item, draft: item.value, error: '' };
  }
  validate(item, value) {
    const bytes = new TextEncoder().encode(value).length;
    const n = Number(value);
    if (['callsign', 'station', 'group', 'bulletin'].includes(item.kind)) value = value.toUpperCase();
    if (item.kind === 'callsign' && value && !/^[A-Z0-9]{1,6}$/.test(value)) return 'Use 1-6 letters/digits, no SSID.';
    if (item.kind === 'station' && value && !/^[A-Z0-9]{1,6}(-([0-9]|1[0-5]))?$/.test(value)) return 'Use CALL or CALL-SSID (0-15).';
    if (item.kind === 'symbol' && (bytes !== 2 || !/^[\x21-\x7e]{2}$/.test(value))) return 'Use two ASCII table/code bytes.';
    const limits = { status: 60, name: 16, group: 9, bulletin: 5 };
    if (limits[item.kind] && bytes > limits[item.kind]) return `Maximum ${limits[item.kind]} bytes.`;
    if (['group', 'bulletin', 'status'].includes(item.kind) && !/^[\x20-\x7e]*$/.test(value)) return 'Use printable ASCII.';
    if (['number', 'latitude', 'longitude', 'attempts'].includes(item.kind) && (!value.trim() || !Number.isFinite(n))) return 'Enter a finite number.';
    if (item.kind === 'latitude' && Math.abs(n) > 90) return 'Latitude must be -90 to 90.';
    if (item.kind === 'longitude' && Math.abs(n) > 180) return 'Longitude must be -180 to 180.';
    if (item.key === 'local_station.ssid' && (!Number.isInteger(n) || n < 0 || n > 15)) return 'SSID must be 0-15.';
    if (item.kind === 'attempts' && (!Number.isInteger(n) || n < 1 || n > 255)) return 'Use 1-255 attempts.';
    if (item.key?.endsWith('route') && value !== 'Radio') return 'Internet route unavailable.';
    return '';
  }
  save(value) {
    if (!this.editor) return false;
    const item = this.editor.item;
    const error = this.validate(item, value);
    if (error) { this.editor.error = error; return false; }
    if (item.kind === 'search') { this.filter = value ? 'Search: ' + value : 'All sources'; this.peer = 0; }
    else item.value = ['callsign', 'station', 'group', 'bulletin'].includes(item.kind) ? value.toUpperCase() : value;
    if(item.kind==='symbol') {
      for(const p of Object.values(this.catalog)) for(const row of p.items)
        if(row.key==='selected_symbol') row.value=item.key.match(/\[(\d+)\]/)[1];
    }
    this.editor = null; this.notice = 'Applied in preview memory only.';
    return true;
  }
}
if (typeof module !== 'undefined') module.exports = AprsReviewModel;
else window.AprsReviewModel = AprsReviewModel;
