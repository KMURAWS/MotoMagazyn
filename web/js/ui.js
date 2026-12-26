// ui.js - wspólne narzędzia interfejsu: tworzenie elementów DOM, formatowanie, komunikaty,
// okna modalne (z pułapką fokusu) i tabele obsługiwane z klawiatury.

export const $ = (sel, root = document) => root.querySelector(sel);
export const $$ = (sel, root = document) => Array.from(root.querySelectorAll(sel));

const moneyFormat = new Intl.NumberFormat('pl-PL', { style: 'currency', currency: 'PLN' });
const intFormat = new Intl.NumberFormat('pl-PL');
export const fmtMoney = v => moneyFormat.format(v || 0);
export const fmtInt = v => intFormat.format(v || 0);

/** "2026-11-20 16:28:48" -> "20.11.2026 16:28" */
export function fmtDate(s) {
    const m = /^(\d{4})-(\d{2})-(\d{2}) (\d{2}):(\d{2})/.exec(s || '');
    return m ? `${m[3]}.${m[2]}.${m[1]} ${m[4]}:${m[5]}` : (s || '');
}

/** Czy użytkownik prosi o ograniczenie animacji (systemowo lub przyciskiem w aplikacji). */
export function motionReduced() {
    return window.matchMedia('(prefers-reduced-motion: reduce)').matches ||
        document.documentElement.classList.contains('anim-paused');
}

/**
 * Tworzy element DOM. Tekst trafia zawsze do węzłów tekstowych (ochrona przed XSS).
 * Przykład: h('button', { class: 'btn', onclick: fn }, 'Zapisz')
 */
export function h(tag, attrs, ...children) {
    const el = tag.startsWith('svg:')
        ? document.createElementNS('http://www.w3.org/2000/svg', tag.slice(4))
        : document.createElement(tag);
    for (const [key, value] of Object.entries(attrs || {})) {
        if (value === null || value === undefined || value === false) continue;
        if (key === 'class') el.setAttribute('class', value);
        else if (key.startsWith('on') && typeof value === 'function') el.addEventListener(key.slice(2), value);
        else if (key === 'value') el.value = value;
        else if (key === 'checked' || key === 'selected' || key === 'disabled') el[key] = !!value;
        else el.setAttribute(key, value === true ? '' : value);
    }
    for (const child of children.flat(Infinity)) {
        if (child === null || child === undefined || child === false) continue;
        el.append(child instanceof Node ? child : document.createTextNode(String(child)));
    }
    return el;
}

export function debounce(fn, ms) {
    let t;
    return (...args) => { clearTimeout(t); t = setTimeout(() => fn(...args), ms); };
}

export const formValues = form => Object.fromEntries(new FormData(form).entries());

// ------------------------------------------------------------ komunikaty (aria-live)

let toastTimer;
export function toast(message, type = '') {
    const el = $('#toast');
    el.textContent = message;
    el.className = 'toast ' + type;
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => el.classList.add('hidden'), type === 'error' ? 6000 : 3000);
}
export const toastError = e => toast(e.message, 'error');

// ------------------------------------------------------------ okna modalne

const FOCUSABLE = 'a[href], button:not([disabled]), input:not([disabled]), select:not([disabled]), ' +
    'textarea:not([disabled]), [tabindex]:not([tabindex="-1"])';
let lastFocus = null;

/** Utrzymuje fokus klawiatury wewnątrz okna dialogowego (WCAG 2.4.3). */
function trapFocus(container, e) {
    if (e.key !== 'Tab') return;
    const items = $$(FOCUSABLE, container).filter(el => el.offsetParent !== null);
    if (!items.length) return;
    const first = items[0];
    const last = items[items.length - 1];
    if (e.shiftKey && document.activeElement === first) { last.focus(); e.preventDefault(); }
    else if (!e.shiftKey && document.activeElement === last) { first.focus(); e.preventDefault(); }
}

export function openModal(title, content) {
    const modal = $('#modal');
    if (modal.classList.contains('hidden')) lastFocus = document.activeElement;
    $('#modal-title').textContent = title;
    $('#modal-body').replaceChildren(content);
    modal.classList.remove('hidden');
    document.body.classList.add('no-scroll');
    const first = $(FOCUSABLE, $('#modal-body')) || $('.modal-close', modal);
    first.focus({ preventScroll: true });
}

