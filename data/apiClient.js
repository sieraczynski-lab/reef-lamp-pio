// Abstrakcja warstwy komunikacji: tryb 'device' (lokalne endpointy HTTP)
// oraz tryb 'ha' (Home Assistant REST API). Tryb wybierany dynamicznie.

class ApiClient {
  constructor() {
    // Automatyczne wykrywanie trybu: w środowisku lokalnym używamy trybu testowego
    this.mode = window.location.hostname === 'localhost' ? 'test' : 'device'; // 'device' | 'ha' | 'test'
    this.ha = {
      baseUrl: '',
      token: '',
      nodeSlug: '' // np. oswietlenie_abcd12 (używane w nazwach usług esphome.<nodeSlug>_<service>)
    };
    this.deviceToken = '';
  }

  setMode(mode) {
    if (mode !== 'device' && mode !== 'ha') throw new Error('Invalid mode');
    this.mode = mode;
  }

  setHAConfig({ baseUrl, token, nodeSlug }) {
    this.ha.baseUrl = baseUrl?.replace(/\/$/, '') || '';
    this.ha.token = token || '';
    this.ha.nodeSlug = nodeSlug || '';
  }

  // --- Wspólne pomocnicze ---
  async _fetchDevice(path, options = {}) {
    // Dołóż nagłówek X-Api-Token jeśli mamy ustawiony token urządzenia
    const headers = new Headers(options.headers || {});
    // preferuj token z pamięci jeśli jest ustawiony
    // try {
    //   const stored = localStorage.getItem('deviceToken');
    //   if (!this.deviceToken && stored) this.deviceToken = stored;
    // } catch {}
    //    if (this.deviceToken) headers.set('X-Api-Token', this.deviceToken);
    const resp = await fetch(path, { ...options, headers });
    if (!resp.ok) throw new Error(`${options.method || 'GET'} ${path} failed: ${resp.status}`);
    const ct = resp.headers.get('content-type') || '';
    if (ct.includes('application/json')) return resp.json();
    return resp.text();
  }

  async _callHAService(domain, service, data = {}) {
    if (!this.ha.baseUrl || !this.ha.token) throw new Error('HA config missing');
    const url = `${this.ha.baseUrl}/api/services/${domain}/${service}`;
    const resp = await fetch(url, {
      method: 'POST',
      headers: {
        'Content-Type': 'application/json',
        'Authorization': `Bearer ${this.ha.token}`
      },
      body: JSON.stringify(data)
    });
    if (!resp.ok) throw new Error(`HA service ${domain}/${service} failed: ${resp.status}`);
    try { return await resp.json(); } catch { return null; }
  }

