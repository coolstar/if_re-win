#include "precomp.h"
#include "adapter.h"

void
RtMcastHashFromList(
    _In_ RT_ADAPTER const* adapter,
    _Out_ RT_MCAST_HASH* table
)
/*++

Routine Description:

    Build the multicast hash table of the chip from the multicast addresses the
    operating system asked for. The table is left in the byte order the chip
    reads, so the caller can write the two registers with the two words as is.

    The caller must hold adapter->Lock: the list is replaced by
    EvtSetReceiveFilter and read from the link change path.

--*/
{
    RtMcastHashClear(table);

    for (UINT i = 0; i < adapter->MCAddressCount; i++)
    {
        RtMcastHashAdd(table, adapter->MCList[i].Address, adapter->MCList[i].Length);
    }

    // PCIe chips read the two hash registers in the opposite byte order. The
    // BSD version of re_setmulti swaps them the same way; without this the chip
    // takes every bit from a byte that was never set and no multicast address
    // matches.
    if ((adapter->bsdData.re_if_flags & RL_FLAG_PCIE) != 0)
    {
        RtMcastHashApplyPcieOrder(table);
    }
}