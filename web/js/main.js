// main.js - inicjalizacja aplikacji, nawigacja i widoki MotoMagazynu.
// Moduły: ui.js (narzędzia), api.js + demo.js (komunikacja / tryb statyczny), vin.js,
// wykresy.js (W3), scena.js (W4), odtwarzacz.js (W5), galeria.js (W6).

import { api, initBackend, mode, resetDemoData, withQuery } from './api.js';
import { GALLERY, Gallery } from './galeria.js';
import { VideoPlayer } from './odtwarzacz.js';
import { WarehouseScene } from './scena.js';
import {
    $, $$, card, closeModal, confirmDialog, debounce, fmtDate, fmtInt, fmtMoney, formValues, h, initDialogs,
    openModal, row, selectFrom, stockBadge, table, toast, toastError, vehicleLabel,
} from './ui.js';
import { normalizeVin, transliterate } from './vin.js';
import { WykresLiniowy, WykresPoziomy, WykresSlupkowy, tabelaDanych } from './wykresy.js';

const state = {
    user: null,
    dict: { categories: [], manufacturers: [], vehicles: [], patterns: [] },
    productsPage: 1,
    view: null,
    vin: null,          // ostatnie wyszukiwanie VIN: { vin, vehicleId, categoryId, inStock }
    market: null,       // dane rejestracji (data/rejestracje.json)
};

const VIEWS = {
    dashboard: { title: 'Pulpit', hash: 'pulpit' },
    products: { title: 'Asortyment', hash: 'asortyment' },
    vin: { title: 'Wyszukiwanie części po numerze VIN', hash: 'vin' },
    warehouse: { title: 'Mapa magazynu', hash: 'magazyn' },
    analytics: { title: 'Analizy i wykresy', hash: 'analizy' },
    gallery: { title: 'Katalog części', hash: 'katalog' },
    stock: { title: 'Ruchy magazynowe', hash: 'ruchy' },
    dictionaries: { title: 'Słowniki i pojazdy', hash: 'slowniki', admin: true },
    users: { title: 'Użytkownicy systemu', hash: 'uzytkownicy', admin: true },
    account: { title: 'Moje konto', hash: 'konto' },
};

const STOCK_REASONS = ['Przyjęcie dostawy', 'Sprzedaż', 'Zwrot od klienta', 'Reklamacja / zwrot do dostawcy', 'Korekta inwentaryzacyjna'];
const isAdmin = () => state.user && state.user.role === 'admin';
const imageFor = categoryName => GALLERY.find(g => g.category === categoryName);

// Wszystkie zapytania do serwera przechodzą przez tę funkcję (zob. api.js)
const call = (method, url, data) => api(method, url, data);

// ============================================================ logowanie i start

function setVisible(el, visible) {
    el.classList.toggle('hidden', !visible);
    el.hidden = !visible;
}

function showLogin() {
    state.user = null;
    state.vin = null;
    closeModal();
    stopWarehouse();
    if (player) player.pause();
    $('#vin-result').replaceChildren();
    setVisible($('#app-view'), false);
    setVisible($('#login-view'), true);
    $('.skip-link').setAttribute('href', '#login-form');
    $('#login-form [name=login]').focus();
}

async function showApp() {
    setVisible($('#login-view'), false);
    setVisible($('#app-view'), true);
    $('.skip-link').setAttribute('href', '#main');
    $('#user-name').textContent = state.user.fullName;
    const role = $('#user-role');
    role.textContent = isAdmin() ? 'administrator' : 'pracownik';
    role.className = 'badge ' + (isAdmin() ? 'badge-admin' : 'badge-info');
    $$('.admin-only').forEach(el => el.classList.toggle('hidden', !isAdmin()));
    setVisible($('#demo-banner'), mode === 'demo');
    try { await loadDictionaries(); } catch (e) { toastError(e); }
    route();
}

$('#login-form').addEventListener('submit', async e => {
    e.preventDefault();
    const err = $('#login-error');
    err.classList.add('hidden');
    try {
        state.user = await call('POST', '/api/login', formValues(e.target));
        e.target.reset();
        await showApp();
    } catch (ex) {
        err.textContent = ex.message;
        err.classList.remove('hidden');
    }
});

$$('[data-login]').forEach(b => b.addEventListener('click', () => {
    $('#login-form [name=login]').value = b.dataset.login;
    $('#login-form [name=password]').value = b.dataset.password;
    $('#login-form').requestSubmit();
}));

$('#logout-btn').addEventListener('click', async () => {
    try { await call('POST', '/api/logout'); } catch (e) { /* ignorujemy */ }
    showLogin();
});

$('#demo-reset').addEventListener('click', async () => {
    if (await confirmDialog('Przywrócić dane demonstracyjne? Wszystkie zmiany zapisane w tej przeglądarce zostaną usunięte.', 'Przywróć'))
        resetDemoData();
});

document.addEventListener('session-expired', () => { if (state.user) { toast('Sesja wygasła – zaloguj się ponownie', 'error'); showLogin(); } });

// Wstrzymywanie animacji (wymaganie: animacje dłuższe niż 5 s można zatrzymać)
const motionBtn = $('#motion-btn');
function setMotionPaused(paused) {
    document.documentElement.classList.toggle('anim-paused', paused);
    motionBtn.setAttribute('aria-pressed', String(paused));
    motionBtn.textContent = paused ? 'Wznów animacje' : 'Wstrzymaj animacje';
    try { localStorage.setItem('motomagazyn-anim-paused', paused ? '1' : '0'); } catch (e) { /* tryb prywatny */ }
}
motionBtn.addEventListener('click', () => setMotionPaused(!document.documentElement.classList.contains('anim-paused')));

// ============================================================ słowniki (cache)

async function loadDictionaries() {
    const [categories, manufacturers, vehicles] = await Promise.all([
        call('GET', '/api/categories'), call('GET', '/api/manufacturers'), call('GET', '/api/vehicles')]);
    state.dict.categories = categories;
    state.dict.manufacturers = manufacturers;
    state.dict.vehicles = vehicles.vehicles;
    state.dict.patterns = vehicles.patterns;

    $$('select[data-dict]').forEach(sel => {
        const current = sel.value;
        const items = state.dict[sel.dataset.dict];
        const labelFn = sel.dataset.dict === 'vehicles' ? vehicleLabel : x => x.name;
        sel.replaceChildren(h('option', { value: '' }, sel.dataset.empty),
            ...items.map(i => h('option', { value: i.id, selected: String(i.id) === current }, labelFn(i))));
    });
}

// ============================================================ nawigacja (adres #hash)

const renderers = {
    dashboard: renderDashboard,
    products: () => loadProducts(state.productsPage),
    vin: () => { buildVinSvg(); if (state.vin) runVinSearch(); },
    warehouse: renderWarehouse,
    analytics: renderAnalytics,
    gallery: () => gallery.render(),
    stock: renderMovements,
    dictionaries: renderDictionaries,
    users: renderUsers,
    account: () => {},
};

function viewFromHash() {
    const hash = location.hash.replace('#', '');
    const name = Object.keys(VIEWS).find(k => VIEWS[k].hash === hash);
    if (!name || (VIEWS[name].admin && !isAdmin())) return 'dashboard';
    return name;
}

