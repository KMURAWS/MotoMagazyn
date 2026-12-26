// demo.js - tryb demonstracyjny (wersja statyczna na GitHub Pages).
//
// Na hostingu statycznym nie ma serwera C++, więc ten moduł "udaje" jego API w przeglądarce:
//   * dane startowe wczytuje z pliku data/sklep.json (eksport bazy: MotoMagazyn --export-json),
//   * zmiany (przyjęcia, wydania) zapisuje w localStorage przeglądarki,
//   * odpowiada w tym samym formacie co serwer, więc reszta aplikacji nie widzi różnicy.
// Obsługiwane są funkcje przeglądania i sprzedaży. Edycja słowników, produktów i kont działa
// tylko w pełnej wersji z serwerem. Wersja demonstracyjna nie ma też zabezpieczeń - hasła kont
// demonstracyjnych są jawne, bo i tak są podane na ekranie logowania.

import { decodeVin, matchesPattern, normalizeVin, validateVin } from './vin.js';

const STORAGE_KEY = 'motomagazyn-demo-v2';
const SESSION_KEY = 'motomagazyn-demo-user';
const PASSWORDS = { admin: 'admin123', pracownik: 'pracownik123' };
const ONLY_SERVER = 'W wersji demonstracyjnej ta funkcja jest wyłączona – działa w pełnej wersji z serwerem C++.';

// Data w formacie bazy SQLite: "2026-11-20 16:28:48"
const pad = n => String(n).padStart(2, '0');
const toSql = d => `${d.getFullYear()}-${pad(d.getMonth() + 1)}-${pad(d.getDate())} ${pad(d.getHours())}:${pad(d.getMinutes())}:${pad(d.getSeconds())}`;
const fromSql = s => new Date(s.replace(' ', 'T'));

export class DemoBackend {
    /** Wczytuje dane z localStorage, a gdy ich nie ma - z pliku data/sklep.json. */
    async load() {
        const saved = localStorage.getItem(STORAGE_KEY);
        if (saved) {
            this.db = JSON.parse(saved);
            return;
        }
        const data = await (await fetch('data/sklep.json')).json();
        // Historia sprzedaży została wyeksportowana w dniu exportedAt - przesuwamy wszystkie daty
        // tak, aby kończyła się "dziś" (inaczej wykres ostatnich 12 miesięcy byłby pusty).
        const shift = Date.now() - fromSql(data.exportedAt).getTime();
        for (const m of data.movements) m.createdAt = toSql(new Date(fromSql(m.createdAt).getTime() + shift));
        this.db = data;
        this.save();
    }

    save() {
        localStorage.setItem(STORAGE_KEY, JSON.stringify(this.db));
    }

    reset() {
        localStorage.removeItem(STORAGE_KEY);
        location.reload();
    }

    currentUser() {
        const u = this.db.users.find(x => x.id === Number(sessionStorage.getItem(SESSION_KEY)));
        return u ? { id: u.id, login: u.login, fullName: u.fullName, role: u.role } : null;
    }

    /**
     * Obsługa żądania. Zamiast wysyłać je do serwera, szukamy w tabeli tras funkcji,
     * która pasuje do metody i adresu, np. GET /api/products/5 -> productDetails z id = 5.
     */
    async request(method, url, form) {
        const address = new URL(url, location.href);
        const path = address.pathname.slice(address.pathname.indexOf('/api/'));
        // parametry z adresu (?q=filtr) i z formularza w jednym obiekcie
        const params = Object.fromEntries(address.searchParams);
        if (form) Object.assign(params, Object.fromEntries(form));

        for (const [m, pattern, needLogin, handler] of this.routes()) {
            const match = path.match(new RegExp('^' + pattern + '$'));
            if (m !== method || !match) continue;
            const user = this.currentUser();
            if (needLogin && !user) throw new Error('Sesja wygasła lub nie jesteś zalogowany');
            const result = handler(params, match[1], user);
            if (method !== 'GET') this.save();
            return JSON.parse(JSON.stringify(result));  // kopia danych, jak odpowiedź z sieci
        }
        throw new Error(ONLY_SERVER);
    }

    /** Tabela tras: metoda, wzorzec adresu (wyrażenie regularne), czy wymaga logowania, funkcja. */
    routes() {
        return [
            ['GET', '/api/session', false, () => ({ mode: 'demo', user: this.currentUser() })],
            ['POST', '/api/login', false, p => this.login(p)],
            ['POST', '/api/logout', false, () => { sessionStorage.removeItem(SESSION_KEY); return { ok: true }; }],
            ['GET', '/api/me', true, (p, id, user) => user],
            ['GET', '/api/products', true, p => this.listProducts(p)],
            ['GET', '/api/products/(\\d+)', true, (p, id) => this.productDetails(Number(id))],
            ['POST', '/api/products/(\\d+)/stock', true, (p, id, user) => this.changeStock(p, Number(id), user)],
            ['GET', '/api/movements', true, p => this.movementRows(this.sortedMovements().slice(0, Number(p.limit) || 100))],
            ['GET', '/api/stats', true, () => this.stats()],
            ['GET', '/api/analytics', true, p => this.analytics(p)],
            ['GET', '/api/vin/([^/]+)', true, (p, vin) => this.vinSearch(p, decodeURIComponent(vin))],
            ['GET', '/api/categories', true, () => this.withCount(this.db.categories, 'categoryId')],
            ['GET', '/api/manufacturers', true, () => this.withCount(this.db.manufacturers, 'manufacturerId')],
            ['GET', '/api/vehicles', true, () => this.listVehicles()],
            ['GET', '/api/wmi', true, () => this.db.wmiCodes],
            ['GET', '/api/users', true, () => this.db.users],
        ];
    }

