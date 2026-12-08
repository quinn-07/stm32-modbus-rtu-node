#ifndef NODE_DHT_DECODE_H
#define NODE_DHT_DECODE_H
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    DHT_WAIT_FALL, DHT_ACK_LOW, DHT_ACK_HIGH, DHT_BIT_LOW, DHT_BIT_HIGH,
    DHT_VALID, DHT_INVALID
} DhtPhase;

typedef struct {
    DhtPhase phase;
    uint16_t since;
    uint8_t bits, bytes[5];
} DhtDecoder;

enum { DHT_EDGE_TIMEOUT_US = 100 };
void dht_begin(DhtDecoder *d, uint16_t now);
void dht_edge(DhtDecoder *d, uint16_t now, bool high);
#endif