function route() {
    if (!state.user) return;
    showView(viewFromHash());
}

function showView(name) {
    if (state.view === 'warehouse' && name !== 'warehouse') stopWarehouse();
    if (state.view === 'vin' && name !== 'vin' && player) player.pause();
    state.view = name;
    $$('.nav-item').forEach(a => {
        if (a.dataset.view === name) a.setAttribute('aria-current', 'page'); else a.removeAttribute('aria-current');
    });
    $$('.view').forEach(v => setVisible(v, v.id === `view-${name}`));
    $('#view-title').textContent = VIEWS[name].title;
    document.title = `${VIEWS[name].title} – MotoMagazyn`;
    Promise.resolve(renderers[name]()).catch(toastError);
}

function go(name) {
    const hash = `#${VIEWS[name].hash}`;
    if (location.hash === hash) showView(name); else location.hash = hash;
}

function refreshView() {
    Promise.resolve(renderers[state.view]()).catch(toastError);
}

window.addEventListener('hashchange', () => {
    route();
    $('#main').focus({ preventScroll: true });
});

// ============================================================ pulpit

// Punkty na schemacie auta (współrzędne w układzie viewBox 720 x 300)
const HOTSPOTS = [
    { category: 'Oświetlenie', x: 700, y: 175 },
    { category: 'Wycieraczki', x: 445, y: 115 },
    { category: 'Filtry', x: 540, y: 174 },
    { category: 'Układ zapłonowy', x: 587, y: 174 },
    { category: 'Elektryka', x: 634, y: 174 },
    { category: 'Rozrząd', x: 563, y: 208 },
    { category: 'Oleje i płyny', x: 610, y: 208 },
    { category: 'Układ hamulcowy', x: 540, y: 262 },
    { category: 'Zawieszenie', x: 180, y: 185 },
];

function buildCar() {
    const layer = $('#car-hotspots');
    const legend = $('#car-legend');
    layer.replaceChildren();
    legend.replaceChildren();
    HOTSPOTS.forEach((spot, i) => {
        const cat = state.dict.categories.find(c => c.name === spot.category);
        const g = h('svg:g', { class: 'hotspot', 'data-i': i, 'aria-hidden': 'true' },
            h('svg:circle', { class: 'ring', cx: spot.x, cy: spot.y, r: 11 }),
            h('svg:circle', { class: 'dot', cx: spot.x, cy: spot.y, r: 11 }),
            h('svg:text', { x: spot.x, y: spot.y }, String(i + 1)));
        g.querySelector('.ring').style.animationDelay = `${i * 0.24}s`;
        const button = h('button', { type: 'button', 'data-i': i },
            h('span', { class: 'num', 'aria-hidden': 'true' }, String(i + 1)), spot.category,
            h('span', { class: 'count' }, cat ? `${cat.products} poz.` : ''));
        const activate = on => {
            g.classList.toggle('active', on);
            button.classList.toggle('active', on);
        };
        for (const el of [g, button]) {
            el.addEventListener('mouseenter', () => activate(true));
            el.addEventListener('mouseleave', () => activate(false));
            el.addEventListener('click', () => goToCategory(spot.category));
        }
        button.addEventListener('focus', () => activate(true));
        button.addEventListener('blur', () => activate(false));
        layer.append(g);
        legend.append(h('li', {}, button));
    });
}

function goToCategory(categoryName) {
    const cat = state.dict.categories.find(c => c.name === categoryName);
    filtersForm.reset();
    if (cat) filtersForm.categoryId.value = cat.id;
    state.productsPage = 1;
    go('products');
}

async function renderDashboard() {
    const s = await call('GET', '/api/stats');
    const tiles = [
        ['Pozycje w asortymencie', s.products, fmtInt, ''],
        ['Sztuk w magazynie', s.units, fmtInt, ''],
        ['Wartość magazynu', s.stockValue, fmtMoney, ''],
        ['Niski stan', s.lowStock, fmtInt, s.lowStock ? 'stat-warn' : ''],
        ['Brak na stanie', s.outOfStock, fmtInt, s.outOfStock ? 'stat-bad' : ''],
        ['Modele pojazdów', s.vehicles, fmtInt, ''],
    ];
    $('#stats').replaceChildren(...tiles.map(([label, value, fmt, cls]) =>
        h('div', { class: 'stat ' + cls }, h('div', { class: 'stat-label' }, label), h('div', { class: 'stat-value' }, fmt(value)))));
    buildCar();
    $('#low-stock').replaceChildren(table(['Nr katalogowy', 'Nazwa', { label: 'Stan', cls: 'num' }],
        s.lowStockItems.map(p => row(() => openProduct(p.id), p.catalogNumber,
            h('td', {}, p.name, h('div', { class: 'hint' }, p.manufacturer || '')),
            h('td', { class: 'num' }, stockBadge(p)))),
        'Wszystkie produkty mają wystarczający stan', 'Produkty o niskim stanie magazynowym'));
    $('#recent-movements').replaceChildren(movementsTable(s.recentMovements, 'compact'));
}

// ============================================================ asortyment

const filtersForm = $('#product-filters');

async function loadProducts(page = 1) {
    state.productsPage = page;
    const params = formValues(filtersForm);
    params.page = page;
    params.pageSize = 20;
    const data = await call('GET', withQuery('/api/products', params));

    const rows = data.items.map(p => row(() => openProduct(p.id), p.catalogNumber,
        h('td', {}, p.name),
        h('td', {}, p.category || '—'),
        h('td', {}, p.manufacturer || '—'),
        h('td', { class: 'num' }, fmtMoney(p.price)),
        h('td', { class: 'num' }, stockBadge(p)),
        h('td', {}, p.location || '—'),
        h('td', {}, p.substitutesCount ? h('span', { class: 'badge' }, `${p.substitutesCount} (dost. ${p.substitutesQuantity} szt.)`) : '—')));

    $('#products-table').replaceChildren(table(
        ['Nr katalogowy', 'Nazwa', 'Kategoria', 'Producent', { label: 'Cena', cls: 'num' },
            { label: 'Stan', cls: 'num' }, 'Lokalizacja', 'Zamienniki'],
        rows, 'Nie znaleziono produktów spełniających kryteria', 'Lista produktów'));

    $('#products-pager').replaceChildren(
        h('span', { class: 'hint' }, `Znaleziono: ${fmtInt(data.total)} • strona ${data.page} z ${Math.max(1, data.pages)}`),
        h('div', { class: 'buttons' },
            h('button', { type: 'button', class: 'btn btn-light btn-small', disabled: page <= 1, onclick: () => loadProducts(page - 1).catch(toastError) }, '‹ Poprzednia'),
            h('button', { type: 'button', class: 'btn btn-light btn-small', disabled: page >= data.pages, onclick: () => loadProducts(page + 1).catch(toastError) }, 'Następna ›')));
}

const reloadProducts = debounce(() => loadProducts(1).catch(toastError), 300);
filtersForm.addEventListener('input', reloadProducts);
filtersForm.addEventListener('submit', e => { e.preventDefault(); reloadProducts(); });
filtersForm.addEventListener('reset', () => setTimeout(reloadProducts, 0));
$('#add-product-btn').addEventListener('click', () => openProductForm(null));

// ------------------------------------------------------------ karta produktu

