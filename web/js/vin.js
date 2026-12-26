// vin.js - analiza numeru VIN po stronie przeglądarki (odpowiednik src/VinDecoder.cpp).
// Używana w trybie demonstracyjnym oraz do podglądu na żywo podczas wpisywania numeru.

const ORDER = 'ABCDEFGHJKLMNPRSTUVWXYZ1234567890';
const YEAR_CODES = 'ABCDEFGHJKLMNPRSTVWXY123456789';
const WEIGHTS = [8, 7, 6, 5, 4, 3, 2, 10, 0, 9, 8, 7, 6, 5, 4, 3, 2];
const TRANSLIT = { A: 1, B: 2, C: 3, D: 4, E: 5, F: 6, G: 7, H: 8, J: 1, K: 2, L: 3, M: 4, N: 5, P: 7, R: 9,
    S: 2, T: 3, U: 4, V: 5, W: 6, X: 7, Y: 8, Z: 9 };

const COUNTRIES = [
    ['S', 'A', 'M', 'Wielka Brytania'], ['S', 'N', 'T', 'Niemcy'], ['S', 'U', 'Z', 'Polska'],
    ['T', 'A', 'H', 'Szwajcaria'], ['T', 'J', 'P', 'Czechy'], ['T', 'R', 'V', 'Węgry'],
    ['T', 'W', '1', 'Portugalia'], ['U', 'H', 'M', 'Dania'], ['U', 'N', 'T', 'Irlandia'],
    ['U', 'U', 'Z', 'Rumunia'], ['U', '5', '7', 'Słowacja'], ['V', 'A', 'E', 'Austria'],
    ['V', 'F', 'R', 'Francja'], ['V', 'S', 'W', 'Hiszpania'], ['V', 'X', '2', 'Serbia'],
    ['V', '3', '5', 'Chorwacja'], ['W', 'A', '0', 'Niemcy'], ['X', 'L', 'R', 'Holandia'],
    ['X', 'S', 'W', 'Rosja'], ['Y', 'A', 'E', 'Belgia'], ['Y', 'F', 'K', 'Finlandia'],
    ['Y', 'S', 'W', 'Szwecja'], ['Z', 'A', 'R', 'Włochy'], ['J', 'A', '0', 'Japonia'],
    ['K', 'L', 'R', 'Korea Południowa'], ['L', 'A', '0', 'Chiny'], ['M', 'A', 'E', 'Indie'],
    ['M', 'F', 'K', 'Indonezja'], ['M', 'L', 'R', 'Tajlandia'], ['N', 'L', 'R', 'Turcja'],
    ['1', 'A', '0', 'USA'], ['4', 'A', '0', 'USA'], ['5', 'A', '0', 'USA'], ['2', 'A', '0', 'Kanada'],
    ['3', 'A', 'W', 'Meksyk'], ['9', 'A', 'E', 'Brazylia'],
];

export const normalizeVin = s => String(s || '').replace(/[\s-]/g, '').toUpperCase();

export function transliterate(c) {
    if (c >= '0' && c <= '9') return c.charCodeAt(0) - 48;
    return TRANSLIT[c] ?? -1;
}

/** Zwraca opis błędu albo pusty tekst. */
export function validateVin(vin) {
    if (!vin) return 'Podaj numer VIN';
    if (vin.length !== 17) return `Numer VIN musi mieć dokładnie 17 znaków (wprowadzono ${vin.length})`;
    for (let i = 0; i < vin.length; i++) {
        const c = vin[i];
        if (c === 'I' || c === 'O' || c === 'Q')
            return `Znak '${c}' na pozycji ${i + 1} nie występuje w numerach VIN (litery I, O, Q są zabronione)`;
        if (transliterate(c) < 0) return `Niedozwolony znak na pozycji ${i + 1}`;
    }
    return '';
}

export function checkDigit(vin) {
    let sum = 0;
    for (let i = 0; i < 17; i++) sum += transliterate(vin[i]) * WEIGHTS[i];
    const r = sum % 11;
    return r === 10 ? 'X' : String(r);
}

export function modelYear(code, referenceYear) {
    const idx = YEAR_CODES.indexOf(code);
    if (idx < 0) return { year: 0, alternative: 0 };
    const older = 1980 + idx;
    const newer = older + 30;
    return newer <= referenceYear + 1 ? { year: newer, alternative: older } : { year: older, alternative: newer };
}

export function regionAndCountry(wmi) {
    const a = wmi[0];
    const b = wmi[1];
    let region = 'Nieznany';
    if (a >= 'A' && a <= 'H') region = 'Afryka';
    else if (a >= 'J' && a <= 'R') region = 'Azja';
    else if (a >= 'S' && a <= 'Z') region = 'Europa';
    else if (a >= '1' && a <= '5') region = 'Ameryka Północna';
    else if (a === '6' || a === '7') region = 'Oceania';
    else if (a === '8' || a === '9' || a === '0') region = 'Ameryka Południowa';
    const idx = c => ORDER.indexOf(c);
    const found = COUNTRIES.find(([f, from, to]) => f === a && idx(b) >= idx(from) && idx(b) <= idx(to));
    return { region, country: found ? found[3] : 'Nieznany' };
}

export const matchesPattern = (vds, pattern) =>
    !!pattern && pattern.length <= vds.length && [...pattern].every((c, i) => c === '*' || c === vds[i]);

/** Pełna analiza numeru (ten sam format co odpowiedź serwera /api/vin). */
export function decodeVin(input, referenceYear = new Date().getFullYear()) {
    const vin = normalizeVin(input);
    const error = validateVin(vin);
    if (error) throw new Error(error);
    const wmi = vin.slice(0, 3);
    const { region, country } = regionAndCountry(wmi);
    const { year, alternative } = modelYear(vin[9], referenceYear);
    const expected = checkDigit(vin);
    return {
        vin, wmi, vds: vin.slice(3, 9), vis: vin.slice(9), region, country,
        yearCode: vin[9], modelYear: year, alternativeYear: alternative, plantCode: vin[10],
        serialNumber: vin.slice(11), checkDigit: vin[8], expectedCheckDigit: expected,
        checkDigitValid: vin[8] === expected,
    };
}
