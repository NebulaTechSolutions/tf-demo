#include <stdint.h>

// Answers PING frames on FlexCAN0 and logs through LPUART2, on an NXP S32K3X4EVB-T172.
// Section numbers are those of the S32K3xx Reference Manual, revision 10.

namespace {
constexpr uint32_t requestId = 0x125;
constexpr uint32_t responseId = 0x126;
constexpr uint32_t rxEmpty = 4u << 24;
constexpr uint32_t txInactive = 8u << 24;
constexpr uint32_t txData = 12u << 24;
constexpr uint32_t extendedOrRemote = (1u << 21) | (1u << 20);

volatile uint32_t& reg(uintptr_t address) {
    return *reinterpret_cast<volatile uint32_t*>(address);
}
volatile uint32_t& can(uintptr_t offset) { return reg(0x40304000 + offset); }
volatile uint32_t& uart(uintptr_t offset) { return reg(0x40330000 + offset); }
volatile uint32_t& modes(uintptr_t offset) { return reg(0x402dc000 + offset); }     // MC_ME
volatile uint32_t& clocks(uintptr_t offset) { return reg(0x402d8000 + offset); }    // MC_CGM
volatile uint32_t& crystal(uintptr_t offset) { return reg(0x402d4000 + offset); }   // FXOSC
volatile uint32_t& pin(uint32_t n) { return reg(0x40290240 + 4 * n); }              // SIUL2 MSCR
volatile uint32_t& pinInput(uint32_t n) { return reg(0x40290a40 + 4 * n); }         // SIUL2 IMCR

void wait(volatile uint32_t& status, uint32_t mask, uint32_t value) {
    while ((status & mask) != value) {}
}

// Switch the clocks of peripherals on (46.1.5). Each has a bit in partition 1, group 2.
void enableClocks(uint32_t bits) {
    modes(0x338) = modes(0x338) | bits;
    modes(0x304) = 1;
    modes(0x000) = 0x5af0;
    modes(0x000) = 0xa50f;
    wait(modes(0x318), bits, bits);
}

// CAN needs the precision of the 16 MHz crystal. The CPU stays on the internal 48 MHz.
void startClocks() {
    enableClocks(1u << 21 | 1u << 1 | 1u << 12);  // FXOSC, FlexCAN0, LPUART2
    crystal(0) = crystal(0) | 1;
    wait(crystal(4), 1u << 31, 1u << 31);
    // FlexCAN0 to 2 use clock multiplexer 3: select FXOSC, divide by one (24.7).
    clocks(0x3c0) = 2u << 24 | 1u << 2;
    wait(clocks(0x3c4), 0x3fu << 24 | 1u << 16, 2u << 24);
    clocks(0x3c8) = 1u << 31;
    wait(clocks(0x3fc), 1, 0);
}

void connectPins() {
    constexpr uint32_t output = 1u << 21, input = 1u << 19;
    pin(6) = input;        // PTA6: CAN0_RX
    pinInput(0) = 2;
    pin(7) = output | 4;   // PTA7: CAN0_TX
    pin(9) = output | 2;   // PTA9: LPUART2_TX
}

void startUart() {
    uart(0x10) = 15u << 24 | 13;  // 24 MHz / (16 * 13) = 115385 baud
    uart(0x18) = 1u << 19;        // transmitter on
}

void print(const char* text) {
    for (; *text; ++text) {
        wait(uart(0x14), 1u << 23, 1u << 23);
        uart(0x1c) = static_cast<uint8_t>(*text);
    }
}

// Mailbox 0 receives every standard data frame, mailbox 1 sends. 500 kbit/s.
void startCan() {
    can(0x04) = 0;                                      // clocked by the multiplexer above
    can(0x00) = can(0x00) & ~(1u << 31);                // leave disable mode...
    wait(can(0x00), 1u << 20, 0);
    wait(can(0x00), 1u << 24, 1u << 24);                // ...into freeze mode
    can(0x00) = 1u << 30 | 1u << 28 | 1u << 17 | 1;     // two mailboxes, own frames not received
    // 16 MHz / 2 = 8 MHz: 16 quanta a bit, 1 + 7 + 6 before the sample point at 87.5 %.
    can(0x04) = 1u << 24 | 1u << 22 | 5u << 19 | 1u << 16 | 6;
    for (uint32_t word = 0; word < 8; ++word) {
        can(0x80 + 4 * word) = 0;
    }
    can(0x10) = 0;                                      // accept all identifiers
    can(0x80) = rxEmpty;
    can(0x90) = txInactive;
    can(0x94) = responseId << 18;
    can(0x00) = can(0x00) & ~(1u << 30 | 1u << 28);
    wait(can(0x00), 1u << 27 | 1u << 24, 0);
}
}

extern "C" [[noreturn]] void firmware_main() {
    startClocks();
    connectPins();
    startUart();
    startCan();
    print("C++ responder ready\n");

    while (true) {
        if ((can(0x30) & 1u) == 0) {
            continue;
        }
        const uint32_t control = can(0x80);
        const uint32_t identifier = can(0x84);
        const uint32_t header = can(0x88);
        const uint32_t payload = can(0x8c);
        (void)can(0x08); // Unlock the received mailbox before rearming it.
        can(0x30) = 1;
        can(0x80) = rxEmpty;

        if ((control & extendedOrRemote) != 0 || ((control >> 16) & 15u) != 8 ||
            identifier != (requestId << 18) || header != 0x50494e47) {
            continue;
        }
        can(0x30) = 2;
        can(0x98) = 0x43505021; // "CPP!", followed by the request's four data bytes.
        can(0x9c) = payload;
        can(0x90) = txData | (8u << 16);
        while ((can(0x30) & 2u) == 0) {}
    }
}
