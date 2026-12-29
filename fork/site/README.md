# The install guide's site

The source of the GitHub Pages site that tells Gaggiuino owners how to install the fork: `index.md` (the guide),
`going-back.md` (back to Gaggiuino), `flash.md` (both boards from the browser, code in `flash/`, `stlink/` and `module/`),
`blackpill.md` (a pointer to it, for old links) and `assets/`. `_layouts/default.html` and `assets/site.css` replace the
theme's look with a light and dark one that follows the system setting, with a toggle the browser remembers.
`_layouts/flash.html` and `assets/flash.css` are the flash page's own: laid out like GaggiMate's flasher
(https://ota.gaggimate.eu), in amber and with its own name, so that nobody takes one for the other.
`.github/workflows/fork-pages.yml` builds it with Jekyll and publishes it with the firmware the flash page offers:
`fork/scripts/release/site_firmware.py` fetches the files of the last 5 releases and 3 test builds, about 4 MB each, into
`firmware/` (generated, not in git) with an ESP Web Tools manifest for each and the list in `versions.json`. A version
that lacks a file for either board is left out. The files are on the site itself because release downloads on GitHub
carry no CORS headers.

The site runs again on a push to `master` that changes this folder, the script or the workflow, after every published
release or test build (the release run starts it again on `master`), and by hand (`gh workflow run fork-pages.yml -R pvyleta/gaggimate`). The repository's Pages source must be "GitHub Actions"
(Settings > Pages); the old `gh-pages` branch, upstream's web flasher, is then not served.

Preview locally: `bundle exec jekyll serve --source fork/site` with the `github-pages` gem, or read the Markdown on
GitHub.

The ST-Link flasher: `stlink/blackpill-flash.js` does the STM32F411's checks, erase, write and read-back over the ST-Link
transport of webstlink (`stlink/webstlink/`, MIT), and `stlink/flasher.js` is the page's side. `node --test
"fork/site/stlink/test/*.test.js"` runs it against a simulated ST-Link and chip (CI's `doc-refs` job runs it too); only a
real BlackPill shows that it works on hardware.

The module card: ESP Web Tools' button installs the picked version. "Show Wi-Fi password" is `module/module-log.js`,
which restarts the module over Web Serial and finds the password in its log, and `module/wifi-password.js`, the page's
side; the password and its QR code (`module/qrcode/`, vendored, MIT) stay in the page. "Change Wi-Fi" is the Improv
project's button; the module answers it on its COM port in builds with `GM_IMPROV_UART0`. `node --test
"fork/site/module/test/*.test.js" "fork/site/flash/test/*.test.js"` runs the tests, against a simulated port (also in
`doc-refs`).
