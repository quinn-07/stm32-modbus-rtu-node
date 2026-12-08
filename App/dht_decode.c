#include "dht_decode.h"

void dht_begin(DhtDecoder *d, uint16_t now)
{
    *d = (DhtDecoder){ .phase = DHT_WAIT_FALL, .since = now };
}

void dht_edge(DhtDecoder *d, uint16_t now, bool high)
{
    uint16_t width = (uint16_t)(now - d->since);
    if (d->phase >= DHT_VALID)
        return;
    if (width >= DHT_EDGE_TIMEOUT_US) {
        d->phase = DHT_INVALID;
        return;
    }
    switch (d->phase) {
    case DHT_WAIT_FALL:
        if (high) return; /* host releasing the open-drain pin */
        d->phase = DHT_ACK_LOW;
        break;
    case DHT_ACK_LOW:
        d->phase = high && width >= 55 ? DHT_ACK_HIGH : DHT_INVALID;
        break;
    case DHT_ACK_HIGH:
        d->phase = !high && width >= 55 ? DHT_BIT_LOW : DHT_INVALID;
        break;
    case DHT_BIT_LOW:
        d->phase = high && width >= 30 && width <= 80 ? DHT_BIT_HIGH : DHT_INVALID;
        break;
    case DHT_BIT_HIGH: {
        bool zero = width >= 12 && width <= 43;
        bool one = width >= 52 && width <= 90;
        if (high || !(zero || one)) {
            d->phase = DHT_INVALID;
            break;
        }
        uint8_t *byte = &d->bytes[d->bits / 8u];
        *byte = (uint8_t)((*byte << 1) | (one ? 1u : 0u));
        if (++d->bits == 40) {
            const uint8_t *b = d->bytes;
            uint8_t sum = (uint8_t)(b[0] + b[1] + b[2] + b[3]);
            d->phase = sum == b[4] && b[0] <= 100 && b[2] <= 50
                       ? DHT_VALID : DHT_INVALID;
        } else {
            d->phase = DHT_BIT_LOW;
        }
        break;
    }
    default:
        return;
    }
    d->since = now;
}
