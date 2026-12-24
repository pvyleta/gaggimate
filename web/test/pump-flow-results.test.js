// The Bluetooth-scale calibration's results panel: it shows the coefficients the run started from, not the settings',
// which hold the new pair once it is saved.
import assert from 'node:assert/strict';
import { registerHooks } from 'node:module';
import test from 'node:test';

// The Lingui macro is Vite-only; plain Node gets a stand-in.
registerHooks({
  resolve(specifier, context, next) {
    if (
      specifier === '@lingui/core/macro' &&
      context.parentURL?.endsWith('/pumpFlowCalibration.js')
    ) {
      return {
        url: `data:text/javascript,${encodeURIComponent(
          'export const t = (strings, ...values) => String.raw({ raw: strings }, ...values);',
        )}`,
        shortCircuit: true,
      };
    }
    return next(specifier, context);
  },
});

const { calibrationResults } = await import('../src/utils/pumpFlowCalibration.js');

const oneBar = { factor: 1.1 };
const nineBar = { factor: 0.9 };

test('the results keep the coefficients the run started from beside the new ones', () => {
  const results = calibrationResults('1.000,2.000', oneBar, nineBar);
  assert.equal(results.fromCoeffs, '1.000,2.000');
  assert.equal(results.newCoeffs, '1.100,1.800');
  assert.equal(results.oneBar, oneBar);
  assert.equal(results.nineBar, nineBar);
});

test('coefficients that are not two numbers give no results', () => {
  assert.throws(() => calibrationResults('', oneBar, nineBar), { code: 'coeffs-invalid' });
  assert.throws(() => calibrationResults('1,2,3,4', oneBar, nineBar), { code: 'coeffs-poly' });
});
