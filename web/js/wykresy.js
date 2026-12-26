// wykresy.js - wykresy w czystym SVG (W3), bez zewnętrznych bibliotek.
//
// Zasada działania każdego wykresu:
//   1. metoda ustaw(dane) zapamiętuje nowe dane i wywołuje rysuj(),
//   2. rysuj() czyści SVG i tworzy elementy od nowa (osie, słupki, podpisy),
//   3. słupki startują z wysokości, jaką miały poprzednio, i w animacji (funkcja animuj)
//      rosną lub maleją do nowej wartości - tak powstaje płynne przejście po zmianie filtra,
//   4. przy zmianie rozmiaru okna wykres rysuje się ponownie w nowej szerokości.

import { fmtInt, h, motionReduced } from './ui.js';

const SVG_NS = 'http://www.w3.org/2000/svg';
const KOLOR = '#c2410c';
const KOLOR_2 = '#1c5bb8';
const SIATKA = '#e2e5ea';

/** Tworzy element SVG z atrybutami i dodaje go do rodzica. */
function svgEl(tag, attrs, parent) {
    const el = document.createElementNS(SVG_NS, tag);
    for (const name in attrs) el.setAttribute(name, attrs[name]);
    if (parent) parent.appendChild(el);
    return el;
}

/**
 * Animacja: przez `czas` ms wywołuje funkcję krok(p), gdzie p rośnie od 0 do 1.
 * Krzywa "ease-out" sprawia, że ruch zwalnia pod koniec.
 */
export function animuj(czas, krok) {
    if (motionReduced()) { krok(1); return; }
    const start = performance.now();
    function klatka(teraz) {
        // znacznik czasu klatki bywa minimalnie wcześniejszy niż "start", dlatego ograniczamy do 0..1
        const t = Math.min(1, Math.max(0, (teraz - start) / czas));
        krok(1 - Math.pow(1 - t, 3));
        if (t < 1) requestAnimationFrame(klatka);
    }
    requestAnimationFrame(klatka);
}

/** Zaokrąglenie maksimum osi w górę do "ładnej" liczby (1, 2, 5, 10, 20, 50 ...). */
function ladneMaksimum(max) {
    if (max <= 0) return 1;
    const potega = Math.pow(10, Math.floor(Math.log10(max)));
    for (const m of [1, 2, 5, 10]) if (m * potega >= max) return m * potega;
    return 10 * potega;
}

// Krótki zapis liczby: 12 500 -> "12,5 tys.", 2,5 -> "2,5"
const krotko = v => (Math.abs(v) >= 1000
    ? `${(v / 1000).toLocaleString('pl-PL', { maximumFractionDigits: 1 })} tys.`
    : v.toLocaleString('pl-PL', { maximumFractionDigits: 1 }));

/** Wspólne elementy: kontener z SVG i dymkiem podpowiedzi. */
class Wykres {
    constructor(kontener, opis, wysokosc) {
        this.kontener = kontener;
        this.wysokosc = wysokosc;
        this.svg = svgEl('svg', { role: 'group', 'aria-label': opis, height: wysokosc });
        this.dymek = h('div', { class: 'chart-tip hidden', role: 'tooltip' });
        kontener.replaceChildren(h('div', { class: 'chart' }, this.svg, this.dymek));
        window.addEventListener('resize', () => this.rysuj(false));
    }

    /** Szerokość wykresu = szerokość kontenera na stronie (min. 300 px). */
    szerokosc() {
        return Math.max(300, this.kontener.clientWidth || 600);
    }

