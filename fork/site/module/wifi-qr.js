// The QR code that joins a phone to the module's Wi-Fi.

import qrcode from './qrcode/qrcode.js';

/** The text phones read as a Wi-Fi network. */
export function wifiText(ssid, password) {
  const escape = value => value.replace(/[\\;,:"]/g, String.raw`\$&`);
  return `WIFI:T:WPA;S:${escape(ssid)};P:${escape(password)};;`;
}

/** An SVG element's markup, black on white whatever the page's theme. */
export function wifiQrSvg(ssid, password) {
  const code = qrcode(0, 'M');
  // The library encodes a string's low bytes only, so it gets the UTF-8 bytes as characters.
  code.addData(String.fromCodePoint(...new TextEncoder().encode(wifiText(ssid, password))));
  code.make();
  return code.createSvgTag({ cellSize: 4, margin: 16, scalable: true });
}
