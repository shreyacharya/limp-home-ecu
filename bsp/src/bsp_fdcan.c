/**
 * @file bsp_fdcan.c
 * @brief FDCAN1/FDCAN2 on top of the ST HAL: FD + BRS, exact-ID filters, Rx FIFO 0/1, Tx FIFO.
 */
#include <string.h>

#include "board.h"
#include "bsp.h"
#include "bsp_fdcan.h"
#include "can_dlc.h"
#include "stm32h7xx_hal.h"

#define FIFO_DEPTH        8u
#define TX_ALL_BUFFERS    0xFFu      /* Tx FIFO elements 0..7 */
#define IRQ_PRIORITY      6u
#define RAM_WORDS_PER_PORT 1280u     /* the 10 KB message RAM is split between both controllers */

/** Fixed wiring of one controller. */
typedef struct {
    FDCAN_GlobalTypeDef *instance;
    GPIO_TypeDef        *tx_port;
    uint16_t             tx_pin;
    GPIO_TypeDef        *rx_port;
    uint16_t             rx_pin;
    uint8_t              alternate;
    IRQn_Type            irq;
} fdcan_wiring_t;

/** Run-time state of one controller. */
typedef struct {
    FDCAN_HandleTypeDef    hal;
    bsp_fdcan_event_hook_t hook;
} fdcan_port_state_t;

static const fdcan_wiring_t wiring[BSP_FDCAN_PORT_COUNT] = {
    [BSP_FDCAN_ECU] = { BOARD_CAN_ECU, BOARD_CAN_ECU_TX_PORT, BOARD_CAN_ECU_TX_PIN,
                        BOARD_CAN_ECU_RX_PORT, BOARD_CAN_ECU_RX_PIN, BOARD_CAN_ECU_AF, FDCAN1_IT0_IRQn },
    [BSP_FDCAN_PEER] = { BOARD_CAN_PEER, BOARD_CAN_PEER_TX_PORT, BOARD_CAN_PEER_TX_PIN,
                         BOARD_CAN_PEER_RX_PORT, BOARD_CAN_PEER_RX_PIN, BOARD_CAN_PEER_AF, FDCAN2_IT0_IRQn },
};

static fdcan_port_state_t ports[BSP_FDCAN_PORT_COUNT];

/* ---------- set-up ---------- */

bool bsp_fdcan_default_timing(bsp_fdcan_cfg_t *cfg)
{
    return can_timing_calc(BSP_FDCAN_KERNEL_HZ, 500000u, 800u, &CAN_LIMITS_NOMINAL, &cfg->nominal) &&
           can_timing_calc(BSP_FDCAN_KERNEL_HZ, 2000000u, 800u, &CAN_LIMITS_DATA, &cfg->data);
}

static void enable_clocks_and_pins(const fdcan_wiring_t *w)
{
    __HAL_RCC_FDCAN_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOH_CLK_ENABLE();
    __HAL_RCC_GPIOI_CLK_ENABLE();

    GPIO_InitTypeDef pins = {0};
    pins.Mode = GPIO_MODE_AF_PP;
    pins.Pull = GPIO_NOPULL;
    pins.Speed = GPIO_SPEED_FREQ_HIGH;
    pins.Alternate = w->alternate;
    pins.Pin = w->tx_pin;
    HAL_GPIO_Init(w->tx_port, &pins);
    pins.Pin = w->rx_pin;
    HAL_GPIO_Init(w->rx_port, &pins);
}

static uint32_t hal_mode(bsp_fdcan_mode_t mode)
{
    switch (mode) {
    case BSP_FDCAN_INTERNAL_LOOPBACK: return FDCAN_MODE_INTERNAL_LOOPBACK;
    case BSP_FDCAN_EXTERNAL_LOOPBACK: return FDCAN_MODE_EXTERNAL_LOOPBACK;
    default:                          return FDCAN_MODE_NORMAL;
    }
}

