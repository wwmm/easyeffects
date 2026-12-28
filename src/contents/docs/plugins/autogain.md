# Auto Gain

Easy Effects Autogain is based on the library libebur128 which implements the EBU R 128 standard for loudness normalization. It changes the audio volume to a perceived loudness target that can be customized by the user.

**Target**  
Loudness level.

**Silence**  
Silence threshold. While the momentary loudness is below this value the autogain won't make any changes to the current gain being applied to the signal level.

**Maximum History**  
Range of time taken into account for the calculation of loudness level and output gain.

**Minimum History**
Minimum audible time (in seconds) required before automatic amplification (> 0 dB) is allowed. Loudness measurement and attenuation continue during this warmup period. `0` disables this option (default). Independent of **Maximum History**.

**Limit Maximum Gain**
Enables the signed **Maximum Gain** ceiling on automatic gain (disabled by default). Disabling preserves the configured **Maximum Gain** value without applying a ceiling.

**Maximum Gain**
Signed upper ceiling (in dB, from `-36` to `+36` dB) applied to automatic gain when **Limit Maximum Gain** is enabled. `0` dB blocks automatic boosts while permitting attenuation; positive values cap automatic boosts; negative values cap automatic gain to at least that much attenuation from the first processed sample (including during startup, warmup, meter initialization, resets, and tighter runtime changes) without smoothing overshoot. Stronger automatic attenuation, bypass, and fixed input/output gain controls remain unaffected.

**Reset After Silence**
Clears stale positive gain and resets loudness history once continuous silence or audio callback inactivity reaches this duration (in seconds), protecting the first returning block. `0` disables this option (default).

**Reference**  
The parameter used as reference to evaluate the output gain.

- **Momentary** - Measures the loudness of the past 400 milliseconds.
- **Short-Term** - Measures the loudness of the past 3 seconds.
- **Integrated** - Ideally it indicates how loud the content is on average. It measures the loudness on a long range of time, depending on the value set as Maximum History.
- **Geometric Mean** - Uses the geometric mean of all the above mentioned parameters, or two of them at user choosing.

**Reset History**  
Resets the Autogain history related to chosen Reference.

**Monitor Parameters**  
Autogain values shown as stats.

- **Relative** - Used to detect silence. Whenever the Momentary term is below a predetermined threshold, modifications to the output gain will be disabled.
- **Loudness** - The difference between its value and the target loudness determines the output gain.
- **Range** - Indicates how large is the dynamic range of the content played.
- **Output Gain** - The input signal is adjusted by this correction gain to bring its loudness to the target value.

## References

- [Wikipedia EBU R 128](https://en.wikipedia.org/wiki/EBU_R_128)
- [EBU - Loudness Normalisation and Permitted Maximum Level of Audio Signals](https://tech.ebu.ch/publications/r128/)
