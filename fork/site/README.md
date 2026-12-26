# The install guide's site

The source of the GitHub Pages site that tells Gaggiuino owners how to install the fork: `index.md` (the guide),
`going-back.md` (back to Gaggiuino), `blackpill.md` (the browser ST-Link flasher for the BlackPill, code in `stlink/`)
and `assets/`. `_layouts/default.html` and `assets/site.css` replace the theme's look with a light and dark one that
follows the system setting, with a toggle the browser remembers. `.github/workflows/fork-pages.yml` builds it with Jekyll and publishes
it, together with the latest release's `display-headless-n16r8-factory.bin` and an ESP Web Tools manifest for the
browser flasher, and the release's two BlackPill files with a `blackpill.json` for the ST-Link flasher (`firmware/`,
generated, not in git). The flasher needs the image on the site itself, because release
downloads on GitHub carry no CORS headers.

The site runs again on a push to `master` that changes this folder or the workflow, after every published release (not
a pre-release; the release run starts it again on `master`), and by hand (`gh workflow run fork-pages.yml -R pvyleta/gaggimate`). The repository's Pages source must be "GitHub Actions"
(Settings > Pages); the old `gh-pages` branch, upstream's web flasher, is then not served.

Preview locally: `bundle exec jekyll serve --source fork/site` with the `github-pages` gem, or read the Markdown on
GitHub.

The ST-Link flasher: `stlink/blackpill-flash.js` does the STM32F411's checks, erase, write and read-back over the ST-Link
transport of webstlink (`stlink/webstlink/`, MIT), and `stlink/flasher.js` is the page's side. `node --test
"fork/site/stlink/test/*.test.js"` runs it against a simulated ST-Link and chip (CI's `doc-refs` job runs it too); only a
real BlackPill shows that it works on hardware.

"Show the Wi-Fi password" in the guide's step 3: `module/module-log.js` restarts the module over Web Serial and finds the
password in its log, and `module/wifi-password.js` is the page's side. The password stays in the page. `node --test
"fork/site/module/test/*.test.js"` runs it against a simulated port (also in `doc-refs`).
