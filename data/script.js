// Funkcja do pokazywania zakładki
function showTab(tabId) {
    // Ukryj wszystkie zakładki
    document.querySelectorAll('.tab-content').forEach(content => {
        content.classList.remove('active');
    });

    // Usuń aktywną klasę z przycisków zakładek
    document.querySelectorAll('.tab-btn').forEach(btn => {
        btn.classList.remove('active');
    });

    // Pokaż wybraną zakładkę
    document.getElementById(tabId).classList.add('active');

    // Dodaj aktywną klasę do przycisku zakładki
    document.querySelector(`.tab-btn[data-tab="${tabId}"]`).classList.add('active');
}

// Funkcje pomocnicze
function minutesFromMidnight(timeString) {
    const [hours, minutes] = timeString.split(':').map(Number);
    return hours * 60 + minutes;
}

function timeStringFromMinutes(minutes) {
    const hours = Math.floor(minutes / 60);
    const mins = minutes % 60;
    return `${hours.toString().padStart(2, '0')}:${mins.toString().padStart(2, '0')}`;
}

// Debounce helper z obietnicą zakończenia operacji
const debounceMap = new Map();
function debounceKeyed(key, fn, wait = 500) {
    const prev = debounceMap.get(key);
    if (prev?.timeout) clearTimeout(prev.timeout);
    let resolve, reject;
    const promise = new Promise((res, rej) => { resolve = res; reject = rej; });
    const timeout = setTimeout(async () => {
        try {
            const r = await fn();
            resolve(r);
        } catch (e) {
            reject(e);
        } finally {
            debounceMap.delete(key);
        }
    }, wait);
    debounceMap.set(key, { timeout, promise, resolve, reject });
    return promise;
}

// Toasts
function showToast(message, type = 'success', timeout = 2000) {
    const root = document.getElementById('toast-root');
    if (!root) return;
    const el = document.createElement('div');
    el.className = `toast ${type}`;
    el.textContent = message;
    root.appendChild(el);
    setTimeout(() => {
        el.style.opacity = '0';
        el.style.transition = 'opacity 200ms ease';
        setTimeout(() => el.remove(), 220);
    }, timeout);
}

function setButtonLoading(btn, loading = true) {
    if (!btn) return;
    if (loading) {
        btn.setAttribute('disabled', 'true');
        btn.dataset.originalText = btn.textContent;
        btn.textContent = 'Zapisywanie...';
    } else {
        btn.removeAttribute('disabled');
        if (btn.dataset.originalText) btn.textContent = btn.dataset.originalText;
    }
}

// Obsługa API ESPHome z debounce 500ms
// Rejestr oczekujących zapisów – per kanał (licznik)
const pendingSaves = new Map();
function incPending(channel) {
    const n = (pendingSaves.get(channel) || 0) + 1;
    pendingSaves.set(channel, n);
    try { if (window.appState) window.appState.update(`channels.${channel - 1}.saving`, true); } catch { }
}
function decPending(channel) {
    const n = (pendingSaves.get(channel) || 1) - 1;
    const v = Math.max(0, n);
    if (v === 0) pendingSaves.delete(channel); else pendingSaves.set(channel, v);
    try { if (window.appState) window.appState.update(`channels.${channel - 1}.saving`, pendingSaves.has(channel)); } catch { }
}

async function setChannelBrightness(channel, brightness, transition = 0) {
    const key = `ch-${channel}`;
    incPending(channel);
    return debounceKeyed(key, async () => {
        try { return await apiClient.setChannelBrightness(channel, brightness, transition); }
        catch (e) { console.error('Error setting brightness:', e); throw e; }
        finally { decPending(channel); }
    }, 500);
}

async function setChannelTimes(channel, onHours, onMinutes, offHours, offMinutes, transition) {
    const key = `times-${channel}`;
    incPending(channel);
    return debounceKeyed(key, async () => {
        try { return await apiClient.setChannelTimes(channel, onHours, onMinutes, offHours, offMinutes, parseInt(transition)); }
        catch (e) { console.error('Error setting times:', e); throw e; }
        finally { decPending(channel); }
    }, 500);
}

