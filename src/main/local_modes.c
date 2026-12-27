#include "local_modes.h"

static vorze_motor_command_t mode_stop(void)
{
    return (vorze_motor_command_t){.stop = true};
}

/* Low/medium/high share one fixed-gear implementation. */
static vorze_motor_command_t mode_fixed(int gear)
{
    return (vorze_motor_command_t){.gear = gear};
}

static vorze_motor_command_t mode_alternate(uint32_t elapsed_ms)
{
    vorze_motor_command_t command = mode_fixed(3);
    command.reverse = (elapsed_ms / 500U) % 2U != 0;
    return command;
}

static vorze_motor_command_t mode_nonlinear_ramp(uint32_t elapsed_ms)
{
    /* One-second active window with a quadratic rise, followed by a full
     * one-second stop. Hold the top gear for the final 100 ms.
     */
    const uint32_t phase = elapsed_ms % 2000U;
    if (phase >= 1000U) { return mode_stop(); }
    const uint32_t rise = phase < 900U ? phase : 900U;
    const int gear = 1 + (int)(5ULL * rise * rise / (900ULL * 900ULL));
    return mode_fixed(gear);
}

void local_mode_render(local_mode_t mode, uint32_t elapsed_ms,
                       vorze_motor_command_t commands[2])
{
    vorze_motor_command_t command;
    switch (mode) {
    case LOCAL_MODE_LOW:       command = mode_fixed(2); break;
    case LOCAL_MODE_MEDIUM:    command = mode_fixed(5); break;
    case LOCAL_MODE_HIGH:      command = mode_fixed(8); break;
    case LOCAL_MODE_ALTERNATE: command = mode_alternate(elapsed_ms); break;
    case LOCAL_MODE_RAMP:      command = mode_nonlinear_ramp(elapsed_ms); break;
    case LOCAL_MODE_STOP:
    default:                  command = mode_stop(); break;
    }
    commands[0] = command;
    commands[1] = command;
}

const char *local_mode_name(local_mode_t mode)
{
    switch (mode) {
    case LOCAL_MODE_LOW:       return "low (gear 2)";
    case LOCAL_MODE_MEDIUM:    return "medium (gear 5)";
    case LOCAL_MODE_HIGH:      return "high (gear 8)";
    case LOCAL_MODE_ALTERNATE: return "forward/reverse (gear 3)";
    case LOCAL_MODE_RAMP:      return "quadratic ramp (gear 1..6) + 1s stop";
    default:                  return "stop";
    }
}