async function openProduct(id) {
    try { renderProductModal(await call('GET', `/api/products/${id}`)); } catch (e) { toastError(e); }
}

function afterProductChange(p) {
    renderProductModal(p);
    refreshView();
}

function renderProductModal(p) {
    const detail = (label, value, cls = '') =>
        h('div', {}, h('div', { class: 'label' }, label), h('div', { class: 'value ' + cls }, value));
    const img = imageFor(p.category);

    const content = h('div', {},
        h('div', { class: img ? 'detail-head' : '' },
            img ? h('img', { src: `media/galeria/${img.file}.svg`, alt: `Ilustracja kategorii: ${img.title}`, width: 140, height: 105 }) : null,
            h('div', { class: 'detail-grid' },
                detail('Numer katalogowy', p.catalogNumber, 'mono'),
                detail('Producent', p.manufacturer || '—'),
                detail('Kategoria', p.category || '—'),
                detail('Cena', fmtMoney(p.price)),
                detail('Stan magazynowy', stockBadge(p)),
                detail('Stan minimalny', `${p.minQuantity} szt.`),
                detail('Lokalizacja', p.location || '—'))),
        p.description ? h('p', {}, p.description) : null,
        stockBox(p),
        h('h3', {}, 'Zamienniki'),
        substitutesSection(p),
        h('h3', {}, 'Pasuje do pojazdów'),
        vehiclesSection(p),
        h('h3', {}, 'Historia ruchów magazynowych'),
        movementsTable(p.movements, 'product'),
        isAdmin() ? h('div', { class: 'actions' },
            h('button', { type: 'button', class: 'btn btn-danger', onclick: () => deleteProduct(p) }, 'Usuń produkt'),
            h('button', { type: 'button', class: 'btn btn-light', onclick: () => openProductForm(p) }, 'Edytuj dane')) : null);

    openModal(p.name, content);
}

function stockBox(p) {
    const qty = h('input', { type: 'number', name: 'qty', min: 1, value: 1, class: 'narrow' });
    const reason = h('select', { name: 'reason' }, STOCK_REASONS.map(r => h('option', {}, r)));
    const send = async sign => {
        const n = parseInt(qty.value, 10);
        if (!n || n < 1) { toast('Podaj dodatnią liczbę sztuk', 'error'); return; }
        try {
            const updated = await call('POST', `/api/products/${p.id}/stock`, { change: sign * n, reason: reason.value });
            toast(sign > 0 ? `Przyjęto ${n} szt.` : `Wydano ${n} szt.`, 'success');
            afterProductChange(updated);
        } catch (e) { toastError(e); }
    };
    return h('div', { class: 'stock-box' },
        h('div', { class: 'form-inline' },
            h('label', {}, 'Ilość (szt.)', qty),
            h('label', {}, 'Powód operacji', reason),
            h('button', { type: 'button', class: 'btn btn-ok', onclick: () => send(1) }, '+ Przyjęcie'),
            h('button', { type: 'button', class: 'btn btn-primary', onclick: () => send(-1) }, '− Wydanie')));
}

function substitutesSection(p) {
    const rows = p.substitutes.map(s => row(() => openProduct(s.id), s.catalogNumber,
        h('td', {}, s.name),
        h('td', {}, s.manufacturer || '—'),
        h('td', { class: 'num' }, fmtMoney(s.price)),
        h('td', { class: 'num' }, stockBadge({ quantity: s.quantity, minQuantity: 0 })),
        isAdmin() ? h('td', {}, h('button', {
            type: 'button', class: 'icon-btn', 'aria-label': `Usuń zamiennik ${s.catalogNumber}`,
            onclick: async e => {
                e.stopPropagation();
                try { afterProductChange(await call('DELETE', `/api/products/${p.id}/substitutes/${s.id}`)); } catch (ex) { toastError(ex); }
            },
        }, '×')) : null));

    const headers = ['Nr katalogowy', 'Nazwa', 'Producent', { label: 'Cena', cls: 'num' }, { label: 'Stan', cls: 'num' }];
    if (isAdmin()) headers.push('Usuń');
    const wrap = h('div', {}, table(headers, rows, 'Brak zdefiniowanych zamienników'));

    if (isAdmin()) {
        const select = h('select', { name: 'substituteId', 'aria-label': 'Wybierz zamiennik' }, h('option', { value: '' }, 'Wczytywanie produktów…'));
        const params = { pageSize: 100 };
        if (p.categoryId) params.categoryId = p.categoryId;
        call('GET', withQuery('/api/products', params)).then(data => {
            const taken = new Set(p.substitutes.map(s => s.id).concat([p.id]));
            const options = data.items.filter(x => !taken.has(x.id));
            select.replaceChildren(h('option', { value: '' }, options.length ? 'Wybierz zamiennik (ta sama kategoria)…' : 'Brak innych produktów w kategorii'),
                ...options.map(x => h('option', { value: x.id }, `${x.catalogNumber} – ${x.name} (${x.manufacturer || '—'})`)));
        }).catch(toastError);
        wrap.append(h('div', { class: 'form-inline' }, select,
            h('button', {
                type: 'button', class: 'btn btn-light', onclick: async () => {
                    if (!select.value) return;
                    try { afterProductChange(await call('POST', `/api/products/${p.id}/substitutes`, { substituteId: select.value })); toast('Dodano zamiennik', 'success'); } catch (e) { toastError(e); }
                },
            }, 'Dodaj zamiennik')));
    }
    return wrap;
}

function vehiclesSection(p) {
    const wrap = h('div', {},
        p.vehicles.length ? p.vehicles.map(v => h('span', { class: 'tag' }, vehicleLabel(v),
            isAdmin() ? h('button', {
                type: 'button', class: 'icon-btn', 'aria-label': `Usuń powiązanie z pojazdem ${vehicleLabel(v)}`,
                onclick: async () => { try { afterProductChange(await call('DELETE', `/api/products/${p.id}/vehicles/${v.id}`)); } catch (e) { toastError(e); } },
            }, '×') : null))
            : h('p', { class: 'hint' }, 'Nie przypisano pojazdów – część nie pojawi się w wynikach wyszukiwania po VIN.'));

    if (isAdmin()) {
        const taken = new Set(p.vehicles.map(v => v.id));
        const select = selectFrom('vehicleId', state.dict.vehicles.filter(v => !taken.has(v.id)), '', 'Wybierz pojazd…', vehicleLabel, { 'aria-label': 'Pojazd do przypisania' });
        wrap.append(h('div', { class: 'form-inline' }, select,
            h('button', {
                type: 'button', class: 'btn btn-light', onclick: async () => {
                    if (!select.value) return;
                    try { afterProductChange(await call('POST', `/api/products/${p.id}/vehicles`, { vehicleId: select.value })); toast('Przypisano pojazd', 'success'); } catch (e) { toastError(e); }
                },
            }, 'Przypisz pojazd')));
    }
    return wrap;
}

