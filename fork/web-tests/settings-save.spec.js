import { test, expect } from "./machine.js";

test("the Dashboard Layout select keeps its value after a save", async ({
  page,
  machine,
}) => {
  await page.addInitScript(() =>
    localStorage.setItem("dashboardLayout", "order-last"),
  );
  await page.goto("/settings/general");
  const layout = page.getByLabel("Dashboard Layout");
  await expect(layout).toHaveValue("order-last");
  const save = page.getByRole("button", { name: "Save Settings" });
  await save.click();
  await expect.poll(() => machine.settingsSaves.length).toBe(1);
  // Disabled until the page has taken over the machine's answer.
  await expect(save).toBeEnabled();
  await expect(layout).toHaveValue("order-last");
});

test("a value typed while a save is out stays, and the next save sends it", async ({
  page,
  machine,
}) => {
  Object.assign(machine.settings, { standbyTimeout: 900, mainBrightness: 16 });
  let answer;
  const held = new Promise((resolve) => (answer = resolve));
  await page.route("**/api/settings", async (route) => {
    if (route.request().method() === "POST") await held;
    return route.fallback();
  });
  await page.goto("/settings/general");
  const timeout = page.locator("#standbyTimeout");
  const brightness = page.locator("#mainBrightness");
  const save = page.getByRole("button", { name: "Save Settings" });
  await timeout.fill("600");
  await save.click();
  await expect(save).toBeDisabled();
  await brightness.fill("8");
  answer();
  await expect(save).toBeEnabled();
  await expect(timeout).toHaveValue("600");
  await expect(brightness).toHaveValue("8");
  await save.click();
  await expect
    .poll(() => machine.settingsSaves)
    .toEqual([{ standbyTimeout: "600" }, { mainBrightness: "8" }]);
});

test("an imported value is still sent by the next save when the first one fails", async ({
  page,
  machine,
}) => {
  Object.assign(machine.settings, { standbyTimeout: 900 });
  let failures = 1;
  await page.route("**/api/settings", (route) =>
    route.request().method() === "POST" && failures-- > 0
      ? route.fulfill({ status: 500 })
      : route.fallback(),
  );
  await page.goto("/settings/general");
  await expect(page.locator("#standbyTimeout")).toHaveValue("900");
  await page.locator("#settingsImport").setInputFiles({
    name: "settings.json",
    mimeType: "application/json",
    buffer: Buffer.from('{"standbyTimeout": 900}'),
  });
  const save = page
    .locator("form")
    .getByRole("button", { name: "Save Settings" });
  const failed = page.waitForEvent("dialog").then((dialog) => dialog.dismiss());
  await save.click();
  await failed;
  await expect(save).toBeEnabled();
  await save.click();
  await expect
    .poll(() => machine.settingsSaves)
    .toEqual([{ standbyTimeout: "900" }]);
});
