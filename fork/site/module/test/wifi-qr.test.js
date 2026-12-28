import assert from 'node:assert/strict';
import { test } from 'node:test';

import { wifiQrSvg, wifiText } from '../wifi-qr.js';

test('escapes what separates the fields', () => {
  assert.equal(wifiText('GaggiMate-1A2B', 'aB3dE6gH9k'), 'WIFI:T:WPA;S:GaggiMate-1A2B;P:aB3dE6gH9k;;');
  assert.equal(wifiText('a;b', String.raw`c:d,e"f\g`), String.raw`WIFI:T:WPA;S:a\;b;P:c\:d\,e\"f\\g;;`);
});

test('draws a code for the longest name and password', () => {
  assert.match(wifiQrSvg('GaggiMate-1A2B', 'aB3dE6gH9k'), /^<svg /);
  assert.match(wifiQrSvg('S'.repeat(32), 'p'.repeat(63)), /^<svg /);
});

test('keeps letters outside Latin-1', () => {
  // With only its low byte kept, ā (U+0101) would give the code of U+0001.
  assert.notEqual(wifiQrSvg('GaggiMate-1A2B', 'abcd\u0101fgh'), wifiQrSvg('GaggiMate-1A2B', 'abcd\u0001fgh'));
});
