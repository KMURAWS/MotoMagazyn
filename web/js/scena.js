// scena.js - mapa magazynu w Canvas 2D (W4).
//
// Lokalizacja produktu ma postać R-PP-MM (regał, półka, miejsce), np. "A-01-03".
// Każdy regał to siatka 4 półek x 7 miejsc. Komórka z produktem jest wypełniona kolorem:
//   zielony - stan dobry, pomarańczowy - niski stan, czerwony - brak (pulsuje).
// Wysokość wypełnienia pokazuje zapas w stosunku do stanu minimalnego.
//
// Animacja działa w pętli requestAnimationFrame (ok. 60 razy na sekundę):
//   update() - zmienia stan (wypełnienie dąży do nowej wartości, wózek jedzie do celu),
//   render() - czyści płótno i rysuje wszystko od nowa.
// Sterowanie: mysz/dotyk (wskazanie, kliknięcie, dwuklik), klawiatura (strzałki, Enter).

import { motionReduced } from './ui.js';

const KOLORY = { ok: '#2b8a3e', low: '#e8590c', out: '#c92a2a' };
const POLKI = 4;
const MIEJSCA = 7;

export class WarehouseScene {
    constructor(canvas, { onSelect, onOpen }) {
        this.canvas = canvas;
        this.ctx = canvas.getContext('2d');
        this.onSelect = onSelect;   // wywoływane po wybraniu produktu
        this.onOpen = onOpen;       // wywoływane po Enter / dwukliku
        this.cells = [];            // komórki z produktami
        this.racks = {};            // regały: litera -> { x, y, w, h }
        this.hover = null;          // komórka pod kursorem
        this.selected = null;       // wybrana komórka
        this.filter = 'all';
        this.forklift = { x: 20, y: 20, tx: 20, ty: 20 };  // pozycja wózka i jego cel
        this.time = 0;
        this.running = false;

        canvas.addEventListener('pointermove', e => { this.hover = this.cellAt(e); });
        canvas.addEventListener('pointerleave', () => { this.hover = null; });
        canvas.addEventListener('click', e => { const c = this.cellAt(e); if (c) this.select(c); });
        canvas.addEventListener('dblclick', e => { const c = this.cellAt(e); if (c) this.onOpen(c.product); });
        canvas.addEventListener('keydown', e => this.onKey(e));
        window.addEventListener('resize', () => this.layout());
    }

    /** Przyjmuje listę produktów i zamienia lokalizacje na komórki regałów. */
    setProducts(products) {
        const oldFill = {};
        for (const c of this.cells) oldFill[c.product.id] = c.fill;  // żeby zmiana stanu była animowana

        this.cells = [];
        let missing = 0;
        for (const p of products) {
            const m = /^([A-Z])-(\d+)-(\d+)$/.exec((p.location || '').toUpperCase());
            if (!m) { missing++; continue; }
            this.cells.push({
                product: p, rack: m[1],
                shelf: Math.min(Number(m[2]), POLKI), slot: Math.min(Number(m[3]), MIEJSCA),
                fill: oldFill[p.id] || 0,
            });
        }
        this.cells.sort((a, b) => a.rack.localeCompare(b.rack) || a.shelf - b.shelf || a.slot - b.slot);
        if (this.selected) this.selected = this.cells.find(c => c.product.id === this.selected.product.id) || null;
        this.layout();
        return { missing };
    }

    setFilter(filter) { this.filter = filter; }

    status(p) {
        if (p.quantity <= 0) return 'out';
        return p.quantity <= p.minQuantity ? 'low' : 'ok';
    }

    /** Oblicza położenie regałów i komórek na podstawie szerokości strony. */
    layout() {
        const width = Math.max(300, this.canvas.parentElement.clientWidth);
        const perRow = width < 560 ? 2 : (width < 900 ? 3 : 5);   // ile regałów w rzędzie
        const gap = 24;
        const cell = Math.floor((width - gap * (perRow + 1)) / perRow / MIEJSCA);
        const letters = [...new Set(this.cells.map(c => c.rack))].sort();
        const rows = Math.max(1, Math.ceil(letters.length / perRow));
        const height = rows * (cell * POLKI + 70) + 30;

        // Ekrany o wysokiej gęstości pikseli: płótno ma więcej pikseli, a rysujemy w skali
        const dpr = window.devicePixelRatio || 1;
        this.canvas.width = width * dpr;
        this.canvas.height = height * dpr;
        this.canvas.style.height = `${height}px`;
        this.ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
        this.size = { width, height, cell };

        this.racks = {};
        letters.forEach((letter, i) => {
            this.racks[letter] = {
                x: gap + (i % perRow) * (cell * MIEJSCA + gap),
                y: 36 + Math.floor(i / perRow) * (cell * POLKI + 70),
                w: cell * MIEJSCA, h: cell * POLKI,
            };
        });
        for (const c of this.cells) {
            const r = this.racks[c.rack];
            c.x = r.x + (c.slot - 1) * cell;
            c.y = r.y + (POLKI - c.shelf) * cell;   // półka 01 jest na dole regału
            c.w = cell;
            c.h = cell;
        }
    }

    start() {
        if (this.running) return;
        this.running = true;
        const loop = () => {
            if (!this.running) return;
            this.update();
            this.render();
            requestAnimationFrame(loop);
        };
        requestAnimationFrame(loop);
    }

    stop() { this.running = false; }

