import { test as base, expect } from '@playwright/test';
import { shotIndex } from './shot-files.js';

export const MODE = { STANDBY: 0, BREW: 1, STEAM: 2, WATER: 3 };

// The full status snapshot the module sends when a client connects, cut to what the pages under test read.
const STATUS = {
  tp: 'evt:status',
  ct: 93,
  tt: 93,
  pr: 0,
  fl: 0,
  m: MODE.BREW,
  p: 'Classic',
  puid: 'classic',
  cp: true,
  cd: true,
  sys: { s: 'ready', m: '', c: 0 },
  bg: { h: 0, max: 98, s: 0, o: false, c: 0, cs: -1, cr: 0, cg: 0 },
  process: null,
};

export const PROFILES = [
  {
    id: 'classic',
    label: 'Classic',
    type: 'standard',
    description: 'Pre-infusion, then full power',
    temperature: 93,
    favorite: true,
    selected: true,
    phases: [
      {
        name: 'Soak',
        phase: 'preinfusion',
        valve: 1,
        pump: 100,
        duration: 3,
        transition: { type: 'instant', duration: 0, adaptive: true },
        targets: [],
      },
      {
        name: 'Pull',
        phase: 'brew',
        valve: 1,
        pump: 100,
        duration: 30,
        transition: { type: 'instant', duration: 0, adaptive: true },
        targets: [{ type: 'volumetric', value: 36 }],
      },
    ],
  },
  {
    id: 'nine-bar',
    label: 'Nine bar',
    type: 'pro',
    description: '',
    temperature: 92,
    favorite: true,
    selected: false,
    phases: [
      {
        name: 'Fill',
        phase: 'preinfusion',
        valve: 1,
        pump: { target: 'flow', pressure: 3, flow: 4 },
        duration: 8,
        transition: { type: 'instant', duration: 0, adaptive: true },
        targets: [],
      },
      {
        name: 'Hold',
        phase: 'brew',
        valve: 1,
        pump: { target: 'pressure', pressure: 9, flow: 0 },
        duration: 30,
        transition: { type: 'linear', duration: 4, adaptive: true },
        targets: [{ type: 'volumetric', operator: 'gte', value: 40 }],
      },
    ],
  },
];

export const DRINKS = [
  {
    id: 'd1',
    name: 'Espresso',
    icon: 'auto',
    profile: 'classic',
    weight: 0,
    after: 'none',
    grind: false,
  },
  {
    id: 'd2',
    name: 'Cappuccino',
    icon: 'auto',
    profile: 'nine-bar',
    weight: 38,
    after: 'steam',
    grind: false,
  },
];

// The module as the web UI sees it: the WebSocket API with profiles and drinks that saves change, one process that starts and stops,
// the shot files and /api/settings. A request it has no answer for fails the test, so a page cannot quietly depend on
// something the mock leaves out.
export class Machine {
  profiles = structuredClone(PROFILES);
  drinks = structuredClone(DRINKS);
  // Changes with each save. A save must name the one it started from.
  drinksRev = 1;
  grindAvailable = false;
  status = structuredClone(STATUS);
  settings = { setupDone: true };
  // The bytes of each saved shot, by id, and what the index says about it.
  shots = new Map();
  shotInfo = new Map();
  notes = new Map();
  // Every request the page sent, in order.
  requests = [];
  settingsSaves = [];
  unanswered = [];
  // By request type: a function from the request to the response's fields, or to null for a reply that gets lost and for a
  // command, which has none. Tests replace entries to make a call fail.
  handlers = {
    'req:drinks:list': () => this.#drinksAnswer(),
    'req:drinks:save': ({ drinks, rev }) => {
      if (rev !== this.drinksRev) return { error: 'The drinks changed elsewhere: reload the page' };
      this.drinks = drinks;
      this.drinksRev++;
      return this.#drinksAnswer();
    },
    'req:profiles:list': () => ({ profiles: this.profiles }),
    'req:profiles:load': ({ id }) => ({
      profile: this.profiles.find(p => p.id === id),
    }),
    'req:profiles:save': ({ profile }) => {
      const saved = {
        ...profile,
        id: profile.id ?? `new-${this.profiles.length}`,
      };
      const at = this.profiles.findIndex(p => p.id === saved.id);
      if (at < 0) this.profiles.push(saved);
      else this.profiles[at] = saved;
      return { profile: saved };
    },
    'req:profiles:favorite': ({ id }) => {
      this.profiles.find(p => p.id === id).favorite = true;
      return {};
    },
    'req:profiles:unfavorite': ({ id }) => {
      this.profiles.find(p => p.id === id).favorite = false;
      return {};
    },
    'req:profiles:reorder': ({ order }) => {
      this.profiles.sort((a, b) => order.indexOf(a.id) - order.indexOf(b.id));
      return {};
    },
    'req:profiles:select': ({ id }) => {
      const profile = this.profiles.find(p => p.id === id);
      if (!profile) return { error: 'Profile not found' };
      this.report({ p: profile.label, puid: id });
      return {};
    },
    'req:profiles:delete': ({ id }) => {
      this.profiles = this.profiles.filter(p => p.id !== id);
      return {};
    },
    // As on the module, a mode change ends a running process.
    'req:change-mode': ({ mode }) => {
      this.report({ m: mode, process: null });
      return null;
    },
    'req:process:activate': () => {
      if (this.status.m === MODE.BREW && this.status.process?.a !== 1) this.enterPhase(0);
      return null;
    },
    'req:process:deactivate': () => {
      this.report({ process: null });
      return null;
    },
    'req:process:clear': () => {
      this.report({ process: null });
      return null;
    },
    'req:ota-settings': () => ({
      displayVersion: 'v1.0.0',
      controllerVersion: 'v1.0.0',
      latestVersion: 'v1.0.0',
      hardware: 'Mocked machine',
      channel: 'latest',
    }),
    'req:history:delete': ({ id }) => {
      this.shots.delete(Number(id));
      return { msg: 'Ok' };
    },
    'req:history:notes:get': ({ id }) => ({
      notes: this.notes.get(Number(id)) ?? null,
    }),
    'req:history:notes:save': ({ id, notes }) => {
      this.notes.set(Number(id), notes);
      this.shotInfo.get(Number(id)).rating = notes.rating;
      return { msg: 'Ok' };
    },
  };

