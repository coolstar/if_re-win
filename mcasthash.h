/* Pure logic for the multicast hash table.
   This file only does CRC and bit operations. It touches no register and needs
   no system header, so it can be tested on a PC as an ordinary program. */
#pragma once

/* The hash table is two 32-bit registers: Reg[0] is MAR0, Reg[1] is MAR4. */
typedef struct _RT_MCAST_HASH
{
    unsigned int Reg[2];
} RT_MCAST_HASH;

/* Swap the four bytes of a 32-bit word. PCIe chips read MAR in the opposite
   byte order, so the table is converted with this before it is written. */
static __inline unsigned int
RtMcastSwapBytes(
    unsigned int value
)
{
    return ((value & 0x000000ffu) << 24) |
           ((value & 0x0000ff00u) << 8) |
           ((value & 0x00ff0000u) >> 8) |
           ((value & 0xff000000u) >> 24);
}

/* 32-bit CRC of an address. Bit serial, with the same initial value and the
   same polynomial as the chip. */
static __inline unsigned int
RtMcastCrc(
    unsigned char const* address,
    unsigned int length
)
{
    unsigned int crc = 0xffffffff;
    unsigned int i;

    for (i = 0; i < length; i++) {
        unsigned char curByte = address[i];
        unsigned int j;

        for (j = 0; j < 8; j++) {
            unsigned int carry = ((crc & 0x80000000u) ? 1u : 0u) ^ (unsigned int)(curByte & 0x01u);

            crc <<= 1;
            curByte >>= 1;

            if (carry) {
                crc = (crc ^ 0x04c11db6u) | carry;
            }
        }
    }

    return crc;
}

/* Bit number of an address in the hash table: the top 6 bits of the CRC,
   in the range 0 to 63. */
static __inline unsigned int
RtMcastBitNumber(
    unsigned char const* address,
    unsigned int length
)
{
    return (RtMcastCrc(address, length) >> 26) & 0x3fu;
}

static __inline void
RtMcastHashClear(
    RT_MCAST_HASH* table
)
{
    table->Reg[0] = 0;
    table->Reg[1] = 0;
}

/* Add the bit of one address: bit 0 to 31 lands in MAR0, bit 32 to 63 in MAR4. */
static __inline void
RtMcastHashAdd(
    RT_MCAST_HASH* table,
    unsigned char const* address,
    unsigned int length
)
{
    unsigned int bit = RtMcastBitNumber(address, length);

    table->Reg[bit >> 5] |= 1u << (bit & 31u);
}

/* Convert the table into the order a PCIe chip reads: bit 0 to 31 come from
   MAR4 and bit 32 to 63 from MAR0, and the byte order of each word is reversed.
   Without this step the hardware takes each bit from a byte the driver did not
   set, so every programmed bit misses. */
static __inline void
RtMcastHashApplyPcieOrder(
    RT_MCAST_HASH* table
)
{
    unsigned int low = RtMcastSwapBytes(table->Reg[0]);

    table->Reg[0] = RtMcastSwapBytes(table->Reg[1]);
    table->Reg[1] = low;
}
