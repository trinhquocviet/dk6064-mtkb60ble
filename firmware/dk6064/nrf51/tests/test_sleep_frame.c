#include <assert.h>
#include <stdio.h>

#include "board_nrf51.h"
#include "uart_proto.h"

static bool feed(const uint8_t *data, size_t len, uart_cmd_t *cmd) {
    uart_parser_t p;
    size_t i;

    uart_proto_parser_init(&p);
    for (i = 0U; i < len; i++) {
        if (uart_proto_parser_feed(&p, data[i], cmd)) {
            return i == len - 1U;
        }
    }
    return false;
}

int main(void) {
    static const uint8_t good[] = { 0xFDU, 0x12U, 0x5AU, 0xA5U, 0xFFU };
    static const uint8_t bad0[] = { 0xFDU, 0x12U, 0x5BU, 0xA5U, 0xFFU };
    static const uint8_t bad1[] = { 0xFDU, 0x12U, 0x5AU, 0xA4U, 0xFFU };
    static const uint8_t cut[] = { 0xFDU, 0x12U, 0x5AU, 0xA5U, 0x00U };
    uart_cmd_t cmd;

    assert(feed(good, sizeof(good), &cmd) && cmd.type == (uint8_t)UART_MSG_SLEEP);
    assert(!feed(bad0, sizeof(bad0), &cmd));
    assert(!feed(bad1, sizeof(bad1), &cmd));
    assert(!feed(cut, sizeof(cut), &cmd));
    printf("test_sleep_frame (dk6064): PASS\n");
    return 0;
}
