// Klasa bazowa dla wszystkich komponentów
class Component {
    constructor() {
        this.element = null;
    }

    createBaseElement(type = 'div') {
        const element = document.createElement(type);
        this.element = element;
        return element;
    }

    update(path, value) {
        // Metoda do nadpisania w klasach pochodnych
    }
}

// Komponent kanału oświetlenia
class ChannelComponent extends Component {
    constructor(channel) {
        super();
        this.channel = channel;
    }

    createChannelElement() {
        this.element = this.createBaseElement();
        this.element.className = 'channel-card';
        // use data-channel to match HTML in index.html/app.js
        this.element.dataset.channel = this.channel.id;

        this.element.innerHTML = `
            <div class="channel-header">
                <h3>${this.channel.wavelength ? `${this.channel.name} (${this.channel.wavelength})` : this.channel.name}</h3>
            </div>
            <div class="channel-controls">
                <input type="range" min="0" max="100" value="${this.channel.brightness}" class="channel-brightness">
                <div class="brightness-value">${this.channel.brightness}%</div>
                <div class="channel-timing">
                    <div class="time-setting">
                        <label>Włącz:</label>
                        <input type="time" class="time-on" value="${this.channel.timeOn}">
                    </div>
                    <div class="time-setting">
                        <label>Wyłącz:</label>
                        <input type="time" class="time-off" value="${this.channel.timeOff}">
                    </div>
                    <div class="transition-setting">
                        <label>Czas przejścia (min):</label>
                        <input type="number" min="0" max="120" value="${this.channel.transition}" class="transition-time">
                    </div>
                </div>
            </div>
        `;

        this.bindEvents();
        return this.element;
    }

    bindEvents() {
        if (!this.element) return;

        const brightnessSlider = this.element.querySelector('.channel-brightness');
        const brightnessValue = this.element.querySelector('.brightness-value');
        const timeOn = this.element.querySelector('.time-on');
        const timeOff = this.element.querySelector('.time-off');
        const transitionTime = this.element.querySelector('.transition-time');

        brightnessSlider.addEventListener('input', (e) => {
            const value = parseInt(e.target.value);
            appState.update(`channels.${this.channel.id - 1}.brightness`, value);
            brightnessValue.textContent = `${value}%`;
        });

        timeOn.addEventListener('change', (e) => {
            appState.update(`channels.${this.channel.id - 1}.timeOn`, e.target.value);
        });

        timeOff.addEventListener('change', (e) => {
            appState.update(`channels.${this.channel.id - 1}.timeOff`, e.target.value);
        });

        transitionTime.addEventListener('change', (e) => {
            appState.update(`channels.${this.channel.id - 1}.transition`, parseInt(e.target.value));
        });
    }

    update(path, value) {
        if (!this.element) return;

        if (path.includes('brightness')) {
            this.element.querySelector('.channel-brightness').value = value;
            this.element.querySelector('.brightness-value').textContent = `${value}%`;
        } else if (path.includes('timeOn')) {
            this.element.querySelector('.time-on').value = value;
        } else if (path.includes('timeOff')) {
            this.element.querySelector('.time-off').value = value;
        } else if (path.includes('transition')) {
            this.element.querySelector('.transition-time').value = value;
        }
    }
}

// Komponent grupy
class GroupComponent extends Component {
    constructor(group) {
        super();
        this.group = group;
    }

    createGroupElement() {
        this.element = this.createBaseElement();
        this.element.className = 'group-card';
        // use data-group to match external code expectations
        this.element.dataset.group = this.group.id;

        this.element.innerHTML = `
            <div class="group-header">
                <h3>${this.group.name}</h3>
            </div>
            <div class="group-channels">
                <div class="channel-select">
                    ${appState.channels.map(channel => `
                        <label class="channel-checkbox">
                            <input type="checkbox"
                                value="${channel.id}"
                                ${this.group.channels.includes(channel.id) ? 'checked' : ''}>
                            ${channel.wavelength ? `${channel.name} (${channel.wavelength})` : channel.name}
                        </label>
                    `).join('')}
                </div>
            </div>
            <div class="group-controls">
                <input type="range" min="0" max="100" value="${this.group.brightness}" class="group-brightness">
                <div class="brightness-value">${this.group.brightness}%</div>
                <div class="group-timing">
                    <div class="time-setting">
                        <label>Włącz:</label>
                        <input type="time" class="time-on" value="${this.group.timeOn}">
                    </div>
                    <div class="time-setting">
                        <label>Wyłącz:</label>
                        <input type="time" class="time-off" value="${this.group.timeOff}">
                    </div>
                    <div class="transition-setting">
                        <label>Czas przejścia (min):</label>
                        <input type="number" min="0" max="120" value="${this.group.transition}" class="transition-time">
                    </div>
                </div>
            </div>
        `;

        this.bindEvents();
        return this.element;
    }

