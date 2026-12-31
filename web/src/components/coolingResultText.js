import {t} from '@lingui/core/macro';

// How the machine's last cooling through the steam wand ended (`result` of
// utils/brewGuard.js), or null.
export function coolingResultText(result) {
    if (result === 'cooled')
        return t`Cooled. Close the wand.`;
    if (result === 'stopped')
        return t`Cooling stopped. Close the wand.`;
    if (result === 'stalled')
        return t`Stopped, not cooling. Check the wand and the tank.`;
    if (result === 'timed-out')
        return t`Not cool yet. Check the tank and start again.`;
    if (result === 'tank-low')
        return t`Cooling stopped, tank low. Close the wand.`;
    return null;
}
