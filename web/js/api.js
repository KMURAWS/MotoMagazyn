// api.js - komunikacja z serwerem. Aplikacja działa w dwóch trybach:
//  * "server" - uruchomiona przez program C++ MotoMagazyn (pełny system z bazą SQLite),
//  * "demo"   - opublikowana jako strona statyczna (GitHub Pages / Netlify); wtedy żądania
//               obsługuje moduł demo.js w przeglądarce, a dane zapisywane są w localStorage.
//
// Rozpoznanie trybu: adres api/session na serwerze C++ jest obsługiwany przez API,
// a w wersji statycznej odpowiada mu plik web/api/session z treścią {"mode":"demo"}.
// Dzięki temu żadne żądanie nie kończy się błędem 404 (brak błędów w konsoli).

let demo = null;
export let mode = 'server';

export async function initBackend() {
    let session = { mode: 'demo', user: null };
    try {
        const res = await fetch('api/session', { credentials: 'same-origin', cache: 'no-store' });
        if (res.ok) session = JSON.parse(await res.text());
    } catch (e) {
        session = { mode: 'demo', user: null };
    }
    mode = session.mode === 'server' ? 'server' : 'demo';
    if (mode === 'demo') {
        const { DemoBackend } = await import('./demo.js');
        demo = new DemoBackend();
        await demo.load();
        return demo.request('GET', '/api/session');
    }
    return session;
}

/** Wywołanie API. Dane wysyłane jako application/x-www-form-urlencoded. */
export async function api(method, url, data) {
    if (demo) return demo.request(method, url, data ? new URLSearchParams(data) : null);

    const options = { method, credentials: 'same-origin', headers: { 'X-Requested-With': 'MotoMagazyn' } };
    if (data) options.body = new URLSearchParams(data);
    let response;
    try {
        response = await fetch(url.replace(/^\//, ''), options);  // adres względny - działa też w podkatalogu
    } catch (e) {
        throw new Error('Brak połączenia z serwerem. Sprawdź, czy program MotoMagazyn jest uruchomiony.');
    }
    let body = null;
    try { body = await response.json(); } catch (e) { body = null; }
    if (response.status === 401 && url !== '/api/login') document.dispatchEvent(new CustomEvent('session-expired'));
    if (!response.ok) throw new Error(body && body.error ? body.error : `Błąd serwera (${response.status})`);
    return body;
}

export function withQuery(url, params) {
    const q = new URLSearchParams();
    for (const [k, v] of Object.entries(params)) if (v !== '' && v !== null && v !== undefined) q.append(k, v);
    const s = q.toString();
    return s ? `${url}?${s}` : url;
}

export const resetDemoData = () => demo && demo.reset();
