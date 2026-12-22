extern uint8_t __start_port_data[], __stop_port_data[], __start_port_bss[], __stop_port_bss[];
#define DATA_BEGIN __start_port_data
#define DATA_END __stop_port_data
#define BSS_BEGIN __start_port_bss
#define BSS_END __stop_port_bss
