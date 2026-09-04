// Klasa do zarządzania wykresem czasowym
class TimelineChart {
    constructor(containerId) {
        this.svg = document.getElementById(containerId);
        // Nowy wrapper na samo SVG: .chart-timeline
        this.timelineWrapper = this.svg.closest('.chart-timeline') || this.svg.parentElement; // główny kontener wykresu
        this.container = this.timelineWrapper; // używamy chart-timeline jako kontenera odniesienia

        // Wymiary dynamiczne z fallbackiem na getBoundingClientRect
        const rect = this.timelineWrapper.getBoundingClientRect();
        const svgRect = this.svg.getBoundingClientRect();
        const styles = getComputedStyle(document.documentElement);
        const cw = Math.max(0, rect.width || this.timelineWrapper.clientWidth || 0);
        const ch = Math.max(0, rect.height || this.timelineWrapper.clientHeight || 0);
        const legendReserve = parseFloat(styles.getPropertyValue('--chart-legend-reserve')) || 120;
        const timeReserve = parseFloat(styles.getPropertyValue('--chart-time-axis-reserve')) || 30;
        const effectiveH = Math.max(0, (svgRect.height || ch));
        this.width = Math.max(0, Math.floor(cw) - 60);  // margines na oś Y
        this.height = Math.max(0, Math.floor(effectiveH));

        // Pobierz kanały z globalnego stanu aplikacji
        this.channels = (window.appState && Array.isArray(window.appState.channels)) ? window.appState.channels : [];
        this.zoom = 1;
        this.draggedPoint = null;

        // Kolory dla kanałów spójne z CSS variables
        this.colors = [
            styles.getPropertyValue('--ch-white').trim() || '#ffffff',
            styles.getPropertyValue('--ch-royal-blue').trim() || '#3f6fff',
            styles.getPropertyValue('--ch-cyan').trim() || '#00e5ff',
            styles.getPropertyValue('--ch-blue').trim() || '#3399ff',
            styles.getPropertyValue('--ch-deep-red').trim() || '#b00020',
            styles.getPropertyValue('--ch-violet').trim() || '#8a2be2',
            styles.getPropertyValue('--ch-green').trim() || '#00cc66',
            styles.getPropertyValue('--ch-purple').trim() || '#9b59b6',
            styles.getPropertyValue('--ch-red').trim() || '#ff2d2d',
            styles.getPropertyValue('--ch-amber').trim() || '#ffbf00',
            styles.getPropertyValue('--ch-uv').trim() || '#7f00ff'
        ];

        this.data = this.initializeData();
        // Globalny mnożnik jasności (0..1) stosowany do renderingu wykresu,
        // nie zmienia zapisanych wartości harmonogramu
        this.globalFactor = 1.0;
        this.visible = [];
        // Bieżące okno czasu (w minutach, może wychodzić poza 0..1439 dla wygody osi)
        this.windowStart = 0; // earliestOn - 60
        this.windowEnd = 1440; // latestOff(+1440 gdy wrap) + 60
        this._earliestOn = 0; // pomocniczo do unfoldingu czasu
        this.initializeChart();
        this.setupEventListeners();
        // Poczekaj na layout zanim wyrenderujemy (zapewnia poprawne wymiary)
        requestAnimationFrame(() => this.render());
    }