    /** Podpowiedź pokazywana po najechaniu myszą lub przejściu klawiszem Tab. */
    dodajPodpowiedz(element, tekst) {
        element.setAttribute('tabindex', '0');
        const pokaz = () => {
            this.dymek.textContent = tekst;
            this.dymek.classList.remove('hidden');
            const pole = this.kontener.getBoundingClientRect();
            const r = element.getBoundingClientRect();
            const x = Math.min(r.left - pole.left, pole.width - this.dymek.offsetWidth);
            this.dymek.style.left = `${Math.max(0, x)}px`;
            this.dymek.style.top = `${Math.max(0, r.top - pole.top - this.dymek.offsetHeight - 8)}px`;
        };
        const ukryj = () => this.dymek.classList.add('hidden');
        element.addEventListener('mouseenter', pokaz);
        element.addEventListener('focus', pokaz);
        element.addEventListener('mouseleave', ukryj);
        element.addEventListener('blur', ukryj);
    }

    /** Pozioma siatka z opisem osi Y. */
    rysujOs(max, lewo, prawo, gora, dol) {
        for (let i = 0; i <= 5; i++) {  // 6 linii siatki: 0, 1/5, 2/5 ... maksimum
            const wartosc = (max / 5) * i;
            const y = dol - ((dol - gora) * i) / 5;
            svgEl('line', { x1: lewo, x2: prawo, y1: y, y2: y, stroke: SIATKA }, this.svg);
            const t = svgEl('text', { x: lewo - 8, y: y + 4, 'text-anchor': 'end', class: 'chart-axis' }, this.svg);
            t.textContent = krotko(wartosc);
        }
    }
}

// =====================================================================================
// Wykres słupkowy pionowy - np. struktura magazynu według kategorii
// dane: [{ etykieta, wartosc, opis }]
// =====================================================================================
export class WykresSlupkowy extends Wykres {
    constructor(kontener, opis, poKliknieciu) {
        super(kontener, opis, 320);
        this.poKliknieciu = poKliknieciu;
        this.dane = [];
        this.poprzednie = {};  // poprzednia wysokość słupka dla każdej etykiety (start animacji)
    }

    ustaw(dane) {
        this.dane = dane;
        this.rysuj(true);
    }

    rysuj(animacja) {
        const W = this.szerokosc();
        const H = this.wysokosc;
        const waski = W < 560;  // na telefonie: bardziej pionowe podpisy, bez liczb nad słupkami
        const m = { gora: 24, prawo: 10, dol: waski ? 92 : 64, lewo: waski ? 52 : 70 };
        this.svg.replaceChildren();
        this.svg.setAttribute('width', W);
        this.svg.setAttribute('viewBox', `0 0 ${W} ${H}`);

        const max = ladneMaksimum(Math.max(...this.dane.map(d => d.wartosc), 1));
        this.rysujOs(max, m.lewo, W - m.prawo, m.gora, H - m.dol);

        const pas = (W - m.lewo - m.prawo) / this.dane.length;  // miejsce na jeden słupek
        const dolY = H - m.dol;
        const slupki = this.dane.map((d, i) => {
            const x = m.lewo + i * pas + pas * 0.2;
            const g = svgEl('g', { class: 'bar', role: 'button', 'aria-label': `${d.etykieta}: ${d.opis}` }, this.svg);
            const rect = svgEl('rect', { x, width: pas * 0.6, rx: 4, fill: KOLOR }, g);
            const liczba = svgEl('text', { x: x + pas * 0.3, 'text-anchor': 'middle', class: 'chart-value' }, g);
            liczba.textContent = waski ? '' : krotko(d.wartosc);
            const podpis = svgEl('text', { class: 'chart-label', 'text-anchor': 'end',
                transform: `translate(${x + pas * 0.35},${dolY + 14}) rotate(${waski ? -65 : -35})` }, g);
            podpis.textContent = d.etykieta.length > 13 ? d.etykieta.slice(0, 12) + '…' : d.etykieta;
            this.dodajPodpowiedz(g, `${d.etykieta}: ${d.opis}`);
            g.addEventListener('click', () => this.poKliknieciu && this.poKliknieciu(d));
            g.addEventListener('keydown', e => { if (e.key === 'Enter') this.poKliknieciu && this.poKliknieciu(d); });
            const cel = (d.wartosc / max) * (dolY - m.gora);
            const start = animacja ? (this.poprzednie[d.etykieta] || 0) : cel;
            this.poprzednie[d.etykieta] = cel;
            return { rect, liczba, start, cel };
        });

        // Animacja: wysokość każdego słupka przechodzi od "start" do "cel"
        animuj(700, p => {
            for (const s of slupki) {
                const wys = s.start + (s.cel - s.start) * p;
                s.rect.setAttribute('y', dolY - wys);
                s.rect.setAttribute('height', wys);
                s.liczba.setAttribute('y', dolY - wys - 6);
            }
        });
    }
}

