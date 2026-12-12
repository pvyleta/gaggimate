# webstlink (vendored)

The ST-Link V2 USB transport of [webstlink](https://github.com/devanlai/webstlink) by Devan Lai, itself ported from
[pystlink](https://github.com/pavelrevak/pystlink) by Pavel Revak. MIT licence: [LICENSE](LICENSE).

Copied from commit `4d00a1b65b562c31d3527c76eaeda1e070eb1970` (2017-10-19), `src/lib/`: `stlinkusb.js`, `stlinkv2.js`,
`stlinkex.js` and `util.js`, unchanged but for one line: `stlinkusb.js` starts its transfer counter at 0 (it was
undefined, so `clean_exit()` never made the extra read its comment asks for).

webstlink's own STM32F4 flash driver is not used: `../blackpill-flash.js` does the STM32F411's flash steps itself.
