#pragma once

/** Captive-portal DNS: answers every A query with the access point address. */
void dns_server_start(void);
void dns_server_stop(void);