export function closeModal() {
    const modal = $('#modal');
    if (modal.classList.contains('hidden')) return;
    modal.classList.add('hidden');
    document.body.classList.remove('no-scroll');
    $('#modal-body').replaceChildren();
    if (lastFocus && document.contains(lastFocus)) lastFocus.focus();
    else { const main = $('#main'); if (main) main.focus({ preventScroll: true }); }
}

export function confirmDialog(text, yesLabel = 'Tak, usuń') {
    return new Promise(resolve => {
        const box = $('#confirm');
        const previous = document.activeElement;
        $('#confirm-text').textContent = text;
        $('#confirm-yes').textContent = yesLabel;
        box.classList.remove('hidden');
        $('#confirm-no').focus();
        const finish = result => {
            box.classList.add('hidden');
            $('#confirm-yes').onclick = null;
            $('#confirm-no').onclick = null;
            if (previous) previous.focus();
            resolve(result);
        };
        $('#confirm-yes').onclick = () => finish(true);
        $('#confirm-no').onclick = () => finish(false);
    });
}

export function initDialogs() {
    $('.modal-close').addEventListener('click', closeModal);
    $('#modal').addEventListener('mousedown', e => { if (e.target.id === 'modal') closeModal(); });
    $('#modal').addEventListener('keydown', e => trapFocus($('#modal .modal-box'), e));
    $('#confirm').addEventListener('keydown', e => trapFocus($('#confirm .modal-box'), e));
    document.addEventListener('keydown', e => {
        if (e.key !== 'Escape') return;
        if (!$('#confirm').classList.contains('hidden')) $('#confirm-no').click();
        else if (!$('#lightbox').classList.contains('hidden')) return;  // galeria obsługuje Esc sama
        else closeModal();
    });
}

// ------------------------------------------------------------ tabele

/**
 * Tabela danych. headers: tekst lub { label, cls }.
 * Wiersze można tworzyć funkcją row(), która daje obsługę myszą i klawiaturą.
 */
export function table(headers, rows, emptyText = 'Brak danych', caption = null) {
    return h('div', { class: 'table-wrap' },
        h('table', {},
            caption ? h('caption', { class: 'sr-only' }, caption) : null,
            h('thead', {}, h('tr', {}, headers.map(hd =>
                typeof hd === 'string' ? h('th', { scope: 'col' }, hd) : h('th', { scope: 'col', class: hd.cls || '' }, hd.label)))),
            h('tbody', {}, rows.length ? rows : h('tr', {}, h('td', { colspan: headers.length, class: 'empty' }, emptyText)))));
}

/**
 * Wiersz tabeli otwierający szczegóły. Pierwsza komórka zawiera przycisk (dostępny z klawiatury),
 * a kliknięcie w dowolnym miejscu wiersza działa tak samo.
 */
export function row(onOpen, firstLabel, ...cells) {
    const button = h('button', { type: 'button', class: 'link-btn mono', onclick: e => { e.stopPropagation(); onOpen(); } }, firstLabel);
    return h('tr', { class: 'clickable', onclick: onOpen }, h('td', {}, button), ...cells);
}

export function card(title, ...content) {
    return h('section', { class: 'card' }, title ? h('h2', {}, title) : null, ...content);
}

export function stockBadge(p) {
    if (p.quantity <= 0) return h('span', { class: 'badge badge-bad' }, 'brak');
    if (p.quantity <= p.minQuantity) return h('span', { class: 'badge badge-warn' }, `${p.quantity} szt. – niski`);
    return h('span', { class: 'badge badge-ok' }, `${p.quantity} szt.`);
}

export function selectFrom(name, items, selected, emptyLabel, labelFn = x => x.name, extra = {}) {
    return h('select', { name, ...extra },
        emptyLabel !== null ? h('option', { value: '' }, emptyLabel) : null,
        items.map(item => h('option', { value: item.id, selected: String(item.id) === String(selected ?? '') }, labelFn(item))));
}

export function vehicleLabel(v) {
    const years = `${v.yearFrom}–${v.yearTo || 'obecnie'}`;
    return `${v.make} ${v.model} ${v.generation || ''} ${v.engine || ''} (${years})`.replace(/\s+/g, ' ');
}
