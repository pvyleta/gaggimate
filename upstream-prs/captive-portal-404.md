<!-- claude-projects-attribution: {"github_login":"pvyleta"} -->
After joining the display's own Wi-Fi, a OnePlus phone opened its sign-in page on "404 Page not found" instead of the web UI. The display redirected only a fixed list of addresses that phones check, and this phone checks another one.

![The sign-in page showing "404 Page not found"](https://raw.githubusercontent.com/pvyleta/gaggimate/118f6054da55acf1edb4a5f6ff1f024a7fd10d1c/upstream-prs/captive-portal-404.png)

**A**: the 404 page. It shows once the setup wizard has been done.

While its own Wi-Fi is open, the display now sends a page request for any foreign address to `http://4.4.4.1/`.

**Tested:** the new `test_captive_portal` passes and `display` builds. In `display-sim --ap`, the phone's address got the web UI before the change and the redirect after it. The same change in my fork opened the web UI on that phone.

🤖 Generated with [Claude Code](https://claude.com/claude-code)
