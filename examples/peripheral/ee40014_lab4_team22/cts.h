#ifndef CTS_H
#define CTS_H

#include <stdbool.h>
#include <stdint.h>

void ble_stack_init(void);
void gap_params_init(void);
void gatt_init(void);
void db_discovery_init(void);
void advertising_init(void);
void peer_manager_init(void);
void services_init(void);
void conn_params_init(void);

void advertising_start(bool erase_bonds);
uint32_t update_clock(void);

#endif