    bindEvents() {
        if (!this.element) return;

        const channelCheckboxes = this.element.querySelectorAll('.channel-checkbox input');
        const brightnessSlider = this.element.querySelector('.group-brightness');
        const brightnessValue = this.element.querySelector('.brightness-value');
        const timeOn = this.element.querySelector('.time-on');
        const timeOff = this.element.querySelector('.time-off');
        const transitionTime = this.element.querySelector('.transition-time');

        channelCheckboxes.forEach(checkbox => {
            checkbox.addEventListener('change', (e) => {
                const channelId = parseInt(e.target.value);
                const groupIndex = appState.groups.findIndex(g => g.id === this.group.id);
                if (e.target.checked) {
                    appState.update(`groups.${groupIndex}.channels`,
                        [...this.group.channels, channelId]);
                } else {
                    appState.update(`groups.${groupIndex}.channels`,
                        this.group.channels.filter(id => id !== channelId));
                }
            });
        });

        brightnessSlider.addEventListener('input', (e) => {
            const value = parseInt(e.target.value);
            const groupIndex = appState.groups.findIndex(g => g.id === this.group.id);
            appState.update(`groups.${groupIndex}.brightness`, value);
            brightnessValue.textContent = `${value}%`;
        });

        timeOn.addEventListener('change', (e) => {
            const groupIndex = appState.groups.findIndex(g => g.id === this.group.id);
            appState.update(`groups.${groupIndex}.timeOn`, e.target.value);
        });

        timeOff.addEventListener('change', (e) => {
            const groupIndex = appState.groups.findIndex(g => g.id === this.group.id);
            appState.update(`groups.${groupIndex}.timeOff`, e.target.value);
        });

        transitionTime.addEventListener('change', (e) => {
            const groupIndex = appState.groups.findIndex(g => g.id === this.group.id);
            appState.update(`groups.${groupIndex}.transition`, parseInt(e.target.value));
        });
    }

    update(path, value) {
        if (!this.element) return;

        if (path.includes('channels')) {
            this.element.querySelectorAll('.channel-checkbox input').forEach(checkbox => {
                const channelId = parseInt(checkbox.value);
                checkbox.checked = value.includes(channelId);
            });
        } else if (path.includes('brightness')) {
            this.element.querySelector('.group-brightness').value = value;
            this.element.querySelector('.brightness-value').textContent = `${value}%`;
        } else if (path.includes('timeOn')) {
            this.element.querySelector('.time-on').value = value;
        } else if (path.includes('timeOff')) {
            this.element.querySelector('.time-off').value = value;
        } else if (path.includes('transition')) {
            this.element.querySelector('.transition-time').value = value;
        }
    }
}

// Komponent wentylatora
class FanComponent extends Component {
    constructor(fan) {
        super();
        this.fan = fan;
        this.saveTimeout = null;
    }

    createFanElement() {
        this.element = this.createBaseElement();
        this.element.className = 'fan-card';

        this.element.innerHTML = `
            <h3>Wentylator</h3>
            <div class="fan-status">
                <div class="temperature">
                    <i class="fas fa-thermometer-half"></i>
                    Temperatura: <span class="temp-value">${this.fan.currentTemp}°C</span>
                </div>
                <div class="fan-state">
                    <i class="fas fa-fan ${this.fan.isOn ? 'spinning' : ''}"></i>
                    Stan: <span class="state-value">${this.fan.isOn ? 'WŁĄCZONY' : 'WYŁĄCZONY'}</span>
                </div>
            </div>
            <div class="fan-controls">
                <h4>Ustawienia:</h4>
                <div class="temp-threshold-control">
                    <label>Próg temperatury:</label>
                    <div class="threshold-input">
                        <input type="number" class="temp-threshold"
                            min="15" max="50" step="1" value="${this.fan.tempThreshold}">
                        <span>°C</span>
                    </div>
                </div>
                <div class="fan-manual-control">
                    <label>Kontrola ręczna:</label>
                    <div class="manual-buttons">
                        <button class="btn-fan-on">Włącz</button>
                        <button class="btn-fan-off">Wyłącz</button>
                    </div>
                </div>
                <div class="save-indicator" style="display: none;">
                    <i class="fas fa-spinner fa-spin"></i> Zapisywanie...
                </div>
            </div>
        `;

        this.bindEvents();
        return this.element;
    }