static void fill_init(FDCAN_InitTypeDef *init, bsp_fdcan_port_t port, const bsp_fdcan_cfg_t *cfg)
{
    init->FrameFormat = FDCAN_FRAME_FD_BRS;
    init->Mode = hal_mode(cfg->mode);
    init->AutoRetransmission = ENABLE;
    init->TransmitPause = DISABLE;
    init->ProtocolException = ENABLE;
    init->NominalPrescaler = cfg->nominal.prescaler;
    init->NominalSyncJumpWidth = cfg->nominal.sjw;
    init->NominalTimeSeg1 = cfg->nominal.seg1;
    init->NominalTimeSeg2 = cfg->nominal.seg2;
    init->DataPrescaler = cfg->data.prescaler;
    init->DataSyncJumpWidth = cfg->data.sjw;
    init->DataTimeSeg1 = cfg->data.seg1;
    init->DataTimeSeg2 = cfg->data.seg2;
    init->MessageRAMOffset = (uint32_t)port * RAM_WORDS_PER_PORT;
    init->StdFiltersNbr = cfg->filter_count;
    init->ExtFiltersNbr = 0;
    init->RxFifo0ElmtsNbr = FIFO_DEPTH;
    init->RxFifo0ElmtSize = FDCAN_DATA_BYTES_64;
    init->RxFifo1ElmtsNbr = FIFO_DEPTH;
    init->RxFifo1ElmtSize = FDCAN_DATA_BYTES_64;
    init->RxBuffersNbr = 0;
    init->RxBufferSize = FDCAN_DATA_BYTES_64;
    init->TxEventsNbr = 0;
    init->TxBuffersNbr = 0;
    init->TxFifoQueueElmtsNbr = FIFO_DEPTH;
    init->TxFifoQueueMode = FDCAN_TX_FIFO_OPERATION;
    init->TxElmtSize = FDCAN_DATA_BYTES_64;
}

static bool configure_filters(FDCAN_HandleTypeDef *hal, const bsp_fdcan_cfg_t *cfg)
{
    for (uint8_t i = 0; i < cfg->filter_count; i++) {
        FDCAN_FilterTypeDef filter = {0};
        filter.IdType = FDCAN_STANDARD_ID;
        filter.FilterIndex = i;
        filter.FilterType = FDCAN_FILTER_DUAL;           /* ID1 or ID2: both the same ID */
        filter.FilterConfig = cfg->filters[i].fifo == 0u ? FDCAN_FILTER_TO_RXFIFO0 : FDCAN_FILTER_TO_RXFIFO1;
        filter.FilterID1 = cfg->filters[i].id;
        filter.FilterID2 = cfg->filters[i].id;
        if (HAL_FDCAN_ConfigFilter(hal, &filter) != HAL_OK) {
            return false;
        }
    }
    return HAL_FDCAN_ConfigGlobalFilter(hal, FDCAN_REJECT, FDCAN_REJECT,
                                        FDCAN_REJECT_REMOTE, FDCAN_REJECT_REMOTE) == HAL_OK;
}

bool bsp_fdcan_init(bsp_fdcan_port_t port, const bsp_fdcan_cfg_t *cfg)
{
    if (port >= BSP_FDCAN_PORT_COUNT || cfg->filter_count > BSP_FDCAN_MAX_FILTERS) {
        return false;
    }
    const fdcan_wiring_t *w = &wiring[port];
    fdcan_port_state_t *state = &ports[port];
    memset(state, 0, sizeof *state);
    state->hook = cfg->event_hook;
    state->hal.Instance = w->instance;
    fill_init(&state->hal.Init, port, cfg);

    enable_clocks_and_pins(w);
    if (HAL_FDCAN_Init(&state->hal) != HAL_OK || !configure_filters(&state->hal, cfg)) {
        return false;
    }
    /* Secondary sample point = measured loop delay + data sample point (spec §4). */
    if (can_timing_tdc_supported(&cfg->data) &&
        (HAL_FDCAN_ConfigTxDelayCompensation(&state->hal, can_timing_tdc_offset(&cfg->data), 0u) != HAL_OK ||
         HAL_FDCAN_EnableTxDelayCompensation(&state->hal) != HAL_OK)) {
        return false;
    }

    uint32_t interrupts = FDCAN_IT_RX_FIFO0_NEW_MESSAGE | FDCAN_IT_RX_FIFO1_NEW_MESSAGE |
                          FDCAN_IT_BUS_OFF | FDCAN_IT_TX_COMPLETE;
    if (HAL_FDCAN_ActivateNotification(&state->hal, interrupts, TX_ALL_BUFFERS) != HAL_OK) {
        return false;
    }
    HAL_NVIC_SetPriority(w->irq, IRQ_PRIORITY, 0u);
    HAL_NVIC_EnableIRQ(w->irq);
    return HAL_FDCAN_Start(&state->hal) == HAL_OK;
}

