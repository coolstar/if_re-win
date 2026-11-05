/* Pure logic for the link state and for the decision "does the chip need a reset".
   This file only compares numbers. It touches no hardware and needs no system
   header, so it can be tested on a PC as an ordinary program. */
#pragma once

/* One link reading. Link change interrupts can arrive more often than the state
   really changes, and comparing these three values tells the two apart. */
typedef struct _RT_LINK_SNAPSHOT
{
    int Up;                    /* 1 when the link is connected */
    unsigned long long Speed;  /* bit/s; written as 0 when not connected */
    int FullDuplex;            /* 1 for full duplex; written as 0 when not connected */
} RT_LINK_SNAPSHOT;

static __inline void
RtLinkSnapshotInit(
    RT_LINK_SNAPSHOT* snapshot,
    int up,
    unsigned long long speed,
    int fullDuplex
)
{
    snapshot->Up = up ? 1 : 0;
    snapshot->Speed = up ? speed : 0ull;
    snapshot->FullDuplex = up ? (fullDuplex ? 1 : 0) : 0;
}

/* Whether two readings describe the same link state. Speed and duplex are not
   compared while the link is down: the PHY reports meaningless values then. */
static __inline int
RtLinkSnapshotSame(
    RT_LINK_SNAPSHOT const* previous,
    RT_LINK_SNAPSHOT const* current
)
{
    if (previous->Up != current->Up) {
        return 0;
    }

    if (!current->Up) {
        return 1;
    }

    if (previous->Speed != current->Speed) {
        return 0;
    }

    if (previous->FullDuplex != current->FullDuplex) {
        return 0;
    }

    return 1;
}

/* Whether this reading needs a chip reset. The first reading always does: at
   that point it is unknown whether the hardware and the driver start the
   transmit and receive rings from the same place. */
static __inline int
RtLinkChangeNeedsReset(
    RT_LINK_SNAPSHOT const* previous,
    int previousValid,
    RT_LINK_SNAPSHOT const* current
)
{
    if (!previousValid) {
        return 1;
    }

    return !RtLinkSnapshotSame(previous, current);
}