    bindEvents() {
        if (!this.element) return;

        // Obsługa zmiany progu temperatury
        const tempThresholdInput = this.element.querySelector('.temp-threshold');
        if (tempThresholdInput) {
            tempThresholdInput.addEventListener('input', async (e) => {
                const newTemp = parseFloat(e.target.value);
                if (newTemp >= 15 && newTemp <= 50) {
                    appState.update('fan.tempThreshold', newTemp);
                    this.showSaving();

                    // Debounced save
                    clearTimeout(this.saveTimeout);
                    this.saveTimeout = setTimeout(async () => {
                        try {
                            await apiClient.setFanTempThreshold(newTemp);
                            // Odśwież dane z urządzenia
                            if (window.refreshStatus) {
                                await window.refreshStatus();
                            }
                            this.hideSaving();
                        } catch (error) {
                            console.error('Błąd zapisywania progu temperatury:', error);
                            this.hideSaving();
                        }
                    }, 1000);
                }
            });
        }

        // Obsługa przycisków ręcznej kontroli
        const btnOn = this.element.querySelector('.btn-fan-on');
        const btnOff = this.element.querySelector('.btn-fan-off');

        if (btnOn) {
            btnOn.addEventListener('click', async () => {
                try {
                    this.showSaving();
                    await apiClient.setFanState(true);
                    // Odśwież dane z urządzenia
                    if (window.refreshStatus) {
                        await window.refreshStatus();
                    }
                    this.hideSaving();
                } catch (error) {
                    console.error('Błąd włączania wentylatora:', error);
                    this.hideSaving();
                }
            });
        }

        if (btnOff) {
            btnOff.addEventListener('click', async () => {
                try {
                    this.showSaving();
                    await apiClient.setFanState(false);
                    // Odśwież dane z urządzenia
                    if (window.refreshStatus) {
                        await window.refreshStatus();
                    }
                    this.hideSaving();
                } catch (error) {
                    console.error('Błąd wyłączania wentylatora:', error);
                    this.hideSaving();
                }
            });
        }
    }

    showSaving() {
        const indicator = this.element.querySelector('.save-indicator');
        if (indicator) indicator.style.display = 'block';
    }

    hideSaving() {
        const indicator = this.element.querySelector('.save-indicator');
        if (indicator) indicator.style.display = 'none';
    }

    update(path, value) {
        if (!this.element) return;

        if (path === 'fan.currentTemp') {
            const tempElement = this.element.querySelector('.temp-value');
            if (tempElement) tempElement.textContent = `${value}°C`;
        } else if (path === 'fan.isOn') {
            const stateElement = this.element.querySelector('.state-value');
            const fanIcon = this.element.querySelector('.fa-fan');
            if (stateElement) {
                stateElement.textContent = value ? 'WŁĄCZONY' : 'WYŁĄCZONY';
            }
            if (fanIcon) {
                if (value) {
                    fanIcon.classList.add('spinning');
                } else {
                    fanIcon.classList.remove('spinning');
                }
            }
        } else if (path === 'fan.tempThreshold') {
            const thresholdInput = this.element.querySelector('.temp-threshold');
            if (thresholdInput) thresholdInput.value = value;
        } else if (path === 'coverFan.speed') {
            const sl = this.element.querySelector('.cover-fan-speed-slider');
            const lbl = this.element.querySelector('.cover-fan-speed-label');
            if (sl) sl.value = value;
            if (lbl) lbl.textContent = `${value}%`;
        } else if (path === 'coverFan.cycleEnabled') {
            const btn = this.element.querySelector('.cover-fan-cycle-toggle');
            const badge = this.element.querySelector('.cover-fan-cycle-badge');
            if (btn) btn.textContent = value ? 'Wyłącz cykl' : 'Włącz cykl';
            if (badge) {
                badge.textContent = value ? 'CYKL' : 'RĘCZNY';
                badge.className = 'cover-fan-cycle-badge ' + (value ? 'badge-cycle' : 'badge-manual');
            }
        } else if (path === 'coverFan.cycleRemaining') {
            const el = this.element.querySelector('.cover-fan-cycle-remaining');
            if (el) el.textContent = value >= 0 ? `${value} min do zmiany fazy` : '—';
        } else if (path === 'coverFan.cyclePhase') {
            const el = this.element.querySelector('.cover-fan-cycle-phase');
            if (el) el.textContent = value === 1 ? 'faza: PRACA' : 'faza: PRZERWA';
        } else if (path === 'coverFan.onMinutes') {
            const inp = this.element.querySelector('.cover-fan-on-min');
            if (inp) inp.value = value;
        } else if (path === 'coverFan.offMinutes') {
            const inp = this.element.querySelector('.cover-fan-off-min');
            if (inp) inp.value = value;
        }
    }
}