  // Dane testowe do użycia w trybie offline
  _getTestData() {
    return {
      channels: [
        { id: 1, name: "Biały", wavelength: null, brightness: 75, timeOn: "08:00", timeOff: "20:00", transition: 30 },
        { id: 2, name: "Royal Blue", wavelength: "450-455nm", brightness: 85, timeOn: "08:00", timeOff: "20:00", transition: 30 },
        { id: 3, name: "Cyan", wavelength: "470-475nm", brightness: 80, timeOn: "08:30", timeOff: "19:30", transition: 30 },
        { id: 4, name: "Blue", wavelength: "460-465nm", brightness: 70, timeOn: "09:00", timeOff: "19:00", transition: 30 },
        { id: 5, name: "Deep Red", wavelength: "730nm", brightness: 60, timeOn: "09:30", timeOff: "18:30", transition: 30 },
        { id: 6, name: "Violet", wavelength: "420nm", brightness: 65, timeOn: "10:00", timeOff: "18:00", transition: 30 },
        { id: 7, name: "Green", wavelength: "520-525nm", brightness: 50, timeOn: "10:30", timeOff: "17:30", transition: 30 },
        { id: 8, name: "Purple", wavelength: "400-410nm", brightness: 55, timeOn: "11:00", timeOff: "17:00", transition: 30 },
        { id: 9, name: "Red", wavelength: "620-630nm", brightness: 45, timeOn: "11:30", timeOff: "16:30", transition: 30 },
        { id: 10, name: "Amber", wavelength: "590nm", brightness: 40, timeOn: "12:00", timeOff: "16:00", transition: 30 },
        { id: 11, name: "UV", wavelength: "395-400nm", brightness: 35, timeOn: "12:30", timeOff: "15:30", transition: 30 }
      ],
      groups: [
        { id: 1, name: "Wszystkie", channels: [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11], brightness: 100, timeOn: "08:00", timeOff: "20:00", transition: 30 },
        { id: 2, name: "Niebieskie", channels: [2, 3, 4], brightness: 85, timeOn: "08:30", timeOff: "19:30", transition: 30 },
        { id: 3, name: "Czerwone", channels: [5, 9], brightness: 60, timeOn: "09:00", timeOff: "19:00", transition: 30 }
      ],
      fan: {
        currentTemp: 25.5,
        isOn: false,
        tempThreshold: 35,
        mode: 'on_off'
      },
      coverFan: {
        speed: 50,
        cycleEnabled: false,
        onMinutes: 5,
        offMinutes: 5,
        cyclePhase: 1,
        cycleRemaining: -1
      },
      settings: {
        deviceName: "Reef Light Controller",
        wifiSSID: "WiFi-Network",
        wifiPassword: "********",
        timeZone: "Europe/Warsaw",
        latitude: 52.23,
        longitude: 21.01
      }
    };
  }

  // --- Odczyty ---
  async getStates() {
    // W trybie testowym zwracamy dane testowe
    if (this.mode === 'test' || window.location.hostname === 'localhost') {
      const testData = this._getTestData();
      return testData.channels.map(ch => ({
        id: `channel_${ch.id}`,
        state: ch.brightness > 0 ? 'ON' : 'OFF',
        brightness: ch.brightness / 100
      }));
    }
    if (this.mode === 'device') {
      // oczekuje JSON array jak w api.yaml serwisie 'states'
      return this._fetchDevice('/api/states');
    } else {
      // W trybie HA brak prostego odczytu – zwracamy pustą tablicę.
      // (Można dodać czujniki w HA i tu czytać /api/states?filter= – poza zakresem na teraz)
      return [];
    }
  }

  async getSchedule() {
    if (this.mode === 'device') {
      return this._fetchDevice('/api/schedule');
    } else {
      return [];
    }
  }

  async getGroups() {
    if (this.mode === 'test' || window.location.hostname === 'localhost') {
      return this._getTestData().groups;
    }
    if (this.mode === 'device') {
      return this._fetchDevice('/api/groups');
    } else {
      // W trybie HA: można później dodać zapis w helperach HA, na teraz pusta lista
      return [];
    }
  }

  async getEnergyStatus() {
    if (this.mode === 'device') {
      return this._fetchDevice('/api/energy_status');
    } else {
      return { power_w: 0, energy_wh_total: 0, energy_wh_daily: 0, energy_kwh_total: 0 };
    }
  }

  async getFanConfig() {
    if (this.mode === 'test' || window.location.hostname === 'localhost') {
      const fanData = this._getTestData().fan;
      return {
        temp_threshold: fanData.tempThreshold,
        current_state: fanData.isOn ? 1 : 0,
        mode: fanData.mode
      };
    }
    if (this.mode === 'device') {
      return this._fetchDevice('/api/fan_config');
    } else {
      return { temp_threshold: 35, current_state: 0, mode: 'on_off' };
    }
  }

  async getFanState() {
    if (this.mode === 'test' || window.location.hostname === 'localhost') {
      const fanData = this._getTestData().fan;
      return {
        temperature: fanData.currentTemp,
        is_on: fanData.isOn,
        state: fanData.isOn ? 1 : 0
      };
    }
    if (this.mode === 'device') {
      return this._fetchDevice('/api/fan_state');
    } else {
      return { temperature: 0, is_on: false, state: 0 };
    }
  }