    initializeData() {
        if (!this.channels || this.channels.length === 0) {
            // Jeśli nie ma kanałów, utwórz dane przykładowe
            return [
                {
                    id: 1,
                    name: 'Biały',
                    wavelength: null,
                    color: this.colors[0],
                    points: [
                        { time: 0, brightness: 0 },
                        { time: 360, brightness: 100 },
                        { time: 1080, brightness: 100 },
                        { time: 1439, brightness: 0 }
                    ]
                },
                {
                    id: 2,
                    name: 'Royal Blue',
                    wavelength: '450-455nm',
                    color: this.colors[1],
                    points: [
                        { time: 0, brightness: 0 },
                        { time: 360, brightness: 100 },
                        { time: 1080, brightness: 100 },
                        { time: 1439, brightness: 0 }
                    ]
                }
            ];
        }

        // Zbuduj dane na podstawie stanu kanałów (czas on/off i jasność)
        const parseHHMM = (s) => {
            if (!s || typeof s !== 'string') return 0;
            const [h, m] = s.split(':').map((n) => parseInt(n, 10));
            const hh = Number.isFinite(h) ? h : 0;
            const mm = Number.isFinite(m) ? m : 0;
            return Math.max(0, Math.min(23, hh)) * 60 + Math.max(0, Math.min(59, mm));
        };

        return this.channels.map((ch, i) => {
            const onMin = parseHHMM(ch.timeOn);
            const offMin = parseHHMM(ch.timeOff);
            const br = Math.max(0, Math.min(100, Number(ch.brightness) ?? 0));
            const tr = Math.max(0, Math.min(180, Number(ch.transition) ?? 0));
            // Jeśli harmonogram przechodzi przez północ (off < on), potraktuj zakres jako wrap-around
            const wraps = offMin < onMin;
            return {
                id: ch.id,
                name: ch.name,
                wavelength: ch.wavelength,
                color: this.colors[i % this.colors.length],
                transition: tr,
                points: [
                    { time: Math.max(0, onMin - tr), brightness: 0 },
                    { time: onMin, brightness: br },
                    { time: offMin, brightness: br },
                    { time: Math.min(1439, offMin + tr), brightness: 0 },
                    // Dodatkowe pomocnicze punkty przy wrap-around do interakcji (nie będą rysowane)
                    ...(wraps ? [{ time: offMin + 1440, brightness: br }] : [])
                ]
            };
        });
    }

    initializeChart() {
        // Inicjalizacja legendy
        const legend = document.getElementById('chartLegend');
        this.data.forEach((channel, i) => {
            const item = document.createElement('div');
            item.className = 'legend-item';
            item.innerHTML = `
                <div class="legend-color" style="background: ${channel.color}"></div>
                <span>${channel.wavelength ? `${channel.name} (${channel.wavelength})` : channel.name}</span>
            `;
            // stan widoczności
            this.visible[i] = true;
            // kliknięcie przełącza widoczność
            item.addEventListener('click', () => {
                this.visible[i] = !this.visible[i];
                item.style.opacity = this.visible[i] ? '1' : '0.4';
                this.render();
            });
            legend.appendChild(item);
        });

        // Legenda zawija sie inaczej w zaleznosci od szerokosci ekranu (11 kanalow
        // moze zajac 1 wiersz na PC, kilka na telefonie) - zmierz jej realna wysokosc
        // zamiast polegac na statycznej wartosci --chart-legend-reserve z CSS,
        // inaczej SVG i osie ida "na oko" i wystaja poza karte na waskich ekranach.
        this.syncLegendReserve();

        // Dostosuj obszar clip do aktualnych wymiarów wykresu
        const clip = this.svg.querySelector('#chart-area rect');
        if (clip) {
            clip.setAttribute('x', '30');
            clip.setAttribute('y', '0');
            clip.setAttribute('width', String(Math.max(0, this.width)));
            clip.setAttribute('height', String(Math.max(0, this.height)));
        }

        // Ustal okno czasu z marginesami: 1h przed najwcześniejszym ON, 1h po najpóźniejszym OFF
        this.computeWindow();

        // Inicjalizacja osi czasu – od windowStart do windowEnd (z minutami)
        this.updateTimeAxis();

        // Inicjalizacja osi jasności
        const brightnessAxis = this.container.querySelector('.brightness-axis');
        if (brightnessAxis && brightnessAxis.children.length === 0) {
            for (let brightness = 100; brightness >= 0; brightness -= 20) {
                const label = document.createElement('div');
                label.textContent = `${brightness}%`;
                brightnessAxis.appendChild(label);
            }
        }
    }