function openProductForm(p) {
    const isNew = !p;
    p = p || { catalogNumber: '', name: '', price: '', minQuantity: 1, location: '', description: '' };
    const form = h('form', { class: 'form-grid' },
        h('label', {}, 'Numer katalogowy *', h('input', { name: 'catalogNumber', required: true, maxlength: 64, value: p.catalogNumber })),
        h('label', {}, 'Nazwa *', h('input', { name: 'name', required: true, maxlength: 200, value: p.name })),
        h('label', {}, 'Kategoria', selectFrom('categoryId', state.dict.categories, p.categoryId, '— brak —')),
        h('label', {}, 'Producent', selectFrom('manufacturerId', state.dict.manufacturers, p.manufacturerId, '— brak —')),
        h('label', {}, 'Cena (zł) *', h('input', { name: 'price', type: 'number', min: 0, step: '0.01', required: true, value: p.price })),
        isNew ? h('label', {}, 'Stan początkowy (szt.)', h('input', { name: 'quantity', type: 'number', min: 0, value: 0 }))
            : h('label', {}, 'Stan (zmiana przez przyjęcie/wydanie)', h('input', { value: `${p.quantity} szt.`, disabled: true })),
        h('label', {}, 'Stan minimalny (szt.) *', h('input', { name: 'minQuantity', type: 'number', min: 0, required: true, value: p.minQuantity })),
        h('label', {}, 'Lokalizacja w magazynie', h('input', { name: 'location', maxlength: 50, placeholder: 'np. A-01-03 (regał-półka-miejsce)', value: p.location })),
        h('label', { class: 'full' }, 'Opis / dane techniczne', h('textarea', { name: 'description', maxlength: 2000 }, p.description)),
        h('div', { class: 'actions full' },
            h('button', { type: 'button', class: 'btn btn-light', onclick: () => (isNew ? closeModal() : openProduct(p.id)) }, 'Anuluj'),
            h('button', { type: 'submit', class: 'btn btn-primary' }, isNew ? 'Dodaj produkt' : 'Zapisz zmiany')));

    form.addEventListener('submit', async e => {
        e.preventDefault();
        try {
            const saved = isNew ? await call('POST', '/api/products', formValues(form)) : await call('PUT', `/api/products/${p.id}`, formValues(form));
            toast(isNew ? 'Dodano produkt' : 'Zapisano zmiany', 'success');
            afterProductChange(saved);
        } catch (ex) { toastError(ex); }
    });
    openModal(isNew ? 'Nowy produkt' : `Edycja: ${p.name}`, form);
}

async function deleteProduct(p) {
    if (!await confirmDialog(`Czy na pewno usunąć produkt „${p.name}” (${p.catalogNumber})? Historia ruchów zostanie usunięta.`)) return;
    try {
        await call('DELETE', `/api/products/${p.id}`);
        closeModal();
        toast('Usunięto produkt', 'success');
        refreshView();
    } catch (e) { toastError(e); }
}

// ============================================================ ruchy magazynowe

/** mode: 'full' (ruchy magazynowe), 'compact' (pulpit), 'product' (karta produktu) */
function movementsTable(rows, viewMode = 'full') {
    const showProduct = viewMode !== 'product';
    const showAfter = viewMode !== 'compact';
    const headers = [];
    if (showProduct) headers.push('Produkt');
    headers.push('Data', { label: 'Zmiana', cls: 'num' });
    if (showAfter) headers.push({ label: 'Stan po', cls: 'num' });
    headers.push('Powód', 'Użytkownik');

    const cells = m => [
        h('td', { class: 'mono' }, fmtDate(m.createdAt)),
        h('td', { class: 'num' }, h('span', { class: 'badge ' + (m.change > 0 ? 'badge-ok' : 'badge-bad') }, (m.change > 0 ? '+' : '') + m.change)),
        showAfter ? h('td', { class: 'num' }, m.quantityAfter) : null,
        h('td', {}, m.reason),
        h('td', {}, m.user)];
    return table(headers, rows.map(m => (showProduct
        ? row(() => openProduct(m.productId), m.catalogNumber, ...cells(m))
        : h('tr', {}, ...cells(m)))), 'Brak zarejestrowanych operacji', 'Ruchy magazynowe');
}

async function renderMovements() {
    const rows = await call('GET', '/api/movements?limit=200');
    $('#movements-table').replaceChildren(movementsTable(rows));
}

// ============================================================ wyszukiwanie po VIN

const vinInput = $('#vin-input');
const VIN_SEGMENTS = [
    { id: 'wmi', from: 0, to: 3, label: 'WMI', desc: 'producent', color: '#c2410c', text: '#9a3412' },
    { id: 'vds', from: 3, to: 9, label: 'VDS', desc: 'opis pojazdu', color: '#1c5bb8', text: '#1a4f9c' },
    { id: 'vis', from: 9, to: 17, label: 'VIS', desc: 'rok, fabryka, nr seryjny', color: '#2b8a3e', text: '#1e7b34' },
];
const SAMPLE_VIN = 'WVWZZZAUZFW123456';
let vinSvgBuilt = false;
let lastVinShown = '';

/** Infografika SVG budowy numeru VIN - wypełniana na żywo podczas wpisywania. */
function buildVinSvg() {
    if (vinSvgBuilt) return;
    vinSvgBuilt = true;
    const svg = $('#vin-svg');
    const bw = 40;
    const step = 44;
    const x0 = 6;
    for (const seg of VIN_SEGMENTS) {
        const g = h('svg:g', { class: `seg seg-${seg.id}`, 'data-seg': seg.id });
        for (let i = seg.from; i < seg.to; i++) {
            g.append(h('svg:g', { class: 'box', 'data-i': i },
                h('svg:rect', { x: x0 + i * step, y: 8, width: bw, height: 46, rx: 6 }),
                h('svg:text', { x: x0 + i * step + bw / 2, y: 40 }, '')),
            h('svg:text', { class: 'pos', x: x0 + i * step + bw / 2, y: 72 }, String(i + 1)));
        }
        const left = x0 + seg.from * step;
        const right = x0 + (seg.to - 1) * step + bw;
        const mid = (left + right) / 2;
        g.append(
            h('svg:path', { class: 'bracket', d: `M${left} 82 v8 H${right} v-8`, stroke: seg.color }),
            h('svg:text', { class: 'seg-label', x: mid, y: 112, fill: seg.text }, `${seg.label} (${seg.from + 1}–${seg.to})`),
            h('svg:text', { class: 'seg-desc', x: mid, y: 132 }, seg.desc));
        svg.append(g);
    }
    updateVinSvg('');
}

function updateVinSvg(raw) {
    const vin = normalizeVin(raw).slice(0, 17);
    $$('#vin-svg .box').forEach(box => {
        const i = Number(box.dataset.i);
        const c = vin[i] || '';
        const text = box.querySelector('text');
        const changed = text.textContent !== c;
        text.textContent = c;
        const bad = c && transliterate(c) < 0;
        box.querySelector('rect').setAttribute('stroke', bad ? '#b02525' : (c ? '#4f5a68' : '#a9b1bc'));
        if (changed && c) { box.classList.remove('typed'); void box.getBBox(); box.classList.add('typed'); }
    });
    lastVinShown = vin;
}

/** Podświetlenie sekcji VIN - wywoływane przez rozdziały filmu (synchronizacja z czasem). */
function setVinFocus(segmentId) {
    const svg = $('#vin-svg');
    svg.classList.toggle('has-focus', !!segmentId);
    $$('.seg', svg).forEach(g => g.classList.toggle('focus', g.dataset.seg === segmentId));
    if (segmentId && !normalizeVin(vinInput.value)) updateVinSvg(SAMPLE_VIN);
    if (!segmentId && !normalizeVin(vinInput.value) && lastVinShown === SAMPLE_VIN) updateVinSvg('');
}

