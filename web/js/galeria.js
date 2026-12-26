// galeria.js - interaktywna galeria "Katalog części" (W6).
// Miniatury -> podgląd powiększony (lightbox) z nawigacją:
//  * mysz: przyciski poprzedni/następny, kliknięcie tła zamyka,
//  * klawiatura: strzałki, Home/End, Esc; fokus utrzymywany w oknie,
//  * dotyk: przesunięcie palcem w lewo/prawo.
// Przejście między zdjęciami: View Transitions API, a gdy przeglądarka jej nie obsługuje -
// animacja @keyframes (wariant awaryjny).

import { $, h, motionReduced } from './ui.js';

export const GALLERY = [
    { file: 'filtry', category: 'Filtry', title: 'Filtry', desc: 'Filtry oleju, powietrza, kabinowe i paliwa. Najczęściej sprzedawana grupa – wymieniane przy każdym przeglądzie okresowym.' },
    { file: 'hamulce', category: 'Układ hamulcowy', title: 'Układ hamulcowy', desc: 'Tarcze, klocki i zaciski. Dobór wymaga znajomości średnicy tarczy – dlatego tak ważne jest wyszukiwanie po numerze VIN.' },
    { file: 'zaplon', category: 'Układ zapłonowy', title: 'Układ zapłonowy', desc: 'Świece zapłonowe do silników benzynowych. Różnią się gwintem, długością i liczbą elektrod.' },
    { file: 'rozrzad', category: 'Rozrząd', title: 'Rozrząd', desc: 'Komplety rozrządu z paskiem, rolkami i pompą wody. Wymiana zalecana co 120–210 tys. km, zgodnie z zaleceniem producenta.' },
    { file: 'zawieszenie', category: 'Zawieszenie', title: 'Zawieszenie', desc: 'Amortyzatory, sprężyny i elementy kolumny McPherson. Wymieniane parami na jednej osi.' },
    { file: 'oleje', category: 'Oleje i płyny', title: 'Oleje i płyny', desc: 'Oleje silnikowe z normami producentów (np. VW 504.00/507.00) oraz płyny eksploatacyjne.' },
    { file: 'elektryka', category: 'Elektryka', title: 'Elektryka', desc: 'Akumulatory i osprzęt elektryczny. Sprzedaż wyraźnie rośnie zimą – widać to na wykresie w zakładce Analizy.' },
    { file: 'wycieraczki', category: 'Wycieraczki', title: 'Wycieraczki', desc: 'Pióra wycieraczek płaskie i szkieletowe. Komplety dobierane do długości ramion w danym modelu.' },
    { file: 'oswietlenie', category: 'Oświetlenie', title: 'Oświetlenie', desc: 'Żarówki halogenowe H1, H4, H7 oraz oświetlenie pomocnicze. Sezon sprzedaży: jesień i zima.' },
];

export class Gallery {
    constructor(grid, lightbox, { onShowProducts, countFor } = {}) {
        this.grid = grid;
        this.box = lightbox;
        this.onShowProducts = onShowProducts;
        this.countFor = countFor || (() => null);
        this.index = 0;
        this.previousFocus = null;

        $('.lb-prev', lightbox).addEventListener('click', () => this.go(-1));
        $('.lb-next', lightbox).addEventListener('click', () => this.go(1));
        $('.lb-close', lightbox).addEventListener('click', () => this.close());
        $('.lb-products', lightbox).addEventListener('click', () => {
            const item = GALLERY[this.index];
            this.close();
            if (this.onShowProducts) this.onShowProducts(item.category);
        });
        lightbox.addEventListener('mousedown', e => { if (e.target === lightbox) this.close(); });
        // Klawiatura nasłuchiwana na dokumencie - działa także, gdy fokus "wypadnie" po geście dotykowym
        document.addEventListener('keydown', e => { if (!this.box.classList.contains('hidden')) this.onKey(e); });

        // Gesty dotykowe (Pointer Events obsługują też pióro i mysz)
        let startX = null;
        const stage = $('.lb-stage', lightbox);
        stage.addEventListener('pointerdown', e => { startX = e.clientX; e.preventDefault(); });
        stage.addEventListener('pointercancel', () => { startX = null; });
        stage.addEventListener('pointerup', e => {
            if (startX === null) return;
            const dx = e.clientX - startX;
            startX = null;
            if (Math.abs(dx) > 50) this.go(dx < 0 ? 1 : -1);
            if (!this.box.contains(document.activeElement)) $('.lb-close', this.box).focus({ preventScroll: true });
        });
    }

    render() {
        this.grid.replaceChildren(...GALLERY.map((item, i) => {
            const count = this.countFor(item.category);
            return h('li', {},
                h('button', { type: 'button', class: 'thumb', 'aria-label': `Powiększ: ${item.title}`, onclick: () => this.open(i) },
                    h('img', { src: `media/galeria/${item.file}.svg`, alt: '', width: 480, height: 360, loading: 'lazy', decoding: 'async' }),
                    h('span', { class: 'thumb-caption' }, item.title,
                        count !== null ? h('span', { class: 'thumb-count' }, `${count} poz.`) : null)));
        }));
    }

    open(i) {
        this.previousFocus = document.activeElement;
        this.index = i;
        this.show(0);
        this.box.classList.remove('hidden');
        this.box.classList.add('lb-opening');
        setTimeout(() => this.box.classList.remove('lb-opening'), 400);
        document.body.classList.add('no-scroll');
        $('.lb-close', this.box).focus();
    }

    close() {
        this.box.classList.add('hidden');
        document.body.classList.remove('no-scroll');
        if (this.previousFocus) this.previousFocus.focus();
    }

    go(delta) {
        this.index = (this.index + delta + GALLERY.length) % GALLERY.length;
        this.show(delta);
    }

    /** Podmiana treści z animowanym przejściem. */
    show(direction) {
        const item = GALLERY[this.index];
        const update = () => {
            const img = $('.lb-img', this.box);
            img.src = `media/galeria/${item.file}.svg`;
            img.alt = `Ilustracja: ${item.title}`;
            $('.lb-title', this.box).textContent = item.title;
            $('.lb-desc', this.box).textContent = item.desc;
            $('.lb-counter', this.box).textContent = `${this.index + 1} / ${GALLERY.length}`;
        };
        if (!direction || motionReduced()) { update(); return; }

        if (document.startViewTransition) {
            document.startViewTransition(update);
        } else {  // wariant awaryjny: animacja CSS @keyframes
            update();
            const stage = $('.lb-stage', this.box);
            stage.classList.remove('slide-next', 'slide-prev');
            void stage.offsetWidth;  // restart animacji
            stage.classList.add(direction > 0 ? 'slide-next' : 'slide-prev');
        }
    }

    onKey(e) {
        if (e.key === 'ArrowRight') { this.go(1); e.preventDefault(); }
        else if (e.key === 'ArrowLeft') { this.go(-1); e.preventDefault(); }
        else if (e.key === 'Home') { this.index = 0; this.show(-1); e.preventDefault(); }
        else if (e.key === 'End') { this.index = GALLERY.length - 1; this.show(1); e.preventDefault(); }
        else if (e.key === 'Escape') { this.close(); e.preventDefault(); }
        else if (e.key === 'Tab') {  // pułapka fokusu
            const items = [...this.box.querySelectorAll('button')];
            const first = items[0];
            const last = items[items.length - 1];
            if (e.shiftKey && document.activeElement === first) { last.focus(); e.preventDefault(); }
            else if (!e.shiftKey && document.activeElement === last) { first.focus(); e.preventDefault(); }
        }
    }
}
