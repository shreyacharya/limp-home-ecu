# 04 — Supervision and the fail-safe state machine

## What is supervised

- **Peer heartbeat (0x080, every 100 ms):** a timeout of 300 ms (three missed
  periods). A frame with the **same rolling counter** as the last one does not
  count: a peer whose software hangs while its CAN controller keeps resending the
  last frame is caught too. The timeout latches until a fresh frame arrives.
  The first second after boot is a grace period.
- **Setpoint plausibility:** a value above 1000 ‰ is a fault; the last plausible
  value keeps being used.
- **Bus-off escalation** (note 05).

## States

```
              any fault                fault for 5 s
   NORMAL ─────────────────> LIMP ─────────────────────> SAFE_OFF
     ^   <─────────────────        <─────────────────
          no fault for 2 s              no fault for 5 s
   output = setpoint      output = min(setpoint, 300 ‰)     output = 0
```

Bus-off escalation goes straight to SAFE_OFF from any state.

## Why hysteresis

Without the healing times, a peer that drops every other heartbeat would flip the
output between full and limited every few hundred ms. The healing timer restarts
whenever a fault reappears, so the ECU only returns to NORMAL after a quiet 2 s.

## Timeline of a heartbeat loss (expected on the bench)

```
t = 0      last PEER_HB
t = 300    timeout: LIMP, ECU_EVENT NORMAL->LIMP, purple LED on, output clamped to 300 ‰
t = 330    4th failing report: DTC C10000 confirmed, freeze frame stored (state = LIMP)
t = 5300   still no heartbeat: SAFE_OFF, green LED on, output 0
           heartbeat back at t = H:
t = H+5000 LIMP
t = H+7000 NORMAL
```

With `-DECU_ONBOARD_PEER=ON` the button SW3 stops the heartbeat (1st press), freezes its
counter (2nd) and resumes it (3rd). The logic is in `app/src/hb_monitor.c`,
`app/src/fsm.c` and `app/src/app_ctrl.c`.