vinInput.addEventListener('input', () => {
    const n = normalizeVin(vinInput.value).length;
    $('#vin-counter').textContent = `${n} / 17 znaków`;
    updateVinSvg(vinInput.value);
});

$('#vin-form').addEventListener('submit', e => {
    e.preventDefault();
    const vin = normalizeVin(vinInput.value);
    if (vin.length !== 17) { toast(`Numer VIN musi mieć 17 znaków (wpisano ${vin.length})`, 'error'); return; }
    state.vin = { vin, vehicleId: '', categoryId: '', inStock: '' };
    runVinSearch();
});

$('#vin-form').addEventListener('click', e => {
    const chip = e.target.closest('[data-vin]');
    if (!chip) return;
    vinInput.value = chip.dataset.vin;
    vinInput.dispatchEvent(new Event('input'));
    state.vin = { vin: chip.dataset.vin, vehicleId: '', categoryId: '', inStock: '' };
    runVinSearch();
});

async function runVinSearch() {
    const s = state.vin;
    try {
        renderVinResult(await call('GET', withQuery(`/api/vin/${encodeURIComponent(s.vin)}`,
            { vehicleId: s.vehicleId, categoryId: s.categoryId, inStock: s.inStock })));
    } catch (e) {
        state.vin = null;
        $('#vin-result').replaceChildren(card(null, h('div', { class: 'form-error', role: 'alert' }, e.message)));
    }
}

function renderVinResult(r) {
    const s = state.vin;
    const info = (label, value) => [h('dt', {}, label), h('dd', {}, value)];

    const decoded = card('Dekodowanie numeru VIN',
        h('div', { class: 'vin-display', 'aria-label': `Numer VIN ${r.vin}` },
            h('span', { class: 'seg-wmi', title: 'WMI – kod producenta' }, r.wmi),
            h('span', { class: 'seg-vds', title: 'VDS – opis pojazdu' }, r.vds),
            h('span', { class: 'seg-vis', title: 'VIS – identyfikator pojazdu' }, r.vis)),
        h('dl', { class: 'kv' },
            info('Producent', r.manufacturer ? `${r.manufacturer.make} – ${r.manufacturer.description}` : `nieznany kod WMI „${r.wmi}”`),
            info('Kraj / region', `${r.country}, ${r.region}`),
            info('Rok modelowy', r.modelYear
                ? `${r.modelYear} (kod „${r.yearCode}”)` + (r.alternativeYear ? ` – teoretycznie także ${r.alternativeYear}` : '')
                : `nie zakodowano (znak „${r.yearCode}”)`),
            info('Kod zakładu produkcyjnego', r.plantCode),
            info('Numer seryjny', r.serialNumber),
            info('Cyfra kontrolna (poz. 9)', r.checkDigitValid
                ? h('span', { class: 'badge badge-ok' }, `zgodna (${r.checkDigit})`)
                : h('span', {}, h('span', { class: 'badge badge-warn' }, `niezgodna – oczekiwano ${r.expectedCheckDigit}`),
                    h('span', { class: 'hint' }, ' W pojazdach z rynku europejskiego cyfra kontrolna zwykle nie jest stosowana.')))));

    let vehicleCard;
    if (r.vehicles.length) {
        vehicleCard = card('Rozpoznany pojazd',
            r.vehicles.map(v => h('div', { class: 'vehicle-match' },
                h('div', {}, h('div', { class: 'title' }, `${v.make} ${v.model} ${v.generation}`),
                    h('div', {}, `${v.engine} • ${v.fuel} • produkcja ${v.yearFrom}–${v.yearTo || 'obecnie'}`)),
                h('span', { class: 'badge ' + (r.matchType === 'vin' ? 'badge-ok' : 'badge-info') },
                    r.matchType === 'vin' ? 'dopasowano po VIN' : 'wybrano ręcznie'))),
            r.matchType === 'manual'
                ? h('button', { type: 'button', class: 'btn btn-light btn-small', onclick: () => { s.vehicleId = ''; runVinSearch(); } }, 'Wróć do dopasowania automatycznego')
                : null);
    } else {
        const select = selectFrom('vehicleId', r.candidates, '', 'Wybierz pojazd…', vehicleLabel, { 'aria-label': 'Wybór pojazdu' });
        vehicleCard = card('Rozpoznany pojazd',
            h('div', { class: 'notice' }, 'Nie udało się jednoznacznie ustalić modelu na podstawie numeru VIN ' +
                '(brak wzorca w bazie lub rok modelowy poza okresem produkcji). Wybierz pojazd ręcznie:'),
            h('div', { class: 'form-inline' }, select,
                h('button', { type: 'button', class: 'btn btn-primary', onclick: () => { if (select.value) { s.vehicleId = select.value; runVinSearch(); } } }, 'Pokaż części')));
    }

    const nodes = [h('div', { class: 'grid-2 gap-bottom' }, decoded, vehicleCard)];

    if (r.vehicles.length) {
        const catSelect = selectFrom('categoryId', state.dict.categories, s.categoryId, 'Wszystkie kategorie', x => x.name, { 'aria-label': 'Kategoria części' });
        const inStock = h('input', { type: 'checkbox', checked: s.inStock === '1' });
        catSelect.addEventListener('change', () => { s.categoryId = catSelect.value; runVinSearch(); });
        inStock.addEventListener('change', () => { s.inStock = inStock.checked ? '1' : ''; runVinSearch(); });

        const rows = [];
        let lastCategory = null;
        for (const p of r.parts) {
            if (p.category !== lastCategory) {
                lastCategory = p.category;
                rows.push(h('tr', {}, h('th', { colspan: 7, scope: 'colgroup', class: 'group-title' }, p.category || 'Bez kategorii')));
            }
            const available = p.substitutes.filter(x => x.quantity > 0);
            let subsCell = '—';
            if (p.substitutes.length) {
                subsCell = p.quantity <= 0 && available.length
                    ? h('span', {}, 'Dostępne: ', available.map((x, i) => [i ? ', ' : '',
                        h('button', { type: 'button', class: 'link-btn sub-link', onclick: e => { e.stopPropagation(); openProduct(x.id); } },
                            `${x.catalogNumber} (${x.quantity} szt.)`)]))
                    : `${p.substitutes.length} zamiennik(i)`;
            }
            rows.push(row(() => openProduct(p.id), p.catalogNumber,
                h('td', {}, p.name),
                h('td', {}, p.manufacturer || '—'),
                h('td', { class: 'num' }, fmtMoney(p.price)),
                h('td', { class: 'num' }, stockBadge(p)),
                h('td', {}, p.location || '—'),
                h('td', {}, subsCell)));
        }
        nodes.push(card(`Części pasujące do pojazdu (${r.parts.length})`,
            h('div', { class: 'filters' }, catSelect, h('label', { class: 'check' }, inStock, 'tylko dostępne na stanie')),
            table(['Nr katalogowy', 'Nazwa', 'Producent', { label: 'Cena', cls: 'num' }, { label: 'Stan', cls: 'num' }, 'Lokalizacja', 'Zamienniki'],
                rows, 'Brak części spełniających kryteria dla tego pojazdu', 'Części pasujące do pojazdu')));
    }
    $('#vin-result').replaceChildren(...nodes);
}

