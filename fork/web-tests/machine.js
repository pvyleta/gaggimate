import { test as base, expect } from '@playwright/test';

// The full status snapshot the module sends when a client connects, cut to what the pages under test read.
const STATUS = {
  tp: 'evt:status',
  ct: 93,
  tt: 93,
  pr: 0,
  fl: 0,
  m: 1,
  p: 'Classic',
  puid: 'classic',
  cp: true,
  cd: true,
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

// The module as the web UI sees it: the WebSocket API with profiles that saves change, and /api/settings. A request it
// has no answer for fails the test, so a page cannot quietly depend on something the mock leaves out.
export class Machine {
  profiles = structuredClone(PROFILES);
  // Every request the page sent, in order.
  requests = [];
  unanswered = [];
  // By request type: a function from the request to the response's fields, or to null for a reply that gets lost. Tests
  // replace entries to make a call fail.
  handlers = {
    // A module that keeps no drinks. The navigation asks on every page once the Drinks page (#383) is in.
    'req:drinks:list': () => ({ error: 'Drinks unavailable' }),
    'req:profiles:list': () => ({ profiles: this.profiles }),
    'req:profiles:load': ({ id }) => ({ profile: this.profiles.find(p => p.id === id) }),
    'req:profiles:save': ({ profile }) => {
      const saved = { ...profile, id: profile.id ?? `new-${this.profiles.length}` };
      const at = this.profiles.findIndex(p => p.id === saved.id);
      if (at < 0) this.profiles.push(saved);
      else this.profiles[at] = saved;
      return { profile: saved };
    },
  };

  #socket = null;

  sent(type) {
    return this.requests.filter(r => r.tp === type);
  }

  // Pushes a status frame, as the module does whenever something in it changes. The page merges it into the last one.
  status(fields) {
    this.#socket.send(JSON.stringify({ tp: 'evt:status', ...fields }));
  }

  // Pushes any other event.
  event(message) {
    this.#socket.send(JSON.stringify(message));
  }

  // Drops the connection as a Wi-Fi gap does. The page reconnects by itself about a second later.
  async drop() {
    await this.#socket.close();
  }

  async install(page) {
    await page.route('**/api/**', route => {
      const { pathname } = new URL(route.request().url());
      if (pathname === '/api/settings') return route.fulfill({ json: { setupDone: true } });
      // No profile has a picture.
      if (pathname === '/api/profiles/image') return route.fulfill({ status: 404 });
      this.unanswered.push(`${route.request().method()} ${pathname}`);
      return route.fulfill({ status: 501 });
    });
    await page.routeWebSocket('**/ws', ws => {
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
      ws.send(JSON.stringify(STATUS));
    });
  }
}

// `machine` is installed before the page loads. A test also fails on an exception in the page.
export const test = base.extend({
  machine: [
    async ({ page }, use) => {
      const machine = new Machine();
      const exceptions = [];
      page.on('pageerror', error => exceptions.push(error.message));
      await machine.install(page);
      await use(machine);
      expect(exceptions, 'exceptions in the page').toEqual([]);
      expect(machine.unanswered, 'requests the mocked machine has no answer for').toEqual([]);
    },
    { auto: true },
  ],
});

export { expect };
