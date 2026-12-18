# Functional controllers (execution model 1)

A controller is a persistent definition with a stable ID, period in seconds,
source, and explicit pin records. Compiled bytecode and mutable state belong to
a simulation instance. This is a functional model, not MCU instruction emulation.

Programs contain semicolon-terminated assignments and I/O calls. Example:

    s0 = clamp(s0 + (60 - adc_read(0))*dt, -100, 100);
    pwm_set(0, clamp(0.01*(60-adc_read(0)) + 0.02*s0, 0, 1));

There are 16 persistent double registers `s0` through `s15`. Expressions support
arithmetic, comparisons, parentheses, `time`, `dt`, `timer_get()`, `adc_read(pin)`,
`gpio_read(pin)`, `abs`, `min`, `max`, `clamp`, and `select`. Outputs are
`gpio_write(pin,value)`, `pwm_set(pin,duty)`, and `dac_set(pin,value)`.
Indices are compile-time constants. Programs have at most 767 source bytes,
256 instructions, 64 stack slots and 32 parser nesting levels. There are no
loops, native calls, pointers, files or network access. Arithmetic must remain
finite; division by zero fails execution. Evaluation commits register state
only after successful calculation. An I/O callback failure stops the run;
previous output callbacks in that tick may already have executed.

Controllers tick at integer multiples of their period, beginning at zero.
GPIO signals have 0/1/X/Z states; reading an unknown input fails explicitly.
ADC sampling occurs on each read, clamps to the pin's low/high engineering
range, quantizes to its configured resolution, and returns engineering units.
PWM accepts signed duty [-1,1], latches it at each period start, and schedules
edges. DAC accepts [0,1]. Clamping emits a warning. Output changes and samples
are logged in simulation time. Reset clears registers and reproduces the event
sequence. No wall clock enters controller execution.

The bounded event heap orders by time, event class, then insertion sequence.
Signal events precede controller ticks, which precede PWM starts and falls.
Equivalent timestamps within eight floating-point epsilons of the clock scale
are coalesced. Gates use explicit transport delays; comparators sample at
scheduler boundaries (at most electrical dt_max), not exact root crossings.