    update() {
        const instant = motionReduced();     // ograniczenie ruchu: zmiany bez animacji
        const speed = instant ? 1 : 0.1;     // co klatkę pokonujemy 10% pozostałej drogi
        if (!instant) this.time += 1 / 60;
        for (const c of this.cells) {
            const target = Math.min(1, c.product.quantity / Math.max(1, c.product.minQuantity * 3));
            c.fill += (target - c.fill) * speed;
        }
        this.forklift.x += (this.forklift.tx - this.forklift.x) * speed;
        this.forklift.y += (this.forklift.ty - this.forklift.y) * speed;
    }

    render() {
        const { ctx } = this;
        const { width, height, cell } = this.size;
        ctx.fillStyle = '#f8f9fa';
        ctx.fillRect(0, 0, width, height);

        // regały: podpis, alejka, puste miejsca
        ctx.font = '600 14px "Segoe UI", sans-serif';
        for (const letter in this.racks) {
            const r = this.racks[letter];
            ctx.fillStyle = '#e2e5ea';
            ctx.fillRect(r.x - 6, r.y + r.h + 8, r.w + 12, 22);
            ctx.fillStyle = '#1f2430';
            ctx.fillText(`Regał ${letter}`, r.x, r.y - 10);
            ctx.strokeStyle = '#495057';
            ctx.lineWidth = 2;
            ctx.strokeRect(r.x, r.y, r.w, r.h);
            ctx.fillStyle = '#e9ecef';
            for (let s = 0; s < POLKI; s++)
                for (let m = 0; m < MIEJSCA; m++) ctx.fillRect(r.x + m * cell + 2, r.y + s * cell + 2, cell - 4, cell - 4);
        }

        // komórki z produktami
        const pulse = (Math.sin(this.time * 4) + 1) / 2;   // wartość 0..1 zmieniająca się w czasie
        for (const c of this.cells) {
            const st = this.status(c.product);
            const visible = this.filter === 'all' || this.filter === st || (this.filter === 'attention' && st !== 'ok');
            ctx.globalAlpha = visible ? 1 : 0.2;
            ctx.fillStyle = '#fff';
            ctx.fillRect(c.x + 2, c.y + 2, c.w - 4, c.h - 4);
            const fillHeight = st === 'out' ? c.h - 4 : Math.max(3, (c.h - 4) * c.fill);
            ctx.fillStyle = KOLORY[st];
            if (st === 'out') ctx.globalAlpha = visible ? 0.25 + pulse * 0.35 : 0.2;   // pulsowanie braków
            ctx.fillRect(c.x + 2, c.y + c.h - 2 - fillHeight, c.w - 4, fillHeight);
            ctx.globalAlpha = 1;
        }

        // obramowanie wskazanej i wybranej komórki
        ctx.lineWidth = 3;
        if (this.hover) { ctx.strokeStyle = '#1c5bb8'; ctx.strokeRect(this.hover.x, this.hover.y, this.hover.w, this.hover.h); }
        if (this.selected) { ctx.strokeStyle = '#1f2430'; ctx.strokeRect(this.selected.x, this.selected.y, this.selected.w, this.selected.h); }

        // wózek widłowy: żółty prostokąt z ciemną kabiną
        ctx.fillStyle = '#f59f00';
        ctx.fillRect(this.forklift.x - 12, this.forklift.y - 9, 24, 18);
        ctx.fillStyle = '#1f2430';
        ctx.fillRect(this.forklift.x - 6, this.forklift.y - 6, 8, 12);

        // dymek z numerem katalogowym nad wskazaną komórką
        if (this.hover) {
            const p = this.hover.product;
            const text = `${p.catalogNumber} • ${p.quantity} szt.`;
            ctx.font = '600 13px "Segoe UI", sans-serif';
            const w = ctx.measureText(text).width + 16;
            const x = Math.min(Math.max(4, this.hover.x), width - w - 4);
            const y = Math.max(4, this.hover.y - 30);
            ctx.fillStyle = '#1f2430';
            ctx.fillRect(x, y, w, 24);
            ctx.fillStyle = '#fff';
            ctx.fillText(text, x + 8, y + 16);
        }
    }

    /** Która komórka jest pod kursorem (porównanie współrzędnych myszy z prostokątami). */
    cellAt(e) {
        const rect = this.canvas.getBoundingClientRect();
        const x = e.clientX - rect.left;
        const y = e.clientY - rect.top;
        return this.cells.find(c => x >= c.x && x <= c.x + c.w && y >= c.y && y <= c.y + c.h) || null;
    }

    select(cell) {
        this.selected = cell;
        const r = this.racks[cell.rack];
        this.forklift.tx = cell.x + cell.w / 2;   // wózek jedzie do alejki przed wybraną półką
        this.forklift.ty = r.y + r.h + 19;
        this.onSelect(cell.product);
    }

    /** Klawiatura: strzałki zmieniają wybraną komórkę, Enter otwiera kartę produktu. */
    onKey(e) {
        if (!this.cells.length) return;
        const i = this.cells.indexOf(this.selected);
        if (e.key === 'ArrowRight' || e.key === 'ArrowDown') {
            e.preventDefault();
            this.select(this.cells[(i + 1) % this.cells.length]);
        } else if (e.key === 'ArrowLeft' || e.key === 'ArrowUp') {
            e.preventDefault();
            this.select(this.cells[(i - 1 + this.cells.length) % this.cells.length]);
        } else if (e.key === 'Enter' && this.selected) {
            e.preventDefault();
            this.onOpen(this.selected.product);
        }
    }
}