  async getTemperature() {
    if (this.mode === 'device') {
      return this._fetchDevice('/api/temperature');
    } else {
      return { temperature: 0 };
    }
  }

  // --- Zapisy kanałów ---
  async setChannelBrightness(channel, brightness, transition = 0) {
    if (this.mode === 'device') {
      const sanitizedTransition = Math.max(0, Number(transition) || 0);
      const url = `/api/set_channel?ch=${encodeURIComponent(Number(channel))}&b=${encodeURIComponent(Number(brightness) / 100)}&t=${encodeURIComponent(sanitizedTransition)}`;
      return this._fetchDevice(url);
    } else {
      // HA: wywołaj usługę esphome.<nodeSlug>_set_channel_<n>
      if (!this.ha.nodeSlug) throw new Error('HA nodeSlug missing');
      const service = `${this.ha.nodeSlug}_set_channel_${Number(channel)}`;
      return this._callHAService('esphome', service, { brightness: Number(brightness) / 100, transition: Math.max(0, Number(transition) || 0) });
    }
  }

  async setChannelTimes(channel, onHours, onMinutes, offHours, offMinutes, transitionMinutes) {
    const payload = {
      channel: Number(channel),
      auto_on_hours: Number(onHours),
      auto_on_minutes: Number(onMinutes),
      auto_off_hours: Number(offHours),
      auto_off_minutes: Number(offMinutes),
      transition_minutes: Number(transitionMinutes)
    };
    if (this.mode === 'device') {
      const q = `ch=${payload.channel}&on_h=${payload.auto_on_hours}&on_m=${payload.auto_on_minutes}&off_h=${payload.auto_off_hours}&off_m=${payload.auto_off_minutes}&tr=${payload.transition_minutes}`;
      return this._fetchDevice(`/api/set_channel_times?${q}`);
    } else {
      if (!this.ha.nodeSlug) throw new Error('HA nodeSlug missing');
      const service = `${this.ha.nodeSlug}_set_channel_times`;
      return this._callHAService('esphome', service, payload);
    }
  }

  // --- Kontrole globalne ---
  async setAllOn() {
    if (this.mode === 'device') {
      return this._fetchDevice('/api/all_on');
    } else {
      return null;
    }
  }

  async setAllOff() {
    if (this.mode === 'device') {
      return this._fetchDevice('/api/all_off');
    } else {
      return null;
    }
  }

  async applySchedule() {
    if (this.mode === 'device') {
      return this._fetchDevice('/api/schedule_apply');
    } else {
      return null;
    }
  }

  async setGlobalBrightness(percentOrFactor, transition = 0) {
    if (this.mode !== 'device') return null;
    // Przyjmujemy wartość 0..100 (procent) lub 0..1 (factor)
    let url = '/api/global_brightness';
    const v = Number(percentOrFactor);
    if (!Number.isFinite(v)) return null;
    if (v <= 1.0) url += `?f=${encodeURIComponent(v)}`; else url += `?p=${encodeURIComponent(v)}`;
    const t = Math.max(0, Number(transition) || 0);
    if (t > 0) url += `&t=${encodeURIComponent(t)}`;
    return this._fetchDevice(url);
  }

  async getGlobalBrightnessStatus() {
    if (this.mode === 'device') {
      return this._fetchDevice('/api/global_brightness_status');
    }
    const factor = 1.0;
    return { factor, percent: 100, manual_pending: false, last_event: { counter: 0 } };
  }

  async setFanTempThreshold(temp) {
    if (this.mode === 'device') {
      const q = `temp=${encodeURIComponent(Number(temp))}`;
      return this._fetchDevice(`/api/set_fan_temp_threshold?${q}`);
    } else {
      if (!this.ha.nodeSlug) throw new Error('HA nodeSlug missing');
      const service = `${this.ha.nodeSlug}_set_fan_temp_threshold`;
      return this._callHAService('esphome', service, { temp_threshold: Number(temp) });
    }
  }