    // ------------------------------------------------------------ logowanie

    login(p) {
        const u = this.db.users.find(x => x.login === p.login);
        if (!u || PASSWORDS[u.login] !== p.password) throw new Error('Nieprawidłowy login lub hasło');
        sessionStorage.setItem(SESSION_KEY, String(u.id));
        return this.currentUser();
    }

    // ------------------------------------------------------------ produkty

    find(list, id) {
        return list.find(x => x.id === Number(id));
    }

    /** Produkt w formacie listy (z nazwą kategorii i producenta oraz liczbą zamienników). */
    listItem(p) {
        const subs = this.substitutesOf(p.id);
        return {
            ...p,
            category: (this.find(this.db.categories, p.categoryId) || {}).name || null,
            manufacturer: (this.find(this.db.manufacturers, p.manufacturerId) || {}).name || null,
            lowStock: p.quantity <= p.minQuantity ? 1 : 0,
            substitutesCount: subs.length,
            substitutesQuantity: subs.reduce((sum, s) => sum + s.quantity, 0),
        };
    }

    substitutesOf(id) {
        return this.db.substitutes
            .filter(s => s.productId === id)
            .map(s => this.find(this.db.products, s.substituteId))
            .filter(Boolean)
            .map(s => ({ id: s.id, catalogNumber: s.catalogNumber, name: s.name, price: s.price, quantity: s.quantity,
                manufacturer: (this.find(this.db.manufacturers, s.manufacturerId) || {}).name || null }));
    }

    listProducts(p) {
        let list = this.db.products.map(x => this.listItem(x));
        const q = (p.q || '').toLowerCase().trim();
        if (q) list = list.filter(x => `${x.name} ${x.catalogNumber} ${x.manufacturer} ${x.description}`.toLowerCase().includes(q));
        if (p.categoryId) list = list.filter(x => x.categoryId === Number(p.categoryId));
        if (p.manufacturerId) list = list.filter(x => x.manufacturerId === Number(p.manufacturerId));
        if (p.vehicleId) list = list.filter(x => this.db.productVehicles.some(v => v.productId === x.id && v.vehicleId === Number(p.vehicleId)));
        if (p.priceMin) list = list.filter(x => x.price >= Number(p.priceMin.replace(',', '.')));
        if (p.priceMax) list = list.filter(x => x.price <= Number(p.priceMax.replace(',', '.')));
        if (p.inStock) list = list.filter(x => x.quantity > 0);
        if (p.lowStock) list = list.filter(x => x.lowStock);

        const sorts = {
            name: (a, b) => a.name.localeCompare(b.name, 'pl'),
            name_desc: (a, b) => b.name.localeCompare(a.name, 'pl'),
            price: (a, b) => a.price - b.price,
            price_desc: (a, b) => b.price - a.price,
            quantity: (a, b) => a.quantity - b.quantity,
            quantity_desc: (a, b) => b.quantity - a.quantity,
            catalog: (a, b) => a.catalogNumber.localeCompare(b.catalogNumber),
            newest: (a, b) => b.id - a.id,
        };
        list.sort(sorts[p.sort] || sorts.name);

        const pageSize = Number(p.pageSize) || 20;
        const page = Number(p.page) || 1;
        return { items: list.slice((page - 1) * pageSize, page * pageSize), total: list.length, page, pageSize,
            pages: Math.ceil(list.length / pageSize) };
    }

    productDetails(id) {
        const p = this.find(this.db.products, id);
        if (!p) throw new Error('Nie znaleziono produktu');
        return {
            ...this.listItem(p),
            vehicles: this.db.productVehicles.filter(x => x.productId === id).map(x => this.find(this.db.vehicles, x.vehicleId)),
            substitutes: this.substitutesOf(id),
            movements: this.movementRows(this.sortedMovements().filter(m => m.productId === id).slice(0, 30)),
        };
    }

    changeStock(p, id, user) {
        const prod = this.find(this.db.products, id);
        const change = parseInt(p.change, 10);
        if (!change) throw new Error('Zmiana ilości nie może wynosić 0');
        if (prod.quantity + change < 0) throw new Error(`Niewystarczający stan magazynowy (dostępne: ${prod.quantity} szt.)`);
        prod.quantity += change;
        this.db.movements.push({ id: this.db.movements.length + 1, productId: id, userId: user.id, change,
            quantityAfter: prod.quantity, reason: p.reason, createdAt: toSql(new Date()) });
        return this.productDetails(id);
    }