/* ---------- transfer ---------- */

bool bsp_fdcan_send(bsp_fdcan_port_t port, const can_frame_t *frame)
{
    bool fd = (frame->flags & CAN_FLAG_FD) != 0u;
    if (port >= BSP_FDCAN_PORT_COUNT || frame->len > (fd ? CAN_MAX_LEN : CAN_CLASSIC_MAX_LEN)) {
        return false;
    }
    uint8_t len = can_round_up_len(frame->len);
    uint8_t data[CAN_MAX_LEN];
    memcpy(data, frame->data, frame->len);
    memset(&data[frame->len], BSP_FDCAN_PADDING, (size_t)(len - frame->len));

    FDCAN_TxHeaderTypeDef header = {0};
    header.Identifier = frame->id;
    header.IdType = (frame->flags & CAN_FLAG_EXT) != 0u ? FDCAN_EXTENDED_ID : FDCAN_STANDARD_ID;
    header.TxFrameType = FDCAN_DATA_FRAME;
    header.DataLength = can_len_to_dlc(len);
    header.ErrorStateIndicator = FDCAN_ESI_ACTIVE;
    header.BitRateSwitch = (fd && (frame->flags & CAN_FLAG_BRS) != 0u) ? FDCAN_BRS_ON : FDCAN_BRS_OFF;
    header.FDFormat = fd ? FDCAN_FD_CAN : FDCAN_CLASSIC_CAN;
    header.TxEventFifoControl = FDCAN_NO_TX_EVENTS;
    header.MessageMarker = 0;
    return HAL_FDCAN_AddMessageToTxFifoQ(&ports[port].hal, &header, data) == HAL_OK;
}

bool bsp_fdcan_send_ctx(const can_frame_t *frame, void *ctx)
{
    return bsp_fdcan_send((bsp_fdcan_port_t)(uintptr_t)ctx, frame);
}

bool bsp_fdcan_read(bsp_fdcan_port_t port, uint8_t fifo, can_frame_t *frame)
{
    if (port >= BSP_FDCAN_PORT_COUNT) {
        return false;
    }
    uint32_t location = fifo == 0u ? FDCAN_RX_FIFO0 : FDCAN_RX_FIFO1;
    FDCAN_HandleTypeDef *hal = &ports[port].hal;
    if (HAL_FDCAN_GetRxFifoFillLevel(hal, location) == 0u) {
        return false;
    }
    FDCAN_RxHeaderTypeDef header;
    if (HAL_FDCAN_GetRxMessage(hal, location, &header, frame->data) != HAL_OK) {
        return false;
    }
    frame->id = header.Identifier;
    bool fd = header.FDFormat == FDCAN_FD_CAN;
    frame->len = can_rx_len((uint8_t)header.DataLength, fd);   /* classic DLC 9..15 = 8 bytes */
    frame->flags = fd ? CAN_FLAG_FD : 0u;
    if (header.BitRateSwitch == FDCAN_BRS_ON) {
        frame->flags |= CAN_FLAG_BRS;
    }
    if (header.IdType == FDCAN_EXTENDED_ID) {
        frame->flags |= CAN_FLAG_EXT;
    }
    return true;
}