    // Zmierz realna wysokosc legendy (zmienna - zalezy od tego, na ile wierszy
    // sie zawinie przy danej szerokosci ekranu) i zsynchronizuj z nia pozycje
    // osi jasnosci oraz wysokosc SVG (obie zaleza od --chart-legend-reserve).
    syncLegendReserve() {
        const legend = this.container.querySelector('.chart-legend');
        if (!legend) return;
        const legendHeight = Math.ceil(legend.getBoundingClientRect().height);
        this.container.style.setProperty('--chart-legend-reserve', legendHeight + 'px');
        const brightnessAxis = this.container.querySelector('.brightness-axis');
        if (brightnessAxis) {
            brightnessAxis.style.top = legendHeight + 'px';
        }
        // Po zmianie zmiennej CSS przelicz wymiary SVG - jego wysokosc jest
        // liczona wzgledem tej zmiennej (calc(100% - var(--chart-legend-reserve))).
        const rect = this.timelineWrapper.getBoundingClientRect();
        const svgRect = this.svg.getBoundingClientRect();
        this.width = Math.max(0, Math.floor(rect.width || this.timelineWrapper.clientWidth || 0) - 60);
        this.height = Math.max(0, Math.floor(svgRect.height || rect.height || 0));
    }

    setupEventListeners() {
        this.svg.addEventListener('mousedown', this.handleMouseDown.bind(this));
        document.addEventListener('mousemove', this.handleMouseMove.bind(this));
        document.addEventListener('mouseup', this.handleMouseUp.bind(this));

        // Obsługa przycisków zoom
        const rerender = () => this.render();
        document.getElementById('zoomIn').addEventListener('click', () => {
            this.zoom *= 1.2;
            rerender();
        });
        document.getElementById('zoomOut').addEventListener('click', () => {
            this.zoom /= 1.2;
            rerender();
        });
        document.getElementById('resetZoom').addEventListener('click', () => {
            this.zoom = 1;
            rerender();
        });
        // Reakcja na zmianę rozmiaru okna (i obrót telefonu) – legenda moze
        // zawinac sie na inna liczbe wierszy, wiec przelicz jej wysokosc od nowa.
        window.addEventListener('resize', () => {
            this.syncLegendReserve();
            const clip = this.svg.querySelector('#chart-area rect');
            if (clip) {
                clip.setAttribute('width', String(Math.max(0, this.width)));
                clip.setAttribute('height', String(Math.max(0, this.height)));
            }
            this.render();
        });
    }

    handleMouseDown(e) {
        const target = e.target;
        const handleType = target?.dataset?.handle;
        if (!handleType) return;
        const chIdx = parseInt(target.dataset.channel);
        if (!Number.isFinite(chIdx)) return;
        const channel = this.data[chIdx];
        const onMin = Math.floor(channel.points[1].time);
        const offMin = Math.floor(channel.points[2].time);
        const br = Number(channel.points[1].brightness) || 0;
        this.draggedPoint = {
            type: handleType, // 'brightness' | 'on' | 'off'
            channelIndex: chIdx,
            startX: e.clientX,
            startY: e.clientY,
            originalOn: onMin,
            originalOff: offMin,
            originalBr: br
        };
    }

