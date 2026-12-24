// The phone app link: Bluetooth LE + the Fuji Link protocol (see link.c).
#pragma once

// Starts Bluetooth and the protocol task. Call after recipes_load() and ptp_start().
void link_start(void);