    // ------------------------------------------------------------ ruchy, statystyki, wykresy

    sortedMovements() {
        return [...this.db.movements].sort((a, b) => b.createdAt.localeCompare(a.createdAt));
    }

    movementRows(list) {
        return list.map(m => {
            const prod = this.find(this.db.products, m.productId) || {};
            const user = this.find(this.db.users, m.userId);
            return { ...m, catalogNumber: prod.catalogNumber, name: prod.name, user: user ? user.fullName : '(usunięty)' };
        });
    }

    stats() {
        const ps = this.db.products;
        const low = ps.filter(x => x.quantity <= x.minQuantity);
        return {
            products: ps.length,
            units: ps.reduce((s, x) => s + x.quantity, 0),
            stockValue: ps.reduce((s, x) => s + x.price * x.quantity, 0),
            lowStock: low.length,
            outOfStock: ps.filter(x => x.quantity === 0).length,
            vehicles: this.db.vehicles.length,
            lowStockItems: low.sort((a, b) => a.quantity - b.quantity).slice(0, 10).map(x => this.listItem(x)),
            recentMovements: this.movementRows(this.sortedMovements().slice(0, 8)),
        };
    }

    analytics(p) {
        // 1. podsumowanie według kategorii
        const byCategory = this.db.categories.map(c => {
            const items = this.db.products.filter(x => x.categoryId === c.id);
            return { category: c.name, categoryId: c.id, items: items.length,
                units: items.reduce((s, x) => s + x.quantity, 0), value: items.reduce((s, x) => s + x.price * x.quantity, 0) };
        }).filter(c => c.items > 0).sort((a, b) => b.value - a.value);

        // 2. sprzedaż i dostawy w kolejnych miesiącach (klucz miesiąca: "2026-03")
        const months = {};
        for (const m of this.db.movements) {
            const prod = this.find(this.db.products, m.productId);
            if (!prod || (p.categoryId && prod.categoryId !== Number(p.categoryId))) continue;
            const key = m.createdAt.slice(0, 7);
            months[key] = months[key] || { month: key, soldUnits: 0, revenue: 0, deliveredUnits: 0 };
            if (m.reason === 'Sprzedaż') {
                months[key].soldUnits -= m.change;
                months[key].revenue -= m.change * prod.price;
            } else if (m.change > 0 && m.reason !== 'Stan początkowy') {
                months[key].deliveredUnits += m.change;
            }
        }
        return { byCategory, monthly: Object.values(months).sort((a, b) => a.month.localeCompare(b.month)) };
    }

    // ------------------------------------------------------------ VIN i słowniki

    vinSearch(p, input) {
        const vin = normalizeVin(input);
        const error = validateVin(vin);
        if (error) throw new Error(error);
        const info = decodeVin(vin);
        const manufacturer = this.db.wmiCodes.find(w => w.wmi === info.wmi) || null;

        // Pojazd: wybrany ręcznie albo dopasowany po wzorcu VDS i latach produkcji
        let vehicles;
        if (p.vehicleId) {
            vehicles = [this.find(this.db.vehicles, p.vehicleId)];
        } else {
            const yearOk = v => info.modelYear === 0 ||
                (info.modelYear >= v.yearFrom && (!v.yearTo || info.modelYear <= v.yearTo));
            vehicles = this.db.vinPatterns
                .filter(x => x.wmi === info.wmi && matchesPattern(info.vds, x.vdsPattern))
                .map(x => this.find(this.db.vehicles, x.vehicleId))
                .filter(yearOk);
        }
        const matchType = p.vehicleId ? 'manual' : (vehicles.length ? 'vin' : 'none');
        if (!vehicles.length) {
            const sameMake = this.db.vehicles.filter(v => manufacturer && v.make === manufacturer.make);
            return { ...info, manufacturer, matchType, vehicles, candidates: sameMake.length ? sameMake : this.db.vehicles, parts: [] };
        }

        const ids = vehicles.map(v => v.id);
        const parts = this.db.products
            .filter(x => this.db.productVehicles.some(pv => pv.productId === x.id && ids.includes(pv.vehicleId)))
            .filter(x => !p.categoryId || x.categoryId === Number(p.categoryId))
            .filter(x => !p.inStock || x.quantity > 0)
            .map(x => ({ ...this.listItem(x), substitutes: this.substitutesOf(x.id) }))
            .sort((a, b) => (a.category || '').localeCompare(b.category || '', 'pl') || a.name.localeCompare(b.name, 'pl'));
        return { ...info, manufacturer, matchType, vehicles, parts };
    }

    withCount(list, field) {
        return list.map(x => ({ ...x, products: this.db.products.filter(p => p[field] === x.id).length }));
    }

    listVehicles() {
        const vehicles = this.db.vehicles.map(v => ({ ...v, parts: this.db.productVehicles.filter(x => x.vehicleId === v.id).length }));
        return { vehicles, patterns: this.db.vinPatterns };
    }
}
