(function () {
    function byId(id) {
        return document.getElementById(id);
    }

    function setStatus(text, isError) {
        const el = byId('ota-status');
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

    function updateView(st) {
        byId('ota-version').textContent = st.version || '--';
        byId('ota-build').textContent = st.build_time || '--';
        byId('ota-state').textContent = st.in_progress ? 'W TRAKCIE' : (st.last_ok ? 'OK' : 'IDLE');
        byId('ota-file').textContent = st.last_file || '--';
        byId('ota-bytes').textContent = String(st.written_bytes || 0);
        if (st.last_error) setStatus('Błąd OTA: ' + st.last_error, true);
    }

    async function refreshStatus() {
        try {
            const st = await fetchJson('/api/ota/status');
            updateView(st);
        } catch (e) {
            setStatus('Brak statusu OTA: ' + e.message, true);
        }
    }

    async function uploadOta(inputId, type, label) {
        const input = byId(inputId);
        if (!input || !input.files || !input.files.length) {
            setStatus('Wybierz plik .bin', true);
            return;
        }

        const file = input.files[0];
        if (!file.name.toLowerCase().endsWith('.bin')) {
            setStatus('Plik musi mieć rozszerzenie .bin', true);
            return;
        }

        const fd = new FormData();
        fd.append('firmware', file, file.name);

        setStatus('Wysyłanie ' + label + ' OTA...', false);
        try {
            const r = await fetch('/api/ota?type=' + encodeURIComponent(type), { method: 'POST', body: fd });
            let msg = '';
            try {
                const j = await r.json();
                msg = j && (j.error || j.message || (j.ok ? 'OK' : ''));
            } catch (_) { }

            if (!r.ok) {
                throw new Error(msg || (r.status + ' ' + r.statusText));
            }

            setStatus(label + ' wysłany, urządzenie restartuje się...', false);
            setTimeout(refreshStatus, 2000);
        } catch (e) {
            setStatus('OTA nieudane: ' + e.message, true);
            await refreshStatus();
        }
    }

    document.addEventListener('DOMContentLoaded', () => {
        const uploadBtn = byId('ota-upload');
        const uploadFsBtn = byId('ota-upload-fs');
        const refreshBtn = byId('ota-refresh');
        if (!uploadBtn || !refreshBtn) return;

        uploadBtn.addEventListener('click', () => uploadOta('ota-firmware', 'firmware', 'firmware'));
        if (uploadFsBtn) uploadFsBtn.addEventListener('click', () => uploadOta('ota-littlefs', 'fs', 'system plików'));
        refreshBtn.addEventListener('click', refreshStatus);

        refreshStatus();
        setInterval(refreshStatus, 10000);
    });
})();
