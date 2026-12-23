/*

Module:  hal_stub.h

Function:
	Controls for the host stand-in for the Arduino HAL.

Copyright and License:
	See LICENSE file accompanying this project.

Author:
	Terry Moore, MCCI Corporation	September 2026

*/

#ifndef _hal_stub_h_
#define _hal_stub_h_

#include "oslmic.h"

// the tests use the V7 name for the tick rate; V6 calls it OSTICKS_PER_SEC.
#ifndef LMIC_OSTICKS_PER_SEC
# define LMIC_OSTICKS_PER_SEC OSTICKS_PER_SEC
#endif

LMIC_BEGIN_DECLS

/// \brief set the clock the stub returns from lmic_hal_ticks().
void hal_stub_setTicks(u4_t ticks);

/// \brief advance the stub clock.
void hal_stub_advanceTicks(u4_t delta);

/// \brief bring up the LMIC on the stub: os_init_ex() and LMIC_reset().
void hal_stub_startLmic(void);

/// \brief turn the simulated radio on or off (off by default). When on, a
///	LoRa transmit completes after its airtime and a single receive times
///	out, both delivered by lmic_hal_processPendingIRQs(). When off, the
///	radio never completes anything.
void hal_stub_setRadioAutoComplete(bit_t fEnable);

/// \brief ticks until the simulated radio's next event, 0 if due now, or
///	HAL_STUB_RADIO_IDLE if nothing is pending.
u4_t hal_stub_radioTicksUntilEvent(void);

/// \brief deliver \p pFrame (a whole PHYPayload) in the next receive
///	window, once: hal_stub_setRxFrame(pFrame, nFrame, 0).
void hal_stub_injectDownlink(const u1_t *pFrame, u1_t nFrame);

/// \brief have a later LoRa single receive deliver \p pFrame (\p nFrame
///	bytes) instead of timing out: the first \p nSkip receives time out,
///	the next one delivers the frame. Each call arms one frame.
void hal_stub_setRxFrame(const u1_t *pFrame, unsigned nFrame, int nSkip);

/// \brief make an armed frame (hal_stub_setRxFrame()) end \p ticks after its
///	receive starts, as a frame with real airtime does. 0 (the default)
///	ends it after the stub's short receive timeout.
void hal_stub_setRxFrameTicks(u4_t ticks);

/// \brief is the radio in LoRa continuous receive (Class C)?
bit_t hal_stub_isRxContinuous(void);

/// \brief deliver a frame now to a radio in LoRa continuous receive.
///	Returns 0, and delivers nothing, if the radio isn't in that mode.
bit_t hal_stub_deliverRxContinuous(const u1_t *pFrame, unsigned nFrame);
#define HAL_STUB_RADIO_IDLE	UINT32_C(0xFFFFFFFF)

/// \brief run the LMIC scheduler until \p untilTick (an os time), moving
///	the stub clock straight to each scheduled job or radio event.
void hal_stub_runUntil(u4_t untilTick);

/// \brief like hal_stub_runUntil(), but also return as soon as \p *pStop
///	is nonzero after a job has run (for example, set by an event
///	handler), as an application's loop would see it.
void hal_stub_runUntilStop(u4_t untilTick, const volatile int *pStop);

LMIC_END_DECLS

#endif /* _hal_stub_h_ */
