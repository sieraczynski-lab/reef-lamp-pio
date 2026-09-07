// Główny kod aplikacji
document.addEventListener('DOMContentLoaded', () => {
    console.log('DOMContentLoaded event fired');

    // Inicjalizacja komponentów
    const channelComponents = [];
    const groupComponents = [];
    let fanComponent = null;

    // Obsługa zakładek
    function showTab(tabId) {
        console.log('Showing tab:', tabId);

        // Znajdź wszystkie elementy
        const tabBtns = document.querySelectorAll('.tab-btn');
        const tabContents = document.querySelectorAll('.tab-content');

        console.log('Found buttons:', tabBtns.length);
        console.log('Found contents:', tabContents.length);

        // Ukryj wszystkie zakładki najpierw
        tabContents.forEach(content => {
            content.style.display = 'none';
            content.classList.remove('active');
        });

        // Usuń klasę active ze wszystkich przycisków
        tabBtns.forEach(btn => {
            btn.classList.remove('active');
        });

        // Aktywuj wybraną zakładkę
        const selectedTab = document.getElementById(tabId);
        const selectedBtn = document.querySelector(`.tab-btn[data-tab="${tabId}"]`);

        console.log('Selected tab:', selectedTab);
        console.log('Selected button:', selectedBtn);

        if (selectedTab) {
            selectedTab.style.display = 'block';
            selectedTab.classList.add('active');
        }

        if (selectedBtn) {
            selectedBtn.classList.add('active');
        }
    }

    // Udostępnij showTab globalnie (index.html używa onclick)
    window.showTab = showTab;

    function initTabs() {
        console.log('Initializing tabs');

        // Dodaj nasłuchiwanie zdarzeń kliknięcia
        const tabBtns = document.querySelectorAll('.tab-btn');
        tabBtns.forEach(btn => {
            btn.addEventListener('click', (e) => {
                e.preventDefault();
                const tabId = btn.dataset.tab;
                showTab(tabId);
            });
        });

        // Pokaż domyślną zakładkę
        showTab('lights');

        console.log('Tabs initialized');
    }

    // Inicjalizacja kanałów
    function initChannels() {
        console.log('Initializing channels');
        const channelCards = document.querySelectorAll('.channel-card');
        console.log(`Found ${channelCards.length} channel cards`);
        const lightsIndicator = document.getElementById('lights-save-indicator');
        const setLightsIndicator = (state, text) => {
            if (!lightsIndicator) return;
            lightsIndicator.style.display = text ? 'block' : 'none';
            lightsIndicator.textContent = text || '';
            lightsIndicator.classList.remove('saving', 'error');
            if (state === 'saving') lightsIndicator.classList.add('saving');
            if (state === 'error') lightsIndicator.classList.add('error');
        };

        channelCards.forEach(card => {
            const channelId = parseInt(card.dataset.channel);
            const channel = appState.channels.find(ch => ch.id === channelId);
            if (!channel) return;

            const slider = card.querySelector('.brightness-slider');
            const value = card.querySelector('.brightness-value');
            const timeOn = card.querySelector('.time-on');
            const timeOff = card.querySelector('.time-off');
            const transition = card.querySelector('.transition-time');

            // Funkcja pomocnicza: odśwież całą kartę z appState
            const syncCard = () => {
                const ch = appState.channels[channelId - 1];
                if (!ch) return;
                if (slider) slider.value = Number(ch.brightness) || 0;
                if (value) value.textContent = `${Number(ch.brightness) || 0}%`;
                if (timeOn) timeOn.value = ch.timeOn || '';
                if (timeOff) timeOff.value = ch.timeOff || '';
                if (transition) transition.value = Number(ch.transition) || 0;
            };
            // Ustaw wartości startowe
            syncCard();

            // Wskaźnik zapisu per karta kanału
            let chIndicator = card.querySelector('.channel-save-indicator');
            if (!chIndicator) {
                chIndicator = document.createElement('div');
                chIndicator.className = 'save-indicator channel-save-indicator';
                chIndicator.style.display = 'none';
                card.appendChild(chIndicator);
            }
            const setChIndicator = (state, text) => {
                if (!chIndicator) return;
                chIndicator.style.display = text ? 'block' : 'none';
                chIndicator.textContent = text || '';
                chIndicator.classList.remove('saving', 'error');
                if (state === 'saving') chIndicator.classList.add('saving');
                if (state === 'error') chIndicator.classList.add('error');
            };

            // Subskrypcja stanu saving
            appState.subscribe((path, value) => {
                if (path === `channels.${channelId - 1}.saving`) {
                    if (value) setChIndicator('saving', 'Zapisywanie…');
                    else { setChIndicator(null, 'Zapisano'); setTimeout(() => setChIndicator(null, ''), 1000); }
                }
                // Po inicjalizacji (appState.initialize) – pełna synchronizacja karty
                if (path === 'initialized') {
                    syncCard();
                }
                // Aktualizacje konkretnych pól kanału
                if (path === `channels.${channelId - 1}.brightness`) {
                    if (slider) slider.value = Number(value) || 0;
                    if (value !== undefined && card.querySelector('.brightness-value')) {
                        card.querySelector('.brightness-value').textContent = `${Number(value) || 0}%`;
                    }
                }
                if (path === `channels.${channelId - 1}.timeOn`) {
                    if (timeOn) timeOn.value = value || '';
                }
                if (path === `channels.${channelId - 1}.timeOff`) {
                    if (timeOff) timeOff.value = value || '';
                }
                if (path === `channels.${channelId - 1}.transition`) {
                    if (transition) transition.value = Number(value) || 0;
                }
            });

            // Dodaj nasłuchiwanie zdarzeń
            slider.addEventListener('input', (e) => {
                const newValue = parseInt(e.target.value);
                value.textContent = `${newValue}%`;
                appState.update(`channels.${channelId - 1}.brightness`, newValue);
            });

            slider.addEventListener('change', async (e) => {
                const newValue = parseInt(e.target.value);
                try {
                    setChIndicator('saving', 'Zapisywanie…');
                    // Plynne przejscie zamiast natychmiastowego skoku jasnosci -
                    // nagla zmiana (np. 10%->50%) potrafi przestraszyc ryby.
                    await setChannelBrightness(channelId, newValue, 1.5);
                    setChIndicator(null, 'Zapisano');
                    setTimeout(() => setChIndicator(null, ''), 500);
                } catch (err) {
                    console.error('setChannelBrightness failed', err);
                    setChIndicator('error', 'Błąd zapisu');
                }
            });

            timeOn.addEventListener('change', async (e) => {
                const newTimeOn = e.target.value;
                appState.update(`channels.${channelId - 1}.timeOn`, newTimeOn);
                // autosave times z debounce
                try {
                    setChIndicator('saving', 'Zapisywanie…');
                    const [onH, onM] = String(newTimeOn).split(':').map(Number);
                    const [offH, offM] = String(appState.channels[channelId - 1].timeOff).split(':').map(Number);
                    const tr = parseInt(appState.channels[channelId - 1].transition);
                    await setChannelTimes(channelId, onH, onM, offH, offM, tr);
                    setChIndicator(null, 'Zapisano');
                    setTimeout(() => setChIndicator(null, ''), 1000);
                } catch (err) { console.error('setChannelTimes (timeOn) failed', err); setChIndicator('error', 'Błąd zapisu'); }
            });

            timeOff.addEventListener('change', async (e) => {
                const newTimeOff = e.target.value;
                appState.update(`channels.${channelId - 1}.timeOff`, newTimeOff);
                // autosave times z debounce
                try {
                    setChIndicator('saving', 'Zapisywanie…');
                    const [onH, onM] = String(appState.channels[channelId - 1].timeOn).split(':').map(Number);
                    const [offH, offM] = String(newTimeOff).split(':').map(Number);
                    const tr = parseInt(appState.channels[channelId - 1].transition);
                    await setChannelTimes(channelId, onH, onM, offH, offM, tr);
                    setChIndicator(null, 'Zapisano');
                    setTimeout(() => setChIndicator(null, ''), 1000);
                } catch (err) { console.error('setChannelTimes (timeOff) failed', err); setChIndicator('error', 'Błąd zapisu'); }
            });

            transition.addEventListener('change', async (e) => {
                const newTr = parseInt(e.target.value);
                appState.update(`channels.${channelId - 1}.transition`, newTr);
                // autosave times z debounce (z nowym transition)
                try {
                    setChIndicator('saving', 'Zapisywanie…');
                    const [onH, onM] = String(appState.channels[channelId - 1].timeOn).split(':').map(Number);
                    const [offH, offM] = String(appState.channels[channelId - 1].timeOff).split(':').map(Number);
                    await setChannelTimes(channelId, onH, onM, offH, offM, newTr);
                    setChIndicator(null, 'Zapisano');
                    setTimeout(() => setChIndicator(null, ''), 1000);
                } catch (err) { console.error('setChannelTimes (transition) failed', err); setChIndicator('error', 'Błąd zapisu'); }
            });
        });
    }

    // Inicjalizacja grup
    function initGroups() {
        console.log('Initializing groups');
        const groupsContainer = document.querySelector('.groups-list');
        const addGroupBtn = document.getElementById('add-group');

        if (!groupsContainer) {
            console.error('Groups container not found');
            return;
        }

        if (!addGroupBtn) {
            console.error('Add group button not found');
            return;
        }

        console.log('Found groups container and add button');

        // Persistencja grup na urządzeniu (REST)
        function groupsToPayload(groups) {
            // maska bitowa kanałów: bit (id-1)
            return groups.map(g => {
                let mask = 0;
                (g.channels || []).forEach(ch => { if (ch >= 1 && ch <= 32) mask |= (1 << (ch - 1)); });
                return {
                    id: g.id,
                    name: g.name || `Grupa ${g.id}`,
                    mask,
                    brightness: Number(g.brightness) || 0,
                    timeOn: g.timeOn || '06:00',
                    timeOff: g.timeOff || '18:00',
                    transition: Number(g.transition) || 30,
                };
            });
        }
        function payloadToGroups(payload) {
            if (!Array.isArray(payload)) return [];
            return payload.map((p, idx) => {
                const channels = [];
                let mask = Number(p.mask) || 0;
                for (let i = 0; i < 11; i++) { if (mask & (1 << i)) channels.push(i + 1); }
                return {
                    id: Number(p.id) || (idx + 1),
                    name: p.name || `Grupa ${Number(p.id) || (idx + 1)}`,
                    channels,
                    brightness: Number(p.brightness) || 0,
                    timeOn: p.timeOn || '06:00',
                    timeOff: p.timeOff || '18:00',
                    transition: Number(p.transition) || 30,
                };
            });
        }
        async function saveGroups() {
            try { await apiClient.setGroups(groupsToPayload(appState.groups)); }
            catch (e) { console.warn('Nie udało się zapisać grup na urządzeniu', e); }
        }
        async function loadGroups() {
            try {
                const payload = await apiClient.getGroups();
                appState.groups = payloadToGroups(payload);
                // renumeracja
                appState.groups.forEach((g, i) => { g.id = i + 1; if (/^Grupa\s+\d+$/i.test(g.name)) g.name = `Grupa ${g.id}`; });
            } catch (e) { console.warn('Nie udało się pobrać grup z urządzenia', e); }
        }

        // Helpery: zastosowanie ustawień grupy do kanałów (UI + backend)
        async function applyGroupBrightness(group) {
            const value = Number(group.brightness) || 0;
            for (const channelId of group.channels) {
                appState.update(`channels.${channelId - 1}.brightness`, value);
                try { await setChannelBrightness(channelId, value); } catch (e) { console.error('Błąd ustawiania jasności kanału', channelId, e); }
            }
        }
        async function applyGroupTimes(group) {
            const [onH, onM] = String(group.timeOn || '06:00').split(':').map(Number);
            const [offH, offM] = String(group.timeOff || '18:00').split(':').map(Number);
            const tr = parseInt(group.transition);
            for (const channelId of group.channels) {
                appState.update(`channels.${channelId - 1}.timeOn`, group.timeOn);
                appState.update(`channels.${channelId - 1}.timeOff`, group.timeOff);
                appState.update(`channels.${channelId - 1}.transition`, tr);
                try { await setChannelTimes(channelId, onH, onM, offH, offM, tr); } catch (e) { console.error('Błąd ustawiania czasu kanału', channelId, e); }
            }
        }

        addGroupBtn.addEventListener('click', () => {
            if (appState.groups.length >= 6) {
                alert('Maksymalna liczba grup: 6');
                return;
            }

            const newGroup = {
                id: appState.groups.length + 1,
                name: `Grupa ${appState.groups.length + 1}`,
                channels: [],
                brightness: 0,
                timeOn: '06:00',
                timeOff: '18:00',
                transition: 30
            };

            appState.groups.push(newGroup);
            saveGroups();
            updateGroupsUI();
        });

        function updateGroupsUI() {
            if (!groupsContainer) return;
            groupsContainer.innerHTML = '';

            appState.groups.forEach(group => {
                const groupElement = document.createElement('div');
                groupElement.className = 'group-item';

                // Zbuduj HTML kanałów z walidacją unikalności
                const channelsHtml = appState.channels.map(channel => {
                    const ownerGroup = appState.groups.find(g => g.id !== group.id && g.channels.includes(channel.id));
                    const isChecked = group.channels.includes(channel.id);
                    const isDisabled = !!ownerGroup && !isChecked; // pozwól odznaczyć jeśli to ta grupa, ale blokuj zaznaczanie gdy zajęty gdzie indziej
                    const disabledAttr = isDisabled ? 'disabled' : '';
                    const itemClass = `channel-checkbox ${isDisabled ? 'disabled' : ''}`;
                    const note = ownerGroup && !isChecked ? `<span class="channel-note">Użyty w: ${ownerGroup.name}</span>` : '';
                    const labelText = channel.wavelength ? `${channel.name} (${channel.wavelength})` : channel.name;
                    return `
                                <div class="${itemClass}">
                                    <input type="checkbox" id="group${group.id}-channel${channel.id}" value="${channel.id}" ${isChecked ? 'checked' : ''} ${disabledAttr}>
                                    <label class="channel-label ch-${channel.id}" for="group${group.id}-channel${channel.id}">${labelText}</label>
                                    ${note}
                                </div>
                            `;
                }).join('');

                groupElement.innerHTML = `
                    <div class="group-header">
                        <input class="group-name-input" value="${group.name}" title="Nazwa grupy" placeholder="Nazwa grupy"/>
                    </div>
                    <div class="group-channels">
                        <div class="channel-select">
                            ${channelsHtml}
                        </div>
                    </div>
                    <div class="group-controls">
                        <div class="brightness-control">
                            <input type="range" min="0" max="100" value="${group.brightness}" class="group-brightness-slider">
                            <div class="group-brightness-value">${group.brightness}%</div>
                        </div>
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
                        <div class="group-actions">
                            <button class="control-btn group-off">Wyłącz grupę</button>
                            <button class="control-btn danger">Usuń grupę</button>
                        </div>
                    </div>
                `;

                const brightnessSlider = groupElement.querySelector('.group-brightness-slider');
                const brightnessValue = groupElement.querySelector('.group-brightness-value');
                const nameInput = groupElement.querySelector('.group-name-input');
                const timeOn = groupElement.querySelector('.group-time-on');
                const timeOff = groupElement.querySelector('.group-time-off');
                const transitionTime = groupElement.querySelector('.group-transition-time');
                const offBtn = groupElement.querySelector('.control-btn.group-off');
                const deleteBtn = groupElement.querySelector('.control-btn.danger');
                offBtn?.addEventListener('click', async () => {
                    // Usuń wszystkie kanały z tej grupy, zachowując ustawienia grupy i kanałów
                    group.channels = [];
                    try { await apiClient.setGroupPartial({ id: group.id, mask: 0 }); } catch { }
                    updateGroupsUI();
                });
                const checkboxes = groupElement.querySelectorAll('.channel-checkbox input');

                // Zmiana nazwy grupy – zapis częściowy do urządzenia
                nameInput?.addEventListener('change', async (e) => {
                    const newName = (e.target.value || '').trim() || `Grupa ${group.id}`;
                    group.name = newName;
                    try { await apiClient.setGroupPartial({ id: group.id, name: newName }); } catch { }
                    // Odśwież etykiety „Użyty w: …” w innych grupach
                    updateGroupsUI();
                });

                brightnessSlider?.addEventListener('input', async (e) => {
                    const value = parseInt(e.target.value);
                    if (brightnessValue) brightnessValue.textContent = `${value}%`;
                    group.brightness = value;
                    await applyGroupBrightness(group);
                    try { await apiClient.setGroupPartial({ id: group.id, brightness: value }); } catch { }
                });

                timeOn?.addEventListener('change', async (e) => {
                    group.timeOn = e.target.value;
                    await applyGroupTimes(group);
                    const [onH, onM] = String(group.timeOn).split(':').map(Number);
                    try { await apiClient.setGroupPartial({ id: group.id, on_h: onH, on_m: onM }); } catch { }
                });

                timeOff?.addEventListener('change', async (e) => {
                    group.timeOff = e.target.value;
                    await applyGroupTimes(group);
                    const [offH, offM] = String(group.timeOff).split(':').map(Number);
                    try { await apiClient.setGroupPartial({ id: group.id, off_h: offH, off_m: offM }); } catch { }
                });

                transitionTime?.addEventListener('change', async (e) => {
                    group.transition = parseInt(e.target.value);
                    await applyGroupTimes(group);
                    try { await apiClient.setGroupPartial({ id: group.id, tr: group.transition }); } catch { }
                });

                deleteBtn?.addEventListener('click', async () => {
                    if (confirm('Czy na pewno chcesz usunąć tę grupę?')) {
                        // Usuń grupę
                        appState.groups = appState.groups.filter(g => g.id !== group.id);
                        // Przenumeruj pozostałe grupy: id = kolejny numer, name = "Grupa X"
                        appState.groups.forEach((g, idx) => {
                            g.id = idx + 1;
                            if (!g.name || /^Grupa\s+\d+$/i.test(g.name)) {
                                // jeśli nazwa była domyślna lub pusta, ustaw domyślną na podstawie nowego ID
                                g.name = `Grupa ${g.id}`;
                            } else {
                                // jeśli nazwa była niestandardowa, możesz opcjonalnie zachować ją bez zmiany
                                // pozostawiamy bez modyfikacji
                            }
                        });
                        // po przenumerowaniu nie zmieniamy niestandardowych nazw
                        await saveGroups();
                        updateGroupsUI();
                    }
                });

                checkboxes.forEach(checkbox => {
                    checkbox.addEventListener('change', async (e) => {
                        const channelId = parseInt(e.target.value);
                        // Sprawdź, czy kanał nie jest już użyty w innej grupie
                        const ownerGroup = appState.groups.find(g => g.id !== group.id && g.channels.includes(channelId));
                        if (e.target.checked) {
                            if (ownerGroup) {
                                // Cofnij zmianę i pokaż komunikat
                                e.target.checked = false;
                                showToast(`Kanał ${channelId} jest już użyty w: ${ownerGroup.name}`, 'error');
                                return;
                            }
                            if (!group.channels.includes(channelId)) {
                                group.channels.push(channelId);
                                // zastosuj bieżące ustawienia grupy do nowo dodanego kanału (UI + backend)
                                try {
                                    appState.update(`channels.${channelId - 1}.brightness`, group.brightness);
                                    await setChannelBrightness(channelId, group.brightness);
                                    const [onH, onM] = String(group.timeOn || '06:00').split(':').map(Number);
                                    const [offH, offM] = String(group.timeOff || '18:00').split(':').map(Number);
                                    await setChannelTimes(channelId, onH, onM, offH, offM, parseInt(group.transition));
                                } catch (err) {
                                    console.error('Błąd stosowania ustawień grupy dla kanału', channelId, err);
                                }
                            }
                        } else {
                            group.channels = group.channels.filter(id => id !== channelId);
                        }
                        // policz maskę i zapisz częściowo
                        const mask = (group.channels || []).reduce((m, ch) => m | (1 << (ch - 1)), 0);
                        try { await apiClient.setGroupPartial({ id: group.id, mask }); } catch { }
                        // Przerysuj, by odblokować/zablokować checkboxy w innych grupach
                        updateGroupsUI();
                    });
                });

                groupsContainer.appendChild(groupElement);
            });
        }

        // Wczytaj stan grup z urządzenia i zaktualizuj interfejs
        loadGroups().then(updateGroupsUI);
    }

    // Inicjalizacja wentylatora (nowy model ON/OFF)
    function initFan() {
        console.log('Initializing fan (ON/OFF mode)');

        const container = document.getElementById('fan-component-container');
        if (!container) {
            console.error('Fan component container not found');
            return;
        }

        // Utwórz nowy FanComponent
        fanComponent = new FanComponent(appState.fan);
        const fanElement = fanComponent.createFanElement();
        container.appendChild(fanElement);

        // Dodaj kartę wentylatora obudowy pod główną
        const coverCard = createCoverFanCard(appState.coverFan);
        container.appendChild(coverCard);

        // Zapisz referencję dla globalnego dostępu
        window.fanComponent = fanComponent;

        console.log('Fan component (ON/OFF) initialized');
    }

    // Inicjalizacja globalnych kontrolek (Wszystkie Włącz/Wyłącz + globalna jasność)
    function initGlobalControls() {
        try {
            const btnOn = document.getElementById('all-on');
            const btnOff = document.getElementById('all-off');
            const btnSchedule = document.getElementById('schedule-apply');
            const slider = document.getElementById('global-brightness-slider');
            const label = document.getElementById('global-brightness-value');
            // Helper: zastosuj efektywną jasność do kart kanałów (UI) bez zmiany zapisanych wartości
            const applyEffectiveBrightnessToCards = (percent) => {
                const v = Math.max(0, Math.min(100, Number(percent) || 0));
                document.querySelectorAll('.channel-card').forEach(card => {
                    const cid = Number(card.dataset.channel);
                    const base = Number((window.appState?.channels?.[cid - 1]?.brightness) ?? 0);
                    const eff = Math.round((base * v) / 100);
                    const valEl = card.querySelector('.brightness-value');
                    if (valEl) valEl.textContent = `${eff}%`;
                    const sliderEl = card.querySelector('.brightness-slider');
                    if (sliderEl) sliderEl.value = eff;
                });
            };
            const updateGlobalLabel = (value, suffix = '') => {
                if (!label) return;
                const safe = Math.round(Math.max(0, Math.min(100, Number(value) || 0)));
                label.textContent = suffix ? `${safe}% ${suffix}` : `${safe}%`;
            };
            const syncGlobalBrightnessFromDevice = async (quiet = false) => {
                if (!slider) return;
                try {
                    const status = await apiClient.getGlobalBrightnessStatus();
                    if (!status) return;
                    const factor = Math.max(0, Math.min(1, Number(status.factor ?? (status.percent ?? 100) / 100)));
                    const percent = Math.round(factor * 100);
                    slider.value = percent;
                    updateGlobalLabel(percent);
                    applyEffectiveBrightnessToCards(percent);
                    if (window.timelineChart?.setGlobalFactor) window.timelineChart.setGlobalFactor(factor);
                } catch (err) {
                    if (!quiet) console.warn('global_brightness_status failed', err);
                }
            };
            if (btnOn) btnOn.addEventListener('click', async () => {
                try {
                    // Unmute global brightness, inaczej harmonogram (który respektuje global mute)
                    // może wyglądać jak "nie działa", bo wszystko jest mnożone przez 0.
                    // Płynne przejście (jak suwak) - bez tego skok jasności na 11 kanałach
                    // naraz potrafił dać na tyle duży skok poboru prądu, że ESP tracił WiFi.
                    try { await apiClient.setGlobalBrightness(100, 1.5); } catch { }
                    await apiClient.setAllOn();
                    // Ustaw globalny mnożnik = 1 i odśwież wykres
                    if (window.timelineChart?.setGlobalFactor) window.timelineChart.setGlobalFactor(1.0);
                    // Zastosuj 100% efektywnej jasności na kartach kanałów
                    applyEffectiveBrightnessToCards(100);
                    await syncGlobalBrightnessFromDevice(true);
                    // Opcjonalnie odśwież status (energia/schedule) i wykres danych wejściowych
                    try { if (window.refreshStatus) await window.refreshStatus(); } catch { }
                } catch (e) { console.error('all_on failed', e); }
            });
            if (btnOff) btnOff.addEventListener('click', async () => {
                try {
                    // Mute global brightness: zatrzymuje świecenie i harmonogram w sposób spójny.
                    // Płynne przejście (jak suwak) - patrz komentarz przy btnOn.
                    try { await apiClient.setGlobalBrightness(0, 1.5); } catch { }
                    await apiClient.setAllOff();
                    // Globalny mnożnik = 0 (ciemno) i odśwież wykres
                    if (window.timelineChart?.setGlobalFactor) window.timelineChart.setGlobalFactor(0.0);
                    // Zastosuj 0% efektywnej jasności na kartach
                    applyEffectiveBrightnessToCards(0);
                    await syncGlobalBrightnessFromDevice(true);
                    try { if (window.refreshStatus) await window.refreshStatus(); } catch { }
                } catch (e) { console.error('all_off failed', e); }
            });

            if (btnSchedule) btnSchedule.addEventListener('click', async () => {
                try {
                    await apiClient.applySchedule();
                    // Harmonogram odmutowuje global brightness w firmware (factor=1) i przelicza kanały natychmiast.
                    if (window.timelineChart?.setGlobalFactor) window.timelineChart.setGlobalFactor(1.0);
                    await syncGlobalBrightnessFromDevice(true);
                    try { if (window.refreshStatus) await window.refreshStatus(); } catch { }
                    showToast('Włączono tryb: Harmonogram');
                } catch (e) {
                    console.error('schedule_apply failed', e);
                    showToast('Błąd: Harmonogram', 'error');
                }
            });
            // Debounced handler – ogranicza liczbę requestów przy przesuwaniu suwaka
            let gbTimer = null;
            const handler = async (e) => {
                const v = Number(e.target.value);
                updateGlobalLabel(v, '⏳');
                // Pokaż „efektywną” jasność na kartach kanałów i odśwież wykres przez globalFactor
                try {
                    applyEffectiveBrightnessToCards(v);
                    if (window.timelineChart?.setGlobalFactor) window.timelineChart.setGlobalFactor(Math.max(0, Math.min(1, v / 100)));
                } catch { }
                // Debounce żądania do backendu
                if (gbTimer) clearTimeout(gbTimer);
                gbTimer = setTimeout(async () => {
                    try {
                        // Plynne przejscie - zmiana globalnej jasnosci dotyka od razu
                        // wszystkich kanalow, wiec nagly skok byłby jeszcze bardziej odczuwalny.
                        await apiClient.setGlobalBrightness(v, 1.5);
                        await syncGlobalBrightnessFromDevice(true);
                    } catch (e2) {
                        console.error('global_brightness failed', e2);
                        updateGlobalLabel(v, '⚠');
                    }
                }, 250);
            };
            if (slider) {
                slider.addEventListener('input', handler);
                slider.addEventListener('change', handler);
                slider.addEventListener('mouseup', handler);
                slider.addEventListener('touchend', handler);
                // Połączenie startowe: odczytaj faktyczną wartość z urządzenia
                syncGlobalBrightnessFromDevice(true);
            }
        } catch (e) { console.error('initGlobalControls error', e); }
    }

    // Inicjalizacja wszystkich komponentów
    console.log('Starting initialization');
    initTabs();
    initChannels();
    initGroups();
    initFan();
    initGlobalControls();
    // Inicjalizacja zakładki Efekty
    try {
        const effectPanels = document.querySelectorAll('#effects .effect-item');
        const buildChannelCheckboxes = (container) => {
            if (!container) return;
            container.innerHTML = (appState.channels || []).map(ch => {
                const labelText = ch.wavelength ? `${ch.name} (${ch.wavelength})` : ch.name;
                return `
                <label class="channel-checkbox">
                    <input type="checkbox" value="${ch.id}">
                    <span class="channel-label ch-${ch.id}">${labelText}</span>
                </label>`;
            }).join('');
        };
        const selectedMask = (panel) => {
            const ids = Array.from(panel.querySelectorAll('[data-role="channels"] input:checked')).map(i => Number(i.value));
            return ids.reduce((m, ch) => (m | (1 << (ch - 1))), 0);
        };
        const formatMinutes = (min) => {
            if (typeof min !== 'number' || min < 0) return '--:--';
            const hours = Math.floor(min / 60);
            const minutes = min % 60;
            return `${String(hours).padStart(2, '0')}:${String(minutes).padStart(2, '0')}`;
        };
        const applyMaskToPanel = (panel, mask) => {
            if (!panel || typeof mask !== 'number') return;
            panel.querySelectorAll('[data-role="channels"] input').forEach(inp => {
                const cid = Number(inp.value);
                inp.checked = !!(mask & (1 << (cid - 1)));
            });
        };
        const loadMoonStatus = async () => {
            try {
                const st = await apiClient.getMoonStatus();
                const panel = document.getElementById('effect-moon');
                if (!panel || !st) return;
                const intensityEl = panel.querySelector('.effect-intensity');
                if (intensityEl && typeof st.intensity === 'number') intensityEl.value = Number(st.intensity);
                const activeBadge = panel.querySelector('.moon-badge-active');
                if (activeBadge) {
                    activeBadge.textContent = st.active ? 'aktywny' : 'nieaktywny';
                    activeBadge.classList.toggle('on', !!st.active);
                }
                const nightStartEl = panel.querySelector('.moon-night-start');
                const nightEndEl = panel.querySelector('.moon-night-end');
                const transitionEl = panel.querySelector('.moon-transition');
                if (nightStartEl && typeof st.night_start_min === 'number') nightStartEl.value = st.night_start_min;
                if (nightEndEl && typeof st.night_end_min === 'number') nightEndEl.value = st.night_end_min;
                if (transitionEl && typeof st.transition_sec === 'number') transitionEl.value = st.transition_sec;
                // Statusy tekstowe
                const phaseEl = panel.querySelector('.moon-phase');
                const rsEl = panel.querySelector('.moon-rise-set');
                const lastEl = panel.querySelector('.moon-last-sync');
                if (phaseEl && typeof st.phase === 'number') phaseEl.textContent = `Faza: ${(st.phase * 100).toFixed(0)}%`;
                if (rsEl) rsEl.textContent = `Wschód: ${st.rise || '--'}, Zachód: ${st.set || '--'}`;
                if (lastEl && st.last_sync) lastEl.textContent = `Ostatnia sync: ${st.last_sync}`;
                applyMaskToPanel(panel, st.channels_mask);
            } catch (e) { console.warn('getMoonStatus failed', e); }
        };
        const loadStormStatus = async () => {
            try {
                const st = await apiClient.getStormStatus();
                const panel = document.getElementById('effect-storm');
                if (!panel || !st) return;
                const intensityEl = panel.querySelector('.effect-intensity');
                if (intensityEl && typeof st.intensity === 'number') intensityEl.value = Number(st.intensity);
                const daysEl = panel.querySelector('.storm-days');
                if (daysEl && typeof st.days === 'number') daysEl.value = Number(st.days);
                const durationEl = panel.querySelector('.storm-duration');
                if (durationEl && typeof st.duration_min === 'number') durationEl.value = Number(st.duration_min);
                const randomEl = panel.querySelector('.storm-random');
                if (randomEl && typeof st.random !== 'undefined') randomEl.checked = !!st.random;
                const transitionEl = panel.querySelector('.storm-transition');
                if (transitionEl && typeof st.transition_sec === 'number') transitionEl.value = Number(st.transition_sec);
                const badge = panel.querySelector('.storm-badge');
                if (badge) {
                    badge.textContent = st.active ? 'aktywna' : 'spoczynkowa';
                    badge.classList.toggle('on', !!st.active);
                }
                const nextEl = panel.querySelector('.storm-next');
                if (nextEl) nextEl.textContent = st.next_start || formatMinutes(st.next_start_min);
                const remainingEl = panel.querySelector('.storm-remaining');
                if (remainingEl) remainingEl.textContent = (typeof st.remaining_min === 'number' && st.remaining_min >= 0) ? `${st.remaining_min} min` : '--';
                applyMaskToPanel(panel, st.mask ?? st.channels_mask);
            } catch (e) { console.warn('getStormStatus failed', e); }
        };
        const loadCloudsStatus = async () => {
            try {
                const st = await apiClient.getCloudsStatus();
                const panel = document.getElementById('effect-clouds');
                if (!panel || !st) return;
                const intensityEl = panel.querySelector('.effect-intensity');
                if (intensityEl && typeof st.intensity === 'number') intensityEl.value = Number(st.intensity);
                const daysEl = panel.querySelector('.clouds-days');
                if (daysEl && typeof st.days === 'number') daysEl.value = Number(st.days);
                const durationEl = panel.querySelector('.clouds-duration');
                if (durationEl && typeof st.duration_min === 'number') durationEl.value = Number(st.duration_min);
                const randomEl = panel.querySelector('.clouds-random');
                if (randomEl && typeof st.random !== 'undefined') randomEl.checked = !!st.random;
                const transitionEl = panel.querySelector('.clouds-transition');
                if (transitionEl && typeof st.transition_sec === 'number') transitionEl.value = Number(st.transition_sec);
                const badge = panel.querySelector('.clouds-badge');
                if (badge) {
                    badge.textContent = st.active ? 'aktywne' : 'spoczynkowe';
                    badge.classList.toggle('on', !!st.active);
                }
                const nextEl = panel.querySelector('.clouds-next');
                if (nextEl) nextEl.textContent = st.next_start || formatMinutes(st.next_start_min);
                const remainingEl = panel.querySelector('.clouds-remaining');
                if (remainingEl) remainingEl.textContent = (typeof st.remaining_min === 'number' && st.remaining_min >= 0) ? `${st.remaining_min} min` : '--';
                applyMaskToPanel(panel, st.mask ?? st.channels_mask);
            } catch (e) { console.warn('getCloudsStatus failed', e); }
        };
        effectPanels.forEach(panel => {
            const chSel = panel.querySelector('[data-role="channels"]');
            buildChannelCheckboxes(chSel);
            // Handlery przycisków – na razie log do konsoli, gotowe pod późniejsze API
            panel.querySelectorAll('button[data-action]')?.forEach(btn => {
                btn.addEventListener('click', async () => {
                    const action = btn.getAttribute('data-action');
                    const id = panel.id;
                    const selected = Array.from(panel.querySelectorAll('[data-role="channels"] input:checked')).map(i => Number(i.value));
                    const intensityEl = panel.querySelector('.effect-intensity');
                    const intensity = intensityEl ? Number(intensityEl.value) : undefined;
                    const payload = { effect: id, action, channels: selected, intensity };
                    // Dodatkowe pola dla burzy/chmur
                    if (id === 'effect-storm') {
                        payload.days = Number(panel.querySelector('.storm-days')?.value || 0);
                        payload.duration = Number(panel.querySelector('.storm-duration')?.value || 0);
                        payload.random = !!panel.querySelector('.storm-random')?.checked;
                        payload.transition = Number(panel.querySelector('.storm-transition')?.value || 0);
                    }
                    if (id === 'effect-clouds') {
                        payload.days = Number(panel.querySelector('.clouds-days')?.value || 0);
                        payload.duration = Number(panel.querySelector('.clouds-duration')?.value || 0);
                        payload.random = !!panel.querySelector('.clouds-random')?.checked;
                        payload.transition = Number(panel.querySelector('.clouds-transition')?.value || 0);
                    }
                    try {
                        if (id === 'effect-moon') {
                            if (action === 'enable' || action === 'disable') {
                                const nightStart = Number(panel.querySelector('.moon-night-start')?.value || 0);
                                const nightEnd = Number(panel.querySelector('.moon-night-end')?.value || 0);
                                const transition = Number(panel.querySelector('.moon-transition')?.value || 0);
                                await apiClient.setMoonConfig({
                                    enabled: action === 'enable',
                                    intensity,
                                    mask: selectedMask(panel),
                                    nightStart,
                                    nightEnd,
                                    transition
                                });
                                // Natychmiastowe przeliczenie efektu (bez czekania na tick z time.yaml)
                                await apiClient.applyMoon();
                                await loadMoonStatus();
                                showToast(`Księżyc: ${action === 'enable' ? 'włączono' : 'wyłączono'}`);
                            } else if (action === 'sync-moon') {
                                await apiClient.syncMoon();
                                await apiClient.applyMoon();
                                await loadMoonStatus();
                                showToast('Zsynchronizowano fazy księżyca');
                            }
                        } else if (id === 'effect-storm') {
                            if (action === 'enable' || action === 'disable') {
                                await apiClient.setStormConfig({
                                    enabled: action === 'enable', intensity: payload.intensity,
                                    days: payload.days, duration: payload.duration,
                                    random: payload.random, mask: selectedMask(panel),
                                    transition: payload.transition
                                });
                                await loadStormStatus();
                                showToast(`Burza: ${action === 'enable' ? 'włączona' : 'wyłączona'}`);
                            } else if (action === 'trigger-now') {
                                await apiClient.triggerStorm();
                                await loadStormStatus();
                                showToast('Wywołano efekt burzy');
                            }
                        } else if (id === 'effect-clouds') {
                            if (action === 'enable' || action === 'disable') {
                                await apiClient.setCloudsConfig({
                                    enabled: action === 'enable', intensity: payload.intensity,
                                    days: payload.days, duration: payload.duration,
                                    random: payload.random, mask: selectedMask(panel),
                                    transition: payload.transition
                                });
                                await loadCloudsStatus();
                                showToast(`Chmury: ${action === 'enable' ? 'włączone' : 'wyłączone'}`);
                            } else if (action === 'trigger-now') {
                                await apiClient.triggerClouds();
                                await loadCloudsStatus();
                                showToast('Wywołano efekt chmur');
                            }
                        }
                    } catch (e) {
                        console.error('Effect action failed', payload, e);
                        showToast('Błąd wykonania akcji efektu', 'error');
                    }
                });
            });
        });
        // Wczytaj wstępne statusy efektów
        loadMoonStatus();
        loadStormStatus();
        loadCloudsStatus();
    } catch (e) { console.warn('Effects init failed', e); }
    console.log('Initialization complete');

    // Subskrybuj zmiany stanu
    appState.subscribe((path, value) => {
        // Aktualizacja komponentów kanałów
        if (path.startsWith('channels.')) {
            const channelId = parseInt(path.split('.')[1]);
            channelComponents[channelId]?.update(path, value);
        }

        // Aktualizacja komponentów grup
        else if (path.startsWith('groups.')) {
            const groupId = parseInt(path.split('.')[1]);
            const groupComponent = groupComponents.find(c => c.group.id === groupId + 1);
            groupComponent?.update(path, value);
        }

        // Aktualizacja komponentu wentylatora
        else if (path.startsWith('fan.')) {
            fanComponent?.update(path, value);
        }
        // Aktualizacja karty wentylatora obudowy
        else if (path.startsWith('coverFan.')) {
            // re-render reaktywny: przekazujemy do createCoverFanCard nie ma ref –
            // obsługujemy przez bezpośredną manipulację DOM (obsługa w createCoverFanCard)
            const el = document.querySelector('.cover-fan-card');
            if (!el) return;
            const key = path.split('.')[1]; // np. 'speed'
            if (key === 'speed') {
                const sl = el.querySelector('.cover-fan-speed-slider');
                const lb = el.querySelector('.cover-fan-speed-label');
                if (sl) sl.value = value;
                if (lb) lb.textContent = `${value}%`;
            } else if (key === 'cycleEnabled') {
                const btn = el.querySelector('.cover-fan-cycle-toggle');
                const badge = el.querySelector('.cover-fan-cycle-badge');
                if (btn) btn.textContent = value ? 'Wyłącz cykl' : 'Włącz cykl';
                if (badge) {
                    badge.textContent = value ? 'CYKL' : 'RĘCZNY';
                    badge.className = 'cover-fan-cycle-badge ' + (value ? 'badge-cycle' : 'badge-manual');
                }
            } else if (key === 'cycleRemaining') {
                const rem = el.querySelector('.cover-fan-cycle-remaining');
                if (rem) rem.textContent = value >= 0 ? `${value} min do zmiany fazy` : '—';
            } else if (key === 'cyclePhase') {
                const ph = el.querySelector('.cover-fan-cycle-phase');
                if (ph) ph.textContent = value === 1 ? 'faza: PRACA' : 'faza: PRZERWA';
            } else if (key === 'onMinutes') {
                const inp = el.querySelector('.cover-fan-on-min');
                if (inp) inp.value = value;
            } else if (key === 'offMinutes') {
                const inp = el.querySelector('.cover-fan-off-min');
                if (inp) inp.value = value;
            }
        }
    });

    // Sekcja: zakładka Status
    async function refreshStatus() {
        try {
            const [energy, schedule, fanCfg, fanState, tempRaw, coverFanCfg] = await Promise.all([
                apiClient.getEnergyStatus(),
                apiClient.getSchedule(),
                apiClient.getFanConfig(),
                // aktualny stan wentylatora (temp + speed); fallback do /api/temperature
                apiClient.getFanState().catch(() => null),
                apiClient.getTemperature().catch(() => null),
                apiClient.getCoverFanConfig().catch(() => null)
            ]);
            // Energia
            if (energy) {
                appState.energy = energy;
                const f = (n, digits = 2) => (typeof n === 'number' ? n.toFixed(digits) : '--');
                const powerEl = document.getElementById('st-power');
                const dailyEl = document.getElementById('st-daily');
                const totalEl = document.getElementById('st-total');
                const totalKwhEl = document.getElementById('st-total-kwh');
                if (powerEl) powerEl.textContent = `${f(energy.power_w)} W`;
                if (dailyEl) dailyEl.textContent = `${f(energy.energy_wh_daily)} Wh`;
                if (totalEl) totalEl.textContent = `${f(energy.energy_wh_total)} Wh`;
                if (totalKwhEl) totalKwhEl.textContent = `${f(energy.energy_kwh_total, 3)} kWh`;
                // dopisz próbkę do historii i zrenderuj wykres
                if (typeof energy.energy_wh_daily === 'number') {
                    appState.pushEnergySample(energy.energy_wh_daily);
                    renderEnergySparkline(appState.getEnergySeries());
                }
            }
            // Fan config + aktualny stan (nowy model ON/OFF)
            if (fanCfg) {
                const stateEl = document.getElementById('st-fan-state');
                const tempEl = document.getElementById('st-fan-temp');
                const thresholdEl = document.getElementById('st-fan-threshold');

                // Odczytaj najświeższą temperaturę
                let curTemp = Number(appState.fan.currentTemp ?? 0);
                if (fanState && typeof fanState.temperature === 'number' && !Number.isNaN(fanState.temperature)) {
                    curTemp = Number(fanState.temperature);
                    appState.update('fan.currentTemp', curTemp);
                } else if (tempRaw && typeof tempRaw.temperature === 'number' && !Number.isNaN(tempRaw.temperature)) {
                    curTemp = Number(tempRaw.temperature);
                    appState.update('fan.currentTemp', curTemp);
                }

                // Odczytaj stan ON/OFF
                let isOn = false;
                if (fanState && typeof fanState.is_on === 'boolean') {
                    isOn = fanState.is_on;
                    appState.update('fan.isOn', isOn);
                } else if (fanCfg && typeof fanCfg.current_state === 'number') {
                    isOn = fanCfg.current_state > 0;
                    appState.update('fan.isOn', isOn);
                }

                // Aktualizuj próg temperatury
                if (fanCfg && typeof fanCfg.temp_threshold === 'number') {
                    appState.update('fan.tempThreshold', fanCfg.temp_threshold);
                }

                // Aktualizuj elementy UI
                if (tempEl) tempEl.textContent = `${curTemp.toFixed(1)}°C`;
                if (stateEl) stateEl.textContent = isOn ? 'WŁĄCZONY' : 'WYŁĄCZONY';
                if (thresholdEl && fanCfg.temp_threshold) {
                    thresholdEl.textContent = `${Math.round(fanCfg.temp_threshold)}°C`;
                } else if (thresholdEl) {
                    thresholdEl.textContent = `${Math.round(appState.fan.tempThreshold)}°C`;
                }

                // Ikonka w Statusie – animacja gdy ON
                const icon = document.getElementById('st-fan-icon');
                if (icon) {
                    if (isOn) {
                        icon.classList.add('active');
                        icon.style.animationDuration = '1s'; // stała prędkość dla ON/OFF
                    } else {
                        icon.classList.remove('active');
                        icon.style.animationDuration = '';
                    }
                }
            }
            // Odśwież stan wentylatora obudowy
            if (coverFanCfg) {
                appState.update('coverFan.speed', Math.round(Number(coverFanCfg.speed) || 0));
                appState.update('coverFan.cycleEnabled', Boolean(coverFanCfg.cycle_enabled));
                appState.update('coverFan.onMinutes', Number(coverFanCfg.on_minutes) || 5);
                appState.update('coverFan.offMinutes', Number(coverFanCfg.off_minutes) || 5);
                appState.update('coverFan.cyclePhase', Number(coverFanCfg.cycle_phase));
                appState.update('coverFan.cycleRemaining', Number(coverFanCfg.cycle_remaining));
            }
            // Harmonogram skrót
            const scheduleEl = document.getElementById('st-schedule');
            if (scheduleEl && Array.isArray(schedule)) {
                const toLabel = (sid) => {
                    try {
                        const ch = Array.isArray(appState.channels) ? appState.channels[sid - 1] : null;
                        if (ch && ch.name) {
                            return ch.wavelength ? `${ch.name} (${ch.wavelength})` : ch.name;
                        }
                    } catch { }
                    return `Kanał ${sid}`;
                };
                scheduleEl.innerHTML = schedule.map(s => {
                    const sid = Number(s.channel);
                    return `
                        <div class="schedule-row ch-${sid}">
                            <span>${toLabel(sid)}:</span>
                            <span>${s.timeOn} → ${s.timeOff}</span>
                            <span>tr ${s.transition} min</span>
                        </div>
                    `;
                }).join('');

                // Zaktualizuj appState.channels z harmonogramu po każdym refreshStatus
                schedule.forEach(s => {
                    const channelId = Number(s.channel);
                    const ch = Array.isArray(appState.channels) ? appState.channels[channelId - 1] : null;
                    if (!ch) return;
                    if (s.timeOn) ch.timeOn = s.timeOn;
                    if (s.timeOff) ch.timeOff = s.timeOff;
                    if (typeof s.transition === 'number') ch.transition = s.transition;
                });
            }
        } catch (e) {
            console.error('Błąd odświeżania statusu', e);
        }
    }

    // Inicjalizacja zakładki Status i auto-odświeżanie
    window.refreshStatus = refreshStatus; // Udostępnij globalnie
    refreshStatus();
    setInterval(refreshStatus, 30000);

    // Sparkline energii dziennej
    function renderEnergySparkline(series) {
        const svg = document.getElementById('st-energy-sparkline');
        if (!svg) return;
        // wyczyść
        while (svg.firstChild) svg.removeChild(svg.firstChild);

        const width = svg.clientWidth || svg.parentElement.clientWidth || 300;
        const height = svg.clientHeight || 70;
        const padding = 6;
        const w = Math.max(10, width - padding * 2);
        const h = Math.max(10, height - padding * 2);

        const values = (series || []).map(p => Number(p.dailyWh) || 0);
        const n = values.length;
        if (n === 0) return;

        const min = Math.min(...values);
        const max = Math.max(...values);
        const span = (max - min) || 1; // unikaj dzielenia przez zero

        // skala X równomierna po indeksie
        const stepX = w / Math.max(1, n - 1);
        const points = values.map((v, i) => {
            const x = padding + i * stepX;
            const y = padding + (h - ((v - min) / span) * h);
            return { x, y };
        });

        // area path (opcjonalne podświetlenie)
        const areaPath = document.createElementNS('http://www.w3.org/2000/svg', 'path');
        let dArea = `M ${points[0].x} ${height - padding}`;
        dArea += ` L ${points[0].x} ${points[0].y}`;
        for (let i = 1; i < points.length; i++) dArea += ` L ${points[i].x} ${points[i].y}`;
        dArea += ` L ${points[points.length - 1].x} ${height - padding} Z`;
        areaPath.setAttribute('d', dArea);
        areaPath.setAttribute('fill', 'rgba(0, 212, 255, 0.15)');
        areaPath.setAttribute('stroke', 'none');
        svg.appendChild(areaPath);

        // line path
        const path = document.createElementNS('http://www.w3.org/2000/svg', 'path');
        let d = `M ${points[0].x} ${points[0].y}`;
        for (let i = 1; i < points.length; i++) d += ` L ${points[i].x} ${points[i].y}`;
        path.setAttribute('d', d);
        path.setAttribute('fill', 'none');
        path.setAttribute('stroke', getComputedStyle(document.documentElement).getPropertyValue('--accent') || '#00D4FF');
        path.setAttribute('stroke-width', '2');
        svg.appendChild(path);

        // last point marker
        const last = points[points.length - 1];
        const circle = document.createElementNS('http://www.w3.org/2000/svg', 'circle');
        circle.setAttribute('cx', last.x);
        circle.setAttribute('cy', last.y);
        circle.setAttribute('r', '3');
        circle.setAttribute('fill', '#fff');
        circle.setAttribute('stroke', getComputedStyle(document.documentElement).getPropertyValue('--accent') || '#00D4FF');
        circle.setAttribute('stroke-width', '2');
        svg.appendChild(circle);

        // pomocnicze: wartości min/max jako tytuł
        svg.setAttribute('title', `min: ${min.toFixed(2)} Wh, max: ${max.toFixed(2)} Wh`);
    }

    // Subskrypcja zmian historii do odświeżania sparkline
    appState.subscribe((path, value) => {
        if (path === 'energy.history') {
            renderEnergySparkline(value);
        }
    });

    // Redraw on resize
    window.addEventListener('resize', () => renderEnergySparkline(appState.getEnergySeries()));

    // Wczytanie początkowego stanu z ESPHome
    appState.initialize().then(() => {
        // Po inicjalizacji zaktualizuj wykres harmonogramu
        try {
            if (window.timelineChart) {
                window.timelineChart.channels = appState.channels;
                window.timelineChart.data = window.timelineChart.initializeData();
                window.timelineChart.render();
            }
        } catch (e) { console.warn('Nie udało się odświeżyć wykresu po inicjalizacji', e); }
        // Po inicjalizacji zsynchronizuj UI kart kanałów (brightness, czasy, transition)
        try {
            document.querySelectorAll('.channel-card').forEach(card => {
                const channelId = parseInt(card.dataset.channel);
                const ch = appState.channels[channelId - 1];
                if (!ch) return;
                const slider = card.querySelector('.brightness-slider');
                const value = card.querySelector('.brightness-value');
                const timeOn = card.querySelector('.time-on');
                const timeOff = card.querySelector('.time-off');
                const transition = card.querySelector('.transition-time');
                if (slider) slider.value = Number(ch.brightness) || 0;
                if (value) value.textContent = `${Number(ch.brightness) || 0}%`;
                if (timeOn) timeOn.value = ch.timeOn || '';
                if (timeOff) timeOff.value = ch.timeOff || '';
                if (transition) transition.value = Number(ch.transition) || 0;
            });
        } catch (e) { console.warn('Sync channel cards after init failed', e); }
        // Dociągnij i zsynchronizuj stan wentylatora
        Promise.all([apiClient.getFanState(), apiClient.getFanConfig()]).then(([state, cfg]) => {
            if (state) {
                appState.fan.currentTemp = Number(state.temperature ?? appState.fan.currentTemp);
                appState.fan.isOn = !!(state.is_on ?? (state.state > 0));
            }
            if (cfg) {
                appState.fan.tempThreshold = Number(cfg.temp_threshold ?? appState.fan.tempThreshold);
                if (typeof cfg.current_state === 'number') appState.fan.isOn = cfg.current_state > 0;
            }
            try { document.getElementById('st-fan-temp').textContent = `${(appState.fan.currentTemp ?? 0).toFixed(1)}°C`; } catch { }
        }).catch(() => { });
    }).catch(error => {
        console.error('Błąd inicjalizacji stanu:', error);
    });

    // Przerysuj wykres, gdy zmieniają się czasy/jasność kanałów
    appState.subscribe((path, value) => {
        if (!window.timelineChart) return;
        if (path.startsWith('channels.') && (
            path.endsWith('.timeOn') || path.endsWith('.timeOff') || path.endsWith('.brightness') || path.endsWith('.saving')
        )) {
            window.timelineChart.channels = appState.channels;
            window.timelineChart.data = window.timelineChart.initializeData();
            window.timelineChart.render();
        }
    });
});