// =====================================================================================
// Wykres liniowy - sprzedaż i dostawy w kolejnych miesiącach
// punkty: [{ etykieta, a, b }]  (a - linia główna, b - linia pomocnicza lub null)
// =====================================================================================
export class WykresLiniowy extends Wykres {
    constructor(kontener, opis) {
        super(kontener, opis, 300);
        this.punkty = [];
        this.poprzednie = {};  // poprzednie wartości dla każdego miesiąca
        this.format = v => fmtInt(v);
    }

    ustaw(punkty, format) {
        this.punkty = punkty;
        this.format = format;
        this.rysuj(true);
    }

    rysuj(animacja) {
        if (!this.punkty.length) return;
        const W = this.szerokosc();
        const H = this.wysokosc;
        const m = { gora: 20, prawo: 18, dol: 34, lewo: 70 };
        this.svg.replaceChildren();
        this.svg.setAttribute('width', W);
        this.svg.setAttribute('viewBox', `0 0 ${W} ${H}`);

        const max = ladneMaksimum(Math.max(...this.punkty.map(p => Math.max(p.a, p.b || 0)), 1));
        this.rysujOs(max, m.lewo, W - m.prawo, m.gora, H - m.dol);
        const n = this.punkty.length;
        const xNa = i => m.lewo + (i * (W - m.lewo - m.prawo)) / Math.max(1, n - 1);
        const yNa = v => H - m.dol - (v / max) * (H - m.gora - m.dol);

        // podpisy miesięcy (co któryś, żeby się nie nakładały)
        const co = Math.ceil(n / Math.max(2, Math.floor((W - m.lewo) / 64)));
        this.punkty.forEach((p, i) => {
            if (i % co !== 0 && i !== n - 1) return;
            const t = svgEl('text', { x: xNa(i), y: H - 10, 'text-anchor': 'middle', class: 'chart-axis' }, this.svg);
            t.textContent = p.etykieta;
        });

        const linia = svgEl('path', { fill: 'none', stroke: KOLOR, 'stroke-width': 3 }, this.svg);
        const linia2 = svgEl('path', { fill: 'none', stroke: KOLOR_2, 'stroke-width': 2.5, 'stroke-dasharray': '6 4' }, this.svg);
        const kropki = this.punkty.map((p, i) => {
            const c = svgEl('circle', { cx: xNa(i), r: 5, fill: '#fff', stroke: KOLOR, 'stroke-width': 3 }, this.svg);
            const opis = `${p.etykieta}: ${this.format(p.a)}` + (p.b !== null ? `, dostawy ${fmtInt(p.b)} szt.` : '');
            c.setAttribute('aria-label', opis);
            this.dodajPodpowiedz(c, opis);
            return c;
        });

        const start = this.punkty.map(p => (animacja ? this.poprzednie[p.etykieta] || { a: 0, b: 0 } : p));
        this.punkty.forEach(p => { this.poprzednie[p.etykieta] = { a: p.a, b: p.b || 0 }; });

        // Animacja: każdy punkt przesuwa się od starej wartości do nowej, linie są rysowane od nowa
        animuj(800, prog => {
            let d1 = '';
            let d2 = '';
            this.punkty.forEach((p, i) => {
                const a = start[i].a + (p.a - start[i].a) * prog;
                const b = (start[i].b || 0) + ((p.b || 0) - (start[i].b || 0)) * prog;
                d1 += `${i ? 'L' : 'M'}${xNa(i)},${yNa(a)}`;
                d2 += `${i ? 'L' : 'M'}${xNa(i)},${yNa(b)}`;
                kropki[i].setAttribute('cy', yNa(a));
            });
            linia.setAttribute('d', d1);
            linia2.setAttribute('d', this.punkty[0].b === null ? '' : d2);
        });
    }
}

