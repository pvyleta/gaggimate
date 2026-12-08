// Shared between the settings page and the setup wizard.
export const CHECKBOX_KEYS = [
  'tankLevelEnabled',
  'steamLevelEnabled',
  'albaRefillInterlock',
  'homekit',
  'boilerFillActive',
  'smartGrindActive',
  'smartDoseActive',
  'smartDoseAutomagic',
  'dosingCupEnabled',
  'portafilterEnabled',
  'mahlkonigActive',
  'homeAssistant',
  'momentaryButtons',
  'heaterCoordinationEnabled',
  'delayAdjust',
  'clock24hFormat',
  'autowakeupEnabled',
  'smartGrindToggle',
];

export function splitPidString(pidString) {
  if (!pidString) return { pid: pidString, kf: '0.000' };
  const parts = pidString.split(',');
  if (parts.length >= 4) {
    return { pid: parts.slice(0, 3).join(','), kf: parts[3] };
  }
  return { pid: pidString, kf: '0.000' };
}

// The form's gains as the module reported them, with a copy that tells a later edit apart from an old value.
export function pidFields(pidString) {
  const { pid, kf } = splitPidString(pidString);
  return { pid, kf, loadedPid: `${pid},${kf}` };
}

// Puts autotuned gains into a loaded form and leaves its other, possibly unsaved, fields alone. A form that has not
// loaded stays empty, so that it does not pass for a loaded one.
export function withAutotunePid(formData, pidString) {
  if (!pidString || !Object.keys(formData).length) return formData;
  return { ...formData, ...pidFields(pidString) };
}

// The gains go back to the module only when the form's differ from the loaded ones. The module saves autotuned gains by
// itself, and a save that does not mention them cannot overwrite those, however old the form is.
export function withoutUneditedPid(formData) {
  const { loadedPid, ...fields } = formData;
  if (`${fields.pid},${fields.kf}` === loadedPid) {
    delete fields.pid;
    delete fields.kf;
  }
  return fields;
}

export function parseAutoWakeupSchedules(autowakeupSchedules) {
  const defaultSchedule = [{ time: '07:00', days: [true, true, true, true, true, true, true] }];
  if (!autowakeupSchedules) {
    return defaultSchedule;
  }
  const schedules = [];
  if (typeof autowakeupSchedules === 'string' && autowakeupSchedules.trim()) {
    const scheduleStrings = autowakeupSchedules.split(';');
    for (const scheduleStr of scheduleStrings) {
      const [time, daysStr, offTime] = scheduleStr.split('|');
      if (time && daysStr && daysStr.length === 7) {
        const days = daysStr.split('').map(d => d === '1');
        schedules.push({ time, days, offTime: offTime || '' });
      }
    }
  }
  return schedules.length > 0 ? schedules : defaultSchedule;
}

export function serializeAutoWakeupSchedules(autowakeupSchedules) {
  return autowakeupSchedules
    .map(schedule => {
      const entry = `${schedule.time}|${schedule.days.map(d => (d ? '1' : '0')).join('')}`;
      return schedule.offTime ? `${entry}|${schedule.offTime}` : entry;
    })
    .join(';');
}