/* ---------- status ---------- */

void bsp_fdcan_get_status(bsp_fdcan_port_t port, can_bus_status_t *status)
{
    memset(status, 0, sizeof *status);
    if (port >= BSP_FDCAN_PORT_COUNT) {
        return;
    }
    FDCAN_ErrorCountersTypeDef counters;
    FDCAN_ProtocolStatusTypeDef protocol;
    (void)HAL_FDCAN_GetErrorCounters(&ports[port].hal, &counters);
    (void)HAL_FDCAN_GetProtocolStatus(&ports[port].hal, &protocol);
    status->tec = (uint8_t)counters.TxErrorCnt;
    status->rec = (uint8_t)counters.RxErrorCnt;
    status->error_warning = protocol.Warning != 0u;
    status->error_passive = protocol.ErrorPassive != 0u;
    status->bus_off = protocol.BusOff != 0u;
}

void bsp_fdcan_recover(bsp_fdcan_port_t port)
{
    if (port < BSP_FDCAN_PORT_COUNT) {
        CLEAR_BIT(wiring[port].instance->CCCR, FDCAN_CCCR_INIT);
    }
}

void bsp_fdcan_dump_regs(bsp_fdcan_port_t port)
{
    if (port >= BSP_FDCAN_PORT_COUNT) {
        return;
    }
    const FDCAN_GlobalTypeDef *r = wiring[port].instance;
    bsp_log("fdcan%u CCCR=%08lx NBTP=%08lx DBTP=%08lx TDCR=%08lx", (unsigned)port + 1u,
            (unsigned long)r->CCCR, (unsigned long)r->NBTP, (unsigned long)r->DBTP, (unsigned long)r->TDCR);
    bsp_log("fdcan%u PSR=%08lx ECR=%08lx GFC=%08lx", (unsigned)port + 1u,
            (unsigned long)r->PSR, (unsigned long)r->ECR, (unsigned long)r->GFC);
}

/* ---------- interrupts ---------- */

static void notify(FDCAN_HandleTypeDef *hal, uint32_t events)
{
    bsp_fdcan_port_t port = hal == &ports[BSP_FDCAN_ECU].hal ? BSP_FDCAN_ECU : BSP_FDCAN_PEER;
    if (ports[port].hook != NULL) {
        ports[port].hook(port, events);
    }
}

void HAL_FDCAN_RxFifo0Callback(FDCAN_HandleTypeDef *hfdcan, uint32_t RxFifo0ITs)
{
    (void)RxFifo0ITs;
    notify(hfdcan, BSP_FDCAN_EV_RX0);
}

void HAL_FDCAN_RxFifo1Callback(FDCAN_HandleTypeDef *hfdcan, uint32_t RxFifo1ITs)
{
    (void)RxFifo1ITs;
    notify(hfdcan, BSP_FDCAN_EV_RX1);
}

void HAL_FDCAN_TxBufferCompleteCallback(FDCAN_HandleTypeDef *hfdcan, uint32_t BufferIndexes)
{
    (void)BufferIndexes;
    notify(hfdcan, BSP_FDCAN_EV_TXDONE);
}

void HAL_FDCAN_ErrorStatusCallback(FDCAN_HandleTypeDef *hfdcan, uint32_t ErrorStatusITs)
{
    if ((ErrorStatusITs & FDCAN_IT_BUS_OFF) != 0u) {
        notify(hfdcan, BSP_FDCAN_EV_BUSOFF);
    }
}

void FDCAN1_IT0_IRQHandler(void)
{
    HAL_FDCAN_IRQHandler(&ports[BSP_FDCAN_ECU].hal);
}

void FDCAN2_IT0_IRQHandler(void)
{
    HAL_FDCAN_IRQHandler(&ports[BSP_FDCAN_PEER].hal);
}