// =====================================================================================
// Wykres poziomy - rejestracje według marek; obsługuje też wartości ujemne (zmiana r/r)
// dane: [{ etykieta, wartosc, kolor, opis }]
// =====================================================================================
export class WykresPoziomy extends Wykres {
    constructor(kontener, opis) {
        super(kontener, opis, 300);
        this.dane = [];
        this.poprzednie = {};
        this.format = v => krotko(v);
    }

    ustaw(dane, format) {
        this.dane = dane;
        this.format = format;
        this.rysuj(true);
    }

    rysuj(animacja) {
        const W = this.szerokosc();
        const H = this.wysokosc;
        const m = { gora: 12, prawo: 70, dol: 12, lewo: 130 };
        this.svg.replaceChildren();
        this.svg.setAttribute('width', W);
        this.svg.setAttribute('viewBox', `0 0 ${W} ${H}`);

        const ujemne = this.dane.some(d => d.wartosc < 0);
        const max = Math.max(...this.dane.map(d => Math.abs(d.wartosc)), 1) * 1.1;
        const szer = W - m.lewo - m.prawo;
        const zero = ujemne ? m.lewo + szer / 2 : m.lewo;   // pozycja wartości 0 na osi X
        const skala = ujemne ? szer / 2 / max : szer / max;  // piksele na jednostkę
        const pas = (H - m.gora - m.dol) / this.dane.length;

        const paski = this.dane.map((d, i) => {
            const y = m.gora + i * pas + (pas - 24) / 2;
            const g = svgEl('g', { role: 'img', 'aria-label': `${d.etykieta}: ${this.format(d.wartosc)}` }, this.svg);
            const podpis = svgEl('text', { x: m.lewo - 10, y: y + 17, 'text-anchor': 'end', class: 'chart-label' }, g);
            podpis.textContent = d.etykieta;
            const rect = svgEl('rect', { y, height: 24, rx: 4, fill: d.kolor }, g);
            const liczba = svgEl('text', { y: y + 17, class: 'chart-value' }, g);
            liczba.textContent = this.format(d.wartosc);
            this.dodajPodpowiedz(g, d.opis);
            const start = animacja ? (this.poprzednie[d.etykieta] || 0) : d.wartosc;
            this.poprzednie[d.etykieta] = d.wartosc;
            return { rect, liczba, start, cel: d.wartosc };
        });
        svgEl('line', { x1: zero, x2: zero, y1: m.gora, y2: H - m.dol, stroke: '#4b5563' }, this.svg);

        animuj(700, p => {
            for (const s of paski) {
                const v = s.start + (s.cel - s.start) * p;
                const dl = Math.abs(v) * skala;
                const x = v < 0 ? zero - dl : zero;
                s.rect.setAttribute('x', x);
                s.rect.setAttribute('width', dl);
                s.liczba.setAttribute('x', v < 0 ? x - 6 : x + dl + 6);
                s.liczba.setAttribute('text-anchor', v < 0 ? 'end' : 'start');
            }
        });
    }
}

/** Tabela z danymi wykresu (dla czytników ekranu i osób, które wolą liczby). */
export function tabelaDanych(naglowki, wiersze) {
    return h('details', { class: 'chart-data' }, h('summary', {}, 'Pokaż dane w tabeli'),
        h('div', { class: 'table-wrap' }, h('table', {},
            h('thead', {}, h('tr', {}, naglowki.map(x => h('th', { scope: 'col' }, x)))),
            h('tbody', {}, wiersze.map(w => h('tr', {}, w.map(c => h('td', {}, c))))))));
}