  async setFanState(state) {
    if (this.mode === 'device') {
      const stateParam = state ? 'on' : 'off';
      return this._fetchDevice(`/api/set_fan_state?state=${stateParam}`);
    } else {
      if (!this.ha.nodeSlug) throw new Error('HA nodeSlug missing');
      const service = `${this.ha.nodeSlug}_set_fan_state`;
      return this._callHAService('esphome', service, { state: state ? 'on' : 'off' });
    }
  }

  // --- Wentylator obudowy (cover fan, GPIO4) ---
  async getCoverFanConfig() {
    if (this.mode === 'test' || window.location.hostname === 'localhost') {
      const d = this._getTestData().coverFan;
      return {
        speed: d.speed, cycle_enabled: d.cycleEnabled ? 1 : 0,
        on_minutes: d.onMinutes, off_minutes: d.offMinutes,
        cycle_phase: d.cyclePhase, cycle_remaining: d.cycleRemaining
      };
    }
    if (this.mode === 'device') return this._fetchDevice('/api/cover_fan_config');
    return { speed: 50, cycle_enabled: 0, on_minutes: 5, off_minutes: 5, cycle_phase: 1, cycle_remaining: -1 };
  }

  async setCoverFanSpeed(percent) {
    const v = Math.max(0, Math.min(100, Number(percent) || 0));
    if (this.mode === 'device') {
      return this._fetchDevice(`/api/set_cover_fan_speed?speed=${encodeURIComponent(v)}`);
    } else {
      if (!this.ha.nodeSlug) throw new Error('HA nodeSlug missing');
      return this._callHAService('esphome', `${this.ha.nodeSlug}_set_cover_fan_speed`,
        { speed: v });
    }
  }

  async setCoverFanCycle(enabled, onMinutes, offMinutes) {
    if (this.mode === 'device') {
      const q = `enabled=${enabled ? 1 : 0}&on_min=${encodeURIComponent(Number(onMinutes))}&off_min=${encodeURIComponent(Number(offMinutes))}`;
      return this._fetchDevice(`/api/set_cover_fan_cycle?${q}`);
    } else {
      if (!this.ha.nodeSlug) throw new Error('HA nodeSlug missing');
      return this._callHAService('esphome', `${this.ha.nodeSlug}_set_cover_fan_cycle`,
        { enabled: enabled ? 1 : 0, on_minutes: Number(onMinutes), off_minutes: Number(offMinutes) });
    }
  }