// ============================================================ mapa magazynu (Canvas)

let scene = null;

async function fetchAllProducts() {
    const all = [];
    for (let page = 1; ; page++) {
        const data = await call('GET', `/api/products?pageSize=100&page=${page}&sort=catalog`);
        all.push(...data.items);
        if (page >= data.pages) break;
    }
    return all;
}

function warehouseInfo(p) {
    $('#warehouse-info').replaceChildren(
        h('h3', {}, p.name),
        h('p', {}, h('span', { class: 'mono' }, p.catalogNumber), ' • ', p.manufacturer || '—'),
        h('p', {}, 'Lokalizacja: ', h('b', {}, p.location)),
        h('p', {}, 'Stan: ', stockBadge(p), ` (min. ${p.minQuantity} szt.)`),
        h('button', { type: 'button', class: 'btn btn-primary btn-small', onclick: () => openProduct(p.id) }, 'Otwórz kartę produktu'));
}

async function renderWarehouse() {
    if (!scene) {
        scene = new WarehouseScene($('#warehouse-canvas'), {
            onSelect: p => warehouseInfo(p),
            onOpen: p => openProduct(p.id),
        });
        $$('input[name="wh-filter"]').forEach(r => r.addEventListener('change', () => scene.setFilter(r.value)));
    }
    const products = await fetchAllProducts();
    const { missing } = scene.setProducts(products);
    if (missing) toast(`${missing} produkt(ów) bez lokalizacji w formacie R-PP-MM nie pokazano na mapie`);
    scene.start();
}

function stopWarehouse() { if (scene) scene.stop(); }

// ============================================================ analizy i wykresy

// Wykresy tworzone raz, przy pierwszym wejściu na zakładkę; potem tylko dostają nowe dane
let wykresKategorii = null;
let wykresSprzedazy = null;
let wykresRynku = null;
let analityka = null;  // ostatnio pobrane dane z /api/analytics

const MIESIACE = ['sty', 'lut', 'mar', 'kwi', 'maj', 'cze', 'lip', 'sie', 'wrz', 'paź', 'lis', 'gru'];
const zaznaczone = name => $(`input[name="${name}"]:checked`).value;

async function renderAnalytics() {
    if (!wykresKategorii) {
        wykresKategorii = new WykresSlupkowy($('#chart-categories'), 'Struktura magazynu według kategorii',
            d => goToCategory(d.etykieta));
        wykresSprzedazy = new WykresLiniowy($('#chart-sales'), 'Sprzedaż i dostawy w kolejnych miesiącach');
        wykresRynku = new WykresPoziomy($('#chart-market'), 'Rejestracje nowych samochodów według marek');
    }
    analityka = await call('GET', withQuery('/api/analytics', { months: 12, categoryId: $('#sales-category').value }));
    if (!state.market) state.market = await (await fetch('data/rejestracje.json')).json();
    pokazKategorie();
    pokazSprzedaz();
    pokazRynek();
}

// 1. Struktura magazynu - miara wybierana przełącznikiem: wartość / sztuki / pozycje
function pokazKategorie() {
    const miara = zaznaczone('cat-metric');
    const dane = analityka.byCategory.map(k => ({
        etykieta: k.category,
        wartosc: miara === 'value' ? k.value : (miara === 'units' ? k.units : k.items),
        opis: `${fmtMoney(k.value)}, ${fmtInt(k.units)} szt., ${k.items} poz.`,
    }));
    wykresKategorii.ustaw(dane);
    $('#chart-categories-table').replaceChildren(tabelaDanych(['Kategoria', 'Pozycje', 'Sztuki', 'Wartość'],
        analityka.byCategory.map(k => [k.category, k.items, fmtInt(k.units), fmtMoney(k.value)])));
}

// 2. Sprzedaż w czasie - zakres (3/6/12 mies.), miara (sztuki/przychód) i kategoria
function pokazSprzedaz() {
    const ileMiesiecy = Number(zaznaczone('sales-range'));
    const sztuki = zaznaczone('sales-series') === 'units';
    const punkty = [];
    const dzis = new Date();
    for (let i = ileMiesiecy - 1; i >= 0; i--) {
        const d = new Date(dzis.getFullYear(), dzis.getMonth() - i, 1);
        const klucz = `${d.getFullYear()}-${String(d.getMonth() + 1).padStart(2, '0')}`;  // np. "2026-03"
        const m = analityka.monthly.find(x => x.month === klucz) || { soldUnits: 0, revenue: 0, deliveredUnits: 0 };
        punkty.push({
            etykieta: `${MIESIACE[d.getMonth()]} ${String(d.getFullYear()).slice(2)}`,
            a: sztuki ? m.soldUnits : m.revenue,
            b: sztuki ? m.deliveredUnits : null,
        });
    }
    wykresSprzedazy.ustaw(punkty, sztuki ? (v => `${fmtInt(v)} szt.`) : fmtMoney);
    setVisible($('#legend-b'), sztuki);
    $('#chart-sales-table').replaceChildren(tabelaDanych(['Miesiąc', 'Sprzedane szt.', 'Przychód', 'Dostarczone szt.'],
        analityka.monthly.map(m => [m.month, fmtInt(m.soldUnits), fmtMoney(m.revenue), fmtInt(m.deliveredUnits)])));
}

// 3. Rynek - dane PZPM/CEP; kolor słupka zależy od tego, czy marka jest w bazie pojazdów sklepu
function pokazRynek() {
    const rynek = state.market;
    const zmiana = zaznaczone('market-mode') === 'change';
    const markiWBazie = state.dict.vehicles.map(v => v.make);
    const procent = v => `${(v * 100 / rynek.total).toLocaleString('pl-PL', { maximumFractionDigits: 1 })}%`;
    const dane = rynek.brands.map(b => ({
        etykieta: b.brand,
        wartosc: zmiana ? b.changePct : b.units,
        kolor: markiWBazie.includes(b.brand) ? '#c2410c' : '#1c5bb8',
        opis: `${b.brand}: ${fmtInt(b.units)} rejestracji (${procent(b.units)} rynku), zmiana r/r ${b.changePct > 0 ? '+' : ''}${b.changePct}%`,
    }));
    if (!zmiana) {  // pozostałe marki = suma rynku minus 5 marek z komunikatu
        const reszta = rynek.total - rynek.brands.reduce((s, b) => s + b.units, 0);
        dane.push({ etykieta: 'Pozostałe marki', wartosc: reszta, kolor: '#8a94a3', opis: `Pozostałe marki: ${fmtInt(reszta)} rejestracji` });
    }
    wykresRynku.ustaw(dane, zmiana ? (v => `${v > 0 ? '+' : ''}${v.toLocaleString('pl-PL', { maximumFractionDigits: 1 })}%`) : (v => fmtInt(Math.round(v))));

    const brakujace = rynek.brands.filter(b => !markiWBazie.includes(b.brand));
    const udzial = rynek.brands.filter(b => markiWBazie.includes(b.brand)).reduce((s, b) => s + b.units, 0);
    $('#market-insight').textContent = `Marki obecne w bazie pojazdów sklepu to ${procent(udzial)} nowych rejestracji w 2025 r.` +
        (brakujace.length ? ` Brak w ofercie: ${brakujace.map(b => b.brand).join(', ')} – warto rozszerzyć asortyment.` : '');
    $('#market-source').replaceChildren('Źródło: ', h('a', { href: rynek.url, target: '_blank', rel: 'noopener' }, rynek.source),
        `. Pobrano: ${rynek.retrieved}. Łącznie ${fmtInt(rynek.total)} rejestracji (rok wcześniej ${fmtInt(rynek.totalPreviousYear)}).`);
    $('#chart-market-table').replaceChildren(tabelaDanych(['Marka', 'Rejestracje 2025', 'Zmiana r/r', 'Udział w rynku'],
        rynek.brands.map(b => [b.brand, fmtInt(b.units), `${b.changePct > 0 ? '+' : ''}${b.changePct}%`, procent(b.units)])));
}

