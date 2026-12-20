#include "precomp.h"
#include "trace.h"
#include "adapter.h"
#include "link.h"
#include "interrupt.h"

#define MBit 1000000ULL

// Reset the chip and put both rings back to the position the chip starts from.
//
// A reset clears the transmit and receive pointers inside the chip and drops
// the ring addresses, so everything the driver knows about the rings has to be
// rewritten here; otherwise the two sides walk the rings from different
// positions and a packet that was handed to the chip is never collected again.
//
// The reset reprograms the rings, so it must not run between the two halves of
// EvtTxQueueAdvance or EvtRxQueueAdvance, nor while a queue is starting or
// stopping. Those paths take the adapter lock, and so does this one.
static void RtlResetLink(_In_ RT_ADAPTER* adapter) {
    re_softc* sc = &adapter->bsdData;

    WdfSpinLockAcquire(adapter->Lock);
    WdfInterruptAcquireLock(adapter->Interrupt->Handle);

    re_stop(sc);

    RtResetQueues(adapter);

    // The reset clears the hardware address registers as well.
    re_rar_set(sc, adapter->CurrentAddress.Address);

    if (adapter->isRTL8125)
        re_hw_start_unlock_8125(sc);
    else
        re_hw_start_unlock(sc);

    WdfInterruptReleaseLock(adapter->Interrupt->Handle);
    WdfSpinLockRelease(adapter->Lock);
}

void RtlFirstStart(_In_ RT_ADAPTER* adapter) {
    if (adapter->RxQueues[0] == NULL || adapter->TxQueues[0] == NULL) {
        return;
    }

    RtlResetLink(adapter);

    re_softc* sc = &adapter->bsdData;

    if (adapter->isRTL8125) {
        re_ifmedia_upd_8125(sc);
    }
    else {
        re_ifmedia_upd(sc);
    }
}

void RtlLinkUp(_In_ RT_ADAPTER* adapter) {
    TraceEntryNetAdapter(adapter);

    re_softc* sc = &adapter->bsdData;

    re_link_on_patch(sc);

    RtlResetLink(adapter);

    TraceExit();
}

void RtlLinkDown(_In_ RT_ADAPTER* adapter) {
    TraceEntryNetAdapter(adapter);

    RtlResetLink(adapter);

    TraceExit();
}

void RtlCheckLinkStatus(_In_ RT_ADAPTER* adapter) {
    TraceEntryNetAdapter(adapter);

    re_softc* sc = &adapter->bsdData;

    BOOLEAN linkUp = re_link_ok(sc) ? TRUE : FALSE;

    // Read the PHY status before the reset below: the reset clears the very
    // bits that the link state is read from.
    UINT32 msr = 0;

    if (linkUp) {
        if (adapter->isRTL8125)
            msr = CSR_READ_4(sc, RE_PHY_STATUS);
        else
            msr = CSR_READ_1(sc, RE_PHY_STATUS);
    }

    NET_IF_MEDIA_DUPLEX_STATE duplexState = MediaDuplexStateUnknown;
    ULONG64 linkSpeed = NDIS_LINK_SPEED_UNKNOWN;

    if (linkUp) {
        duplexState = (msr & RL_PHY_STATUS_FULL_DUP) ? MediaDuplexStateFull : MediaDuplexStateHalf;

        if (msr & RL_PHY_STATUS_10M)
            linkSpeed = 10 * MBit;
        else if (msr & RL_PHY_STATUS_100M)
            linkSpeed = 100 * MBit;
        else if (msr & RL_PHY_STATUS_1000MF)
            linkSpeed = 1000 * MBit;
        else if (msr & RL_PHY_STATUS_500MF)
            linkSpeed = 1000 * MBit;
        else if (msr & RL_PHY_STATUS_1250MF)
            linkSpeed = 1000 * MBit;
        else if (msr & RL_PHY_STATUS_2500MF)
            linkSpeed = 2500 * MBit;
        else if (msr & RL_PHY_STATUS_5000MF_LITE)
            linkSpeed = 2500 * MBit;
        else if (msr & RL_PHY_STATUS_5000MF)
            linkSpeed = 5000 * MBit;
    }

    RT_LINK_SNAPSHOT current;

    RtLinkSnapshotInit(
        &current,
        linkUp ? 1 : 0,
        (unsigned long long) linkSpeed,
        duplexState == MediaDuplexStateFull ? 1 : 0);

    // A link change interrupt does not always mean the link state changed. A
    // reset for an unchanged state tears down and reprograms the data path for
    // nothing, which is what made the transmit ring drift away from the chip.
    if (RtLinkChangeNeedsReset(&adapter->LinkState, adapter->LinkStateValid, &current)) {
        if (linkUp)
            RtlLinkUp(adapter);
        else
            RtlLinkDown(adapter);

        adapter->LinkState = current;
        adapter->LinkStateValid = TRUE;
    }

    NET_ADAPTER_LINK_STATE linkState;

    if (linkUp) {
        // Check Autonegotiation
        BOOLEAN LinkAutoNeg = re_link_autoneg(sc);

        NET_ADAPTER_AUTO_NEGOTIATION_FLAGS autoNegotiationFlags = NetAdapterAutoNegotiationFlagNone;
        if (LinkAutoNeg) {
            autoNegotiationFlags |= 
                NetAdapterAutoNegotiationFlagXmitLinkSpeedAutoNegotiated |
                NetAdapterAutoNegotiationFlagRcvLinkSpeedautoNegotiated |
                NetAdapterAutoNegotiationFlagDuplexAutoNegotiated;
        }

        if (adapter->FlowControl != NoFlowControl) {
            autoNegotiationFlags |=
                NetAdapterAutoNegotiationFlagPauseFunctionsAutoNegotiated;
        }

        NET_ADAPTER_PAUSE_FUNCTION_TYPE pauseFunctions = NetAdapterPauseFunctionTypeUnknown;
        switch (adapter->FlowControl) {
        case NoFlowControl:
            pauseFunctions = NetAdapterPauseFunctionTypeUnsupported;
            break;
        case FlowControlRxOnly:
            pauseFunctions = NetAdapterPauseFunctionTypeReceiveOnly;
            break;
        case FlowControlTxOnly:
            pauseFunctions = NetAdapterPauseFunctionTypeSendOnly;
            break;
        case FlowControlTxRx:
            pauseFunctions = NetAdapterPauseFunctionTypeSendAndReceive;
            break;
        }

        NET_ADAPTER_LINK_STATE_INIT(
            &linkState,
            linkSpeed,
            MediaConnectStateConnected,
            duplexState,
            pauseFunctions,
            autoNegotiationFlags);
    }
    else {
        NET_ADAPTER_LINK_STATE_INIT(
            &linkState,
            NDIS_LINK_SPEED_UNKNOWN,
            MediaConnectStateDisconnected,
            MediaDuplexStateUnknown,
            NetAdapterPauseFunctionTypeUnknown,
            NetAdapterAutoNegotiationFlagNone);
    }

    NetAdapterSetLinkState(adapter->NetAdapter, &linkState);

    TraceExit();
}