  #socket = null;
  // Settles once the machine takes connections again.
  #reachable = Promise.resolve();
  #setReachable = () => {};

  #drinksAnswer() {
    return {
      drinks: this.drinks,
      rev: this.drinksRev,
      grindAvailable: this.grindAvailable,
    };
  }

  sent(type) {
    return this.requests.filter(r => r.tp === type);
  }

  // An event the module sends by itself.
  send(event) {
    this.#socket.send(JSON.stringify(event));
  }

  // Changes what the machine reports, and reports it.
  report(changes = {}) {
    Object.assign(this.status, changes);
    this.#socket?.send(JSON.stringify(this.status));
  }

  // The selected profile's process is now in this phase.
  enterPhase(index) {
    const { phase, name } = this.profiles.find(p => p.id === this.status.puid).phases[index];
    this.report({
      process: { a: 1, s: phase === 'brew' ? 'brew' : 'infusion', l: name },
    });
  }

  // The process ends by itself.
  finish() {
    this.report({ process: { a: 0, s: 'brew', l: 'Finished' } });
  }

  // Puts a shot file in the history, and says so to a page that is connected. `info` is what the index holds (shot-files.js).
  saveShot(file, info = {}) {
    const id = Math.max(0, ...this.shots.keys()) + 1;
    this.shots.set(id, file);
    this.shotInfo.set(id, { ...info });
    this.event({ tp: 'evt:history-shot-saved', id });
  }

  // Drops the connection and refuses a new one until reconnect().
  async disconnect() {
    this.#reachable = new Promise(resolve => (this.#setReachable = resolve));
    await this.drop();
  }

  reconnect() {
    this.#setReachable();
  }

  // Pushes an event other than the status.
  event(message) {
    this.#socket?.send(JSON.stringify(message));
  }

  // Drops the connection as a Wi-Fi gap does. The page reconnects by itself about a second later.
  async drop() {
    const socket = this.#socket;
    this.#socket = null;
    await socket.close();
  }

  async install(page) {
    await page.route('**/api/**', async route => {
      const { pathname, searchParams } = new URL(route.request().url());
      if (pathname === '/api/settings') {
        // A save carries only the fields it changes.
        if (route.request().method() === 'POST') {
          // The Settings page sends a multipart form, the other pages a URL-encoded one.
          const body = new Response(route.request().postDataBuffer(), {
            headers: {
              'content-type': route.request().headers()['content-type'],
            },
          });
          const fields = Object.fromEntries(await body.formData());
          this.settingsSaves.push(fields);
          Object.assign(this.settings, fields);
        }
        return route.fulfill({ json: this.settings });
      }
      if (/^\/api\/history\/(index|recent)\.bin$/.test(pathname)) {
        const shots = [...this.shots.keys()].map(id => ({
          ...this.shotInfo.get(id),
          id,
        }));
        // recent.bin holds only the newest ones, the newest first.
        const limit = searchParams.get('limit');
        return route.fulfill({
          body: shotIndex(limit ? shots.reverse().slice(0, Number(limit)) : shots),
        });
      }
      const shot = this.shots.get(Number(pathname.match(/^\/api\/history\/(\d+)\.slog$/)?.[1]));
      if (shot) return route.fulfill({ body: shot });
      // Neither imported machine profiles nor scales.
      if (['/api/machine-profiles', '/api/scales/list'].includes(pathname))
        return route.fulfill({ json: [] });
      if (pathname === '/api/scales/info') return route.fulfill({ json: { connected: false } });
      // No profile has a picture.
      if (pathname === '/api/profiles/image') return route.fulfill({ status: 404 });
      this.unanswered.push(`${route.request().method()} ${pathname}`);
      return route.fulfill({ status: 501 });
    });
    await page.routeWebSocket('**/ws', async ws => {
      // The page's socket opens when this function returns.
      await this.#reachable;
      this.#socket = ws;
      ws.onMessage(text => {
        const request = JSON.parse(text);
        this.requests.push(request);
        const handler = this.handlers[request.tp];
        if (!handler) {
          this.unanswered.push(request.tp);
          return;
        }
        const response = handler(request);
        if (!response) return;
        const tp = request.tp.replace(/^req:/, 'res:');
        ws.send(JSON.stringify({ tp, rid: request.rid, ...response }));
      });
      this.report();
    });
  }
}

// `machine` is installed before the page loads. A test also fails on an exception in the page.
export const test = base.extend({
  machine: [
    async ({ page }, use) => {
      const machine = new Machine();
      const exceptions = [];
      page.on('pageerror', error => {
        // Not an exception: the browser put off a size notification to the next frame. WebKit reports it like one.
        if (error.message.startsWith('ResizeObserver loop')) return;
        exceptions.push(error.message);
      });
      await machine.install(page);
      await use(machine);
      expect(exceptions, 'exceptions in the page').toEqual([]);
      expect(machine.unanswered, 'requests the mocked machine has no answer for').toEqual([]);
    },
    { auto: true },
  ],
});

export { expect };