// Zmiana przełączników: miara i zakres nie wymagają pobierania danych, kategoria - tak
$$('input[name="cat-metric"]').forEach(r => r.addEventListener('change', pokazKategorie));
$$('input[name="market-mode"]').forEach(r => r.addEventListener('change', pokazRynek));
$$('input[name="sales-range"], input[name="sales-series"]').forEach(r => r.addEventListener('change', pokazSprzedaz));
$('#sales-category').addEventListener('change', () => renderAnalytics().catch(toastError));

// ============================================================ galeria

const gallery = new Gallery($('#gallery-grid'), $('#lightbox'), {
    onShowProducts: category => goToCategory(category),
    countFor: name => { const c = state.dict.categories.find(x => x.name === name); return c ? c.products : null; },
});

// ============================================================ film

let player = null;

// ============================================================ słowniki (administrator)

async function renderDictionaries() {
    await loadDictionaries();
    const wmi = await call('GET', '/api/wmi');
    const { categories, manufacturers, vehicles, patterns } = state.dict;

    const reload = async msg => { toast(msg, 'success'); await renderDictionaries(); };
    const remove = (url, text) => async () => {
        if (!await confirmDialog(text)) return;
        try { await call('DELETE', url); await reload('Usunięto'); } catch (e) { toastError(e); }
    };
    const inlineForm = (fields, url, msg, label) => {
        const form = h('form', { class: 'form-inline', 'aria-label': label }, fields, h('button', { class: 'btn btn-primary' }, 'Dodaj'));
        form.addEventListener('submit', async e => {
            e.preventDefault();
            try { await call('POST', url, formValues(form)); await reload(msg); } catch (ex) { toastError(ex); }
        });
        return form;
    };
    const delBtn = (handler, what) => h('button', { type: 'button', class: 'icon-btn', 'aria-label': `Usuń: ${what}`, onclick: handler }, '×');
    const input = (name, placeholder, extra = {}) => h('input', { name, placeholder, 'aria-label': placeholder, ...extra });

    const catCard = card('Kategorie części',
        inlineForm(input('name', 'Nazwa kategorii', { required: true }), '/api/categories', 'Dodano kategorię', 'Nowa kategoria'),
        table(['Nazwa', { label: 'Produkty', cls: 'num' }, { label: 'Akcje', cls: 'num' }], categories.map(c => h('tr', {},
            h('td', {}, c.name), h('td', { class: 'num' }, c.products),
            h('td', { class: 'num' }, delBtn(remove(`/api/categories/${c.id}`, `Usunąć kategorię „${c.name}”? Produkty pozostaną bez kategorii.`), c.name))))));

    const manCard = card('Producenci części',
        inlineForm([input('name', 'Nazwa producenta', { required: true }), input('country', 'Kraj')], '/api/manufacturers', 'Dodano producenta', 'Nowy producent'),
        table(['Nazwa', 'Kraj', { label: 'Produkty', cls: 'num' }, { label: 'Akcje', cls: 'num' }], manufacturers.map(m => h('tr', {},
            h('td', {}, m.name), h('td', {}, m.country), h('td', { class: 'num' }, m.products),
            h('td', { class: 'num' }, delBtn(remove(`/api/manufacturers/${m.id}`, `Usunąć producenta „${m.name}”?`), m.name))))));

    const vehicleForm = inlineForm([
        input('make', 'Marka *', { required: true }), input('model', 'Model *', { required: true }), input('generation', 'Generacja'),
        input('engine', 'Silnik, np. 1.6 TDI 85 kW'),
        h('select', { name: 'fuel', 'aria-label': 'Paliwo' }, ['Benzyna', 'Diesel', 'Hybryda', 'Elektryczny', 'LPG'].map(f => h('option', {}, f))),
        input('yearFrom', 'Rok od *', { type: 'number', min: 1950, max: 2100, required: true }),
        input('yearTo', 'Rok do', { type: 'number', min: 1950, max: 2100 }),
        input('wmi', 'WMI (np. WVW)', { maxlength: 3 }), input('vdsPattern', 'Wzorzec VDS (np. ***AU*)', { maxlength: 6 }),
    ], '/api/vehicles', 'Dodano pojazd', 'Nowy pojazd');

    const vehicleRows = vehicles.map(v => h('tr', {},
        h('td', {}, h('b', {}, `${v.make} ${v.model}`), ` ${v.generation}`),
        h('td', {}, v.engine), h('td', {}, v.fuel),
        h('td', {}, `${v.yearFrom}–${v.yearTo || 'obecnie'}`),
        h('td', {}, patterns.filter(p => p.vehicleId === v.id).map(p => h('span', { class: 'tag mono' }, `${p.wmi} ${p.vdsPattern}`,
            delBtn(remove(`/api/vin-patterns/${p.id}`, `Usunąć wzorzec ${p.wmi} ${p.vdsPattern}?`), `wzorzec ${p.wmi} ${p.vdsPattern}`))),
        h('button', { type: 'button', class: 'btn btn-light btn-small', onclick: () => openPatternForm(v) }, '+ wzorzec')),
        h('td', { class: 'num' }, v.parts),
        h('td', { class: 'num' }, delBtn(remove(`/api/vehicles/${v.id}`, `Usunąć pojazd ${vehicleLabel(v)}? Usunięte zostaną też jego powiązania z częściami.`), vehicleLabel(v)))));

    const vehCard = card('Pojazdy i wzorce numerów VIN',
        h('p', { class: 'hint' }, 'Wzorzec VDS opisuje pozycje 4–9 numeru VIN; znak * oznacza dowolny znak. ' +
            'Przykład: dla VIN WVWZZZAUZFW123456 kod WMI to „WVW”, a wzorzec „***AU*” rozpoznaje Golfa VII.'),
        vehicleForm,
        table(['Pojazd', 'Silnik', 'Paliwo', 'Lata', 'Wzorce VIN (WMI + VDS)', { label: 'Części', cls: 'num' }, { label: 'Akcje', cls: 'num' }], vehicleRows));

    const wmiCard = card('Kody producentów pojazdów (WMI)',
        inlineForm([input('wmi', 'WMI *', { maxlength: 3, required: true }), input('make', 'Marka *', { required: true }), input('description', 'Opis')],
            '/api/wmi', 'Zapisano kod WMI', 'Nowy kod WMI'),
        table(['WMI', 'Marka', 'Opis', { label: 'Akcje', cls: 'num' }], wmi.map(w => h('tr', {},
            h('td', { class: 'mono' }, w.wmi), h('td', {}, w.make), h('td', {}, w.description),
            h('td', { class: 'num' }, delBtn(remove(`/api/wmi/${encodeURIComponent(w.wmi)}`, `Usunąć kod WMI ${w.wmi}?`), `kod ${w.wmi}`))))));

    $('#view-dictionaries').replaceChildren(h('div', { class: 'grid-2 gap-bottom' }, catCard, manCard), vehCard, wmiCard);
}

