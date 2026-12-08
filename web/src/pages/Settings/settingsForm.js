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

// Applies what the user typed, took from a profile or imported, and marks gains among it as set by the user, even when
// they equal the ones shown: the page may have missed a change on the module.
export function withEdit(formData, fields) {
  const gains = 'pid' in fields || 'kf' in fields;
  return { ...formData, ...fields, ...(gains ? { pidEdited: true } : {}) };
}

// Gains go back to the module only when the user set them. The module saves autotuned gains by itself, and a save that
// does not mention them cannot overwrite those, however old the form is.
export function withoutUneditedPid(formData) {
  const { pidEdited, ...fields } = formData;
  if (!pidEdited) {
    delete fields.pid;
    delete fields.kf;
  }
  return fields;
}

// Puts autotuned gains into a loaded form and leaves its other, possibly unsaved, fields alone. A form that has not
// loaded stays empty, so that it does not pass for a loaded one.
export function withAutotunePid(formData, pidString) {
  if (!pidString || !Object.keys(formData).length) return formData;
  return { ...formData, ...splitPidString(pidString), pidEdited: false };
}

// A save that sent no gains cannot have changed them, so a result that arrived while it was out is newer than the gains
// in its response.
export function withLaterResult(response, sentPid, resultPid) {
  return !sentPid && resultPid ? { ...response, pid: resultPid } : response;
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
