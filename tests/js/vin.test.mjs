// Testy modułu web/js/vin.js (uruchomienie: node --test tests/js/vin.test.mjs)
import assert from 'node:assert/strict';
import test from 'node:test';
import { checkDigit, decodeVin, matchesPattern, modelYear, normalizeVin, regionAndCountry, validateVin } from '../../web/js/vin.js';

test('normalizacja i walidacja', () => {
    assert.equal(normalizeVin(' wvw zzz-au '), 'WVWZZZAU');
    assert.equal(validateVin('WVWZZZAUZFW123456'), '');
    assert.match(validateVin('WVWZZZAUZFW12345'), /17 znaków/);
    assert.match(validateVin('WVWZZZAUZFWI23456'), /zabronione/);
});

test('cyfra kontrolna zgodna z ISO 3779 (te same wyniki co w C++)', () => {
    assert.equal(checkDigit('1M8GDM9AXKP042788'), 'X');
    assert.equal(checkDigit('11111111111111111'), '1');
    assert.equal(checkDigit('TMBAG75EXG0123456'), 'X');
});

test('rok modelowy, kraj i wzorce VDS', () => {
    assert.deepEqual(modelYear('F', 2026), { year: 2015, alternative: 1985 });
    assert.equal(modelYear('0', 2026).year, 0);
    assert.equal(regionAndCountry('SUF').country, 'Polska');
    assert.equal(regionAndCountry('TMB').country, 'Czechy');
    assert.ok(matchesPattern('ZZZAUZ', '***AU*'));
    assert.ok(!matchesPattern('ZZZAUZ', '***5E*'));
});

test('pełne dekodowanie', () => {
    const d = decodeVin('wvwzzzauzfw123456', 2026);
    assert.equal(d.wmi, 'WVW');
    assert.equal(d.vds, 'ZZZAUZ');
    assert.equal(d.modelYear, 2015);
    assert.equal(d.country, 'Niemcy');
    assert.throws(() => decodeVin('ABC'));
});