function openPatternForm(v) {
    const form = h('form', { class: 'form-grid' },
        h('label', {}, 'Kod WMI (poz. 1–3)', h('input', { name: 'wmi', maxlength: 3, required: true, placeholder: 'np. WVW' })),
        h('label', {}, 'Wzorzec VDS (poz. 4–9)', h('input', { name: 'vdsPattern', maxlength: 6, required: true, placeholder: 'np. ***AU*' })),
        h('div', { class: 'actions full' }, h('button', { class: 'btn btn-primary' }, 'Dodaj wzorzec')));
    form.addEventListener('submit', async e => {
        e.preventDefault();
        try {
            await call('POST', `/api/vehicles/${v.id}/patterns`, formValues(form));
            closeModal();
            toast('Dodano wzorzec', 'success');
            renderDictionaries().catch(toastError);
        } catch (ex) { toastError(ex); }
    });
    openModal(`Wzorzec VIN: ${vehicleLabel(v)}`, form);
}

// ============================================================ użytkownicy (administrator)

async function renderUsers() {
    const users = await call('GET', '/api/users');

    const addForm = h('form', { class: 'form-inline', 'aria-label': 'Nowe konto użytkownika' },
        h('input', { name: 'login', placeholder: 'Login *', 'aria-label': 'Login', required: true, maxlength: 32 }),
        h('input', { name: 'fullName', placeholder: 'Imię i nazwisko *', 'aria-label': 'Imię i nazwisko', required: true }),
        h('select', { name: 'role', 'aria-label': 'Rola' }, h('option', { value: 'pracownik' }, 'pracownik'), h('option', { value: 'admin' }, 'administrator')),
        h('input', { name: 'password', type: 'password', placeholder: 'Hasło *', 'aria-label': 'Hasło', required: true, minlength: 8, autocomplete: 'new-password' }),
        h('button', { class: 'btn btn-primary' }, 'Dodaj użytkownika'));
    addForm.addEventListener('submit', async e => {
        e.preventDefault();
        try { await call('POST', '/api/users', formValues(addForm)); toast('Dodano użytkownika', 'success'); await renderUsers(); } catch (ex) { toastError(ex); }
    });

    const rows = users.map(u => h('tr', {},
        h('td', { class: 'mono' }, u.login),
        h('td', {}, u.fullName),
        h('td', {}, h('span', { class: 'badge ' + (u.role === 'admin' ? 'badge-admin' : 'badge-info') }, u.role === 'admin' ? 'administrator' : 'pracownik')),
        h('td', {}, u.locked ? h('span', { class: 'badge badge-bad' }, 'zablokowane')
            : u.active ? h('span', { class: 'badge badge-ok' }, 'aktywne') : h('span', { class: 'badge' }, 'nieaktywne')),
        h('td', {}, fmtDate(u.createdAt)),
        h('td', {},
            h('button', { type: 'button', class: 'btn btn-light btn-small', onclick: () => openUserForm(u) }, 'Edytuj'), ' ',
            u.id !== state.user.id ? h('button', {
                type: 'button', class: 'icon-btn', 'aria-label': `Usuń konto ${u.login}`, onclick: async () => {
                    if (!await confirmDialog(`Usunąć konto użytkownika „${u.login}”?`)) return;
                    try { await call('DELETE', `/api/users/${u.id}`); toast('Usunięto użytkownika', 'success'); await renderUsers(); } catch (ex) { toastError(ex); }
                },
            }, '×') : null)));

    $('#view-users').replaceChildren(
        card('Nowe konto', addForm, h('p', { class: 'hint' },
            'Administrator ma pełny dostęp. Pracownik może przeglądać asortyment, wyszukiwać części po VIN i rejestrować ruchy magazynowe.')),
        card('Konta użytkowników', table(['Login', 'Imię i nazwisko', 'Rola', 'Status', 'Utworzono', 'Akcje'], rows)));
}

function openUserForm(u) {
    const self = u.id === state.user.id;
    const form = h('form', { class: 'form-grid' },
        h('label', {}, 'Imię i nazwisko', h('input', { name: 'fullName', required: true, value: u.fullName })),
        h('label', {}, 'Rola', h('select', { name: 'role', disabled: self },
            h('option', { value: 'pracownik', selected: u.role === 'pracownik' }, 'pracownik'),
            h('option', { value: 'admin', selected: u.role === 'admin' }, 'administrator'))),
        h('label', {}, 'Nowe hasło (opcjonalnie)', h('input', { name: 'password', type: 'password', minlength: 8, autocomplete: 'new-password' })),
        h('label', { class: 'check' }, h('input', { type: 'checkbox', name: 'active', value: '1', checked: !!u.active, disabled: self }), 'Konto aktywne'),
        u.locked ? h('p', { class: 'hint full' }, 'Zapisanie zmian odblokuje konto zablokowane po nieudanych logowaniach.') : null,
        h('div', { class: 'actions full' }, h('button', { class: 'btn btn-primary' }, 'Zapisz')));
    form.addEventListener('submit', async e => {
        e.preventDefault();
        const data = formValues(form);
        if (self) { data.role = 'admin'; data.active = '1'; }
        try {
            await call('PUT', `/api/users/${u.id}`, data);
            closeModal();
            toast('Zapisano zmiany', 'success');
            await renderUsers();
        } catch (ex) { toastError(ex); }
    });
    openModal(`Edycja konta: ${u.login}`, form);
}

// ============================================================ moje konto

$('#password-form').addEventListener('submit', async e => {
    e.preventDefault();
    const data = formValues(e.target);
    if (data.newPassword !== data.repeatPassword) { toast('Nowe hasła nie są identyczne', 'error'); return; }
    try {
        await call('POST', '/api/me/password', { currentPassword: data.currentPassword, newPassword: data.newPassword });
        e.target.reset();
        toast('Hasło zostało zmienione', 'success');
    } catch (ex) { toastError(ex); }
});

// ============================================================ start aplikacji

(async function init() {
    initDialogs();
    try { setMotionPaused(localStorage.getItem('motomagazyn-anim-paused') === '1'); } catch (e) { setMotionPaused(false); }
    player = new VideoPlayer($('#player'), {
        chapterList: $('.vp-chapters'),
        onChapter: id => setVinFocus(['wmi', 'vds', 'vis'].includes(id) ? id : null),
    });
    try {
        const session = await initBackend();
        setVisible($('#demo-note'), mode === 'demo');
        state.user = session.user;
    } catch (e) {
        toastError(e);
    }
    if (state.user) await showApp(); else showLogin();
})();