    handleMouseMove(e) {
        if (!this.draggedPoint) return;
        const dxMin = (e.clientX - this.draggedPoint.startX) / this.width * 1440 / this.zoom;
        const dyPct = -(e.clientY - this.draggedPoint.startY) / this.height * 100;
        const chIdx = this.draggedPoint.channelIndex;
        const channel = this.data[chIdx];
        if (!channel) return;
        const points = channel.points;
        const tr = Number(channel.transition) || 0;
        const clampBr = (v) => Math.max(0, Math.min(100, Math.round(v)));
        const clampMin = (v) => Math.max(0, Math.min(1439, Math.round(v)));

        if (this.draggedPoint.type === 'brightness') {
            const newBr = clampBr(this.draggedPoint.originalBr + dyPct);
            points[1].brightness = newBr;
            points[2].brightness = newBr;
        } else if (this.draggedPoint.type === 'on') {
            let newOn = clampMin(this.draggedPoint.originalOn + dxMin);
            // utrzymuj on < off - 1
            if (newOn >= points[2].time) newOn = Math.max(0, Math.floor(points[2].time) - 1);
            points[1].time = newOn;
            points[0].time = clampMin(newOn - tr);
        } else if (this.draggedPoint.type === 'off') {
            let newOff = clampMin(this.draggedPoint.originalOff + dxMin);
            // utrzymuj off > on + 1
            if (newOff <= points[1].time) newOff = Math.min(1439, Math.ceil(points[1].time) + 1);
            points[2].time = newOff;
            points[3].time = clampMin(newOff + tr);
        }

        this.updateChannel(chIdx);
        this.render();
    }

    handleMouseUp() {
        if (this.draggedPoint) {
            this.draggedPoint = null;
        }
    }

    updateChannel(channelIndex) {
        const channel = this.data[channelIndex];
        const points = channel.points;

        // Wyślij aktualizację do ESPHome
        const onTime = Math.floor(points[1].time);
        const offTime = Math.floor(points[2].time);
        const transition = Number(window.appState?.channels?.[channelIndex]?.transition) || Number(channel.transition) || 30; // czas przejścia
        const brightnessPct = Math.round(points[1].brightness);

        // Natychmiastowa synchronizacja UI i stanu aplikacji
        try {
            // appState (jeśli dostępny)
            if (window.appState && typeof window.appState.update === 'function') {
                window.appState.update(`channels.${channelIndex}.brightness`, brightnessPct);
                // zaktualizuj też czasy, jeśli jest taka potrzeba
                const onHHMM = this.minutesToHHMM(onTime);
                const offHHMM = this.minutesToHHMM(offTime);
                window.appState.update(`channels.${channelIndex}.timeOn`, onHHMM);
                window.appState.update(`channels.${channelIndex}.timeOff`, offHHMM);
            }
            // DOM: karta kanału (slider + label + pola czasu)
            const card = document.querySelector(`.channel-card[data-channel="${channelIndex + 1}"]`);
            if (card) {
                const slider = card.querySelector('.brightness-slider');
                const label = card.querySelector('.brightness-value');
                if (slider) slider.value = brightnessPct;
                if (label) label.textContent = `${brightnessPct}%`;
                const onInput = card.querySelector('.time-on');
                const offInput = card.querySelector('.time-off');
                if (onInput) onInput.value = this.minutesToHHMM(onTime);
                if (offInput) offInput.value = this.minutesToHHMM(offTime);
            }
        } catch (e) {
            console.warn('UI sync from chart failed:', e);
        }

        // Oznacz kanał jako zapisujący się
        try { if (window.appState) window.appState.update(`channels.${channelIndex}.saving`, true); } catch { }

        const timesPromise = setChannelTimes(
            channelIndex + 1,
            Math.floor(onTime / 60),
            onTime % 60,
            Math.floor(offTime / 60),
            offTime % 60,
            transition
        );

        const brightPromise = setChannelBrightness(channelIndex + 1, brightnessPct);

        Promise.allSettled([timesPromise, brightPromise]).then(() => {
            try { if (window.appState) window.appState.update(`channels.${channelIndex}.saving`, false); } catch { }
            // po potwierdzeniu odśwież wskaźnik na wykresie
            this.render();
        });
    }

