#pragma once
// STM32 port, SQ-03: the controller's log and serial console over J1, for the module to serve on Wi-Fi. Built with
// -DGM_REMOTE_LOG; defined in src/controller/stm32_remote_log.cpp. Wire format: lib/NanoPbComm/src/uart/UartLog.h. Design:
// docs/fork/side-quests/SQ-03-controller-log-over-wifi.md section 3.
//
// For C++ translation units of env:controller-stm32-blackpill.
#include <stddef.h>
#include <stdint.h>

#ifdef GM_REMOTE_LOG

class GaggiMateServer;

// Put one finished line (with its CR LF) into the 4 KB ring the module is sent from. Never waits: when the ring is full its
// oldest whole lines make room and are counted as lost. A bounded copy in a BASEPRI critical section, like gm_usb_try_write();
// callable from any task or interrupt, with or without the scheduler running. Fills from boot, whether or not the module has
// subscribed yet, so the boot lines are kept for it.
void gm_remote_log_append(const char *line, size_t length);

// True while the module is subscribed (from its SUBSCRIBE until the link drops).
bool gm_remote_log_subscribed();

// Hook the log onto the display link: the channel's receive handler and a send step on the server's pump task. Call after
// GaggiMateServer::enableUart() and before init(), from a task (it creates a queue).
void gm_remote_log_attach(GaggiMateServer &server);

// The next character the module sent for the serial command handler, if any. Called by the loop task next to Serial.read().
bool gm_remote_console_read(char &c);

#endif // GM_REMOTE_LOG