// ─── Cover Fan sekcja wstrzykiwana do FanComponent ──────────────────────────
// Dodaje kartę "Wentylator obudowy" pod istniejącą kartą wentylatora głównego.
function createCoverFanCard(coverFan) {
    const card = document.createElement('div');
    card.className = 'fan-card cover-fan-card';
    card.innerHTML = `
        <h3>Wentylator obudowy / pokrywy</h3>
        <div class="fan-status">
            <div class="fan-state">
                <span class="cover-fan-cycle-badge badge-manual">RĘCZNY</span>
                <span class="cover-fan-cycle-phase" style="margin-left:8px;font-size:.85em;color:var(--text-muted,#888)"></span>
                <span class="cover-fan-cycle-remaining" style="margin-left:8px;font-size:.85em;color:var(--text-muted,#888)"></span>
            </div>
        </div>
        <div class="fan-controls">
            <h4>Poziom PWM:</h4>
            <div class="temp-threshold-control">
                <input type="range" class="cover-fan-speed-slider" min="0" max="100" step="5" value="${coverFan.speed}">
                <span class="cover-fan-speed-label">${coverFan.speed}%</span>
            </div>

            <h4 style="margin-top:12px">Tryb cykliczny:</h4>
            <div class="temp-threshold-control" style="gap:8px;flex-wrap:wrap">
                <label style="white-space:nowrap">Czas pracy (min):</label>
                <input type="number" class="cover-fan-on-min temp-threshold" min="1" max="60" step="1" value="${coverFan.onMinutes}" style="width:64px">
                <label style="white-space:nowrap">Przerwa (min):</label>
                <input type="number" class="cover-fan-off-min temp-threshold" min="1" max="60" step="1" value="${coverFan.offMinutes}" style="width:64px">
            </div>
            <div class="fan-manual-control" style="margin-top:8px">
                <button class="cover-fan-cycle-toggle btn-fan-on">${coverFan.cycleEnabled ? 'Wyłącz cykl' : 'Włącz cykl'}</button>
            </div>
            <div class="save-indicator cover-fan-indicator" style="display:none">Zapisywanie…</div>
        </div>
    `;

    const slider = card.querySelector('.cover-fan-speed-slider');
    const label = card.querySelector('.cover-fan-speed-label');
    const btnCycle = card.querySelector('.cover-fan-cycle-toggle');
    const onInp = card.querySelector('.cover-fan-on-min');
    const offInp = card.querySelector('.cover-fan-off-min');
    const ind = card.querySelector('.cover-fan-indicator');
    let saveTimer = null;

    const showInd = (txt) => { ind.style.display = 'block'; ind.textContent = txt; };
    const hideInd = () => { ind.style.display = 'none'; };

    // Suwak prędkości
    slider.addEventListener('input', () => {
        label.textContent = `${slider.value}%`;
        appState.update('coverFan.speed', Number(slider.value));
    });
    slider.addEventListener('change', async () => {
        clearTimeout(saveTimer);
        saveTimer = setTimeout(async () => {
            try {
                showInd('Zapisywanie…');
                await apiClient.setCoverFanSpeed(Number(slider.value));
                hideInd();
            } catch (e) { showInd('Błąd!'); console.error(e); }
        }, 400);
    });

    // Przycisk cyklu
    btnCycle.addEventListener('click', async () => {
        const enabled = !appState.coverFan.cycleEnabled;
        const onMin = Number(onInp.value) || 5;
        const offMin = Number(offInp.value) || 5;
        try {
            showInd('Zapisywanie…');
            await apiClient.setCoverFanCycle(enabled, onMin, offMin);
            appState.update('coverFan.cycleEnabled', enabled);
            appState.update('coverFan.onMinutes', onMin);
            appState.update('coverFan.offMinutes', offMin);
            hideInd();
        } catch (e) { showInd('Błąd!'); console.error(e); }
    });

    // Zmiana czasów (autosave gdy cykl aktywny)
    const saveCycleTimes = async () => {
        if (!appState.coverFan.cycleEnabled) return;
        const onMin = Number(onInp.value) || 5;
        const offMin = Number(offInp.value) || 5;
        try {
            showInd('Zapisywanie…');
            await apiClient.setCoverFanCycle(true, onMin, offMin);
            appState.update('coverFan.onMinutes', onMin);
            appState.update('coverFan.offMinutes', offMin);
            hideInd();
        } catch (e) { showInd('Błąd!'); console.error(e); }
    };
    onInp.addEventListener('change', saveCycleTimes);
    offInp.addEventListener('change', saveCycleTimes);

    return card;
}
