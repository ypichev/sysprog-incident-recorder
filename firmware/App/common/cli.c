#include "cli.h"
#include "app.h"
#include "board.h"
#include "perf.h"
#include <stdlib.h>
#include <string.h>
bool cli_common(char const *l) {
    if (strcmp(l, "PING") == 0) { uart_printf("PONG\r\n"); }
    else if (strcmp(l, "RESETSTATS") == 0) { perf_reset(); uart_printf("OK\r\n"); }
    else if (strncmp(l, "MODE ", 5) == 0) { uart_printf("%s mode=%s\r\n", mode_set(l + 5) ? "OK" : "ERR", mode_name()); }
    else if (strcmp(l, "FAULT ON") == 0) { sim_sensor_off = true; uart_printf("OK sensor off t_us=%lu\r\n", (unsigned long)time_us()); }
    else if (strcmp(l, "FAULT OFF") == 0) { sim_sensor_off = false; uart_printf("OK sensor on t_us=%lu\r\n", (unsigned long)time_us()); }
    else if (strcmp(l, "BUSFAULT ON") == 0) { sim_bus_fault = true; uart_printf("OK bus fault\r\n"); }
    else if (strcmp(l, "BUSFAULT OFF") == 0) { sim_bus_fault = false; uart_printf("OK bus ok\r\n"); }
    else if (strcmp(l, "BURST") == 0) { scen_burst(50U); uart_printf("OK burst 50\r\n"); }
    else if (strncmp(l, "RUN S", 5) == 0) {
        uint32_t const s = (strlen(l) > 7U) ? (uint32_t)atoi(l + 7) : 30U;
        uart_printf("SCENARIO S%c seconds=%lu\r\n", l[5], (unsigned long)s);
        perf_reset();
        scen_start(l[5], (s != 0U) ? s : 1U);
    }
    else { return false; }
    return true;
}