    render() {
        // Przelicz okno czasu (uwzględnia aktualną widoczność kanałów)
        this.computeWindow();
        // Zaktualizuj etykiety osi czasu przy każdej zmianie okna
        this.updateTimeAxis();
        const gridGroup = this.svg.querySelector('.chart-grid');
        const linesGroup = this.svg.querySelector('.chart-lines');
        const pointsGroup = this.svg.querySelector('.chart-points');
        const tooltip = this.container.querySelector('.chart-tooltip');
        if (!linesGroup || !pointsGroup) return;

        // Wyczyść istniejące elementy
        if (gridGroup) gridGroup.innerHTML = '';
        linesGroup.innerHTML = '';
        pointsGroup.innerHTML = '';

        // Siatka: pozioma (co 20%) i pionowa (co godzinę) + linie graniczne okna
        if (gridGroup) {
            // Poziome linie jasności
            for (let b = 0; b <= 100; b += 20) {
                const y = this.brightnessToY(b);
                const line = document.createElementNS('http://www.w3.org/2000/svg', 'line');
                line.setAttribute('x1', String(30));
                line.setAttribute('y1', String(y));
                line.setAttribute('x2', String(30 + this.width));
                line.setAttribute('y2', String(y));
                line.setAttribute('stroke', 'rgba(255,255,255,0.10)');
                line.setAttribute('stroke-width', '1');
                line.setAttribute('stroke-dasharray', b % 40 === 0 ? '2,2' : '1,3');
                gridGroup.appendChild(line);
            }
            // Linie graniczne dokładnie na początku i końcu okna
            const boundaryStartX = this.timeToX(this.windowStart);
            const boundaryEndX = this.timeToX(this.windowEnd);
            const mkBoundary = (x) => {
                const bl = document.createElementNS('http://www.w3.org/2000/svg', 'line');
                bl.setAttribute('x1', String(x));
                bl.setAttribute('y1', String(0));
                bl.setAttribute('x2', String(x));
                bl.setAttribute('y2', String(this.height));
                bl.setAttribute('stroke', 'rgba(255,255,255,0.15)');
                bl.setAttribute('stroke-width', '1.2');
                bl.setAttribute('stroke-dasharray', '4,2');
                gridGroup.appendChild(bl);
            };
            mkBoundary(boundaryStartX);
            mkBoundary(boundaryEndX);

            // Pionowe linie czasu – co pełną godzinę, start od najbliższej pełnej godziny ZA początkiem okna
            const firstTick = Math.ceil(this.windowStart / 60) * 60; // >= windowStart
            const lastTick = Math.floor(this.windowEnd / 60) * 60;    // <= windowEnd
            for (let t = firstTick; t <= lastTick; t += 60) {
                const x = this.timeToX(t);
                const line = document.createElementNS('http://www.w3.org/2000/svg', 'line');
                line.setAttribute('x1', String(x));
                line.setAttribute('y1', String(0));
                line.setAttribute('x2', String(x));
                line.setAttribute('y2', String(this.height));
                const hour = Math.floor(t / 60);
                line.setAttribute('stroke', 'rgba(255,255,255,0.08)');
                line.setAttribute('stroke-width', hour % 3 === 0 ? '1.2' : '0.8');
                line.setAttribute('stroke-dasharray', hour % 3 === 0 ? '3,3' : '1,4');
                gridGroup.appendChild(line);
            }
        }

        // globalny start do decyzji o rysowaniu rampy wejściowej
        const visForStart = this.data.filter((_, idx) => this.visible[idx] !== false);
        const globalStart = visForStart.length ? Math.min(...visForStart.map(ch => ch.points[1].time)) : 0;

        this.data.forEach((channel, channelIndex) => {
            if (this.visible[channelIndex] === false) return;
            // Rysuj linie proste (bez wygładzania)
            const pts = channel.points;
            // Zastosuj globalny mnożnik jasności tylko do renderingu (efekt ON/OFF/slider)
            const xy = pts.map(p => ({ x: this.timeToX(p.time), y: this.brightnessToY(Math.max(0, Math.min(100, p.brightness * this.globalFactor))) }));
            // Maluj krzywe przejść do/od jasności oraz płaski odcinek między ON a OFF
            let pathD = '';
            if (xy.length >= 4) {
                const preOn = xy[0];
                const onPt = xy[1];
                const offPt = xy[2];
                const postOff = xy[3];
                // Wejście: z 0 do br – krzywa (Cubic Bezier). Rysuj zawsze, a o przycięcie dba timeToX (clamp do windowStart)
                if (onPt.x > preOn.x) {
                    const cx1 = preOn.x + (onPt.x - preOn.x) * 0.35;
                    const cy1 = preOn.y;
                    const cx2 = preOn.x + (onPt.x - preOn.x) * 0.85;
                    const cy2 = onPt.y;
                    pathD += `M ${preOn.x} ${preOn.y} C ${cx1} ${cy1}, ${cx2} ${cy2}, ${onPt.x} ${onPt.y}`;
                } else {
                    pathD += `M ${onPt.x} ${onPt.y}`;
                }
                // Płaski odcinek między ON a OFF
                if (offPt.x > onPt.x) {
                    pathD += ` L ${offPt.x} ${offPt.y}`;
                }
                // Wyjście: z br do 0 – krzywa (Cubic Bezier)
                if (postOff.x > offPt.x) {
                    const cx1b = offPt.x + (postOff.x - offPt.x) * 0.15;
                    const cy1b = offPt.y;
                    const cx2b = offPt.x + (postOff.x - offPt.x) * 0.65;
                    const cy2b = postOff.y;
                    pathD += ` C ${cx1b} ${cy1b}, ${cx2b} ${cy2b}, ${postOff.x} ${postOff.y}`;
                }
            }

            const path = document.createElementNS('http://www.w3.org/2000/svg', 'path');
            path.setAttribute('d', pathD);
            path.setAttribute('class', 'chart-line');
            path.setAttribute('stroke', channel.color);
            path.setAttribute('fill', 'none');
            path.setAttribute('stroke-linecap', 'round');
            path.setAttribute('stroke-linejoin', 'round');
            linesGroup.appendChild(path);

            // Interaktywne uchwyty: poziomy odcinek (jasność) + pionowe krawędzie (czasy)
            const onX = xy[1].x; const offX = xy[2].x; const yMid = xy[1].y;
            // prostokąt do przesuwania jasności
            const brRect = document.createElementNS('http://www.w3.org/2000/svg', 'rect');
            brRect.setAttribute('x', String(Math.min(onX, offX)));
            brRect.setAttribute('y', String(yMid - 8));
            brRect.setAttribute('width', String(Math.abs(offX - onX)));
            brRect.setAttribute('height', String(16));
            brRect.setAttribute('fill', 'rgba(0,0,0,0)');
            brRect.style.cursor = 'ns-resize';
            brRect.dataset.handle = 'brightness';
            brRect.dataset.channel = String(channelIndex);
            pointsGroup.appendChild(brRect);

            // pionowe uchwyty (czas ON i OFF)
            const mkHandle = (x, type) => {
                const r = document.createElementNS('http://www.w3.org/2000/svg', 'rect');
                r.setAttribute('x', String(x - 6));
                r.setAttribute('y', String(0));
                r.setAttribute('width', String(12));
                r.setAttribute('height', String(this.height));
                r.setAttribute('fill', 'rgba(0,0,0,0)');
                r.style.cursor = 'ew-resize';
                r.dataset.handle = type; // 'on' | 'off'
                r.dataset.channel = String(channelIndex);
                pointsGroup.appendChild(r);
            };
            // uchwyty czasowe na ON (index 1) i OFF (index 2)
            mkHandle(onX, 'on');
            mkHandle(offX, 'off');

            // Wskaźnik zapisu na odcinku – animowana kropka
            const saving = !!(window.appState?.channels?.[channelIndex]?.saving);
            if (saving && offX > onX) {
                const dot = document.createElementNS('http://www.w3.org/2000/svg', 'circle');
                dot.setAttribute('cx', String((onX + offX) / 2));
                dot.setAttribute('cy', String(yMid));
                dot.setAttribute('r', '4');
                dot.setAttribute('class', 'saving-dot');
                dot.setAttribute('fill', channel.color);
                pointsGroup.appendChild(dot);
            }
        });
    }