  async setGroups(groups) {
    if (this.mode === 'device') {
      return this._fetchDevice('/api/set_groups', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(groups)
      });
    } else {
      // w HA na razie brak
      return null;
    }
  }

  // --- Efekty: Moon / Storm / Clouds ---
  async getMoonStatus() {
    if (this.mode === 'device') {
      return this._fetchDevice('/api/effects/moon/status');
    } else {
      // tryb testowy/HA: zwróć przykładowe wartości
      return {
        enabled: false,
        active: false,
        intensity: 50,
        channels_mask: 0,
        night_start_min: 1320,
        night_end_min: 360,
        transition_sec: 45,
        phase: 0.25,
        rise: '20:00',
        set: '04:00',
        last_sync: 202501
      };
    }
  }

  async setMoonConfig({ enabled, intensity, mask, nightStart, nightEnd, transition }) {
    if (this.mode !== 'device') return { ok: true };
    const body = new URLSearchParams();
    if (enabled !== undefined) body.set('enabled', Number(!!enabled));
    if (intensity !== undefined) body.set('intensity', Number(intensity));
    if (mask !== undefined) body.set('mask', Number(mask));
    if (nightStart !== undefined) body.set('night_start', Number(nightStart));
    if (nightEnd !== undefined) body.set('night_end', Number(nightEnd));
    if (transition !== undefined) body.set('transition', Number(transition));
    return this._fetchDevice('/api/effects/moon/config', {
      method: 'POST',
      headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
      body: body.toString()
    });
  }

  async syncMoon() {
    if (this.mode !== 'device') return { ok: true };
    return this._fetchDevice('/api/effects/moon/sync', { method: 'POST' });
  }

  async applyMoon({ minuteOfDay } = {}) {
    if (this.mode !== 'device') return { ok: true };
    const body = new URLSearchParams();
    if (typeof minuteOfDay === 'number' && Number.isFinite(minuteOfDay)) {
      body.set('minute_of_day', String(Math.max(0, Math.min(24 * 60 - 1, Math.floor(minuteOfDay)))));
    }
    return this._fetchDevice('/api/effects/moon/apply', {
      method: 'POST',
      headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
      body: body.toString()
    });
  }

  async getStormStatus() {
    if (this.mode === 'device') {
      return this._fetchDevice('/api/effects/storm/status');
    }
    return {
      enabled: false,
      active: false,
      intensity: 20,
      mask: 0,
      days: 4,
      duration_min: 10,
      random: true,
      transition_sec: 3,
      next_start_min: -1,
      end_min: -1,
      next_start: '--:--',
      end: '--:--',
      remaining_min: -1
    };
  }

  async setStormConfig({ enabled, intensity, days, duration, random, mask, transition }) {
    if (this.mode !== 'device') return { ok: true };
    const body = new URLSearchParams();
    if (enabled !== undefined) body.set('enabled', Number(!!enabled));
    if (intensity !== undefined) body.set('intensity', Number(intensity));
    if (days !== undefined) body.set('days', Number(days));
    if (duration !== undefined) body.set('duration', Number(duration));
    if (random !== undefined) body.set('random', Number(!!random));
    if (mask !== undefined) body.set('mask', Number(mask));
    if (transition !== undefined) body.set('transition', Number(transition));
    return this._fetchDevice('/api/effects/storm/config', {
      method: 'POST',
      headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
      body: body.toString()
    });
  }

  async triggerStorm() {
    if (this.mode !== 'device') return { ok: true };
    return this._fetchDevice('/api/effects/storm/trigger', { method: 'POST' });
  }

  async getCloudsStatus() {
    if (this.mode === 'device') {
      return this._fetchDevice('/api/effects/clouds/status');
    }
    return {
      enabled: false,
      active: false,
      intensity: 30,
      mask: 0,
      days: 8,
      duration_min: 20,
      random: true,
      transition_sec: 6,
      next_start_min: -1,
      end_min: -1,
      next_start: '--:--',
      end: '--:--',
      remaining_min: -1
    };
  }

  async setCloudsConfig({ enabled, intensity, days, duration, random, mask, transition }) {
    if (this.mode !== 'device') return { ok: true };
    const body = new URLSearchParams();
    if (enabled !== undefined) body.set('enabled', Number(!!enabled));
    if (intensity !== undefined) body.set('intensity', Number(intensity));
    if (days !== undefined) body.set('days', Number(days));
    if (duration !== undefined) body.set('duration', Number(duration));
    if (random !== undefined) body.set('random', Number(!!random));
    if (mask !== undefined) body.set('mask', Number(mask));
    if (transition !== undefined) body.set('transition', Number(transition));
    return this._fetchDevice('/api/effects/clouds/config', {
      method: 'POST',
      headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
      body: body.toString()
    });
  }

  async triggerClouds() {
    if (this.mode !== 'device') return { ok: true };
    return this._fetchDevice('/api/effects/clouds/trigger', { method: 'POST' });
  }

  // Pojedyncza grupa: lekki odczyt i częściowa aktualizacja
  async getGroup(id) {
    if (this.mode === 'device') {
      return this._fetchDevice(`/api/get_group?id=${encodeURIComponent(Number(id))}`);
    } else {
      return null;
    }
  }

  async setGroupPartial({ id, name, mask, brightness, on_h, on_m, off_h, off_m, tr }) {
    if (this.mode === 'device') {
      const q = new URLSearchParams();
      q.set('id', Number(id));
      if (name !== undefined) q.set('name', name);
      if (mask !== undefined) q.set('mask', Number(mask));
      if (brightness !== undefined) q.set('brightness', Number(brightness));
      if (on_h !== undefined) q.set('on_h', Number(on_h));
      if (on_m !== undefined) q.set('on_m', Number(on_m));
      if (off_h !== undefined) q.set('off_h', Number(off_h));
      if (off_m !== undefined) q.set('off_m', Number(off_m));
      if (tr !== undefined) q.set('tr', Number(tr));
      return this._fetchDevice(`/api/update_group?${q.toString()}`);
    } else {
      return null;
    }
  }

  async getWifiStatus() {
    if (this.mode === 'device') return this._fetchDevice('/api/wifi_status');
    return { mode: 'offline', connected: false, ap_mode: false, ssid: '', ip: '' };
  }

  async getWifiConfig() {
    if (this.mode === 'device') return this._fetchDevice('/api/wifi_config');
    return { configured: false, ssid: '', password: '', dhcp: true, static_ip: '', gateway: '', subnet: '255.255.255.0' };
  }

  async setWifiConfig(payload) {
    if (this.mode !== 'device') return { ok: true };
    return this._fetchDevice('/api/wifi_config', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(payload || {})
    });
  }

  async wifiReconnect() {
    if (this.mode !== 'device') return { ok: true };
    return this._fetchDevice('/api/wifi_reconnect', { method: 'POST' });
  }

  async factoryReset() {
    if (this.mode !== 'device') return { ok: false, error: 'unsupported' };
    return this._fetchDevice('/api/factory_reset', { method: 'POST' });
  }

  async getOtaStatus() {
    if (this.mode !== 'device') return { in_progress: false, last_ok: false };
    return this._fetchDevice('/api/ota/status');
  }

  async uploadOta(formData) {
    if (this.mode !== 'device') return { ok: false, error: 'unsupported' };
    const resp = await fetch('/api/ota', { method: 'POST', body: formData });
    if (!resp.ok) throw new Error(`POST /api/ota failed: ${resp.status}`);
    const ct = resp.headers.get('content-type') || '';
    if (ct.includes('application/json')) return resp.json();
    return resp.text();
  }
}

