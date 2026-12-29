// Measurement build only, never to merge: the malloc() limit and the kind of Wi-Fi send buffers, chosen over HTTP.
#pragma once
#ifdef GM_BENCH_MEM
#include <cstddef>

class AsyncWebServer;

extern size_t benchMallocFrom; // what makePsramWsBuffer() restores

void benchMemStart();                        // first thing in setup()
void benchMemRoutes(AsyncWebServer &server); // GET /api/bench, POST /api/bench/reset, POST /api/bench/set?s=A..D
#endif
