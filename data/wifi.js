(function () {
    function byId(id) {
        return document.getElementById(id);
    }

    function setStatus(text, isError) {
        const el = byId('wifi-status');
        if (!el) return;
        el.style.display = text ? 'block' : 'none';
        el.textContent = text || '';
        el.classList.remove('error');
        if (isError) el.classList.add('error');
    }

    async function fetchJson(url, options) {
        const r = await fetch(url, options);
        if (!r.ok) {
            let msg = r.status + ' ' + r.statusText;
            try {
                const j = await r.json();
                if (j && j.error) msg = j.error;
            } catch (_) { }
            throw new Error(msg);
        }
        return r.json();
    }

    // Wywoływane co kilka sekund - dotyka tylko pól tylko-do-odczytu, nigdy formularza,
    // żeby nie nadpisywać tego, co użytkownik właśnie wpisuje.
    async function refreshStatus() {
        try {
            const status = await fetchJson('/api/wifi_status');
            byId('wifi-mode').textContent = String(status.mode || '--').toUpperCase();
            byId('wifi-connected').textContent = status.connected ? 'TAK' : 'NIE';
            byId('wifi-ip').textContent = status.ip || '--';
        } catch (e) {
            byId('wifi-mode').textContent = 'BRAK';
            byId('wifi-connected').textContent = 'BRAK';
            byId('wifi-ip').textContent = '--';
        }

        try {
            const cfg = await fetchJson('/api/wifi_config');
            byId('mqtt-connected').textContent = cfg.mqtt_connected ? 'POŁĄCZONY' : 'ROZŁĄCZONY';
        } catch (e) {
            byId('mqtt-connected').textContent = '--';
        }
    }

    // Wywoływane tylko raz przy wejściu na strone i po udanym zapisie - wypełnia formularz.
    async function loadConfigForm() {
        try {
            const cfg = await fetchJson('/api/wifi_config');
            byId('wifi-ssid').value = cfg.ssid || '';
            byId('wifi-password').value = '';
            byId('wifi-dhcp').checked = cfg.dhcp !== false;
            byId('wifi-static-ip').value = cfg.static_ip || '';
            byId('wifi-gateway').value = cfg.gateway || '';
            byId('wifi-subnet').value = cfg.subnet || '255.255.255.0';
            byId('mqtt-enabled').checked = !!cfg.mqtt_enabled;
            byId('mqtt-host').value = cfg.mqtt_host || '';
            byId('mqtt-port').value = cfg.mqtt_port || 1883;
            byId('mqtt-user').value = cfg.mqtt_user || '';
            byId('mqtt-password').value = '';
            byId('mqtt-topic').value = cfg.mqtt_topic || 'reef/lamp';
        } catch (e) {
            setStatus('Nie udało się odczytać konfiguracji WiFi', true);
        }
    }

    async function refreshWifi() {
        await refreshStatus();
        await loadConfigForm();
    }

    async function saveWifi() {
        const payload = {
            ssid: byId('wifi-ssid').value.trim(),
            dhcp: byId('wifi-dhcp').checked,
            static_ip: byId('wifi-static-ip').value.trim(),
            gateway: byId('wifi-gateway').value.trim(),
            subnet: byId('wifi-subnet').value.trim(),
            mqtt_enabled: byId('mqtt-enabled').checked,
            mqtt_host: byId('mqtt-host').value.trim(),
            mqtt_port: Number(byId('mqtt-port').value) || 1883,
            mqtt_user: byId('mqtt-user').value.trim(),
            mqtt_topic: byId('mqtt-topic').value.trim(),
            apply_now: true,
        };
        // Pola hasel zostaja wyczyszczone przy kazdym wczytaniu formularza (nigdy
        // nie pokazujemy prawdziwego hasla) - wysylamy je tylko gdy user faktycznie
        // cos wpisal, zeby zapis innych pol (np. MQTT) nie wyzerowal hasla WiFi.
        const wifiPass = byId('wifi-password').value;
        if (wifiPass) payload.password = wifiPass;
        const mqttPass = byId('mqtt-password').value;
        if (mqttPass) payload.mqtt_password = mqttPass;

        setStatus('Zapisywanie...', false);
        try {
            await fetchJson('/api/wifi_config', {
                method: 'POST',
                headers: { 'Content-Type': 'application/json' },
                body: JSON.stringify(payload),
            });
            setStatus('Zapisano. Próba połączenia z nową siecią...', false);
            setTimeout(refreshWifi, 1500);
        } catch (e) {
            setStatus('Błąd zapisu WiFi: ' + e.message, true);
        }
    }

    async function reconnectWifi() {
        setStatus('Wysyłanie żądania reconnect...', false);
        try {
            await fetchJson('/api/wifi_reconnect', { method: 'POST' });
            setStatus('Wysłano reconnect', false);
            setTimeout(refreshWifi, 1500);
        } catch (e) {
            setStatus('Błąd reconnect: ' + e.message, true);
        }
    }

    async function factoryReset() {
        const ok = confirm('To usunie konfigurację i zrestartuje urządzenie. Kontynuować?');
        if (!ok) return;

        setStatus('Wykonywanie factory reset...', false);
        try {
            await fetchJson('/api/factory_reset', { method: 'POST' });
            setStatus('Factory reset wysłany. Urządzenie restartuje się...', false);
        } catch (e) {
            setStatus('Błąd factory reset: ' + e.message, true);
        }
    }

    document.addEventListener('DOMContentLoaded', () => {
        const saveBtn = byId('wifi-save');
        const reconnectBtn = byId('wifi-reconnect');
        const resetBtn = byId('factory-reset');

        if (!saveBtn || !reconnectBtn || !resetBtn) return;

        saveBtn.addEventListener('click', saveWifi);
        reconnectBtn.addEventListener('click', reconnectWifi);
        resetBtn.addEventListener('click', factoryReset);

        refreshWifi();
        setInterval(refreshStatus, 10000);
    });
})();