window.apiClient = new ApiClient();

// Autokonfiguracja z localStorage (opcjonalna)
(function initFromStorage() {
  try {
    const m = localStorage.getItem('apiMode');
    if (m) window.apiClient.setMode(m);
    const base = localStorage.getItem('haBaseUrl');
    const token = localStorage.getItem('haToken');
    const slug = localStorage.getItem('haNodeSlug');
    const devTok = localStorage.getItem('deviceToken');
    if (base || token || slug) window.apiClient.setHAConfig({ baseUrl: base, token, nodeSlug: slug });
    if (devTok) window.apiClient.deviceToken = devTok;
  } catch (e) { /* ignore */ }
})();

// Proste API do konfiguracji z konsoli przeglądarki
window.apiConfig = {
  setMode: (m) => { localStorage.setItem('apiMode', m); window.apiClient.setMode(m); },
  setHA: (baseUrl, token, nodeSlug) => {
    localStorage.setItem('haBaseUrl', baseUrl || '');
    localStorage.setItem('haToken', token || '');
    localStorage.setItem('haNodeSlug', nodeSlug || '');
    window.apiClient.setHAConfig({ baseUrl, token, nodeSlug });
  },
  setDeviceToken: (tok) => {
    localStorage.setItem('deviceToken', tok || '');
    window.apiClient.deviceToken = tok || '';
  }
};