// Inicjalizacja interfejsu
// Obsługa zakładek
function initTabs() {
    const tabBtns = document.querySelectorAll('.tab-btn');
    const tabContents = document.querySelectorAll('.tab-content');

    tabBtns.forEach(btn => {
        btn.addEventListener('click', () => {
            const tabId = btn.dataset.tab;
            showTab(tabId);
        });
    });

    // Pokaż domyślną zakładkę
    showTab('lights');
}

// Obsługa grup
function initGroups() {
    const groupsContainer = document.querySelector('.groups-container');
    const addGroupBtn = document.getElementById('add-group');

    function updateGroupUI() {
        groupsContainer.innerHTML = groups.map(group => `
            <div class="group-card" data-group-id="${group.id}">
                <div class="group-header">
                    <h3>${group.name}</h3>
                </div>
                <div class="group-channels">
                    <div class="channel-select">
                        ${appState.channels.map(channel => `
                            <label class="channel-checkbox">
                                <input type="checkbox"
                                    value="${channel.id}"
                                    ${group.channels.includes(channel.id) ? 'checked' : ''}>
                                ${channel.wavelength ? `${channel.name} (${channel.wavelength})` : channel.name}
                            </label>
                        `).join('')}
                    </div>
                </div>
                <div class="group-controls">
                    <input type="range" min="0" max="100" value="${group.brightness}" class="group-brightness-slider">
                    <div class="group-brightness-value">${group.brightness}%</div>
                    <div class="group-timing">
                        <div class="time-setting">
                            <label>Włącz:</label>
                            <input type="time" class="group-time-on" value="${group.timeOn}">
                        </div>
                        <div class="time-setting">
                            <label>Wyłącz:</label>
                            <input type="time" class="group-time-off" value="${group.timeOff}">
                        </div>
                        <div class="transition-setting">
                            <label>Czas przejścia (min):</label>
                            <input type="number" min="0" max="120" value="${group.transition}" class="group-transition-time">
                        </div>
                    </div>
                </div>
            </div>
        `).join('');

        // Aktualizacja event listenerów
        document.querySelectorAll('.group-card').forEach(card => {
            const groupId = parseInt(card.dataset.groupId);
            const group = groups.find(g => g.id === groupId);

            // Obsługa checkboxów kanałów
            card.querySelectorAll('.channel-checkbox input').forEach(checkbox => {
                checkbox.addEventListener('change', (e) => {
                    const channelId = parseInt(e.target.value);
                    if (e.target.checked) {
                        group.channels.push(channelId);
                    } else {
                        group.channels = group.channels.filter(id => id !== channelId);
                    }
                    updateChannels(group);
                });
            });

            // Obsługa suwaka jasności
            const slider = card.querySelector('.group-brightness-slider');
            slider.addEventListener('input', (e) => {
                const value = parseInt(e.target.value);
                group.brightness = value;
                card.querySelector('.group-brightness-value').textContent = `${value}%`;
                updateChannels(group);
            });

            // Obsługa ustawień czasu
            card.querySelector('.group-time-on').addEventListener('change', (e) => {
                group.timeOn = e.target.value;
                updateGroupTimes(group);
            });

            card.querySelector('.group-time-off').addEventListener('change', (e) => {
                group.timeOff = e.target.value;
                updateGroupTimes(group);
            });

            card.querySelector('.group-transition-time').addEventListener('change', (e) => {
                group.transition = parseInt(e.target.value);
                updateGroupTimes(group);
            });
        });
    }

    // Dodawanie nowej grupy
    addGroupBtn.addEventListener('click', () => {
        if (groups.length >= 6) {
            alert('Osiągnięto maksymalną liczbę grup (6)');
            return;
        }

        const newGroupId = Math.max(...groups.map(g => g.id), 0) + 1;
        groups.push({
            id: newGroupId,
            name: `Grupa ${newGroupId}`,
            channels: [],
            brightness: 0,
            timeOn: '',
            timeOff: '',
            transition: 30
        });

        updateGroupUI();
    });

    // Inicjalne wyrenderowanie grup
    updateGroupUI();
}

