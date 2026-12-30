import assert from 'node:assert/strict';
import { test } from 'node:test';

import { bootloaderPath, manifestPath, slotAPath, versionsIn } from '../versions.js';

const release = { tag: 'v1.10.0-mateuino2', date: '2026-12-13', test: false };
const testBuild = { tag: 'v1.10.0-gf3319e5', date: '2026-12-25', test: true };

test('keeps releases and test builds apart', () => {
  assert.deepEqual(versionsIn([testBuild, release], 'release'), [release]);
  assert.deepEqual(versionsIn([testBuild, release], 'test'), [testBuild]);
});

test('names the files of a version by its tag', () => {
  assert.equal(manifestPath(release), 'firmware/v1.10.0-mateuino2/manifest.json');
  assert.equal(bootloaderPath(release), 'firmware/v1.10.0-mateuino2/controller-stm32-blackpill-bootloader.bin');
  assert.equal(slotAPath(release), 'firmware/v1.10.0-mateuino2/controller-stm32-blackpill-slot-a.bin');
});