    timeToX(time) {
        // Mapowanie czasu do X przy użyciu obliczonego okna [windowStart, windowEnd]
        const span = Math.max(60, this.windowEnd - this.windowStart);
        // Unfold czasu: jeśli okno przechodzi przez północ (windowEnd > 1440), przenieś punkty z "przed północą" o +1440
        let t = time;
        if (this.windowEnd > 1440 && t < this._earliestOn) {
            t = t + 1440;
        }
        // Jeśli wciąż poza oknem, dosuń minimalnie (obsługa rzadkich brzegów)
        if (t < this.windowStart) t = this.windowStart;
        if (t > this.windowEnd) t = this.windowEnd;
        return 30 + ((t - this.windowStart) / span) * this.width * this.zoom;
    }

    brightnessToY(brightness) {
        return this.height - (brightness / 100) * this.height;
    }

    minutesToHHMM(mins) {
        const h = Math.floor(mins / 60).toString().padStart(2, '0');
        const m = Math.floor(mins % 60).toString().padStart(2, '0');
        return `${h}:${m}`;
    }
}

// Ustawienie globalnego mnożnika jasności i natychmiastowe odświeżenie
TimelineChart.prototype.setGlobalFactor = function (factor) {
    const f = Number(factor);
    if (!Number.isFinite(f)) return;
    this.globalFactor = Math.max(0, Math.min(1, f));
    this.render();
};