// Obsługa wentylatora
function initFanControl() {
    const fanSpeedSliders = document.querySelectorAll('.fan-speed-slider');
    const fanIcon = document.querySelector('.fan-icon');

    // Aktualizacja prędkości wentylatora na podstawie temperatury
    function updateFanSpeed(temperature) {
        let targetSpeed = 0;

        // Sprawdź wszystkie progi
        fanThresholds.forEach((threshold, index) => {
            const slider = document.querySelector(`[data-threshold="${index + 1}"]`);
            const speedValue = parseInt(slider.value);

            if (temperature >= threshold.temp) {
                targetSpeed = speedValue;
            }
        });

        // Aktualizuj UI
        document.querySelector('.fan-speed').textContent = `${targetSpeed}%`;
        fanIcon.classList.toggle('active', targetSpeed > 0);
        fanIcon.style.animationDuration = targetSpeed > 0 ? `${2 - (targetSpeed / 100 * 1.5)}s` : '0s';

        // Wyślij komendę do ESP
        setFanSpeed(targetSpeed);
    }

    // Obsługa suwaków prędkości
    fanSpeedSliders.forEach(slider => {
        slider.addEventListener('input', (e) => {
            const value = e.target.value;
            e.target.nextElementSibling.textContent = `${value}%`;

            // Pobierz aktualną temperaturę i zaktualizuj prędkość
            const currentTemp = parseFloat(document.getElementById('current-temp').textContent);
            updateFanSpeed(currentTemp);
        });
    });

    // Aktualizacja temperatury i prędkości wentylatora
    function updateTemperatureAndFan() {
        fetch('/api/temperature')
            .then(response => response.json())
            .then(data => {
                const temp = data.temperature.toFixed(1);
                document.getElementById('current-temp').textContent = `${temp}°C`;
                updateFanSpeed(parseFloat(temp));
            })
            .catch(console.error);
    }

    // Aktualizuj co 10 sekund
    setInterval(updateTemperatureAndFan, 10000);
    updateTemperatureAndFan();
}