// Oblicz okno czasu dla widocznych kanałów: 1h przed earliest ON i 1h po latest OFF (z obsługą wrap-around)
TimelineChart.prototype.computeWindow = function () {
    const vis = this.data.filter((_, idx) => this.visible[idx] !== false);
    if (!vis.length) { this.windowStart = 0; this.windowEnd = 1440; this._earliestOn = 0; return; }
    const earliestOn = Math.min(...vis.map(ch => ch.points[1].time));
    const latestOffAdj = Math.max(...vis.map(ch => (ch.points[2].time < ch.points[1].time) ? ch.points[2].time + 1440 : ch.points[2].time));
    this._earliestOn = earliestOn;
    this.windowStart = earliestOn - 60;
    this.windowEnd = latestOffAdj + 60;
};

// Aktualizacja etykiet osi czasu, wyrównanych do dokładnego początku/końca okna (z minutami)
TimelineChart.prototype.updateTimeAxis = function () {
    const timeAxis = this.container.querySelector('.time-axis');
    if (!timeAxis) return;
    timeAxis.innerHTML = '';
    const start = this.windowStart;
    const end = this.windowEnd;
    const step = 180; // co 3 godziny względem początku okna
    // Dodaj pierwszy label dokładnie w miejscu początku okna
    const addLabel = (mins) => {
        const h = Math.floor(mins / 60);
        const m = Math.floor(((mins % 60) + 60) % 60);
        const h24 = ((h % 24) + 24) % 24;
        const label = document.createElement('div');
        label.textContent = `${h24.toString().padStart(2, '0')}:${m.toString().padStart(2, '0')}`;
        timeAxis.appendChild(label);
    };
    addLabel(start);
    for (let t = Math.ceil(start / step) * step; t <= end; t += step) {
        // jeżeli pierwszy przeskok wypadł dokładnie na start, pomiń duplikat
        if (t === start) continue;
        addLabel(t);
    }
};

// Inicjalizacja wykresu po załadowaniu strony
document.addEventListener('DOMContentLoaded', () => {
    const chart = new TimelineChart('timelineChart');
    // Udostępnij wykres globalnie, aby można było odświeżyć po inicjalizacji appState
    window.timelineChart = chart;
});