document.addEventListener('DOMContentLoaded', async () => {
    // [DISABLED] Legacy handler — app.js handles all UI initialization
    return;

    initTabs();
    initGroups();
    initFanControl();
    // Obsługa suwaków jasności
    document.querySelectorAll('.brightness-slider').forEach(slider => {
        const handler = (e) => {
            const channel = e.target.closest('.channel-card').dataset.channel;
            const value = e.target.value;
            e.target.nextElementSibling.textContent = `${value}%`;
            setChannelBrightness(channel, value);
        };
        slider.addEventListener('input', handler);
        slider.addEventListener('change', handler);
        slider.addEventListener('mouseup', handler);
        slider.addEventListener('touchend', handler);
    });

    // Obsługa kontrolek czasu
    document.querySelectorAll('.channel-card').forEach(card => {
        const channel = card.dataset.channel;
        const timeOn = card.querySelector('.time-on');
        const timeOff = card.querySelector('.time-off');
        const transition = card.querySelector('.transition-time');

        const triggerUpdate = () => {
            const [onH, onM] = String(timeOn.value).split(':').map(Number);
            const [offH, offM] = String(timeOff.value).split(':').map(Number);
            setChannelTimes(channel, onH, onM, offH, offM, parseInt(transition.value));
        };

        [timeOn, timeOff].forEach(el => {
            el.addEventListener('input', triggerUpdate);
            el.addEventListener('change', triggerUpdate);
            el.addEventListener('mouseup', triggerUpdate);
            el.addEventListener('touchend', triggerUpdate);
        });
        transition.addEventListener('input', triggerUpdate);
        transition.addEventListener('change', triggerUpdate);
        transition.addEventListener('mouseup', triggerUpdate);
        transition.addEventListener('touchend', triggerUpdate);
    });

    // Obsługa globalnych kontrolek – nie nadpisują zapisanych jasności kanałów
    if (!window.__globalControlsBound) {
        window.__globalControlsBound = true;
        document.getElementById('all-on').addEventListener('click', async () => {
            try {
                await apiClient.setAllOn();
                // UI: ustawienie 100% efektywnej jasności i odświeżenie wykresu
                try {
                    const percent = 100;
                    const gbs = document.getElementById('global-brightness-slider');
                    if (gbs) gbs.value = String(percent);
                    document.getElementById('global-brightness-value').textContent = `${percent}%`;
                    document.querySelectorAll('.channel-card').forEach(card => {
                        const cid = Number(card.dataset.channel);
                        const base = Number((window.appState?.channels?.[cid - 1]?.brightness) ?? 0);
                        const eff = Math.round((base * percent) / 100);
                        const valEl = card.querySelector('.brightness-value');
                        if (valEl) valEl.textContent = `${eff}%`;
                        const sliderEl = card.querySelector('.brightness-slider');
                        if (sliderEl) sliderEl.value = eff;
                    });
                    if (window.timelineChart?.setGlobalFactor) window.timelineChart.setGlobalFactor(1.0);
                } catch { }
            } catch (e) { console.error('all_on failed', e); }
        });

        document.getElementById('all-off').addEventListener('click', async () => {
            try {
                await apiClient.setAllOff();
                // UI: ustawienie 0% efektywnej jasności i odświeżenie wykresu
                try {
                    const percent = 0;
                    const gbs = document.getElementById('global-brightness-slider');
                    if (gbs) gbs.value = String(percent);
                    document.getElementById('global-brightness-value').textContent = `${percent}%`;
                    document.querySelectorAll('.channel-card').forEach(card => {
                        const cid = Number(card.dataset.channel);
                        const base = Number((window.appState?.channels?.[cid - 1]?.brightness) ?? 0);
                        const eff = Math.round((base * percent) / 100);
                        const valEl = card.querySelector('.brightness-value');
                        if (valEl) valEl.textContent = `${eff}%`;
                        const sliderEl = card.querySelector('.brightness-slider');
                        if (sliderEl) sliderEl.value = eff;
                    });
                    if (window.timelineChart?.setGlobalFactor) window.timelineChart.setGlobalFactor(0.0);
                } catch { }
            } catch (e) { console.error('all_off failed', e); }
        });

        // Obsługa globalnej jasności
        const globalSlider = document.getElementById('global-brightness-slider');
        let gbTimer = null;
        const globalHandler = async (e) => {
            const value = Number(e.target.value);
            document.getElementById('global-brightness-value').textContent = `${value}%`;
            // UI: zastosuj efektywną jasność i zaktualizuj wykres
            try {
                document.querySelectorAll('.channel-card').forEach(card => {
                    const cid = Number(card.dataset.channel);
                    const base = Number((window.appState?.channels?.[cid - 1]?.brightness) ?? 0);
                    const eff = Math.round((base * value) / 100);
                    const valEl = card.querySelector('.brightness-value');
                    if (valEl) valEl.textContent = `${eff}%`;
                    const sliderEl = card.querySelector('.brightness-slider');
                    if (sliderEl) sliderEl.value = eff;
                });
                if (window.timelineChart?.setGlobalFactor) window.timelineChart.setGlobalFactor(Math.max(0, Math.min(1, value / 100)));
            } catch { }
            if (gbTimer) clearTimeout(gbTimer);
            gbTimer = setTimeout(async () => {
                try { await apiClient.setGlobalBrightness(value); } catch (err) { console.error('global_brightness failed', err); }
            }, 300);
        };
        globalSlider.addEventListener('input', globalHandler);
        globalSlider.addEventListener('change', globalHandler);
        globalSlider.addEventListener('mouseup', globalHandler);
        globalSlider.addEventListener('touchend', globalHandler);
    }

    // Aktualizacja temperatury
    async function updateTemperature() {
        try {
            const data = await apiClient.getTemperature();
            if (data && typeof data.temperature === 'number') {
                document.getElementById('temp-value').textContent = data.temperature.toFixed(1);
            }
        } catch (e) { console.error(e); }
    }

    // Aktualizuj temperaturę co 30 sekund
    setInterval(updateTemperature, 30000);
    updateTemperature();
});
